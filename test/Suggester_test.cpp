// Suggester(入力中の候補)の受け入れテスト。学習の記録と、個人用の辞書の分。
//
// Mozc のデータと、全文変換は使わない(nullptr)。それらは test/SuggesterRealData_test.cpp。

#include "SuggestTestUtil.h"
#include "TempDir.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

using Surfaces = std::vector<std::string>;

class SuggesterTest : public ::testing::Test {
protected:
    void Learn(const std::string& reading, const std::string& surface, int count = 1) {
        for (int i = 0; i < count; ++i) {
            ASSERT_TRUE(learning_.Record(reading, surface)) << reading << " " << surface;
        }
    }

    SuggestQuery Query(const std::string& keys) { return QueryFromTyping(romaji_, keys); }

    // 学習の記録だけを持つ Suggester。
    Suggester HistoryOnly() {
        return Suggester(&learning_, nullptr, nullptr, nullptr, romaji_);
    }

    // 個人用の辞書を書いて読む。システムの辞書は、空のファイル。
    void LoadUserDictionary(const std::string& content) {
        directory_.WriteFile("system.txt", "");
        directory_.WriteFile("user-dict.txt", content);
        dictionary_ = std::make_unique<Dictionary>(directory_.File("system.txt"));
        dictionary_->SetUserDictionaryPath(directory_.File("user-dict.txt"));
    }

    RomajiConverter romaji_;
    LearningStore learning_;
    TempDir directory_;
    std::unique_ptr<Dictionary> dictionary_;
};

TEST_F(SuggesterTest, WithoutAnySourceThereIsNoSuggestion) {
    const Suggester suggester(nullptr, nullptr, nullptr, nullptr, romaji_);
    EXPECT_TRUE(suggester.Suggest(Query("kanji")).empty());
    EXPECT_TRUE(suggester.Predict(Query("kanji")).empty());
}

TEST_F(SuggesterTest, LearnedWordsComeInTheOrderOfTheCount) {
    Learn("かんがえ", "考え", 1);
    Learn("かんじ", "漢字", 3);
    Learn("かんしゃ", "感謝", 2);
    const std::vector<Suggestion> result = HistoryOnly().Suggest(Query("kan"));
    ASSERT_EQ(SurfacesOf(result), (Surfaces{"漢字", "感謝", "考え"}));
    EXPECT_EQ(result[0].reading, "かんじ");
    EXPECT_EQ(result[1].reading, "かんしゃ");
    EXPECT_EQ(result[2].reading, "かんがえ");
    for (const Suggestion& suggestion : result) {
        EXPECT_EQ(suggestion.source, SuggestionSource::History) << suggestion.surface;
    }
}

// 回数が同じなら、読みの文字数が少ない順。文字数も同じなら、読みのバイト順(き < し)。
TEST_F(SuggesterTest, EqualCountsPutTheShorterReadingFirst) {
    Learn("かんがえ", "考え");
    Learn("かし", "菓子");
    Learn("かき", "柿");
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("ka"))), (Surfaces{"柿", "菓子", "考え"}));
}

// 読みも同じなら、表記のバイト順(柿 U+67FF < 牡蠣 U+7261)。
TEST_F(SuggesterTest, TheSameReadingAndCountAreOrderedByTheSurface) {
    Learn("かき", "牡蠣");
    Learn("かき", "柿");
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("kaki"))), (Surfaces{"柿", "牡蠣"}));
}

TEST_F(SuggesterTest, OnlyReadingsThatStartWithTheInput) {
    Learn("かんじ", "漢字");
    Learn("かんしゃ", "感謝");
    Learn("ほんかんじ", "本漢字");
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("kanji"))), (Surfaces{"漢字"}));
}

TEST_F(SuggesterTest, TheSameReadingIsIncludedButNotTheSameText) {
    Learn("かんじ", "かんじ", 5);
    Learn("かんじ", "漢字");
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("kanji"))), (Surfaces{"漢字"}));
}

// 打ちかけの k: 次の字が、か行か「っ」の読みだけ。
TEST_F(SuggesterTest, APendingKAllowsOnlyTheKRowAndTheSmallTsu) {
    Learn("かき", "柿", 3);
    Learn("かっこ", "括弧", 2);
    Learn("かんじ", "漢字", 9);
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("kak"))), (Surfaces{"柿", "括弧"}));
}

// 続きになれる仮名は、行の出力の全体(Mozc と同じ)。ky の続きは きゃ きぃ きゅ きぇ きょ で、
// き で始まる読みの全部ではない。k の続きには、か行の全部が入る。
TEST_F(SuggesterTest, APendingOfTwoLettersAllowsOnlyTheWholeOutputOfTheRows) {
    Learn("かきゃく", "華客");
    Learn("かきね", "垣根", 9);
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("kaky"))), (Surfaces{"華客"}));
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("kak"))), (Surfaces{"垣根", "華客"}));
}

// 打ちかけの j: じ で始まる読みだけ。
TEST_F(SuggesterTest, APendingJAllowsOnlyTheReadingsWithJi) {
    Learn("かんじ", "漢字");
    Learn("かんしゃ", "感謝", 5);
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("kanj"))), (Surfaces{"漢字"}));
}

// 打ちかけの n: 「ん」か、な行の読み。
TEST_F(SuggesterTest, APendingNAllowsNnAndTheNRow) {
    Learn("ほん", "本", 3);
    Learn("ほね", "骨", 2);
    Learn("ほか", "他", 9);
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("hon"))), (Surfaces{"本", "骨"}));
}

// ん 以外の打ちかけは、「打った所まで + ん」の読みを通さない。
TEST_F(SuggesterTest, APendingKDoesNotAllowAReadingThatEndsWithNn) {
    Learn("ほん", "本", 3);
    Learn("ほか", "他");
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("hok"))), (Surfaces{"他"}));
}

TEST_F(SuggesterTest, HistoryStartsAtTheFirstCharacter) {
    Learn("かき", "柿");
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("ka"))), (Surfaces{"柿"}));
}

TEST_F(SuggesterTest, ThereAreAtMostThreeSuggestions) {
    Learn("かき", "柿", 5);
    Learn("かさ", "傘", 4);
    Learn("かた", "肩", 3);
    Learn("かな", "仮名", 2);
    Learn("かま", "釜", 1);
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("ka"))), (Surfaces{"柿", "傘", "肩"}));
}

TEST_F(SuggesterTest, TheSameSurfaceAppearsOnce) {
    Learn("かんじ", "漢字", 1);
    Learn("かん", "漢字", 5);
    Learn("かき", "柿", 2);
    const std::vector<Suggestion> result = HistoryOnly().Suggest(Query("ka"));
    ASSERT_EQ(SurfacesOf(result), (Surfaces{"漢字", "柿"}));
    EXPECT_EQ(result[0].reading, "かん");
}

// Mozc と同じ: 読みが 、。？！ で始まるときは、学習の記録を出さない。
TEST_F(SuggesterTest, AKeyThatStartsWithPunctuationHasNoHistory) {
    Learn("、あい", "、愛");
    Learn("。あい", "。愛");
    Learn("？あい", "？愛");
    Learn("！あい", "！愛");
    for (const char* typed : {",ai", ".ai", "?ai", "!ai"}) {
        EXPECT_TRUE(HistoryOnly().Suggest(Query(typed)).empty()) << typed;
        EXPECT_TRUE(HistoryOnly().Predict(Query(typed)).empty()) << typed;
    }
}

// かぎ括弧は、Mozc の句読点の一覧に無いので、「 で始まる読みは、学習の記録を出す。
TEST_F(SuggesterTest, AKeyThatStartsWithABracketHasHistory) {
    Learn("「あい", "「愛");
    EXPECT_EQ(SurfacesOf(HistoryOnly().Suggest(Query("[ai"))), (Surfaces{"「愛"}));
}

TEST_F(SuggesterTest, PredictionsStartWithTheSuggestionsAndGoOn) {
    Learn("かき", "柿", 5);
    Learn("かさ", "傘", 4);
    Learn("かた", "肩", 3);
    Learn("かな", "仮名", 2);
    Learn("かま", "釜", 1);
    EXPECT_EQ(SurfacesOf(HistoryOnly().Predict(Query("ka"))),
              (Surfaces{"柿", "傘", "肩", "仮名", "釜"}));
}

TEST_F(SuggesterTest, PredictionsStopAtOneHundred) {
    const std::vector<std::string> kana = {"あ", "い", "う", "え", "お", "か",
                                           "き", "く", "け", "こ", "さ", "し"};
    int learned = 0;
    for (const std::string& second : kana) {
        for (const std::string& third : kana) {
            const std::string reading = "か" + second + third;
            Learn(reading, "候補" + std::to_string(learned));
            ++learned;
        }
    }
    ASSERT_EQ(learned, 144);
    const std::vector<Suggestion> result = HistoryOnly().Predict(Query("ka"));
    EXPECT_EQ(result.size(), 100u);
    const std::vector<std::string> surfaces = SurfacesOf(result);
    EXPECT_EQ(std::unordered_set<std::string>(surfaces.begin(), surfaces.end()).size(), 100u);
}

// 辞書の候補は、読みが3文字以上のとき(Mozc と同じ)。予測の一覧(Tab)は、1文字から。
TEST_F(SuggesterTest, TheUserDictionaryIsSuggestedFromThreeCharacters) {
    LoadUserDictionary("かんりしゃ /管理者テスト/\n");
    const Suggester suggester(nullptr, dictionary_.get(), nullptr, nullptr, romaji_);
    EXPECT_TRUE(suggester.Suggest(Query("kan")).empty());
    EXPECT_EQ(SurfacesOf(suggester.Predict(Query("kan"))), (Surfaces{"管理者テスト"}));
    const std::vector<Suggestion> result = suggester.Suggest(Query("kanri"));
    ASSERT_EQ(SurfacesOf(result), (Surfaces{"管理者テスト"}));
    EXPECT_EQ(result[0].reading, "かんりしゃ");
    EXPECT_EQ(result[0].source, SuggestionSource::Dictionary);
}

TEST_F(SuggesterTest, ADictionaryWordWithTheSameTextAsTheInputIsLeftOut) {
    LoadUserDictionary("かんり /かんり/管理テスト/\n");
    const Suggester suggester(nullptr, dictionary_.get(), nullptr, nullptr, romaji_);
    EXPECT_EQ(SurfacesOf(suggester.Suggest(Query("kanri"))), (Surfaces{"管理テスト"}));
}

// 同じ表記は、窓でも一覧でも1件。先に出る、学習の記録の側が残る。
TEST_F(SuggesterTest, TheSameSurfaceInTwoSourcesAppearsOnce) {
    LoadUserDictionary("かんり /管理テスト/\n");
    Learn("かんり", "管理テスト");
    const Suggester suggester(&learning_, dictionary_.get(), nullptr, nullptr, romaji_);
    for (const std::vector<Suggestion>& result :
         {suggester.Suggest(Query("kanri")), suggester.Predict(Query("kanri"))}) {
        ASSERT_EQ(SurfacesOf(result), (Surfaces{"管理テスト"}));
        EXPECT_EQ(result[0].source, SuggestionSource::History);
    }
}

TEST_F(SuggesterTest, HistoryComesBeforeTheDictionary) {
    LoadUserDictionary("かんり /管理テスト/\n");
    Learn("かんりにん", "管理人");
    const Suggester suggester(&learning_, dictionary_.get(), nullptr, nullptr, romaji_);
    const std::vector<Suggestion> result = suggester.Suggest(Query("kanri"));
    ASSERT_EQ(SurfacesOf(result), (Surfaces{"管理人", "管理テスト"}));
    EXPECT_EQ(result[0].source, SuggestionSource::History);
    EXPECT_EQ(result[1].source, SuggestionSource::Dictionary);
}

}  // namespace
