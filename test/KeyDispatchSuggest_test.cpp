// KeyDispatch の受け入れテスト: サジェストのキー。
//
// 状態 Suggesting(入力中で、候補の窓が出ている)と、キーの種類 Tab・ShiftTab・ShiftEnter の
// 29マス(Suggesting の20マスと、ほかの3状態の3種類の9マス)を確かめる。
// 残りの51マスは、test/KeyDispatchSegment_test.cpp が確かめる。

#include "../include/KeyDispatch.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

struct Cell {
    const char* name;
    InputMode mode;
    KeyKind kind;
    KeyAction expected;
};

std::vector<Cell> SuggestCells() {
    const InputMode idle = InputMode::Idle;
    const InputMode composing = InputMode::Composing;
    const InputMode candidates = InputMode::Candidates;
    const InputMode suggesting = InputMode::Suggesting;
    return {
        // 入力中で、候補の窓が出ている(20マス)。Tab・Down・ShiftEnter のほかは、入力中と同じ。
        {"Suggesting_Letter", suggesting, KeyKind::Letter, KeyAction::AppendLetter},
        {"Suggesting_Punctuation", suggesting, KeyKind::Punctuation, KeyAction::AppendLetter},
        {"Suggesting_Space", suggesting, KeyKind::Space, KeyAction::ShowCandidates},
        {"Suggesting_Down", suggesting, KeyKind::Down, KeyAction::ShowPredictions},
        {"Suggesting_Up", suggesting, KeyKind::Up, KeyAction::PassThrough},
        {"Suggesting_PageDown", suggesting, KeyKind::PageDown, KeyAction::PassThrough},
        {"Suggesting_PageUp", suggesting, KeyKind::PageUp, KeyAction::PassThrough},
        // 数字は、入力中の文字列に足す。
        {"Suggesting_Digit", suggesting, KeyKind::Digit, KeyAction::AppendLetter},
        {"Suggesting_Enter", suggesting, KeyKind::Enter, KeyAction::CommitHiragana},
        {"Suggesting_Escape", suggesting, KeyKind::Escape, KeyAction::ClearAll},
        {"Suggesting_Backspace", suggesting, KeyKind::Backspace, KeyAction::DeleteBeforeCursor},
        {"Suggesting_Left", suggesting, KeyKind::Left, KeyAction::MoveCursorLeft},
        {"Suggesting_Right", suggesting, KeyKind::Right, KeyAction::MoveCursorRight},
        {"Suggesting_Delete", suggesting, KeyKind::Delete, KeyAction::DeleteAtCursor},
        {"Suggesting_Home", suggesting, KeyKind::Home, KeyAction::MoveCursorHome},
        {"Suggesting_End", suggesting, KeyKind::End, KeyAction::MoveCursorEnd},
        {"Suggesting_Other", suggesting, KeyKind::Other, KeyAction::PassThrough},
        {"Suggesting_Tab", suggesting, KeyKind::Tab, KeyAction::ShowPredictions},
        {"Suggesting_ShiftTab", suggesting, KeyKind::ShiftTab, KeyAction::PassThrough},
        {"Suggesting_ShiftEnter", suggesting, KeyKind::ShiftEnter, KeyAction::CommitFirstSuggestion},
        // 何も入力していない(3マス)。
        {"Idle_Tab", idle, KeyKind::Tab, KeyAction::PassThrough},
        {"Idle_ShiftTab", idle, KeyKind::ShiftTab, KeyAction::PassThrough},
        {"Idle_ShiftEnter", idle, KeyKind::ShiftEnter, KeyAction::PassThrough},
        // 入力中で、候補の窓が出ていない(3マス)。
        {"Composing_Tab", composing, KeyKind::Tab, KeyAction::ShowPredictions},
        {"Composing_ShiftTab", composing, KeyKind::ShiftTab, KeyAction::PassThrough},
        {"Composing_ShiftEnter", composing, KeyKind::ShiftEnter, KeyAction::PassThrough},
        // 変換中・予測の一覧(3マス)。
        {"Candidates_Tab", candidates, KeyKind::Tab, KeyAction::NextCandidate},
        {"Candidates_ShiftTab", candidates, KeyKind::ShiftTab, KeyAction::PreviousCandidate},
        {"Candidates_ShiftEnter", candidates, KeyKind::ShiftEnter, KeyAction::PassThrough},
    };
}

std::string CellName(const ::testing::TestParamInfo<Cell>& info) { return info.param.name; }

class KeyDispatchSuggestTableTest : public ::testing::TestWithParam<Cell> {};

}  // namespace

TEST_P(KeyDispatchSuggestTableTest, ActionMatchesTheTable) {
    const Cell& cell = GetParam();
    EXPECT_EQ(DecideKeyAction(cell.mode, cell.kind), cell.expected) << cell.name;
}

INSTANTIATE_TEST_SUITE_P(SuggestCells, KeyDispatchSuggestTableTest, ::testing::ValuesIn(SuggestCells()),
                         CellName);
