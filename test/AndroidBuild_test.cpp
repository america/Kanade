// Android クロスコンパイルの受け入れテスト。
// android/CMakeLists.txt と JNI ブリッジの骨格が、決めた形のとおりかを確かめる。
// 検査は android/ 側のファイルの「中身」を読むだけで、実装をビルドしない。
// トップレベルと fcitx5 のビルドが android/ を巻き込まないことも確かめる。
//
// 注意: 相対パスは、リポジトリの根をカレントディレクトリにして実行することを前提とする
// (DataPath_test.cpp と同じ。build.sh が ./build/test/runTests を根から呼ぶ)。

#include <gtest/gtest.h>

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

// libkanade.so に入れるコアのソース。
const char* const kCoreSources[] = {
    "Dictionary.cpp",
    "ConversionEngine.cpp",
    "LearningStore.cpp",
    "RomajiConverter.cpp",
    "KeyDispatch.cpp",
    "CandidateBuilder.cpp",
    "Okurigana.cpp",
    "MozcData.cpp",
    "SentenceConverter.cpp",
    "BoundaryRules.cpp",
    "ConversionSession.cpp",
    "SegmentedConverter.cpp",
    "Composition.cpp",
    "Suggester.cpp",
    "CandidatePager.cpp",
    "KanadeSession.cpp",
};

}  // namespace

// ---------------------------------------------------------------------------
// android/CMakeLists.txt が、独立したプロジェクトであること
// ---------------------------------------------------------------------------

TEST(AndroidBuildConfigTest, AndroidCMakeListsExists) {
    ASSERT_TRUE(fs::is_regular_file("android/CMakeLists.txt"))
        << "android/CMakeLists.txt がありません";
}

TEST(AndroidBuildConfigTest, IsStandaloneProject) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    EXPECT_NE(content.find("cmake_minimum_required"), std::string::npos)
        << "cmake_minimum_required がありません";
    // target_link_options は CMake 3.13 から。3.10 では構成できない。
    EXPECT_NE(content.find("VERSION 3.13"), std::string::npos)
        << "cmake_minimum_required は VERSION 3.13 以上にしてください"
        << "(target_link_options が 3.13 からしか無いため)";
    EXPECT_NE(content.find("project("), std::string::npos)
        << "project() がありません(独立した CMake プロジェクトであること)";
}

TEST(AndroidBuildConfigTest, SetsAndroidPlatformDefault) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    // NDK ツールチェーンは無指定だと ABI の下限(arm64-v8a は 21)に落とすので、
    // 既定を android-24 にする。呼び出し側で上書きできるよう CACHE にする。
    EXPECT_NE(content.find("ANDROID_PLATFORM"), std::string::npos)
        << "ANDROID_PLATFORM の既定がありません";
    EXPECT_NE(content.find("android-24"), std::string::npos)
        << "API レベルの既定 android-24 がありません";
}

TEST(AndroidBuildConfigTest, UsesCxx17) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    EXPECT_NE(content.find("CXX_STANDARD 17"), std::string::npos)
        << "C++17 の指定(CMAKE_CXX_STANDARD 17)がありません";
}

TEST(AndroidBuildConfigTest, ListsAllCoreSources) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    for (const char* name : kCoreSources) {
        // ソースは ../src/X.cpp の形で並べる。src/X.cpp だけの部分一致だと、コメントや
        // CMAKE_CURRENT_LIST_DIR 経由でも通ってしまうので、形を限定する。
        EXPECT_NE(content.find(std::string("../src/") + name), std::string::npos)
            << "コアのソース ../src/" << name
            << " が android/CMakeLists.txt にありません";
    }
}

TEST(AndroidBuildConfigTest, ExcludesCliMain) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    // CLI の入り口 src/main.cpp を .so に入れてはいけない。並べる形(../src/main.cpp)で
    // 現れないことを見る(コメントで src/main.cpp に言及するのは許す)。
    EXPECT_EQ(content.find("../src/main.cpp"), std::string::npos)
        << "CLI の入り口 ../src/main.cpp を Android の .so に入れてはいけません";
}

TEST(AndroidBuildConfigTest, BuildsSharedLibraryNamedKanade) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    EXPECT_NE(content.find("add_library(kanade"), std::string::npos)
        << "ターゲット名 kanade の add_library がありません";
    EXPECT_NE(content.find("SHARED"), std::string::npos)
        << "共有ライブラリ(SHARED)でありません";
    // libkanade.so にするため、PREFIX を空にしてはいけない(fcitx5 は kanade.so にするため
    // set_target_properties(kanade PROPERTIES PREFIX "") を付けているが、Android では付けない)。
    // 「PREFIX ""」の空文字設定が無いことを見る(「PREFIX を触らない」というコメントは許す)。
    EXPECT_EQ(content.find("PREFIX \"\""), std::string::npos)
        << "PREFIX を空にしてはいけません(libkanade.so にするため)";
}

TEST(AndroidBuildConfigTest, OptimizesWithO2) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    // 実機の最適化(文の変換のデータ読み込みが、最適化なしでは約5秒かかる)。
    EXPECT_NE(content.find("target_compile_options(kanade"), std::string::npos)
        << "target_compile_options がありません";
    EXPECT_NE(content.find("-O2"), std::string::npos)
        << "-O2 の指定がありません";
}

TEST(AndroidBuildConfigTest, LinksLogForJniLogging) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    // JNI のエラーを logcat に出すため、liblog をリンクする(target_link_libraries(kanade log))。
    // 「log」の 3 文字だけだと、どこか別の場所に log と書くだけで通ってしまうので、リンク文を検査する。
    EXPECT_NE(content.find("target_link_libraries(kanade log)"), std::string::npos)
        << "liblog へのリンク(target_link_libraries(kanade log))がありません";
}

TEST(AndroidBuildConfigTest, SetsSixteenKbPageSize) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    // 16KB ページ(-Wl,-z,max-page-size=16384)。リンクのオプションなので target_link_options に書く
    // (target_compile_options に書くと、コンパイルの段に渡って意図どおり効かない)。
    EXPECT_NE(content.find("target_link_options"), std::string::npos)
        << "target_link_options がありません(16KB ページはリンクのオプション)";
    EXPECT_NE(content.find("max-page-size=16384"), std::string::npos)
        << "16KB ページ(-Wl,-z,max-page-size=16384)が指定されていません";
}

TEST(AndroidBuildConfigTest, CompilesJniBridge) {
    const std::string content = ReadTextFile("android/CMakeLists.txt");
    EXPECT_NE(content.find("kanade_jni.cpp"), std::string::npos)
        << "JNI ブリッジ jni/kanade_jni.cpp がビルド対象に入っていません";
}

// ---------------------------------------------------------------------------
// JNI ブリッジの骨格の確認
// ---------------------------------------------------------------------------

TEST(AndroidJniBridgeTest, JniSourceExists) {
    ASSERT_TRUE(fs::is_regular_file("android/jni/kanade_jni.cpp"))
        << "android/jni/kanade_jni.cpp がありません";
}

TEST(AndroidJniBridgeTest, IncludesJniHeader) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    EXPECT_NE(content.find("#include <jni.h>"), std::string::npos)
        << "#include <jni.h> がありません";
    // RegisterNatives に std::size を使う(Mozc の mozcjni.cc:199 と同じ)。<iterator> が要る。
    EXPECT_NE(content.find("std::size"), std::string::npos)
        << "RegisterNatives に渡す std::size(と #include <iterator>)がありません";
}

TEST(AndroidJniBridgeTest, RegistersNativesInOnLoad) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    EXPECT_NE(content.find("JNI_OnLoad"), std::string::npos)
        << "JNI_OnLoad がありません";
    // C のシンボル名で引かれるので、extern "C" が無いと C++ のマングリング名になり、呼ばれない。
    EXPECT_NE(content.find("extern \"C\""), std::string::npos)
        << "JNI_OnLoad を extern \"C\" で囲んでいません";
    EXPECT_NE(content.find("RegisterNatives"), std::string::npos)
        << "RegisterNatives がありません";
    // 成功時の戻り値。
    EXPECT_NE(content.find("JNI_VERSION_1_6"), std::string::npos)
        << "JNI_OnLoad が JNI_VERSION_1_6 を返していません";
    // 登録先のクラス名(この文字列だけが Java 側のクラス名に依存する)。
    EXPECT_NE(content.find("dev/kanade/ime/KanadeJni"), std::string::npos)
        << "FindClass のクラス名 dev/kanade/ime/KanadeJni がありません";
}

TEST(AndroidJniBridgeTest, DeclaresInitialize) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    EXPECT_NE(content.find("nativeInitialize"), std::string::npos)
        << "nativeInitialize の宣言がありません";
    // RegisterNatives のシグネチャ。打ち間違えると端末で RegisterNatives が失敗する。
    EXPECT_NE(content.find("(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Z"),
              std::string::npos)
        << "nativeInitialize のシグネチャが違います";
}

TEST(AndroidJniBridgeTest, CatchesDictionaryException) {
    const std::string content = ReadTextFile("android/jni/kanade_jni.cpp");
    // Dictionary は開けなければ std::runtime_error を投げる(src/Dictionary.cpp)ので、
    // JNI 境界で受ける。「catch」の語だけだと別の場所でも通るので、対象型も見る。
    EXPECT_NE(content.find("try"), std::string::npos)
        << "辞書の例外を受ける try がありません";
    EXPECT_NE(content.find("std::runtime_error"), std::string::npos)
        << "辞書の例外(std::runtime_error)を受ける catch がありません";
}

// ---------------------------------------------------------------------------
// ホストのビルドが android/ を巻き込まないこと
// ---------------------------------------------------------------------------

TEST(AndroidHostIsolationTest, TopLevelCMakeDoesNotAddAndroid) {
    const std::string content = ReadTextFile("CMakeLists.txt");
    EXPECT_EQ(content.find("add_subdirectory(android"), std::string::npos)
        << "トップレベルの CMakeLists.txt に add_subdirectory(android) を足してはいけません"
        << "(ホストのビルド・テストを Android のツールチェーンへ巻き込まないため)";
}

TEST(AndroidHostIsolationTest, Fcitx5CMakeDoesNotAddAndroid) {
    const std::string content = ReadTextFile("fcitx5/CMakeLists.txt");
    EXPECT_EQ(content.find("add_subdirectory(android"), std::string::npos)
        << "fcitx5/CMakeLists.txt に add_subdirectory(android) を足してはいけません"
        << "(ホストの fcitx5 アドオンの構成を変えないため)";
}

TEST(AndroidHostIsolationTest, BuildScriptDoesNotReferenceAndroid) {
    const std::string content = ReadTextFile("build.sh");
    EXPECT_EQ(content.find("android"), std::string::npos)
        << "build.sh に android の手順を足してはいけません"
        << "(ホストの ./build.sh の流れを変えないため)";
}
