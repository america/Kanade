// KeyDispatch の受け入れテスト: 数字・記号・空白のキー。
// ShiftSpace の4マスと、Space・Digit・Punctuation(記号)のマスを確かめる。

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

std::vector<Cell> SymbolCells() {
    const InputMode idle = InputMode::Idle;
    const InputMode composing = InputMode::Composing;
    const InputMode suggesting = InputMode::Suggesting;
    const InputMode candidates = InputMode::Candidates;
    return {
        // Shift+Space(4マス)。
        {"Idle_ShiftSpace", idle, KeyKind::ShiftSpace, KeyAction::PassThrough},
        {"Composing_ShiftSpace", composing, KeyKind::ShiftSpace, KeyAction::ShowCandidates},
        {"Suggesting_ShiftSpace", suggesting, KeyKind::ShiftSpace, KeyAction::ShowCandidates},
        {"Candidates_ShiftSpace", candidates, KeyKind::ShiftSpace, KeyAction::PreviousCandidate},
        // Space(4マス)。入力なしは全角の空白を確定する。
        {"Idle_Space", idle, KeyKind::Space, KeyAction::CommitFullWidthSpace},
        {"Composing_Space", composing, KeyKind::Space, KeyAction::ShowCandidates},
        {"Suggesting_Space", suggesting, KeyKind::Space, KeyAction::ShowCandidates},
        {"Candidates_Space", candidates, KeyKind::Space, KeyAction::NextCandidate},
        // 数字(4マス)。候補表示中は番号の選択。
        {"Idle_Digit", idle, KeyKind::Digit, KeyAction::AppendLetter},
        {"Composing_Digit", composing, KeyKind::Digit, KeyAction::AppendLetter},
        {"Suggesting_Digit", suggesting, KeyKind::Digit, KeyAction::AppendLetter},
        {"Candidates_Digit", candidates, KeyKind::Digit, KeyAction::SelectByDigit},
        // 記号(句読点と同じ種類。4マス)。
        {"Idle_Punctuation", idle, KeyKind::Punctuation, KeyAction::AppendLetter},
        {"Composing_Punctuation", composing, KeyKind::Punctuation, KeyAction::AppendLetter},
        {"Suggesting_Punctuation", suggesting, KeyKind::Punctuation, KeyAction::AppendLetter},
        {"Candidates_Punctuation", candidates, KeyKind::Punctuation,
         KeyAction::CommitSelectedThenAppend},
    };
}

std::string CellName(const ::testing::TestParamInfo<Cell>& info) { return info.param.name; }

class KeyDispatchSymbolTableTest : public ::testing::TestWithParam<Cell> {};

}  // namespace

TEST_P(KeyDispatchSymbolTableTest, ActionMatchesTheTable) {
    const Cell& cell = GetParam();
    EXPECT_EQ(DecideKeyAction(cell.mode, cell.kind), cell.expected) << cell.name;
}

INSTANTIATE_TEST_SUITE_P(SymbolCells, KeyDispatchSymbolTableTest,
                         ::testing::ValuesIn(SymbolCells()), CellName);
