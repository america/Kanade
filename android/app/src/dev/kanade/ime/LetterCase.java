package dev.kanade.ime;

/**
 * 英字の大文字と小文字の切り替え。Android の API は使わない(PC の Java で確かめる)。
 */
public final class LetterCase {
    private LetterCase() {}

    // 直前の 1 文字(欄から返る 0〜1 文字)を、大文字/小文字を逆にした 1 文字で返す。
    // null・空・2 文字以上・英字(A-Z, a-z)でないときは null(何もしない)。
    public static String toggleChar(String beforeCursor) {
        if (beforeCursor == null || beforeCursor.length() != 1) {
            return null;
        }
        char ch = beforeCursor.charAt(0);
        if (ch >= 'a' && ch <= 'z') {
            return String.valueOf((char) (ch - 'a' + 'A'));
        }
        if (ch >= 'A' && ch <= 'Z') {
            return String.valueOf((char) (ch - 'A' + 'a'));
        }
        return null;
    }
}
