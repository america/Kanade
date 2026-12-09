// KeyDispatch.h
#pragma once

// 入力の状態。決め方は 1.。
// Suggesting: 入力中で、サジェストの候補の窓が出ている(サジェストの段。ime-project-suggest.md 3.1・5.1)。
// Suggesting のあとの Candidates は、変換中と、予測の一覧(Tab を押した一覧。3.5)の両方を表す。
enum class InputMode { Idle, Composing, Candidates, Suggesting };

// 押されたキーの種類。fcitx5 の Key からの変換は、Engine の仕事(2.3)。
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
    Left,         // ←(段2)。変換中だけ、文節のフォーカスを動かす
    Right,        // →(段2)
    Delete,       // Delete(入力中の編集の段。3.4)
    Home,         // Home(同)
    End,          // End(同)
    // サジェストの段(ime-project-suggest.md 4.・5.1)。Other の前。
    Tab,          // Tab(予測の一覧。変換中は次の候補)
    ShiftTab,     // Shift+Tab(変換中は前の候補。入力中は素通し)
    ShiftEnter,   // Shift+Enter(窓が出ているときは、窓の先頭を確定)
    ShiftSpace,   // Shift+Space
    F7,           // F7(カタカナ一発変換)
    Other,        // 上記以外。Ctrl/Alt/Super 付きも、ここ
};

// 取るべき動作。内容は 2.2。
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
    DeleteBeforeCursor,  // カーソルの左の1文字を消す(Backspace。3.5)
    DeleteAtCursor,      // カーソルの右の1文字を消す(Delete。3.6)
    MoveCursorLeft,      // 入力中の ←(3.6)
    MoveCursorRight,     // 入力中の →(3.6)
    MoveCursorHome,      // 入力中の Home(3.6)
    MoveCursorEnd,       // 入力中の End(3.6)
    FocusPreviousSegment,  // 段2。前の文節へ(先頭では動かない)
    FocusNextSegment,      // 段2。次の文節へ(最後では動かない)
    FocusFirstSegment,     // 変換中の Home(3-7)。最初の文節へ
    FocusLastSegment,      // 変換中の End(3-7)。最後の文節へ
    // サジェストの段(ime-project-suggest.md 4.)。
    ShowPredictions,        // Tab・↓: 予測の一覧を開く(候補が0件なら、握るだけ)
    CommitFirstSuggestion,  // Shift+Enter: 窓の先頭を確定する
    CommitFullWidthSpace,   // 入力なしの Space: 全角の空白を確定する
    CommitKatakana,         // F7: 入力中・変換中の読みを一発で全角カタカナにして確定する
};

KeyAction DecideKeyAction(InputMode mode, KeyKind kind);
