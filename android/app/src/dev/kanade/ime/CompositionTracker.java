package dev.kanade.ime;

/**
 * 欄が打ちかけを捨てたかを判定する。Android の API は使わない。UI スレッドだけが触る。
 */
public final class CompositionTracker {
    // 今の打ちかけについて、欄が candidatesStart >= 0 を通知したか。
    private boolean confirmed;

    // 結果を入力欄へ反映したとき。committed = 確定の文字列を送った。hasComposing = 打ちかけが空でない。
    public void applied(boolean committed, boolean hasComposing) {
        if (committed || !hasComposing) {
            confirmed = false;
        }
    }

    // onUpdateSelection の通知。欄が打ちかけを捨てたと判定したら true(1 回だけ)。
    public boolean onSelection(int candidatesStart) {
        if (candidatesStart >= 0) {
            confirmed = true;
            return false;
        }
        boolean dropped = confirmed;
        confirmed = false;
        return dropped;
    }

    // 欄が変わった、またはセッションを捨てた。
    public void reset() {
        confirmed = false;
    }
}
