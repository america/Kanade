#include "../include/SegmentedConverter.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "../include/CandidateBuilder.h"

namespace {

// 読みが、句読点6文字(、。？！「」)だけでできているか(punct-nav 10.2 の 4・5)。
bool IsPunctuationOnly(const std::string& reading) {
    if (reading.empty()) {
        return false;
    }
    size_t i = 0;
    while (i < reading.size()) {
        const unsigned char lead = static_cast<unsigned char>(reading[i]);
        if ((lead & 0xF0) != 0xE0 || i + 2 >= reading.size()) {
            return false;
        }
        const uint32_t code = ((lead & 0x0F) << 12) |
                              ((static_cast<unsigned char>(reading[i + 1]) & 0x3F) << 6) |
                              (static_cast<unsigned char>(reading[i + 2]) & 0x3F);
        const bool punctuation = (code == 0x3001) || (code == 0x3002) ||
                                 (code == 0xFF1F) || (code == 0xFF01) ||
                                 (code == 0x300C) || (code == 0x300D);
        if (!punctuation) {
            return false;
        }
        i += 3;
    }
    return true;
}

}  // namespace

std::vector<SegmentSpec> CutSegments(const std::string& reading,
                                     const std::vector<AnalyzedToken>& tokens,
                                     const BoundaryRules& rules) {
    std::vector<SegmentSpec> segments;
    if (reading.empty()) {
        return segments;
    }
    if (tokens.empty()) {
        segments.push_back(SegmentSpec{reading, std::string()});
        return segments;
    }

    // 文節の始まりの語の添字から、文節を作る。
    size_t beginToken = 0;
    for (size_t i = 1; i <= tokens.size(); ++i) {
        const bool last = i == tokens.size();
        if (!last && !rules.IsBoundary(tokens[i - 1].rid, tokens[i].lid)) {
            continue;
        }
        SegmentSpec segment;
        const size_t begin = tokens[beginToken].begin;
        const size_t end = tokens[i - 1].end;
        segment.reading = reading.substr(begin, end - begin);
        for (size_t k = beginToken; k < i; ++k) {
            segment.bestSurface += tokens[k].surface;
        }
        segments.push_back(std::move(segment));
        beginToken = i;
    }
    return segments;
}

SegmentedConverter::SegmentedConverter(const ConversionEngine& engine,
                                       const LearningStore* learning,
                                       const SentenceAnalyzer* analyzer,
                                       const BoundaryRules* rules,
                                       const RomajiConverter& romaji)
    : engine_(engine), learning_(learning), analyzer_(analyzer), rules_(rules), romaji_(romaji) {}

std::vector<SegmentSpec> SegmentedConverter::Split(const std::string& reading) const {
    if (reading.empty()) {
        return {};
    }
    // 文節に分けない条件(2.1 の 2.)。このときは、読み全体が1文節(bestSurface は空)。
    if (analyzer_ != nullptr && rules_ != nullptr && engine_.UsesSentenceConversion(reading)) {
        const std::vector<AnalyzedPath> paths = analyzer_->AnalyzePaths(reading);
        if (!paths.empty() && !paths.front().tokens.empty()) {
            const std::vector<SegmentSpec> best =
                CutSegments(reading, paths.front().tokens, *rules_);
            if (paths.front().surface == reading && best.size() > 1) {
                for (size_t i = 1; i < paths.size(); ++i) {
                    if (paths[i].tokens.empty()) {
                        continue;
                    }
                    const std::vector<SegmentSpec> candidate =
                        CutSegments(reading, paths[i].tokens, *rules_);
                    if (candidate.size() == 1) {
                        return candidate;
                    }
                }
            }
            return best;
        }
    }
    return {SegmentSpec{reading, std::string()}};
}

std::vector<CandidateEntry> SegmentedConverter::Entries(const std::string& segmentReading,
                                                        const std::string& bestSurface) const {
    // 1. 辞書の候補(学習で並び替え済み)。
    std::vector<std::string> candidates = engine_.Convert(segmentReading);

    // 2. 最良経路の表記を、先頭に置く(同じ文字列は、後ろから除く)。
    if (!bestSurface.empty()) {
        candidates.erase(std::remove(candidates.begin(), candidates.end(), bestSurface),
                         candidates.end());
        candidates.insert(candidates.begin(), bestSurface);
    }

    // 3. 句読点だけの文節(10.2 の 4)は、読み自体を先頭に置く(同じ文字列は、後ろから除く)。
    const bool punctuationOnly = IsPunctuationOnly(segmentReading);
    if (punctuationOnly) {
        candidates.erase(std::remove(candidates.begin(), candidates.end(), segmentReading),
                         candidates.end());
        candidates.insert(candidates.begin(), segmentReading);
    }

    // 4. カタカナの候補。ひらがなと同じ文字列なら、付けない。
    std::string katakana = romaji_.ToKatakana(segmentReading);
    if (katakana == segmentReading) {
        katakana.clear();
    }

    // 5. カタカナを、辞書の候補の全部のあと(最後)に置く。
    std::vector<CandidateEntry> entries = BuildCandidates(candidates, katakana);

    // 5.5 学習した回数の多い順(安定。同数は元の順)。カタカナも学習対象に含める。
    if (!punctuationOnly && learning_ != nullptr) {
        std::stable_sort(entries.begin(), entries.end(),
                         [this, &segmentReading](const CandidateEntry& a,
                                                 const CandidateEntry& b) {
                             return learning_->Count(segmentReading, a.text) >
                                    learning_->Count(segmentReading, b.text);
                         });
    }

    // 6. 句読点だけの文節(10.2 の 4・5): どれも学習に記録しない。
    if (punctuationOnly) {
        for (CandidateEntry& entry : entries) {
            entry.learnable = false;
        }
    }
    return entries;
}
