#include "../include/ConversionEngine.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "../include/Dictionary.h"
#include "../include/LearningStore.h"
#include "TempDir.h"

namespace {
const char* kTestDictPath = "test/data/test_dict.txt";

using Candidates = std::vector<std::string>;
}

TEST(ConversionEngineTest, ConvertReturnsDictionaryCandidates) {
    Dictionary dict(kTestDictPath);
    ConversionEngine engine(dict);

    std::vector<std::string> candidates = engine.Convert("かんじ");
    ASSERT_EQ(candidates.size(), 3u);
    EXPECT_EQ(candidates[0], "漢字");
}

TEST(ConversionEngineTest, ConvertUnknownReadingReturnsEmpty) {
    Dictionary dict(kTestDictPath);
    ConversionEngine engine(dict);

    EXPECT_TRUE(engine.Convert("みつからない").empty());
}

// ---------------------------------------------------------------------------
// 学習による並び替え(候補の数や重複が要るテストは、一時ファイルの辞書を使う)。
// test_dict.txt の「かんじ」は [漢字, 幹事, 監事] の順。
// ---------------------------------------------------------------------------

class ConversionEngineLearningTest : public ::testing::Test {
protected:
    // 一時ディレクトリに辞書ファイルを書いて、そのパスを返す。
    std::string WriteDict(const std::string& content) {
        tmp_.WriteFile("dict.txt", content);
        return tmp_.File("dict.txt");
    }

    TempDir tmp_;
};

TEST_F(ConversionEngineLearningTest, NoLearningStoreKeepsDictionaryOrder) {
    Dictionary dict(kTestDictPath);
    const Candidates expected = {"漢字", "幹事", "監事"};

    ConversionEngine without(dict);
    EXPECT_EQ(without.Convert("かんじ"), expected);

    ConversionEngine withNull(dict, nullptr);
    EXPECT_EQ(withNull.Convert("かんじ"), expected);
}

TEST_F(ConversionEngineLearningTest, EmptyLearningStoreKeepsDictionaryOrder) {
    Dictionary dict(kTestDictPath);
    LearningStore store;
    ConversionEngine engine(dict, &store);

    EXPECT_EQ(engine.Convert("かんじ"), (Candidates{"漢字", "幹事", "監事"}));
}

TEST_F(ConversionEngineLearningTest, MostSelectedCandidateComesFirst) {
    Dictionary dict(kTestDictPath);
    LearningStore store;
    store.Record("かんじ", "監事");
    store.Record("かんじ", "監事");
    ConversionEngine engine(dict, &store);

    // 監事だけが選ばれている。残りは辞書の順のまま。
    EXPECT_EQ(engine.Convert("かんじ"), (Candidates{"監事", "漢字", "幹事"}));
}

TEST_F(ConversionEngineLearningTest, HigherCountComesBeforeLowerCount) {
    Dictionary dict(kTestDictPath);
    LearningStore store;
    store.Record("かんじ", "幹事");
    for (int i = 0; i < 3; ++i) store.Record("かんじ", "監事");
    ConversionEngine engine(dict, &store);

    EXPECT_EQ(engine.Convert("かんじ"), (Candidates{"監事", "幹事", "漢字"}));
}

TEST_F(ConversionEngineLearningTest, EqualCountsKeepDictionaryOrder) {
    Dictionary dict(WriteDict("こうえん /公園/講演/後援/公演/\n"));
    LearningStore store;
    // 回数: 公園=0、講演=2、後援=2、公演=1
    for (int i = 0; i < 2; ++i) store.Record("こうえん", "講演");
    for (int i = 0; i < 2; ++i) store.Record("こうえん", "後援");
    store.Record("こうえん", "公演");
    ConversionEngine engine(dict, &store);

    // 講演と後援は同数なので辞書の順(講演が先)。0回の公園が最後。
    EXPECT_EQ(engine.Convert("こうえん"),
              (Candidates{"講演", "後援", "公演", "公園"}));
}

TEST_F(ConversionEngineLearningTest, LearnedWordMissingFromDictionaryIsNotAdded) {
    Dictionary dict(kTestDictPath);
    LearningStore store;
    for (int i = 0; i < 5; ++i) store.Record("かんじ", "完治");  // 辞書に無い語
    ConversionEngine engine(dict, &store);

    EXPECT_EQ(engine.Convert("かんじ"), (Candidates{"漢字", "幹事", "監事"}));
}

TEST_F(ConversionEngineLearningTest, LearningForAnotherReadingDoesNotAffectThisOne) {
    Dictionary dict(kTestDictPath);
    LearningStore store;
    for (int i = 0; i < 3; ++i) store.Record("にほん", "二本");
    ConversionEngine engine(dict, &store);

    EXPECT_EQ(engine.Convert("かんじ"), (Candidates{"漢字", "幹事", "監事"}));
    EXPECT_EQ(engine.Convert("にほん"), (Candidates{"二本", "日本"}));
}

TEST_F(ConversionEngineLearningTest, UnknownReadingStillReturnsEmpty) {
    Dictionary dict(kTestDictPath);
    LearningStore store;
    store.Record("みつからない", "見つからない");  // 辞書に読みごと無い
    ConversionEngine engine(dict, &store);

    EXPECT_TRUE(engine.Convert("みつからない").empty());
}

TEST_F(ConversionEngineLearningTest, RecordsMadeAfterConstructionAreReflected) {
    Dictionary dict(kTestDictPath);
    LearningStore store;
    ConversionEngine engine(dict, &store);  // store は後から更新する
    ASSERT_EQ(engine.Convert("かんじ"), (Candidates{"漢字", "幹事", "監事"}));

    store.Record("かんじ", "幹事");
    EXPECT_EQ(engine.Convert("かんじ"), (Candidates{"幹事", "漢字", "監事"}));

    store.Record("かんじ", "監事");
    store.Record("かんじ", "監事");
    EXPECT_EQ(engine.Convert("かんじ"), (Candidates{"監事", "幹事", "漢字"}));
}

TEST_F(ConversionEngineLearningTest, CandidateBeyondNinthCanMoveToFront) {
    // 10番目以降の候補も、学習すれば先頭に来る。Convert は切り詰めない。
    std::string line = "てすと /";
    Candidates dictionaryOrder;
    for (int i = 1; i <= 12; ++i) {
        std::string word = "候補" + std::string(i < 10 ? "0" : "") + std::to_string(i);
        dictionaryOrder.push_back(word);
        line += word + "/";
    }
    Dictionary dict(WriteDict(line + "\n"));
    ASSERT_EQ(dictionaryOrder.size(), 12u);

    LearningStore store;
    store.Record("てすと", "候補12");
    ConversionEngine engine(dict, &store);

    Candidates expected = {"候補12"};
    for (int i = 1; i <= 11; ++i) expected.push_back(dictionaryOrder[i - 1]);
    EXPECT_EQ(engine.Convert("てすと"), expected);
}

TEST_F(ConversionEngineLearningTest, DuplicateDictionaryCandidatesAreKept) {
    // 同じ読みが2行に分かれていると、Dictionary は候補を連結する。
    // 「幹事」が2回載る。ConversionEngine は重複を除かず、増減もさせない。
    Dictionary dict(WriteDict("かんじ /漢字/幹事/\nかんじ /幹事/監事/\n"));

    ConversionEngine plain(dict);
    ASSERT_EQ(plain.Convert("かんじ"), (Candidates{"漢字", "幹事", "幹事", "監事"}));

    // 重複した2つは同じ回数として扱われ、並んだまま動く。
    LearningStore once;
    once.Record("かんじ", "監事");
    ConversionEngine engineOnce(dict, &once);
    EXPECT_EQ(engineOnce.Convert("かんじ"),
              (Candidates{"監事", "漢字", "幹事", "幹事"}));

    LearningStore twice;
    twice.Record("かんじ", "幹事");
    twice.Record("かんじ", "幹事");
    ConversionEngine engineTwice(dict, &twice);
    EXPECT_EQ(engineTwice.Convert("かんじ"),
              (Candidates{"幹事", "幹事", "漢字", "監事"}));
}
