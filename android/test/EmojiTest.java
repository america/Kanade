import dev.kanade.ime.EmojiCatalog;
import dev.kanade.ime.EmojiHistory;

import java.util.Arrays;
import java.util.Collections;
import java.util.List;

/**
 * EmojiCatalog と EmojiHistory の単体テスト(PC の Java で実行)。
 */
public final class EmojiTest {
    private static int passed = 0;
    private static int failed = 0;

    private static void check(String name, boolean cond) {
        if (cond) {
            passed++;
        } else {
            failed++;
            System.err.println("失敗: " + name);
        }
    }

    public static void main(String[] args) {
        // EmojiCatalog
        check("カテゴリ数は9", EmojiCatalog.categoryCount() == 9);
        check("列数は7", EmojiCatalog.COLUMNS == 7);
        for (int i = 0; i < EmojiCatalog.categoryCount(); i++) {
            check("タブアイコンが空でない: " + i, !EmojiCatalog.tabIcon(i).isEmpty());
        }
        check("範囲外タブアイコンは空", EmojiCatalog.tabIcon(-1).isEmpty() && EmojiCatalog.tabIcon(99).isEmpty());
        check("履歴カテゴリの静的配列は空", EmojiCatalog.emojisOf(EmojiCatalog.CATEGORY_RECENT).length == 0);
        for (int i = 1; i < EmojiCatalog.categoryCount(); i++) {
            String[] emojis = EmojiCatalog.emojisOf(i);
            check("カテゴリに絵文字がある: " + i, emojis.length >= 20);
        }
        check("範囲外カテゴリは空配列", EmojiCatalog.emojisOf(-1).length == 0 && EmojiCatalog.emojisOf(99).length == 0);

        // EmojiHistory.record
        List<String> h1 = EmojiHistory.record(Collections.emptyList(), "😀");
        check("空から1件追加", h1.equals(Arrays.asList("😀")));

        List<String> h2 = EmojiHistory.record(h1, "😂");
        check("先頭に追加される", h2.equals(Arrays.asList("😂", "😀")));

        List<String> h3 = EmojiHistory.record(h2, "😀");
        check("重複は先頭へ移動する", h3.equals(Arrays.asList("😀", "😂")));

        List<String> h4 = EmojiHistory.record(h3, "");
        check("空文字は無視される", h4.equals(h3));

        List<String> h5 = EmojiHistory.record(h3, null);
        check("nullは無視される", h5.equals(h3));

        List<String> full = Collections.emptyList();
        for (int i = 0; i < 40; i++) {
            full = EmojiHistory.record(full, "e" + i);
        }
        check("上限28件で切られる", full.size() == EmojiHistory.MAX_SIZE);
        check("最新が先頭", "e39".equals(full.get(0)));
        check("古いものが落ちる", "e12".equals(full.get(EmojiHistory.MAX_SIZE - 1)));

        // serialize / deserialize
        String saved = EmojiHistory.serialize(Arrays.asList("😀", "🎉", "🇯🇵"));
        List<String> restored = EmojiHistory.deserialize(saved);
        check("直列化と復元が一致", restored.equals(Arrays.asList("😀", "🎉", "🇯🇵")));
        check("空文字の復元は空リスト", EmojiHistory.deserialize("").isEmpty());
        check("nullの復元は空リスト", EmojiHistory.deserialize(null).isEmpty());
        check("重複を含む復元で重複排除", EmojiHistory.deserialize("😀\t😂\t😀").equals(Arrays.asList("😀", "😂")));

        System.out.println("EmojiTest: 合格 " + passed + " 件、失敗 " + failed + " 件");
        if (failed > 0) {
            System.exit(1);
        }
    }
}
