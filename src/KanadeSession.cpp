#include "../include/KanadeSession.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <utility>

#include "../include/CandidateBuilder.h"
#include "../include/CandidatePager.h"

namespace kanade {

namespace {

// UTF-8 の1文字の符号位置。壊れた並びは、そのバイトの値(fcitx5/Engine.cpp:60-84 と同じ)。
uint32_t DecodeUtf8(const std::string& text, size_t index, size_t* next) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(text.data()) + index;
    const size_t remaining = text.size() - index;
    size_t length = 1;
    uint32_t code = bytes[0];
    if ((bytes[0] & 0xE0) == 0xC0) {
        length = 2;
        code = bytes[0] & 0x1F;
    } else if ((bytes[0] & 0xF0) == 0xE0) {
        length = 3;
        code = bytes[0] & 0x0F;
    } else if ((bytes[0] & 0xF8) == 0xF0) {
        length = 4;
        code = bytes[0] & 0x07;
    }
    if (length > remaining) {
        length = 1;
        code = bytes[0];
    }
    for (size_t i = 1; i < length; ++i) {
        code = (code << 6) | (bytes[i] & 0x3F);
    }
    *next = index + length;
    return code;
}

// 英字を含む読みの変換(fcitx5/Engine.cpp:344-357 と同じ)。辞書にも文の変換にも渡さず、
// 読みそのものを、1件の候補にする(learnable = false)。
class SingleReadingSource : public SegmentCandidateSource {
public:
    explicit SingleReadingSource(std::string reading) : reading_(std::move(reading)) {}

    std::vector<CandidateEntry> Entries(const std::string&,
                                        const std::string&) const override {
        return {CandidateEntry{reading_, false}};
    }

private:
    std::string reading_;
};

// 上段の数字を、入力中の文字列に入れるときの全角の字(fcitx5/Engine.cpp:359-367 と同じ)。
std::string FullWidthDigit(int digit) {
    static const char* kFullWidth[10] = {"０", "１", "２", "３", "４",
                                         "５", "６", "７", "８", "９"};
    if (digit < 0 || digit > 9) {
        return "";
    }
    return kFullWidth[digit];
}

// 数字キーの、かなのモードでの字(fcitx5/Engine.cpp:369-378 と同じ)。テンキーは半角、上段は全角。
std::string DigitText(int digit, bool keypad) {
    if (keypad) {
        if (digit < 0 || digit > 9) {
            return "";
        }
        return std::string(1, static_cast<char>('0' + digit));
    }
    return FullWidthDigit(digit);
}

}  // namespace

KanadeSession::KanadeSession(const RomajiConverter& romaji,
                             const SegmentedConverter& converter,
                             const Dictionary& dictionary,
                             LearningStore* learning,
                             std::string learningPath,
                             const Suggester* suggester)
    : romaji_(romaji),
      converter_(converter),
      dictionary_(dictionary),
      learning_(learning),
      learningPath_(std::move(learningPath)),
      suggester_(suggester),
      composition_(romaji) {}

InputMode KanadeSession::mode() const {
    if (session_ != nullptr) {
        return InputMode::Candidates;
    }
    return composition_.Empty() ? InputMode::Idle : InputMode::Composing;
}

void KanadeSession::Reset() {
    composition_.Clear();
    session_.reset();
    suggestions_.clear();
}

void KanadeSession::SetSensitive(bool sensitive) { sensitive_ = sensitive; }

SessionOutput KanadeSession::ProcessKey(const KeyInput& input) {
    // この関数は例外を外へ出さない(include/KanadeSession.h:61)。辞書・変換・学習・
    // 文字列の確保(std::bad_alloc など)が失敗しても、空の結果を返して呼び出し元を守る。
    try {
        committed_.clear();

        const InputMode currentMode = mode();

        // fcitx5/Engine.cpp:1250-1264: 英字を含む入力中の Space は、末尾が空白でない、または
        // カーソルが末尾にないとき、空白を英字として足す(変換しない)。
        KeyInput decoded = input;
        if ((decoded.kind == KeyKind::Space || decoded.kind == KeyKind::ShiftSpace) &&
            currentMode == InputMode::Composing) {
            const std::string text = composition_.Preedit();
            const bool atEnd = composition_.CursorByte() == text.size();
            const bool endsWithBlank = !text.empty() && text.back() == ' ';
            if (composition_.EnglishMode() && (!endsWithBlank || !atEnd)) {
                decoded.kind = KeyKind::Letter;
                decoded.text = " ";
            }
        }

        const KeyAction action = DecideKeyAction(currentMode, decoded.kind);
        if (action == KeyAction::PassThrough) {
            RefreshSuggestions();
            return BuildOutput(false);
        }

        PerformAction(action, decoded);
        RefreshSuggestions();
        return BuildOutput(true);
    } catch (const std::exception&) {
        return SessionOutput{};
    } catch (...) {
        return SessionOutput{};
    }
}

// fcitx5/Engine.cpp:694-748 の写し(画面の部分を除く)。今の入力からサジェストを作り直す。
// 変換中・秘匿の欄では出さない。個人用の辞書の RefreshUserDictionary は呼ばない
// (Android には個人用の辞書を更新する画面が無いため。設計 D4)。
void KanadeSession::RefreshSuggestions() {
    suggestions_.clear();
    if (suggester_ == nullptr || sensitive_ || session_ != nullptr) {
        return;
    }
    SuggestQuery query;
    if (!MakeSuggestQuery(composition_, &query)) {
        return;
    }
    suggestions_ = suggester_->Suggest(query);
}

// fcitx5/Engine.cpp:798-809 の写し。サジェストの index 番目を確定して、(読み, 表記)を学習する。
SessionOutput KanadeSession::CommitSuggestion(size_t index) {
    // 範囲外(負の jint を size_t にした物を含む)と秘匿の欄では何もしない。
    if (sensitive_ || index >= suggestions_.size()) {
        return SessionOutput{};
    }
    const Suggestion suggestion = suggestions_[index];
    bool recorded = false;
    if (!sensitive_ && learning_ != nullptr) {
        recorded = learning_->Record(suggestion.reading, suggestion.surface);
    }
    if (recorded && !learningPath_.empty() && learning_ != nullptr) {
        learning_->Save(learningPath_);
    }
    CommitAndReset(suggestion.surface);
    RefreshSuggestions();
    return BuildOutput(true);
}

// fcitx5/Engine.cpp:385-401 の写しに、かな(多バイトの text)を足したもの。
// 1キー足す。Digit はテンキーなら半角、上段で英字のモードなら半角、それ以外は全角。
void KanadeSession::AppendKey(Composition& c, const KeyInput& input) {
    if (input.kind == KeyKind::Digit) {
        if (input.keypad) {
            c.InsertLiteral(DigitText(input.digit, true));
        } else if (c.EnglishMode()) {
            if (input.digit >= 0 && input.digit <= 9) {
                c.Type(static_cast<char>('0' + input.digit));
            }
        } else {
            c.InsertLiteral(DigitText(input.digit, false));
        }
        return;
    }
    if (input.kind == KeyKind::Punctuation && input.keypad) {
        if (!input.text.empty()) {
            c.InsertLiteral(std::string(1, input.text[0]));
        }
        return;
    }
    if (input.text.empty()) {
        return;
    }
    if (input.text.size() == 1) {
        // ASCII 1 文字: ローマ字変換(大文字なら英字のモードへ)。かなは、この道を通らない。
        c.Type(input.text[0]);
        return;
    }
    // 多バイト(かな・全角): かな直接入力。
    c.InsertLiteral(input.text);
}

// fcitx5/Engine.cpp:524-557 の写し。
void KanadeSession::StartConversion() {
    // 個人用の辞書を読んでおく(const 参照を借りているが、これはキャッシュの更新なので、
    // 論理的には読み取りと同じ。fcitx5/Engine.cpp:525 と同じ)。
    const_cast<Dictionary&>(dictionary_).RefreshUserDictionary();

    const std::string reading = composition_.Reading();

    std::unique_ptr<ConversionSession> session;
    if (composition_.ContainsEnglish()) {
        // 英字を含む読みは、Split を通さず、1文節(読み = 表記)にする。
        std::vector<SegmentSpec> segments;
        segments.push_back(SegmentSpec{reading, reading});
        SingleReadingSource source(reading);
        session = std::make_unique<ConversionSession>(std::move(segments), source);
    } else {
        session = std::make_unique<ConversionSession>(converter_.Split(reading), converter_);
    }

    if (!session->Valid()) {
        return;
    }

    // 文節が1つで、候補が無いときは、表示の字をそのまま確定する。
    if (session->SegmentCount() == 1 && session->FocusedEntries().empty()) {
        CommitAndReset(composition_.Preedit());
        return;
    }

    session_ = std::move(session);
}

// fcitx5/Engine.cpp:599-616 の写し(画面の作り直しを除く)。
void KanadeSession::ChooseInFocused(int index) {
    if (session_ == nullptr || !session_->Valid() || index < 0) {
        return;
    }
    if (!session_->SelectInFocused(static_cast<size_t>(index))) {
        return;
    }
    if (session_->FocusIndex() + 1 >= session_->SegmentCount()) {
        // 最後の文節: 全文節を確定する。
        CommitConversion();
        return;
    }
    // 次の文節へ進む。
    session_->FocusNext();
}

// fcitx5/Engine.cpp:618-639 の写し。
void KanadeSession::CommitConversion() {
    if (session_ == nullptr || !session_->Valid()) {
        return;
    }
    const std::vector<CommittedSegment> result = session_->Result();
    std::string text;
    bool recorded = false;
    const bool learn = !sensitive_;
    for (const CommittedSegment& segment : result) {
        text += segment.surface;
        if (segment.learnable && learn && learning_ != nullptr) {
            if (learning_->Record(segment.reading, segment.surface)) {
                recorded = true;
            }
        }
    }
    if (recorded && !learningPath_.empty() && learning_ != nullptr) {
        learning_->Save(learningPath_);
    }
    CommitAndReset(text);
}

// fcitx5/Engine.cpp:641-651 の写し(画面の部分を除く)。
void KanadeSession::CommitAndReset(const std::string& text) {
    committed_ = text;
    composition_.Clear();
    session_.reset();
}

// fcitx5/Engine.cpp:1026-1038 の写し。外の候補リストが無いので、選択の同期は要らない。
void KanadeSession::SyncSelectionAndCommit() {
    if (session_ != nullptr && session_->Valid()) {
        CommitConversion();
    } else {
        CommitAndReset(composition_.Preedit());
    }
}

// fcitx5/Engine.cpp:824-866 の写し。変換せずに確定した文字列の学習。
bool KanadeSession::LearnTypedText(const std::string& text) {
    if (learning_ == nullptr) {
        return false;
    }
    // 文字が、ひらがな、ー、、。？！「」 だけで、ひらがなを1文字以上含み、
    // 両端が 、。？！ でない文字列。長さは 1024 バイトまで。
    if (text.empty() || text.size() > 1024) {
        return false;
    }
    const auto isOuterPunctuation = [](uint32_t code) {
        return code == 0x3001 || code == 0x3002 || code == 0xFF1F || code == 0xFF01;
    };
    bool hasHiragana = false;
    uint32_t first = 0;
    uint32_t last = 0;
    for (size_t i = 0; i < text.size();) {
        size_t next = i;
        const uint32_t code = DecodeUtf8(text, i, &next);
        if (i == 0) {
            first = code;
        }
        last = code;
        const bool hiragana = code >= 0x3041 && code <= 0x3096;
        const bool allowed = hiragana || code == 0x30FC ||  // ー
                             code == 0x3001 || code == 0x3002 || code == 0xFF1F ||
                             code == 0xFF01 || code == 0x300C || code == 0x300D;
        if (!allowed) {
            return false;
        }
        if (hiragana) {
            hasHiragana = true;
        }
        i = next;
    }
    if (!hasHiragana || isOuterPunctuation(first) || isOuterPunctuation(last)) {
        return false;
    }
    if (!learning_->Record(text, text)) {
        return false;
    }
    if (!learningPath_.empty()) {
        learning_->Save(learningPath_);
    }
    return true;
}

// fcitx5/Engine.cpp:885-890 の写し(サジェストを除く)。
// カーソルの左の1文字を消して、変換を閉じる。変換中(Candidates)の Backspace・Delete は
// KeyDispatch が CloseCandidates にするので、ここへは来ない(src/KeyDispatch.cpp:118-124)。
void KanadeSession::DeleteBeforeCursor() {
    composition_.Backspace();
    session_.reset();
}

// fcitx5/Engine.cpp:1185-1222 の写し(外の候補リストの同期と作り直しを除く)。
void KanadeSession::FocusSegment(KeyAction action) {
    if (session_ == nullptr || !session_->Valid()) {
        return;
    }
    switch (action) {
    case KeyAction::FocusPreviousSegment:
        session_->FocusPrevious();
        break;
    case KeyAction::FocusNextSegment:
        session_->FocusNext();
        break;
    case KeyAction::FocusFirstSegment:
        session_->FocusFirst();
        break;
    case KeyAction::FocusLastSegment:
        session_->FocusLast();
        break;
    default:
        break;
    }
}

// CandidateNav::Next/Previous/Page 相当。外の候補リストの代わりに、session の選択を動かす。
void KanadeSession::MoveCandidate(int (*move)(int, int)) {
    if (session_ == nullptr || !session_->Valid()) {
        return;
    }
    const int total = static_cast<int>(session_->FocusedEntries().size());
    const int selected = static_cast<int>(session_->FocusedSelectedIndex());
    const int next = move(selected, total);
    if (next >= 0 && next < total) {
        session_->SelectInFocused(static_cast<size_t>(next));
    }
}

// fcitx5/Engine.cpp:892-1223 の写し(サジェストを除く)。
void KanadeSession::PerformAction(KeyAction action, const KeyInput& input) {
    const std::string text = composition_.Preedit();

    switch (action) {
    case KeyAction::PassThrough:
        return;
    case KeyAction::AppendLetter:
        AppendKey(composition_, input);
        break;
    case KeyAction::CommitSelectedThenAppend:
        // 変換中なら、全文節を確定してから、英字・句読点を新しい入力の先頭に入れる。
        SyncSelectionAndCommit();
        AppendKey(composition_, input);
        break;
    case KeyAction::CommitFullWidthSpace:
        // 入力なしの Space: 全角の空白を確定する。学習しない。
        CommitAndReset("　");
        break;
    case KeyAction::ShowCandidates:
        // 英字を含む読みで、末尾に空白があれば、それを消してから変換を始める。
        if (composition_.ContainsEnglish()) {
            composition_.RemoveTrailingBlank();
        }
        if (composition_.Empty()) {
            session_.reset();
            break;
        }
        StartConversion();
        break;
    case KeyAction::NextCandidate:
        MoveCandidate(&CandidatePager::Next);
        break;
    case KeyAction::PreviousCandidate:
        MoveCandidate(&CandidatePager::Previous);
        break;
    case KeyAction::NextPage:
        MoveCandidate(&CandidatePager::NextPage);
        break;
    case KeyAction::PreviousPage:
        MoveCandidate(&CandidatePager::PreviousPage);
        break;
    case KeyAction::SelectByDigit:
        {
            int index = -1;
            if (session_ != nullptr && session_->Valid()) {
                index = CandidatePager::IndexForDigit(
                    static_cast<int>(session_->FocusedSelectedIndex()),
                    static_cast<int>(session_->FocusedEntries().size()), input.digit);
            }
            if (index >= 0) {
                ChooseInFocused(index);
            } else {
                // 0 と、ページに無い番号は、選択中(全文節)を確定して、
                // 数字を新しい入力中の文字列に足す。数字は確定しない。
                SyncSelectionAndCommit();
                composition_.InsertLiteral(DigitText(input.digit, input.keypad));
            }
        }
        break;
    case KeyAction::CommitHiragana:
        // 変換せずに確定した文字列は、表示の字 = 表記 として学習する。
        if (!sensitive_) {
            LearnTypedText(text);
        }
        CommitAndReset(text);
        break;
    case KeyAction::CommitKatakana:
        {
            const std::string reading = composition_.Reading();
            const std::string katakana = romaji_.ToKatakana(reading);
            if (!sensitive_ && learning_ != nullptr && !reading.empty()) {
                if (learning_->Record(reading, katakana) && !learningPath_.empty()) {
                    learning_->Save(learningPath_);
                }
            }
            CommitAndReset(katakana);
        }
        break;
    case KeyAction::CommitSelected:
        SyncSelectionAndCommit();
        break;
    case KeyAction::ClearAll:
        composition_.Clear();
        session_.reset();
        break;
    case KeyAction::CloseCandidates:
        // 変換を閉じて、入力中に戻る。入力中の文字列は、変換の前のまま。
        session_.reset();
        break;
    case KeyAction::DeleteBeforeCursor:
        DeleteBeforeCursor();
        break;
    case KeyAction::DeleteAtCursor:
        composition_.Delete();
        break;
    case KeyAction::MoveCursorLeft:
        composition_.MoveLeft();
        break;
    case KeyAction::MoveCursorRight:
        composition_.MoveRight();
        break;
    case KeyAction::MoveCursorHome:
        composition_.MoveHome();
        break;
    case KeyAction::MoveCursorEnd:
        composition_.MoveEnd();
        break;
    case KeyAction::FocusPreviousSegment:
    case KeyAction::FocusNextSegment:
    case KeyAction::FocusFirstSegment:
    case KeyAction::FocusLastSegment:
        // 動かなくても、キーは握る。
        FocusSegment(action);
        break;
    default:
        // サジェスト専用の動作(この段では起きない)は、何もしない。
        break;
    }
}

// fcitx5 の updatePreedit/updateConversionPreedit/populateCandidateList の画面反映を、
// SessionOutput に置き換えたもの。
SessionOutput KanadeSession::BuildOutput(bool consumed) {
    SessionOutput output;
    output.consumed = consumed;
    output.committed = committed_;

    if (session_ != nullptr && session_->Valid()) {
        output.segments = session_->Preedit();
        output.preedit.clear();
        for (const PreeditPart& part : output.segments) {
            output.preedit += part.text;
        }
        output.cursorByte = session_->FocusedStartByte();

        const std::vector<CandidateEntry>& entries = session_->FocusedEntries();
        output.totalCandidates = static_cast<int>(entries.size());
        if (entries.empty()) {
            output.selectedIndex = -1;
            output.positionText = "";
            return output;
        }

        const int selected = static_cast<int>(session_->FocusedSelectedIndex());
        output.selectedIndex = selected;
        const int start = CandidatePager::PageOf(selected) * CandidatePager::kPageSize;
        const int pageSize = CandidatePager::PageSizeAt(selected, output.totalCandidates);
        output.candidates.reserve(static_cast<size_t>(pageSize));
        for (int i = 0; i < pageSize; ++i) {
            const int index = start + i;
            if (index >= 0 && index < output.totalCandidates) {
                output.candidates.push_back(entries[static_cast<size_t>(index)].text);
            }
        }
        output.positionText =
            CandidatePager::PositionText(selected, output.totalCandidates);
        return output;
    }

    // 入力中(変換していない)。
    output.preedit = composition_.Preedit();
    output.cursorByte = composition_.CursorByte();
    output.selectedIndex = -1;
    output.totalCandidates = 0;
    // 入力中のサジェストの表記(変換中・秘匿の欄・0件では空)。
    output.suggestions.reserve(suggestions_.size());
    for (const Suggestion& suggestion : suggestions_) {
        output.suggestions.push_back(suggestion.surface);
    }
    return output;
}

}  // namespace kanade
