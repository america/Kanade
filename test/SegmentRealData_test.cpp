// 文の変換の受け入れテスト: 本物の Mozc のデータでの照合。
//
// 環境変数 KANADE_TEST_MOZC_DATA が指すディレクトリに、14ファイル(必須の12ファイルと、
// boundary.def・segmenter.def)があるときだけ走る(無ければ GTEST_SKIP())。アドオン本体の
// KANADE_MOZC_DATA とは別の名前にしてある(Engine テストに本物のデータが入らないようにするため)。
//   KANADE_TEST_MOZC_DATA=~/.local/share/kanade/mozc ./build/test/runTests
//
// 期待値は、参照実装(tools/segment_reference.py)が出した:
//   境界表・罰則の配列のダイジェスト:  python3 -I tools/segment_reference.py DATA_DIR --digests
//   切れ方の期待値ファイル:            python3 -I tools/segment_reference.py DATA_DIR \
//                                         --golden test/data/segment_golden.tsv --extra test/data/sentences_extra.txt
// SKK・個人用の辞書は、渡さない(参照実装は、Mozc の語だけを使うため)。

#include "../include/SegmentedConverter.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../include/BoundaryRules.h"
#include "../include/ConversionEngine.h"
#include "../include/ConversionSession.h"
#include "../include/Dictionary.h"
#include "../include/MozcData.h"
#include "../include/RomajiConverter.h"
#include "../include/SentenceAnalyzer.h"
#include "../include/SentenceConverter.h"

namespace {

const char* kGoldenPath = "test/data/segment_golden.tsv";
const char* kSentenceGoldenPath = "test/data/sentence_golden.tsv";
const char* kRealDictionaryPath = "data/SKK-JISYO.L";

// tools/segment_reference.py --digests の値(固定コミット 1527a4cd… の14ファイル)。
constexpr int32_t kExpectedPartOfSpeechCount = 2672;
constexpr uint64_t kExpectedTrueCells = 4206378;
constexpr uint64_t kExpectedMatrixDigest = 0xc2856b9331bd1db5ULL;
constexpr int64_t kExpectedPrefixSum = 5336311;
constexpr int64_t kExpectedSuffixSum = 2840908;
constexpr uint64_t kExpectedPenaltyDigest = 0x412f1553a39f62a7ULL;

constexpr uint64_t kFnvOffset = 0xCBF29CE484222325ULL;
constexpr uint64_t kFnvPrime = 0x100000001B3ULL;

void FnvAdd(uint64_t* hash, uint8_t byte) {
    *hash ^= byte;
    *hash *= kFnvPrime;
}

using Segments = std::vector<std::pair<std::string, std::string>>;

std::vector<std::string> SplitTabs(const std::string& line) {
    std::vector<std::string> fields;
    std::stringstream stream(line);
    std::string field;
    while (std::getline(stream, field, '\t')) {
        fields.push_back(field);
    }
    return fields;
}

}  // namespace

// 本物のデータは、重いので、テスト全体で1回だけ読む。
class RealSegmentTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        const char* directory = std::getenv("KANADE_TEST_MOZC_DATA");
        if (directory == nullptr || directory[0] == '\0') {
            skipReason_ = "KANADE_TEST_MOZC_DATA is not set";
            return;
        }
        std::string error;
        data_ = MozcData::Load(directory, &error);
        if (data_ == nullptr) {
            loadError_ = std::string("データを読み込めない: ") + directory + ": " + error;
            return;
        }
        if (data_->boundaryRules() == nullptr) {
            skipReason_ = std::string("boundary.def と segmenter.def が、そろっていない: ") +
                          data_->boundaryRulesStatus();
            return;
        }
        // 参照実装は Mozc の語だけを使うので、SKK・個人用の辞書は渡さない。
        sentence_ = std::make_unique<MozcSentenceConverter>(*data_, nullptr);
    }

    static void TearDownTestSuite() {
        sentence_.reset();
        data_.reset();
    }

    void SetUp() override {
        if (!skipReason_.empty()) {
            GTEST_SKIP() << skipReason_;
        }
        ASSERT_NE(data_, nullptr) << loadError_;
    }

    static std::unique_ptr<MozcData> data_;
    static std::unique_ptr<MozcSentenceConverter> sentence_;
    static std::string skipReason_;
    static std::string loadError_;
};

std::unique_ptr<MozcData> RealSegmentTest::data_;
std::unique_ptr<MozcSentenceConverter> RealSegmentTest::sentence_;
std::string RealSegmentTest::skipReason_;
std::string RealSegmentTest::loadError_;

TEST_F(RealSegmentTest, TheTablesMatchTheDigestsOfTheReferenceImplementation) {
    const BoundaryRules& rules = *data_->boundaryRules();
    ASSERT_EQ(rules.partOfSpeechCount(), kExpectedPartOfSpeechCount);
    ASSERT_EQ(data_->partOfSpeechCount(), kExpectedPartOfSpeechCount);

    // 境界表: rid が外側、lid が内側。1マス1バイト(0 か 1)。
    uint64_t matrix = kFnvOffset;
    uint64_t trueCells = 0;
    for (int32_t rid = 0; rid < kExpectedPartOfSpeechCount; ++rid) {
        for (int32_t lid = 0; lid < kExpectedPartOfSpeechCount; ++lid) {
            const bool boundary = rules.IsBoundary(rid, lid);
            trueCells += boundary ? 1 : 0;
            FnvAdd(&matrix, boundary ? 1 : 0);
        }
    }
    EXPECT_EQ(trueCells, kExpectedTrueCells);
    EXPECT_EQ(matrix, kExpectedMatrixDigest);

    // 罰則: 番号の順に、PREFIX、SUFFIX を、それぞれ2バイト(リトルエンディアン)。
    uint64_t penalties = kFnvOffset;
    int64_t prefixSum = 0;
    int64_t suffixSum = 0;
    for (int32_t i = 0; i < kExpectedPartOfSpeechCount; ++i) {
        const int32_t prefix = rules.PrefixPenalty(i);
        const int32_t suffix = rules.SuffixPenalty(i);
        ASSERT_GE(prefix, 0);
        ASSERT_LE(prefix, 0xFFFF);
        ASSERT_GE(suffix, 0);
        ASSERT_LE(suffix, 0xFFFF);
        prefixSum += prefix;
        suffixSum += suffix;
        FnvAdd(&penalties, static_cast<uint8_t>(prefix & 0xFF));
        FnvAdd(&penalties, static_cast<uint8_t>((prefix >> 8) & 0xFF));
        FnvAdd(&penalties, static_cast<uint8_t>(suffix & 0xFF));
        FnvAdd(&penalties, static_cast<uint8_t>((suffix >> 8) & 0xFF));
    }
    EXPECT_EQ(prefixSum, kExpectedPrefixSum);
    EXPECT_EQ(suffixSum, kExpectedSuffixSum);
    EXPECT_EQ(penalties, kExpectedPenaltyDigest);
}

TEST_F(RealSegmentTest, PartOfSpeechZeroIsABoundaryAndOutOfRangeToo) {
    const BoundaryRules& rules = *data_->boundaryRules();
    for (int32_t i : {0, 1, 100, 2671}) {
        EXPECT_TRUE(rules.IsBoundary(0, i)) << i;
        EXPECT_TRUE(rules.IsBoundary(i, 0)) << i;
    }
    EXPECT_TRUE(rules.IsBoundary(-1, 5));
    EXPECT_TRUE(rules.IsBoundary(5, kExpectedPartOfSpeechCount));
    EXPECT_EQ(rules.PrefixPenalty(kExpectedPartOfSpeechCount), 0);
    EXPECT_EQ(rules.SuffixPenalty(-1), 0);
}

TEST_F(RealSegmentTest, TheCutsMatchTheGoldenFileOfTheReferenceImplementation) {
    std::ifstream in(kGoldenPath);
    ASSERT_TRUE(in.is_open()) << kGoldenPath;
    const BoundaryRules& rules = *data_->boundaryRules();

    std::string line;
    size_t lines = 0;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        const std::vector<std::string> fields = SplitTabs(line);
        // 読み、そのあとに、文節ごとに2列(文節の読み、既定の表記)。
        ASSERT_GE(fields.size(), 3u) << line;
        ASSERT_EQ(fields.size() % 2, 1u) << line;
        const std::string reading = fields[0];
        Segments expected;
        for (size_t i = 1; i + 1 < fields.size(); i += 2) {
            expected.emplace_back(fields[i], fields[i + 1]);
        }
        SCOPED_TRACE(reading);

        const std::vector<AnalyzedToken> tokens = sentence_->Analyze(reading);
        ASSERT_FALSE(tokens.empty());

        // I1(読みを隙間なく覆う)と I2(表記をつなげた文字列 = Convert の1位)。
        EXPECT_EQ(tokens.front().begin, 0u);
        EXPECT_EQ(tokens.back().end, reading.size());
        std::string joined;
        for (size_t i = 0; i < tokens.size(); ++i) {
            EXPECT_LT(tokens[i].begin, tokens[i].end);
            if (i + 1 < tokens.size()) {
                EXPECT_EQ(tokens[i].end, tokens[i + 1].begin);
            }
            joined += tokens[i].surface;
        }
        const std::vector<std::string> converted = sentence_->Convert(reading);
        ASSERT_FALSE(converted.empty());
        EXPECT_EQ(joined, converted.front());

        // 文節の切れ方。
        const std::vector<SegmentSpec> segments = CutSegments(reading, tokens, rules);
        Segments actual;
        for (const SegmentSpec& segment : segments) {
            actual.emplace_back(segment.reading, segment.bestSurface);
        }
        EXPECT_EQ(actual, expected);
        ++lines;
    }
    // 18文 + 別の87文 + 句読点を含む5文。句読点を含む5文の切れ方は、本物の C++(Analyze + CutSegments)と
    // 参照実装(tools/segment_reference.py)の、どちらでも測って、同じだった。
    EXPECT_EQ(lines, 110u);
}

TEST_F(RealSegmentTest, TheFirstEighteenGoldenLinesMatchSentenceGolden) {
    std::ifstream segments(kGoldenPath);
    std::ifstream sentences(kSentenceGoldenPath);
    ASSERT_TRUE(segments.is_open()) << kGoldenPath;
    ASSERT_TRUE(sentences.is_open()) << kSentenceGoldenPath;
    std::string segmentLine;
    std::string sentenceLine;
    size_t compared = 0;
    while (std::getline(sentences, sentenceLine)) {
        if (sentenceLine.empty()) {
            continue;
        }
        ASSERT_TRUE(std::getline(segments, segmentLine));
        EXPECT_EQ(SplitTabs(segmentLine)[0], SplitTabs(sentenceLine)[0]);
        ++compared;
    }
    EXPECT_EQ(compared, 18u);
}

TEST_F(RealSegmentTest, AWholeDictionaryWordIsOneSegmentWithoutABestSurface) {
    Dictionary dictionary(kRealDictionaryPath);
    ConversionEngine engine(dictionary, nullptr, sentence_.get());
    RomajiConverter romaji;
    SegmentedConverter converter(engine, nullptr, sentence_.get(), data_->boundaryRules(), romaji);
    for (const char* reading : {"かんじ", "にほん", "きょう"}) {
        SCOPED_TRACE(reading);
        ASSERT_FALSE(dictionary.Lookup(reading).empty());
        const std::vector<SegmentSpec> segments = converter.Split(reading);
        ASSERT_EQ(segments.size(), 1u);
        EXPECT_EQ(segments[0].reading, reading);
        EXPECT_EQ(segments[0].bestSurface, "");
    }
}

TEST_F(RealSegmentTest, SplitPartitionsTheSentencesWithTheRealDictionary) {
    // 本物の辞書(SKK-JISYO.L)を、格子にも、ConversionEngine にも渡す(アドオンと同じ組み立て)。
    Dictionary dictionary(kRealDictionaryPath);
    MozcSentenceConverter sentence(*data_, &dictionary);
    ConversionEngine engine(dictionary, nullptr, &sentence);
    RomajiConverter romaji;
    SegmentedConverter converter(engine, nullptr, &sentence, data_->boundaryRules(), romaji);

    std::ifstream in(kSentenceGoldenPath);
    ASSERT_TRUE(in.is_open()) << kSentenceGoldenPath;
    std::string line;
    size_t count = 0;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        const std::string reading = SplitTabs(line)[0];
        SCOPED_TRACE(reading);
        const std::vector<SegmentSpec> segments = converter.Split(reading);
        ASSERT_GE(segments.size(), 1u);
        std::string readings;
        std::string surfaces;
        for (const SegmentSpec& segment : segments) {
            EXPECT_FALSE(segment.reading.empty());
            readings += segment.reading;
            surfaces += segment.bestSurface;
        }
        EXPECT_EQ(readings, reading);
        if (engine.UsesSentenceConversion(reading)) {
            // I2 が、辞書つきでも、Split を通して保たれる。
            EXPECT_EQ(surfaces, sentence.Convert(reading).front());
        }
        ++count;
    }
    EXPECT_EQ(count, 18u);
}

// 半角の数字・記号を含む読みは、文の変換の
// 対象。文の変換(文節に切る)を使うのは、Convert の結論の先頭の1文字が、読みの1文字目と違うとき
// だけ(実測: 1.5 は「1.5」、1,000 は「1,0zero0」で、先頭が同じ → 辞書1語の道。08 は「zero8」、
// 100えん は「hundred園」で、違う → 文の変換)。本物のデータが無ければ、GTEST_SKIP()。
// 変換器は、SKK の辞書を格子に足す(アドオンと同じ組み立て)。結論の zero・hundred・twelve は、
// SKK-JISYO.L の語(cost 8000)が最良経路に入った物。Mozc の語だけだと、08 は「08」、100えん は
// 「100円」、12.34 は「12.34」で、先頭が同じになり、UsesSentenceConversion は false になる
// (期待の true と合わない)。なので、SKK 込みの変換器で組み立てる。
TEST_F(RealSegmentTest, TheWholeConclusionDecidesTheSegments) {
    Dictionary dictionary(kRealDictionaryPath);
    MozcSentenceConverter sentence(*data_, &dictionary);
    ConversionEngine engine(dictionary, nullptr, &sentence);
    RomajiConverter romaji;
    SegmentedConverter converter(engine, nullptr, &sentence, data_->boundaryRules(), romaji);

    for (const char* reading : {"1.5", "1-2", "1,000", "-1", "1,234.5", "あー"}) {
        SCOPED_TRACE(reading);
        EXPECT_TRUE(ConversionEngine::IsEligibleReading(reading));
        EXPECT_FALSE(engine.UsesSentenceConversion(reading));
    }
    for (const char* reading : {"08", "100えん", "かんじ(", "いち(1)", "12.34"}) {
        SCOPED_TRACE(reading);
        // 辞書に1語があると、文の変換は使わない。この5つは、辞書に1語が無い。
        EXPECT_TRUE(dictionary.Lookup(reading).empty());
        EXPECT_TRUE(engine.UsesSentenceConversion(reading));
    }

    // 辞書1語の道(文の変換を使わない)の読み: 1文節で、表記は空。
    for (const char* reading : {"1.5", "1,000"}) {
        SCOPED_TRACE(reading);
        const std::vector<SegmentSpec> segments = converter.Split(reading);
        ASSERT_EQ(segments.size(), 1u);
        EXPECT_EQ(segments[0].reading, reading);
        EXPECT_EQ(segments[0].bestSurface, "");
    }

    // 確定の枝(候補なし)で確定する字は、表示の字。1.5 のカタカナは、かなを含まないので付かない。
    EXPECT_TRUE(converter.Entries("1.5", "").empty());
    EXPECT_TRUE(converter.Entries("1,000", "").empty());

    // かんじ( の切れ方を、C++ の格子で直接固定する(参照実装の実測は2文節)。
    const std::vector<SegmentSpec> kanji = converter.Split("かんじ(");
    ASSERT_EQ(kanji.size(), 2u);
    EXPECT_EQ(kanji[0].reading, "かんじ");
    EXPECT_EQ(kanji[0].bestSurface, "感じ");
    EXPECT_EQ(kanji[1].reading, "(");
    EXPECT_EQ(kanji[1].bestSurface, "(");  // 文節の表記は半角(入力中の表示は全角の （)。
}

// 結論(Conclusion)は、Convert の1位と同じ文字列を返す(
// include/SentenceConverter.h)。本物のデータ + SKK の辞書で、実測の値を直接固定する。
// キャッシュ(直前の1回の Analyze)を入れても、Conclusion と Convert の1位が
// ずれないことを、ここで確かめる。別の読みの Analyze・Convert を挟んでも、同じ読みの結論は同じ。
TEST_F(RealSegmentTest, TheConclusionAgreesWithTheFirstSentenceCandidate) {
    Dictionary dictionary(kRealDictionaryPath);
    MozcSentenceConverter sentence(*data_, &dictionary);

    // 実測の値(SKK 込みの1位の結論)。
    EXPECT_EQ(sentence.Conclusion("1.5"), "1.5");
    EXPECT_EQ(sentence.Conclusion("1-2"), "1-2");
    EXPECT_EQ(sentence.Conclusion("1,000"), "1,0zero0");
    EXPECT_EQ(sentence.Conclusion("-1"), "-1");
    EXPECT_EQ(sentence.Conclusion("1,234.5"), "1,2three4.5");
    EXPECT_EQ(sentence.Conclusion("あー"), "あー");
    EXPECT_EQ(sentence.Conclusion("08"), "zero8");
    EXPECT_EQ(sentence.Conclusion("100えん"), "hundred園");
    EXPECT_EQ(sentence.Conclusion("かんじ("), "感じ(");
    EXPECT_EQ(sentence.Conclusion("いち(1)"), "1(1)");
    EXPECT_EQ(sentence.Conclusion("12.34"), "twelve.3four");

    // I2: 結論 = Convert の1位。キャッシュが読みの取り違えをしても、ここで気が付く。
    for (const char* reading :
         {"1.5", "1-2", "1,000", "-1", "1,234.5", "あー", "08", "100えん", "かんじ(",
          "いち(1)", "12.34", "12", "15", "0", "ほんがすいたい", "きょうは、あめ"}) {
        SCOPED_TRACE(reading);
        const std::vector<std::string> candidates = sentence.Convert(reading);
        ASSERT_FALSE(candidates.empty()) << reading;
        EXPECT_EQ(sentence.Conclusion(reading), candidates.front());
    }

    // 別の読みの Convert・Analyze を挟んでも、同じ読みの結論は変わらない(キャッシュのキーは読み)。
    const std::string first = sentence.Conclusion("1.5");
    sentence.Convert("08");
    sentence.Analyze("100えん");
    EXPECT_EQ(sentence.Conclusion("1.5"), first);
    EXPECT_EQ(sentence.Conclusion("1.5"), sentence.Convert("1.5").front());
}
