// Android アプリの Java 側の契約(工程 01 設計)の受け入れテスト(L1)。
// android/app/src/dev/kanade/ime/ の Java のソースを「テキストとして」読んで、この工程の設計どおりかを
// 確かめる。実装をビルドしない(test/AndroidBuild_test.cpp と同じ方針)。
// 仕様は ~/Documents/Obsidian/LifeVault/22_設計書/kanade-android-20261203-191614.md を参照。
//
// この段で足す検査が読む Java ファイル(KeyLayout.java・FlickGesture.java・Voicing.java・
// InputRules.java)は、まだ無い(次の工程で作る)ので、それらの項目は「実行すると落ちる」。
// 実装を作れば通る。実行して合格したとは書かない。
//
// 注意: 相対パスは、リポジトリの根をカレントディレクトリにして実行することを前提とする
// (test/AndroidBuild_test.cpp と同じ。build.sh が ./build/test/runTests を根から呼ぶ)。

#include <gtest/gtest.h>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string ReadTextFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

// text のうち、from の直後から、その次に現れる to の直前までを返す。見つからなければ空。
// メソッドの本文を、次のメソッド名までの範囲として取り出すのに使う(点検 C9)。
std::string Between(const std::string& text, const std::string& from, const std::string& to) {
    const size_t start = text.find(from);
    if (start == std::string::npos) {
        return "";
    }
    const size_t begin = start + from.size();
    const size_t end = text.find(to, begin);
    if (end == std::string::npos) {
        return "";
    }
    return text.substr(begin, end - begin);
}

// needle の出現回数。
int CountOccurrences(const std::string& text, const std::string& needle) {
    int count = 0;
    for (size_t pos = text.find(needle); pos != std::string::npos;
         pos = text.find(needle, pos + 1)) {
        ++count;
    }
    return count;
}

}  // namespace

// ---------------------------------------------------------------------------
// KanadeJni(登録される 5 つの native メソッド。kanade_jni.cpp:459-470 の契約)
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, KanadeJniSourceExists) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/KanadeJni.java"))
        << "android/app/src/dev/kanade/ime/KanadeJni.java がありません";
}

TEST(AndroidAppTest, KanadeJniLoadsLibraryAndDeclaresNatives) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeJni.java");
    // FindClass されるパッケージとクラス(kanade_jni.cpp:452)。
    EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
        << "パッケージ dev.kanade.ime がありません";
    // JNI_OnLoad は System.loadLibrary("kanade") のときに走る。
    EXPECT_NE(content.find("System.loadLibrary(\"kanade\")"), std::string::npos)
        << "System.loadLibrary(\"kanade\") がありません";
    // 5 つの native 宣言(名前と引数の型。シグネチャは kanade_jni.cpp:459-470)。
    EXPECT_NE(content.find("public static native boolean nativeInitialize(String dictionaryPath, String userDataDir, String mozcDataDir)"),
              std::string::npos)
        << "nativeInitialize の宣言(3 つの String 引数)がありません";
    EXPECT_NE(content.find("public static native String[] nativeConvert(String reading)"),
              std::string::npos)
        << "nativeConvert の宣言(String[] を返す)がありません";
    EXPECT_NE(content.find("public static native void nativeReset()"), std::string::npos)
        << "nativeReset の宣言がありません";
    EXPECT_NE(content.find("public static native void nativeSetSensitive(boolean sensitive)"),
              std::string::npos)
        << "nativeSetSensitive の宣言(boolean 引数)がありません";
    EXPECT_NE(content.find("public static native KanadeOutput nativeProcessKey(int keyKind, String text, int digit, boolean keypad)"),
              std::string::npos)
        << "nativeProcessKey の宣言(KanadeOutput を返す)がありません";
    // サジェストのタップで確定する新しい native(工程 01)。シグネチャは kanade_jni.cpp の RegisterNatives。
    EXPECT_NE(content.find("public static native KanadeOutput nativeSelectSuggestion(int index)"),
              std::string::npos)
        << "nativeSelectSuggestion の宣言(int 引数、KanadeOutput を返す)がありません";
}

// ---------------------------------------------------------------------------
// KanadeOutput(NewKanadeOutput が書く 10 項目。kanade_jni.cpp:360-369 の契約)
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, KanadeOutputSourceExists) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/KanadeOutput.java"))
        << "android/app/src/dev/kanade/ime/KanadeOutput.java がありません";
}

TEST(AndroidAppTest, KanadeOutputDeclaresTheElevenFields) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeOutput.java");
    EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
        << "パッケージ dev.kanade.ime がありません";
    // 11 項目(工程 01 で suggestions を足した)。名前と型の組(GetFieldID が null だと黙って書かれないので、欠けると実行時に欠ける)。
    EXPECT_NE(content.find("public boolean consumed;"), std::string::npos)
        << "consumed(boolean) がありません";
    EXPECT_NE(content.find("public String committed;"), std::string::npos)
        << "committed(String) がありません";
    EXPECT_NE(content.find("public String preedit;"), std::string::npos)
        << "preedit(String) がありません";
    EXPECT_NE(content.find("public int cursorByte;"), std::string::npos)
        << "cursorByte(int) がありません";
    EXPECT_NE(content.find("public String[] segments;"), std::string::npos)
        << "segments(String[]) がありません";
    EXPECT_NE(content.find("public int focusedSegment;"), std::string::npos)
        << "focusedSegment(int) がありません";
    EXPECT_NE(content.find("public String[] candidates;"), std::string::npos)
        << "candidates(String[]) がありません";
    EXPECT_NE(content.find("public int selectedIndex;"), std::string::npos)
        << "selectedIndex(int) がありません";
    EXPECT_NE(content.find("public int totalCandidates;"), std::string::npos)
        << "totalCandidates(int) がありません";
    EXPECT_NE(content.find("public String positionText;"), std::string::npos)
        << "positionText(String) がありません";
    EXPECT_NE(content.find("public String[] suggestions;"), std::string::npos)
        << "suggestions(String[]) がありません";
}

// ---------------------------------------------------------------------------
// DictionaryInstaller(Android の API を使わない書き出しクラス。PC の Java でテストする)
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, InstallerSourceExists) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/DictionaryInstaller.java"))
        << "android/app/src/dev/kanade/ime/DictionaryInstaller.java がありません";
}

TEST(AndroidAppTest, InstallerUsesNoAndroidApi) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/DictionaryInstaller.java");
    EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
        << "パッケージ dev.kanade.ime がありません";
    // Android の API を使わない(PC の javac でコンパイルできること)。
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "DictionaryInstaller.java が android.* を import しています(PC の Java でテストできません)";
    EXPECT_NE(content.find("install("), std::string::npos)
        << "install メソッドがありません";
    // rename は Files.move を使い、ATOMIC_MOVE は使わない(対応しない FS で落ちるため。設計 D10)。
    EXPECT_NE(content.find("Files.move"), std::string::npos)
        << "Files.move(rename)がありません";
    EXPECT_EQ(content.find("ATOMIC_MOVE"), std::string::npos)
        << "ATOMIC_MOVE を使っています(対応しない FS で AtomicMoveNotSupportedException になるため禁止)";
}

// ---------------------------------------------------------------------------
// KanadeIme(起動の流れと、読み込み後の 12 キーのフリック入力)
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, KanadeImeShowsFlickKeyboardAfterLoad) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // onCreate は「void onCreate(」で見る(onCreateInputView との部分一致を避けるため)。
    EXPECT_NE(content.find("void onCreate("), std::string::npos)
        << "onCreate(別スレッドでの初期化の起点)がありません(onCreateInputView と区別するため void onCreate( を見る)";
    EXPECT_NE(content.find("nativeInitialize"), std::string::npos)
        << "nativeInitialize の呼び出し(初期化の配線)がありません";
    // 確認用の「変換」ボタン(nativeConvert)は無くなる。
    EXPECT_EQ(content.find("nativeConvert"), std::string::npos)
        << "nativeConvert の呼び出しが残っています(確認用ボタンは無くす)";
    EXPECT_EQ(content.find("きょうはいいてんきですね"), std::string::npos)
        << "確認用の読み「きょうはいいてんきですね」が残っています";
    // キーの画面: nativeProcessKey を呼び、結果を setComposingText / commitText で反映する。
    EXPECT_NE(content.find("nativeProcessKey"), std::string::npos)
        << "nativeProcessKey の呼び出し(キーの処理)がありません";
    EXPECT_NE(content.find("setComposingText"), std::string::npos)
        << "入力中/変換中の表示(setComposingText)がありません";
    EXPECT_NE(content.find("commitText"), std::string::npos)
        << "確定文字列の入力(commitText)がありません";
    // 入力欄の切り替えとパスワードの欄。
    EXPECT_NE(content.find("nativeReset"), std::string::npos)
        << "nativeReset の呼び出し(入力欄の切り替え)がありません";
    EXPECT_NE(content.find("nativeSetSensitive"), std::string::npos)
        << "nativeSetSensitive の呼び出し(パスワードの欄)がありません";
    // 読み込み中・失敗の表示は今のまま。
    EXPECT_NE(content.find("辞書を読み込み中"), std::string::npos)
        << "読み込み中の表示「辞書を読み込み中」がありません";
    EXPECT_NE(content.find("辞書を読み込めない"), std::string::npos)
        << "失敗の表示「辞書を読み込めない」がありません";
    // キーの画面を返す入口(READY でない間はキーを出さない分岐の元)。
    EXPECT_NE(content.find("onCreateInputView"), std::string::npos)
        << "onCreateInputView(キーの画面を返す入口)がありません";
    // エンジン用の単一スレッド(HandlerThread + Handler)。
    EXPECT_NE(content.find("HandlerThread"), std::string::npos)
        << "HandlerThread(エンジン用の単一スレッド)がありません";
    // 入力欄の切り替えとパスワードの欄。
    EXPECT_NE(content.find("onStartInput"), std::string::npos)
        << "onStartInput(入力欄の切り替え)がありません";
    EXPECT_NE(content.find("onFinishInput"), std::string::npos)
        << "onFinishInput(入力欄を離れる)がありません";
    EXPECT_NE(content.find("InputRules.isSensitive"), std::string::npos)
        << "InputRules.isSensitive(パスワード・秘匿の判定)を使っていません";
    // 打ちかけの途中で別の場所をタップしたら、確定して捨てる。
    EXPECT_NE(content.find("onUpdateSelection"), std::string::npos)
        << "onUpdateSelection(途中のタップの扱い)がありません";
    EXPECT_NE(content.find("InputRules.movedOutsideComposing"), std::string::npos)
        << "InputRules.movedOutsideComposing を使っていません";
    EXPECT_NE(content.find("finishComposingText"), std::string::npos)
        << "finishComposingText(打ちかけの確定)がありません";
    // モードの判定・文節の強調・候補の横スクロール・画面の配置。
    EXPECT_NE(content.find("InputRules.modeOf"), std::string::npos)
        << "InputRules.modeOf(機能キーの行き先の判定)を使っていません";
    EXPECT_NE(content.find("InputRules.focusedRange"), std::string::npos)
        << "InputRules.focusedRange(文節の強調の範囲)を使っていません";
    EXPECT_NE(content.find("HorizontalScrollView"), std::string::npos)
        << "HorizontalScrollView(候補の横スクロール)がありません";
    EXPECT_NE(content.find("KeyLayout.gridLabel"), std::string::npos)
        << "KeyLayout.gridLabel(画面の配置)を使っていません";
    EXPECT_NE(content.find("KeyLayout.keyIndexAt"), std::string::npos)
        << "KeyLayout.keyIndexAt(画面の配置)を使っていません";
    // 画面の下の帯(ナビゲーションバー)と重ならないインセットの手当て。
    EXPECT_NE(content.find("setOnApplyWindowInsetsListener"), std::string::npos)
        << "setOnApplyWindowInsetsListener(下の帯のインセット)がありません";
    // 入力なしの機能キーを入力欄へ送る道。
    EXPECT_NE(content.find("sendKeyEvent"), std::string::npos)
        << "sendKeyEvent(入力なしの機能キーを入力欄へ送る)がありません";
    EXPECT_NE(content.find("KEYCODE_DEL"), std::string::npos)
        << "KEYCODE_DEL(入力なしの削除を入力欄へ送る)がありません";
}

TEST(AndroidAppTest, KanadeImeDoesNotLogTypedText) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 打った文字を logcat に出さない(指示)。Log を含む行に、打った文字
    // (preedit・committed・segments・candidates)が無いこと。
    std::istringstream lines(content);
    std::string line;
    while (std::getline(lines, line)) {
        if (line.find("Log.") == std::string::npos) {
            continue;
        }
        EXPECT_EQ(line.find("preedit"), std::string::npos)
            << "Log に打った文字(preedit)を出しています: " << line;
        EXPECT_EQ(line.find("committed"), std::string::npos)
            << "Log に打った文字(committed)を出しています: " << line;
        EXPECT_EQ(line.find("segments"), std::string::npos)
            << "Log に打った文字(segments)を出しています: " << line;
        EXPECT_EQ(line.find("candidates"), std::string::npos)
            << "Log に打った文字(candidates)を出しています: " << line;
    }
}

TEST(AndroidAppTest, KanadeImeUnderlinesTheComposingText) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 打ちかけの下線(SpannableString に UnderlineSpan を実際に作って掛ける)。
    // import だけでは通らないよう、new UnderlineSpan を見る(点検 2.3)。
    EXPECT_NE(content.find("new UnderlineSpan"), std::string::npos)
        << "new UnderlineSpan(打ちかけの下線)がありません";
}

TEST(AndroidAppTest, KanadeImeShowsAFlickPreviewWhileHolding) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 指を置いている間のプレビュー。一番上の段でも欠けないよう、切り取りを止める。
    EXPECT_NE(content.find("setClipChildren(false)"), std::string::npos)
        << "setClipChildren(false)(プレビューが欠けないための切り取り停止)がありません";
    EXPECT_NE(content.find("flickPreview"), std::string::npos)
        << "flickPreview(フリックのプレビュー)がありません";
    // root を FrameLayout にし、ACTION_DOWN で出し(showFlickPreview)、
    // ACTION_UP・ACTION_CANCEL で消す(hideFlickPreview)(点検 2.2)。
    EXPECT_NE(content.find("FrameLayout"), std::string::npos)
        << "FrameLayout(プレビューを重ねる root)がありません";
    EXPECT_NE(content.find("showFlickPreview"), std::string::npos)
        << "showFlickPreview(プレビューを出す)がありません";
    EXPECT_NE(content.find("hideFlickPreview"), std::string::npos)
        << "hideFlickPreview(プレビューを消す)がありません";
    // 大きさは PreviewMetrics とミニバーの高さを使う。
    for (const char* name : {"PreviewMetrics.KEY_HEIGHT_DP", "PreviewMetrics.CELL_DP",
                             "MINI_BAR_HEIGHT_DP"}) {
        EXPECT_NE(content.find(name), std::string::npos) << name << " を使っていません";
    }
}

TEST(AndroidAppTest, KanadeImeAppliesOpaqueBackgroundAndTextColors) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // キーボード全体の背景と文字色を、SkinTheme と KeyColors の不透明な定数で明示する。
    EXPECT_NE(content.find("SkinTheme.of("), std::string::npos)
        << "SkinTheme.of(…)(テーマの取得)がありません";
    EXPECT_NE(content.find("setTextColor(KeyColors."), std::string::npos)
        << "setTextColor(KeyColors.…)(文字色を KeyColors で付ける)がありません";
    for (const char* name : {"CURSOR", "FOCUSED_SEGMENT", "PREVIEW_TEXT"}) {
        EXPECT_NE(content.find(std::string("KeyColors.") + name), std::string::npos)
            << "KeyColors." << name << " を使っていません";
    }
}

TEST(AndroidAppTest, KanadeImeRepeatsDeleteAndArrowsWhileHeld) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 削除・←・→ の押し続けの繰り返し(postDelayed と KeyRepeat の間隔)。
    EXPECT_NE(content.find("postDelayed"), std::string::npos)
        << "postDelayed(押し続けの繰り返し)がありません";
    EXPECT_NE(content.find("KeyRepeat."), std::string::npos)
        << "KeyRepeat(繰り返しの間隔)を使っていません";
    // 繰り返すのは削除・←・→ の 3 キーだけ(isRepeatKey)。ACTION_DOWN で始め(startRepeat)、
    // ACTION_UP・ACTION_CANCEL で止める(stopRepeat)。この 3 つの名前があること(点検 2.5)。
    EXPECT_NE(content.find("isRepeatKey"), std::string::npos)
        << "isRepeatKey(繰り返すキーの判定)がありません";
    EXPECT_NE(content.find("startRepeat"), std::string::npos)
        << "startRepeat(繰り返しを始める)がありません";
    EXPECT_NE(content.find("stopRepeat"), std::string::npos)
        << "stopRepeat(繰り返しを止める)がありません";
}

TEST(AndroidAppTest, KanadeImeResetsOnlyConfirmedCompositionDrops) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 欄が打ちかけを捨てたかの判定は CompositionTracker に任せる。通知と反映の順番ごとの
    // 正しさは android/test/apk.sh の FlickHarness が確かめる。ここは配線だけを見る。
    // 確定と打ちかけの反映は 1 つにまとめる(確定の直後の通知を取り違えないため)。
    for (const char* name : {"new CompositionTracker", ".applied(", ".onSelection(",
                             "resetSession", "beginBatchEdit", "endBatchEdit"}) {
        EXPECT_NE(content.find(name), std::string::npos) << name << " がありません";
    }
}

TEST(AndroidAppTest, CompositionTrackerAndPreviewMetricsUseNoAndroidApi) {
    for (const char* file : {"android/app/src/dev/kanade/ime/CompositionTracker.java",
                             "android/app/src/dev/kanade/ime/PreviewMetrics.java"}) {
        ASSERT_TRUE(fs::is_regular_file(file)) << file << " がありません";
        const std::string content = ReadTextFile(file);
        EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
            << file << " にパッケージ dev.kanade.ime がありません";
        EXPECT_EQ(content.find("import android"), std::string::npos)
            << file << " が android.* を import しています(PC の Java でテストできません)";
    }
}

// ---------------------------------------------------------------------------
// かなの 12 キーの画面の部品(KeyLayout・FlickGesture・Voicing・InputRules。Android の API を使わない)
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, KeyLayoutSourceExistsAndUsesNoAndroidApi) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/KeyLayout.java"))
        << "android/app/src/dev/kanade/ime/KeyLayout.java がありません";
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KeyLayout.java");
    EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
        << "パッケージ dev.kanade.ime がありません";
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "KeyLayout.java が android.* を import しています(PC の Java でテストできません)";
    EXPECT_NE(content.find("charAt"), std::string::npos)
        << "charAt(キーの文字を引くメソッド)がありません";
    EXPECT_NE(content.find("isPunctuation"), std::string::npos)
        << "isPunctuation(句読点の判定のメソッド)がありません";
    // 11 文字キーの先頭(タップ)の文字。行の並び = あ か さ / た な は / ま や ら / わ 、
    // (「小」キーは文字を出さない専用キーで、KeyLayout の表には無い。並びそのものは apk.sh の FlickHarness が確かめる)。
    for (const char* ch : {"あ", "か", "さ", "た", "な", "は", "ま", "ら", "や", "わ", "、"}) {
        EXPECT_NE(content.find(ch), std::string::npos) << ch << " がありません";
    }
}

TEST(AndroidAppTest, KeyLayoutYandRaRowsFollowTheGridOrder) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KeyLayout.java");
    // KEYS の並びが、画面の配置(GRID の 3 行目 = ま・や・ら)に合うこと。
    // 前の段では KEYS が ら行→や行 の順で、画面の (2 行目, 2 列目) と (2 行目, 3 列目) の
    // 「書いた文字」と「タップで出る文字」が入れ替わっていた。や行を先にする。
    const std::string ya = "{\"や\", \"「\", \"ゆ\", \"」\", \"よ\"}";
    const std::string ra = "{\"ら\", \"り\", \"る\", \"れ\", \"ろ\"}";
    const size_t yaPos = content.find(ya);
    const size_t raPos = content.find(ra);
    EXPECT_NE(yaPos, std::string::npos) << "や行の表がありません";
    EXPECT_NE(raPos, std::string::npos) << "ら行の表がありません";
    if (yaPos != std::string::npos && raPos != std::string::npos) {
        EXPECT_LT(yaPos, raPos)
            << "KEYS の並びが ら行→や行 になっています(や行を先にする)";
    }
}

TEST(AndroidAppTest, FlickGestureSourceExistsAndUsesNoAndroidApi) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/FlickGesture.java"))
        << "android/app/src/dev/kanade/ime/FlickGesture.java がありません";
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/FlickGesture.java");
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "FlickGesture.java が android.* を import しています(PC の Java でテストできません)";
    EXPECT_NE(content.find("direction"), std::string::npos)
        << "direction(指の動きから方向を決めるメソッド)がありません";
}

TEST(AndroidAppTest, InputRulesSourceExistsAndUsesNoAndroidApi) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/InputRules.java"))
        << "android/app/src/dev/kanade/ime/InputRules.java がありません";
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/InputRules.java");
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "InputRules.java が android.* を import しています(PC の Java でテストできません)";
    for (const char* name : {"isPassword", "modeOf", "movedOutsideComposing", "focusedRange"}) {
        EXPECT_NE(content.find(name), std::string::npos) << name << " がありません";
    }
}

TEST(AndroidAppTest, VoicingSourceExistsAndUsesNoAndroidApi) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/Voicing.java"))
        << "android/app/src/dev/kanade/ime/Voicing.java がありません";
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/Voicing.java");
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "Voicing.java が android.* を import しています(PC の Java でテストできません)";
    EXPECT_NE(content.find("next"), std::string::npos)
        << "next(濁点・半濁点・小文字の切り替えのメソッド)がありません";
}

// ---------------------------------------------------------------------------
// KeyColors(画面の色。Android の API を使わない。不透明で選んでいる候補が分かる)
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, KeyColorsSourceExistsAndUsesNoAndroidApi) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/KeyColors.java"))
        << "android/app/src/dev/kanade/ime/KeyColors.java がありません";
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KeyColors.java");
    EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
        << "パッケージ dev.kanade.ime がありません";
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "KeyColors.java が android.* を import しています(PC の Java でテストできません)";
    for (const char* name : {"KEYBOARD_BACKGROUND", "CANDIDATE_BACKGROUND",
                             "CANDIDATE_SELECTED_BACKGROUND", "PREVIEW_BACKGROUND",
                             "KEY_BACKGROUND_PRESSED"}) {
        EXPECT_NE(content.find(name), std::string::npos) << name << " がありません";
    }
}

TEST(AndroidAppTest, KeyColorsAreOpaque) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KeyColors.java");
    // 色の定数はすべて 0xFF 始まり(不透明)。アルファが 0xFF でないと後ろのアプリが透ける。
    std::istringstream lines(content);
    std::string line;
    bool sawAny = false;
    while (std::getline(lines, line)) {
        if (line.find("public static final int") == std::string::npos) {
            continue;
        }
        const size_t hex = line.find("0x");
        if (hex == std::string::npos) {
            continue;
        }
        sawAny = true;
        EXPECT_EQ(line.substr(hex, 4), "0xFF")
            << "色が不透明(0xFF 始まり)ではありません: " << line;
    }
    EXPECT_TRUE(sawAny) << "色の定数が 1 つも見つかりませんでした";
    // 選んでいる候補の背景が、選んでいない候補の背景と違う(選んでいることが分かる)。
    const auto valueLine = [&](const std::string& name) -> std::string {
        const std::string marker = name + " = 0x";
        const size_t p = content.find(marker);
        if (p == std::string::npos) {
            return {};
        }
        size_t q = content.find('\n', p);
        if (q == std::string::npos) {
            q = content.size();
        }
        return content.substr(p, q - p);
    };
    const std::string selected = valueLine("CANDIDATE_SELECTED_BACKGROUND");
    const std::string unselected = valueLine("CANDIDATE_BACKGROUND");
    EXPECT_FALSE(selected.empty()) << "CANDIDATE_SELECTED_BACKGROUND がありません";
    EXPECT_FALSE(unselected.empty()) << "CANDIDATE_BACKGROUND がありません";
    EXPECT_NE(selected, unselected)
        << "選んでいる候補の背景が、選んでいない候補と同じです(区別が付きません)";
}

// ---------------------------------------------------------------------------
// KeyRepeat(削除・←・→ の押し続けの繰り返しの間隔。Android の API を使わない)
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, KeyRepeatSourceExistsAndUsesNoAndroidApi) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/KeyRepeat.java"))
        << "android/app/src/dev/kanade/ime/KeyRepeat.java がありません";
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KeyRepeat.java");
    EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
        << "パッケージ dev.kanade.ime がありません";
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "KeyRepeat.java が android.* を import しています(PC の Java でテストできません)";
    for (const char* name : {"INITIAL_DELAY_MS", "REPEAT_INTERVAL_MS", "delayBeforeNext"}) {
        EXPECT_NE(content.find(name), std::string::npos) << name << " がありません";
    }
}

// ---------------------------------------------------------------------------
// keyKind の値が include/KeyDispatch.h の enum class KeyKind の並びと合うこと
// ---------------------------------------------------------------------------

namespace {

// KeyDispatch.h の「enum class KeyKind { ... };」から、名前を並び順で取り出す。
std::vector<std::string> KeyKindNames() {
    const std::string content = ReadTextFile("include/KeyDispatch.h");
    const std::string marker = "enum class KeyKind {";
    const size_t start = content.find(marker);
    if (start == std::string::npos) {
        return {};
    }
    const size_t end = content.find("};", start);
    if (end == std::string::npos) {
        return {};
    }
    std::string block = content.substr(start + marker.size(), end - (start + marker.size()));
    // 「//」コメントを除く(「// 1〜9、0(テンキーを含む)」などの説明に "," が無くても安全にするため)。
    std::string cleaned;
    for (size_t i = 0; i < block.size(); ++i) {
        if (block[i] == '/' && i + 1 < block.size() && block[i + 1] == '/') {
            while (i < block.size() && block[i] != '\n') {
                ++i;
            }
            continue;
        }
        cleaned += block[i];
    }
    std::vector<std::string> names;
    size_t pos = 0;
    while (true) {
        const size_t comma = cleaned.find(',', pos);
        const std::string token =
            (comma == std::string::npos) ? cleaned.substr(pos) : cleaned.substr(pos, comma - pos);
        const size_t a = token.find_first_not_of(" \t\r\n");
        const size_t b = token.find_last_not_of(" \t\r\n");
        if (a != std::string::npos && b != std::string::npos) {
            names.push_back(token.substr(a, b - a + 1));
        }
        if (comma == std::string::npos) {
            break;
        }
        pos = comma + 1;
    }
    return names;
}

std::string ToUpper(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

}  // namespace

TEST(AndroidAppTest, KeyKindConstantsMatchKeyDispatchOrder) {
    const std::string jni = ReadTextFile("android/app/src/dev/kanade/ime/KanadeJni.java");
    const std::vector<std::string> names = KeyKindNames();
    ASSERT_FALSE(names.empty()) << "include/KeyDispatch.h の enum class KeyKind を読めませんでした";
    for (size_t i = 0; i < names.size(); ++i) {
        const std::string constant = "KEY_" + ToUpper(names[i]) + " = " + std::to_string(i);
        EXPECT_NE(jni.find(constant), std::string::npos)
            << "KanadeJni.java に「" << constant << "」がありません(KeyDispatch.h の "
            << i << " 番目の " << names[i] << ")";
    }
}

// ---------------------------------------------------------------------------
// 英字の入力(工程 01 設計)。かなと英字の表・配置と、大文字と小文字の切り替えは、
// Android の API を使わないクラス(KeyLayout・LetterCase)に置いて PC の Java でテストする。
// ここ(L1)では Java のソースをテキストとして読んで、設計どおりかを確かめる。
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, LetterCaseSourceExistsAndUsesNoAndroidApi) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/LetterCase.java"))
        << "android/app/src/dev/kanade/ime/LetterCase.java がありません";
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/LetterCase.java");
    EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
        << "パッケージ dev.kanade.ime がありません";
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "LetterCase.java が android.* を import しています(PC の Java でテストできません)";
    EXPECT_NE(content.find("toggleChar"), std::string::npos)
        << "toggleChar(大文字と小文字の切り替え)がありません";
}

TEST(AndroidAppTest, KeyLayoutHasEnglishTableAndMode) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KeyLayout.java");
    // モードの定数と、英字の表(EN_KEYS)。
    EXPECT_NE(content.find("KANA"), std::string::npos)
        << "KANA(かなのモード)がありません";
    EXPECT_NE(content.find("EN_KEYS"), std::string::npos)
        << "EN_KEYS(英字の表)がありません";
    // 英字の表の行(かなの KEYS と同じ行番号。並びはタップ・左・上・右・下。無い方向は null)。
    // 実際の並びは android/test/apk.sh の FlickHarness が確かめる。ここは行の形だけを見る。
    for (const char* row : {
             "{\"a\", \"b\", \"c\", null, null}",
             "{\"d\", \"e\", \"f\", null, null}",
             "{\"g\", \"h\", \"i\", null, null}",
             "{\"j\", \"k\", \"l\", null, null}",
             "{\"m\", \"n\", \"o\", null, null}",
             "{\"p\", \"q\", \"r\", \"s\", null}",
             "{\"t\", \"u\", \"v\", null, null}",
             "{\"w\", \"x\", \"y\", \"z\", null}",
             "{\"'\", \"-\", null, null, null}",
             "{\".\", \",\", \"?\", \"!\", null}"}) {
        EXPECT_NE(content.find(row), std::string::npos)
            << "英字の表の行がありません: " << row;
    }
    // モード付きの charAt / gridLabel(かなと英字を切り替えて引く)。
    EXPECT_NE(content.find("charAt(int mode"), std::string::npos)
        << "charAt(int mode, ...)(モード付きの文字)がありません";
    EXPECT_NE(content.find("gridLabel(int mode"), std::string::npos)
        << "gridLabel(int mode, ...)(モード付きのラベル)がありません";
    // 切り替えキーの表示(かなのモードでは「ABC」)。
    EXPECT_NE(content.find("\"ABC\""), std::string::npos)
        << "切り替えキーの表示「ABC」がありません";
}

TEST(AndroidAppTest, KanadeImeCommitsEnglishAndTogglesCase) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // かなと英字のモードを KeyLayout の定数で使い分ける。
    EXPECT_NE(content.find("KeyLayout.EN"), std::string::npos)
        << "KeyLayout.EN(英字のモード)を使っていません";
    EXPECT_NE(content.find("KeyLayout.KANA"), std::string::npos)
        << "KeyLayout.KANA(かなのモード)を使っていません";
    // 大文字と小文字の切り替え(a⇄A)。未確定英字バッファの末尾 1 文字を切り替える。
    EXPECT_NE(content.find("enComposing"), std::string::npos)
        << "enComposing(英字未確定バッファ)がありません";
    EXPECT_NE(content.find("LetterCase.toggleChar"), std::string::npos)
        << "LetterCase.toggleChar(大小の切り替え)を使っていません";
    // 英字のモードの機能キーは、ラベルでなく位置で決める(「space」が Enter にならないよう)。
    // 位置で決める KeyLayout.functionKeyKind を使い、ラベル渡しの古い形は残さない(点検 2.12・3.8)。
    EXPECT_NE(content.find("KeyLayout.functionKeyKind"), std::string::npos)
        << "KeyLayout.functionKeyKind(位置で決める機能キーの種類)を使っていません";
    EXPECT_EQ(content.find("functionKeyKind(String label)"), std::string::npos)
        << "ラベル渡しの古い functionKeyKind(String label) が残っています(位置で決める形に置き換える)";
    // 切り替えキー(3,0)と a⇄A(3,1)の配線。機能キー・「小」より先に判定して、
    // それぞれ onModeSwitchKey・onCaseToggle に送る(点検 1.5・3.5・3.8)。
    EXPECT_NE(content.find("isModeSwitchKey"), std::string::npos)
        << "isModeSwitchKey(切り替えキーの判定)を使っていません";
    EXPECT_NE(content.find("onModeSwitchKey"), std::string::npos)
        << "onModeSwitchKey(切り替えキーの処理)がありません";
    EXPECT_NE(content.find("isCaseKey"), std::string::npos)
        << "isCaseKey(a⇄A の位置の判定)を使っていません";
    EXPECT_NE(content.find("onCaseToggle"), std::string::npos)
        << "onCaseToggle(a⇄A の処理)がありません";
    // かなのモードの「小」(濁点)をそのまま保つ(英字の段で変えない。点検 2.13・3.9)。
    EXPECT_NE(content.find("onVoicingKey"), std::string::npos)
        << "onVoicingKey(かなの「小」の濁点)がありません";
    EXPECT_NE(content.find("Voicing.nextCharBeforeCursor"), std::string::npos)
        << "Voicing.nextCharBeforeCursor(かなの「小」の濁点)を使っていません";
}

// ---------------------------------------------------------------------------
// 数字と記号の入力(工程 01 設計)。かな・英字・数字の 3 モードと、数字と記号の表・配置。
// 表は Android の API を使わないクラス(KeyLayout)に置いて PC の Java でテストする。
// ここ(L1)では Java のソースをテキストとして読んで、設計どおりかを確かめる。
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, KeyLayoutHasNumberTableAndMode) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KeyLayout.java");
    // 数字のモードの定数。かな・英字の 0/1 は変えず、2 を足す。
    EXPECT_NE(content.find("NUM = 2"), std::string::npos)
        << "NUM = 2(数字のモードの定数)がありません";
    // 数字と記号の表と、数字のモードの画面。
    EXPECT_NE(content.find("NUM_KEYS"), std::string::npos)
        << "NUM_KEYS(数字と記号の表)がありません";
    EXPECT_NE(content.find("GRID_NUM"), std::string::npos)
        << "GRID_NUM(数字のモードの画面)がありません";
    // 数字の表の行(タップ・左・上・右・下)。実際の並びは android/test/apk.sh の
    // FlickHarness が確かめる。ここは行の形だけを見る。
    for (const char* row : {
             "{\"1\", \"@\", \"#\", \"/\", \"_\"}",
             "{\"2\", \"\\\"\", \"$\", \"¥\", \"\\\\\"},",
             "{\"3\", \"%\", \"&\", \"*\", \"+\"}",
             "{\"4\", \"=\", \"<\", \">\", \"^\"}",
             "{\"5\", \"[\", \"]\", \"{\", \"}\"}",
             "{\"6\", \"(\", \")\", \":\", \";\"}",
             "{\"7\", \"|\", \"~\", \"`\", \"'\"}",
             "{\"8\", null, null, null, null}",
             "{\"9\", null, null, null, null}",
             "{\"0\", null, null, null, null}",
             "{\".\", \",\", \"-\", \"?\", \"!\"}"}) {
        EXPECT_NE(content.find(row), std::string::npos)
            << "数字の表の行がありません: " << row;
    }
    // 切り替えキーの表示。かな・英字では「123」(押すと数字へ)。
    EXPECT_NE(content.find("\"123\""), std::string::npos)
        << "切り替えキーの表示「123」(かな・英字で数字へ)がありません";
    // 数字の切り替えキーの位置(左の列の上から 3 番目 = 3 行目 0 列)。
    EXPECT_NE(content.find("isNumberSwitchKey"), std::string::npos)
        << "isNumberSwitchKey(数字の切り替えキーの位置)がありません";
}

TEST(AndroidAppTest, KanadeImeCommitsNumbersAndSymbols) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 数字のモードを KeyLayout の定数で使い分ける。
    EXPECT_NE(content.find("KeyLayout.NUM"), std::string::npos)
        << "KeyLayout.NUM(数字のモード)を使っていません";
    // 数字の切り替えキー(3 行目 0 列)の判定と処理。
    EXPECT_NE(content.find("isNumberSwitchKey"), std::string::npos)
        << "isNumberSwitchKey(数字の切り替えキーの判定)を使っていません";
    EXPECT_NE(content.find("onNumberSwitchKey"), std::string::npos)
        << "onNumberSwitchKey(数字の切り替えキーの処理)がありません";
    // 切り替える前に、かなの打ちかけ・候補を確定する(確定のキーと同じ内容)。
    EXPECT_NE(content.find("confirmKanaBeforeSwitching"), std::string::npos)
        << "confirmKanaBeforeSwitching(切り替える前の確定)がありません";
    // 数字と記号も英字と同じ道(postToField → commitText)で、そのまま入力欄へ確定する
    // (下線・変換・候補・学習は無い)。commitText は英字の段で既に見ているが、数字のモードでも
    // 同じ道を通ることを、ここでも見る。postToField は確定との順番を保つ同じ列の入口(点検 [C])。
    EXPECT_NE(content.find("commitText"), std::string::npos)
        << "commitText(数字と記号の確定)がありません";
    EXPECT_NE(content.find("postToField"), std::string::npos)
        << "postToField(数字と記号を欄へ確定する道)がありません";
    // 英字の commitEnglish を commitDirect に改称する(数字・記号も通すため)。改称し忘れると、
    // 英字の commitEnglish が残ってしまう(点検 [D])。
    EXPECT_NE(content.find("commitDirect"), std::string::npos)
        << "commitDirect(英字・数字・記号の確定。旧 commitEnglish)がありません";
    EXPECT_EQ(content.find("commitEnglish"), std::string::npos)
        << "commitEnglish が残っています(commitDirect に改称する)";
    // 空白も commitDirect を通る(半角 1 つ。英字・数字のモードとも)(点検 [E])。
    EXPECT_NE(content.find("commitDirect(\" \")"), std::string::npos)
        << "commitDirect(\" \")(半角の空白の確定)がありません";
    // かなと英字のモードの動きは変えない(英字の大小の切り替えも残る)。
    EXPECT_NE(content.find("onCaseToggle"), std::string::npos)
        << "onCaseToggle(英字の大小の切り替え)がありません";
}

TEST(AndroidAppTest, KanadeImeLeavesSmallKeyEmptyInNumberMode) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 数字のモードの「小」の位置(4 行 1 列)を空きにするため、fillKeyRows の「空き(ラベルが空)」の
    // 判定を isCaseKey より先に置く。順が逆だと、ラベルが空でも isCaseKey に掛かって
    // 「英字でなければ濁点(onVoicingKey)」になり、数字のモードの「小」が濁点のキーになる(点検 [B])。
    const size_t emptyPos = content.find("label.isEmpty()");
    const size_t casePos = content.find("KeyLayout.isCaseKey");
    ASSERT_NE(emptyPos, std::string::npos)
        << "空きの判定(label.isEmpty())がありません";
    ASSERT_NE(casePos, std::string::npos)
        << "isCaseKey の判定(KeyLayout.isCaseKey)がありません";
    EXPECT_LT(emptyPos, casePos)
        << "空きの判定が isCaseKey より後です(数字のモードの「小」が濁点のキーになる)";
}

// ---------------------------------------------------------------------------
// サジェスト・触覚・ナビゲーションバー・右下のキー・最初のモード(工程 01 設計)。
// 判定は Android の API を使わないクラス(EditorAction・NavigationAppearance・InputRules)に置き、
// 実際の期待値は android/test/apk.sh の FlickHarness が確かめる。ここ(L1)では Java のソースを
// テキストとして読んで、配線と存在を確かめる。
// ---------------------------------------------------------------------------

TEST(AndroidAppTest, KeyLayoutShowsTheVoicingKeyLabel) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KeyLayout.java");
    // かなの「小」キーの表示を「゛゜小」(濁点・半濁点・小文字を切り替えると分かる表示)にする。
    // 動き(onVoicingKey)は変えない。
    EXPECT_NE(content.find("゛゜小"), std::string::npos)
        << "「小」キーの表示「゛゜小」がありません";
}

TEST(AndroidAppTest, EditorActionSourceExistsAndUsesNoAndroidApi) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/EditorAction.java"))
        << "android/app/src/dev/kanade/ime/EditorAction.java がありません";
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/EditorAction.java");
    EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
        << "パッケージ dev.kanade.ime がありません";
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "EditorAction.java が android.* を import しています(PC の Java でテストできません)";
    EXPECT_NE(content.find("actionLabel"), std::string::npos)
        << "actionLabel(右下のキーのラベル)がありません";
    EXPECT_NE(content.find("editorAction"), std::string::npos)
        << "editorAction(右下のキーの動作)がありません";
}

TEST(AndroidAppTest, NavigationAppearanceSourceExistsAndUsesNoAndroidApi) {
    ASSERT_TRUE(fs::is_regular_file("android/app/src/dev/kanade/ime/NavigationAppearance.java"))
        << "android/app/src/dev/kanade/ime/NavigationAppearance.java がありません";
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/NavigationAppearance.java");
    EXPECT_NE(content.find("package dev.kanade.ime"), std::string::npos)
        << "パッケージ dev.kanade.ime がありません";
    EXPECT_EQ(content.find("import android"), std::string::npos)
        << "NavigationAppearance.java が android.* を import しています(PC の Java でテストできません)";
    EXPECT_NE(content.find("modeFor"), std::string::npos)
        << "modeFor(API による指定の分岐)がありません";
    EXPECT_NE(content.find("canTintBar"), std::string::npos)
        << "canTintBar(setNavigationBarColor が効くか)がありません";
}

TEST(AndroidAppTest, InputRulesHasSensitiveAndInitialMode) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/InputRules.java");
    EXPECT_NE(content.find("isSensitive"), std::string::npos)
        << "isSensitive(パスワード・秘匿の判定)がありません";
    EXPECT_NE(content.find("initialMode"), std::string::npos)
        << "initialMode(入力欄に合わせた最初のモード)がありません";
}

TEST(AndroidAppTest, KanadeImeShowsSuggestionsAndCommitsOnTap) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // サジェストの帯は、変換の候補の帯(candidatePanel)とは別の帯(suggestPanel)にする。
    EXPECT_NE(content.find("suggestPanel"), std::string::npos)
        << "suggestPanel(サジェストの帯)がありません";
    EXPECT_NE(content.find("onSuggestionTap"), std::string::npos)
        << "onSuggestionTap(サジェストのタップ)がありません";
    EXPECT_NE(content.find("updateSuggestions"), std::string::npos)
        << "updateSuggestions(サジェストの帯の更新)がありません";
    // タップで確定する新しい native。
    EXPECT_NE(content.find("nativeSelectSuggestion"), std::string::npos)
        << "nativeSelectSuggestion(タップで確定する)を呼んでいません";
    // 変換の候補の帯(candidatePanel)とサジェストの帯(suggestPanel)が同時に出ないよう、
    // applyOutput が updateCandidates と updateSuggestions の両方を呼ぶ(点検 C3)。
    const std::string apply = Between(content, "private void applyOutput", "private void updateCandidates");
    EXPECT_NE(apply.find("updateSuggestions"), std::string::npos)
        << "applyOutput が updateSuggestions を呼んでいません(2つの帯の排他)";
    EXPECT_NE(apply.find("updateCandidates"), std::string::npos)
        << "applyOutput が updateCandidates を呼んでいません";
}

TEST(AndroidAppTest, KanadeImeGivesHapticFeedback) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // キーを押したときに触覚(権限は足さない。端末の設定に従う)。
    EXPECT_NE(content.find("performHapticFeedback"), std::string::npos)
        << "performHapticFeedback(触覚)がありません";
    EXPECT_NE(content.find("HapticFeedbackConstants.KEYBOARD_TAP"), std::string::npos)
        << "HapticFeedbackConstants.KEYBOARD_TAP がありません";
    // 文字のキー(makeCharacterButton の ACTION_DOWN)と、機能キーの両方に配線されていること。
    // 1 か所だけ(たとえば onFunctionKey の中だけ)だと、文字のキーが振動しない(点検 C1)。
    EXPECT_GE(CountOccurrences(content, "performHapticFeedback"), 2)
        << "performHapticFeedback が 1 か所だけです(文字キーと機能キーの両方に必要)";
}

TEST(AndroidAppTest, KanadeImeMakesTheNavigationBarMarksDark) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 明るい背景に濃い印(ライトのナビゲーションバー)。API 29 以下と 30 以上の2通り。
    EXPECT_NE(content.find("setSystemBarsAppearance"), std::string::npos)
        << "setSystemBarsAppearance(API 30 以上の指定)がありません";
    EXPECT_NE(content.find("APPEARANCE_LIGHT_NAVIGATION_BARS"), std::string::npos)
        << "APPEARANCE_LIGHT_NAVIGATION_BARS がありません";
    EXPECT_NE(content.find("SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR"), std::string::npos)
        << "SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR(API 26〜29 の指定)がありません";
    EXPECT_NE(content.find("setNavigationBarColor"), std::string::npos)
        << "setNavigationBarColor(API 34 以下の帯の色)がありません";
    EXPECT_NE(content.find("NavigationAppearance."), std::string::npos)
        << "NavigationAppearance(判定クラス)を使っていません";
}

TEST(AndroidAppTest, KanadeImePerformsTheEditorAction) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 右下のキーを、入力欄の指定(EditorInfo.imeOptions)に合わせて変える。
    EXPECT_NE(content.find("imeOptions"), std::string::npos)
        << "imeOptions(入力欄の指定)を読んでいません";
    EXPECT_NE(content.find("performEditorAction"), std::string::npos)
        << "performEditorAction(検索・送信などの動作)がありません";
    EXPECT_NE(content.find("EditorAction."), std::string::npos)
        << "EditorAction(判定クラス)を使っていません";
}

TEST(AndroidAppTest, KanadeImeStartsInTheFieldMode) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 入力欄に合わせた最初のモード(数字・電話=数字、メール・URL・パスワード=英字、普通=最後に選んだモード)。
    EXPECT_NE(content.find("InputRules.initialMode"), std::string::npos)
        << "InputRules.initialMode(最初のモード)を使っていません";
    EXPECT_NE(content.find("InputRules.isSensitive"), std::string::npos)
        << "InputRules.isSensitive(秘匿の判定)を使っていません";
    EXPECT_NE(content.find("lastUserMode"), std::string::npos)
        << "lastUserMode(最後に自分で選んだモード)がありません";
    // 最初のモードと秘匿の判定は、onCreate で 1 回ではなく、onStartInput(欄が変わるたび)で
    // 同じ attribute から求める。onStartInput の本文の範囲を見る(点検 C9)。
    const std::string body = Between(content, "onStartInput", "onFinishInput");
    EXPECT_NE(body.find("InputRules.initialMode"), std::string::npos)
        << "onStartInput が InputRules.initialMode を呼んでいません";
    EXPECT_NE(body.find("InputRules.isSensitive"), std::string::npos)
        << "onStartInput が InputRules.isSensitive を呼んでいません";
    EXPECT_NE(body.find("attribute.inputType"), std::string::npos)
        << "onStartInput が attribute.inputType を読んでいません";
    EXPECT_NE(body.find("attribute.imeOptions"), std::string::npos)
        << "onStartInput が attribute.imeOptions を読んでいません";
}

TEST(AndroidAppTest, KanadeImeDoesNotSwapTheInputView) {
    const std::string content =
        ReadTextFile("android/app/src/dev/kanade/ime/KanadeIme.java");
    // 辞書の読み込み後に setInputView で画面を差し替えると、下の帯のインセットのリスナーが
    // 再適用されず、キーが帯の下に潜る(Pixel 6)。差し替えをやめ、同じ root の中で読み込み表示を
    // キー行に入れ替える。
    EXPECT_EQ(content.find("setInputView"), std::string::npos)
        << "setInputView が残っています(差し替えをやめる)";
    // setInputView の不在だけでは足りない。onCreateInputView が最初から buildKeyboard() を
    // 返し、読み込み中は buildKeyboard の中でキー行の場所に表示する(点検 C7)。
    const size_t pos = content.find("onCreateInputView");
    if (pos != std::string::npos) {
        const std::string body = content.substr(pos, 150);
        EXPECT_NE(body.find("buildKeyboard"), std::string::npos)
            << "onCreateInputView が buildKeyboard を返していません";
        EXPECT_EQ(body.find("messageView"), std::string::npos)
            << "onCreateInputView が messageView を直接返しています(キー行の中で表示する)";
    } else {
        FAIL() << "onCreateInputView がありません";
    }
}
