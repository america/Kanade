// RomajiConverter::Advance(1キーずつ足していく API)の受け入れテスト。
//   RomajiStep Advance(const std::string& pendingAndNewKey) const;
//   RomajiStep { settled(これ以上変わらない、画面の文字)、pending(まだ決まらない綴り)、
//          pendingText(pending を、今、画面に見せる文字列) }
// 値の例と、性質を確かめる。性質は、1キーずつ Advance して settled を足した文字列と、最後の pendingText を
// つなげたものが、同じ文字列の ToHiragana と一致すること、と、表の途中までの綴りが何も確定しないこと。
// test/data/romaji_keys.txt は、Mozc の src/data/preedit/romanji-hiragana.tsv
// (google/mozc のコミット 1527a4cd1217cec4611cd4bc8d46f8c66ea79e6a、323行、
//  sha256 fcb900e311d32ced05499c86e236d1084fb0c0937398deb6311fc6c7287a7821)の、1列目(キー)の323行。
// テストは、リポジトリの根を起点にして実行する(./build.sh と同じ)。

#include "../include/RomajiConverter.h"

#include <gtest/gtest.h>

#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace {

// 1キーずつ Advance して作った、画面の文字列(settled の合計 + 最後の pendingText)。
std::string TypeOneKeyAtATime(const RomajiConverter& converter, const std::string& typed) {
    std::string settled;
    RomajiStep step;
    for (const char key : typed) {
        step = converter.Advance(step.pending + key);
        settled += step.settled;
    }
    return settled + step.pendingText;
}

std::vector<std::string> TableKeys() {
    std::ifstream in("test/data/romaji_keys.txt");
    std::vector<std::string> keys;
    std::string line;
    while (std::getline(in, line)) {
        keys.push_back(line);
    }
    return keys;
}

struct Example {
    const char* name;
    const char* input;
    const char* settled;
    const char* pending;
    const char* pendingText;
};

// 値の例。
const Example kExamples[] = {
    {"k", "k", "", "k", "k"},
    {"ka", "ka", "か", "", ""},
    {"kk", "kk", "っ", "k", "k"},
    {"tch", "tch", "っ", "ch", "ch"},
    {"n", "n", "", "n", "ん"},
    {"nn", "nn", "ん", "", ""},
    {"ww", "ww", "", "ww", "っ"},
    {"www", "www", "w", "ww", "ww"},
    {"kya", "kya", "きゃ", "", ""},
    {"ky", "ky", "", "ky", "ky"},
    {"nApostrophe", "n'", "ん", "", ""},
    {"Comma", ",", "、", "", ""},
    {"Minus", "-", "ー", "", ""},
    {"zPeriod", "z.", "…", "", ""},
};

std::string ExampleName(const ::testing::TestParamInfo<Example>& info) {
    return info.param.name;
}

}  // namespace

// ---------------------------------------------------------------------------
// 値(14項目)
// ---------------------------------------------------------------------------

class RomajiAdvanceExampleTest : public ::testing::TestWithParam<Example> {};

TEST_P(RomajiAdvanceExampleTest, GivesTheExpectedValues) {
    const RomajiConverter converter;
    const Example& example = GetParam();
    const RomajiStep step = converter.Advance(example.input);
    EXPECT_EQ(step.settled, example.settled) << example.input;
    EXPECT_EQ(step.pending, example.pending) << example.input;
    EXPECT_EQ(step.pendingText, example.pendingText) << example.input;
}

INSTANTIATE_TEST_SUITE_P(Examples, RomajiAdvanceExampleTest, ::testing::ValuesIn(kExamples),
                         ExampleName);

// ---------------------------------------------------------------------------
// 性質(3項目)
// ---------------------------------------------------------------------------

// (i) 表の323キーを、1キーずつ足すと、ToHiragana と同じになる。
TEST(RomajiAdvancePropertyTest, EveryTableKeyTypedOneKeyAtATimeEqualsToHiragana) {
    const RomajiConverter converter;
    const std::vector<std::string> keys = TableKeys();
    ASSERT_EQ(keys.size(), 323u) << "test/data/romaji_keys.txt(リポジトリの根を起点に実行する)";
    for (const std::string& key : keys) {
        EXPECT_EQ(TypeOneKeyAtATime(converter, key), converter.ToHiragana(key)) << key;
    }
}

// (ii) 乱数(シード固定)の20,000件の文字列で、同じ。
TEST(RomajiAdvancePropertyTest, RandomStringsTypedOneKeyAtATimeEqualToHiragana) {
    const RomajiConverter converter;
    const std::string alphabet = "abcdefghijklmnopqrstuvwxyz,.?![]-'";
    std::mt19937 random(20261126u);  // シード固定。mt19937 の出力は、実装によらず同じ
    int differences = 0;
    for (int i = 0; i < 20000; ++i) {
        const size_t length = 1 + random() % 12;
        std::string typed;
        for (size_t j = 0; j < length; ++j) {
            typed += alphabet[random() % alphabet.size()];
        }
        const std::string incremental = TypeOneKeyAtATime(converter, typed);
        const std::string whole = converter.ToHiragana(typed);
        if (incremental != whole) {
            ++differences;
            if (differences <= 10) {
                ADD_FAILURE() << typed << ": " << incremental << " != " << whole;
            }
        }
    }
    EXPECT_EQ(differences, 0);
}

// (iii) 表の全キーの、すべての途中までの綴りで、Advance の settled が空(何も確定しない)。
// 保留の Backspace が、この性質を使う。
TEST(RomajiAdvancePropertyTest, NoProperPrefixOfATableKeySettlesAnything) {
    const RomajiConverter converter;
    const std::vector<std::string> keys = TableKeys();
    ASSERT_EQ(keys.size(), 323u) << "test/data/romaji_keys.txt(リポジトリの根を起点に実行する)";
    size_t prefixes = 0;
    for (const std::string& key : keys) {
        for (size_t length = 1; length < key.size(); ++length) {
            const std::string prefix = key.substr(0, length);
            ++prefixes;
            const RomajiStep step = converter.Advance(prefix);
            EXPECT_EQ(step.settled, "") << "key " << key << " prefix " << prefix;
            EXPECT_EQ(step.pending, prefix) << "key " << key << " prefix " << prefix;
        }
    }
    EXPECT_EQ(prefixes, 489u);  // 表の323キーの、途中までの綴りの数
}
