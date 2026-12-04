#include "../include/RomajiConverter.h"
#include <unordered_set>



namespace {

// ローマ字の表。Mozc の src/data/preedit/romanji-hiragana.tsv に、`?` `!` などの記号の行と
// `z/` を加えたもの。記号は全角にする(halfwidthascii-fullwidthascii.tsv)。ただし `/` は中黒、
// `\` は全角の円記号、`'` と `"` は閉じ側。
// 各行は、キー、出力、次の保留(3列目。無ければ空)。
struct TableEntry {
    const char *key;
    const char *output;
    const char *next;
};

const TableEntry kTable[] = {
    {"-", "ー", ""},
    {"~", "〜", ""},
    {".", "。", ""},
    {",", "、", ""},
    {"\"", "”", ""},
    {"#", "＃", ""},
    {"$", "＄", ""},
    {"%", "％", ""},
    {"&", "＆", ""},
    {"'", "’", ""},
    {"(", "（", ""},
    {")", "）", ""},
    {"*", "＊", ""},
    {"+", "＋", ""},
    {"/", "・", ""},
    {":", "：", ""},
    {";", "；", ""},
    {"<", "＜", ""},
    {"=", "＝", ""},
    {">", "＞", ""},
    {"@", "＠", ""},
    {"\\", "￥", ""},
    {"^", "＾", ""},
    {"_", "＿", ""},
    {"`", "｀", ""},
    {"{", "｛", ""},
    {"|", "｜", ""},
    {"}", "｝", ""},
    {"z.", "…", ""},
    {"z,", "‥", ""},
    {"z/", "・", ""},
    {"zh", "←", ""},
    {"zj", "↓", ""},
    {"zk", "↑", ""},
    {"zl", "→", ""},
    {"z-", "〜", ""},
    {"z[", "『", ""},
    {"z]", "』", ""},
    {"[", "「", ""},
    {"]", "」", ""},
    {"va", "ゔぁ", ""},
    {"vi", "ゔぃ", ""},
    {"vu", "ゔ", ""},
    {"ve", "ゔぇ", ""},
    {"vo", "ゔぉ", ""},
    {"vya", "ゔゃ", ""},
    {"vyi", "ゔぃ", ""},
    {"vyu", "ゔゅ", ""},
    {"vye", "ゔぇ", ""},
    {"vyo", "ゔょ", ""},
    {"qq", "っ", "q"},
    {"vv", "っ", "v"},
    {"ll", "っ", "l"},
    {"xx", "っ", "x"},
    {"kk", "っ", "k"},
    {"gg", "っ", "g"},
    {"ss", "っ", "s"},
    {"zz", "っ", "z"},
    {"jj", "っ", "j"},
    {"tt", "っ", "t"},
    {"tch", "っ", "ch"},
    {"dd", "っ", "d"},
    {"hh", "っ", "h"},
    {"ff", "っ", "f"},
    {"bb", "っ", "b"},
    {"pp", "っ", "p"},
    {"mm", "っ", "m"},
    {"yy", "っ", "y"},
    {"rr", "っ", "r"},
    {"ww", "っ", "w"},
    {"www", "w", "ww"},
    {"cc", "っ", "c"},
    {"kya", "きゃ", ""},
    {"kyi", "きぃ", ""},
    {"kyu", "きゅ", ""},
    {"kye", "きぇ", ""},
    {"kyo", "きょ", ""},
    {"gya", "ぎゃ", ""},
    {"gyi", "ぎぃ", ""},
    {"gyu", "ぎゅ", ""},
    {"gye", "ぎぇ", ""},
    {"gyo", "ぎょ", ""},
    {"sya", "しゃ", ""},
    {"syi", "しぃ", ""},
    {"syu", "しゅ", ""},
    {"sye", "しぇ", ""},
    {"syo", "しょ", ""},
    {"sha", "しゃ", ""},
    {"shi", "し", ""},
    {"shu", "しゅ", ""},
    {"she", "しぇ", ""},
    {"sho", "しょ", ""},
    {"zya", "じゃ", ""},
    {"zyi", "じぃ", ""},
    {"zyu", "じゅ", ""},
    {"zye", "じぇ", ""},
    {"zyo", "じょ", ""},
    {"tya", "ちゃ", ""},
    {"tyi", "ちぃ", ""},
    {"tyu", "ちゅ", ""},
    {"tye", "ちぇ", ""},
    {"tyo", "ちょ", ""},
    {"cha", "ちゃ", ""},
    {"chi", "ち", ""},
    {"chu", "ちゅ", ""},
    {"che", "ちぇ", ""},
    {"cho", "ちょ", ""},
    {"cya", "ちゃ", ""},
    {"cyi", "ちぃ", ""},
    {"cyu", "ちゅ", ""},
    {"cye", "ちぇ", ""},
    {"cyo", "ちょ", ""},
    {"dya", "ぢゃ", ""},
    {"dyi", "ぢぃ", ""},
    {"dyu", "ぢゅ", ""},
    {"dye", "ぢぇ", ""},
    {"dyo", "ぢょ", ""},
    {"tsa", "つぁ", ""},
    {"tsi", "つぃ", ""},
    {"tse", "つぇ", ""},
    {"tso", "つぉ", ""},
    {"tha", "てゃ", ""},
    {"thi", "てぃ", ""},
    {"t'i", "てぃ", ""},
    {"thu", "てゅ", ""},
    {"the", "てぇ", ""},
    {"tho", "てょ", ""},
    {"t'yu", "てゅ", ""},
    {"dha", "でゃ", ""},
    {"dhi", "でぃ", ""},
    {"d'i", "でぃ", ""},
    {"dhu", "でゅ", ""},
    {"dhe", "でぇ", ""},
    {"dho", "でょ", ""},
    {"d'yu", "でゅ", ""},
    {"twa", "とぁ", ""},
    {"twi", "とぃ", ""},
    {"twu", "とぅ", ""},
    {"twe", "とぇ", ""},
    {"two", "とぉ", ""},
    {"t'u", "とぅ", ""},
    {"dwa", "どぁ", ""},
    {"dwi", "どぃ", ""},
    {"dwu", "どぅ", ""},
    {"dwe", "どぇ", ""},
    {"dwo", "どぉ", ""},
    {"d'u", "どぅ", ""},
    {"nya", "にゃ", ""},
    {"nyi", "にぃ", ""},
    {"nyu", "にゅ", ""},
    {"nye", "にぇ", ""},
    {"nyo", "にょ", ""},
    {"hya", "ひゃ", ""},
    {"hyi", "ひぃ", ""},
    {"hyu", "ひゅ", ""},
    {"hye", "ひぇ", ""},
    {"hyo", "ひょ", ""},
    {"bya", "びゃ", ""},
    {"byi", "びぃ", ""},
    {"byu", "びゅ", ""},
    {"bye", "びぇ", ""},
    {"byo", "びょ", ""},
    {"pya", "ぴゃ", ""},
    {"pyi", "ぴぃ", ""},
    {"pyu", "ぴゅ", ""},
    {"pye", "ぴぇ", ""},
    {"pyo", "ぴょ", ""},
    {"fa", "ふぁ", ""},
    {"fi", "ふぃ", ""},
    {"fu", "ふ", ""},
    {"fe", "ふぇ", ""},
    {"fo", "ふぉ", ""},
    {"fya", "ふゃ", ""},
    {"fyu", "ふゅ", ""},
    {"fyo", "ふょ", ""},
    {"hwa", "ふぁ", ""},
    {"hwi", "ふぃ", ""},
    {"hwe", "ふぇ", ""},
    {"hwo", "ふぉ", ""},
    {"hwyu", "ふゅ", ""},
    {"mya", "みゃ", ""},
    {"myi", "みぃ", ""},
    {"myu", "みゅ", ""},
    {"mye", "みぇ", ""},
    {"myo", "みょ", ""},
    {"rya", "りゃ", ""},
    {"ryi", "りぃ", ""},
    {"ryu", "りゅ", ""},
    {"rye", "りぇ", ""},
    {"ryo", "りょ", ""},
    {"n'", "ん", ""},
    {"nn", "ん", ""},
    {"n", "ん", ""},
    {"xn", "ん", ""},
    {"a", "あ", ""},
    {"i", "い", ""},
    {"u", "う", ""},
    {"wu", "う", ""},
    {"e", "え", ""},
    {"o", "お", ""},
    {"xa", "ぁ", ""},
    {"xi", "ぃ", ""},
    {"xu", "ぅ", ""},
    {"xe", "ぇ", ""},
    {"xo", "ぉ", ""},
    {"la", "ぁ", ""},
    {"li", "ぃ", ""},
    {"lu", "ぅ", ""},
    {"le", "ぇ", ""},
    {"lo", "ぉ", ""},
    {"lyi", "ぃ", ""},
    {"xyi", "ぃ", ""},
    {"lye", "ぇ", ""},
    {"xye", "ぇ", ""},
    {"ye", "いぇ", ""},
    {"ka", "か", ""},
    {"ki", "き", ""},
    {"ku", "く", ""},
    {"ke", "け", ""},
    {"ko", "こ", ""},
    {"xka", "ヵ", ""},
    {"xke", "ヶ", ""},
    {"lka", "ヵ", ""},
    {"lke", "ヶ", ""},
    {"ga", "が", ""},
    {"gi", "ぎ", ""},
    {"gu", "ぐ", ""},
    {"ge", "げ", ""},
    {"go", "ご", ""},
    {"sa", "さ", ""},
    {"si", "し", ""},
    {"su", "す", ""},
    {"se", "せ", ""},
    {"so", "そ", ""},
    {"ca", "か", ""},
    {"ci", "し", ""},
    {"cu", "く", ""},
    {"ce", "せ", ""},
    {"co", "こ", ""},
    {"qa", "くぁ", ""},
    {"qi", "くぃ", ""},
    {"qu", "く", ""},
    {"qe", "くぇ", ""},
    {"qo", "くぉ", ""},
    {"kwa", "くぁ", ""},
    {"kwi", "くぃ", ""},
    {"kwu", "くぅ", ""},
    {"kwe", "くぇ", ""},
    {"kwo", "くぉ", ""},
    {"gwa", "ぐぁ", ""},
    {"gwi", "ぐぃ", ""},
    {"gwu", "ぐぅ", ""},
    {"gwe", "ぐぇ", ""},
    {"gwo", "ぐぉ", ""},
    {"swa", "すぁ", ""},
    {"swi", "すぃ", ""},
    {"swu", "すぅ", ""},
    {"swe", "すぇ", ""},
    {"swo", "すぉ", ""},
    {"zwa", "ずぁ", ""},
    {"zwi", "ずぃ", ""},
    {"zwu", "ずぅ", ""},
    {"zwe", "ずぇ", ""},
    {"zwo", "ずぉ", ""},
    {"za", "ざ", ""},
    {"zi", "じ", ""},
    {"zu", "ず", ""},
    {"ze", "ぜ", ""},
    {"zo", "ぞ", ""},
    {"ja", "じゃ", ""},
    {"ji", "じ", ""},
    {"ju", "じゅ", ""},
    {"je", "じぇ", ""},
    {"jo", "じょ", ""},
    {"jya", "じゃ", ""},
    {"jyi", "じぃ", ""},
    {"jyu", "じゅ", ""},
    {"jye", "じぇ", ""},
    {"jyo", "じょ", ""},
    {"ta", "た", ""},
    {"ti", "ち", ""},
    {"tu", "つ", ""},
    {"tsu", "つ", ""},
    {"te", "て", ""},
    {"to", "と", ""},
    {"da", "だ", ""},
    {"di", "ぢ", ""},
    {"du", "づ", ""},
    {"de", "で", ""},
    {"do", "ど", ""},
    {"xtu", "っ", ""},
    {"xtsu", "っ", ""},
    {"ltu", "っ", ""},
    {"ltsu", "っ", ""},
    {"na", "な", ""},
    {"ni", "に", ""},
    {"nu", "ぬ", ""},
    {"ne", "ね", ""},
    {"no", "の", ""},
    {"ha", "は", ""},
    {"hi", "ひ", ""},
    {"hu", "ふ", ""},
    {"he", "へ", ""},
    {"ho", "ほ", ""},
    {"ba", "ば", ""},
    {"bi", "び", ""},
    {"bu", "ぶ", ""},
    {"be", "べ", ""},
    {"bo", "ぼ", ""},
    {"pa", "ぱ", ""},
    {"pi", "ぴ", ""},
    {"pu", "ぷ", ""},
    {"pe", "ぺ", ""},
    {"po", "ぽ", ""},
    {"ma", "ま", ""},
    {"mi", "み", ""},
    {"mu", "む", ""},
    {"me", "め", ""},
    {"mo", "も", ""},
    {"xya", "ゃ", ""},
    {"lya", "ゃ", ""},
    {"ya", "や", ""},
    {"wyi", "ゐ", ""},
    {"xyu", "ゅ", ""},
    {"lyu", "ゅ", ""},
    {"yu", "ゆ", ""},
    {"wye", "ゑ", ""},
    {"xyo", "ょ", ""},
    {"lyo", "ょ", ""},
    {"yo", "よ", ""},
    {"ra", "ら", ""},
    {"ri", "り", ""},
    {"ru", "る", ""},
    {"re", "れ", ""},
    {"ro", "ろ", ""},
    {"xwa", "ゎ", ""},
    {"lwa", "ゎ", ""},
    {"wa", "わ", ""},
    {"wi", "うぃ", ""},
    {"we", "うぇ", ""},
    {"wo", "を", ""},
    {"wha", "うぁ", ""},
    {"whi", "うぃ", ""},
    {"whu", "う", ""},
    {"whe", "うぇ", ""},
    {"who", "うぉ", ""},
    {"?", "？", ""},
    {"!", "！", ""},
};

}  // namespace

RomajiConverter::RomajiConverter() {
    for (const TableEntry &entry : kTable) {
        const std::string key(entry.key);
        table_[key] = Entry{entry.output, entry.next};
        // 表のキーの途中(例: "k"、"tc")も、木の節として覚える。
        for (size_t length = 1; length < key.size(); ++length) {
            prefixes_.insert(key.substr(0, length));
        }
    }
}

std::string RomajiConverter::ToKatakana(const std::string& hiragana) const {
    std::string result;
    size_t i = 0;

    while (i < hiragana.size()) {
        unsigned char c0 = static_cast<unsigned char>(hiragana[i]);
        unsigned int codepoint = 0;
        int len = 1;

        if ((c0 & 0x80) == 0x00) {
            codepoint = c0;
            len = 1;
        } else if ((c0 & 0xE0) == 0xC0 && i + 1 < hiragana.size()) {
            codepoint = (static_cast<unsigned int>(c0 & 0x1F) << 6) |
                        (static_cast<unsigned char>(hiragana[i + 1]) & 0x3F);
            len = 2;
        } else if ((c0 & 0xF0) == 0xE0 && i + 2 < hiragana.size()) {
            codepoint = (static_cast<unsigned int>(c0 & 0x0F) << 12) |
                        ((static_cast<unsigned char>(hiragana[i + 1]) & 0x3F) << 6) |
                        (static_cast<unsigned char>(hiragana[i + 2]) & 0x3F);
            len = 3;
        } else if ((c0 & 0xF8) == 0xF0 && i + 3 < hiragana.size()) {
            codepoint = (static_cast<unsigned int>(c0 & 0x07) << 18) |
                        ((static_cast<unsigned char>(hiragana[i + 1]) & 0x3F) << 12) |
                        ((static_cast<unsigned char>(hiragana[i + 2]) & 0x3F) << 6) |
                        (static_cast<unsigned char>(hiragana[i + 3]) & 0x3F);
            len = 4;
        } else {
            // ここが正しい UTF-8 でないときは、文字列を壊さないように、
            // そのバイトをそのまま通す。
            result += hiragana[i];
            i += 1;
            continue;
        }

        // ひらがなのブロックは U+3041〜U+3096。カタカナのブロックは 0x60 上の
        // U+30A1 から始まり、同じ順に並んでいるので、一定の差を足せば
        // 変換できる。
        if (codepoint >= 0x3041 && codepoint <= 0x3096) {
            codepoint += 0x60;
        }

        if (codepoint <= 0x7F) {
            result += static_cast<char>(codepoint);
        } else if (codepoint <= 0x7FF) {
            result += static_cast<char>(0xC0 | (codepoint >> 6));
            result += static_cast<char>(0x80 | (codepoint & 0x3F));
        } else if (codepoint <= 0xFFFF) {
            result += static_cast<char>(0xE0 | (codepoint >> 12));
            result += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
            result += static_cast<char>(0x80 | (codepoint & 0x3F));
        } else {
            result += static_cast<char>(0xF0 | (codepoint >> 18));
            result += static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F));
            result += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F));
            result += static_cast<char>(0x80 | (codepoint & 0x3F));
        }

        i += len;
    }

    return result;
}

// 表の木を、キーの先頭から順にたどる(Mozc の Trie::LookUpPrefix と同じ)。
// たどり着いた所に行があれば found = true。行が無くても、木の途中まで進んだら
// used にその長さを入れて false を返す(保留に足すため)。
bool RomajiConverter::LookUpPrefix(const std::string &key, std::string *output,
                                   std::string *next, size_t *used,
                                   bool *fixed) const {
    size_t matched = 0;
    for (size_t length = 1; length <= key.size(); ++length) {
        const std::string prefix = key.substr(0, length);
        if (table_.find(prefix) != table_.end() ||
            prefixes_.find(prefix) != prefixes_.end()) {
            matched = length;
        } else {
            break;
        }
    }
    *used = matched;
    if (matched == 0) {
        return false;
    }
    const std::string prefix = key.substr(0, matched);
    const auto it = table_.find(prefix);
    if (it == table_.end()) {
        // 木の途中。まだ行が無い。
        *fixed = false;
        return false;
    }
    *output = it->second.output;
    *next = it->second.next;
    // さらに長いキーが無ければ、確定してよい。
    *fixed = prefixes_.find(prefix) == prefixes_.end();
    return true;
}

// Mozc の表の読み方で、打った文字を、確定するときの文字列にする。
// 保留(続きを待つ綴り)は、画面に見せる形(n は ん)で後ろに付ける。
std::string RomajiConverter::ToHiragana(const std::string& romaji) const {
    const RomajiStep step = Advance(romaji);
    return step.settled + step.pendingText;
}

// 打ちかけの綴り spelling の続きになれる仮名。
// 表の木を、綴りからたどる(Advance と同じ読み方): spelling を打ち終えた時点の保留
// (pending)を求め、その保留に、次に打てる1文字を足して、行が出たら、その行の出力を集める。
// 例: "k" の保留は "k" で、"ka" の か、"kk" の っ(3列目 k が残るので、続きに "k" を試す)、
// "ky" の保留は "ky" で、"kya" の きゃ などだけ("ka" の か は入らない)。出力の重複
// (例: "si" と "shi" の し)は、1つにする。表で進めないとき(文字の無い綴り)は、空。
std::vector<std::string> RomajiConverter::ContinuationsOfPending(
    const std::string& spelling) const {
    std::vector<std::string> continuations;
    if (spelling.empty()) {
        return continuations;
    }
    // 綴りは、英字だけで作る(表のキーは、英字・記号だけ。数字などの綴りは、表の外)。
    for (const char c : spelling) {
        if (c < 'a' || c > 'z') {
            return continuations;
        }
    }
    // 綴りを打ち終えた時点の保留。Advance と同じ読み方で読む。"nn" の ん(行が出て、保留が空)も
    // 保留として扱う(n の次の1文字を、仮名の組に数える)。
    const RomajiStep step = Advance(spelling);
    std::string pending = step.pending.empty() ? spelling : step.pending;

    std::unordered_set<std::string> seen;
    const auto add = [&continuations, &seen](const std::string& output) {
        if (seen.insert(output).second) {
            continuations.push_back(output);
        }
    };
    // 保留に、次に打てる1文字を足して、行が出たら、その出力。保守的に、行の出力と、その行の
    // 3列目(例: "kk" の k)に続く行の出力も集める(「っ」の次の行と、「っ」の続き)。保留の
    // 先頭の文字は、打ちかけの1文字目と同じ種類の行にだけ使う(表のどの行の 3列目も、行の
    // 種類の文字か "h" なので、"n" の 3列目として並ぶ行を、な行と間違えないため)。
    const char first = pending.front();
    std::string tail = pending;
    for (;;) {
        for (char c = 'a'; c <= 'z'; ++c) {
            const auto it = table_.find(tail + c);
            if (it == table_.end()) {
                continue;
            }
            if (tail == pending || it->second.next[0] == first) {
                add(it->second.output);
            }
        }
        std::string continuation;
        for (char c = 'a'; c <= 'z'; ++c) {
            if (prefixes_.find(tail + c) != prefixes_.end()) {
                continuation = tail + c;
                break;
            }
        }
        if (continuation.empty()) {
            break;
        }
        tail = continuation;
    }
    return continuations;
}

// 1キーずつ足していく読み方。保留を結果へ足す前の result を settled として返す。
RomajiStep RomajiConverter::Advance(const std::string& pendingAndNewKey) const {
    std::string result;
    std::string pending;
    std::string ambiguous;

    size_t i = 0;
    while (i < pendingAndNewKey.size()) {
        const char c = pendingAndNewKey[i];
        const std::string key = pending + c;
        std::string output;
        std::string next;
        size_t used = 0;
        bool fixed = false;
        const bool found = LookUpPrefix(key, &output, &next, &used, &fixed);

        if (!found) {
            if (used == 0) {
                // どのキーの途中でもない: その1文字を、そのまま出す。
                result += c;
                ++i;
                continue;
            }
            if (used == pending.size()) {
                // 保留は、この文字では伸びない。保留を確定して、この文字をやり直す。
                result += ambiguous.empty() ? pending : ambiguous;
                pending.clear();
                ambiguous.clear();
                continue;
            }
            // 木の途中まで進んだ。保留に足す。
            pending = key;
            ambiguous.clear();
            ++i;
            continue;
        }

        if (used == pending.size()) {
            // 行が保留に当たった。この文字は、次の保留として、やり直す。
            result += output;
            pending = next;
            ambiguous.clear();
            continue;
        }

        if (fixed) {
            // 行があり、さらに長いキーが無い: 確定する。
            result += output;
            pending = next;
            ambiguous.clear();
        } else {
            // 行はあるが、さらに長いキーがあり得る: 保留のまま待つ。
            pending = key;
            ambiguous = output;
        }
        ++i;
    }

    RomajiStep step;
    step.settled = result;
    step.pending = pending;
    step.pendingText = ambiguous.empty() ? pending : ambiguous;
    return step;
}
