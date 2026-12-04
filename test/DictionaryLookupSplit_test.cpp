// Dictionary::LookupUser と Dictionary::LookupSystem の受け入れテスト。
//
// 文の変換が SKK-JISYO.L の語と個人用の辞書の語を別々のコストで格子に足すための
// LookupUser / LookupSystem と、Lookup(個人用が先、そのあとに SKK、重複なし)の整合を確かめる。
// システム辞書は test/data/test_dict.txt(かんじ /漢字/幹事/監事/、にほん /日本/二本/)を使う。

#include "../include/Dictionary.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "TempDir.h"

namespace {

const char* kTestDictPath = "test/data/test_dict.txt";

using Candidates = std::vector<std::string>;

}  // namespace

class DictionaryLookupSplitTest : public ::testing::Test {
protected:
    void SetUp() override {
        dir_.WriteFile("user.txt", "かんじ /漢字/寛治/\nあたらしい /新/\n");
    }

    TempDir dir_;
};

TEST_F(DictionaryLookupSplitTest, LookupSystemReturnsOnlyTheSystemDictionary) {
    Dictionary dictionary(kTestDictPath);
    dictionary.SetUserDictionaryPath(dir_.File("user.txt"));
    EXPECT_EQ(dictionary.LookupSystem("かんじ"), (Candidates{"漢字", "幹事", "監事"}));
    EXPECT_TRUE(dictionary.LookupSystem("あたらしい").empty());
}

TEST_F(DictionaryLookupSplitTest, LookupUserReturnsOnlyTheUserDictionary) {
    Dictionary dictionary(kTestDictPath);
    dictionary.SetUserDictionaryPath(dir_.File("user.txt"));
    EXPECT_EQ(dictionary.LookupUser("かんじ"), (Candidates{"漢字", "寛治"}));
    EXPECT_EQ(dictionary.LookupUser("あたらしい"), (Candidates{"新"}));
    EXPECT_TRUE(dictionary.LookupUser("にほん").empty());
}

TEST_F(DictionaryLookupSplitTest, LookupStillMergesUserFirstWithoutDuplicates) {
    Dictionary dictionary(kTestDictPath);
    dictionary.SetUserDictionaryPath(dir_.File("user.txt"));
    EXPECT_EQ(dictionary.Lookup("かんじ"), (Candidates{"漢字", "寛治", "幹事", "監事"}));
}

TEST_F(DictionaryLookupSplitTest, WithoutAUserDictionaryLookupUserIsEmpty) {
    Dictionary dictionary(kTestDictPath);
    EXPECT_TRUE(dictionary.LookupUser("かんじ").empty());
    EXPECT_EQ(dictionary.LookupSystem("かんじ"), (Candidates{"漢字", "幹事", "監事"}));
}

TEST_F(DictionaryLookupSplitTest, UnknownReadingsReturnNothing) {
    Dictionary dictionary(kTestDictPath);
    dictionary.SetUserDictionaryPath(dir_.File("user.txt"));
    EXPECT_TRUE(dictionary.LookupUser("ないよみ").empty());
    EXPECT_TRUE(dictionary.LookupSystem("ないよみ").empty());
}
