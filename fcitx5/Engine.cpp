#include "Engine.h"

#include <fcitx-utils/key.h>
#include <fcitx-utils/log.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx/text.h>

#include <cstddef>
#include <cstdlib>
#include <memory>
#include <utility>
#include <vector>

namespace kanade {

namespace {

// The dictionary is installed alongside the addon's data directory.
const char *kDictionaryPath = "/usr/share/fcitx5/kanade/SKK-JISYO.L";

// The dictionary path: KANADE_DICTIONARY if it is set and not empty,
// otherwise the installed dictionary.
std::string DictionaryPathFromEnvironment() {
    const char *path = std::getenv("KANADE_DICTIONARY");
    if (path != nullptr && path[0] != '\0') {
        return path;
    }
    return kDictionaryPath;
}

// Where learning data is saved. Along with DictionaryPathFromEnvironment(),
// this reads the environment; the decision itself lives in
// LearningStore::DefaultPath().
std::string LearningPathFromEnvironment() {
    const char *xdg = std::getenv("XDG_DATA_HOME");
    const char *home = std::getenv("HOME");
    return LearningStore::DefaultPath(xdg != nullptr ? xdg : "",
                                      home != nullptr ? home : "");
}

// Where the sentence conversion data (Mozc) is: KANADE_MOZC_DATA if it is
// set and not empty, otherwise the place that MozcData::DefaultDir() decides.
std::string MozcPathFromEnvironment() {
    const char *path = std::getenv("KANADE_MOZC_DATA");
    if (path != nullptr && path[0] != '\0') {
        return path;
    }
    const char *xdg = std::getenv("XDG_DATA_HOME");
    const char *home = std::getenv("HOME");
    return MozcData::DefaultDir(xdg != nullptr ? xdg : "",
                                home != nullptr ? home : "");
}

// UTF-8 の1文字の符号位置。壊れた並びは、そのバイトの値(Composition と同じ読み方)。
uint32_t DecodeUtf8(const std::string &text, size_t index, size_t *next) {
    const auto *bytes = reinterpret_cast<const unsigned char *>(text.data()) + index;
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

// Numbers on the top row and on the numpad, in the 1 2 3 4 5 6 7 8 9 0
// order used by the selection labels. Each entry pairs the top-row digit
// with its numpad (KP_*) equivalent, since a physical numpad key sends a
// different keysym.
const fcitx::KeySym kDigitKeys[10][2] = {
    {FcitxKey_1, FcitxKey_KP_1}, {FcitxKey_2, FcitxKey_KP_2},
    {FcitxKey_3, FcitxKey_KP_3}, {FcitxKey_4, FcitxKey_KP_4},
    {FcitxKey_5, FcitxKey_KP_5}, {FcitxKey_6, FcitxKey_KP_6},
    {FcitxKey_7, FcitxKey_KP_7}, {FcitxKey_8, FcitxKey_KP_8},
    {FcitxKey_9, FcitxKey_KP_9}, {FcitxKey_0, FcitxKey_KP_0},
};

// The digit (0-9) of a digit key, or -1. `keypad` is set when the key is a
// numpad key (KP_*).
int DigitOf(const fcitx::Key &key, bool *keypad) {
    for (size_t i = 0; i < sizeof(kDigitKeys) / sizeof(kDigitKeys[0]); ++i) {
        if (key.check(kDigitKeys[i][0])) {
            if (keypad != nullptr) {
                *keypad = false;
            }
            return static_cast<int>((i + 1) % 10);
        }
        if (key.check(kDigitKeys[i][1])) {
            if (keypad != nullptr) {
                *keypad = true;
            }
            return static_cast<int>((i + 1) % 10);
        }
    }
    return -1;
}

// Converts an fcitx5 key into what KeyDispatch needs. The order of the
// checks is fixed by the design document (2.3, ime-project-edit.md 4.2).
// `rawKey` is used only for CapsLock (4-5): key() has no CapsLock.
DecodedKey DecodeKey(const fcitx::Key &key, const fcitx::Key &rawKey) {
    DecodedKey decoded;

    // Keys with Ctrl, Alt or Super always go through to the application.
    if (key.states().testAny(fcitx::KeyStates{
            fcitx::KeyState::Ctrl, fcitx::KeyState::Alt,
            fcitx::KeyState::Super})) {
        return decoded;
    }

    // CapsLock が付いた英字は、素通し(4-5)。key() には届かないので、rawKey() で見る。
    const bool capsLock = rawKey.states().test(fcitx::KeyState::CapsLock);

    if (!capsLock && key.isSimple() && key.sym() >= FcitxKey_a &&
        key.sym() <= FcitxKey_z) {
        decoded.kind = KeyKind::Letter;
        decoded.letter = static_cast<char>(key.sym());
        return decoded;
    }

    // 大文字(4-1・4-2): Shift は key() では取り除かれる。Ctrl・Alt・Super は上で除いた。
    if (!capsLock && key.sym() >= FcitxKey_A && key.sym() <= FcitxKey_Z) {
        decoded.kind = KeyKind::Letter;
        decoded.letter = static_cast<char>(key.sym());
        return decoded;
    }

    // , . ? ! [ ] は、入力中の文字列に入る(句読点。Stage B)。
    // 記号の段(spec.md 2.・3.)で、句読点以外の記号も、同じように入れる。`/` は中黒、
    // `\`(と yen)は ￥、`'` と `"` は閉じ側。テンキーの記号は、半角の1文字。
    // Shift は許可する(? と ! が付いて届く)。CapsLock・NumLock は無視する。
    const fcitx::KeySym sym = key.sym();
    const fcitx::KeyStates allowed{fcitx::KeyState::Shift,
                                   fcitx::KeyState::CapsLock,
                                   fcitx::KeyState::NumLock};
    if (key.states().unset(allowed) == fcitx::KeyState::NoState) {
        if (sym == FcitxKey_comma || sym == FcitxKey_period ||
            sym == FcitxKey_question || sym == FcitxKey_exclam ||
            sym == FcitxKey_bracketleft || sym == FcitxKey_bracketright) {
            decoded.kind = KeyKind::Punctuation;
            decoded.letter = static_cast<char>(sym);
            return decoded;
        }
        // 記号(句読点6キーと `-` 以外。記号の表のとおり。yen は backslash と同じ)。
        static const fcitx::KeySym kSymbolSyms[] = {
            FcitxKey_quotedbl,   FcitxKey_numbersign, FcitxKey_dollar,
            FcitxKey_percent,    FcitxKey_ampersand,  FcitxKey_apostrophe,
            FcitxKey_parenleft,  FcitxKey_parenright, FcitxKey_asterisk,
            FcitxKey_plus,       FcitxKey_slash,      FcitxKey_colon,
            FcitxKey_semicolon,  FcitxKey_less,       FcitxKey_equal,
            FcitxKey_greater,    FcitxKey_at,         FcitxKey_backslash,
            FcitxKey_yen,        FcitxKey_asciicircum, FcitxKey_underscore,
            FcitxKey_grave,      FcitxKey_braceleft,  FcitxKey_bar,
            FcitxKey_braceright, FcitxKey_asciitilde,
        };
        for (const fcitx::KeySym symbolSym : kSymbolSyms) {
            if (sym == symbolSym) {
                decoded.kind = KeyKind::Punctuation;
                decoded.letter = symbolSym == FcitxKey_yen
                                     ? '\\'
                                     : static_cast<char>(symbolSym);
                return decoded;
            }
        }
        // テンキーの記号(KP_*)。半角の1文字を、入力に足す。
        char keypadLetter = 0;
        switch (sym) {
        case FcitxKey_KP_Divide:
            keypadLetter = '/';
            break;
        case FcitxKey_KP_Multiply:
            keypadLetter = '*';
            break;
        case FcitxKey_KP_Subtract:
            keypadLetter = '-';
            break;
        case FcitxKey_KP_Add:
            keypadLetter = '+';
            break;
        case FcitxKey_KP_Decimal:
            keypadLetter = '.';
            break;
        case FcitxKey_KP_Equal:
            keypadLetter = '=';
            break;
        default:
            break;
        }
        if (keypadLetter != 0) {
            decoded.kind = KeyKind::Punctuation;
            decoded.letter = keypadLetter;
            decoded.keypad = true;
            return decoded;
        }
    }

    // 長音(ime-project-chars.md 3.9): 修飾キーなしの `-` は、入力なしでも、
    // 入力中でも、バッファに入る(a〜z と同じ)。テンキーの `-` は対象外。
    if (key.check(FcitxKey_minus)) {
        decoded.kind = KeyKind::Letter;
        decoded.letter = '-';
        return decoded;
    }

    // Space と Shift+Space(記号の段。spec.md 3.)。Shift は、key() では取り除かれる
    // ことがあるので、rawKey() で見る(Shift+Enter と同じ)。
    // Shift が無いときは、今までの判定(key.check(FcitxKey_space))のまま。Ctrl・Alt・
    // Super は上で除いてあるので、Repeat や Mod5 が rawKey() に残っていても、Space と
    // して扱う(押し続けた Space が、2回目からアプリへ素通しにならないようにする)。
    // Shift が付いているときは、Shift・CapsLock・NumLock 以外の状態が key() に残って
    // いれば素通しする(Shift+Space のリピートは、key() の側で Repeat が落ちる)。
    if (key.sym() == FcitxKey_space) {
        if (!rawKey.states().test(fcitx::KeyState::Shift)) {
            if (key.check(FcitxKey_space)) {
                decoded.kind = KeyKind::Space;
            }
            return decoded;
        }
        const fcitx::KeyStates allowed{fcitx::KeyState::Shift,
                                       fcitx::KeyState::CapsLock,
                                       fcitx::KeyState::NumLock};
        if (key.states().unset(allowed) == fcitx::KeyState::NoState) {
            decoded.kind = KeyKind::ShiftSpace;
        }
        return decoded;
    }
    if (key.check(FcitxKey_Down)) {
        decoded.kind = KeyKind::Down;
        return decoded;
    }
    if (key.check(FcitxKey_Up)) {
        decoded.kind = KeyKind::Up;
        return decoded;
    }
    if (key.check(FcitxKey_Page_Down)) {
        decoded.kind = KeyKind::PageDown;
        return decoded;
    }
    if (key.check(FcitxKey_Page_Up)) {
        decoded.kind = KeyKind::PageUp;
        return decoded;
    }
    // 段2(4.7): 変換中だけ文節のフォーカスを動かす。無印の Left・Right だけを判定する
    // (段3の Shift+←→ は、ここでは判定しない。Shift 付きは check(FcitxKey_Left) に当たらない)。
    if (key.check(FcitxKey_Left)) {
        decoded.kind = KeyKind::Left;
        return decoded;
    }
    if (key.check(FcitxKey_Right)) {
        decoded.kind = KeyKind::Right;
        return decoded;
    }
    // 入力中の編集の段(3.4): Delete・Home・End。Shift 付きは、ここに当たらない(素通し)。
    if (key.check(FcitxKey_Delete)) {
        decoded.kind = KeyKind::Delete;
        return decoded;
    }
    if (key.check(FcitxKey_Home)) {
        decoded.kind = KeyKind::Home;
        return decoded;
    }
    if (key.check(FcitxKey_End)) {
        decoded.kind = KeyKind::End;
        return decoded;
    }

    bool keypad = false;
    const int digit = DigitOf(key, &keypad);
    if (digit >= 0) {
        decoded.kind = KeyKind::Digit;
        decoded.digit = digit;
        decoded.keypad = keypad;
        return decoded;
    }

    if (key.sym() == FcitxKey_Return || key.sym() == FcitxKey_KP_Enter ||
        key.sym() == FcitxKey_KP_Separator) {
        // 4.: Shift+Enter(窓の先頭を確定)と、Enter。Shift は、key() では取り除かれるので、
        // rawKey() で見る(CapsLock と同じ)。テンキーの Enter と KP_Separator も、同じ
        // (記号の段。spec.md 3.・4. の 7.)。
        const fcitx::KeyStates allowed{fcitx::KeyState::CapsLock, fcitx::KeyState::NumLock};
        const bool shift = rawKey.states().test(fcitx::KeyState::Shift);
        const bool other = rawKey.states().unset(allowed | fcitx::KeyState::Shift) !=
                           fcitx::KeyState::NoState;
        decoded.kind = (shift && !other) ? KeyKind::ShiftEnter : KeyKind::Enter;
        return decoded;
    }
    if (key.sym() == FcitxKey_Tab || rawKey.sym() == FcitxKey_ISO_Left_Tab) {
        // 4.: Tab と Shift+Tab。実機の Shift+Tab は、ISO_Left_Tab と Shift で届く。
        const fcitx::KeyStates allowed{fcitx::KeyState::CapsLock, fcitx::KeyState::NumLock};
        const bool shift = rawKey.states().test(fcitx::KeyState::Shift) ||
                           rawKey.sym() == FcitxKey_ISO_Left_Tab;
        const bool other = rawKey.states().unset(allowed | fcitx::KeyState::Shift) !=
                           fcitx::KeyState::NoState;
        decoded.kind = (shift && !other) ? KeyKind::ShiftTab : KeyKind::Tab;
        return decoded;
    }
    if (key.check(FcitxKey_Escape)) {
        decoded.kind = KeyKind::Escape;
        return decoded;
    }
    if (key.check(FcitxKey_BackSpace)) {
        decoded.kind = KeyKind::Backspace;
        return decoded;
    }
    if (key.check(FcitxKey_F7)) {
        decoded.kind = KeyKind::F7;
        return decoded;
    }

    return decoded;
}

InputMode ModeOf(const EngineState *state) {
    if (state->showingCandidates) {
        return InputMode::Candidates;
    }
    if (state->suggestions != nullptr) {
        // サジェストの窓(選択なし)が出ている。予測の一覧は、変換の候補と同じ扱い(4.)。
        if (state->suggestions->predictions) {
            return InputMode::Candidates;
        }
        return InputMode::Suggesting;
    }
    return state->composition.Empty() ? InputMode::Idle : InputMode::Composing;
}

// 英字を含む読みの変換(ime-project-edit.md 4.2 の5)。辞書にも文の変換にも渡さず、
// 読みそのものを、1件の候補にする(learnable = false)。
class SingleReadingSource : public SegmentCandidateSource {
public:
    explicit SingleReadingSource(std::string reading) : reading_(std::move(reading)) {}

    std::vector<CandidateEntry> Entries(const std::string &,
                                        const std::string &) const override {
        return {CandidateEntry{reading_, false}};
    }

private:
    std::string reading_;
};

// 上段の数字を、入力中の文字列に入れるときの全角の字(5.6)。
std::string FullWidthDigit(int digit) {
    static const char *kFullWidth[10] = {"０", "１", "２", "３", "４",
                                         "５", "６", "７", "８", "９"};
    if (digit < 0 || digit > 9) {
        return "";
    }
    return kFullWidth[digit];
}

// 数字キーの、かなのモードでの字(記号の段。spec.md 3.)。テンキーは半角、上段は全角。
std::string DigitText(int digit, bool keypad) {
    if (keypad) {
        if (digit < 0 || digit > 9) {
            return "";
        }
        return std::string(1, static_cast<char>('0' + digit));
    }
    return FullWidthDigit(digit);
}

// AppendLetter・CommitSelectedThenAppend の「1キー足す」(記号の段。spec.md 3.)。
//   Digit: テンキー → 半角。上段で英字のモード → 半角の数字(英字のセル)。
//          それ以外 → 全角。
//   Punctuation で keypad: 半角の1文字。
//   それ以外: Type(打った1文字)。かなのモードなら表で全角、英字のモードなら半角。
void AppendKey(Composition &composition, const DecodedKey &decoded) {
    if (decoded.kind == KeyKind::Digit) {
        if (decoded.keypad) {
            composition.InsertLiteral(DigitText(decoded.digit, true));
        } else if (composition.EnglishMode()) {
            composition.Type(static_cast<char>('0' + decoded.digit));
        } else {
            composition.InsertLiteral(DigitText(decoded.digit, false));
        }
        return;
    }
    if (decoded.kind == KeyKind::Punctuation && decoded.keypad) {
        composition.InsertLiteral(std::string(1, decoded.letter));
        return;
    }
    composition.Type(decoded.letter);
}

// 文節の候補1つ(4.9)。表記と、一覧(全体)の中の添字を持つ。選ぶと onSegmentCandidateSelected。
class SegmentCandidateWord : public fcitx::CandidateWord {
public:
    SegmentCandidateWord(Engine *engine, std::string word, int index)
        : fcitx::CandidateWord(fcitx::Text(word)),
          engine_(engine),
          index_(index) {}

    void select(fcitx::InputContext *inputContext) const override {
        // Copy the index first: the call below may reset the input panel,
        // which may destroy this candidate.
        const int index = index_;
        engine_->onSegmentCandidateSelected(inputContext, index);
    }

private:
    Engine *engine_;
    int index_;
};

// サジェストの1件(3.1)。表記と、一覧(全体)の中の添字を持つ。選ぶと onSuggestionSelected。
// (マウスの選択は、確定しない。予測の一覧に入って、その候補を選ぶ。3.7。)
class SuggestionWord : public fcitx::CandidateWord {
public:
    SuggestionWord(Engine *engine, std::string word, int index)
        : fcitx::CandidateWord(fcitx::Text(word)),
          engine_(engine),
          index_(index) {}

    void select(fcitx::InputContext *inputContext) const override {
        // Copy the index first: the call below may reset the input panel,
        // which may destroy this candidate.
        const int index = index_;
        engine_->onSuggestionSelected(inputContext, index);
    }

private:
    Engine *engine_;
    int index_;
};

}  // namespace

Engine::Engine(fcitx::Instance *instance)
    : dictionary_(DictionaryPathFromEnvironment()),
      mozcError_(),
      mozcData_(MozcData::Load(MozcPathFromEnvironment(), &mozcError_)),
      sentenceConverter_(mozcData_ != nullptr
                             ? std::make_unique<MozcSentenceConverter>(*mozcData_,
                                                                       &dictionary_)
                             : nullptr),
      conversionEngine_(dictionary_, &learning_, sentenceConverter_.get()),
      segmentedConverter_(conversionEngine_, &learning_, sentenceConverter_.get(),
                          mozcData_ != nullptr ? mozcData_->boundaryRules() : nullptr,
                          romajiConverter_),
      suggester_(&learning_, &dictionary_, mozcData_.get(),
                 mozcData_ != nullptr ? sentenceConverter_.get() : nullptr, romajiConverter_),
      factory_([this](fcitx::InputContext &) {
          return new EngineState(romajiConverter_);
      }),
      instance_(instance),
      learningPath_(LearningPathFromEnvironment()) {
    // Learning is optional: if the file can't be read, start empty.
    if (!learningPath_.empty()) {
        learning_.Load(learningPath_);
    }
    dictionary_.SetUserDictionaryPath(
        Dictionary::UserDictionaryPathFor(learningPath_));
    instance_->inputContextManager().registerProperty("kanadeState",
                                                        &factory_);
    if (mozcData_ == nullptr) {
        FCITX_WARN() << "kanade: 文の変換のデータを読み込めない: " << mozcError_;
    } else if (mozcData_->boundaryRules() == nullptr) {
        // 2つの .def が無い・壊れているときは、文節に分けない(2.7)。理由を1行出す。
        FCITX_WARN() << "kanade: 文節に分けない: "
                     << mozcData_->boundaryRulesStatus();
    }
}

void Engine::onSegmentCandidateSelected(fcitx::InputContext *ic, int index) {
    chooseInFocused(ic, ic->propertyFor(&factory_), index);
}

void Engine::updatePreedit(fcitx::InputContext *ic, EngineState *state) {
    fcitx::Text preedit(state->composition.Preedit(),
                        fcitx::TextFormatFlag::Underline);
    // 3.7: preedit のカーソルは、バイトの単位(カーソルより左のセル + 保留)。
    preedit.setCursor(state->composition.CursorByte());
    ic->inputPanel().setClientPreedit(preedit);
    ic->inputPanel().setPreedit(preedit);
    ic->updatePreedit();
    ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void Engine::updateConversionPreedit(fcitx::InputContext *ic, EngineState *state,
                                     bool rehighlight) {
    ConversionSession *session = state->session();
    if (session == nullptr || !session->Valid()) {
        updatePreedit(ic, state);
        return;
    }
    // 2.4: 全文節の表記を、文節ごとに1つずつ足す。フォーカス中だけ HighLight。
    fcitx::Text preedit;
    for (const PreeditPart &part : session->Preedit()) {
        const fcitx::TextFormatFlags format =
            part.focused
                ? fcitx::TextFormatFlags(fcitx::TextFormatFlag::Underline) |
                      fcitx::TextFormatFlags(fcitx::TextFormatFlag::HighLight)
                : fcitx::TextFormatFlags(fcitx::TextFormatFlag::Underline);
        preedit.append(part.text, format);
    }
    // 候補ウィンドウが、フォーカス中の文節の先頭に付くようにする。単位はバイト(2.4)。
    preedit.setCursor(session->FocusedStartByte());
    ic->inputPanel().setClientPreedit(preedit);
    ic->inputPanel().setPreedit(preedit);
    if (rehighlight) {
        ic->updatePreedit();
    }
    ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void Engine::startConversion(fcitx::InputContext *ic, EngineState *state) {
    dictionary_.RefreshUserDictionary();
    const std::string reading = state->composition.Reading();

    std::unique_ptr<ConversionSession> session;
    if (state->composition.ContainsEnglish()) {
        // 4-7・4.2 の5: 英字を含む読みは、Split を通さず、1文節(読み = 表記)にする。
        // 候補は、読みそのものの1件だけ。学習に記録しない。
        std::vector<SegmentSpec> segments;
        segments.push_back(SegmentSpec{reading, reading});
        SingleReadingSource source(reading);
        session = std::make_unique<ConversionSession>(std::move(segments), source);
    } else {
        // 2.1: 文節に切って、全文節の候補一覧を作る。
        session = std::make_unique<ConversionSession>(
            segmentedConverter_.Split(reading), segmentedConverter_);
    }

    // 2.3 の4: 無効なセッション(読みが空など。起きないはず)は、BeginConversion に渡さない。
    if (!session->Valid()) {
        return;
    }

    // 2.1 の4.: 文節が1つで、候補が無いときは、表示の字をそのまま確定する(設計書 3.6)。
    if (session->SegmentCount() == 1 && session->FocusedEntries().empty()) {
        commitAndReset(ic, state, state->composition.Preedit());
        return;
    }

    state->BeginConversion(std::move(session));
    ic->inputPanel().setAuxUp(fcitx::Text());
    populateCandidateList(ic, state);
    updateConversionPreedit(ic, state);
}

void Engine::populateCandidateList(fcitx::InputContext *ic, EngineState *state) {
    ConversionSession *session = state->session();
    if (session == nullptr || !session->Valid()) {
        return;
    }
    const std::vector<CandidateEntry> &entries = session->FocusedEntries();
    if (entries.empty()) {
        // 起きないはず(1文節で候補が無いときは、ひらがなで確定する)。リストは消す。
        ic->inputPanel().setCandidateList(nullptr);
        ic->inputPanel().setAuxDown(fcitx::Text());
        return;
    }
    auto candidateList = std::make_unique<fcitx::CommonCandidateList>();
    for (size_t i = 0; i < entries.size(); ++i) {
        candidateList->append<SegmentCandidateWord>(
            this, entries[i].text, static_cast<int>(i));
    }
    CandidateNav::Configure(*candidateList);
    // 4.9: 選択位置を、フォーカス中の文節の選択に合わせる。
    CandidateNav::SelectIndex(*candidateList,
                              static_cast<int>(session->FocusedSelectedIndex()));
    // 5.3: 補助文に「選択中の番号/総数」を出す。
    ic->inputPanel().setAuxDown(
        fcitx::Text(CandidateNav::PositionText(*candidateList)));
    ic->inputPanel().setCandidateList(std::move(candidateList));
}

void Engine::refocusAndShow(fcitx::InputContext *ic, EngineState *state,
                            bool syncSelection) {
    ConversionSession *session = state->session();
    if (session != nullptr && syncSelection) {
        const int index = selectedIndex(ic);
        if (index >= 0) {
            session->SelectInFocused(static_cast<size_t>(index));
        }
    }
    populateCandidateList(ic, state);
    updateConversionPreedit(ic, state);
}

void Engine::chooseInFocused(fcitx::InputContext *ic, EngineState *state,
                             int index) {
    ConversionSession *session = state->session();
    if (session == nullptr || !session->Valid() || index < 0) {
        return;
    }
    if (!session->SelectInFocused(static_cast<size_t>(index))) {
        return;
    }
    if (session->FocusIndex() + 1 >= session->SegmentCount()) {
        // 最後の文節: 全文節を確定する。
        commitConversion(ic, state);
        return;
    }
    // 次の文節へ進む。選択を戻さないよう、フォーカスを先に動かしてから作り直す。
    session->FocusNext();
    refocusAndShow(ic, state, /*syncSelection=*/false);
}

void Engine::commitConversion(fcitx::InputContext *ic, EngineState *state) {
    ConversionSession *session = state->session();
    if (session == nullptr || !session->Valid()) {
        return;
    }
    // 2.5: 確定のときだけ、文節ごとに学習する。カタカナ(learnable が false)は、記録しない。
    const std::vector<CommittedSegment> result = session->Result();
    std::string text;
    bool recorded = false;
    const bool learn = !IsSensitive(ic);
    for (const CommittedSegment &segment : result) {
        text += segment.surface;
        if (segment.learnable && learn) {
            learning_.Record(segment.reading, segment.surface);
            recorded = true;
        }
    }
    if (recorded && !learningPath_.empty()) {
        learning_.Save(learningPath_);
    }
    commitAndReset(ic, state, text);
}

void Engine::commitAndReset(fcitx::InputContext *ic, EngineState *state,
                             const std::string &text) {
    if (!text.empty()) {
        ic->commitString(text);
    }
    state->composition.Clear();
    state->EndConversion();
    state->ClearSuggestions();
    ic->inputPanel().reset();
    clearPreedit(ic);
}

void Engine::clearPreedit(fcitx::InputContext *ic) {
    // 2.3 の1: 確定・取り消しのあと、アプリ側の preedit も消す。
    ic->updatePreedit();
    ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

int Engine::selectedIndex(fcitx::InputContext *ic) {
    std::shared_ptr<fcitx::CandidateList> list = ic->inputPanel().candidateList();
    if (!list) {
        return -1;
    }
    return CandidateNav::SelectedIndex(*list);
}

bool Engine::IsSensitive(fcitx::InputContext *ic) {
    return ic->capabilityFlags().testAny(
        fcitx::CapabilityFlags{fcitx::CapabilityFlag::Password, fcitx::CapabilityFlag::Sensitive});
}

void Engine::updateSuggestionPreedit(fcitx::InputContext *ic, EngineState *state) {
    fcitx::Text preedit;
    const SuggestionSession *session = state->suggestions.get();
    if (session != nullptr && session->predictions && session->selected >= 0 &&
        session->selected < static_cast<int>(session->items.size())) {
        // 3.5: 予測の一覧では、選択中の候補の表記だけを載せる(変換中の preedit と同じ)。
        preedit.append(session->items[session->selected].surface,
                       fcitx::TextFormatFlags(fcitx::TextFormatFlag::Underline) |
                           fcitx::TextFormatFlags(fcitx::TextFormatFlag::HighLight));
        preedit.setCursor(preedit.toString().size());
    } else {
        preedit.append(state->composition.Preedit(),
                       fcitx::TextFormatFlags(fcitx::TextFormatFlag::Underline));
        // 3.1: 窓のときの preedit は、入力中の文字列そのもの。カーソルも、入力中のまま。
        preedit.setCursor(state->composition.CursorByte());
    }
    ic->inputPanel().setClientPreedit(preedit);
    ic->inputPanel().setPreedit(preedit);
    ic->updatePreedit();
    ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void Engine::refreshSuggestions(fcitx::InputContext *ic, EngineState *state,
                                int predictionsSelected) {
    // 変換中と、英字・数字のある入力と、パスワード・秘匿の欄では、出さない(3.1・3.2)。
    SuggestQuery query;
    if (state->session() != nullptr || IsSensitive(ic)) {
        state->ClearSuggestions();
        ic->inputPanel().setCandidateList(nullptr);
        ic->inputPanel().setAuxUp(fcitx::Text());
        ic->inputPanel().setAuxDown(fcitx::Text());
        updatePreedit(ic, state);
        return;
    }
    // 個人用の辞書を、書き換えに気づけるよう、読み直す(Space の変換と同じ)。
    dictionary_.RefreshUserDictionary();
    if (!MakeSuggestQuery(state->composition, &query)) {
        state->ClearSuggestions();
        ic->inputPanel().setCandidateList(nullptr);
        ic->inputPanel().setAuxUp(fcitx::Text());
        ic->inputPanel().setAuxDown(fcitx::Text());
        updatePreedit(ic, state);
        return;
    }
    // 予測の一覧から戻ったときは、もう一度予測の一覧を開く(選択を保つ)。
    if (predictionsSelected >= 0) {
        showPredictions(ic, state);
        return;
    }
    std::vector<Suggestion> suggestions = suggester_.Suggest(query);
    if (suggestions.empty()) {
        state->ClearSuggestions();
        ic->inputPanel().setCandidateList(nullptr);
        ic->inputPanel().setAuxUp(fcitx::Text());
        ic->inputPanel().setAuxDown(fcitx::Text());
        updatePreedit(ic, state);
        return;
    }
    SuggestionSession session;
    session.items = std::move(suggestions);
    session.predictions = false;
    state->EndConversion();
    state->ShowSuggestions(std::move(session));

    // 3.1: 窓は、選択なし(cursorIndex が -1)。番号の無い、縦の一覧。
    auto candidateList = std::make_unique<fcitx::CommonCandidateList>();
    for (size_t i = 0; i < state->suggestions->items.size(); ++i) {
        candidateList->append<SuggestionWord>(this, state->suggestions->items[i].surface,
                                              static_cast<int>(i));
    }
    candidateList->setPageSize(static_cast<int>(kCandidatePageSize));
    candidateList->setLayoutHint(fcitx::CandidateLayoutHint::Vertical);
    ic->inputPanel().setAuxUp(fcitx::Text("Tabキーで選択"));
    ic->inputPanel().setAuxDown(fcitx::Text());
    ic->inputPanel().setCandidateList(std::move(candidateList));
    updateSuggestionPreedit(ic, state);
}

void Engine::showPredictions(fcitx::InputContext *ic, EngineState *state) {
    if (state->suggestions == nullptr) {
        // 窓が無い(一覧が消えた・まだ作っていない)。入力中なら、一覧を作ってから開く(4.)。
        if (state->session() != nullptr || IsSensitive(ic)) {
            return;
        }
        refreshSuggestions(ic, state);
        if (state->suggestions == nullptr) {
            return;  // 窓の条件を満たさない。キーは握るだけ
        }
    }
    SuggestQuery query;
    if (!MakeSuggestQuery(state->composition, &query)) {
        return;
    }
    std::vector<Suggestion> predictions = suggester_.Predict(query);
    // 3.5: 予測の一覧は、窓に無かった候補だけを足す。窓の候補(同じ順)が、先頭に来る。
    SuggestionSession session;
    session.items = std::move(predictions);
    session.predictions = true;
    session.selected = 0;
    state->ShowSuggestions(std::move(session));
    selectPrediction(ic, state, 0);
}

void Engine::selectPrediction(fcitx::InputContext *ic, EngineState *state, int index) {
    SuggestionSession *session = state->suggestions.get();
    if (session == nullptr || !session->predictions || session->items.empty()) {
        return;
    }
    if (index < 0 || index >= static_cast<int>(session->items.size())) {
        return;
    }
    session->selected = index;
    // 3.5: 変換の候補と同じ番号(1〜9)と、ページ送り。
    auto candidateList = std::make_unique<fcitx::CommonCandidateList>();
    for (size_t i = 0; i < session->items.size(); ++i) {
        candidateList->append<SuggestionWord>(this, session->items[i].surface,
                                              static_cast<int>(i));
    }
    CandidateNav::Configure(*candidateList);
    CandidateNav::SelectIndex(*candidateList, index);
    ic->inputPanel().setAuxUp(fcitx::Text());
    ic->inputPanel().setAuxDown(fcitx::Text(CandidateNav::PositionText(*candidateList)));
    ic->inputPanel().setCandidateList(std::move(candidateList));
    updateSuggestionPreedit(ic, state);
}

void Engine::commitSuggestion(fcitx::InputContext *ic, EngineState *state,
                              const Suggestion &suggestion) {
    bool recorded = false;
    if (!IsSensitive(ic)) {
        recorded = learning_.Record(suggestion.reading, suggestion.surface);
    }
    if (recorded && !learningPath_.empty()) {
        learning_.Save(learningPath_);
    }
    commitAndReset(ic, state, suggestion.surface);
}

void Engine::commitPrediction(fcitx::InputContext *ic, EngineState *state) {
    SuggestionSession *session = state->suggestions.get();
    if (session == nullptr || !session->predictions) {
        return;
    }
    const int index = selectedIndex(ic);
    const int chosen = index >= 0 ? index : session->selected;
    if (chosen < 0 || chosen >= static_cast<int>(session->items.size())) {
        return;
    }
    const Suggestion suggestion = session->items[chosen];
    commitSuggestion(ic, state, suggestion);
}

bool Engine::learnTypedText(const std::string &text) {
    // 3.7: 次にサジェストに出せるのは、文字が、ひらがな、ー、、。？！「」 だけで、
    // ひらがなを1文字以上含み、両端が 、。？！ でない文字列。長さは 1024 バイトまで。
    // 記号の段(spec.md 3.・4. の 11.)で、この条件に合わせた。満たさなければ、記録しない。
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
    if (!learning_.Record(text, text)) {
        return false;
    }
    if (!learningPath_.empty()) {
        learning_.Save(learningPath_);
    }
    return true;
}

void Engine::onSuggestionSelected(fcitx::InputContext *ic, int index) {
    EngineState *state = ic->propertyFor(&factory_);
    SuggestionSession *session = state->suggestions.get();
    if (session == nullptr) {
        return;
    }
    const int chosen = index >= 0 ? index : selectedIndex(ic);
    if (session->predictions) {
        // 3.7: 予測の一覧では、選ぶだけ(確定しない)。
        selectPrediction(ic, state, chosen);
    } else {
        // 3.7: 窓では、予測の一覧に入って、その候補を選ぶ(確定しない)。
        showPredictions(ic, state);
        selectPrediction(ic, state, chosen);
    }
}

void Engine::deleteBeforeCursor(fcitx::InputContext *ic, EngineState *state) {
    state->composition.Backspace();
    state->EndConversion();
    // サジェストの段(3.1): 消したあとの入力中の文字列で、窓を作り直す(消しきれば閉じる)。
    refreshSuggestions(ic, state);
}

void Engine::performAction(fcitx::InputContext *ic, EngineState *state,
                            KeyAction action, const DecodedKey &decoded) {
    // 確定と学習は、読み(半角)ではなく、表示の字を使う(設計書 3.7)。読みは変換の起動だけ。
    const std::string text = state->composition.Preedit();

    // ---- サジェストの段(ime-project-suggest.md 3.5・4.) ----
    // 予測の一覧(選択あり)のときのキー。変換の候補と違う所: 数字は選ぶだけ、文字・Space・
    // 句読点は選択中を確定してから新しい入力、Esc・Backspace は入力中に戻る。
    SuggestionSession *prediction = state->suggestions.get();
    const bool inPredictions = prediction != nullptr && prediction->predictions;

    switch (action) {
    case KeyAction::ShowPredictions:
        showPredictions(ic, state);
        return;
    case KeyAction::CommitFirstSuggestion:
        {
            // Shift+Enter(4.): 窓が出ているときだけ、窓の先頭を確定する(予測の一覧なら選択中)。
            if (prediction == nullptr) {
                return;  // 素通し(4. の表)
            }
            if (inPredictions) {
                commitPrediction(ic, state);
            } else if (!prediction->items.empty()) {
                const Suggestion suggestion = prediction->items.front();
                commitSuggestion(ic, state, suggestion);
            }
        }
        return;
    case KeyAction::NextCandidate:
        if (inPredictions) {
            std::shared_ptr<fcitx::CandidateList> list = ic->inputPanel().candidateList();
            int index = prediction->selected;
            if (list) {
                CandidateNav::Next(*list);
                index = CandidateNav::SelectedIndex(*list);
            }
            selectPrediction(ic, state, index);
            return;
        }
        break;  // 変換中は、このあと(下の switch)で扱う
    case KeyAction::PreviousCandidate:
        if (inPredictions) {
            std::shared_ptr<fcitx::CandidateList> list = ic->inputPanel().candidateList();
            int index = prediction->selected;
            if (list) {
                CandidateNav::Previous(*list);
                index = CandidateNav::SelectedIndex(*list);
            }
            selectPrediction(ic, state, index);
            return;
        }
        break;
    default:
        break;
    }

    if (inPredictions) {
        switch (action) {
        case KeyAction::SelectByDigit:
            {
                // 3.5: 数字は、その番号の候補を選ぶだけ(確定しない)。ページに無い番号は、
                // 変換中と同じ: 選択中を確定して、数字を新しい入力に足す。
                int index = -1;
                std::shared_ptr<fcitx::CandidateList> list = ic->inputPanel().candidateList();
                if (list) {
                    index = CandidateNav::IndexForDigit(*list, decoded.digit);
                }
                if (index >= 0) {
                    selectPrediction(ic, state, index);
                } else {
                    commitPrediction(ic, state);
                    state->composition.InsertLiteral(
                        DigitText(decoded.digit, decoded.keypad));
                    refreshSuggestions(ic, state);
                }
            }
            return;
        case KeyAction::AppendLetter:
        case KeyAction::CommitSelectedThenAppend:
        case KeyAction::ShowCandidates:
            // 3.5: 選択中を確定して、新しい入力を始める。Space は、確定のあと、そのまま変換
            // (入力中の Space の規則は、keyEvent で決めてある)。
            commitPrediction(ic, state);
            if (action == KeyAction::CommitSelectedThenAppend) {
                AppendKey(state->composition, decoded);
                refreshSuggestions(ic, state);
                return;
            }
            break;  // AppendLetter・ShowCandidates は、下の switch で扱う
        case KeyAction::CommitHiragana:
        case KeyAction::CommitSelected:
            commitPrediction(ic, state);
            return;
        case KeyAction::CommitKatakana:
            {
                const std::string reading = state->composition.Reading();
                const std::string katakana = romajiConverter_.ToKatakana(reading);
                if (!IsSensitive(ic) && !reading.empty()) {
                    if (learning_.Record(reading, katakana) && !learningPath_.empty()) {
                        learning_.Save(learningPath_);
                    }
                }
                commitAndReset(ic, state, katakana);
            }
            return;
        case KeyAction::CloseCandidates:
            // 3.5: 予測の一覧を閉じて、入力中に戻る。入力中の文字列は、打ちかけも含めて、
            // そのまま。Backspace・Delete も、文字を消さない。
            refreshSuggestions(ic, state);
            return;
        case KeyAction::MoveCursorLeft:
        case KeyAction::MoveCursorRight:
        case KeyAction::MoveCursorHome:
        case KeyAction::MoveCursorEnd:
        case KeyAction::FocusPreviousSegment:
        case KeyAction::FocusNextSegment:
        case KeyAction::FocusFirstSegment:
        case KeyAction::FocusLastSegment:
            {
                // 3.5: カーソルを動かすキーは、入力中に戻してから、入力中の規則で動かす
                // (変換中の文節の移動は、ない)。
                KeyAction inner = action;
                if (action == KeyAction::FocusPreviousSegment) {
                    inner = KeyAction::MoveCursorLeft;
                } else if (action == KeyAction::FocusNextSegment) {
                    inner = KeyAction::MoveCursorRight;
                } else if (action == KeyAction::FocusFirstSegment) {
                    inner = KeyAction::MoveCursorHome;
                } else if (action == KeyAction::FocusLastSegment) {
                    inner = KeyAction::MoveCursorEnd;
                }
                refreshSuggestions(ic, state);
                performAction(ic, state, inner, decoded);
            }
            return;
        default:
            break;
        }
        if (action != KeyAction::AppendLetter && action != KeyAction::CommitSelectedThenAppend &&
            action != KeyAction::ShowCandidates) {
            return;  // 予測の一覧で、扱わないキー(Up・PageDown など)は、握るだけ
        }
    }

    // 4.9: マウスで動いた分を、session に合わせてから、全文節を確定する。
    const auto syncSelectionAndCommit = [&]() {
        ConversionSession *session = state->session();
        if (session != nullptr && session->Valid()) {
            const int index = selectedIndex(ic);
            if (index >= 0) {
                session->SelectInFocused(static_cast<size_t>(index));
            }
            commitConversion(ic, state);
        } else {
            // 起きないはず。セッションが無いときは、表示の字を確定する。
            commitAndReset(ic, state, text);
        }
    };

    switch (action) {
    case KeyAction::PassThrough:
        return;
    case KeyAction::AppendLetter:
        AppendKey(state->composition, decoded);
        refreshSuggestions(ic, state);
        break;
    case KeyAction::CommitSelectedThenAppend:
        // (予測の一覧のときは、上で選択中を確定してある。変換中なら、ここで確定する。)
        syncSelectionAndCommit();
        // 英字・句読点・記号・数字は、確定せず、新しい入力の先頭に入れる(1-3・10.2 の 2)。
        AppendKey(state->composition, decoded);
        refreshSuggestions(ic, state);
        break;
    case KeyAction::CommitFullWidthSpace:
        // 入力なしの Space: 全角の空白を確定する(記号の段。spec.md 2.・3.)。学習しない。
        commitAndReset(ic, state, "　");
        break;
    case KeyAction::ShowCandidates:
        // 4.2 の5 (b): 英字を含む読みで、末尾に空白があれば、それを消してから変換を始める
        // (4-7)。カーソルの位置によらず消す。消すのは、末尾の空白だけ(Backspace は、
        // カーソルの左を消すので、使えない)。カーソルは動かさない(3.6)。ここでの「末尾」は
        // 画面の文字列の末尾。保留が画面の末尾にあるとき(カーソルが末尾)は消さない
        // (保留の左の空白を消さない)。
        state->ClearSuggestions();
        if (state->composition.ContainsEnglish()) {
            state->composition.RemoveTrailingBlank();
        }
        // 2.3 の1: 空白を消して、入力が空になったときは、アプリ側の preedit も消す。
        // startConversion は、空の読みでは、画面を更新せずに戻る(2.3 の4)。
        if (state->composition.Empty()) {
            state->EndConversion();
            ic->inputPanel().reset();
            clearPreedit(ic);
            break;
        }
        startConversion(ic, state);
        break;
    case KeyAction::NextCandidate:
        {
            std::shared_ptr<fcitx::CandidateList> list =
                ic->inputPanel().candidateList();
            if (list) {
                CandidateNav::Next(*list);
            }
            refocusAndShow(ic, state);
        }
        break;
    case KeyAction::PreviousCandidate:
        {
            std::shared_ptr<fcitx::CandidateList> list =
                ic->inputPanel().candidateList();
            if (list) {
                CandidateNav::Previous(*list);
            }
            refocusAndShow(ic, state);
        }
        break;
    case KeyAction::NextPage:
        {
            std::shared_ptr<fcitx::CandidateList> list =
                ic->inputPanel().candidateList();
            if (list) {
                CandidateNav::NextPage(*list);
            }
            refocusAndShow(ic, state);
        }
        break;
    case KeyAction::PreviousPage:
        {
            std::shared_ptr<fcitx::CandidateList> list =
                ic->inputPanel().candidateList();
            if (list) {
                CandidateNav::PreviousPage(*list);
            }
            refocusAndShow(ic, state);
        }
        break;
    case KeyAction::SelectByDigit:
        {
            int index = -1;
            std::shared_ptr<fcitx::CandidateList> list =
                ic->inputPanel().candidateList();
            if (list) {
                index = CandidateNav::IndexForDigit(*list, decoded.digit);
            }
            if (index >= 0) {
                chooseInFocused(ic, state, index);
            } else {
                // 5-6: 0 と、ページに無い番号は、選択中(全文節)を確定して、
                // 数字を新しい入力中の文字列に足す。数字は確定しない。
                syncSelectionAndCommit();
                state->composition.InsertLiteral(
                    DigitText(decoded.digit, decoded.keypad));
                updatePreedit(ic, state);
            }
        }
        // The key is taken whether or not the number exists on the page.
        break;
    case KeyAction::CommitHiragana:
        // 3.7: 変換せずに確定した文字列は、表示の字 = 表記 として学習する(できなければ記録しない)。
        if (!IsSensitive(ic)) {
            learnTypedText(text);
        }
        commitAndReset(ic, state, text);
        break;
    case KeyAction::CommitKatakana:
        {
            const std::string reading = state->composition.Reading();
            const std::string katakana = romajiConverter_.ToKatakana(reading);
            if (!IsSensitive(ic) && !reading.empty()) {
                if (learning_.Record(reading, katakana) && !learningPath_.empty()) {
                    learning_.Save(learningPath_);
                }
            }
            commitAndReset(ic, state, katakana);
        }
        break;
    case KeyAction::CommitSelected:
        syncSelectionAndCommit();
        break;
    case KeyAction::ClearAll:
        state->composition.Clear();
        state->EndConversion();
        state->ClearSuggestions();
        ic->inputPanel().reset();
        clearPreedit(ic);
        break;
    case KeyAction::CloseCandidates:
        // 2-5・3-7: 変換を閉じて、入力中に戻る。入力中の文字列は、変換の前のまま。
        // サジェストの段(3.1): 閉じたあとは、サジェストの窓が戻る。
        state->EndConversion();
        refreshSuggestions(ic, state);
        break;
    case KeyAction::DeleteBeforeCursor:
        deleteBeforeCursor(ic, state);
        break;
    case KeyAction::DeleteAtCursor:
        state->composition.Delete();
        refreshSuggestions(ic, state);
        break;
    case KeyAction::MoveCursorLeft:
        state->composition.MoveLeft();
        refreshSuggestions(ic, state);
        break;
    case KeyAction::MoveCursorRight:
        state->composition.MoveRight();
        refreshSuggestions(ic, state);
        break;
    case KeyAction::MoveCursorHome:
        state->composition.MoveHome();
        refreshSuggestions(ic, state);
        break;
    case KeyAction::MoveCursorEnd:
        state->composition.MoveEnd();
        refreshSuggestions(ic, state);
        break;
    case KeyAction::FocusPreviousSegment:
    case KeyAction::FocusNextSegment:
    case KeyAction::FocusFirstSegment:
    case KeyAction::FocusLastSegment:
        {
            ConversionSession *session = state->session();
            if (session != nullptr && session->Valid()) {
                // 4.9: 移動の前に、リストの選択位置を session に合わせる(マウスで動いた分)。
                const int index = selectedIndex(ic);
                if (index >= 0) {
                    session->SelectInFocused(static_cast<size_t>(index));
                }
                bool moved = false;
                switch (action) {
                case KeyAction::FocusPreviousSegment:
                    moved = session->FocusPrevious();
                    break;
                case KeyAction::FocusNextSegment:
                    moved = session->FocusNext();
                    break;
                case KeyAction::FocusFirstSegment:
                    moved = session->FocusFirst();
                    break;
                case KeyAction::FocusLastSegment:
                    moved = session->FocusLast();
                    break;
                default:
                    break;
                }
                if (moved) {
                    // 新しい文節の選択位置で作り直す。移動の前に合わせた選択を、戻さない。
                    refocusAndShow(ic, state, /*syncSelection=*/false);
                }
            }
        }
        // 動かなくても、キーは握る(2.3)。
        break;
    }
}

void Engine::keyEvent(const fcitx::InputMethodEntry &, fcitx::KeyEvent &keyEvent) {
    if (keyEvent.isRelease()) {
        return;
    }

    auto *ic = keyEvent.inputContext();
    auto *state = ic->propertyFor(&factory_);
    const fcitx::Key &key = keyEvent.key();

    // 1-4(2.3 の3): showingCandidates なのに候補リストが無い(壊れた状態)なら、
    // 変換を閉じて、入力中に戻す。モードは、このあと ModeOf で求め直す。
    if (state->showingCandidates && !ic->inputPanel().candidateList()) {
        state->EndConversion();
    }
    // 同じ自己修復を、サジェストの一覧にもする(3.1): 一覧が消えていたら、入力中として扱う。
    if (state->suggestions != nullptr && !ic->inputPanel().candidateList()) {
        state->ClearSuggestions();
    }

    // The behaviour of every key is decided by the table in KeyDispatch
    // (design document 1. and 2.2). Digit keys are selected here, not by
    // fcitx5's candidate list: we call select() ourselves.
    DecodedKey decoded = DecodeKey(key, keyEvent.rawKey());
    InputMode mode = ModeOf(state);

    // 4.2 の5: 英字を含む入力中の Space と Shift+Space(記号の段。spec.md 3.・4. の 8.)。
    if ((decoded.kind == KeyKind::Space || decoded.kind == KeyKind::ShiftSpace) &&
        (mode == InputMode::Composing || mode == InputMode::Suggesting)) {
        const std::string text = state->composition.Preedit();
        const bool atEnd = state->composition.CursorByte() == text.size();
        const bool endsWithBlank = !text.empty() && text.back() == ' ';
        if (state->composition.EnglishMode() && (!endsWithBlank || !atEnd)) {
            // (a) 末尾が空白でない、またはカーソルが末尾にない: 空白を英字として足す。
            decoded.kind = KeyKind::Letter;
            decoded.letter = ' ';
        }
        // (b) 末尾の空白を消して、変換を始める(4-7)。消すのは、ShowCandidates の中
        // (performAction)。カーソルの位置によらず消す。Backspace は、カーソルの左を
        // 消すので、使えない(05 最終レビューの必須2)。
    }

    const KeyAction action = DecideKeyAction(mode, decoded.kind);
    if (action == KeyAction::PassThrough) {
        return;
    }

    performAction(ic, state, action, decoded);
    keyEvent.filterAndAccept();
}

void Engine::reset(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    auto *ic = event.inputContext();
    auto *state = ic->propertyFor(&factory_);
    state->composition.Clear();
    state->EndConversion();
    state->ClearSuggestions();
    ic->inputPanel().reset();
    clearPreedit(ic);
}

fcitx::AddonInstance *EngineFactory::create(fcitx::AddonManager *manager) {
    return new Engine(manager->instance());
}

}  // namespace kanade

FCITX_ADDON_FACTORY(kanade::EngineFactory);
