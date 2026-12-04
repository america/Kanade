// MakeSuggestQuery(入力中の文字列から、候補を引く問い合わせを作る)の受け入れテスト。
//
// key は候補を引く読み、base は打ちかけを除いた読み、pending は打ちかけのローマ字。
// 打ちかけが画面に仮名で見えているとき(n の「ん」)は、key に入る。英字で見えているときは、入らない。

#include "SuggestTestUtil.h"

#include <gtest/gtest.h>

#include <string>

namespace {

class SuggestQueryTest : public ::testing::Test {
protected:
    // キーを1つずつ打つ。大文字は、Shift を押して打った英字。
    void Type(const std::string& keys) {
        for (const char key : keys) {
            composition_.Type(key);
        }
    }

    void ExpectQuery(const std::string& key, const std::string& base,
                     const std::string& pending) {
        SuggestQuery query;
        ASSERT_TRUE(MakeSuggestQuery(composition_, &query)) << composition_.Preedit();
        EXPECT_EQ(query.key, key);
        EXPECT_EQ(query.base, base);
        EXPECT_EQ(query.pending, pending);
    }

    void ExpectNoQuery() {
        SuggestQuery query;
        EXPECT_FALSE(MakeSuggestQuery(composition_, &query)) << composition_.Preedit();
    }

    RomajiConverter converter_;
    Composition composition_{converter_};
};

TEST_F(SuggestQueryTest, AKanaOnlyInputIsUsedAsItIs) {
    Type("arigato");
    ExpectQuery("ありがと", "ありがと", "");
}

TEST_F(SuggestQueryTest, APendingConsonantIsLeftOutOfTheKey) {
    Type("arigat");
    ExpectQuery("ありが", "ありが", "t");
}

TEST_F(SuggestQueryTest, APendingNShownAsKanaIsInTheKeyButNotInTheBase) {
    Type("hon");
    ExpectQuery("ほん", "ほ", "n");
}

TEST_F(SuggestQueryTest, TheLongVowelMarkIsAllowed) {
    Type("ra-men");
    ExpectQuery("らーめん", "らーめ", "n");
}

TEST_F(SuggestQueryTest, APendingConsonantAfterTheSmallTsu) {
    Type("kakk");
    ExpectQuery("かっ", "かっ", "k");
}

TEST_F(SuggestQueryTest, ALoneNIsAQueryForTheKanaOnTheScreen) {
    Type("n");
    ExpectQuery("ん", "", "n");
}

TEST_F(SuggestQueryTest, PunctuationAmongKanaIsAllowed) {
    Type("kyouha,");
    ExpectQuery("きょうは、", "きょうは、", "");
}

TEST_F(SuggestQueryTest, AnEmptyInputHasNoQuery) { ExpectNoQuery(); }

TEST_F(SuggestQueryTest, OnlyConsonantsHaveNoQuery) {
    Type("ky");
    ExpectNoQuery();
}

TEST_F(SuggestQueryTest, OnlyPunctuationHasNoQuery) {
    Type(",");
    ExpectNoQuery();
}

TEST_F(SuggestQueryTest, OnlyTheLongVowelMarkHasNoQuery) {
    Type("-");
    ExpectNoQuery();
}

TEST_F(SuggestQueryTest, EnglishLettersHaveNoQuery) {
    Type("Hello");
    ExpectNoQuery();
}

TEST_F(SuggestQueryTest, ADigitHasNoQuery) {
    Type("ka");
    composition_.InsertLiteral("０");
    ExpectNoQuery();
}

// 入力中の表示は、数字のあとの 、 。 を
// ， ． に直す(Composition::Preedit)。MakeSuggestQuery は、その表示を使う(src/Suggester.cpp の picture)が、
// 数字があるので、問い合わせを作らない。
TEST_F(SuggestQueryTest, ADecimalDigitHasNoQuery) {
    composition_.InsertLiteral("１");
    composition_.InsertLiteral("。");
    composition_.InsertLiteral("５");
    ASSERT_EQ(composition_.Preedit(), "１．５");
    ExpectNoQuery();
}

TEST_F(SuggestQueryTest, OtherSymbolsHaveNoQuery) {
    Type("kaz.");
    ASSERT_EQ(composition_.Preedit(), "か…");
    ExpectNoQuery();
}

TEST_F(SuggestQueryTest, TheCursorInTheMiddleUsesTheWholeInput) {
    Type("kanji");
    composition_.MoveLeft();
    ExpectQuery("かんじ", "かんじ", "");
}

TEST_F(SuggestQueryTest, APendingConsonantInTheMiddleHasNoQuery) {
    Type("kanji");
    composition_.MoveHome();
    Type("k");
    ASSERT_EQ(composition_.Preedit(), "kかんじ");
    ExpectNoQuery();
}

// 打ちかけが画面で仮名(ん)でも、途中にあれば、問い合わせは無い。
TEST_F(SuggestQueryTest, APendingNInTheMiddleHasNoQuery) {
    Type("kanji");
    composition_.MoveHome();
    Type("n");
    ASSERT_EQ(composition_.Preedit(), "んかんじ");
    ExpectNoQuery();
}

}  // namespace
