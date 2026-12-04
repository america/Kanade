package dev.kanade.ime;

/**
 * 押した座標と離した座標から、フリックの方向を決める。
 * Android の API は使わない(PC の Java で確かめる)。
 */
public final class FlickGesture {
    private FlickGesture() {}

    // 方向は KeyLayout.TAP(0)・LEFT(1)・UP(2)・RIGHT(3)・DOWN(4)。
    // 距離が threshold 未満ならタップ。それ以外は、より遠い軸の向き。
    // 同点(|dx| == |dy|)は左右を優先する。
    public static int direction(float downX, float downY, float upX, float upY, float threshold) {
        final float dx = upX - downX;
        final float dy = upY - downY;
        final double distance = Math.sqrt(dx * dx + dy * dy);
        if (distance < threshold) {
            return KeyLayout.TAP;
        }
        if (Math.abs(dx) >= Math.abs(dy)) {
            return dx < 0 ? KeyLayout.LEFT : KeyLayout.RIGHT;
        }
        return dy < 0 ? KeyLayout.UP : KeyLayout.DOWN;
    }
}
