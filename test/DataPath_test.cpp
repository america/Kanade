// データパスと学習ファイルヘッダのテスト。

#include <gtest/gtest.h>

#include <string>

#include "../include/Dictionary.h"
#include "../include/LearningStore.h"
#include "../include/MozcData.h"
#include "TempDir.h"

TEST(DataPathTest, MozcDataDefaultDir) {
    EXPECT_EQ(MozcData::DefaultDir("/x/share", "/home/u"), "/x/share/kanade/mozc");
    EXPECT_EQ(MozcData::DefaultDir("", "/home/u"), "/home/u/.local/share/kanade/mozc");
}

TEST(DataPathTest, LearningStoreDefaultPathAndHeader) {
    EXPECT_EQ(LearningStore::DefaultPath("/tmp/xdg", "/home/user"),
              "/tmp/xdg/kanade/learning.tsv");
    EXPECT_EQ(LearningStore::DefaultPath("", "/home/user"),
              "/home/user/.local/share/kanade/learning.tsv");

    TempDir tmp;
    LearningStore store;
    ASSERT_TRUE(store.Save(tmp.File("learning.tsv")));
    EXPECT_EQ(tmp.ReadFile("learning.tsv"), ";; kanade learning v1\n");
}

TEST(DataPathTest, UserDictionaryPathFor) {
    const std::string learningPath = LearningStore::DefaultPath("", "/home/u");
    EXPECT_EQ(learningPath, "/home/u/.local/share/kanade/learning.tsv");
    EXPECT_EQ(Dictionary::UserDictionaryPathFor(learningPath),
              "/home/u/.local/share/kanade/user-dict.txt");
}
