// End-to-end tests of Engine through fcitx5's testing frontend addon.
//
// The engine is not called directly: fcitx5 is started without a screen,
// keys are sent through the testfrontend addon, and the committed string is
// checked with pushCommitExpectation. See the design documents
// (ime-project-l3-test.md sections 3 and 7).

#include <gtest/gtest.h>

#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/signals.h>
#include <fcitx-utils/testing.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/globalconfig.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputmethodentry.h>
#include <fcitx/inputmethodgroup.h>
#include <fcitx/inputmethodmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx/text.h>

#include "testfrontend_public.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// mozc.bin(mmap 経路)の受け入れテストで、mozc.bin を組み立てるために使う(設計書 6.2)。
#include "../../include/MozcDataBin.h"

namespace {

// The repository's dictionary. The tests hand it to Engine through the
// KANADE_DICTIONARY environment variable, so the installed dictionary is
// never read.
constexpr const char *kRepositoryDictionaryPath =
    KANADE_REPOSITORY_DICTIONARY;

// Creates an empty, uniquely named directory under the system temporary
// directory. Returns an empty string on failure.
std::string MakeTemporaryDirectory() {
    std::string pattern =
        (std::filesystem::temp_directory_path() / "kanade_l3_XXXXXX")
            .string();
    char *created = mkdtemp(pattern.data());
    if (created == nullptr) {
        return std::string();
    }
    return created;
}

}  // namespace

// Common setup for every test: an empty learning directory, a fresh fcitx5
// Instance, and one input context using kanade.
class EngineTest : public ::testing::Test {
protected:
    void SetUp() override {
        // An empty temporary directory as XDG_DATA_HOME and HOME, so the
        // learning data starts empty and the real user data is never touched.
        temporaryDirectory_ = MakeTemporaryDirectory();
        ASSERT_FALSE(temporaryDirectory_.empty());
        ASSERT_EQ(setenv("XDG_DATA_HOME", temporaryDirectory_.c_str(), 1), 0);
        ASSERT_EQ(setenv("HOME", temporaryDirectory_.c_str(), 1), 0);

        std::string dictionaryPath = DictionaryPathForTest();
        if (!std::filesystem::exists(dictionaryPath)) {
            GTEST_SKIP() << "Dictionary not found: " << dictionaryPath;
        }
        ASSERT_EQ(setenv("KANADE_DICTIONARY", dictionaryPath.c_str(), 1),
                  0);

        // The sentence conversion data (Mozc) is off unless a fixture turns it
        // on in BeforeInstance: no test but EngineSentenceTest sees real data,
        // even when the variable is set in the shell that runs the tests.
        unsetenv("KANADE_MOZC_DATA");

        // A hook for files the engine reads when it starts (the user dictionary).
        BeforeInstance();

        // The addon directory is this build directory: the engine loaded here
        // is build/fcitx5/kanade.so, not the installed one.
        fcitx::setupTestingEnvironment(FCITX5_BINARY_DIR, {"."}, {"."});

        char arg0[] = "runEngineTests";
        char arg1[] = "--disable=all";
        char arg2[] = "--enable=testfrontend,kanade";
        char *argv[] = {arg0, arg1, arg2, nullptr};
        instance_ = std::make_unique<fcitx::Instance>(3, argv);
        instance_->addonManager().registerDefaultLoader(nullptr);
        instance_->initialize();

        // Make kanade the input method of the current group. A single
        // input method is enough: a new input context uses the first item.
        auto &inputMethodManager = instance_->inputMethodManager();
        ASSERT_NE(inputMethodManager.entry("kanade"), nullptr);

        fcitx::InputMethodGroup group(inputMethodManager.currentGroup().name());
        group.setDefaultLayout(
            inputMethodManager.currentGroup().defaultLayout());
        group.inputMethodList().emplace_back("kanade");
        group.setDefaultInputMethod("kanade");
        inputMethodManager.setGroup(std::move(group));

        testfrontend_ = instance_->addonManager().addon("testfrontend");
        ASSERT_NE(testfrontend_, nullptr);

        uuid_ = testfrontend_->call<fcitx::ITestFrontend::createInputContext>(
            "testapp");
        inputContext_ = instance_->inputContextManager().findByUUID(uuid_);
        ASSERT_NE(inputContext_, nullptr);
        ASSERT_EQ(instance_->inputMethod(inputContext_), "kanade");

        // Record every commit, so tests that expect no commit can check it.
        // The commit expectation below only checks commits that were expected.
        commitConnection_ =
            instance_->connect<fcitx::Instance::CommitFilter>(
                [this](fcitx::InputContext *, std::string &text) {
                    commits_.push_back(text);
                });
    }

    void TearDown() override {
        commitConnection_.disconnect();
        testfrontend_ = nullptr;
        inputContext_ = nullptr;
        instance_.reset();
        if (!temporaryDirectory_.empty()) {
            std::error_code error;
            std::filesystem::remove_all(temporaryDirectory_, error);
        }
        unsetenv("KANADE_DICTIONARY");
        unsetenv("KANADE_MOZC_DATA");
    }

    // The dictionary the engine reads in this test.
    virtual std::string DictionaryPathForTest() {
        return kRepositoryDictionaryPath;
    }

    // Called in SetUp before the fcitx5 Instance (and so the engine) is created.
    virtual void BeforeInstance() {}

    // Writes the user dictionary where the engine looks for it:
    // $XDG_DATA_HOME/kanade/user-dict.txt (the same folder as learning.tsv).
    // Used before the Instance is created (BeforeInstance) or later in a test.
    void WriteUserDictionary(const std::string &content) {
        const std::filesystem::path directory =
            std::filesystem::path(temporaryDirectory_) / "kanade";
        std::filesystem::create_directories(directory);
        std::ofstream out(directory / "user-dict.txt", std::ios::binary);
        out << content;
    }

    // Sends one key press. Returns whether the engine swallowed the key
    // (true means it did not reach the application).
    bool SendKey(const std::string &key) {
        return SendKey(fcitx::Key(key));
    }

    bool SendKey(const fcitx::Key &key) {
        return testfrontend_->call<fcitx::ITestFrontend::sendKeyEvent>(
            uuid_, key, false);
    }

    // Types "k a n j i", the reading used by every test in section 7.
    void TypeKanji() {
        for (const char *key : {"k", "a", "n", "j", "i"}) {
            EXPECT_TRUE(SendKey(key)) << key;
        }
    }

    // Types "s i d o u" ("しどう"). Used by the two paging tests (7.2 #5, #6):
    // "しどう" has exactly 12 dictionary candidates and no okurigana candidate.
    void TypeShidou() {
        for (const char *key : {"s", "i", "d", "o", "u"}) {
            EXPECT_TRUE(SendKey(key)) << key;
        }
    }

    // Types a romaji string one key at a time, e.g. "kakimasu".
    void TypeRomaji(const std::string &romaji) {
        for (char c : romaji) {
            EXPECT_TRUE(SendKey(std::string(1, c))) << c;
        }
    }

    void PushCommitExpectation(const std::string &text) {
        testfrontend_->call<fcitx::ITestFrontend::pushCommitExpectation>(text);
    }

    bool HasCandidates() const {
        return inputContext_->inputPanel().candidateList() != nullptr;
    }

    // 候補リストの全部(全ページ)の文字列。リストが無ければ空。
    std::vector<std::string> AllCandidateTexts() const {
        std::vector<std::string> texts;
        const auto list = inputContext_->inputPanel().candidateList();
        if (!list) {
            return texts;
        }
        const auto *bulk = list->toBulk();
        if (bulk == nullptr) {
            return texts;
        }
        for (int i = 0; i < bulk->totalSize(); ++i) {
            texts.push_back(bulk->candidateFromAll(i).text().toString());
        }
        return texts;
    }

    // 選択中の候補の、全体の添字(0 始まり)。リストが無ければ -1。1ページの件数には、よらない。
    int SelectedCandidateIndex() const {
        const auto list = inputContext_->inputPanel().candidateList();
        if (!list || list->toBulkCursor() == nullptr) {
            return -1;
        }
        return list->toBulkCursor()->globalCursorIndex();
    }

    // 選択中の候補の文字列。無ければ空文字列。
    std::string SelectedCandidateText() const {
        const int index = SelectedCandidateIndex();
        const std::vector<std::string> texts = AllCandidateTexts();
        if (index < 0 || index >= static_cast<int>(texts.size())) {
            return std::string();
        }
        return texts[index];
    }

    // 入力中の文字列(preedit)。Engine が、クライアント側(setClientPreedit)に載せたもの。
    // 何も入力していなければ、空文字列。
    std::string PreeditText() const {
        return inputContext_->inputPanel().clientPreedit().toString();
    }

    std::string LearningPath() const {
        return (std::filesystem::path(temporaryDirectory_) / "kanade" /
                "learning.tsv")
            .string();
    }

    // True when the learning file has a line for the reading. A missing file
    // counts as "no line".
    bool LearningFileHasReading(const std::string &reading) const {
        std::ifstream in(LearningPath());
        std::string line;
        while (std::getline(in, line)) {
            if (line.rfind(reading + "\t", 0) == 0) {
                return true;
            }
        }
        return false;
    }

    bool LearningFileHasLine(const std::string &expected) const {
        std::ifstream in(LearningPath());
        std::string line;
        while (std::getline(in, line)) {
            if (line == expected) {
                return true;
            }
        }
        return false;
    }

    std::string temporaryDirectory_;
    std::unique_ptr<fcitx::Instance> instance_;
    fcitx::AddonInstance *testfrontend_ = nullptr;
    fcitx::InputContext *inputContext_ = nullptr;
    fcitx::ICUUID uuid_;
    fcitx::Connection commitConnection_;
    std::vector<std::string> commits_;
};

// A fixture whose dictionary has one entry that the real dictionary does not
// have, to show that the engine reads the dictionary named by
// KANADE_DICTIONARY.
class EngineCustomDictionaryTest : public EngineTest {
protected:
    std::string DictionaryPathForTest() override {
        std::string path = (std::filesystem::path(temporaryDirectory_) /
                            "custom-dictionary.txt")
                               .string();
        std::ofstream out(path);
        out << "かんじ /テスト専用候補/\n";
        return path;
    }
};

// 1回目のテスト。そのまま残す。
TEST_F(EngineTest, CommitsKanjiForKanjiReading) {
    PushCommitExpectation("漢字");
    for (const char *key : {"k", "a", "n", "j", "i", "space", "Return"}) {
        testfrontend_->call<fcitx::ITestFrontend::keyEvent>(
            uuid_, fcitx::Key(key), false);
    }
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
}

// 7.2 #1: Space Space Return commits the second candidate.
TEST_F(EngineTest, SecondSpaceCommitsKanshi) {
    PushCommitExpectation("幹事");
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "幹事");
}

// 7.2 #2: Space Down Down Up Return moves back to the second candidate.
TEST_F(EngineTest, DownDownUpCommitsKanshi) {
    PushCommitExpectation("幹事");
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_TRUE(SendKey("Up"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "幹事");
}

// 7.2 #3: the digit selects the candidate without Return.
TEST_F(EngineTest, DigitTwoCommitsKanshi) {
    PushCommitExpectation("幹事");
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("2"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "幹事");
}

// 7.2 #4(2026-11-26 に書き直した。ime-project-edit.md 5-5・5-6): カタカナは最後の候補。`0` は、選択中の
// 候補を確定して(カタカナは学習しない)、全角の「０」を、新しい入力に入れる。
TEST_F(EngineTest, ZeroCommitsTheSelectedKatakanaWithLearningAndStartsAZero) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Up"));  // 先頭の前 = 最後の候補
    EXPECT_EQ(SelectedCandidateText(), "カンジ");
    EXPECT_TRUE(SendKey("0"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "カンジ");
    EXPECT_EQ(PreeditText(), "０");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("かんじ\tカンジ\t1"));
}

TEST_F(EngineTest, F7CommitsKatakanaDirectlyAndLearnsIt) {
    // 入力なしの F7 は素通し
    EXPECT_FALSE(SendKey("F7"));

    // 入力中の F7 で一発カタカナ確定＋学習
    TypeKanji();
    EXPECT_TRUE(SendKey("F7"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "カンジ");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("かんじ\tカンジ\t1"));

    // 学習後は変換の先頭が「カンジ」になる
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_EQ(SelectedCandidateText(), "カンジ");
    // 変換中でも F7 で即カタカナ確定
    EXPECT_TRUE(SendKey("F7"));
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[1], "カンジ");
    EXPECT_TRUE(LearningFileHasLine("かんじ\tカンジ\t2"));
}

// The two paging tests below (7.2 #5, #6) type "しどう", not "かんじ".
// 2026-11-21: with okurigana candidates, "かんじ" gets extra candidates and its
// second page no longer holds exactly three. "しどう" has exactly 12 dictionary
// candidates (指導 始動 市道 私道 士道 祠堂 四道 至道 斯道 師道 詩道 示導) and no
// okurigana candidate.
// 2026-11-26 (ime-project-edit.md 5-1, 5-5): a page holds nine, and the katakana
// is last, so the second page holds 師道 詩道 示導 シドウ.

// 7.2 #5: on the second page, 1 selects the first candidate there.
TEST_F(EngineTest, PageDownDigitOneCommitsFirstCandidateOfSecondPage) {
    PushCommitExpectation("師道");
    TypeShidou();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Page_Down"));
    EXPECT_TRUE(SendKey("1"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "師道");
}

// 7.2 #6(2026-11-26 に書き直した。ime-project-edit.md 5-6): 2ページ目は4件なので、5番は無い。
// ページに無い番号は、`0` と同じ: 選択中(2ページ目の先頭)を確定して、数字を、新しい入力に入れる。
TEST_F(EngineTest, PageDownDigitFiveBeyondThePageCommitsTheSelectionAndPutsTheDigit) {
    TypeShidou();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Page_Down"));
    EXPECT_EQ(SelectedCandidateText(), "師道");
    EXPECT_TRUE(SendKey("5"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "師道");
    EXPECT_EQ(PreeditText(), "５");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("しどう\t師道\t1"));
}

// 7.2 #7: Escape closes the candidates; Return commits the hiragana.
// 2026-11-27(サジェストの段。ime-project-suggest.md 3.7)に書き直した。前は、記録しないことを
// 確かめていた。変換を閉じたあとの Enter も、入力中の Enter なので、(読み, 同じ文字列)を記録する。
TEST_F(EngineTest, EscapeThenReturnCommitsHiraganaAndLearnsItAsItIs) {
    PushCommitExpectation("かんじ");
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ");
    EXPECT_TRUE(LearningFileHasLine("かんじ\tかんじ\t1"));
}

// 7.2 #8: the first Escape closes the candidates, the second clears the
// buffer, and Return then reaches the application.
TEST_F(EngineTest, TwoEscapesThenReturnCommitsNothingAndReturnPasses) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_FALSE(SendKey("Return"));
    EXPECT_TRUE(commits_.empty());
    EXPECT_FALSE(HasCandidates());
}

// 7.2 #9(2026-11-26 に書き直した。ime-project-edit.md 2-5): Backspace は、候補を閉じるだけで、文字は
// 消さない。Return で、ひらがなが確定する。
TEST_F(EngineTest, BackspaceOnlyClosesTheCandidatesAndReturnCommitsHiragana) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("BackSpace"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ");
}

// 7.2 #10: selecting 幹事 writes it to the learning file.
TEST_F(EngineTest, SelectionIsSavedToLearningFile) {
    PushCommitExpectation("幹事");
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "幹事");
    EXPECT_TRUE(LearningFileHasLine("かんじ\t幹事\t1"));
}

// 7.2 #11: with no input, Escape and Return both reach the application.
TEST_F(EngineTest, EscapeAndReturnInIdlePassThrough) {
    EXPECT_FALSE(SendKey("Escape"));
    EXPECT_FALSE(SendKey("Return"));
    EXPECT_TRUE(commits_.empty());
}

// 7.2 #12: after showing candidates, all navigation keys are swallowed and
// nothing is committed.
TEST_F(EngineTest, CandidateNavigationKeysAreSwallowedAndCommitNothing) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_TRUE(SendKey("Up"));
    EXPECT_TRUE(SendKey("Page_Down"));
    EXPECT_TRUE(SendKey("Page_Up"));
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(HasCandidates());
}

// 7.2 #13(2026-11-26 に書き直した。ime-project-edit.md 1-3): 候補表示中の英字は、選択中の候補を確定して、
// その英字から、新しい入力を始める(アプリへ生で渡らない)。
TEST_F(EngineTest, LetterWhileCandidatesShownCommitsTheSelectionAndStartsANewPreedit) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Down"));  // 幹事
    EXPECT_TRUE(SendKey("a"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "幹事");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "あ");
}

// ---------------------------------------------------------------------------
// Stage B (8.3): punctuation keys. The specification is
// ime-project-punct-nav.md sections 1, 2.2, 2.3 and 3.
//
// 2026-11-24 に書き直した(P1〜P8、P11、P12。P9 は変えない。P10 は `-` を外した): 句読点6キー
// (, . ? ! [ ])は、押しても確定せず、入力中の文字列(preedit)に入る(Mozc 式)。
// 仕様は ime-project-punct-nav.md 1.・2.2・10.2 と、ime-project-chars.md 3.17。
// ---------------------------------------------------------------------------

// 2026-11-24 に書き直した・足したテストは、確定した文字列を、commits_ で確かめる(PushCommitExpectation は、
// 使わない)。期待した確定が起きないと、PushCommitExpectation の期待が残ったまま終わって、プロセスが
// 異常終了(abort)し、同じ実行の、あとのテストが走らなくなるため。まだ実装していない動作のテストが
// 失敗するのが正しいので、失敗は、普通の失敗として出るようにした。

// P1: comma in the idle state is swallowed and goes into the preedit as "、". Nothing is committed
// until Return, which commits it once.
TEST_F(EngineTest, P1CommaGoesIntoThePreeditAndIsNotCommitted) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "、");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "、");
    EXPECT_EQ(PreeditText(), "");
}

// P2: period in the idle state goes into the preedit as "。".
TEST_F(EngineTest, P2PeriodGoesIntoThePreeditAndIsNotCommitted) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_period)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "。");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "。");
}

// P3: question goes into the preedit as "？" with and without Shift.
TEST_F(EngineTest, P3QuestionGoesIntoThePreeditWithAndWithoutShift) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_question)));
    EXPECT_EQ(PreeditText(), "？");
    EXPECT_TRUE(
        SendKey(fcitx::Key(FcitxKey_question, fcitx::KeyState::Shift)));
    EXPECT_EQ(PreeditText(), "？？");
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "？？");
}

// P4: exclamation goes into the preedit as "！" with and without Shift.
TEST_F(EngineTest, P4ExclamGoesIntoThePreeditWithAndWithoutShift) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_exclam)));
    EXPECT_EQ(PreeditText(), "！");
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_exclam, fcitx::KeyState::Shift)));
    EXPECT_EQ(PreeditText(), "！！");
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "！！");
}

// P5: "[" then "]" go into the preedit as "「」" and are committed together by Return.
TEST_F(EngineTest, P5BracketsGoIntoThePreeditAsCornerBrackets) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_bracketleft)));
    EXPECT_EQ(PreeditText(), "「");
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_bracketright)));
    EXPECT_EQ(PreeditText(), "「」");
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "「」");
}

// P6: while composing, comma is added after the hiragana. Nothing is committed.
TEST_F(EngineTest, P6CommaWhileComposingIsAddedAfterTheHiraganaAndNotCommitted) {
    TypeKanji();
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "かんじ、");
}

// P7: with candidates shown, comma commits the selected candidate (learned), and the comma starts a new
// preedit. It is not committed.
TEST_F(EngineTest, P7CommaWhileCandidatesCommitsKanjiAndTheCommaStartsAPreedit) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_TRUE(LearningFileHasLine("かんじ\t漢字\t1"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "、");
}

// P8: the second candidate with period commits "幹事", and the period starts a new preedit.
TEST_F(EngineTest, P8PeriodWhileCandidatesCommitsKanshiAndThePeriodStartsAPreedit) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_period)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "幹事");
    EXPECT_TRUE(LearningFileHasLine("かんじ\t幹事\t1"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "。");
}

// P9: Ctrl+comma reaches the application and commits nothing.
TEST_F(EngineTest, P9CtrlCommaPassesThrough) {
    EXPECT_FALSE(
        SendKey(fcitx::Key(FcitxKey_comma, fcitx::KeyState::Ctrl)));
    EXPECT_TRUE(commits_.empty());
}

// P10: 句読点以外の記号も、握られて、確定せず、入力中の文字列に入る(記号の段で書き直した。前の名前は
// P10NonPunctuationKeysPassThrough で、`/` と `<` の素通しを確かめていた)。
TEST_F(EngineTest, P10NonPunctuationSymbolsGoIntoThePreedit) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_slash)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_less)));
    EXPECT_EQ(PreeditText(), "・＜");
    EXPECT_TRUE(commits_.empty());
}

// P11: a comma and then a reading: the preedit goes on (nothing is committed in between).
TEST_F(EngineTest, P11TypingAfterCommaGoesOnInTheSamePreedit) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    TypeKanji();
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "、かんじ");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "、かんじ");
}

// P12: "かんじ、かんじ" is one preedit and is committed by one Return.
TEST_F(EngineTest, P12TypingAfterHiraganaCommaGoesOnInTheSamePreedit) {
    TypeKanji();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    TypeKanji();
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "かんじ、かんじ");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ、かんじ");
}

// ---------------------------------------------------------------------------
// 句読点6キー × 3状態(ime-project-chars.md 3.11 の6キーの分 21項目と、3.17 の表)。
// 6キーとも、3状態で同じ動作:
//   入力なし  : 握る。確定しない。入力中の文字列に、その文字が入る。
//   入力中    : 握る。確定しない。ひらがなのあとに、その文字が入る。
//   候補表示中: 握る。選択中の候補(全文節)を確定して(学習に記録する)、その文字が新しい入力の先頭に入る。
// ---------------------------------------------------------------------------

namespace {

struct PunctuationKey {
    const char *name;
    fcitx::KeySym sym;
    const char *text;  // 入力中の文字列に入る文字
};

const PunctuationKey kPunctuationKeys[] = {
    {"Comma", FcitxKey_comma, "、"},
    {"Period", FcitxKey_period, "。"},
    {"Question", FcitxKey_question, "？"},
    {"Exclam", FcitxKey_exclam, "！"},
    {"BracketLeft", FcitxKey_bracketleft, "「"},
    {"BracketRight", FcitxKey_bracketright, "」"},
};

std::string PunctuationKeyName(
    const ::testing::TestParamInfo<PunctuationKey> &info) {
    return info.param.name;
}

}  // namespace

class EnginePunctuationKeyTest
    : public EngineTest,
      public ::testing::WithParamInterface<PunctuationKey> {};

TEST_P(EnginePunctuationKeyTest, IdleSwallowsTheKeyAndPutsItInThePreedit) {
    const PunctuationKey &key = GetParam();
    EXPECT_TRUE(SendKey(fcitx::Key(key.sym)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), key.text);
}

TEST_P(EnginePunctuationKeyTest, ComposingSwallowsTheKeyAndAddsItAfterTheHiragana) {
    const PunctuationKey &key = GetParam();
    TypeKanji();
    EXPECT_TRUE(SendKey(fcitx::Key(key.sym)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), std::string("かんじ") + key.text);
}

TEST_P(EnginePunctuationKeyTest, CandidatesCommitTheSelectionAndTheKeyStartsANewPreedit) {
    const PunctuationKey &key = GetParam();
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(HasCandidates());
    EXPECT_TRUE(SendKey(fcitx::Key(key.sym)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_TRUE(LearningFileHasLine("かんじ\t漢字\t1"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), key.text);
}

INSTANTIATE_TEST_SUITE_P(SixKeys, EnginePunctuationKeyTest,
                         ::testing::ValuesIn(kPunctuationKeys),
                         PunctuationKeyName);

// `?` と `!` は、Shift 付きでも、入力なしで、入力中の文字列に入る(2項目)。
TEST_F(EngineTest, ShiftedQuestionAndExclamIdleGoIntoThePreedit) {
    EXPECT_TRUE(
        SendKey(fcitx::Key(FcitxKey_question, fcitx::KeyState::Shift)));
    EXPECT_EQ(PreeditText(), "？");
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_exclam, fcitx::KeyState::Shift)));
    EXPECT_EQ(PreeditText(), "！");
    EXPECT_TRUE(commits_.empty());
}

// 記号そのものは、学習に記録しない(確定しても、学習ファイルに記号の行が載らない)。
TEST_F(EngineTest, PunctuationItselfIsNotWrittenToTheLearningFile) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[1], "、");
    EXPECT_TRUE(LearningFileHasReading("かんじ"));
    EXPECT_FALSE(LearningFileHasReading("、"));
    std::ifstream in(LearningPath());
    std::string line;
    while (std::getline(in, line)) {
        EXPECT_EQ(line.find("、"), std::string::npos) << line;
    }
}

// ---------------------------------------------------------------------------
// ime-project-chars.md 3.17(句読点6キーの入力)の L3(Mozc のデータ無しで走る分)
// ---------------------------------------------------------------------------

// 入力中の Enter が、`kanji,` の「かんじ、」を、1回で確定する。確定したあとは、入力なしに戻る。
TEST_F(EngineTest, EnterCommitsTheHiraganaWithThePunctuationInOneCommit) {
    TypeKanji();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ、");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(SendKey("Return"));  // 入力なしに戻った: Return は、アプリへ届く
}

// 入力中の Backspace が、`kanji,` の `、` だけを消す。「かんじ」が残る。
TEST_F(EngineTest, BackspaceDeletesOnlyThePunctuation) {
    TypeKanji();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_EQ(PreeditText(), "かんじ、");
    EXPECT_TRUE(SendKey("BackSpace"));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
}

// 句読点の連続: `,,` は、「っ」にならず、「、、」になる。
TEST_F(EngineTest, TwoCommasMakeTwoIdeographicCommasAndNotASmallTsu) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_EQ(PreeditText(), "、、");
    EXPECT_TRUE(commits_.empty());
}

// 句読点だけで Space: 変換中に入る。確定されない。辞書に `、` の語は無い(SKK-JISYO.L に、読み `、` の行は
// 無い)ので、候補は `、` の1件。
TEST_F(EngineTest, SpaceAfterOnlyACommaStartsTheConversionWithOneCandidate) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(commits_.empty());
    ASSERT_TRUE(HasCandidates());
    const auto list = inputContext_->inputPanel().candidateList();
    ASSERT_EQ(list->size(), 1);
    EXPECT_EQ(list->candidate(0).text().toString(), "、");
}

// 続けて Enter で、`、` が1回確定して、入力なしに戻る。
TEST_F(EngineTest, ReturnAfterSpaceOnACommaCommitsItOnceAndGoesBackToIdle) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "、");
    EXPECT_FALSE(HasCandidates());
    EXPECT_FALSE(SendKey("Return"));
}

// E1(z + 記号): `z` `.` で、入力中の文字列が「…」になる。確定しない。
TEST_F(EngineTest, ZPeriodMakesAnEllipsisInThePreedit) {
    EXPECT_TRUE(SendKey("z"));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_period)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "…");
}

// E1: `z` `[` で、「『」になる。
TEST_F(EngineTest, ZBracketMakesAWhiteCornerBracketInThePreedit) {
    EXPECT_TRUE(SendKey("z"));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_bracketleft)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "『");
}

// ---------------------------------------------------------------------------
// ime-project-chars.md 3.9(長音)の L3(4項目)
// ---------------------------------------------------------------------------

// 入力なしの `-` が握られて、入力中の文字列が「ー」になる。
TEST_F(EngineTest, MinusWhileIdleIsSwallowedAndShownAsTheLongVowelMark) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_minus)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "ー");
}

// 入力中に `r` `a` `-` で「らー」。続けて `m` `e` `n` Return で、「らーめん」が確定される。
TEST_F(EngineTest, RaMinusMenIsCommittedAsRamen) {
    EXPECT_TRUE(SendKey("r"));
    EXPECT_TRUE(SendKey("a"));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_minus)));
    EXPECT_EQ(PreeditText(), "らー");
    EXPECT_TRUE(SendKey("m"));
    EXPECT_TRUE(SendKey("e"));
    EXPECT_TRUE(SendKey("n"));
    EXPECT_EQ(PreeditText(), "らーめん");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "らーめん");
}

// 候補表示中の `-` は、a〜z と同じ(2026-11-26 に書き直した。ime-project-edit.md 1-3。前は、握られなかった):
// 選択中の候補を確定して、「ー」から、新しい入力を始める。
TEST_F(EngineTest, MinusWhileCandidatesAreShownCommitsTheSelectionAndStartsALongVowelMark) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Down"));  // 幹事
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_minus)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "幹事");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "ー");
}

// 入力中の Ctrl+`-` は、握られない(アプリへ届く)。入力中の文字列は、変わらない。
TEST_F(EngineTest, CtrlMinusWhileComposingIsNotSwallowed) {
    TypeKanji();
    EXPECT_FALSE(SendKey(fcitx::Key(FcitxKey_minus, fcitx::KeyState::Ctrl)));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
}

// 句読点だけで Space(辞書に `「` → `『` がある設定): `[` Space Enter が、`「` を確定する。
// (今は、`[` が押した瞬間に確定して、Space と Enter は、アプリに届く。変える前の変換では、
// 先頭が `『` になり、打っていない文字が確定する不具合があった。)
class EngineBracketDictionaryTest : public EngineTest {
protected:
    std::string DictionaryPathForTest() override {
        std::string path = (std::filesystem::path(temporaryDirectory_) /
                            "bracket-dictionary.txt")
                               .string();
        std::ofstream out(path);
        out << "「 /『/\n";
        return path;
    }
};

TEST_F(EngineBracketDictionaryTest, BracketSpaceReturnCommitsTheBracketItself) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_bracketleft)));
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    const auto list = inputContext_->inputPanel().candidateList();
    ASSERT_EQ(list->size(), 2);
    EXPECT_EQ(list->candidate(0).text().toString(), "「");
    EXPECT_EQ(list->candidate(1).text().toString(), "『");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "「");
}

// 辞書のパス #1: the dictionary named by KANADE_DICTIONARY is the one
// the engine reads.
TEST_F(EngineCustomDictionaryTest, ReadsDictionaryNamedByEnvironment) {
    PushCommitExpectation("テスト専用候補");
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "テスト専用候補");
}

// ---------------------------------------------------------------------------
// Okurigana (design document section 4).
// ---------------------------------------------------------------------------

// O1: "k a k i m a s u", Space, Return commits "書きます" once and saves it
// to the learning file.
TEST_F(EngineTest, O1KakimasuCommitsAndLearns) {
    PushCommitExpectation("書きます");
    for (const char *key : {"k", "a", "k", "i", "m", "a", "s", "u"}) {
        EXPECT_TRUE(SendKey(key)) << key;
    }
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "書きます");
    EXPECT_TRUE(LearningFileHasLine("かきます\t書きます\t1"));
}

// O2: "k a k u", Space, 4 commits "書く" (4th candidate, after 核・格・各)
// and saves it to the learning file.
TEST_F(EngineTest, O2KakuDigitFourCommitsAndLearns) {
    PushCommitExpectation("書く");
    for (const char *key : {"k", "a", "k", "u"}) {
        EXPECT_TRUE(SendKey(key)) << key;
    }
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("4"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "書く");
    EXPECT_TRUE(LearningFileHasLine("かく\t書く\t1"));
}

// O3: "i k i m a s u", Space, Return commits "行きます".
TEST_F(EngineTest, O3IkimasuCommitsIkimasu) {
    PushCommitExpectation("行きます");
    for (const char *key : {"i", "k", "i", "m", "a", "s", "u"}) {
        EXPECT_TRUE(SendKey(key)) << key;
    }
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "行きます");
}

// ---------------------------------------------------------------------------
// Okurigana, as a user would type it (acceptance tests written by the design
// side, 2026-11-21). They replace the by-hand check on a real machine: each one
// types romaji, presses Space, and checks what is committed, with the real
// dictionary. Design: ime-project-okurigana.md.
//
// Candidate positions are those of the final list: the dictionary's first
// three, the natural okurigana candidates, the rest of the dictionary, the
// unnatural okurigana candidates; the katakana is last (since 2026-11-26,
// ime-project-edit.md 5-5; it was 10th before).
// ---------------------------------------------------------------------------

// よんだ: 読んだ is first. (よn = 読, 呼, 詠 ...)
TEST_F(EngineTest, OkuriganaYondaCommitsYonda) {
    PushCommitExpectation("読んだ");
    TypeRomaji("yonda");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "読んだ");
    EXPECT_TRUE(LearningFileHasLine("よんだ\t読んだ\t1"));
}

// あたらしい: 新しい is first, before the nonsense (辺らしい ...).
TEST_F(EngineTest, OkuriganaAtarashiiCommitsAtarashii) {
    PushCommitExpectation("新しい");
    TypeRomaji("atarasii");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "新しい");
}

// かんがえて: 考えて is first.
TEST_F(EngineTest, OkuriganaKangaeteCommitsKangaete) {
    PushCommitExpectation("考えて");
    TypeRomaji("kangaete");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "考えて");
}

// かちました (chi and shi): 勝ちました is first.
TEST_F(EngineTest, OkuriganaKachimashitaCommitsKachimashita) {
    PushCommitExpectation("勝ちました");
    TypeRomaji("kachimashita");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "勝ちました");
}

// かった (small tsu): the dictionary has 勝田 and 刈田, then 勝った, 買った.
// Digit 4 is 買った.
TEST_F(EngineTest, OkuriganaKattaDigitFourCommitsKatta) {
    PushCommitExpectation("買った");
    TypeRomaji("katta");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("4"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "買った");
}

// かんじ must keep its ordinary words on the first page. Regression of the
// design flaw found on 2026-11-21: nonsense candidates (兼んじ ...) used to
// fill the page and push 感じ off it. The list is 漢字 幹事 監事 観じ 感じ ...
TEST_F(EngineTest, OkuriganaKanjiKeepsKanjiOnTheFirstPage) {
    PushCommitExpectation("感じ");
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("5"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "感じ");
}

// 観じ (観ずる) is the one natural okurigana candidate of かんじ, 4th.
TEST_F(EngineTest, OkuriganaKanjiDigitFourCommitsKanji) {
    PushCommitExpectation("観じ");
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("4"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "観じ");
}

// Learning works for an okurigana candidate: pick 掛きます (2nd), and the next
// time かきます is typed, it is first.
TEST_F(EngineTest, OkuriganaLearnedCandidateComesFirstNextTime) {
    PushCommitExpectation("掛きます");
    PushCommitExpectation("掛きます");

    TypeRomaji("kakimasu");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_TRUE(SendKey("Return"));
    EXPECT_TRUE(LearningFileHasLine("かきます\t掛きます\t1"));

    TypeRomaji("kakimasu");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));

    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[0], "掛きます");
    EXPECT_EQ(commits_[1], "掛きます");
    EXPECT_TRUE(LearningFileHasLine("かきます\t掛きます\t2"));
}

// The katakana is the last candidate, after the okurigana candidates, and is
// not learned. 0 commits the selection and starts a new input with ０
// (2026-11-26, ime-project-edit.md 5-5, 5-6).
TEST_F(EngineTest, OkuriganaKatakanaIsLastAndZeroCommitsItWithLearning) {
    TypeRomaji("kakimasu");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Up"));  // 先頭の前 = 最後の候補
    EXPECT_EQ(SelectedCandidateText(), "カキマス");
    EXPECT_TRUE(SendKey("0"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "カキマス");
    EXPECT_EQ(PreeditText(), "０");
    EXPECT_TRUE(LearningFileHasLine("かきます\tカキマス\t1"));
}

// かく: the first page holds nine, and the second page starts with 描く.
// 核 格 各 書く 掛く 欠く 駆く 賭く 掻く | 描く ... (the katakana is last)
TEST_F(EngineTest, OkuriganaKakuSecondPageStartsWithEgaku) {
    PushCommitExpectation("描く");
    TypeRomaji("kaku");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Page_Down"));
    EXPECT_TRUE(SendKey("1"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "描く");
}

// A sentence is still not converted: only the katakana is offered.
TEST_F(EngineTest, OkuriganaSentenceIsStillNotConverted) {
    PushCommitExpectation("キョウハテンキガイイ");
    TypeRomaji("kyouhatenkigaii");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "キョウハテンキガイイ");
    EXPECT_TRUE(LearningFileHasLine("きょうはてんきがいい\tキョウハテンキガイイ\t1"));
}

// A word added to the dictionary at the user's request (2026-11-21):
// おっぱい /おっぱい/乳/お乳/. Space then Return commits the first candidate.
TEST_F(EngineTest, DictionaryHasOppai) {
    PushCommitExpectation("おっぱい");
    TypeRomaji("oppai");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱい");
    EXPECT_TRUE(LearningFileHasLine("おっぱい\tおっぱい\t1"));
}

// ---------------------------------------------------------------------------
// The user dictionary ($XDG_DATA_HOME/kanade/user-dict.txt), written by
// the design side on 2026-11-21. Design: ime-project-user-dict.md.
// "ぽこぺん" and "ぽこぱん" are not in the system dictionary.
// ---------------------------------------------------------------------------

// A fixture whose user dictionary exists before the engine starts.
class EngineUserDictionaryTest : public EngineTest {
protected:
    void BeforeInstance() override {
        WriteUserDictionary("ぽこぺん /個人辞書の言葉/\n");
    }
};

// Read when the engine starts.
TEST_F(EngineUserDictionaryTest, UserDictionaryWrittenBeforeStartIsUsed) {
    PushCommitExpectation("個人辞書の言葉");
    TypeRomaji("pokopen");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "個人辞書の言葉");
}

// The file is created after the engine started: no restart is needed.
// fcitx5 creates the engine at the first key, so the engine is made to start
// first (convert a word and cancel it), and only then is the file written.
TEST_F(EngineTest, UserDictionaryWrittenAfterStartIsUsedWithoutRestart) {
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_TRUE(SendKey("Escape"));
    ASSERT_TRUE(commits_.empty());

    WriteUserDictionary("ぽこぺん /個人辞書の言葉/\n");
    PushCommitExpectation("個人辞書の言葉");
    TypeRomaji("pokopen");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "個人辞書の言葉");
}

// A word added to the file later is used at the next conversion.
TEST_F(EngineTest, UserDictionaryWordAddedLaterIsUsed) {
    WriteUserDictionary("ぽこぺん /一つ目/\n");
    PushCommitExpectation("一つ目");
    TypeRomaji("pokopen");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));

    WriteUserDictionary("ぽこぺん /一つ目/\nぽこぱん /二つ目/\n");
    PushCommitExpectation("二つ目");
    TypeRomaji("pokopan");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));

    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[0], "一つ目");
    EXPECT_EQ(commits_[1], "二つ目");
}

// For a reading the system dictionary has, the user's candidate is first.
TEST_F(EngineTest, UserDictionaryCandidateComesFirstForASystemReading) {
    WriteUserDictionary("かんじ /個人漢字/\n");
    PushCommitExpectation("個人漢字");
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "個人漢字");
}

// ---------------------------------------------------------------------------
// 文の変換(1段目)。設計書 6.3。本物の Mozc のデータがあるときだけ走る。
// データの場所は、環境変数 KANADE_TEST_MOZC_DATA で渡す(アドオン本体が読む
// KANADE_MOZC_DATA とは別の名前。EngineTest::SetUp が KANADE_MOZC_DATA を消すので、
// ほかのテストには、本物のデータが入らない)。
// ---------------------------------------------------------------------------

class EngineSentenceTest : public EngineTest {
protected:
    static const char *TestDataDirectory() {
        const char *directory = std::getenv("KANADE_TEST_MOZC_DATA");
        return (directory != nullptr && directory[0] != '\0') ? directory
                                                              : nullptr;
    }

    void BeforeInstance() override {
        const char *directory = TestDataDirectory();
        if (directory != nullptr) {
            setenv("KANADE_MOZC_DATA", directory, 1);
        }
    }

    // The candidate texts of the current page of the candidate list.
    std::vector<std::string> CandidateTexts() const {
        std::vector<std::string> texts;
        const auto &list = inputContext_->inputPanel().candidateList();
        if (list == nullptr) {
            return texts;
        }
        for (int i = 0; i < list->size(); ++i) {
            texts.push_back(list->candidate(i).text().toString());
        }
        return texts;
    }
};

// 「おっぱいがすいたい」は、辞書に1語として載っていない。2段目では、Space で、文節に分かれる
// (「おっぱいが」「すいたい」)。→ で「すいたい」の文節へ動くと、その文節の候補に「吸いたい」が入る
// (先頭は「衰退」。2段目の設計書 2.2・9. 段2の3.)。1段目は、文全体の候補5件の中に
// 「おっぱいが吸いたい」があった。2段目で書き直した。
TEST_F(EngineSentenceTest, TheWantedSentenceIsAmongTheCandidates) {
    if (TestDataDirectory() == nullptr) {
        GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
    }
    TypeRomaji("oppaigasuitai");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_TRUE(SendKey("Right"));
    ASSERT_TRUE(HasCandidates());
    const std::vector<std::string> texts = CandidateTexts();
    EXPECT_NE(std::find(texts.begin(), texts.end(), "吸いたい"), texts.end());
}

// 「すいたい」の文節で「吸いたい」を数字キーで選ぶと、最後の文節なので、全文節が確定する。
// 学習は、文節ごと((文節の読み, 文節の表記))。1段目は、(読み全体, 候補全体)を学習した。
// 2段目で書き直した(2段目の設計書 2.5)。
TEST_F(EngineSentenceTest, ChoosingASentenceCandidateCommitsItAndIsLearned) {
    if (TestDataDirectory() == nullptr) {
        GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
    }
    TypeRomaji("oppaigasuitai");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Right"));
    const std::vector<std::string> texts = CandidateTexts();
    const auto found = std::find(texts.begin(), texts.end(), "吸いたい");
    ASSERT_NE(found, texts.end());
    const size_t index = static_cast<size_t>(found - texts.begin());
    ASSERT_LT(index, 9u);

    PushCommitExpectation("おっぱいが吸いたい");
    EXPECT_TRUE(SendKey(std::to_string(index + 1)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱいが吸いたい");
    EXPECT_TRUE(LearningFileHasLine("すいたい\t吸いたい\t1"));
    EXPECT_TRUE(LearningFileHasLine("おっぱいが\tおっぱいが\t1"));
    EXPECT_FALSE(LearningFileHasReading("おっぱいがすいたい"));
}

// ---------------------------------------------------------------------------
// 文の変換(2段目)の段2: 文節の表示・移動・選び直し・確定・学習。
// 設計書: ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-segment.md
// 「2.1〜2.5」「4.7〜4.9」「6.3」。本物の Mozc のデータ(14ファイル)があるときだけ走る。
//
// 期待値は、段0の関門(4.3)で、参照実装(tools/segment_reference.py)が出した切れ方と
// 既定の表記(test/data/segment_golden.tsv)と、設計担当が、1段目の実装(SegmentedConverter::Entries)で
// 出した候補の並びから、固定した:
//   おっぱいがすいたい → [おっぱいが][衰退]。「おっぱいが」の候補は7件
//     (おっぱいが・オッパイが・お乳が・乳が・おっぱい画・追っぱいが・オッパイガ[カタカナ])。
//   「すいたい」の候補は20件。0=衰退、1=錐体、4=吸いたい、9=透いたい、10=済いたい、19=スイタイ[カタカナ]。
//   (2026-11-26: カタカナは最後。ime-project-edit.md 5-5。1ページは9件。5-1)
//   わたしはほんをよむ → [私は][本を][読む]
//   かんじ(辞書に1語) → 1文節。26件。0=漢字、1=幹事、9=官寺、25=カンジ[カタカナ]
// ---------------------------------------------------------------------------

namespace {

// preedit の1部分。
struct PreeditPart {
    std::string text;
    bool highlighted;
    bool underlined;
};

}  // namespace

class EngineSegmentTest : public EngineSentenceTest {
protected:
    void SetUp() override {
        if (TestDataDirectory() == nullptr) {
            GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
        }
        EngineSentenceTest::SetUp();
    }

    static std::vector<PreeditPart> PartsOf(const fcitx::Text &text) {
        std::vector<PreeditPart> parts;
        for (size_t i = 0; i < text.size(); ++i) {
            const fcitx::TextFormatFlags format = text.formatAt(i);
            parts.push_back({text.stringAt(i),
                             format.test(fcitx::TextFormatFlag::HighLight),
                             format.test(fcitx::TextFormatFlag::Underline)});
        }
        return parts;
    }

    // 変換中の preedit。Engine が、クライアント側(setClientPreedit)と、パネル(setPreedit)に、
    // 同じものを載せる(2.4)。
    std::vector<PreeditPart> ClientPreedit() const {
        return PartsOf(inputContext_->inputPanel().clientPreedit());
    }
    std::vector<PreeditPart> PanelPreedit() const {
        return PartsOf(inputContext_->inputPanel().preedit());
    }

    std::vector<std::string> PreeditTexts() const {
        std::vector<std::string> texts;
        for (const PreeditPart &part : ClientPreedit()) {
            texts.push_back(part.text);
        }
        return texts;
    }

    // 強調されている部分の文字列。強調された部分が、ちょうど1つでなければ、空文字列。
    std::string HighlightedText() const {
        std::string text;
        int count = 0;
        for (const PreeditPart &part : ClientPreedit()) {
            if (part.highlighted) {
                text = part.text;
                ++count;
            }
        }
        return count == 1 ? text : std::string();
    }

    // フォーカス中(強調されている)部分の添字。強調が無ければ -1。1つより多ければ -2。
    int FocusedPartIndex() const {
        int focused = -1;
        const std::vector<PreeditPart> parts = ClientPreedit();
        for (size_t i = 0; i < parts.size(); ++i) {
            if (parts[i].highlighted) {
                focused = (focused == -1) ? static_cast<int>(i) : -2;
            }
        }
        return focused;
    }

    void TypeAndConvert(const std::string &romaji) {
        TypeRomaji(romaji);
        ASSERT_TRUE(SendKey("space"));
        ASSERT_TRUE(HasCandidates());
    }

    // 候補の「この表記」の全体の添字(最初の1つ)。無ければ -1。
    int IndexOfCandidate(const std::string &text) const {
        const std::vector<std::string> texts = AllCandidateTexts();
        const auto found = std::find(texts.begin(), texts.end(), text);
        return found == texts.end() ? -1 : static_cast<int>(found - texts.begin());
    }
};

// 2.4: Space で、文節に分かれて表示される。フォーカス中の文節(先頭)だけ強調(HighLight)。
// どの文節も下線(Underline)。クライアント側とパネルに、同じものが載る。
TEST_F(EngineSegmentTest, SpaceSplitsTheSentenceAndHighlightsTheFirstSegment) {
    TypeAndConvert("oppaigasuitai");
    const std::vector<PreeditPart> parts = ClientPreedit();
    ASSERT_EQ(parts.size(), 2u);
    EXPECT_EQ(parts[0].text, "おっぱいが");
    EXPECT_EQ(parts[1].text, "衰退");
    EXPECT_TRUE(parts[0].highlighted);
    EXPECT_FALSE(parts[1].highlighted);
    EXPECT_TRUE(parts[0].underlined);
    EXPECT_TRUE(parts[1].underlined);
    EXPECT_EQ(FocusedPartIndex(), 0);

    const std::vector<PreeditPart> panel = PanelPreedit();
    ASSERT_EQ(panel.size(), parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        EXPECT_EQ(panel[i].text, parts[i].text) << i;
        EXPECT_EQ(panel[i].highlighted, parts[i].highlighted) << i;
        EXPECT_EQ(panel[i].underlined, parts[i].underlined) << i;
    }
    // 何も確定していない。
    EXPECT_TRUE(commits_.empty());
}

// 2.2・2.3: 候補リストは、フォーカス中の文節のもの。先頭が選択されている。
TEST_F(EngineSegmentTest, TheCandidateListBelongsToTheFocusedSegment) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_EQ(AllCandidateTexts(),
              (std::vector<std::string>{"おっぱいが", "オッパイが", "お乳が", "乳が",
                                        "おっぱい画", "追っぱいが", "オッパイガ"}));
    EXPECT_EQ(SelectedCandidateIndex(), 0);

    EXPECT_TRUE(SendKey("Right"));
    const std::vector<std::string> texts = AllCandidateTexts();
    ASSERT_EQ(texts.size(), 20u);
    EXPECT_EQ(texts[0], "衰退");
    EXPECT_EQ(texts[1], "錐体");
    EXPECT_EQ(texts[4], "吸いたい");
    EXPECT_EQ(texts[9], "透いたい");
    EXPECT_EQ(texts[10], "済いたい");
    EXPECT_EQ(texts[19], "スイタイ");
    EXPECT_EQ(SelectedCandidateIndex(), 0);
}

// 2.3: ←→ でフォーカスが動く。端では、何も起きず、キーは握られる(回り込まない)。
TEST_F(EngineSegmentTest, LeftAndRightMoveTheFocusAndStopAtTheEnds) {
    TypeAndConvert("oppaigasuitai");
    ASSERT_EQ(FocusedPartIndex(), 0);

    EXPECT_TRUE(SendKey("Left"));  // 先頭で ←: 何もしない
    EXPECT_EQ(FocusedPartIndex(), 0);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "衰退"}));

    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(FocusedPartIndex(), 1);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "衰退"}));
    EXPECT_FALSE(ClientPreedit()[0].highlighted);
    EXPECT_TRUE(ClientPreedit()[1].highlighted);

    EXPECT_TRUE(SendKey("Right"));  // 最後の文節で →: 何もしない
    EXPECT_EQ(FocusedPartIndex(), 1);
    EXPECT_EQ(AllCandidateTexts().front(), "衰退");

    EXPECT_TRUE(SendKey("Left"));
    EXPECT_EQ(FocusedPartIndex(), 0);
    EXPECT_EQ(AllCandidateTexts().front(), "おっぱいが");
    EXPECT_TRUE(commits_.empty());
}

// 2.3・4.9: 文節ごとの選択は、フォーカスが離れても、戻ってきたときに保たれる(preedit も、候補リストの
// 選択位置も)。
TEST_F(EngineSegmentTest, EachSegmentKeepsItsOwnSelection) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("space"));  // 「おっぱいが」の次の候補
    EXPECT_EQ(SelectedCandidateIndex(), 1);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"オッパイが", "衰退"}));

    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_TRUE(SendKey("Down"));  // 「すいたい」の次の候補
    EXPECT_EQ(SelectedCandidateIndex(), 1);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"オッパイが", "錐体"}));

    EXPECT_TRUE(SendKey("Left"));
    EXPECT_EQ(SelectedCandidateIndex(), 1);
    EXPECT_EQ(AllCandidateTexts()[1], "オッパイが");
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"オッパイが", "錐体"}));

    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(SelectedCandidateIndex(), 1);
    EXPECT_EQ(AllCandidateTexts()[1], "錐体");
}

// 2.3: Space・↓・↑・PageDown・PageUp は、フォーカス中の文節だけに働く。ほかの文節の preedit は、
// 変わらない。選ぶたびに、フォーカス中の文節の preedit の表記が、選択中の候補になる。
TEST_F(EngineSegmentTest, SpaceArrowsAndPagesActOnlyOnTheFocusedSegment) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("Right"));

    EXPECT_TRUE(SendKey("space"));
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "錐体"}));
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_EQ(PreeditTexts()[1], AllCandidateTexts()[2]);
    EXPECT_TRUE(SendKey("Up"));
    EXPECT_TRUE(SendKey("Up"));
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "衰退"}));

    EXPECT_TRUE(SendKey("Page_Down"));  // 2ページ目の先頭 = 全体の添字9(1ページ9件)
    EXPECT_EQ(SelectedCandidateIndex(), 9);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "透いたい"}));
    EXPECT_TRUE(SendKey("Page_Up"));
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "衰退"}));
    EXPECT_EQ(FocusedPartIndex(), 1);
    EXPECT_TRUE(commits_.empty());
}

// 2.3: 末尾の候補の次は、先頭に回り込む(フォーカス中の文節の中で)。
TEST_F(EngineSegmentTest, DownWrapsAroundInsideTheFocusedSegment) {
    TypeAndConvert("oppaigasuitai");  // 「おっぱいが」: 7件
    for (int i = 0; i < 7; ++i) {
        EXPECT_TRUE(SendKey("Down"));
    }
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(PreeditTexts()[0], "おっぱいが");
    EXPECT_EQ(FocusedPartIndex(), 0);
}

// 2.4: preedit のカーソル位置は、フォーカス中の文節の先頭の、バイト位置。かな漢字交じりで、
// バイトと文字数が違う文で確かめる(「私は」「本を」「読む」。1文字 = 3バイト)。
// クライアント側とパネルの両方。
//
// 注意(確かめた。2026-11-23): `InputPanel::setClientPreedit`・`setPreedit` は、渡された Text の、隣り合う
// 同じ書式の部分を、1つにまとめる(`normalize()`)。このため、強調されていない文節が隣り合うと、
// 読み出した preedit では、1つの部分になる(「私は」「本を」「読む」で、先頭にフォーカスがあるとき、
// 読み出すと「私は」(強調)と「本を読む」)。文字列全体(`toString()`)と、強調されている部分と、
// カーソル位置は、まとまっても変わらない。このテストは、この3つで確かめる。
TEST_F(EngineSegmentTest, ThePreeditCursorIsTheByteOffsetOfTheFocusedSegment) {
    TypeAndConvert("watashihahonwoyomu");
    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().toString(), "私は本を読む");
    EXPECT_EQ(HighlightedText(), "私は");

    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().cursor(), 0);
    EXPECT_EQ(inputContext_->inputPanel().preedit().cursor(), 0);

    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(HighlightedText(), "本を");
    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().cursor(), 6);
    EXPECT_EQ(inputContext_->inputPanel().preedit().cursor(), 6);

    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(HighlightedText(), "読む");
    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().cursor(), 12);
    EXPECT_EQ(inputContext_->inputPanel().preedit().cursor(), 12);
    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().toString(), "私は本を読む");

    EXPECT_TRUE(SendKey("Left"));
    EXPECT_EQ(HighlightedText(), "本を");
    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().cursor(), 6);
}

// 2.4: 候補を選び直すと、その文節の表記のバイト数が変わるので、あとの文節のカーソル位置が変わる。
TEST_F(EngineSegmentTest, TheCursorFollowsTheSelectedSurfaceOfEarlierSegments) {
    TypeAndConvert("watashihahonwoyomu");
    EXPECT_TRUE(SendKey("space"));  // 「私は」の次の候補 = 「わたしは」(4文字・12バイト)
    ASSERT_EQ(PreeditTexts()[0], "わたしは");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().cursor(), 12);
    EXPECT_EQ(inputContext_->inputPanel().preedit().cursor(), 12);
}

// 2.5: Enter で、全文節を、いまの表記で、1回で確定する。確定のあと、変換中ではなくなる。
TEST_F(EngineSegmentTest, EnterCommitsAllSegmentsAtOnce) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Down"));  // 「すいたい」→「錐体」
    PushCommitExpectation("おっぱいが錐体");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱいが錐体");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(ClientPreedit().empty());
    // 確定のあとは、何も入力していない状態。Enter は、アプリへ渡る。
    EXPECT_FALSE(SendKey("Return"));
}

// 何も選ばずに Enter: 既定の表記(切れ方の最良の経路)で、全文節が確定する。
TEST_F(EngineSegmentTest, EnterWithoutChoosingCommitsTheDefaults) {
    TypeAndConvert("oppaigasuitai");
    PushCommitExpectation("おっぱいが衰退");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱいが衰退");
}

// 4.9: 候補リストの選択位置が、キーを通らずに動いた(マウスのホバーなど)とき、Enter は、リストの
// 選択位置を、session に合わせてから、確定する。ここでは、リストのカーソルを、直接1つ進める。
TEST_F(EngineSegmentTest, EnterUsesTheListSelectionThatWasMovedWithoutKeys) {
    TypeAndConvert("oppaigasuitai");
    {
        const auto list = inputContext_->inputPanel().candidateList();
        ASSERT_TRUE(list);
        auto *movable = list->toCursorMovable();
        ASSERT_NE(movable, nullptr);
        movable->nextCandidate();  // 「おっぱいが」の2番目 = 「オッパイが」
    }
    PushCommitExpectation("オッパイが衰退");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "オッパイが衰退");
}

// 同じく、句読点で確定するとき。(2026-11-24: 句読点は、確定せず、新しい入力の先頭に入る。)
TEST_F(EngineSegmentTest, PunctuationUsesTheListSelectionThatWasMovedWithoutKeys) {
    TypeAndConvert("oppaigasuitai");
    {
        const auto list = inputContext_->inputPanel().candidateList();
        ASSERT_TRUE(list);
        auto *movable = list->toCursorMovable();
        ASSERT_NE(movable, nullptr);
        movable->nextCandidate();
    }
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_period)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "オッパイが衰退");
    // 2026-11-24 に書き直した: 句読点は、確定せず、新しい入力の先頭に入る。
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "。");
}

// 2.3: 数字キーは、フォーカス中の文節の、いまのページの N 番目を選ぶ。最後の文節でなければ、
// 次の文節へフォーカスが進む(確定しない)。最後の文節なら、全文節を確定する。
TEST_F(EngineSegmentTest, ADigitSelectsAndMovesOnAndTheLastSegmentCommits) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("2"));  // 「おっぱいが」→「オッパイが」。次の文節へ
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(FocusedPartIndex(), 1);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"オッパイが", "衰退"}));
    EXPECT_EQ(AllCandidateTexts().front(), "衰退");

    PushCommitExpectation("オッパイが吸いたい");
    EXPECT_TRUE(SendKey("5"));  // 「すいたい」の5番目 = 「吸いたい」。最後の文節なので確定
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "オッパイが吸いたい");
    EXPECT_FALSE(HasCandidates());
}

// 2026-11-26 に書き直した(ime-project-edit.md 5-6)。「おっぱいが」は7件なので、8番は無い。ページに無い番号は、
// `0` と同じ: 全部の文節をまとめて確定して(学習する)、数字を、新しい入力に入れる。
TEST_F(EngineSegmentTest, ADigitWithoutThatNumberCommitsAllSegmentsAndStartsTheDigit) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("8"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱいが衰退");
    EXPECT_EQ(PreeditText(), "８");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("おっぱいが\tおっぱいが\t1"));
    EXPECT_TRUE(LearningFileHasLine("すいたい\t衰退\t1"));
}

// 4.9: マウスで候補を選ぶ(候補の select)は、数字キーと同じ。最後の文節でなければ、次の文節へ進む。
TEST_F(EngineSegmentTest, ClickingACandidateActsLikeADigit) {
    TypeAndConvert("oppaigasuitai");
    {
        const auto list = inputContext_->inputPanel().candidateList();
        ASSERT_TRUE(list);
        list->candidate(1).select(inputContext_);  // 「オッパイが」
    }
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(FocusedPartIndex(), 1);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"オッパイが", "衰退"}));

    PushCommitExpectation("オッパイが吸いたい");
    {
        const auto list = inputContext_->inputPanel().candidateList();
        ASSERT_TRUE(list);
        list->candidate(4).select(inputContext_);  // 「吸いたい」。最後の文節なので確定
    }
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "オッパイが吸いたい");
}

// 2.5: 確定は、文節ごとに学習する((文節の読み, 文節の表記))。読み全体は、記録しない。
// 既定のまま選ばなかった文節も、記録する。
TEST_F(EngineSegmentTest, CommitLearnsEachSegment) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("Right"));
    for (int i = 0; i < 4; ++i) {
        EXPECT_TRUE(SendKey("Down"));  // 「吸いたい」(4番目)まで
    }
    ASSERT_EQ(PreeditTexts()[1], "吸いたい");
    PushCommitExpectation("おっぱいが吸いたい");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_TRUE(LearningFileHasLine("おっぱいが\tおっぱいが\t1"));
    EXPECT_TRUE(LearningFileHasLine("すいたい\t吸いたい\t1"));
    EXPECT_FALSE(LearningFileHasReading("おっぱいがすいたい"));
}

// 2.5: 見ただけ(Space・矢印)・Esc で取り消した文節は、学習しない。
TEST_F(EngineSegmentTest, NothingIsLearnedUntilTheConversionIsCommitted) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_TRUE(SendKey("Left"));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_FALSE(LearningFileHasReading("おっぱいが"));
    EXPECT_FALSE(LearningFileHasReading("すいたい"));
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_FALSE(LearningFileHasReading("おっぱいが"));
    EXPECT_FALSE(LearningFileHasReading("すいたい"));
}

// 2.5: カタカナの候補(学習しない)を選んだ文節は、記録しない。ほかの文節は、記録する。
// (2026-11-26: カタカナは最後の候補。`0` は、選択中を確定して「０」を入力に入れる。edit 5-5・5-6)
TEST_F(EngineSegmentTest, AKatakanaChoiceIsLearned) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Up"));  // 先頭の前 = 最後の候補
    EXPECT_EQ(SelectedCandidateText(), "スイタイ");
    EXPECT_TRUE(SendKey("0"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱいがスイタイ");
    EXPECT_EQ(PreeditText(), "０");
    EXPECT_TRUE(LearningFileHasLine("おっぱいが\tおっぱいが\t1"));
    EXPECT_TRUE(LearningFileHasLine("すいたい\tスイタイ\t1"));
}

// 2.5: 一度選ぶと、次に同じ文を打つとき、その文節の既定の表記が、選んだものになる(切れ方が同じなら)。
TEST_F(EngineSegmentTest, TheLearnedSurfaceIsTheDefaultNextTime) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("Right"));
    for (int i = 0; i < 4; ++i) {
        EXPECT_TRUE(SendKey("Down"));
    }
    PushCommitExpectation("おっぱいが吸いたい");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);

    TypeAndConvert("oppaigasuitai");
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "吸いたい"}));
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(AllCandidateTexts().front(), "吸いたい");
    EXPECT_EQ(SelectedCandidateIndex(), 0);
}

// 2.3: Esc で、変換を取り消して、ひらがなの入力中に戻る(buffer は残る)。もう一度 Esc で、全部消える。
TEST_F(EngineSegmentTest, EscapeReturnsToHiraganaAndASecondEscapeClears) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_TRUE(SendKey("Escape"));
    // 2026-11-27 に書き直した(ime-project-suggest.md 3.1): 変換を閉じると、サジェストの窓(何も選んで
    // いない一覧)が出る。
    {
        const auto list = inputContext_->inputPanel().candidateList();
        ASSERT_NE(list, nullptr);
        EXPECT_LT(list->cursorIndex(), 0);
        ASSERT_EQ(list->size(), 1);
        EXPECT_EQ(list->candidate(0).text().toString(), "おっぱいが衰退");
    }
    const std::vector<PreeditPart> parts = ClientPreedit();
    ASSERT_EQ(parts.size(), 1u);
    EXPECT_EQ(parts[0].text, "おっぱいがすいたい");
    EXPECT_TRUE(parts[0].underlined);
    EXPECT_FALSE(parts[0].highlighted);
    EXPECT_TRUE(commits_.empty());

    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_TRUE(ClientPreedit().empty());
    EXPECT_FALSE(HasCandidates());
    EXPECT_FALSE(SendKey("Return"));  // 何も入力していない: Enter は、アプリへ渡る
    EXPECT_TRUE(commits_.empty());
}

// Esc のあと、Enter で、ひらがなが確定する(文節ごとの表記ではない)。学習しない。
TEST_F(EngineSegmentTest, EscapeThenEnterCommitsTheHiragana) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_TRUE(SendKey("Escape"));
    PushCommitExpectation("おっぱいがすいたい");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱいがすいたい");
    EXPECT_FALSE(LearningFileHasReading("すいたい"));
}

// 2.3: Esc のあと、もう一度 Space で、変換し直せる(最初の状態に戻る。選択は引き継がない)。
TEST_F(EngineSegmentTest, SpaceAfterEscapeConvertsAgainFromTheStart) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(HasCandidates());
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "衰退"}));
    EXPECT_EQ(FocusedPartIndex(), 0);
}

// 2026-11-26 に書き直した(ime-project-edit.md 2-5): Backspace は、変換を閉じるだけで、文字は消さない。
// 2026-11-27 に書き直した(ime-project-suggest.md 3.1): 閉じたあとは、サジェストの窓が出る。
TEST_F(EngineSegmentTest, BackspaceOnlyClosesTheConversion) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("BackSpace"));
    {
        const auto list = inputContext_->inputPanel().candidateList();
        ASSERT_NE(list, nullptr);
        EXPECT_LT(list->cursorIndex(), 0);
        ASSERT_EQ(list->size(), 1);
        EXPECT_EQ(list->candidate(0).text().toString(), "おっぱいが衰退");
    }
    const std::vector<PreeditPart> parts = ClientPreedit();
    ASSERT_EQ(parts.size(), 1u);
    EXPECT_EQ(parts[0].text, "おっぱいがすいたい");
    EXPECT_FALSE(parts[0].highlighted);
    EXPECT_TRUE(commits_.empty());
}

// 2.3(2026-11-24 に書き直した。ime-project-punct-nav.md 2.2): 句読点は、全文節を確定して(学習に記録する)、
// その文字は、確定せず、新しい入力の先頭に入る。
TEST_F(EngineSegmentTest, PunctuationCommitsAllSegmentsAndTheCharacterStartsANewPreedit) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱいが衰退");
    EXPECT_TRUE(LearningFileHasLine("すいたい\t衰退\t1"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "、");
}

// ime-project-chars.md 3.17(L3、本物のデータがあるとき): `kyouha,ame` と打って Space を押すと、`、` が
// 独立の文節になる。期待値は、本物の C++ とデータで測った(2026-11-24):
// 「今日は」「、」「雨」(Mozc の語だけでも、SKK の辞書を足しても、同じ)。先頭の文節が強調されているので、
// 後ろの2つは、書式が同じで、1部分にまとまって見える。→ で、`、` にフォーカスを動かして確かめる。
TEST_F(EngineSegmentTest, ACommaBetweenTwoReadingsIsASegmentOfItsOwn) {
    TypeAndConvert("kyouha,ame");
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(HighlightedText(), "今日は");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"今日は", "、", "雨"}));
    EXPECT_EQ(HighlightedText(), "、");
    EXPECT_EQ(AllCandidateTexts(), (std::vector<std::string>{"、"}));
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(HighlightedText(), "雨");
}

// 句読点だけで Space: `,,` は、句読点1つずつの2文節になる(本物のデータがあるとき。実測: 2文節)。
TEST_F(EngineSegmentTest, TwoCommasMakeTwoSegments) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_EQ(PreeditText(), "、、");
    ASSERT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"、", "、"}));
    EXPECT_EQ(HighlightedText(), "、");
}

// 句読点だけの文節を含む変換を確定しても、学習ファイルに、句読点の行が載らない(ほかの文節は、載る)。
TEST_F(EngineSegmentTest, ASegmentOfOnlyPunctuationIsNotLearned) {
    TypeAndConvert("kyouha,ame");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "今日は、雨");
    EXPECT_TRUE(LearningFileHasLine("きょうは\t今日は\t1"));
    EXPECT_TRUE(LearningFileHasLine("あめ\t雨\t1"));
    EXPECT_FALSE(LearningFileHasReading("、"));
    std::ifstream in(LearningPath());
    std::string line;
    while (std::getline(in, line)) {
        EXPECT_EQ(line.find("、"), std::string::npos) << line;
    }
}

// 2.3・4.7: 変換中の ←→ は、握られる(アプリに届かない)。入力中(Space の前)も握る(2026-11-26 に
// 書き直した。ime-project-edit.md 3-2)。何も入力していないときは、素通し。
TEST_F(EngineSegmentTest, LeftAndRightAreSwallowedWhileComposingAndWhileConverting) {
    EXPECT_FALSE(SendKey("Left"));   // 何も入力していない
    EXPECT_FALSE(SendKey("Right"));
    TypeRomaji("oppaigasuitai");
    EXPECT_TRUE(SendKey("Left"));    // ひらがなの入力中: カーソルを動かす
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(PreeditText(), "おっぱいがすいたい");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Right"));   // 変換中
    EXPECT_TRUE(SendKey("Left"));
}

// 4.7: 段2では、変換中の Shift+←→(段3の伸縮のキー)は、握られない(素通し)。無印の ←→ の判定に
// 取られないことの確認。(段3の凍結のとき、設計担当が、このテストを「握られる」に作り直す。)
TEST_F(EngineSegmentTest, ShiftLeftAndRightAreNotSwallowedInStage2) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_FALSE(SendKey("Shift+Left"));
    EXPECT_FALSE(SendKey("Shift+Right"));
    // フォーカスは動いていない。
    EXPECT_EQ(FocusedPartIndex(), 0);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "衰退"}));
}

// 2.1・2.2: 読み全体が辞書に1語として載っている「かんじ」は、1文節。1段目と同じに動く
// (数字で即確定、Enter で確定、カタカナは最後。2026-11-26: edit 5-5)。変換中の preedit は、選択中の表記になる(2.4)。
TEST_F(EngineSegmentTest, AWordInTheDictionaryIsOneSegment) {
    TypeAndConvert("kanji");
    const std::vector<PreeditPart> parts = ClientPreedit();
    ASSERT_EQ(parts.size(), 1u);
    EXPECT_EQ(parts[0].text, "漢字");  // ひらがなではなく、選択中の表記
    EXPECT_TRUE(parts[0].highlighted);
    EXPECT_TRUE(parts[0].underlined);
    const std::vector<std::string> texts = AllCandidateTexts();
    ASSERT_EQ(texts.size(), 26u);
    EXPECT_EQ(texts[0], "漢字");
    EXPECT_EQ(texts[1], "幹事");
    EXPECT_EQ(texts[9], "官寺");
    EXPECT_EQ(texts[25], "カンジ");

    EXPECT_TRUE(SendKey("Down"));
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"幹事"}));
    EXPECT_TRUE(SendKey("Right"));  // 文節が1つ: 動かない。キーは握る
    EXPECT_TRUE(SendKey("Left"));
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"幹事"}));

    PushCommitExpectation("漢字");
    EXPECT_TRUE(SendKey("1"));  // 最後の(唯一の)文節: 即確定
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_TRUE(LearningFileHasLine("かんじ\t漢字\t1"));
}

// 「はずして」は、文の変換の最良経路だけを見ると はず|して に切れるが、上位の経路に
// 1文節の 外し+て がある。分割はその1文節を使い、候補は 外して が先頭。学習は
// (はずして, 外して) で、分かれた文節としては記録しない。
TEST_F(EngineSegmentTest, HatsushiteIsOneSegmentAndGaishiteIsTheDefault) {
    TypeAndConvert("hazushite");
    const std::vector<PreeditPart> parts = ClientPreedit();
    ASSERT_EQ(parts.size(), 1u);
    EXPECT_EQ(parts[0].text, "外して");
    EXPECT_TRUE(parts[0].highlighted);
    EXPECT_TRUE(parts[0].underlined);
    const std::vector<PreeditPart> panel = PanelPreedit();
    ASSERT_EQ(panel.size(), parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        EXPECT_EQ(panel[i].text, parts[i].text) << i;
        EXPECT_EQ(panel[i].highlighted, parts[i].highlighted) << i;
        EXPECT_EQ(panel[i].underlined, parts[i].underlined) << i;
    }
    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().cursor(), 0);
    EXPECT_EQ(inputContext_->inputPanel().preedit().cursor(), 0);
    EXPECT_EQ(SelectedCandidateText(), "外して");
    const std::vector<std::string> texts = AllCandidateTexts();
    ASSERT_FALSE(texts.empty());
    EXPECT_EQ(texts.front(), "外して");
    EXPECT_NE(std::find(texts.begin(), texts.end(), "はずして"), texts.end());

    // 1文節なので、←→ は握られるだけで、文節を移動しない。preedit のカーソルも動かない。
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Left"));
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"外して"}));
    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().cursor(), 0);
    EXPECT_EQ(inputContext_->inputPanel().preedit().cursor(), 0);

    PushCommitExpectation("外して");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "外して");
    EXPECT_TRUE(LearningFileHasLine("はずして\t外して\t1"));
    EXPECT_FALSE(LearningFileHasReading("はず"));
    EXPECT_FALSE(LearningFileHasReading("して"));
}

// この読みを1文節にした状態で、数字キー `1` が既定の候補をその場で確定する。
TEST_F(EngineSegmentTest, HatsushiteDigitOneCommitsTheDefaultImmediately) {
    TypeAndConvert("hazushite");
    EXPECT_EQ(SelectedCandidateText(), "外して");
    EXPECT_TRUE(SendKey("1"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "外して");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("はずして\t外して\t1"));
    EXPECT_FALSE(LearningFileHasReading("はず"));
    EXPECT_FALSE(LearningFileHasReading("して"));
}

// 別の候補を数字キーで選んで確定しても、1文節のまま (はずして, 選んだ表記) として学習する。
TEST_F(EngineSegmentTest, HatsushiteChoosingAnotherCandidateLearnsTheWholeSegment) {
    TypeAndConvert("hazushite");
    const int index = IndexOfCandidate("はずして");
    ASSERT_GT(index, 0);  // 先頭は 外して。はずして は別の候補。
    ASSERT_LT(index, 9);  // 1ページ目の数字キーで選べる。
    EXPECT_TRUE(SendKey(std::to_string(index + 1)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "はずして");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("はずして\tはずして\t1"));
    EXPECT_FALSE(LearningFileHasReading("はず"));
    EXPECT_FALSE(LearningFileHasReading("して"));
}

TEST_F(EngineSegmentTest, TheKatakanaOfAWordIsLastAndLearned) {
    TypeAndConvert("kanji");
    EXPECT_TRUE(SendKey("Up"));  // 先頭の前 = 最後の候補
    EXPECT_EQ(SelectedCandidateText(), "カンジ");
    EXPECT_TRUE(SendKey("0"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "カンジ");
    EXPECT_EQ(PreeditText(), "０");
    EXPECT_TRUE(LearningFileHasLine("かんじ\tカンジ\t1"));
}

// 2.1: ひらがな以外を含む・短すぎる・辞書に載っている読みは、文節に分けない(1文節)。
TEST_F(EngineSegmentTest, ReadingsThatAreNotSentencesAreOneSegment) {
    TypeAndConvert("a");
    EXPECT_EQ(ClientPreedit().size(), 1u);
}

// 1文節の変換の、確定した文字列は、選択中の表記になる(送り仮名の変換でも、同じ)。
TEST_F(EngineSegmentTest, AnOkuriganaWordIsOneSegmentAndTheSelectionIsShownInThePreedit) {
    TypeAndConvert("kakimasu");
    const std::vector<PreeditPart> parts = ClientPreedit();
    ASSERT_EQ(parts.size(), 1u);
    EXPECT_NE(parts[0].text, "かきます");  // 選択中の表記(ひらがなのままではない)
    EXPECT_EQ(parts[0].text, AllCandidateTexts().front());
    EXPECT_TRUE(parts[0].highlighted);
}

// ---------------------------------------------------------------------------
// 2つの .def が無いとき(2.1 の3.、6.3): 文節に分けない。候補一覧は1段目と同じ。
// 12ファイルだけを、シンボリックリンクで集めた一時ディレクトリを、データの置き場所にする。
// ---------------------------------------------------------------------------

class EngineSegmentWithoutDefsTest : public EngineSegmentTest {
protected:
    void BeforeInstance() override {
        const std::filesystem::path source(TestDataDirectory());
        const std::filesystem::path linked =
            std::filesystem::path(temporaryDirectory_) / "mozc_without_defs";
        std::filesystem::create_directories(linked);
        for (const auto &entry : std::filesystem::directory_iterator(source)) {
            const std::string name = entry.path().filename().string();
            if (name == "boundary.def" || name == "segmenter.def") {
                continue;
            }
            std::filesystem::create_symlink(entry.path(), linked / name);
        }
        setenv("KANADE_MOZC_DATA", linked.c_str(), 1);
    }
};

TEST_F(EngineSegmentWithoutDefsTest, TheSentenceIsNotSplitAndTheCandidatesAreThoseOfStageOne) {
    TypeAndConvert("oppaigasuitai");
    const std::vector<PreeditPart> parts = ClientPreedit();
    ASSERT_EQ(parts.size(), 1u);
    EXPECT_TRUE(parts[0].highlighted);
    EXPECT_EQ(parts[0].text, "おっぱいが衰退");  // 1段目の先頭の候補(設計書 1.2)
    const std::vector<std::string> texts = AllCandidateTexts();
    ASSERT_FALSE(texts.empty());
    EXPECT_EQ(texts.front(), "おっぱいが衰退");
    EXPECT_NE(std::find(texts.begin(), texts.end(), "おっぱいが吸いたい"), texts.end());

    // 文節が1つ: ←→ は握るだけ。Enter で、選択中の文全体が確定する。
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Left"));
    PushCommitExpectation("おっぱいが衰退");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱいが衰退");
    EXPECT_TRUE(LearningFileHasLine("おっぱいがすいたい\tおっぱいが衰退\t1"));
}

// ---------------------------------------------------------------------------
// mozc.bin(mmap 経路)があっても、変換の結果が文字のデータと同じこと(設計書 6.2)。
// 14ファイルから MozcDataBin::Build で mozc.bin を作り、14ファイル(リンク)とともに
// KANADE_MOZC_DATA に渡す。mmap 経路が読むのは mozc.bin と id.def だけ(区切り規則は mozc.bin の
// boundary 区間。connection・dictionary・.def は在っても読まれない。設計書 D1)。
// ---------------------------------------------------------------------------

class EngineMozcBinTest : public EngineSegmentTest {
protected:
    void BeforeInstance() override {
        const char *source = TestDataDirectory();
        ASSERT_NE(source, nullptr);
        mozcBinDir_ = std::filesystem::path(temporaryDirectory_) / "mozc_with_bin";
        std::filesystem::create_directories(mozcBinDir_);
        std::string error;
        ASSERT_TRUE(MozcDataBin::Build(
            source, (mozcBinDir_ / "mozc.bin").string(), &error))
            << error;
        for (const auto &entry : std::filesystem::directory_iterator(source)) {
            const std::string name = entry.path().filename().string();
            if (name == "mozc.bin") {
                continue;
            }
            std::filesystem::create_symlink(entry.path(), mozcBinDir_ / name);
        }
        setenv("KANADE_MOZC_DATA", mozcBinDir_.c_str(), 1);
    }

    std::filesystem::path mozcBinDir_;
};

TEST_F(EngineMozcBinTest, TheSameSegmentationAsTheTextData) {
    TypeAndConvert("oppaigasuitai");
    const std::vector<PreeditPart> parts = ClientPreedit();
    ASSERT_EQ(parts.size(), 2u);  // おっぱいが / 衰退
    EXPECT_TRUE(parts[0].highlighted);
    EXPECT_EQ(PreeditTexts(), (std::vector<std::string>{"おっぱいが", "衰退"}));
    EXPECT_TRUE(SendKey("Right"));
    const std::vector<std::string> texts = CandidateTexts();
    EXPECT_NE(std::find(texts.begin(), texts.end(), "吸いたい"), texts.end());
}

// ===========================================================================
// 入力中の編集の段(ime-project-edit.md。2026-11-26)。L3 の新規60項目。
// 確定した文字列は、commits_ で確かめる(PushCommitExpectation は、使わない。期待した確定が起きないと、
// プロセスが異常終了して、あとのテストが走らなくなるため)。
// 実データ(Mozc)が要る項目は、EngineSegmentTest に置く。
// ===========================================================================

class EngineEditTest : public EngineTest {
protected:
    // 文字列を、1キーずつ送る(英小文字・数字)。握られたかは確かめない。
    void Press(std::initializer_list<const char *> keys) {
        for (const char *key : keys) {
            EXPECT_TRUE(SendKey(key)) << key;
        }
    }

    // Shift を押して、英字を打つ(upper は A〜Z)。
    bool SendShift(char upper) {
        const auto sym = static_cast<fcitx::KeySym>(FcitxKey_A + (upper - 'A'));
        return SendKey(fcitx::Key(sym, fcitx::KeyState::Shift));
    }

    // Shift+H のあと、e l l o と打つ(「Hello」)。
    void TypeHello() {
        EXPECT_TRUE(SendShift('H'));
        Press({"e", "l", "l", "o"});
    }

    // 「かんじ」を打って Space を押し、候補を出す。
    void ConvertKanji() {
        TypeKanji();
        EXPECT_TRUE(SendKey("space"));
        ASSERT_TRUE(HasCandidates());
    }

    std::string AuxDownText() const {
        return inputContext_->inputPanel().auxDown().toString();
    }

    int PreeditCursor() const {
        return inputContext_->inputPanel().clientPreedit().cursor();
    }
};

// ---------------------------------------------------------------------------
// 2.4: 「ga」が残る場面と、候補表示中の英字(4項目)
// ---------------------------------------------------------------------------

// 「ラベル」を数字キーで選んで確定した直後の ga。本物の辞書では、「らべる」の候補は、カタカナの「ラベル」の1件。
TEST_F(EngineEditTest, TypingGaRightAfterCommittingLabelStaysInTheInput) {
    TypeRomaji("raberu");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_FALSE(AllCandidateTexts().empty());
    ASSERT_EQ(AllCandidateTexts()[0], "ラベル");
    EXPECT_TRUE(SendKey("1"));
    EXPECT_TRUE(SendKey("g"));
    EXPECT_TRUE(SendKey("a"));
    EXPECT_EQ(PreeditText(), "が");
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "ラベル");
}

TEST_F(EngineEditTest, GWhileCandidatesAreShownCommitsTheSelectionAndStartsAPreedit) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("g"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "g");
    EXPECT_TRUE(SendKey("a"));
    EXPECT_EQ(PreeditText(), "が");
    EXPECT_EQ(commits_.size(), 1u);
}

TEST_F(EngineEditTest, MinusWhileCandidatesAreShownCommitsKanjiAndPutsTheLongVowelMark) {
    ConvertKanji();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_minus)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "ー");
}

// 自己修復(2.3 の3): 候補リストが、reset なしで消えた状態で打っても、固まらず、英字が生で渡らない。
TEST_F(EngineEditTest, ALostCandidateListIsRepairedAndTheLetterStaysInTheInput) {
    ConvertKanji();
    inputContext_->inputPanel().reset();
    ASSERT_FALSE(HasCandidates());
    EXPECT_TRUE(SendKey("a"));
    EXPECT_EQ(PreeditText(), "かんじあ");
    EXPECT_TRUE(commits_.empty());
}

// ---------------------------------------------------------------------------
// 3.8: Backspace(4項目)
// ---------------------------------------------------------------------------

TEST_F(EngineEditTest, KaBackspaceKeGivesKeWithoutSmallTsu) {
    Press({"k", "a", "BackSpace", "k", "e"});
    EXPECT_EQ(PreeditText(), "け");
}

TEST_F(EngineEditTest, NaBackspaceNaGivesNa) {
    Press({"n", "a", "BackSpace", "n", "a"});
    EXPECT_EQ(PreeditText(), "な");
}

TEST_F(EngineEditTest, BackspaceAfterKyaLeavesKi) {
    Press({"k", "y", "a", "BackSpace"});
    EXPECT_EQ(PreeditText(), "き");
}

TEST_F(EngineEditTest, BackspaceAfterKkaLeavesTheSmallTsu) {
    Press({"k", "k", "a", "BackSpace"});
    EXPECT_EQ(PreeditText(), "っ");
}

// ---------------------------------------------------------------------------
// 3.8: 編集(15項目のうち、(v)〜(xvi) の12項目。(xvii)〜(xix) は EngineSegmentTest)
// ---------------------------------------------------------------------------

TEST_F(EngineEditTest, TwoLeftsThenBackspaceDeletesTheFirstKana) {
    TypeKanji();
    Press({"Left", "Left", "BackSpace"});
    EXPECT_EQ(PreeditText(), "んじ");
}

TEST_F(EngineEditTest, TwoLeftsThenDeleteRemovesTheKanaOnTheRight) {
    TypeKanji();
    Press({"Left", "Left", "Delete"});
    EXPECT_EQ(PreeditText(), "かじ");
}

TEST_F(EngineEditTest, TwoLeftsThenALetterInsertsAtTheCursor) {
    TypeKanji();
    Press({"Left", "Left", "a"});
    EXPECT_EQ(PreeditText(), "かあんじ");
}

TEST_F(EngineEditTest, HomeThenALetterInsertsAtTheStart) {
    TypeKanji();
    Press({"Home", "a"});
    EXPECT_EQ(PreeditText(), "あかんじ");
}

TEST_F(EngineEditTest, HomeThenEndThenALetterAppendsAtTheEnd) {
    TypeKanji();
    Press({"Home", "End", "a"});
    EXPECT_EQ(PreeditText(), "かんじあ");
}

// 3.7: preedit のカーソルは、バイトの単位。
TEST_F(EngineEditTest, ThePreeditCursorIsTheByteOffsetOfTheCursor) {
    TypeKanji();
    Press({"Left", "Left"});
    EXPECT_EQ(PreeditCursor(), 3);
}

TEST_F(EngineEditTest, ArrowsAtTheEndsAreSwallowedAndChangeNothing) {
    TypeKanji();
    EXPECT_TRUE(SendKey("Right"));  // 末尾の →
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_EQ(PreeditCursor(), 9);
    EXPECT_TRUE(SendKey("Home"));
    EXPECT_TRUE(SendKey("Left"));  // 先頭の ←
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_EQ(PreeditCursor(), 0);
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineEditTest, DeleteIsSwallowedWhileComposingAndPassesThroughWhenIdle) {
    EXPECT_FALSE(SendKey("Delete"));
    TypeKanji();
    EXPECT_TRUE(SendKey("Delete"));  // 末尾: 何もしないが、握る
    EXPECT_EQ(PreeditText(), "かんじ");
}

TEST_F(EngineEditTest, ShiftLeftAndCtrlLeftAreNotSwallowedWhileComposing) {
    TypeKanji();
    EXPECT_FALSE(SendKey("Shift+Left"));
    EXPECT_FALSE(SendKey("Control+Left"));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_EQ(PreeditCursor(), 9);  // 動いていない
}

// 3-8: カーソルが途中でも、全体を変換する。
TEST_F(EngineEditTest, SpaceWithTheCursorInTheMiddleConvertsTheWholeReading) {
    TypeKanji();
    EXPECT_TRUE(SendKey("Left"));
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_EQ(AllCandidateTexts().front(), "漢字");
}

TEST_F(EngineEditTest, DeleteWhileCandidatesAreShownOnlyClosesTheConversion) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("Delete"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
}

// 3.6: 変換を閉じると、カーソルは、変換の前の位置。
TEST_F(EngineEditTest, EscapeAfterTheConversionKeepsTheCursorPosition) {
    TypeKanji();
    Press({"Left", "space", "Escape"});
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(SendKey("a"));
    EXPECT_EQ(PreeditText(), "かんあじ");
}

// (xvii)〜(xix): 変換中の Home・End。「私は」「本を」「読む」の3文節(本物のデータがあるとき)。
TEST_F(EngineSegmentTest, EndOnTheFirstSegmentMovesToTheLastSegment) {
    TypeAndConvert("watashihahonwoyomu");
    ASSERT_EQ(HighlightedText(), "私は");
    EXPECT_TRUE(SendKey("End"));
    EXPECT_EQ(HighlightedText(), "読む");  // → の1つ先(「本を」)ではない
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSegmentTest, HomeOnTheLastSegmentMovesToTheFirstSegment) {
    TypeAndConvert("watashihahonwoyomu");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Right"));
    ASSERT_EQ(HighlightedText(), "読む");
    EXPECT_TRUE(SendKey("Home"));
    EXPECT_EQ(HighlightedText(), "私は");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSegmentTest, HomeOnTheFirstAndEndOnTheLastSegmentAreSwallowedWithoutMoving) {
    TypeAndConvert("watashihahonwoyomu");
    EXPECT_TRUE(SendKey("Home"));
    EXPECT_EQ(HighlightedText(), "私は");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_TRUE(SendKey("Right"));
    ASSERT_EQ(HighlightedText(), "読む");
    EXPECT_TRUE(SendKey("End"));
    EXPECT_EQ(HighlightedText(), "読む");
    EXPECT_TRUE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

// ---------------------------------------------------------------------------
// 4.4: 英字(13項目)
// ---------------------------------------------------------------------------

TEST_F(EngineEditTest, ShiftMIsSwallowedAndShownAsM) {
    EXPECT_TRUE(SendShift('M'));
    EXPECT_EQ(PreeditText(), "M");
}

TEST_F(EngineEditTest, ShiftMOzcIsCommittedAsMozc) {
    EXPECT_TRUE(SendShift('M'));
    Press({"o", "z", "c"});
    EXPECT_EQ(PreeditText(), "Mozc");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "Mozc");
}

TEST_F(EngineEditTest, SmallLettersAfterThreeCapitalsGoBackToKana) {
    EXPECT_TRUE(SendShift('N'));
    EXPECT_TRUE(SendShift('H'));
    EXPECT_TRUE(SendShift('K'));
    Press({"h", "a"});
    EXPECT_EQ(PreeditText(), "NHKは");
}

TEST_F(EngineEditTest, ACapitalAfterKanaGoesIntoTheSamePreedit) {
    Press({"k", "a"});
    EXPECT_TRUE(SendShift('H'));
    EXPECT_EQ(PreeditText(), "かH");
}

TEST_F(EngineEditTest, SpaceAfterAnEnglishWordAddsABlankWithoutCandidates) {
    TypeHello();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_EQ(PreeditText(), "Hello ");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineEditTest, TheSecondSpaceRemovesTheBlankAndConvertsToTheWordItself) {
    TypeHello();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_EQ(AllCandidateTexts(), (std::vector<std::string>{"Hello"}));
    EXPECT_EQ(PreeditText(), "Hello");
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "Hello");  // 空白は含まない
}

TEST_F(EngineEditTest, ACommaInAnEnglishWordStaysHalfWidth) {
    TypeHello();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_EQ(PreeditText(), "Hello,");
}

// 4-5: CapsLock が付いた英字は、素通し(rawKey() で見分ける)。
TEST_F(EngineEditTest, ACapitalWithCapsLockIsNotSwallowed) {
    const fcitx::Key capsA(FcitxKey_A, fcitx::KeyState::CapsLock);
    EXPECT_FALSE(SendKey(capsA));
    EXPECT_EQ(PreeditText(), "");
    TypeKanji();
    EXPECT_FALSE(SendKey(capsA));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineEditTest, ShiftHWhileCandidatesAreShownCommitsKanjiAndStartsH) {
    ConvertKanji();
    EXPECT_TRUE(SendShift('H'));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "H");
}

TEST_F(EngineEditTest, CtrlShiftHIsNotSwallowedWhileComposing) {
    TypeKanji();
    const fcitx::KeyStates states{fcitx::KeyState::Ctrl, fcitx::KeyState::Shift};
    EXPECT_FALSE(SendKey(fcitx::Key(FcitxKey_H, states)));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineEditTest, CancellingGoesBackToKanaMode) {
    EXPECT_TRUE(SendShift('H'));
    Press({"Escape", "k", "a"});
    EXPECT_EQ(PreeditText(), "か");
}

TEST_F(EngineEditTest, KanaFollowedByACapitalConvertsToTheReadingItself) {
    TypeKanji();
    EXPECT_TRUE(SendShift('A'));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_EQ(AllCandidateTexts(), (std::vector<std::string>{"かんじA"}));
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじA");
}

TEST_F(EngineEditTest, AnApostropheInAnEnglishWordStays) {
    EXPECT_TRUE(SendShift('D'));
    Press({"o", "n"});
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_apostrophe)));
    EXPECT_TRUE(SendKey("t"));
    EXPECT_EQ(PreeditText(), "Don't");
}

// ---------------------------------------------------------------------------
// 4.4: 05 の差し戻しで足した項目(3項目)。末尾の空白(4.2 の5)と、入力が空になる場合(2.3 の1)。
// ---------------------------------------------------------------------------

// カーソルが先頭でも、2回目の Space は、末尾の空白を消して、変換を始める。
TEST_F(EngineEditTest, TheSecondSpaceRemovesTheTrailingBlankWithTheCursorAtTheStart) {
    TypeHello();
    Press({"space", "Home"});
    ASSERT_EQ(PreeditText(), "Hello ");
    ASSERT_EQ(PreeditCursor(), 0);
    EXPECT_TRUE(SendKey("space"));
    EXPECT_EQ(AllCandidateTexts(), (std::vector<std::string>{"Hello"}));
    EXPECT_EQ(PreeditText(), "Hello");
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "Hello");  // 空白は含まない
}

// カーソルが途中(「か」の右)でも、同じ。
TEST_F(EngineEditTest, TheSecondSpaceRemovesTheTrailingBlankWithTheCursorInTheMiddle) {
    Press({"k", "a"});
    TypeHello();
    Press({"space", "Left", "Left", "Left", "Left", "Left", "Left"});
    ASSERT_EQ(PreeditText(), "かHello ");
    ASSERT_EQ(PreeditCursor(), 3);
    EXPECT_TRUE(SendKey("space"));
    EXPECT_EQ(AllCandidateTexts(), (std::vector<std::string>{"かHello"}));
    EXPECT_EQ(PreeditText(), "かHello");
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かHello");
}

// 空白だけの入力で Space を押すと、空白が消えて、入力が空になる。preedit は残らない。
TEST_F(EngineEditTest, SpaceOnAnInputOfOnlyABlankEmptiesThePreedit) {
    EXPECT_TRUE(SendShift('H'));
    Press({"space", "Home", "Delete", "End"});
    ASSERT_EQ(PreeditText(), " ");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
    EXPECT_FALSE(SendKey("Return"));  // 入力なし: Return は、アプリへ届く
    EXPECT_EQ(PreeditText(), "");
    EXPECT_TRUE(commits_.empty());
}

// ---------------------------------------------------------------------------
// 05 最終レビューのあとに足した項目(12項目): 末尾の空白と保留(4.2 の5)、変換を閉じたあとの
// カーソル(3.6)。「末尾」は、画面の文字列の末尾。
// ---------------------------------------------------------------------------

class EngineTrailingBlankTest : public EngineEditTest {
protected:
    // 打ち終わりの画面(before)で Space を押すと、expected の1件で変換が始まり(確定はしない)、
    // Return でそれが確定する。
    void ExpectSpaceConvertsTo(const std::string &before,
                               const std::string &expected) {
        ASSERT_EQ(PreeditText(), before);
        EXPECT_TRUE(SendKey("space"));
        EXPECT_EQ(AllCandidateTexts(), (std::vector<std::string>{expected}));
        EXPECT_EQ(PreeditText(), expected);
        EXPECT_TRUE(commits_.empty());
        EXPECT_TRUE(SendKey("Return"));
        ASSERT_EQ(commits_.size(), 1u);
        EXPECT_EQ(commits_[0], expected);
    }

    // 「かHello 」のカーソルを か の右に置いて Space(4.4 の15)。変換を close で閉じると、
    // カーソルは、変換の前の位置(か の右 = 3バイト)に戻り、続く字はそこに入る。
    void ExpectCursorIsKeptAfterClosingWith(const char *close) {
        TypeRomaji("ka");
        TypeHello();
        EXPECT_TRUE(SendKey("space"));
        for (int i = 0; i < 6; ++i) {
            EXPECT_TRUE(SendKey("Left"));
        }
        ASSERT_EQ(PreeditText(), "かHello ");
        ASSERT_EQ(PreeditCursor(), 3);
        EXPECT_TRUE(SendKey("space"));
        ASSERT_EQ(AllCandidateTexts(), (std::vector<std::string>{"かHello"}));
        EXPECT_TRUE(SendKey(close));
        EXPECT_FALSE(HasCandidates());
        EXPECT_EQ(PreeditText(), "かHello");
        EXPECT_EQ(PreeditCursor(), 3);
        EXPECT_TRUE(SendKey("a"));
        EXPECT_EQ(PreeditText(), "かあHello");
        EXPECT_TRUE(commits_.empty());
    }
};

// 保留が画面の末尾(カーソルが末尾)にあるとき: 保留の左の空白は消さない。
TEST_F(EngineTrailingBlankTest, ABlankBeforeAPendingKAtTheEndIsKept) {
    TypeHello();
    Press({"space", "End", "k"});
    ExpectSpaceConvertsTo("Hello k", "Hello k");
}

TEST_F(EngineTrailingBlankTest, ABlankBeforeAPendingNAtTheEndIsKept) {
    TypeHello();
    Press({"space", "End", "n"});
    ExpectSpaceConvertsTo("Hello ん", "Hello ん");
}

TEST_F(EngineTrailingBlankTest, ALoneBlankBeforeAPendingKAtTheEndIsKept) {
    EXPECT_TRUE(SendShift('H'));
    Press({"space", "Home", "Delete", "End", "k"});
    ExpectSpaceConvertsTo(" k", " k");
}

TEST_F(EngineTrailingBlankTest, ABlankBeforeAPendingKyAtTheEndIsKept) {
    TypeHello();
    Press({"space", "End", "k", "y"});
    ExpectSpaceConvertsTo("Hello ky", "Hello ky");
}

// 保留があっても、カーソルが末尾でないとき: 画面の末尾の空白は消す。
TEST_F(EngineTrailingBlankTest, TheTrailingBlankIsRemovedWithAPendingKAtTheStart) {
    TypeHello();
    Press({"space", "Home", "k"});
    ExpectSpaceConvertsTo("kHello ", "kHello");
}

TEST_F(EngineTrailingBlankTest, TheTrailingBlankIsRemovedWithAPendingNAtTheStart) {
    TypeHello();
    Press({"space", "Home", "n"});
    ExpectSpaceConvertsTo("んHello ", "んHello");
}

TEST_F(EngineTrailingBlankTest, TheTrailingBlankIsRemovedWithAPendingKInTheMiddle) {
    TypeRomaji("ka");
    TypeHello();
    Press({"space", "Left", "Left", "Left", "Left", "Left", "Left", "k"});
    ExpectSpaceConvertsTo("かkHello ", "かkHello");
}

TEST_F(EngineTrailingBlankTest, TheTrailingBlankIsRemovedWithAPendingKyAtTheStart) {
    TypeHello();
    Press({"space", "Home", "k", "y"});
    ExpectSpaceConvertsTo("kyHello ", "kyHello");
}

TEST_F(EngineTrailingBlankTest, TheTrailingBlankAfterOneCapitalIsRemovedWithAPendingK) {
    EXPECT_TRUE(SendShift('H'));
    Press({"space", "Home", "k"});
    ExpectSpaceConvertsTo("kH ", "kH");
}

// 3.6: 末尾の空白を消して始めた変換を閉じても、カーソルは変換の前の位置。
TEST_F(EngineTrailingBlankTest, EscapeKeepsTheCursorAfterTheBlankWasRemoved) {
    ExpectCursorIsKeptAfterClosingWith("Escape");
}

TEST_F(EngineTrailingBlankTest, BackspaceKeepsTheCursorAfterTheBlankWasRemoved) {
    ExpectCursorIsKeptAfterClosingWith("BackSpace");
}

TEST_F(EngineTrailingBlankTest, DeleteKeepsTheCursorAfterTheBlankWasRemoved) {
    ExpectCursorIsKeptAfterClosingWith("Delete");
}

// ---------------------------------------------------------------------------
// 5.4: 位置と総数の表示(5項目。5項目目は EngineSegmentTest)
// ---------------------------------------------------------------------------

TEST_F(EngineEditTest, TheAuxiliaryTextShowsOneOfTwentySixAfterSpace) {
    ConvertKanji();
    EXPECT_EQ(AuxDownText(), "1/26");
}

TEST_F(EngineEditTest, TheAuxiliaryTextFollowsDown) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_EQ(AuxDownText(), "2/26");
}

TEST_F(EngineEditTest, TheAuxiliaryTextFollowsPageDown) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("Page_Down"));
    EXPECT_EQ(AuxDownText(), "10/26");
}

TEST_F(EngineEditTest, TheAuxiliaryTextIsGoneAfterTheCommit) {
    ConvertKanji();
    ASSERT_EQ(AuxDownText(), "1/26");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(AuxDownText(), "");
}

TEST_F(EngineSegmentTest, TheAuxiliaryTextShowsTheCountOfTheFocusedSegment) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_EQ(inputContext_->inputPanel().auxDown().toString(), "1/7");
    EXPECT_TRUE(SendKey("Right"));
    EXPECT_EQ(inputContext_->inputPanel().auxDown().toString(), "1/20");
    EXPECT_TRUE(SendKey("Left"));
    EXPECT_EQ(inputContext_->inputPanel().auxDown().toString(), "1/7");
}

// ---------------------------------------------------------------------------
// 5.4・5.6: 候補表示中の `0`(5項目。5項目目は EngineSegmentTest)
// ---------------------------------------------------------------------------

TEST_F(EngineEditTest, ZeroCommitsTheSelectionAndPutsAFullWidthZeroInTheInput) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    ASSERT_EQ(commits_.size(), 1u);  // 「０」は、確定しない
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "０");
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineEditTest, TypingGoesOnAfterTheZero) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    Press({"k", "a"});
    EXPECT_EQ(PreeditText(), "０か");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(commits_[1], "０か");
}

TEST_F(EngineEditTest, ZeroCommitsAndLearnsTheSelectedSecondCandidate) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("Down"));
    EXPECT_TRUE(SendKey("0"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "幹事");
    EXPECT_EQ(PreeditText(), "０");
    EXPECT_TRUE(LearningFileHasLine("かんじ\t幹事\t1"));
}

TEST_F(EngineEditTest, KeypadZeroPutsAHalfWidthZeroInTheInput) {
    ConvertKanji();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_KP_0)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "0");
}

TEST_F(EngineSegmentTest, ZeroCommitsAllSegmentsAtOnce) {
    TypeAndConvert("oppaigasuitai");
    EXPECT_TRUE(SendKey("0"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "おっぱいが衰退");
    EXPECT_EQ(PreeditText(), "０");
    EXPECT_FALSE(HasCandidates());
}

// ---------------------------------------------------------------------------
// 5.4・5.6: `0` のあとに続けて打つ数字(8項目)
// ---------------------------------------------------------------------------

TEST_F(EngineEditTest, ADigitAfterTheZeroStaysInTheInput) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    EXPECT_TRUE(SendKey("5"));
    EXPECT_EQ(PreeditText(), "０５");
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[1], "０５");
}

TEST_F(EngineEditTest, AKeypadDigitAfterTheZeroIsHalfWidth) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_KP_5)));
    EXPECT_EQ(PreeditText(), "０5");
}

TEST_F(EngineEditTest, ADigitGoesIntoTheMiddleWhileTheInputHasADigit) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    Press({"k", "a", "Left", "5"});
    EXPECT_EQ(PreeditText(), "０５か");
    EXPECT_EQ(PreeditCursor(), 6);
}

// 記号の段で書き直した3項目(数字は、入力に数字があるかによらず、握って足す)。前の名前は、順に
// DigitsPassThroughAgainAfterTheDigitsAreDeleted、DigitsPassThroughAfterCommitAndAfterCancel、
// ADigitPassesThroughWhileTheInputHasNoDigit。
TEST_F(EngineEditTest, DigitsAreStillTakenAfterTheDigitsAreDeleted) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    EXPECT_TRUE(SendKey("BackSpace"));
    EXPECT_EQ(PreeditText(), "");
    EXPECT_TRUE(SendKey("5"));
    EXPECT_EQ(PreeditText(), "５");
    EXPECT_TRUE(SendKey("Escape"));

    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    Press({"k", "a", "Home", "Delete"});
    EXPECT_EQ(PreeditText(), "か");
    EXPECT_TRUE(SendKey("5"));
    EXPECT_EQ(PreeditText(), "５か");
}

TEST_F(EngineEditTest, DigitsAreTakenAfterCommitAndAfterCancel) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    EXPECT_TRUE(SendKey("Return"));
    EXPECT_TRUE(SendKey("5"));
    EXPECT_EQ(PreeditText(), "５");
    EXPECT_TRUE(SendKey("Escape"));

    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_TRUE(SendKey("5"));
    EXPECT_EQ(PreeditText(), "５");
}

TEST_F(EngineEditTest, ADigitGoesIntoAnInputWithoutDigits) {
    TypeKanji();
    EXPECT_TRUE(SendKey("5"));
    EXPECT_EQ(PreeditText(), "かんじ５");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineEditTest, ATopRowDigitInEnglishModeIsHalfWidthAndTheModeStaysEnglish) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    EXPECT_TRUE(SendShift('N'));
    EXPECT_TRUE(SendShift('H'));
    Press({"1", "h", "a"});
    EXPECT_EQ(PreeditText(), "０NH1ha");
}

TEST_F(EngineEditTest, AKeypadDigitInEnglishModeGoesBackToKana) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("0"));
    EXPECT_TRUE(SendShift('H'));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_KP_1)));
    Press({"k", "a"});
    EXPECT_EQ(PreeditText(), "０H1か");
}

// ---------------------------------------------------------------------------
// 5.4・5.6: ページに無い番号(5項目)。「かんじ」は26件: 9・9・8件。3ページ目の先頭は「駆んじ」。
// ---------------------------------------------------------------------------

class EngineOutOfPageTest : public EngineEditTest {
protected:
    // 「かんじ」の3ページ目(8件)を出す。
    void GoToTheThirdPageOfKanji() {
        ConvertKanji();
        EXPECT_TRUE(SendKey("Page_Down"));
        EXPECT_TRUE(SendKey("Page_Down"));
        EXPECT_EQ(SelectedCandidateIndex(), 18);
        EXPECT_EQ(SelectedCandidateText(), "駆んじ");
    }
};

TEST_F(EngineOutOfPageTest, NineOnAPageOfEightCommitsTheSelectionAndPutsANine) {
    GoToTheThirdPageOfKanji();
    EXPECT_TRUE(SendKey("9"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "駆んじ");
    EXPECT_EQ(PreeditText(), "９");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("かんじ\t駆んじ\t1"));
}

TEST_F(EngineOutOfPageTest, AKeypadNineOnAPageOfEightPutsAHalfWidthNine) {
    GoToTheThirdPageOfKanji();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_KP_9)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "駆んじ");
    EXPECT_EQ(PreeditText(), "9");
}

TEST_F(EngineOutOfPageTest, DigitsGoOnAfterAnOutOfPageNumber) {
    GoToTheThirdPageOfKanji();
    EXPECT_TRUE(SendKey("9"));
    EXPECT_TRUE(SendKey("1"));
    EXPECT_EQ(PreeditText(), "９１");
    EXPECT_EQ(commits_.size(), 1u);
}

TEST_F(EngineOutOfPageTest, TwoOnAListOfOneEnglishWordCommitsItAndPutsATwo) {
    TypeHello();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("space"));
    EXPECT_EQ(AllCandidateTexts(), (std::vector<std::string>{"Hello"}));
    EXPECT_TRUE(SendKey("2"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "Hello");
    EXPECT_EQ(PreeditText(), "２");
    EXPECT_FALSE(HasCandidates());
}

// 境目: 9件のページの 9 は、9番目の候補を選んで確定する(数字は入らない)。
TEST_F(EngineOutOfPageTest, NineOnAFullPageSelectsTheNinthCandidate) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("9"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "完治");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
}

// ---------------------------------------------------------------------------
// 5.4・5.5: カタカナの位置(1項目)
// ---------------------------------------------------------------------------

TEST_F(EngineEditTest, TheKatakanaIsTheLastCandidateAndIsLearned) {
    ConvertKanji();
    const auto list = inputContext_->inputPanel().candidateList();
    ASSERT_EQ(list->size(), 9);  // 1ページ目は9件
    for (int i = 0; i < list->size(); ++i) {
        EXPECT_NE(list->candidate(i).text().toString(), "カンジ") << i;
    }
    EXPECT_TRUE(SendKey("Up"));  // 先頭の前 = 最後の候補
    EXPECT_EQ(SelectedCandidateIndex(), 25);
    EXPECT_EQ(SelectedCandidateText(), "カンジ");
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "カンジ");
    EXPECT_TRUE(LearningFileHasLine("かんじ\tカンジ\t1"));
}

// ===========================================================================
// サジェスト(入力中の候補)の段。
// 設計書: ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-suggest.md「3.」「4.」「6.3」。
//
// EngineSuggestTest は、Mozc のデータを使わない(候補は、学習の記録と個人用の辞書だけ)。
// データが要る項目は、EngineSuggestRealDataTest に置く。
// 確定の期待値は、PushCommitExpectation を使わず、commits_ で確かめる(外れても、プロセスが止まらない)。
// ===========================================================================

class EngineSuggestTest : public EngineEditTest {
protected:
    // 学習の記録を、最初のキーを打つ前に書く(エンジンは、最初のキーで作られ、そのときに学習を読む)。
    void WriteLearning(const std::string &lines) {
        const std::filesystem::path path = LearningPath();
        std::filesystem::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::binary);
        out << ";; kanade learning v1\n" << lines;
    }

    // 漢字(3回)、感謝(2回)、考え(1回)、柿(1回)。
    void WriteKaLearning() {
        WriteLearning(
            "かんじ\t漢字\t3\nかんしゃ\t感謝\t2\nかんがえ\t考え\t1\nかき\t柿\t1\n");
    }

    std::string LearningContent() const {
        std::ifstream in(LearningPath(), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in),
                           std::istreambuf_iterator<char>());
    }

    // サジェストの窓が出ている: 候補の一覧があって、何も選んでいない。
    bool HasSuggestions() const {
        const auto list = inputContext_->inputPanel().candidateList();
        return list != nullptr && list->cursorIndex() < 0;
    }

    // サジェストの窓の候補の表記。サジェストの窓でなければ空。
    std::vector<std::string> Suggestions() const {
        std::vector<std::string> texts;
        if (!HasSuggestions()) {
            return texts;
        }
        const auto list = inputContext_->inputPanel().candidateList();
        for (int i = 0; i < list->size(); ++i) {
            texts.push_back(list->candidate(i).text().toString());
        }
        return texts;
    }

    // 一覧の添字 index の候補を、マウスで選んだのと同じ形で選ぶ。
    void Click(int index) {
        const auto list = inputContext_->inputPanel().candidateList();
        ASSERT_NE(list, nullptr);
        ASSERT_LT(index, list->size());
        list->candidate(index).select(inputContext_);
    }

    std::string AuxUpText() const {
        return inputContext_->inputPanel().auxUp().toString();
    }

    bool SendShiftReturn() {
        return SendKey(fcitx::Key(FcitxKey_Return, fcitx::KeyState::Shift));
    }

    // 実機の Shift+Tab は、ISO_Left_Tab と Shift で届く(fcitx5 が Tab と Shift にそろえる)。
    bool SendShiftTab() {
        return SendKey(fcitx::Key(FcitxKey_ISO_Left_Tab, fcitx::KeyState::Shift));
    }

    using Texts = std::vector<std::string>;
};

// ---------------------------------------------------------------------------
// 候補の窓の出方
// ---------------------------------------------------------------------------

TEST_F(EngineSuggestTest, LearnedWordsAreShownWhileTypingWithoutSelection) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    EXPECT_TRUE(HasSuggestions());
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "考え"}));
    EXPECT_EQ(PreeditText(), "かん");
    EXPECT_EQ(AuxUpText(), "Tabキーで選択");
    EXPECT_EQ(AuxDownText(), "");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, TheWindowHasNoNumbersAndIsVertical) {
    WriteKaLearning();
    Press({"k", "a"});
    const auto list = inputContext_->inputPanel().candidateList();
    ASSERT_NE(list, nullptr);
    ASSERT_EQ(list->size(), 3);
    for (int i = 0; i < list->size(); ++i) {
        EXPECT_EQ(list->label(i).toString(), "") << i;
    }
    EXPECT_EQ(list->layoutHint(), fcitx::CandidateLayoutHint::Vertical);
}

TEST_F(EngineSuggestTest, OnlyAConsonantShowsNothing) {
    WriteKaLearning();
    Press({"k"});
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineSuggestTest, WithoutAnyLearnedWordNothingIsShown) {
    TypeKanji();
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineSuggestTest, TheListFollowsEveryKey) {
    WriteKaLearning();
    Press({"k", "a"});
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "柿"}));
    Press({"n"});
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "考え"}));
    Press({"j"});
    EXPECT_EQ(Suggestions(), (Texts{"漢字"}));
    Press({"BackSpace"});
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "考え"}));
}

TEST_F(EngineSuggestTest, APendingConsonantNarrowsTheList) {
    WriteKaLearning();
    Press({"k", "a", "k"});
    EXPECT_EQ(PreeditText(), "かk");
    EXPECT_EQ(Suggestions(), (Texts{"柿"}));
}

TEST_F(EngineSuggestTest, DeletingBackToNothingClosesTheWindow) {
    WriteKaLearning();
    Press({"k", "a", "BackSpace"});
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineSuggestTest, MovingTheCursorKeepsTheList) {
    WriteKaLearning();
    TypeKanji();
    Press({"Left"});
    EXPECT_EQ(Suggestions(), (Texts{"漢字"}));
    EXPECT_EQ(PreeditCursor(), 6);  // 「かん」の6バイト
}

TEST_F(EngineSuggestTest, DeleteInTheMiddleRemakesTheList) {
    WriteKaLearning();
    TypeKanji();
    Press({"Left", "Delete"});
    EXPECT_EQ(PreeditText(), "かん");
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "考え"}));
}

TEST_F(EngineSuggestTest, APendingConsonantInTheMiddleClosesTheWindow) {
    WriteKaLearning();
    TypeKanji();
    Press({"Home", "k"});
    EXPECT_EQ(PreeditText(), "kかんじ");
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineSuggestTest, EnglishInputShowsNothingAndTabIsSwallowed) {
    WriteKaLearning();
    EXPECT_TRUE(SendShift('K'));
    Press({"a"});
    EXPECT_EQ(PreeditText(), "Ka");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(SendKey("Tab"));
    EXPECT_EQ(PreeditText(), "Ka");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, InputWithADigitShowsNothing) {
    WriteKaLearning();
    ConvertKanji();
    Press({"0", "k", "a"});
    EXPECT_EQ(PreeditText(), "０か");
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineSuggestTest, PunctuationAloneShowsNothing) {
    WriteKaLearning();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    EXPECT_EQ(PreeditText(), "、");
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineSuggestTest, TypingAfterAConversionShowsTheListForTheNewInput) {
    WriteKaLearning();
    ConvertKanji();
    Press({"k", "a"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "柿"}));
}

// ---------------------------------------------------------------------------
// 候補の窓が出ているときの、今までのキー
// ---------------------------------------------------------------------------

TEST_F(EngineSuggestTest, EnterCommitsTheHiraganaAndClosesTheWindow) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    Press({"Return"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かん");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(AuxUpText(), "");
    EXPECT_TRUE(LearningFileHasLine("かん\tかん\t1"));
    EXPECT_TRUE(LearningFileHasLine("かんじ\t漢字\t3"));  // 前の記録は残る
}

TEST_F(EngineSuggestTest, EscapeClearsTheInputAndTheList) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    Press({"Escape"});
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
    EXPECT_FALSE(SendKey("Return"));
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, SpaceStartsTheNormalConversionAndEscapeBringsTheListBack) {
    WriteKaLearning();
    TypeKanji();
    ASSERT_TRUE(HasSuggestions());
    Press({"space"});
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(SelectedCandidateText(), "漢字");
    EXPECT_EQ(AllCandidateTexts().size(), 26u);
    EXPECT_EQ(AuxDownText(), "1/26");
    EXPECT_EQ(AuxUpText(), "");
    Press({"Escape"});
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_EQ(Suggestions(), (Texts{"漢字"}));
    EXPECT_EQ(AuxDownText(), "");
    EXPECT_TRUE(commits_.empty());
}

// 記号の段で書き直した(数字は、下の EngineSymbolTest で確かめる)。前の名前は
// UpPageDownAndDigitsPassThroughWhileTheListIsShown。
TEST_F(EngineSuggestTest, UpAndPageDownPassThroughWhileTheListIsShown) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    EXPECT_FALSE(SendKey("Up"));
    EXPECT_FALSE(SendKey("Page_Down"));
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "考え"}));
    EXPECT_EQ(PreeditText(), "かん");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, AnApostropheAfterAPendingNGoesIntoTheInput) {
    WriteLearning("ほん\t本\t1\n");
    Press({"h", "o", "n"});
    ASSERT_TRUE(HasSuggestions());
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_apostrophe)));
    EXPECT_EQ(PreeditText(), "ほん");
    EXPECT_EQ(Suggestions(), (Texts{"本"}));
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, AResetClosesTheWindow) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    inputContext_->reset();
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineSuggestTest, ALostListIsTreatedAsPlainInput) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    inputContext_->inputPanel().reset();
    EXPECT_FALSE(SendKey("Down"));
    Press({"j"});
    EXPECT_EQ(Suggestions(), (Texts{"漢字"}));
}

// ---------------------------------------------------------------------------
// Shift+Enter とクリック(サジェストから、すぐ確定する)
// ---------------------------------------------------------------------------

TEST_F(EngineSuggestTest, ShiftEnterCommitsTheFirstSuggestionAndLearnsItsReading) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    EXPECT_TRUE(SendShiftReturn());
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("かんじ\t漢字\t4"));
}

TEST_F(EngineSuggestTest, ShiftEnterWithoutSuggestionsPassesThrough) {
    TypeKanji();
    EXPECT_FALSE(SendShiftReturn());
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, ShiftEnterDropsThePendingLetter) {
    WriteKaLearning();
    Press({"k", "a", "n", "j"});
    ASSERT_EQ(PreeditText(), "かんj");
    ASSERT_TRUE(HasSuggestions());
    EXPECT_TRUE(SendShiftReturn());
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
}

// クリックは、確定しない。予測の一覧に入って、その候補を選ぶ(Mozc の fcitx5 版と同じ。3.7)。
TEST_F(EngineSuggestTest, ClickingASuggestionOpensThePredictionsWithItSelected) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    const std::string before = LearningContent();
    Click(1);
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(LearningContent(), before);
    EXPECT_FALSE(HasSuggestions());
    EXPECT_EQ(SelectedCandidateIndex(), 1);
    EXPECT_EQ(PreeditText(), "感謝");
    EXPECT_EQ(AuxDownText(), "2/3");
    EXPECT_EQ(AuxUpText(), "");
    Press({"Return"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "感謝");
    EXPECT_TRUE(LearningFileHasLine("かんしゃ\t感謝\t3"));
}

TEST_F(EngineSuggestTest, EscapeAfterAClickGoesBackWithThePendingLetter) {
    WriteKaLearning();
    Press({"k", "a", "n", "j"});
    ASSERT_TRUE(HasSuggestions());
    Click(0);
    ASSERT_EQ(PreeditText(), "漢字");
    Press({"Escape"});
    EXPECT_EQ(PreeditText(), "かんj");
    EXPECT_EQ(Suggestions(), (Texts{"漢字"}));
    EXPECT_TRUE(commits_.empty());
}

// ---------------------------------------------------------------------------
// Tab・↓ の予測の一覧
// ---------------------------------------------------------------------------

TEST_F(EngineSuggestTest, TabOpensThePredictionsWithTheFirstSelected) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    Press({"Tab"});
    EXPECT_EQ(AllCandidateTexts(), (Texts{"漢字", "感謝", "考え"}));
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(PreeditText(), "漢字");
    EXPECT_EQ(AuxDownText(), "1/3");
    EXPECT_EQ(AuxUpText(), "");
    const auto list = inputContext_->inputPanel().candidateList();
    ASSERT_NE(list, nullptr);
    EXPECT_NE(list->label(0).toString(), "");  // 変換と同じ番号が付く
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, DownOpensThePredictionsWhileTheListIsShown) {
    WriteKaLearning();
    Press({"k", "a", "n", "Down"});
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(PreeditText(), "漢字");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, ThePredictionsHaveMoreThanTheWindow) {
    WriteKaLearning();
    Press({"k", "a"});
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "柿"}));
    Press({"Tab"});
    EXPECT_EQ(AllCandidateTexts(), (Texts{"漢字", "感謝", "柿", "考え"}));
    EXPECT_EQ(AuxDownText(), "1/4");
}

TEST_F(EngineSuggestTest, TabDownSpaceAndShiftTabMoveTheSelection) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab", "Tab"});
    EXPECT_EQ(SelectedCandidateText(), "感謝");
    EXPECT_EQ(PreeditText(), "感謝");
    EXPECT_TRUE(SendShiftTab());
    EXPECT_EQ(SelectedCandidateText(), "漢字");
    Press({"Down"});
    EXPECT_EQ(SelectedCandidateText(), "感謝");
    Press({"Up"});
    EXPECT_EQ(SelectedCandidateText(), "漢字");
    Press({"space"});
    EXPECT_EQ(SelectedCandidateText(), "感謝");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, EnterCommitsThePredictionAndLearnsItsReading) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab", "Tab", "Return"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "感謝");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("かんしゃ\t感謝\t3"));
    EXPECT_FALSE(LearningFileHasReading("かん"));
}

// 予測の一覧の数字は、その番号の候補を選ぶだけ。確定は Enter(Mozc と同じ。3.5)。
TEST_F(EngineSuggestTest, ADigitOnlyMovesTheSelectionInThePredictions) {
    WriteKaLearning();
    Press({"k", "a", "Tab"});
    const std::string before = LearningContent();
    Press({"4"});
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(LearningContent(), before);
    EXPECT_EQ(SelectedCandidateIndex(), 3);
    EXPECT_EQ(PreeditText(), "考え");
    EXPECT_EQ(AuxDownText(), "4/4");
    Press({"2"});
    EXPECT_EQ(SelectedCandidateText(), "感謝");
    EXPECT_TRUE(commits_.empty());
    Press({"4", "Return"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "考え");
    EXPECT_TRUE(LearningFileHasLine("かんがえ\t考え\t2"));
}

// ページに無い番号は、変換中と同じ: 選択中を確定して、数字を新しい入力に足す。
TEST_F(EngineSuggestTest, ADigitOutOfThePageCommitsThePredictionAndPutsTheDigit) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab", "9"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "９");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("かんじ\t漢字\t4"));
}

TEST_F(EngineSuggestTest, ClickingAPredictionOnlySelectsIt) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab"});
    const std::string before = LearningContent();
    Click(2);
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(LearningContent(), before);
    EXPECT_EQ(SelectedCandidateIndex(), 2);
    EXPECT_EQ(PreeditText(), "考え");
    Press({"Return"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "考え");
    EXPECT_TRUE(LearningFileHasLine("かんがえ\t考え\t2"));
    EXPECT_FALSE(HasCandidates());
}

// 予測の一覧を閉じたあとの、Space の変換の数字は、今までどおり確定する。
TEST_F(EngineSuggestTest, ADigitStillCommitsInTheSpaceConversionAfterThePredictions) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab", "Escape", "j", "i", "space"});
    const Texts texts = AllCandidateTexts();
    ASSERT_GT(texts.size(), 1u);
    Press({"2"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], texts[1]);
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineSuggestTest, ALetterCommitsThePredictionAndStartsANewInput) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab", "a"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "あ");
}

TEST_F(EngineSuggestTest, EscapeGoesBackToTheInputAndTheList) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    const std::string before = LearningContent();
    Press({"Tab", "Tab", "Escape"});
    EXPECT_EQ(PreeditText(), "かん");
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "考え"}));
    EXPECT_EQ(AuxUpText(), "Tabキーで選択");
    EXPECT_EQ(AuxDownText(), "");
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(LearningContent(), before);
}

TEST_F(EngineSuggestTest, BackspaceGoesBackToTheInputWithThePendingLetter) {
    WriteKaLearning();
    Press({"k", "a", "n", "j", "Tab"});
    EXPECT_EQ(PreeditText(), "漢字");
    Press({"BackSpace"});
    EXPECT_EQ(PreeditText(), "かんj");
    EXPECT_EQ(Suggestions(), (Texts{"漢字"}));
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, TabWithoutAnyPredictionIsSwallowedAndChangesNothing) {
    TypeKanji();
    EXPECT_TRUE(SendKey("Tab"));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, TabShiftTabAndShiftEnterPassThroughWhenIdle) {
    WriteKaLearning();
    EXPECT_FALSE(SendKey("Tab"));
    EXPECT_FALSE(SendShiftTab());
    EXPECT_FALSE(SendShiftReturn());
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, DownPassesThroughWithoutSuggestions) {
    TypeKanji();
    EXPECT_FALSE(SendKey("Down"));
    EXPECT_EQ(PreeditText(), "かんじ");
}

TEST_F(EngineSuggestTest, TabAndShiftTabMoveTheConversionCandidates) {
    ConvertKanji();
    EXPECT_TRUE(SendKey("Tab"));
    EXPECT_EQ(SelectedCandidateIndex(), 1);
    EXPECT_TRUE(SendShiftTab());
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_TRUE(commits_.empty());
}

// ---------------------------------------------------------------------------
// 窓の無い入力中の、Tab・↓・Shift+Tab
// ---------------------------------------------------------------------------

TEST_F(EngineSuggestTest, TabAfterALostListOpensThePredictions) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    inputContext_->inputPanel().reset();
    EXPECT_TRUE(SendKey("Tab"));
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(PreeditText(), "漢字");
    EXPECT_TRUE(commits_.empty());
}

// ↓ は、窓が無ければ、素通し。入力中の文字列とカーソルは、変わらない。
TEST_F(EngineSuggestTest, DownWithoutSuggestionsLeavesTheCursorWhereItIs) {
    TypeKanji();
    Press({"Left"});
    const int cursor = PreeditCursor();
    EXPECT_FALSE(SendKey("Down"));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_EQ(PreeditCursor(), cursor);
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSuggestTest, ShiftTabPassesThroughWhileTyping) {
    WriteKaLearning();
    Press({"h", "o"});  // 窓の無い入力中
    EXPECT_FALSE(HasCandidates());
    EXPECT_FALSE(SendShiftTab());
    EXPECT_EQ(PreeditText(), "ほ");
    Press({"Escape", "k", "a", "n"});  // 窓のある入力中
    ASSERT_TRUE(HasSuggestions());
    EXPECT_FALSE(SendShiftTab());
    EXPECT_EQ(Suggestions(), (Texts{"漢字", "感謝", "考え"}));
    EXPECT_EQ(PreeditText(), "かん");
    EXPECT_TRUE(commits_.empty());
}

// ---------------------------------------------------------------------------
// 変換せずに Enter で確定した文字列の記録(3.7)
// ---------------------------------------------------------------------------

TEST_F(EngineSuggestTest, TextCommittedWithEnterIsSuggestedNextTime) {
    Press({"k", "a", "n", "Return"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かん");
    EXPECT_TRUE(LearningFileHasLine("かん\tかん\t1"));
    Press({"k", "a"});
    EXPECT_EQ(Suggestions(), (Texts{"かん"}));
}

// 記録は、候補を足さない。Space の変換の候補は、変わらない。
TEST_F(EngineSuggestTest, TextCommittedWithEnterAddsNothingToTheSpaceConversion) {
    TypeKanji();
    Press({"Return"});
    ASSERT_TRUE(LearningFileHasLine("かんじ\tかんじ\t1"));
    TypeKanji();
    Press({"space"});
    EXPECT_EQ(AllCandidateTexts().size(), 26u);
    EXPECT_EQ(SelectedCandidateText(), "漢字");
}

TEST_F(EngineSuggestTest, EnterDoesNotLearnTextWithLatinLetters) {
    TypeRomaji("arigat");  // 打ちかけの t が残る
    Press({"Return"});
    TypeHello();
    Press({"Return"});
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[0], "ありがt");
    EXPECT_EQ(commits_[1], "Hello");
    EXPECT_EQ(LearningContent(), "");
}

TEST_F(EngineSuggestTest, EnterDoesNotLearnTextWithADigit) {
    ConvertKanji();
    Press({"0", "k", "a"});
    ASSERT_EQ(PreeditText(), "０か");
    const std::string before = LearningContent();
    Press({"Return"});
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[1], "０か");
    EXPECT_EQ(LearningContent(), before);
}

TEST_F(EngineSuggestTest, EnterDoesNotLearnTextWithoutHiraganaOrWithOuterPunctuation) {
    const auto commit = [this](std::initializer_list<fcitx::KeySym> keys) {
        for (const fcitx::KeySym key : keys) {
            EXPECT_TRUE(SendKey(fcitx::Key(key)));
        }
        EXPECT_TRUE(SendKey("Return"));
    };
    commit({FcitxKey_minus});                                   // ー
    commit({FcitxKey_comma});                                   // 、
    commit({FcitxKey_comma, FcitxKey_a, FcitxKey_i});           // 、あい
    commit({FcitxKey_period, FcitxKey_a});                      // 。あ
    commit({FcitxKey_k, FcitxKey_a, FcitxKey_comma});           // か、
    commit({FcitxKey_k, FcitxKey_a, FcitxKey_period});          // か。
    commit({FcitxKey_k, FcitxKey_a, FcitxKey_question});        // か？
    commit({FcitxKey_k, FcitxKey_a, FcitxKey_exclam});          // か！
    ASSERT_EQ(commits_.size(), 8u);
    EXPECT_EQ(commits_[2], "、あい");
    EXPECT_EQ(commits_[5], "か。");
    EXPECT_EQ(LearningContent(), "");
}

// 途中の句読点と、かぎ括弧は、記録の妨げにならない。
TEST_F(EngineSuggestTest, EnterLearnsTextWithBracketsAndAnInnerComma) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_bracketleft)));
    Press({"a", "i"});
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_bracketright)));
    Press({"Return", "a"});
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));
    Press({"i", "Return"});
    EXPECT_TRUE(LearningFileHasLine("「あい」\t「あい」\t1"));
    EXPECT_TRUE(LearningFileHasLine("あ、い\tあ、い\t1"));
}

// 1024 バイトまで(ひらがな1文字は 3 バイト)。
TEST_F(EngineSuggestTest, EnterLearnsTextOfAtMost1024Bytes) {
    const auto repeated = [](int count) {
        std::string text;
        for (int i = 0; i < count; ++i) {
            text += "あ";
        }
        return text;
    };
    TypeRomaji(std::string(342, 'a'));
    Press({"Return"});
    EXPECT_EQ(LearningContent(), "");
    TypeRomaji(std::string(341, 'a'));
    Press({"Return"});
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[0], repeated(342));
    EXPECT_TRUE(LearningFileHasLine(repeated(341) + "\t" + repeated(341) + "\t1"));
    EXPECT_FALSE(LearningFileHasReading(repeated(342)));
}

// ---------------------------------------------------------------------------
// 個人用の辞書
// ---------------------------------------------------------------------------

TEST_F(EngineSuggestTest, AUserDictionaryWordIsShownFromThreeCharacters) {
    WriteUserDictionary("かんりしゃ /管理者テスト/\n");
    Press({"k", "a", "n"});
    EXPECT_FALSE(HasCandidates());
    Press({"r", "i"});
    EXPECT_EQ(Suggestions(), (Texts{"管理者テスト"}));
}

TEST_F(EngineSuggestTest, AUserDictionaryWordWrittenAfterStartIsShown) {
    Press({"a", "Escape"});  // エンジンを作らせる
    WriteUserDictionary("かんりしゃ /管理者テスト/\n");
    Press({"k", "a", "n", "r", "i"});
    EXPECT_EQ(Suggestions(), (Texts{"管理者テスト"}));
}

// 候補を作るたびに読み直す: 窓が出ている間の書き換えが、次のキーで出る。
TEST_F(EngineSuggestTest, AUserDictionaryChangeIsShownOnTheNextKey) {
    WriteUserDictionary("かんりしゃ /管理者テスト/\n");
    Press({"k", "a", "n", "r", "i"});
    ASSERT_EQ(Suggestions(), (Texts{"管理者テスト"}));
    WriteUserDictionary("かんりしゃ /書き換えたあとの管理者テスト/\n");
    Press({"Left"});
    EXPECT_EQ(Suggestions(), (Texts{"書き換えたあとの管理者テスト"}));
}

// ---------------------------------------------------------------------------
// パスワードの欄と、秘匿の欄
// ---------------------------------------------------------------------------

TEST_F(EngineSuggestTest, ASensitiveFieldShowsNothingAndLearnsNothing) {
    WriteKaLearning();
    inputContext_->setCapabilityFlags(fcitx::CapabilityFlag::Sensitive);
    Press({"k", "a", "n"});
    EXPECT_FALSE(HasCandidates());
    EXPECT_FALSE(SendShiftReturn());
    EXPECT_TRUE(SendKey("Tab"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "かん");
    const std::string before = LearningContent();
    Press({"j", "i", "space", "Return"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(LearningContent(), before);
}

// どの確定の方法でも、秘匿の欄では記録しない。欄の指定が無くなれば、また記録する。
TEST_F(EngineSuggestTest, ASensitiveFieldLearnsNothingFromAnyCommit) {
    WriteKaLearning();
    inputContext_->setCapabilityFlags(fcitx::CapabilityFlag::Sensitive);
    const std::string before = LearningContent();
    ConvertKanji();
    Press({"2"});  // 数字キー
    ConvertKanji();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_comma)));  // 句読点で確定
    Press({"Escape"});
    ConvertKanji();
    Press({"a", "Escape"});  // 英字で確定
    ConvertKanji();
    Click(1);                       // クリック(次の文節が無いので確定)
    Press({"k", "a", "n", "Return"});  // 変換せずに Enter
    ASSERT_EQ(commits_.size(), 5u);
    EXPECT_EQ(commits_[4], "かん");
    EXPECT_EQ(LearningContent(), before);
    inputContext_->setCapabilityFlags(fcitx::CapabilityFlags{});
    Press({"k", "a", "n", "Return"});
    EXPECT_TRUE(LearningFileHasLine("かん\tかん\t1"));
}

TEST_F(EngineSuggestTest, APasswordFieldLearnsNothing) {
    WriteKaLearning();
    fcitx::RawConfig config;
    config.setValueByPath("Behavior/AllowInputMethodForPassword", "True");
    instance_->globalConfig().load(config, true);
    inputContext_->setCapabilityFlags(fcitx::CapabilityFlag::Password);
    ASSERT_EQ(instance_->inputMethod(inputContext_), "kanade");
    const std::string before = LearningContent();
    ConvertKanji();
    Press({"Return"});
    Press({"k", "a", "n", "Return"});
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(LearningContent(), before);
}

// fcitx5 の初期設定では、パスワードの欄のキーは、IME に来ない。来る設定(AllowInputMethodForPassword)
// のときも、候補を出さない。
TEST_F(EngineSuggestTest, APasswordFieldShowsNothing) {
    WriteKaLearning();
    fcitx::RawConfig config;
    config.setValueByPath("Behavior/AllowInputMethodForPassword", "True");
    instance_->globalConfig().load(config, true);
    inputContext_->setCapabilityFlags(fcitx::CapabilityFlag::Password);
    ASSERT_EQ(instance_->inputMethod(inputContext_), "kanade");
    Press({"k", "a", "n"});
    EXPECT_EQ(PreeditText(), "かん");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(SendKey("Tab"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

// ---------------------------------------------------------------------------
// 本物の Mozc のデータがあるときの項目
// ---------------------------------------------------------------------------

class EngineSuggestRealDataTest : public EngineSuggestTest {
protected:
    static const char *DataDirectory() {
        const char *directory = std::getenv("KANADE_TEST_MOZC_DATA");
        return (directory != nullptr && directory[0] != '\0') ? directory : nullptr;
    }

    void SetUp() override {
        if (DataDirectory() == nullptr) {
            GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
        }
        EngineSuggestTest::SetUp();
    }

    void BeforeInstance() override {
        setenv("KANADE_MOZC_DATA", DataDirectory(), 1);
    }
};

TEST_F(EngineSuggestRealDataTest, TheRealtimeConversionAndTheDictionaryAreShown) {
    TypeRomaji("arigato");
    EXPECT_EQ(Suggestions(), (Texts{"ありがと", "ありがとうございます", "ありがとう"}));
    EXPECT_EQ(PreeditText(), "ありがと");
}

TEST_F(EngineSuggestRealDataTest, TheFirstCharacterShowsTheRealtimeConversion) {
    TypeRomaji("a");
    EXPECT_EQ(Suggestions(), (Texts{"あ"}));
}

TEST_F(EngineSuggestRealDataTest, ALearnedWordComesFirst) {
    WriteLearning("かんり\t監理\t1\n");
    TypeRomaji("kanri");
    EXPECT_EQ(Suggestions(), (Texts{"監理", "管理", "完了"}));
}

TEST_F(EngineSuggestRealDataTest, ASentenceIsShownAndShiftEnterCommitsAndLearnsIt) {
    TypeRomaji("watasihahonwoyomimasu");
    EXPECT_EQ(Suggestions(), (Texts{"私は本を読みます"}));
    EXPECT_TRUE(SendShiftReturn());
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "私は本を読みます");
    EXPECT_TRUE(LearningFileHasLine("わたしはほんをよみます\t私は本を読みます\t1"));
}

TEST_F(EngineSuggestRealDataTest, TabOpensMorePredictionsThatStartWithTheShownOnes) {
    TypeRomaji("kanri");
    const Texts shown = Suggestions();
    ASSERT_EQ(shown, (Texts{"管理", "完了", "管理者"}));
    Press({"Tab"});
    const Texts all = AllCandidateTexts();
    ASSERT_GT(all.size(), 3u);
    EXPECT_LE(all.size(), 100u);
    EXPECT_EQ(Texts(all.begin(), all.begin() + 3), shown);
    EXPECT_EQ(SelectedCandidateIndex(), 0);
}

TEST_F(EngineSuggestRealDataTest, ChoosingADictionaryPredictionLearnsItsWholeReading) {
    TypeRomaji("kanri");
    Press({"Tab", "Tab", "Return"});
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "完了");
    EXPECT_TRUE(LearningFileHasLine("かんりょう\t完了\t1"));
    EXPECT_FALSE(LearningFileHasReading("かんり"));
}

TEST_F(EngineSuggestRealDataTest, SpaceStillSplitsTheSentence) {
    TypeRomaji("oppaigasuitai");
    EXPECT_EQ(Suggestions(), (Texts{"おっぱいが衰退"}));
    Press({"space"});
    EXPECT_EQ(inputContext_->inputPanel().clientPreedit().size(), 2u);
    EXPECT_EQ(PreeditText(), "おっぱいが衰退");
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(SelectedCandidateText(), "おっぱいが");
    EXPECT_EQ(AuxUpText(), "");
}

// ===========================================================================
// 数字・記号・空白の段(Mozc に合わせる)。仕様は、この段の設計書(spec.md)。
// 確定の期待値は、commits_ で確かめる。
// ===========================================================================

class EngineSymbolTest : public EngineSuggestTest {
protected:
    bool SendSym(fcitx::KeySym sym) { return SendKey(fcitx::Key(sym)); }

    bool SendShiftSpace() {
        return SendKey(fcitx::Key(FcitxKey_space, fcitx::KeyState::Shift));
    }
};

// ---------------------------------------------------------------------------
// 記号: 句読点6キーと `-` 以外の全部 × 3状態
// ---------------------------------------------------------------------------

namespace {

const PunctuationKey kSymbolKeys[] = {
    {"QuoteDbl", FcitxKey_quotedbl, "”"},
    {"NumberSign", FcitxKey_numbersign, "＃"},
    {"Dollar", FcitxKey_dollar, "＄"},
    {"Percent", FcitxKey_percent, "％"},
    {"Ampersand", FcitxKey_ampersand, "＆"},
    {"Apostrophe", FcitxKey_apostrophe, "’"},
    {"ParenLeft", FcitxKey_parenleft, "（"},
    {"ParenRight", FcitxKey_parenright, "）"},
    {"Asterisk", FcitxKey_asterisk, "＊"},
    {"Plus", FcitxKey_plus, "＋"},
    {"Slash", FcitxKey_slash, "・"},
    {"Colon", FcitxKey_colon, "："},
    {"Semicolon", FcitxKey_semicolon, "；"},
    {"Less", FcitxKey_less, "＜"},
    {"Equal", FcitxKey_equal, "＝"},
    {"Greater", FcitxKey_greater, "＞"},
    {"At", FcitxKey_at, "＠"},
    {"Backslash", FcitxKey_backslash, "￥"},
    {"Yen", FcitxKey_yen, "￥"},
    {"AsciiCircum", FcitxKey_asciicircum, "＾"},
    {"Underscore", FcitxKey_underscore, "＿"},
    {"Grave", FcitxKey_grave, "｀"},
    {"BraceLeft", FcitxKey_braceleft, "｛"},
    {"Bar", FcitxKey_bar, "｜"},
    {"BraceRight", FcitxKey_braceright, "｝"},
    {"AsciiTilde", FcitxKey_asciitilde, "〜"},
};

}  // namespace

class EngineSymbolKeyTest : public EngineTest,
                            public ::testing::WithParamInterface<PunctuationKey> {};

TEST_P(EngineSymbolKeyTest, IdleSwallowsTheKeyAndPutsItInThePreedit) {
    const PunctuationKey &key = GetParam();
    EXPECT_TRUE(SendKey(fcitx::Key(key.sym)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), key.text);
}

TEST_P(EngineSymbolKeyTest, ComposingSwallowsTheKeyAndAddsItAfterTheHiragana) {
    const PunctuationKey &key = GetParam();
    TypeKanji();
    EXPECT_TRUE(SendKey(fcitx::Key(key.sym)));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), std::string("かんじ") + key.text);
}

TEST_P(EngineSymbolKeyTest, CandidatesCommitTheSelectionAndTheKeyStartsANewPreedit) {
    const PunctuationKey &key = GetParam();
    TypeKanji();
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey(fcitx::Key(key.sym)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_TRUE(LearningFileHasLine("かんじ\t漢字\t1"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), key.text);
}

INSTANTIATE_TEST_SUITE_P(Symbols, EngineSymbolKeyTest, ::testing::ValuesIn(kSymbolKeys),
                         PunctuationKeyName);

TEST_F(EngineSymbolTest, AShiftedSymbolGoesIntoThePreedit) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_parenleft, fcitx::KeyState::Shift)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_underscore, fcitx::KeyState::Shift)));
    EXPECT_EQ(PreeditText(), "（＿");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, EnterCommitsTheSymbolsInOneCommit) {
    TypeKanji();
    EXPECT_TRUE(SendSym(FcitxKey_slash));
    EXPECT_TRUE(SendSym(FcitxKey_asciitilde));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ・〜");
}

TEST_F(EngineSymbolTest, ZSlashMakesAMiddleDot) {
    Press({"z"});
    EXPECT_TRUE(SendSym(FcitxKey_slash));
    EXPECT_EQ(PreeditText(), "・");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, AnApostropheAfterAPendingTStillMakesTheForeignSound) {
    Press({"t"});
    EXPECT_TRUE(SendSym(FcitxKey_apostrophe));
    Press({"i"});
    EXPECT_EQ(PreeditText(), "てぃ");
}

TEST_F(EngineSymbolTest, SymbolsInEnglishModeStayHalfWidth) {
    TypeHello();
    EXPECT_TRUE(SendSym(FcitxKey_slash));
    EXPECT_TRUE(SendSym(FcitxKey_parenleft));
    EXPECT_TRUE(SendSym(FcitxKey_asciitilde));
    EXPECT_EQ(PreeditText(), "Hello/(~");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, ASymbolCommitsThePredictionAndStartsANewInput) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab"});
    EXPECT_TRUE(SendSym(FcitxKey_parenleft));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "（");
}

TEST_F(EngineSymbolTest, CtrlSlashAndCtrlDigitPassThrough) {
    EXPECT_FALSE(SendKey(fcitx::Key(FcitxKey_slash, fcitx::KeyState::Ctrl)));
    EXPECT_FALSE(SendKey(fcitx::Key(FcitxKey_1, fcitx::KeyState::Ctrl)));
    TypeKanji();
    EXPECT_FALSE(SendKey(fcitx::Key(FcitxKey_slash, fcitx::KeyState::Ctrl)));
    EXPECT_FALSE(SendKey(fcitx::Key(FcitxKey_1, fcitx::KeyState::Ctrl)));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
}

// ---------------------------------------------------------------------------
// 上段の数字
// ---------------------------------------------------------------------------

TEST_F(EngineSymbolTest, IdleTopRowDigitsGoIntoThePreeditAsFullWidth) {
    Press({"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"});
    EXPECT_EQ(PreeditText(), "１２３４５６７８９０");
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "１２３４５６７８９０");
    EXPECT_EQ(LearningContent(), "");
}

TEST_F(EngineSymbolTest, ADigitSettlesThePendingN) {
    Press({"k", "a", "n", "1"});
    EXPECT_EQ(PreeditText(), "かん１");
}

TEST_F(EngineSymbolTest, ADigitGoesInAtTheCursor) {
    TypeKanji();
    Press({"Left", "5"});
    EXPECT_EQ(PreeditText(), "かん５じ");
    EXPECT_EQ(PreeditCursor(), 9);
}

TEST_F(EngineSymbolTest, ADigitWhileTheWindowIsShownGoesIntoTheInputAndClosesIt) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    EXPECT_TRUE(SendKey("1"));
    EXPECT_EQ(PreeditText(), "かん１");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, ADigitInEnglishModeStaysHalfWidth) {
    EXPECT_TRUE(SendShift('H'));
    Press({"1", "a"});
    EXPECT_EQ(PreeditText(), "H1a");
}

// ---------------------------------------------------------------------------
// テンキー
// ---------------------------------------------------------------------------

TEST_F(EngineSymbolTest, IdleKeypadDigitsGoIntoThePreeditAsHalfWidth) {
    for (const fcitx::KeySym sym :
         {FcitxKey_KP_0, FcitxKey_KP_1, FcitxKey_KP_2, FcitxKey_KP_3, FcitxKey_KP_4,
          FcitxKey_KP_5, FcitxKey_KP_6, FcitxKey_KP_7, FcitxKey_KP_8, FcitxKey_KP_9}) {
        EXPECT_TRUE(SendSym(sym));
    }
    EXPECT_EQ(PreeditText(), "0123456789");
    EXPECT_TRUE(commits_.empty());
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "0123456789");
}

TEST_F(EngineSymbolTest, AKeypadDigitGoesIntoAnInputWithoutDigits) {
    TypeKanji();
    EXPECT_TRUE(SendSym(FcitxKey_KP_5));
    EXPECT_EQ(PreeditText(), "かんじ5");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, KeypadOperatorsGoIntoThePreeditAsHalfWidth) {
    for (const fcitx::KeySym sym :
         {FcitxKey_KP_Divide, FcitxKey_KP_Multiply, FcitxKey_KP_Subtract, FcitxKey_KP_Add,
          FcitxKey_KP_Decimal, FcitxKey_KP_Equal}) {
        EXPECT_TRUE(SendSym(sym));
    }
    EXPECT_EQ(PreeditText(), "/*-+.=");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, AKeypadOperatorWhileCandidatesCommitsAndStartsAHalfWidthInput) {
    ConvertKanji();
    EXPECT_TRUE(SendSym(FcitxKey_KP_Add));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "+");
}

TEST_F(EngineSymbolTest, AKeypadOperatorCommitsThePredictionAndStaysHalfWidth) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab"});
    EXPECT_TRUE(SendSym(FcitxKey_KP_Divide));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "/");
}

TEST_F(EngineSymbolTest, AKeypadOperatorInEnglishModeGoesBackToKana) {
    EXPECT_TRUE(SendShift('H'));
    EXPECT_TRUE(SendSym(FcitxKey_KP_Add));
    Press({"k", "a"});
    EXPECT_EQ(PreeditText(), "H+か");
}

// ---------------------------------------------------------------------------
// Space と Shift+Space
// ---------------------------------------------------------------------------

TEST_F(EngineSymbolTest, IdleSpaceCommitsAFullWidthSpace) {
    EXPECT_TRUE(SendKey("space"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "　");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(LearningContent(), "");
    EXPECT_FALSE(SendKey("Return"));  // 入力なしのまま
}

TEST_F(EngineSymbolTest, SpaceAfterACommitCommitsAFullWidthSpace) {
    TypeKanji();
    Press({"Return", "space"});
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[1], "　");
}

TEST_F(EngineSymbolTest, IdleShiftSpacePassesThrough) {
    EXPECT_FALSE(SendShiftSpace());
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "");
}

TEST_F(EngineSymbolTest, ShiftSpaceWhileComposingStartsTheConversion) {
    TypeKanji();
    EXPECT_TRUE(SendShiftSpace());
    ASSERT_TRUE(HasCandidates());
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(SelectedCandidateText(), "漢字");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, ShiftSpaceWhileTheWindowIsShownStartsTheConversion) {
    WriteKaLearning();
    TypeKanji();
    ASSERT_TRUE(HasSuggestions());
    EXPECT_TRUE(SendShiftSpace());
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(AllCandidateTexts().size(), 26u);
}

// 英字のモードでは、Shift+Space も Space と同じ(Mozc の session.cc の Session::Convert)。
TEST_F(EngineSymbolTest, ShiftSpaceOnAnEnglishWordAddsABlankLikeSpace) {
    TypeHello();
    EXPECT_TRUE(SendShiftSpace());
    EXPECT_EQ(PreeditText(), "Hello ");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, ShiftSpaceBeforeTheEndOfAnEnglishWordAddsABlankThere) {
    TypeHello();
    Press({"Left"});
    EXPECT_TRUE(SendShiftSpace());
    EXPECT_EQ(PreeditText(), "Hell o");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, ShiftSpaceAfterABlankRemovesItAndConverts) {
    TypeHello();
    Press({"space"});
    ASSERT_EQ(PreeditText(), "Hello ");
    EXPECT_TRUE(SendShiftSpace());
    EXPECT_EQ(AllCandidateTexts(), (Texts{"Hello"}));
    EXPECT_EQ(PreeditText(), "Hello");
}

TEST_F(EngineSymbolTest, ShiftSpaceWhileCandidatesSelectsThePreviousOne) {
    ConvertKanji();
    Press({"space"});
    ASSERT_EQ(SelectedCandidateIndex(), 1);
    EXPECT_TRUE(SendShiftSpace());
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_TRUE(SendShiftSpace());  // 先頭の前 = 最後の候補
    EXPECT_EQ(SelectedCandidateIndex(), 25);
    EXPECT_EQ(PreeditText(), "カンジ");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, ShiftSpaceInThePredictionsSelectsThePreviousOne) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab", "Tab"});
    ASSERT_EQ(SelectedCandidateText(), "感謝");
    EXPECT_TRUE(SendShiftSpace());
    EXPECT_EQ(SelectedCandidateText(), "漢字");
    EXPECT_EQ(PreeditText(), "漢字");
    EXPECT_TRUE(commits_.empty());
}

// ---------------------------------------------------------------------------
// 点検で足した項目: 記号 × 予測の一覧、英字の変換中、z と ' のまわり
// ---------------------------------------------------------------------------

class EngineSymbolPredictionKeyTest : public EngineSymbolTest,
                                      public ::testing::WithParamInterface<PunctuationKey> {};

TEST_P(EngineSymbolPredictionKeyTest, TheKeyCommitsThePredictionAndStartsANewPreedit) {
    const PunctuationKey &key = GetParam();
    WriteKaLearning();
    Press({"k", "a", "n", "Tab"});
    EXPECT_TRUE(SendSym(key.sym));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_TRUE(LearningFileHasLine("かんじ\t漢字\t4"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), key.text);
}

// サジェストの窓が出ているときも、入力中と同じ(確定せず、入力に足す)。記号があると窓は閉じる。
TEST_P(EngineSymbolPredictionKeyTest, TheKeyGoesIntoTheInputWhileTheWindowIsShown) {
    const PunctuationKey &key = GetParam();
    WriteKaLearning();
    TypeKanji();
    ASSERT_TRUE(HasSuggestions());
    EXPECT_TRUE(SendSym(key.sym));
    EXPECT_TRUE(commits_.empty());
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), std::string("かんじ") + key.text);
}

INSTANTIATE_TEST_SUITE_P(Symbols, EngineSymbolPredictionKeyTest,
                         ::testing::ValuesIn(kSymbolKeys), PunctuationKeyName);

TEST_F(EngineSymbolTest, ASymbolWhileAnEnglishWordIsConvertedCommitsItAndIsFullWidth) {
    TypeHello();
    Press({"space", "space"});
    ASSERT_EQ(AllCandidateTexts(), (Texts{"Hello"}));
    EXPECT_TRUE(SendSym(FcitxKey_parenleft));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "Hello");
    EXPECT_EQ(PreeditText(), "（");
}

TEST_F(EngineSymbolTest, ZSlashAfterAConversionMakesAMiddleDotInTheNewInput) {
    ConvertKanji();
    Press({"z"});
    EXPECT_TRUE(SendSym(FcitxKey_slash));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "・");
}

TEST_F(EngineSymbolTest, ZSlashAfterThePredictionsMakesAMiddleDotInTheNewInput) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab", "z"});
    EXPECT_TRUE(SendSym(FcitxKey_slash));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "・");
}

// `/` に Shift が要る配列でも、z のあとは中黒。
TEST_F(EngineSymbolTest, ZAndAShiftedSlashMakesAMiddleDot) {
    Press({"z"});
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_slash, fcitx::KeyState::Shift)));
    EXPECT_EQ(PreeditText(), "・");
}

// US 配列の Shift+`/` は `?`。表に `z?` は無いので、z が残って ？ が入る。
TEST_F(EngineSymbolTest, ZAndAQuestionMarkKeepsTheZ) {
    Press({"z"});
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_question, fcitx::KeyState::Shift)));
    EXPECT_EQ(PreeditText(), "z？");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, AnApostropheAfterAPendingDStillMakesTheForeignSound) {
    Press({"d"});
    EXPECT_TRUE(SendSym(FcitxKey_apostrophe));
    Press({"i"});
    EXPECT_EQ(PreeditText(), "でぃ");
}

// ---------------------------------------------------------------------------
// 点検で足した項目: テンキーの記号(7キー × 各状態)と、予測の一覧のテンキーの数字
// ---------------------------------------------------------------------------

namespace {

const PunctuationKey kKeypadOperatorKeys[] = {
    {"Divide", FcitxKey_KP_Divide, "/"},     {"Multiply", FcitxKey_KP_Multiply, "*"},
    {"Subtract", FcitxKey_KP_Subtract, "-"}, {"Add", FcitxKey_KP_Add, "+"},
    {"Decimal", FcitxKey_KP_Decimal, "."},   {"Equal", FcitxKey_KP_Equal, "="},
};

}  // namespace

class EngineKeypadOperatorTest : public EngineSymbolTest,
                                 public ::testing::WithParamInterface<PunctuationKey> {};

TEST_P(EngineKeypadOperatorTest, IdleAddsTheHalfWidthCharacter) {
    const PunctuationKey &key = GetParam();
    EXPECT_TRUE(SendSym(key.sym));
    EXPECT_EQ(PreeditText(), key.text);
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_P(EngineKeypadOperatorTest, ComposingAddsTheHalfWidthCharacter) {
    const PunctuationKey &key = GetParam();
    TypeKanji();
    EXPECT_TRUE(SendSym(key.sym));
    EXPECT_EQ(PreeditText(), std::string("かんじ") + key.text);
    EXPECT_TRUE(commits_.empty());
}

TEST_P(EngineKeypadOperatorTest, WhileTheWindowIsShownAddsTheCharacterAndClosesIt) {
    const PunctuationKey &key = GetParam();
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    EXPECT_TRUE(SendSym(key.sym));
    EXPECT_EQ(PreeditText(), std::string("かん") + key.text);
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_P(EngineKeypadOperatorTest, WhileCandidatesCommitsAndStartsAHalfWidthInput) {
    const PunctuationKey &key = GetParam();
    ConvertKanji();
    EXPECT_TRUE(SendSym(key.sym));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), key.text);
}

TEST_P(EngineKeypadOperatorTest, InThePredictionsCommitsAndStartsAHalfWidthInput) {
    const PunctuationKey &key = GetParam();
    WriteKaLearning();
    Press({"k", "a", "n", "Tab"});
    EXPECT_TRUE(SendSym(key.sym));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), key.text);
}

TEST_P(EngineKeypadOperatorTest, InEnglishModeAddsTheCharacterAndGoesBackToKana) {
    const PunctuationKey &key = GetParam();
    TypeHello();
    EXPECT_TRUE(SendSym(key.sym));
    Press({"k", "a"});
    EXPECT_EQ(PreeditText(), std::string("Hello") + key.text + "か");
}

INSTANTIATE_TEST_SUITE_P(KeypadOperators, EngineKeypadOperatorTest,
                         ::testing::ValuesIn(kKeypadOperatorKeys), PunctuationKeyName);

TEST_F(EngineSymbolTest, AKeypadDigitOnlyMovesTheSelectionInThePredictions) {
    WriteKaLearning();
    Press({"k", "a", "Tab"});
    EXPECT_TRUE(SendSym(FcitxKey_KP_4));
    EXPECT_EQ(SelectedCandidateIndex(), 3);
    EXPECT_EQ(PreeditText(), "考え");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, AKeypadDigitOutOfThePageCommitsThePredictionAndStaysHalfWidth) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab"});
    EXPECT_TRUE(SendSym(FcitxKey_KP_9));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "9");
    EXPECT_FALSE(HasCandidates());
}

TEST_F(EngineSymbolTest, AKeypadZeroOutOfThePageCommitsTheSelectedPrediction) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab", "Tab"});
    EXPECT_TRUE(SendSym(FcitxKey_KP_0));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "感謝");
    EXPECT_EQ(PreeditText(), "0");
    EXPECT_FALSE(HasCandidates());
}

// 変換中の、ページにある番号は、テンキーでも選択(入力には足さない)。
TEST_F(EngineSymbolTest, AKeypadDigitSelectsTheCandidateInTheConversion) {
    ConvertKanji();
    EXPECT_TRUE(SendSym(FcitxKey_KP_2));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "幹事");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
}

// ---------------------------------------------------------------------------
// 点検で足した項目: 修飾キーと、CapsLock・NumLock
// ---------------------------------------------------------------------------

TEST_F(EngineSymbolTest, CtrlAltAndSuperKeysPassThrough) {
    const fcitx::KeySym keys[] = {FcitxKey_slash, FcitxKey_numbersign, FcitxKey_1,
                                  FcitxKey_KP_1, FcitxKey_KP_Add};
    const fcitx::KeyState modifiers[] = {fcitx::KeyState::Ctrl, fcitx::KeyState::Alt,
                                         fcitx::KeyState::Super};
    const auto expectAllPass = [&]() {
        for (const fcitx::KeyState modifier : modifiers) {
            for (const fcitx::KeySym sym : keys) {
                EXPECT_FALSE(SendKey(fcitx::Key(sym, modifier)))
                    << static_cast<int>(sym) << " " << static_cast<int>(modifier);
            }
        }
    };
    expectAllPass();
    EXPECT_EQ(PreeditText(), "");
    TypeKanji();
    expectAllPass();
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
}

// Space は、Alt だけを確かめる(Ctrl+Space と Super+Space は、fcitx5 の既定のショートカット)。
TEST_F(EngineSymbolTest, AltSpaceAndAltShiftSpacePassThrough) {
    const fcitx::Key altSpace(FcitxKey_space, fcitx::KeyState::Alt);
    const fcitx::Key altShiftSpace(
        FcitxKey_space, fcitx::KeyStates{fcitx::KeyState::Alt, fcitx::KeyState::Shift});
    EXPECT_FALSE(SendKey(altSpace));
    EXPECT_FALSE(SendKey(altShiftSpace));
    TypeKanji();
    EXPECT_FALSE(SendKey(altSpace));
    EXPECT_FALSE(SendKey(altShiftSpace));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, CapsLockAndNumLockDoNotStopSymbolsAndDigits) {
    for (const fcitx::KeyState lock :
         {fcitx::KeyState::CapsLock, fcitx::KeyState::NumLock}) {
        for (const fcitx::KeySym sym :
             {FcitxKey_slash, FcitxKey_1, FcitxKey_KP_1, FcitxKey_KP_Add}) {
            EXPECT_TRUE(SendKey(fcitx::Key(sym, lock))) << static_cast<int>(sym);
        }
    }
    EXPECT_EQ(PreeditText(), "・１1+・１1+");
    EXPECT_TRUE(commits_.empty());
}

TEST_F(EngineSymbolTest, SpaceWithCapsLockOrNumLockCommitsAFullWidthSpace) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_space, fcitx::KeyState::CapsLock)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_space, fcitx::KeyState::NumLock)));
    EXPECT_EQ(commits_, (Texts{"　", "　"}));
}

TEST_F(EngineSymbolTest, ShiftSpaceWithLocksIsStillShiftSpace) {
    const fcitx::Key locked(
        FcitxKey_space, fcitx::KeyStates{fcitx::KeyState::Shift, fcitx::KeyState::CapsLock,
                                         fcitx::KeyState::NumLock});
    EXPECT_FALSE(SendKey(locked));  // 入力なし: 素通し
    EXPECT_TRUE(commits_.empty());
    ConvertKanji();
    Press({"space"});
    ASSERT_EQ(SelectedCandidateIndex(), 1);
    EXPECT_TRUE(SendKey(locked));  // 候補表示中: 前の候補
    EXPECT_EQ(SelectedCandidateIndex(), 0);
}

// ---------------------------------------------------------------------------
// 記号を含む文字列は、Enter で学習しない(ime-project-suggest.md の条件: 文字が、
// ひらがな、ー、、。？！「」 だけ)
// ---------------------------------------------------------------------------

TEST_F(EngineSymbolTest, EnterDoesNotLearnTextWithAFullWidthSymbol) {
    TypeKanji();
    EXPECT_TRUE(SendSym(FcitxKey_numbersign));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ＃");
    EXPECT_EQ(LearningContent(), "");
}

TEST_F(EngineSymbolTest, EnterDoesNotLearnTextWithAKeypadOperator) {
    TypeKanji();
    EXPECT_TRUE(SendSym(FcitxKey_KP_Add));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ+");
    EXPECT_EQ(LearningContent(), "");
}

TEST_F(EngineSymbolTest, EnterDoesNotLearnTextWithAMiddleDot) {
    TypeKanji();
    EXPECT_TRUE(SendSym(FcitxKey_slash));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ・");
    EXPECT_EQ(LearningContent(), "");
}

TEST_F(EngineSymbolTest, EnterDoesNotLearnTextWithAWaveDash) {
    TypeKanji();
    EXPECT_TRUE(SendSym(FcitxKey_asciitilde));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ〜");
    EXPECT_EQ(LearningContent(), "");
}

// 記録する側: ー と、途中の 。？！ は、記録の妨げにならない(、と「」は、
// EnterLearnsTextWithBracketsAndAnInnerComma が確かめる)。
TEST_F(EngineSymbolTest, EnterLearnsTextWithALongVowelMarkAndInnerPunctuation) {
    Press({"a"});
    EXPECT_TRUE(SendSym(FcitxKey_minus));
    Press({"Return"});
    for (const fcitx::KeySym sym :
         {FcitxKey_period, FcitxKey_question, FcitxKey_exclam}) {
        Press({"a"});
        EXPECT_TRUE(SendSym(sym));
        Press({"i", "Return"});
    }
    ASSERT_EQ(commits_.size(), 4u);
    EXPECT_TRUE(LearningFileHasLine("あー\tあー\t1"));
    EXPECT_TRUE(LearningFileHasLine("あ。い\tあ。い\t1"));
    EXPECT_TRUE(LearningFileHasLine("あ？い\tあ？い\t1"));
    EXPECT_TRUE(LearningFileHasLine("あ！い\tあ！い\t1"));
}

// ---------------------------------------------------------------------------
// テンキーの Enter(KP_Enter)と KP_Separator は、普段の Enter と同じ
// (Mozc の fcitx_key_translator.cc、key_event_util.cc)
// ---------------------------------------------------------------------------

class EngineKeypadEnterTest : public EngineSymbolTest,
                              public ::testing::WithParamInterface<fcitx::KeySym> {};

TEST_P(EngineKeypadEnterTest, WithoutInputIsPassedThrough) {
    EXPECT_FALSE(SendSym(GetParam()));
    EXPECT_TRUE(commits_.empty());
    EXPECT_EQ(PreeditText(), "");
}

TEST_P(EngineKeypadEnterTest, WhileComposingCommitsAndLearns) {
    TypeKanji();
    EXPECT_TRUE(SendSym(GetParam()));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "かんじ");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_TRUE(LearningFileHasLine("かんじ\tかんじ\t1"));
}

TEST_P(EngineKeypadEnterTest, WhileCandidatesCommitsTheSelectedOne) {
    ConvertKanji();
    EXPECT_TRUE(SendSym(GetParam()));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
}

TEST_P(EngineKeypadEnterTest, WithShiftCommitsTheFirstSuggestion) {
    WriteKaLearning();
    Press({"k", "a", "n"});
    ASSERT_TRUE(HasSuggestions());
    EXPECT_TRUE(SendKey(fcitx::Key(GetParam(), fcitx::KeyState::Shift)));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "漢字");
    EXPECT_FALSE(HasCandidates());
}

// Shift 付きは、普段の Shift+Enter と同じ: 窓が無い入力中、変換中、予測の一覧では素通し。
TEST_P(EngineKeypadEnterTest, WithShiftWithoutTheWindowIsPassedThrough) {
    TypeKanji();
    ASSERT_FALSE(HasCandidates());
    EXPECT_FALSE(SendKey(fcitx::Key(GetParam(), fcitx::KeyState::Shift)));
    EXPECT_EQ(PreeditText(), "かんじ");
    EXPECT_TRUE(commits_.empty());
}

TEST_P(EngineKeypadEnterTest, WithShiftInTheConversionIsPassedThrough) {
    ConvertKanji();
    EXPECT_FALSE(SendKey(fcitx::Key(GetParam(), fcitx::KeyState::Shift)));
    EXPECT_EQ(SelectedCandidateIndex(), 0);
    EXPECT_EQ(PreeditText(), "漢字");
    EXPECT_TRUE(commits_.empty());
}

TEST_P(EngineKeypadEnterTest, WithShiftInThePredictionsIsPassedThrough) {
    WriteKaLearning();
    Press({"k", "a", "n", "Tab", "Tab"});
    EXPECT_FALSE(SendKey(fcitx::Key(GetParam(), fcitx::KeyState::Shift)));
    EXPECT_EQ(SelectedCandidateText(), "感謝");
    EXPECT_EQ(PreeditText(), "感謝");
    EXPECT_TRUE(commits_.empty());
}

INSTANTIATE_TEST_SUITE_P(KeypadEnterKeys, EngineKeypadEnterTest,
                         ::testing::Values(FcitxKey_KP_Enter, FcitxKey_KP_Separator));

// ===========================================================================
// 数字のあとの読点・句点・長音と、数字・記号を含む入力の Space(実装: ime-20261129)。
// 仕様: ~/opencode-reports/spec-draft.md の 2.・3.・5.。数字のあとの 、 。 ー を、入力中の表示で
// ， ． − に直し(Mozc の Composer::TransformCharactersForNumbers と同じ)、Space の変換の読みを
// 半角にする。候補の無い入力は、読み(半角)ではなく、表示の字を確定する(3.6)。
// 上段の数字は全角、テンキーの数字・記号は半角で、入力中の文字列に入る(2026-11-28 の段)。
// ===========================================================================

class EngineNumberTransformTest : public EngineSuggestTest {
protected:
    // 上段の数字(かなのモード。全角)・句読点6キー・ー を、1キーずつ送る。
    void TypeTopRow(const std::string &keys) {
        for (const char key : keys) {
            EXPECT_TRUE(SendKey(std::string(1, key))) << key;
        }
    }

    // 入力中の文字列を消す。エンジンに、入力の終わりを告げる(reset は、入力中の文字列を消す)。
    // inputContext_->reset() は、エンジンの reset と、パネルのリセットを呼ぶ。
    void ClearInput() {
        inputContext_->reset();
        EXPECT_EQ(PreeditText(), "");
        EXPECT_FALSE(HasCandidates());
    }
};

// 本物の Mozc のデータが要る項目。エンジンは KANADE_MOZC_DATA を読むが、EngineTest::SetUp が
// それを消すので、BeforeInstance で設定する(EngineSuggestRealDataTest と同じ作り)。
// (2026-11-29 の点検の直し。TheCandidateOfAKanaAndASign は、前の版では EngineNumberTransformTest に
// 置いてあったので、KANADE_TEST_MOZC_DATA を渡しても、エンジンがデータを読み込まなかった
// (文の変換器が無いまま)。この fixture に移した。)
class EngineNumberTransformRealDataTest : public EngineNumberTransformTest {
protected:
    static const char *DataDirectory() {
        const char *directory = std::getenv("KANADE_TEST_MOZC_DATA");
        return (directory != nullptr && directory[0] != '\0') ? directory : nullptr;
    }

    void SetUp() override {
        if (DataDirectory() == nullptr) {
            GTEST_SKIP() << "KANADE_TEST_MOZC_DATA is not set";
        }
        EngineNumberTransformTest::SetUp();
    }

    void BeforeInstance() override {
        setenv("KANADE_MOZC_DATA", DataDirectory(), 1);
    }
};

// 上段の数字と、句読点6キー(, .)と、ー は、入力中の文字列に入る。表示は、数字のあとの字だけ直す。
TEST_F(EngineNumberTransformTest, TheTypedNumbersGetTheCommaPeriodAndMinus) {
    TypeTopRow("1.5");
    EXPECT_EQ(PreeditText(), "１．５");
    ClearInput();

    TypeTopRow("1,000");
    EXPECT_EQ(PreeditText(), "１，０００");
    ClearInput();

    TypeTopRow("-1");
    EXPECT_EQ(PreeditText(), "−１");
    ClearInput();

    // 英数字が無ければ、直さない(あー)。
    TypeTopRow("a-");
    EXPECT_EQ(PreeditText(), "あー");
}

// テンキーの数字と記号は、半角のセル。、 。 が無いので、直さない。
TEST_F(EngineNumberTransformTest, TheKeypadNumbersStayHalfWidth) {
    for (const fcitx::KeySym sym : {FcitxKey_KP_1, FcitxKey_KP_Decimal, FcitxKey_KP_5}) {
        EXPECT_TRUE(SendKey(fcitx::Key(sym)));
    }
    EXPECT_EQ(PreeditText(), "1.5");

    ClearInput();
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_KP_Subtract)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_KP_1)));
    EXPECT_EQ(PreeditText(), "-1");
}

// 3.6 の確定の枝: 1文節で候補が無いときは、読み(半角の 1.5)ではなく、表示の字(１．５)を確定する。
// 1.5 は、辞書に語が無く(D9 で、文の変換を使わない。結論の先頭「1」が、読みの「1」と同じ)、
// カタカナも付かない(かなを含まない)ので、候補が無い。
TEST_F(EngineNumberTransformTest, AnInputWithoutCandidatesIsCommittedAsItIsShown) {
    TypeTopRow("1.5");
    ASSERT_EQ(PreeditText(), "１．５");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "１．５");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "");
}

// 数字を含む入力は、サジェストの窓を出さない(2026-11-27 の段と同じ。D14)。表示は、直す字(ー 、 。)が
// 無いので、今と同じ。
TEST_F(EngineNumberTransformTest, AReadingWithDigitsIsNotSuggested) {
    TypeTopRow("1");
    EXPECT_TRUE(SendKey("k"));
    EXPECT_TRUE(SendKey("a"));
    EXPECT_EQ(PreeditText(), "１か");
    EXPECT_FALSE(HasSuggestions());
}

// 全角の ? だけの Space(実装: ime-20261129。spec-draft.md 2.2・3.6・D8・D13)。読みは半角の ?。
// 1文字で、IsEligibleReading の字に無いので、文の変換の対象でない。辞書には ? /？/ が在る
// (SKK-JISYO.L)ので、候補は ？ の1件。確定する字は全角の ？。学習のキーは半角の読み ?。
// (2026-11-29 に書き直した。前の版は、最初の Space で ？ が入る前提だった。？ は句読点6キーの
// 1つで、入力中は確定しない。ime-project-punct-nav.md 10.2。)
TEST_F(EngineNumberTransformTest, TheQuestionMarkAloneIsStillCommitted) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_question)));
    ASSERT_EQ(PreeditText(), "？");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_EQ(AllCandidateTexts(), (Texts{"？"}));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "？");
    EXPECT_TRUE(LearningFileHasLine("?\t？\t1"));
}

// かなと記号(かんじ（）の Space(実装: ime-20261129。spec-draft.md 2.2・3.2・D8〜D9)。
// 読みは、半角にした かんじ(。文の変換の結論(感じ()が、読みの先頭(か)と違うので、文の変換を使う。
// 切れ方は [かんじ][ (] の2文節(参照実装と SKK 込みの実測。設計書 7.。golden の 「」 も独立の文節)。
// 変換中の preedit と候補は、半角の ( を使う。全角の （ は、入力中の表示だけ。
// 本物の Mozc のデータが無ければ、fixture の SetUp が GTEST_SKIP()。
// (2026-11-29 に書き直した。前の版は、1文節で先頭が 感じ( の前提だった。括弧開は独立の文節になる。)
// (2026-11-29 の点検の直し: fixture を EngineNumberTransformRealDataTest に移した。前の fixture は
// エンジンに KANADE_MOZC_DATA を渡さないので、文の変換器が無いままだった。)
TEST_F(EngineNumberTransformRealDataTest, TheCandidateOfAKanaAndASign) {
    TypeRomaji("kanji");
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_parenleft)));
    ASSERT_EQ(PreeditText(), "かんじ（");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    // 変換中の preedit は、文節の表記(感じ + ()。
    EXPECT_EQ(PreeditText(), "感じ(");
    // フォーカス中の文節(かんじ)の候補。最良経路の表記(感じ)が先頭。カタカナは カンジ。
    const std::vector<std::string> texts = AllCandidateTexts();
    ASSERT_FALSE(texts.empty());
    EXPECT_EQ(texts.front(), "感じ");
    EXPECT_NE(std::find(texts.begin(), texts.end(), "カンジ"), texts.end());
    for (const std::string &text : texts) {
        EXPECT_EQ(text.find("（"), std::string::npos) << text;
    }
    // 次の文節( ( )の候補。先頭は、最良経路の表記(半角の ()。辞書には ( /（/［/『/【/〔/ が
    // 在る(SKK-JISYO.L 16488行)。カタカナは、読みと同じなので付かない。
    EXPECT_TRUE(SendKey("Right"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_EQ(AllCandidateTexts(), (Texts{"(", "（", "［", "『", "【", "〔"}));
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "かんじ（");
}

// かんじ（ の変換の確定の字と学習の行(実装: ime-20261129。spec-draft.md 3.7・D13。
// 2026-11-29 の点検の足し)。確定は、選んだ候補の表記(文節の表記)。入力中の表示は全角の （ でも、
// 変換の候補と確定は半角の ( (最良経路の表記)。学習のキーは、半角になった文節の読み。
// 学習の行は、確定した候補の表記(既定の選択は先頭。ConversionSession::Result → SurfaceOf。
// src/ConversionSession.cpp:87-92・117-131)。Mozc は変換用の幅(LAST_FORM)で全角の （ に
// なりうるので、この違いは設計書 9. の既知の制限。
TEST_F(EngineNumberTransformRealDataTest, TheCommitOfAKanaAndASign) {
    TypeRomaji("kanji");
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_parenleft)));
    ASSERT_EQ(PreeditText(), "かんじ（");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_EQ(PreeditText(), "感じ(");
    EXPECT_TRUE(SendKey("Right"));  // ( の文節へ。既定の選択は先頭の半角 ( 。
    ASSERT_TRUE(HasCandidates());
    EXPECT_TRUE(SendKey("Return"));  // Enter は、全文節を確定する。
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "感じ(");
    EXPECT_EQ(PreeditText(), "");
    EXPECT_FALSE(HasCandidates());
    EXPECT_TRUE(LearningFileHasLine("かんじ\t感じ\t1"));
    EXPECT_TRUE(LearningFileHasLine("(\t(\t1"));
    EXPECT_FALSE(LearningFileHasReading("（"));  // 全角の読みはキーにならない。
}

// 半角にした読みが、辞書に1語として載っているとき(実装: ime-20261129。spec-draft.md 3.5・D4)。
// 12 は、全角の １２ では辞書に当たらなかった(読みが全角だったため)。半角の 12 なら、十二 が引ける。
TEST_F(EngineNumberTransformTest, TheDictionaryWordOfAHalfWidthReading) {
    TypeTopRow("12");
    EXPECT_EQ(PreeditText(), "１２");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_EQ(AllCandidateTexts(), (Texts{"十二", "トウェルブ", "トウェルヴ", "twelve"}));
    EXPECT_TRUE(SendKey("Escape"));
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "１２");
}

// Enter の確定も、読み(半角の 1.5)ではなく、表示の字(１．５)(実装: ime-20261129。spec-draft.md 3.7)。
// 学習の条件は表示の字で見るので、数字と ． を含む １．５ は、記録しない(今と同じ結果)。
TEST_F(EngineNumberTransformTest, TheEnterCommitsTheShownText) {
    TypeTopRow("1.5");
    ASSERT_EQ(PreeditText(), "１．５");
    const std::string before = LearningContent();
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "１．５");
    EXPECT_EQ(LearningContent(), before);
}

// ？？ の Space(実装: ime-20261129。spec-draft.md 3.8 の 2.・3.6。2026-11-29 の点検の足し)。
// 読みは半角の ??。入口の対象でなく(? は許さない。D8)、辞書に ?? の語も無く、カタカナも
// 読みと同じなので付かない → 候補0件 → 確定の枝で、表示の字 ？？ を確定する。
// 前の段(読み ？？)は、句読点だけの候補の窓が出ていた。学習には載らない(確定の枝は記録しない)。
TEST_F(EngineNumberTransformTest, TheDoubleQuestionMarkIsCommittedAsShown) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_question)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_question)));
    ASSERT_EQ(PreeditText(), "？？");
    const std::string before = LearningContent();
    EXPECT_TRUE(SendKey("space"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "？？");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "");
    EXPECT_EQ(LearningContent(), before);
}

// ！！ の Space(実装: ime-20261129。spec-draft.md 3.8 の 2.。2026-11-29 の点検の足し)。
// 読みは半角の !!。辞書に !! /！！/ が在る(SKK-JISYO.L:16029)ので、候補は ！！ の1件。
// 学習のキーは半角の !!。前の段(読み ！！)は、句読点だけの文節として記録しなかった。
TEST_F(EngineNumberTransformTest, TheDoubleExclamationIsADictionaryWord) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_exclam)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_exclam)));
    ASSERT_EQ(PreeditText(), "！！");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_EQ(AllCandidateTexts(), (Texts{"！！"}));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "！！");
    EXPECT_TRUE(LearningFileHasLine("!!\t！！\t1"));
    EXPECT_FALSE(LearningFileHasReading("！"));
}

// かんし？ の Space(実装: ime-20261129。spec-draft.md 3.8 の 3.・9. の 1.。
// 2026-11-29 の点検の足し)。読みは かんし?。? が入口の字に無い(D8)ので、文の変換に
// ならない。辞書の語も無いので、カタカナの カンシ? だけになる。前の段(読み かんし？)は、
// 文の変換で 監視 などが出ていた。カタカナは学習に記録しない。
TEST_F(EngineNumberTransformTest, TheReadingWithAHalfWidthQuestionIsNotASentence) {
    TypeRomaji("kanshi");
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_question)));
    ASSERT_EQ(PreeditText(), "かんし？");
    const std::string before = LearningContent();
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_EQ(AllCandidateTexts(), (Texts{"カンシ?"}));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "カンシ?");
    EXPECT_TRUE(LearningFileHasLine("かんし?\tカンシ?\t1"));
}

// 半角の数字のセル(テンキー)と、全角の 。(かなのモードの . キー)の直し
// (実装: ime-20261129。spec-draft.md 2.1・2.2。2026-11-29 の点検の足し)。
// テンキーの数字は半角のセル。そのあとの 。 も、直前の字が数字(半角も NUMBER。
// base/util.cc:812-820)なら ． に直す。読みは半角の 1.5 になり、候補が無いので、
// 確定の枝は表示の字 1．5 を確定する。
// (点検の報告は「英字のモードの数字」の道を書いていたが、英字のモードの , . は半角のセルに
// なる(ACommaInAnEnglishWordStaysHalfWidth)ので、全角の 。 は来ない。半角のセルと全角の 。 が
// 混ざる道は、テンキーの数字 → かなのモードの句読点。)
TEST_F(EngineNumberTransformTest, TheHalfWidthDigitCellGetsTheFullwidthPeriod) {
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_KP_1)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_period)));
    EXPECT_TRUE(SendKey(fcitx::Key(FcitxKey_KP_5)));
    EXPECT_EQ(PreeditText(), "1．5");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "1．5");
    EXPECT_FALSE(HasCandidates());
    EXPECT_EQ(PreeditText(), "");
}

// 数字だけの読みの末尾の , .(実装: ime-20261129。spec-draft.md 3.8 の 4.・3.6。
// 2026-11-29 の点検の足し)。1, の読みは "1,"。入口の対象だが、結論の先頭が読みと同じで
// 文の変換を使わない(D9)。辞書の語も無く、カタカナも読みと同じなので付かない → 候補0件 →
// 確定の枝で、表示の字 １， を確定する。1. も同じ(１．)。
// 半角の . の文節(句読点だけの文節の扱いが掛からない道)は、D9 のもとでは 1. には現れない
// (文節に切らない)。半角の記号の文節は、かんじ( の ( の文節が確かめる。
TEST_F(EngineNumberTransformTest, TheTrailingCommaAndPeriodAfterADigitAreCommittedAsShown) {
    TypeTopRow("1,");
    ASSERT_EQ(PreeditText(), "１，");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "１，");
    EXPECT_FALSE(HasCandidates());

    ClearInput();
    TypeTopRow("1.");
    ASSERT_EQ(PreeditText(), "１．");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[1], "１．");
    EXPECT_FALSE(HasCandidates());
}

// 変換の確定の学習のキーが、半角になること(実装: ime-20261129。spec-draft.md 3.7・D13。
// 2026-11-29 の点検の足し)。12 の Space は、半角の読み 12 が辞書に当たる(3.5)。
// Enter で先頭の 十二 を確定すると、学習のキーは半角の 12(全角の １２ ではない)。
TEST_F(EngineNumberTransformTest, TheConversionCommitLearnsTheHalfWidthReading) {
    TypeTopRow("12");
    ASSERT_EQ(PreeditText(), "１２");
    EXPECT_TRUE(SendKey("space"));
    ASSERT_TRUE(HasCandidates());
    EXPECT_EQ(AllCandidateTexts(), (Texts{"十二", "トウェルブ", "トウェルヴ", "twelve"}));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "十二");
    EXPECT_TRUE(LearningFileHasLine("12\t十二\t1"));
    EXPECT_FALSE(LearningFileHasReading("１２"));
}

// ---------------------------------------------------------------------------
// プロジェクト名リネームの受け入れテスト(L3)。
// 仕様は ~/Documents/Obsidian/LifeVault/22_設計書/ime-rename-kanade.md を参照。
// 新しいアドオン名 "kanade"、新しい環境変数 KANADE_DICTIONARY・KANADE_MOZC_DATA、
// 新しいデータディレクトリ $XDG_DATA_HOME/kanade/ が機能することを確かめる。
// ---------------------------------------------------------------------------

class KanadeRenameEngineTest : public ::testing::Test {
protected:
    void SetUp() override {
        temporaryDirectory_ = MakeTemporaryDirectory();
        ASSERT_FALSE(temporaryDirectory_.empty());
        ASSERT_EQ(setenv("XDG_DATA_HOME", temporaryDirectory_.c_str(), 1), 0);
        ASSERT_EQ(setenv("HOME", temporaryDirectory_.c_str(), 1), 0);
        unsetenv("KANADE_DICTIONARY");
        unsetenv("KANADE_MOZC_DATA");

        // 新環境変数 KANADE_DICTIONARY にテスト専用の辞書パスを渡す。
        customDictPath_ =
            (std::filesystem::path(temporaryDirectory_) / "kanade-custom-dict.txt").string();
        {
            std::ofstream out(customDictPath_, std::ios::binary);
            out << "かなで /奏でカスタム辞書/\n";
        }
        ASSERT_EQ(setenv("KANADE_DICTIONARY", customDictPath_.c_str(), 1), 0);

        // 新データパス $XDG_DATA_HOME/kanade/user-dict.txt に個人用辞書を置く。
        const std::filesystem::path kanadeDataDir =
            std::filesystem::path(temporaryDirectory_) / "kanade";
        std::filesystem::create_directories(kanadeDataDir);
        {
            std::ofstream out(kanadeDataDir / "user-dict.txt", std::ios::binary);
            out << "ゆーざー /奏で個人辞書/\n";
        }
    }

    void TearDown() override {
        commitConnection_.disconnect();
        testfrontend_ = nullptr;
        inputContext_ = nullptr;
        instance_.reset();
        if (!temporaryDirectory_.empty()) {
            std::error_code error;
            std::filesystem::remove_all(temporaryDirectory_, error);
        }
        unsetenv("KANADE_DICTIONARY");
        unsetenv("KANADE_MOZC_DATA");
    }

    void StartKanadeInstance() {
        fcitx::setupTestingEnvironment(FCITX5_BINARY_DIR, {"."}, {"."});

        char arg0[] = "runEngineTests";
        char arg1[] = "--disable=all";
        char arg2[] = "--enable=testfrontend,kanade";
        char *argv[] = {arg0, arg1, arg2, nullptr};
        instance_ = std::make_unique<fcitx::Instance>(3, argv);
        instance_->addonManager().registerDefaultLoader(nullptr);
        instance_->initialize();

        auto &inputMethodManager = instance_->inputMethodManager();
        const auto *entry = inputMethodManager.entry("kanade");
        ASSERT_NE(entry, nullptr) << "fcitx5 に inputmethod 'kanade' が登録されていません";
        EXPECT_EQ(entry->name(), "Kanade");

        fcitx::InputMethodGroup group(inputMethodManager.currentGroup().name());
        group.setDefaultLayout(inputMethodManager.currentGroup().defaultLayout());
        group.inputMethodList().emplace_back("kanade");
        group.setDefaultInputMethod("kanade");
        inputMethodManager.setGroup(std::move(group));

        testfrontend_ = instance_->addonManager().addon("testfrontend");
        ASSERT_NE(testfrontend_, nullptr);

        uuid_ = testfrontend_->call<fcitx::ITestFrontend::createInputContext>("testapp");
        inputContext_ = instance_->inputContextManager().findByUUID(uuid_);
        ASSERT_NE(inputContext_, nullptr);
        ASSERT_EQ(instance_->inputMethod(inputContext_), "kanade");

        commitConnection_ =
            instance_->connect<fcitx::Instance::CommitFilter>(
                [this](fcitx::InputContext *, std::string &text) {
                    commits_.push_back(text);
                });
    }

    bool SendKey(const std::string &key) {
        return testfrontend_->call<fcitx::ITestFrontend::sendKeyEvent>(
            uuid_, fcitx::Key(key), false);
    }

    void TypeRomaji(const std::string &romaji) {
        for (char c : romaji) {
            EXPECT_TRUE(SendKey(std::string(1, c))) << c;
        }
    }

    std::string temporaryDirectory_;
    std::string customDictPath_;
    std::unique_ptr<fcitx::Instance> instance_;
    fcitx::AddonInstance *testfrontend_ = nullptr;
    fcitx::InputContext *inputContext_ = nullptr;
    fcitx::ICUUID uuid_;
    fcitx::Connection commitConnection_;
    std::vector<std::string> commits_;
};

TEST_F(KanadeRenameEngineTest, LoadsKanadeAddonAndUsesKanadeEnvAndDataPaths) {
    StartKanadeInstance();
    if (HasFatalFailure()) {
        return;
    }

    // 1. KANADE_DICTIONARY で指定した辞書から変換でき、確定すると $XDG_DATA_HOME/kanade/learning.tsv に保存される。
    TypeRomaji("kanade");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "奏でカスタム辞書");

    const std::filesystem::path learningPath =
        std::filesystem::path(temporaryDirectory_) / "kanade" / "learning.tsv";
    EXPECT_TRUE(std::filesystem::is_regular_file(learningPath))
        << learningPath.string() << " が作られていません";
    {
        std::ifstream in(learningPath);
        std::string firstLine;
        std::getline(in, firstLine);
        EXPECT_EQ(firstLine, ";; kanade learning v1");
    }

    // 2. $XDG_DATA_HOME/kanade/user-dict.txt の個人用辞書が読まれる。
    TypeRomaji("yu-za-");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 2u);
    EXPECT_EQ(commits_[1], "奏で個人辞書");
}

TEST_F(KanadeRenameEngineTest, UsesKanadeMozcDataEnvironmentVariable) {
    // テスト用のミニ Mozc データ(test/data/mozc_mini)を KANADE_MOZC_DATA に設定して起動する。
    const std::filesystem::path miniMozc =
        std::filesystem::path(KANADE_REPOSITORY_DICTIONARY).parent_path().parent_path() /
        "test" / "data" / "mozc_mini";
    ASSERT_TRUE(std::filesystem::is_directory(miniMozc)) << miniMozc.string();
    ASSERT_EQ(setenv("KANADE_MOZC_DATA", miniMozc.c_str(), 1), 0);

    StartKanadeInstance();
    if (HasFatalFailure()) {
        return;
    }

    // mozc_mini には「ほん(翻 / 本)」「が」「すいたい(吸いたい / 衰退)」が入っているため、
    // 「ほんがすいたい」を変換して確定すると Mozc データ由来の「翻が吸いたい」が確定される。
    TypeRomaji("hongasuitai");
    EXPECT_TRUE(SendKey("space"));
    EXPECT_TRUE(SendKey("Return"));
    ASSERT_EQ(commits_.size(), 1u);
    EXPECT_EQ(commits_[0], "翻が吸いたい");
}
