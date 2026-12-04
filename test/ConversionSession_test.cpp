// 文の変換の受け入れテスト: ConversionSession(文節の並び・フォーカス・選択)。
// 偽の SegmentCandidateSource(候補の元)を使う。fcitx5 にも、辞書にも、依存しない。

#include "../include/ConversionSession.h"

#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../include/CandidateBuilder.h"

namespace {

using Calls = std::vector<std::pair<std::string, std::string>>;

// 偽の候補の元。呼ばれた引数(文節の読み、最良経路の表記)を、呼ばれた順に記録する。
// 返す一覧: fixed に読みがあれば、それ。無ければ、
//   [最良経路の表記(空でなければ)、読み + "A"、読み + "B"、"K" + 読み(learnable = false。足したカタカナのつもり)]。
class FakeSource : public SegmentCandidateSource {
public:
    mutable Calls calls;
    std::map<std::string, std::vector<CandidateEntry>> fixed;

    std::vector<CandidateEntry> Entries(const std::string& segmentReading,
                                        const std::string& bestSurface) const override {
        calls.emplace_back(segmentReading, bestSurface);
        const auto it = fixed.find(segmentReading);
        if (it != fixed.end()) {
            return it->second;
        }
        std::vector<CandidateEntry> entries;
        if (!bestSurface.empty()) {
            entries.push_back({bestSurface, true});
        }
        entries.push_back({segmentReading + "A", true});
        entries.push_back({segmentReading + "B", true});
        entries.push_back({"K" + segmentReading, false});
        return entries;
    }
};

std::vector<SegmentSpec> ThreeSegments() {
    return {{"ほんが", "本が"}, {"すいたい", "吸いたい"}, {"よ", "よ"}};
}

// preedit を、読める1行にする。フォーカス中の部分を [ ] で囲む。例: "[本が]|吸いたい|よ"
std::string Show(const std::vector<PreeditPart>& parts) {
    std::string text;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) {
            text += '|';
        }
        text += parts[i].focused ? "[" + parts[i].text + "]" : parts[i].text;
    }
    return text;
}

std::string Joined(const std::vector<PreeditPart>& parts) {
    std::string text;
    for (const PreeditPart& part : parts) {
        text += part.text;
    }
    return text;
}

// 不変条件: Valid のとき、フォーカスは範囲の中。選択は一覧の中。preedit は文節の数だけで、
// フォーカス中のものが、ちょうど1つ。
void ExpectInvariants(const ConversionSession& session) {
    ASSERT_TRUE(session.Valid());
    EXPECT_LT(session.FocusIndex(), session.SegmentCount());
    if (!session.FocusedEntries().empty()) {
        EXPECT_LT(session.FocusedSelectedIndex(), session.FocusedEntries().size());
    }
    const std::vector<PreeditPart> parts = session.Preedit();
    EXPECT_EQ(parts.size(), session.SegmentCount());
    size_t focused = 0;
    for (const PreeditPart& part : parts) {
        focused += part.focused ? 1 : 0;
    }
    EXPECT_EQ(focused, 1u);
    EXPECT_EQ(session.Result().size(), session.SegmentCount());
}

}  // namespace

// ---------------------------------------------------------------------------
// 作るとき
// ---------------------------------------------------------------------------

TEST(ConversionSessionTest, EveryListIsBuiltUpFrontInOrderWithTheBestSurface) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    EXPECT_EQ(source.calls, (Calls{{"ほんが", "本が"}, {"すいたい", "吸いたい"}, {"よ", "よ"}}));
}

TEST(ConversionSessionTest, TheBestSurfaceIsPassedAsEmptyWhenThereIsNone) {
    FakeSource source;
    ConversionSession session({{"かんじ", ""}}, source);
    EXPECT_EQ(source.calls, (Calls{{"かんじ", ""}}));
}

TEST(ConversionSessionTest, StartsOnTheFirstSegmentWithTheFirstCandidateSelected) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.Valid());
    EXPECT_EQ(session.SegmentCount(), 3u);
    EXPECT_EQ(session.FocusIndex(), 0u);
    EXPECT_EQ(session.FocusedSelectedIndex(), 0u);
    ASSERT_EQ(session.FocusedEntries().size(), 4u);
    EXPECT_EQ(session.FocusedEntries()[0].text, "本が");
    EXPECT_EQ(session.FocusedEntries()[3].text, "Kほんが");
    EXPECT_FALSE(session.FocusedEntries()[3].learnable);
}

TEST(ConversionSessionTest, ReadingIsTheReadingsJoined) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    EXPECT_EQ(session.Reading(), "ほんがすいたいよ");
}

// ---------------------------------------------------------------------------
// preedit
// ---------------------------------------------------------------------------

TEST(ConversionSessionTest, PreeditShowsTheSelectedSurfacesAndMarksTheFocus) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    EXPECT_EQ(Show(session.Preedit()), "[本が]|吸いたい|よ");
    ASSERT_TRUE(session.FocusNext());
    EXPECT_EQ(Show(session.Preedit()), "本が|[吸いたい]|よ");
    ASSERT_TRUE(session.FocusNext());
    EXPECT_EQ(Show(session.Preedit()), "本が|吸いたい|[よ]");
}

TEST(ConversionSessionTest, TheFocusedStartByteIsTheByteCountBeforeTheFocusedSegment) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    EXPECT_EQ(session.FocusedStartByte(), 0u);
    ASSERT_TRUE(session.FocusNext());
    EXPECT_EQ(session.FocusedStartByte(), 6u);  // 「本が」= 2文字 = 6バイト
    ASSERT_TRUE(session.FocusNext());
    EXPECT_EQ(session.FocusedStartByte(), 18u);  // + 「吸いたい」= 4文字 = 12バイト

    // 位置は、Preedit() の text をつなげた文字列の中で、フォーカス中の文節が始まる所。
    const std::vector<PreeditPart> parts = session.Preedit();
    const std::string joined = Joined(parts);
    EXPECT_EQ(joined.compare(session.FocusedStartByte(), std::string("よ").size(), "よ"), 0);
}

TEST(ConversionSessionTest, TheStartByteCountsBytesNotCharacters) {
    // ASCII は1バイト、かなは3バイト。「abc」は3バイト(3文字)。
    FakeSource source;
    ConversionSession session({{"あ", "abc"}, {"い", "いい"}, {"う", "う"}}, source);
    ASSERT_TRUE(session.FocusNext());
    EXPECT_EQ(session.FocusedStartByte(), 3u);
    ASSERT_TRUE(session.FocusNext());
    EXPECT_EQ(session.FocusedStartByte(), 3u + 6u);
}

TEST(ConversionSessionTest, ThePreeditFollowsTheSelection) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.SelectInFocused(1));
    EXPECT_EQ(Show(session.Preedit()), "[ほんがA]|吸いたい|よ");
    // 選んだ表記が長くなると、次の文節の始まりも動く。
    ASSERT_TRUE(session.FocusNext());
    EXPECT_EQ(session.FocusedStartByte(), std::string("ほんがA").size());
}

// ---------------------------------------------------------------------------
// フォーカスの移動
// ---------------------------------------------------------------------------

TEST(ConversionSessionTest, FocusMovesOneSegmentAtATimeAndStopsAtTheEnds) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    EXPECT_FALSE(session.FocusPrevious());  // 先頭では、動かない
    EXPECT_EQ(session.FocusIndex(), 0u);
    EXPECT_TRUE(session.FocusNext());
    EXPECT_EQ(session.FocusIndex(), 1u);
    EXPECT_TRUE(session.FocusNext());
    EXPECT_EQ(session.FocusIndex(), 2u);
    EXPECT_FALSE(session.FocusNext());  // 最後では、動かない(回り込まない)
    EXPECT_EQ(session.FocusIndex(), 2u);
    EXPECT_TRUE(session.FocusPrevious());
    EXPECT_EQ(session.FocusIndex(), 1u);
}

TEST(ConversionSessionTest, ASingleSegmentNeverMoves) {
    FakeSource source;
    ConversionSession session({{"かんじ", ""}}, source);
    EXPECT_FALSE(session.FocusNext());
    EXPECT_FALSE(session.FocusPrevious());
    EXPECT_EQ(session.FocusIndex(), 0u);
}

// 変換中の Home・End。FocusFirst・FocusLast は、動いたら true、
// その端にいるときは、動かず false。動いても、各文節の選択と、Preedit() の文字は、変わらない。
TEST(ConversionSessionFocusEndsTest, FocusFirstMovesFromTheLastToTheFirstSegment) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.FocusNext());
    ASSERT_TRUE(session.SelectInFocused(2));
    ASSERT_TRUE(session.FocusNext());
    ASSERT_EQ(session.FocusIndex(), 2u);
    const std::string before = Joined(session.Preedit());

    EXPECT_TRUE(session.FocusFirst());
    EXPECT_EQ(session.FocusIndex(), 0u);  // 1つ前(添字1)ではなく、先頭
    EXPECT_EQ(Joined(session.Preedit()), before);
    EXPECT_EQ(Show(session.Preedit()), "[本が]|すいたいB|よ");
    ASSERT_TRUE(session.FocusNext());
    EXPECT_EQ(session.FocusedSelectedIndex(), 2u);
}

TEST(ConversionSessionFocusEndsTest, FocusFirstOnTheFirstSegmentDoesNotMoveAndReturnsFalse) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    EXPECT_FALSE(session.FocusFirst());
    EXPECT_EQ(session.FocusIndex(), 0u);
}

TEST(ConversionSessionFocusEndsTest, FocusLastMovesFromTheFirstToTheLastSegment) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.SelectInFocused(1));
    const std::string before = Joined(session.Preedit());

    EXPECT_TRUE(session.FocusLast());
    EXPECT_EQ(session.FocusIndex(), 2u);  // 1つ次(添字1)ではなく、最後
    EXPECT_EQ(Joined(session.Preedit()), before);
    EXPECT_EQ(Show(session.Preedit()), "ほんがA|吸いたい|[よ]");
}

TEST(ConversionSessionFocusEndsTest, FocusLastOnTheLastSegmentDoesNotMoveAndReturnsFalse) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.FocusNext());
    ASSERT_TRUE(session.FocusNext());
    EXPECT_FALSE(session.FocusLast());
    EXPECT_EQ(session.FocusIndex(), 2u);
}

TEST(ConversionSessionFocusEndsTest, ASingleSegmentReturnsFalseForBoth) {
    FakeSource source;
    ConversionSession session({{"かんじ", ""}}, source);
    EXPECT_FALSE(session.FocusFirst());
    EXPECT_FALSE(session.FocusLast());
    EXPECT_EQ(session.FocusIndex(), 0u);
}

TEST(ConversionSessionTest, TheFocusedEntriesAreThoseOfTheFocusedSegment) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.FocusNext());
    ASSERT_EQ(session.FocusedEntries().size(), 4u);
    EXPECT_EQ(session.FocusedEntries()[0].text, "吸いたい");
    EXPECT_EQ(session.FocusedEntries()[1].text, "すいたいA");
}

// ---------------------------------------------------------------------------
// 選択
// ---------------------------------------------------------------------------

TEST(ConversionSessionTest, SelectingChangesOnlyTheFocusedSegment) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.FocusNext());
    ASSERT_TRUE(session.SelectInFocused(2));
    EXPECT_EQ(session.FocusedSelectedIndex(), 2u);
    EXPECT_EQ(Show(session.Preedit()), "本が|[すいたいB]|よ");
}

TEST(ConversionSessionTest, AnOutOfRangeSelectionChangesNothing) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.SelectInFocused(1));
    EXPECT_FALSE(session.SelectInFocused(4));  // 一覧は4件(0〜3)
    EXPECT_FALSE(session.SelectInFocused(1000));
    EXPECT_EQ(session.FocusedSelectedIndex(), 1u);
    EXPECT_EQ(Show(session.Preedit()), "[ほんがA]|吸いたい|よ");
}

TEST(ConversionSessionTest, TheSelectionOfASegmentIsKeptWhenTheFocusLeavesAndComesBack) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.SelectInFocused(2));
    ASSERT_TRUE(session.FocusNext());
    ASSERT_TRUE(session.SelectInFocused(1));
    ASSERT_TRUE(session.FocusPrevious());
    EXPECT_EQ(session.FocusedSelectedIndex(), 2u);
    ASSERT_TRUE(session.FocusNext());
    EXPECT_EQ(session.FocusedSelectedIndex(), 1u);
    EXPECT_EQ(Show(session.Preedit()), "ほんがB|[すいたいA]|よ");
}

// ---------------------------------------------------------------------------
// 確定の内容
// ---------------------------------------------------------------------------

TEST(ConversionSessionTest, ResultListsTheReadingTheSelectedSurfaceAndWhetherItIsLearnable) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.FocusNext());
    ASSERT_TRUE(session.SelectInFocused(3));  // 足したカタカナ(learnable = false)

    const std::vector<CommittedSegment> result = session.Result();
    ASSERT_EQ(result.size(), 3u);
    EXPECT_EQ(result[0].reading, "ほんが");
    EXPECT_EQ(result[0].surface, "本が");
    EXPECT_TRUE(result[0].learnable);
    EXPECT_EQ(result[1].reading, "すいたい");
    EXPECT_EQ(result[1].surface, "Kすいたい");
    EXPECT_FALSE(result[1].learnable);
    EXPECT_EQ(result[2].reading, "よ");
    EXPECT_EQ(result[2].surface, "よ");
    EXPECT_TRUE(result[2].learnable);
}

TEST(ConversionSessionTest, ResultSurfacesAreThePreeditTexts) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    ASSERT_TRUE(session.SelectInFocused(1));
    ASSERT_TRUE(session.FocusNext());
    ASSERT_TRUE(session.FocusNext());
    ASSERT_TRUE(session.SelectInFocused(2));

    std::string fromResult;
    for (const CommittedSegment& segment : session.Result()) {
        fromResult += segment.surface;
    }
    EXPECT_EQ(fromResult, Joined(session.Preedit()));
    EXPECT_EQ(fromResult, "ほんがA吸いたいよB");
}

TEST(ConversionSessionTest, ResultReadingsJoinedAreTheReading) {
    FakeSource source;
    ConversionSession session(ThreeSegments(), source);
    std::string joined;
    for (const CommittedSegment& segment : session.Result()) {
        joined += segment.reading;
    }
    EXPECT_EQ(joined, session.Reading());
}

// ---------------------------------------------------------------------------
// 候補が無い文節・条件を守らない作り方
// ---------------------------------------------------------------------------

TEST(ConversionSessionTest, ASegmentWithoutCandidatesShowsItsReadingAndIsNotLearnable) {
    FakeSource source;
    source.fixed["ー"] = {};
    ConversionSession session({{"ー", ""}}, source);
    ASSERT_TRUE(session.Valid());
    EXPECT_TRUE(session.FocusedEntries().empty());
    EXPECT_EQ(session.FocusedSelectedIndex(), 0u);
    EXPECT_FALSE(session.SelectInFocused(0));
    EXPECT_EQ(Show(session.Preedit()), "[ー]");
    const std::vector<CommittedSegment> result = session.Result();
    ASSERT_EQ(result.size(), 1u);
    EXPECT_EQ(result[0].reading, "ー");
    EXPECT_EQ(result[0].surface, "ー");
    EXPECT_FALSE(result[0].learnable);
}

TEST(ConversionSessionTest, NoSegmentsMakesAnInvalidEmptySession) {
    FakeSource source;
    ConversionSession session(std::vector<SegmentSpec>{}, source);
    EXPECT_FALSE(session.Valid());
    EXPECT_EQ(session.SegmentCount(), 0u);
    EXPECT_EQ(session.FocusIndex(), 0u);
    EXPECT_TRUE(session.FocusedEntries().empty());
    EXPECT_EQ(session.FocusedSelectedIndex(), 0u);
    EXPECT_EQ(session.FocusedStartByte(), 0u);
    EXPECT_TRUE(session.Preedit().empty());
    EXPECT_TRUE(session.Result().empty());
    EXPECT_EQ(session.Reading(), "");
    EXPECT_FALSE(session.FocusNext());
    EXPECT_FALSE(session.FocusPrevious());
    EXPECT_FALSE(session.SelectInFocused(0));
}

TEST(ConversionSessionTest, ASegmentWithAnEmptyReadingMakesAnInvalidEmptySession) {
    FakeSource source;
    ConversionSession session({{"ほんが", "本が"}, {"", "x"}, {"よ", "よ"}}, source);
    EXPECT_FALSE(session.Valid());
    EXPECT_EQ(session.SegmentCount(), 0u);
    EXPECT_TRUE(session.Preedit().empty());
    EXPECT_TRUE(session.Result().empty());
    EXPECT_EQ(session.Reading(), "");
    EXPECT_FALSE(session.FocusNext());
}

// ---------------------------------------------------------------------------
// 借りたポインタを持たない・不変条件
// ---------------------------------------------------------------------------

TEST(ConversionSessionTest, TheSourceCanBeDestroyedBeforeTheSession) {
    std::unique_ptr<ConversionSession> session;
    {
        FakeSource source;
        session = std::make_unique<ConversionSession>(ThreeSegments(), source);
    }
    // 候補の元は、もう無い。セッションの操作は、元を呼ばない。
    EXPECT_TRUE(session->FocusNext());
    EXPECT_TRUE(session->SelectInFocused(1));
    EXPECT_EQ(Show(session->Preedit()), "本が|[すいたいA]|よ");
    EXPECT_EQ(session->Result().size(), 3u);
    EXPECT_EQ(session->Reading(), "ほんがすいたいよ");
}

TEST(ConversionSessionTest, TheInvariantsHoldAfterAnySequenceOfOperations) {
    FakeSource source;
    source.fixed["よ"] = {};  // 候補が無い文節も混ぜる
    ConversionSession session(ThreeSegments(), source);
    ExpectInvariants(session);
    const std::vector<int> operations = {1, 1, 2, 1, 3, 0, 0, 2, 3, 1, 1, 1, 0, 3, 2, 0, 0, 0};
    for (int operation : operations) {
        switch (operation) {
            case 0:
                session.FocusPrevious();
                break;
            case 1:
                session.FocusNext();
                break;
            case 2:
                session.SelectInFocused(1);
                break;
            case 3:
                session.SelectInFocused(99);
                break;
        }
        ExpectInvariants(session);
    }
}
