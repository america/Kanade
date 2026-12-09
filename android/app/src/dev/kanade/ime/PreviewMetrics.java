package dev.kanade.ime;

/** フリックのプレビューの大きさ(dp)。Android の API は使わない。 */
public final class PreviewMetrics {
    private PreviewMetrics() {}

    public static final int KEY_HEIGHT_DP = 64;  // キーの高さ
    public static final int CELL_DP = 36;        // プレビューの 1 マス(正方形)
    public static final int TOP_SPACE_DP = 24;   // 一番上の段の上の余白

    /**
     * プレビューの左上座標が親の範囲 [0, limit - size] に収まるようクランプする。
     * 最下段のキーで下フリック文字(「〜」「…」)が切れるのを防ぐ。
     */
    public static float clampOrigin(float center, float size, float limit) {
        float raw = center - size / 2f;
        float max = Math.max(0f, limit - size);
        if (raw < 0f) {
            return 0f;
        }
        if (raw > max) {
            return max;
        }
        return raw;
    }
}
