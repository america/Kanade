// KeyDispatch の受け入れテスト: Left・Right と、入力中の編集のキーを含む表。
//
// DecideKeyAction(状態, キーの種類) が、表の51マス(3状態 × 17種類)について、
// キー操作表のとおりの動作を返すことを確かめる。
// 素通し(キーを握らず、アプリへ渡す)は PassThrough。

#include "../include/KeyDispatch.h"

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

struct Cell {
    InputMode mode;
    KeyKind kind;
    KeyAction expected;
};

const char* ModeName(InputMode mode) {
    switch (mode) {
        case InputMode::Idle: return "Idle";
        case InputMode::Composing: return "Composing";
        case InputMode::Candidates: return "Candidates";
    }
    return "UnknownMode";
}

const char* KindName(KeyKind kind) {
    switch (kind) {
        case KeyKind::Delete: return "Delete";
        case KeyKind::Home: return "Home";
        case KeyKind::End: return "End";
        case KeyKind::Letter: return "Letter";
        case KeyKind::Punctuation: return "Punctuation";
        case KeyKind::Space: return "Space";
        case KeyKind::Down: return "Down";
        case KeyKind::Up: return "Up";
        case KeyKind::PageDown: return "PageDown";
        case KeyKind::PageUp: return "PageUp";
        case KeyKind::Digit: return "Digit";
        case KeyKind::Enter: return "Enter";
        case KeyKind::Escape: return "Escape";
        case KeyKind::Backspace: return "Backspace";
        case KeyKind::Left: return "Left";
        case KeyKind::Right: return "Right";
        case KeyKind::Other: return "Other";
        default: break;
    }
    return "UnknownKind";
}

const InputMode kAllModes[] = {InputMode::Idle, InputMode::Composing,
                               InputMode::Candidates};

const KeyKind kAllKinds[] = {
    KeyKind::Letter,   KeyKind::Punctuation, KeyKind::Space,
    KeyKind::Down,     KeyKind::Up,          KeyKind::PageDown,
    KeyKind::PageUp,   KeyKind::Digit,       KeyKind::Enter,
    KeyKind::Escape,   KeyKind::Backspace,   KeyKind::Left,
    KeyKind::Right,    KeyKind::Other,       KeyKind::Delete,
    KeyKind::Home,     KeyKind::End,
};

// キー操作表そのもの。順序は、状態ごとに、表の上から下。
const std::vector<Cell>& Table() {
    static const std::vector<Cell> table = {
        // ---- Idle: ローマ字を打っておらず、候補も出ていない ----
        {InputMode::Idle, KeyKind::Letter, KeyAction::AppendLetter},
        {InputMode::Idle, KeyKind::Punctuation, KeyAction::AppendLetter},  // 確定せず、バッファに足す
        {InputMode::Idle, KeyKind::Space, KeyAction::CommitFullWidthSpace},  // 全角の空白を確定する
        {InputMode::Idle, KeyKind::Down, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::Up, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::PageDown, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::PageUp, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::Digit, KeyAction::AppendLetter},
        {InputMode::Idle, KeyKind::Enter, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::Escape, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::Backspace, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::Left, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::Right, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::Other, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::Delete, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::Home, KeyAction::PassThrough},
        {InputMode::Idle, KeyKind::End, KeyAction::PassThrough},

        // ---- Composing: ローマ字を打っていて、候補は出ていない ----
        {InputMode::Composing, KeyKind::Letter, KeyAction::AppendLetter},
        {InputMode::Composing, KeyKind::Punctuation, KeyAction::AppendLetter},  // 確定せず、バッファに足す
        {InputMode::Composing, KeyKind::Space, KeyAction::ShowCandidates},
        {InputMode::Composing, KeyKind::Down, KeyAction::PassThrough},
        {InputMode::Composing, KeyKind::Up, KeyAction::PassThrough},
        {InputMode::Composing, KeyKind::PageDown, KeyAction::PassThrough},
        {InputMode::Composing, KeyKind::PageUp, KeyAction::PassThrough},
        {InputMode::Composing, KeyKind::Digit, KeyAction::AppendLetter},
        {InputMode::Composing, KeyKind::Enter, KeyAction::CommitHiragana},
        {InputMode::Composing, KeyKind::Escape, KeyAction::ClearAll},
        {InputMode::Composing, KeyKind::Backspace, KeyAction::DeleteBeforeCursor},
        {InputMode::Composing, KeyKind::Left, KeyAction::MoveCursorLeft},  // 握る
        {InputMode::Composing, KeyKind::Right, KeyAction::MoveCursorRight},  // 握る
        {InputMode::Composing, KeyKind::Other, KeyAction::PassThrough},
        {InputMode::Composing, KeyKind::Delete, KeyAction::DeleteAtCursor},
        {InputMode::Composing, KeyKind::Home, KeyAction::MoveCursorHome},
        {InputMode::Composing, KeyKind::End, KeyAction::MoveCursorEnd},

        // ---- Candidates: 候補の一覧が出ている(変換中) ----
        {InputMode::Candidates, KeyKind::Letter,
         KeyAction::CommitSelectedThenAppend},  // 全文節を確定して、英字を新しい入力に足す
        {InputMode::Candidates, KeyKind::Punctuation,
         KeyAction::CommitSelectedThenAppend},  // 全文節を確定して、句読点をバッファに足す
        {InputMode::Candidates, KeyKind::Space, KeyAction::NextCandidate},
        {InputMode::Candidates, KeyKind::Down, KeyAction::NextCandidate},
        {InputMode::Candidates, KeyKind::Up, KeyAction::PreviousCandidate},
        {InputMode::Candidates, KeyKind::PageDown, KeyAction::NextPage},
        {InputMode::Candidates, KeyKind::PageUp, KeyAction::PreviousPage},
        {InputMode::Candidates, KeyKind::Digit, KeyAction::SelectByDigit},
        {InputMode::Candidates, KeyKind::Enter, KeyAction::CommitSelected},
        {InputMode::Candidates, KeyKind::Escape, KeyAction::CloseCandidates},
        {InputMode::Candidates, KeyKind::Backspace,
         KeyAction::CloseCandidates},  // 閉じるだけ
        {InputMode::Candidates, KeyKind::Left,
         KeyAction::FocusPreviousSegment},
        {InputMode::Candidates, KeyKind::Right, KeyAction::FocusNextSegment},
        {InputMode::Candidates, KeyKind::Other, KeyAction::PassThrough},
        {InputMode::Candidates, KeyKind::Delete, KeyAction::CloseCandidates},  // 閉じるだけ
        {InputMode::Candidates, KeyKind::Home, KeyAction::FocusFirstSegment},  // 最初の文節へ
        {InputMode::Candidates, KeyKind::End, KeyAction::FocusLastSegment},  // 最後の文節へ
    };
    return table;
}

// 失敗したときに、どのマスか分かる名前にする。例: "Candidates_Left"
std::string CellName(const ::testing::TestParamInfo<Cell>& info) {
    return std::string(ModeName(info.param.mode)) + "_" +
           KindName(info.param.kind);
}

}  // namespace

// ---------------------------------------------------------------------------
// 表の全マス(51件)
// ---------------------------------------------------------------------------

class KeyDispatchSegmentTableTest : public ::testing::TestWithParam<Cell> {};

TEST_P(KeyDispatchSegmentTableTest, ActionMatchesTheTable) {
    const Cell& cell = GetParam();
    EXPECT_EQ(DecideKeyAction(cell.mode, cell.kind), cell.expected)
        << "mode=" << ModeName(cell.mode) << " kind=" << KindName(cell.kind);
}

INSTANTIATE_TEST_SUITE_P(AllCells, KeyDispatchSegmentTableTest,
                         ::testing::ValuesIn(Table()), CellName);

// ---------------------------------------------------------------------------
// このテスト自体の確認と、表から導ける性質
// ---------------------------------------------------------------------------

// 表が、3状態 × 17種類の、51マスのすべてを、1回ずつ含む(マスの抜け・重複がない)。
TEST(KeyDispatchSegmentTest, TableCoversEveryModeAndKindExactlyOnce) {
    std::set<std::pair<int, int>> seen;
    for (const Cell& cell : Table()) {
        bool inserted = seen.insert({static_cast<int>(cell.mode),
                                     static_cast<int>(cell.kind)})
                            .second;
        EXPECT_TRUE(inserted) << "duplicate: " << ModeName(cell.mode) << "_"
                              << KindName(cell.kind);
    }
    EXPECT_EQ(Table().size(), 51u);
    EXPECT_EQ(Table().size(),
              (sizeof(kAllModes) / sizeof(kAllModes[0])) *
                  (sizeof(kAllKinds) / sizeof(kAllKinds[0])));
    for (InputMode mode : kAllModes) {
        for (KeyKind kind : kAllKinds) {
            EXPECT_EQ(seen.count({static_cast<int>(mode),
                                  static_cast<int>(kind)}),
                      1u)
                << "missing: " << ModeName(mode) << "_" << KindName(kind);
        }
    }
}

// KeyKind の並び: Left・Right は、Backspace のあと、Other の前。Delete・Home・End は、Right のあと、
// Other の前(3つの中の順は、確かめない)。
// Tab・ShiftTab・ShiftEnter も、Right のあと、
// Other の前(6つの中の順は、確かめない)。
// ShiftSpace も、Right のあと、Other の前。
TEST(KeyDispatchSegmentTest, LeftAndRightComeAfterBackspaceAndBeforeOther) {
    EXPECT_EQ(static_cast<int>(KeyKind::Left),
              static_cast<int>(KeyKind::Backspace) + 1);
    EXPECT_EQ(static_cast<int>(KeyKind::Right),
              static_cast<int>(KeyKind::Left) + 1);
    for (const KeyKind kind : {KeyKind::Delete, KeyKind::Home, KeyKind::End, KeyKind::Tab,
                               KeyKind::ShiftTab, KeyKind::ShiftEnter, KeyKind::ShiftSpace}) {
        EXPECT_GT(static_cast<int>(kind), static_cast<int>(KeyKind::Right))
            << KindName(kind);
        EXPECT_LT(static_cast<int>(kind), static_cast<int>(KeyKind::Other))
            << KindName(kind);
    }
    EXPECT_EQ(static_cast<int>(KeyKind::Other),
              static_cast<int>(KeyKind::Right) + 8);
}

// 何も入力していないとき(Idle)に、IME が握るのは、a〜z・記号(句読点を含む)・数字・Space だけ。
// Left・Right も素通し。
TEST(KeyDispatchSegmentTest, IdleTakesOnlyLettersSymbolsDigitsAndSpace) {
    for (KeyKind kind : kAllKinds) {
        KeyAction action = DecideKeyAction(InputMode::Idle, kind);
        if (kind == KeyKind::Letter || kind == KeyKind::Punctuation ||
            kind == KeyKind::Digit || kind == KeyKind::Space) {
            EXPECT_NE(action, KeyAction::PassThrough) << KindName(kind);
        } else {
            EXPECT_EQ(action, KeyAction::PassThrough) << KindName(kind);
        }
    }
}

// ローマ字を打っている間(Composing)は、←→ を握って、入力中の文字列のカーソルを動かす。
TEST(KeyDispatchSegmentTest, ComposingTakesLeftAndRightToMoveTheCursor) {
    EXPECT_EQ(DecideKeyAction(InputMode::Composing, KeyKind::Left),
              KeyAction::MoveCursorLeft);
    EXPECT_EQ(DecideKeyAction(InputMode::Composing, KeyKind::Right),
              KeyAction::MoveCursorRight);
}

// 変換中(Candidates)は、←→ を握る。端で動かなくても、キーは握る(Engine の仕事。表は、動作を返す)。
TEST(KeyDispatchSegmentTest, CandidatesTakesLeftAndRight) {
    EXPECT_NE(DecideKeyAction(InputMode::Candidates, KeyKind::Left),
              KeyAction::PassThrough);
    EXPECT_NE(DecideKeyAction(InputMode::Candidates, KeyKind::Right),
              KeyAction::PassThrough);
    EXPECT_NE(DecideKeyAction(InputMode::Candidates, KeyKind::Left),
              DecideKeyAction(InputMode::Candidates, KeyKind::Right));
}
