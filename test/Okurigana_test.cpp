// Okurigana の受け入れテスト。
//
// SKK-JISYO.L の「送りあり」の見出し語は、語幹 + 語尾の最初の子音の英字(例: かk /書/掛/欠/)。
// 「かきます」のようなひらがなの読みから、語幹と語尾の切れ目を試して、送り仮名つきの候補を作る。
// 固定の辞書は test/data/okuri_dict.txt(本物の辞書の行を抜き出したもの)。

#include "../include/Okurigana.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "../include/Dictionary.h"

namespace {

const char* kOkuriDictPath = "test/data/okuri_dict.txt";

using Candidates = std::vector<std::string>;

// 英字を、並びのまま、1つの文字列にする。
std::string Letters(const std::string& tail) {
    const std::vector<char> letters = OkuriganaLetters(tail);
    return std::string(letters.begin(), letters.end());
}

}  // namespace

// ---------------------------------------------------------------------------
// 定数
// ---------------------------------------------------------------------------

TEST(OkuriganaConstantsTest, ExpectedConstants) {
    EXPECT_EQ(kOkuriMaxTailChars, 6u);
    EXPECT_EQ(kOkuriInsertIndex, 3u);
}

// ---------------------------------------------------------------------------
// OkuriganaLetters: 語尾の最初の1文字から、辞書の英字を決める
// ---------------------------------------------------------------------------

TEST(OkuriganaLettersTest, VowelsMapToThemselves) {
    EXPECT_EQ(Letters("あ"), "a");
    EXPECT_EQ(Letters("い"), "i");
    EXPECT_EQ(Letters("う"), "u");
    EXPECT_EQ(Letters("え"), "e");
    EXPECT_EQ(Letters("お"), "o");
}

TEST(OkuriganaLettersTest, EachConsonantRowMapsToItsLetter) {
    for (const char* kana : {"か", "き", "く", "け", "こ"}) EXPECT_EQ(Letters(kana), "k") << kana;
    for (const char* kana : {"が", "ぎ", "ぐ", "げ", "ご"}) EXPECT_EQ(Letters(kana), "g") << kana;
    for (const char* kana : {"さ", "し", "す", "せ", "そ"}) EXPECT_EQ(Letters(kana), "s") << kana;
    for (const char* kana : {"ざ", "ず", "ぜ", "ぞ"}) EXPECT_EQ(Letters(kana), "z") << kana;
    for (const char* kana : {"た", "つ", "て", "と"}) EXPECT_EQ(Letters(kana), "t") << kana;
    for (const char* kana : {"だ", "ぢ", "づ", "で", "ど"}) EXPECT_EQ(Letters(kana), "d") << kana;
    for (const char* kana : {"な", "に", "ぬ", "ね", "の"}) EXPECT_EQ(Letters(kana), "n") << kana;
    for (const char* kana : {"は", "ひ", "ふ", "へ", "ほ"}) EXPECT_EQ(Letters(kana), "h") << kana;
    for (const char* kana : {"ば", "び", "ぶ", "べ", "ぼ"}) EXPECT_EQ(Letters(kana), "b") << kana;
    for (const char* kana : {"ぱ", "ぴ", "ぷ", "ぺ", "ぽ"}) EXPECT_EQ(Letters(kana), "p") << kana;
    for (const char* kana : {"ま", "み", "む", "め", "も"}) EXPECT_EQ(Letters(kana), "m") << kana;
    for (const char* kana : {"や", "ゆ", "よ"}) EXPECT_EQ(Letters(kana), "y") << kana;
    for (const char* kana : {"ら", "り", "る", "れ", "ろ"}) EXPECT_EQ(Letters(kana), "r") << kana;
    for (const char* kana : {"わ", "を"}) EXPECT_EQ(Letters(kana), "w") << kana;
}

TEST(OkuriganaLettersTest, ChiHasTwoLettersCFirst) {
    // 辞書には、ち を ti と打つ人のための t と、chi と打つ人のための c の、両方がある。
    EXPECT_EQ(Letters("ち"), "ct");
}

TEST(OkuriganaLettersTest, JiHasTwoLettersZFirst) {
    // 辞書には、zi と打つ人のための z(かんz)と、ji と打つ人のための j(ろんj)の、両方がある。
    EXPECT_EQ(Letters("じ"), "zj");
}

TEST(OkuriganaLettersTest, NnIsN) {
    EXPECT_EQ(Letters("ん"), "n");  // 読んだ = よn、遊んだ = あそn
}

TEST(OkuriganaLettersTest, OnlyTheFirstKanaDecides) {
    EXPECT_EQ(Letters("きます"), "k");
    EXPECT_EQ(Letters("しい"), "s");
    EXPECT_EQ(Letters("んだ"), "n");
    EXPECT_EQ(Letters("ちました"), "ct");
    EXPECT_EQ(Letters("じる"), "zj");
    EXPECT_EQ(Letters("いた"), "i");
    EXPECT_EQ(Letters("えて"), "e");
}

TEST(OkuriganaLettersTest, SmallTsuUsesTheNextKana) {
    // 買った = かt。語尾の2文字目の英字を使う。
    EXPECT_EQ(Letters("った"), "t");
    EXPECT_EQ(Letters("って"), "t");
    EXPECT_EQ(Letters("っか"), "k");
    EXPECT_EQ(Letters("っち"), "ct");
    EXPECT_EQ(Letters("った後"), "t");
}

TEST(OkuriganaLettersTest, SmallTsuWithoutUsableNextKanaGivesNothing) {
    EXPECT_EQ(Letters("っ"), "");    // 次の文字が無い
    EXPECT_EQ(Letters("っあ"), "");  // 次が母音
    EXPECT_EQ(Letters("っん"), "");
    EXPECT_EQ(Letters("っっ"), "");
    EXPECT_EQ(Letters("っー"), "");
    EXPECT_EQ(Letters("っゃ"), "");
}

TEST(OkuriganaLettersTest, UnsupportedFirstCharactersGiveNothing) {
    EXPECT_EQ(Letters(""), "");
    for (const char* ch : {"ゃ", "ゅ", "ょ", "ぁ", "ぃ", "ぅ", "ぇ", "ぉ", "ゎ", "ー", "ゐ", "ゑ"}) {
        EXPECT_EQ(Letters(ch), "") << ch;
    }
    for (const char* ch : {"a", "k", "1", "漢", "カ", "、"}) {
        EXPECT_EQ(Letters(ch), "") << ch;
    }
}

// ---------------------------------------------------------------------------
// IsNaturalOkuriEnding: 送り仮名の1文字目より後ろが、よくある活用語尾か
// ---------------------------------------------------------------------------

TEST(IsNaturalOkuriEndingTest, ListedEndingsAreNatural) {
    for (const char* rest : {"", "ます", "ました", "ません", "ましょう", "て", "で", "た", "だ", "たい",
                             "ない", "なかった", "る", "れる", "られる", "せる", "かった", "く", "くて",
                             "くない", "い", "さ", "ば", "れば", "ければ", "たら"}) {
        EXPECT_TRUE(IsNaturalOkuriEnding(rest)) << "[" << rest << "]";
    }
}

TEST(IsNaturalOkuriEndingTest, OthersAreNot) {
    for (const char* rest : {"す", "しい", "らしい", "ますか", "ます ", "ょう", "k", "あ", "んで", "ー"}) {
        EXPECT_FALSE(IsNaturalOkuriEnding(rest)) << "[" << rest << "]";
    }
}

// ---------------------------------------------------------------------------
// OkuriganaCandidates: 固定の辞書(test/data/okuri_dict.txt)で
//
// 順序の規則:
//   1. 語尾が自然なもの(IsNaturalOkuriEnding)の切れ目の候補を先に、そうでないものを後に。
//   2. 同じ組の中では、語幹が長い切れ目から先。
//   3. 同じ切れ目の中は、英字の並び、辞書の順。
//   4. 重複は、先のものを残す。
// ---------------------------------------------------------------------------

class OkuriganaCandidatesTest : public ::testing::Test {
protected:
    Candidates Run(const std::string& reading) const {
        return OkuriganaCandidates(dict_, reading);
    }

    Dictionary dict_{kOkuriDictPath};
};

TEST_F(OkuriganaCandidatesTest, GodanVerbWithPoliteEnding) {
    EXPECT_EQ(Run("かきます"), (Candidates{"書きます", "掛きます", "欠きます"}));
}

TEST_F(OkuriganaCandidatesTest, DictionaryFormGodanVerb) {
    EXPECT_EQ(Run("かく"), (Candidates{"書く", "掛く", "欠く"}));
    EXPECT_EQ(Run("かう"), (Candidates{"買う", "飼う", "交う"}));  // かu
}

TEST_F(OkuriganaCandidatesTest, SokuonOkurigana) {
    EXPECT_EQ(Run("かった"), (Candidates{"勝った", "買った", "飼った"}));
}

TEST_F(OkuriganaCandidatesTest, IOnbinOkurigana) {
    EXPECT_EQ(Run("かいた"), (Candidates{"買いた", "書いた", "描いた"}));  // かi
}

TEST_F(OkuriganaCandidatesTest, HatsuonOkurigana) {
    EXPECT_EQ(Run("よんだ"), (Candidates{"読んだ", "呼んだ", "詠んだ"}));
    EXPECT_EQ(Run("あそんだ"), (Candidates{"遊んだ", "游んだ"}));
}

TEST_F(OkuriganaCandidatesTest, ChiTriesBothLettersAndDropsDuplicates) {
    // かc と かt に、同じ 勝・買・飼 がある。重複は先のもの(かc)を残す。
    EXPECT_EQ(Run("かちました"), (Candidates{"勝ちました", "買ちました", "飼ちました"}));
}

TEST_F(OkuriganaCandidatesTest, JiTriesBothLetters) {
    EXPECT_EQ(Run("ろんじる"), (Candidates{"論じる"}));  // ろんj
}

TEST_F(OkuriganaCandidatesTest, IAdjectiveAndIchidanVerb) {
    EXPECT_EQ(Run("おおきい"), (Candidates{"大きい", "多きい"}));
    EXPECT_EQ(Run("つよい"), (Candidates{"強い"}));
    EXPECT_EQ(Run("たべる"), (Candidates{"食べる", "賜べる", "給べる"}));
    // 前の3件は、かんが|えて(自然。かんがe)。後ろの3件は、か|んがえて(かn。んがえて は自然ではない)。
    EXPECT_EQ(Run("かんがえて"),
              (Candidates{"考えて", "稽えて", "勘えて", "兼んがえて", "噛んがえて", "彼んがえて"}));
}

TEST_F(OkuriganaCandidatesTest, NaturalEndingsComeBeforeOthers) {
    // いきます: 「い|きます」(いk)は、きます のあとが ます で自然。「いき|ます」(いきm)は、
    // ま のあとが す で自然ではない。長い語幹から先の規則より、自然なものが先。
    EXPECT_EQ(Run("いきます"), (Candidates{"行きます", "生きます", "活きます", "息ます"}));
}

TEST_F(OkuriganaCandidatesTest, WithinTheSameGroupLongerStemComesFirst) {
    // あたらしい: あたら|しい(自然。あたらs)が先。あた|らしい(あたr)、あ|たらしい(あt)は、自然ではないので後。
    // 自然でない2つの中では、語幹が長い あたr が先。
    EXPECT_EQ(Run("あたらしい"),
              (Candidates{"新しい", "辺らしい", "当らしい", "中らしい", "当たらしい", "宛たらしい", "充たらしい"}));
}

TEST_F(OkuriganaCandidatesTest, CandidatesAlreadyInTheWordListAreNotRemovedHere) {
    // 単語の候補との重複を捨てるのは、ConversionEngine。ここは、送り仮名の候補だけ。
    // かん|じ(かんz。自然)の 感じ・観じ、そのあとに、か|んじ(かn。んじ は自然ではない)の 3件。
    EXPECT_EQ(Run("かんじ"), (Candidates{"感じ", "観じ", "兼んじ", "噛んじ", "彼んじ"}));
}

TEST_F(OkuriganaCandidatesTest, TailOfSixCharactersIsTried) {
    EXPECT_EQ(Run("かきますよねえ"), (Candidates{"書きますよねえ", "掛きますよねえ", "欠きますよねえ"}));
}

TEST_F(OkuriganaCandidatesTest, TailOfSevenCharactersIsNotTried) {
    EXPECT_TRUE(Run("かきますよねえね").empty());
}

TEST_F(OkuriganaCandidatesTest, ReadingsThatAreNotAllHiraganaGiveNothing) {
    EXPECT_TRUE(Run("かk").empty());        // ローマ字が混ざっている(辞書の見出し語そのもの)
    EXPECT_TRUE(Run("kakimasu").empty());
    EXPECT_TRUE(Run("カキマス").empty());   // カタカナ
    EXPECT_TRUE(Run("かき漢").empty());
    EXPECT_TRUE(Run("かきます。").empty());
}

TEST_F(OkuriganaCandidatesTest, ReadingsShorterThanTwoCharactersGiveNothing) {
    EXPECT_TRUE(Run("").empty());
    EXPECT_TRUE(Run("か").empty());
}

TEST_F(OkuriganaCandidatesTest, UnknownReadingGivesNothing) {
    EXPECT_TRUE(Run("みつからない").empty());
    EXPECT_TRUE(Run("かえる").empty());  // 固定の辞書に かえr が無い
}

TEST_F(OkuriganaCandidatesTest, EveryTailEndingWithoutALetterIsSkipped) {
    // 語尾の最初が ゃ・ー などのときは、その切れ目は試さない。
    EXPECT_TRUE(Run("かゃく").empty());
    EXPECT_TRUE(Run("かーく").empty());
}

// ---------------------------------------------------------------------------
// OkuriganaCandidateGroups: 語尾が自然な切れ目の候補(natural)と、そうでない候補(other)を、
// 別々に返す。ConversionEngine は、natural を単語の候補の先頭3件の次に、
// other を最後に置く。OkuriganaCandidates は、natural の後ろに other をつないだもの。
// ---------------------------------------------------------------------------

class OkuriganaCandidateGroupsTest : public ::testing::Test {
protected:
    OkuriganaGroups Run(const std::string& reading) const {
        return OkuriganaCandidateGroups(dict_, reading);
    }

    Dictionary dict_{kOkuriDictPath};
};

TEST_F(OkuriganaCandidateGroupsTest, AllNaturalWhenEveryEndingIsNatural) {
    const OkuriganaGroups groups = Run("かきます");
    EXPECT_EQ(groups.natural, (Candidates{"書きます", "掛きます", "欠きます"}));
    EXPECT_TRUE(groups.other.empty());
}

TEST_F(OkuriganaCandidateGroupsTest, UnnaturalEndingsGoToOther) {
    const OkuriganaGroups groups = Run("いきます");
    EXPECT_EQ(groups.natural, (Candidates{"行きます", "生きます", "活きます"}));
    EXPECT_EQ(groups.other, (Candidates{"息ます"}));
}

TEST_F(OkuriganaCandidateGroupsTest, BothGroupsKeepTheirOwnOrder) {
    const OkuriganaGroups groups = Run("あたらしい");
    EXPECT_EQ(groups.natural, (Candidates{"新しい"}));
    EXPECT_EQ(groups.other,
              (Candidates{"辺らしい", "当らしい", "中らしい", "当たらしい", "宛たらしい", "充たらしい"}));
}

TEST_F(OkuriganaCandidateGroupsTest, NounLikeReadingHasBothNaturalAndOtherCandidates) {
    // かんじ: かん|じ(natural)の 感じ・観じ。か|んじ(other)の 兼んじ・噛んじ・彼んじ。
    const OkuriganaGroups groups = Run("かんじ");
    EXPECT_EQ(groups.natural, (Candidates{"感じ", "観じ"}));
    EXPECT_EQ(groups.other, (Candidates{"兼んじ", "噛んじ", "彼んじ"}));
}

TEST_F(OkuriganaCandidateGroupsTest, NothingForReadingsThatAreNotAllHiragana) {
    for (const char* reading : {"", "か", "かk", "kakimasu", "カキマス", "かき漢", "みつからない"}) {
        const OkuriganaGroups groups = Run(reading);
        EXPECT_TRUE(groups.natural.empty()) << reading;
        EXPECT_TRUE(groups.other.empty()) << reading;
    }
}

TEST_F(OkuriganaCandidateGroupsTest, OkuriganaCandidatesIsNaturalFollowedByOther) {
    for (const char* reading : {"かきます", "いきます", "あたらしい", "かんじ", "かちました", "よんだ",
                                "かんがえて", "かきますよねえ", "かきますよねえね"}) {
        const OkuriganaGroups groups = Run(reading);
        Candidates expected = groups.natural;
        expected.insert(expected.end(), groups.other.begin(), groups.other.end());
        EXPECT_EQ(OkuriganaCandidates(dict_, reading), expected) << reading;
    }
}
