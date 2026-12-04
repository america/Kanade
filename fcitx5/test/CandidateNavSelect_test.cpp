// CandidateNav::SelectIndex のテスト(fcitx5 のライブラリだけを使う。InputContext は使わない)。
//   void SelectIndex(fcitx::CommonCandidateList &list, int index);
//   全体の添字 index の候補を選択する(ページも、その候補があるページにする)。
//   index が負、または範囲外(totalSize() 以上)、またはリストが空なら、何もしない(例外を投げない)。
//   呼んだあと、SelectedIndex(list) == index。
// 文節の ←→ で、フォーカスが別の文節に動くとき、Engine は、新しい文節の候補リストを作って、
// その文節の選択位置(SelectIndex)を戻す。ページをまたぐ位置も戻る必要がある。
// 用語: 「全体の添字」は、全ページを通した 0 始まりの番号。「ページ」も 0 始まり。
// 1ページ = 9件。25件なら、3ページ(9 + 9 + 7)。

#include "../CandidateNav.h"

#include <fcitx/candidatelist.h>
#include <fcitx/text.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>

namespace nav = kanade::CandidateNav;

namespace {

class SelectDummyWord : public fcitx::CandidateWord {
public:
    explicit SelectDummyWord(const std::string& text)
        : fcitx::CandidateWord(fcitx::Text(text)) {}
    void select(fcitx::InputContext*) const override {}
};

// Engine が作るのと同じ形: "c0", "c1", ..., "c(n-1)" を入れて、Configure する。
std::unique_ptr<fcitx::CommonCandidateList> MakeConfiguredList(int n) {
    auto list = std::make_unique<fcitx::CommonCandidateList>();
    for (int i = 0; i < n; ++i) {
        list->append<SelectDummyWord>("c" + std::to_string(i));
    }
    nav::Configure(*list);
    return list;
}

}  // namespace

// ---------------------------------------------------------------------------
// 選べる範囲
// ---------------------------------------------------------------------------

TEST(CandidateNavSelectTest, SelectsTheFirstCandidate) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 0);
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
    EXPECT_EQ(list->currentPage(), 0);
}

TEST(CandidateNavSelectTest, SelectsACandidateOnTheFirstPage) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 7);
    EXPECT_EQ(nav::SelectedIndex(*list), 7);
    EXPECT_EQ(list->currentPage(), 0);
    EXPECT_EQ(list->cursorIndex(), 7);
}

// ページをまたぐ位置: 全体の添字 13 = 2ページ目の5番目。ページも動く。
TEST(CandidateNavSelectTest, SelectsACandidateOnALaterPageAndMovesThePage) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 13);
    EXPECT_EQ(nav::SelectedIndex(*list), 13);
    EXPECT_EQ(list->currentPage(), 1);
    EXPECT_EQ(list->cursorIndex(), 4);
}

TEST(CandidateNavSelectTest, SelectsTheLastCandidate) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 24);
    EXPECT_EQ(nav::SelectedIndex(*list), 24);
    EXPECT_EQ(list->currentPage(), 2);
    EXPECT_EQ(list->cursorIndex(), 6);
}

// ページの境目: 9番目(0 始まりの 8)は1ページ目の最後、10番目(9)は2ページ目の先頭。
TEST(CandidateNavSelectTest, SelectsAtThePageBoundaries) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 8);
    EXPECT_EQ(nav::SelectedIndex(*list), 8);
    EXPECT_EQ(list->currentPage(), 0);
    nav::SelectIndex(*list, 9);
    EXPECT_EQ(nav::SelectedIndex(*list), 9);
    EXPECT_EQ(list->currentPage(), 1);
    EXPECT_EQ(list->cursorIndex(), 0);
    nav::SelectIndex(*list, 17);
    EXPECT_EQ(nav::SelectedIndex(*list), 17);
    EXPECT_EQ(list->currentPage(), 1);
    nav::SelectIndex(*list, 18);
    EXPECT_EQ(nav::SelectedIndex(*list), 18);
    EXPECT_EQ(list->currentPage(), 2);
}

// ちょうど1ページ(9件)・1件だけのリスト。
TEST(CandidateNavSelectTest, WorksOnSmallLists) {
    auto nine = MakeConfiguredList(9);
    ASSERT_EQ(nine->totalPages(), 1);
    nav::SelectIndex(*nine, 8);
    EXPECT_EQ(nav::SelectedIndex(*nine), 8);
    EXPECT_EQ(nine->currentPage(), 0);

    auto one = MakeConfiguredList(1);
    nav::SelectIndex(*one, 0);
    EXPECT_EQ(nav::SelectedIndex(*one), 0);
}

// ---------------------------------------------------------------------------
// ページを動かしたあとの復元(←→ で別の文節から戻ってきたとき)
// ---------------------------------------------------------------------------

TEST(CandidateNavSelectTest, RestoresAPositionAfterThePageWasMovedAway) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 13);
    nav::NextPage(*list);  // 3ページ目の先頭(18)へ
    ASSERT_EQ(nav::SelectedIndex(*list), 18);
    nav::SelectIndex(*list, 13);
    EXPECT_EQ(nav::SelectedIndex(*list), 13);
    EXPECT_EQ(list->currentPage(), 1);
}

// 新しく作った(Configure のあとの)リストでも、選べる。Configure は、0番を選んでいる。
TEST(CandidateNavSelectTest, ReplacesTheSelectionMadeByConfigure) {
    auto list = MakeConfiguredList(25);
    ASSERT_EQ(nav::SelectedIndex(*list), 0);
    nav::SelectIndex(*list, 12);
    EXPECT_EQ(nav::SelectedIndex(*list), 12);
}

// SelectIndex のあと、Next・Previous・NextPage・PreviousPage が、そこから続く。
TEST(CandidateNavSelectTest, NavigationContinuesFromTheSelectedPosition) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 13);
    nav::Next(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 14);
    nav::Previous(*list);
    nav::Previous(*list);
    EXPECT_EQ(nav::SelectedIndex(*list), 12);
    nav::SelectIndex(*list, 9);
    ASSERT_EQ(list->currentPage(), 1);  // 添字9は、2ページ目の先頭
    nav::Previous(*list);  // ページの先頭の前 = 前のページの最後
    EXPECT_EQ(nav::SelectedIndex(*list), 8);
    EXPECT_EQ(list->currentPage(), 0);
    nav::SelectIndex(*list, 13);
    nav::PreviousPage(*list);
    EXPECT_EQ(list->currentPage(), 0);
    EXPECT_EQ(nav::SelectedIndex(*list), 0);
}

// 選んでも、設定(ページの大きさ・選択キー)は変わらない。
TEST(CandidateNavSelectTest, DoesNotChangeTheConfiguration) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 13);
    EXPECT_EQ(list->pageSize(), 9);
    EXPECT_EQ(list->totalSize(), 25);
}

// ---------------------------------------------------------------------------
// 何も起きない場合(例外を投げない)
// ---------------------------------------------------------------------------

TEST(CandidateNavSelectTest, NegativeIndexDoesNothing) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 13);
    ASSERT_EQ(nav::SelectedIndex(*list), 13);
    EXPECT_NO_THROW(nav::SelectIndex(*list, -1));
    EXPECT_EQ(nav::SelectedIndex(*list), 13);
    EXPECT_EQ(list->currentPage(), 1);
}

TEST(CandidateNavSelectTest, IndexEqualToTheSizeDoesNothing) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 13);
    EXPECT_NO_THROW(nav::SelectIndex(*list, 25));
    EXPECT_EQ(nav::SelectedIndex(*list), 13);
    EXPECT_EQ(list->currentPage(), 1);
}

TEST(CandidateNavSelectTest, IndexFarOutOfRangeDoesNothing) {
    auto list = MakeConfiguredList(25);
    nav::SelectIndex(*list, 3);
    EXPECT_NO_THROW(nav::SelectIndex(*list, 100000));
    EXPECT_EQ(nav::SelectedIndex(*list), 3);
    EXPECT_EQ(list->currentPage(), 0);
}

TEST(CandidateNavSelectTest, EmptyListDoesNothing) {
    auto list = MakeConfiguredList(0);
    EXPECT_NO_THROW(nav::SelectIndex(*list, 0));
    EXPECT_NO_THROW(nav::SelectIndex(*list, 5));
    EXPECT_NO_THROW(nav::SelectIndex(*list, -1));
    EXPECT_EQ(nav::SelectedIndex(*list), -1);
}
