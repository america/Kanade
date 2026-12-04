// Android の JNI セッションの受け入れテスト: JNI ブリッジのメソッドの登録と、例外の扱い。
// android/jni/kanade_jni.cpp の「中身」をテキストとして
// 読んで、nativeReset・nativeSetSensitive・nativeProcessKey の宣言と RegisterNatives のシグネチャを
// 確かめる。実装はビルドしない(test/AndroidBuild_test.cpp と同じ方針)。
// 注意: 相対パスは、リポジトリの根をカレントディレクトリにして実行することを前提とする
// (test/AndroidBuild_test.cpp と同じ)。

#include <gtest/gtest.h>

#include <fstream>
#include <sstream>
#include <string>

namespace {

std::string ReadTextFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

// needle が text の中に現れる回数(重なりは数えない)。
size_t CountOccurrences(const std::string& text, const std::string& needle) {
    size_t count = 0;
    size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

}  // namespace

TEST(KanadeJniTest, JniSourceExists) {
    std::ifstream in("android/jni/kanade_jni.cpp", std::ios::binary);
    EXPECT_TRUE(in.good()) << "android/jni/kanade_jni.cpp がありません";
}

TEST(KanadeJniTest, DeclaresReset) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    // 名前とシグネチャが、同じ JNINativeMethod の項に隣り合って書かれていること(組を確かめる)。
    // 名前だけ・シグネチャだけの検査では、nativeReset に (Z)V を付けても通ってしまう。
    EXPECT_NE(content.find("{\"nativeReset\", \"()V\""), std::string::npos)
        << "nativeReset の登録(名前と ()V の組)がありません";
}

TEST(KanadeJniTest, DeclaresSetSensitive) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    EXPECT_NE(content.find("{\"nativeSetSensitive\", \"(Z)V\""), std::string::npos)
        << "nativeSetSensitive の登録(名前と (Z)V の組)がありません";
}

TEST(KanadeJniTest, DeclaresProcessKeyWithTheOutputClass) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    // 1 キー = 1 呼び出し。結果は dev.kanade.ime.KanadeOutput(Java 側のクラス)で返す。
    EXPECT_NE(content.find("{\"nativeProcessKey\", \"(ILjava/lang/String;IZ)Ldev/kanade/ime/KanadeOutput;\""),
              std::string::npos)
        << "nativeProcessKey の登録(名前とシグネチャの組)が違います";
    EXPECT_NE(content.find("dev/kanade/ime/KanadeOutput"), std::string::npos)
        << "結果のクラス dev/kanade/ime/KanadeOutput がありません";
}

TEST(KanadeJniTest, DeclaresSelectSuggestion) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    // サジェストのタップで確定する native。index を受け取り、KanadeOutput を返す。
    EXPECT_NE(content.find("{\"nativeSelectSuggestion\", \"(I)Ldev/kanade/ime/KanadeOutput;\""),
              std::string::npos)
        << "nativeSelectSuggestion の登録(名前と (I)Ldev/kanade/ime/KanadeOutput; の組)がありません";
}

// 辞書・変換の例外が JNI 境界を越えないように、nativeProcessKey は try/catch で受ける。
// Initialize にも catch(std::exception) があるので、1 回だけでは nativeProcessKey に
// try/catch が無くても通ってしまう。2 か所以上(Initialize + nativeProcessKey)を数える。
TEST(KanadeJniTest, ProcessKeyCatchesExceptions) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    EXPECT_GE(CountOccurrences(content, "std::exception"), 2u)
        << "nativeProcessKey が例外(std::exception)を受けていません";
}

// Mozc のデータを読み込めなかったとき、理由を logcat に出す。mozcData が nullptr でも
// 最小エンジンとして動くが、その理由は LogError に渡す。メッセージの文字列があるかだけでなく、
// 「LogError("…", engine->mozcError)」の組(理由を引数に渡す)と、「engine->mozcData == nullptr &&
// !engine->mozcError.empty()」の条件の中に書かれていることを見る(mozcError という名前があるかだけ
// だと、宣言だけで通ってしまう。また LogError の引数に渡していない誤実装も検出できない)。
TEST(KanadeJniTest, LogsTheMozcDataFailure) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    EXPECT_NE(content.find("LogError(\"Mozc のデータを読み込めない\", engine->mozcError)"),
              std::string::npos)
        << "Mozc の読み込みに失敗したときの LogError(メッセージと理由 engine->mozcError の組)がありません";
    EXPECT_NE(content.find("engine->mozcData == nullptr && !engine->mozcError.empty()"),
              std::string::npos)
        << "mozcData が nullptr のときだけ出す条件がありません";
}
