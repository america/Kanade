// CandidateBuilder の受け入れテスト。
// BuildCandidates は、辞書の候補(学習による並び替えのあと)に、カタカナの候補を足して、
// 候補一覧の並びを決める。9件への切り詰めはしない。
// 1ページは9件。カタカナの固定の枠は無い。
//   - 辞書の候補は、渡された順に、全部並べる。
//   - カタカナがあれば、辞書の候補の全部のあと(最後)に、1件足す。
//   - 辞書の候補に、カタカナと同じ文字列があれば、足さない(辞書の候補が、元の位置に残る)。
//   - learnable: 足したカタカナだけ false。

#include "../include/CandidateBuilder.h"

#include <gtest/gtest.h>

#include <string>
#include <tuple>
#include <vector>

namespace {

const char* kKatakana = "カタカナ";

// "d1", "d2", ..., "dN"。辞書の候補の代わり。
std::vector<std::string> Dict(size_t n) {
    std::vector<std::string> dict;
    for (size_t i = 1; i <= n; ++i) {
        dict.push_back("d" + std::to_string(i));
    }
    return dict;
}

// 結果の text だけを取り出す。
std::vector<std::string> Texts(const std::vector<CandidateEntry>& entries) {
    std::vector<std::string> texts;
    for (const CandidateEntry& entry : entries) {
        texts.push_back(entry.text);
    }
    return texts;
}

// learnable が false の添字の一覧。
std::vector<size_t> NotLearnableIndexes(
    const std::vector<CandidateEntry>& entries) {
    std::vector<size_t> indexes;
    for (size_t i = 0; i < entries.size(); ++i) {
        if (!entries[i].learnable) {
            indexes.push_back(i);
        }
    }
    return indexes;
}

using Texts_t = std::vector<std::string>;
using Indexes = std::vector<size_t>;

}  // namespace

// ---------------------------------------------------------------------------
// 定数
// ---------------------------------------------------------------------------

TEST(CandidateBuilderTest, PageSizeIsNine) {
    EXPECT_EQ(kCandidatePageSize, 9u);  // 数字キー 1〜9
}

// ---------------------------------------------------------------------------
// 具体例
// ---------------------------------------------------------------------------

TEST(CandidateBuilderTest, NoDictionaryAndNoKatakanaGivesEmpty) {
    EXPECT_TRUE(BuildCandidates({}, "").empty());
}

TEST(CandidateBuilderTest, NoDictionaryGivesOnlyKatakanaNotLearnable) {
    std::vector<CandidateEntry> result = BuildCandidates({}, kKatakana);
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0].text, kKatakana);
    EXPECT_FALSE(result[0].learnable);
}

TEST(CandidateBuilderTest, ThreeDictionaryCandidatesPutKatakanaAtTheEnd) {
    std::vector<CandidateEntry> result = BuildCandidates(Dict(3), kKatakana);
    EXPECT_EQ(Texts(result), (Texts_t{"d1", "d2", "d3", kKatakana}));
    EXPECT_EQ(NotLearnableIndexes(result), (Indexes{3}));
}

TEST(CandidateBuilderTest, EightDictionaryCandidatesPutKatakanaAtTheEnd) {
    std::vector<CandidateEntry> result = BuildCandidates(Dict(8), kKatakana);
    ASSERT_EQ(result.size(), 9u);
    EXPECT_EQ(result[7].text, "d8");
    EXPECT_EQ(result[8].text, kKatakana);
    EXPECT_EQ(NotLearnableIndexes(result), (Indexes{8}));
}

TEST(CandidateBuilderTest, NineDictionaryCandidatesPutKatakanaLast) {
    std::vector<CandidateEntry> result = BuildCandidates(Dict(9), kKatakana);
    EXPECT_EQ(Texts(result),
              (Texts_t{"d1", "d2", "d3", "d4", "d5", "d6", "d7", "d8", "d9",
                       kKatakana}));
    EXPECT_EQ(NotLearnableIndexes(result), (Indexes{9}));
}

TEST(CandidateBuilderTest, KatakanaFollowsTheTenthDictionaryCandidate) {
    std::vector<CandidateEntry> result = BuildCandidates(Dict(10), kKatakana);
    EXPECT_EQ(Texts(result),
              (Texts_t{"d1", "d2", "d3", "d4", "d5", "d6", "d7", "d8", "d9",
                       "d10", kKatakana}));
    EXPECT_EQ(NotLearnableIndexes(result), (Indexes{10}));
}

// 辞書25件 → 26件(9 + 9 + 8)。辞書の順のまま、カタカナは最後。
TEST(CandidateBuilderTest, TwentyFiveDictionaryCandidatesPutKatakanaLast) {
    std::vector<CandidateEntry> result = BuildCandidates(Dict(25), kKatakana);
    ASSERT_EQ(result.size(), 26u);
    for (size_t i = 0; i < 25; ++i) {
        EXPECT_EQ(result[i].text, "d" + std::to_string(i + 1)) << "index " << i;
    }
    EXPECT_EQ(result[25].text, kKatakana);
    EXPECT_EQ(NotLearnableIndexes(result), (Indexes{25}));
}

// 辞書の候補は1件も落とさない。
TEST(CandidateBuilderTest, NoDictionaryCandidateIsDroppedForLargeLists) {
    std::vector<CandidateEntry> result = BuildCandidates(Dict(1000), kKatakana);
    ASSERT_EQ(result.size(), 1001u);
    EXPECT_EQ(result[9].text, "d10");
    EXPECT_EQ(result[999].text, "d1000");
    EXPECT_EQ(result.back().text, kKatakana);
}

// ---------------------------------------------------------------------------
// カタカナが無いとき(空文字列)
// ---------------------------------------------------------------------------

TEST(CandidateBuilderTest, WithoutKatakanaTheDictionaryIsReturnedAsIs) {
    for (size_t n : {1u, 3u, 9u, 10u, 11u, 25u}) {
        std::vector<CandidateEntry> result = BuildCandidates(Dict(n), "");
        EXPECT_EQ(Texts(result), Dict(n)) << "n = " << n;
        EXPECT_TRUE(NotLearnableIndexes(result).empty()) << "n = " << n;
    }
}

// カタカナが無いときは、9件を超えても切り詰めない。
TEST(CandidateBuilderTest, WithoutKatakanaNothingIsTruncated) {
    EXPECT_EQ(BuildCandidates(Dict(25), "").size(), 25u);
}

// ---------------------------------------------------------------------------
// learnable
// ---------------------------------------------------------------------------

// 辞書の候補に、カタカナと同じ文字列があれば、カタカナは足さない。辞書の候補が、元の位置に残り、
// learnable=true。
TEST(CandidateBuilderTest, KatakanaEqualToADictionaryCandidateIsNotAdded) {
    std::vector<std::string> dict = {"d1", "d2", kKatakana};
    std::vector<CandidateEntry> result = BuildCandidates(dict, kKatakana);
    EXPECT_EQ(Texts(result), (Texts_t{"d1", "d2", kKatakana}));
    EXPECT_TRUE(NotLearnableIndexes(result).empty());
}

TEST(CandidateBuilderTest, SameStringBeyondTheFirstPageIsNotAddedEither) {
    std::vector<std::string> dict = Dict(11);
    dict[10] = kKatakana;  // 辞書の11件目(2ページ目)
    std::vector<CandidateEntry> result = BuildCandidates(dict, kKatakana);
    EXPECT_EQ(Texts(result), dict);
    EXPECT_TRUE(NotLearnableIndexes(result).empty());
}

// 辞書に同じ語が重複していても、除かない。
TEST(CandidateBuilderTest, DuplicateDictionaryCandidatesAreKept) {
    std::vector<std::string> dict = {"a", "a", "b"};
    std::vector<CandidateEntry> result = BuildCandidates(dict, kKatakana);
    EXPECT_EQ(Texts(result), (Texts_t{"a", "a", "b", kKatakana}));
}

// ---------------------------------------------------------------------------
// 性質(辞書の件数 × カタカナの有無)
//   1. 件数 = 辞書 + カタカナ(あれば1)。1件も落ちない。
//   2. 足したカタカナを除くと、辞書の順序のまま。
//   3. カタカナの位置は、末尾(添字 n)。
//   4. learnable=false は、足したカタカナだけ。
// ---------------------------------------------------------------------------

class CandidateBuilderPropertyTest
    : public ::testing::TestWithParam<std::tuple<size_t, bool>> {};

TEST_P(CandidateBuilderPropertyTest, LayoutFollowsTheRules) {
    const size_t n = std::get<0>(GetParam());
    const bool hasKatakana = std::get<1>(GetParam());
    const std::vector<std::string> dict = Dict(n);

    std::vector<CandidateEntry> result =
        BuildCandidates(dict, hasKatakana ? kKatakana : "");

    // 1. 件数
    ASSERT_EQ(result.size(), n + (hasKatakana ? 1u : 0u));

    // 3. カタカナの位置(あるときだけ)
    const size_t katakanaIndex = n;
    if (hasKatakana) {
        EXPECT_EQ(result[katakanaIndex].text, kKatakana);
    }

    // 2. 足したカタカナを除くと、辞書の順序のまま
    std::vector<std::string> withoutKatakana;
    for (size_t i = 0; i < result.size(); ++i) {
        if (hasKatakana && i == katakanaIndex) {
            continue;
        }
        withoutKatakana.push_back(result[i].text);
    }
    EXPECT_EQ(withoutKatakana, dict);

    // 4. learnable=false は、足したカタカナだけ
    if (hasKatakana) {
        EXPECT_EQ(NotLearnableIndexes(result), (Indexes{katakanaIndex}));
    } else {
        EXPECT_TRUE(NotLearnableIndexes(result).empty());
    }
}

INSTANTIATE_TEST_SUITE_P(
    SizesAndKatakana, CandidateBuilderPropertyTest,
    ::testing::Combine(::testing::Values(0u, 1u, 3u, 8u, 9u, 10u, 11u, 19u,
                                         20u, 25u),
                       ::testing::Bool()));
