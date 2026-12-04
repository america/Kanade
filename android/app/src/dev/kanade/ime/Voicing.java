package dev.kanade.ime;

/**
 * 濁点・半濁点・小文字の切り替え。回り方は Mozc の notouch-hiragana.tsv の「*」行と同じ。
 * Android の API は使わない(PC の Java で確かめる)。
 */
public final class Voicing {
    private Voicing() {}

    // 1 文字 → 次の文字。切り替えられない文字は null。
    public static String next(String ch) {
        if (ch == null) {
            return null;
        }
        switch (ch) {
            // あ行
            case "あ": return "ぁ";
            case "ぁ": return "あ";
            case "い": return "ぃ";
            case "ぃ": return "い";
            case "う": return "ぅ";
            case "ぅ": return "ゔ";
            case "ゔ": return "う";
            case "え": return "ぇ";
            case "ぇ": return "え";
            case "お": return "ぉ";
            case "ぉ": return "お";
            // か行
            case "か": return "が";
            case "が": return "か";
            case "き": return "ぎ";
            case "ぎ": return "き";
            case "く": return "ぐ";
            case "ぐ": return "く";
            case "け": return "げ";
            case "げ": return "け";
            case "こ": return "ご";
            case "ご": return "こ";
            // さ行
            case "さ": return "ざ";
            case "ざ": return "さ";
            case "し": return "じ";
            case "じ": return "し";
            case "す": return "ず";
            case "ず": return "す";
            case "せ": return "ぜ";
            case "ぜ": return "せ";
            case "そ": return "ぞ";
            case "ぞ": return "そ";
            // た行(ち→ぢ→ち、つ→っ→づ→つ を含む)
            case "た": return "だ";
            case "だ": return "た";
            case "ち": return "ぢ";
            case "ぢ": return "ち";
            case "つ": return "っ";
            case "っ": return "づ";
            case "づ": return "つ";
            case "て": return "で";
            case "で": return "て";
            case "と": return "ど";
            case "ど": return "と";
            // は行
            case "は": return "ば";
            case "ば": return "ぱ";
            case "ぱ": return "は";
            case "ひ": return "び";
            case "び": return "ぴ";
            case "ぴ": return "ひ";
            case "ふ": return "ぶ";
            case "ぶ": return "ぷ";
            case "ぷ": return "ふ";
            case "へ": return "べ";
            case "べ": return "ぺ";
            case "ぺ": return "へ";
            case "ほ": return "ぼ";
            case "ぼ": return "ぽ";
            case "ぽ": return "ほ";
            // や行
            case "や": return "ゃ";
            case "ゃ": return "や";
            case "ゆ": return "ゅ";
            case "ゅ": return "ゆ";
            case "よ": return "ょ";
            case "ょ": return "よ";
            // わ行
            case "わ": return "ゎ";
            case "ゎ": return "わ";
            default:
                return null;
        }
    }

    // preedit(UTF-16)と cursorByte(UTF-8 のバイト位置)から、カーソル直前の文字を切り替えた
    // 次の文字を返す。この画面が送る文字はすべて 3 バイトのかな・句読点なので、文字位置 =
    // cursorByte / 3 で UTF-16 の添字に直す。先頭・範囲外・切り替えられない文字のときは null。
    public static String nextCharBeforeCursor(String preedit, int cursorByte) {
        if (preedit == null || cursorByte <= 0) {
            return null;
        }
        if (cursorByte > preedit.length() * 3) {
            return null;
        }
        final int index = cursorByte / 3;
        if (index <= 0 || index > preedit.length()) {
            return null;
        }
        return next(preedit.substring(index - 1, index));
    }
}
