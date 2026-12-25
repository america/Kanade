// 文の変換の受け入れテスト: MozcSentenceConverter(格子とビタビ)。
//
// 2種類:
//   - 小さい偽データ(test/data/mozc_mini/)。期待値は、参照実装(tools/sentence_reference.py)で
//     計算して、いくつかは手で確かめた。つながり表の大きさは 6。
//   - 本物の Mozc のデータ。環境変数 KANADE_TEST_MOZC_DATA が指すディレクトリがあるときだけ走る
//     (無ければ GTEST_SKIP())。アドオン本体の KANADE_MOZC_DATA とは別の名前にしてある
//     (Engine テストに本物のデータが入らないようにするため)。

#include "../include/SentenceConverter.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../include/Dictionary.h"
#include "../include/MozcData.h"
#include "TempDir.h"

namespace {

const char* kMiniDir = "test/data/mozc_mini";
const char* kGoldenPath = "test/data/sentence_golden.tsv";

using Candidates = std::vector<std::string>;

SentenceOptions WithTokenPenalty(int tokenPenalty) {
    SentenceOptions options;
    options.tokenPenalty = tokenPenalty;
    return options;
}

}  // namespace

// ---------------------------------------------------------------------------
// 偽データ
// ---------------------------------------------------------------------------

class MiniSentenceTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::string error;
        data_ = MozcData::Load(kMiniDir, &error);
        ASSERT_NE(data_, nullptr) << error;
    }

    Candidates Convert(const std::string& reading, int tokenPenalty = 0,
                       const Dictionary* dictionary = nullptr) const {
        MozcSentenceConverter converter(*data_, dictionary, WithTokenPenalty(tokenPenalty));
        return converter.Convert(reading);
    }

    std::unique_ptr<MozcData> data_;
};

TEST(SentenceOptionsTest, DefaultValues) {
    SentenceOptions options;
    EXPECT_EQ(options.tokenPenalty, -1000);
    EXPECT_EQ(options.nbest, 5u);
    EXPECT_EQ(options.skkCost, 8000);
    EXPECT_EQ(options.userCost, 2000);
    EXPECT_EQ(options.unknownCost, 12000);
}

TEST_F(MiniSentenceTest, TheCheapestPathComesFirst) {
    // 吸い+たい = 800+3000+300+0+400 = 4500、衰退 = 500+4000+500 = 5000、
    // 未知語 す+い と たい = 26400。
    EXPECT_EQ(Convert("すいたい"), (Candidates{"吸いたい", "衰退", "すいたい"}));
}

TEST_F(MiniSentenceTest, TokenPenaltyIsAddedPerWord) {
    // 1語ごとに +1000: 衰退(1語)= 6000、吸いたい(2語)= 6500。順が入れ替わる。
    EXPECT_EQ(Convert("すいたい", 1000), (Candidates{"衰退", "吸いたい", "すいたい"}));
}

TEST_F(MiniSentenceTest, EqualCostsAreOrderedByUtf8BytesOfTheText) {
    // 犬と戌は、同じコスト(3200)。戌(U+620C)が犬(U+72AC)より前。
    EXPECT_EQ(Convert("いぬ"), (Candidates{"戌", "犬", "いぬ"}));
}

TEST_F(MiniSentenceTest, EveryRowOfTheSameReadingAndSurfaceIsKept) {
    // 翻は、dictionary00 に 4000、dictionary05 に 2000 の2行がある。安い方が使われる:
    // 翻 = 2200、本 = 3200。最初の行だけを使うと、本が先頭になる。
    EXPECT_EQ(Convert("ほん"), (Candidates{"翻", "本", "ほん"}));
}

TEST_F(MiniSentenceTest, MalformedDictionaryLinesAreSkipped) {
    // dictionary00 には、ほんや の行が5つ(6列目つき、4列、コストが数字でない、品詞番号が範囲外、
    // 品詞番号が負)と空行がある。どれも読み飛ばされるので、本屋は出ない。
    EXPECT_EQ(Convert("ほんや"), (Candidates{"翻や", "本や", "ほんや"}));
}

TEST_F(MiniSentenceTest, UnknownCharactersAreAddedEvenWhereDictionaryWordsExist) {
    // ほん は辞書の語。それでも、ほ と ん を1文字ずつの未知語として使う道が残る
    // (候補の ほんん は、ほ + ん + ん の未知語の並び)。
    EXPECT_EQ(Convert("ほんん"), (Candidates{"翻ん", "本ん", "ほんん"}));
}

TEST_F(MiniSentenceTest, ReturnsTheTopFiveCandidatesWithoutDuplicates) {
    EXPECT_EQ(Convert("ほんがすいたい"),
              (Candidates{"翻が吸いたい", "翻が衰退", "本が吸いたい", "本が衰退", "翻がすいたい"}));
}

TEST_F(MiniSentenceTest, TokenPenaltyChangesTheOrderOfSeveralCandidates) {
    EXPECT_EQ(Convert("ほんがすいたい", -1000),
              (Candidates{"翻が吸いたい", "本が吸いたい", "翻が衰退", "本が衰退", "翻がすいたい"}));
}

TEST_F(MiniSentenceTest, NbestOptionLimitsTheNumberOfCandidates) {
    SentenceOptions options;
    options.tokenPenalty = 0;
    options.nbest = 2;
    MozcSentenceConverter converter(*data_, nullptr, options);
    EXPECT_EQ(converter.Convert("ほんがすいたい"), (Candidates{"翻が吸いたい", "翻が衰退"}));
}

TEST_F(MiniSentenceTest, EmptyReadingReturnsNothing) {
    EXPECT_TRUE(Convert("").empty());
}

TEST_F(MiniSentenceTest, DoesNotCheckTheLengthOrTheKindOfCharacters) {
    // 長さと文字の種類を調べるのは ConversionEngine。ここでは、何が来ても、1文字ずつの未知語で
    // 格子がつながる。
    Candidates single = Convert("ぬ");
    ASSERT_EQ(single.size(), 1u);
    EXPECT_EQ(single[0], "ぬ");
    Candidates mixed = Convert("A1漢");
    ASSERT_EQ(mixed.size(), 1u);
    EXPECT_EQ(mixed[0], "A1漢");
}

// SKK-JISYO.L と個人用の辞書の語: 品詞は一般名詞、コストは SKK が 8000、個人用が 2000。
class MiniSentenceWithDictionaryTest : public MiniSentenceTest {
protected:
    void SetUp() override {
        MiniSentenceTest::SetUp();
        dir_.WriteFile("skk.txt", "ねこ /猫/\n");
        dir_.WriteFile("user.txt", "ねこ /寝子/\n");
    }

    TempDir dir_;
};

TEST_F(MiniSentenceWithDictionaryTest, WithoutADictionaryNoSkkOrUserWordIsAdded) {
    EXPECT_EQ(Convert("ねこ", 0, nullptr), (Candidates{"ねこ"}));
}

TEST_F(MiniSentenceWithDictionaryTest, SkkWordsAreAddedWithCost8000) {
    // 猫 = 100+8000+100 = 8200、未知語の ね+こ = 25100。
    Dictionary dictionary(dir_.File("skk.txt"));
    EXPECT_EQ(Convert("ねこ", 0, &dictionary), (Candidates{"猫", "ねこ"}));
}

TEST_F(MiniSentenceWithDictionaryTest, UserWordsAreAddedWithCost2000AndComeFirst) {
    // 寝子 = 100+2000+100 = 2200、猫 = 8200、ねこ = 25100。
    Dictionary dictionary(dir_.File("skk.txt"));
    dictionary.SetUserDictionaryPath(dir_.File("user.txt"));
    EXPECT_EQ(Convert("ねこ", 0, &dictionary), (Candidates{"寝子", "猫", "ねこ"}));
}

TEST_F(MiniSentenceWithDictionaryTest, SkkAndUserWordsJoinMozcWordsInOneLattice) {
    // ねこ は Mozc の語ではない。ほん(Mozc)と ねこ(SKK・個人用)を、1つの文に並べられる。
    Dictionary dictionary(dir_.File("skk.txt"));
    dictionary.SetUserDictionaryPath(dir_.File("user.txt"));
    Candidates result = Convert("ほんがねこ", 0, &dictionary);
    ASSERT_FALSE(result.empty());
    EXPECT_EQ(result.front(), "翻が寝子");
}

// ---------------------------------------------------------------------------
// 本物のデータ
// ---------------------------------------------------------------------------

namespace {

// 18文(参照実装と同じ)。読みと、正解。
const std::vector<std::pair<std::string, std::string>> kSentences = {
    {"むぎちゃがすいたい", "麦茶が吸いたい"},
    {"むぎちゃがのみたい", "麦茶が飲みたい"},
    {"きょうはてんきがいい", "今日は天気がいい"},
    {"わたしはほんをよむ", "私は本を読む"},
    {"あしたはあめがふるでしょう", "明日は雨が降るでしょう"},
    {"かんじをへんかんする", "漢字を変換する"},
    {"きょうはいいてんきですね", "今日はいい天気ですね"},
    {"あしたかいしゃにいきます", "明日会社に行きます"},
    {"このほんをよみたい", "この本を読みたい"},
    {"ごはんをたべにいこう", "ご飯を食べに行こう"},
    {"いまなんじですか", "今何時ですか"},
    {"でんしゃがおくれています", "電車が遅れています"},
    {"にほんごをべんきょうする", "日本語を勉強する"},
    {"そらがあおい", "空が青い"},
    {"ともだちとあそびにいった", "友達と遊びに行った"},
    {"むすめがうまれた", "娘が生まれた"},
    {"おふろにはいりたい", "お風呂に入りたい"},
    {"みずをのみたい", "水を飲みたい"},
};

}  // namespace

class RealDataSentenceTest : public ::testing::Test {
protected:
    void SetUp() override {
        const char* directory = std::getenv("KANADE_TEST_MOZC_DATA");
        if (directory == nullptr || directory[0] == '\0') {
            GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
        }
        std::string error;
        data_ = MozcData::Load(directory, &error);
        ASSERT_NE(data_, nullptr) << "データを読み込めない: " << directory << ": " << error;
        // 参照実装は Mozc の語だけを使うので、SKK・個人用の辞書は渡さない。
        converter_ = std::make_unique<MozcSentenceConverter>(*data_, nullptr);
    }

    std::unique_ptr<MozcData> data_;
    std::unique_ptr<MozcSentenceConverter> converter_;
};

TEST_F(RealDataSentenceTest, MatchesTheGoldenFileOfTheReferenceImplementation) {
    std::ifstream in(kGoldenPath);
    ASSERT_TRUE(in.is_open()) << kGoldenPath;
    std::string line;
    size_t lines = 0;
    while (std::getline(in, line)) {
        if (line.empty()) {
            continue;
        }
        std::vector<std::string> fields;
        std::stringstream stream(line);
        std::string field;
        while (std::getline(stream, field, '\t')) {
            fields.push_back(field);
        }
        ASSERT_GE(fields.size(), 2u) << line;
        const std::string reading = fields[0];
        const Candidates expected(fields.begin() + 1, fields.end());
        EXPECT_EQ(converter_->Convert(reading), expected) << reading;
        ++lines;
    }
    EXPECT_EQ(lines, kSentences.size());
}

TEST_F(RealDataSentenceTest, TheAnswerIsFirstForMostSentencesAndInTheTopFiveForAll) {
    size_t first = 0;
    size_t inTopFive = 0;
    for (const auto& [reading, answer] : kSentences) {
        const Candidates result = converter_->Convert(reading);
        if (!result.empty() && result.front() == answer) {
            ++first;
        }
        for (const std::string& candidate : result) {
            if (candidate == answer) {
                ++inTopFive;
                break;
            }
        }
    }
    EXPECT_GE(first, 15u);
    EXPECT_EQ(inTopFive, kSentences.size());
}

TEST_F(RealDataSentenceTest, MugichaGaSuitaiHasTheWantedSentenceInItsCandidates) {
    // 先頭は 麦茶が衰退 で、麦茶が吸いたい は2番目。
    const Candidates result = converter_->Convert("むぎちゃがすいたい");
    bool found = false;
    for (const std::string& candidate : result) {
        found = found || candidate == "麦茶が吸いたい";
    }
    EXPECT_TRUE(found);
}

TEST_F(RealDataSentenceTest, NomuAndItsConjugationsConvertToNomuInsteadOfNoMu) {
    // boundary.def の文頭・文末罰則(PrefixPenalty・SuffixPenalty)により、
    // 文頭の助詞「の」+「無/見ます/見たい/見に行く」への誤分割を防ぎ「飲む」系が1位になる。
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"のむ", "飲む"},
        {"のみます", "飲みます"},
        {"のみたい", "飲みたい"},
        {"のんだ", "飲んだ"},
        {"のみにいく", "飲みに行く"},
    };
    for (const auto& [reading, expected] : cases) {
        SCOPED_TRACE(reading);
        const Candidates result = converter_->Convert(reading);
        ASSERT_FALSE(result.empty());
        EXPECT_EQ(result.front(), expected);
    }
}
