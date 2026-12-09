// KeyDispatch の受け入れテスト(文の変換(2段目)の段2: Left・Right を足した 51マスの表)。
// 仕様は ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-segment.md「2.3 キー操作」と
// 「4.7 KeyDispatch」。1段目(句読点・ナビ)の表は ime-project-punct-nav.md「1. キー操作表」。
//
// DecideKeyAction(状態, キーの種類) が、表の全51マス(3状態 × 17種類)について、キー操作表の
// とおりの動作を返すことを確かめる。
//
// 2026-11-26(入力中の編集の段。ime-project-edit.md 3.4): Delete・Home・End の9マスを足して 51マスにし、
// 入力中の ←→ と、候補表示中の Backspace・英字の期待値を変えた。
//
// 既存の test/KeyDispatch_test.cpp(36マス)は、変えない(Left・Right を使わない。そのまま通る)。
// この文書の 6.1 は「書き換え」と書くが、既存のファイルを直すと、段1の main では
// `KeyKind::Left` が無く、ビルドが通らない(0.4 の凍結の条件に反する)。そのため、新しいファイルに、
// 36マスの写しと、新しい6マスを書く(設計担当の判断。報告に書いた)。
//
// 各行の末尾の印:
//   [今のまま]  36マスのうち、既存の表と同じもの(回帰を防ぐ)。
//   [段2]       段2で足す6マス(Left・Right × 3状態)。
//   [編集]      入力中の編集の段で足す・変えるマス(2026-11-26)。
// 素通し(キーを握らず、アプリへ渡す)は PassThrough。

#include "../include/KeyDispatch.h"
#include "SuggestKeyCompat.h"
#include "SymbolKeyCompat.h"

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
        {InputMode::Idle, KeyKind::Letter, KeyAction::AppendLetter},            // [今のまま]
        {InputMode::Idle, KeyKind::Punctuation, KeyAction::AppendLetter},       // [変更 2026-11-24] 確定せず、バッファに足す
        {InputMode::Idle, KeyKind::Space, ExpectedCommitFullWidthSpace()},      // [変更 記号の段] 全角の空白を確定する
        {InputMode::Idle, KeyKind::Down, KeyAction::PassThrough},               // [今のまま]
        {InputMode::Idle, KeyKind::Up, KeyAction::PassThrough},                 // [今のまま]
        {InputMode::Idle, KeyKind::PageDown, KeyAction::PassThrough},           // [今のまま]
        {InputMode::Idle, KeyKind::PageUp, KeyAction::PassThrough},             // [今のまま]
        {InputMode::Idle, KeyKind::Digit, KeyAction::AppendLetter},             // [変更 記号の段]
        {InputMode::Idle, KeyKind::Enter, KeyAction::PassThrough},              // [今のまま]
        {InputMode::Idle, KeyKind::Escape, KeyAction::PassThrough},             // [今のまま]
        {InputMode::Idle, KeyKind::Backspace, KeyAction::PassThrough},          // [今のまま]
        {InputMode::Idle, KeyKind::Left, KeyAction::PassThrough},               // [段2]
        {InputMode::Idle, KeyKind::Right, KeyAction::PassThrough},              // [段2]
        {InputMode::Idle, KeyKind::Other, KeyAction::PassThrough},              // [今のまま]
        {InputMode::Idle, KeyKind::Delete, KeyAction::PassThrough},             // [編集]
        {InputMode::Idle, KeyKind::Home, KeyAction::PassThrough},               // [編集]
        {InputMode::Idle, KeyKind::End, KeyAction::PassThrough},                // [編集]

        // ---- Composing: ローマ字を打っていて、候補は出ていない ----
        {InputMode::Composing, KeyKind::Letter, KeyAction::AppendLetter},       // [今のまま]
        {InputMode::Composing, KeyKind::Punctuation, KeyAction::AppendLetter},  // [変更 2026-11-24] 確定せず、バッファに足す
        {InputMode::Composing, KeyKind::Space, KeyAction::ShowCandidates},      // [今のまま]
        {InputMode::Composing, KeyKind::Down, KeyAction::PassThrough},          // [今のまま]
        {InputMode::Composing, KeyKind::Up, KeyAction::PassThrough},            // [今のまま]
        {InputMode::Composing, KeyKind::PageDown, KeyAction::PassThrough},      // [今のまま]
        {InputMode::Composing, KeyKind::PageUp, KeyAction::PassThrough},        // [今のまま]
        {InputMode::Composing, KeyKind::Digit, KeyAction::AppendLetter},        // [変更 記号の段]
        {InputMode::Composing, KeyKind::Enter, KeyAction::CommitHiragana},      // [今のまま]
        {InputMode::Composing, KeyKind::Escape, KeyAction::ClearAll},           // [今のまま]
        {InputMode::Composing, KeyKind::Backspace, KeyAction::DeleteBeforeCursor},  // [編集] 名前の変更
        {InputMode::Composing, KeyKind::Left, KeyAction::MoveCursorLeft},       // [編集] 握る(3-2)
        {InputMode::Composing, KeyKind::Right, KeyAction::MoveCursorRight},     // [編集] 握る(3-2)
        {InputMode::Composing, KeyKind::Other, KeyAction::PassThrough},         // [今のまま]
        {InputMode::Composing, KeyKind::Delete, KeyAction::DeleteAtCursor},     // [編集]
        {InputMode::Composing, KeyKind::Home, KeyAction::MoveCursorHome},       // [編集]
        {InputMode::Composing, KeyKind::End, KeyAction::MoveCursorEnd},         // [編集]

        // ---- Candidates: 候補の一覧が出ている(変換中) ----
        {InputMode::Candidates, KeyKind::Letter,
         KeyAction::CommitSelectedThenAppend},                                  // [編集] 全文節を確定して、英字を新しい入力に足す(1-3)
        {InputMode::Candidates, KeyKind::Punctuation,
         KeyAction::CommitSelectedThenAppend},                                  // [変更 2026-11-24] 全文節を確定して、句読点をバッファに足す
        {InputMode::Candidates, KeyKind::Space, KeyAction::NextCandidate},      // [今のまま]
        {InputMode::Candidates, KeyKind::Down, KeyAction::NextCandidate},       // [今のまま]
        {InputMode::Candidates, KeyKind::Up, KeyAction::PreviousCandidate},     // [今のまま]
        {InputMode::Candidates, KeyKind::PageDown, KeyAction::NextPage},        // [今のまま]
        {InputMode::Candidates, KeyKind::PageUp, KeyAction::PreviousPage},      // [今のまま]
        {InputMode::Candidates, KeyKind::Digit, KeyAction::SelectByDigit},      // [今のまま]
        {InputMode::Candidates, KeyKind::Enter, KeyAction::CommitSelected},     // [今のまま]
        {InputMode::Candidates, KeyKind::Escape, KeyAction::CloseCandidates},   // [今のまま]
        {InputMode::Candidates, KeyKind::Backspace,
         KeyAction::CloseCandidates},                                           // [編集] 閉じるだけ(2-5)
        {InputMode::Candidates, KeyKind::Left,
         KeyAction::FocusPreviousSegment},                                      // [段2]
        {InputMode::Candidates, KeyKind::Right, KeyAction::FocusNextSegment},   // [段2]
        {InputMode::Candidates, KeyKind::Other, KeyAction::PassThrough},        // [今のまま]
        {InputMode::Candidates, KeyKind::Delete, KeyAction::CloseCandidates},   // [編集] 閉じるだけ(3-7)
        {InputMode::Candidates, KeyKind::Home, KeyAction::FocusFirstSegment},   // [編集] 最初の文節へ(3-7)
        {InputMode::Candidates, KeyKind::End, KeyAction::FocusLastSegment},     // [編集] 最後の文節へ(3-7)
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

// KeyKind の並び: Left・Right は、Backspace のあと、Other の前(4.7)。Delete・Home・End は、Right のあと、
// Other の前(ime-project-edit.md 3.4。3つの中の順は、確かめない)。
// 2026-11-27(サジェストの段。ime-project-suggest.md 4.): Tab・ShiftTab・ShiftEnter も、Right のあと、
// Other の前(6つの中の順は、確かめない)。
// 記号の段: ShiftSpace も、Right のあと、Other の前。
// 段3で足す ShiftLeft・ShiftRight は、Other の前に入る(このテストは、段3で作り直す)。
TEST(KeyDispatchSegmentTest, LeftAndRightComeAfterBackspaceAndBeforeOther) {
    EXPECT_EQ(static_cast<int>(KeyKind::Left),
              static_cast<int>(KeyKind::Backspace) + 1);
    EXPECT_EQ(static_cast<int>(KeyKind::Right),
              static_cast<int>(KeyKind::Left) + 1);
    for (const KeyKind kind : {KeyKind::Delete, KeyKind::Home, KeyKind::End, KindTab(),
                               KindShiftTab(), KindShiftEnter(), KindShiftSpace(),
                               KeyKind::F7}) {
        EXPECT_GT(static_cast<int>(kind), static_cast<int>(KeyKind::Right))
            << KindName(kind);
        EXPECT_LT(static_cast<int>(kind), static_cast<int>(KeyKind::Other))
            << KindName(kind);
    }
    EXPECT_EQ(static_cast<int>(KeyKind::Other),
              static_cast<int>(KeyKind::Right) + 9);
}

// 何も入力していないとき(Idle)に、IME が握るのは、a〜z・記号(句読点を含む)・数字・Space だけ。
// Left・Right も素通し。(記号の段で、数字と Space を足した。前の名前は IdleTakesOnlyLettersAndPunctuation。)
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

// ローマ字を打っている間(Composing)は、←→ を握って、入力中の文字列のカーソルを動かす
// (ime-project-edit.md 3-2。2026-11-26 に書き直した。前は、アプリへ渡していた)。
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
