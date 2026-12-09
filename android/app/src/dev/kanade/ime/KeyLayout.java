package dev.kanade.ime;

/**
 * かなの 12 キーの、5 方向の文字の表と、画面の 4 行 × 5 列の配置。
 * 英字のモードでは、同じ行番号の英字の表と、英字の画面を使う。
 * Android の API は使わない(PC の Java で確かめる)。設計 4.1・4.2・9.1。
 */
public final class KeyLayout {
    public static final int TAP = 0;    // 1 番目
    public static final int LEFT = 1;   // 2 番目
    public static final int UP = 2;     // 3 番目
    public static final int RIGHT = 3;  // 4 番目
    public static final int DOWN = 4;   // 5 番目

    // 入力のモード。かな・英字・数字。
    public static final int KANA = 0;
    public static final int EN = 1;
    public static final int NUM = 2;   // 数字のモード

    // 機能キーの役割。ラベルではなく画面の位置で決まる(英字の del・space・enter でも同じ)。
    public static final int FUNC_BACKSPACE = 0;
    public static final int FUNC_LEFT = 1;
    public static final int FUNC_RIGHT = 2;
    public static final int FUNC_SPACE = 3;
    public static final int FUNC_ENTER = 4;

    // 文字のキー 11 個(あ〜ら行・や行・わ行・句読点)の、5 方向の文字。無い方向は null。
    // 行の並び = 3.1 の中の 3 列を「左から右・上から下」に読んだ順(あ か さ / た な は / ま や ら / わ 、)。
    // 「小」キーは文字を出さない専用キーで、この表には無い(3.1)。KEYS の行番号と画面の位置の対応は:
    // 行 0〜2 = 1 行目(あ・か・さ)、3〜5 = 2 行目(た・な・は)、6〜8 = 3 行目(ま・や・ら)、
    // 9 = 4 行目の真ん中(わ)、10 = 4 行目の右(、)。4 行目の左は「小」キーで、KEYS に含まれない。
    private static final String[][] KEYS = {
        {"あ", "い", "う", "え", "お"},
        {"か", "き", "く", "け", "こ"},
        {"さ", "し", "す", "せ", "そ"},
        {"た", "ち", "つ", "て", "と"},
        {"な", "に", "ぬ", "ね", "の"},
        {"は", "ひ", "ふ", "へ", "ほ"},
        {"ま", "み", "む", "め", "も"},
        {"や", "「", "ゆ", "」", "よ"},
        {"ら", "り", "る", "れ", "ろ"},
        {"わ", "を", "ん", "ー", "〜"},
        {"、", "。", "？", "！", "…"},
    };

    // 英字の表。行番号は KEYS と同じ(0〜10 = あ・か・さ・た・な・は・ま・や・ら・わ・、)。
    // 並びは既存の方向定数と同じ「タップ・左・上・右・下」。無い方向は null。あ の位置は記号 @#/&_。
    private static final String[][] EN_KEYS = {
        {"@", "#", "/", "&", "_"},
        {"a", "b", "c", null, null},
        {"d", "e", "f", null, null},
        {"g", "h", "i", null, null},
        {"j", "k", "l", null, null},
        {"m", "n", "o", null, null},
        {"p", "q", "r", "s", null},
        {"t", "u", "v", null, null},
        {"w", "x", "y", "z", null},
        {"'", "-", null, null, null},
        {".", ",", "?", "!", null},
    };

    // 数字と記号の表。行番号は KEYS/EN_KEYS と同じ(0〜10 = あ・か・さ・た・な・は・ま・や・ら・わ・、)。
    // 並びはタップ・左・上・右・下。無い方向は null(や・ら・わはタップだけ)。
    private static final String[][] NUM_KEYS = {
        {"1", "@", "#", "/", "_"},
        {"2", "\"", "$", "¥", "\\"},
        {"3", "%", "&", "*", "+"},
        {"4", "=", "<", ">", "^"},
        {"5", "[", "]", "{", "}"},
        {"6", "(", ")", ":", ";"},
        {"7", "|", "~", "`", "'"},
        {"8", null, null, null, null},
        {"9", null, null, null, null},
        {"0", null, null, null, null},
        {".", ",", "-", "?", "!"},
    };

    // 画面の 4 行 × 5 列。空きは ""。左の列の空きは何も出さない(3.1)。
    // 左下(4 行 0 列)は、かなと英字を切り替えるキー(4.2)。
    // 3 行目 0 列(まの行の左)は、数字のモードへ切り替えるキー「123」。
    private static final String[][] GRID = {
        {"", "あ", "か", "さ", "削除"},
        {"←", "た", "な", "は", "→"},
        {"123", "ま", "や", "ら", "空白\n変換"},
        {"ABC", "゛゜小", "わ", "、", "確定\n改行"},
    };

    // 英字のモードの画面。文字キーの位置はかなと同じで、表示だけが英字になる(4.2)。
    // 3 行目 0 列は、数字のモードへ切り替えるキー「123」。
    private static final String[][] GRID_EN = {
        {"", "@#/&_", "abc", "def", "del"},
        {"←", "ghi", "jkl", "mno", "→"},
        {"123", "pqrs", "tuv", "wxyz", "space"},
        {"かな", "a⇄A", "'-", ".,?!", "enter"},
    };

    // 数字のモードの画面。1 行目にタップの字、2 行目にフリックの記号を並べる。
    // 3 行目 0 列は「ABC」(数字では英字へ)、4 行目 0 列は「かな」(数字ではかなへ)、
    // 4 行目 1 列(小の位置)は空き。機能キーのラベルは英字と同じ。
    private static final String[][] GRID_NUM = {
        {"", "1\n@ # / _", "2\n\" $ ¥ \\", "3\n% & * +", "del"},
        {"←", "4\n= < > ^", "5\n[ ] { }", "6\n( ) : ;", "→"},
        {"ABC", "7\n| ~ ` '", "8", "9", "space"},
        {"かな", "", "0", ".\n, - ? !", "enter"},
    };

    // GRID の位置が文字のキーなら KEYS の行番号。それ以外は -1。両モードで同じ。
    private static final int[][] KEY_INDEX = {
        {-1, 0, 1, 2, -1},
        {-1, 3, 4, 5, -1},
        {-1, 6, 7, 8, -1},
        {-1, -1, 9, 10, -1},
    };

    private KeyLayout() {}

    // モードの表を選ぶ(3 分岐)。未知のモードはかな。
    private static String[][] table(int mode) {
        switch (mode) {
            case EN: return EN_KEYS;
            case NUM: return NUM_KEYS;
            default: return KEYS;   // KANA
        }
    }

    private static String[][] gridOf(int mode) {
        switch (mode) {
            case EN: return GRID_EN;
            case NUM: return GRID_NUM;
            default: return GRID;   // KANA
        }
    }

    // モードの表から、キーの方向の文字を引く。範囲外は null。
    public static String charAt(int mode, int key, int direction) {
        String[][] keys = table(mode);
        if (key < 0 || key >= keys.length) {
            return null;
        }
        if (direction < 0 || direction >= keys[key].length) {
            return null;
        }
        return keys[key][direction];
    }

    // 、。？！…「」 なら true。
    public static boolean isPunctuation(String ch) {
        if (ch == null) {
            return false;
        }
        switch (ch) {
            case "、":
            case "。":
            case "？":
            case "！":
            case "…":
            case "「":
            case "」":
                return true;
            default:
                return false;
        }
    }

    // モードの画面の 4 行 × 5 列。範囲外は null。
    public static String gridLabel(int mode, int row, int col) {
        String[][] grid = gridOf(mode);
        if (row < 0 || row >= grid.length || col < 0 || col >= grid[row].length) {
            return null;
        }
        return grid[row][col];
    }

    // その位置が文字のキーなら KEYS の行番号(0〜10)。それ以外は -1。
    public static int keyIndexAt(int row, int col) {
        if (row < 0 || row >= KEY_INDEX.length || col < 0 || col >= KEY_INDEX[row].length) {
            return -1;
        }
        return KEY_INDEX[row][col];
    }

    // 機能キーの役割を位置で返す。5 か所だけ FUNC_*、それ以外は -1(4.3)。
    public static int functionKeyKind(int row, int col) {
        if (row == 0 && col == 4) {
            return FUNC_BACKSPACE;
        }
        if (row == 1 && col == 0) {
            return FUNC_LEFT;
        }
        if (row == 1 && col == 4) {
            return FUNC_RIGHT;
        }
        if (row == 2 && col == 4) {
            return FUNC_SPACE;
        }
        if (row == 3 && col == 4) {
            return FUNC_ENTER;
        }
        return -1;
    }

    // かなと英字を切り替えるキーの位置(4 行 0 列)。
    public static boolean isModeSwitchKey(int row, int col) {
        return row == 3 && col == 0;
    }

    // 数字の切り替えキーの位置(3 行 0 列)。かな⇄英字の切り替え(4 行 0 列)とは別。
    public static boolean isNumberSwitchKey(int row, int col) {
        return row == 2 && col == 0;
    }

    // 小文字と大文字を切り替えるキーの位置(4 行 1 列。かなでは「小」)。
    public static boolean isCaseKey(int row, int col) {
        return row == 3 && col == 1;
    }
}
