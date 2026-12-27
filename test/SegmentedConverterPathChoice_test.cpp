// 文の変換(2段目)の受け入れテスト: 分割に使う経路の選び方。
// 設計書: 設計書「2. 変える動作」「3. 関数の宣言」。
//
// 文の変換の最良経路が読みのまま(表記 == 読み)で複数文節に切れるとき、上位の別の経路に
// 1文節で済むものがあれば、その経路を分割に使う。ここでは、小さな segmenter.def と、
// 経路を固定した偽の SentenceConverter / SentenceAnalyzer で確かめる。

#include "../include/SegmentedConverter.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../include/BoundaryRules.h"
#include "../include/ConversionEngine.h"
#include "../include/Dictionary.h"
#include "../include/RomajiConverter.h"
#include "../include/SentenceAnalyzer.h"
#include "../include/SentenceConverter.h"
#include "TempDir.h"

namespace {

const char* kMiniSegmenter =
    "名詞,一般 助詞 false\n"
    "助詞,格助詞 ^(動詞|名詞,サ変接続) true\n"
    "動詞,自立 助動詞 false\n"
    "名詞,サ変接続 名詞,一般 false\n";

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

std::unique_ptr<BoundaryRules> MakeRules() {
    std::string error;
    std::unique_ptr<BoundaryRules> rules =
        BoundaryRules::Parse(PosNames(), "PREFIX\t助詞\t500\n", kMiniSegmenter, &error);
    EXPECT_NE(rules, nullptr) << error;
    return rules;
}

AnalyzedToken Tok(size_t begin, size_t end, const std::string& surface, int32_t lid, int32_t rid) {
    return AnalyzedToken{begin, end, surface, lid, rid};
}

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

// 経路を固定した偽の文の変換器。SentenceConverter と SentenceAnalyzer の両方を実装する。
class FixedSentence : public SentenceConverter, public SentenceAnalyzer {
public:
    explicit FixedSentence(std::vector<AnalyzedPath> paths) : paths_(std::move(paths)) {}

    std::vector<std::string> Convert(const std::string&) const override {
        std::vector<std::string> surfaces;
        for (const AnalyzedPath& path : paths_) {
            surfaces.push_back(path.surface);
        }
        return surfaces;
    }

    std::vector<AnalyzedToken> Analyze(const std::string&) const override {
        if (paths_.empty()) {
            return {};
        }
        return paths_.front().tokens;
    }

    std::vector<AnalyzedPath> AnalyzePaths(const std::string&) const override {
        return paths_;
    }

private:
    std::vector<AnalyzedPath> paths_;
};

class SegmentedConverterPathChoiceTest : public ::testing::Test {
protected:
    void SetUp() override {
        dir_.WriteFile("skk.txt", "ねこ /猫/\n");
        dictionary_ = std::make_unique<Dictionary>(dir_.File("skk.txt"));
        rules_ = MakeRules();
        ASSERT_NE(rules_, nullptr);
    }

    std::unique_ptr<SegmentedConverter> ConverterFor(std::vector<AnalyzedPath> paths) {
        sentence_ = std::make_unique<FixedSentence>(std::move(paths));
        engine_ = std::make_unique<ConversionEngine>(*dictionary_, nullptr, sentence_.get());
        return std::make_unique<SegmentedConverter>(
            *engine_, nullptr, sentence_.get(), rules_.get(), romaji_);
    }

    TempDir dir_;
    std::unique_ptr<Dictionary> dictionary_;
    std::unique_ptr<BoundaryRules> rules_;
    std::unique_ptr<FixedSentence> sentence_;
    std::unique_ptr<ConversionEngine> engine_;
    RomajiConverter romaji_;
};

const char* kReading = "ほんがすいたい";  // 21バイト

// 最良経路が読みのまま2文節に切れ、次の経路が1文節なら、次の経路を採用する。
TEST_F(SegmentedConverterPathChoiceTest, ChoosesAOneSegmentLaterPathWhenTheBestPathIsTheReadingSplit) {
    const std::vector<AnalyzedPath> paths = {
        AnalyzedPath{kReading,
                     {Tok(0, 9, "ほんが", 1, 1), Tok(9, 21, "すいたい", 4, 4)}},
        AnalyzedPath{"本が吸いたい", {Tok(0, 21, "本が吸いたい", 1, 1)}},
    };
    const std::unique_ptr<SegmentedConverter> converter = ConverterFor(paths);
    EXPECT_EQ(Describe(converter->Split(kReading)), "ほんがすいたい/本が吸いたい");
}

// 最良経路がすでに変換している(表記 != 読み)なら、後ろに1文節の経路があっても最良経路のまま。
TEST_F(SegmentedConverterPathChoiceTest, KeepsTheBestPathWhenItAlreadyConvertsTheReading) {
    const std::vector<AnalyzedPath> paths = {
        AnalyzedPath{"本が吸いたい",
                     {Tok(0, 6, "本", 1, 1), Tok(6, 9, "が", 2, 2),
                      Tok(9, 15, "吸い", 3, 3), Tok(15, 21, "たい", 4, 4)}},
        AnalyzedPath{"ほんがすいたい", {Tok(0, 21, "ほんがすいたい", 1, 1)}},
    };
    const std::unique_ptr<SegmentedConverter> converter = ConverterFor(paths);
    EXPECT_EQ(Describe(converter->Split(kReading)), "ほんが/本が|すいたい/吸いたい");
}

// 最良経路が読みのままでも、後ろに1文節で済む経路が無ければ、最良経路の分割のまま。
TEST_F(SegmentedConverterPathChoiceTest, KeepsTheBestPathWhenNoLaterPathIsOneSegment) {
    const std::vector<AnalyzedPath> paths = {
        AnalyzedPath{kReading,
                     {Tok(0, 9, "ほんが", 1, 1), Tok(9, 21, "すいたい", 4, 4)}},
        AnalyzedPath{"本が吸いたい",
                     {Tok(0, 9, "本が", 1, 1), Tok(9, 21, "吸いたい", 4, 4)}},
    };
    const std::unique_ptr<SegmentedConverter> converter = ConverterFor(paths);
    EXPECT_EQ(Describe(converter->Split(kReading)), "ほんが/ほんが|すいたい/すいたい");
}

// 最良経路が読みのままでも、すでに1文節なら、最良経路のまま。
TEST_F(SegmentedConverterPathChoiceTest, KeepsTheBestPathWhenItIsAlreadyOneSegment) {
    const std::vector<AnalyzedPath> paths = {
        AnalyzedPath{kReading, {Tok(0, 21, "ほんがすいたい", 1, 1)}},
        AnalyzedPath{"本が吸いたい", {Tok(0, 21, "本が吸いたい", 1, 1)}},
    };
    const std::unique_ptr<SegmentedConverter> converter = ConverterFor(paths);
    EXPECT_EQ(Describe(converter->Split(kReading)), "ほんがすいたい/ほんがすいたい");
}

// 後ろに1文節の経路が2つ以上あるときは、Convert の順で先のものを使う。
TEST_F(SegmentedConverterPathChoiceTest, ChoosesTheFirstOneSegmentLaterPathInConvertOrder) {
    const std::vector<AnalyzedPath> paths = {
        AnalyzedPath{kReading,
                     {Tok(0, 9, "ほんが", 1, 1), Tok(9, 21, "すいたい", 4, 4)}},
        AnalyzedPath{"先の経路", {Tok(0, 21, "先の経路", 1, 1)}},
        AnalyzedPath{"後の経路", {Tok(0, 21, "後の経路", 1, 1)}},
    };
    const std::unique_ptr<SegmentedConverter> converter = ConverterFor(paths);
    EXPECT_EQ(Describe(converter->Split(kReading)), "ほんがすいたい/先の経路");
    const std::vector<CandidateEntry> entries =
        converter->Entries(kReading, "先の経路");
    ASSERT_FALSE(entries.empty());
    EXPECT_EQ(entries.front().text, "先の経路");
}

// 経路が1つも無ければ、読み全体を1文節(bestSurface は空)に落とす。
TEST_F(SegmentedConverterPathChoiceTest, EmptyPathsFallBackToNoBestSurface) {
    std::vector<AnalyzedPath> paths;
    const std::unique_ptr<SegmentedConverter> converter = ConverterFor(std::move(paths));
    EXPECT_EQ(Describe(converter->Split(kReading)), "ほんがすいたい/");
}

// 先頭経路の tokens が空でも、読み全体を1文節(bestSurface は空)に落とす。
TEST_F(SegmentedConverterPathChoiceTest, EmptyFrontPathTokensFallBackToNoBestSurface) {
    const std::vector<AnalyzedPath> paths = {
        AnalyzedPath{kReading, {}},
        AnalyzedPath{"本が吸いたい", {Tok(0, 21, "本が吸いたい", 1, 1)}},
    };
    const std::unique_ptr<SegmentedConverter> converter = ConverterFor(paths);
    EXPECT_EQ(Describe(converter->Split(kReading)), "ほんがすいたい/");
}

// 後続経路の tokens が空でも、それを1文節の経路として採用しない。次の有効な経路を見る。
TEST_F(SegmentedConverterPathChoiceTest, SkipsALaterPathWithoutTokens) {
    const std::vector<AnalyzedPath> paths = {
        AnalyzedPath{kReading,
                     {Tok(0, 9, "ほんが", 1, 1), Tok(9, 21, "すいたい", 4, 4)}},
        AnalyzedPath{"空の経路", {}},
        AnalyzedPath{"本が吸いたい", {Tok(0, 21, "本が吸いたい", 1, 1)}},
    };
    const std::unique_ptr<SegmentedConverter> converter = ConverterFor(paths);
    EXPECT_EQ(Describe(converter->Split(kReading)), "ほんがすいたい/本が吸いたい");
}

// 後続経路に tokens が空のものしか無ければ、最良経路の分割のまま。
TEST_F(SegmentedConverterPathChoiceTest, KeepsTheBestSplitWhenTheOnlyLaterPathHasNoTokens) {
    const std::vector<AnalyzedPath> paths = {
        AnalyzedPath{kReading,
                     {Tok(0, 9, "ほんが", 1, 1), Tok(9, 21, "すいたい", 4, 4)}},
        AnalyzedPath{"空の経路", {}},
    };
    const std::unique_ptr<SegmentedConverter> converter = ConverterFor(paths);
    EXPECT_EQ(Describe(converter->Split(kReading)), "ほんが/ほんが|すいたい/すいたい");
}

}  // namespace
