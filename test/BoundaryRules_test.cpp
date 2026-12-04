// 文の変換の受け入れテスト: BoundaryRules(segmenter.def と boundary.def)。
//
// 偽の6品詞(test/data/mozc_mini/id.def と同じ)と、テストの中に書いた小さな .def のテキストで、
// BoundaryRules::Parse を確かめる(ファイルは読まない。ファイルを通した確認は MozcDataBoundary_test.cpp)。
// 本物のデータとの照合(境界表・罰則の配列のダイジェスト)は SegmentRealData_test.cpp。
//
// 期待値は、Mozc の gen_segmenter_code.py・gen_boundary_data.py の規則から手で決めた。
// 6品詞:
//   0 BOS/EOS,*,*,*,*,*,*
//   1 名詞,一般,*,*,*,*,*
//   2 助詞,格助詞,一般,*,*,*,*
//   3 動詞,自立,*,*,五段・サ行,連用形,*
//   4 助動詞,*,*,*,特殊・タイ,基本形,たい
//   5 名詞,サ変接続,*,*,*,*,*

#include "../include/BoundaryRules.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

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

constexpr int kN = 6;

// 片方のファイルを試すとき、もう片方に使う、正しい最小のファイル。
const char* kValidBoundary = "PREFIX\t助詞\t500\n";
const char* kValidSegmenter = "名詞,一般 助詞 false\n";

std::unique_ptr<BoundaryRules> Parse(const std::string& boundary, const std::string& segmenter,
                                     std::string* error) {
    return BoundaryRules::Parse(PosNames(), boundary, segmenter, error);
}

// segmenter.def のテキストだけを試す(boundary.def は、正しい最小のもの)。
std::unique_ptr<BoundaryRules> ParseSegmenter(const std::string& segmenter) {
    std::string error;
    std::unique_ptr<BoundaryRules> rules = Parse(kValidBoundary, segmenter, &error);
    EXPECT_NE(rules, nullptr) << "segmenter.def:\n" << segmenter << "\nerror: " << error;
    return rules;
}

// boundary.def のテキストだけを試す(segmenter.def は、正しい最小のもの)。
std::unique_ptr<BoundaryRules> ParseBoundary(const std::string& boundary) {
    std::string error;
    std::unique_ptr<BoundaryRules> rules = Parse(boundary, kValidSegmenter, &error);
    EXPECT_NE(rules, nullptr) << "boundary.def:\n" << boundary << "\nerror: " << error;
    return rules;
}

// 6×6 の境界表を、1行(36文字)にする。区切るマスが '1'、区切らないマスが '0'。左の品詞番号 rid が外側。
std::string Cells(const BoundaryRules& rules) {
    std::string cells;
    for (int32_t rid = 0; rid < kN; ++rid) {
        for (int32_t lid = 0; lid < kN; ++lid) {
            cells += rules.IsBoundary(rid, lid) ? '1' : '0';
        }
    }
    return cells;
}

// 「区切らない」マスだけを指定して、期待する表を作る(ほかは、全部 '1')。
std::string AllBoundariesExcept(const std::set<std::pair<int, int>>& notBoundary) {
    std::string cells;
    for (int rid = 0; rid < kN; ++rid) {
        for (int lid = 0; lid < kN; ++lid) {
            cells += notBoundary.count({rid, lid}) != 0 ? '0' : '1';
        }
    }
    return cells;
}

std::vector<int32_t> Prefixes(const BoundaryRules& rules) {
    std::vector<int32_t> values;
    for (int32_t i = 0; i < kN; ++i) {
        values.push_back(rules.PrefixPenalty(i));
    }
    return values;
}

std::vector<int32_t> Suffixes(const BoundaryRules& rules) {
    std::vector<int32_t> values;
    for (int32_t i = 0; i < kN; ++i) {
        values.push_back(rules.SuffixPenalty(i));
    }
    return values;
}

using Penalties = std::vector<int32_t>;

struct BadFile {
    const char* what;
    std::string text;
};

}  // namespace

// ---------------------------------------------------------------------------
// segmenter.def: 表の引き方
// ---------------------------------------------------------------------------

TEST(BoundaryRulesSegmenterTest, PartOfSpeechCountIsTheNumberOfNames) {
    auto rules = ParseSegmenter(kValidSegmenter);
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(rules->partOfSpeechCount(), kN);
}

TEST(BoundaryRulesSegmenterTest, ABoundaryIsTheDefaultWhenNoRuleMatches) {
    auto rules = ParseSegmenter("名詞,一般 助詞 false\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Cells(*rules), AllBoundariesExcept({{1, 2}}));
    EXPECT_FALSE(rules->IsBoundary(1, 2));
    EXPECT_TRUE(rules->IsBoundary(3, 4));  // どの行にも当たらない
    EXPECT_TRUE(rules->IsBoundary(2, 1));  // 向きが逆: 当たらない
}

TEST(BoundaryRulesSegmenterTest, TheFirstMatchingRuleWins) {
    auto first = ParseSegmenter("名詞 助詞 false\n* * true\n");
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(Cells(*first), AllBoundariesExcept({{1, 2}, {5, 2}}));

    auto reversed = ParseSegmenter("* * true\n名詞 助詞 false\n");
    ASSERT_NE(reversed, nullptr);
    EXPECT_EQ(Cells(*reversed), AllBoundariesExcept({}));
}

TEST(BoundaryRulesSegmenterTest, PartOfSpeechZeroIsAlwaysABoundary) {
    // どの規則も、品詞番号 0(文頭・文末)の行と列を、変えられない。
    auto rules = ParseSegmenter("* * false\n");
    ASSERT_NE(rules, nullptr);
    std::set<std::pair<int, int>> notBoundary;
    for (int rid = 1; rid < kN; ++rid) {
        for (int lid = 1; lid < kN; ++lid) {
            notBoundary.insert({rid, lid});
        }
    }
    EXPECT_EQ(Cells(*rules), AllBoundariesExcept(notBoundary));
    EXPECT_TRUE(rules->IsBoundary(0, 1));
    EXPECT_TRUE(rules->IsBoundary(1, 0));
    EXPECT_TRUE(rules->IsBoundary(0, 0));
}

TEST(BoundaryRulesSegmenterTest, OutOfRangeNumbersAreBoundaries) {
    auto rules = ParseSegmenter("* * false\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_FALSE(rules->IsBoundary(1, 1));
    EXPECT_TRUE(rules->IsBoundary(-1, 1));
    EXPECT_TRUE(rules->IsBoundary(1, -1));
    EXPECT_TRUE(rules->IsBoundary(kN, 1));
    EXPECT_TRUE(rules->IsBoundary(1, kN));
    EXPECT_TRUE(rules->IsBoundary(100000, 100000));
    EXPECT_TRUE(rules->IsBoundary(INT32_MAX, 1));
    EXPECT_TRUE(rules->IsBoundary(1, INT32_MIN));
}

// ---------------------------------------------------------------------------
// segmenter.def: パターンの読み方
// ---------------------------------------------------------------------------

TEST(BoundaryRulesSegmenterPatternTest, StarMatchesOneOrMoreCharactersButNotAComma) {
    // 「助詞,*,一般」: * は「格助詞」に当たる(品詞名の先頭から。末尾までは要求しない)。
    auto inside = ParseSegmenter("助詞,*,一般 * false\n");
    ASSERT_NE(inside, nullptr);
    EXPECT_EQ(Cells(*inside),
              AllBoundariesExcept({{2, 1}, {2, 2}, {2, 3}, {2, 4}, {2, 5}}));

    // 「名詞,*」: * は「一般」「サ変接続」のどちらにも当たる。
    auto noun = ParseSegmenter("名詞,* * false\n");
    ASSERT_NE(noun, nullptr);
    std::set<std::pair<int, int>> nounCells;
    for (int lid = 1; lid < kN; ++lid) {
        nounCells.insert({1, lid});
        nounCells.insert({5, lid});
    }
    EXPECT_EQ(Cells(*noun), AllBoundariesExcept(nounCells));

    // * は、コンマをまたがない: 8個のフィールドのパターンは、7個のフィールドの品詞名に当たらない。
    auto tooManyFields = ParseSegmenter("助詞,*,*,*,*,*,*,* * false\n");
    ASSERT_NE(tooManyFields, nullptr);
    EXPECT_EQ(Cells(*tooManyFields), AllBoundariesExcept({}));
}

TEST(BoundaryRulesSegmenterPatternTest, StarMatchesTheLiteralStarOfAPartOfSpeechName) {
    // 品詞名の「*」(フィールドが無いことを表す)にも、* は当たる。
    // 「助動詞,*,*,*,*,基本形,たい」の * は、「*」「*」「*」「特殊・タイ」に当たる。
    auto rules = ParseSegmenter("* 助動詞,*,*,*,*,基本形,たい false\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Cells(*rules), AllBoundariesExcept({{1, 4}, {2, 4}, {3, 4}, {4, 4}, {5, 4}}));
}

TEST(BoundaryRulesSegmenterPatternTest, AlternativesInParentheses) {
    auto simple = ParseSegmenter("(名詞|動詞) 助詞 false\n");
    ASSERT_NE(simple, nullptr);
    EXPECT_EQ(Cells(*simple), AllBoundariesExcept({{1, 2}, {3, 2}, {5, 2}}));

    // 選択肢の中に、コンマと * があってもよい。
    auto detailed = ParseSegmenter("(助詞,格助詞|動詞,自立,*,*,五段・サ行) 助動詞 false\n");
    ASSERT_NE(detailed, nullptr);
    EXPECT_EQ(Cells(*detailed), AllBoundariesExcept({{2, 4}, {3, 4}}));

    // 選択肢が1つだけのグループ。
    auto single = ParseSegmenter("(名詞) 助詞 false\n");
    ASSERT_NE(single, nullptr);
    EXPECT_EQ(Cells(*single), AllBoundariesExcept({{1, 2}, {5, 2}}));
}

TEST(BoundaryRulesSegmenterPatternTest, ACaretAtTheStartChangesNothing) {
    // 品詞名の先頭からの照合なので、^ があっても、なくても、同じ。
    auto without = ParseSegmenter("名詞 助詞 false\n(動詞|助動詞) * false\n");
    auto with = ParseSegmenter("^名詞 ^助詞 false\n^(動詞|助動詞) * false\n");
    ASSERT_NE(without, nullptr);
    ASSERT_NE(with, nullptr);
    EXPECT_EQ(Cells(*with), Cells(*without));
    EXPECT_FALSE(with->IsBoundary(1, 2));
    EXPECT_FALSE(with->IsBoundary(3, 1));
}

TEST(BoundaryRulesSegmenterPatternTest, AMatchNeedsOnlyTheStartOfTheName) {
    // segmenter.def は、品詞名の先頭に当たればよい。コンマの境目でなくてもよい。
    auto prefix = ParseSegmenter("名 助詞 false\n");
    ASSERT_NE(prefix, nullptr);
    EXPECT_EQ(Cells(*prefix), AllBoundariesExcept({{1, 2}, {5, 2}}));

    auto partial = ParseSegmenter("名詞,一 助詞 false\n");
    ASSERT_NE(partial, nullptr);
    EXPECT_EQ(Cells(*partial), AllBoundariesExcept({{1, 2}}));
}

TEST(BoundaryRulesSegmenterPatternTest, ADollarAtTheEndNeedsTheEndOfTheName) {
    // 「…,基本形,たい$」は、品詞名が「たい」で終わるときだけ。
    auto exact = ParseSegmenter("* 助動詞,*,*,*,*,基本形,たい$ false\n");
    ASSERT_NE(exact, nullptr);
    EXPECT_EQ(Cells(*exact), AllBoundariesExcept({{1, 4}, {2, 4}, {3, 4}, {4, 4}, {5, 4}}));

    // 「…,基本形,た$」は、「た」で終わる品詞名が無いので、当たらない。
    auto shorter = ParseSegmenter("* 助動詞,*,*,*,*,基本形,た$ false\n");
    ASSERT_NE(shorter, nullptr);
    EXPECT_EQ(Cells(*shorter), AllBoundariesExcept({}));

    // $ が無ければ、「…,基本形,た」は、先頭から当たる。
    auto noDollar = ParseSegmenter("* 助動詞,*,*,*,*,基本形,た false\n");
    ASSERT_NE(noDollar, nullptr);
    EXPECT_EQ(Cells(*noDollar), AllBoundariesExcept({{1, 4}, {2, 4}, {3, 4}, {4, 4}, {5, 4}}));
}

TEST(BoundaryRulesSegmenterPatternTest, ANonMatchingPatternNeverFiresAndIsNotAnError) {
    auto rules = ParseSegmenter("存在しない品詞 * false\n* 存在しない品詞 false\n* * true\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Cells(*rules), AllBoundariesExcept({}));
}

TEST(BoundaryRulesSegmenterPatternTest, AStarAloneMatchesEveryPartOfSpeechIncludingUnnamedOnes) {
    // 品詞名が空の番号(id.def に行が無い番号)にも、「*」だけのパターンは当たる。ほかのパターンは当たらない。
    std::vector<std::string> names = PosNames();
    names.push_back("");  // 番号 6: 名前が無い
    std::string error;
    auto starRule = BoundaryRules::Parse(names, kValidBoundary, "* 助詞 false\n", &error);
    ASSERT_NE(starRule, nullptr) << error;
    EXPECT_EQ(starRule->partOfSpeechCount(), 7);
    EXPECT_FALSE(starRule->IsBoundary(6, 2));
    EXPECT_FALSE(starRule->IsBoundary(1, 2));

    auto nounRule = BoundaryRules::Parse(names, kValidBoundary, "名詞 助詞 false\n", &error);
    ASSERT_NE(nounRule, nullptr) << error;
    EXPECT_TRUE(nounRule->IsBoundary(6, 2));  // 名前が空の品詞には、当たらない
    EXPECT_FALSE(nounRule->IsBoundary(1, 2));
}

// ---------------------------------------------------------------------------
// segmenter.def: ファイルの書き方
// ---------------------------------------------------------------------------

TEST(BoundaryRulesSegmenterFormatTest, TheResultIsReadWithoutRegardToCase) {
    auto upper = ParseSegmenter("名詞,一般 助詞 FALSE\n* * TRUE\n");
    auto mixed = ParseSegmenter("名詞,一般 助詞 False\n* * True\n");
    auto lower = ParseSegmenter("名詞,一般 助詞 false\n* * true\n");
    ASSERT_NE(upper, nullptr);
    ASSERT_NE(mixed, nullptr);
    ASSERT_NE(lower, nullptr);
    EXPECT_EQ(Cells(*upper), Cells(*lower));
    EXPECT_EQ(Cells(*mixed), Cells(*lower));
    EXPECT_FALSE(lower->IsBoundary(1, 2));
}

TEST(BoundaryRulesSegmenterFormatTest, CommentsBlankLinesTabsSpacesAndCrLfAreAllRead) {
    const std::string plain =
        "名詞,一般 助詞 false\n"
        "助詞,格助詞 動詞 true\n";
    const std::string messy =
        "# コメント\r\n"
        "\r\n"
        "   \t \r\n"
        "名詞,一般\t\t助詞   false\r\n"
        "# もう1つのコメント\r\n"
        "助詞,格助詞 \t 動詞\ttrue";  // 最後の行に、改行が無い
    auto expected = ParseSegmenter(plain);
    auto actual = ParseSegmenter(messy);
    ASSERT_NE(expected, nullptr);
    ASSERT_NE(actual, nullptr);
    EXPECT_EQ(Cells(*actual), Cells(*expected));
    EXPECT_FALSE(actual->IsBoundary(1, 2));
    EXPECT_TRUE(actual->IsBoundary(2, 3));
}

TEST(BoundaryRulesSegmenterFormatTest, ACommentMustStartInTheFirstColumn) {
    // 先頭の文字が # の行だけが、コメント。空白のあとの # は、コメントではない(列が合わない)。
    std::string error;
    auto rules = Parse(kValidBoundary, " # コメントではない\n名詞,一般 助詞 false\n", &error);
    EXPECT_EQ(rules, nullptr);
    EXPECT_FALSE(error.empty());
}

// ---------------------------------------------------------------------------
// segmenter.def: 壊れたファイルは、全体が失敗になる
// ---------------------------------------------------------------------------

TEST(BoundaryRulesSegmenterBrokenTest, AnyBrokenLineFailsTheWholeFile) {
    const std::vector<BadFile> bad = {
        {"2列", "名詞 助詞\n"},
        {"4列", "名詞 助詞 false 余分\n"},
        {"結果が true でも false でもない", "名詞 助詞 yes\n"},
        {"結果が数字", "名詞 助詞 0\n"},
        {"左のパターンに [", "名詞[ 助詞 false\n"},
        {"左のパターンに .", "名詞. 助詞 false\n"},
        {"左のパターンに +", "名詞+ 助詞 false\n"},
        {"左のパターンに ?", "名詞? 助詞 false\n"},
        {"左のパターンに {", "名詞{ 助詞 false\n"},
        {"左のパターンに }", "名詞} 助詞 false\n"},
        {"左のパターンに ]", "名詞] 助詞 false\n"},
        {"左のパターンに \\", "名詞\\ 助詞 false\n"},
        {"右のパターンに [", "名詞 助詞[ false\n"},
        {"入れ子のグループ", "((名詞)) 助詞 false\n"},
        {"グループの外の |", "名詞|動詞 助詞 false\n"},
        {"閉じていないグループ", "(名詞 助詞 false\n"},
        {"対応しない )", "名詞) 助詞 false\n"},
        {"要素が無い: ^ だけ", "^ 助詞 false\n"},
        {"要素が無い: $ だけ", "$ 助詞 false\n"},
        {"要素が無い: ^$", "^$ 助詞 false\n"},
        {"空のグループ", "() 助詞 false\n"},
        {"空の選択肢(末尾)", "(名詞|) 助詞 false\n"},
        {"空の選択肢(先頭)", "(|名詞) 助詞 false\n"},
        {"空の選択肢(中)", "(名詞||動詞) 助詞 false\n"},
        {"途中の ^", "名^詞 助詞 false\n"},
        {"途中の $", "名$詞 助詞 false\n"},
        {"途中の行が壊れている", "名詞,一般 助詞 false\n名詞 助詞 maybe\n助詞 動詞 true\n"},
    };
    for (const BadFile& file : bad) {
        SCOPED_TRACE(file.what);
        std::string error;
        std::unique_ptr<BoundaryRules> rules = Parse(kValidBoundary, file.text, &error);
        EXPECT_EQ(rules, nullptr);
        EXPECT_FALSE(error.empty());
    }
}

TEST(BoundaryRulesSegmenterBrokenTest, AGroupWithOneAlternativeIsNotBroken) {
    EXPECT_NE(ParseSegmenter("(名詞) 助詞 false\n"), nullptr);
    EXPECT_NE(ParseSegmenter("^(名詞|動詞),* 助詞,*$ false\n"), nullptr);
}

// ---------------------------------------------------------------------------
// boundary.def: 罰則
// ---------------------------------------------------------------------------

TEST(BoundaryRulesBoundaryTest, TheFirstMatchingRuleWinsForEachLabel) {
    auto rules = ParseBoundary(
        "PREFIX 助詞 500\n"
        "PREFIX 助詞,格助詞 700\n"
        "SUFFIX 名詞,一般 100\n"
        "SUFFIX 名詞 900\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Prefixes(*rules), (Penalties{0, 0, 500, 0, 0, 0}));
    // 名詞,一般 は、最初の行(100)。名詞,サ変接続 は、2行目の「名詞」(900)。
    EXPECT_EQ(Suffixes(*rules), (Penalties{0, 100, 0, 0, 0, 900}));
}

TEST(BoundaryRulesBoundaryTest, NoMatchMeansZero) {
    auto rules = ParseBoundary("PREFIX 存在しない品詞 300\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Prefixes(*rules), (Penalties{0, 0, 0, 0, 0, 0}));
    EXPECT_EQ(Suffixes(*rules), (Penalties{0, 0, 0, 0, 0, 0}));
}

TEST(BoundaryRulesBoundaryTest, PrefixAndSuffixAreIndependent) {
    auto suffixOnly = ParseBoundary("SUFFIX 助詞 800\n");
    ASSERT_NE(suffixOnly, nullptr);
    EXPECT_EQ(Prefixes(*suffixOnly), (Penalties{0, 0, 0, 0, 0, 0}));
    EXPECT_EQ(Suffixes(*suffixOnly), (Penalties{0, 0, 800, 0, 0, 0}));

    auto both = ParseBoundary("PREFIX 助詞 500\nSUFFIX 助詞 800\n");
    ASSERT_NE(both, nullptr);
    EXPECT_EQ(Prefixes(*both)[2], 500);
    EXPECT_EQ(Suffixes(*both)[2], 800);
}

TEST(BoundaryRulesBoundaryTest, TheCostRangeIs0To65535) {
    auto rules = ParseBoundary("PREFIX 助詞 0\nSUFFIX 助詞 65535\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(rules->PrefixPenalty(2), 0);
    EXPECT_EQ(rules->SuffixPenalty(2), 65535);
}

TEST(BoundaryRulesBoundaryTest, APatternWithoutATrailingCommaNeedsACommaOrTheEndAfterIt) {
    // boundary.def だけは、パターンが「,」で終わらないとき、当たった所の次が、「,」か品詞名の終わりであること。
    // 「名詞,一」は、「名詞,一般,…」の途中(次が「般」)で終わるので、当たらない。
    auto partial = ParseBoundary("PREFIX 名詞,一 300\n");
    ASSERT_NE(partial, nullptr);
    EXPECT_EQ(Prefixes(*partial), (Penalties{0, 0, 0, 0, 0, 0}));

    // 「名詞,一般」は、次が「,」なので当たる。名詞,サ変接続 には当たらない。
    auto exact = ParseBoundary("PREFIX 名詞,一般 300\n");
    ASSERT_NE(exact, nullptr);
    EXPECT_EQ(Prefixes(*exact), (Penalties{0, 300, 0, 0, 0, 0}));

    // 「名詞」は、次が「,」なので、名詞,一般 にも 名詞,サ変接続 にも当たる。
    auto group = ParseBoundary("PREFIX 名詞 300\n");
    ASSERT_NE(group, nullptr);
    EXPECT_EQ(Prefixes(*group), (Penalties{0, 300, 0, 0, 0, 300}));

    // 「名」は、次が「詞」なので、当たらない。segmenter.def なら当たる(上の AMatchNeedsOnlyTheStartOfTheName)。
    auto firstCharacter = ParseBoundary("PREFIX 名 300\n");
    ASSERT_NE(firstCharacter, nullptr);
    EXPECT_EQ(Prefixes(*firstCharacter), (Penalties{0, 0, 0, 0, 0, 0}));
}

TEST(BoundaryRulesBoundaryTest, APatternEndingWithACommaNeedsNothingAfterIt) {
    auto rules = ParseBoundary("PREFIX 名詞, 300\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Prefixes(*rules), (Penalties{0, 300, 0, 0, 0, 300}));
}

TEST(BoundaryRulesBoundaryTest, ADollarAtTheEndNeedsTheEndOfTheName) {
    auto exact = ParseBoundary("PREFIX 助動詞,*,*,*,*,基本形,たい$ 400\n");
    ASSERT_NE(exact, nullptr);
    EXPECT_EQ(Prefixes(*exact), (Penalties{0, 0, 0, 0, 400, 0}));

    auto shorter = ParseBoundary("PREFIX 助動詞,*,*,*,*,基本形,た$ 400\n");
    ASSERT_NE(shorter, nullptr);
    EXPECT_EQ(Prefixes(*shorter), (Penalties{0, 0, 0, 0, 0, 0}));
}

TEST(BoundaryRulesBoundaryTest, StarsAndAlternativesAreRead) {
    auto rules = ParseBoundary("PREFIX ^(動詞|助動詞),* 250\nSUFFIX 助詞,*,一般 750\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(Prefixes(*rules), (Penalties{0, 0, 0, 250, 250, 0}));
    EXPECT_EQ(Suffixes(*rules), (Penalties{0, 0, 750, 0, 0, 0}));
}

TEST(BoundaryRulesBoundaryTest, AStarAloneMatchesEveryNamedPartOfSpeechButNotAnUnnamedOne) {
    // boundary.def の * は、「,」以外の1文字以上。品詞名が空の番号には当たらない(罰則は 0)。
    std::vector<std::string> names = PosNames();
    names.push_back("");
    std::string error;
    auto rules = BoundaryRules::Parse(names, "PREFIX * 50\n", kValidSegmenter, &error);
    ASSERT_NE(rules, nullptr) << error;
    for (int32_t i = 0; i < kN; ++i) {
        EXPECT_EQ(rules->PrefixPenalty(i), 50) << i;
    }
    EXPECT_EQ(rules->PrefixPenalty(6), 0);
}

TEST(BoundaryRulesBoundaryTest, OutOfRangeNumbersHaveNoPenalty) {
    auto rules = ParseBoundary("PREFIX * 50\nSUFFIX * 60\n");
    ASSERT_NE(rules, nullptr);
    for (int32_t i : {-1, kN, kN + 1, 100000, INT32_MAX, INT32_MIN}) {
        EXPECT_EQ(rules->PrefixPenalty(i), 0) << i;
        EXPECT_EQ(rules->SuffixPenalty(i), 0) << i;
    }
}

TEST(BoundaryRulesBoundaryTest, CommentsBlankLinesTabsSpacesAndCrLfAreAllRead) {
    auto plain = ParseBoundary("PREFIX 助詞 500\nSUFFIX 名詞,一般 100\n");
    auto messy = ParseBoundary(
        "# コメント\r\n"
        "\r\n"
        " \t \r\n"
        "PREFIX\t\t助詞   500\r\n"
        "# もう1つ\r\n"
        "SUFFIX \t 名詞,一般\t100");  // 最後の行に、改行が無い
    ASSERT_NE(plain, nullptr);
    ASSERT_NE(messy, nullptr);
    EXPECT_EQ(Prefixes(*messy), Prefixes(*plain));
    EXPECT_EQ(Suffixes(*messy), Suffixes(*plain));
    EXPECT_EQ(Prefixes(*messy)[2], 500);
    EXPECT_EQ(Suffixes(*messy)[1], 100);
}

TEST(BoundaryRulesBoundaryTest, ARuleThatMatchesNoPartOfSpeechIsNotAnError) {
    auto rules = ParseBoundary("PREFIX 存在しない 100\nPREFIX 助詞 200\n");
    ASSERT_NE(rules, nullptr);
    EXPECT_EQ(rules->PrefixPenalty(2), 200);
}

// ---------------------------------------------------------------------------
// boundary.def: 壊れたファイルは、全体が失敗になる
// ---------------------------------------------------------------------------

TEST(BoundaryRulesBoundaryBrokenTest, AnyBrokenLineFailsTheWholeFile) {
    const std::vector<BadFile> bad = {
        {"ラベルが違う", "MIDDLE 助詞 100\n"},
        {"ラベルが小文字", "prefix 助詞 100\n"},
        {"2列", "PREFIX 助詞\n"},
        {"4列", "PREFIX 助詞 100 余分\n"},
        {"コストが数字でない", "PREFIX 助詞 abc\n"},
        {"コストが数字のあとに文字", "PREFIX 助詞 12a\n"},
        {"コストが負", "PREFIX 助詞 -1\n"},
        {"コストが 65536", "PREFIX 助詞 65536\n"},
        {"コストが小数", "PREFIX 助詞 1.5\n"},
        {"パターンに [", "PREFIX 助詞[ 100\n"},
        {"パターンに .", "SUFFIX 助詞. 100\n"},
        {"パターンが ^ だけ", "PREFIX ^ 100\n"},
        {"パターンが $ だけ", "PREFIX $ 100\n"},
        {"空のグループ", "PREFIX () 100\n"},
        {"空の選択肢", "PREFIX (助詞|) 100\n"},
        {"入れ子のグループ", "PREFIX ((助詞)) 100\n"},
        {"途中の行が壊れている", "PREFIX 助詞 100\nPREFIX 動詞 oops\nSUFFIX 助詞 100\n"},
    };
    for (const BadFile& file : bad) {
        SCOPED_TRACE(file.what);
        std::string error;
        std::unique_ptr<BoundaryRules> rules = Parse(file.text, kValidSegmenter, &error);
        EXPECT_EQ(rules, nullptr);
        EXPECT_FALSE(error.empty());
    }
}

TEST(BoundaryRulesBoundaryBrokenTest, ABrokenFileOfEitherKindFailsBoth) {
    std::string error;
    EXPECT_EQ(Parse("PREFIX 助詞 abc\n", kValidSegmenter, &error), nullptr);
    EXPECT_FALSE(error.empty());
    error.clear();
    EXPECT_EQ(Parse(kValidBoundary, "名詞 助詞 maybe\n", &error), nullptr);
    EXPECT_FALSE(error.empty());
}

TEST(BoundaryRulesBoundaryTest, BothFilesAreUsedTogether) {
    std::string error;
    auto rules = Parse("PREFIX 助詞 500\nSUFFIX 助詞,格助詞,一般 2000\n",
                       "名詞,一般 助詞 false\n", &error);
    ASSERT_NE(rules, nullptr) << error;
    EXPECT_FALSE(rules->IsBoundary(1, 2));
    EXPECT_EQ(rules->PrefixPenalty(2), 500);
    EXPECT_EQ(rules->SuffixPenalty(2), 2000);
}
