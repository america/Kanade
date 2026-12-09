// KanadeSession.h
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "Composition.h"
#include "ConversionSession.h"
#include "Dictionary.h"
#include "KeyDispatch.h"
#include "LearningStore.h"
#include "RomajiConverter.h"
#include "SegmentedConverter.h"
#include "Suggester.h"

// Android の JNI から使う、入力・変換・候補選択・確定・バックスペースのセッション。
// fcitx5 の Engine の状態遷移(fcitx5/Engine.cpp:1225-1273・892-1223)を、fcitx5 にも JNI にも
// 依存しない形に写したもの。設計書: ~/.cache/factory/kanade-android/inputs/spec.md「3.2」。
//
// コアの型(KeyKind・InputMode・PreeditPart)は、グローバル名前空間(include/ に
// namespace kanade は無い)。このファイルの中だけが namespace kanade。
//
// 不変条件: session_ が非 nullptr ⇔ 変換中(showingCandidates)。fcitx5 の Engine と同じ。

namespace kanade {

// セッションに渡す 1 回の入力。fcitx5 の DecodedKey と違い、かな(多バイト)を text で運べる。
struct KeyInput {
    KeyKind kind = KeyKind::Other;
    std::string text;   // Letter・Punctuation: 打った文字(UTF-8。ASCII 1 文字か、かな・全角)
    int digit = -1;     // Digit: 0〜9
    bool keypad = false;
};

// 1 回の入力の結果(Android 側が画面に反映する物)。
struct SessionOutput {
    bool consumed = false;              // キーを握ったか(素通しなら false)
    std::string committed;              // 確定した文字列(無ければ空)
    std::string preedit;                // いまの入力中/変換中の文字列(無ければ空)
    size_t cursorByte = 0;              // preedit 内のカーソルのバイト位置
    std::vector<PreeditPart> segments;  // 変換中: 文節ごとの表記とフォーカス(入力中は空)
    std::vector<std::string> candidates;  // 変換中: フォーカス中の文節の、今のページの候補
    int selectedIndex = -1;             // 選択中の候補の、全体の通し番号(無ければ -1)
    int totalCandidates = 0;            // フォーカス中の文節の候補の総数
    std::string positionText;           // 「番号/総数」(候補が無ければ空)
    std::vector<std::string> suggestions;  // 入力中のサジェストの表記(最大3件)。変換中・秘匿の欄・0件は空
};

class KanadeSession {
public:
    // どれも借りるだけ(このセッションより長く生かす)。learning は nullptr 可。
    // learningPath は学習の保存先(空なら保存しない)。
    // learning は「Load 済み」の入れ物を借りるだけ。KanadeSession は learning_->Load() を呼ばない
    // (Load は Initialize 側が済ませる。KanadeSession がするのは Record と、learningPath_ への Save だけ)。
    // suggester は借りるだけ(このセッションより長く生かす)。nullptr 可(サジェスト無し)。
    // 既定 nullptr なので、既存の呼び出し(5引数)はそのまま通る。
    KanadeSession(const RomajiConverter& romaji,
                  const SegmentedConverter& converter,
                  const Dictionary& dictionary,
                  LearningStore* learning,
                  std::string learningPath,
                  const Suggester* suggester = nullptr);

    // 1 回の入力を処理して結果を返す。例外は外へ出さない。
    SessionOutput ProcessKey(const KeyInput& input);

    // サジェストの index 番目を確定して学習する(タップの確定)。
    SessionOutput CommitSuggestion(size_t index);

    // 入力欄の切り替え(全部捨てる)。fcitx5 の Engine::reset に当たる。
    void Reset();

    // パスワード・秘匿の欄か。true にすると、確定のときの学習をしない。
    void SetSensitive(bool sensitive);

    // 状態(テスト・JNI から読む)。
    const Composition& composition() const { return composition_; }
    // 型は既存の InputMode(4 状態)。返す値は Idle / Composing / Candidates の 3 つだけ
    // (Suggesting は返さない)。
    InputMode mode() const;
    bool showingCandidates() const { return session_ != nullptr; }
    const ConversionSession* session() const { return session_.get(); }

private:
    void AppendKey(Composition& c, const KeyInput& input);
    void StartConversion();
    void ChooseInFocused(int index);
    void CommitConversion();
    void CommitAndReset(const std::string& text);
    void SyncSelectionAndCommit();
    bool LearnTypedText(const std::string& text);
    void DeleteBeforeCursor();
    void FocusSegment(KeyAction action);
    void MoveCandidate(int (*move)(int, int));
    void PerformAction(KeyAction action, const KeyInput& input);
    void RefreshSuggestions();
    SessionOutput BuildOutput(bool consumed);

    const RomajiConverter& romaji_;
    const SegmentedConverter& converter_;
    const Dictionary& dictionary_;
    LearningStore* learning_;      // 借りるだけ(Load 済み)。nullptr 可
    std::string learningPath_;     // 学習の保存先(空なら Save しない)
    bool sensitive_ = false;
    std::string committed_;  // 直近の ProcessKey の確定文字列(BuildOutput が読む)

    const Suggester* suggester_ = nullptr;  // 借りるだけ
    std::vector<Suggestion> suggestions_;   // 直近のサジェスト(CommitSuggestion が読む)

    Composition composition_;  // コンストラクタの romaji で作る(借りたまま)
    std::unique_ptr<ConversionSession> session_;  // 非 nullptr ⇔ 変換中(showingCandidates)
};

}  // namespace kanade
