package dev.kanade.ime;

import java.util.ArrayList;
import java.util.List;

/**
 * 最近使った絵文字の履歴を管理する純粋ロジック。
 * Android の API は使わない(PC の Java で確かめる)。
 */
public final class EmojiHistory {
    public static final int MAX_SIZE = 28;
    private static final String DELIMITER = "\t";

    private EmojiHistory() {}

    /**
     * 絵文字を先頭に追加し、重複を取り除いて最大 MAX_SIZE 件に収めた新しいリストを返す。
     * null や空文字は無視して現在のリストのコピーを返す。
     */
    public static List<String> record(List<String> current, String emoji) {
        List<String> next = new ArrayList<>();
        if (emoji != null && !emoji.isEmpty()) {
            next.add(emoji);
        }
        if (current != null) {
            for (String item : current) {
                if (item == null || item.isEmpty()) {
                    continue;
                }
                if (item.equals(emoji)) {
                    continue;
                }
                if (next.size() >= MAX_SIZE) {
                    break;
                }
                next.add(item);
            }
        }
        return next;
    }

    /** SharedPreferences 保存用にタブ区切り文字列へ変換する。 */
    public static String serialize(List<String> list) {
        if (list == null || list.isEmpty()) {
            return "";
        }
        StringBuilder sb = new StringBuilder();
        int count = 0;
        for (String item : list) {
            if (item == null || item.isEmpty() || item.contains(DELIMITER)) {
                continue;
            }
            if (count >= MAX_SIZE) {
                break;
            }
            if (count > 0) {
                sb.append(DELIMITER);
            }
            sb.append(item);
            count++;
        }
        return sb.toString();
    }

    /** 保存文字列から履歴リストを復元する(重複除去・上限 MAX_SIZE)。 */
    public static List<String> deserialize(String saved) {
        List<String> result = new ArrayList<>();
        if (saved == null || saved.isEmpty()) {
            return result;
        }
        String[] parts = saved.split(DELIMITER, -1);
        for (String part : parts) {
            if (part.isEmpty() || result.contains(part)) {
                continue;
            }
            result.add(part);
            if (result.size() >= MAX_SIZE) {
                break;
            }
        }
        return result;
    }
}
