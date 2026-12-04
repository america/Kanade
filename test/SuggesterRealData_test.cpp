// Suggester(入力中の候補)の受け入れテスト。本物の Mozc のデータでの照合。
//
// 環境変数 KANADE_TEST_MOZC_DATA が指すディレクトリに、14ファイルがあるときだけ走る
// (無ければ GTEST_SKIP())。
//   KANADE_TEST_MOZC_DATA=~/.local/share/kanade/mozc ./build/test/runTests
//
// 期待値は、固定コミット 1527a4cd… の14ファイルと data/SKK-JISYO.L で出した値。

#include "SuggestTestUtil.h"
#include "../include/SentenceConverter.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

using Surfaces = std::vector<std::string>;

const char* kRealDictionaryPath = "data/SKK-JISYO.L";

}  // namespace

// 本物のデータは、重いので、テスト全体で1回だけ読む。
class SuggesterRealDataTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        const char* directory = std::getenv("KANADE_TEST_MOZC_DATA");
        if (directory == nullptr || directory[0] == '\0') {
            return;
        }
        std::string error;
        data_ = MozcData::Load(directory, &error);
        if (data_ == nullptr) {
            loadError_ = std::string("データを読み込めない: ") + directory + ": " + error;
            return;
        }
        dictionary_ = std::make_unique<Dictionary>(kRealDictionaryPath);
        // 全文変換は、1位の経路だけを使う。
        SentenceOptions options;
        options.nbest = 1;
        converter_ = std::make_unique<MozcSentenceConverter>(*data_, dictionary_.get(), options);
    }

    static void TearDownTestSuite() {
        converter_.reset();
        dictionary_.reset();
        data_.reset();
    }

    void SetUp() override {
        const char* directory = std::getenv("KANADE_TEST_MOZC_DATA");
        if (directory == nullptr || directory[0] == '\0') {
            GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
        }
        ASSERT_NE(data_, nullptr) << loadError_;
    }

    SuggestQuery Query(const std::string& keys) { return QueryFromTyping(romaji_, keys); }

    // Mozc の辞書だけ(学習・個人用の辞書・全文変換なし)。
    Suggester DictionaryOnly() {
        return Suggester(nullptr, nullptr, data_.get(), nullptr, romaji_);
    }

    // Engine と同じ組み合わせ。
    Suggester Full(const LearningStore* learning = nullptr) {
        return Suggester(learning, dictionary_.get(), data_.get(), converter_.get(), romaji_);
    }

    RomajiConverter romaji_;
    static std::unique_ptr<MozcData> data_;
    static std::unique_ptr<Dictionary> dictionary_;
    static std::unique_ptr<MozcSentenceConverter> converter_;
    static std::string loadError_;
};

std::unique_ptr<MozcData> SuggesterRealDataTest::data_;
std::unique_ptr<Dictionary> SuggesterRealDataTest::dictionary_;
std::unique_ptr<MozcSentenceConverter> SuggesterRealDataTest::converter_;
std::string SuggesterRealDataTest::loadError_;

TEST_F(SuggesterRealDataTest, DictionaryWordsAreRankedByTheCost) {
    const std::vector<Suggestion> result = DictionaryOnly().Suggest(Query("kanri"));
    ASSERT_EQ(SurfacesOf(result), (Surfaces{"管理", "完了", "管理者"}));
    EXPECT_EQ(result[0].reading, "かんり");
    EXPECT_EQ(result[1].reading, "かんりょう");
    EXPECT_EQ(result[2].reading, "かんりしゃ");
    for (const Suggestion& suggestion : result) {
        EXPECT_EQ(suggestion.source, SuggestionSource::Dictionary) << suggestion.surface;
    }
}

TEST_F(SuggesterRealDataTest, ThePredictionsGoOnInTheOrderOfTheCost) {
    Surfaces surfaces = SurfacesOf(DictionaryOnly().Predict(Query("kanri")));
    ASSERT_GE(surfaces.size(), 12u);
    surfaces.resize(12);
    EXPECT_EQ(surfaces,
              (Surfaces{"管理", "完了", "管理者", "管理職", "官僚", "管理栄養士", "簡略",
                        "管理画面", "管理組合", "韓流", "管理体制", "管理方法"}));
}

TEST_F(SuggesterRealDataTest, TheDictionaryNeedsThreeCharactersForTheSuggestions) {
    EXPECT_TRUE(DictionaryOnly().Suggest(Query("ka")).empty());
    EXPECT_FALSE(DictionaryOnly().Predict(Query("ka")).empty());
}

// 長い語を控える条件は、サジェストだけ。予測の一覧には出る。
TEST_F(SuggesterRealDataTest, ALongCostlyWordIsLeftOutOfTheSuggestionsOnly) {
    EXPECT_EQ(SurfacesOf(DictionaryOnly().Suggest(Query("ainn"))),
              (Surfaces{"アイン", "アインズ", "アインクラッド"}));
    const Surfaces predictions = SurfacesOf(DictionaryOnly().Predict(Query("ainn")));
    ASSERT_GE(predictions.size(), 4u);
    EXPECT_EQ(predictions[3], "アインシュタイン");
}

TEST_F(SuggesterRealDataTest, TheRealtimeConversionComesFirstAndThenTheDictionary) {
    const std::vector<Suggestion> result = Full().Suggest(Query("arigato"));
    ASSERT_EQ(SurfacesOf(result),
              (Surfaces{"ありがと", "ありがとうございます", "ありがとう"}));
    EXPECT_EQ(result[0].source, SuggestionSource::Realtime);
    EXPECT_EQ(result[0].reading, "ありがと");
    EXPECT_EQ(result[1].source, SuggestionSource::Dictionary);
    EXPECT_EQ(result[2].source, SuggestionSource::Dictionary);
}

TEST_F(SuggesterRealDataTest, ASentenceIsConvertedWhileTyping) {
    const std::vector<Suggestion> result = Full().Suggest(Query("watasihahonwoyomimasu"));
    ASSERT_EQ(SurfacesOf(result), (Surfaces{"私は本を読みます"}));
    EXPECT_EQ(result[0].reading, "わたしはほんをよみます");
    EXPECT_EQ(result[0].source, SuggestionSource::Realtime);
}

TEST_F(SuggesterRealDataTest, PunctuationGoesIntoTheRealtimeConversion) {
    EXPECT_EQ(SurfacesOf(Full().Suggest(Query("kyouha,"))), (Surfaces{"今日は、"}));
}

TEST_F(SuggesterRealDataTest, TheRealtimeConversionStartsAtTheFirstCharacter) {
    const std::vector<Suggestion> result = Full().Suggest(Query("a"));
    ASSERT_EQ(SurfacesOf(result), (Surfaces{"あ"}));
    EXPECT_EQ(result[0].reading, "あ");
    EXPECT_EQ(result[0].source, SuggestionSource::Realtime);
}

// 当たる語が10未満のとき(「あなふ」は5語)は、長くてコストの高い語も、サジェストに出る。
TEST_F(SuggesterRealDataTest, ALongCostlyWordStaysWhenFewWordsMatch) {
    EXPECT_EQ(SurfacesOf(DictionaryOnly().Suggest(Query("anahu"))),
              (Surfaces{"アナフィラキシー", "アナフィラキシー・ショック", "穴吹"}));
}

// 予測の一覧は、窓に入らなかった全文変換を、学習の記録のあとに足す。
TEST_F(SuggesterRealDataTest, ThePredictionsGoOnWithTheRealtimeConversion) {
    LearningStore learning;
    for (const char* surface : {"監理", "官吏", "翰理"}) {
        ASSERT_TRUE(learning.Record("かんり", surface));
    }
    const std::vector<Suggestion> result = Full(&learning).Predict(Query("kanri"));
    ASSERT_GE(result.size(), 5u);
    EXPECT_EQ(result[3].surface, "管理");
    EXPECT_EQ(result[3].source, SuggestionSource::Realtime);
    EXPECT_EQ(result[4].surface, "完了");
    EXPECT_EQ(result[4].source, SuggestionSource::Dictionary);
}

TEST_F(SuggesterRealDataTest, HistoryComesBeforeTheRealtimeConversion) {
    LearningStore learning;
    ASSERT_TRUE(learning.Record("かんり", "監理"));
    const std::vector<Suggestion> result = Full(&learning).Suggest(Query("kanri"));
    ASSERT_EQ(SurfacesOf(result), (Surfaces{"監理", "管理", "完了"}));
    EXPECT_EQ(result[0].source, SuggestionSource::History);
    EXPECT_EQ(result[1].source, SuggestionSource::Realtime);
    EXPECT_EQ(result[2].source, SuggestionSource::Dictionary);
}

TEST_F(SuggesterRealDataTest, ThreeHistoryWordsLeaveNoRoomForOtherSources) {
    LearningStore learning;
    for (const char* surface : {"監理", "官吏", "翰理"}) {
        ASSERT_TRUE(learning.Record("かんり", surface));
    }
    const std::vector<Suggestion> result = Full(&learning).Suggest(Query("kanri"));
    ASSERT_EQ(result.size(), 3u);
    for (const Suggestion& suggestion : result) {
        EXPECT_EQ(suggestion.source, SuggestionSource::History) << suggestion.surface;
    }
}

// 打ちかけの t: 辞書の候補の読みは、「ありが」の次が、た行か「っ」(tya などの ちゃ を含む)。
TEST_F(SuggesterRealDataTest, APendingConsonantNarrowsTheDictionary) {
    const std::string base = "ありが";
    const std::vector<std::string> allowed = {"た", "ち", "つ", "て", "と", "っ"};
    const std::vector<Suggestion> result = Full().Predict(Query("arigat"));
    int dictionaryWords = 0;
    for (const Suggestion& suggestion : result) {
        if (suggestion.source != SuggestionSource::Dictionary) {
            continue;
        }
        ++dictionaryWords;
        ASSERT_EQ(suggestion.reading.compare(0, base.size(), base), 0) << suggestion.reading;
        const std::string next = suggestion.reading.substr(base.size(), 3);
        EXPECT_NE(std::find(allowed.begin(), allowed.end(), next), allowed.end())
            << suggestion.reading;
    }
    EXPECT_GT(dictionaryWords, 3);
}

TEST_F(SuggesterRealDataTest, ThePredictionsHaveNoDuplicatesAndStopAtOneHundred) {
    const Surfaces surfaces = SurfacesOf(Full().Predict(Query("ka")));
    EXPECT_EQ(surfaces.size(), 100u);
    EXPECT_EQ(std::unordered_set<std::string>(surfaces.begin(), surfaces.end()).size(),
              surfaces.size());
}

// 全文変換は、読み60文字まで(Space の文の変換と同じ上限)。
TEST_F(SuggesterRealDataTest, TheRealtimeConversionStopsAfterSixtyCharacters) {
    const auto hasRealtime = [this](size_t characters) {
        const std::vector<Suggestion> result =
            Full().Suggest(Query(std::string(characters, 'a')));
        return std::any_of(result.begin(), result.end(), [](const Suggestion& suggestion) {
            return suggestion.source == SuggestionSource::Realtime;
        });
    };
    EXPECT_TRUE(hasRealtime(60));
    EXPECT_FALSE(hasRealtime(61));
}
