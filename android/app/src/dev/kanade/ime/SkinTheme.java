package dev.kanade.ime;

/**
 * キーボードのスキン定義。Android API を使わない。
 */
public final class SkinTheme {
    public final String name;
    public final boolean isLight;
    public final String bgDrawable;
    public final int keyboardBg;
    public final int keyBg;
    public final int keyPressedBg;
    public final int keyText;
    public final int keyBorder;
    public final int funcBg;
    public final int funcText;
    public final int accentBg;
    public final int accentText;
    public final int candidateBg;
    public final int candidateText;
    public final int positionText;
    public final int previewBg;
    public final int previewText;

    private SkinTheme(
            String name,
            boolean isLight,
            String bgDrawable,
            int keyboardBg,
            int keyBg,
            int keyPressedBg,
            int keyText,
            int keyBorder,
            int funcBg,
            int funcText,
            int accentBg,
            int accentText,
            int candidateBg,
            int candidateText,
            int positionText,
            int previewBg,
            int previewText) {
        this.name = name;
        this.isLight = isLight;
        this.bgDrawable = bgDrawable;
        this.keyboardBg = keyboardBg;
        this.keyBg = keyBg;
        this.keyPressedBg = keyPressedBg;
        this.keyText = keyText;
        this.keyBorder = keyBorder;
        this.funcBg = funcBg;
        this.funcText = funcText;
        this.accentBg = accentBg;
        this.accentText = accentText;
        this.candidateBg = candidateBg;
        this.candidateText = candidateText;
        this.positionText = positionText;
        this.previewBg = previewBg;
        this.previewText = previewText;
    }

    public static final SkinTheme[] ALL = {
        // 0: Kanade 藍
        new SkinTheme(
            "Kanade 藍", false, null,
            0xFF1B1E42, 0xFF292D5C, 0xFF3C4282, 0xFFF3F5FF, 0x1AFFFFFF,
            0xFF21254F, 0xFFBCC3EB,
            0xFF5860D8, 0xFFFFFFFF,
            0xFF252957, 0xFFE4E7FF, 0xFFAAB2DF,
            0xFF5860D8, 0xFFFFFFFF
        ),
        // 1: ミッドナイト・ダーク
        new SkinTheme(
            "ダーク", false, null,
            0xFF16181E, 0xFF262933, 0xFF3A3F4F, 0xFFF1F3F9, 0x14FFFFFF,
            0xFF1D2028, 0xFFA5ADC2,
            0xFF4C78FF, 0xFFFFFFFF,
            0xFF22252F, 0xFFDDE2F0, 0xFF9AA3B8,
            0xFF4C78FF, 0xFFFFFFFF
        ),
        // 2: クラシック・ライト
        new SkinTheme(
            "ライト", true, null,
            0xFFE4E8F0, 0xFFFFFFFF, 0xFFD2D9EC, 0xFF1C1F2B, 0x14000000,
            0xFFD3D9E6, 0xFF343B52,
            0xFF282A77, 0xFFFFFFFF,
            0xFFFFFFFF, 0xFF222638, 0xFF555E75,
            0xFF282A77, 0xFFFFFFFF
        ),
        // 3: 抹茶・和紙
        new SkinTheme(
            "抹茶", true, null,
            0xFFE7E4D8, 0xFFFDFCF7, 0xFFD5DEC9, 0xFF2A2D24, 0x223B5B43,
            0xFFD9D6C6, 0xFF454A3C,
            0xFF3B5B43, 0xFFFDFCF7,
            0xFFFDFCF7, 0xFF2E3328, 0xFF5D6352,
            0xFF3B5B43, 0xFFFFFFFF
        ),
        // 4: サイバー・ネオン
        new SkinTheme(
            "サイバー", false, null,
            0xFF0C0F16, 0xFF131824, 0xFF1B2F45, 0xFFE4F8FF, 0x4800D4FF,
            0xFF10141F, 0xFF7FD9EC,
            0xFF00B8E6, 0xFF06131A,
            0xFF131824, 0xFFB8EEFB, 0xFF66C2D9,
            0xFF00B8E6, 0xFF06131A
        ),
        // 5: 夕日（イラスト背景）
        new SkinTheme(
            "夕日", false, "skin_sunset",
            0xFF1B1626, 0x8F161022, 0x99FF8A50, 0xFFFFF7F0, 0x38FFD2AA,
            0xA8100C1C, 0xFFFFD6B8,
            0xE0EB6C42, 0xFFFFFFFF,
            0x9E161022, 0xFFFFF2E6, 0xFFFFD6B8,
            0xEBDC5C34, 0xFFFFFFFF
        ),
    };

    public static SkinTheme of(int index) {
        if (index < 0 || index >= ALL.length) {
            return ALL[0];
        }
        return ALL[index];
    }
}
