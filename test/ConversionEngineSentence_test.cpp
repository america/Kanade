// ConversionEngine と文の変換(偽の SentenceConverter)のつなぎ目の受け入れテスト。
//
// 偽の SentenceConverter は、呼ばれた読みを記録して、決めた結果を返す。
// 中心の約束: 読み全体が辞書に1語として載っているときは、文の変換を呼ばず、辞書の候補だけを返すこと。

#include "../include/ConversionEngine.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "../include/Dictionary.h"
#include "../include/LearningStore.h"
#include "../include/SentenceConverter.h"
#include "TempDir.h"

namespace {

const char* kTestDictPath = "test/data/test_dict.txt";
const char* kOkuriDictPath = "test/data/okuri_dict.txt";

using Candidates = std::vector<std::string>;

class FakeSentenceConverter : public SentenceConverter {
public:
    Candidates result;
    mutable std::vector<std::string> calls;

    std::vector<std::string> Convert(const std::string& reading) const override {
        calls.push_back(reading);
        return result;
    }
};

std::string Repeat(const std::string& unit, size_t times) {
    std::string text;
    for (size_t i = 0; i < times; ++i) {
        text += unit;
    }
    return text;
}

}  // namespace

// ---------------------------------------------------------------------------
// 順を変えない
// ---------------------------------------------------------------------------

TEST(ConversionEngineSentenceTest, WholeWordReadingsAreUnchangedAndTheConverterIsNotCalled) {
    Dictionary dictionary(kTestDictPath);
    FakeSentenceConverter fake;
    fake.result = {"文の候補"};
    ConversionEngine without(dictionary);
    ConversionEngine with(dictionary, nullptr, &fake);

    for (const char* reading : {"かんじ", "にほん"}) {
        EXPECT_EQ(with.Convert(reading), without.Convert(reading)) << reading;
    }
    EXPECT_TRUE(fake.calls.empty());
}

TEST(ConversionEngineSentenceTest, UserDictionaryReadingsAreWholeWordsToo) {
    TempDir dir;
    dir.WriteFile("user.txt", "あたらしい /新/\n");
    Dictionary dictionary(kTestDictPath);
    dictionary.SetUserDictionaryPath(dir.File("user.txt"));
    FakeSentenceConverter fake;
    fake.result = {"文の候補"};
    ConversionEngine engine(dictionary, nullptr, &fake);

    EXPECT_EQ(engine.Convert("あたらしい"), (Candidates{"新"}));
    EXPECT_TRUE(fake.calls.empty());
}

TEST(ConversionEngineSentenceTest, WithoutASentenceConverterNothingChanges) {
    Dictionary dictionary(kTestDictPath);
    ConversionEngine engine(dictionary);
    EXPECT_TRUE(engine.Convert("ほんがすいたい").empty());
}

// ---------------------------------------------------------------------------
// 文の候補が先頭に来る
// ---------------------------------------------------------------------------

TEST(ConversionEngineSentenceTest, SentenceCandidatesComeFirst) {
    Dictionary dictionary(kTestDictPath);
    FakeSentenceConverter fake;
    fake.result = {"A", "B"};
    ConversionEngine engine(dictionary, nullptr, &fake);

    EXPECT_EQ(engine.Convert("ほんがすいたい"), (Candidates{"A", "B"}));
    EXPECT_EQ(fake.calls, (Candidates{"ほんがすいたい"}));
}

TEST(ConversionEngineSentenceTest, ASentenceCandidateEqualToAnOkuriCandidateIsKeptOnceAtTheFront) {
    Dictionary dictionary(kOkuriDictPath);
    ConversionEngine baselineEngine(dictionary);
    const Candidates baseline = baselineEngine.Convert("かきます");
    ASSERT_NE(std::find(baseline.begin(), baseline.end(), "書きます"), baseline.end());

    FakeSentenceConverter fake;
    fake.result = {"書きます", "X"};
    ConversionEngine engine(dictionary, nullptr, &fake);
    const Candidates result = engine.Convert("かきます");

    ASSERT_GE(result.size(), 2u);
    EXPECT_EQ(result[0], "書きます");
    EXPECT_EQ(result[1], "X");
    EXPECT_EQ(std::count(result.begin(), result.end(), "書きます"), 1);

    // 残りは、辞書の候補から 書きます を除いたものと、同じ並び。
    Candidates rest(result.begin() + 2, result.end());
    Candidates expectedRest;
    for (const std::string& candidate : baseline) {
        if (candidate != "書きます") {
            expectedRest.push_back(candidate);
        }
    }
    EXPECT_EQ(rest, expectedRest);
}

TEST(ConversionEngineSentenceTest, LearningStillReordersSentenceCandidates) {
    Dictionary dictionary(kTestDictPath);
    LearningStore learning;
    FakeSentenceConverter fake;
    fake.result = {"A", "B", "C"};
    ConversionEngine engine(dictionary, &learning, &fake);

    EXPECT_EQ(engine.Convert("ほんがすいたい"), (Candidates{"A", "B", "C"}));
    ASSERT_TRUE(learning.Record("ほんがすいたい", "C"));
    EXPECT_EQ(engine.Convert("ほんがすいたい"), (Candidates{"C", "A", "B"}));
}

// ---------------------------------------------------------------------------
// 対象の読み: 2文字以上60文字以下で、文の変換に使える字だけでできている
// ---------------------------------------------------------------------------

class EligibilityTest : public ::testing::Test {
protected:
    // 読みが対象なら、偽物が1回呼ばれて、その結果が返る。対象外なら、呼ばれない。
    bool IsCalledFor(const std::string& reading) {
        Dictionary dictionary(kTestDictPath);
        FakeSentenceConverter fake;
        fake.result = {"文"};
        ConversionEngine engine(dictionary, nullptr, &fake);
        const Candidates result = engine.Convert(reading);
        const bool called = !fake.calls.empty();
        EXPECT_EQ(result.empty(), !called) << reading;
        return called;
    }
};

TEST_F(EligibilityTest, TwoHiraganaAreEligibleAndOneIsNot) {
    EXPECT_TRUE(IsCalledFor("ああ"));
    EXPECT_FALSE(IsCalledFor("あ"));
}

TEST_F(EligibilityTest, SixtyCharactersAreEligibleAndSixtyOneAreNot) {
    EXPECT_TRUE(IsCalledFor(Repeat("あ", 60)));
    EXPECT_FALSE(IsCalledFor(Repeat("あ", 61)));
}

TEST_F(EligibilityTest, TheLengthIsCountedInCharactersNotBytes) {
    // 20文字 = 60バイト。30文字 = 90バイト。どちらも対象。
    EXPECT_TRUE(IsCalledFor(Repeat("あ", 20)));
    EXPECT_TRUE(IsCalledFor(Repeat("あ", 30)));
}

TEST_F(EligibilityTest, TheLongVowelMarkIsAllowed) {
    EXPECT_TRUE(IsCalledFor("らーめん"));
}

TEST_F(EligibilityTest, SmallKanaAndNAndVuAreAllowed) {
    EXPECT_TRUE(IsCalledFor("きゃっとゔぁん"));
    EXPECT_TRUE(IsCalledFor("ぁぃぅぇぉゎゕゖ"));
}

TEST_F(EligibilityTest, IterationMarksAreNotAllowed) {
    EXPECT_FALSE(IsCalledFor("ゝゝ"));
    EXPECT_FALSE(IsCalledFor("あゞ"));
}

// 漢字、カタカナ、全角の数字、全角の英字は、対象にしない。
TEST_F(EligibilityTest, OtherCharactersAreNotAllowed) {
    EXPECT_FALSE(IsCalledFor("かんじをかく漢字"));
    EXPECT_FALSE(IsCalledFor("カタカナ"));
    EXPECT_FALSE(IsCalledFor("あいう１"));
    EXPECT_FALSE(IsCalledFor("ａｂｃＡＢＣ"));
    EXPECT_FALSE(IsCalledFor(""));
}

// 句読点6文字(、。？！「」)を含む読みは、対象。「かんじ」は辞書に1語として載っているが、
// 「かんじ、」は載っていないので、文の変換が呼ばれる。
TEST_F(EligibilityTest, TheSixPunctuationCharactersAreAllowed) {
    for (const char* reading : {"かんじ、", "かんじ。", "かんじ？", "かんじ！", "「かんじ", "かんじ」", "あいう。"}) {
        EXPECT_TRUE(IsCalledFor(reading)) << reading;
    }
}

// 全角の「，」(U+FF0C)と「．」(U+FF0E)も、許す文字。Composition::Reading は、これらを半角(, .)にするが、
// Composition を通らない呼び出し(本物のデータの照合)でも、同じ判定になるように、許す。
TEST_F(EligibilityTest, FullWidthCommaAndPeriodAreAllowed) {
    EXPECT_TRUE(IsCalledFor("かんじ，"));
    EXPECT_TRUE(IsCalledFor("かんじ．"));
}

// 句読点も1文字と数える(2〜60文字のまま)。
TEST_F(EligibilityTest, APunctuationMarkCountsAsOneCharacter) {
    EXPECT_TRUE(IsCalledFor(Repeat("あ", 59) + "。"));
    EXPECT_FALSE(IsCalledFor(Repeat("あ", 60) + "。"));
}

// ---------------------------------------------------------------------------
// 数字・記号の読み
// 半角の数字・英字・記号(, . - + * / = ( ) < >)と、全角の ， ． − は、文の変換の対象。
// 全角の数字・英字と、ほかの全角の記号は、対象にしない。
// ---------------------------------------------------------------------------

TEST_F(EligibilityTest, HalfWidthDigitsAndSignsAreAllowed) {
    for (const char* reading : {"あいう1", "1.5", "かんじ(", "x(1)", "100えん", "1,000", "1-2"}) {
        EXPECT_TRUE(IsCalledFor(reading)) << reading;
    }
}

TEST_F(EligibilityTest, FullWidthDigitsAreNotAllowed) {
    for (const char* reading : {"あいう１", "かんじ％", "あいうＡ", "かんじ＊"}) {
        EXPECT_FALSE(IsCalledFor(reading)) << reading;
    }
}

// 数字は、1文字と数える(2〜60文字のまま)。
TEST_F(EligibilityTest, ADigitCountsAsOneCharacter) {
    EXPECT_TRUE(IsCalledFor("0あ"));
    EXPECT_FALSE(IsCalledFor("0"));
    EXPECT_TRUE(IsCalledFor(Repeat("1", 60)));
    EXPECT_FALSE(IsCalledFor(Repeat("1", 61)));
}
