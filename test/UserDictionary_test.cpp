// 個人用の辞書の受け入れテスト。
//
// 個人用の辞書は、システム辞書と同じ形式のファイル(~/.local/share/kanade/user-dict.txt)。
// Dictionary::Lookup は、個人用の候補を先に、システム辞書の候補を後に返す。
// システム辞書は test/data/test_dict.txt(かんじ /漢字/幹事/監事/、にほん /日本/二本/)を使う。

#include "../include/Dictionary.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "../include/ConversionEngine.h"
#include "../include/LearningStore.h"
#include "TempDir.h"

namespace {

const char* kTestDictPath = "test/data/test_dict.txt";

using Candidates = std::vector<std::string>;

// ファイルの更新時刻を、seconds 秒、先へ動かす(サイズが同じ編集でも、更新時刻で区別できるように)。
void MoveModificationTime(const std::string& path, int seconds) {
    std::error_code ec;
    const auto now = std::filesystem::last_write_time(path, ec);
    ASSERT_FALSE(ec);
    std::filesystem::last_write_time(path, now + std::chrono::seconds(seconds), ec);
    ASSERT_FALSE(ec);
}

}  // namespace

// ---------------------------------------------------------------------------
// UserDictionaryPathFor
// ---------------------------------------------------------------------------

TEST(UserDictionaryPathForTest, IsNextToTheLearningFile) {
    EXPECT_EQ(Dictionary::UserDictionaryPathFor("/home/u/.local/share/kanade/learning.tsv"),
              "/home/u/.local/share/kanade/user-dict.txt");
    EXPECT_EQ(Dictionary::UserDictionaryPathFor("/tmp/xdg/kanade/learning.tsv"),
              "/tmp/xdg/kanade/user-dict.txt");
}

TEST(UserDictionaryPathForTest, EmptyLearningPathGivesEmpty) {
    EXPECT_EQ(Dictionary::UserDictionaryPathFor(""), "");
}

// ---------------------------------------------------------------------------
// 読み込みと Lookup
// ---------------------------------------------------------------------------

class UserDictionaryTest : public ::testing::Test {
protected:
    // 個人用の辞書のファイルを、一時ディレクトリに書いて、そのパスを返す。
    std::string WriteUser(const std::string& content, const std::string& name = "user-dict.txt") {
        tmp_.WriteFile(name, content);
        return tmp_.File(name);
    }

    TempDir tmp_;
};

TEST_F(UserDictionaryTest, AWordOnlyInTheUserDictionaryIsFound) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("ぽこぺん /個人辞書の言葉/\n"));
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"個人辞書の言葉"}));
    EXPECT_EQ(dict.UserEntryCount(), 1u);
}

TEST_F(UserDictionaryTest, SystemReadingsStillWork) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("ぽこぺん /個人辞書の言葉/\n"));
    EXPECT_EQ(dict.Lookup("にほん"), (Candidates{"日本", "二本"}));
    EXPECT_TRUE(dict.Lookup("そんざいしない").empty());
}

TEST_F(UserDictionaryTest, UserCandidatesComeBeforeSystemOnes) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("かんじ /個人漢字/\n"));
    EXPECT_EQ(dict.Lookup("かんじ"), (Candidates{"個人漢字", "漢字", "幹事", "監事"}));
}

TEST_F(UserDictionaryTest, UserCandidatesKeepTheFileOrder) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("かんじ /三番目に書いた/一番目/二番目/\n"));
    EXPECT_EQ(dict.Lookup("かんじ"),
              (Candidates{"三番目に書いた", "一番目", "二番目", "漢字", "幹事", "監事"}));
}

TEST_F(UserDictionaryTest, SystemCandidatesAlsoInTheUserDictionaryAreNotRepeated) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("かんじ /幹事/新語/\n"));
    // 個人用: 幹事、新語。システム辞書のうち、個人用に無い 漢字、監事 が続く。
    EXPECT_EQ(dict.Lookup("かんじ"), (Candidates{"幹事", "新語", "漢字", "監事"}));
}

TEST_F(UserDictionaryTest, SystemDuplicatesAreKeptUnlessTheUserDictionaryHasThatWord) {
    // システム辞書の かんじ に、幹事 が2回ある。
    tmp_.WriteFile("system.txt", "かんじ /漢字/幹事/幹事/監事/\n");
    Dictionary dict(tmp_.File("system.txt"));

    dict.SetUserDictionaryPath(WriteUser("かんじ /個人/\n"));
    // 個人用に無い語は、システム辞書の中の重複も、そのまま残す。
    EXPECT_EQ(dict.Lookup("かんじ"), (Candidates{"個人", "漢字", "幹事", "幹事", "監事"}));

    dict.SetUserDictionaryPath(WriteUser("かんじ /幹事/\n"));
    // 個人用に 幹事 があれば、システム辞書の 幹事 は、2つとも捨てる。
    EXPECT_EQ(dict.Lookup("かんじ"), (Candidates{"幹事", "漢字", "監事"}));
}

TEST_F(UserDictionaryTest, LinesWithTheSameReadingAreJoinedInFileOrder) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("ぽこぺん /A/\nぽこぺん /B/C/\n"));
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A", "B", "C"}));
    EXPECT_EQ(dict.UserEntryCount(), 1u);  // 読みの数。同じ読みは、1つ
}

TEST_F(UserDictionaryTest, DuplicatesInsideTheUserDictionaryAreKept) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("ぽこぺん /A/B/A/\n"));
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A", "B", "A"}));
}

TEST_F(UserDictionaryTest, CommentsBlankAndBrokenLinesAreSkipped) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser(
        ";; コメント\n"
        "\n"
        "ぽこぺん /A/\n"
        "スペースが無い行\n"
        "ぽこぱん /\n"     // 候補が0件
        " /読みが空/\n"     // 読みが空
        "ふがふが /B/\n"));
    EXPECT_EQ(dict.UserEntryCount(), 2u);
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A"}));
    EXPECT_EQ(dict.Lookup("ふがふが"), (Candidates{"B"}));
    EXPECT_TRUE(dict.Lookup("ぽこぱん").empty());
    EXPECT_TRUE(dict.Lookup("").empty());
}

TEST_F(UserDictionaryTest, CrLfLineEndingsAreAccepted) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("ぽこぺん /A/B/\r\nふがふが /C/\r\n"));
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A", "B"}));
    EXPECT_EQ(dict.Lookup("ふがふが"), (Candidates{"C"}));
}

TEST_F(UserDictionaryTest, TheLastLineWithoutANewlineIsRead) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("ぽこぺん /A/"));
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A"}));
}

TEST_F(UserDictionaryTest, AnEmptyPathDisablesTheUserDictionary) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath("");
    EXPECT_EQ(dict.UserEntryCount(), 0u);
    EXPECT_FALSE(dict.RefreshUserDictionary());
    EXPECT_EQ(dict.Lookup("かんじ"), (Candidates{"漢字", "幹事", "監事"}));
}

TEST_F(UserDictionaryTest, NoUserDictionaryPathAtAllChangesNothing) {
    Dictionary dict(kTestDictPath);
    EXPECT_EQ(dict.UserEntryCount(), 0u);
    EXPECT_FALSE(dict.RefreshUserDictionary());
    EXPECT_EQ(dict.Lookup("かんじ"), (Candidates{"漢字", "幹事", "監事"}));
}

TEST_F(UserDictionaryTest, AMissingFileIsNotAnError) {
    Dictionary dict(kTestDictPath);
    EXPECT_NO_THROW(dict.SetUserDictionaryPath(tmp_.File("no-such-file.txt")));
    EXPECT_EQ(dict.UserEntryCount(), 0u);
    EXPECT_EQ(dict.Lookup("かんじ"), (Candidates{"漢字", "幹事", "監事"}));
}

TEST_F(UserDictionaryTest, ADirectoryInsteadOfAFileIsNotAnError) {
    Dictionary dict(kTestDictPath);
    std::filesystem::create_directory(tmp_.File("user-dict.txt"));
    EXPECT_NO_THROW(dict.SetUserDictionaryPath(tmp_.File("user-dict.txt")));
    EXPECT_NO_THROW(dict.RefreshUserDictionary());
    EXPECT_EQ(dict.UserEntryCount(), 0u);
}

TEST_F(UserDictionaryTest, EntryCountStillCountsOnlyTheSystemDictionary) {
    Dictionary dict(kTestDictPath);
    ASSERT_EQ(dict.EntryCount(), 2u);
    dict.SetUserDictionaryPath(WriteUser("ぽこぺん /A/\nふがふが /B/\nかんじ /C/\n"));
    EXPECT_EQ(dict.EntryCount(), 2u);
    EXPECT_EQ(dict.UserEntryCount(), 3u);
}

TEST_F(UserDictionaryTest, SettingAnotherPathReplacesThePreviousEntries) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("ぽこぺん /A/\n", "first.txt"));
    ASSERT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A"}));
    dict.SetUserDictionaryPath(WriteUser("ふがふが /B/\n", "second.txt"));
    EXPECT_TRUE(dict.Lookup("ぽこぺん").empty());
    EXPECT_EQ(dict.Lookup("ふがふが"), (Candidates{"B"}));
}

TEST_F(UserDictionaryTest, AnOkuriAriLineGivesOkurigana) {
    // 個人用の辞書にも、送りありの行(語幹 + 英字)を書ける。Lookup を通るので、送り仮名の候補にも効く。
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("あたらs /新/\n"));
    ConversionEngine engine(dict);
    EXPECT_EQ(engine.Convert("あたらしい"), (Candidates{"新しい"}));
}

// ---------------------------------------------------------------------------
// RefreshUserDictionary
// ---------------------------------------------------------------------------

TEST_F(UserDictionaryTest, RefreshReturnsFalseWhenNothingChanged) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("ぽこぺん /A/\n"));
    EXPECT_FALSE(dict.RefreshUserDictionary());
    EXPECT_FALSE(dict.RefreshUserDictionary());
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A"}));
}

TEST_F(UserDictionaryTest, RefreshPicksUpAFileThatGrew) {
    Dictionary dict(kTestDictPath);
    const std::string path = WriteUser("ぽこぺん /A/\n");
    dict.SetUserDictionaryPath(path);
    ASSERT_TRUE(dict.Lookup("ふがふが").empty());

    WriteUser("ぽこぺん /A/\nふがふが /B/\n");  // サイズが変わる
    EXPECT_TRUE(dict.RefreshUserDictionary());
    EXPECT_EQ(dict.Lookup("ふがふが"), (Candidates{"B"}));
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A"}));
    EXPECT_FALSE(dict.RefreshUserDictionary());  // 読み直したあとは、同じ
}

TEST_F(UserDictionaryTest, RefreshDetectsAChangeOfTheModificationTimeAlone) {
    Dictionary dict(kTestDictPath);
    const std::string path = WriteUser("ぽこぺん /A/\n");
    dict.SetUserDictionaryPath(path);
    ASSERT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A"}));

    WriteUser("ぽこぺん /B/\n");  // サイズは同じ(A と B は、どちらも1バイト)
    MoveModificationTime(path, 10);
    EXPECT_TRUE(dict.RefreshUserDictionary());
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"B"}));
}

TEST_F(UserDictionaryTest, RefreshPicksUpAFileThatAppearsLater) {
    Dictionary dict(kTestDictPath);
    const std::string path = tmp_.File("user-dict.txt");
    dict.SetUserDictionaryPath(path);  // まだ無い
    ASSERT_EQ(dict.UserEntryCount(), 0u);
    EXPECT_FALSE(dict.RefreshUserDictionary());  // 無いままなら、変わらない

    WriteUser("ぽこぺん /A/\n");
    EXPECT_TRUE(dict.RefreshUserDictionary());
    EXPECT_EQ(dict.Lookup("ぽこぺん"), (Candidates{"A"}));
    EXPECT_EQ(dict.UserEntryCount(), 1u);
}

TEST_F(UserDictionaryTest, RefreshDropsTheEntriesWhenTheFileIsRemoved) {
    Dictionary dict(kTestDictPath);
    const std::string path = WriteUser("かんじ /個人漢字/\nぽこぺん /A/\n");
    dict.SetUserDictionaryPath(path);
    ASSERT_EQ(dict.Lookup("かんじ").front(), "個人漢字");

    ASSERT_TRUE(std::filesystem::remove(path));
    EXPECT_TRUE(dict.RefreshUserDictionary());
    EXPECT_EQ(dict.UserEntryCount(), 0u);
    EXPECT_TRUE(dict.Lookup("ぽこぺん").empty());
    EXPECT_EQ(dict.Lookup("かんじ"), (Candidates{"漢字", "幹事", "監事"}));
    EXPECT_FALSE(dict.RefreshUserDictionary());
}

// ---------------------------------------------------------------------------
// ConversionEngine・学習との組み合わせ
// ---------------------------------------------------------------------------

TEST_F(UserDictionaryTest, ConversionEngineSeesUserCandidatesFirst) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("かんじ /個人漢字/\n"));
    ConversionEngine engine(dict);
    EXPECT_EQ(engine.Convert("かんじ"), (Candidates{"個人漢字", "漢字", "幹事", "監事"}));
}

TEST_F(UserDictionaryTest, ConversionEngineSeesAnEditMadeAfterItWasCreated) {
    // ConversionEngine は Dictionary への参照を持つ。Refresh で読み直した内容が、次の Convert に出る。
    Dictionary dict(kTestDictPath);
    const std::string path = WriteUser("ぽこぺん /A/\n");
    dict.SetUserDictionaryPath(path);
    ConversionEngine engine(dict);
    ASSERT_EQ(engine.Convert("ぽこぺん"), (Candidates{"A"}));

    WriteUser("ぽこぺん /A/B/\n");
    ASSERT_TRUE(dict.RefreshUserDictionary());
    EXPECT_EQ(engine.Convert("ぽこぺん"), (Candidates{"A", "B"}));
}

TEST_F(UserDictionaryTest, LearningStillReordersUserCandidates) {
    Dictionary dict(kTestDictPath);
    dict.SetUserDictionaryPath(WriteUser("かんじ /個人漢字/\n"));
    LearningStore learning;
    ASSERT_TRUE(learning.Record("かんじ", "漢字"));
    ConversionEngine engine(dict, &learning);
    // 学習の回数が多い 漢字 が先頭。残り(回数0)は、Lookup の順のまま。
    EXPECT_EQ(engine.Convert("かんじ"), (Candidates{"漢字", "個人漢字", "幹事", "監事"}));
}
