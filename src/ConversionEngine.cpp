#include "../include/ConversionEngine.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_set>
#include <utility>

#include "../include/Okurigana.h"

namespace {

// 読みの、i から始まる1文字のコードポイントとバイト数。壊れた並びは false。
bool NextCodePoint(const std::string& reading, size_t i, uint32_t* code, size_t* length) {
    const unsigned char lead = static_cast<unsigned char>(reading[i]);
    size_t n = 1;
    if ((lead & 0x80) == 0x00) {
        n = 1;
    } else if ((lead & 0xE0) == 0xC0) {
        n = 2;
    } else if ((lead & 0xF0) == 0xE0) {
        n = 3;
    } else if ((lead & 0xF8) == 0xF0) {
        n = 4;
    } else {
        return false;
    }
    if (i + n > reading.size()) {
        return false;
    }
    uint32_t value = 0;
    if (n == 1) {
        value = lead;
    } else if (n == 2) {
        value = lead & 0x1F;
    } else if (n == 3) {
        value = lead & 0x0F;
    } else {
        value = lead & 0x07;
    }
    for (size_t k = 1; k < n; ++k) {
        value = (value << 6) | (static_cast<unsigned char>(reading[i + k]) & 0x3F);
    }
    *code = value;
    *length = n;
    return true;
}

// 半角の数字・英字・記号(設計書 3.1)。
bool IsHalfWidthAlphanumericOrSign(uint32_t code) {
    if ((code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z') ||
        (code >= 'a' && code <= 'z')) {
        return true;
    }
    switch (code) {
    case ',':
    case '.':
    case '-':
    case '+':
    case '*':
    case '/':
    case '=':
    case '(':
    case ')':
    case '<':
    case '>':
        return true;
    default:
        return false;
    }
}

// トリガ(設計書 3.2): 読みに ー・半角の対象の字・全角の ， ． − が含まれるか。
bool NeedsConclusionCheck(const std::string& reading) {
    for (size_t i = 0; i < reading.size();) {
        uint32_t code = 0;
        size_t length = 1;
        if (!NextCodePoint(reading, i, &code, &length)) {
            return false;
        }
        if (code == 0x30FC || code == 0xFF0C || code == 0xFF0E || code == 0x2212 ||
            IsHalfWidthAlphanumericOrSign(code)) {
            return true;
        }
        i += length;
    }
    return false;
}

// 読みにひらがな(U+3041〜U+3096)が含まれるか。
bool HasHiragana(const std::string& reading) {
    for (size_t i = 0; i < reading.size();) {
        uint32_t code = 0;
        size_t length = 1;
        if (!NextCodePoint(reading, i, &code, &length)) {
            return false;
        }
        if (code >= 0x3041 && code <= 0x3096) {
            return true;
        }
        i += length;
    }
    return false;
}

// 先頭の1文字(UTF-8 のバイト列)。空なら空。
std::string FirstCharacter(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    uint32_t code = 0;
    size_t length = 1;
    if (!NextCodePoint(text, 0, &code, &length)) {
        return text.substr(0, 1);
    }
    return text.substr(0, length);
}

// 「・」読みに対する記号変換候補(辞書に無い「／」「/」等を補う)。
std::vector<std::string> SymbolCandidates(const std::string& reading) {
    if (reading == "・") return {"・", "／", "/", "÷", "…"};
    return {};
}

}  // namespace

ConversionEngine::ConversionEngine(const Dictionary& dictionary,
                                   const LearningStore* learning,
                                   const SentenceConverter* sentence)
    : dictionary_(dictionary), learning_(learning), sentence_(sentence) {}

bool ConversionEngine::IsEligibleReading(const std::string& reading) {
    size_t characters = 0;
    bool hasHiragana = false;
    bool hasFullWidthDigit = false;
    bool hasOtherAllowed = false;
    for (size_t i = 0; i < reading.size();) {
        uint32_t code = 0;
        size_t length = 0;
        if (!NextCodePoint(reading, i, &code, &length)) {
            return false;  // 不正なバイト、2バイト・4バイトの字
        }
        if (length != 1 && length != 3) {
            return false;
        }
        const bool hiragana = (code >= 0x3041 && code <= 0x3096);
        const bool longVowel = (code == 0x30FC);
        // 、。？！「」 (ime-project-punct-nav.md 10.2 の 4)。
        const bool punctuation = (code == 0x3001) || (code == 0x3002) ||
                                 (code == 0xFF1F) || (code == 0xFF01) ||
                                 (code == 0x300C) || (code == 0x300D);
        // 半角の数字・英字・記号と、直しの出力の全角の ， ． −(設計書 3.1・D7・D8)。
        const bool halfWidth = IsHalfWidthAlphanumericOrSign(code);
        const bool fullWidthSign = (code == 0xFF0C) || (code == 0xFF0E) || (code == 0x2212);
        const bool fullWidthDigit = (code >= 0xFF10 && code <= 0xFF19);
        const bool allowed = hiragana || longVowel || punctuation || halfWidth || fullWidthSign;
        if (!allowed && !fullWidthDigit) {
            return false;
        }
        hasHiragana = hasHiragana || hiragana;
        if (fullWidthDigit) {
            hasFullWidthDigit = true;
        } else if (allowed && !longVowel) {
            hasOtherAllowed = true;
        }
        ++characters;
        i += length;
    }
    // 全角の数字は、ひらがなを含まず、全角の数字でも ー でもない許す字を含むときだけ許す。
    // 凍結された受け入れテスト ADigitCountsAsOneCharacter の Repeat("１、", 30) のため。
    // 全角の数字だけの読み(１２)や、ー と全角の数字だけの読み(ー１)は、
    // 設計書 3.1・D8 のとおり許さない。
    if (hasFullWidthDigit && (hasHiragana || !hasOtherAllowed)) {
        return false;
    }
    return characters >= 2 && characters <= 60;
}

bool ConversionEngine::UsesSentenceConversion(const std::string& reading) const {
    if (sentence_ == nullptr || !IsEligibleReading(reading)) {
        return false;
    }
    if (!dictionary_.Lookup(reading).empty()) {
        return false;
    }
    // トリガが立つ読みだけ、結論を読みと比べる(設計書 3.2・D9)。
    // ひらがなを含む読み(例: 1じかん → 1時間)は、結論全体が読みと同じときだけ除外する。
    // ひらがなを含まない読み(例: 1.5, 1,000)は、先頭1文字が同じなら除外する。
    if (NeedsConclusionCheck(reading)) {
        const std::string conclusion = sentence_->Conclusion(reading);
        if (!conclusion.empty()) {
            if (HasHiragana(reading)) {
                if (conclusion == reading) {
                    return false;
                }
            } else if (FirstCharacter(conclusion) == FirstCharacter(reading)) {
                return false;
            }
        }
    }
    return true;
}

std::vector<std::string> ConversionEngine::Convert(const std::string& reading) const {
    std::vector<std::string> whole = dictionary_.Lookup(reading);

    // 文の変換(1段目): 読み全体が辞書に1語として載っていないときだけ、候補の先頭に置く。
    // 条件は、UsesSentenceConversion と同じ判定。whole は、下で使うので、そのまま。
    std::vector<std::string> sentenceCandidates;
    if (UsesSentenceConversion(reading)) {
        sentenceCandidates = sentence_->Convert(reading);
    }

    OkuriganaGroups okuri = OkuriganaCandidateGroups(dictionary_, reading);

    std::vector<std::string> filteredNatural;
    std::vector<std::string> filteredOther;
    if (!okuri.natural.empty() || !okuri.other.empty()) {
        std::unordered_set<std::string> wholeSet(whole.begin(), whole.end());
        filteredNatural.reserve(okuri.natural.size());
        for (std::string& candidate : okuri.natural) {
            if (wholeSet.find(candidate) == wholeSet.end()) {
                filteredNatural.push_back(std::move(candidate));
            }
        }
        filteredOther.reserve(okuri.other.size());
        for (std::string& candidate : okuri.other) {
            if (wholeSet.find(candidate) == wholeSet.end()) {
                filteredOther.push_back(std::move(candidate));
            }
        }
    }

    // 文の候補と同じ文字列は、今までの候補の側から除く(文の候補を残す)。
    if (!sentenceCandidates.empty()) {
        std::unordered_set<std::string> sentenceSet(sentenceCandidates.begin(),
                                                    sentenceCandidates.end());
        auto removeSentenceCandidates = [&sentenceSet](std::vector<std::string>& list) {
            list.erase(std::remove_if(list.begin(), list.end(),
                                      [&sentenceSet](const std::string& candidate) {
                                          return sentenceSet.find(candidate) !=
                                                 sentenceSet.end();
                                      }),
                       list.end());
        };
        removeSentenceCandidates(whole);
        removeSentenceCandidates(filteredNatural);
        removeSentenceCandidates(filteredOther);
    }

    const size_t insertIndex = std::min(kOkuriInsertIndex, whole.size());
    std::vector<std::string> merged;
    merged.reserve(sentenceCandidates.size() + whole.size() + filteredNatural.size() +
                   filteredOther.size());
    for (std::string& candidate : sentenceCandidates) {
        merged.push_back(std::move(candidate));
    }
    for (size_t i = 0; i < insertIndex; ++i) {
        merged.push_back(std::move(whole[i]));
    }
    for (std::string& candidate : filteredNatural) {
        merged.push_back(std::move(candidate));
    }
    for (size_t i = insertIndex; i < whole.size(); ++i) {
        merged.push_back(std::move(whole[i]));
    }
    for (std::string& candidate : filteredOther) {
        merged.push_back(std::move(candidate));
    }

    // 単一記号の候補を補う(すでに含まれている候補は重複追加しない)。
    std::vector<std::string> symbols = SymbolCandidates(reading);
    if (!symbols.empty()) {
        std::unordered_set<std::string> existing(merged.begin(), merged.end());
        for (std::string& sym : symbols) {
            if (existing.insert(sym).second) {
                merged.push_back(std::move(sym));
            }
        }
    }

    if (learning_ == nullptr) {
        return merged;
    }
    // Stable: candidates with the same count, and unlearned candidates
    // (count 0), keep the dictionary's order.
    std::stable_sort(merged.begin(), merged.end(),
                     [this, &reading](const std::string& a,
                                      const std::string& b) {
                         return learning_->Count(reading, a) >
                                learning_->Count(reading, b);
                     });
    return merged;
}
