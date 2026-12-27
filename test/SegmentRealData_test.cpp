// 文の変換(2段目)の受け入れテスト: 本物の Mozc のデータでの照合(段1)。
// 仕様は ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-segment.md「5. 参照実装」「6.3」。
//
// 環境変数 KANADE_TEST_MOZC_DATA が指すディレクトリに、14ファイル(1段目の12ファイルと、
// boundary.def・segmenter.def)があるときだけ走る(無ければ GTEST_SKIP())。アドオン本体の
// KANADE_MOZC_DATA とは別の名前にしてある(L3 の既存テストに、本物のデータが入らないようにするため)。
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
#include "TempDir.h"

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

        // 設計書 4.2 の I1(読みを隙間なく覆う)と I2(表記をつなげた文字列 = Convert の1位)。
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
    // 18文(1段目の期待値ファイルと同じ)+ 別の87文 + 句読点を含む5文(2026-11-24 に足した。
    // 設計書 ime-project-chars.md 3.17)。句読点を含む5文の切れ方は、本物の C++(Analyze + CutSegments)と
    // 参照実装(tools/segment_reference.py)の、どちらでも測って、同じだった。
    EXPECT_EQ(lines, 110u);
}

TEST_F(RealSegmentTest, TheFirstEighteenGoldenLinesAreTheSentencesOfStageOne) {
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
            // 設計書 4.2 の I2 が、辞書つきでも、Split を通して保たれる。
            EXPECT_EQ(surfaces, sentence.Convert(reading).front());
        }
        ++count;
    }
    EXPECT_EQ(count, 18u);
}

// 「はずして」: 最良経路は はず+し+て で、segmenter.def により はず|して に切れるが、
// 上位の経路に 外し+て があり、これは1文節。分割は1文節のその経路を使い、表記は 外して。
TEST_F(RealSegmentTest, HatsushiteIsOneSegmentAndGaishiteComesFirst) {
    Dictionary dictionary(kRealDictionaryPath);
    MozcSentenceConverter sentence(*data_, &dictionary);
    ConversionEngine engine(dictionary, nullptr, &sentence);
    RomajiConverter romaji;
    SegmentedConverter converter(engine, nullptr, &sentence, data_->boundaryRules(), romaji);

    const std::vector<SegmentSpec> segments = converter.Split("はずして");
    ASSERT_EQ(segments.size(), 1u);
    EXPECT_EQ(segments[0].reading, "はずして");
    EXPECT_EQ(segments[0].bestSurface, "外して");

    const std::vector<CandidateEntry> entries =
        converter.Entries(segments[0].reading, segments[0].bestSurface);
    ASSERT_FALSE(entries.empty());
    EXPECT_EQ(entries.front().text, "外して");
    EXPECT_TRUE(entries.front().learnable);
    bool hasHiragana = false;
    for (const CandidateEntry& entry : entries) {
        if (entry.text == "はずして") {
            hasHiragana = true;
        }
    }
    EXPECT_TRUE(hasHiragana);
}

// Convert("はずして") の候補の列・順番は変えない(D5)。本物のデータでの参照実装の結果と同じ。
TEST_F(RealSegmentTest, HatsushiteConvertOrderIsUnchanged) {
    EXPECT_EQ(sentence_->Convert("はずして"),
              (std::vector<std::string>{"はずして", "外して", "ハズして", "はずし手",
                                        "外し手"}));
}

// 既存の110文の切れ方が、新しい Split の経路選択を通しても変わらないこと。
// 文の変換の対象になる107文は、segment_golden.tsv の期待値と一致する。
// 残りの3文(読みに漢字を含む1文と、Convert の結論が読みと同じで UsesSentenceConversion が
// false になる2文)は、Split が従来どおり読み全体の1文節(bestSurface は空)に落とすことを確かめる。
TEST_F(RealSegmentTest, SplitKeepsTheGoldenCutsForEligibleReadings) {
    TempDir emptyDir;
    emptyDir.WriteFile("skk.txt", "");
    Dictionary dictionary(emptyDir.File("skk.txt"));
    MozcSentenceConverter sentence(*data_, nullptr);
    ConversionEngine engine(dictionary, nullptr, &sentence);
    RomajiConverter romaji;
    SegmentedConverter converter(engine, nullptr, &sentence, data_->boundaryRules(), romaji);

    std::ifstream in(kGoldenPath);
    ASSERT_TRUE(in.is_open()) << kGoldenPath;
    std::string line;
    size_t lines = 0;
    size_t checked = 0;
    size_t fallback = 0;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        ++lines;
        const std::vector<std::string> fields = SplitTabs(line);
        ASSERT_GE(fields.size(), 3u) << line;
        ASSERT_EQ(fields.size() % 2, 1u) << line;
        const std::string reading = fields[0];
        Segments expected;
        for (size_t i = 1; i + 1 < fields.size(); i += 2) {
            expected.emplace_back(fields[i], fields[i + 1]);
        }
        SCOPED_TRACE(reading);

        const std::vector<SegmentSpec> segments = converter.Split(reading);
        if (!engine.UsesSentenceConversion(reading)) {
            ASSERT_EQ(segments.size(), 1u);
            EXPECT_EQ(segments[0].reading, reading);
            EXPECT_EQ(segments[0].bestSurface, "");
            ++fallback;
            continue;
        }
        Segments actual;
        for (const SegmentSpec& segment : segments) {
            actual.emplace_back(segment.reading, segment.bestSurface);
        }
        EXPECT_EQ(actual, expected);
        ++checked;
    }
    EXPECT_EQ(lines, 110u);
    EXPECT_EQ(checked, 107u);
    EXPECT_EQ(fallback, 3u);
}

// 実装(ime-20261129。~/opencode-reports/spec-draft.md D8〜D9): 半角の数字・記号を含む読みは、文の変換の
// 対象になった。文の変換(文節に切る)を使うのは、Convert の結論の先頭の1文字が、読みの1文字目と違うとき
// だけ(実測: 1.5 は「1.5」、1,000 は「1,0zero0」で、先頭が同じ → 辞書1語の道。08 は「zero8」、
// 100えん は「hundred園」で、違う → 文の変換)。本物のデータが無ければ、GTEST_SKIP()。
//
// 変換器は、SKK の辞書を格子に足す(アドオンと同じ組み立て)。結論の zero・hundred・twelve は、
// SKK-JISYO.L の語(cost 8000)が最良経路に入った物。Mozc の語だけだと、08 は「08」、100えん は
// 「100円」、12.34 は「12.34」で、先頭が同じになり、UsesSentenceConversion は false になる
// (期待の true と合わない。設計書 7.1 の下の表)。なので、SKK 込みの変換器で組み立てる。
// (2026-11-29 の点検の直し: 前のコメントの「判定が変わる」は、D9 の判定(先頭の比較)ではなく
// UsesSentenceConversion の結果が変わる、の意味に直した。)
TEST_F(RealSegmentTest, TheWholeConclusionDecidesTheSegments) {
    Dictionary dictionary(kRealDictionaryPath);
    MozcSentenceConverter sentence(*data_, &dictionary);
    ConversionEngine engine(dictionary, nullptr, &sentence);
    RomajiConverter romaji;
    SegmentedConverter converter(engine, nullptr, &sentence, data_->boundaryRules(), romaji);

    for (const char* reading : {"1.5", "1-2", "1,000", "-1", "1,234.5", "あー", "08"}) {
        SCOPED_TRACE(reading);
        EXPECT_TRUE(ConversionEngine::IsEligibleReading(reading));
        EXPECT_FALSE(engine.UsesSentenceConversion(reading));
    }
    for (const char* reading : {"100えん", "かんじ(", "いち(1)", "12.34"}) {
        SCOPED_TRACE(reading);
        // 辞書に1語があると、文の変換は使わない(D9 より前の条件)。この5つは、辞書に1語が無い。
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

    // かんじ( の切れ方を、C++ の格子で直接固定する(設計書 7.2。参照実装の実測は2文節)。
    // (2026-11-29 の点検の直し: 前は、L3 の preedit と候補から2文節を推し量るだけで、
    // Split の結果を直接確かめる項目が無かった。)
    const std::vector<SegmentSpec> kanji = converter.Split("かんじ(");
    ASSERT_EQ(kanji.size(), 2u);
    EXPECT_EQ(kanji[0].reading, "かんじ");
    EXPECT_EQ(kanji[0].bestSurface, "感じ");
    EXPECT_EQ(kanji[1].reading, "(");
    EXPECT_EQ(kanji[1].bestSurface, "(");  // 文節の表記は半角(入力中の表示は全角の （)。
}

// 結論(Conclusion)は、Convert の1位と同じ文字列を返す(段2の設計書 4.2 の I2。
// include/SentenceConverter.h:63-65)。本物のデータ + SKK の辞書で、7.1 の実測の値を直接固定する。
// 設計書 3.3 のキャッシュ(直前の1回の Analyze)を入れても、Conclusion と Convert の1位が
// ずれないことを、ここで確かめる。別の読みの Analyze・Convert を挟んでも、同じ読みの結論は同じ。
// (2026-11-29 の点検の足し。7.1 の値は、リポジトリの外の probe で測った物だったので、
// C++ の格子で同じ値が出ることを、リポジトリのテストで固定する。)
TEST_F(RealSegmentTest, TheConclusionAgreesWithTheFirstSentenceCandidate) {
    Dictionary dictionary(kRealDictionaryPath);
    MozcSentenceConverter sentence(*data_, &dictionary);

    // 7.1 の実測の値(SKK 込みの1位の結論)。
    EXPECT_EQ(sentence.Conclusion("1.5"), "1.5");
    EXPECT_EQ(sentence.Conclusion("1-2"), "1-2");
    EXPECT_EQ(sentence.Conclusion("1,000"), "1,0zero0");
    EXPECT_EQ(sentence.Conclusion("-1"), "-1");
    EXPECT_EQ(sentence.Conclusion("1,234.5"), "1,2three4.5");
    EXPECT_EQ(sentence.Conclusion("あー"), "あー");
    EXPECT_EQ(sentence.Conclusion("08"), "0eight");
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
