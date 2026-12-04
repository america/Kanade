#include "../include/KeyDispatch.h"

// キー操作表そのもの。4状態 × 21種類の84マス。
// 状態とキーの種類は include/KeyDispatch.h を参照。
// 同じ動きになるマスは、まとめて書いてある。
// 例外は投げない。
KeyAction DecideKeyAction(InputMode mode, KeyKind kind) {
    switch (mode) {
    case InputMode::Idle:
        switch (kind) {
        case KeyKind::Letter:
            return KeyAction::AppendLetter;
        case KeyKind::Punctuation:
            return KeyAction::AppendLetter;
        case KeyKind::Digit:
            return KeyAction::AppendLetter;
        case KeyKind::Space:
            return KeyAction::CommitFullWidthSpace;
        default:
            return KeyAction::PassThrough;
        }
    case InputMode::Composing:
        switch (kind) {
        case KeyKind::Letter:
            return KeyAction::AppendLetter;
        case KeyKind::Punctuation:
            return KeyAction::AppendLetter;
        case KeyKind::Digit:
            return KeyAction::AppendLetter;
        case KeyKind::Space:
        case KeyKind::ShiftSpace:
            return KeyAction::ShowCandidates;
        case KeyKind::Enter:
            return KeyAction::CommitHiragana;
        case KeyKind::Escape:
            return KeyAction::ClearAll;
        case KeyKind::Backspace:
            return KeyAction::DeleteBeforeCursor;
        case KeyKind::Left:
            return KeyAction::MoveCursorLeft;
        case KeyKind::Right:
            return KeyAction::MoveCursorRight;
        case KeyKind::Delete:
            return KeyAction::DeleteAtCursor;
        case KeyKind::Home:
            return KeyAction::MoveCursorHome;
        case KeyKind::End:
            return KeyAction::MoveCursorEnd;
        // Tab は予測の一覧。候補が0件でも、握るだけ。
        // ShiftTab・ShiftEnter は素通し(default)。
        case KeyKind::Tab:
            return KeyAction::ShowPredictions;
        default:
            return KeyAction::PassThrough;
        }
    case InputMode::Suggesting:
        // 入力中と同じ。ただし Tab・↓ は予測の一覧、Shift+Enter は窓の先頭の確定。
        switch (kind) {
        case KeyKind::Letter:
            return KeyAction::AppendLetter;
        case KeyKind::Punctuation:
            return KeyAction::AppendLetter;
        case KeyKind::Digit:
            return KeyAction::AppendLetter;
        case KeyKind::Space:
        case KeyKind::ShiftSpace:
            return KeyAction::ShowCandidates;
        case KeyKind::Down:
        case KeyKind::Tab:
            return KeyAction::ShowPredictions;
        case KeyKind::Enter:
            return KeyAction::CommitHiragana;
        case KeyKind::Escape:
            return KeyAction::ClearAll;
        case KeyKind::Backspace:
            return KeyAction::DeleteBeforeCursor;
        case KeyKind::Left:
            return KeyAction::MoveCursorLeft;
        case KeyKind::Right:
            return KeyAction::MoveCursorRight;
        case KeyKind::Delete:
            return KeyAction::DeleteAtCursor;
        case KeyKind::Home:
            return KeyAction::MoveCursorHome;
        case KeyKind::End:
            return KeyAction::MoveCursorEnd;
        case KeyKind::ShiftEnter:
            return KeyAction::CommitFirstSuggestion;
        // Up・PageDown・PageUp・ShiftTab・Other は素通し。
        default:
            return KeyAction::PassThrough;
        }
    case InputMode::Candidates:
        switch (kind) {
        case KeyKind::Letter:
        case KeyKind::Punctuation:
            return KeyAction::CommitSelectedThenAppend;
        case KeyKind::Space:
        case KeyKind::Down:
        case KeyKind::Tab:
            return KeyAction::NextCandidate;
        case KeyKind::Up:
        case KeyKind::ShiftTab:
        case KeyKind::ShiftSpace:
            return KeyAction::PreviousCandidate;
        case KeyKind::PageDown:
            return KeyAction::NextPage;
        case KeyKind::PageUp:
            return KeyAction::PreviousPage;
        case KeyKind::Digit:
            return KeyAction::SelectByDigit;
        case KeyKind::Enter:
            return KeyAction::CommitSelected;
        case KeyKind::Escape:
            return KeyAction::CloseCandidates;
        case KeyKind::Backspace:
            return KeyAction::CloseCandidates;
        case KeyKind::Left:
            return KeyAction::FocusPreviousSegment;
        case KeyKind::Right:
            return KeyAction::FocusNextSegment;
        case KeyKind::Delete:
            return KeyAction::CloseCandidates;
        case KeyKind::Home:
            return KeyAction::FocusFirstSegment;
        case KeyKind::End:
            return KeyAction::FocusLastSegment;
        default:
            return KeyAction::PassThrough;
        }
    }
    return KeyAction::PassThrough;
}
