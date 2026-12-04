package dev.kanade.ime;

/** フリックのプレビューの大きさ(dp)。Android の API は使わない。 */
public final class PreviewMetrics {
    private PreviewMetrics() {}

    public static final int KEY_HEIGHT_DP = 64;  // キーの高さ
    public static final int CELL_DP = 36;        // プレビューの 1 マス(正方形)
    public static final int TOP_SPACE_DP = 24;   // 一番上の段の上の余白
}
