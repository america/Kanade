// Engine.h
#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include <fcitx/addonfactory.h>
#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>

#include "../include/CandidateBuilder.h"
#include "../include/Composition.h"
#include "../include/ConversionEngine.h"
#include "../include/ConversionSession.h"
#include "../include/Dictionary.h"
#include "../include/KeyDispatch.h"
#include "../include/LearningStore.h"
#include "../include/MozcData.h"
#include "../include/RomajiConverter.h"
#include "../include/SegmentedConverter.h"
#include "../include/SentenceConverter.h"
#include "../include/Suggester.h"
#include "CandidateNav.h"

namespace fcitx {
class Instance;
}  // namespace fcitx

namespace kanade {

// KeyDispatch から見た、押された1つのキー。キーの種類と、動作に要る文字か数字。
// DecodeKey()(Engine.cpp)が作る。
struct DecodedKey {
    KeyKind kind = KeyKind::Other;
    char letter = 0;  // Letter・Punctuation: 打った ASCII の1文字
    int digit = -1;   // Digit: 0-9
    bool keypad = false;  // Digit・Punctuation: テンキーのキーか
};

// サジェストの表示状態。
struct SuggestionSession {
    std::vector<Suggestion> items;
    bool predictions = false;  // 予測の一覧(選択あり)か、窓(選択なし)か
    int selected = 0;          // predictions のときの、選択中の添字
};

// InputContext ごとの状態。打っている途中のローマ字と、候補を表示中か
// 入力中かを持つ。
//
// 不変条件: session が非 nullptr ⇔ showingCandidates が true。
// showingCandidates への代入は、BeginConversion・EndConversion の中の2行だけ。
//
// サジェスト: suggestions が非 nullptr のとき、サジェストの
// 一覧が出ている。predictions が真なら、予測の一覧(Tab・↓。選択あり)。偽なら、窓(選択なし)。
// 変換中(session)とは、同時に持たない。
class EngineState : public fcitx::InputContextProperty {
public:
    explicit EngineState(const RomajiConverter &romaji) : composition(romaji) {}

    // session を持って、変換中にする。
    void BeginConversion(std::unique_ptr<ConversionSession> session) {
        session_ = std::move(session);
        showingCandidates = true;
        suggestions.reset();
    }
    // session を捨てて、変換中でなくする。変換中でなくても呼んでよい。
    void EndConversion() {
        session_ = nullptr;
        showingCandidates = false;
    }

    // サジェストの一覧を、持つ・捨てる。
    void ShowSuggestions(SuggestionSession session) {
        suggestions = std::make_unique<SuggestionSession>(std::move(session));
    }
    void ClearSuggestions() { suggestions.reset(); }

    // 変換中のセッション(文節の並び・フォーカス・選択)。変換中でなければ nullptr。
    ConversionSession *session() const { return session_.get(); }

    Composition composition;    // 入力中の文字列(preedit)。ローマ字の生の綴りも、この中。
    bool showingCandidates = false;
    std::unique_ptr<SuggestionSession> suggestions;  // サジェストの一覧。無ければ nullptr

private:
    std::unique_ptr<ConversionSession> session_;
};

class Engine : public fcitx::InputMethodEngineV2 {
public:
    explicit Engine(fcitx::Instance *instance);

    void keyEvent(const fcitx::InputMethodEntry &entry,
                  fcitx::KeyEvent &keyEvent) override;
    void reset(const fcitx::InputMethodEntry &entry,
               fcitx::InputContextEvent &event) override;

    // SegmentCandidateWord::select() から呼ぶ。候補のクラスが無名の名前空間にあるので、
    // public にしている。
    // 文節の候補をマウスで選んだとき: chooseInFocused(添字) と同じ。
    void onSegmentCandidateSelected(fcitx::InputContext *ic, int index);

    // サジェストの候補をマウスで選んだとき。窓なら、予測の一覧に入って、その候補を選ぶ。
    // 予測の一覧なら、その候補を選ぶだけ(確定しない)。文節の候補クラスと同じ理由で、公開する。
    void onSuggestionSelected(fcitx::InputContext *ic, int index);

private:
    void updatePreedit(fcitx::InputContext *ic, EngineState *state);

    // 変換中の preedit。全文節の表記を、フォーカス中だけ HighLight で載せ、カーソルを
    // フォーカス中の文節の先頭(バイト)に置く。
    void updateConversionPreedit(fcitx::InputContext *ic, EngineState *state, bool rehighlight = true);

    // 入力中に Space。文節のセッションを作って、候補リストと preedit を出す。
    void startConversion(fcitx::InputContext *ic, EngineState *state);

    // フォーカス中の文節の候補リストを作り直して、選択位置を session に合わせる。
    void populateCandidateList(fcitx::InputContext *ic, EngineState *state);

    // フォーカスが動いた・選択が変わったあとの作り直し(候補リストと preedit)。
    // syncSelection が true のとき、今の候補リストの選択位置を session へ反映してから作り直す。
    void refocusAndShow(fcitx::InputContext *ic, EngineState *state, bool syncSelection = true);

    // 数字キー・マウスの候補選択。選んで、最後の文節でなければ次の文節へ進む。
    void chooseInFocused(fcitx::InputContext *ic, EngineState *state, int index);

    // 全文節を確定して、文節ごとに学習する。
    void commitConversion(fcitx::InputContext *ic, EngineState *state);

    void commitAndReset(fcitx::InputContext *ic, EngineState *state,
                         const std::string &text);

    // KeyAction を1つ実行する。PassThrough は何もしない。
    void performAction(fcitx::InputContext *ic, EngineState *state,
                       KeyAction action, const DecodedKey &decoded);

    // 選んでいる候補の、全体での番号。無ければ -1。
    int selectedIndex(fcitx::InputContext *ic);

    // 確定・取り消しのあと、アプリ側の preedit を消す。
    // inputPanel().reset() のあとに呼ぶ。
    void clearPreedit(fcitx::InputContext *ic);

    // カーソルの左の1文字を消す(Backspace)。
    void deleteBeforeCursor(fcitx::InputContext *ic, EngineState *state);

    // ---- サジェスト ----

    // 入力中に候補があるかを調べて、窓(選択なし)を出し直す。窓が要らないときは、閉じる。
    // predictionsSelected は、予測の一覧から戻ったときの選択(続けて予測を開き直すとき)。-1 なら窓。
    void refreshSuggestions(fcitx::InputContext *ic, EngineState *state,
                            int predictionsSelected = -1);

    // 窓・予測の一覧の preedit。予測の一覧では、選択中の候補の表記を HighLight で載せる。
    void updateSuggestionPreedit(fcitx::InputContext *ic, EngineState *state);

    // Tab・↓: 予測の一覧を開く。窓の先頭の候補を、選択に置く。
    void showPredictions(fcitx::InputContext *ic, EngineState *state);

    // 予測の一覧で、選択を添字 index にする。範囲外なら何もしない。
    void selectPrediction(fcitx::InputContext *ic, EngineState *state, int index);

    // 予測の一覧の選択中を確定する(候補の読みで学習する)。
    void commitPrediction(fcitx::InputContext *ic, EngineState *state);

    // 候補の表記と読みを確定する。学習できたら、学習ファイルに保存する。
    void commitSuggestion(fcitx::InputContext *ic, EngineState *state, const Suggestion &suggestion);

    // 入力中の文字列を確定せずに(変換せずに)Enter で確定したときの学習。記録したら true。
    bool learnTypedText(const std::string &text);

    // この入力欄では、サジェストと学習をしないか(パスワード・秘匿の欄)。
    static bool IsSensitive(fcitx::InputContext *ic);

    Dictionary dictionary_;
    LearningStore learning_;  // conversionEngine_(下)より前に宣言する
    // 文の変換のデータと変換器。これも conversionEngine_ より前に宣言する。
    // conversionEngine_ が変換器を借りるため(先に宣言した物が最後に壊れるので、
    // 長生きする)。
    std::string mozcError_;  // mozcData_ を読めなかった理由(ログにだけ使う)
    std::unique_ptr<MozcData> mozcData_;
    std::unique_ptr<MozcSentenceConverter> sentenceConverter_;
    ConversionEngine conversionEngine_;
    RomajiConverter romajiConverter_;
    // 文節の変換。上の辞書・学習・データ・変換器・ローマ字を、すべて借りる。宣言は、それらのあと
    // (破棄は逆順)。SentenceAnalyzer は sentenceConverter_.get()、BoundaryRules は
    // mozcData_->boundaryRules() を、メンバー初期化のときに借りる。どちらも nullptr 可。
    SegmentedConverter segmentedConverter_;
    // サジェスト。上の辞書・学習・データ・変換器(analyzer)・ローマ字を、すべて
    // 借りる。宣言は、それらのあと(破棄は逆順)。
    Suggester suggester_;
    fcitx::FactoryFor<EngineState> factory_;
    fcitx::Instance *instance_;
    std::string learningPath_;
};

class EngineFactory : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override;
};

}  // namespace kanade
