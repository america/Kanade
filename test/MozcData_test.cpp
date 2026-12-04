// 文の変換の受け入れテスト: MozcData(データの読み込み)。
// 偽データは test/data/mozc_mini/(12ファイルが全部ある)。壊れたデータは、一時ディレクトリに
// コピーして、1か所だけ壊して作る。

#include "../include/MozcData.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "TempDir.h"

namespace {

const char* kMiniDir = "test/data/mozc_mini";

const std::vector<std::string>& RequiredFiles() {
    static const std::vector<std::string> files = {
        "id.def",
        "connection_single_column.txt",
        "dictionary00.txt",
        "dictionary01.txt",
        "dictionary02.txt",
        "dictionary03.txt",
        "dictionary04.txt",
        "dictionary05.txt",
        "dictionary06.txt",
        "dictionary07.txt",
        "dictionary08.txt",
        "dictionary09.txt",
    };
    return files;
}

// 偽データの12ファイルを、一時ディレクトリにコピーする。
void CopyMini(const TempDir& dir) {
    for (const std::string& name : RequiredFiles()) {
        std::filesystem::copy_file(std::filesystem::path(kMiniDir) / name, dir.File(name));
    }
}

std::string ReadMini(const std::string& name) {
    std::ifstream in(std::filesystem::path(kMiniDir) / name, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

// 先頭の n 行を残す(つながり表の値を、足りなくするため)。
std::string FirstLines(const std::string& text, size_t n) {
    std::stringstream stream(text);
    std::string line;
    std::string result;
    for (size_t i = 0; i < n && std::getline(stream, line); ++i) {
        result += line + "\n";
    }
    return result;
}

// 読み込みが失敗して、理由が入ること。
void ExpectLoadFails(const std::string& dir) {
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(dir, &error);
    EXPECT_EQ(data, nullptr) << dir;
    EXPECT_FALSE(error.empty()) << dir;
}

}  // namespace

TEST(MozcDataTest, LoadsTheMiniData) {
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(kMiniDir, &error);
    EXPECT_NE(data, nullptr) << error;
}

TEST(MozcDataTest, ExtraFilesAreIgnored) {
    TempDir dir;
    CopyMini(dir);
    dir.WriteFile("README.txt", "余分なファイル\n");
    std::string error;
    EXPECT_NE(MozcData::Load(dir.path().string(), &error), nullptr) << error;
}

TEST(MozcDataTest, AnIdDefLineThatCannotBeSplitIsSkipped) {
    TempDir dir;
    CopyMini(dir);
    dir.WriteFile("id.def", ReadMini("id.def") + "壊れた行\n");
    std::string error;
    EXPECT_NE(MozcData::Load(dir.path().string(), &error), nullptr) << error;
}

TEST(MozcDataTest, DefaultDirUsesXdgDataHomeWhenItIsNotEmpty) {
    EXPECT_EQ(MozcData::DefaultDir("/x/share", "/home/u"), "/x/share/kanade/mozc");
}

TEST(MozcDataTest, DefaultDirFallsBackToHome) {
    EXPECT_EQ(MozcData::DefaultDir("", "/home/u"), "/home/u/.local/share/kanade/mozc");
}

// ---------------------------------------------------------------------------
// 壊れたデータ・無いデータ: 読み込みが失敗する(例外は投げない)
// ---------------------------------------------------------------------------

TEST(MozcDataFailureTest, DirectoryDoesNotExist) {
    ExpectLoadFails("/nonexistent/kanade_mozc_data");
}

TEST(MozcDataFailureTest, EveryRequiredFileIsRequired) {
    for (const std::string& missing : RequiredFiles()) {
        TempDir dir;
        CopyMini(dir);
        std::filesystem::remove(dir.File(missing));
        std::string error;
        EXPECT_EQ(MozcData::Load(dir.path().string(), &error), nullptr) << missing;
        EXPECT_FALSE(error.empty()) << missing;
    }
}

TEST(MozcDataFailureTest, ConnectionFirstLineIsNotANumber) {
    TempDir dir;
    CopyMini(dir);
    std::string text = ReadMini("connection_single_column.txt");
    dir.WriteFile("connection_single_column.txt", "abc" + text.substr(text.find('\n')));
    ExpectLoadFails(dir.path().string());
}

TEST(MozcDataFailureTest, ConnectionSizeIsZero) {
    TempDir dir;
    CopyMini(dir);
    dir.WriteFile("connection_single_column.txt", "0\n");
    ExpectLoadFails(dir.path().string());
}

TEST(MozcDataFailureTest, ConnectionHasTooFewValues) {
    TempDir dir;
    CopyMini(dir);
    // 6×6 = 36 個のはずが、35 個。
    dir.WriteFile("connection_single_column.txt",
                  FirstLines(ReadMini("connection_single_column.txt"), 1 + 35));
    ExpectLoadFails(dir.path().string());
}

TEST(MozcDataFailureTest, ConnectionHasTooManyValues) {
    TempDir dir;
    CopyMini(dir);
    dir.WriteFile("connection_single_column.txt", ReadMini("connection_single_column.txt") + "1000\n");
    ExpectLoadFails(dir.path().string());
}

TEST(MozcDataFailureTest, ConnectionHasAValueThatIsNotANumber) {
    TempDir dir;
    CopyMini(dir);
    std::string text = ReadMini("connection_single_column.txt");
    // 2行目(最初の値)を壊す。
    const size_t secondLine = text.find('\n') + 1;
    const size_t secondLineEnd = text.find('\n', secondLine);
    text.replace(secondLine, secondLineEnd - secondLine, "x");
    dir.WriteFile("connection_single_column.txt", text);
    ExpectLoadFails(dir.path().string());
}

// 先頭行(表の大きさ N)が、値の数に比べて、極端に大きい。値を入れる領域を、先に取ろうとして、
// 例外(std::length_error、std::bad_alloc)を投げてはいけない。nullptr と理由を返す。
TEST(MozcDataFailureTest, ConnectionSizeIsHugeAndValuesAreFew) {
    TempDir dir;
    CopyMini(dir);
    dir.WriteFile("connection_single_column.txt", "2000000000\n1\n2\n");
    EXPECT_NO_THROW(ExpectLoadFails(dir.path().string()));
}

TEST(MozcDataFailureTest, ConnectionSizeIsLargeAndValuesAreFew) {
    TempDir dir;
    CopyMini(dir);
    // 100000 × 100000 = 100億個のはずが、2個。
    dir.WriteFile("connection_single_column.txt", "100000\n1\n2\n");
    EXPECT_NO_THROW(ExpectLoadFails(dir.path().string()));
}

// 先頭行が int32 に入らない値(4294967297 = 2^32 + 1)。int32 に丸めると 1 になって、
// 値が1個でちょうど合ってしまう。丸めずに、失敗にする。
TEST(MozcDataFailureTest, ConnectionSizeDoesNotFitInInt32) {
    TempDir dir;
    CopyMini(dir);
    dir.WriteFile("connection_single_column.txt", "4294967297\n5\n");
    EXPECT_NO_THROW(ExpectLoadFails(dir.path().string()));
}

TEST(MozcDataFailureTest, IdDefHasNoGeneralNoun) {
    TempDir dir;
    CopyMini(dir);
    dir.WriteFile("id.def",
                  "0 BOS/EOS,*,*,*,*,*,*\n"
                  "1 助詞,格助詞,一般,*,*,*,*\n"
                  "2 名詞,サ変接続,*,*,*,*,*\n");
    ExpectLoadFails(dir.path().string());
}
