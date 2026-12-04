// CandidatePager(候補のページ・添字の純関数)のテスト。
// 式は fcitx5/CandidateNav.cpp と同じ
// (1 ページ 9 件 = kCandidatePageSize)。

#include "../include/CandidatePager.h"

#include <gtest/gtest.h>

#include <string>

using kanade::CandidatePager::IndexForDigit;
using kanade::CandidatePager::Next;
using kanade::CandidatePager::NextPage;
using kanade::CandidatePager::PageOf;
using kanade::CandidatePager::PageSizeAt;
using kanade::CandidatePager::PositionText;
using kanade::CandidatePager::Previous;
using kanade::CandidatePager::PreviousPage;

namespace {

// 25 件 = 3 ページ(9 + 9 + 7)。
constexpr int kTotal = 25;

}  // namespace

// ---------------------------------------------------------------------------
// ページ
// ---------------------------------------------------------------------------

TEST(CandidatePagerTest, PageOfDividesByNine) {
    EXPECT_EQ(PageOf(0), 0);
    EXPECT_EQ(PageOf(8), 0);
    EXPECT_EQ(PageOf(9), 1);
    EXPECT_EQ(PageOf(24), 2);
}

TEST(CandidatePagerTest, PageSizeAtIsNineExceptTheLastPage) {
    EXPECT_EQ(PageSizeAt(0, kTotal), 9);
    EXPECT_EQ(PageSizeAt(9, kTotal), 9);
    EXPECT_EQ(PageSizeAt(18, kTotal), 7);  // 25 = 9 + 9 + 7
    EXPECT_EQ(PageSizeAt(0, 5), 5);
    EXPECT_EQ(PageSizeAt(0, 0), 0);  // 空
}

// ---------------------------------------------------------------------------
// 前後の候補
// ---------------------------------------------------------------------------

TEST(CandidatePagerTest, NextWrapsFromTheLastToTheFirst) {
    EXPECT_EQ(Next(8, kTotal), 9);   // ページをまたぐ(ページが選択に付いてくる)
    EXPECT_EQ(Next(24, kTotal), 0);  // 末尾の次は先頭
}

TEST(CandidatePagerTest, PreviousWrapsFromTheFirstToTheLast) {
    EXPECT_EQ(Previous(0, kTotal), 24);
    EXPECT_EQ(Previous(9, kTotal), 8);  // 前のページの末尾へ
}

TEST(CandidatePagerTest, NextAndPreviousDoNothingWhenEmpty) {
    EXPECT_EQ(Next(0, 0), 0);
    EXPECT_EQ(Previous(0, 0), 0);
}

// ---------------------------------------------------------------------------
// ページ送り
// ---------------------------------------------------------------------------

TEST(CandidatePagerTest, NextPageMovesToTheFirstOfTheNextPage) {
    EXPECT_EQ(NextPage(5, kTotal), 9);    // ページ 0 → 1 の先頭
    EXPECT_EQ(NextPage(10, kTotal), 18);  // ページ 1 → 2 の先頭
}

TEST(CandidatePagerTest, NextPageStopsAtTheLastPage) {
    EXPECT_EQ(NextPage(20, kTotal), 20);  // 最終ページ: 動かない
}

TEST(CandidatePagerTest, PreviousPageMovesToTheFirstOfThePreviousPage) {
    EXPECT_EQ(PreviousPage(20, kTotal), 9);   // ページ 2 → 1 の先頭
    EXPECT_EQ(PreviousPage(10, kTotal), 0);   // ページ 1 → 0 の先頭
}

TEST(CandidatePagerTest, PreviousPageStopsAtTheFirstPage) {
    EXPECT_EQ(PreviousPage(5, kTotal), 5);  // 最初のページ: 動かない
}

// ---------------------------------------------------------------------------
// 数字 → 添字
// ---------------------------------------------------------------------------

TEST(CandidatePagerTest, IndexForDigitMapsOneToNineOnTheCurrentPage) {
    EXPECT_EQ(IndexForDigit(0, kTotal, 1), 0);
    EXPECT_EQ(IndexForDigit(0, kTotal, 9), 8);
    EXPECT_EQ(IndexForDigit(10, kTotal, 1), 9);  // ページ 1 の 1 番目
    EXPECT_EQ(IndexForDigit(10, kTotal, 3), 11);
}

TEST(CandidatePagerTest, IndexForDigitRejectsZeroAndOutOfRange) {
    EXPECT_EQ(IndexForDigit(0, kTotal, 0), -1);
    EXPECT_EQ(IndexForDigit(0, kTotal, 10), -1);
    EXPECT_EQ(IndexForDigit(0, kTotal, -1), -1);
}

TEST(CandidatePagerTest, IndexForDigitRejectsDigitsBeyondTheLastPage) {
    // 最終ページ(18〜24 の 7 件)では、8・9 は無い。7 まである。
    EXPECT_EQ(IndexForDigit(20, kTotal, 7), 24);
    EXPECT_EQ(IndexForDigit(20, kTotal, 8), -1);
    EXPECT_EQ(IndexForDigit(20, kTotal, 9), -1);
}

// ---------------------------------------------------------------------------
// 位置と総数
// ---------------------------------------------------------------------------

TEST(CandidatePagerTest, PositionTextShowsSelectedOverTotal) {
    EXPECT_EQ(PositionText(0, kTotal), "1/25");
    EXPECT_EQ(PositionText(24, kTotal), "25/25");
}

TEST(CandidatePagerTest, PositionTextIsEmptyWhenEmptyOrNothingIsSelected) {
    EXPECT_EQ(PositionText(0, 0), "");
    EXPECT_EQ(PositionText(-1, kTotal), "");
}

// ---------------------------------------------------------------------------
// 境界(範囲外の selected・total)
// ---------------------------------------------------------------------------

TEST(CandidatePagerTest, PageOfNegativeIsZero) {
    EXPECT_EQ(PageOf(-1), 0);
    EXPECT_EQ(PageOf(-5), 0);
}

TEST(CandidatePagerTest, PageSizeAtFillsWholePages) {
    EXPECT_EQ(PageSizeAt(0, 9), 9);   // ちょうど 1 ページ
    EXPECT_EQ(PageSizeAt(9, 18), 9);  // ちょうど 2 ページ(2 ページ目も 9 件)
    EXPECT_EQ(PageSizeAt(9, 10), 1);  // 2 ページ目が 1 件
    EXPECT_EQ(PageSizeAt(0, 1), 1);
}

TEST(CandidatePagerTest, NextAndPreviousDoNothingForOutOfRangeSelectedOrTotal) {
    // total <= 0 は変えない。
    EXPECT_EQ(Next(3, -1), 3);
    EXPECT_EQ(Previous(3, -1), 3);
    // selected < 0 も変えない。
    EXPECT_EQ(Next(-1, kTotal), -1);
    EXPECT_EQ(Previous(-1, kTotal), -1);
    // selected >= total も変えない。
    EXPECT_EQ(Next(kTotal, kTotal), kTotal);
    EXPECT_EQ(Previous(kTotal, kTotal), kTotal);
}

TEST(CandidatePagerTest, PagingDoesNothingForOutOfRangeSelectedOrTotal) {
    EXPECT_EQ(NextPage(3, -1), 3);
    EXPECT_EQ(PreviousPage(3, -1), 3);
    EXPECT_EQ(NextPage(-1, kTotal), -1);
    EXPECT_EQ(PreviousPage(-1, kTotal), -1);
    EXPECT_EQ(NextPage(kTotal, kTotal), kTotal);
    EXPECT_EQ(PreviousPage(kTotal, kTotal), kTotal);
}

TEST(CandidatePagerTest, IndexForDigitRejectsOutOfRangeSelected) {
    EXPECT_EQ(IndexForDigit(-1, kTotal, 1), -1);
    EXPECT_EQ(IndexForDigit(kTotal, kTotal, 1), -1);
}

TEST(CandidatePagerTest, PositionTextIsEmptyForOutOfRangeSelected) {
    EXPECT_EQ(PositionText(kTotal, kTotal), "");
}
