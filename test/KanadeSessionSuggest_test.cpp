// KanadeSession のサジェストのテスト。
// Linux 版と同じ
// include/Suggester.h の Suggester(学習 → 全文変換 → 辞書の前方一致(3文字から)で最大3件)を、
// KanadeSession が借りて、打っている途中の候補を SessionOutput.suggestions に返すことを確かめる。
// 一時 SKK 辞書と、リポジトリの test/data/mozc_mini(全文変換だけ)を使う
// (test/KanadeSession_test.cpp と同じ形)。個人用の辞書は、一時ファイルに書いて SetUserDictionaryPath する。
// 注意: test/data/mozc_mini は相対パス。リポジトリの根をカレントディレクトリにして実行する
// (test/KanadeSession_test.cpp と同じ。build.sh が ./build/test/runTests を根から呼ぶ)。

#include "../include/KanadeSession.h"
#include "../include/Suggester.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../include/ConversionEngine.h"
#include "../include/Dictionary.h"
#include "../include/LearningStore.h"
#include "../include/MozcData.h"
#include "../include/RomajiConverter.h"
#include "../include/SegmentedConverter.h"
#include "TempDir.h"

// KeyKind・InputMode はグローバル名前空間(include/KeyDispatch.h)。KanadeSession・KeyInput・
// SessionOutput は namespace kanade。Suggester・Suggestion はグローバル名前空間(include/Suggester.h)。
using kanade::KanadeSession;
using kanade::KeyInput;
using kanade::SessionOutput;

namespace {

const char* kMiniDir = "test/data/mozc_mini";

// デフォルトの一時辞書。ねこ → [猫, 寝子, ネコ]、いぬ → [犬, 戌, イヌ]。
const char* kDefaultSkk = "ねこ /猫/寝子/\nいぬ /犬/戌/\n";

class KanadeSessionSuggestTest : public ::testing::Test {
protected:
    // withMozc が真なら、test/data/mozc_mini を読んで、Suggester の全文変換を使えるようにする
    // (Suggester は Mozc のデータと辞書があれば、nbest=1 の変換器を自分で作る。src/Suggester.cpp)。
    // userDict が空でなければ、個人用の辞書を書いて SetUserDictionaryPath する。
    void Build(const std::string& skk = kDefaultSkk, bool withMozc = false,
               const std::string& userDict = "") {
        dir_.WriteFile("skk.txt", skk);
        dictionary_ = std::make_unique<Dictionary>(dir_.File("skk.txt"));
        if (!userDict.empty()) {
            dir_.WriteFile("user-dict.txt", userDict);
            dictionary_->SetUserDictionaryPath(dir_.File("user-dict.txt"));
        }
        if (withMozc) {
            std::string error;
            data_ = MozcData::Load(kMiniDir, &error);
            ASSERT_NE(data_, nullptr) << error;
        }
        engine_ = std::make_unique<ConversionEngine>(*dictionary_, &learning_, nullptr);
        converter_ = std::make_unique<SegmentedConverter>(*engine_, &learning_, nullptr, nullptr,
                                                          romaji_);
        suggester_ = std::make_unique<Suggester>(&learning_, dictionary_.get(),
                                                 withMozc ? data_.get() : nullptr, nullptr,
                                                 romaji_);
        session_ = std::make_unique<KanadeSession>(romaji_, *converter_, *dictionary_, &learning_,
                                                   dir_.File("learning.tsv"), suggester_.get());
    }

    void Learn(const std::string& reading, const std::string& surface, int count = 1) {
        for (int i = 0; i < count; ++i) {
            ASSERT_TRUE(learning_.Record(reading, surface)) << reading << " " << surface;
        }
    }

    SessionOutput Key(KeyKind kind, const std::string& text = "", int digit = -1,
                      bool keypad = false) {
        return session_->ProcessKey(KeyInput{kind, text, digit, keypad});
    }
    SessionOutput Backspace() { return Key(KeyKind::Backspace); }
    SessionOutput Left() { return Key(KeyKind::Left); }
    SessionOutput Space() { return Key(KeyKind::Space); }
    SessionOutput Enter() { return Key(KeyKind::Enter); }
    SessionOutput Escape() { return Key(KeyKind::Escape); }
    SessionOutput Down() { return Key(KeyKind::Down); }
    SessionOutput Digit(int d) { return Key(KeyKind::Digit, "", d, false); }
    SessionOutput TypeAscii(char c) { return Key(KeyKind::Letter, std::string(1, c)); }

    // かなの文字列を、UTF-8 の1文字ずつ(かな直接入力)で入れて、最後の結果を返す。
    SessionOutput TypeKana(const std::string& s) {
        SessionOutput out;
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
            out = Key(KeyKind::Letter, s.substr(i, len));
            i += len;
        }
        return out;
    }

    TempDir dir_;
    std::unique_ptr<Dictionary> dictionary_;
    LearningStore learning_;
    RomajiConverter romaji_;
    std::unique_ptr<MozcData> data_;
    std::unique_ptr<ConversionEngine> engine_;
    std::unique_ptr<SegmentedConverter> converter_;
    std::unique_ptr<Suggester> suggester_;
    std::unique_ptr<KanadeSession> session_;
};

}  // namespace

// ---------------------------------------------------------------------------
// 打つと、学習の記録の順に、サジェストが出る(最大3件)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, TypingProducesSuggestionsInLearningOrder) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("かんじ", "漢字", 3);
    Learn("かんがえ", "考え", 2);
    Learn("かんしゃ", "感謝", 1);
    const SessionOutput out = TypeKana("かん");
    EXPECT_TRUE(out.consumed);
    EXPECT_EQ(out.preedit, "かん");
    // 回数の多い順(漢字 → 考え → 感謝)。辞書の前方一致は3文字からなので、ここでは学習だけ。
    EXPECT_EQ(out.suggestions, (std::vector<std::string>{"漢字", "考え", "感謝"}));
}

// ---------------------------------------------------------------------------
// 個人用の辞書の候補(読み3文字から。Linux 版と同じ)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, TheUserDictionarySuggestsFromThreeCharacters) {
    ASSERT_NO_FATAL_FAILURE(Build(kDefaultSkk, /*withMozc=*/false, "かんり /管理テスト/\n"));
    // 3文字未満の「かん」では、辞書の候補は出ない(学習も無いので0件)。
    const SessionOutput shortOut = TypeKana("かん");
    EXPECT_TRUE(shortOut.suggestions.empty());
    // 3文字の「かんり」で、個人用の辞書の候補が出る。
    session_->Reset();  // 前の「かん」を残さない
    const SessionOutput out = TypeKana("かんり");
    EXPECT_EQ(out.suggestions, (std::vector<std::string>{"管理テスト"}));
}

// ---------------------------------------------------------------------------
// 全文変換(最小の Mozc データで。Suggester の nbest=1 の変換器)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, TheSentenceConverterProducesARealtimeSuggestion) {
    ASSERT_NO_FATAL_FAILURE(Build(kDefaultSkk, /*withMozc=*/true));
    // 「ほん」は2文字なので、辞書の前方一致は出ない。全文変換(1件)だけが出る。
    // test/data/mozc_mini の最良経路は「翻」(dictionary05 に cost 2000。test/SentenceAnalyze_test.cpp)。
    const SessionOutput out = TypeKana("ほん");
    EXPECT_EQ(out.suggestions, (std::vector<std::string>{"翻"}));
}

// ---------------------------------------------------------------------------
// 消すと作り直し、空にすると 0 件
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, BackspaceRebuildsAndDeletingToEmptyClears) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("かんじ", "漢字");
    TypeKana("かんじ");
    const SessionOutput one = Backspace();  // 「かん」
    EXPECT_EQ(one.preedit, "かん");
    EXPECT_EQ(one.suggestions, (std::vector<std::string>{"漢字"}));  // 前方一致で残る
    Backspace();  // 「か」
    // 最後の1文字を消した(DeleteBeforeCursor で Idle に戻る)時点で、帯は消える。
    const SessionOutput cleared = Backspace();  // 空
    EXPECT_TRUE(cleared.suggestions.empty());
    EXPECT_EQ(session_->mode(), InputMode::Idle);
    const SessionOutput empty = Backspace();  // 空のまま(Idle の Backspace は素通し)
    EXPECT_TRUE(empty.suggestions.empty());
}

// ---------------------------------------------------------------------------
// 候補が0件の読みでは、空
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, AReadingWithoutAnySourceReturnsEmpty) {
    ASSERT_NO_FATAL_FAILURE(Build());
    // 「ぬ」は辞書にも学習にも無く、全文変換も無い → 0件。
    const SessionOutput out = TypeKana("ぬ");
    EXPECT_EQ(out.preedit, "ぬ");
    EXPECT_TRUE(out.suggestions.empty());
    // 「ー」だけは、ひらがなを1文字も含まないので、問い合わせ自体を作らない(MakeSuggestQuery が false)。
    session_->Reset();
    const SessionOutput bar = TypeKana("ー");
    EXPECT_EQ(bar.preedit, "ー");
    EXPECT_TRUE(bar.suggestions.empty());
}

// ---------------------------------------------------------------------------
// カーソルを動かすと作り直す(かな直接入力では打ちかけが無く、候補は変わらない)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, CursorMovesRecomputeTheSuggestion) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("かんじ", "漢字");
    TypeKana("かんじ");
    const SessionOutput left = Left();
    EXPECT_EQ(left.preedit, "かんじ");
    EXPECT_EQ(left.suggestions, (std::vector<std::string>{"漢字"}));
}

// ---------------------------------------------------------------------------
// 変換中は出さない
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, ConvertingShowsNoSuggestion) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("ねこ", "猫");
    const SessionOutput composing = TypeKana("ねこ");
    EXPECT_EQ(composing.suggestions, (std::vector<std::string>{"猫"}));
    const SessionOutput converted = Space();
    EXPECT_TRUE(session_->showingCandidates());
    EXPECT_TRUE(converted.suggestions.empty());  // 変換中は空
    EXPECT_EQ(converted.preedit, "猫");  // 変換の候補(学習した 猫 が先頭)
}

// ---------------------------------------------------------------------------
// 変換を閉じた(Esc)あと、帯が戻る
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, ClosingTheConversionRestoresTheSuggestion) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("ねこ", "猫");
    TypeKana("ねこ");  // [猫]
    const SessionOutput converted = Space();
    EXPECT_TRUE(converted.suggestions.empty());  // 変換中は空
    const SessionOutput closed = Escape();  // CloseCandidates → 入力中に戻る
    EXPECT_FALSE(session_->showingCandidates());
    EXPECT_EQ(closed.preedit, "ねこ");
    EXPECT_EQ(closed.suggestions, (std::vector<std::string>{"猫"}));
}

// ---------------------------------------------------------------------------
// 候補が 0 件の変換(表示の字が確定する)でも、帯を出さない
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, AConversionWithNoCandidatesShowsNoSuggestion) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("ねこ", "猫");
    TypeKana("ー");  // 辞書・学習・全文変換に無い(1文字。ひらがなも無い)
    const SessionOutput converted = Space();  // 候補0件 → 表示の字を確定
    EXPECT_EQ(converted.committed, "ー");
    EXPECT_TRUE(converted.suggestions.empty());
    EXPECT_FALSE(session_->showingCandidates());
}

// ---------------------------------------------------------------------------
// 確定(Enter)のあと帯は空で、次の 1 打で新しい帯が出る
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, EnterCommitClearsTheSuggestionUntilTheNextKey) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("ねこ", "猫");
    TypeKana("ねこ");  // [猫]
    const SessionOutput committed = Enter();  // CommitHiragana(変換せず確定)
    EXPECT_EQ(committed.committed, "ねこ");
    EXPECT_TRUE(committed.suggestions.empty());
    EXPECT_EQ(session_->mode(), InputMode::Idle);
    const SessionOutput next = Key(KeyKind::Letter, "ね");  // 次の 1 打で新しい帯
    // Enter の確定で「ねこ」も学習されるので、2件になる。
    EXPECT_EQ(next.suggestions, (std::vector<std::string>{"ねこ", "猫"}));
}

// ---------------------------------------------------------------------------
// 入力なしの Space(全角空白の確定)でも、帯を出さない
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, FullWidthSpaceWithNoInputShowsNoSuggestion) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("ねこ", "猫");
    const SessionOutput space = Space();  // Idle の Space は全角空白を確定
    EXPECT_EQ(space.committed, "　");
    EXPECT_TRUE(space.suggestions.empty());
}

// ---------------------------------------------------------------------------
// 英字・数字を含む入力では、帯を出さない(MakeSuggestQuery が false)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, EnglishOrDigitInputShowsNoSuggestion) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("かんじ", "漢字");
    TypeKana("かん");  // [漢字] (前方一致)
    // 英字の文字(大文字)が混ざると、出さない。
    const SessionOutput english = TypeAscii('A');
    EXPECT_EQ(english.preedit, "かんA");
    EXPECT_TRUE(english.suggestions.empty());

    session_->Reset();
    TypeKana("かん");  // [漢字]
    // かなのモードの数字キー(全角数字)が混ざると、出さない。
    const SessionOutput digit = Digit(5);
    EXPECT_EQ(digit.preedit, "かん５");
    EXPECT_TRUE(digit.suggestions.empty());
}

// ---------------------------------------------------------------------------
// 秘匿の欄では出さず、確定しても記録しない
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, ASensitiveFieldShowsNothingAndLearnsNothing) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("かんじ", "漢字");
    session_->SetSensitive(true);
    const SessionOutput out = TypeKana("かんじ");
    EXPECT_TRUE(out.suggestions.empty());
    const SessionOutput commit = session_->CommitSuggestion(0);
    EXPECT_EQ(commit.committed, "");  // 何も確定しない
    EXPECT_EQ(learning_.Count("かんじ", "漢字"), 1u);  // Learn の1件だけ
}

// ---------------------------------------------------------------------------
// 素通しのキーでも、作り直しは呼ばれる(秘匿に変われば、帯は消える)
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, APassThroughKeyRebuildsAndClearsASensitiveField) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("かんじ", "漢字");
    TypeKana("かんじ");  // [漢字]
    session_->SetSensitive(true);
    // Composing の ↓ は素通し(PassThrough)。作り直しが呼ばれていれば、秘匿なので空になる。
    const SessionOutput out = Down();
    EXPECT_FALSE(out.consumed);
    EXPECT_TRUE(out.suggestions.empty());
}

// ---------------------------------------------------------------------------
// タップの確定(CommitSuggestion): 表記を確定し、(読み, 表記)を学習に記録・保存する
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, CommittingASuggestionCommitsAndLearns) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("かんじ", "漢字");
    TypeKana("かんじ");
    const SessionOutput out = session_->CommitSuggestion(0);
    EXPECT_TRUE(out.consumed);
    EXPECT_EQ(out.committed, "漢字");
    EXPECT_EQ(out.preedit, "");
    EXPECT_TRUE(out.suggestions.empty());
    EXPECT_EQ(learning_.Count("かんじ", "漢字"), 2u);  // Learn の1件 + CommitSuggestion の1件
    const std::string file = dir_.ReadFile("learning.tsv");
    EXPECT_NE(file.find("かんじ\t漢字"), std::string::npos) << file;
}

// ---------------------------------------------------------------------------
// タップの確定で、読みと表記が違う候補でも、候補の読み(Suggestion.reading)を記録する
// ---------------------------------------------------------------------------

// 全文変換の候補(読み「ほん」、表記「翻」)。CommitSuggestion が preedit でなく
// Suggestion.reading を記録することを確かめる。
TEST_F(KanadeSessionSuggestTest, CommittingARealtimeSuggestionRecordsItsReading) {
    ASSERT_NO_FATAL_FAILURE(Build(kDefaultSkk, /*withMozc=*/true));
    TypeKana("ほん");  // [翻] (全文変換。Suggestion.reading は key の「ほん」)
    const SessionOutput out = session_->CommitSuggestion(0);
    EXPECT_EQ(out.committed, "翻");
    EXPECT_EQ(out.preedit, "");
    EXPECT_EQ(learning_.Count("ほん", "翻"), 1u);
    const std::string file = dir_.ReadFile("learning.tsv");
    EXPECT_NE(file.find("ほん\t翻"), std::string::npos) << file;
}

// 個人用の辞書の候補(読み「かんり」、表記「管理テスト」)。同じく、読みを固定する。
TEST_F(KanadeSessionSuggestTest, CommittingAUserDictionarySuggestionRecordsItsReading) {
    ASSERT_NO_FATAL_FAILURE(Build(kDefaultSkk, /*withMozc=*/false, "かんり /管理テスト/\n"));
    TypeKana("かんり");  // [管理テスト]
    const SessionOutput out = session_->CommitSuggestion(0);
    EXPECT_EQ(out.committed, "管理テスト");
    EXPECT_EQ(learning_.Count("かんり", "管理テスト"), 1u);
    const std::string file = dir_.ReadFile("learning.tsv");
    EXPECT_NE(file.find("かんり\t管理テスト"), std::string::npos) << file;
}

// ---------------------------------------------------------------------------
// 候補がある状態で、範囲外の index を渡すと何もしない
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, AnOutOfRangeIndexDoesNothing) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("かんじ", "漢字");
    TypeKana("かんじ");  // [漢字] (1件)
    const SessionOutput out = session_->CommitSuggestion(3);  // 範囲外
    EXPECT_EQ(out.committed, "");
    EXPECT_EQ(out.preedit, "");
    EXPECT_TRUE(out.suggestions.empty());
    EXPECT_EQ(learning_.Count("かんじ", "漢字"), 1u);  // Learn の1件だけ(増えない)
}

// ---------------------------------------------------------------------------
// Reset でサジェストも消える
// ---------------------------------------------------------------------------

TEST_F(KanadeSessionSuggestTest, ResetClearsTheSuggestions) {
    ASSERT_NO_FATAL_FAILURE(Build());
    Learn("かんじ", "漢字");
    TypeKana("かんじ");
    session_->Reset();
    EXPECT_EQ(session_->mode(), InputMode::Idle);
    const SessionOutput commit = session_->CommitSuggestion(0);  // suggestions_ は空
    EXPECT_EQ(commit.committed, "");
    EXPECT_EQ(learning_.Count("かんじ", "漢字"), 1u);
}

// ---------------------------------------------------------------------------
// 本物の Mozc データでの通し(環境変数 KANADE_TEST_MOZC_DATA が無ければ GTEST_SKIP)
// ---------------------------------------------------------------------------

namespace {

const char* kRealDictionaryPath = "data/SKK-JISYO.L";

class KanadeSessionSuggestRealDataTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        const char* directory = std::getenv("KANADE_TEST_MOZC_DATA");
        if (directory == nullptr || directory[0] == '\0') {
            return;
        }
        std::string error;
        data_ = MozcData::Load(directory, &error);
        if (data_ == nullptr) {
            loadError_ = std::string("データを読み込めない: ") + directory + ": " + error;
            return;
        }
        dictionary_ = std::make_unique<Dictionary>(kRealDictionaryPath);
        engine_ = std::make_unique<ConversionEngine>(*dictionary_, &learning_, nullptr);
        converter_ = std::make_unique<SegmentedConverter>(*engine_, &learning_, nullptr, nullptr,
                                                          romaji_);
        suggester_ = std::make_unique<Suggester>(&learning_, dictionary_.get(), data_.get(), nullptr,
                                                 romaji_);
        // 学習ファイルは一時的なので、保存先は空(記録してもファイルには書かない)。
        session_ = std::make_unique<KanadeSession>(romaji_, *converter_, *dictionary_, &learning_, "",
                                                   suggester_.get());
    }

    static void TearDownTestSuite() {
        session_.reset();
        suggester_.reset();
        converter_.reset();
        engine_.reset();
        dictionary_.reset();
        data_.reset();
    }

    void SetUp() override {
        const char* directory = std::getenv("KANADE_TEST_MOZC_DATA");
        if (directory == nullptr || directory[0] == '\0') {
            GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
        }
        ASSERT_NE(data_, nullptr) << loadError_;
    }

    static SessionOutput TypeKana(const std::string& s) {
        SessionOutput out;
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
            out = session_->ProcessKey(KeyInput{KeyKind::Letter, s.substr(i, len), -1, false});
            i += len;
        }
        return out;
    }

    static std::unique_ptr<MozcData> data_;
    static std::string loadError_;
    static std::unique_ptr<Dictionary> dictionary_;
    static LearningStore learning_;
    static RomajiConverter romaji_;
    static std::unique_ptr<ConversionEngine> engine_;
    static std::unique_ptr<SegmentedConverter> converter_;
    static std::unique_ptr<Suggester> suggester_;
    static std::unique_ptr<KanadeSession> session_;
};

std::unique_ptr<MozcData> KanadeSessionSuggestRealDataTest::data_;
std::string KanadeSessionSuggestRealDataTest::loadError_;
std::unique_ptr<Dictionary> KanadeSessionSuggestRealDataTest::dictionary_;
LearningStore KanadeSessionSuggestRealDataTest::learning_;
RomajiConverter KanadeSessionSuggestRealDataTest::romaji_;
std::unique_ptr<ConversionEngine> KanadeSessionSuggestRealDataTest::engine_;
std::unique_ptr<SegmentedConverter> KanadeSessionSuggestRealDataTest::converter_;
std::unique_ptr<Suggester> KanadeSessionSuggestRealDataTest::suggester_;
std::unique_ptr<KanadeSession> KanadeSessionSuggestRealDataTest::session_;

}  // namespace

TEST_F(KanadeSessionSuggestRealDataTest, ACommonReadingHasSuggestions) {
    // 「かんじ」に、学習・全文変換・辞書のどれかで1件以上出る。
    const SessionOutput out = TypeKana("かんじ");
    EXPECT_EQ(out.preedit, "かんじ");
    EXPECT_FALSE(out.suggestions.empty());
}
