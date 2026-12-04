package dev.kanade.ime;

import android.app.Dialog;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.StateListDrawable;
import android.inputmethodservice.InputMethodService;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.BackgroundColorSpan;
import android.text.style.UnderlineSpan;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

/**
 * かなの 12 キーのフリック入力の画面。打ったかなを C++ のセッションへ nativeProcessKey で送り、
 * KanadeOutput を setComposingText / commitText で入力欄へ反映する。
 */
public class KanadeIme extends InputMethodService {
    private static final String TAG = "KanadeIme";

    // 1 ページの候補の数(CandidatePager.h)。
    private static final int PAGE_SIZE = 9;
    // 押し続けの繰り返しをしていないとき。
    private static final int NO_REPEAT_KEY = -1;

    private enum State { LOADING, READY, FAILED }

    private volatile State state = State.LOADING;
    // 今の欄がパスワード・秘匿の欄か。
    private volatile boolean fieldSensitive;
    // 欄の切り替えの世代。反映が遅れた結果を捨てるために使う。
    private volatile int fieldGeneration;
    // 今の欄の指定(EditorInfo.imeOptions)。右下のキーに使う。
    private volatile int imeOptions;

    private HandlerThread engineThread;
    private Handler engineHandler;  // エンジン用の単一スレッド
    private Handler uiHandler;      // メインスレッド

    // エンジンのスレッドだけが読み書きする。
    private int engineMode = InputRules.IDLE;
    private KanadeOutput lastOutput;

    // 画面(UI スレッドだけが触る)。
    private LinearLayout candidatePanel;
    private TextView positionView;
    private HorizontalScrollView candidateScroll;
    private LinearLayout candidateRow;
    // サジェストの帯(入力中だけ出す。変換の候補の帯とは別)。
    private LinearLayout suggestPanel;
    // キーの 4 行を入れる入れ物。モードを切り替えるときは、ここの中身だけを入れ替える。
    private LinearLayout keyRows;

    // 今の入力モード(かな/英字/数字)。UI スレッドだけが触る。欄の中では保つ。
    private int inputMode = KeyLayout.KANA;
    // 最後に利用者が自分で選んだモード。普通の欄に入ったときの最初のモード。
    private int lastUserMode = KeyLayout.KANA;
    // 今の欄が、数字・電話・メール・URL・パスワードのように、最初のモードを強制する欄か。
    private boolean fieldForcesMode;
    // 前の欄の最初のモード。始め直しのときに、欄の種類が変わったかを見る。
    private int fieldInitialMode = KeyLayout.KANA;

    // フリックのプレビュー(十字の 3 × 3 マス。UI スレッドだけが触る)。
    private LinearLayout flickPreview;
    private TextView[][] previewCells;

    // 押し続けの繰り返し(UI スレッドだけが触る)。
    private int repeatKeyKind = NO_REPEAT_KEY;
    private int repeatCount;

    // 欄が打ちかけを捨てたかの判定(UI スレッドだけが触る)。
    private final CompositionTracker compositionTracker = new CompositionTracker();

    private final Runnable repeatTick = new Runnable() {
        @Override
        public void run() {
            if (repeatKeyKind == NO_REPEAT_KEY) {
                return;
            }
            onFunctionKey(repeatKeyKind);
            repeatCount++;
            uiHandler.postDelayed(this, KeyRepeat.delayBeforeNext(repeatCount));
        }
    };

    @Override
    public void onCreate() {
        super.onCreate();
        uiHandler = new Handler(Looper.getMainLooper());
        engineThread = new HandlerThread("kanade-engine");
        engineThread.start();
        engineHandler = new Handler(engineThread.getLooper());
        Thread thread = new Thread(this::initialize, "kanade-init");
        thread.start();
    }

    private void initialize() {
        try {
            File filesDir = getFilesDir();
            File dictDir = new File(filesDir, "dict");
            String version = readAssetText(DictionaryInstaller.VERSION_FILE);
            DictionaryInstaller.install(dictDir, version, getAssets()::open);

            System.loadLibrary("kanade");
            boolean ok = KanadeJni.nativeInitialize(
                new File(dictDir, DictionaryInstaller.SKK).getAbsolutePath(),
                filesDir.getAbsolutePath(),
                dictDir.getAbsolutePath());
            if (!ok) {
                throw new IllegalStateException("nativeInitialize が false を返した");
            }
            state = State.READY;
        } catch (Throwable t) {
            Log.e(TAG, "辞書を読み込めない", t);
            state = State.FAILED;
        }
        uiHandler.post(this::refreshKeyboard);
    }

    private String readAssetText(String name) throws IOException {
        try (InputStream in = getAssets().open(name)) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buffer = new byte[8192];
            int n;
            while ((n = in.read(buffer)) >= 0) {
                out.write(buffer, 0, n);
            }
            return new String(out.toByteArray(), StandardCharsets.UTF_8);
        }
    }

    @Override
    public View onCreateInputView() {
        applyNavigationAppearance();
        return buildKeyboard();
    }

    // 下の帯(ナビゲーションバー)の印を、明るい背景で見える濃い色にする。
    // InputMethodService.getWindow() は Dialog(SoftInputWindow)を返す。その Window を触る。
    // null のことがあるので、触る前に検査する。
    private void applyNavigationAppearance() {
        Dialog dialog = getWindow();
        if (dialog == null) {
            return;
        }
        Window window = dialog.getWindow();
        if (window == null) {
            return;
        }
        final int sdk = Build.VERSION.SDK_INT;
        if (NavigationAppearance.modeFor(sdk) == NavigationAppearance.MODE_CONTROLLER) {
            WindowInsetsController controller = window.getInsetsController();
            if (controller != null) {
                controller.setSystemBarsAppearance(
                    WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS,
                    WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS);
            }
        } else {
            window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR);
        }
        if (NavigationAppearance.canTintBar(sdk)) {
            window.setNavigationBarColor(KeyColors.KEYBOARD_BACKGROUND);
        }
    }

    private View messageView(String text) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setGravity(Gravity.CENTER);
        view.setBackgroundColor(KeyColors.KEYBOARD_BACKGROUND);
        view.setTextColor(KeyColors.KEY_TEXT);
        return view;
    }

    // ---- 画面の組み立て ----

    private View buildKeyboard() {
        // フリックのプレビューをキーの上に重ねるため、root は FrameLayout。
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(KeyColors.KEYBOARD_BACKGROUND);
        root.setClipChildren(false);

        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);

        // 一番上の段のキーでもプレビューの「上」のマスが収まるよう、上端に余白を置く。
        View topSpace = new View(this);
        column.addView(topSpace, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, dp(PreviewMetrics.TOP_SPACE_DP)));

        // 候補の一覧(変換中だけ出す。キーの上に横一列)。
        candidatePanel = new LinearLayout(this);
        candidatePanel.setOrientation(LinearLayout.VERTICAL);
        candidatePanel.setVisibility(View.GONE);
        positionView = new TextView(this);
        positionView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        positionView.setGravity(Gravity.CENTER_VERTICAL);
        positionView.setPadding(dp(8), 0, dp(8), 0);
        positionView.setTextColor(KeyColors.POSITION_TEXT);
        candidatePanel.addView(positionView, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        candidateScroll = new HorizontalScrollView(this);
        candidateScroll.setHorizontalScrollBarEnabled(false);
        candidateRow = new LinearLayout(this);
        candidateRow.setOrientation(LinearLayout.HORIZONTAL);
        candidateRow.setPadding(dp(4), 0, dp(4), 0);
        candidateScroll.addView(candidateRow, new HorizontalScrollView.LayoutParams(
            LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        candidatePanel.addView(candidateScroll, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        column.addView(candidatePanel, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        // サジェストの帯(入力中だけ出す。変換の候補の帯とは別の帯)。
        suggestPanel = new LinearLayout(this);
        suggestPanel.setOrientation(LinearLayout.HORIZONTAL);
        suggestPanel.setPadding(dp(4), dp(2), dp(4), dp(2));
        suggestPanel.setVisibility(View.GONE);
        column.addView(suggestPanel, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        keyRows = new LinearLayout(this);
        keyRows.setOrientation(LinearLayout.VERTICAL);
        column.addView(keyRows, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        // 読み込み中・失敗の間は、キー行の場所にそのメッセージを出す。
        fillKeyRowsOrMessage();

        root.addView(column, new FrameLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        // プレビューは最後に足す(FrameLayout は後から足した子を上に描く)。
        flickPreview = buildFlickPreview();
        flickPreview.setVisibility(View.GONE);
        final int previewSize = dp(PreviewMetrics.CELL_DP) * 3;
        root.addView(flickPreview, new FrameLayout.LayoutParams(
            previewSize, previewSize));

        // 画面の下の帯(ナビゲーションバー)と重ならないように、インセットぶん下に余白を足す。
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            int bottom;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                bottom = insets.getInsets(WindowInsets.Type.systemBars()).bottom;
            } else {
                bottom = insets.getSystemWindowInsetBottom();
            }
            view.setPadding(view.getPaddingLeft(), view.getPaddingTop(),
                view.getPaddingRight(), bottom);
            return insets;
        });
        return root;
    }

    // キーの 4 行を作る。inputMode に合わせた表示と配線にする。
    // state が READY のときだけ並べる。読み込み中と失敗の間は、メッセージのままにする。
    private void fillKeyRowsOrMessage() {
        if (keyRows == null) {
            return;
        }
        keyRows.removeAllViews();
        final State current = state;
        if (current == State.LOADING) {
            keyRows.addView(messageView("辞書を読み込み中"), new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
            return;
        }
        if (current == State.FAILED) {
            keyRows.addView(messageView("辞書を読み込めない"), new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
            return;
        }
        fillKeyRows();
    }

    private void fillKeyRows() {
        final int keyHeight = dp(PreviewMetrics.KEY_HEIGHT_DP);
        for (int row = 0; row < 4; row++) {
            LinearLayout rowLayout = new LinearLayout(this);
            rowLayout.setOrientation(LinearLayout.HORIZONTAL);
            for (int col = 0; col < 5; col++) {
                String label = KeyLayout.gridLabel(inputMode, row, col);
                // 右下のキーは、入力欄の指定(EditorInfo.imeOptions)に合わせて表示を変える。
                if (KeyLayout.functionKeyKind(row, col) == KeyLayout.FUNC_ENTER) {
                    String actionLabel = EditorAction.actionLabel(imeOptions);
                    if (actionLabel != null) {
                        label = actionLabel;
                    }
                }
                int keyIndex = KeyLayout.keyIndexAt(row, col);
                View cell;
                if (KeyLayout.isModeSwitchKey(row, col)) {
                    // かなと英字の切り替えキー。機能キーより先に判定する。
                    Button button = keyButton(label, 14);
                    onClickWithHaptic(button, this::onModeSwitchKey);
                    cell = button;
                } else if (KeyLayout.isNumberSwitchKey(row, col)) {
                    // 数字の切り替えキー(3 行目の左端)。
                    Button button = keyButton(label, 14);
                    onClickWithHaptic(button, this::onNumberSwitchKey);
                    cell = button;
                } else if (label == null || label.isEmpty()) {
                    // 空きは、何も表示せず、押しても何も起きない。英字の「あ」の位置も空き。
                    // 数字のモードの「小」の位置も空き。isCaseKey より先に見る。
                    cell = new View(this);
                } else if (KeyLayout.isCaseKey(row, col)) {
                    // かなでは「゛゜小」(濁点・半濁点・小文字)、英字では「a⇄A」(大小の切り替え)。
                    Button button = keyButton(label, 16);
                    if (inputMode == KeyLayout.EN) {
                        onClickWithHaptic(button, this::onCaseToggle);
                    } else {
                        onClickWithHaptic(button, this::onVoicingKey);
                    }
                    cell = button;
                } else if (keyIndex >= 0) {
                    cell = makeCharacterButton(keyIndex, label);
                } else {
                    final int keyKind = nativeKeyFor(KeyLayout.functionKeyKind(row, col));
                    if (keyKind < 0) {
                        cell = new View(this);
                    } else {
                        Button button = keyButton(label, 14);
                        if (isRepeatKey(keyKind)) {
                            // 削除・←・→ は押している間繰り返す。
                            button.setOnTouchListener((view, event) -> {
                                switch (event.getActionMasked()) {
                                    case MotionEvent.ACTION_DOWN:
                                        view.setPressed(true);
                                        view.performHapticFeedback(
                                            HapticFeedbackConstants.KEYBOARD_TAP);
                                        onFunctionKey(keyKind);
                                        startRepeat(keyKind);
                                        return true;
                                    case MotionEvent.ACTION_UP:
                                    case MotionEvent.ACTION_CANCEL:
                                        view.setPressed(false);
                                        stopRepeat();
                                        return true;
                                    default:
                                        return true;
                                }
                            });
                        } else {
                            // 空白(変換)と確定(改行)は 1 回だけ。
                            onClickWithHaptic(button, () -> onFunctionKey(keyKind));
                        }
                        cell = button;
                    }
                }
                rowLayout.addView(cell, new LinearLayout.LayoutParams(0, keyHeight, 1f));
            }
            keyRows.addView(rowLayout, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, keyHeight));
        }
    }

    // クリックで動くキーの触覚。押したときに返す。文字のキーは ACTION_DOWN で返す。
    private void onClickWithHaptic(View view, Runnable action) {
        view.setOnClickListener(v -> {
            v.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
            action.run();
        });
    }

    // inputMode に合わせて、キーの 4 行だけを入れ替える(root は作り直さない)。
    private void refreshKeyboard() {
        stopRepeat();
        hideFlickPreview();
        fillKeyRowsOrMessage();
    }

    // フリックのプレビュー(十字の 3 × 3 マス。文字の無い方向は空ける)。
    private LinearLayout buildFlickPreview() {
        LinearLayout preview = new LinearLayout(this);
        preview.setOrientation(LinearLayout.VERTICAL);
        previewCells = new TextView[3][3];
        final int cellSize = dp(PreviewMetrics.CELL_DP);
        for (int row = 0; row < 3; row++) {
            LinearLayout line = new LinearLayout(this);
            line.setOrientation(LinearLayout.HORIZONTAL);
            for (int col = 0; col < 3; col++) {
                TextView cell = new TextView(this);
                cell.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
                cell.setGravity(Gravity.CENTER);
                cell.setTextColor(KeyColors.PREVIEW_TEXT);
                line.addView(cell, new LinearLayout.LayoutParams(cellSize, cellSize));
                previewCells[row][col] = cell;
            }
            preview.addView(line, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        }
        return preview;
    }

    // 指を置いている間、押したキーの中央と上下左右の文字を出す。
    private void showFlickPreview(int keyIndex, View key) {
        if (flickPreview == null || previewCells == null) {
            return;
        }
        setPreviewCell(0, 1, KeyLayout.charAt(inputMode, keyIndex, KeyLayout.UP));
        setPreviewCell(1, 0, KeyLayout.charAt(inputMode, keyIndex, KeyLayout.LEFT));
        setPreviewCell(1, 1, KeyLayout.charAt(inputMode, keyIndex, KeyLayout.TAP));
        setPreviewCell(1, 2, KeyLayout.charAt(inputMode, keyIndex, KeyLayout.RIGHT));
        setPreviewCell(2, 1, KeyLayout.charAt(inputMode, keyIndex, KeyLayout.DOWN));

        View parent = flickPreview.getParent() instanceof View ? (View) flickPreview.getParent() : null;
        if (parent == null) {
            return;
        }
        int[] parentLocation = new int[2];
        int[] keyLocation = new int[2];
        parent.getLocationOnScreen(parentLocation);
        key.getLocationOnScreen(keyLocation);
        final float centerX = keyLocation[0] - parentLocation[0] + key.getWidth() / 2f;
        final float centerY = keyLocation[1] - parentLocation[1] + key.getHeight() / 2f;
        final float size = dp(PreviewMetrics.CELL_DP) * 3;
        flickPreview.setX(centerX - size / 2f);
        flickPreview.setY(centerY - size / 2f);
        flickPreview.setVisibility(View.VISIBLE);
        flickPreview.bringToFront();
    }

    private void setPreviewCell(int row, int col, String text) {
        TextView cell = previewCells[row][col];
        if (text == null || text.isEmpty()) {
            cell.setText("");
            cell.setBackground(null);
            return;
        }
        cell.setText(text);
        cell.setBackgroundColor(KeyColors.PREVIEW_BACKGROUND);
    }

    private void hideFlickPreview() {
        if (flickPreview != null) {
            flickPreview.setVisibility(View.GONE);
        }
    }

    // 押している間繰り返すのは、削除・←・→ の 3 キーだけ。
    private boolean isRepeatKey(int keyKind) {
        return keyKind == KanadeJni.KEY_BACKSPACE
            || keyKind == KanadeJni.KEY_LEFT
            || keyKind == KanadeJni.KEY_RIGHT;
    }

    private void startRepeat(int keyKind) {
        stopRepeat();
        repeatKeyKind = keyKind;
        repeatCount = 0;
        uiHandler.postDelayed(repeatTick, KeyRepeat.delayBeforeNext(repeatCount));
    }

    private void stopRepeat() {
        uiHandler.removeCallbacks(repeatTick);
        repeatKeyKind = NO_REPEAT_KEY;
        repeatCount = 0;
    }

    private Button keyButton(String label, float textSize) {
        Button button = new Button(this);
        button.setText(label);
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, textSize);
        button.setTextColor(KeyColors.KEY_TEXT);
        button.setAllCaps(false);
        button.setSingleLine(false);
        button.setPadding(0, 0, 0, 0);
        button.setMinimumWidth(0);
        button.setMinimumHeight(0);
        // 押した顔(押している間の背景)を残すため、単色ではなく状態ごとの背景にする。
        StateListDrawable background = new StateListDrawable();
        background.addState(new int[] {android.R.attr.state_pressed},
            new ColorDrawable(KeyColors.KEY_BACKGROUND_PRESSED));
        background.addState(new int[] {}, new ColorDrawable(KeyColors.KEY_BACKGROUND));
        button.setBackground(background);
        return button;
    }

    private Button makeCharacterButton(final int keyIndex, String label) {
        Button button = keyButton(label, 20);
        final float[] downX = new float[1];
        final float[] downY = new float[1];
        final int threshold = dp(20);  // フリックと判定する距離
        button.setOnTouchListener((view, event) -> {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    downX[0] = event.getX();
                    downY[0] = event.getY();
                    view.setPressed(true);
                    view.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    showFlickPreview(keyIndex, view);
                    return true;
                case MotionEvent.ACTION_UP:
                    view.setPressed(false);
                    hideFlickPreview();
                    int direction = FlickGesture.direction(
                        downX[0], downY[0], event.getX(), event.getY(), threshold);
                    onCharacterKey(keyIndex, direction);
                    return true;
                case MotionEvent.ACTION_CANCEL:
                    view.setPressed(false);
                    hideFlickPreview();
                    return true;
                default:
                    return true;
            }
        });
        return button;
    }

    // 画面の位置で決まる機能キーの役割(KeyLayout.FUNC_*)を、KanadeJni の KEY_* に写す。
    private static int nativeKeyFor(int func) {
        switch (func) {
            case KeyLayout.FUNC_BACKSPACE:
                return KanadeJni.KEY_BACKSPACE;
            case KeyLayout.FUNC_LEFT:
                return KanadeJni.KEY_LEFT;
            case KeyLayout.FUNC_RIGHT:
                return KanadeJni.KEY_RIGHT;
            case KeyLayout.FUNC_SPACE:
                return KanadeJni.KEY_SPACE;
            case KeyLayout.FUNC_ENTER:
                return KanadeJni.KEY_ENTER;
            default:
                return -1;
        }
    }

    // ---- キーの処理(UI スレッド → エンジンの単一スレッド) ----

    private void onCharacterKey(int keyIndex, int direction) {
        if (inputMode == KeyLayout.EN || inputMode == KeyLayout.NUM) {
            // 英字と数字・記号は C++ のセッションへ送らず、入力欄へそのまま確定する。
            String text = KeyLayout.charAt(inputMode, keyIndex, direction);
            if (text != null && !text.isEmpty()) {
                commitDirect(text);
            }
            return;
        }
        String text = KeyLayout.charAt(KeyLayout.KANA, keyIndex, direction);
        if (text == null || text.isEmpty()) {
            return;
        }
        // かな・ー は Letter、句読点は Punctuation。どちらも keypad = false で送る。
        final int keyKind =
            KeyLayout.isPunctuation(text) ? KanadeJni.KEY_PUNCTUATION : KanadeJni.KEY_LETTER;
        postProcessKey(keyKind, text, 0, false);
    }

    private void onVoicingKey() {
        final int generation = fieldGeneration;
        engineHandler.post(() -> {
            if (state != State.READY || generation != fieldGeneration) {
                return;
            }
            // 入力中のときだけ働く。直前の文字は、最後の結果から決める。
            if (engineMode != InputRules.COMPOSING || lastOutput == null) {
                return;
            }
            String next = Voicing.nextCharBeforeCursor(lastOutput.preedit, lastOutput.cursorByte);
            if (next == null) {
                return;
            }
            try {
                // カーソル直前の 1 文字の差し替えは、Backspace → Letter の 2 回で行う。
                // 同じ 1 つの処理の中で続けて呼び、画面には 2 回目の結果だけを反映する。
                KanadeJni.nativeSetSensitive(fieldSensitive);
                KanadeJni.nativeProcessKey(KanadeJni.KEY_BACKSPACE, "", 0, false);
                KanadeOutput out =
                    KanadeJni.nativeProcessKey(KanadeJni.KEY_LETTER, next, 0, false);
                remember(out);
                uiHandler.post(() -> applyOutput(out, generation));
            } catch (Throwable t) {
                Log.e(TAG, "キーの処理に失敗した", t);
            }
        });
    }

    private void onFunctionKey(final int keyKind) {
        if ((inputMode == KeyLayout.EN || inputMode == KeyLayout.NUM)
                && keyKind == KanadeJni.KEY_SPACE) {
            // 英字・数字のモードの空白は、半角の空白を 1 つだけ入れる。
            commitDirect(" ");
            return;
        }
        final int generation = fieldGeneration;
        engineHandler.post(() -> {
            if (state != State.READY || generation != fieldGeneration) {
                return;
            }
            if (engineMode == InputRules.IDLE) {
                // 入力なしの機能キーは、入力欄へそのまま送る。
                // 右下のキーに入力欄の動作(検索・送信など)があれば、それを実行する。
                final int action =
                    keyKind == KanadeJni.KEY_ENTER ? EditorAction.editorAction(imeOptions) : -1;
                uiHandler.post(() -> {
                    if (generation != fieldGeneration) {
                        return;
                    }
                    if (action >= 0) {
                        InputConnection connection = getCurrentInputConnection();
                        if (connection != null) {
                            connection.performEditorAction(action);
                        }
                    } else {
                        sendKeyToField(keyKind);
                    }
                });
                return;
            }
            try {
                KanadeJni.nativeSetSensitive(fieldSensitive);
                KanadeOutput out = KanadeJni.nativeProcessKey(keyKind, "", 0, false);
                remember(out);
                uiHandler.post(() -> applyOutput(out, generation));
            } catch (Throwable t) {
                Log.e(TAG, "キーの処理に失敗した", t);
            }
        });
    }

    // ---- かな・英字・数字のモードの切り替えと、英字・数字の入力 ----

    // 一番下の切り替えキー(4 行目の左端)。かな→英字、それ以外(英字・数字)→かな。
    private void onModeSwitchKey() {
        if (inputMode == KeyLayout.KANA) {
            switchToMode(KeyLayout.EN);
        } else {
            switchToMode(KeyLayout.KANA);
        }
    }

    // 数字の切り替えキー(3 行目の左端)。かな・英字→数字、数字→英字。
    private void onNumberSwitchKey() {
        if (inputMode == KeyLayout.NUM) {
            switchToMode(KeyLayout.EN);
        } else {
            switchToMode(KeyLayout.NUM);
        }
    }

    // 画面を切り替えてから、かなの打ちかけ・候補があれば確定する。
    // 確定は engineHandler に投げるだけなので、続けて打ったキーとの順番は engineHandler の列で保たれる。
    private void switchToMode(int next) {
        inputMode = next;
        // 普通の欄でキーで切り替えたときだけ、最後に自分で選んだモードを変える。
        // 数字・電話・メール・URL・パスワードの欄では変えない(普通の欄に戻ったら元に戻る)。
        if (!fieldForcesMode) {
            lastUserMode = next;
        }
        refreshKeyboard();
        confirmKanaBeforeSwitching();   // engineMode が IDLE なら何もしない
    }

    // かなの打ちかけ・候補があれば、KEY_ENTER で確定する(KeyDispatch の確定と同じ)。
    private void confirmKanaBeforeSwitching() {
        final int generation = fieldGeneration;
        engineHandler.post(() -> {
            if (state != State.READY || generation != fieldGeneration) {
                return;
            }
            if (engineMode == InputRules.IDLE) {
                return;
            }
            try {
                KanadeJni.nativeSetSensitive(fieldSensitive);
                KanadeOutput out = KanadeJni.nativeProcessKey(KanadeJni.KEY_ENTER, "", 0, false);
                remember(out);
                uiHandler.post(() -> applyOutput(out, generation));
            } catch (Throwable t) {
                Log.e(TAG, "キーの処理に失敗した", t);
            }
        });
    }

    // 欄への操作を、かなのキーと同じ順(UI スレッド → engineHandler → uiHandler)で通す。
    private void postToField(final Runnable action) {
        final int generation = fieldGeneration;
        engineHandler.post(() -> {
            if (generation != fieldGeneration) {
                return;
            }
            uiHandler.post(() -> {
                if (generation == fieldGeneration) {
                    action.run();
                }
            });
        });
    }

    // 英字・数字・記号と半角の空白を、入力欄へそのまま確定する。
    private void commitDirect(final String text) {
        postToField(() -> {
            InputConnection connection = getCurrentInputConnection();
            if (connection != null) {
                connection.commitText(text, 1);
            }
        });
    }

    // a⇄A。カーソル直前の英字 1 文字の大小を入れ替える。
    private void onCaseToggle() {
        postToField(() -> {
            InputConnection connection = getCurrentInputConnection();
            if (connection == null) {
                return;
            }
            // 範囲を選択しているときは何もしない(選択を先に見る)。
            CharSequence selected = connection.getSelectedText(0);
            if (selected != null && selected.length() > 0) {
                return;
            }
            CharSequence before = connection.getTextBeforeCursor(1, 0);
            String next = LetterCase.toggleChar(before == null ? null : before.toString());
            if (next == null) {
                return;
            }
            connection.beginBatchEdit();
            try {
                connection.deleteSurroundingText(1, 0);
                connection.commitText(next, 1);
            } finally {
                connection.endBatchEdit();
            }
        });
    }

    private void onCandidateTap(final int listIndex) {
        final int generation = fieldGeneration;
        engineHandler.post(() -> {
            if (state != State.READY || generation != fieldGeneration) {
                return;
            }
            // 変換中でなければ捨てる(入力なしの Digit は文字を足してしまう)。
            if (engineMode != InputRules.CANDIDATES) {
                return;
            }
            try {
                // 一覧は今のページの候補。i 番目は Digit = i + 1 で指す。
                KanadeJni.nativeSetSensitive(fieldSensitive);
                KanadeOutput out =
                    KanadeJni.nativeProcessKey(KanadeJni.KEY_DIGIT, "", listIndex + 1, false);
                remember(out);
                uiHandler.post(() -> applyOutput(out, generation));
            } catch (Throwable t) {
                Log.e(TAG, "キーの処理に失敗した", t);
            }
        });
    }

    // サジェストの帯の候補をタップした。その候補を確定して、学習に記録する。
    private void onSuggestionTap(final int index) {
        final int generation = fieldGeneration;
        engineHandler.post(() -> {
            if (state != State.READY || generation != fieldGeneration) {
                return;
            }
            // 打ちかけがあるときだけ(入力なしのタップは捨てる)。
            if (engineMode != InputRules.COMPOSING) {
                return;
            }
            try {
                KanadeJni.nativeSetSensitive(fieldSensitive);
                KanadeOutput out = KanadeJni.nativeSelectSuggestion(index);
                // 何もしなかった結果(consumed が false)では、remember も applyOutput もしない。
                if (out == null || !out.consumed) {
                    return;
                }
                remember(out);
                uiHandler.post(() -> applyOutput(out, generation));
            } catch (Throwable t) {
                Log.e(TAG, "キーの処理に失敗した", t);
            }
        });
    }

    private void postProcessKey(final int keyKind, final String text, final int digit,
                                final boolean keypad) {
        final int generation = fieldGeneration;
        engineHandler.post(() -> {
            if (state != State.READY || generation != fieldGeneration) {
                return;
            }
            try {
                // キーを処理するたびに、覚えた値で掛ける。
                KanadeJni.nativeSetSensitive(fieldSensitive);
                KanadeOutput out = KanadeJni.nativeProcessKey(keyKind, text, digit, keypad);
                remember(out);
                uiHandler.post(() -> applyOutput(out, generation));
            } catch (Throwable t) {
                Log.e(TAG, "キーの処理に失敗した", t);
            }
        });
    }

    // エンジンのスレッドだけが読む。
    private void remember(KanadeOutput out) {
        if (out == null) {
            return;
        }
        engineMode = InputRules.modeOf(out.segments, out.preedit);
        lastOutput = out;
    }

    // ---- 結果の反映(UI スレッド) ----

    private void applyOutput(KanadeOutput out, int generation) {
        if (out == null || generation != fieldGeneration) {
            // 反映する前に欄が切り替わっていたら、その結果は捨てる。
            return;
        }
        InputConnection connection = getCurrentInputConnection();
        if (connection == null) {
            return;
        }
        final boolean committed = out.committed != null && !out.committed.isEmpty();
        final String preedit = out.preedit == null ? "" : out.preedit;
        final int mode = InputRules.modeOf(out.segments, out.preedit);
        // 確定と打ちかけの反映を 1 つにまとめる。
        connection.beginBatchEdit();
        try {
            if (committed) {
                connection.commitText(out.committed, 1);
            }
            if (out.consumed) {
                // preedit が空でも必ず呼ぶ(削除で最後の 1 文字を消したとき、下線を消すため)。
                SpannableString text = new SpannableString(preedit);
                if (text.length() > 0) {
                    // SpannableString を渡すと既定の下線が付かないので、明示的に掛ける。
                    text.setSpan(new UnderlineSpan(), 0, text.length(),
                        Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                }
                if (mode == InputRules.CANDIDATES) {
                    int[] range = InputRules.focusedRange(out.segments, out.focusedSegment);
                    if (range != null && range[0] >= 0 && range[1] <= text.length()
                            && range[0] < range[1]) {
                        text.setSpan(new BackgroundColorSpan(KeyColors.FOCUSED_SEGMENT),
                            range[0], range[1], Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    }
                } else if (mode == InputRules.COMPOSING) {
                    // この画面が送る文字はすべて 3 バイトなので、文字位置 = cursorByte / 3。
                    int position = out.cursorByte / 3;
                    if (position >= 0 && position < text.length()) {
                        text.setSpan(new BackgroundColorSpan(KeyColors.CURSOR),
                            position, position + 1, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                    }
                }
                connection.setComposingText(text, 1);
            }
        } finally {
            connection.endBatchEdit();
        }
        if (committed || out.consumed) {
            compositionTracker.applied(committed, !preedit.isEmpty());
        }
        updateCandidates(out, mode);
        updateSuggestions(out);
    }

    private void updateCandidates(KanadeOutput out, int mode) {
        if (candidatePanel == null) {
            return;
        }
        if (mode != InputRules.CANDIDATES
                || out.candidates == null || out.candidates.length == 0) {
            clearCandidates();
            return;
        }
        candidatePanel.setVisibility(View.VISIBLE);
        positionView.setText(out.positionText == null ? "" : out.positionText);
        candidateRow.removeAllViews();
        final int selected = out.selectedIndex >= 0 ? out.selectedIndex % PAGE_SIZE : -1;
        for (int i = 0; i < out.candidates.length; i++) {
            final int listIndex = i;
            Button button = new Button(this);
            button.setText((i + 1) + " " + out.candidates[i]);
            button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
            button.setAllCaps(false);
            button.setSingleLine(true);
            button.setPadding(dp(8), dp(4), dp(8), dp(4));
            button.setBackgroundColor(i == selected
                ? KeyColors.CANDIDATE_SELECTED_BACKGROUND : KeyColors.CANDIDATE_BACKGROUND);
            button.setTextColor(i == selected
                ? KeyColors.CANDIDATE_SELECTED_TEXT : KeyColors.CANDIDATE_TEXT);
            button.setOnClickListener(view -> onCandidateTap(listIndex));
            candidateRow.addView(button, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        }
        // 選んでいる候補が見える位置まで、自動でスクロールする。
        candidateScroll.post(() -> {
            if (selected >= 0 && selected < candidateRow.getChildCount()) {
                View child = candidateRow.getChildAt(selected);
                candidateScroll.smoothScrollTo(Math.max(0, child.getLeft() - dp(8)), 0);
            }
        });
    }

    private void clearCandidates() {
        if (candidatePanel == null) {
            return;
        }
        candidatePanel.setVisibility(View.GONE);
        if (candidateRow != null) {
            candidateRow.removeAllViews();
        }
    }

    // サジェストの帯を更新する。空・変換中・入力なしなら消す。
    private void updateSuggestions(KanadeOutput out) {
        if (suggestPanel == null) {
            return;
        }
        if (out == null || out.suggestions == null || out.suggestions.length == 0
                || InputRules.modeOf(out.segments, out.preedit) != InputRules.COMPOSING) {
            clearSuggestions();
            return;
        }
        suggestPanel.setVisibility(View.VISIBLE);
        suggestPanel.removeAllViews();
        for (int i = 0; i < out.suggestions.length; i++) {
            final int index = i;
            Button button = new Button(this);
            button.setText(out.suggestions[i]);
            button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
            button.setAllCaps(false);
            button.setSingleLine(true);
            button.setPadding(dp(8), dp(4), dp(8), dp(4));
            button.setBackgroundColor(KeyColors.CANDIDATE_BACKGROUND);
            button.setTextColor(KeyColors.CANDIDATE_TEXT);
            button.setOnClickListener(view -> onSuggestionTap(index));
            suggestPanel.addView(button, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        }
    }

    private void clearSuggestions() {
        if (suggestPanel == null) {
            return;
        }
        suggestPanel.setVisibility(View.GONE);
        suggestPanel.removeAllViews();
    }

    // 入力なしの機能キーを、入力欄へそのまま効かせる。
    private void sendKeyToField(int keyKind) {
        int code;
        switch (keyKind) {
            case KanadeJni.KEY_BACKSPACE:
                code = KeyEvent.KEYCODE_DEL;
                break;
            case KanadeJni.KEY_SPACE:
                code = KeyEvent.KEYCODE_SPACE;
                break;
            case KanadeJni.KEY_ENTER:
                code = KeyEvent.KEYCODE_ENTER;
                break;
            case KanadeJni.KEY_LEFT:
                code = KeyEvent.KEYCODE_DPAD_LEFT;
                break;
            case KanadeJni.KEY_RIGHT:
                code = KeyEvent.KEYCODE_DPAD_RIGHT;
                break;
            default:
                return;
        }
        InputConnection connection = getCurrentInputConnection();
        if (connection == null) {
            return;
        }
        connection.sendKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN, code));
        connection.sendKeyEvent(new KeyEvent(KeyEvent.ACTION_UP, code));
    }

    // ---- 入力欄の切り替え・パスワード・途中のタップ ----

    @Override
    public void onStartInput(EditorInfo attribute, boolean restarting) {
        super.onStartInput(attribute, restarting);
        compositionTracker.reset();
        final int inputType = attribute == null ? 0 : attribute.inputType;
        final int options = attribute == null ? 0 : attribute.imeOptions;
        // パスワードと秘匿の欄では、サジェストを出さず、覚えない。
        fieldSensitive = InputRules.isSensitive(inputType, options);
        imeOptions = options;
        // 数字・電話・メール・URL・パスワードの欄では、キーで切り替えても lastUserMode を変えない。
        final int initialMode = InputRules.initialMode(inputType);
        fieldForcesMode = initialMode != KeyLayout.KANA;
        // ブラウザは別の欄に移るときも restarting を true にするので、欄の種類が変わったら選び直す。
        if (!restarting || initialMode != fieldInitialMode) {
            // 入力欄に合わせた最初のモード。普通の欄は、最後に自分で選んだモード。
            inputMode = initialMode == KeyLayout.KANA ? lastUserMode : initialMode;
        }
        fieldInitialMode = initialMode;
        refreshKeyboard();
        final int generation = ++fieldGeneration;
        clearCandidates();
        clearSuggestions();
        if (state == State.READY) {
            engineHandler.post(() -> {
                if (generation != fieldGeneration) {
                    return;
                }
                KanadeJni.nativeSetSensitive(fieldSensitive);
                KanadeJni.nativeReset();
                engineMode = InputRules.IDLE;
                lastOutput = null;
            });
        }
    }

    @Override
    public void onFinishInput() {
        super.onFinishInput();
        compositionTracker.reset();
        final int generation = ++fieldGeneration;
        clearCandidates();
        clearSuggestions();
        if (state == State.READY) {
            engineHandler.post(() -> {
                if (generation != fieldGeneration) {
                    return;
                }
                KanadeJni.nativeReset();
                engineMode = InputRules.IDLE;
                lastOutput = null;
            });
        }
    }

    @Override
    public void onUpdateSelection(int oldSelStart, int oldSelEnd, int newSelStart, int newSelEnd,
                                  int candidatesStart, int candidatesEnd) {
        super.onUpdateSelection(oldSelStart, oldSelEnd, newSelStart, newSelEnd,
            candidatesStart, candidatesEnd);
        // 打っている途中で本文の別の場所をタップしたとき。
        // 欄が打ちかけを捨てたと判定したときも、ここで確定してセッションを捨てる。
        boolean dropped = compositionTracker.onSelection(candidatesStart);
        if (!dropped && !InputRules.movedOutsideComposing(newSelStart, newSelEnd,
                candidatesStart, candidatesEnd)) {
            return;
        }
        InputConnection connection = getCurrentInputConnection();
        if (connection != null) {
            // 打ちかけは消さず、確定して残す。
            connection.finishComposingText();
        }
        clearCandidates();
        clearSuggestions();
        resetSession();
    }

    // セッションを捨てる(欄の世代を増やし、エンジンを入力なしに戻す)。
    private void resetSession() {
        compositionTracker.reset();
        final int generation = ++fieldGeneration;
        engineHandler.post(() -> {
            if (generation != fieldGeneration) {
                return;
            }
            if (state == State.READY) {
                KanadeJni.nativeSetSensitive(fieldSensitive);
                KanadeJni.nativeReset();
            }
            engineMode = InputRules.IDLE;
            lastOutput = null;
        });
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }
}
