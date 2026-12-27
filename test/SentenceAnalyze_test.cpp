// 文の変換(2段目)の受け入れテスト: SentenceAnalyzer / MozcSentenceConverter::Analyze
// (最良の1経路の、語の並び)。
// 仕様は ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-segment.md「4.2」(不変条件 I1〜I5)。
//
//   I1 並びが読みを隙間なく覆う。
//   I2 Analyze の語の表記をつなげた文字列 = Convert の1位。
//   I3 Convert の結果は変わらない(1段目の期待値ファイルは SentenceConverter_test.cpp。ここでは、
//      Analyze を呼んでも、Convert の結果が変わらないことを確かめる)。
//   I4 語の内容(表記・左右の品詞番号)。未知語・SKK・個人用の語は、一般名詞の番号。
//   I5 経路の順序: (1)コスト (2)表記のバイト順 (3)語の数 (4)語ごとの(終了位置、表記のバイト数、左右の品詞番号)。
//
// 小さい偽データ(test/data/mozc_mini/)の期待値は、参照実装(tools/segment_reference.py の
// --sentence、tools/sentence_reference.py の --analyze)で計算した。I5 の項目ごとの確認には、
// このファイルの中で作る、さらに小さなデータを使う。

#include "../include/SentenceConverter.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "../include/Dictionary.h"
#include "../include/MozcData.h"
#include "../include/SentenceAnalyzer.h"
#include "TempDir.h"

namespace {

const char* kMiniDir = "test/data/mozc_mini";

using Candidates = std::vector<std::string>;
using Tokens = std::vector<AnalyzedToken>;

SentenceOptions Options(int tokenPenalty, size_t nbest = 5) {
    SentenceOptions options;
    options.tokenPenalty = tokenPenalty;
    options.nbest = nbest;
    return options;
}

// 語の並びを、読める1行にする。例: "0-6:吸い(3,3) 6-12:たい(4,4)"
// 書式: 開始-終了:表記(左の品詞番号,右の品詞番号)。開始・終了は、読みの中のバイト位置。
std::string Describe(const Tokens& tokens) {
    std::string text;
    for (const AnalyzedToken& token : tokens) {
        if (!text.empty()) {
            text += ' ';
        }
        text += std::to_string(token.begin) + "-" + std::to_string(token.end) + ":" +
                token.surface + "(" + std::to_string(token.lid) + "," +
                std::to_string(token.rid) + ")";
    }
    return text;
}

std::string Join(const Tokens& tokens) {
    std::string text;
    for (const AnalyzedToken& token : tokens) {
        text += token.surface;
    }
    return text;
}

bool StartsACharacter(char byte) {
    return (static_cast<unsigned char>(byte) & 0xC0) != 0x80;
}

// I1: 並びが読みを隙間なく覆う。
void ExpectTiles(const std::string& reading, const Tokens& tokens) {
    ASSERT_FALSE(tokens.empty()) << reading;
    EXPECT_EQ(tokens.front().begin, 0u) << reading;
    EXPECT_EQ(tokens.back().end, reading.size()) << reading;
    for (size_t i = 0; i < tokens.size(); ++i) {
        EXPECT_LT(tokens[i].begin, tokens[i].end) << reading;
        EXPECT_FALSE(tokens[i].surface.empty()) << reading;
        EXPECT_TRUE(StartsACharacter(reading[tokens[i].begin])) << reading;
        if (tokens[i].end < reading.size()) {
            EXPECT_TRUE(StartsACharacter(reading[tokens[i].end])) << reading;
        }
        if (i + 1 < tokens.size()) {
            EXPECT_EQ(tokens[i].end, tokens[i + 1].begin) << reading;
        }
    }
}

// 偽データで調べる読み。辞書の語、未知語、1文字、ASCII と漢字が混ざったもの。
const std::vector<std::string>& MiniReadings() {
    static const std::vector<std::string> readings = {
        "すいたい",     "ほんがすいたい", "いぬ",     "ほん",
        "ほんや",       "ほんん",         "ぬ",       "A1漢",
        "すいたいほん", "ほんをいぬ",     "がすいたい", "ほんがほんがすいたい",
    };
    return readings;
}

}  // namespace

// ---------------------------------------------------------------------------
// 偽データ(test/data/mozc_mini/)
// ---------------------------------------------------------------------------

class MiniAnalyzeTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::string error;
        data_ = MozcData::Load(kMiniDir, &error);
        ASSERT_NE(data_, nullptr) << error;
    }

    Tokens Analyze(const std::string& reading, int tokenPenalty = 0,
                   const Dictionary* dictionary = nullptr, size_t nbest = 5) const {
        MozcSentenceConverter converter(*data_, dictionary, Options(tokenPenalty, nbest));
        return converter.Analyze(reading);
    }

    Candidates Convert(const std::string& reading, int tokenPenalty = 0,
                       const Dictionary* dictionary = nullptr, size_t nbest = 5) const {
        MozcSentenceConverter converter(*data_, dictionary, Options(tokenPenalty, nbest));
        return converter.Convert(reading);
    }

    std::unique_ptr<MozcData> data_;
};

TEST_F(MiniAnalyzeTest, AnEmptyReadingGivesNoTokens) {
    EXPECT_TRUE(Analyze("").empty());
}

TEST_F(MiniAnalyzeTest, TheBestPathWithoutAPenaltyIsTwoWords) {
    // 吸い+たい = 4500、衰退 = 5000(SentenceConverter_test.cpp の TheCheapestPathComesFirst と同じ)。
    EXPECT_EQ(Describe(Analyze("すいたい", 0)), "0-6:吸い(3,3) 6-12:たい(4,4)");
}

TEST_F(MiniAnalyzeTest, ATokenPenaltyMakesTheOneWordPathWin) {
    // 1語ごとに +1000: 衰退(1語)= 6000、吸いたい(2語)= 6500。
    EXPECT_EQ(Describe(Analyze("すいたい", 1000)), "0-12:衰退(5,5)");
}

TEST_F(MiniAnalyzeTest, PositionsAreByteOffsetsInTheReading) {
    // ひらがな1文字は3バイト。ほん = 0〜6、が = 6〜9、すい = 9〜15、たい = 15〜21。
    EXPECT_EQ(Describe(Analyze("ほんがすいたい", 0)),
              "0-6:翻(1,1) 6-9:が(2,2) 9-15:吸い(3,3) 15-21:たい(4,4)");
    EXPECT_EQ(Describe(Analyze("ほんがすいたい", 1000)),
              "0-6:翻(1,1) 6-9:が(2,2) 9-21:衰退(5,5)");
}

TEST_F(MiniAnalyzeTest, EqualCostsAreOrderedByTheUtf8BytesOfTheText) {
    // 犬と戌は、同じコスト。戌(U+620C)が犬(U+72AC)より前(経路の順序の項目2)。
    EXPECT_EQ(Describe(Analyze("いぬ", 0)), "0-6:戌(1,1)");
}

TEST_F(MiniAnalyzeTest, TheCheapestRowOfTheSameReadingAndSurfaceIsUsed) {
    // 翻は、dictionary00 に 4000、dictionary05 に 2000 の2行がある。どちらを使っても、語の並びは同じ。
    EXPECT_EQ(Describe(Analyze("ほん", 0)), "0-6:翻(1,1)");
}

TEST_F(MiniAnalyzeTest, UnknownCharactersAreGeneralNounTokensOneCharacterEach) {
    // 一般名詞の番号は 1(id.def の「名詞,一般,*,*,*,*,*」)。
    EXPECT_EQ(Describe(Analyze("ぬ", 0)), "0-3:ぬ(1,1)");
    // 辞書の語がある位置にも、未知語の道は残る(ほんや は、翻 + 未知語の や が最良)。
    EXPECT_EQ(Describe(Analyze("ほんや", 0)), "0-6:翻(1,1) 6-9:や(1,1)");
    EXPECT_EQ(Describe(Analyze("ほんん", 0)), "0-6:翻(1,1) 6-9:ん(1,1)");
}

TEST_F(MiniAnalyzeTest, TheLengthAndTheKindOfCharactersAreNotChecked) {
    // ASCII は1バイト、漢字は3バイト。1文字ずつの未知語になる。
    EXPECT_EQ(Describe(Analyze("A1漢", 0)), "0-1:A(1,1) 1-2:1(1,1) 2-5:漢(1,1)");
}

TEST_F(MiniAnalyzeTest, AFarWordThatNeedsALaterStartStillTilesTheReading) {
    EXPECT_EQ(Describe(Analyze("すいたいほん", 0)), "0-6:吸い(3,3) 6-12:たい(4,4) 12-18:翻(1,1)");
    EXPECT_EQ(Describe(Analyze("すいたいほん", 1000)), "0-12:衰退(5,5) 12-18:翻(1,1)");
}

// SKK-JISYO.L と個人用の辞書の語(1段目の設計書 4.2)は、左右とも一般名詞の番号の語として、並びに入る。
class MiniAnalyzeWithDictionaryTest : public MiniAnalyzeTest {
protected:
    void SetUp() override {
        MiniAnalyzeTest::SetUp();
        dir_.WriteFile("skk.txt", "ねこ /猫/\n");
        dir_.WriteFile("user.txt", "ねこ /寝子/\n");
    }

    TempDir dir_;
};

TEST_F(MiniAnalyzeWithDictionaryTest, WithoutADictionaryNoSkkOrUserWordIsUsed) {
    EXPECT_EQ(Describe(Analyze("ねこ", 0, nullptr)), "0-3:ね(1,1) 3-6:こ(1,1)");
}

TEST_F(MiniAnalyzeWithDictionaryTest, ASkkWordIsAGeneralNounToken) {
    Dictionary dictionary(dir_.File("skk.txt"));
    EXPECT_EQ(Describe(Analyze("ねこ", 0, &dictionary)), "0-6:猫(1,1)");
}

TEST_F(MiniAnalyzeWithDictionaryTest, AUserWordIsAGeneralNounTokenAndComesFirst) {
    Dictionary dictionary(dir_.File("skk.txt"));
    dictionary.SetUserDictionaryPath(dir_.File("user.txt"));
    EXPECT_EQ(Describe(Analyze("ねこ", 0, &dictionary)), "0-6:寝子(1,1)");
    EXPECT_EQ(Describe(Analyze("ほんがねこ", 0, &dictionary)),
              "0-6:翻(1,1) 6-9:が(2,2) 9-15:寝子(1,1)");
}

TEST_F(MiniAnalyzeWithDictionaryTest, AnalyzePathsUsesTheSameDictionaryAsConvert) {
    Dictionary dictionary(dir_.File("skk.txt"));
    dictionary.SetUserDictionaryPath(dir_.File("user.txt"));
    for (const char* reading : {"ねこ", "ほんがねこ", "ねこほん", "ねこねこ"}) {
        SCOPED_TRACE(reading);
        MozcSentenceConverter converter(*data_, &dictionary, Options(0));
        const Candidates converted = converter.Convert(reading);
        const std::vector<AnalyzedPath> paths = converter.AnalyzePaths(reading);
        ASSERT_FALSE(converted.empty());
        ASSERT_EQ(paths.size(), converted.size());
        for (size_t i = 0; i < paths.size(); ++i) {
            EXPECT_EQ(paths[i].surface, converted[i]) << i;
            EXPECT_EQ(Join(paths[i].tokens), paths[i].surface) << i;
            ExpectTiles(reading, paths[i].tokens);
        }
    }
    MozcSentenceConverter converter(*data_, &dictionary, Options(0));
    const std::vector<AnalyzedPath> neko = converter.AnalyzePaths("ねこ");
    ASSERT_FALSE(neko.empty());
    EXPECT_EQ(neko.front().surface, "寝子");
}

// ---------------------------------------------------------------------------
// 不変条件 I1・I2・I3・インターフェース
// ---------------------------------------------------------------------------

TEST_F(MiniAnalyzeTest, I1TheTokensTileTheReading) {
    for (const std::string& reading : MiniReadings()) {
        for (int tokenPenalty : {0, -1000, 1000}) {
            for (size_t nbest : {1u, 2u, 5u}) {
                SCOPED_TRACE(reading + " tp=" + std::to_string(tokenPenalty) +
                             " nbest=" + std::to_string(nbest));
                ExpectTiles(reading, Analyze(reading, tokenPenalty, nullptr, nbest));
            }
        }
    }
}

TEST_F(MiniAnalyzeTest, I2TheSurfacesJoinedAreTheFirstCandidateOfConvert) {
    for (const std::string& reading : MiniReadings()) {
        for (int tokenPenalty : {0, -1000, 1000}) {
            for (size_t nbest : {1u, 2u, 5u}) {
                SCOPED_TRACE(reading + " tp=" + std::to_string(tokenPenalty) +
                             " nbest=" + std::to_string(nbest));
                const Candidates converted = Convert(reading, tokenPenalty, nullptr, nbest);
                const Tokens tokens = Analyze(reading, tokenPenalty, nullptr, nbest);
                ASSERT_FALSE(converted.empty());
                EXPECT_EQ(Join(tokens), converted.front());
            }
        }
    }
}

TEST_F(MiniAnalyzeWithDictionaryTest, I2HoldsWithSkkAndUserWordsToo) {
    Dictionary dictionary(dir_.File("skk.txt"));
    dictionary.SetUserDictionaryPath(dir_.File("user.txt"));
    for (const char* reading : {"ねこ", "ほんがねこ", "ねこほん", "ねこねこ"}) {
        SCOPED_TRACE(reading);
        const Candidates converted = Convert(reading, 0, &dictionary);
        const Tokens tokens = Analyze(reading, 0, &dictionary);
        ASSERT_FALSE(converted.empty());
        EXPECT_EQ(Join(tokens), converted.front());
        ExpectTiles(reading, tokens);
    }
}

TEST_F(MiniAnalyzeTest, I2AnEmptyConvertMeansAnEmptyAnalyze) {
    EXPECT_TRUE(Convert("").empty());
    EXPECT_TRUE(Analyze("").empty());
}

TEST_F(MiniAnalyzeTest, I3CallingAnalyzeDoesNotChangeConvert) {
    for (const std::string& reading : MiniReadings()) {
        SCOPED_TRACE(reading);
        MozcSentenceConverter converter(*data_, nullptr, Options(-1000));
        const Candidates before = converter.Convert(reading);
        const Tokens tokens = converter.Analyze(reading);
        const Candidates after = converter.Convert(reading);
        EXPECT_FALSE(tokens.empty());
        EXPECT_EQ(before, after);
    }
}

TEST_F(MiniAnalyzeTest, TheConverterIsBothASentenceConverterAndASentenceAnalyzer) {
    MozcSentenceConverter converter(*data_, nullptr, Options(0));
    const SentenceConverter& asConverter = converter;
    const SentenceAnalyzer& asAnalyzer = converter;
    EXPECT_EQ(asConverter.Convert("すいたい").front(), "吸いたい");
    EXPECT_EQ(Describe(asAnalyzer.Analyze("すいたい")), "0-6:吸い(3,3) 6-12:たい(4,4)");
}

// 文節に切る経路を選ぶために、変換の上位の経路を、語の並びつきで返す(設計書 3.)。
TEST_F(MiniAnalyzeTest, AnalyzePathsHasTheSameSurfacesAndOrderAsConvert) {
    for (const std::string& reading : MiniReadings()) {
        SCOPED_TRACE(reading);
        MozcSentenceConverter converter(*data_, nullptr, Options(0));
        const Candidates converted = converter.Convert(reading);
        const std::vector<AnalyzedPath> paths = converter.AnalyzePaths(reading);
        ASSERT_EQ(paths.size(), converted.size());
        for (size_t i = 0; i < paths.size(); ++i) {
            EXPECT_EQ(paths[i].surface, converted[i]) << i;
            EXPECT_EQ(Join(paths[i].tokens), paths[i].surface) << i;
            ExpectTiles(reading, paths[i].tokens);
        }
    }
}

TEST_F(MiniAnalyzeTest, AnalyzePathsOfAnEmptyReadingIsEmpty) {
    MozcSentenceConverter converter(*data_, nullptr, Options(0));
    EXPECT_TRUE(converter.AnalyzePaths("").empty());
}

// tokenPenalty・nbest を変えても、AnalyzePaths は Convert と同じ K と順番になる。
TEST_F(MiniAnalyzeTest, AnalyzePathsFollowsTheSentenceOptions) {
    for (const std::string& reading : MiniReadings()) {
        for (int tokenPenalty : {0, -1000, 1000}) {
            for (size_t nbest : {1u, 2u, 5u}) {
                SCOPED_TRACE(reading + " tp=" + std::to_string(tokenPenalty) +
                             " nbest=" + std::to_string(nbest));
                MozcSentenceConverter converter(*data_, nullptr,
                                                Options(tokenPenalty, nbest));
                const Candidates converted = converter.Convert(reading);
                const std::vector<AnalyzedPath> paths = converter.AnalyzePaths(reading);
                ASSERT_EQ(paths.size(), converted.size());
                EXPECT_LE(paths.size(), nbest);
                for (size_t i = 0; i < paths.size(); ++i) {
                    EXPECT_EQ(paths[i].surface, converted[i]) << i;
                    EXPECT_EQ(Join(paths[i].tokens), paths[i].surface) << i;
                    ExpectTiles(reading, paths[i].tokens);
                }
            }
        }
    }
}

// AnalyzePaths を呼んでも、Convert と Analyze の結果は変わらない。先に呼んでも同じ。
TEST_F(MiniAnalyzeTest, CallingAnalyzePathsDoesNotChangeConvert) {
    for (const std::string& reading : MiniReadings()) {
        for (int tokenPenalty : {-1000, 0}) {
            SCOPED_TRACE(reading + " tp=" + std::to_string(tokenPenalty));
            MozcSentenceConverter converter(*data_, nullptr, Options(tokenPenalty));
            const Candidates before = converter.Convert(reading);
            const std::vector<AnalyzedPath> paths = converter.AnalyzePaths(reading);
            const Candidates after = converter.Convert(reading);
            EXPECT_EQ(before, after);
            EXPECT_FALSE(paths.empty());
            const Tokens analyzed = converter.Analyze(reading);
            converter.AnalyzePaths(reading);
            EXPECT_EQ(Describe(converter.Analyze(reading)), Describe(analyzed));

            MozcSentenceConverter fresh(*data_, nullptr, Options(tokenPenalty));
            const std::vector<AnalyzedPath> pathsFirst = fresh.AnalyzePaths(reading);
            EXPECT_FALSE(pathsFirst.empty());
            EXPECT_EQ(fresh.Convert(reading), before);
        }
    }
}

namespace {

// Analyze だけを実装した古い偽物。AnalyzePaths の既定は、この1経路を返す。
class AnalyzeOnlyAnalyzer : public SentenceAnalyzer {
public:
    explicit AnalyzeOnlyAnalyzer(const Tokens& tokens) : tokens_(tokens) {}
    Tokens Analyze(const std::string&) const override { return tokens_; }

private:
    Tokens tokens_;
};

}  // namespace

TEST(SentenceAnalyzerDefaultTest, AnalyzePathsReturnsTheAnalyzedTokensAsOnePath) {
    const Tokens tokens = {
        AnalyzedToken{0, 3, "あ", 1, 1},
        AnalyzedToken{3, 6, "い", 1, 1},
    };
    const AnalyzeOnlyAnalyzer analyzer(tokens);
    const std::vector<AnalyzedPath> paths = analyzer.AnalyzePaths("あい");
    ASSERT_EQ(paths.size(), 1u);
    EXPECT_EQ(paths[0].surface, "あい");
    ASSERT_EQ(paths[0].tokens.size(), 2u);
    EXPECT_EQ(paths[0].tokens[0].surface, "あ");
    EXPECT_EQ(paths[0].tokens[1].surface, "い");
}

TEST(SentenceAnalyzerDefaultTest, AnalyzePathsOfNoTokensIsEmpty) {
    const AnalyzeOnlyAnalyzer analyzer(Tokens{});
    EXPECT_TRUE(analyzer.AnalyzePaths("あい").empty());
}

TEST(SentenceAnalyzerDefaultTest, AnalyzePathsOfTokensWithEmptySurfacesIsEmpty) {
    const Tokens tokens = {AnalyzedToken{0, 3, "", 1, 1}};
    const AnalyzeOnlyAnalyzer analyzer(tokens);
    EXPECT_TRUE(analyzer.AnalyzePaths("あ").empty());
}

// ---------------------------------------------------------------------------
// I5: 経路の順序の項目3・4(同じコスト・同じ表記の、語の切れ目や品詞が違う経路の代表)
// ---------------------------------------------------------------------------
//
// 項目ごとに、そこで勝負が決まる、小さなデータを、このテストの中で作る。
// 品詞は3つ(0 文頭・文末、1 名詞,一般 = 一般名詞、2 名詞,サ変接続)。1語ごとの罰則 tp は 0。
// つながりのコストは、特に書かなければ、すべて 0。

namespace {

const char* kThreePos =
    "0 BOS/EOS,*,*,*,*,*,*\n"
    "1 名詞,一般,*,*,*,*,*\n"
    "2 名詞,サ変接続,*,*,*,*,*\n";

const std::vector<int>& ZeroConnection() {
    static const std::vector<int> zeros(9, 0);
    return zeros;
}

// 12ファイルを書いて、読み込む。dictionary は dictionary00.txt の中身。connection は N×N の値(左の品詞の
// 右の品詞番号が外側)。
std::unique_ptr<MozcData> LoadData(const TempDir& dir, const std::string& dictionary,
                                   const std::vector<int>& connection) {
    dir.WriteFile("id.def", kThreePos);
    std::string text = "3\n";
    for (int value : connection) {
        text += std::to_string(value) + "\n";
    }
    dir.WriteFile("connection_single_column.txt", text);
    dir.WriteFile("dictionary00.txt", dictionary);
    for (int i = 1; i <= 9; ++i) {
        dir.WriteFile("dictionary0" + std::to_string(i) + ".txt", "");
    }
    std::string error;
    std::unique_ptr<MozcData> data = MozcData::Load(dir.path().string(), &error);
    EXPECT_NE(data, nullptr) << error;
    return data;
}

}  // namespace

// 表記が空の語があると、Convert は空の表記の経路も返すが、AnalyzePaths はそれを除く。
TEST(SentenceAnalyzeEmptySurfaceTest, AnalyzePathsExcludesPathsWithEmptySurface) {
    TempDir dir;
    const std::string dictionary = "あ\t1\t1\t0\t\n";
    std::unique_ptr<MozcData> data = LoadData(dir, dictionary, ZeroConnection());
    ASSERT_NE(data, nullptr);
    MozcSentenceConverter converter(*data, nullptr, Options(0));
    const Candidates converted = converter.Convert("あ");
    ASSERT_GE(converted.size(), 2u);
    EXPECT_EQ(converted.front(), "");
    const std::vector<AnalyzedPath> paths = converter.AnalyzePaths("あ");
    ASSERT_FALSE(paths.empty());
    for (const AnalyzedPath& path : paths) {
        EXPECT_FALSE(path.surface.empty());
    }
    EXPECT_EQ(paths.front().surface, "あ");
}

class TieBreakTest : public ::testing::Test {
protected:
    // dictionary と connection で作ったデータで、読みを Analyze する(tp = 0)。
    std::string AnalyzeWith(const std::string& dictionary, const std::string& reading,
                            const std::vector<int>& connection = ZeroConnection()) {
        TempDir dir;
        std::unique_ptr<MozcData> data = LoadData(dir, dictionary, connection);
        if (data == nullptr) {
            return "(読み込めない)";
        }
        MozcSentenceConverter converter(*data, nullptr, Options(0));
        const Tokens tokens = converter.Analyze(reading);
        // I2 も、毎回確かめる。
        const Candidates converted = converter.Convert(reading);
        EXPECT_FALSE(converted.empty());
        if (!converted.empty()) {
            EXPECT_EQ(Join(tokens), converted.front()) << reading;
        }
        return Describe(tokens);
    }
};

TEST_F(TieBreakTest, Item3FewerWordsWinWhenTheCostAndTheTextAreTheSame) {
    // 「あい」を、1語(コスト 100)でも、「あ」+「い」の2語(50 + 50)でも作れる。表記は、どちらも「あい」。
    const std::string oneWordFirst =
        "あい\t1\t1\t100\tあい\n"
        "あ\t1\t1\t50\tあ\n"
        "い\t1\t1\t50\tい\n";
    const std::string twoWordsFirst =
        "あ\t1\t1\t50\tあ\n"
        "い\t1\t1\t50\tい\n"
        "あい\t1\t1\t100\tあい\n";
    EXPECT_EQ(AnalyzeWith(oneWordFirst, "あい"), "0-6:あい(1,1)");
    EXPECT_EQ(AnalyzeWith(twoWordsFirst, "あい"), "0-6:あい(1,1)");
}

TEST_F(TieBreakTest, Item4TheEarlierEndPositionWinsWhenTheWordCountIsTheSame) {
    // 「あいう」を、「あ」+「いう」でも、「あい」+「う」でも作れる(どちらも2語、コスト 100、表記「あいう」)。
    // 最初の語の終了位置は、3 と 6。小さい方(「あ」+「いう」)が代表。
    const std::string order1 =
        "あ\t1\t1\t50\tあ\n"
        "いう\t1\t1\t50\tいう\n"
        "あい\t1\t1\t50\tあい\n"
        "う\t1\t1\t50\tう\n";
    const std::string order2 =
        "う\t1\t1\t50\tう\n"
        "あい\t1\t1\t50\tあい\n"
        "いう\t1\t1\t50\tいう\n"
        "あ\t1\t1\t50\tあ\n";
    EXPECT_EQ(AnalyzeWith(order1, "あいう"), "0-3:あ(1,1) 3-9:いう(1,1)");
    EXPECT_EQ(AnalyzeWith(order2, "あいう"), "0-3:あ(1,1) 3-9:いう(1,1)");
}

TEST_F(TieBreakTest, Item4TheShorterSurfaceInBytesWinsWhenTheEndPositionsAreTheSame) {
    // 読み「あいう」を、(あ → "a")+(いう → "bc") と (あ → "ab")+(いう → "c") で作れる。表記は、どちらも "abc"、
    // 語の数も、終了位置(3、9)も同じ。最初の語の表記のバイト数が 1 と 2。小さい方が代表。
    // 2つの経路を混ぜた (a + c)、(ab + bc) は、品詞のつながりのコスト(10000)で、遠ざけてある:
    // 品詞1 の語どうし、品詞2 の語どうしは、つながりが 0。品詞1 と 2 の間は 10000。
    const std::vector<int> connection = {
        0, 0, 0,      // 文頭 → 文末、品詞1、品詞2
        0, 0, 10000,  // 品詞1 の右 → 文末、品詞1、品詞2
        0, 10000, 0,  // 品詞2 の右 → 文末、品詞1、品詞2
    };
    const std::string dictionary =
        "あ\t1\t1\t50\ta\n"
        "いう\t1\t1\t50\tbc\n"
        "あ\t2\t2\t50\tab\n"
        "いう\t2\t2\t50\tc\n";
    EXPECT_EQ(AnalyzeWith(dictionary, "あいう", connection), "0-3:a(1,1) 3-9:bc(1,1)");

    // 行の並びを逆にしても、同じ(辞書の行の順で決まっているのではない)。
    const std::string reversed =
        "いう\t2\t2\t50\tc\n"
        "あ\t2\t2\t50\tab\n"
        "いう\t1\t1\t50\tbc\n"
        "あ\t1\t1\t50\ta\n";
    EXPECT_EQ(AnalyzeWith(reversed, "あいう", connection), "0-3:a(1,1) 3-9:bc(1,1)");
}

TEST_F(TieBreakTest, Item4TheSmallerPartOfSpeechNumberWinsWhenEverythingElseIsTheSame) {
    // 同じ読み・同じ表記・同じコストで、品詞番号だけが違う2行。左右の品詞番号が小さい方が代表。
    const std::string twoFirst =
        "あ\t2\t2\t50\ta\n"
        "あ\t1\t1\t50\ta\n";
    const std::string oneFirst =
        "あ\t1\t1\t50\ta\n"
        "あ\t2\t2\t50\ta\n";
    EXPECT_EQ(AnalyzeWith(twoFirst, "あ"), "0-3:a(1,1)");
    EXPECT_EQ(AnalyzeWith(oneFirst, "あ"), "0-3:a(1,1)");
}

TEST_F(TieBreakTest, Item4TheLeftNumberIsComparedBeforeTheRightNumber) {
    // 左の品詞番号が小さい方が先(左右が違う2行: (1,2) と (2,1))。どちらも、つながりのコストは 0。
    const std::string rows =
        "あ\t2\t1\t50\ta\n"
        "あ\t1\t2\t50\ta\n";
    EXPECT_EQ(AnalyzeWith(rows, "あ"), "0-3:a(1,2)");
}

TEST_F(TieBreakTest, ConvertIsNotAffectedByTheTieBreaksOfTheRepresentative) {
    // 項目3・4 は、同じ表記の経路の代表を決めるだけ。表記の列は、変わらない(I3)。
    TempDir dir;
    const std::string dictionary =
        "あい\t1\t1\t100\tあい\n"
        "あ\t1\t1\t50\tあ\n"
        "い\t1\t1\t50\tい\n";
    std::unique_ptr<MozcData> data = LoadData(dir, dictionary, ZeroConnection());
    ASSERT_NE(data, nullptr);
    MozcSentenceConverter converter(*data, nullptr, Options(0));
    EXPECT_EQ(converter.Convert("あい"), (Candidates{"あい"}));
}
