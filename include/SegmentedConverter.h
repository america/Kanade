// SegmentedConverter.h
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "BoundaryRules.h"
#include "ConversionEngine.h"
#include "ConversionSession.h"
#include "LearningStore.h"
#include "RomajiConverter.h"
#include "SentenceAnalyzer.h"

// 文の変換の、文節に切る(CutSegments)と、文節の候補一覧を作る(SegmentedConverter)。
// SegmentSpec と SegmentCandidateSource は、ConversionSession.h に置く(ConversionSession の
// コンストラクタが、この2つを使うため)。

// 最良の1経路を、文節に切る。
// 隣り合う2語 a、b の間は、rules.IsBoundary(a.rid, b.lid) が true なら区切る。
// 文節の reading = reading のうち、その文節の語の begin〜end の範囲。bestSurface = 語の surface をつなげたもの。
// reading が空なら、空のベクタ。tokens が空なら、読み全体を1文節(bestSurface は空)にして返す。
// tokens は、Analyze の結果(読みを隙間なく覆うもの)。
std::vector<SegmentSpec> CutSegments(const std::string& reading,
                                     const std::vector<AnalyzedToken>& tokens,
                                     const BoundaryRules& rules);

class SegmentedConverter : public SegmentCandidateSource {
public:
    // どれも借りるだけ。この変換器より長く生かす。analyzer・rules・learning は nullptr 可。
    SegmentedConverter(const ConversionEngine& engine, const LearningStore* learning,
                       const SentenceAnalyzer* analyzer, const BoundaryRules* rules,
                       const RomajiConverter& romaji);

    // 読みが空なら空。1文節以上。
    std::vector<SegmentSpec> Split(const std::string& reading) const;

    // 一覧。カタカナの候補を含む(BuildCandidates の結果)。
    std::vector<CandidateEntry> Entries(const std::string& segmentReading,
                                        const std::string& bestSurface) const override;

private:
    const ConversionEngine& engine_;
    const LearningStore* learning_;
    const SentenceAnalyzer* analyzer_;
    const BoundaryRules* rules_;
    const RomajiConverter& romaji_;
};
