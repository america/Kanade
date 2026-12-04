// CandidatePager と CandidateNav の照合テスト。
// コアの CandidatePager の純関数と、
// fcitx5 の CandidateNav(fcitx::CommonCandidateList の上で動く)が、同じ結果を返すことを確かめる。
// 規則を 2 か所に持つことによる食い違いを防ぐ。
// 照合するのは「選択あり」(0 <= selected < total)のときだけ。selected < 0(選択なし)や
// selected >= total は、CandidateNav の挙動が fcitx5 の実装依存で、KanadeSession からも
// 発生しないため、照合しない(純関数側の防衛的な値は test/CandidatePager_test.cpp で確かめる)。

#include "../CandidateNav.h"

#include <fcitx/candidatelist.h>
#include <fcitx/text.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "../../include/CandidatePager.h"

namespace nav = kanade::CandidateNav;
namespace pager = kanade::CandidatePager;

namespace {

class DummyWord : public fcitx::CandidateWord {
public:
    explicit DummyWord(const std::string& text)
        : fcitx::CandidateWord(fcitx::Text(text)) {}
    void select(fcitx::InputContext*) const override {}
};

// "c0", "c1", ..., "c(n-1)" を持つ、設定済みのリスト。
std::unique_ptr<fcitx::CommonCandidateList> MakeConfigured(int n) {
    auto list = std::make_unique<fcitx::CommonCandidateList>();
    for (int i = 0; i < n; ++i) {
        list->append<DummyWord>("c" + std::to_string(i));
    }
    nav::Configure(*list);
    return list;
}

// total 件のリストを作って全体の添字 selected を選び、操作 op を掛けたあとの SelectedIndex を返す。
int SelectedAfter(int total, int selected, void (*op)(fcitx::CandidateList&)) {
    auto list = MakeConfigured(total);
    nav::SelectIndex(*list, selected);
    op(*list);
    return nav::SelectedIndex(*list);
}

int Next(int total, int selected) {
    return SelectedAfter(total, selected, nav::Next);
}
int Previous(int total, int selected) {
    return SelectedAfter(total, selected, nav::Previous);
}
int NextPage(int total, int selected) {
    return SelectedAfter(total, selected, nav::NextPage);
}
int PreviousPage(int total, int selected) {
    return SelectedAfter(total, selected, nav::PreviousPage);
}

}  // namespace

// 代表的な件数(1ページ・ちょうど1ページ・最終ページが短い)と、全部の選択位置で照合する。
TEST(CandidatePagerTest, NextMatchesCandidateNavForEverySelection) {
    for (const int total : {1, 3, 8, 9, 10, 25}) {
        for (int selected = 0; selected < total; ++selected) {
            EXPECT_EQ(Next(total, selected), pager::Next(selected, total))
                << "total " << total << " selected " << selected;
        }
    }
}

TEST(CandidatePagerTest, PreviousMatchesCandidateNavForEverySelection) {
    for (const int total : {1, 3, 8, 9, 10, 25}) {
        for (int selected = 0; selected < total; ++selected) {
            EXPECT_EQ(Previous(total, selected), pager::Previous(selected, total))
                << "total " << total << " selected " << selected;
        }
    }
}

TEST(CandidatePagerTest, NextPageMatchesCandidateNavForEverySelection) {
    for (const int total : {1, 3, 8, 9, 10, 25}) {
        for (int selected = 0; selected < total; ++selected) {
            EXPECT_EQ(NextPage(total, selected), pager::NextPage(selected, total))
                << "total " << total << " selected " << selected;
        }
    }
}

TEST(CandidatePagerTest, PreviousPageMatchesCandidateNavForEverySelection) {
    for (const int total : {1, 3, 8, 9, 10, 25}) {
        for (int selected = 0; selected < total; ++selected) {
            EXPECT_EQ(PreviousPage(total, selected), pager::PreviousPage(selected, total))
                << "total " << total << " selected " << selected;
        }
    }
}

TEST(CandidatePagerTest, IndexForDigitMatchesCandidateNavForEverySelection) {
    for (const int total : {1, 3, 8, 9, 10, 25}) {
        for (int selected = 0; selected < total; ++selected) {
            auto list = MakeConfigured(total);
            nav::SelectIndex(*list, selected);
            for (int digit = 0; digit <= 10; ++digit) {  // 0 と範囲外も含める
                EXPECT_EQ(nav::IndexForDigit(*list, digit),
                          pager::IndexForDigit(selected, total, digit))
                    << "total " << total << " selected " << selected << " digit " << digit;
            }
        }
    }
}

TEST(CandidatePagerTest, PositionTextMatchesCandidateNavForEverySelection) {
    for (const int total : {1, 3, 8, 9, 10, 25}) {
        for (int selected = 0; selected < total; ++selected) {
            auto list = MakeConfigured(total);
            nav::SelectIndex(*list, selected);
            EXPECT_EQ(nav::PositionText(*list), pager::PositionText(selected, total))
                << "total " << total << " selected " << selected;
        }
    }
}

// 空のリストでは、どちらも「選択なし」(-1・空文字列・全桁 -1)。
TEST(CandidatePagerTest, EmptyListMatchesCandidateNav) {
    auto list = MakeConfigured(0);
    EXPECT_EQ(nav::SelectedIndex(*list), -1);
    for (int digit = 0; digit <= 9; ++digit) {
        EXPECT_EQ(nav::IndexForDigit(*list, digit), pager::IndexForDigit(-1, 0, digit))
            << "digit " << digit;
    }
    EXPECT_EQ(nav::PositionText(*list), pager::PositionText(-1, 0));
}
