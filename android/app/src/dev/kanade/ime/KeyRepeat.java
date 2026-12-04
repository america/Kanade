package dev.kanade.ime;

/**
 * 削除・←・→ の押し続けの繰り返しの間隔。Android の API は使わない(PC の Java で確かめる)。
 */
public final class KeyRepeat {
    private KeyRepeat() {}

    // 押した直後の 1 回の動作から、最初の繰り返しまでの待ち(ミリ秒)。
    public static final long INITIAL_DELAY_MS = 500;
    // 2 回目以降の繰り返しの間隔(ミリ秒)。
    public static final long REPEAT_INTERVAL_MS = 100;

    // repeatCount 回目の繰り返し(0 始まり。押した直後の 1 回は含まない)のあと、
    // 次に動くまでの待ち(ミリ秒)を返す。0 回目は INITIAL_DELAY_MS、それ以降は REPEAT_INTERVAL_MS。
    public static long delayBeforeNext(int repeatCount) {
        return repeatCount == 0 ? INITIAL_DELAY_MS : REPEAT_INTERVAL_MS;
    }
}
