// Kanade コアを Java から使うための JNI ブリッジ。
//
// 初期化、キーの処理、サジェストの確定などを、native メソッドとして登録する。
//
// 置き場所は Android に HOME/XDG_DATA_HOME が無いため、Java 側(Context.getFilesDir() 相当)から
// 文字列で受け取る。学習ファイルは userDataDir 直下の learning.tsv。

#include <jni.h>

#include <android/log.h>

#include <cstddef>
#include <cstdint>
#include <iterator>   // std::size(Mozc の mozcjni.cc:36 と同じ)
#include <memory>
#include <stdexcept>  // std::runtime_error(Dictionary の例外を受ける)
#include <string>
#include <vector>

// このファイルは android/jni/ にあり、コアの include/ はリポジトリの根にある。
#include "../../include/ConversionEngine.h"
#include "../../include/Dictionary.h"
#include "../../include/KanadeSession.h"
#include "../../include/KeyDispatch.h"
#include "../../include/LearningStore.h"
#include "../../include/MozcData.h"
#include "../../include/RomajiConverter.h"
#include "../../include/SegmentedConverter.h"
#include "../../include/SentenceConverter.h"
#include "../../include/Suggester.h"

namespace kanade {
namespace jni {

// コアの部品を、寿命の順に並べたエンジン。fcitx5/Engine.h の順を守る。
// 借用される側(dictionary, learning, mozcData, sentenceConverter)は、借用する側
// (conversionEngine, segmentedConverter, suggester)より先に宣言する(メンバーは宣言順に
// 作られ、逆順に壊れる)。Dictionary と ConversionEngine はデフォルトコンストラクタを
// 持たない(include/Dictionary.h、include/ConversionEngine.h)ので、Engine は
// コンストラクタのメンバー初期化子で作る(fcitx5/Engine.cpp と同じ形)。
// RomajiConverter は SegmentedConverter と Suggester が借りるので、メンバーとして置く。
struct Engine {
    Engine(const std::string& dictionaryPath, const std::string& mozcDataDir)
        : dictionary(dictionaryPath),      // 開けなければ例外(下)
          learning(),                      // 後で Initialize が Load
          mozcError(),
          mozcData(mozcDataDir.empty()
                       ? nullptr
                       : MozcData::Load(mozcDataDir, &mozcError)),  // nullptr 可(最小エンジン)
          sentenceConverter(mozcData
              ? std::make_unique<MozcSentenceConverter>(*mozcData, &dictionary)
              : nullptr),                  // nullptr 可(SentenceAnalyzer を兼ねる)
          conversionEngine(dictionary, &learning, sentenceConverter.get()),
          romajiConverter(),
          segmentedConverter(conversionEngine, &learning,
                             sentenceConverter.get(),
                             mozcData ? mozcData->boundaryRules() : nullptr,
                             romajiConverter),
          suggester(&learning, &dictionary, mozcData.get(),
                    mozcData ? sentenceConverter.get() : nullptr,
                    romajiConverter) {}

    Dictionary dictionary;
    LearningStore learning;                 // conversionEngine より前に宣言する
    std::string mozcError;
    std::unique_ptr<MozcData> mozcData;     // nullptr 可(最小エンジン)
    std::unique_ptr<MozcSentenceConverter> sentenceConverter;  // nullptr 可
    ConversionEngine conversionEngine;
    RomajiConverter romajiConverter;
    SegmentedConverter segmentedConverter;
    Suggester suggester;
    // 1回の入力のセッション。上の部品を借りる。最後に宣言して、最初に壊す。
    // Initialize で learning.Load のあとに作る。
    std::unique_ptr<KanadeSession> session;
};

// プロセスに 1 つ。Mozc の g_session_handler(mozcjni.cc:59)と同じ形。
std::unique_ptr<Engine> g_engine;

// jstring(Modified UTF-8)→ std::string。Mozc の JstringToCcString(mozcjni.cc:88-93)と同じ。
std::string JstringToCcString(JNIEnv* env, jstring s) {
    if (s == nullptr) {
        return {};
    }
    const char* chars = env->GetStringUTFChars(s, nullptr);
    if (chars == nullptr) {
        return {};
    }
    std::string result(chars);
    env->ReleaseStringUTFChars(s, chars);
    return result;
}

// logcat に出す。失敗の理由を端末で追えるようにする。
void LogError(const char* what, const std::string& detail) {
    __android_log_print(ANDROID_LOG_ERROR, "KanadeJni", "%s: %s", what, detail.c_str());
}

// Java の native メソッドの実体。
// 初期化: 置き場所のパス 3 つを受け取ってエンジンを作る。成功なら true。
jboolean Initialize(JNIEnv* env, jclass /*clazz*/,
                    jstring dictionaryPath, jstring userDataDir, jstring mozcDataDir) {
    // 再 Initialize は作り直さない(Mozc の onPostLoad と同じ)。
    if (g_engine) {
        return JNI_TRUE;
    }
    try {
        const std::string dictionaryPathCc = JstringToCcString(env, dictionaryPath);
        const std::string userDataDirCc = JstringToCcString(env, userDataDir);
        const std::string mozcDataDirCc = JstringToCcString(env, mozcDataDir);

        auto engine = std::make_unique<Engine>(dictionaryPathCc, mozcDataDirCc);

        // Mozc のデータを読み込めなかったときは、理由を logcat に出す。mozcData が nullptr でも
        // 最小エンジンとして動くが、その理由は出しておく。
        if (engine->mozcData == nullptr && !engine->mozcError.empty()) {
            LogError("Mozc のデータを読み込めない", engine->mozcError);
        }

        // 学習ファイルは userDataDir 直下(DefaultPath は通さない)。
        const std::string learningPath = userDataDirCc + "/learning.tsv";
        engine->learning.Load(learningPath);
        // 個人用の辞書は、学習ファイルと同じディレクトリ(Dictionary.cpp)。
        engine->dictionary.SetUserDictionaryPath(
            Dictionary::UserDictionaryPathFor(learningPath));

        // 1回の入力のセッション。学習は Load 済みの入れ物を借りるだけ。
        engine->session = std::make_unique<KanadeSession>(
            engine->romajiConverter, engine->segmentedConverter, engine->dictionary,
            &engine->learning, learningPath, &engine->suggester);

        g_engine = std::move(engine);
        return JNI_TRUE;
    } catch (const std::runtime_error& e) {
        // 辞書が開けないなど。JNI 境界を例外が越えないように、ここで受ける。
        LogError("nativeInitialize に失敗した", e.what());
        return JNI_FALSE;
    } catch (const std::exception& e) {
        // 想定外の標準例外も、境界を越えさせない。
        LogError("nativeInitialize に失敗した", e.what());
        return JNI_FALSE;
    }
}

// UTF-8(std::string)を UTF-16(std::u16string)へ変換する。
//
// NewStringUTF は Modified UTF-8 しか受け付けず、Modified UTF-8 は U+10000 以上を
// 4 バイトではなく 6 バイト(サロゲートペア)で表す。辞書の候補には補助面の漢字
// (例: 𠮟 = U+20B9F、4 バイト)が実在するため、通常の UTF-8 をそのまま渡すと化ける。
// そこで候補を UTF-16 に直し、NewString(UTF-16 を受け取る)へ渡す。
// 不正なバイト列は U+FFFD に置き換える(候補は辞書由来の正しい UTF-8 だが、
// JNI 境界で壊れた文字列を渡さないための保険)。
std::u16string Utf8ToUtf16(const std::string& utf8) {
    static_assert(sizeof(char16_t) == sizeof(jchar),
                  "char16_t と JNI の jchar はどちらも 16 ビット");
    std::u16string utf16;
    utf16.reserve(utf8.size());
    std::size_t i = 0;
    const std::size_t size = utf8.size();
    while (i < size) {
        const unsigned char lead = static_cast<unsigned char>(utf8[i]);
        std::uint32_t codePoint = 0;
        std::size_t length = 0;
        if (lead < 0x80) {
            codePoint = lead;
            length = 1;
        } else if ((lead & 0xE0) == 0xC0) {
            codePoint = lead & 0x1F;
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            codePoint = lead & 0x0F;
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            codePoint = lead & 0x07;
            length = 4;
        } else {
            utf16.push_back(u'\uFFFD');
            ++i;
            continue;
        }
        if (i + length > size) {
            utf16.push_back(u'\uFFFD');
            break;
        }
        bool valid = true;
        for (std::size_t k = 1; k < length; ++k) {
            const unsigned char next = static_cast<unsigned char>(utf8[i + k]);
            if ((next & 0xC0) != 0x80) {
                valid = false;
                break;
            }
            codePoint = (codePoint << 6) | (next & 0x3F);
        }
        // 最短長でない表現・サロゲート・範囲外は不正とする。
        if (length == 2 && codePoint < 0x80) {
            valid = false;
        } else if (length == 3 && codePoint < 0x800) {
            valid = false;
        } else if (length == 4 && codePoint < 0x10000) {
            valid = false;
        }
        if (codePoint >= 0xD800 && codePoint <= 0xDFFF) {
            valid = false;
        }
        if (codePoint > 0x10FFFF) {
            valid = false;
        }
        if (!valid) {
            utf16.push_back(u'\uFFFD');
            ++i;
            continue;
        }
        if (codePoint < 0x10000) {
            utf16.push_back(static_cast<char16_t>(codePoint));
        } else {
            const std::uint32_t offset = codePoint - 0x10000;
            utf16.push_back(
                static_cast<char16_t>(0xD800 + (offset >> 10)));
            utf16.push_back(
                static_cast<char16_t>(0xDC00 + (offset & 0x3FF)));
        }
        i += length;
    }
    return utf16;
}

// UTF-8 の文字列を、Java の String(UTF-16)にする。NewStringUTF は使わない
// (補助面の漢字。上の Utf8ToUtf16)。
jstring NewJString(JNIEnv* env, const std::string& text) {
    const std::u16string utf16 = Utf8ToUtf16(text);
    return env->NewString(reinterpret_cast<const jchar*>(utf16.data()),
                          static_cast<jsize>(utf16.size()));
}

// std::string の並びを、Java の String[] にする。
jobjectArray ToStringArray(JNIEnv* env, const std::vector<std::string>& values) {
    jclass stringClass = env->FindClass("java/lang/String");
    if (stringClass == nullptr) {
        return nullptr;
    }
    jobjectArray result = env->NewObjectArray(static_cast<jsize>(values.size()),
                                              stringClass, nullptr);
    env->DeleteLocalRef(stringClass);
    if (result == nullptr) {
        return nullptr;  // OutOfMemoryError が pending
    }
    for (jsize i = 0; i < static_cast<jsize>(values.size()); ++i) {
        jstring element = NewJString(env, values[i]);
        if (element == nullptr) {
            return result;
        }
        env->SetObjectArrayElement(result, i, element);
        env->DeleteLocalRef(element);
    }
    return result;
}

// SessionOutput を、Java の dev.kanade.ime.KanadeOutput に写す。
// 項目の名前と型は、Java 側のクラスと合わせる。
jobject NewKanadeOutput(JNIEnv* env, const kanade::SessionOutput& output) {
    jclass clazz = env->FindClass("dev/kanade/ime/KanadeOutput");
    if (clazz == nullptr) {
        return nullptr;
    }
    jmethodID constructor = env->GetMethodID(clazz, "<init>", "()V");
    if (constructor == nullptr) {
        env->DeleteLocalRef(clazz);
        return nullptr;
    }
    jobject object = env->NewObject(clazz, constructor);
    if (object == nullptr) {
        env->DeleteLocalRef(clazz);
        return nullptr;
    }

    // 文節の表記の並びと、フォーカス中の文節の添字(無ければ -1)。
    std::vector<std::string> segmentTexts;
    segmentTexts.reserve(output.segments.size());
    jint focusedSegment = -1;
    for (size_t i = 0; i < output.segments.size(); ++i) {
        segmentTexts.push_back(output.segments[i].text);
        if (output.segments[i].focused && focusedSegment < 0) {
            focusedSegment = static_cast<jint>(i);
        }
    }

    jobjectArray segments = ToStringArray(env, segmentTexts);
    jobjectArray candidates = ToStringArray(env, output.candidates);
    jobjectArray suggestions = ToStringArray(env, output.suggestions);
    jstring committed = NewJString(env, output.committed);
    jstring preedit = NewJString(env, output.preedit);
    jstring positionText = NewJString(env, output.positionText);

    const auto setBoolean = [&](const char* name, jboolean value) {
        const jfieldID field = env->GetFieldID(clazz, name, "Z");
        if (field != nullptr) {
            env->SetBooleanField(object, field, value);
        }
    };
    const auto setInt = [&](const char* name, jint value) {
        const jfieldID field = env->GetFieldID(clazz, name, "I");
        if (field != nullptr) {
            env->SetIntField(object, field, value);
        }
    };
    const auto setString = [&](const char* name, jstring value) {
        const jfieldID field = env->GetFieldID(clazz, name, "Ljava/lang/String;");
        if (field != nullptr) {
            env->SetObjectField(object, field, value);
        }
    };
    const auto setStringArray = [&](const char* name, jobjectArray value) {
        const jfieldID field =
            env->GetFieldID(clazz, name, "[Ljava/lang/String;");
        if (field != nullptr) {
            env->SetObjectField(object, field, value);
        }
    };

    setBoolean("consumed", output.consumed ? JNI_TRUE : JNI_FALSE);
    setString("committed", committed);
    setString("preedit", preedit);
    setInt("cursorByte", static_cast<jint>(output.cursorByte));
    setStringArray("segments", segments);
    setInt("focusedSegment", focusedSegment);
    setStringArray("candidates", candidates);
    setInt("selectedIndex", output.selectedIndex);
    setInt("totalCandidates", output.totalCandidates);
    setString("positionText", positionText);
    setStringArray("suggestions", suggestions);

    if (segments != nullptr) {
        env->DeleteLocalRef(segments);
    }
    if (candidates != nullptr) {
        env->DeleteLocalRef(candidates);
    }
    if (suggestions != nullptr) {
        env->DeleteLocalRef(suggestions);
    }
    if (committed != nullptr) {
        env->DeleteLocalRef(committed);
    }
    if (preedit != nullptr) {
        env->DeleteLocalRef(preedit);
    }
    if (positionText != nullptr) {
        env->DeleteLocalRef(positionText);
    }
    env->DeleteLocalRef(clazz);
    return object;
}

// 入力欄を離れる: 状態を全部捨てる。未初期化なら何もしない。
void Reset(JNIEnv* /*env*/, jclass /*clazz*/) {
    if (g_engine && g_engine->session) {
        g_engine->session->Reset();
    }
}

// パスワード・秘匿の欄か: 確定のときの学習を止める。未初期化なら何もしない。
void SetSensitive(JNIEnv* /*env*/, jclass /*clazz*/, jboolean flag) {
    if (g_engine && g_engine->session) {
        g_engine->session->SetSensitive(flag == JNI_TRUE);
    }
}

// 1 キー = 1 呼び出し。結果は KanadeOutput(Java のクラス)で返す。
jobject ProcessKey(JNIEnv* env, jclass /*clazz*/, jint keyKind, jstring text,
                   jint digit, jboolean keypad) {
    try {
        if (!g_engine || !g_engine->session) {
            // 未初期化は「静かな空」。呼び順は Java 側の責任。
            LogError("nativeProcessKey が未初期化で呼ばれた", "空の結果を返す");
            return NewKanadeOutput(env, kanade::SessionOutput{});
        }

        // keyKind は KeyKind の順番の値(0=Letter, 1=Punctuation, ...)。
        // 範囲外は Other にする(未定義動作を避ける)。
        KeyKind kind = KeyKind::Other;
        if (keyKind >= 0 && keyKind <= static_cast<jint>(KeyKind::Other)) {
            kind = static_cast<KeyKind>(keyKind);
        }

        kanade::KeyInput input;
        input.kind = kind;
        input.text = JstringToCcString(env, text);
        input.digit = static_cast<int>(digit);
        input.keypad = keypad == JNI_TRUE;

        const kanade::SessionOutput output = g_engine->session->ProcessKey(input);
        return NewKanadeOutput(env, output);
    } catch (const std::exception& e) {
        // 辞書・変換の例外が JNI 境界を越えないように、ここで受ける(Initialize と同じ形)。
        LogError("nativeProcessKey に失敗した", e.what());
        return NewKanadeOutput(env, kanade::SessionOutput{});
    }
}

// サジェストの index 番目を確定して学習し、KanadeOutput を返す。
// 負の index は static_cast<size_t> で範囲外になり、CommitSuggestion が何もしない。
jobject SelectSuggestion(JNIEnv* env, jclass /*clazz*/, jint index) {
    try {
        if (!g_engine || !g_engine->session) {
            // 未初期化は「静かな空」(ProcessKey と同じ)。呼び順は Java 側の責任。
            LogError("nativeSelectSuggestion が未初期化で呼ばれた", "空の結果を返す");
            return NewKanadeOutput(env, kanade::SessionOutput{});
        }
        const kanade::SessionOutput output =
            g_engine->session->CommitSuggestion(static_cast<size_t>(index));
        return NewKanadeOutput(env, output);
    } catch (const std::exception& e) {
        LogError("nativeSelectSuggestion に失敗した", e.what());
        return NewKanadeOutput(env, kanade::SessionOutput{});
    }
}

}  // namespace jni
}  // namespace kanade

// System.loadLibrary("kanade") のときに呼ばれ、native メソッドを登録する。
// C のシンボル名で引かれるので、extern "C" の中で定義する。
extern "C" {
JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* /*reserved*/) {
    if (vm == nullptr) {
        return JNI_ERR;
    }
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK ||
        env == nullptr) {
        return JNI_ERR;
    }

    jclass clazz = env->FindClass("dev/kanade/ime/KanadeJni");
    if (clazz == nullptr) {
        // アプリのクラスローダで引けなかった。JNI_ERR を返すと
        // System.loadLibrary が UnsatisfiedLinkError になる。
        return JNI_ERR;
    }

    static const JNINativeMethod methods[] = {
        {"nativeInitialize", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z",
         reinterpret_cast<void*>(&kanade::jni::Initialize)},
        {"nativeReset", "()V",
         reinterpret_cast<void*>(&kanade::jni::Reset)},
        {"nativeSetSensitive", "(Z)V",
         reinterpret_cast<void*>(&kanade::jni::SetSensitive)},
        {"nativeProcessKey", "(ILjava/lang/String;IZ)Ldev/kanade/ime/KanadeOutput;",
         reinterpret_cast<void*>(&kanade::jni::ProcessKey)},
        {"nativeSelectSuggestion", "(I)Ldev/kanade/ime/KanadeOutput;",
         reinterpret_cast<void*>(&kanade::jni::SelectSuggestion)},
    };
    const jint result = env->RegisterNatives(
        clazz, methods, static_cast<jint>(std::size(methods)));
    env->DeleteLocalRef(clazz);
    if (result != 0) {
        return JNI_ERR;
    }
    return JNI_VERSION_1_6;
}
}  // extern "C"
