// Android の JNI セッション(工程 01 設計)の受け入れテスト(L1): KanadeSession(状態遷移)。
// 仕様は ~/opencode-reports/spec-draft.md「3.2」。fcitx5 の Engine の状態遷移
// (fcitx5/Engine.cpp:1225-1273・892-1223)を、fcitx5 にも JNI にも依存しない形に写したもの。
//
// 一時 SKK 辞書(ねこ /猫/寝子/)と、リポジトリにある test/data/mozc_mini(文節分割のテストだけ)を使う
// (test/SegmentedConverter_test.cpp:227-248 と同じ形)。
//
// この段(工程 01)では KanadeSession.h/.cpp がまだ無いので、実行するとビルドに失敗する
// (工程 02 で実装を作れば通る)。実行して合格したとは書かない。
//
// 注意: test/data/mozc_mini は相対パス。リポジトリの根をカレントディレクトリにして実行する
// (test/SegmentedConverter_test.cpp・test/AndroidBuild_test.cpp と同じ。build.sh が
// ./build/test/runTests を根から呼ぶ)。

#include "../include/KanadeSession.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../include/BoundaryRules.h"
#include "../include/ConversionEngine.h"
#include "../include/Dictionary.h"
#include "../include/LearningStore.h"
#include "../include/MozcData.h"
#include "../include/RomajiConverter.h"
#include "../include/SegmentedConverter.h"
#include "../include/SentenceAnalyzer.h"
#include "../include/SentenceConverter.h"
#include "TempDir.h"

// KeyKind・InputMode はグローバル名前空間(include/KeyDispatch.h。namespace kanade では無い)なので、
// using は要らない。KanadeSession・KeyInput・SessionOutput は namespace kanade(include/KanadeSession.h)。
using kanade::KanadeSession;
using kanade::KeyInput;
using kanade::SessionOutput;

namespace {

const char* kMiniDir = "test/data/mozc_mini";

// デフォルトの一時辞書。ねこ → [猫, 寝子, ネコ]、いぬ → [犬, 戌, イヌ]。
const char* kDefaultSkk = "ねこ /猫/寝子/\nいぬ /犬/戌/\n";

// 12 件の候補を持つ読み。カタカナ(シドウ)が末尾に付くので、候補は 13 件(2 ページ)。
// ページ送りと、ページ 2 の数字のテストに使う。
const char* kTwelveSkk =
    "しどう /志道/士道/指導/私道/師道/市道/斯道/支道/紙道/子道/死道/四道/\n";

class KanadeSessionTest : public ::testing::Test {
protected:
    void Build(const std::string& skk = kDefaultSkk, bool withAnalyzer = false,
               bool withRules = false) {
        dir_.WriteFile("skk.txt", skk);
        dictionary_ = std::make_unique<Dictionary>(dir_.File("skk.txt"));
        if (withAnalyzer || withRules) {
            std::string error;
            data_ = MozcData::Load(kMiniDir, &error);
            ASSERT_NE(data_, nullptr) << error;
            ASSERT_NE(data_->boundaryRules(), nullptr) << data_->boundaryRulesStatus();
        }
        if (withAnalyzer) {
            SentenceOptions options;
            options.tokenPenalty = 0;
            sentence_ = std::make_unique<MozcSentenceConverter>(*data_, nullptr, options);
        }
        engine_ = std::make_unique<ConversionEngine>(*dictionary_, &learning_, sentence_.get());
        converter_ = std::make_unique<SegmentedConverter>(
            *engine_, &learning_,
            withAnalyzer ? static_cast<const SentenceAnalyzer*>(sentence_.get()) : nullptr,
            withRules ? data_->boundaryRules() : nullptr, romaji_);
        session_ = std::make_unique<KanadeSession>(romaji_, *converter_, *dictionary_,
                                                   &learning_, dir_.File("learning.tsv"));
    }

    SessionOutput Key(KeyKind kind, const std::string& text = "", int digit = -1,
                      bool keypad = false) {
        return session_->ProcessKey(KeyInput{kind, text, digit, keypad});
    }
    SessionOutput TypeAscii(char c) { return Key(KeyKind::Letter, std::string(1, c)); }
    SessionOutput Space() { return Key(KeyKind::Space); }
    SessionOutput Enter() { return Key(KeyKind::Enter); }
    SessionOutput Escape() { return Key(KeyKind::Escape); }
    SessionOutput Backspace() { return Key(KeyKind::Backspace); }
    SessionOutput Digit(int d) { return Key(KeyKind::Digit, "", d, false); }
    SessionOutput Left() { return Key(KeyKind::Left); }
    SessionOutput Right() { return Key(KeyKind::Right); }

    // かなの文字列を、UTF-8 の1文字ずつ(かな直接入力)で入れる。
    void TypeKana(const std::string& s) {
        size_t i = 0;
        while (i < s.size()) {
            size_t len = 1;
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if ((c & 0xE0) == 0xC0) {
                len = 2;
            } else if ((c & 0xF0) == 0xE0) {
                len = 3;
            } else if ((c & 0xF8) == 0xF0) {
                len = 4;
            }
            Key(KeyKind::Letter, s.substr(i, len));
            i += len;
        }
    }

    TempDir dir_;
    std::unique_ptr<Dictionary> dictionary_;
    LearningStore learning_;
    RomajiConverter romaji_;
    std::unique_ptr<MozcData> data_;
    std::unique_ptr<MozcSentenceConverter> sentence_;
    std::unique_ptr<ConversionEngine> engine_;
    std::unique_ptr<SegmentedConverter> converter_;
    std::unique_ptr<KanadeSession> session_;
};

}  // namespace

// ---------------------------------------------------------------------------
// かな・ローマ字入力
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, RomajiInputComposesHiragana) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeAscii('n');
    TypeAscii('e');
    TypeAscii('k');
    const SessionOutput out = TypeAscii('o');
    EXPECT_TRUE(out.consumed);
    EXPECT_EQ(out.committed, "");
    EXPECT_EQ(out.preedit, "ねこ");
    EXPECT_EQ(session_->mode(), InputMode::Composing);
}

TEST_F(KanadeSessionTest, DirectKanaInputComposesTheKana) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("かんじ");
    const SessionOutput out = Key(KeyKind::Letter, "ー");  // 長音もかな直接入力で入る
    EXPECT_EQ(out.preedit, "かんじー");
    EXPECT_EQ(session_->mode(), InputMode::Composing);
}

// ---------------------------------------------------------------------------
// 変換
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, SpaceConvertsAWholeWord) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    const SessionOutput out = Space();
    EXPECT_TRUE(out.consumed);
    EXPECT_TRUE(session_->showingCandidates());
    EXPECT_EQ(out.committed, "");
    EXPECT_EQ(out.preedit, "猫");  // 選択中の表記(先頭)
    EXPECT_EQ(out.candidates, (std::vector<std::string>{"猫", "寝子", "ネコ"}));
    EXPECT_EQ(out.selectedIndex, 0);
    EXPECT_EQ(out.totalCandidates, 3);
    EXPECT_EQ(out.positionText, "1/3");
    ASSERT_EQ(out.segments.size(), 1u);
    EXPECT_TRUE(out.segments[0].focused);
}

TEST_F(KanadeSessionTest, SpaceMovesToTheNextCandidate) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    const SessionOutput out = Space();
    EXPECT_EQ(out.preedit, "寝子");
    EXPECT_EQ(out.selectedIndex, 1);
    EXPECT_EQ(out.positionText, "2/3");
}

// ---------------------------------------------------------------------------
// 候補選択(数字)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, DigitSelectsAndCommitsTheLastSegment) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    const SessionOutput out = Digit(2);  // 寝子
    EXPECT_TRUE(out.consumed);
    EXPECT_EQ(out.committed, "寝子");
    EXPECT_EQ(out.preedit, "");
    EXPECT_FALSE(session_->showingCandidates());
    EXPECT_EQ(learning_.Count("ねこ", "寝子"), 1u);
}

TEST_F(KanadeSessionTest, DigitBeyondThePageCommitsAndInsertsTheDigit) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    const SessionOutput out = Digit(5);  // ページに無い番号
    EXPECT_EQ(out.committed, "猫");      // 選択中(先頭)を確定
    EXPECT_EQ(out.preedit, "５");        // 全角の数字が新しい入力に
}

TEST_F(KanadeSessionTest, DigitZeroCommitsAndInsertsZero) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    const SessionOutput out = Digit(0);
    EXPECT_EQ(out.committed, "猫");
    EXPECT_EQ(out.preedit, "０");
}

// ---------------------------------------------------------------------------
// 確定(Enter)と、変換せずに確定した文字列の学習
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, EnterCommitsTheCompositionAsHiragana) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    const SessionOutput out = Enter();
    EXPECT_EQ(out.committed, "ねこ");
    EXPECT_EQ(out.preedit, "");
    EXPECT_EQ(session_->mode(), InputMode::Idle);
    // 変換せずに入力文字列をそのまま確定した場合は、学習に記録しない。
    EXPECT_EQ(learning_.Count("ねこ", "ねこ"), 0u);
}

// ---------------------------------------------------------------------------
// バックスペース・Esc
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, BackspaceInComposingDeletesOneCharacter) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    const SessionOutput out = Backspace();
    EXPECT_EQ(out.preedit, "ね");
    EXPECT_EQ(out.committed, "");
    EXPECT_EQ(session_->mode(), InputMode::Composing);
}

TEST_F(KanadeSessionTest, BackspaceInCandidatesClosesWithoutDeleting) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    const SessionOutput out = Backspace();
    EXPECT_FALSE(session_->showingCandidates());
    EXPECT_EQ(out.committed, "");
    EXPECT_EQ(out.preedit, "ねこ");  // 文字は消さない
}

TEST_F(KanadeSessionTest, EscapeClosesCandidatesThenClearsOnSecondEscape) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    const SessionOutput first = Escape();
    EXPECT_FALSE(session_->showingCandidates());
    EXPECT_EQ(first.preedit, "ねこ");  // 入力中に戻る
    const SessionOutput second = Escape();
    EXPECT_EQ(second.preedit, "");
    EXPECT_EQ(session_->mode(), InputMode::Idle);
}

// ---------------------------------------------------------------------------
// 文節のフォーカス移動(文の変換のデータがあるとき)
// ---------------------------------------------------------------------------

// 「ほんがすいたい」は、test/data/mozc_mini の最良経路が 翻 + が + 吸い + たい で、
// segmenter.def の規則により「ほんが」(表記 翻が)と「すいたい」(表記 吸いたい)の 2 文節に切れる。
// 根拠は test/SegmentedConverter_test.cpp:107-115・312-319(参照実装 tools/segment_reference.py で計算)。
// cursorByte は、1 文節目の表記「翻が」(6 バイト)までを指すバイト位置。
TEST_F(KanadeSessionTest, LeftAndRightMoveTheSegmentFocus) {
    ASSERT_NO_FATAL_FAILURE(Build(kDefaultSkk, /*withAnalyzer=*/true, /*withRules=*/true));
    TypeKana("ほんがすいたい");
    const SessionOutput converted = Space();
    ASSERT_EQ(converted.segments.size(), 2u);
    EXPECT_EQ(converted.preedit, "翻が吸いたい");
    EXPECT_TRUE(converted.segments[0].focused);
    EXPECT_EQ(converted.cursorByte, 0u);

    const SessionOutput right = Right();
    ASSERT_EQ(right.segments.size(), 2u);
    EXPECT_FALSE(right.segments[0].focused);
    EXPECT_TRUE(right.segments[1].focused);
    EXPECT_EQ(right.cursorByte, std::string("翻が").size());  // 6 バイト

    const SessionOutput left = Left();
    EXPECT_TRUE(left.segments[0].focused);
    EXPECT_FALSE(left.segments[1].focused);
    EXPECT_EQ(left.cursorByte, 0u);
}

// ---------------------------------------------------------------------------
// 秘匿の欄(学習をしない)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, SensitiveSkipsLearning) {
    ASSERT_NO_FATAL_FAILURE(Build());
    session_->SetSensitive(true);
    TypeKana("ねこ");
    Space();
    const SessionOutput out = Digit(2);  // 寝子
    EXPECT_EQ(out.committed, "寝子");
    EXPECT_EQ(learning_.Count("ねこ", "寝子"), 0u);  // 記録しない
}

// ---------------------------------------------------------------------------
// リセット
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, ResetClearsEverything) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    session_->Reset();
    EXPECT_EQ(session_->mode(), InputMode::Idle);
    EXPECT_FALSE(session_->showingCandidates());
    EXPECT_TRUE(session_->composition().Empty());
}

// ---------------------------------------------------------------------------
// 素通し(consumed == false)
// ---------------------------------------------------------------------------

// Idle で Enter・Backspace・←→・↑↓ は、DecideKeyAction で PassThrough。握らない(consumed=false)。
TEST_F(KanadeSessionTest, PassThroughKeysAreNotConsumed) {
    ASSERT_NO_FATAL_FAILURE(Build());
    for (KeyKind kind : {KeyKind::Enter, KeyKind::Backspace, KeyKind::Left, KeyKind::Right,
                         KeyKind::Down, KeyKind::Up, KeyKind::Delete, KeyKind::Home,
                         KeyKind::End}) {
        const SessionOutput out = Key(kind);
        EXPECT_FALSE(out.consumed) << "kind " << static_cast<int>(kind);
        EXPECT_EQ(out.committed, "");
        EXPECT_EQ(out.preedit, "");
        EXPECT_EQ(session_->mode(), InputMode::Idle) << "kind " << static_cast<int>(kind);
    }
}

// ---------------------------------------------------------------------------
// positionText が、変換中以外では空であること
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, PositionTextIsEmptyWhileComposingAndAfterFullWidthSpace) {
    ASSERT_NO_FATAL_FAILURE(Build());
    const SessionOutput composing = Key(KeyKind::Letter, "ね");  // かな直接入力(入力中)
    EXPECT_EQ(composing.positionText, "");
    EXPECT_EQ(composing.totalCandidates, 0);
    EXPECT_EQ(composing.selectedIndex, -1);

    session_->Reset();
    const SessionOutput space = Space();  // Idle の Space は全角空白を確定
    EXPECT_EQ(space.committed, "　");
    EXPECT_EQ(space.preedit, "");
    EXPECT_EQ(space.positionText, "");
}

// ---------------------------------------------------------------------------
// 入力中のカーソル移動(←→・Home・End)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, ArrowKeysMoveTheCursorWhileComposing) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    // カーソルは末尾(6 バイト)。左で「こ」の前(3 バイト)へ。
    const SessionOutput left = Left();
    EXPECT_EQ(left.preedit, "ねこ");
    EXPECT_EQ(left.cursorByte, 3u);
    const SessionOutput left2 = Left();
    EXPECT_EQ(left2.cursorByte, 0u);
    const SessionOutput right = Right();
    EXPECT_EQ(right.cursorByte, 3u);
    const SessionOutput end = Key(KeyKind::End);
    EXPECT_EQ(end.cursorByte, std::string("ねこ").size());
    const SessionOutput home = Key(KeyKind::Home);
    EXPECT_EQ(home.cursorByte, 0u);
}

// ---------------------------------------------------------------------------
// 変換中の句読点・英字(全文節を確定して、新しい入力の先頭に入る)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, PunctuationDuringCandidatesCommitsAndAppends) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();  // [猫, 寝子, ネコ]、先頭(猫)を選択中
    const SessionOutput out = Key(KeyKind::Punctuation, "、");
    EXPECT_EQ(out.committed, "猫");   // 選択中の全文節(1文節)を確定
    EXPECT_EQ(out.preedit, "、");     // 句読点は新しい入力の先頭に
    EXPECT_FALSE(session_->showingCandidates());
}

// ---------------------------------------------------------------------------
// 候補が 0 件の読み(1文節)は、表示の字をそのまま確定する
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, AReadingWithoutCandidatesCommitsTheDisplayedText) {
    ASSERT_NO_FATAL_FAILURE(Build());
    // 「ー」は、辞書に無く、カタカナにしても「ー」のまま(候補が 0 件)。表示の字が確定する。
    TypeKana("ー");
    const SessionOutput out = Space();
    EXPECT_EQ(out.committed, "ー");
    EXPECT_EQ(out.preedit, "");
    EXPECT_FALSE(session_->showingCandidates());
    EXPECT_EQ(session_->mode(), InputMode::Idle);
}

// ---------------------------------------------------------------------------
// 文節のフォーカス移動の端(先頭で ←、最後で →)では動かない
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, SegmentFocusStopsAtTheEdges) {
    ASSERT_NO_FATAL_FAILURE(Build(kDefaultSkk, /*withAnalyzer=*/true, /*withRules=*/true));
    TypeKana("ほんがすいたい");
    Space();  // 2 文節。フォーカスは先頭(segment 0)
    const size_t firstByte = std::string("翻が").size();

    const SessionOutput leftAtFirst = Left();  // 先頭では動かない
    ASSERT_EQ(leftAtFirst.segments.size(), 2u);
    EXPECT_TRUE(leftAtFirst.segments[0].focused);
    EXPECT_EQ(leftAtFirst.cursorByte, 0u);

    const SessionOutput right = Right();  // segment 1 へ
    EXPECT_TRUE(right.segments[1].focused);
    EXPECT_EQ(right.cursorByte, firstByte);

    const SessionOutput rightAtLast = Right();  // 最後では動かない
    EXPECT_TRUE(rightAtLast.segments[1].focused);
    EXPECT_EQ(rightAtLast.cursorByte, firstByte);
}

// ---------------------------------------------------------------------------
// 英字を含む読み(SingleReadingSource の写し)は、読みそのもの 1 件(学習しない)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, AnEnglishReadingIsOneCandidateOfItself) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeAscii('A');  // 大文字: 英字のモードへ
    TypeAscii('a');
    Space();  // 英字モードの Space は、空白を足す(1回目。変換はしない)
    const SessionOutput out = Space();  // 2回目で変換
    EXPECT_TRUE(out.consumed);
    EXPECT_EQ(out.preedit, "Aa");
    EXPECT_EQ(out.candidates, (std::vector<std::string>{"Aa"}));
    EXPECT_EQ(out.totalCandidates, 1);
    EXPECT_EQ(out.positionText, "1/1");
    // 英字を含む読みは学習しない(SingleReadingSource の候補は learnable = false)。
    const SessionOutput committed = Enter();
    EXPECT_EQ(committed.committed, "Aa");
    EXPECT_EQ(learning_.Count("Aa", "Aa"), 0u);
}

// ---------------------------------------------------------------------------
// テンキーの数字は半角、上段の数字は全角
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, KeypadDigitsAreHalfWidth) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    // ページに無い番号 5 は、選択中(猫)を確定して、数字を新しい入力へ。テンキーは半角。
    const SessionOutput out = Key(KeyKind::Digit, "", 5, /*keypad=*/true);
    EXPECT_EQ(out.committed, "猫");
    EXPECT_EQ(out.preedit, "5");
}

// ---------------------------------------------------------------------------
// ↑(前の候補)・PageDown/PageUp(ページ送り)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, UpMovesToThePreviousCandidate) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    const SessionOutput out = Key(KeyKind::Up);  // 先頭の前は末尾
    EXPECT_EQ(out.preedit, "ネコ");
    EXPECT_EQ(out.selectedIndex, 2);
    EXPECT_EQ(out.positionText, "3/3");
}

TEST_F(KanadeSessionTest, PageDownMovesToTheSecondPage) {
    ASSERT_NO_FATAL_FAILURE(Build(kTwelveSkk));
    TypeKana("しどう");
    const SessionOutput first = Space();  // 13 件(辞書 12 + カタカナ)。1 ページ目は 9 件
    EXPECT_EQ(first.totalCandidates, 13);
    EXPECT_EQ(first.candidates.size(), 9u);
    EXPECT_EQ(first.selectedIndex, 0);
    EXPECT_EQ(first.positionText, "1/13");

    const SessionOutput second = Key(KeyKind::PageDown);
    EXPECT_EQ(second.candidates.size(), 4u);  // 残り 4 件
    EXPECT_EQ(second.selectedIndex, 9);       // 全体の通し番号
    EXPECT_EQ(second.positionText, "10/13");
    EXPECT_EQ(second.preedit, "子道");  // 10 番目(2 ページ目の先頭)

    const SessionOutput back = Key(KeyKind::PageUp);
    EXPECT_EQ(back.selectedIndex, 0);
    EXPECT_EQ(back.preedit, "志道");
}

TEST_F(KanadeSessionTest, DigitOnTheSecondPageSelectsAcrossPages) {
    ASSERT_NO_FATAL_FAILURE(Build(kTwelveSkk));
    TypeKana("しどう");
    Space();
    Key(KeyKind::PageDown);
    const SessionOutput out = Digit(1);  // 2 ページ目の 1 番目(全体の 10 番目 = 子道)
    EXPECT_EQ(out.committed, "子道");
    EXPECT_EQ(out.preedit, "");
    EXPECT_FALSE(session_->showingCandidates());
    EXPECT_EQ(learning_.Count("しどう", "子道"), 1u);
}

// ---------------------------------------------------------------------------
// 2 文節での数字選択(chooseInFocused: 先頭文節では次の文節へ、最後の文節では全文節を確定)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionTest, DigitOnTheFirstOfTwoSegmentsAdvancesToTheNext) {
    ASSERT_NO_FATAL_FAILURE(Build(kDefaultSkk, /*withAnalyzer=*/true, /*withRules=*/true));
    TypeKana("ほんがすいたい");
    Space();  // 2 文節。フォーカスは先頭(翻が)
    const SessionOutput out = Digit(1);  // 先頭文節の 1 番目を選ぶ
    EXPECT_EQ(out.committed, "");         // 確定しない
    EXPECT_TRUE(session_->showingCandidates());
    ASSERT_EQ(out.segments.size(), 2u);
    EXPECT_FALSE(out.segments[0].focused);
    EXPECT_TRUE(out.segments[1].focused);  // 次の文節へ進む
}

TEST_F(KanadeSessionTest, DigitOnTheLastOfTwoSegmentsCommitsAll) {
    ASSERT_NO_FATAL_FAILURE(Build(kDefaultSkk, /*withAnalyzer=*/true, /*withRules=*/true));
    TypeKana("ほんがすいたい");
    Space();
    Right();  // フォーカスを最後の文節(吸いたい)へ
    const SessionOutput out = Digit(1);  // 最後の文節で選ぶと、全文節を確定
    EXPECT_EQ(out.committed, "翻が吸いたい");
    EXPECT_EQ(out.preedit, "");
    EXPECT_FALSE(session_->showingCandidates());
}

TEST_F(KanadeSessionTest, LetterDuringCandidatesCommitsAndAppends) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    Space();
    const SessionOutput out = TypeAscii('a');
    EXPECT_EQ(out.committed, "猫");
    EXPECT_EQ(out.preedit, "あ");
    EXPECT_FALSE(session_->showingCandidates());
}

TEST_F(KanadeSessionTest, F7CommitsKatakanaAndLearnsIt) {
    ASSERT_NO_FATAL_FAILURE(Build());
    // 入力なし時は素通し
    EXPECT_FALSE(Key(KeyKind::F7).consumed);

    // 入力中に F7 で一発カタカナ確定＋学習
    TypeKana("ねこ");
    const SessionOutput out = Key(KeyKind::F7);
    EXPECT_TRUE(out.consumed);
    EXPECT_EQ(out.committed, "ネコ");
    EXPECT_EQ(out.preedit, "");
    EXPECT_FALSE(session_->showingCandidates());
    EXPECT_EQ(learning_.Count("ねこ", "ネコ"), 1u);

    // 学習済みなので次回変換時は先頭が「ネコ」
    TypeKana("ねこ");
    const SessionOutput conv = Space();
    ASSERT_FALSE(conv.candidates.empty());
    EXPECT_EQ(conv.candidates[0], "ネコ");

    // 変換中の F7 でも一発カタカナ確定
    const SessionOutput out2 = Key(KeyKind::F7);
    EXPECT_TRUE(out2.consumed);
    EXPECT_EQ(out2.committed, "ネコ");
    EXPECT_EQ(learning_.Count("ねこ", "ネコ"), 2u);
}

TEST_F(KanadeSessionTest, CommitHiraganaDoesNotOverrideConvertedCandidate) {
    ASSERT_NO_FATAL_FAILURE(Build());
    TypeKana("ねこ");
    const SessionOutput committed = Key(KeyKind::Enter);
    EXPECT_TRUE(committed.consumed);
    EXPECT_EQ(committed.committed, "ねこ");
    EXPECT_EQ(learning_.Count("ねこ", "ねこ"), 0u);

    TypeKana("ねこ");
    const SessionOutput conv = Space();
    ASSERT_FALSE(conv.candidates.empty());
    EXPECT_EQ(conv.candidates[0], "猫");
}

// ---------------------------------------------------------------------------
// 本物の Mozc データでの「はずして」: 共通層 KanadeSession も 1文節「外して」にする。
// 環境変数 KANADE_TEST_MOZC_DATA が無ければ GTEST_SKIP()。
// ---------------------------------------------------------------------------

class KanadeSessionRealDataSegmentTest : public ::testing::Test {
protected:
    void SetUp() override {
        const char* directory = std::getenv("KANADE_TEST_MOZC_DATA");
        if (directory == nullptr || directory[0] == '\0') {
            GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
        }
        std::string error;
        data_ = MozcData::Load(directory, &error);
        ASSERT_NE(data_, nullptr) << error;
        ASSERT_NE(data_->boundaryRules(), nullptr) << data_->boundaryRulesStatus();
        dir_.WriteFile("skk.txt", kDefaultSkk);
        dictionary_ = std::make_unique<Dictionary>(dir_.File("skk.txt"));
        sentence_ = std::make_unique<MozcSentenceConverter>(*data_, dictionary_.get());
        engine_ =
            std::make_unique<ConversionEngine>(*dictionary_, &learning_, sentence_.get());
        converter_ = std::make_unique<SegmentedConverter>(
            *engine_, &learning_, static_cast<const SentenceAnalyzer*>(sentence_.get()),
            data_->boundaryRules(), romaji_);
        session_ = std::make_unique<KanadeSession>(
            romaji_, *converter_, *dictionary_, &learning_, dir_.File("learning.tsv"));
    }

    SessionOutput Key(KeyKind kind, const std::string& text = "", int digit = -1,
                      bool keypad = false) {
        return session_->ProcessKey(KeyInput{kind, text, digit, keypad});
    }
    SessionOutput Space() { return Key(KeyKind::Space); }
    SessionOutput Enter() { return Key(KeyKind::Enter); }
    void TypeKana(const std::string& s) {
        size_t i = 0;
        while (i < s.size()) {
            size_t len = 1;
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if ((c & 0xE0) == 0xC0) {
                len = 2;
            } else if ((c & 0xF0) == 0xE0) {
                len = 3;
            } else if ((c & 0xF8) == 0xF0) {
                len = 4;
            }
            Key(KeyKind::Letter, s.substr(i, len));
            i += len;
        }
    }

    TempDir dir_;
    std::unique_ptr<MozcData> data_;
    std::unique_ptr<Dictionary> dictionary_;
    LearningStore learning_;
    RomajiConverter romaji_;
    std::unique_ptr<MozcSentenceConverter> sentence_;
    std::unique_ptr<ConversionEngine> engine_;
    std::unique_ptr<SegmentedConverter> converter_;
    std::unique_ptr<KanadeSession> session_;
};

TEST_F(KanadeSessionRealDataSegmentTest, HatsushiteIsOneSegmentAndGaishiteIsTheDefault) {
    TypeKana("はずして");
    const SessionOutput converted = Space();
    EXPECT_TRUE(converted.consumed);
    ASSERT_EQ(converted.segments.size(), 1u);
    EXPECT_EQ(converted.segments[0].text, "外して");
    EXPECT_TRUE(converted.segments[0].focused);
    EXPECT_EQ(converted.preedit, "外して");
    EXPECT_EQ(converted.selectedIndex, 0);
    ASSERT_FALSE(converted.candidates.empty());
    EXPECT_EQ(converted.candidates.front(), "外して");
    EXPECT_NE(std::find(converted.candidates.begin(), converted.candidates.end(), "はずして"),
              converted.candidates.end());

    const SessionOutput committed = Enter();
    EXPECT_EQ(committed.committed, "外して");
    EXPECT_EQ(committed.preedit, "");
    EXPECT_FALSE(session_->showingCandidates());
    EXPECT_EQ(learning_.Count("はずして", "外して"), 1u);
    EXPECT_EQ(learning_.Count("はず", "はず"), 0u);
    EXPECT_EQ(learning_.Count("して", "して"), 0u);
}
