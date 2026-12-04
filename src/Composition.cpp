#include "../include/Composition.h"

#include <algorithm>
#include <cstdint>

namespace {

// UTF-8 の先頭1文字のバイト数。壊れた並びは1バイトとして扱う。
size_t Utf8Length(unsigned char lead) {
    if ((lead & 0x80) == 0x00) {
        return 1;
    }
    if ((lead & 0xE0) == 0xC0) {
        return 2;
    }
    if ((lead & 0xF0) == 0xE0) {
        return 3;
    }
    if ((lead & 0xF8) == 0xF0) {
        return 4;
    }
    return 1;
}

std::vector<std::string> SplitUtf8(const std::string &text) {
    std::vector<std::string> chars;
    size_t i = 0;
    while (i < text.size()) {
        const size_t length =
            std::min(Utf8Length(static_cast<unsigned char>(text[i])), text.size() - i);
        chars.push_back(text.substr(i, length));
        i += length;
    }
    return chars;
}

// 先頭1文字のコードポイント。壊れた並びは、そのバイトの値。
uint32_t FirstCodePoint(const std::string &text) {
    if (text.empty()) {
        return 0;
    }
    const auto *bytes = reinterpret_cast<const unsigned char *>(text.data());
    const size_t length = Utf8Length(bytes[0]);
    if (length == 1) {
        return bytes[0];
    }
    uint32_t code = 0;
    if (length == 2) {
        code = bytes[0] & 0x1F;
    } else if (length == 3) {
        code = bytes[0] & 0x0F;
    } else {
        code = bytes[0] & 0x07;
    }
    for (size_t i = 1; i < length && i < text.size(); ++i) {
        code = (code << 6) | (bytes[i] & 0x3F);
    }
    return code;
}

// 数字のセルか(半角 0〜9、全角 ０〜９)。
bool IsDigit(const std::string &text) {
    const uint32_t code = FirstCodePoint(text);
    return (code >= '0' && code <= '9') || (code >= 0xFF10 && code <= 0xFF19);
}

// UTF-8 のコードポイントを、バイト列にする。
std::string EncodeUtf8(uint32_t code) {
    std::string text;
    if (code < 0x80) {
        text += static_cast<char>(code);
    } else if (code < 0x800) {
        text += static_cast<char>(0xC0 | (code >> 6));
        text += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        text += static_cast<char>(0xE0 | (code >> 12));
        text += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        text += static_cast<char>(0xF0 | (code >> 18));
        text += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
        text += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (code & 0x3F));
    }
    return text;
}

// Mozc の Composer::TransformCharactersForNumbers(composer/composer.cc:1227-1386)の字の種類。
enum class NumberScript {
    kOther,
    kNumber,    // 半角・全角の数字。has_alphanumerics を立てる。
    kAlphabet,  // 半角・全角の英字。has_alphanumerics を立てる。
    kSymbol,    // 8記号(+ * / = ( ) < > と全角版)。直前の字としては英数字と数えるが、
                // has_alphanumerics は立てない(Mozc の composer.cc:1256-1283)。
    kJaHyphen,  // ー
    kJaComma,   // 、
    kJaPeriod,  // 。
};

NumberScript ClassifyForNumbers(uint32_t code) {
    switch (code) {
    case 0x30FC:  // ー
        return NumberScript::kJaHyphen;
    case 0x3001:  // 、
        return NumberScript::kJaComma;
    case 0x3002:  // 。
        return NumberScript::kJaPeriod;
    case '+':
    case '*':
    case '/':
    case '=':
    case '(':
    case ')':
    case '<':
    case '>':
    case 0xFF0B:  // ＋
    case 0xFF0A:  // ＊
    case 0xFF0F:  // ／
    case 0xFF1D:  // ＝
    case 0xFF08:  // （
    case 0xFF09:  // ）
    case 0xFF1C:  // ＜
    case 0xFF1E:  // ＞
        return NumberScript::kSymbol;
    default:
        break;
    }
    if ((code >= '0' && code <= '9') || (code >= 0xFF10 && code <= 0xFF19)) {
        return NumberScript::kNumber;
    }
    if ((code >= 'A' && code <= 'Z') || (code >= 'a' && code <= 'z') ||
        (code >= 0xFF21 && code <= 0xFF3A) || (code >= 0xFF41 && code <= 0xFF5A)) {
        return NumberScript::kAlphabet;
    }
    return NumberScript::kOther;
}

// 直前の字として、英数字と数えるか(Mozc の IsAlphabetOrNumber)。8記号も含む。
bool IsAlphanumericOrSymbol(NumberScript script) {
    return script == NumberScript::kNumber || script == NumberScript::kAlphabet ||
           script == NumberScript::kSymbol;
}

// Mozc の Composer::TransformCharactersForNumbers と同じ直し。
// 英数字と ー 、 。 の両方が無ければ、そのまま返す。ー → −(U+2212)、 、 → ，(U+FF0C)、
// 。 → ．(U+FF0E)。置き換え先は、常に全角。
std::string TransformForNumbers(const std::string &text) {
    const std::vector<std::string> chars = SplitUtf8(text);
    std::vector<NumberScript> scripts;
    scripts.reserve(chars.size());
    bool hasAlphanumerics = false;
    bool hasTarget = false;
    for (const std::string &ch : chars) {
        const NumberScript script = ClassifyForNumbers(FirstCodePoint(ch));
        scripts.push_back(script);
        if (script == NumberScript::kNumber || script == NumberScript::kAlphabet) {
            hasAlphanumerics = true;
        } else if (script == NumberScript::kJaHyphen || script == NumberScript::kJaComma ||
                   script == NumberScript::kJaPeriod) {
            hasTarget = true;
        }
    }
    if (!hasAlphanumerics || !hasTarget) {
        return text;
    }

    std::string result;
    for (size_t i = 0; i < chars.size(); ++i) {
        uint32_t code = FirstCodePoint(chars[i]);
        switch (scripts[i]) {
        case NumberScript::kJaHyphen: {
            // (i) 先頭の1つだけの ー で、次の字が数字。
            // (ii) 左に見て、ー 以外の最初の字が英数字(8記号も英字と同じ)。
            bool convert = false;
            if (i == 0) {
                convert = i + 1 < chars.size() && scripts[i + 1] == NumberScript::kNumber;
            } else {
                for (size_t j = i; j > 0; --j) {
                    if (scripts[j - 1] == NumberScript::kJaHyphen) {
                        continue;
                    }
                    convert = IsAlphanumericOrSymbol(scripts[j - 1]);
                    break;
                }
            }
            if (convert) {
                code = 0x2212;  // −
            }
            break;
        }
        case NumberScript::kJaComma:
            // 直前の1文字だけが英数字(8記号も英字と同じ)なら直す。
            if (i > 0 && IsAlphanumericOrSymbol(scripts[i - 1])) {
                code = 0xFF0C;  // ，
            }
            break;
        case NumberScript::kJaPeriod:
            if (i > 0 && IsAlphanumericOrSymbol(scripts[i - 1])) {
                code = 0xFF0E;  // ．
            }
            break;
        default:
            break;
        }
        result += EncodeUtf8(code);
    }
    return result;
}

// Mozc の japanese_util::FullWidthAsciiToHalfWidthAscii と同じ半角化。
// 表は data/preedit/fullwidthascii-halfwidthascii.tsv の95行。範囲 U+FF01〜U+FF5E のうち、
// ＂(U+FF02)・＇(U+FF07)・－(U+FF0D)・＼(U+FF3C)・～(U+FF5E) の5文字は表に無いので、
// 半角にしない。表に無い字は、そのまま。
std::string FullWidthAsciiToHalfWidth(const std::string &text) {
    std::string result;
    for (const std::string &ch : SplitUtf8(text)) {
        uint32_t code = FirstCodePoint(ch);
        const bool inTable = code >= 0xFF01 && code <= 0xFF5E &&
                             code != 0xFF02 && code != 0xFF07 && code != 0xFF0D &&
                             code != 0xFF3C && code != 0xFF5E;
        if (inTable) {
            code -= 0xFEE0;
        } else {
            switch (code) {
            case 0x3000:  // 全角の空白
                code = 0x20;
                break;
            case 0x201D:  // ”
                code = '"';
                break;
            case 0x2019:  // ’
                code = '\'';
                break;
            case 0x2212:  // −
                code = '-';
                break;
            case 0xFFE5:  // ￥
                code = '\\';
                break;
            case 0x301C:  // 〜
                code = '~';
                break;
            default:
                break;
            }
        }
        result += EncodeUtf8(code);
    }
    return result;
}

}  // namespace

Composition::Composition(const RomajiConverter &romaji) : romaji_(romaji) {}

void Composition::Type(char key) {
    if (key >= 'A' && key <= 'Z') {
        if (!english_) {
            // かなのモードで大文字: 先に保留を画面の文字にして、英字のモードにする。
            SettlePending();
            english_ = true;
            shiftCount_ = 1;
        } else {
            ++shiftCount_;
        }
        InsertCell(std::string(1, key), true);
        return;
    }
    if (key >= 'a' && key <= 'z') {
        if (english_) {
            if (shiftCount_ >= 2) {
                // 大文字が2つ以上続いたあとの小文字: かなに戻して、ローマ字として足す。
                english_ = false;
                shiftCount_ = 0;
                TypeRomaji(key);
                return;
            }
            shiftCount_ = 0;
            InsertCell(std::string(1, key), true);
            return;
        }
        TypeRomaji(key);
        return;
    }
    if (key >= '0' && key <= '9') {
        if (english_) {
            // 英字のモードの上段の数字: 半角のまま、英字のセル。連続の数は 0。
            shiftCount_ = 0;
            InsertCell(std::string(1, key), true);
            return;
        }
        TypeRomaji(key);
        return;
    }
    // それ以外(`-`、`'`、句読点などの記号、空白)。
    if (english_) {
        shiftCount_ = 0;
        InsertCell(std::string(1, key), true);
        return;
    }
    TypeRomaji(key);
}

void Composition::TypeRomaji(char key) {
    const RomajiStep step = romaji_.Advance(pendingRaw_ + key);
    for (const std::string &ch : SplitUtf8(step.settled)) {
        InsertCell(ch, false);
    }
    pendingRaw_ = step.pending;
    pendingText_ = step.pendingText;
}

void Composition::InsertLiteral(const std::string &ch) {
    SettlePending();
    InsertCell(ch, false);
    // 1文字をそのまま足したあとは、かなのモード。
    english_ = false;
    shiftCount_ = 0;
}

void Composition::SettlePending() {
    if (pendingText_.empty()) {
        pendingRaw_.clear();
        return;
    }
    for (const std::string &ch : SplitUtf8(pendingText_)) {
        InsertCell(ch, false);
    }
    pendingRaw_.clear();
    pendingText_.clear();
}

void Composition::InsertCell(const std::string &text, bool english) {
    cells_.insert(cells_.begin() + static_cast<std::ptrdiff_t>(cursor_),
                  Cell{text, english});
    ++cursor_;
}

void Composition::Backspace() {
    // Backspace のあとのモードは、消す前の状態で決める。消す文字(保留の末尾の
    // 1文字も数える)と、その左の文字が、両方とも英字のときだけ英字のモード。
    // 保留を削ったあとは、消す文字がかな系なので、どの場合もかなのモードになる。
    bool removedEnglish = false;
    bool leftEnglish = false;

    if (!pendingRaw_.empty()) {
        // 保留の末尾を1文字削って、保留の見え方を求め直す。消す文字は保留(かな系)。
        pendingRaw_.pop_back();
        const RomajiStep step = romaji_.Advance(pendingRaw_);
        for (const std::string &ch : SplitUtf8(step.settled)) {
            InsertCell(ch, false);
        }
        pendingRaw_ = step.pending;
        pendingText_ = step.pendingText;
    } else if (cursor_ > 0) {
        removedEnglish = cells_[cursor_ - 1].english;
        cells_.erase(cells_.begin() + static_cast<std::ptrdiff_t>(cursor_ - 1));
        --cursor_;
        if (cursor_ > 0) {
            leftEnglish = cells_[cursor_ - 1].english;
        }
    }

    shiftCount_ = 0;
    // 何も残らなければ、かな。
    english_ = removedEnglish && leftEnglish && !cells_.empty();
}

void Composition::RemoveTrailingBlank() {
    // 末尾は、画面の文字列(Preedit)の末尾。カーソルより右のセルも含めた、全体の最後。
    // 保留は、カーソルの位置で画面に挟まる。保留は、カーソルが末尾のときだけ、
    // 画面の末尾になる。そのときは、消さない(保留の左の空白を消すと、打った空白が消える)。
    // カーソルが末尾でなければ、保留の右にセルがあるので、画面の末尾はそのセル。
    if (cells_.empty() || cells_.back().text != " " ||
        (!pendingText_.empty() && cursor_ == cells_.size())) {
        return;
    }
    cells_.pop_back();
    if (cursor_ > cells_.size()) {
        cursor_ = cells_.size();
    }
    if (cells_.empty() && pendingRaw_.empty() && pendingText_.empty()) {
        english_ = false;
        shiftCount_ = 0;
    }
}

void Composition::Delete() {
    SettlePending();
    if (cursor_ < cells_.size()) {
        cells_.erase(cells_.begin() + static_cast<std::ptrdiff_t>(cursor_));
    }
    UpdateModeAfterEdit();
}

void Composition::MoveLeft() {
    SettlePending();
    if (cursor_ > 0) {
        --cursor_;
    }
    UpdateModeAfterEdit();
}

void Composition::MoveRight() {
    SettlePending();
    if (cursor_ < cells_.size()) {
        ++cursor_;
    }
    UpdateModeAfterEdit();
}

void Composition::MoveHome() {
    SettlePending();
    cursor_ = 0;
    english_ = false;
    shiftCount_ = 0;
}

void Composition::MoveEnd() {
    SettlePending();
    cursor_ = cells_.size();
    english_ = false;
    shiftCount_ = 0;
}

void Composition::Clear() {
    cells_.clear();
    cursor_ = 0;
    pendingRaw_.clear();
    pendingText_.clear();
    english_ = false;
    shiftCount_ = 0;
}

void Composition::UpdateModeAfterEdit() {
    shiftCount_ = 0;
    if (cells_.empty()) {
        english_ = false;
        return;
    }
    if (cursor_ != 0 &&
        (cursor_ == cells_.size() ||
         cells_[cursor_ - 1].english == cells_[cursor_].english)) {
        english_ = cells_[cursor_ - 1].english;
        return;
    }
    english_ = false;
}

std::string Composition::Preedit() const {
    // セルの並び(カーソルの左 + 右)を直してから、カーソルの位置に保留を挟む。
    // 直しは、どれも3バイトの字の置き換えなので、カーソルのバイト数は変わらない。
    std::string cellsText;
    for (size_t i = 0; i < cursor_; ++i) {
        cellsText += cells_[i].text;
    }
    const size_t cursorByte = cellsText.size();
    for (size_t i = cursor_; i < cells_.size(); ++i) {
        cellsText += cells_[i].text;
    }
    const std::string transformed = TransformForNumbers(cellsText);
    return transformed.substr(0, cursorByte) + pendingText_ + transformed.substr(cursorByte);
}

std::string Composition::Reading() const {
    return FullWidthAsciiToHalfWidth(Preedit());
}

size_t Composition::CursorByte() const {
    size_t bytes = 0;
    for (size_t i = 0; i < cursor_; ++i) {
        bytes += cells_[i].text.size();
    }
    bytes += pendingText_.size();
    return bytes;
}

bool Composition::Empty() const {
    return cells_.empty() && pendingRaw_.empty() && pendingText_.empty();
}

bool Composition::ContainsEnglish() const {
    for (const Cell &cell : cells_) {
        if (cell.english) {
            return true;
        }
    }
    return false;
}

bool Composition::ContainsDigit() const {
    for (const Cell &cell : cells_) {
        if (IsDigit(cell.text)) {
            return true;
        }
    }
    return false;
}

bool Composition::EnglishMode() const { return english_; }
