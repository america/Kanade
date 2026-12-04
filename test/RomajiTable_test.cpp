// ローマ字の表の受け入れテスト(Mozc の表との一致)。
//
// 期待値の出どころ: Mozc の src/data/preedit/romanji-hiragana.tsv
//   (google/mozc のコミット 1527a4cd1217cec4611cd4bc8d46f8c66ea79e6a、323行、
//    sha256 fcb900e311d32ced05499c86e236d1084fb0c0937398deb6311fc6c7287a7821)。
// 1つの綴り = 1項目。ToHiragana(綴り) が、表の出力(2列目)と一致することを確かめる。
// 表の行の分け方: 清音 59、濁音 26、拗音 51、促音 22 の行、撥音 4、小書き 30、外来音 114。
// 外来音の114には、`'` を使う6綴り(t'i t'yu t'u d'i d'yu d'u)を含む。
// 促音・撥音は、表の行だけでなく、前後の文字との組み合わせも、項目にしてある。

#include "../include/RomajiConverter.h"

#include <gtest/gtest.h>

#include <cctype>
#include <iterator>
#include <string>

namespace {

struct Spelling {
    const char* typed;     // 打つ綴り
    const char* expected;  // ToHiragana の結果
};

// テスト名: 「連番_綴り」。綴りに使えない文字(' - , . [ ] ? !)は、名前に使えないので、置き換える。
std::string SpellingName(const ::testing::TestParamInfo<Spelling>& info) {
    std::string name = std::to_string(info.index) + "_";
    for (const char c : std::string(info.param.typed)) {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
            name += c;
        } else if (c == '\'') {
            name += "Apos";
        } else if (c == '-') {
            name += "Minus";
        } else if (c == ',') {
            name += "Comma";
        } else if (c == '.') {
            name += "Period";
        } else if (c == '[') {
            name += "BracketL";
        } else if (c == ']') {
            name += "BracketR";
        } else if (c == '?') {
            name += "Question";
        } else if (c == '!') {
            name += "Exclam";
        } else if (c == '/') {
            name += "Slash";
        } else {
            name += '_';
        }
    }
    return name;
}

const Spelling kSeion[] = {
    {"shi", "し"}, {"chi", "ち"}, {"fu", "ふ"}, {"a", "あ"},
    {"i", "い"}, {"u", "う"}, {"wu", "う"}, {"e", "え"},
    {"o", "お"}, {"ka", "か"}, {"ki", "き"}, {"ku", "く"},
    {"ke", "け"}, {"ko", "こ"}, {"sa", "さ"}, {"si", "し"},
    {"su", "す"}, {"se", "せ"}, {"so", "そ"}, {"ca", "か"},
    {"ci", "し"}, {"cu", "く"}, {"ce", "せ"}, {"co", "こ"},
    {"qu", "く"}, {"ta", "た"}, {"ti", "ち"}, {"tu", "つ"},
    {"tsu", "つ"}, {"te", "て"}, {"to", "と"}, {"na", "な"},
    {"ni", "に"}, {"nu", "ぬ"}, {"ne", "ね"}, {"no", "の"},
    {"ha", "は"}, {"hi", "ひ"}, {"hu", "ふ"}, {"he", "へ"},
    {"ho", "ほ"}, {"ma", "ま"}, {"mi", "み"}, {"mu", "む"},
    {"me", "め"}, {"mo", "も"}, {"ya", "や"}, {"wyi", "ゐ"},
    {"yu", "ゆ"}, {"wye", "ゑ"}, {"yo", "よ"}, {"ra", "ら"},
    {"ri", "り"}, {"ru", "る"}, {"re", "れ"}, {"ro", "ろ"},
    {"wa", "わ"}, {"wo", "を"}, {"whu", "う"},
};

const Spelling kDakuon[] = {
    {"ga", "が"}, {"gi", "ぎ"}, {"gu", "ぐ"}, {"ge", "げ"},
    {"go", "ご"}, {"za", "ざ"}, {"zi", "じ"}, {"zu", "ず"},
    {"ze", "ぜ"}, {"zo", "ぞ"}, {"ji", "じ"}, {"da", "だ"},
    {"di", "ぢ"}, {"du", "づ"}, {"de", "で"}, {"do", "ど"},
    {"ba", "ば"}, {"bi", "び"}, {"bu", "ぶ"}, {"be", "べ"},
    {"bo", "ぼ"}, {"pa", "ぱ"}, {"pi", "ぴ"}, {"pu", "ぷ"},
    {"pe", "ぺ"}, {"po", "ぽ"},
};

const Spelling kYouon[] = {
    {"kya", "きゃ"}, {"kyu", "きゅ"}, {"kyo", "きょ"}, {"gya", "ぎゃ"},
    {"gyu", "ぎゅ"}, {"gyo", "ぎょ"}, {"sya", "しゃ"}, {"syu", "しゅ"},
    {"syo", "しょ"}, {"sha", "しゃ"}, {"shu", "しゅ"}, {"sho", "しょ"},
    {"zya", "じゃ"}, {"zyu", "じゅ"}, {"zyo", "じょ"}, {"tya", "ちゃ"},
    {"tyu", "ちゅ"}, {"tyo", "ちょ"}, {"cha", "ちゃ"}, {"chu", "ちゅ"},
    {"cho", "ちょ"}, {"cya", "ちゃ"}, {"cyu", "ちゅ"}, {"cyo", "ちょ"},
    {"dya", "ぢゃ"}, {"dyu", "ぢゅ"}, {"dyo", "ぢょ"}, {"nya", "にゃ"},
    {"nyu", "にゅ"}, {"nyo", "にょ"}, {"hya", "ひゃ"}, {"hyu", "ひゅ"},
    {"hyo", "ひょ"}, {"bya", "びゃ"}, {"byu", "びゅ"}, {"byo", "びょ"},
    {"pya", "ぴゃ"}, {"pyu", "ぴゅ"}, {"pyo", "ぴょ"}, {"mya", "みゃ"},
    {"myu", "みゅ"}, {"myo", "みょ"}, {"rya", "りゃ"}, {"ryu", "りゅ"},
    {"ryo", "りょ"}, {"ja", "じゃ"}, {"ju", "じゅ"}, {"jo", "じょ"},
    {"jya", "じゃ"}, {"jyu", "じゅ"}, {"jyo", "じょ"},
};

const Spelling kKogaki[] = {
    {"xa", "ぁ"}, {"xi", "ぃ"}, {"xu", "ぅ"}, {"xe", "ぇ"},
    {"xo", "ぉ"}, {"la", "ぁ"}, {"li", "ぃ"}, {"lu", "ぅ"},
    {"le", "ぇ"}, {"lo", "ぉ"}, {"lyi", "ぃ"}, {"xyi", "ぃ"},
    {"lye", "ぇ"}, {"xye", "ぇ"}, {"xka", "ヵ"}, {"xke", "ヶ"},
    {"lka", "ヵ"}, {"lke", "ヶ"}, {"xtu", "っ"}, {"xtsu", "っ"},
    {"ltu", "っ"}, {"ltsu", "っ"}, {"xya", "ゃ"}, {"lya", "ゃ"},
    {"xyu", "ゅ"}, {"lyu", "ゅ"}, {"xyo", "ょ"}, {"lyo", "ょ"},
    {"xwa", "ゎ"}, {"lwa", "ゎ"},
};

const Spelling kGairaigo[] = {
    {"va", "ゔぁ"}, {"vi", "ゔぃ"}, {"vu", "ゔ"}, {"ve", "ゔぇ"},
    {"vo", "ゔぉ"}, {"vya", "ゔゃ"}, {"vyi", "ゔぃ"}, {"vyu", "ゔゅ"},
    {"vye", "ゔぇ"}, {"vyo", "ゔょ"}, {"kyi", "きぃ"}, {"kye", "きぇ"},
    {"gyi", "ぎぃ"}, {"gye", "ぎぇ"}, {"syi", "しぃ"}, {"sye", "しぇ"},
    {"she", "しぇ"}, {"zyi", "じぃ"}, {"zye", "じぇ"}, {"tyi", "ちぃ"},
    {"tye", "ちぇ"}, {"che", "ちぇ"}, {"cyi", "ちぃ"}, {"cye", "ちぇ"},
    {"dyi", "ぢぃ"}, {"dye", "ぢぇ"}, {"tsa", "つぁ"}, {"tsi", "つぃ"},
    {"tse", "つぇ"}, {"tso", "つぉ"}, {"tha", "てゃ"}, {"thi", "てぃ"},
    {"thu", "てゅ"}, {"the", "てぇ"}, {"tho", "てょ"}, {"dha", "でゃ"},
    {"dhi", "でぃ"}, {"dhu", "でゅ"}, {"dhe", "でぇ"}, {"dho", "でょ"},
    {"twa", "とぁ"}, {"twi", "とぃ"}, {"twu", "とぅ"}, {"twe", "とぇ"},
    {"two", "とぉ"}, {"dwa", "どぁ"}, {"dwi", "どぃ"}, {"dwu", "どぅ"},
    {"dwe", "どぇ"}, {"dwo", "どぉ"}, {"nyi", "にぃ"}, {"nye", "にぇ"},
    {"hyi", "ひぃ"}, {"hye", "ひぇ"}, {"byi", "びぃ"}, {"bye", "びぇ"},
    {"pyi", "ぴぃ"}, {"pye", "ぴぇ"}, {"fa", "ふぁ"}, {"fi", "ふぃ"},
    {"fe", "ふぇ"}, {"fo", "ふぉ"}, {"fya", "ふゃ"}, {"fyu", "ふゅ"},
    {"fyo", "ふょ"}, {"hwa", "ふぁ"}, {"hwi", "ふぃ"}, {"hwe", "ふぇ"},
    {"hwo", "ふぉ"}, {"hwyu", "ふゅ"}, {"myi", "みぃ"}, {"mye", "みぇ"},
    {"ryi", "りぃ"}, {"rye", "りぇ"}, {"ye", "いぇ"}, {"qa", "くぁ"},
    {"qi", "くぃ"}, {"qe", "くぇ"}, {"qo", "くぉ"}, {"kwa", "くぁ"},
    {"kwi", "くぃ"}, {"kwu", "くぅ"}, {"kwe", "くぇ"}, {"kwo", "くぉ"},
    {"gwa", "ぐぁ"}, {"gwi", "ぐぃ"}, {"gwu", "ぐぅ"}, {"gwe", "ぐぇ"},
    {"gwo", "ぐぉ"}, {"swa", "すぁ"}, {"swi", "すぃ"}, {"swu", "すぅ"},
    {"swe", "すぇ"}, {"swo", "すぉ"}, {"zwa", "ずぁ"}, {"zwi", "ずぃ"},
    {"zwu", "ずぅ"}, {"zwe", "ずぇ"}, {"zwo", "ずぉ"}, {"je", "じぇ"},
    {"jyi", "じぃ"}, {"jye", "じぇ"}, {"wi", "うぃ"}, {"we", "うぇ"},
    {"wha", "うぁ"}, {"whi", "うぃ"}, {"whe", "うぇ"}, {"who", "うぉ"},
    {"t'i", "てぃ"}, {"t'yu", "てゅ"}, {"d'i", "でぃ"}, {"d'yu", "でゅ"},
    {"t'u", "とぅ"}, {"d'u", "どぅ"},
};

const Spelling kSokuon[] = {
    {"qqa", "っくぁ"}, {"vva", "っゔぁ"}, {"lla", "っぁ"}, {"xxa", "っぁ"},
    {"kka", "っか"}, {"gga", "っが"}, {"ssa", "っさ"}, {"zza", "っざ"},
    {"jja", "っじゃ"}, {"tta", "った"}, {"dda", "っだ"}, {"hha", "っは"},
    {"ffa", "っふぁ"}, {"bba", "っば"}, {"ppa", "っぱ"}, {"mma", "っま"},
    {"yya", "っや"}, {"rra", "っら"}, {"wwa", "っわ"}, {"cca", "っか"},
    {"tcha", "っちゃ"}, {"www", "www"}, {"kk", "っk"}, {"ww", "っ"},
    {"aa", "ああ"},
};

const Spelling kHatsuon[] = {
    {"n", "ん"}, {"nn", "ん"}, {"xn", "ん"}, {"n'", "ん"},
    {"kan", "かん"}, {"kanpai", "かんぱい"}, {"nna", "んあ"}, {"nnn", "んん"},
    {"nihon", "にほん"}, {"kin'en", "きんえん"}, {"n'a", "んあ"},
};

// ---- 共通(a〜z で打つ行すべてに当てはまる) ----

const Spelling kCommon[] = {
    {"", ""}, {"k", "k"}, {"k1", "k1"}, {"xyz", "xyz"},
};

// ---- 長音(ToKatakana は、下の別のテスト) ----

const Spelling kChouon[] = {
    {"-", "ー"}, {"a-", "あー"}, {"ra-men", "らーめん"}, {"--", "ーー"},
};

// ---- z の次に記号キー(10綴り) ----
// 前の4つ(z. z, z[ z])と、後ろの5つ(z- zh zj zk zl)。
// 〜は U+301C(Mozc の表の z- の出力)。z/ は中黒(U+30FB)。

const Spelling kZSymbols[] = {
    {"z.", "…"}, {"z,", "‥"}, {"z[", "『"}, {"z]", "』"},
    {"z-", "〜"}, {"zh", "←"}, {"zj", "↓"}, {"zk", "↑"}, {"zl", "→"},
    {"z/", "・"},
};

// ---- 記号: 句読点6キーと `-` 以外の記号(25項目)。全角にする。 ----
// 例外: / は中黒(U+30FB)、~ は波ダッシュ(U+301C。全角チルダ U+FF5E ではない)、\ は全角の円記号
// (U+FFE5)、' と " は閉じ側(U+2019・U+201D)。
const Spelling kSymbols[] = {
    {"\"", "”"}, {"#", "＃"}, {"$", "＄"}, {"%", "％"},
    {"&", "＆"}, {"'", "’"}, {"(", "（"}, {")", "）"},
    {"*", "＊"}, {"+", "＋"}, {"/", "・"}, {":", "："},
    {";", "；"}, {"<", "＜"}, {"=", "＝"}, {">", "＞"},
    {"@", "＠"}, {"\\", "￥"}, {"^", "＾"}, {"_", "＿"},
    {"`", "｀"}, {"{", "｛"}, {"|", "｜"}, {"}", "｝"},
    {"~", "〜"},
};

// 記号と、ローマ字・z・打ちかけの混在(6項目)。
const Spelling kSymbolMixed[] = {
    {"(kanji)", "（かんじ）"}, {"//", "・・"}, {"kan/", "かん・"},
    {"k/", "k・"}, {"z(", "z（"}, {"k'", "k’"},
};

// ---- 句読点6キー(ToHiragana の分) ----

// 6キーの1文字(6項目)。
const Spelling kPunctuationSingle[] = {
    {",", "、"}, {".", "。"}, {"?", "？"}, {"!", "！"}, {"[", "「"}, {"]", "」"},
};

// 同じキーの連続が、促音にならない(6項目)。
const Spelling kPunctuationRepeated[] = {
    {",,", "、、"}, {"..", "。。"}, {"!!", "！！"}, {"??", "？？"}, {"[[", "「「"}, {"]]", "」」"},
};

// ローマ字と混在(3項目)。
const Spelling kPunctuationMixed[] = {
    {"kanji,", "かんじ、"}, {"kan,", "かん、"}, {"kyouha,amedesu.", "きょうは、あめです。"},
};

}  // namespace

class RomajiTableTest : public ::testing::TestWithParam<Spelling> {
protected:
    void ExpectTypingGives() const {
        const Spelling& spelling = GetParam();
        RomajiConverter converter;
        EXPECT_EQ(converter.ToHiragana(spelling.typed), spelling.expected)
            << "typed: " << spelling.typed;
    }
};

#define ROMAJI_TABLE_GROUP(Group, table)                                                  \
    class Group : public RomajiTableTest {};                                              \
    TEST_P(Group, TypingTheSpellingGivesTheTableOutput) { ExpectTypingGives(); }          \
    INSTANTIATE_TEST_SUITE_P(Table, Group, ::testing::ValuesIn(table), SpellingName)

ROMAJI_TABLE_GROUP(RomajiCommonTest, kCommon);                      // 4項目
ROMAJI_TABLE_GROUP(RomajiSeionTest, kSeion);                        // 59項目
ROMAJI_TABLE_GROUP(RomajiDakuonTest, kDakuon);                      // 26項目
ROMAJI_TABLE_GROUP(RomajiYouonTest, kYouon);                        // 51項目
ROMAJI_TABLE_GROUP(RomajiSokuonTest, kSokuon);                      // 25項目
ROMAJI_TABLE_GROUP(RomajiHatsuonTest, kHatsuon);                    // 11項目
ROMAJI_TABLE_GROUP(RomajiKogakiTest, kKogaki);                      // 30項目
ROMAJI_TABLE_GROUP(RomajiGairaigoTest, kGairaigo);                  // 114項目
ROMAJI_TABLE_GROUP(RomajiChouonTest, kChouon);                      // 長音の4項目(+ 下の ToKatakana 1項目)
ROMAJI_TABLE_GROUP(RomajiZSymbolTest, kZSymbols);                   // 10項目
ROMAJI_TABLE_GROUP(RomajiSymbolTest, kSymbols);                     // 記号: 25項目
ROMAJI_TABLE_GROUP(RomajiSymbolMixedTest, kSymbolMixed);            // 記号: 6項目
ROMAJI_TABLE_GROUP(RomajiPunctuationSingleTest, kPunctuationSingle);      // 6項目
ROMAJI_TABLE_GROUP(RomajiPunctuationRepeatedTest, kPunctuationRepeated);  // 6項目
ROMAJI_TABLE_GROUP(RomajiPunctuationMixedTest, kPunctuationMixed);        // 3項目

// 長音は、カタカナにしても、ー のまま。
TEST(RomajiChouonKatakanaTest, TheLongVowelMarkStaysAsItIsInKatakana) {
    RomajiConverter converter;
    EXPECT_EQ(converter.ToKatakana("らーめん"), "ラーメン");
}

// このテストデータ自体の確認(項目数)。
TEST(RomajiTableDataTest, TheGroupsHaveExpectedSpellingCounts) {
    EXPECT_EQ(std::size(kCommon), 4u);
    EXPECT_EQ(std::size(kSeion), 59u);
    EXPECT_EQ(std::size(kDakuon), 26u);
    EXPECT_EQ(std::size(kYouon), 51u);
    EXPECT_EQ(std::size(kSokuon), 25u);
    EXPECT_EQ(std::size(kHatsuon), 11u);
    EXPECT_EQ(std::size(kKogaki), 30u);
    EXPECT_EQ(std::size(kGairaigo), 114u);
    EXPECT_EQ(std::size(kChouon), 4u);
    EXPECT_EQ(std::size(kZSymbols), 10u);
    EXPECT_EQ(std::size(kSymbols), 25u);
    EXPECT_EQ(std::size(kSymbolMixed), 6u);
    EXPECT_EQ(std::size(kPunctuationSingle), 6u);
    EXPECT_EQ(std::size(kPunctuationRepeated), 6u);
    EXPECT_EQ(std::size(kPunctuationMixed), 3u);
}
