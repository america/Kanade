package dev.kanade.ime;

// System.loadLibrary("kanade") のときに JNI_OnLoad が dev/kanade/ime/KanadeJni を
// RegisterNatives する(kanade_jni.cpp:452,471)。名前とシグネチャは kanade_jni.cpp:459-470 に合わせる。
public final class KanadeJni {
    static {
        System.loadLibrary("kanade");
    }

    private KanadeJni() {}

    public static native boolean nativeInitialize(String dictionaryPath, String userDataDir, String mozcDataDir);

    public static native String[] nativeConvert(String reading);

    public static native void nativeReset();

    public static native void nativeSetSensitive(boolean sensitive);

    public static native KanadeOutput nativeProcessKey(int keyKind, String text, int digit, boolean keypad);

    public static native KanadeOutput nativeSelectSuggestion(int index);

    // nativeProcessKey の第 1 引数 keyKind の値。include/KeyDispatch.h の enum class KeyKind の
    // 並び(0 始まり)と同じ。設計 4.4。
    public static final int KEY_LETTER = 0;      // Letter
    public static final int KEY_PUNCTUATION = 1; // Punctuation
    public static final int KEY_SPACE = 2;       // Space
    public static final int KEY_DOWN = 3;
    public static final int KEY_UP = 4;
    public static final int KEY_PAGEDOWN = 5;
    public static final int KEY_PAGEUP = 6;
    public static final int KEY_DIGIT = 7;       // Digit
    public static final int KEY_ENTER = 8;
    public static final int KEY_ESCAPE = 9;
    public static final int KEY_BACKSPACE = 10;  // Backspace
    public static final int KEY_LEFT = 11;       // Left
    public static final int KEY_RIGHT = 12;      // Right
    public static final int KEY_DELETE = 13;
    public static final int KEY_HOME = 14;
    public static final int KEY_END = 15;
    public static final int KEY_TAB = 16;
    public static final int KEY_SHIFTTAB = 17;
    public static final int KEY_SHIFTENTER = 18;
    public static final int KEY_SHIFTSPACE = 19;
    public static final int KEY_F7 = 20;         // F7(カタカナ一発変換)
    public static final int KEY_OTHER = 21;      // Other
}
