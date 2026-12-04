// CandidateBuilder.h
#pragma once

#include <cstddef>
#include <string>
#include <vector>

// 候補一覧の1件。
struct CandidateEntry {
    std::string text;
    bool learnable;  // false: 選んでも学習に記録しない(足したカタカナ)
};

// 1ページの件数。数字キー 1 2 3 4 5 6 7 8 9 の9個に対応する。
constexpr size_t kCandidatePageSize = 9;

// dictionaryCandidates: ConversionEngine::Convert の結果(学習で並び替え済み)。
// katakana: カタカナの候補。カタカナを付けないときは、空文字列。
std::vector<CandidateEntry> BuildCandidates(
    const std::vector<std::string>& dictionaryCandidates,
    const std::string& katakana);
