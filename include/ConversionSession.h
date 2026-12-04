// ConversionSession.h
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "CandidateBuilder.h"

// 文の変換の、文節の並び・フォーカス・選択。fcitx5 に依存しない。
// 文節の伸び縮みには対応していない。
// 借りたポインタを持たない(候補の元 SegmentCandidateSource は、作るときに引数で渡す)。

// 文節1つの、変換の前の姿。
struct SegmentSpec {
    std::string reading;      // 文節の読み(空でない)
    std::string bestSurface;  // 最良経路の、この文節の表記。最良経路が無いときは空
};

// 文節の候補一覧を作る元。ConversionSession は、これを借りる(テストは偽物を作る)。
class SegmentCandidateSource {
public:
    virtual ~SegmentCandidateSource() = default;
    // 一覧。カタカナの候補を含む(BuildCandidates の結果)。
    virtual std::vector<CandidateEntry> Entries(const std::string& segmentReading,
                                                const std::string& bestSurface) const = 0;
};

// 確定する1文節。
struct CommittedSegment {
    std::string reading;
    std::string surface;
    bool learnable;
};

// preedit の1部分。
struct PreeditPart {
    std::string text;
    bool focused;
};

class ConversionSession {
public:
    // segments は、1つ以上。どれも reading が空でない。全文節の候補一覧を、source で作る。
    // 各文節の選択は、一覧の先頭。フォーカスは先頭の文節。
    // 条件を守らないとき(空の segments、空の reading)は、Valid() が false の空のセッションになる。
    ConversionSession(std::vector<SegmentSpec> segments, const SegmentCandidateSource& source);

    bool Valid() const { return valid_; }
    size_t SegmentCount() const { return segments_.size(); }
    size_t FocusIndex() const { return focus_; }

    // 動いたら true。端では動かず false。
    bool FocusPrevious();
    bool FocusNext();
    // 変換中の Home・End。最初・最後の文節へ移る。
    // 動いたら true。端では動かず false。
    bool FocusFirst();
    bool FocusLast();

    // フォーカス中の文節の候補一覧と、選択中の添字。一覧が空のこともある(1文節で、候補が無いとき)。
    const std::vector<CandidateEntry>& FocusedEntries() const;
    size_t FocusedSelectedIndex() const;

    // フォーカス中の文節の選択を変える。範囲外なら、何も変えずに false。
    bool SelectInFocused(size_t index);

    // 全文節の、いまの表記(選択中の候補の text。一覧が空の文節は、その文節の読み)。focused は、フォーカス中だけ true。
    std::vector<PreeditPart> Preedit() const;

    // Preedit() の text を連結したとき、フォーカス中の文節が始まるバイト位置。
    size_t FocusedStartByte() const;

    // 全文節の確定の内容。surface は Preedit() の text と同じ。learnable は、選択中の候補の learnable
    // (一覧が空の文節は false)。
    std::vector<CommittedSegment> Result() const;

    // 全文節の読みをつなげたもの。変換の前の読み全体。
    std::string Reading() const;

private:
    // 文節1つの、いまの状態。
    struct Segment {
        std::string reading;
        std::string bestSurface;
        std::vector<CandidateEntry> entries;
        size_t selected = 0;
    };

    const std::string& SurfaceOf(const Segment& segment) const;

    std::vector<Segment> segments_;
    // 空のセッションのときに返す、空の一覧(参照を返す関数のため)。
    std::vector<CandidateEntry> noEntries_;
    size_t focus_ = 0;
    bool valid_ = false;
};
