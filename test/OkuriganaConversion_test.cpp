// ConversionEngine の、送り仮名の候補の受け入れテスト。
//
// 2種類:
//   - 固定の辞書(test/data/okuri_dict.txt)で、並びの規則を細かく確かめる。
//   - 本物の辞書(data/SKK-JISYO.L)で、実際の単語の先頭の候補を確かめる。
//     辞書が無いときは、GTEST_SKIP() で飛ばす。

#include "../include/ConversionEngine.h"

#include <gtest/gtest.h>

#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "../include/Dictionary.h"
#include "../include/LearningStore.h"

namespace {

const char* kOkuriDictPath = "test/data/okuri_dict.txt";
const char* kRealDictPath = "data/SKK-JISYO.L";

using Candidates = std::vector<std::string>;

}  // namespace

// ---------------------------------------------------------------------------
// 固定の辞書
// ---------------------------------------------------------------------------

class OkuriganaConversionTest : public ::testing::Test {
protected:
    Dictionary dict_{kOkuriDictPath};
};

TEST_F(OkuriganaConversionTest, OkuriCandidatesGoAfterTheFirstThreeWordCandidates) {
    // かく の単語の候補は [核, 格, 各, 角, 画]。先頭3件の次に、送り仮名の候補 [書く, 掛く, 欠く]。
    ConversionEngine engine(dict_);
    EXPECT_EQ(engine.Convert("かく"),
              (Candidates{"核", "格", "各", "書く", "掛く", "欠く", "角", "画"}));
}

TEST_F(OkuriganaConversionTest, FewerThanThreeWordCandidatesAreAllKeptFirst) {
    // かった の単語の候補は [勝田, 刈田] の2件。その全部の次に、送り仮名の候補。
    ConversionEngine engine(dict_);
    EXPECT_EQ(engine.Convert("かった"),
              (Candidates{"勝田", "刈田", "勝った", "買った", "飼った"}));
}

TEST_F(OkuriganaConversionTest, NoWordCandidatesGivesOnlyOkuriCandidates) {
    ConversionEngine engine(dict_);
    EXPECT_EQ(engine.Convert("かきます"), (Candidates{"書きます", "掛きます", "欠きます"}));
}

TEST_F(OkuriganaConversionTest, OkuriCandidateAlreadyInTheWordListIsDropped) {
    // かんじ の単語の候補は [漢字, 幹事, 監事, 感じ]。自然な送り仮名の [感じ, 観じ] のうち、感じ は
    // 捨てる(単語側の位置のまま)。観じ だけが、先頭3件の次に入る。
    // 自然でない [兼んじ, 噛んじ, 彼んじ](か|んじ)は、単語の候補の全部のあと(最後)。
    ConversionEngine engine(dict_);
    EXPECT_EQ(engine.Convert("かんじ"),
              (Candidates{"漢字", "幹事", "監事", "観じ", "感じ", "兼んじ", "噛んじ", "彼んじ"}));
}

TEST_F(OkuriganaConversionTest, UnnaturalEndingCandidatesGoAfterAllWordCandidates) {
    // 単語の候補が4件以上あるとき、自然でない送り仮名の候補は、4件目以降の単語の候補よりも後。
    // (「かんじ」の1ページ目に、無意味な候補が並ばないため)
    ConversionEngine engine(dict_);
    const Candidates candidates = engine.Convert("かんじ");
    ASSERT_EQ(candidates.size(), 8u);
    EXPECT_EQ(candidates[4], "感じ");   // 単語の4件目(観じ の分、1つ後ろにずれる)
    EXPECT_EQ(candidates[5], "兼んじ");  // その次から、自然でない候補
}

TEST_F(OkuriganaConversionTest, WithoutWordCandidatesNaturalComesBeforeUnnatural) {
    ConversionEngine engine(dict_);
    EXPECT_EQ(engine.Convert("いきます"),
              (Candidates{"行きます", "生きます", "活きます", "息ます"}));
}

TEST_F(OkuriganaConversionTest, UnknownReadingStillReturnsEmpty) {
    ConversionEngine engine(dict_);
    EXPECT_TRUE(engine.Convert("みつからない").empty());
}

TEST_F(OkuriganaConversionTest, ReadingWithRomajiIsUnchanged) {
    // 「かk」は、固定の辞書の見出し語そのもの。ひらがな以外が混ざった読みには、
    // 送り仮名の候補を足さない。
    ConversionEngine engine(dict_);
    EXPECT_EQ(engine.Convert("かk"), (Candidates{"書", "掛", "欠"}));
}

TEST_F(OkuriganaConversionTest, NullLearningStoreGivesTheSameOrder) {
    ConversionEngine without(dict_);
    ConversionEngine withNull(dict_, nullptr);
    EXPECT_EQ(withNull.Convert("かく"), without.Convert("かく"));
}

TEST_F(OkuriganaConversionTest, EmptyLearningStoreGivesTheSameOrder) {
    LearningStore learning;
    ConversionEngine without(dict_);
    ConversionEngine engine(dict_, &learning);
    EXPECT_EQ(engine.Convert("かく"), without.Convert("かく"));
    EXPECT_EQ(engine.Convert("かんじ"), without.Convert("かんじ"));
}

TEST_F(OkuriganaConversionTest, LearningMovesAnOkuriCandidateToTheFront) {
    LearningStore learning;
    ASSERT_TRUE(learning.Record("かきます", "掛きます"));
    ConversionEngine engine(dict_, &learning);
    EXPECT_EQ(engine.Convert("かきます"), (Candidates{"掛きます", "書きます", "欠きます"}));
}

TEST_F(OkuriganaConversionTest, LearningKeyIsTheWholeReadingAndTheWholeCandidate) {
    // 学習は、(読み全体, 候補全体)。(かく, 書く) を覚えると、書く が先頭に来て、残りは元の順。
    LearningStore learning;
    ASSERT_TRUE(learning.Record("かく", "書く"));
    ConversionEngine engine(dict_, &learning);
    EXPECT_EQ(engine.Convert("かく"),
              (Candidates{"書く", "核", "格", "各", "掛く", "欠く", "角", "画"}));
}

TEST_F(OkuriganaConversionTest, LearningForAnotherReadingDoesNotAffectIt) {
    // (か, 書) は、別の読み。かく の並びを変えない。
    LearningStore learning;
    ASSERT_TRUE(learning.Record("か", "書"));
    ASSERT_TRUE(learning.Record("かきます", "書きます"));
    ConversionEngine engine(dict_, &learning);
    ConversionEngine without(dict_);
    EXPECT_EQ(engine.Convert("かく"), without.Convert("かく"));
}

TEST_F(OkuriganaConversionTest, LearnedCandidateMissingFromBothListsIsNotAdded) {
    LearningStore learning;
    ASSERT_TRUE(learning.Record("かきます", "描きます"));  // 固定の辞書の かk には 描 が無い
    ConversionEngine engine(dict_, &learning);
    EXPECT_EQ(engine.Convert("かきます"), (Candidates{"書きます", "掛きます", "欠きます"}));
}

TEST_F(OkuriganaConversionTest, RecordsMadeAfterConstructionAreReflected) {
    LearningStore learning;
    ConversionEngine engine(dict_, &learning);
    ASSERT_EQ(engine.Convert("かきます"), (Candidates{"書きます", "掛きます", "欠きます"}));
    ASSERT_TRUE(learning.Record("かきます", "欠きます"));
    EXPECT_EQ(engine.Convert("かきます"), (Candidates{"欠きます", "書きます", "掛きます"}));
}

// ---------------------------------------------------------------------------
// 本物の辞書(data/SKK-JISYO.L)。何も見つからないことが無いよう、実データの先頭の候補を確かめる。
// 本物の辞書(SKK-JISYO.L)の候補順の検証。
// ---------------------------------------------------------------------------

class OkuriganaRealDictionaryTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        std::ifstream file(kRealDictPath);
        if (file.is_open()) {
            dict_ = std::make_unique<Dictionary>(kRealDictPath);
        }
    }

    static void TearDownTestSuite() { dict_.reset(); }

    void SetUp() override {
        if (!dict_) {
            GTEST_SKIP() << "Dictionary not found: " << kRealDictPath;
        }
    }

    Candidates Run(const std::string& reading) const {
        ConversionEngine engine(*dict_);
        return engine.Convert(reading);
    }

    // 先頭の候補。無ければ空文字列。
    std::string First(const std::string& reading) const {
        const Candidates candidates = Run(reading);
        return candidates.empty() ? std::string() : candidates.front();
    }

    static std::unique_ptr<Dictionary> dict_;
};

std::unique_ptr<Dictionary> OkuriganaRealDictionaryTest::dict_;

TEST_F(OkuriganaRealDictionaryTest, VerbsWithPoliteEndings) {
    EXPECT_EQ(First("かきます"), "書きます");
    EXPECT_EQ(First("いきます"), "行きます");
    EXPECT_EQ(First("みました"), "見ました");
    EXPECT_EQ(First("たべました"), "食べました");
    EXPECT_EQ(First("かちました"), "勝ちました");
}

TEST_F(OkuriganaRealDictionaryTest, VerbsWithOnbinEndings) {
    EXPECT_EQ(First("よんだ"), "読んだ");
    EXPECT_EQ(First("のんだ"), "飲んだ");
    EXPECT_EQ(First("あそんだ"), "遊んだ");
}

TEST_F(OkuriganaRealDictionaryTest, AdjectivesAndTeForm) {
    EXPECT_EQ(First("あたらしい"), "新しい");
    EXPECT_EQ(First("うつくしい"), "美しい");
    EXPECT_EQ(First("おおきい"), "大きい");
    EXPECT_EQ(First("つよい"), "強い");
    EXPECT_EQ(First("かんがえて"), "考えて");
}

TEST_F(OkuriganaRealDictionaryTest, DictionaryFormVerbIsOnTheFirstPage) {
    // かく の単語の候補は 核・格・各・角… と多い。先頭3件の次の4番目に 書く が来る。
    const Candidates candidates = Run("かく");
    ASSERT_GE(candidates.size(), 4u);
    EXPECT_EQ(candidates[0], "核");
    EXPECT_EQ(candidates[1], "格");
    EXPECT_EQ(candidates[2], "各");
    EXPECT_EQ(candidates[3], "書く");
}

TEST_F(OkuriganaRealDictionaryTest, SokuonVerbComesAfterTheTwoWordCandidates) {
    const Candidates candidates = Run("かった");
    ASSERT_GE(candidates.size(), 4u);
    EXPECT_EQ(candidates[0], "勝田");
    EXPECT_EQ(candidates[1], "刈田");
    EXPECT_EQ(candidates[2], "勝った");
    EXPECT_EQ(candidates[3], "買った");
}

TEST_F(OkuriganaRealDictionaryTest, WordsThatAreNotConjugatedKeepTheirWordCandidatesFirst) {
    const Candidates candidates = Run("かんじ");
    ASSERT_GE(candidates.size(), 3u);
    EXPECT_EQ(candidates[0], "漢字");
    EXPECT_EQ(candidates[1], "幹事");
    EXPECT_EQ(candidates[2], "監事");
}

TEST_F(OkuriganaRealDictionaryTest, NonsenseOkuriCandidatesDoNotPushWordCandidatesOffThePage) {
    // 本物の辞書を使うテストで見つかった不具合の再発防止。かんじ の単語の候補12件は、
    // 先頭3件のあとに 観じ(自然な送り仮名の候補)が1件入るだけで、全部が最初の13件に収まる。
    // 兼んじ・噛んじ のような自然でない候補は、そのあと。
    const Candidates candidates = Run("かんじ");
    ASSERT_GE(candidates.size(), 14u);
    EXPECT_EQ(candidates[3], "観じ");
    EXPECT_EQ(candidates[4], "感じ");
    EXPECT_EQ(candidates[12], "完児");  // 辞書の12件目(最後)
    EXPECT_EQ(candidates[13], "兼んじ");
}

TEST_F(OkuriganaRealDictionaryTest, AWordWithoutOkuriCandidatesIsUnchanged) {
    // しどう は、辞書の候補が12件ちょうど。送り仮名の候補は出ない(ページ送りのテストでも使う)。
    const Candidates candidates = Run("しどう");
    ASSERT_EQ(candidates.size(), 12u);
    EXPECT_EQ(candidates.front(), "指導");
    EXPECT_EQ(candidates[9], "師道");
    EXPECT_EQ(candidates.back(), "示導");
}

TEST_F(OkuriganaRealDictionaryTest, ASentenceIsStillNotConverted) {
    EXPECT_TRUE(Run("きょうはてんきがいい").empty());
}
