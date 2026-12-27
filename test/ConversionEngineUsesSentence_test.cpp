// 文の変換(2段目)の受け入れテスト: ConversionEngine::UsesSentenceConversion。
// 仕様は ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-segment.md「4.5」。
//
// UsesSentenceConversion(読み) が true になる条件は、Convert が文の候補を足す条件と、同じ:
// 文の変換の変換器がある、かつ、Dictionary::Lookup(読み) が空、かつ、読みが IsEligibleReading の字
// (ひらがな、ー、、。？！「」、半角の数字・英字・記号(0-9 A-Z a-z , . - + * / = ( ) < >)、全角の ， ． −)で
// 2〜60文字、かつ、読みに ー・半角の対象の字・，．− が含まれるときは、Convert の結論(文の候補の1位)の
// 先頭の1文字が、読みの1文字目と違う(実装 ime-20261129。~/opencode-reports/spec-draft.md D7〜D10)。
// 判定は、偽の SentenceConverter が Convert で呼ばれるか、で突き合わせる
// (ConversionEngineSentence_test.cpp の EligibilityTest と同じ作り)。
// 偽の SentenceConverter は、呼ばれた読みを記録する。UsesSentenceConversion 自身は、Convert を
// 呼ばない(結論は Conclusion で取る。偽物の Conclusion は、既定の実装で、変換せずに空を返す)。

#include "../include/ConversionEngine.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../include/Dictionary.h"
#include "../include/LearningStore.h"
#include "../include/MozcData.h"
#include "../include/SentenceConverter.h"
#include "TempDir.h"

namespace {

const char* kTestDictPath = "test/data/test_dict.txt";

class FakeSentenceConverter : public SentenceConverter {
public:
    mutable std::vector<std::string> calls;

    std::vector<std::string> Convert(const std::string& reading) const override {
        calls.push_back(reading);
        return {"文"};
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

TEST(UsesSentenceConversionTest, IsTrueForAnEligibleReadingThatIsNotInTheDictionary) {
    Dictionary dictionary(kTestDictPath);
    FakeSentenceConverter fake;
    ConversionEngine engine(dictionary, nullptr, &fake);
    EXPECT_TRUE(engine.UsesSentenceConversion("ほんがすいたい"));
}

TEST(UsesSentenceConversionTest, IsFalseWithoutASentenceConverter) {
    Dictionary dictionary(kTestDictPath);
    ConversionEngine without(dictionary);
    EXPECT_FALSE(without.UsesSentenceConversion("ほんがすいたい"));
    ConversionEngine withLearningOnly(dictionary, nullptr, nullptr);
    EXPECT_FALSE(withLearningOnly.UsesSentenceConversion("ほんがすいたい"));
}

TEST(UsesSentenceConversionTest, IsFalseWhenTheWholeReadingIsInTheDictionary) {
    Dictionary dictionary(kTestDictPath);
    FakeSentenceConverter fake;
    ConversionEngine engine(dictionary, nullptr, &fake);
    EXPECT_FALSE(engine.UsesSentenceConversion("かんじ"));
    EXPECT_FALSE(engine.UsesSentenceConversion("にほん"));
}

TEST(UsesSentenceConversionTest, IsFalseWhenTheWholeReadingIsInTheUserDictionary) {
    TempDir dir;
    dir.WriteFile("user.txt", "あたらしい /新/\n");
    Dictionary dictionary(kTestDictPath);
    FakeSentenceConverter fake;
    ConversionEngine engine(dictionary, nullptr, &fake);
    EXPECT_TRUE(engine.UsesSentenceConversion("あたらしい"));
    dictionary.SetUserDictionaryPath(dir.File("user.txt"));
    EXPECT_FALSE(engine.UsesSentenceConversion("あたらしい"));
}

TEST(UsesSentenceConversionTest, DoesNotCallTheSentenceConverter) {
    Dictionary dictionary(kTestDictPath);
    FakeSentenceConverter fake;
    ConversionEngine engine(dictionary, nullptr, &fake);
    engine.UsesSentenceConversion("ほんがすいたい");
    engine.UsesSentenceConversion("かんじ");
    EXPECT_TRUE(fake.calls.empty());
}

// ---------------------------------------------------------------------------
// 数字・記号の読み(実装: ime-20261129。~/opencode-reports/spec-draft.md D7〜D10)
//
// 文の変換の対象になる字を、ConversionEngine::IsEligibleReading で直接確かめる(前は、無名の
// 名前空間の IsSentenceTarget で、テストから呼べなかった。D10 で、public の static にする)。
// 足す字: 半角の数字 0-9、半角の英字 A-Z a-z、半角の記号 , . - + * / = ( ) < >、
// 全角の ， ． −(Composition::Reading は、これらを、さらに半角にする。D7)。
// 足さない字: 全角の数字、全角の英字、ほかの全角の記号、全角の空白。
// ---------------------------------------------------------------------------

TEST(UsesSentenceConversionTest, IsEligibleReadingTakesHalfWidthDigitsAndSigns) {
    for (const char* reading : {"あいう1", "100えん", "1.5", "1,000", "1-2", "かんじ(", "x(1)",
                                "12", "1,234.5", "かんじ，", "かんじ．", "かんじ−", "かんじ+(",
                                "あー", "ー1", "ABC", "a+b=c", "1<2>3"}) {
        EXPECT_TRUE(ConversionEngine::IsEligibleReading(reading)) << reading;
    }
}

TEST(UsesSentenceConversionTest, IsEligibleReadingLeavesFullWidthDigitsAndOtherSymbolsOut) {
    for (const char* reading : {"あいう１", "かんじ％", "かんじ〜", "かんじ・", "あいうＡ",
                                "あいう　", "かんじ＊", "かんじ＋", "あいう－", "あいう％"}) {
        EXPECT_FALSE(ConversionEngine::IsEligibleReading(reading)) << reading;
    }
}

// 数字・記号も、1文字と数える(2〜60文字のまま)。全角の ， も、1文字。
TEST(UsesSentenceConversionTest, ADigitCountsAsOneCharacter) {
    EXPECT_TRUE(ConversionEngine::IsEligibleReading("0あ"));
    EXPECT_FALSE(ConversionEngine::IsEligibleReading("0"));
    EXPECT_TRUE(ConversionEngine::IsEligibleReading(Repeat("1", 60)));
    EXPECT_FALSE(ConversionEngine::IsEligibleReading(Repeat("1", 61)));
    EXPECT_TRUE(ConversionEngine::IsEligibleReading(Repeat("１、", 30)));  // 60文字
    EXPECT_FALSE(ConversionEngine::IsEligibleReading(Repeat("１、", 30) + "a"));
}

// D9: 文の変換(文節に切る)は、Convert の結論(文の候補の1位)の先頭の1文字が、読みの先頭の
// 1文字と違うときにだけ使う。先頭を見るのは、読みに ー・半角の対象の字・，．− が含まれるときだけ
// (ひらがなと句読点6文字だけの読みは、今までのまま。spec-draft.md 3.2 のトリガ)。
// 実測の結論(~/opencode-reports/spec-draft.md 7.。本物の Mozc のデータと data/SKK-JISYO.L)から、
// 次の値を固定した:
//   1.5(1.5)/1-2(1-2)/1,000(1,0zero0)/-1(-1)/1,234.5(1,2three4.5)/あー(あー) は、先頭が同じ → false
//   08(zero8)/100えん(hundred園)/かんじ((感じ()/いち(1)(1(1)/12.34(twelve.3four) は、違う → true
//   12(twelve)/15(fifteen)/0(0) は、辞書に1語があるので false
// 本物のデータが無ければ、GTEST_SKIP()。
TEST(UsesSentenceConversionTest, TheWholeConclusionIsNotASentence) {
    const char* directory = std::getenv("KANADE_TEST_MOZC_DATA");
    if (directory == nullptr || directory[0] == '\0') {
        GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
    }
    std::string error;
    std::shared_ptr<MozcData> data = MozcData::Load(directory, &error);
    ASSERT_NE(data, nullptr) << error;
    Dictionary dictionary("data/SKK-JISYO.L");
    MozcSentenceConverter sentence(*data, &dictionary);
    ConversionEngine engine(dictionary, nullptr, &sentence);

    // 先頭の1文字が、読みと同じ(文の変換を使わない)。"08" は文頭・文末罰則適用後に "0eight" となるため含める。
    for (const char* reading : {"1.5", "1-2", "1,000", "-1", "1,234.5", "あー", "08"}) {
        EXPECT_FALSE(engine.UsesSentenceConversion(reading)) << reading;
    }
    // 先頭の1文字が、読みと違う(文の変換を使う)。
    for (const char* reading : {"100えん", "かんじ(", "いち(1)", "12.34"}) {
        EXPECT_TRUE(engine.UsesSentenceConversion(reading)) << reading;
    }
    // ひらがなを含み、結論全体が読みと違う(数字で始まっても文の変換を使う)。
    for (const char* reading : {"1じかん", "2ふん", "3がつ"}) {
        EXPECT_TRUE(engine.UsesSentenceConversion(reading)) << reading;
    }
    const std::vector<std::string> oneHour = engine.Convert("1じかん");
    ASSERT_FALSE(oneHour.empty());
    EXPECT_EQ(oneHour.front(), "1時間");
    // 辞書に1語がある読み(先頭の1文字は見る前。今と同じ)。
    for (const char* reading : {"12", "15", "0"}) {
        EXPECT_FALSE(dictionary.Lookup(reading).empty()) << reading;
        EXPECT_FALSE(engine.UsesSentenceConversion(reading)) << reading;
    }
    // Convert も、同じ判定を使う(文の候補を足すのは、UsesSentenceConversion が true のときだけ)。
    EXPECT_EQ(engine.Convert("1.5"), dictionary.Lookup("1.5"));  // 文の候補なし(どちらも空)
    const std::vector<std::string> twelve34 = engine.Convert("12.34");
    EXPECT_NE(std::find(twelve34.begin(), twelve34.end(), "twelve.3four"), twelve34.end());
}

TEST(UsesSentenceConversionTest, TheLengthLimitsAreInCharactersNotBytes) {
    Dictionary dictionary(kTestDictPath);
    FakeSentenceConverter fake;
    ConversionEngine engine(dictionary, nullptr, &fake);
    EXPECT_FALSE(engine.UsesSentenceConversion(""));
    EXPECT_FALSE(engine.UsesSentenceConversion("あ"));
    EXPECT_TRUE(engine.UsesSentenceConversion("ああ"));
    EXPECT_TRUE(engine.UsesSentenceConversion(Repeat("あ", 20)));  // 60バイト
    EXPECT_TRUE(engine.UsesSentenceConversion(Repeat("あ", 30)));  // 90バイト
    EXPECT_TRUE(engine.UsesSentenceConversion(Repeat("あ", 60)));
    EXPECT_FALSE(engine.UsesSentenceConversion(Repeat("あ", 61)));
}

// 実装(ime-20261129)で、半角の数字・英字・記号と、全角の ， ． − を許した
// (IsEligibleReadingTakesHalfWidthDigitsAndSigns)。全角の数字は、許さない。
TEST(UsesSentenceConversionTest, TheCharactersThatTheReadingMayUse) {
    Dictionary dictionary(kTestDictPath);
    FakeSentenceConverter fake;
    ConversionEngine engine(dictionary, nullptr, &fake);

    // 許す: ひらがな(U+3041〜U+3096。小書き、ん、ゔ を含む)と、ー(U+30FC)。
    EXPECT_TRUE(engine.UsesSentenceConversion("らーめん"));
    EXPECT_TRUE(engine.UsesSentenceConversion("きゃっとゔぁん"));
    EXPECT_TRUE(engine.UsesSentenceConversion("ぁぃぅぇぉゎゕゖ"));
    EXPECT_TRUE(engine.UsesSentenceConversion("\xE3\x81\x81\xE3\x82\x96"));  // U+3041 U+3096
    EXPECT_TRUE(engine.UsesSentenceConversion("\xE3\x81\x82\xE3\x83\xBC"));  // あ U+30FC
    // 2026-11-24 に足した: 句読点6文字(、。？！「」)。
    EXPECT_TRUE(engine.UsesSentenceConversion("あいう。"));
    for (const char* mark : {"、", "。", "？", "！", "「", "」"}) {
        EXPECT_TRUE(engine.UsesSentenceConversion(std::string("かんじ") + mark)) << mark;
    }
    // 実装(ime-20261129): 半角の数字・英字・記号と、全角の ， ． −。
    for (const char* reading : {"あいう1", "かんじ，", "かんじ．", "1.5", "かんじ−"}) {
        EXPECT_TRUE(engine.UsesSentenceConversion(reading)) << reading;
    }

    // 許さない: 範囲の外側、ゝ ゞ(U+309D U+309E)、カタカナ、漢字、全角の数字、ローマ字(全角)、記号(全角)。
    EXPECT_FALSE(engine.UsesSentenceConversion("\xE3\x81\x80\xE3\x81\x81"));  // U+3040 U+3041
    EXPECT_FALSE(engine.UsesSentenceConversion("\xE3\x81\x81\xE3\x82\x97"));  // U+3041 U+3097
    EXPECT_FALSE(engine.UsesSentenceConversion("ゝゝ"));
    EXPECT_FALSE(engine.UsesSentenceConversion("あゞ"));
    EXPECT_FALSE(engine.UsesSentenceConversion("\xE3\x81\x82\xE3\x83\xBB"));  // あ U+30FB(・)
    EXPECT_FALSE(engine.UsesSentenceConversion("かんじをかく漢字"));
    EXPECT_FALSE(engine.UsesSentenceConversion("カタカナ"));
    // 2026-11-29 に書き直した(ime-20261129 の D8): 半角の数字は、許す。全角の数字は、許さない。
    EXPECT_FALSE(engine.UsesSentenceConversion("あいう１"));
    EXPECT_FALSE(engine.UsesSentenceConversion("かんじ％"));
    EXPECT_FALSE(engine.UsesSentenceConversion("あいうＡ"));
    // 2026-11-24 に足した(ime-project-punct-nav.md 10.2 の 4): 「あいう。」は、許す文字(、。？！「」)に
    // なった。全角の「，」(U+FF0C)「．」(U+FF0E)は、2026-11-29 に、許す文字になった(上)。
}

TEST(UsesSentenceConversionTest, AgreesWithWhetherConvertCallsTheSentenceConverter) {
    // Convert が文の変換を呼ぶ条件と、同じ判定を使っている。
    const std::vector<std::string> readings = {
        "ほんがすいたい", "かんじ", "にほん", "ああ", "あ", "", Repeat("あ", 60), Repeat("あ", 61),
        "らーめん", "ゝゝ", "カタカナ", "あいう1", "あいう。", "かんじをかく漢字", "きゃっとゔぁん",
        "ぁぃぅぇぉゎゕゖ",
        // 実装(ime-20261129)。偽の変換器は、いつも {"文"} を返すので、結論の先頭は、どの読みとも違う(D9)。
        "かんじ，", "かんじ．", "1.5", "100えん", "15", "08", "あいう１",
    };
    for (const std::string& reading : readings) {
        SCOPED_TRACE(reading);
        Dictionary dictionary(kTestDictPath);
        FakeSentenceConverter fake;
        ConversionEngine engine(dictionary, nullptr, &fake);
        const bool uses = engine.UsesSentenceConversion(reading);
        engine.Convert(reading);
        EXPECT_EQ(!fake.calls.empty(), uses);
        if (uses) {
            ASSERT_EQ(fake.calls.size(), 1u);
            EXPECT_EQ(fake.calls[0], reading);
        }
    }
}

TEST(UsesSentenceConversionTest, DoesNotChangeWhatConvertReturns) {
    Dictionary dictionary(kTestDictPath);
    LearningStore learning;
    FakeSentenceConverter fake;
    ConversionEngine engine(dictionary, &learning, &fake);
    const std::vector<std::string> before = engine.Convert("ほんがすいたい");
    engine.UsesSentenceConversion("ほんがすいたい");
    EXPECT_EQ(engine.Convert("ほんがすいたい"), before);
    EXPECT_EQ(before, (std::vector<std::string>{"文"}));
}

TEST(UsesSentenceConversionTest, DigitPrefixWithHiraganaUsesSentenceConversion) {
    class FixedConclusionConverter : public SentenceConverter {
    public:
        explicit FixedConclusionConverter(std::string output) : output_(std::move(output)) {}
        std::vector<std::string> Convert(const std::string&) const override { return {output_}; }
        std::string Conclusion(const std::string&) const override { return output_; }
    private:
        std::string output_;
    };

    Dictionary dictionary(kTestDictPath);
    // 数字始まりでもひらがなを含み結論が変化する読み(例: 1じかん -> 1時間)は文の変換を使う。
    FixedConclusionConverter oneHour("1時間");
    ConversionEngine engineOneHour(dictionary, nullptr, &oneHour);
    EXPECT_TRUE(engineOneHour.UsesSentenceConversion("1じかん"));
    EXPECT_EQ(engineOneHour.Convert("1じかん"), (std::vector<std::string>{"1時間"}));

    // ひらがなを含んでも結論全体が読みと同じ(例: あー -> あー)なら文の変換を使わない。
    FixedConclusionConverter unchanged("あー");
    ConversionEngine engineUnchanged(dictionary, nullptr, &unchanged);
    EXPECT_FALSE(engineUnchanged.UsesSentenceConversion("あー"));
}
