// 文の変換の受け入れテスト: MozcData の任意ファイル(boundary.def・segmenter.def)。
//
// 必須の12ファイルは test/MozcData_test.cpp で確かめる。2つの .def は任意:
// 2つとも在って、読めて、規則が正しいときだけ、boundaryRules() が非 nullptr。そうでなければ nullptr で、
// boundaryRulesStatus() に理由が入る。どの場合も、Load 自体は成功する。

#include "../include/MozcData.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../include/BoundaryRules.h"
#include "TempDir.h"

namespace {

const char* kMiniDir = "test/data/mozc_mini";

const std::vector<std::string>& RequiredFiles() {
    static const std::vector<std::string> files = {
        "id.def",          "connection_single_column.txt",
        "dictionary00.txt", "dictionary01.txt", "dictionary02.txt", "dictionary03.txt",
        "dictionary04.txt", "dictionary05.txt", "dictionary06.txt", "dictionary07.txt",
        "dictionary08.txt", "dictionary09.txt",
    };
    return files;
}

std::string ReadMini(const std::string& name) {
    std::ifstream in(std::filesystem::path(kMiniDir) / name, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

// 必須の12ファイルを、一時ディレクトリにコピーする。.def は、指定したときだけコピーする。
void CopyMini(const TempDir& dir, bool segmenter, bool boundary) {
    for (const std::string& name : RequiredFiles()) {
        std::filesystem::copy_file(std::filesystem::path(kMiniDir) / name, dir.File(name));
    }
    if (segmenter) {
        std::filesystem::copy_file(std::filesystem::path(kMiniDir) / "segmenter.def",
                                   dir.File("segmenter.def"));
    }
    if (boundary) {
        std::filesystem::copy_file(std::filesystem::path(kMiniDir) / "boundary.def",
                                   dir.File("boundary.def"));
    }
}

// Load は成功して、規則は無く、理由が入っている。
void ExpectLoadsWithoutRules(const std::string& dir) {
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(dir, &error);
    ASSERT_NE(data, nullptr) << dir << ": " << error;
    EXPECT_EQ(data->boundaryRules(), nullptr) << dir;
    EXPECT_FALSE(data->boundaryRulesStatus().empty()) << dir;
    // 必須の12ファイルの内容は、使える。
    EXPECT_EQ(data->partOfSpeechCount(), 6) << dir;
    EXPECT_FALSE(data->Find("ほん").empty()) << dir;
}

// 偽の segmenter.def の、区切らないマス(左の品詞番号 rid、右の品詞番号 lid): (1,2)、(3,4)、(5,1)。
// それ以外は、すべて区切る。
bool IsNotBoundaryInMini(int rid, int lid) {
    return (rid == 1 && lid == 2) || (rid == 3 && lid == 4) || (rid == 5 && lid == 1);
}

}  // namespace

TEST(MozcDataBoundaryTest, TheMiniDataHasTheRulesOfTheTwoFiles) {
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(kMiniDir, &error);
    ASSERT_NE(data, nullptr) << error;
    ASSERT_NE(data->boundaryRules(), nullptr) << data->boundaryRulesStatus();
    EXPECT_TRUE(data->boundaryRulesStatus().empty());

    const BoundaryRules& rules = *data->boundaryRules();
    EXPECT_EQ(rules.partOfSpeechCount(), 6);
    for (int rid = 0; rid < 6; ++rid) {
        for (int lid = 0; lid < 6; ++lid) {
            const bool expectedNotBoundary = IsNotBoundaryInMini(rid, lid);
            EXPECT_EQ(rules.IsBoundary(rid, lid), !expectedNotBoundary) << rid << "," << lid;
        }
    }
    // boundary.def: PREFIX 助詞 500 / PREFIX 動詞,自立 300 / SUFFIX 名詞,一般 100 / SUFFIX 助動詞 0 /
    // SUFFIX 助詞,格助詞,一般 2000。
    const std::vector<int> prefix = {0, 0, 500, 300, 0, 0};
    const std::vector<int> suffix = {0, 100, 2000, 0, 0, 0};
    for (int i = 0; i < 6; ++i) {
        EXPECT_EQ(rules.PrefixPenalty(i), prefix[i]) << i;
        EXPECT_EQ(rules.SuffixPenalty(i), suffix[i]) << i;
    }
}

TEST(MozcDataBoundaryTest, WithoutTheTwoFilesTheDataLoadsWithoutRules) {
    TempDir dir;
    CopyMini(dir, false, false);
    ExpectLoadsWithoutRules(dir.path().string());
}

TEST(MozcDataBoundaryTest, WithOnlyOneOfTheTwoFilesThereAreNoRules) {
    TempDir onlySegmenter;
    CopyMini(onlySegmenter, true, false);
    ExpectLoadsWithoutRules(onlySegmenter.path().string());

    TempDir onlyBoundary;
    CopyMini(onlyBoundary, false, true);
    ExpectLoadsWithoutRules(onlyBoundary.path().string());
}

TEST(MozcDataBoundaryTest, ABrokenSegmenterDefMeansNoRulesButTheDataStillLoads) {
    TempDir dir;
    CopyMini(dir, true, true);
    dir.WriteFile("segmenter.def", "名詞,一般 助詞 maybe\n");
    ExpectLoadsWithoutRules(dir.path().string());
}

TEST(MozcDataBoundaryTest, ABrokenBoundaryDefMeansNoRulesButTheDataStillLoads) {
    TempDir dir;
    CopyMini(dir, true, true);
    dir.WriteFile("boundary.def", "PREFIX 助詞 abc\n");
    ExpectLoadsWithoutRules(dir.path().string());
}

TEST(MozcDataBoundaryTest, AFileThatCannotBeReadMeansNoRulesAndNoFailure) {
    // segmenter.def が、ファイルではなく、ディレクトリ。
    TempDir dir;
    CopyMini(dir, false, true);
    std::filesystem::create_directory(dir.File("segmenter.def"));
    ExpectLoadsWithoutRules(dir.path().string());

    // boundary.def が、ディレクトリ。
    TempDir other;
    CopyMini(other, true, false);
    std::filesystem::create_directory(other.File("boundary.def"));
    ExpectLoadsWithoutRules(other.path().string());
}

TEST(MozcDataBoundaryTest, TheRequiredTwelveFilesAreStillRequired) {
    TempDir dir;
    CopyMini(dir, true, true);
    std::filesystem::remove(dir.File("dictionary05.txt"));
    std::string error;
    EXPECT_EQ(MozcData::Load(dir.path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

TEST(MozcDataBoundaryTest, TheRulesAreNotUsedForBrokenRequiredFiles) {
    // 必須のファイルが壊れていれば(つながり表の先頭が数字でない)、規則があっても、Load は失敗する。
    TempDir dir;
    CopyMini(dir, true, true);
    dir.WriteFile("connection_single_column.txt", "abc\n");
    std::string error;
    EXPECT_EQ(MozcData::Load(dir.path().string(), &error), nullptr);
    EXPECT_FALSE(error.empty());
}

TEST(MozcDataBoundaryTest, IdDefLinesBeyondTheTableAreIgnoredForTheRules) {
    // 品詞番号 99 は、つながり表の大きさ(6)の外。品詞名の一覧に入らず、規則にも影響しない。
    TempDir dir;
    CopyMini(dir, true, true);
    dir.WriteFile("id.def", ReadMini("id.def") + "\n99 助詞,格助詞,一般,*,*,*,*\n");
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(dir.path().string(), &error);
    ASSERT_NE(data, nullptr) << error;
    ASSERT_NE(data->boundaryRules(), nullptr) << data->boundaryRulesStatus();
    EXPECT_EQ(data->boundaryRules()->partOfSpeechCount(), 6);
    for (int rid = 0; rid < 6; ++rid) {
        for (int lid = 0; lid < 6; ++lid) {
            EXPECT_EQ(data->boundaryRules()->IsBoundary(rid, lid), !IsNotBoundaryInMini(rid, lid))
                << rid << "," << lid;
        }
    }
    EXPECT_EQ(data->generalNoun(), 1);
}

TEST(MozcDataBoundaryTest, TheRulesFollowThePartOfSpeechNamesOfIdDef) {
    // id.def の 2 番と 3 番の名前を入れ替える(2 = 動詞,自立、3 = 助詞,格助詞,一般)。
    // 規則は、名前に付くので、区切らないマスが、番号とともに動く: (1,3)、(2,4)、(5,1)。
    TempDir dir;
    CopyMini(dir, true, true);
    dir.WriteFile("id.def",
                  "0 BOS/EOS,*,*,*,*,*,*\n"
                  "1 名詞,一般,*,*,*,*,*\n"
                  "2 動詞,自立,*,*,五段・サ行,連用形,*\n"
                  "3 助詞,格助詞,一般,*,*,*,*\n"
                  "4 助動詞,*,*,*,特殊・タイ,基本形,たい\n"
                  "5 名詞,サ変接続,*,*,*,*,*\n");
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(dir.path().string(), &error);
    ASSERT_NE(data, nullptr) << error;
    ASSERT_NE(data->boundaryRules(), nullptr) << data->boundaryRulesStatus();
    const BoundaryRules& rules = *data->boundaryRules();
    EXPECT_FALSE(rules.IsBoundary(1, 3));
    EXPECT_TRUE(rules.IsBoundary(1, 2));  // 入れ替える前は、区切らなかったマス
    EXPECT_FALSE(rules.IsBoundary(2, 4));
    EXPECT_TRUE(rules.IsBoundary(3, 4));  // 入れ替える前は、区切らなかったマス
    EXPECT_FALSE(rules.IsBoundary(5, 1));
    // 罰則も、名前に付く: PREFIX 助詞 500 は 3 番、PREFIX 動詞,自立 300 は 2 番。SUFFIX 助詞,格助詞,一般 2000 は 3 番。
    EXPECT_EQ(rules.PrefixPenalty(3), 500);
    EXPECT_EQ(rules.PrefixPenalty(2), 300);
    EXPECT_EQ(rules.SuffixPenalty(3), 2000);
    EXPECT_EQ(rules.SuffixPenalty(2), 0);
}

TEST(MozcDataBoundaryTest, BasicDictionaryAndConnectionLoadWithRulesPresent) {
    // 2つの .def があっても、辞書とつながり表の読み込みの結果は、変わらない。
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(kMiniDir, &error);
    ASSERT_NE(data, nullptr) << error;
    EXPECT_EQ(data->partOfSpeechCount(), 6);
    EXPECT_EQ(data->generalNoun(), 1);
    EXPECT_EQ(data->maxReadingLength(), 4u);
    ASSERT_FALSE(data->Find("すいたい").empty());
    EXPECT_EQ(data->Find("すいたい").size(), 1u);
    // つながり表(6×6): 左の品詞の右の番号が行、右の語の左の番号が列。
    EXPECT_EQ(data->TransitionCost(0, 3), 800);
    EXPECT_EQ(data->TransitionCost(1, 2), 200);
    EXPECT_EQ(data->TransitionCost(4, 0), 400);
}
