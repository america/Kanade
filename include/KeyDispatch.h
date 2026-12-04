// KeyDispatch.h
#pragma once

// 入力の状態。
// Suggesting: 入力中で、サジェストの候補の窓が出ている。
// Candidates: 変換中と、予測の一覧(Tab を押した一覧)の両方。
enum class InputMode { Idle, Composing, Candidates, Suggesting };

// 押されたキーの種類。fcitx5 の Key からの変換は、Engine の仕事。
enum class KeyKind {
    Letter,       // a〜z(修飾キーなし)
    Punctuation,  // 句読点と記号(テンキーの記号を含む)
    Space,
    Down,
    Up,
    PageDown,
    PageUp,
    Digit,        // 1〜9、0(テンキーを含む)
    Enter,
    Escape,
    Backspace,
    Left,         // ←(入力中はカーソル、変換中は文節のフォーカスを動かす)
    Right,        // →
    Delete,       // Delete
    Home,         // Home(入力中は先頭へ、変換中は最初の文節へ)
    End,          // End(入力中は末尾へ、変換中は最後の文節へ)
    // サジェスト用。Other の前に置く。
    Tab,          // Tab(予測の一覧。変換中は次の候補)
    ShiftTab,     // Shift+Tab(変換中は前の候補。入力中は素通し)
    ShiftEnter,   // Shift+Enter(窓が出ているときは、窓の先頭を確定)
    ShiftSpace,   // Shift+Space
    Other,        // 上記以外。Ctrl/Alt/Super 付きも、ここ
};

// 取るべき動作。
enum class KeyAction {
    PassThrough,
    AppendLetter,
    CommitSelectedThenAppend,  // 候補表示中の英字・句読点(全文節を確定して、新しい入力に足す)
    ShowCandidates,
    NextCandidate,
    PreviousCandidate,
    NextPage,
    PreviousPage,
    SelectByDigit,
    CommitHiragana,
    CommitSelected,
    ClearAll,
    CloseCandidates,
    DeleteBeforeCursor,  // カーソルの左の1文字を消す(Backspace)
    DeleteAtCursor,      // カーソルの右の1文字を消す(Delete)
    MoveCursorLeft,      // 入力中の ←
    MoveCursorRight,     // 入力中の →
    MoveCursorHome,      // 入力中の Home
    MoveCursorEnd,       // 入力中の End
    FocusPreviousSegment,  // 前の文節へ(先頭では動かない)
    FocusNextSegment,      // 次の文節へ(最後では動かない)
    FocusFirstSegment,     // 変換中の Home。最初の文節へ
    FocusLastSegment,      // 変換中の End。最後の文節へ
    // サジェスト
    ShowPredictions,        // Tab・↓: 予測の一覧を開く(候補が0件なら、握るだけ)
    CommitFirstSuggestion,  // Shift+Enter: 窓の先頭を確定する
    CommitFullWidthSpace,   // 入力なしの Space: 全角の空白を確定する
};

KeyAction DecideKeyAction(InputMode mode, KeyKind kind);
