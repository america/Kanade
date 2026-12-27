// SentenceAnalyzer.h
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// 文の変換(2段目)で、最良の1経路の語の並びを返すもの。
// 設計書: ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-segment.md「4.2」。
//
// MozcSentenceConverter が、SentenceConverter と SentenceAnalyzer の両方を実装する。

// 最良の1経路の、1語。begin・end は、読みの中のバイト位置(UTF-8 の文字の境目)。
struct AnalyzedToken {
    size_t begin;
    size_t end;
    std::string surface;
    int32_t lid;  // 左の品詞番号
    int32_t rid;  // 右の品詞番号
};

// 文の変換の、1つの経路。表記と語の並び。
struct AnalyzedPath {
    std::string surface;               // 語の surface をつなげた表記(= Convert の候補)
    std::vector<AnalyzedToken> tokens; // 語の並び(読みを隙間なく覆う)
};

class SentenceAnalyzer {  // 抽象。SegmentedConverter が借りる。テストは、偽物を作る。
public:
    virtual ~SentenceAnalyzer() = default;
    // 読みの、最良の1経路の語の並び。読みが空、または変換できなければ空。
    // 長さ・文字の種類は、ここでは調べない(1段目の Convert と同じ)。
    virtual std::vector<AnalyzedToken> Analyze(const std::string& reading) const = 0;

    // 文の変換の上位 K 件の経路。順番は Convert と同じ。表記が空の経路は含めない。
    // 既定実装: Analyze の1経路だけを、表記つきで返す(空なら空)。
    virtual std::vector<AnalyzedPath> AnalyzePaths(const std::string& reading) const;
};

inline std::vector<AnalyzedPath> SentenceAnalyzer::AnalyzePaths(
    const std::string& reading) const {
    std::vector<AnalyzedToken> tokens = Analyze(reading);
    if (tokens.empty()) {
        return {};
    }
    AnalyzedPath path;
    for (const AnalyzedToken& token : tokens) {
        path.surface += token.surface;
    }
    if (path.surface.empty()) {
        return {};
    }
    path.tokens = std::move(tokens);
    return {std::move(path)};
}
