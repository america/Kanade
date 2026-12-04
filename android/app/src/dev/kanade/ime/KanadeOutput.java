package dev.kanade.ime;

// NewKanadeOutput(kanade_jni.cpp)が GetFieldID で書く項目。名前と型を合わせる。
// 引数なしコンストラクタ(public な既定)と、public なフィールドが要る。
public final class KanadeOutput {
    public boolean consumed;
    public String committed;
    public String preedit;
    public int cursorByte;
    public String[] segments;
    public int focusedSegment;
    public String[] candidates;
    public int selectedIndex;
    public int totalCandidates;
    public String positionText;
    public String[] suggestions;
}
