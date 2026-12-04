#include "../include/BoundaryRules.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// パターンの文法だけを扱う小さな照合器。
// std::regex は使わない(品詞 2672 個 × 規則 約500行の照合が、起動時間に効くおそれがあるため)。
//   pattern := ['^'] element+ ['$']
//   element := 文字 | '*' | group
//   group   := '(' alternative ('|' alternative)* ')'
//   alternative := (文字 | '*')+
// 照合は、品詞名の先頭から。'*' は、',' 以外の1文字以上。'^' は、無視する(先頭からの照合なので、効果が無い)。
// '$' があるときだけ、品詞名の最後まで当たることを要求する。
// boundary.def は、パターンが ',' で終わらないとき、当たった位置の次が ',' か品詞名の終わりであることも要求する。
// 品詞名が空のとき、当たるのは '*' だけのパターンだけ('*' は、',' 以外の1文字以上を要求するため)。

namespace {

using Codes = std::vector<char32_t>;

// 使えない文字。'^' と '$' は、先頭・末尾だけに置ける(別に調べる)。
bool IsUnusableCharacter(char c) {
    return c == '[' || c == ']' || c == '\\' || c == '.' || c == '+' || c == '?' || c == '{' ||
           c == '}';
}

// 空白(スペース・タブ・\r)。列を分けるのに使う。
bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }

// text の i から始まる、UTF-8 の1文字。符号位置を *code に入れて、次の文字の先頭の位置を返す。
size_t NextCodePoint(const std::string& text, size_t i, char32_t* code) {
    const unsigned char lead = static_cast<unsigned char>(text[i]);
    size_t length = 1;
    char32_t value = lead;
    if ((lead & 0xE0) == 0xC0) {
        length = 2;
        value = lead & 0x1F;
    } else if ((lead & 0xF0) == 0xE0) {
        length = 3;
        value = lead & 0x0F;
    } else if ((lead & 0xF8) == 0xF0) {
        length = 4;
        value = lead & 0x07;
    }
    if (i + length > text.size()) {
        length = 1;
        value = lead;
    }
    for (size_t k = 1; k < length; ++k) {
        value = (value << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
    }
    *code = value;
    return i + length;
}

// UTF-8 の文字列を、符号位置の並びにする。
Codes ToCodes(const std::string& text) {
    Codes codes;
    for (size_t i = 0; i < text.size();) {
        char32_t code = 0;
        i = NextCodePoint(text, i, &code);
        codes.push_back(code);
    }
    return codes;
}

// 文法に合えば true。合わなければ false で、理由を *error に入れる。
bool ValidatePattern(const std::string& pattern, std::string* error) {
    size_t begin = 0;
    size_t end = pattern.size();
    if (end > 0 && pattern.front() == '^') {
        begin = 1;
    }
    if (end > begin && pattern.back() == '$') {
        --end;
    }
    if (begin >= end) {
        *error = "要素が1つも無いパターン: " + pattern;
        return false;
    }
    bool inGroup = false;
    size_t elementsInAlternative = 0;  // いまの選択肢に、文字か '*' が、いくつ入っているか
    for (size_t i = begin; i < end; ++i) {
        const char c = pattern[i];
        if (IsUnusableCharacter(c)) {
            *error = std::string("使えない文字 ") + c + ": " + pattern;
            return false;
        }
        if (c == '^' || c == '$') {
            *error = std::string("先頭・末尾以外の ") + c + ": " + pattern;
            return false;
        }
        if (c == '(') {
            if (inGroup) {
                *error = "入れ子のグループ: " + pattern;
                return false;
            }
            inGroup = true;
            elementsInAlternative = 0;
            continue;
        }
        if (c == ')') {
            if (!inGroup) {
                *error = "対応しない ): " + pattern;
                return false;
            }
            if (elementsInAlternative == 0) {
                *error = "空のグループ・空の選択肢: " + pattern;
                return false;
            }
            inGroup = false;
            continue;
        }
        if (c == '|') {
            if (!inGroup) {
                *error = "グループの外の |: " + pattern;
                return false;
            }
            if (elementsInAlternative == 0) {
                *error = "空のグループ・空の選択肢: " + pattern;
                return false;
            }
            elementsInAlternative = 0;
            continue;
        }
        // 文字(UTF-8 の先頭のバイト)と '*' は、要素。
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++elementsInAlternative;
        }
    }
    if (inGroup) {
        *error = "閉じていないグループ: " + pattern;
        return false;
    }
    return true;
}

// パターンの構成要素。
struct Element {
    enum Kind { kCharacter, kStar, kGroup };
    Kind kind = kCharacter;
    char32_t character = 0;                 // kCharacter
    std::vector<Codes> alternatives;        // kGroup(選択肢に入る '*' は、U'*')
};

// 文法の合ったパターンを、要素の並びにする(文法の検査は ValidatePattern で済んでいる前提)。
std::vector<Element> ParseElements(const std::string& pattern, bool starAlone) {
    std::vector<Element> elements;
    Element star;
    star.kind = Element::kStar;
    if (starAlone) {
        elements.push_back(star);
        return elements;
    }
    size_t begin = 0;
    size_t end = pattern.size();
    // 1文字しかないパターンの '^' と '$' は、文法の検査で失敗している(ここには来ない)。
    if (end > 1 && pattern.front() == '^') {
        begin = 1;
    }
    if (end > begin + 1 && pattern.back() == '$') {
        --end;
    }
    // グループの中は alternative に溜めて、')' で1つの要素にする。グループの外は、その場で要素にする。
    Codes alternative;
    Element group;
    group.kind = Element::kGroup;
    bool inGroup = false;
    size_t i = begin;
    while (i < end) {
        const char c = pattern[i];
        if (c == ')') {
            group.alternatives.push_back(alternative);
            elements.push_back(group);
            group.alternatives.clear();
            alternative.clear();
            inGroup = false;
            ++i;
            continue;
        }
        if (inGroup) {
            if (c == '(') {
                alternative.clear();
            } else if (c == '|') {
                group.alternatives.push_back(alternative);
                alternative.clear();
            } else if (c == '*') {
                alternative.push_back(U'*');
            } else {
                char32_t code = 0;
                i = NextCodePoint(pattern, i, &code);
                alternative.push_back(code);
                continue;
            }
            ++i;
            continue;
        }
        if (c == '(') {
            inGroup = true;
            ++i;
        } else if (c == '*') {
            elements.push_back(star);
            ++i;
        } else {
            char32_t code = 0;
            i = NextCodePoint(pattern, i, &code);
            Element character;
            character.kind = Element::kCharacter;
            character.character = code;
            elements.push_back(character);
        }
    }
    return elements;
}

// 規則のファイルの1行分の、パターン(文法を確かめて、要素にしたもの)。
struct CompiledPattern {
    bool starAlone = false;
    bool anchoredAtEnd = false;
    bool endsWithComma = false;
    bool hasStar = false;   // 要素の中に '*' があるか
    size_t minLength = 0;   // '*' の無いパターンが、当たるのに要る、品詞名の文字数
    std::vector<Element> elements;
};

// パターン1つを、文法を確かめて、要素にする。失敗なら false と理由。
bool CompilePattern(const std::string& pattern, CompiledPattern* compiled, std::string* error) {
    compiled->starAlone = pattern == "*";
    compiled->anchoredAtEnd = !pattern.empty() && pattern.back() == '$';
    compiled->endsWithComma = !pattern.empty() && pattern.back() == ',';
    if (compiled->starAlone) {
        return true;
    }
    if (!ValidatePattern(pattern, error)) {
        return false;
    }
    compiled->elements = ParseElements(pattern, false);
    for (const Element& element : compiled->elements) {
        ++compiled->minLength;  // グループの選択肢は、どれも1文字以上(文法で確かめてある)
        if (element.kind == Element::kStar) {
            compiled->hasStar = true;
        } else if (element.kind == Element::kGroup) {
            for (const Codes& alternative : element.alternatives) {
                for (char32_t code : alternative) {
                    if (code == U'*') {
                        compiled->hasStar = true;
                    }
                }
            }
        }
    }
    return true;
}

// 位置の集合を、文字か '*' の1つ分、広げる。
//   文字: 品詞名の、その位置の文字が、同じとき、1つ先へ。
//   '*':  ',' 以外の1文字以上。位置 p から、',' でない文字のあとの位置まで。
void StepUnit(char32_t unit, const Codes& name, const std::vector<size_t>& positions,
              std::vector<size_t>* next) {
    next->clear();
    for (size_t p : positions) {
        if (unit != U'*') {
            if (p < name.size() && name[p] == unit) {
                next->push_back(p + 1);
            }
            continue;
        }
        for (size_t q = p + 1; q <= name.size() && name[q - 1] != U','; ++q) {
            next->push_back(q);
        }
    }
}

// 位置の集合を、要素1つ分、広げる(重複を除いて、小さい順にする)。
void StepElement(const Element& element, const Codes& name, const std::vector<size_t>& positions,
                 std::vector<size_t>* next) {
    if (next == &positions) {
        return;  // 呼ぶ側の間違い(結果が空になるので、何もしない)
    }
    std::vector<size_t> current;
    if (element.kind == Element::kGroup) {
        // 選択肢の1つずつを、選択肢の要素(文字と '*')ごとに広げて、まとめる。
        for (const Codes& alternative : element.alternatives) {
            std::vector<size_t> inside = positions;
            for (char32_t unit : alternative) {
                std::vector<size_t> stepped;
                StepUnit(unit, name, inside, &stepped);
                inside.swap(stepped);
                if (inside.empty()) {
                    break;
                }
            }
            current.insert(current.end(), inside.begin(), inside.end());
        }
    } else {
        // kCharacter は、その文字。kStar は、'*'。
        StepUnit(element.kind == Element::kStar ? U'*' : element.character, name, positions,
                 &current);
    }
    std::sort(current.begin(), current.end());
    current.erase(std::unique(current.begin(), current.end()), current.end());
    next->swap(current);
}

// パターンが、品詞名に当たるか。boundary が true(boundary.def のパターン)のとき、',' で終わらない
// パターンは、当たった位置の次が ',' か品詞名の終わりであることも要求する((?:,|$))。
bool Matches(const CompiledPattern& pattern, const Codes& name, bool boundary) {
    if (pattern.starAlone) {
        // '*' だけのパターン(segmenter.def)は、品詞名が空の番号にも当たる(すべての品詞)。
        // boundary.def の '*' は、',' 以外の1文字以上なので、空の品詞名には当たらない。
        return !boundary || !name.empty();
    }
    if (!pattern.hasStar && pattern.minLength > name.size()) {
        return false;  // '*' の無いパターンが、品詞名より長い
    }
    std::vector<size_t> positions{0};  // 品詞名の先頭
    for (const Element& element : pattern.elements) {
        std::vector<size_t> next;
        StepElement(element, name, positions, &next);
        positions.swap(next);
        if (positions.empty()) {
            return false;
        }
    }
    for (size_t p : positions) {
        if (pattern.anchoredAtEnd && p != name.size()) {
            continue;
        }
        if (boundary && !pattern.endsWithComma && p != name.size() && name[p] != U',') {
            continue;
        }
        return true;
    }
    return false;
}

// 規則のファイルを、意味のある行(空白で分けた列)にする。
// 読み飛ばす行: 空白だけの行、先頭の文字が # の行。行末の \r は、取る。
void ReadRuleLines(const std::string& text, std::vector<std::vector<std::string>>* rows) {
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        bool blank = true;
        for (char c : line) {
            if (!IsSpace(c)) {
                blank = false;
                break;
            }
        }
        if (blank || line.front() == '#') {
            continue;
        }
        std::vector<std::string> fields;
        size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && IsSpace(line[i])) {
                ++i;
            }
            const size_t fieldStart = i;
            while (i < line.size() && !IsSpace(line[i])) {
                ++i;
            }
            if (i > fieldStart) {
                fields.push_back(line.substr(fieldStart, i - fieldStart));
            }
        }
        rows->push_back(std::move(fields));
    }
}

// 整数(符号と数字だけ)。0〜65535 の範囲か *inRange に入れる。
bool ParseCost(const std::string& text, int32_t* value, bool* inRange) {
    *inRange = false;
    if (text.empty()) {
        return false;
    }
    size_t i = 0;
    if (text[0] == '+') {
        i = 1;
    }
    if (i >= text.size()) {
        return false;
    }
    int64_t parsed = 0;
    for (; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        if (parsed <= 65536) {
            parsed = parsed * 10 + (text[i] - '0');
        }
    }
    *value = static_cast<int32_t>(parsed);
    *inRange = parsed >= 0 && parsed <= 65535;
    return true;
}

// 小文字にする(true・false の比較のため。ASCII だけ)。
std::string ToLower(const std::string& text) {
    std::string lower = text;
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return lower;
}

// segmenter.def の1行。
struct SegmenterRule {
    CompiledPattern left;
    CompiledPattern right;
    bool boundary;
};

}  // namespace

std::unique_ptr<BoundaryRules> BoundaryRules::Parse(const std::vector<std::string>& posNames,
                                                    const std::string& boundaryDefText,
                                                    const std::string& segmenterDefText,
                                                    std::string* error) {
    std::unique_ptr<BoundaryRules> rules;
    try {
        rules.reset(new BoundaryRules());
        const size_t n = posNames.size();
        rules->n_ = static_cast<int32_t>(n);

        std::vector<Codes> names;
        names.reserve(n);
        for (const std::string& name : posNames) {
            names.push_back(ToCodes(name));
        }

        // ---- segmenter.def ----
        std::vector<std::vector<std::string>> rows;
        ReadRuleLines(segmenterDefText, &rows);
        std::vector<SegmenterRule> segmenterRules;
        // 規則ごとの、左・右の品詞の、当たる番号の集合(番号の昇順)。規則の意味は、
        // 上から順に、最初に当たった行が勝つ、なので、集合にすれば、マスごとの照合が要らない。
        std::vector<std::vector<int32_t>> segmenterLeft;
        std::vector<std::vector<int32_t>> segmenterRight;
        for (size_t i = 0; i < rows.size(); ++i) {
            const std::vector<std::string>& fields = rows[i];
            const std::string where =
                "segmenter.def: " + std::to_string(i + 1) + "番目の行(コメントを除いて数える)";
            if (fields.size() != 3) {
                *error = where + ": 3列でない";
                return nullptr;
            }
            const std::string result = ToLower(fields[2]);
            if (result != "true" && result != "false") {
                *error = where + ": 結果が true でも false でもない";
                return nullptr;
            }
            SegmenterRule rule;
            rule.boundary = result == "true";
            std::string patternError;
            if (!CompilePattern(fields[0], &rule.left, &patternError)) {
                *error = where + ": " + patternError;
                return nullptr;
            }
            if (!CompilePattern(fields[1], &rule.right, &patternError)) {
                *error = where + ": " + patternError;
                return nullptr;
            }
            std::vector<int32_t> left;
            std::vector<int32_t> right;
            for (int32_t pos = 1; pos < rules->n_; ++pos) {
                if (Matches(rule.left, names[static_cast<size_t>(pos)], false)) {
                    left.push_back(pos);
                }
                if (Matches(rule.right, names[static_cast<size_t>(pos)], false)) {
                    right.push_back(pos);
                }
            }
            segmenterRules.push_back(std::move(rule));
            segmenterLeft.push_back(std::move(left));
            segmenterRight.push_back(std::move(right));
        }

        // ---- boundary.def ----
        rows.clear();
        ReadRuleLines(boundaryDefText, &rows);
        std::vector<std::pair<CompiledPattern, int32_t>> prefixRules;
        std::vector<std::pair<CompiledPattern, int32_t>> suffixRules;
        for (size_t i = 0; i < rows.size(); ++i) {
            const std::vector<std::string>& fields = rows[i];
            const std::string where =
                "boundary.def: " + std::to_string(i + 1) + "番目の行(コメントを除いて数える)";
            if (fields.size() != 3 || (fields[0] != "PREFIX" && fields[0] != "SUFFIX")) {
                *error = where + ": 3列でない、またはラベルが違う";
                return nullptr;
            }
            int32_t cost = 0;
            bool inRange = false;
            if (!ParseCost(fields[2], &cost, &inRange)) {
                *error = where + ": コストが整数でない";
                return nullptr;
            }
            if (!inRange) {
                *error = where + ": コストが 0〜65535 でない";
                return nullptr;
            }
            CompiledPattern pattern;
            std::string patternError;
            if (!CompilePattern(fields[1], &pattern, &patternError)) {
                *error = where + ": " + patternError;
                return nullptr;
            }
            if (fields[0] == "PREFIX") {
                prefixRules.emplace_back(pattern, cost);
            } else {
                suffixRules.emplace_back(pattern, cost);
            }
        }

        // ---- 境界表(N×N)----
        // 品詞番号 0(文頭・文末)の行と列は、必ず区切る。それ以外のマスは、segmenter.def の上から順に、
        // 最初に当たった行の結果を入れる。行が無いマスは true(初期値)。
        // 各マスは、最初に当たった行の結果で上書きする(true・false の両方)。
        const size_t wordsPerRow = (n + 63) / 64;
        std::vector<uint64_t> fullRow(wordsPerRow, ~uint64_t{0});
        if (n % 64 != 0) {
            fullRow.back() &= (uint64_t{1} << (n % 64)) - 1;
        }
        rules->boundaryBits_.assign(wordsPerRow * n, 0);
        for (size_t rid = 0; rid < n; ++rid) {
            std::copy(fullRow.begin(), fullRow.end(), rules->boundaryBits_.begin() + rid * wordsPerRow);
        }
        std::vector<uint64_t> decided(wordsPerRow * n, 0);  // 行に当たったマス(bit = 1)
        for (size_t r = 0; r < segmenterRules.size(); ++r) {
            for (int32_t rid : segmenterLeft[r]) {
                if (rid == 0) {
                    continue;
                }
                const size_t rowBase = static_cast<size_t>(rid) * wordsPerRow;
                for (int32_t lid : segmenterRight[r]) {
                    if (lid == 0) {
                        continue;
                    }
                    const uint64_t bit = uint64_t{1} << (static_cast<size_t>(lid) % 64);
                    const size_t word = rowBase + static_cast<size_t>(lid) / 64;
                    if ((decided[word] & bit) != 0) {
                        continue;  // 上の行で、もう決まっている
                    }
                    decided[word] |= bit;
                    if (segmenterRules[r].boundary) {
                        rules->boundaryBits_[word] |= bit;  // true
                    } else {
                        rules->boundaryBits_[word] &= ~bit;  // false
                    }
                }
            }
        }

        // ---- 罰則 ----
        rules->prefixPenalties_.assign(n, 0);
        rules->suffixPenalties_.assign(n, 0);
        for (size_t pos = 0; pos < n; ++pos) {
            for (const auto& rule : prefixRules) {
                if (Matches(rule.first, names[pos], true)) {
                    rules->prefixPenalties_[pos] = rule.second;
                    break;
                }
            }
            for (const auto& rule : suffixRules) {
                if (Matches(rule.first, names[pos], true)) {
                    rules->suffixPenalties_[pos] = rule.second;
                    break;
                }
            }
        }
    } catch (...) {
        if (error != nullptr) {
            *error = "規則の読み込み中の例外";
        }
        return nullptr;
    }
    if (error != nullptr) {
        error->clear();
    }
    return rules;
}

std::unique_ptr<BoundaryRules> BoundaryRules::FromBuilt(
    int32_t n, const std::vector<uint64_t>& boundaryBits,
    const std::vector<int32_t>& prefixPenalties,
    const std::vector<int32_t>& suffixPenalties) {
    if (n < 0) {
        return nullptr;
    }
    const size_t nSize = static_cast<size_t>(n);
    const size_t wordsPerRow = (nSize + 63) / 64;
    if (boundaryBits.size() != wordsPerRow * nSize) {
        return nullptr;
    }
    if (prefixPenalties.size() != nSize || suffixPenalties.size() != nSize) {
        return nullptr;
    }
    try {
        std::unique_ptr<BoundaryRules> rules(new BoundaryRules());
        rules->n_ = n;
        rules->boundaryBits_ = boundaryBits;
        rules->prefixPenalties_ = prefixPenalties;
        rules->suffixPenalties_ = suffixPenalties;
        return rules;
    } catch (...) {
        return nullptr;
    }
}

bool BoundaryRules::IsBoundary(int32_t rid, int32_t lid) const {
    if (rid <= 0 || lid <= 0 || rid >= n_ || lid >= n_) {
        return true;
    }
    // 行 rid は、boundaryBits_ の中の、rid 番目の (N+63)/64 個の語。
    const size_t wordsPerRow = (static_cast<size_t>(n_) + 63) / 64;
    const size_t index = static_cast<size_t>(rid) * wordsPerRow +
                         static_cast<size_t>(lid) / 64;
    return ((boundaryBits_[index] >> (static_cast<size_t>(lid) % 64)) & 1) != 0;
}

int32_t BoundaryRules::PrefixPenalty(int32_t lid) const {
    if (lid < 0 || lid >= n_) {
        return 0;
    }
    return prefixPenalties_[static_cast<size_t>(lid)];
}

int32_t BoundaryRules::SuffixPenalty(int32_t rid) const {
    if (rid < 0 || rid >= n_) {
        return 0;
    }
    return suffixPenalties_[static_cast<size_t>(rid)];
}

int32_t BoundaryRules::partOfSpeechCount() const { return n_; }
