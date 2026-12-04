// Composition(入力中の文字列。画面の1文字の並び・保留・カーソル・英字のモード)の受け入れテスト。
//
// fcitx5 にも、辞書にも、依存しない。「カーソル1」は、先頭から1文字目の右(MoveHome、MoveRight)。
// カーソルの位置は、CursorByte()(画面の文字列の先頭からのバイト数。かな1文字は3バイト)で確かめる。

#include "../include/Composition.h"
#include "../include/RomajiConverter.h"

#include <gtest/gtest.h>

#include <string>

namespace {

class CompositionTestBase : public ::testing::Test {
protected:
    // キーを1つずつ打つ。大文字は、Shift を押して打った英字。
    void Type(const std::string& keys) {
        for (const char key : keys) {
            composition_.Type(key);
        }
    }

    // カーソルを、先頭から cells 文字目の右へ動かす。
    void CursorTo(int cells) {
        composition_.MoveHome();
        for (int i = 0; i < cells; ++i) {
            composition_.MoveRight();
        }
    }

    std::string Preedit() const { return composition_.Preedit(); }

    RomajiConverter converter_;
    Composition composition_{converter_};
};

// ---------------------------------------------------------------------------
// 入力と画面の文字列
// ---------------------------------------------------------------------------

struct Typing {
    const char* name;
    const char* typed;
    const char* preedit;
};

const Typing kTypings[] = {
    {"Kanji", "kanji", "かんじ"},
    {"Ramen", "ra-men", "らーめん"},
    {"ASentenceWithPunctuation", "kyouha,amedesu.", "きょうは、あめです。"},
    {"DoubleConsonant", "kka", "っか"},
    {"Tcha", "tcha", "っちゃ"},
    {"Www", "www", "www"},
    {"APendingNIsShownAsN", "kan", "かん"},
};

std::string TypingName(const ::testing::TestParamInfo<Typing>& info) {
    return info.param.name;
}

class CompositionTypingTest : public CompositionTestBase,
                              public ::testing::WithParamInterface<Typing> {};

// どの綴りも、末尾のカーソルのバイト数は、画面の文字列の長さと等しい。
TEST_P(CompositionTypingTest, ShowsTheTextWithTheCursorAtTheEnd) {
    Type(GetParam().typed);
    const std::string expected = GetParam().preedit;
    EXPECT_EQ(Preedit(), expected);
    EXPECT_EQ(composition_.Reading(), expected);
    EXPECT_FALSE(composition_.Empty());
    EXPECT_EQ(composition_.CursorByte(), expected.size());
}

INSTANTIATE_TEST_SUITE_P(Typings, CompositionTypingTest, ::testing::ValuesIn(kTypings),
                         TypingName);

// ---------------------------------------------------------------------------
// Backspace
// ---------------------------------------------------------------------------

class CompositionBackspaceTest : public CompositionTestBase {
protected:
    void ExpectEmpty() {
        EXPECT_EQ(Preedit(), "");
        EXPECT_TRUE(composition_.Empty());
        EXPECT_EQ(composition_.CursorByte(), 0u);
    }

    // Backspace を1回押して、画面の文字列を確かめる。
    void BackspaceGives(const std::string& expected) {
        composition_.Backspace();
        EXPECT_EQ(Preedit(), expected);
        EXPECT_EQ(composition_.CursorByte(), expected.size());
    }
};

TEST_F(CompositionBackspaceTest, Row01KaBecomesEmpty) {
    Type("ka");
    ASSERT_EQ(Preedit(), "か");
    composition_.Backspace();
    ExpectEmpty();
}

// 「っけ」にならない。
TEST_F(CompositionBackspaceTest, Row02TypingKeAfterDeletingKaGivesKeWithoutSmallTsu) {
    Type("ka");
    composition_.Backspace();
    ExpectEmpty();
    Type("ke");
    EXPECT_EQ(Preedit(), "け");
}

// 「んあ」にならない。
TEST_F(CompositionBackspaceTest, Row03TypingNaAfterDeletingNaGivesNa) {
    Type("na");
    composition_.Backspace();
    ExpectEmpty();
    Type("na");
    EXPECT_EQ(Preedit(), "な");
}

TEST_F(CompositionBackspaceTest, Row04KyaBecomesKiThenEmpty) {
    Type("kya");
    ASSERT_EQ(Preedit(), "きゃ");
    BackspaceGives("き");
    composition_.Backspace();
    ExpectEmpty();
}

TEST_F(CompositionBackspaceTest, Row05PendingKyLosesOneLetter) {
    Type("ky");
    ASSERT_EQ(Preedit(), "ky");
    BackspaceGives("k");
}

TEST_F(CompositionBackspaceTest, Row06PendingNShownAsNBecomesEmpty) {
    Type("n");
    ASSERT_EQ(Preedit(), "ん");
    composition_.Backspace();
    ExpectEmpty();
}

TEST_F(CompositionBackspaceTest, Row07DoubleKKeepsTheSmallTsu) {
    Type("kk");
    ASSERT_EQ(Preedit(), "っk");
    BackspaceGives("っ");
}

TEST_F(CompositionBackspaceTest, Row08KkaKeepsTheSmallTsu) {
    Type("kka");
    ASSERT_EQ(Preedit(), "っか");
    BackspaceGives("っ");
}

TEST_F(CompositionBackspaceTest, Row09TchaIsDeletedOneShownCharacterAtATime) {
    Type("tcha");
    ASSERT_EQ(Preedit(), "っちゃ");
    BackspaceGives("っち");
    BackspaceGives("っ");
    composition_.Backspace();
    ExpectEmpty();
}

TEST_F(CompositionBackspaceTest, Row10LongVowelMarkIsOneCharacter) {
    Type("ra-");
    ASSERT_EQ(Preedit(), "らー");
    BackspaceGives("ら");
}

TEST_F(CompositionBackspaceTest, Row11PunctuationIsOneCharacter) {
    Type("kanji,");
    ASSERT_EQ(Preedit(), "かんじ、");
    BackspaceGives("かんじ");
}

TEST_F(CompositionBackspaceTest, Row12PendingWwShownAsSmallTsuBecomesW) {
    Type("ww");
    ASSERT_EQ(Preedit(), "っ");
    BackspaceGives("w");
}

TEST_F(CompositionBackspaceTest, OnAnEmptyCompositionDoesNothing) {
    composition_.Backspace();
    ExpectEmpty();
    Type("ka");  // そのあとも、普通に打てる
    EXPECT_EQ(Preedit(), "か");
}

TEST_F(CompositionBackspaceTest, InTheMiddleDeletesTheCharacterOnTheLeft) {
    Type("kanji");
    CursorTo(2);  // 「かん」の右
    composition_.Backspace();
    EXPECT_EQ(Preedit(), "かじ");
    EXPECT_EQ(composition_.CursorByte(), 3u);
}

TEST_F(CompositionBackspaceTest, InTheMiddleDeletesOnlyThePendingLetter) {
    Type("kanji");
    CursorTo(1);
    Type("k");
    ASSERT_EQ(Preedit(), "かkんじ");
    composition_.Backspace();
    EXPECT_EQ(Preedit(), "かんじ");
    EXPECT_EQ(composition_.CursorByte(), 3u);
}

// ---------------------------------------------------------------------------
// Delete
// ---------------------------------------------------------------------------

class CompositionDeleteTest : public CompositionTestBase {};

TEST_F(CompositionDeleteTest, AtTheEndDoesNothing) {
    Type("kanji");
    composition_.Delete();
    EXPECT_EQ(Preedit(), "かんじ");
    EXPECT_EQ(composition_.CursorByte(), 9u);
}

TEST_F(CompositionDeleteTest, InTheMiddleDeletesTheCharacterOnTheRight) {
    Type("kanji");
    CursorTo(1);
    composition_.Delete();
    EXPECT_EQ(Preedit(), "かじ");
    EXPECT_EQ(composition_.CursorByte(), 3u);
}

// 先に保留を画面の文字(k のセル)にして、右の ん を消す。
TEST_F(CompositionDeleteTest, WithAPendingLetterSettlesItAndDeletesTheCharacterOnTheRight) {
    Type("kanji");
    CursorTo(1);
    Type("k");
    composition_.Delete();
    EXPECT_EQ(Preedit(), "かkじ");
    EXPECT_EQ(composition_.CursorByte(), 4u);
    composition_.Backspace();  // k は、セルになっている(1文字として消える)
    EXPECT_EQ(Preedit(), "かじ");
}

// ---------------------------------------------------------------------------
// 移動と挿入
// ---------------------------------------------------------------------------

class CompositionMoveTest : public CompositionTestBase {};

TEST_F(CompositionMoveTest, LeftGoesBackOneCharacter) {
    Type("kanji");
    composition_.MoveLeft();
    EXPECT_EQ(composition_.CursorByte(), 6u);
    composition_.MoveLeft();
    EXPECT_EQ(composition_.CursorByte(), 3u);
    EXPECT_EQ(Preedit(), "かんじ");
}

TEST_F(CompositionMoveTest, RightGoesForwardOneCharacter) {
    Type("kanji");
    composition_.MoveHome();
    composition_.MoveRight();
    EXPECT_EQ(composition_.CursorByte(), 3u);
    composition_.MoveRight();
    EXPECT_EQ(composition_.CursorByte(), 6u);
    EXPECT_EQ(Preedit(), "かんじ");
}

TEST_F(CompositionMoveTest, LeftAtTheStartAndRightAtTheEndDoNotMove) {
    Type("kanji");
    composition_.MoveRight();
    EXPECT_EQ(composition_.CursorByte(), 9u);
    composition_.MoveHome();
    composition_.MoveLeft();
    EXPECT_EQ(composition_.CursorByte(), 0u);
    EXPECT_EQ(Preedit(), "かんじ");
}

TEST_F(CompositionMoveTest, HomeGoesToTheStart) {
    Type("kanji");
    composition_.MoveHome();
    EXPECT_EQ(composition_.CursorByte(), 0u);
    Type("a");
    EXPECT_EQ(Preedit(), "あかんじ");
}

TEST_F(CompositionMoveTest, EndGoesToTheEnd) {
    Type("kanji");
    composition_.MoveHome();
    composition_.MoveEnd();
    EXPECT_EQ(composition_.CursorByte(), 9u);
    Type("a");
    EXPECT_EQ(Preedit(), "かんじあ");
}

// ← の前に、保留の n は「ん」のセルになる。カーソルは「か」と「ん」の間。
TEST_F(CompositionMoveTest, LeftSettlesThePendingNBeforeMoving) {
    Type("kan");
    composition_.MoveLeft();
    EXPECT_EQ(Preedit(), "かん");
    EXPECT_EQ(composition_.CursorByte(), 3u);
    Type("a");  // n は保留ではないので、「な」にならない
    EXPECT_EQ(Preedit(), "かあん");
}

TEST_F(CompositionMoveTest, TypingInTheMiddleInsertsAtTheCursor) {
    Type("kanji");
    CursorTo(1);
    Type("a");
    EXPECT_EQ(Preedit(), "かあんじ");
    EXPECT_EQ(composition_.CursorByte(), 6u);
}

TEST_F(CompositionMoveTest, TypingRomajiInTheMiddleKeepsThePendingAtTheCursor) {
    Type("kanji");
    CursorTo(1);
    Type("ka");
    EXPECT_EQ(Preedit(), "かかんじ");
    EXPECT_EQ(composition_.CursorByte(), 6u);
}

// ---------------------------------------------------------------------------
// カーソルのバイト数
// ---------------------------------------------------------------------------

class CompositionCursorByteTest : public CompositionTestBase {};

TEST_F(CompositionCursorByteTest, AfterTheFirstKanaIsThree) {
    Type("kanji");
    CursorTo(1);
    EXPECT_EQ(composition_.CursorByte(), 3u);
}

TEST_F(CompositionCursorByteTest, ThePendingLetterAtTheEndIsCounted) {
    Type("kank");
    EXPECT_EQ(Preedit(), "かんk");
    EXPECT_EQ(composition_.CursorByte(), 7u);  // 「かん」6 + 「k」1
}

// ---------------------------------------------------------------------------
// 英字のモード
// ---------------------------------------------------------------------------

class CompositionEnglishTest : public CompositionTestBase {};

TEST_F(CompositionEnglishTest, AWordStartingWithACapitalStaysEnglish) {
    Type("Hello");
    EXPECT_EQ(Preedit(), "Hello");
    EXPECT_EQ(composition_.CursorByte(), 5u);
}

TEST_F(CompositionEnglishTest, SmallLettersAfterTwoCapitalsGoBackToKana) {
    Type("NHKha");
    EXPECT_EQ(Preedit(), "NHKは");
}

TEST_F(CompositionEnglishTest, AMixedCaseWord) {
    Type("Mozc");
    EXPECT_EQ(Preedit(), "Mozc");
}

TEST_F(CompositionEnglishTest, ACommaInEnglishStaysHalfWidth) {
    Type("Hello,");
    EXPECT_EQ(Preedit(), "Hello,");  // 「、」にならない
}

TEST_F(CompositionEnglishTest, AHyphenInEnglishStaysAHyphen) {
    Type("E-mail");
    EXPECT_EQ(Preedit(), "E-mail");
}

TEST_F(CompositionEnglishTest, AnApostropheInEnglishStaysAnApostrophe) {
    Type("Don't");
    EXPECT_EQ(Preedit(), "Don't");
}

TEST_F(CompositionEnglishTest, ACapitalAfterKana) {
    Type("aB");
    EXPECT_EQ(Preedit(), "あB");
}

// Backspace のあとも、モードは英字のまま。
TEST_F(CompositionEnglishTest, TheModeStaysEnglishAfterBackspaceAtTheEnd) {
    Type("Hello");
    composition_.Backspace();
    Type("o");
    EXPECT_EQ(Preedit(), "Hello");
}

TEST_F(CompositionEnglishTest, TheModeGoesBackToKanaWhenEmptied) {
    Type("H");
    composition_.Backspace();
    Type("ka");
    EXPECT_EQ(Preedit(), "か");
}

TEST_F(CompositionEnglishTest, TypingInsideAnEnglishWordStaysEnglish) {
    Type("Hello");
    composition_.MoveLeft();
    composition_.MoveLeft();
    composition_.MoveLeft();  // 「He」の右
    Type("x");
    EXPECT_EQ(Preedit(), "Hexllo");
}

TEST_F(CompositionEnglishTest, HomeGoesBackToKana) {
    Type("Hello");
    composition_.MoveHome();
    Type("ka");
    EXPECT_EQ(Preedit(), "かHello");
}

// 種類の違う境目(かな と 英字)は、かなのモード。
TEST_F(CompositionEnglishTest, AtTheBoundaryBetweenKanaAndEnglishTheModeIsKana) {
    Type("aHello");
    ASSERT_EQ(Preedit(), "あHello");
    composition_.MoveLeft();
    composition_.MoveLeft();
    composition_.MoveLeft();
    composition_.MoveLeft();
    composition_.MoveLeft();  // 「あ」と「H」の間
    ASSERT_EQ(composition_.CursorByte(), 3u);
    Type("ka");
    EXPECT_EQ(Preedit(), "あかHello");
}

// ---------------------------------------------------------------------------
// Backspace のあとのモード
//
// 消す前の状態で、消す文字と、その左の文字を比べる(Mozc 式)。両方とも英字のときだけ、英字のモード。
// 保留を削ったあとは、かなのモード。
// ---------------------------------------------------------------------------

// 保留 ky の y を消す。左の k も保留(かな系)なので、残った k に a を足すと「か」になる。
TEST_F(CompositionEnglishTest, BackspaceInAPendingSpellingAfterAnEnglishWordStaysKana) {
    Type("Hello");
    composition_.MoveEnd();  // End のあとは、かなのモード
    Type("ky");
    ASSERT_EQ(Preedit(), "Helloky");
    composition_.Backspace();
    ASSERT_EQ(Preedit(), "Hellok");
    EXPECT_FALSE(composition_.EnglishMode());
    Type("a");
    EXPECT_EQ(Preedit(), "Helloか");
    EXPECT_EQ(composition_.CursorByte(), Preedit().size());
}

// 大文字3つのあとの小文字は、かな。保留を削っても、後から打った字は、保留のうしろに入る。
TEST_F(CompositionEnglishTest, LettersTypedAfterBackspaceInAPendingSpellingKeepTheTypedOrder) {
    Type("NHKky");
    ASSERT_EQ(Preedit(), "NHKky");
    composition_.Backspace();
    ASSERT_EQ(Preedit(), "NHKk");
    EXPECT_FALSE(composition_.EnglishMode());
    Type("a");
    EXPECT_EQ(Preedit(), "NHKか");
    Type("su");
    EXPECT_EQ(Preedit(), "NHKかす");
    EXPECT_EQ(composition_.CursorByte(), Preedit().size());
}

// 消す文字(は)がかな系なので、左の文字が英字(K)でも、かなのモード。
TEST_F(CompositionEnglishTest, BackspaceOverAKanaAfterAnEnglishWordGoesBackToKana) {
    Type("NHKha");
    ASSERT_EQ(Preedit(), "NHKは");
    composition_.Backspace();
    ASSERT_EQ(Preedit(), "NHK");
    EXPECT_FALSE(composition_.EnglishMode());
    Type("ga");
    EXPECT_EQ(Preedit(), "NHKが");
    EXPECT_EQ(composition_.CursorByte(), Preedit().size());
}

// 保留が1文字だけのときも、同じ。消す k はかな系、左の o は英字なので、かなのモード。
TEST_F(CompositionEnglishTest, BackspaceOverTheOnlyPendingLetterAfterAnEnglishWordGoesBackToKana) {
    Type("Hello");
    composition_.MoveEnd();
    Type("k");
    ASSERT_EQ(Preedit(), "Hellok");
    composition_.Backspace();
    ASSERT_EQ(Preedit(), "Hello");
    EXPECT_FALSE(composition_.EnglishMode());
    Type("a");
    EXPECT_EQ(Preedit(), "Helloあ");
    EXPECT_EQ(composition_.CursorByte(), Preedit().size());
}

// ---------------------------------------------------------------------------
// 英字を含むか
// ---------------------------------------------------------------------------

TEST_F(CompositionEnglishTest, ContainsEnglishIsTrueForAnEnglishWord) {
    Type("Hi");
    EXPECT_TRUE(composition_.ContainsEnglish());
    EXPECT_EQ(composition_.Reading(), "Hi");
}

TEST_F(CompositionEnglishTest, ContainsEnglishIsFalseForKana) {
    Type("kanji");
    EXPECT_FALSE(composition_.ContainsEnglish());
}

// ---------------------------------------------------------------------------
// 数字
// ---------------------------------------------------------------------------

class CompositionDigitTest : public CompositionTestBase {};

TEST_F(CompositionDigitTest, ALiteralZeroOnAnEmptyComposition) {
    composition_.InsertLiteral("０");
    EXPECT_EQ(Preedit(), "０");
    // 読みは半角にする。表示(Preedit)は全角のまま。
    EXPECT_EQ(composition_.Reading(), "0");
    EXPECT_FALSE(composition_.Empty());
    EXPECT_FALSE(composition_.ContainsEnglish());
    EXPECT_EQ(composition_.CursorByte(), 3u);
    composition_.Backspace();
    EXPECT_TRUE(composition_.Empty());
    EXPECT_EQ(Preedit(), "");
}

TEST_F(CompositionDigitTest, KanaGoesOnAfterALiteralZero) {
    composition_.InsertLiteral("０");
    Type("ka");
    EXPECT_EQ(Preedit(), "０か");
    EXPECT_FALSE(composition_.EnglishMode());
}

TEST_F(CompositionDigitTest, ALiteralGoesInAtTheCursor) {
    composition_.InsertLiteral("０");
    Type("ka");
    composition_.MoveLeft();  // 「０」の右
    composition_.InsertLiteral("５");
    EXPECT_EQ(Preedit(), "０５か");
    EXPECT_EQ(composition_.CursorByte(), 6u);
}

TEST_F(CompositionDigitTest, ALiteralSettlesThePendingLettersFirst) {
    composition_.InsertLiteral("０");
    Type("k");
    composition_.InsertLiteral("５");
    EXPECT_EQ(Preedit(), "０k５");
    EXPECT_EQ(composition_.CursorByte(), 7u);

    composition_.Clear();
    composition_.InsertLiteral("０");
    Type("n");
    composition_.InsertLiteral("５");
    EXPECT_EQ(Preedit(), "０ん５");
    Type("a");  // n は保留ではないので、「な」にならない
    EXPECT_EQ(Preedit(), "０ん５あ");
}

TEST_F(CompositionDigitTest, ContainsDigitSeesFullWidthAndHalfWidthDigits) {
    EXPECT_FALSE(composition_.ContainsDigit());
    Type("kanji");
    EXPECT_FALSE(composition_.ContainsDigit());
    composition_.Clear();
    composition_.InsertLiteral("０");
    EXPECT_TRUE(composition_.ContainsDigit());
    composition_.Clear();
    composition_.InsertLiteral("0");
    EXPECT_TRUE(composition_.ContainsDigit());
}

TEST_F(CompositionDigitTest, ContainsDigitIsFalseAgainWhenTheDigitIsDeleted) {
    composition_.InsertLiteral("０");
    ASSERT_TRUE(composition_.ContainsDigit());
    composition_.Backspace();
    EXPECT_FALSE(composition_.ContainsDigit());

    composition_.InsertLiteral("０");
    Type("ka");
    ASSERT_TRUE(composition_.ContainsDigit());
    composition_.MoveHome();
    composition_.Delete();
    EXPECT_EQ(Preedit(), "か");
    EXPECT_FALSE(composition_.ContainsDigit());
}

// 英字のモードで打った上段の数字(Engine は、Type で足す)。半角のまま、モードは英字のまま、
// 大文字の連続の数は 0 になる(次の小文字で、かなに戻らない)。
TEST_F(CompositionDigitTest, ATypedDigitInEnglishModeStaysEnglishAndResetsTheShiftCount) {
    Type("NH");
    ASSERT_TRUE(composition_.EnglishMode());
    Type("1");
    EXPECT_EQ(Preedit(), "NH1");
    EXPECT_TRUE(composition_.EnglishMode());
    EXPECT_TRUE(composition_.ContainsDigit());
    Type("ha");
    EXPECT_EQ(Preedit(), "NH1ha");
}

// テンキーの数字(Engine は、InsertLiteral で足す)は、英字のモードを終える。
TEST_F(CompositionDigitTest, ALiteralDigitInEnglishModeGoesBackToKana) {
    Type("H");
    ASSERT_TRUE(composition_.EnglishMode());
    composition_.InsertLiteral("1");
    EXPECT_FALSE(composition_.EnglishMode());
    Type("ka");
    EXPECT_EQ(Preedit(), "H1か");
}

// ---------------------------------------------------------------------------
// 記号: 記号は Type で足す。かなのモードでは全角、英字のモードでは半角のまま。
// ---------------------------------------------------------------------------

class CompositionSymbolTest : public CompositionTestBase {};

TEST_F(CompositionSymbolTest, SymbolsInKanaModeAreFullWidthCellsAndNotEnglish) {
    Type("(a)/~\\'\"");
    EXPECT_EQ(Preedit(), "（あ）・〜￥’”");
    EXPECT_FALSE(composition_.ContainsEnglish());
    EXPECT_FALSE(composition_.EnglishMode());
}

TEST_F(CompositionSymbolTest, ASymbolSettlesThePendingN) {
    Type("kan/");
    EXPECT_EQ(Preedit(), "かん・");
}

TEST_F(CompositionSymbolTest, ZSlashMakesAMiddleDot) {
    Type("z/");
    EXPECT_EQ(Preedit(), "・");
    EXPECT_EQ(composition_.CursorByte(), 3u);
}

TEST_F(CompositionSymbolTest, SymbolsInEnglishModeStayHalfWidth) {
    Type("H(/~\\\"z/");
    EXPECT_EQ(Preedit(), "H(/~\\\"z/");
    EXPECT_TRUE(composition_.EnglishMode());
}

TEST_F(CompositionSymbolTest, BackspaceDeletesOneSymbol) {
    Type("ka()");
    composition_.Backspace();
    EXPECT_EQ(Preedit(), "か（");
}

// ---------------------------------------------------------------------------
// 数字のあとの読点・句点・長音の直しと、変換の読みを半角にすること。
//
// 数字・記号は、エンジン(AppendKey。fcitx5/Engine.cpp)と同じに、InsertLiteral で足す。エンジンは、
// かなのモードの上段の数字を全角(１)で、テンキーを半角(1)で、記号(, . - ( ) など)を全角で足す。
// Composition::Type の、かなのモードの数字は、ローマ字の表で半角のセルになるので、Type では、
// エンジンの字にならない。
//
// 規則は、Mozc の Composer::TransformCharactersForNumbers(composer/composer.cc:1227-1385)と同じ:
// 英数字(数字・英字と、+ * / = ( ) < > と全角版)と、ー 、 。が、両方あるときだけ直す。
// 、 は、直前が英数字なら全角の ，。 。 も、直前が英数字なら ．。ー は、次のどれかで −:
//   先頭の ー が1つで、次が数字、または、左に見て、ー 以外の最初の字が英数字。
// 表示は、直した字で、入力の中身(セル)は、直す前の字のまま。
// 読み(Reading)は、直した字を、さらに半角にする(全角の英数記号と全角の空白)。
// ---------------------------------------------------------------------------

class CompositionNumberTransformTest : public CompositionTestBase {
protected:
    // 1文字ずつ、InsertLiteral で足す(エンジンと同じ字を足す)。
    void Insert(const std::string& text) {
        for (size_t i = 0; i < text.size();) {
            const auto lead = static_cast<unsigned char>(text[i]);
            size_t length = 1;
            if ((lead & 0xF0) == 0xE0) {
                length = 3;
            } else if ((lead & 0xE0) == 0xC0) {
                length = 2;
            } else if ((lead & 0xF8) == 0xF0) {
                length = 4;
            }
            composition_.InsertLiteral(text.substr(i, length));
            i += length;
        }
    }
};

TEST_F(CompositionNumberTransformTest, NumbersGetTheFullwidthCommaAndPeriod) {
    Insert("１。５");
    EXPECT_EQ(Preedit(), "１．５");
    EXPECT_EQ(composition_.Reading(), "1.5");

    composition_.Clear();
    Insert("１、０００");
    EXPECT_EQ(Preedit(), "１，０００");
    EXPECT_EQ(composition_.Reading(), "1,000");

    composition_.Clear();
    Insert("１、");
    EXPECT_EQ(Preedit(), "１，");
    EXPECT_EQ(composition_.Reading(), "1,");

    // 半角の数字と、半角の .(テンキー)は、直す字ではない。
    composition_.Clear();
    Insert("0.5");
    EXPECT_EQ(Preedit(), "0.5");
    EXPECT_EQ(composition_.Reading(), "0.5");

    composition_.Clear();
    Insert("１０、0");
    EXPECT_EQ(Preedit(), "１０，0");
    EXPECT_EQ(composition_.Reading(), "10,0");
}

TEST_F(CompositionNumberTransformTest, TheMinusSignFollowsAnAlphanumeric) {
    // Mozc の composer_test.cc:1653-1726 の期待と同じ。
    Insert("ー１");
    EXPECT_EQ(Preedit(), "−１");
    EXPECT_EQ(composition_.Reading(), "-1");

    composition_.Clear();
    Insert("１ー２");
    EXPECT_EQ(Preedit(), "１−２");
    EXPECT_EQ(composition_.Reading(), "1-2");

    composition_.Clear();
    Insert("０３ー");
    EXPECT_EQ(Preedit(), "０３−");

    composition_.Clear();
    Insert("０３ーーー");
    EXPECT_EQ(Preedit(), "０３−−−");
}

TEST_F(CompositionNumberTransformTest, TheMinusSignIsNotUsedWithoutTheRightContext) {
    Insert("ーー１");
    EXPECT_EQ(Preedit(), "ーー１");
    EXPECT_EQ(composition_.Reading(), "ーー1");

    composition_.Clear();
    Insert("ー＠");
    EXPECT_EQ(Preedit(), "ー＠");
    EXPECT_EQ(composition_.Reading(), "ー@");

    composition_.Clear();
    Type("a");
    Insert("ー");
    EXPECT_EQ(Preedit(), "あー");
    EXPECT_EQ(composition_.Reading(), "あー");
}

TEST_F(CompositionNumberTransformTest, TheFullwidthSymbolsCountAsAlphanumerics) {
    // 全角の ＊ は、英字と同じ(Mozc の composer_test.cc:1733-1736 の １＊ー２ と同じ形)。
    Insert("１＊ー２");
    EXPECT_EQ(Preedit(), "１＊−２");
    EXPECT_EQ(composition_.Reading(), "1*-2");
}

TEST_F(CompositionNumberTransformTest, TheTextWithoutAnAlphanumericStaysAsItIs) {
    Type("kyouha");
    Insert("、");
    Type("amedesu");
    Insert("。");
    EXPECT_EQ(Preedit(), "きょうは、あめです。");
    EXPECT_EQ(composition_.Reading(), "きょうは、あめです。");

    composition_.Clear();
    Type("a");
    Insert("、");
    EXPECT_EQ(Preedit(), "あ、");
    EXPECT_EQ(composition_.Reading(), "あ、");
}

TEST_F(CompositionNumberTransformTest, OnlyThePreviousCharacterIsSeen) {
    // Mozc の composer_test.cc:1747-1762。
    Insert("１００、");
    EXPECT_EQ(Preedit(), "１００，");

    composition_.Clear();
    Insert("１００。");
    EXPECT_EQ(Preedit(), "１００．");

    composition_.Clear();
    Type("a");
    Insert("、３。１４１５９。");
    EXPECT_EQ(Preedit(), "あ、３．１４１５９．");
    EXPECT_EQ(composition_.Reading(), "あ、3.14159.");
}

TEST_F(CompositionNumberTransformTest, TheTransformGoesBackWhenTheCharacterIsDeleted) {
    Insert("１。５");
    ASSERT_EQ(Preedit(), "１．５");
    composition_.Backspace();
    EXPECT_EQ(Preedit(), "１．");
    composition_.Backspace();
    EXPECT_EQ(Preedit(), "１");
    composition_.Backspace();
    EXPECT_EQ(Preedit(), "");

    composition_.Clear();
    Insert("５");
    composition_.Backspace();
    Insert("１");
    EXPECT_EQ(Preedit(), "１");
}

TEST_F(CompositionNumberTransformTest, TheCursorByteCountsTheCells) {
    Insert("１。５");
    EXPECT_EQ(composition_.CursorByte(), 9u);
    composition_.MoveLeft();
    EXPECT_EQ(composition_.CursorByte(), 6u);
    composition_.MoveRight();
    EXPECT_EQ(composition_.CursorByte(), 9u);
}

TEST_F(CompositionNumberTransformTest, TheReadingIsHalfWidth) {
    Insert("１");
    EXPECT_EQ(Preedit(), "１");
    EXPECT_EQ(composition_.Reading(), "1");

    composition_.Clear();
    Insert("１");
    Type("ka");
    EXPECT_EQ(Preedit(), "１か");
    EXPECT_EQ(composition_.Reading(), "1か");

    composition_.Clear();
    Insert("　");
    EXPECT_EQ(Preedit(), "　");
    EXPECT_EQ(composition_.Reading(), " ");
}

TEST_F(CompositionNumberTransformTest, TheEnglishModeIsNotTouched) {
    // 英字のモードの , . は、Composition::Type で半角のセルになる。
    Type("Hello,5");
    EXPECT_EQ(Preedit(), "Hello,5");
    EXPECT_EQ(composition_.Reading(), "Hello,5");

    composition_.Clear();
    Type("Hello.");
    EXPECT_EQ(Preedit(), "Hello.");
    EXPECT_EQ(composition_.Reading(), "Hello.");
}

TEST_F(CompositionNumberTransformTest, TheMinusSignAfterALiteralFullwidthLetter) {
    // Mozc の composer_test.cc:1738-1741 の ＡーＺ。Ａ は、InsertLiteral でしか作れない。
    Insert("Ａ");
    Type("-");
    Insert("Ｚ");
    EXPECT_EQ(Preedit(), "Ａ−Ｚ");
    EXPECT_EQ(composition_.Reading(), "A-Z");
}

TEST_F(CompositionNumberTransformTest, TheLongVowelMarkAloneStays) {
    Type("a");
    Insert("ー");
    EXPECT_EQ(Preedit(), "あー");

    composition_.Clear();
    Insert("ー");
    Insert("ー");
    EXPECT_EQ(Preedit(), "ーー");
    EXPECT_EQ(composition_.Reading(), "ーー");

    composition_.Clear();
    Insert("ー");
    EXPECT_EQ(Preedit(), "ー");
}

// 保留(打ちかけのローマ字)は、直しの入力(セルの文字列)に入らない。
// 記号・数字を足すときは、InsertLiteral が先に保留をセルにする(SettlePending。
// src/Composition.cpp)ので、足した字の直前は、必ずセルになる。
TEST_F(CompositionNumberTransformTest, ThePendingLetterSettlesIntoACell) {
    Type("k");  // 保留 k。まだセルではない。
    EXPECT_EQ(Preedit(), "k");
    EXPECT_EQ(composition_.Reading(), "k");  // 保留も読みに入る(半角の表はそのまま)。
    Insert("１");  // InsertLiteral が、先に保留をセルにする → セル k と １。
    EXPECT_EQ(Preedit(), "k１");
    Type("a");  // かなのモードなので、表で あ が確定する。
    EXPECT_EQ(Preedit(), "k１あ");
    Insert("、");  // 直前のセルは あ(英数字ではない)なので、直さない。
    EXPECT_EQ(Preedit(), "k１あ、");
    EXPECT_EQ(composition_.Reading(), "k1あ、");

    // カーソルを動かしたあとは、保留が 、 の直前に残れる。直しはセルだけを見るので、
    // セル あ、 に英数字は無く、直さない(Mozc はカーソル位置の字も直しに掛けるので、
    // この端のケースでは表示が違う。分かっている制限)。
    composition_.Clear();
    Type("a");
    Insert("、");
    composition_.MoveLeft();
    Type("k");  // 保留 k。カーソルは あ と 、 の間。
    EXPECT_EQ(Preedit(), "あk、");
    EXPECT_EQ(composition_.Reading(), "あk、");

    // 保留を挟む前に、セルの文字列を直す。セル １、 は １， に直し、
    // そのあとカーソルの位置に保留 k を挟む。
    composition_.Clear();
    Insert("１");
    Insert("、");
    composition_.MoveLeft();
    Type("k");
    EXPECT_EQ(Preedit(), "１k，");
    EXPECT_EQ(composition_.Reading(), "1k,");
    EXPECT_EQ(composition_.CursorByte(), 4u);  // セル １(3バイト)+ 保留 k(1バイト)。
}

// 半角の表の、全角の ASCII 以外の6行。
// 表に無い字(「 ・ ー 、 。)は、そのまま。
TEST_F(CompositionNumberTransformTest, TheReadingHalfWidthsTheSymbolsOfTheTable) {
    Insert("？");
    EXPECT_EQ(Preedit(), "？");
    EXPECT_EQ(composition_.Reading(), "?");

    composition_.Clear();
    Insert("！");
    EXPECT_EQ(composition_.Reading(), "!");

    composition_.Clear();
    Insert("〜");
    EXPECT_EQ(composition_.Reading(), "~");

    composition_.Clear();
    Insert("￥");
    EXPECT_EQ(composition_.Reading(), "\\");

    composition_.Clear();
    Insert("”");
    EXPECT_EQ(composition_.Reading(), "\"");

    composition_.Clear();
    Insert("’");
    EXPECT_EQ(composition_.Reading(), "'");

    composition_.Clear();
    Insert("「");
    Insert("・");
    Insert("ー");
    EXPECT_EQ(Preedit(), "「・ー");
    EXPECT_EQ(composition_.Reading(), "「・ー");

    // 、 。(直しの対象の字。表には無い)も、そのまま。英数字が無いので、直しも掛からない。
    composition_.Clear();
    Insert("、");
    Insert("。");
    EXPECT_EQ(Preedit(), "、。");
    EXPECT_EQ(composition_.Reading(), "、。");

    // カタカナ・漢字・…(表の外)も、そのまま。
    composition_.Clear();
    Insert("ア");
    Insert("漢");
    Insert("…");
    EXPECT_EQ(Preedit(), "ア漢…");
    EXPECT_EQ(composition_.Reading(), "ア漢…");

    // 英数字があっても、表に無い字はそのまま。、 の直前が ア(OTHER)なら、直さない。
    composition_.Clear();
    Insert("１ア、");
    EXPECT_EQ(Preedit(), "１ア、");
    EXPECT_EQ(composition_.Reading(), "1ア、");
}

// 表示の直しは、カーソルの位置に関係なく、文字列全体にする。
// カーソルのバイト数は、セルのバイト数(直す字はどれも3バイト)。
TEST_F(CompositionNumberTransformTest, TheTransformIgnoresTheCursor) {
    Insert("１。５");
    composition_.MoveHome();
    EXPECT_EQ(Preedit(), "１．５");
    EXPECT_EQ(composition_.CursorByte(), 0u);
    composition_.MoveRight();
    EXPECT_EQ(Preedit(), "１．５");
    EXPECT_EQ(composition_.Reading(), "1.5");
    EXPECT_EQ(composition_.CursorByte(), 3u);
}

}  // namespace
