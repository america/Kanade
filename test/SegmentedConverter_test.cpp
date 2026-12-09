// 文の変換(2段目)の受け入れテスト: CutSegments と SegmentedConverter(Split・Entries)。
// 仕様は ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-segment.md「2.1」「2.2」「4.3」。
//
// - CutSegments: 手で作った語の並びと、テストの中に書いた小さな segmenter.def で確かめる。
// - Split・Entries: 小さい偽データ(test/data/mozc_mini/)と、一時ディレクトリの SKK の辞書で確かめる。
//   期待値は、参照実装(tools/segment_reference.py)で計算した(MozcSentenceConverter の tp = 0 のとき、
//   「ほんがすいたい」の最良経路は 翻 + が + 吸い + たい で、segmenter.def の規則で
//   「ほんが」「すいたい」の2文節に切れる)。
// - 本物のデータでの照合(切れ方の期待値ファイル、ダイジェスト)は SegmentRealData_test.cpp。

#include "../include/SegmentedConverter.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../include/BoundaryRules.h"
#include "../include/CandidateBuilder.h"
#include "../include/ConversionEngine.h"
#include "../include/ConversionSession.h"
#include "../include/Dictionary.h"
#include "../include/LearningStore.h"
#include "../include/MozcData.h"
#include "../include/RomajiConverter.h"
#include "../include/SentenceAnalyzer.h"
#include "../include/SentenceConverter.h"
#include "TempDir.h"

namespace {

const char* kMiniDir = "test/data/mozc_mini";

using Tokens = std::vector<AnalyzedToken>;
using Texts = std::vector<std::string>;

// test/data/mozc_mini/id.def と同じ6品詞。
const std::vector<std::string>& PosNames() {
    static const std::vector<std::string> names = {
        "BOS/EOS,*,*,*,*,*,*",
        "名詞,一般,*,*,*,*,*",
        "助詞,格助詞,一般,*,*,*,*",
        "動詞,自立,*,*,五段・サ行,連用形,*",
        "助動詞,*,*,*,特殊・タイ,基本形,たい",
        "名詞,サ変接続,*,*,*,*,*",
    };
    return names;
}

// test/data/mozc_mini/segmenter.def と同じ規則。
const char* kMiniSegmenter =
    "名詞,一般 助詞 false\n"
    "助詞,格助詞 ^(動詞|名詞,サ変接続) true\n"
    "動詞,自立 助動詞 false\n"
    "名詞,サ変接続 名詞,一般 false\n";

std::unique_ptr<BoundaryRules> MakeRules(const std::string& segmenter) {
    std::string error;
    std::unique_ptr<BoundaryRules> rules =
        BoundaryRules::Parse(PosNames(), "PREFIX\t助詞\t500\n", segmenter, &error);
    EXPECT_NE(rules, nullptr) << error;
    return rules;
}

AnalyzedToken Tok(size_t begin, size_t end, const std::string& surface, int32_t lid, int32_t rid) {
    return AnalyzedToken{begin, end, surface, lid, rid};
}

// 文節の並びを、読める1行にする。例: "ほんが/本が|すいたい/吸いたい"。書式: 読み/最良経路の表記。
std::string Describe(const std::vector<SegmentSpec>& segments) {
    std::string text;
    for (size_t i = 0; i < segments.size(); ++i) {
        if (i > 0) {
            text += '|';
        }
        text += segments[i].reading + "/" + segments[i].bestSurface;
    }
    return text;
}

std::string Repeat(const std::string& unit, size_t times) {
    std::string text;
    for (size_t i = 0; i < times; ++i) {
        text += unit;
    }
    return text;
}

}  // namespace

// ---------------------------------------------------------------------------
// CutSegments
// ---------------------------------------------------------------------------

namespace {

// 「ほんがすいたい」(21バイト)の、手で作った最良経路: 本 + が + 吸い + たい。
Tokens SuitaiTokens() {
    return {Tok(0, 6, "本", 1, 1), Tok(6, 9, "が", 2, 2), Tok(9, 15, "吸い", 3, 3),
            Tok(15, 21, "たい", 4, 4)};
}

const char* kSuitaiReading = "ほんがすいたい";

}  // namespace

TEST(CutSegmentsTest, CutsWhereTheRulesSayBoundaryAndOnlyThere) {
    auto rules = MakeRules(kMiniSegmenter);
    ASSERT_NE(rules, nullptr);
    // 名詞,一般 → 助詞: 区切らない。助詞 → 動詞: 区切る。動詞 → 助動詞: 区切らない。
    EXPECT_EQ(Describe(CutSegments(kSuitaiReading, SuitaiTokens(), *rules)),
              "ほんが/本が|すいたい/吸いたい");
}

TEST(CutSegmentsTest, WhenNoBoundaryIsSaidTheWholeReadingIsOneSegment) {
    auto rules = MakeRules("* * false\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Describe(CutSegments(kSuitaiReading, SuitaiTokens(), *rules)),
              "ほんがすいたい/本が吸いたい");
}

TEST(CutSegmentsTest, WhenEveryPlaceIsABoundaryEveryTokenIsASegment) {
    auto rules = MakeRules("* * true\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Describe(CutSegments(kSuitaiReading, SuitaiTokens(), *rules)),
              "ほん/本|が/が|すい/吸い|たい/たい");
}

TEST(CutSegmentsTest, TheRightNumberOfTheLeftWordAndTheLeftNumberOfTheRightWordDecide) {
    // 語 a は 左=名詞(1)・右=助詞(2)、語 b は 左=動詞(3)・右=名詞(1)。規則は「助詞 → 動詞 は区切らない」だけ
    // (ほかは区切る)。a.rid = 2、b.lid = 3 なので、区切らない。
    // a.lid と b.lid(名詞 → 動詞)、a.rid と b.rid(助詞 → 名詞)で比べると、区切るはずなので、取り違えが分かる。
    auto rules = MakeRules("助詞 動詞 false\n* * true\n");
    ASSERT_NE(rules, nullptr);
    const Tokens tokens = {Tok(0, 3, "あ", 1, 2), Tok(3, 6, "い", 3, 1)};
    EXPECT_EQ(Describe(CutSegments("あい", tokens, *rules)), "あい/あい");
}

TEST(CutSegmentsTest, ASingleTokenIsOneSegment) {
    auto rules = MakeRules("* * true\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Describe(CutSegments("ぬ", {Tok(0, 3, "ぬ", 1, 1)}, *rules)), "ぬ/ぬ");
}

TEST(CutSegmentsTest, NoTokensGiveOneSegmentWithoutABestSurface) {
    auto rules = MakeRules(kMiniSegmenter);
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Describe(CutSegments("ほんが", {}, *rules)), "ほんが/");
}

TEST(CutSegmentsTest, AnEmptyReadingGivesNoSegments) {
    auto rules = MakeRules(kMiniSegmenter);
    ASSERT_NE(rules, nullptr);
    EXPECT_TRUE(CutSegments("", {}, *rules).empty());
}

TEST(CutSegmentsTest, MultiByteAndAsciiPositionsAreBytePositions) {
    // 「A1漢」: A = 0〜1、1 = 1〜2、漢 = 2〜5。
    const Tokens tokens = {Tok(0, 1, "A", 1, 1), Tok(1, 2, "1", 1, 1), Tok(2, 5, "漢", 1, 1)};
    auto cut = MakeRules("* * true\n");
    auto join = MakeRules("* * false\n");
    ASSERT_NE(cut, nullptr);
    ASSERT_NE(join, nullptr);
    EXPECT_EQ(Describe(CutSegments("A1漢", tokens, *cut)), "A/A|1/1|漢/漢");
    EXPECT_EQ(Describe(CutSegments("A1漢", tokens, *join)), "A1漢/A1漢");
    // 途中だけを切る: 「漢」の左の品詞を「名詞,サ変接続」(5)にして、「1」と「漢」の間だけを区切る。
    // 文節の読みは、バイト位置(0〜2 と 2〜5)で切り出される。
    const Tokens mixed = {Tok(0, 1, "A", 1, 1), Tok(1, 2, "1", 1, 1), Tok(2, 5, "漢", 5, 5)};
    auto middle = MakeRules("名詞,一般 名詞,サ変接続 true\n* * false\n");
    ASSERT_NE(middle, nullptr);
    EXPECT_EQ(Describe(CutSegments("A1漢", mixed, *middle)), "A1/A1|漢/漢");
}

TEST(CutSegmentsTest, TheInvariantsHold) {
    // 設計書 4.3: 文節の読みをつなげると読み。どの文節も、読みが空でない。tokens が空でなければ、表記も空でない。
    // 文節の数 = 1 + 隣り合う語の間で IsBoundary が true の数。
    struct Case {
        const char* reading;
        Tokens tokens;
    };
    const std::vector<Case> cases = {
        {kSuitaiReading, SuitaiTokens()},
        {"あい", {Tok(0, 3, "あ", 1, 2), Tok(3, 6, "い", 3, 1)}},
        {"A1漢", {Tok(0, 1, "A", 1, 1), Tok(1, 2, "1", 1, 1), Tok(2, 5, "漢", 1, 1)}},
        {"ぬ", {Tok(0, 3, "ぬ", 1, 1)}},
    };
    for (const char* segmenter : {"* * true\n", "* * false\n", kMiniSegmenter, "助詞 * false\n* * true\n"}) {
        auto rules = MakeRules(segmenter);
        ASSERT_NE(rules, nullptr);
        for (const Case& item : cases) {
            SCOPED_TRACE(std::string(item.reading) + " / " + segmenter);
            const std::vector<SegmentSpec> segments = CutSegments(item.reading, item.tokens, *rules);
            std::string readings;
            std::string surfaces;
            for (const SegmentSpec& segment : segments) {
                EXPECT_FALSE(segment.reading.empty());
                EXPECT_FALSE(segment.bestSurface.empty());
                readings += segment.reading;
                surfaces += segment.bestSurface;
            }
            std::string expectedSurfaces;
            size_t boundaries = 0;
            for (size_t i = 0; i < item.tokens.size(); ++i) {
                expectedSurfaces += item.tokens[i].surface;
                if (i + 1 < item.tokens.size() &&
                    rules->IsBoundary(item.tokens[i].rid, item.tokens[i + 1].lid)) {
                    ++boundaries;
                }
            }
            EXPECT_EQ(readings, item.reading);
            EXPECT_EQ(surfaces, expectedSurfaces);
            EXPECT_EQ(segments.size(), 1 + boundaries);
        }
    }
}

// ---------------------------------------------------------------------------
// Split・Entries(偽データ)
// ---------------------------------------------------------------------------

class SegmentedConverterTest : public ::testing::Test {
protected:
    // tokenPenalty: 文の変換の tp。skk・user: 一時ディレクトリに書く SKK の辞書と個人用の辞書(空なら、個人用は使わない)。
    // withAnalyzer・withRules が false なら、SegmentedConverter に nullptr を渡す。
    void Build(int tokenPenalty, const std::string& skk = "ねこ /猫/\n", const std::string& user = "",
               bool withAnalyzer = true, bool withRules = true, bool withLearning = true) {
        dir_.WriteFile("skk.txt", skk);
        dictionary_ = std::make_unique<Dictionary>(dir_.File("skk.txt"));
        if (!user.empty()) {
            dir_.WriteFile("user.txt", user);
            dictionary_->SetUserDictionaryPath(dir_.File("user.txt"));
        }
        std::string error;
        data_ = MozcData::Load(kMiniDir, &error);
        ASSERT_NE(data_, nullptr) << error;
        ASSERT_NE(data_->boundaryRules(), nullptr) << data_->boundaryRulesStatus();

        SentenceOptions options;
        options.tokenPenalty = tokenPenalty;
        sentence_ = std::make_unique<MozcSentenceConverter>(*data_, nullptr, options);
        engine_ = std::make_unique<ConversionEngine>(*dictionary_, &learning_, sentence_.get());
        converter_ = std::make_unique<SegmentedConverter>(
            *engine_, withLearning ? &learning_ : nullptr,
            withAnalyzer ? static_cast<const SentenceAnalyzer*>(sentence_.get()) : nullptr,
            withRules ? data_->boundaryRules() : nullptr, romaji_);
    }

    // katakana を付けるか(ひらがなと同じ文字列なら付けない)まで含めて、1段目の showCandidates と同じ組み立て。
    std::vector<CandidateEntry> Expected(const std::string& reading) const {
        std::string katakana = romaji_.ToKatakana(reading);
        if (katakana == reading) {
            katakana.clear();
        }
        return BuildCandidates(engine_->Convert(reading), katakana);
    }

    static Texts TextsOf(const std::vector<CandidateEntry>& entries) {
        Texts texts;
        for (const CandidateEntry& entry : entries) {
            texts.push_back(entry.text);
        }
        return texts;
    }

    static std::vector<bool> LearnableOf(const std::vector<CandidateEntry>& entries) {
        std::vector<bool> learnable;
        for (const CandidateEntry& entry : entries) {
            learnable.push_back(entry.learnable);
        }
        return learnable;
    }

    void ExpectSameEntries(const std::vector<CandidateEntry>& actual,
                           const std::vector<CandidateEntry>& expected, const std::string& what) {
        EXPECT_EQ(TextsOf(actual), TextsOf(expected)) << what;
        EXPECT_EQ(LearnableOf(actual), LearnableOf(expected)) << what;
    }

    TempDir dir_;
    std::unique_ptr<MozcData> data_;
    std::unique_ptr<Dictionary> dictionary_;
    LearningStore learning_;
    std::unique_ptr<MozcSentenceConverter> sentence_;
    std::unique_ptr<ConversionEngine> engine_;
    RomajiConverter romaji_;
    std::unique_ptr<SegmentedConverter> converter_;
};

// ---- Split(数字。実装: ime-20261129。~/opencode-reports/spec-draft.md D8〜D9) ----

// 半角の数字を含む読みは、文の変換の対象になった。ミニデータ(test/data/mozc_mini)には、数字の語が無いので、
// 切れ方は固定しない。Split が、文の変換の道(1文節より多く、先頭の文節の表記がある)に入るか、読みを
// 隙間なく覆うかだけを確かめる。
TEST_F(SegmentedConverterTest, AReadingWithADigitGoesThroughTheSentenceConverter) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    ASSERT_TRUE(ConversionEngine::IsEligibleReading("ほんが1"));
    const std::vector<SegmentSpec> segments = converter_->Split("ほんが1");
    ASSERT_GE(segments.size(), 1u);
    std::string readings;
    for (const SegmentSpec& segment : segments) {
        EXPECT_FALSE(segment.reading.empty());
        readings += segment.reading;
    }
    EXPECT_EQ(readings, "ほんが1");
    EXPECT_FALSE(segments.front().bestSurface.empty());
}

// ---- Split ----

TEST_F(SegmentedConverterTest, SplitCutsTheBestPathAtTheGrammaticalBoundaries) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    EXPECT_EQ(Describe(converter_->Split("ほんがすいたい")), "ほんが/翻が|すいたい/吸いたい");
    EXPECT_EQ(Describe(converter_->Split("ほんをいぬ")), "ほんを/翻を|いぬ/戌");
    EXPECT_EQ(Describe(converter_->Split("がすいたい")), "が/が|すいたい/吸いたい");
    EXPECT_EQ(Describe(converter_->Split("ほんがほんがすいたい")),
              "ほんが/翻が|ほんが/翻が|すいたい/吸いたい");
}

TEST_F(SegmentedConverterTest, SplitFollowsTheBestPathOfTheOptionsInUse) {
    // 名詞,サ変接続 → 名詞,一般 は、区切らない(偽の segmenter.def の4行目)。
    // tp = 1000 では、最良経路が 衰退 + 翻 で、区切らない。tp = 0 では 吸い + たい + 翻 で、たい → 翻 は区切る。
    ASSERT_NO_FATAL_FAILURE(Build(1000));
    EXPECT_EQ(Describe(converter_->Split("すいたいほん")), "すいたいほん/衰退翻");
    ASSERT_NO_FATAL_FAILURE(Build(0));
    EXPECT_EQ(Describe(converter_->Split("すいたいほん")), "すいたい/吸いたい|ほん/翻");
}

TEST_F(SegmentedConverterTest, AReadingThatIsAWholeDictionaryWordIsOneSegmentWithoutABestSurface) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "ねこ /猫/\nほんがすいたい /本が吸いたい/\n"));
    EXPECT_EQ(Describe(converter_->Split("ほんがすいたい")), "ほんがすいたい/");
    EXPECT_EQ(Describe(converter_->Split("ねこ")), "ねこ/");
}

TEST_F(SegmentedConverterTest, AWholeUserDictionaryWordCountsToo) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "ねこ /猫/\n", "ほんがすいたい /本が吸いたい/\n"));
    EXPECT_EQ(Describe(converter_->Split("ほんがすいたい")), "ほんがすいたい/");
}

TEST_F(SegmentedConverterTest, ReadingsThatAreNotSentenceTargetsAreOneSegment) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    for (const std::string& reading :
         // 2026-11-29: 半角の数字は、文の変換の対象になった(実装: ime-20261129。spec-draft.md D8)。
         // 対象でない字を確かめるには、全角の数字(ほんが１)を使う。
         {std::string("ぬ"), std::string("ホンガ"), std::string("ほんが１"), std::string("ほんが漢字"),
          Repeat("ほ", 61)}) {
        SCOPED_TRACE(reading);
        EXPECT_EQ(Describe(converter_->Split(reading)), reading + "/");
    }
}

TEST_F(SegmentedConverterTest, SixtyCharactersAreStillSplit) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    const std::string reading = Repeat("ほん", 30);  // 60文字
    const std::vector<SegmentSpec> segments = converter_->Split(reading);
    std::string readings;
    for (const SegmentSpec& segment : segments) {
        EXPECT_FALSE(segment.bestSurface.empty());
        readings += segment.reading;
    }
    EXPECT_EQ(readings, reading);
    EXPECT_GE(segments.size(), 2u);
}

TEST_F(SegmentedConverterTest, WithoutAnAnalyzerTheReadingIsOneSegment) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "ねこ /猫/\n", "", /*withAnalyzer=*/false));
    EXPECT_EQ(Describe(converter_->Split("ほんがすいたい")), "ほんがすいたい/");
}

TEST_F(SegmentedConverterTest, WithoutRulesTheReadingIsOneSegment) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "ねこ /猫/\n", "", true, /*withRules=*/false));
    EXPECT_EQ(Describe(converter_->Split("ほんがすいたい")), "ほんがすいたい/");
}

TEST_F(SegmentedConverterTest, AnEmptyReadingGivesNoSegments) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    EXPECT_TRUE(converter_->Split("").empty());
}

TEST_F(SegmentedConverterTest, SplitAlwaysPartitionsTheReadingAndHasAtLeastOneSegment) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    for (const std::string& reading :
         {std::string("すいたい"), std::string("ほんがすいたい"), std::string("いぬほん"),
          std::string("ほんや"), std::string("ぬ"), std::string("A1漢"), std::string("ほんが漢"),
          Repeat("ほん", 30), Repeat("ほ", 70)}) {
        SCOPED_TRACE(reading);
        const std::vector<SegmentSpec> segments = converter_->Split(reading);
        ASSERT_GE(segments.size(), 1u);
        std::string readings;
        for (const SegmentSpec& segment : segments) {
            EXPECT_FALSE(segment.reading.empty());
            readings += segment.reading;
        }
        EXPECT_EQ(readings, reading);
    }
}

TEST_F(SegmentedConverterTest, TheBestSurfacesJoinedAreTheFirstSentenceCandidate) {
    // 設計書 4.2 の I2 が、Split を通しても保たれる。
    ASSERT_NO_FATAL_FAILURE(Build(0));
    for (const char* reading : {"すいたい", "ほんがすいたい", "いぬほん", "ほんや", "がすいたい"}) {
        SCOPED_TRACE(reading);
        std::string surfaces;
        for (const SegmentSpec& segment : converter_->Split(reading)) {
            surfaces += segment.bestSurface;
        }
        EXPECT_EQ(surfaces, sentence_->Convert(reading).front());
    }
}

// ---- Entries ----

TEST_F(SegmentedConverterTest, TheBestSurfaceComesFirstWithoutDuplicates) {
    // ConversionEngine::Convert("すいたい") は {吸いたい, 衰退, すいたい}(tp = 0)。最良経路の表記を先頭に置いて、
    // 同じ文字列を後ろから除く。カタカナは、未学習時は最後で learnable = true。
    ASSERT_NO_FATAL_FAILURE(Build(0));
    const std::vector<CandidateEntry> entries = converter_->Entries("すいたい", "衰退");
    EXPECT_EQ(TextsOf(entries), (Texts{"衰退", "吸いたい", "すいたい", "スイタイ"}));
    EXPECT_EQ(LearnableOf(entries), (std::vector<bool>{true, true, true, true}));
}

TEST_F(SegmentedConverterTest, AnEmptyBestSurfaceKeepsTheEnginesOrder) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    const std::vector<CandidateEntry> entries = converter_->Entries("すいたい", "");
    EXPECT_EQ(TextsOf(entries), (Texts{"吸いたい", "衰退", "すいたい", "スイタイ"}));
    EXPECT_EQ(LearnableOf(entries), (std::vector<bool>{true, true, true, true}));
}

TEST_F(SegmentedConverterTest, ABestSurfaceThatTheEngineDoesNotHaveIsAddedAtTheFront) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    const std::vector<CandidateEntry> entries = converter_->Entries("すいたい", "未知の表記");
    EXPECT_EQ(TextsOf(entries), (Texts{"未知の表記", "吸いたい", "衰退", "すいたい", "スイタイ"}));
}

TEST_F(SegmentedConverterTest, LearnedSurfacesMoveForwardByTheirCountAndTheBestSurfaceFollows) {
    // すいたい を2回、衰退 を1回選んだ。回数の多い順: すいたい、衰退。回数 0 の 吸いたい(最良経路)は、そのあと。
    ASSERT_NO_FATAL_FAILURE(Build(0));
    ASSERT_TRUE(learning_.Record("すいたい", "すいたい"));
    ASSERT_TRUE(learning_.Record("すいたい", "すいたい"));
    ASSERT_TRUE(learning_.Record("すいたい", "衰退"));
    EXPECT_EQ(TextsOf(converter_->Entries("すいたい", "吸いたい")),
              (Texts{"すいたい", "衰退", "吸いたい", "スイタイ"}));
}

TEST_F(SegmentedConverterTest, EqualCountsKeepTheBestSurfaceBeforeTheOthers) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    ASSERT_TRUE(learning_.Record("すいたい", "衰退"));
    ASSERT_TRUE(learning_.Record("すいたい", "すいたい"));
    // 回数 1 が2つ(衰退、すいたい)は、元の順(衰退、すいたい)のまま。回数 0 の 吸いたい は、そのあと。
    EXPECT_EQ(TextsOf(converter_->Entries("すいたい", "吸いたい")),
              (Texts{"衰退", "すいたい", "吸いたい", "スイタイ"}));
}

TEST_F(SegmentedConverterTest, ALearnedSurfaceThatIsNotInTheListIsNotAdded) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    ASSERT_TRUE(learning_.Record("すいたい", "幻"));
    EXPECT_EQ(TextsOf(converter_->Entries("すいたい", "吸いたい")),
              (Texts{"吸いたい", "衰退", "すいたい", "スイタイ"}));
}

TEST_F(SegmentedConverterTest, LearningIsKeyedByTheSegmentReading) {
    // 「ほん」の文節で、本 を1回選んだ。ConversionEngine::Convert("ほん") は {翻, 本, ほん}(tp = 0)。
    ASSERT_NO_FATAL_FAILURE(Build(0));
    ASSERT_TRUE(learning_.Record("ほん", "本"));
    EXPECT_EQ(TextsOf(converter_->Entries("ほん", "翻")), (Texts{"本", "翻", "ほん", "ホン"}));
    // 別の読みの記録は、効かない。
    ASSERT_TRUE(learning_.Record("ほんが", "ほんが"));
    EXPECT_EQ(TextsOf(converter_->Entries("いぬ", "戌")), (Texts{"戌", "犬", "いぬ", "イヌ"}));
}

TEST_F(SegmentedConverterTest, WithoutALearningStoreTheListIsNotReordered) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "ねこ /猫/\n", "", true, true, /*withLearning=*/false));
    EXPECT_EQ(TextsOf(converter_->Entries("すいたい", "衰退")),
              (Texts{"衰退", "吸いたい", "すいたい", "スイタイ"}));
}

TEST_F(SegmentedConverterTest, TheKatakanaIsLeftOutWhenItIsTheSameAsTheReading) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    // 「ー」は、カタカナにしても「ー」。1文字なので、文の変換の対象でもない。候補は無い。
    EXPECT_TRUE(converter_->Entries("ー", "").empty());
}

TEST_F(SegmentedConverterTest, AReadingWithNoCandidatesStillGetsTheKatakana) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    const std::vector<CandidateEntry> entries = converter_->Entries("ぬ", "");
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].text, "ヌ");
    EXPECT_TRUE(entries[0].learnable);
}

TEST_F(SegmentedConverterTest, TheDictionaryWordsAndTheOkuriganaCandidatesOfTheSpanAreIncluded) {
    // 文節の読みが辞書に載っているとき、候補は、辞書の語(ConversionEngine の結果)。最良経路の表記は、先頭に置く。
    ASSERT_NO_FATAL_FAILURE(Build(0, "ねこ /猫/寝子/\n"));
    EXPECT_EQ(TextsOf(converter_->Entries("ねこ", "ネコ科")),
              (Texts{"ネコ科", "猫", "寝子", "ネコ"}));
}

// 設計書 2.2: 文節が1つで、最良経路の表記が空のとき、一覧は Convert(読み全体) を BuildCandidates に通したもの
// (1段目と同じ)。文節が1つで、読み全体が文の変換の対象のとき、最良経路の表記を渡しても、同じ並びになる。
TEST_F(SegmentedConverterTest, WithoutABestSurfaceTheListIsWhatStageOneShowed) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    for (int round = 0; round < 3; ++round) {
        if (round == 1) {
            ASSERT_TRUE(learning_.Record("すいたい", "衰退"));
            ASSERT_TRUE(learning_.Record("ほん", "本"));
        } else if (round == 2) {
            ASSERT_TRUE(learning_.Record("すいたい", "すいたい"));
            ASSERT_TRUE(learning_.Record("いぬ", "犬"));
            ASSERT_TRUE(learning_.Record("ほんがすいたい", "ほんがすいたい"));
        }
        for (const char* reading : {"すいたい", "ほん", "いぬ", "ほんがすいたい", "ぬ", "ほんや", "ー"}) {
            const std::string what = std::string(reading) + " round " + std::to_string(round);
            ExpectSameEntries(converter_->Entries(reading, ""), Expected(reading), what);
        }
    }
}

TEST_F(SegmentedConverterTest, WithTheBestSurfaceOfASingleSegmentTheListIsStillWhatStageOneShowed) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    for (int round = 0; round < 3; ++round) {
        if (round == 1) {
            ASSERT_TRUE(learning_.Record("すいたい", "衰退"));
            ASSERT_TRUE(learning_.Record("ほん", "本"));
        } else if (round == 2) {
            ASSERT_TRUE(learning_.Record("すいたい", "すいたい"));
            ASSERT_TRUE(learning_.Record("いぬ", "犬"));
            ASSERT_TRUE(learning_.Record("ほんがすいたい", "翻が衰退"));
        }
        for (const char* reading : {"すいたい", "ほん", "いぬ", "ほんがすいたい", "ほんや"}) {
            const std::string what = std::string(reading) + " round " + std::to_string(round);
            const std::string best = sentence_->Convert(reading).front();
            ExpectSameEntries(converter_->Entries(reading, best), Expected(reading), what);
        }
    }
}

TEST_F(SegmentedConverterTest, EntriesDoNotNeedAnAnalyzerOrRules) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "ねこ /猫/\n", "", /*withAnalyzer=*/false, /*withRules=*/false));
    EXPECT_EQ(TextsOf(converter_->Entries("すいたい", "衰退")),
              (Texts{"衰退", "吸いたい", "すいたい", "スイタイ"}));
}

// ---------------------------------------------------------------------------
// 句読点だけの読みの候補と、学習(2026-11-24 に足した。ime-project-punct-nav.md 10.2 の 4・5)
// 仕様: ime-project-chars.md 3.17(L1 のうち「句読点だけの文節が、学習の候補にならない」の2項目と、
// 「句読点だけの読みの候補」の5項目)。「句読点だけの読み」は、読みが `、` `。` `？` `！` `「` `」` の
// 文字だけ(1文字以上)の読み。
// ---------------------------------------------------------------------------

// 辞書に候補が無い `、` が、`、` の1件になる。選んでも学習に記録しない。
// (今は、辞書に無い 1文字の句読点は、候補が0件。)
TEST_F(SegmentedConverterTest, APunctuationOnlyReadingWithoutCandidatesIsOneEntryOfItself) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    const std::vector<CandidateEntry> entries = converter_->Entries("、", "");
    EXPECT_EQ(TextsOf(entries), (Texts{"、"}));
    EXPECT_EQ(LearnableOf(entries), (std::vector<bool>{false}));
}

// 2文字以上の `？？` も、`？？` の1件。
TEST_F(SegmentedConverterTest, TwoPunctuationCharactersAreOneEntryOfThemselves) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    const std::vector<CandidateEntry> entries = converter_->Entries("？？", "");
    EXPECT_EQ(TextsOf(entries), (Texts{"？？"}));
    EXPECT_EQ(LearnableOf(entries), (std::vector<bool>{false}));
}

// 辞書に `「` → `『` があるとき、候補は `「` `『` の順。すべて学習に記録しない。
// (今は、自分自身 `「` が無く、先頭が `『` になる。)
TEST_F(SegmentedConverterTest, TheReadingComesBeforeTheDictionaryCandidatesOfAPunctuationOnlyReading) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "「 /『/\n"));
    const std::vector<CandidateEntry> entries = converter_->Entries("「", "");
    EXPECT_EQ(TextsOf(entries), (Texts{"「", "『"}));
    EXPECT_EQ(LearnableOf(entries), (std::vector<bool>{false, false}));
}

// 最良経路の表記(bestSurface)が `、` のときも、`、` は重複しない。
TEST_F(SegmentedConverterTest, TheBestSurfaceOfAPunctuationIsNotDuplicated) {
    ASSERT_NO_FATAL_FAILURE(Build(0));
    const std::vector<CandidateEntry> entries = converter_->Entries("、", "、");
    EXPECT_EQ(TextsOf(entries), (Texts{"、"}));
    EXPECT_EQ(LearnableOf(entries), (std::vector<bool>{false}));
}

// 句読点を含むが、句読点だけではない読み(`かんじ、`)には、先頭に読みを足さない。
// 一覧は、今までどおり(1段目の showCandidates と同じ組み立て = Expected)のまま。
TEST_F(SegmentedConverterTest, AReadingWithPunctuationAndOtherCharactersIsLeftAsItWas) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "かんじ /漢字/\n"));
    ExpectSameEntries(converter_->Entries("かんじ、", ""), Expected("かんじ、"), "かんじ、");
    ExpectSameEntries(converter_->Entries("「かんじ", ""), Expected("「かんじ"), "「かんじ");
}

// 読みが `、` の文節の候補は、辞書の候補(`，`)も含めて、学習に記録しない。
// (今は、辞書の候補は learnable = true。)
TEST_F(SegmentedConverterTest, TheCandidatesOfAPunctuationOnlySegmentAreNotLearnable) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "、 /，/\n"));
    const std::vector<CandidateEntry> entries = converter_->Entries("、", "");
    ASSERT_FALSE(entries.empty());
    for (const CandidateEntry& entry : entries) {
        EXPECT_FALSE(entry.learnable) << entry.text;
    }
}

// 句読点を含まない文節の候補は、辞書の候補もカタカナも learnable = true。
TEST_F(SegmentedConverterTest, TheCandidatesOfASegmentWithoutPunctuationStayLearnable) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "あめ /雨/\n"));
    const std::vector<CandidateEntry> entries = converter_->Entries("あめ", "");
    ASSERT_GE(entries.size(), 2u);
    EXPECT_EQ(entries[0].text, "雨");
    EXPECT_TRUE(entries[0].learnable);
    EXPECT_EQ(entries.back().text, "アメ");
    EXPECT_TRUE(entries.back().learnable);
}

// 学習したカタカナは、次回の変換で先頭に昇格する。
TEST_F(SegmentedConverterTest, LearnedKatakanaIsPromotedToFirst) {
    ASSERT_NO_FATAL_FAILURE(Build(0, "けん /県/件/権/剣/\n"));
    learning_.Record("けん", "ケン");
    const std::vector<CandidateEntry> entries = converter_->Entries("けん", "");
    ASSERT_GE(entries.size(), 5u);
    EXPECT_EQ(entries[0].text, "ケン");
    EXPECT_TRUE(entries[0].learnable);
}
