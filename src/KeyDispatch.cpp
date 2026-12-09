#include "../include/KeyDispatch.h"

// キー操作表(サジェストの段の設計書 ime-project-suggest.md 4.)そのもの。4状態 × 21種類の84マス。
// 入力中の編集の段の3状態 × 17種類の51マスと、段2の42マスに、Delete・Home・End の9マス、
// サジェストの段の23マス(Suggesting の20マスと、ほかの3状態の Tab・ShiftTab・ShiftEnter の9マス。
// うち6マスは、下の畳んだ所のどれかと同じ)を足した。
// 記号の段(spec.md 3.)で、Space・Digit・ShiftSpace のマスを変え、5マスを足した。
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
        // サジェストの段(4.): Tab は予測の一覧。候補が0件でも、握るだけ。
        // ShiftTab・ShiftEnter は素通し(default)。
        case KeyKind::Tab:
            return KeyAction::ShowPredictions;
        case KeyKind::F7:
            return KeyAction::CommitKatakana;
        default:
            return KeyAction::PassThrough;
        }
    case InputMode::Suggesting:
        // 入力中と同じ。ただし Tab・↓ は予測の一覧、Shift+Enter は窓の先頭の確定(4.)。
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
        case KeyKind::F7:
            return KeyAction::CommitKatakana;
        // Up・PageDown・PageUp・Digit・ShiftTab・Other は素通し。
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
        case KeyKind::F7:
            return KeyAction::CommitKatakana;
        default:
            return KeyAction::PassThrough;
        }
    }
    return KeyAction::PassThrough;
}
