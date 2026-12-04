// LearningStore の受け入れテスト。
// 一時ファイルは TempDir(システムの一時ディレクトリ配下)に作る。
// 実際のホームディレクトリや test/data/ は触らない。

#include "../include/LearningStore.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>

#include "TempDir.h"

namespace fs = std::filesystem;

namespace {

const char* kHeader = ";; kanade learning v1\n";
const uint32_t kUint32Max = std::numeric_limits<uint32_t>::max();  // 4294967295

// 決まった種類のバイト列を作る(乱数ではない)。タブ・LF・CR は含めない。
// NUL や 0x80 以上のバイトは含まれる。
std::string Garbage(size_t length, uint32_t seed) {
    std::string bytes;
    uint32_t x = seed;
    for (size_t i = 0; i < length; ++i) {
        x = x * 1664525u + 1013904223u;
        char c = static_cast<char>(x >> 24);
        if (c == '\t' || c == '\n' || c == '\r') {
            c = '\x01';
        }
        bytes.push_back(c);
    }
    return bytes;
}

class LearningStoreTest : public ::testing::Test {
protected:
    // store を Save して、書かれたファイルの中身を返す。
    // 「store が空である」ことの確認(ヘッダ行だけになる)にも使う。
    std::string SavedContent(const LearningStore& store) {
        EXPECT_TRUE(store.Save(tmp_.File("snapshot.tsv")));
        return tmp_.ReadFile("snapshot.tsv");
    }

    TempDir tmp_;
};

}  // namespace

// ---------------------------------------------------------------------------
// Record / Count
// ---------------------------------------------------------------------------

TEST_F(LearningStoreTest, CountIsZeroForUnrecordedPair) {
    LearningStore store;
    EXPECT_EQ(store.Count("かんじ", "漢字"), 0u);
}

TEST_F(LearningStoreTest, RecordIncrementsCountByOne) {
    LearningStore store;
    EXPECT_TRUE(store.Record("かんじ", "漢字"));
    EXPECT_EQ(store.Count("かんじ", "漢字"), 1u);
    EXPECT_TRUE(store.Record("かんじ", "漢字"));
    EXPECT_EQ(store.Count("かんじ", "漢字"), 2u);
}

TEST_F(LearningStoreTest, DifferentReadingsAndCandidatesAreIndependent) {
    LearningStore store;
    store.Record("かんじ", "漢字");
    store.Record("かんじ", "漢字");
    store.Record("かんじ", "幹事");
    store.Record("にほん", "日本");

    EXPECT_EQ(store.Count("かんじ", "漢字"), 2u);
    EXPECT_EQ(store.Count("かんじ", "幹事"), 1u);
    EXPECT_EQ(store.Count("にほん", "日本"), 1u);
    EXPECT_EQ(store.Count("にほん", "漢字"), 0u);  // 読みが違えば別
    EXPECT_EQ(store.Count("かんじ", "日本"), 0u);  // 候補が違えば別
}

TEST_F(LearningStoreTest, RecordRejectsTextThatWouldBreakTheFile) {
    LearningStore store;

    EXPECT_FALSE(store.Record("", "漢字"));
    EXPECT_FALSE(store.Record("かんじ", ""));
    EXPECT_FALSE(store.Record("か\tんじ", "漢字"));
    EXPECT_FALSE(store.Record("かんじ", "漢\t字"));
    EXPECT_FALSE(store.Record("かん\nじ", "漢字"));
    EXPECT_FALSE(store.Record("かんじ", "漢\n字"));
    EXPECT_FALSE(store.Record("かん\rじ", "漢字"));
    EXPECT_FALSE(store.Record("かんじ", "漢\r字"));
    EXPECT_FALSE(store.Record(";;かんじ", "漢字"));  // ";;" 始まりはコメント行になる

    EXPECT_EQ(store.Count("かんじ", "漢字"), 0u);
    EXPECT_EQ(store.Count(";;かんじ", "漢字"), 0u);
    EXPECT_EQ(SavedContent(store), kHeader);  // 何も記録されていない
}

TEST_F(LearningStoreTest, RecordStopsAtUint32Max) {
    tmp_.WriteFile("learning.tsv", "かんじ\t漢字\t4294967295\n");
    LearningStore store;
    ASSERT_TRUE(store.Load(tmp_.File("learning.tsv")));
    ASSERT_EQ(store.Count("かんじ", "漢字"), kUint32Max);

    EXPECT_TRUE(store.Record("かんじ", "漢字"));
    EXPECT_EQ(store.Count("かんじ", "漢字"), kUint32Max);  // 増えず、0 にも戻らない
}

// ---------------------------------------------------------------------------
// Save / Load(保存と読み込み)
// ---------------------------------------------------------------------------

TEST_F(LearningStoreTest, SaveThenLoadRestoresCounts) {
    LearningStore original;
    for (int i = 0; i < 3; ++i) original.Record("かんじ", "漢字");
    original.Record("かんじ", "幹事");
    for (int i = 0; i < 2; ++i) original.Record("にほん", "日本");
    original.Record("にほん", "二本");

    ASSERT_TRUE(original.Save(tmp_.File("learning.tsv")));

    LearningStore restored;
    ASSERT_TRUE(restored.Load(tmp_.File("learning.tsv")));
    EXPECT_EQ(restored.Count("かんじ", "漢字"), 3u);
    EXPECT_EQ(restored.Count("かんじ", "幹事"), 1u);
    EXPECT_EQ(restored.Count("にほん", "日本"), 2u);
    EXPECT_EQ(restored.Count("にほん", "二本"), 1u);
    EXPECT_EQ(restored.Count("かんじ", "監事"), 0u);

    // 読み込んだ内容をもう一度保存しても、同じファイルになる。
    EXPECT_EQ(SavedContent(restored), SavedContent(original));
}

TEST_F(LearningStoreTest, SavedFileHasHeaderAndSortedTabSeparatedLines) {
    LearningStore store;
    // 記録の順番をわざとばらばらにする。
    store.Record("にほん", "日本");
    store.Record("かんじ", "漢字");
    store.Record("にほん", "日本");
    store.Record("かんじ", "幹事");
    store.Record("かんじ", "幹事");
    store.Record("にほん", "日本");

    ASSERT_TRUE(store.Save(tmp_.File("learning.tsv")));

    // 読み、次に候補の順(UTF-8 のバイト順。「かんじ」<「にほん」、「幹事」<「漢字」)。
    EXPECT_EQ(tmp_.ReadFile("learning.tsv"),
              std::string(kHeader) +
                  "かんじ\t幹事\t2\n"
                  "かんじ\t漢字\t1\n"
                  "にほん\t日本\t3\n");
}

TEST_F(LearningStoreTest, SavingAnEmptyStoreWritesOnlyTheHeader) {
    LearningStore store;
    ASSERT_TRUE(store.Save(tmp_.File("learning.tsv")));
    EXPECT_EQ(tmp_.ReadFile("learning.tsv"), kHeader);
}

TEST_F(LearningStoreTest, SaveCreatesMissingParentDirectories) {
    LearningStore store;
    store.Record("かんじ", "漢字");

    const std::string path = tmp_.File("a/b/c/learning.tsv");
    ASSERT_TRUE(store.Save(path));
    EXPECT_TRUE(fs::is_regular_file(path));

    LearningStore restored;
    ASSERT_TRUE(restored.Load(path));
    EXPECT_EQ(restored.Count("かんじ", "漢字"), 1u);
}

TEST_F(LearningStoreTest, SaveLeavesNoTemporaryFileBehind) {
    LearningStore store;
    store.Record("かんじ", "漢字");

    ASSERT_TRUE(store.Save(tmp_.File("learning.tsv")));
    ASSERT_TRUE(store.Save(tmp_.File("learning.tsv")));  // 2回目(上書き)も

    EXPECT_EQ(tmp_.EntryCount(), 1u);  // learning.tsv だけ。.tmp が残らない
}

TEST_F(LearningStoreTest, SaveReplacesAnExistingFileCompletely) {
    tmp_.WriteFile("learning.tsv", "古い内容\n" + std::string(Garbage(100, 7)));

    LearningStore store;
    store.Record("かんじ", "漢字");
    ASSERT_TRUE(store.Save(tmp_.File("learning.tsv")));

    EXPECT_EQ(tmp_.ReadFile("learning.tsv"),
              std::string(kHeader) + "かんじ\t漢字\t1\n");

    // 記録を増やして保存し直すと、最新の内容になる。
    store.Record("かんじ", "漢字");
    ASSERT_TRUE(store.Save(tmp_.File("learning.tsv")));
    EXPECT_EQ(tmp_.ReadFile("learning.tsv"),
              std::string(kHeader) + "かんじ\t漢字\t2\n");
}

TEST_F(LearningStoreTest, SavedFileIsReadableAndWritableByOwnerOnly) {
    LearningStore store;
    store.Record("かんじ", "漢字");

    ASSERT_TRUE(store.Save(tmp_.File("learning.tsv")));
    EXPECT_EQ(fs::status(tmp_.File("learning.tsv")).permissions(),
              fs::perms::owner_read | fs::perms::owner_write);
}

TEST_F(LearningStoreTest, SaveTightensPermissionsOfAnExistingFile) {
    tmp_.WriteFile("learning.tsv", "");
    fs::permissions(tmp_.File("learning.tsv"),
                    fs::perms::owner_read | fs::perms::owner_write |
                        fs::perms::group_read | fs::perms::others_read);

    LearningStore store;
    ASSERT_TRUE(store.Save(tmp_.File("learning.tsv")));
    EXPECT_EQ(fs::status(tmp_.File("learning.tsv")).permissions(),
              fs::perms::owner_read | fs::perms::owner_write);
}

TEST_F(LearningStoreTest, SaveFailsWithoutThrowingWhenParentIsARegularFile) {
    tmp_.WriteFile("blocker", "x");
    LearningStore store;
    store.Record("かんじ", "漢字");

    bool saved = true;
    EXPECT_NO_THROW(saved = store.Save(tmp_.File("blocker/sub/learning.tsv")));
    EXPECT_FALSE(saved);
    EXPECT_EQ(tmp_.ReadFile("blocker"), "x");  // 邪魔なファイルは壊さない
    EXPECT_EQ(store.Count("かんじ", "漢字"), 1u);  // メモリ上の記録は残る
}

TEST_F(LearningStoreTest, SaveFailsWithoutThrowingWhenPathIsADirectory) {
    fs::create_directory(tmp_.File("subdir"));
    LearningStore store;
    store.Record("かんじ", "漢字");

    bool saved = true;
    EXPECT_NO_THROW(saved = store.Save(tmp_.File("subdir")));
    EXPECT_FALSE(saved);
    EXPECT_TRUE(fs::is_directory(tmp_.File("subdir")));
    EXPECT_EQ(tmp_.EntryCount(), 1u);  // 一時ファイルが残らない
}

TEST_F(LearningStoreTest, SaveFailsWithoutThrowingForEmptyPath) {
    LearningStore store;
    bool saved = true;
    EXPECT_NO_THROW(saved = store.Save(""));
    EXPECT_FALSE(saved);
}

// ---------------------------------------------------------------------------
// Load(ファイルが無い・壊れている)
// ---------------------------------------------------------------------------

TEST_F(LearningStoreTest, LoadMissingFileSucceedsWithEmptyStore) {
    LearningStore store;
    EXPECT_TRUE(store.Load(tmp_.File("does-not-exist.tsv")));
    EXPECT_EQ(SavedContent(store), kHeader);
}

TEST_F(LearningStoreTest, LoadDiscardsPreviousContents) {
    LearningStore store;
    store.Record("かんじ", "漢字");

    EXPECT_TRUE(store.Load(tmp_.File("does-not-exist.tsv")));
    EXPECT_EQ(store.Count("かんじ", "漢字"), 0u);

    tmp_.WriteFile("learning.tsv", "にほん\t日本\t4\n");
    store.Record("かんじ", "漢字");
    EXPECT_TRUE(store.Load(tmp_.File("learning.tsv")));
    EXPECT_EQ(store.Count("かんじ", "漢字"), 0u);
    EXPECT_EQ(store.Count("にほん", "日本"), 4u);
}

TEST_F(LearningStoreTest, LoadFailsForADirectoryAndLeavesStoreEmpty) {
    LearningStore store;
    store.Record("かんじ", "漢字");

    bool loaded = true;
    EXPECT_NO_THROW(loaded = store.Load(tmp_.path().string()));
    EXPECT_FALSE(loaded);
    EXPECT_EQ(store.Count("かんじ", "漢字"), 0u);
}

TEST_F(LearningStoreTest, LoadEmptyFileGivesEmptyStore) {
    tmp_.WriteFile("learning.tsv", "");
    LearningStore store;
    EXPECT_TRUE(store.Load(tmp_.File("learning.tsv")));
    EXPECT_EQ(SavedContent(store), kHeader);
}

TEST_F(LearningStoreTest, LoadSkipsMalformedLinesAndKeepsValidOnes) {
    tmp_.WriteFile(
        "learning.tsv",
        std::string(kHeader) +
            "かんじ\t漢字\t3\n"          // 有効
            "区切りが無い行\n"           // 列が1つ
            "かんじ\t幹事\n"             // 列が2つ
            "かんじ\t幹事\t2\t余分\n"    // 列が4つ
            "かんじ\t監事\tabc\n"        // 回数が数字でない
            "かんじ\t監事\t-1\n"         // 負
            "かんじ\t監事\t+5\n"         // 符号つき
            "かんじ\t監事\t 5\n"         // 空白つき
            "かんじ\t監事\t0\n"          // 0
            "かんじ\t監事\t4294967296\n"  // uint32 を超える
            "かんじ\t監事\t99999999999999999999\n"  // 桁あふれ
            "\t漢字\t5\n"                // 読みが空
            "かんじ\t\t5\n"              // 候補が空
            "\n"                         // 空行
            "にほん\t日本\t7\n");        // 有効(壊れた行より後ろ)

    LearningStore store;
    bool loaded = false;
    EXPECT_NO_THROW(loaded = store.Load(tmp_.File("learning.tsv")));
    EXPECT_TRUE(loaded);

    EXPECT_EQ(store.Count("かんじ", "漢字"), 3u);
    EXPECT_EQ(store.Count("にほん", "日本"), 7u);
    EXPECT_EQ(store.Count("かんじ", "幹事"), 0u);
    EXPECT_EQ(store.Count("かんじ", "監事"), 0u);
    EXPECT_EQ(SavedContent(store),
              std::string(kHeader) + "かんじ\t漢字\t3\n" + "にほん\t日本\t7\n");
}

TEST_F(LearningStoreTest, LoadSurvivesBinaryGarbageAndKeepsTheValidLineInIt) {
    tmp_.WriteFile("learning.tsv",
                   Garbage(4096, 1) + "\n" + "かんじ\t漢字\t2\n" +
                       Garbage(4096, 2) + "\n");

    LearningStore store;
    bool loaded = false;
    EXPECT_NO_THROW(loaded = store.Load(tmp_.File("learning.tsv")));
    EXPECT_TRUE(loaded);
    EXPECT_EQ(SavedContent(store),
              std::string(kHeader) + "かんじ\t漢字\t2\n");
}

TEST_F(LearningStoreTest, LoadOfOnlyGarbageGivesEmptyStore) {
    tmp_.WriteFile("learning.tsv", Garbage(8192, 3));

    LearningStore store;
    bool loaded = false;
    EXPECT_NO_THROW(loaded = store.Load(tmp_.File("learning.tsv")));
    EXPECT_TRUE(loaded);
    EXPECT_EQ(SavedContent(store), kHeader);
}

TEST_F(LearningStoreTest, LoadAcceptsCrlfAndMissingTrailingNewline) {
    tmp_.WriteFile("learning.tsv",
                   "かんじ\t漢字\t3\r\n"
                   "にほん\t日本\t7");  // 最後の行に改行が無い

    LearningStore store;
    ASSERT_TRUE(store.Load(tmp_.File("learning.tsv")));
    EXPECT_EQ(store.Count("かんじ", "漢字"), 3u);
    EXPECT_EQ(store.Count("にほん", "日本"), 7u);
}

TEST_F(LearningStoreTest, LoadIgnoresCommentLines) {
    tmp_.WriteFile("learning.tsv",
                   std::string(kHeader) +
                       ";; コメント\n"
                       ";;かんじ\t漢字\t9\n"  // ";;" 始まりは、形が合っていても読まない
                       "かんじ\t幹事\t1\n");

    LearningStore store;
    ASSERT_TRUE(store.Load(tmp_.File("learning.tsv")));
    EXPECT_EQ(store.Count("かんじ", "漢字"), 0u);
    EXPECT_EQ(store.Count("かんじ", "幹事"), 1u);
}

TEST_F(LearningStoreTest, LoadAcceptsLeadingZerosAndMaxUint32) {
    tmp_.WriteFile("learning.tsv",
                   "かんじ\t漢字\t007\n"
                   "かんじ\t幹事\t4294967295\n");

    LearningStore store;
    ASSERT_TRUE(store.Load(tmp_.File("learning.tsv")));
    EXPECT_EQ(store.Count("かんじ", "漢字"), 7u);
    EXPECT_EQ(store.Count("かんじ", "幹事"), kUint32Max);
}

TEST_F(LearningStoreTest, LoadAddsUpDuplicateLinesAndStopsAtUint32Max) {
    tmp_.WriteFile("learning.tsv",
                   "かんじ\t漢字\t2\n"
                   "かんじ\t漢字\t3\n"
                   "にほん\t日本\t4294967295\n"
                   "にほん\t日本\t5\n");

    LearningStore store;
    ASSERT_TRUE(store.Load(tmp_.File("learning.tsv")));
    EXPECT_EQ(store.Count("かんじ", "漢字"), 5u);
    EXPECT_EQ(store.Count("にほん", "日本"), kUint32Max);
}

// ---------------------------------------------------------------------------
// DefaultPath(保存先の決め方。環境変数は読まない純粋関数)
// ---------------------------------------------------------------------------

TEST(LearningStoreDefaultPathTest, UsesXdgDataHomeWhenItIsAnAbsolutePath) {
    EXPECT_EQ(LearningStore::DefaultPath("/tmp/xdg", "/home/user"),
              "/tmp/xdg/kanade/learning.tsv");
}

TEST(LearningStoreDefaultPathTest, TrailingSlashInXdgDataHomeIsHarmless) {
    EXPECT_EQ(LearningStore::DefaultPath("/tmp/xdg/", "/home/user"),
              "/tmp/xdg/kanade/learning.tsv");
}

TEST(LearningStoreDefaultPathTest, XdgDataHomeNeedsNoHome) {
    EXPECT_EQ(LearningStore::DefaultPath("/tmp/xdg", ""),
              "/tmp/xdg/kanade/learning.tsv");
}

TEST(LearningStoreDefaultPathTest, FallsBackToHomeWhenXdgDataHomeIsEmpty) {
    EXPECT_EQ(LearningStore::DefaultPath("", "/home/user"),
              "/home/user/.local/share/kanade/learning.tsv");
}

TEST(LearningStoreDefaultPathTest, FallsBackToHomeWhenXdgDataHomeIsRelative) {
    EXPECT_EQ(LearningStore::DefaultPath("relative/dir", "/home/user"),
              "/home/user/.local/share/kanade/learning.tsv");
}

TEST(LearningStoreDefaultPathTest, TrailingSlashInHomeIsHarmless) {
    EXPECT_EQ(LearningStore::DefaultPath("", "/home/user/"),
              "/home/user/.local/share/kanade/learning.tsv");
}

TEST(LearningStoreDefaultPathTest, ReturnsEmptyWhenNoUsableDirectoryExists) {
    EXPECT_EQ(LearningStore::DefaultPath("", ""), "");
    EXPECT_EQ(LearningStore::DefaultPath("relative/dir", ""), "");
    EXPECT_EQ(LearningStore::DefaultPath("", "relative/home"), "");
    EXPECT_EQ(LearningStore::DefaultPath("relative/dir", "relative/home"), "");
}
