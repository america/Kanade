package dev.kanade.ime;

import android.app.Dialog;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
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
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * かなの 12 キーのフリック入力の画面。打ったかなを C++ のセッションへ nativeProcessKey で送り、
 * KanadeOutput を setComposingText / commitText で入力欄へ反映する。設計 4.5。
 */
public class KanadeIme extends InputMethodService {
    private static final String TAG = "KanadeIme";

    // 1 ページの候補の数(CandidatePager.h:18)。
    private static final int PAGE_SIZE = 9;
    // 押し続けの繰り返しをしていないとき。
    private static final int NO_REPEAT_KEY = -1;
    private static final String PREFS_NAME = "kanade_prefs";
    private static final String PREF_SKIN = "skin_index";
    private static final String PREF_EMOJI_HISTORY = "emoji_history";
    private static final int MINI_BAR_HEIGHT_DP = 36;
    private static final int STYLE_CHAR = 0;
    private static final int STYLE_FUNC = 1;
    private static final int STYLE_PRIMARY = 2;

    private enum State { LOADING, READY, FAILED }

    private volatile State state = State.LOADING;
    // 今の欄がパスワード・秘匿の欄か(3.6・8.)。
    private volatile boolean fieldSensitive;
    // 欄の切り替えの世代。反映が遅れた結果を捨てるために使う(3.7)。
    private volatile int fieldGeneration;
    // 今の欄の指定(EditorInfo.imeOptions)。右下のキーに使う(6.)。
    private volatile int imeOptions;

    private HandlerThread engineThread;
    private Handler engineHandler;  // エンジン用の単一スレッド(3.7)
    private Handler uiHandler;      // メインスレッド

    // エンジンのスレッドだけが読み書きする(4.5)。
    private int engineMode = InputRules.IDLE;
    private KanadeOutput lastOutput;

    // 画面(UI スレッドだけが触る)。
    private FrameLayout rootView;
    private int skinIndex;
    private LinearLayout candidatePanel;
    private TextView positionView;
    private HorizontalScrollView candidateScroll;
    private LinearLayout candidateRow;
    // サジェストの帯(入力中だけ出す。変換の候補の帯とは別。1.)。
    private LinearLayout suggestPanel;
    // キーの 4 行を入れる入れ物。モードを切り替えるときは、ここの中身だけを入れ替える(6.3)。
    private LinearLayout keyRows;
    // キーボード上部のミニバー(🎨・😀)。
    private LinearLayout miniBar;
    // 絵文字ピッカーのパネル。
    private LinearLayout emojiPanel;
    private LinearLayout emojiTabRow;
    private ScrollView emojiScroll;
    private LinearLayout emojiGrid;
    private boolean emojiMode;
    private int emojiCategory = EmojiCatalog.CATEGORY_SMILEYS;
    private List<String> emojiHistory = new ArrayList<>();

    // 今の入力モード(かな/英字/数字)。UI スレッドだけが触る。欄の中では保つ(6.2)。
    private int inputMode = KeyLayout.KANA;
    // 最後に利用者が自分で選んだモード。普通の欄に入ったときの最初のモード(7.)。
    private int lastUserMode = KeyLayout.KANA;
    // 今の欄が、数字・電話・メール・URL・パスワードのように、最初のモードを強制する欄か(7.)。
    private boolean fieldForcesMode;
    // 前の欄の最初のモード。始め直しのときに、欄の種類が変わったかを見る(7.)。
    private int fieldInitialMode = KeyLayout.KANA;

    // フリックのプレビュー(十字の 3 × 3 マス。UI スレッドだけが触る)。
    private LinearLayout flickPreview;
    private TextView[][] previewCells;

    // 押し続けの繰り返し(UI スレッドだけが触る)。
    private int repeatKeyKind = NO_REPEAT_KEY;
    private int repeatCount;

    // 欄が打ちかけを捨てたかの判定(UI スレッドだけが触る)。
    private final CompositionTracker compositionTracker = new CompositionTracker();
    // 英字モードの未確定文字列(下線付きで保持し、a⇄A は未確定中のみ有効。UI スレッドだけが触る)。
    private final StringBuilder enComposing = new StringBuilder();
    private final EnglishSuggester englishSuggester = new EnglishSuggester();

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
        SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        skinIndex = prefs.getInt(PREF_SKIN, 0);
        emojiHistory = EmojiHistory.deserialize(prefs.getString(PREF_EMOJI_HISTORY, ""));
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
            try (InputStream enIn = getAssets().open("en_words.txt")) {
                englishSuggester.load(enIn);
            } catch (IOException e) {
                Log.w(TAG, "英語サジェスト辞書を読み込めない", e);
            }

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

    // 下の帯(ナビゲーションバー)の印を、明るい背景で見える濃い色にする(4.)。
    // InputMethodService.getWindow() は Dialog(SoftInputWindow)を返す。その Window を触る。
    // null のことがあるので、触る前に検査する。
    private String cachedBgName;
    private Bitmap cachedBgBitmap;

    private SkinTheme skin() {
        return SkinTheme.of(skinIndex);
    }

    private void applyRootBackground(View target) {
        if (target == null) {
            return;
        }
        SkinTheme s = skin();
        if (s.bgDrawable != null) {
            if (!s.bgDrawable.equals(cachedBgName) || cachedBgBitmap == null) {
                int resId = getResources().getIdentifier(s.bgDrawable, "drawable", getPackageName());
                if (resId != 0) {
                    cachedBgBitmap = BitmapFactory.decodeResource(getResources(), resId);
                    cachedBgName = s.bgDrawable;
                }
            }
            if (cachedBgBitmap != null) {
                target.setBackground(new CenterCropDrawable(cachedBgBitmap, 0x33100C1A));
                return;
            }
        }
        target.setBackgroundColor(s.keyboardBg);
    }

    private static final class CenterCropDrawable extends Drawable {
        private final Bitmap bitmap;
        private final Paint bitmapPaint = new Paint(Paint.FILTER_BITMAP_FLAG);
        private final Paint scrimPaint = new Paint();
        private final Rect srcRect = new Rect();

        CenterCropDrawable(Bitmap bitmap, int scrimColor) {
            this.bitmap = bitmap;
            this.scrimPaint.setColor(scrimColor);
        }

        @Override
        public void draw(Canvas canvas) {
            Rect bounds = getBounds();
            int bw = bounds.width();
            int bh = bounds.height();
            if (bw <= 0 || bh <= 0) {
                return;
            }
            int iw = bitmap.getWidth();
            int ih = bitmap.getHeight();
            if (iw * bh > bw * ih) {
                int visibleW = bw * ih / bh;
                int left = (iw - visibleW) / 2;
                srcRect.set(left, 0, left + visibleW, ih);
            } else {
                int visibleH = bh * iw / bw;
                int top = (ih - visibleH) / 2;
                srcRect.set(0, top, iw, top + visibleH);
            }
            canvas.drawBitmap(bitmap, srcRect, bounds, bitmapPaint);
            canvas.drawRect(bounds, scrimPaint);
        }

        @Override public void setAlpha(int alpha) { bitmapPaint.setAlpha(alpha); }
        @Override public void setColorFilter(ColorFilter cf) { bitmapPaint.setColorFilter(cf); }
        @Override public int getOpacity() { return PixelFormat.OPAQUE; }
    }

    private void cycleSkin() {
        skinIndex = (skinIndex + 1) % SkinTheme.ALL.length;
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE).edit().putInt(PREF_SKIN, skinIndex).apply();
        applyRootBackground(rootView);
        if (positionView != null) {
            positionView.setTextColor(skin().positionText);
        }
        applyNavigationAppearance();
        refreshKeyboard();
    }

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
        final SkinTheme s = skin();
        if (NavigationAppearance.modeFor(sdk) == NavigationAppearance.MODE_CONTROLLER) {
            WindowInsetsController controller = window.getInsetsController();
            if (controller != null) {
                int flag = s.isLight ? WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS : 0;
                controller.setSystemBarsAppearance(
                    flag,
                    WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS);
            }
        } else {
            window.getDecorView().setSystemUiVisibility(
                s.isLight ? View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR : 0);
        }
        if (NavigationAppearance.canTintBar(sdk)) {
            window.setNavigationBarColor(s.keyboardBg);
        }
    }

    private View messageView(String text) {
        SkinTheme s = skin();
        TextView view = new TextView(this);
        view.setText(text);
        view.setGravity(Gravity.CENTER);
        view.setBackgroundColor(s.keyboardBg);
        view.setTextColor(s.keyText);
        return view;
    }

    // ---- 画面の組み立て(3.1・3.5・3.7) ----

    private View buildKeyboard() {
        // フリックのプレビューをキーの上に重ねるため、root は FrameLayout(2.3)。
        SkinTheme s = skin();
        FrameLayout root = new FrameLayout(this);
        rootView = root;
        applyRootBackground(root);
        root.setClipChildren(false);

        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);

        // 上部のミニバー(🎨・😀)。一番上の段の上フリックプレビュー余白も兼ねる。
        miniBar = new LinearLayout(this);
        miniBar.setOrientation(LinearLayout.HORIZONTAL);
        miniBar.setGravity(Gravity.CENTER_VERTICAL);
        miniBar.setPadding(dp(4), dp(2), dp(4), dp(2));
        fillMiniBar();
        column.addView(miniBar, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, dp(MINI_BAR_HEIGHT_DP)));

        // 候補の一覧(変換中だけ出す。キーの上に横一列。3.5)。
        candidatePanel = new LinearLayout(this);
        candidatePanel.setOrientation(LinearLayout.VERTICAL);
        candidatePanel.setVisibility(View.GONE);
        positionView = new TextView(this);
        positionView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        positionView.setGravity(Gravity.CENTER_VERTICAL);
        positionView.setPadding(dp(8), 0, dp(8), 0);
        positionView.setTextColor(s.positionText);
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

        // サジェストの帯(入力中だけ出す。変換の候補の帯とは別の帯。1.)。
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
        // 読み込み中・失敗の間は、キー行の場所にそのメッセージを出す(5.)。
        fillKeyRowsOrMessage();

        // 絵文字ピッカーのパネル(通常キーボードと同じ高さで差し替える)。
        emojiPanel = new LinearLayout(this);
        emojiPanel.setOrientation(LinearLayout.VERTICAL);
        emojiPanel.setVisibility(View.GONE);
        column.addView(emojiPanel, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT,
            dp(PreviewMetrics.KEY_HEIGHT_DP * 4 + MINI_BAR_HEIGHT_DP)));
        applyPanelVisibility();

        root.addView(column, new FrameLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        // プレビューは最後に足し、Button の既定 elevation(2dp/押下時8dp) より確実に手前に描く。
        flickPreview = buildFlickPreview();
        flickPreview.setVisibility(View.GONE);
        flickPreview.setElevation(dp(24));
        flickPreview.setTranslationZ(dp(24));
        final int previewSize = dp(PreviewMetrics.CELL_DP) * 3;
        root.addView(flickPreview, new FrameLayout.LayoutParams(
            previewSize, previewSize));

        // 画面の下の帯(ナビゲーションバー)と重ならないように、インセットぶん下に余白を足す(D-7)。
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

    // キーの 4 行を作る。inputMode に合わせた表示と配線にする(9.3)。
    // state が READY のときだけ並べる。読み込み中と失敗の間は、メッセージのままにする(5.)。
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
            rowLayout.setBaselineAligned(false);
            for (int col = 0; col < 5; col++) {
                String label = KeyLayout.gridLabel(inputMode, row, col);
                // 右下のキーは、入力欄の指定(EditorInfo.imeOptions)に合わせて表示を変える(6.)。
                if (KeyLayout.functionKeyKind(row, col) == KeyLayout.FUNC_ENTER) {
                    String actionLabel = EditorAction.actionLabel(imeOptions);
                    if (actionLabel != null) {
                        label = actionLabel;
                    }
                }
                int keyIndex = KeyLayout.keyIndexAt(row, col);
                View cell;
                if (KeyLayout.isModeSwitchKey(row, col)) {
                    // かなと英字の切り替えキー。機能キーより先に判定する(9.3)。
                    Button button = keyButton(label, 14, STYLE_FUNC);
                    onClickWithHaptic(button, this::onModeSwitchKey);
                    cell = button;
                } else if (KeyLayout.isNumberSwitchKey(row, col)) {
                    // 数字の切り替えキー(3 行 0 列)。
                    Button button = keyButton(label, 14, STYLE_FUNC);
                    onClickWithHaptic(button, this::onNumberSwitchKey);
                    cell = button;
                } else if (label == null || label.isEmpty()) {
                    // 空きは、何も表示せず、押しても何も起きない(3.1)。英字の「あ」の位置も空き(4.2)。
                    // 数字のモードの「小」の位置も空き。isCaseKey より先に見る。
                    cell = new View(this);
                } else if (KeyLayout.isCaseKey(row, col)) {
                    // かなでは「゛゜小」(濁点・半濁点・小文字)、英字では「a⇄A」(大小の切り替え)。
                    Button button = keyButton(label, 16, STYLE_FUNC);
                    if (inputMode == KeyLayout.EN) {
                        onClickWithHaptic(button, this::onCaseToggle);
                    } else {
                        onClickWithHaptic(button, this::onVoicingKey);
                    }
                    cell = button;
                } else if (keyIndex >= 0) {
                    cell = makeCharacterButton(keyIndex, label);
                } else {
                    final int funcKind = KeyLayout.functionKeyKind(row, col);
                    final int keyKind = nativeKeyFor(funcKind);
                    if (keyKind < 0) {
                        cell = new View(this);
                    } else {
                        int style = (funcKind == KeyLayout.FUNC_ENTER) ? STYLE_PRIMARY : STYLE_FUNC;
                        Button button = keyButton(label, 14, style);
                        if (isRepeatKey(keyKind)) {
                            // 削除・←・→ は押している間繰り返す(2.5)。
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
                            // 空白(変換)と確定(改行)は 1 回だけ(1.2)。
                            onClickWithHaptic(button, () -> onFunctionKey(keyKind));
                        }
                        cell = button;
                    }
                }
                LinearLayout.LayoutParams cellParams = new LinearLayout.LayoutParams(0, keyHeight, 1f);
                int m = dp(2);
                cellParams.setMargins(m, m, m, m);
                rowLayout.addView(cell, cellParams);
            }
            keyRows.addView(rowLayout, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, keyHeight));
        }
    }

    // クリックで動くキーの触覚(3.)。押したときに返す。文字のキーは ACTION_DOWN で返す。
    private void onClickWithHaptic(View view, Runnable action) {
        view.setOnClickListener(v -> {
            v.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
            action.run();
        });
    }

    // inputMode に合わせて、キーの 4 行だけを入れ替える(root は作り直さない。6.3)。
    private void refreshKeyboard() {
        stopRepeat();
        hideFlickPreview();
        fillMiniBar();
        fillKeyRowsOrMessage();
        if (emojiMode) {
            fillEmojiPanel();
        }
        applyPanelVisibility();
    }

    // ---- ミニバーと絵文字ピッカー ----

    private void fillMiniBar() {
        if (miniBar == null) {
            return;
        }
        miniBar.removeAllViews();
        int buttonWidth = dp(44);
        int buttonHeight = dp(32);
        Button skinBtn = keyButton("🎨", 16, STYLE_FUNC);
        onClickWithHaptic(skinBtn, this::cycleSkin);
        LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(buttonWidth, buttonHeight);
        sp.setMargins(dp(2), 0, dp(4), 0);
        miniBar.addView(skinBtn, sp);

        Button emojiBtn = keyButton("😀", 16, STYLE_FUNC);
        onClickWithHaptic(emojiBtn, this::openEmojiPanel);
        LinearLayout.LayoutParams ep = new LinearLayout.LayoutParams(buttonWidth, buttonHeight);
        ep.setMargins(dp(2), 0, dp(2), 0);
        miniBar.addView(emojiBtn, ep);
    }

    private void applyPanelVisibility() {
        if (emojiPanel == null || keyRows == null || miniBar == null) {
            return;
        }
        if (emojiMode) {
            miniBar.setVisibility(View.GONE);
            keyRows.setVisibility(View.GONE);
            clearCandidates();
            clearSuggestions();
            emojiPanel.setVisibility(View.VISIBLE);
        } else {
            emojiPanel.setVisibility(View.GONE);
            miniBar.setVisibility(View.VISIBLE);
            keyRows.setVisibility(View.VISIBLE);
        }
    }

    private void openEmojiPanel() {
        stopRepeat();
        hideFlickPreview();
        commitEnComposing();
        confirmKanaBeforeSwitching();
        emojiMode = true;
        fillEmojiPanel();
        applyPanelVisibility();
    }

    private void closeEmojiPanel(int targetMode) {
        stopRepeat();
        emojiMode = false;
        if (targetMode >= 0 && targetMode != inputMode) {
            switchToMode(targetMode);
        } else {
            applyPanelVisibility();
            refreshKeyboard();
        }
    }

    private void fillEmojiPanel() {
        if (emojiPanel == null) {
            return;
        }
        emojiPanel.removeAllViews();
        SkinTheme s = skin();

        // 上段: カテゴリタブ 9 個
        emojiTabRow = new LinearLayout(this);
        emojiTabRow.setOrientation(LinearLayout.HORIZONTAL);
        emojiTabRow.setBackgroundColor(s.funcBg);
        int tabCount = EmojiCatalog.categoryCount();
        for (int i = 0; i < tabCount; i++) {
            final int cat = i;
            LinearLayout tabCell = new LinearLayout(this);
            tabCell.setOrientation(LinearLayout.VERTICAL);
            tabCell.setGravity(Gravity.CENTER);

            TextView icon = new TextView(this);
            icon.setText(EmojiCatalog.tabIcon(cat));
            icon.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
            icon.setGravity(Gravity.CENTER);
            icon.setTextColor(cat == emojiCategory ? s.keyText : s.funcText);
            icon.setAlpha(cat == emojiCategory ? 1.0f : 0.65f);
            tabCell.addView(icon, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

            View indicator = new View(this);
            indicator.setBackgroundColor(cat == emojiCategory ? s.accentBg : 0x00000000);
            tabCell.addView(indicator, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, dp(3)));

            onClickWithHaptic(tabCell, () -> {
                if (emojiCategory != cat) {
                    emojiCategory = cat;
                    fillEmojiPanel();
                }
            });
            emojiTabRow.addView(tabCell, new LinearLayout.LayoutParams(
                0, LinearLayout.LayoutParams.MATCH_PARENT, 1f));
        }
        emojiPanel.addView(emojiTabRow, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, dp(40)));

        // 中段: スクロール可能な 7 列グリッド
        emojiScroll = new ScrollView(this);
        emojiScroll.setVerticalScrollBarEnabled(true);
        emojiGrid = new LinearLayout(this);
        emojiGrid.setOrientation(LinearLayout.VERTICAL);
        emojiGrid.setPadding(dp(4), dp(4), dp(4), dp(4));
        fillEmojiGrid();
        emojiScroll.addView(emojiGrid, new ScrollView.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        emojiPanel.addView(emojiScroll, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));

        // 下段: ボトムバー(あいう / 123 / 😀 / ⌫)
        LinearLayout bottomBar = new LinearLayout(this);
        bottomBar.setOrientation(LinearLayout.HORIZONTAL);
        bottomBar.setGravity(Gravity.CENTER_VERTICAL);
        bottomBar.setBackgroundColor(s.funcBg);
        bottomBar.setPadding(dp(4), dp(2), dp(4), dp(2));

        Button kanaBtn = keyButton("あいう", 14, STYLE_FUNC);
        onClickWithHaptic(kanaBtn, () -> closeEmojiPanel(KeyLayout.KANA));
        LinearLayout.LayoutParams bp1 = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1.2f);
        bp1.setMargins(dp(2), dp(2), dp(2), dp(2));
        bottomBar.addView(kanaBtn, bp1);

        Button numBtn = keyButton("123", 14, STYLE_FUNC);
        onClickWithHaptic(numBtn, () -> closeEmojiPanel(KeyLayout.NUM));
        LinearLayout.LayoutParams bp2 = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1f);
        bp2.setMargins(dp(2), dp(2), dp(2), dp(2));
        bottomBar.addView(numBtn, bp2);

        // 絵文字タブ選択中表示(タップで元のモードへ戻る)
        LinearLayout activeEmojiWrap = new LinearLayout(this);
        activeEmojiWrap.setOrientation(LinearLayout.VERTICAL);
        activeEmojiWrap.setGravity(Gravity.CENTER);
        TextView activeEmojiText = new TextView(this);
        activeEmojiText.setText("😀");
        activeEmojiText.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
        activeEmojiText.setGravity(Gravity.CENTER);
        activeEmojiText.setTextColor(s.keyText);
        activeEmojiWrap.addView(activeEmojiText, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        View activeLine = new View(this);
        activeLine.setBackgroundColor(s.accentBg);
        activeEmojiWrap.addView(activeLine, new LinearLayout.LayoutParams(
            dp(28), dp(3)));
        onClickWithHaptic(activeEmojiWrap, () -> closeEmojiPanel(-1));
        LinearLayout.LayoutParams bp3 = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1f);
        bp3.setMargins(dp(2), dp(2), dp(2), dp(2));
        bottomBar.addView(activeEmojiWrap, bp3);

        // 削除キー(長押しリピート対応)
        Button delBtn = keyButton("⌫", 18, STYLE_FUNC);
        delBtn.setOnTouchListener((view, event) -> {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    view.setPressed(true);
                    view.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP);
                    onFunctionKey(KanadeJni.KEY_BACKSPACE);
                    startRepeat(KanadeJni.KEY_BACKSPACE);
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
        LinearLayout.LayoutParams bp4 = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1.2f);
        bp4.setMargins(dp(2), dp(2), dp(2), dp(2));
        bottomBar.addView(delBtn, bp4);

        emojiPanel.addView(bottomBar, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, dp(48)));
    }

    private void fillEmojiGrid() {
        if (emojiGrid == null) {
            return;
        }
        emojiGrid.removeAllViews();
        final String[] items;
        if (emojiCategory == EmojiCatalog.CATEGORY_RECENT) {
            items = emojiHistory.toArray(new String[0]);
        } else {
            items = EmojiCatalog.emojisOf(emojiCategory);
        }
        SkinTheme s = skin();
        if (items.length == 0) {
            TextView empty = new TextView(this);
            empty.setText("最近使った絵文字はありません");
            empty.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
            empty.setTextColor(s.funcText);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(dp(16), dp(32), dp(16), dp(32));
            emojiGrid.addView(empty, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
            return;
        }
        final int cols = EmojiCatalog.COLUMNS;
        final int cellHeight = dp(44);
        for (int i = 0; i < items.length; i += cols) {
            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            for (int c = 0; c < cols; c++) {
                int idx = i + c;
                if (idx < items.length) {
                    final String emoji = items[idx];
                    TextView cell = new TextView(this);
                    cell.setText(emoji);
                    cell.setTextSize(TypedValue.COMPLEX_UNIT_SP, 24);
                    cell.setGravity(Gravity.CENTER);
                    cell.setTextColor(s.keyText);
                    GradientDrawable pressed = new GradientDrawable();
                    pressed.setColor(s.keyPressedBg);
                    pressed.setCornerRadius(dp(6));
                    StateListDrawable bg = new StateListDrawable();
                    bg.addState(new int[] {android.R.attr.state_pressed}, pressed);
                    bg.addState(new int[] {}, new GradientDrawable());
                    cell.setBackground(bg);
                    onClickWithHaptic(cell, () -> onEmojiTap(emoji));
                    row.addView(cell, new LinearLayout.LayoutParams(0, cellHeight, 1f));
                } else {
                    row.addView(new View(this), new LinearLayout.LayoutParams(0, cellHeight, 1f));
                }
            }
            emojiGrid.addView(row, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, cellHeight));
        }
    }

    private void onEmojiTap(String emoji) {
        commitDirect(emoji);
        if (!fieldSensitive) {
            emojiHistory = EmojiHistory.record(emojiHistory, emoji);
            getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
                .edit()
                .putString(PREF_EMOJI_HISTORY, EmojiHistory.serialize(emojiHistory))
                .apply();
        }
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

    // 指を置いている間、押したキーの中央と上下左右の文字を出す(2.3)。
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
        final float maxRight = parent.getWidth() - parent.getPaddingRight();
        float maxBottom = parent.getHeight() - parent.getPaddingBottom();
        if (keyRows != null && keyRows.getHeight() > 0) {
            int[] rowsLocation = new int[2];
            keyRows.getLocationOnScreen(rowsLocation);
            maxBottom = rowsLocation[1] - parentLocation[1] + keyRows.getHeight();
        }
        flickPreview.setX(PreviewMetrics.clampOrigin(centerX, size, maxRight));
        flickPreview.setY(PreviewMetrics.clampOrigin(centerY, size, maxBottom));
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
        SkinTheme s = skin();
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(s.previewBg);
        bg.setCornerRadius(dp(8));
        cell.setBackground(bg);
        cell.setTextColor(s.previewText);
    }

    private void hideFlickPreview() {
        if (flickPreview != null) {
            flickPreview.setVisibility(View.GONE);
        }
    }

    // 押している間繰り返すのは、削除・←・→ の 3 キーだけ(2.5)。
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

    private Button keyButton(String label, float textSize, int style) {
        SkinTheme s = skin();
        Button button = new Button(this);
        button.setText(label);
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, textSize);
        int normalBg;
        int textColor;
        if (style == STYLE_PRIMARY) {
            normalBg = s.accentBg;
            textColor = s.accentText;
        } else if (style == STYLE_FUNC) {
            normalBg = s.funcBg;
            textColor = s.funcText;
        } else {
            normalBg = s.keyBg;
            textColor = s.keyText;
        }
        button.setTextColor(textColor);
        button.setAllCaps(false);
        button.setSingleLine(false);
        button.setPadding(0, 0, 0, 0);
        button.setMinimumWidth(0);
        button.setMinimumHeight(0);
        float radius = dp(8);
        int stroke = dp(1);
        GradientDrawable normal = new GradientDrawable();
        normal.setColor(normalBg);
        normal.setCornerRadius(radius);
        if (style != STYLE_PRIMARY) {
            normal.setStroke(stroke, s.keyBorder);
        }
        GradientDrawable pressed = new GradientDrawable();
        pressed.setColor(s.keyPressedBg);
        pressed.setCornerRadius(radius);
        StateListDrawable background = new StateListDrawable();
        background.addState(new int[] {android.R.attr.state_pressed}, pressed);
        background.addState(new int[] {}, normal);
        button.setBackground(background);
        return button;
    }

    private Button makeCharacterButton(final int keyIndex, String label) {
        Button button = keyButton(label, 20, STYLE_CHAR);
        final float[] downX = new float[1];
        final float[] downY = new float[1];
        final int threshold = dp(20);  // 実機で整える(4.2)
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

    // 画面の位置で決まる機能キーの役割(KeyLayout.FUNC_*)を、KanadeJni の KEY_* に写す(4.3・7)。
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

    // ---- キーの処理(UI スレッド → エンジンの単一スレッド。4.5) ----

    private void onCharacterKey(int keyIndex, int direction) {
        if (inputMode == KeyLayout.EN) {
            String text = KeyLayout.charAt(KeyLayout.EN, keyIndex, direction);
            if (text == null || text.isEmpty()) {
                return;
            }
            if (LetterCase.toggleChar(text) != null) {
                enComposing.append(text);
                final String snapshot = enComposing.toString();
                postToField(() -> applyEnComposing(snapshot));
                updateEnglishSuggestions();
            } else {
                commitEnComposing();
                commitDirect(text);
            }
            return;
        }
        if (inputMode == KeyLayout.NUM) {
            // 数字・記号は C++ のセッションへ送らず、入力欄へそのまま確定する(指示 3)。
            String text = KeyLayout.charAt(KeyLayout.NUM, keyIndex, direction);
            if (text != null && !text.isEmpty()) {
                commitDirect(text);
            }
            return;
        }
        String text = KeyLayout.charAt(KeyLayout.KANA, keyIndex, direction);
        if (text == null || text.isEmpty()) {
            return;
        }
        // かな・ー は Letter、句読点は Punctuation。どちらも keypad = false で送る(3.2)。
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
            // 入力中のときだけ働く。直前の文字は、最後の結果から決める(3.3・D-14)。
            if (engineMode != InputRules.COMPOSING || lastOutput == null) {
                return;
            }
            String next = Voicing.nextCharBeforeCursor(lastOutput.preedit, lastOutput.cursorByte);
            if (next == null) {
                return;
            }
            try {
                // カーソル直前の 1 文字の差し替えは、Backspace → Letter の 2 回で行う(D-1)。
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
        if (inputMode == KeyLayout.EN && enComposing.length() > 0) {
            if (keyKind == KanadeJni.KEY_BACKSPACE) {
                enComposing.deleteCharAt(enComposing.length() - 1);
                final String snapshot = enComposing.toString();
                postToField(() -> applyEnComposing(snapshot));
                updateEnglishSuggestions();
                return;
            }
            if (keyKind == KanadeJni.KEY_ENTER) {
                commitEnComposing();
                return;
            }
            if (keyKind == KanadeJni.KEY_SPACE) {
                commitEnComposing();
                commitDirect(" ");
                return;
            }
            // 左右移動は未確定を確定してからカーソルを動かす。
            commitEnComposing();
        }
        if ((inputMode == KeyLayout.EN || inputMode == KeyLayout.NUM)
                && keyKind == KanadeJni.KEY_SPACE) {
            // 英字・数字のモードの空白は、半角の空白を 1 つだけ入れる(7)。
            commitDirect(" ");
            return;
        }
        final int generation = fieldGeneration;
        engineHandler.post(() -> {
            if (state != State.READY || generation != fieldGeneration) {
                return;
            }
            if (engineMode == InputRules.IDLE) {
                // 入力なしの機能キーは、入力欄へそのまま送る(D-4)。
                // 右下のキーに入力欄の動作(検索・送信など)があれば、それを実行する(6.)。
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

    // ---- かな・英字・数字のモードの切り替えと、英字・数字の入力(6・7) ----

    // 一番下の切り替えキー(4 行 0 列)。かな→英字、それ以外(英字・数字)→かな。
    private void onModeSwitchKey() {
        if (inputMode == KeyLayout.KANA) {
            switchToMode(KeyLayout.EN);
        } else {
            switchToMode(KeyLayout.KANA);
        }
    }

    // 数字の切り替えキー(3 行 0 列)。かな・英字→数字、数字→英字。
    private void onNumberSwitchKey() {
        if (inputMode == KeyLayout.NUM) {
            switchToMode(KeyLayout.EN);
        } else {
            switchToMode(KeyLayout.NUM);
        }
    }

    // 画面を切り替えてから、かなの打ちかけ・候補があれば確定する(6.2)。
    // 確定は engineHandler に投げるだけなので、続けて打ったキーとの順番は engineHandler の列で保たれる。
    private void switchToMode(int next) {
        commitEnComposing();
        inputMode = next;
        // 普通の欄でキーで切り替えたときだけ、最後に自分で選んだモードを変える(7.)。
        // 数字・電話・メール・URL・パスワードの欄では変えない(普通の欄に戻ったら元に戻る)。
        if (!fieldForcesMode) {
            lastUserMode = next;
        }
        refreshKeyboard();
        confirmKanaBeforeSwitching();   // engineMode が IDLE なら何もしない(既存のまま)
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

    // 欄への操作を、かなのキーと同じ順(UI スレッド → engineHandler → uiHandler)で通す(6.1)。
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

    // 英字・数字・記号と半角の空白を、入力欄へそのまま確定する(7)。
    private void commitDirect(final String text) {
        postToField(() -> {
            InputConnection connection = getCurrentInputConnection();
            if (connection != null) {
                connection.commitText(text, 1);
            }
        });
    }

    // 英字の未確定文字列を下線付きで入力欄へ反映する。空なら未確定を消す。
    private void applyEnComposing(final String text) {
        InputConnection connection = getCurrentInputConnection();
        if (connection == null) {
            return;
        }
        if (text.isEmpty()) {
            connection.setComposingText("", 1);
            connection.finishComposingText();
            compositionTracker.applied(false, false);
        } else {
            SpannableString span = new SpannableString(text);
            span.setSpan(new UnderlineSpan(), 0, span.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            connection.setComposingText(span, 1);
            compositionTracker.applied(false, true);
        }
    }

    // 英字の未確定文字列があれば確定して下線を外す。
    private void commitEnComposing() {
        if (enComposing.length() == 0) {
            return;
        }
        enComposing.setLength(0);
        clearSuggestions();
        postToField(() -> {
            InputConnection connection = getCurrentInputConnection();
            if (connection != null) {
                connection.finishComposingText();
            }
            compositionTracker.applied(true, false);
        });
    }

    // a⇄A。英字の未確定(下線付き)があるときだけ、末尾 1 文字の大小を入れ替える。
    private void onCaseToggle() {
        if (enComposing.length() == 0) {
            return;
        }
        int lastIdx = enComposing.length() - 1;
        String next = LetterCase.toggleChar(enComposing.substring(lastIdx));
        if (next == null) {
            return;
        }
        enComposing.replace(lastIdx, lastIdx + 1, next);
        final String snapshot = enComposing.toString();
        postToField(() -> applyEnComposing(snapshot));
        updateEnglishSuggestions();
    }

    private void updateEnglishSuggestions() {
        if (suggestPanel == null) {
            return;
        }
        if (inputMode != KeyLayout.EN || fieldSensitive || enComposing.length() == 0) {
            clearSuggestions();
            return;
        }
        String[] list = englishSuggester.suggest(enComposing.toString(), 5);
        if (list.length == 0) {
            clearSuggestions();
            return;
        }
        suggestPanel.setVisibility(View.VISIBLE);
        suggestPanel.removeAllViews();
        SkinTheme s = skin();
        for (final String word : list) {
            Button button = new Button(this);
            button.setText(word);
            button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
            button.setAllCaps(false);
            button.setSingleLine(true);
            button.setPadding(dp(8), dp(4), dp(8), dp(4));
            GradientDrawable sbg = new GradientDrawable();
            sbg.setColor(s.candidateBg);
            sbg.setCornerRadius(dp(6));
            button.setBackground(sbg);
            button.setTextColor(s.candidateText);
            LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            sp.setMargins(dp(2), dp(2), dp(2), dp(2));
            button.setOnClickListener(view -> onEnglishSuggestionTap(word));
            suggestPanel.addView(button, sp);
        }
    }

    private void onEnglishSuggestionTap(final String word) {
        enComposing.setLength(0);
        clearSuggestions();
        postToField(() -> {
            InputConnection connection = getCurrentInputConnection();
            if (connection != null) {
                connection.commitText(word, 1);
            }
            compositionTracker.applied(true, false);
        });
    }

    private void onCandidateTap(final int listIndex) {
        final int generation = fieldGeneration;
        engineHandler.post(() -> {
            if (state != State.READY || generation != fieldGeneration) {
                return;
            }
            // 変換中でなければ捨てる(入力なしの Digit は文字を足してしまう。3.5・4.5)。
            if (engineMode != InputRules.CANDIDATES) {
                return;
            }
            try {
                // 一覧の i 番目は、全体の添字 i。Digit = i + 1 で正確に指せる(D-6)。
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

    // カタカナ一発変換ボタン(F7 相当)をタップした。現在の読みを全角カタカナで確定・学習する。
    private void onKatakanaTap() {
        postProcessKey(KanadeJni.KEY_F7, "", -1, false);
    }

    private Button buildKatakanaButton() {
        Button button = new Button(this);
        button.setText("カナ");
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        button.setAllCaps(false);
        button.setSingleLine(true);
        button.setPadding(dp(10), dp(4), dp(10), dp(4));
        SkinTheme s = skin();
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(s.candidateBg);
        bg.setStroke(dp(1), s.accentBg);
        bg.setCornerRadius(dp(6));
        button.setBackground(bg);
        button.setTextColor(s.candidateText);
        button.setOnClickListener(view -> onKatakanaTap());
        return button;
    }

    // サジェストの帯の候補をタップした。その候補を確定して、学習に記録する(1.)。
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
                // キーを処理するたびに、覚えた値で掛ける(3.6・D-12)。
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

    // ---- 結果の反映(UI スレッド。3.4・3.5) ----

    private void applyOutput(KanadeOutput out, int generation) {
        if (out == null || generation != fieldGeneration) {
            // 反映する前に欄が切り替わっていたら、その結果は捨てる(3.7)。
            return;
        }
        InputConnection connection = getCurrentInputConnection();
        if (connection == null) {
            return;
        }
        final boolean committed = out.committed != null && !out.committed.isEmpty();
        final String preedit = out.preedit == null ? "" : out.preedit;
        final int mode = InputRules.modeOf(out.segments, out.preedit);
        // 確定と打ちかけの反映を 1 つにまとめる(2.4)。
        connection.beginBatchEdit();
        try {
            if (committed) {
                connection.commitText(out.committed, 1);
            }
            if (out.consumed) {
                // preedit が空でも必ず呼ぶ(削除で最後の 1 文字を消したとき、下線を消すため。3.4)。
                SpannableString text = new SpannableString(preedit);
                if (text.length() > 0) {
                    // SpannableString を渡すと既定の下線が付かないので、明示的に掛ける(2.4)。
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
                    // この画面が送る文字はすべて 3 バイトなので、文字位置 = cursorByte / 3(D-5)。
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
        LinearLayout.LayoutParams kp = new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        kp.setMargins(dp(2), dp(2), dp(4), dp(2));
        candidateRow.addView(buildKatakanaButton(), kp);
        final int selected = out.selectedIndex >= 0 ? out.selectedIndex % PAGE_SIZE : -1;
        for (int i = 0; i < out.candidates.length; i++) {
            final int listIndex = i;
            Button button = new Button(this);
            button.setText((i + 1) + " " + out.candidates[i]);
            button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
            button.setAllCaps(false);
            button.setSingleLine(true);
            button.setPadding(dp(8), dp(4), dp(8), dp(4));
            SkinTheme s = skin();
            GradientDrawable cbg = new GradientDrawable();
            cbg.setColor(i == selected ? s.accentBg : s.candidateBg);
            cbg.setCornerRadius(dp(6));
            button.setBackground(cbg);
            button.setTextColor(i == selected ? s.accentText : s.candidateText);
            LinearLayout.LayoutParams cp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            cp.setMargins(dp(2), dp(2), dp(2), dp(2));
            button.setOnClickListener(view -> onCandidateTap(listIndex));
            candidateRow.addView(button, cp);
        }
        // 選んでいる候補が見える位置まで、自動でスクロールする(3.5)。先頭に「カナ」ボタンがあるため +1。
        candidateScroll.post(() -> {
            final int childIndex = selected + 1;
            if (selected >= 0 && childIndex < candidateRow.getChildCount()) {
                View child = candidateRow.getChildAt(childIndex);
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

    // サジェストの帯を更新する(1.)。空・変換中・入力なしなら消す。
    // 入力中(COMPOSING)なら先頭に「カナ」一発変換ボタンを出す。
    private void updateSuggestions(KanadeOutput out) {
        if (suggestPanel == null) {
            return;
        }
        if (out == null || out.preedit == null || out.preedit.isEmpty()
                || InputRules.modeOf(out.segments, out.preedit) != InputRules.COMPOSING) {
            clearSuggestions();
            return;
        }
        suggestPanel.setVisibility(View.VISIBLE);
        suggestPanel.removeAllViews();
        LinearLayout.LayoutParams kp = new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        kp.setMargins(dp(2), dp(2), dp(4), dp(2));
        suggestPanel.addView(buildKatakanaButton(), kp);
        if (out.suggestions == null) {
            return;
        }
        for (int i = 0; i < out.suggestions.length; i++) {
            final int index = i;
            Button button = new Button(this);
            button.setText(out.suggestions[i]);
            button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
            button.setAllCaps(false);
            button.setSingleLine(true);
            button.setPadding(dp(8), dp(4), dp(8), dp(4));
            SkinTheme s = skin();
            GradientDrawable sbg = new GradientDrawable();
            sbg.setColor(s.candidateBg);
            sbg.setCornerRadius(dp(6));
            button.setBackground(sbg);
            button.setTextColor(s.candidateText);
            LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            sp.setMargins(dp(2), dp(2), dp(2), dp(2));
            button.setOnClickListener(view -> onSuggestionTap(index));
            suggestPanel.addView(button, sp);
        }
    }

    private void clearSuggestions() {
        if (suggestPanel == null) {
            return;
        }
        suggestPanel.setVisibility(View.GONE);
        suggestPanel.removeAllViews();
    }

    // 入力なしの機能キーを、入力欄へそのまま効かせる(D-4)。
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

    // ---- 入力欄の切り替え・パスワード・途中のタップ(3.6・3.4) ----

    @Override
    public void onStartInput(EditorInfo attribute, boolean restarting) {
        super.onStartInput(attribute, restarting);
        enComposing.setLength(0);
        compositionTracker.reset();
        final int inputType = attribute == null ? 0 : attribute.inputType;
        final int options = attribute == null ? 0 : attribute.imeOptions;
        // パスワードと秘匿の欄では、サジェストを出さず、覚えない(8.)。
        fieldSensitive = InputRules.isSensitive(inputType, options);
        imeOptions = options;
        // 数字・電話・メール・URL・パスワードの欄では、キーで切り替えても lastUserMode を変えない(7.)。
        final int initialMode = InputRules.initialMode(inputType);
        fieldForcesMode = initialMode != KeyLayout.KANA;
        // ブラウザは別の欄に移るときも restarting を true にするので、欄の種類が変わったら選び直す。
        if (!restarting || initialMode != fieldInitialMode) {
            // 入力欄に合わせた最初のモード。普通の欄は、最後に自分で選んだモード(7.)。
            inputMode = initialMode == KeyLayout.KANA ? lastUserMode : initialMode;
        }
        fieldInitialMode = initialMode;
        emojiMode = false;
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
        enComposing.setLength(0);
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
        // 打っている途中で本文の別の場所をタップしたとき(D-13)。
        // 欄が打ちかけを捨てたと判定したときも、ここで確定してセッションを捨てる(2.4)。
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
        enComposing.setLength(0);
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
