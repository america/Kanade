package dev.kanade.ime;

/**
 * 右下のキー(4 行目の右端)のラベルと動作を、入力欄の指定(EditorInfo.imeOptions)から決める。
 * Android の API は使わない(定数は自前で持つ。PC の Java で確かめる)。
 */
public final class EditorAction {
    // android.view.inputmethod.EditorInfo の定数(Android の API は import しない)。
    private static final int IME_MASK_ACTION = 0x000000ff;
    private static final int IME_FLAG_NO_ENTER_ACTION = 0x40000000;
    private static final int IME_ACTION_GO = 2;
    private static final int IME_ACTION_SEARCH = 3;
    private static final int IME_ACTION_SEND = 4;
    private static final int IME_ACTION_NEXT = 5;
    private static final int IME_ACTION_DONE = 6;

    private EditorAction() {}

    // 入力欄の動作。既定(改行)なら -1。
    // 先に NO_ENTER_ACTION を見て、そうでなければ IME_MASK_ACTION で比べる(未使用の旗は落ちる)。
    private static int actionOf(int imeOptions) {
        if ((imeOptions & IME_FLAG_NO_ENTER_ACTION) != 0) {
            return -1;
        }
        final int action = imeOptions & IME_MASK_ACTION;
        switch (action) {
            case IME_ACTION_GO:
            case IME_ACTION_SEARCH:
            case IME_ACTION_SEND:
            case IME_ACTION_NEXT:
            case IME_ACTION_DONE:
                return action;
            default:
                return -1;
        }
    }

    // 右下のキーの表示。既定(確定/改行)なら null(呼び出し側は KeyLayout.gridLabel のまま)。
    public static String actionLabel(int imeOptions) {
        switch (actionOf(imeOptions)) {
            case IME_ACTION_SEARCH:
                return "検索";
            case IME_ACTION_SEND:
                return "送信";
            case IME_ACTION_GO:
                return "移動";
            case IME_ACTION_NEXT:
                return "次へ";
            case IME_ACTION_DONE:
                return "完了";
            default:
                return null;
        }
    }

    // 押したときの動作(EditorInfo の動作の値)。既定(改行)なら -1。
    public static int editorAction(int imeOptions) {
        return actionOf(imeOptions);
    }
}
