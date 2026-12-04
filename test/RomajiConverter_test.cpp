#include "../include/RomajiConverter.h"

#include <gtest/gtest.h>

TEST(RomajiConverterTest, BasicSeion) {
    RomajiConverter conv;
    EXPECT_EQ(conv.ToHiragana("ka"), "か");
    EXPECT_EQ(conv.ToHiragana("kanji"), "かんじ");
}

TEST(RomajiConverterTest, DakuonAndHandakuon) {
    RomajiConverter conv;
    EXPECT_EQ(conv.ToHiragana("ga"), "が");
    EXPECT_EQ(conv.ToHiragana("pa"), "ぱ");
}

TEST(RomajiConverterTest, Youon) {
    RomajiConverter conv;
    EXPECT_EQ(conv.ToHiragana("kya"), "きゃ");
    EXPECT_EQ(conv.ToHiragana("sho"), "しょ");
    EXPECT_EQ(conv.ToHiragana("syo"), "しょ");
}

TEST(RomajiConverterTest, SpellingVariants) {
    RomajiConverter conv;
    EXPECT_EQ(conv.ToHiragana("shi"), conv.ToHiragana("si"));
    EXPECT_EQ(conv.ToHiragana("chi"), conv.ToHiragana("ti"));
    EXPECT_EQ(conv.ToHiragana("tsu"), conv.ToHiragana("tu"));
}

TEST(RomajiConverterTest, Sokuon) {
    RomajiConverter conv;
    EXPECT_EQ(conv.ToHiragana("kekka"), "けっか");
}

TEST(RomajiConverterTest, Hatsuon) {
    RomajiConverter conv;
    EXPECT_EQ(conv.ToHiragana("kanji"), "かんじ");
    EXPECT_EQ(conv.ToHiragana("kannji"), "かんじ");
    EXPECT_EQ(conv.ToHiragana("kanpai"), "かんぱい");
    EXPECT_EQ(conv.ToHiragana("hon"), "ほん");
}

TEST(RomajiConverterTest, NaRowNotConfusedWithHatsuon) {
    RomajiConverter conv;
    EXPECT_EQ(conv.ToHiragana("nihon"), "にほん");
    EXPECT_EQ(conv.ToHiragana("nya"), "にゃ");
}

TEST(RomajiConverterTest, UnmatchedCharactersPassThrough) {
    RomajiConverter conv;
    // 'k' だけでも '1' でも表に無いので、どちらもそのまま通る。
    EXPECT_EQ(conv.ToHiragana("k1"), "k1");
    EXPECT_EQ(conv.ToHiragana("xyz123"), "xyz123");
}

TEST(RomajiConverterTest, HiraganaToKatakana) {
    RomajiConverter conv;
    EXPECT_EQ(conv.ToKatakana("かんじ"), "カンジ");
    EXPECT_EQ(conv.ToKatakana("きゃ"), "キャ");
    EXPECT_EQ(conv.ToKatakana("けっか"), "ケッカ");
}

TEST(RomajiConverterTest, ToKatakanaPassesNonHiraganaThrough) {
    RomajiConverter conv;
    EXPECT_EQ(conv.ToKatakana("abc123"), "abc123");
    EXPECT_EQ(conv.ToKatakana("カタカナ"), "カタカナ");
}
