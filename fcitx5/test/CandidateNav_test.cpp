// CandidateNav のテスト(fcitx5 のライブラリだけを使う。InputContext は使わない)。
// 本物の fcitx::CommonCandidateList に、ダミーの候補を入れて確かめる。fcitx5 の開発ファイル
// がある環境だけでビルドされる(CI では回らない)。インストール済みの fcitx5(5.1.23)の
// 実物の挙動を確かめることも兼ねている。
// 用語: 「全体の添字」は、全ページを通した 0 始まりの番号。「ページ」も 0 始まり。
// 1ページ = 9件。25件なら、3ページ(9 + 9 + 7)。
// 位置と総数の表示(PositionText)のテストは、このファイルの末尾。

#include "../CandidateNav.h"

#include <fcitx/candidatelist.h>
#include <fcitx/text.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>

namespace nav = kanade::CandidateNav;

namespace {

class DummyWord : public fcitx::CandidateWord {
public:
    explicit DummyWord(const std::string& text)
        : fcitx::CandidateWord(fcitx::Text(text)) {}
    void select(fcitx::InputContext*) const override {}
};

// "c0", "c1", ..., "c(n-1)" を持つ、設定前のリスト。
std::unique_ptr<fcitx::CommonCandidateList> MakeList(int n) {
    auto list = std::make_unique<fcitx::CommonCandidateList>();
    for (int i = 0; i < n; ++i) {
        list->append<DummyWord>("c" + std::to_string(i));
    }
    return list;
}

// Engine が作るのと同じ形: 候補を入れて、Configure する。
std::unique_ptr<fcitx::CommonCandidateList> MakeConfigured(int n) {
    auto list = MakeList(n);
    nav::Configure(*list);
    return list;
}

// 全体の添字 i の候補の文字列。
std::string TextAt(const fcitx::CommonCandidateList& list, int i) {
    return list.candidateFromAll(i).text().toString();
}

}  // namespace

// ---------------------------------------------------------------------------
// Configure
// ---------------------------------------------------------------------------

TEST(CandidateNavTest, ConfigureSetsPageSizeToNine) {
    auto list = MakeConfigured(25);
    EXPECT_EQ(list->pageSize(), 9);
    EXPECT_EQ(list->totalPages(), 3);
    EXPECT_EQ(list->size(), 9);  // 1ページ目の件数
}

// 数字キーの順 1 2 3 4 5 6 7 8 9 が、ラベルに出る。0 は無い。
TEST(CandidateNavTest, ConfigureLabelsAreOneToNineWithoutZero) {
    auto list = MakeConfigured(12);
    ASSERT_EQ(list->size(), 9);  // 10件目以降は、2ページ目
    const char* expected = "123456789";
    for (int i = 0; i < 9; ++i) {
        std::string label = list->label(i).toString();
        ASSERT_FALSE(label.empty()) << "label " << i;
        EXPECT_EQ(label[0], expected[i]) << "label " << i;
    }
}

TEST(CandidateNavTest, ConfigureSelectsTheFirstCandidate) {
    auto list = MakeConfigured(25);
    EXPECT_EQ(list->globalCursorIndex(), 0);
    EXPECT_EQ(list->cursorIndex(), 0);
    EXPECT_EQ(list->currentPage(), 0);
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
}

TEST(CandidateNavTest, ConfigureSelectsTheOnlyCandidateOfASingleItemList) {
    auto list = MakeConfigured(1);
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
}

TEST(CandidateNavTest, ConfigureOnEmptyListDoesNotThrowAndSelectsNothing) {
    auto list = MakeList(0);
    EXPECT_NO_THROW(nav::Configure(*list));
    EXPECT_EQ(list->globalCursorIndex(), -1);
    EXPECT_EQ(nav::SelectedIndex(*list), -1);
}

// マウスでページを送ったとき(fcitx5 の UI は、リストの next()/prev() を呼ぶ)も、
// 選択は、新しいページの先頭に移る。Enter で、見えている選択が確定するために必要。
TEST(CandidateNavTest, PagingByMouseMovesSelectionToFirstOfNewPage) {
    auto list = MakeConfigured(25);
    nav::Next(*list);
    nav::Next(*list);
    nav::Next(*list);  // 添字 3(1ページ目の途中)
    ASSERT_EQ(nav::SelectedIndex(*list), 3);

    list->next();  // マウスの「次へ」
    EXPECT_EQ(list->currentPage(), 1);
    EXPECT_EQ(nav::SelectedIndex(*list), 9);

    list->next();
    EXPECT_EQ(list->currentPage(), 2);
    EXPECT_EQ(nav::SelectedIndex(*list), 18);

    list->prev();  // マウスの「前へ」
    EXPECT_EQ(list->currentPage(), 1);
    EXPECT_EQ(nav::SelectedIndex(*list), 9);
}

// ---------------------------------------------------------------------------
// Next / Previous(1件ずつ。回り込む。ページが付いてくる)
// ---------------------------------------------------------------------------

TEST(CandidateNavTest, NextMovesToTheSecondCandidate) {
    auto list = MakeConfigured(25);
    nav::Next(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 1);
    EXPECT_EQ(list->currentPage(), 0);
}

TEST(CandidateNavTest, NextCrossesThePageBoundary) {
    auto list = MakeConfigured(25);
    for (int i = 0; i < 8; ++i) {
        nav::Next(*list);
    }
    ASSERT_EQ(nav::SelectedIndex(*list), 8);
    ASSERT_EQ(list->currentPage(), 0);

    nav::Next(*list);  // 8 → 9(2ページ目の先頭)
    EXPECT_EQ(nav::SelectedIndex(*list), 9);
    EXPECT_EQ(list->currentPage(), 1);
    EXPECT_EQ(list->cursorIndex(), 0);  // 画面で、2ページ目の先頭が選択状態
}

TEST(CandidateNavTest, NextWrapsFromLastToFirst) {
    auto list = MakeConfigured(25);
    for (int i = 0; i < 24; ++i) {
        nav::Next(*list);
    }
    ASSERT_EQ(nav::SelectedIndex(*list), 24);
    ASSERT_EQ(list->currentPage(), 2);

    nav::Next(*list);  // 24 → 0(1ページ目の先頭へ戻る)
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
    EXPECT_EQ(list->currentPage(), 0);
}

// 25回 Next すると、0 → 1 → ... → 24 → 0 と、全部を1回ずつ通って戻る。
// どの時点でも、選択はいま表示しているページの中にある(見える)。
TEST(CandidateNavTest, NextVisitsEveryCandidateInOrderAndKeepsSelectionVisible) {
    auto list = MakeConfigured(25);
    for (int step = 0; step < 25; ++step) {
        int selected = nav::SelectedIndex(*list);
        ASSERT_EQ(selected, step) << "step " << step;
        ASSERT_EQ(list->currentPage(), step / 9) << "step " << step;
        ASSERT_EQ(list->cursorIndex(), step % 9) << "step " << step;
        nav::Next(*list);
    }
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
    EXPECT_EQ(list->currentPage(), 0);
}

TEST(CandidateNavTest, PreviousWrapsFromFirstToLast) {
    auto list = MakeConfigured(25);
    nav::Previous(*list);  // 0 → 24(3ページ目の末尾)
    EXPECT_EQ(nav::SelectedIndex(*list), 24);
    EXPECT_EQ(list->currentPage(), 2);
    EXPECT_EQ(list->cursorIndex(), 6);
}

TEST(CandidateNavTest, PreviousCrossesThePageBoundary) {
    auto list = MakeConfigured(25);
    for (int i = 0; i < 9; ++i) {
        nav::Next(*list);
    }
    ASSERT_EQ(nav::SelectedIndex(*list), 9);
    ASSERT_EQ(list->currentPage(), 1);

    nav::Previous(*list);  // 9 → 8(1ページ目の末尾)
    EXPECT_EQ(nav::SelectedIndex(*list), 8);
    EXPECT_EQ(list->currentPage(), 0);
    EXPECT_EQ(list->cursorIndex(), 8);
}

TEST(CandidateNavTest, PreviousVisitsEveryCandidateInReverseOrder) {
    auto list = MakeConfigured(25);
    for (int step = 0; step < 25; ++step) {
        nav::Previous(*list);
        int expected = (25 - 1 - step);
        ASSERT_EQ(nav::SelectedIndex(*list), expected) << "step " << step;
        ASSERT_EQ(list->currentPage(), expected / 9) << "step " << step;
    }
    nav::Previous(*list);  // 0 → 24 に戻る(25回で 0 まで下り、もう1回で一周)
    EXPECT_EQ(nav::SelectedIndex(*list), 24);
}

TEST(CandidateNavTest, NextAndPreviousOnASingleCandidateStay) {
    auto list = MakeConfigured(1);
    nav::Next(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
    nav::Previous(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
}

// ちょうど1ページ(9件)のとき、末尾の次は先頭、先頭の前は末尾。
TEST(CandidateNavTest, NextAndPreviousWrapWithinASinglePage) {
    auto list = MakeConfigured(9);
    nav::Previous(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 8);
    nav::Next(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
}

TEST(CandidateNavTest, NextAndPreviousOnEmptyListDoNotThrow) {
    auto list = MakeList(0);
    nav::Configure(*list);
    EXPECT_NO_THROW(nav::Next(*list));
    EXPECT_NO_THROW(nav::Previous(*list));
    EXPECT_EQ(nav::SelectedIndex(*list), -1);
}

// ---------------------------------------------------------------------------
// NextPage / PreviousPage(PageDown / PageUp。端では何もしない。回り込まない)
// ---------------------------------------------------------------------------

TEST(CandidateNavTest, NextPageSelectsTheFirstCandidateOfTheNextPage) {
    auto list = MakeConfigured(25);
    for (int i = 0; i < 5; ++i) {
        nav::Next(*list);
    }
    ASSERT_EQ(nav::SelectedIndex(*list), 5);  // 1ページ目の途中

    nav::NextPage(*list);
    EXPECT_EQ(list->currentPage(), 1);
    EXPECT_EQ(nav::SelectedIndex(*list), 9);
    EXPECT_EQ(list->cursorIndex(), 0);

    nav::NextPage(*list);
    EXPECT_EQ(list->currentPage(), 2);
    EXPECT_EQ(nav::SelectedIndex(*list), 18);
    EXPECT_EQ(list->size(), 7);  // 最終ページは7件
}

TEST(CandidateNavTest, NextPageOnTheLastPageDoesNothing) {
    auto list = MakeConfigured(25);
    nav::NextPage(*list);
    nav::NextPage(*list);
    for (int i = 0; i < 4; ++i) {
        nav::Next(*list);
    }
    ASSERT_EQ(nav::SelectedIndex(*list), 22);  // 最終ページの途中
    ASSERT_EQ(list->currentPage(), 2);

    EXPECT_NO_THROW(nav::NextPage(*list));
    EXPECT_EQ(list->currentPage(), 2);          // 回り込まない
    EXPECT_EQ(nav::SelectedIndex(*list), 22);   // 選択も動かない
}

TEST(CandidateNavTest, PreviousPageSelectsTheFirstCandidateOfThePreviousPage) {
    auto list = MakeConfigured(25);
    nav::NextPage(*list);
    nav::NextPage(*list);
    nav::Next(*list);
    ASSERT_EQ(nav::SelectedIndex(*list), 19);

    nav::PreviousPage(*list);
    EXPECT_EQ(list->currentPage(), 1);
    EXPECT_EQ(nav::SelectedIndex(*list), 9);

    nav::PreviousPage(*list);
    EXPECT_EQ(list->currentPage(), 0);
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
}

TEST(CandidateNavTest, PreviousPageOnTheFirstPageDoesNothing) {
    auto list = MakeConfigured(25);
    nav::Next(*list);
    nav::Next(*list);
    nav::Next(*list);
    ASSERT_EQ(nav::SelectedIndex(*list), 3);

    EXPECT_NO_THROW(nav::PreviousPage(*list));
    EXPECT_EQ(list->currentPage(), 0);          // 回り込まない
    EXPECT_EQ(nav::SelectedIndex(*list), 3);    // 選択も動かない(先頭へ戻らない)
}

TEST(CandidateNavTest, PagingOnASinglePageListDoesNothing) {
    auto list = MakeConfigured(9);
    ASSERT_EQ(list->totalPages(), 1);
    nav::Next(*list);
    nav::Next(*list);
    ASSERT_EQ(nav::SelectedIndex(*list), 2);

    EXPECT_NO_THROW(nav::NextPage(*list));
    EXPECT_EQ(nav::SelectedIndex(*list), 2);
    EXPECT_NO_THROW(nav::PreviousPage(*list));
    EXPECT_EQ(nav::SelectedIndex(*list), 2);
}

TEST(CandidateNavTest, PagingOnEmptyListDoesNotThrow) {
    auto list = MakeList(0);
    nav::Configure(*list);
    EXPECT_NO_THROW(nav::NextPage(*list));
    EXPECT_NO_THROW(nav::PreviousPage(*list));
    EXPECT_EQ(nav::SelectedIndex(*list), -1);
}

// ---------------------------------------------------------------------------
// IndexForDigit(数字キー → 全体の添字。1〜9 は、そのページの1〜9番目。0 は選択の番号ではない)
// ---------------------------------------------------------------------------

TEST(CandidateNavTest, DigitsOnTheFirstPageMapToZeroToEight) {
    auto list = MakeConfigured(25);
    for (int digit = 1; digit <= 9; ++digit) {
        EXPECT_EQ(nav::IndexForDigit(*list, digit), digit - 1)
            << "digit " << digit;
    }
    EXPECT_EQ(nav::IndexForDigit(*list, 0), -1);  // 0 は選択に使わない
}

TEST(CandidateNavTest, DigitsOnTheSecondPageAreOffsetByNine) {
    auto list = MakeConfigured(25);
    nav::NextPage(*list);
    ASSERT_EQ(list->currentPage(), 1);
    EXPECT_EQ(nav::IndexForDigit(*list, 1), 9);
    EXPECT_EQ(nav::IndexForDigit(*list, 3), 11);
    EXPECT_EQ(nav::IndexForDigit(*list, 9), 17);
    EXPECT_EQ(nav::IndexForDigit(*list, 0), -1);
}

// 数字から得た添字で、画面に出ているその番号の候補を取れる(2ページ目の 3 は "c11")。
TEST(CandidateNavTest, IndexForDigitPointsAtTheCandidateShownWithThatNumber) {
    auto list = MakeConfigured(25);
    nav::NextPage(*list);
    ASSERT_EQ(nav::IndexForDigit(*list, 3), 11);
    EXPECT_EQ(TextAt(*list, nav::IndexForDigit(*list, 3)), "c11");
    EXPECT_EQ(nav::IndexForDigit(*list, 0), -1);
    // 表示中のページの候補(page-local の添字)と一致する。
    EXPECT_EQ(list->candidate(2).text().toString(), "c11");
}

// 最終ページは7件(添字 18〜24)。7 までは有り、8・9 と 0 は「無い」(-1)。
TEST(CandidateNavTest, DigitsBeyondThePageContentReturnMinusOne) {
    auto list = MakeConfigured(25);
    nav::NextPage(*list);
    nav::NextPage(*list);
    ASSERT_EQ(list->size(), 7);
    EXPECT_EQ(nav::IndexForDigit(*list, 1), 18);
    EXPECT_EQ(nav::IndexForDigit(*list, 7), 24);
    for (int digit : {8, 9, 0}) {
        EXPECT_EQ(nav::IndexForDigit(*list, digit), -1) << "digit " << digit;
    }
}

// 3件だけのリスト(1ページ目が3件)。
TEST(CandidateNavTest, DigitsBeyondAShortSinglePageReturnMinusOne) {
    auto list = MakeConfigured(3);
    EXPECT_EQ(nav::IndexForDigit(*list, 3), 2);
    EXPECT_EQ(nav::IndexForDigit(*list, 4), -1);
    EXPECT_EQ(nav::IndexForDigit(*list, 0), -1);
}

TEST(CandidateNavTest, NinthCandidateIsReachableWithNineAndZeroSelectsNothing) {
    auto full = MakeConfigured(10);
    EXPECT_EQ(nav::IndexForDigit(*full, 9), 8);
    EXPECT_EQ(nav::IndexForDigit(*full, 0), -1);  // 10件目は、0 では選べない
    auto eight = MakeConfigured(8);
    EXPECT_EQ(nav::IndexForDigit(*eight, 9), -1);
}

TEST(CandidateNavTest, IndexForDigitOnEmptyListReturnsMinusOne) {
    auto list = MakeList(0);
    nav::Configure(*list);
    for (int digit = 0; digit <= 9; ++digit) {
        EXPECT_EQ(nav::IndexForDigit(*list, digit), -1) << "digit " << digit;
    }
}

TEST(CandidateNavTest, IndexForDigitRejectsValuesOutsideZeroToNine) {
    auto list = MakeConfigured(25);
    EXPECT_EQ(nav::IndexForDigit(*list, -1), -1);
    EXPECT_EQ(nav::IndexForDigit(*list, 10), -1);
    EXPECT_EQ(nav::IndexForDigit(*list, 100), -1);
}

// ---------------------------------------------------------------------------
// SelectedIndex
// ---------------------------------------------------------------------------

TEST(CandidateNavTest, SelectedIndexFollowsNextAndPaging) {
    auto list = MakeConfigured(25);
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
    nav::Next(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 1);
    nav::NextPage(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 9);
    nav::NextPage(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 18);
    nav::Previous(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 17);
}

// 選択が付いていないリスト(Configure 前)では、-1。
TEST(CandidateNavTest, SelectedIndexIsMinusOneWhenNothingIsSelected) {
    auto list = MakeList(25);
    EXPECT_EQ(nav::SelectedIndex(*list), -1);
}

// 「選択中の候補を確定する」ときの、添字から候補を取る経路。
TEST(CandidateNavTest, SelectedIndexPointsAtTheHighlightedCandidate) {
    auto list = MakeConfigured(25);
    nav::NextPage(*list);
    nav::Next(*list);
    nav::Next(*list);
    EXPECT_EQ(TextAt(*list, nav::SelectedIndex(*list)), "c11");
    EXPECT_EQ(list->candidate(list->cursorIndex()).text().toString(), "c11");
}

// ---------------------------------------------------------------------------
// 位置と総数の表示(PositionText)と数字キー選択
// ---------------------------------------------------------------------------

// 位置と総数の表示: 「選択中の番号/総数」。番号は、全体の通し番号(1始まり)。
TEST(CandidateNavPositionTextTest, AnEmptyListGivesAnEmptyString) {
    auto list = MakeList(0);
    nav::Configure(*list);
    EXPECT_EQ(nav::PositionText(*list), "");
}

TEST(CandidateNavPositionTextTest, TheFirstOfTwentySixIsOneSlashTwentySix) {
    auto list = MakeConfigured(26);
    EXPECT_EQ(nav::PositionText(*list), "1/26");
}

TEST(CandidateNavPositionTextTest, AfterNextPageItIsTenSlashTwentySix) {
    auto list = MakeConfigured(26);
    nav::NextPage(*list);
    EXPECT_EQ(nav::PositionText(*list), "10/26");  // 1ページ9件
}

// 0 は選択の番号ではないので、どのページでも -1。1〜9 は、そのページの1〜9番目。
TEST(CandidateNavDigitTest, ZeroSelectsNothingOnAnyPageAndOneToNineSelectThePageCandidates) {
    auto nine = MakeConfigured(9);
    EXPECT_EQ(nav::IndexForDigit(*nine, 0), -1);
    for (int digit = 1; digit <= 9; ++digit) {
        EXPECT_EQ(nav::IndexForDigit(*nine, digit), digit - 1) << "digit " << digit;
    }
    auto list = MakeConfigured(25);  // 9・9・7件
    for (int page = 0; page < 3; ++page) {
        ASSERT_EQ(list->currentPage(), page);
        EXPECT_EQ(nav::IndexForDigit(*list, 0), -1) << "page " << page;
        for (int digit = 1; digit <= list->size(); ++digit) {
            EXPECT_EQ(nav::IndexForDigit(*list, digit), page * 9 + digit - 1)
                << "page " << page << " digit " << digit;
        }
        nav::NextPage(*list);
    }
}
