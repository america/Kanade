#include "../include/Okurigana.h"

#include <cstdint>
#include <iterator>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace {

bool DecodeUtf8(const std::string& s, size_t pos, uint32_t& codepoint,
                size_t& len) {
    if (pos >= s.size()) {
        return false;
    }
    const unsigned char c0 = static_cast<unsigned char>(s[pos]);
    if ((c0 & 0x80u) == 0x00u) {
        codepoint = c0;
        len = 1;
        return true;
    }
    if ((c0 & 0xE0u) == 0xC0u) {
        if (pos + 1 >= s.size()) {
            return false;
        }
        const unsigned char c1 = static_cast<unsigned char>(s[pos + 1]);
        if ((c1 & 0xC0u) != 0x80u) {
            return false;
        }
        const uint32_t cp = (static_cast<uint32_t>(c0 & 0x1Fu) << 6) |
                            static_cast<uint32_t>(c1 & 0x3Fu);
        if (cp < 0x80u) {
            return false;
        }
        codepoint = cp;
        len = 2;
        return true;
    }
    if ((c0 & 0xF0u) == 0xE0u) {
        if (pos + 2 >= s.size()) {
            return false;
        }
        const unsigned char c1 = static_cast<unsigned char>(s[pos + 1]);
        const unsigned char c2 = static_cast<unsigned char>(s[pos + 2]);
        if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u) {
            return false;
        }
        const uint32_t cp = (static_cast<uint32_t>(c0 & 0x0Fu) << 12) |
                            (static_cast<uint32_t>(c1 & 0x3Fu) << 6) |
                            static_cast<uint32_t>(c2 & 0x3Fu);
        if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) {
            return false;
        }
        codepoint = cp;
        len = 3;
        return true;
    }
    if ((c0 & 0xF8u) == 0xF0u) {
        if (pos + 3 >= s.size()) {
            return false;
        }
        const unsigned char c1 = static_cast<unsigned char>(s[pos + 1]);
        const unsigned char c2 = static_cast<unsigned char>(s[pos + 2]);
        const unsigned char c3 = static_cast<unsigned char>(s[pos + 3]);
        if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u ||
            (c3 & 0xC0u) != 0x80u) {
            return false;
        }
        const uint32_t cp = (static_cast<uint32_t>(c0 & 0x07u) << 18) |
                            (static_cast<uint32_t>(c1 & 0x3Fu) << 12) |
                            (static_cast<uint32_t>(c2 & 0x3Fu) << 6) |
                            static_cast<uint32_t>(c3 & 0x3Fu);
        if (cp < 0x10000u || cp > 0x10FFFFu) {
            return false;
        }
        codepoint = cp;
        len = 4;
        return true;
    }
    return false;
}

// か行〜わ行(k g s z t d n h b p m y r w)の仮名に対する辞書の英字。
std::vector<char> ConsonantRowLetters(uint32_t cp) {
    switch (cp) {
    case 0x304Bu: case 0x304Du: case 0x304Fu: case 0x3051u: case 0x3053u:
        return {'k'};  // か き く け こ
    case 0x304Cu: case 0x304Eu: case 0x3050u: case 0x3052u: case 0x3054u:
        return {'g'};  // が ぎ ぐ げ ご
    case 0x3055u: case 0x3057u: case 0x3059u: case 0x305Bu: case 0x305Du:
        return {'s'};  // さ し す せ そ
    case 0x3056u: case 0x305Au: case 0x305Cu: case 0x305Eu:
        return {'z'};  // ざ ず ぜ ぞ
    case 0x3058u:
        return {'z', 'j'};  // じ
    case 0x305Fu: case 0x3064u: case 0x3066u: case 0x3068u:
        return {'t'};  // た つ て と
    case 0x3061u:
        return {'c', 't'};  // ち
    case 0x3060u: case 0x3062u: case 0x3065u: case 0x3067u: case 0x3069u:
        return {'d'};  // だ ぢ づ で ど
    case 0x306Au: case 0x306Bu: case 0x306Cu: case 0x306Du: case 0x306Eu:
        return {'n'};  // な に ぬ ね の
    case 0x306Fu: case 0x3072u: case 0x3075u: case 0x3078u: case 0x307Bu:
        return {'h'};  // は ひ ふ へ ほ
    case 0x3070u: case 0x3073u: case 0x3076u: case 0x3079u: case 0x307Cu:
        return {'b'};  // ば び ぶ べ ぼ
    case 0x3071u: case 0x3074u: case 0x3077u: case 0x307Au: case 0x307Du:
        return {'p'};  // ぱ ぴ ぷ ぺ ぽ
    case 0x307Eu: case 0x307Fu: case 0x3080u: case 0x3081u: case 0x3082u:
        return {'m'};  // ま み む め も
    case 0x3084u: case 0x3086u: case 0x3088u:
        return {'y'};  // や ゆ よ
    case 0x3089u: case 0x308Au: case 0x308Bu: case 0x308Cu: case 0x308Du:
        return {'r'};  // ら り る れ ろ
    case 0x308Fu: case 0x3092u:
        return {'w'};  // わ を
    default:
        return {};
    }
}

}  // namespace

std::vector<char> OkuriganaLetters(const std::string& tail) {
    uint32_t cp0 = 0;
    size_t len0 = 0;
    if (!DecodeUtf8(tail, 0, cp0, len0)) {
        return {};
    }

    if (cp0 == 0x3063u) {  // っ
        uint32_t cp1 = 0;
        size_t len1 = 0;
        if (!DecodeUtf8(tail, len0, cp1, len1)) {
            return {};
        }
        return ConsonantRowLetters(cp1);
    }

    switch (cp0) {
    case 0x3042u: return {'a'};  // あ
    case 0x3044u: return {'i'};  // い
    case 0x3046u: return {'u'};  // う
    case 0x3048u: return {'e'};  // え
    case 0x304Au: return {'o'};  // お
    case 0x3093u: return {'n'};  // ん
    default:
        return ConsonantRowLetters(cp0);
    }
}

bool IsNaturalOkuriEnding(const std::string& rest) {
    static const std::unordered_set<std::string_view> kEndings = {
        "",       "ます",   "ました", "ません", "ましょう", "て",     "で",
        "た",     "だ",     "たい",   "ない",   "なかった", "る",     "れる",
        "られる", "せる",   "かった", "く",     "くて",     "くない", "い",
        "さ",     "ば",     "れば",   "ければ", "たら",
    };
    return kEndings.find(rest) != kEndings.end();
}

OkuriganaGroups OkuriganaCandidateGroups(const Dictionary& dictionary,
                                         const std::string& reading) {
    std::vector<size_t> offsets;
    size_t pos = 0;
    while (pos < reading.size()) {
        uint32_t cp = 0;
        size_t len = 0;
        if (!DecodeUtf8(reading, pos, cp, len)) {
            return {};
        }
        if (cp < 0x3041u || cp > 0x3096u) {
            return {};
        }
        offsets.push_back(pos);
        pos += len;
    }

    const size_t n = offsets.size();
    if (n < 2) {
        return {};
    }
    offsets.push_back(reading.size());

    std::vector<std::string> natural;
    std::vector<std::string> other;
    std::unordered_set<std::string> seen;

    for (size_t stemLen = n - 1; stemLen >= 1; --stemLen) {
        if (n - stemLen > kOkuriMaxTailChars) {
            continue;
        }
        const std::string stem = reading.substr(0, offsets[stemLen]);
        const std::string tail = reading.substr(offsets[stemLen]);
        const std::string rest = reading.substr(offsets[stemLen + 1]);

        std::vector<std::string>& target =
            IsNaturalOkuriEnding(rest) ? natural : other;

        for (char letter : OkuriganaLetters(tail)) {
            std::string key = stem;
            key.push_back(letter);
            for (const std::string& candidate : dictionary.Lookup(key)) {
                std::string text = candidate + tail;
                if (seen.insert(text).second) {
                    target.push_back(std::move(text));
                }
            }
        }
    }

    return {std::move(natural), std::move(other)};
}

std::vector<std::string> OkuriganaCandidates(const Dictionary& dictionary,
                                              const std::string& reading) {
    OkuriganaGroups groups = OkuriganaCandidateGroups(dictionary, reading);
    std::vector<std::string> result = std::move(groups.natural);
    result.insert(result.end(),
                  std::make_move_iterator(groups.other.begin()),
                  std::make_move_iterator(groups.other.end()));
    return result;
}
