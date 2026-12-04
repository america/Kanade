#include "../include/Dictionary.h"

#include <gtest/gtest.h>

namespace {
const char* kTestDictPath = "test/data/test_dict.txt";
}

TEST(DictionaryTest, LoadsEntries) {
    Dictionary dict(kTestDictPath);
    EXPECT_EQ(dict.EntryCount(), 2u);
}

TEST(DictionaryTest, LookupKnownReadingReturnsCandidates) {
    Dictionary dict(kTestDictPath);
    std::vector<std::string> candidates = dict.Lookup("かんじ");
    ASSERT_EQ(candidates.size(), 3u);
    EXPECT_EQ(candidates[0], "漢字");
    EXPECT_EQ(candidates[1], "幹事");
    EXPECT_EQ(candidates[2], "監事");
}

TEST(DictionaryTest, LookupAnotherKnownReading) {
    Dictionary dict(kTestDictPath);
    std::vector<std::string> candidates = dict.Lookup("にほん");
    ASSERT_EQ(candidates.size(), 2u);
    EXPECT_EQ(candidates[0], "日本");
    EXPECT_EQ(candidates[1], "二本");
}

TEST(DictionaryTest, LookupUnknownReadingReturnsEmpty) {
    Dictionary dict(kTestDictPath);
    std::vector<std::string> candidates = dict.Lookup("そんざいしない");
    EXPECT_TRUE(candidates.empty());
}

TEST(DictionaryTest, ThrowsOnMissingFile) {
    EXPECT_THROW(Dictionary dict("no/such/file.txt"), std::runtime_error);
}
