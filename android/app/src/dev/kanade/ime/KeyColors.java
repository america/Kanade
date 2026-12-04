package dev.kanade.ime;

/**
 * 画面の色。Android の API は使わない(PC の Java で確かめる)。
 * 全部、不透明(alpha = 0xFF)で、文字が背景に映える組み合わせにする。
 */
public final class KeyColors {
    private KeyColors() {}

    public static final int KEYBOARD_BACKGROUND = 0xFFF2F2F2;   // キーボード全体の背景
    public static final int KEY_BACKGROUND = 0xFFFFFFFF;         // キーの背景
    public static final int KEY_BACKGROUND_PRESSED = 0xFFD6D6D6; // 押している間のキーの背景
    public static final int KEY_TEXT = 0xFF111111;               // キーの文字
    public static final int CANDIDATE_BACKGROUND = 0xFFFFFFFF;   // 候補(選んでいない)の背景
    public static final int CANDIDATE_TEXT = 0xFF111111;         // 候補の文字
    public static final int CANDIDATE_SELECTED_BACKGROUND = 0xFFB3D9FF;  // 選んでいる候補の背景
    public static final int CANDIDATE_SELECTED_TEXT = 0xFF111111;        // 選んでいる候補の文字
    public static final int POSITION_TEXT = 0xFF555555;          // 位置(「1/30」)の文字
    public static final int CURSOR = 0xFF80C0FF;                 // カーソル(入力中)の背景
    public static final int FOCUSED_SEGMENT = 0xFFD0D0D0;        // フォーカス中の文節の背景
    public static final int PREVIEW_BACKGROUND = 0xFF404040;     // フリックのプレビューの背景
    public static final int PREVIEW_TEXT = 0xFFFFFFFF;           // フリックのプレビューの文字
}
