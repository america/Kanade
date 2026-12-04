package dev.kanade.ime;

/**
 * 画面の判定(パスワードの欄・モード・打ちかけの下線・文節の範囲)。
 * Android の API は使わない(PC の Java で確かめる)。
 */
public final class InputRules {
    public static final int IDLE = 0;        // 入力なし
    public static final int COMPOSING = 1;   // 入力中
    public static final int CANDIDATES = 2;  // 変換中

    // EditorInfo.inputType の定数(android.text.InputType)。Android の API は import しない。
    private static final int TYPE_MASK_CLASS = 0x0000000f;
    private static final int TYPE_MASK_VARIATION = 0x00000ff0;
    private static final int TYPE_CLASS_TEXT = 0x00000001;
    private static final int TYPE_CLASS_NUMBER = 0x00000002;
    private static final int TYPE_CLASS_PHONE = 0x00000003;
    private static final int TYPE_TEXT_VARIATION_EMAIL_ADDRESS = 0x00000020;
    private static final int TYPE_TEXT_VARIATION_WEB_EMAIL_ADDRESS = 0x000000d0;
    private static final int TYPE_TEXT_VARIATION_URI = 0x00000010;
    private static final int TYPE_TEXT_VARIATION_PASSWORD = 0x00000080;
    private static final int TYPE_TEXT_VARIATION_VISIBLE_PASSWORD = 0x00000090;
    private static final int TYPE_TEXT_VARIATION_WEB_PASSWORD = 0x000000e0;
    private static final int TYPE_NUMBER_VARIATION_PASSWORD = 0x00000010;
    // 秘匿の欄(IME_FLAG_NO_PERSONALIZED_LEARNING。API 26 から)。
    private static final int IME_FLAG_NO_PERSONALIZED_LEARNING = 0x01000000;

    private InputRules() {}

    // パスワードの欄か。欄の種類(TYPE_MASK_CLASS)と種別(TYPE_MASK_VARIATION)の両方を見る。
    // 種別だけだと、URL の欄と数字のパスワードが同じ値(16)になって区別できない。
    public static boolean isPassword(int inputType) {
        final int cls = inputType & TYPE_MASK_CLASS;
        final int variation = inputType & TYPE_MASK_VARIATION;
        if (cls == TYPE_CLASS_TEXT) {
            return variation == TYPE_TEXT_VARIATION_PASSWORD
                || variation == TYPE_TEXT_VARIATION_VISIBLE_PASSWORD
                || variation == TYPE_TEXT_VARIATION_WEB_PASSWORD;
        }
        if (cls == TYPE_CLASS_NUMBER) {
            return variation == TYPE_NUMBER_VARIATION_PASSWORD;
        }
        return false;
    }

    // パスワードの欄か、秘匿の欄(IME_FLAG_NO_PERSONALIZED_LEARNING)なら true。
    // サジェストを出さず、確定しても学習しない。
    public static boolean isSensitive(int inputType, int imeOptions) {
        if ((imeOptions & IME_FLAG_NO_PERSONALIZED_LEARNING) != 0) {
            return true;
        }
        return isPassword(inputType);
    }

    // 入力欄に合わせた最初のモード。数字・電話 → NUM、メール・URL・パスワード → EN、
    // それ以外(普通の欄) → KANA(呼び出し側が lastUserMode に差し替える)。
    // パスワード(数字のパスワード 0x12 を含む)は、数字の欄より優先して EN にする。
    // 旗(TYPE_*_FLAG_*)はマスクで落として比べる。
    public static int initialMode(int inputType) {
        if (isPassword(inputType)) {
            return KeyLayout.EN;
        }
        final int cls = inputType & TYPE_MASK_CLASS;
        final int variation = inputType & TYPE_MASK_VARIATION;
        if (cls == TYPE_CLASS_NUMBER || cls == TYPE_CLASS_PHONE) {
            return KeyLayout.NUM;
        }
        if (cls == TYPE_CLASS_TEXT) {
            if (variation == TYPE_TEXT_VARIATION_EMAIL_ADDRESS
                    || variation == TYPE_TEXT_VARIATION_WEB_EMAIL_ADDRESS
                    || variation == TYPE_TEXT_VARIATION_URI) {
                return KeyLayout.EN;
            }
        }
        return KeyLayout.KANA;
    }

    // segments が 1 件以上なら CANDIDATES、そうでなく preedit が空でなければ COMPOSING、ほかは IDLE。
    public static int modeOf(String[] segments, String preedit) {
        if (segments != null && segments.length > 0) {
            return CANDIDATES;
        }
        if (preedit != null && !preedit.isEmpty()) {
            return COMPOSING;
        }
        return IDLE;
    }

    // 打ちかけの下線(candidatesStart〜candidatesEnd)があり、選択がその外に出たら true。
    // candidatesStart < 0 は false。範囲の端は内側。
    public static boolean movedOutsideComposing(int newSelStart, int newSelEnd, int candidatesStart,
                                                int candidatesEnd) {
        if (candidatesStart < 0) {
            return false;
        }
        return newSelStart < candidatesStart || newSelEnd > candidatesEnd;
    }

    // 変換中の、選んでいる文節の範囲 {開始, 終わり}(Java の文字位置)。範囲外・null は null。
    public static int[] focusedRange(String[] segments, int focusedSegment) {
        if (segments == null || segments.length == 0) {
            return null;
        }
        if (focusedSegment < 0 || focusedSegment >= segments.length) {
            return null;
        }
        int start = 0;
        for (int i = 0; i < focusedSegment; i++) {
            start += segments[i] == null ? 0 : segments[i].length();
        }
        final int length = segments[focusedSegment] == null ? 0 : segments[focusedSegment].length();
        return new int[] {start, start + length};
    }
}
