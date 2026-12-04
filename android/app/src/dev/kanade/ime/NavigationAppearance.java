package dev.kanade.ime;

/**
 * 下の帯(ナビゲーションバー)の印を、明るい背景で見える濃い色にするための判定。
 * Android の API は使わない(PC の Java で確かめる)。
 */
public final class NavigationAppearance {
    // API 26〜29: getDecorView().setSystemUiVisibility(SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR)。
    public static final int MODE_DECOR_VIEW = 0;
    // API 30 以上: getInsetsController().setSystemBarsAppearance(APPEARANCE_LIGHT_NAVIGATION_BARS, …)。
    public static final int MODE_CONTROLLER = 1;

    private NavigationAppearance() {}

    // sdk >= 30 なら insets controller、それ以外(26 未満を含む)は decor view。
    public static int modeFor(int sdk) {
        return sdk >= 30 ? MODE_CONTROLLER : MODE_DECOR_VIEW;
    }

    // setNavigationBarColor が効くか。API 35 以上は edge-to-edge が既定なので効かない。
    // 26 未満も、26〜34 と同じに扱う。
    public static boolean canTintBar(int sdk) {
        return sdk < 35;
    }
}
