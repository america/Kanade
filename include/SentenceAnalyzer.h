// SentenceAnalyzer.h
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// 文の変換で、最良の1経路の語の並びを返すもの。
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

class SentenceAnalyzer {  // 抽象。SegmentedConverter が借りる。テストは、偽物を作る。
public:
    virtual ~SentenceAnalyzer() = default;
    // 読みの、最良の1経路の語の並び。読みが空、または変換できなければ空。
    // 長さ・文字の種類は、ここでは調べない(Convert と同じ)。
    virtual std::vector<AnalyzedToken> Analyze(const std::string& reading) const = 0;
};
