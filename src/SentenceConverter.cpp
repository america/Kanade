#include "../include/SentenceConverter.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <utility>

namespace {

// 格子の1つの語。
struct Node {
    size_t end;  // 語の終わりの位置(読みの中の、バイトの位置)
    int32_t lid;
    int32_t rid;
    int32_t cost;
    std::string surface;
};

// 読みを、UTF-8 の文字ごとの範囲(バイトの位置)に分ける。
std::vector<std::pair<size_t, size_t>> Utf8Ranges(const std::string& text) {
    std::vector<std::pair<size_t, size_t>> ranges;
    size_t start = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) {
            continue;  // 続きのバイト
        }
        if (i > start) {
            ranges.emplace_back(start, i);
        }
        start = i;
    }
    if (start < text.size()) {
        ranges.emplace_back(start, text.size());
    }
    return ranges;
}

using Paths = std::vector<SentencePath>;

// 同じ表記の経路は、SentencePathLessSameText で前の方を残して、SentencePathLess の順に並べる。
Paths SortedUniqueByText(std::map<std::string, SentencePath> byText) {
    Paths paths;
    paths.reserve(byText.size());
    for (auto& entry : byText) {
        paths.push_back(std::move(entry.second));
    }
    std::sort(paths.begin(), paths.end(), SentencePathLess);
    return paths;
}

}  // namespace

bool SentencePathLessSameText(const SentencePath& a, const SentencePath& b) {
    // (1) コスト
    if (a.cost != b.cost) {
        return a.cost < b.cost;
    }
    // (2) 表記は同じ(呼ぶ側が、同じ表記どうしで呼ぶ)。比べない。
    // (3) 語の数
    if (a.tokens.size() != b.tokens.size()) {
        return a.tokens.size() < b.tokens.size();
    }
    // (4) 語を先頭から順に、(終了位置、表記のバイト数、左の品詞番号、右の品詞番号)
    for (size_t i = 0; i < a.tokens.size(); ++i) {
        const AnalyzedToken& x = a.tokens[i];
        const AnalyzedToken& y = b.tokens[i];
        if (x.end != y.end) {
            return x.end < y.end;
        }
        if (x.surface.size() != y.surface.size()) {
            return x.surface.size() < y.surface.size();
        }
        if (x.lid != y.lid) {
            return x.lid < y.lid;
        }
        if (x.rid != y.rid) {
            return x.rid < y.rid;
        }
    }
    return false;
}

bool SentencePathLess(const SentencePath& a, const SentencePath& b) {
    // (1) コスト
    if (a.cost != b.cost) {
        return a.cost < b.cost;
    }
    // (2) 表記をつなげた文字列の、UTF-8 のバイト順
    if (a.text != b.text) {
        return a.text < b.text;
    }
    // (3)〜(4) 同じ表記どうしの順序
    return SentencePathLessSameText(a, b);
}

MozcSentenceConverter::MozcSentenceConverter(const MozcData& data,
                                             const Dictionary* dictionary,
                                             SentenceOptions options)
    : data_(data), dictionary_(dictionary), options_(options) {}

// 格子を作って、ビタビで上位 K 件の経路を出す。Convert と Analyze は、この1つを通るので、
// 同じ比較(I5)・同じ K・同じ枝刈りになる(設計書 4.2 の I2)。
template <typename Visit>
void MozcSentenceConverter::VisitPaths(const std::string& reading, Visit visit) const {
    if (reading.empty()) {
        return;
    }

    const std::vector<std::pair<size_t, size_t>> chars = Utf8Ranges(reading);
    const size_t n = chars.size();
    const size_t k = options_.nbest;
    const int32_t general = data_.generalNoun();

    // ends[j][rid]: 読みの先頭 j バイトの位置で終わる経路のうち、右の品詞番号が rid のもの。
    // 状態ごとに、SentencePathLess の順で上位 k 件を保つ。
    std::vector<std::map<int32_t, Paths>> ends(reading.size() + 1);
    ends[0][0] = Paths{SentencePath{0, std::string(), {}}};

    for (size_t i = 0; i < n; ++i) {
        if (ends[chars[i].first].empty()) {
            continue;
        }

        // 読みの位置 i から始まる語を、全部集める(長さ1〜最長の読みの長さ)。
        std::vector<Node> nodes;
        const size_t maxChars = data_.maxReadingLength();
        for (size_t j = i + 1; j <= n && j - i <= maxChars; ++j) {
            const size_t end = chars[j - 1].second;
            const std::string piece(reading, chars[i].first, end - chars[i].first);
            const MozcData::WordList words = data_.Find(piece);
            if (!words.empty()) {
                for (const MozcData::Word& word : words) {
                    nodes.push_back(Node{end, word.lid, word.rid, word.cost,
                                         data_.SurfaceOf(word)});
                }
            }
            // SKK-JISYO.L と個人用の辞書の語(品詞は左右とも一般名詞)。読みと表記が Mozc の語と
            // 同じでも、別の語として足す(同じ文字列は、出力で1つにまとまる)。
            if (dictionary_ != nullptr) {
                for (const std::string& surface : dictionary_->LookupUser(piece)) {
                    nodes.push_back(Node{end, general, general, options_.userCost,
                                         surface});
                }
                for (const std::string& surface : dictionary_->LookupSystem(piece)) {
                    nodes.push_back(Node{end, general, general, options_.skkCost,
                                         surface});
                }
            }
        }

        // 未知語: 辞書の語があるかどうかに関係なく、ひらがな1文字を必ず足す。
        nodes.push_back(Node{chars[i].second, general, general, options_.unknownCost,
                             reading.substr(chars[i].first,
                                            chars[i].second - chars[i].first)});

        // 語ごとに、前の状態からの最良の経路を作る。
        const BoundaryRules* rules = data_.boundaryRules();
        for (const Node& node : nodes) {
            const int64_t prefixPenalty =
                (i == 0 && rules != nullptr) ? rules->PrefixPenalty(node.lid) : 0;
            std::map<std::string, SentencePath> best;
            for (const auto& [prevRid, paths] : ends[chars[i].first]) {
                const int64_t connection =
                    data_.TransitionCost(prevRid, node.lid);
                for (const SentencePath& path : paths) {
                    SentencePath next;
                    next.cost = path.cost + connection + node.cost + prefixPenalty + options_.tokenPenalty;
                    next.text = path.text + node.surface;
                    next.tokens = path.tokens;
                    next.tokens.push_back(
                        AnalyzedToken{chars[i].first, node.end, node.surface, node.lid, node.rid});
                    const auto it = best.find(next.text);
                    if (it == best.end()) {
                        best.emplace(next.text, std::move(next));
                    } else if (SentencePathLessSameText(next, it->second)) {
                        it->second = std::move(next);
                    }
                }
            }

            // 終わりの位置と右の品詞番号の状態に、今までの経路と合わせて、上位 k 件を残す。
            std::map<std::string, SentencePath> merged;
            Paths& state = ends[node.end][node.rid];
            for (const SentencePath& path : state) {
                merged.emplace(path.text, path);
            }
            for (auto& entry : best) {
                const auto it = merged.find(entry.first);
                if (it == merged.end()) {
                    merged.emplace(entry.first, std::move(entry.second));
                } else if (SentencePathLessSameText(entry.second, it->second)) {
                    it->second = std::move(entry.second);
                }
            }
            state = SortedUniqueByText(std::move(merged));
            if (state.size() > k) {
                state.resize(k);
            }
        }
    }

    // 文末: 最後の語の右の品詞番号 → 品詞番号 0 のつながりと文末罰則を足す。
    const BoundaryRules* finalRules = data_.boundaryRules();
    std::map<std::string, SentencePath> finalCosts;
    for (const auto& [lastRid, paths] : ends[reading.size()]) {
        const int64_t connection = data_.TransitionCost(lastRid, 0);
        const int64_t suffixPenalty =
            (finalRules != nullptr) ? finalRules->SuffixPenalty(lastRid) : 0;
        for (const SentencePath& path : paths) {
            SentencePath finished = path;
            finished.cost = path.cost + connection + suffixPenalty;
            const auto it = finalCosts.find(finished.text);
            if (it == finalCosts.end()) {
                finalCosts.emplace(finished.text, std::move(finished));
            } else if (SentencePathLessSameText(finished, it->second)) {
                it->second = std::move(finished);
            }
        }
    }

    Paths ordered = SortedUniqueByText(std::move(finalCosts));
    if (ordered.size() > k) {
        ordered.resize(k);
    }
    for (const SentencePath& path : ordered) {
        visit(path.text, path.tokens);
    }
}

std::vector<std::string> MozcSentenceConverter::Convert(const std::string& reading) const {
    std::vector<std::string> result;
    VisitPaths(reading, [&result](const std::string& text, const std::vector<AnalyzedToken>&) {
        result.push_back(text);
    });
    return result;
}

std::vector<AnalyzedToken> MozcSentenceConverter::Analyze(const std::string& reading) const {
    // 直前の1回の Analyze と同じ読みなら、格子を作り直さない(設計書 3.3)。
    if (cacheValid_ && cachedReading_ == reading) {
        return cachedTokens_;
    }
    // 1位の経路の語の並び。1位の表記が空の経路は、語の並びも空(読みを覆わない)。
    std::vector<AnalyzedToken> tokens;
    bool taken = false;
    VisitPaths(reading, [&tokens, &taken](const std::string& text,
                                          const std::vector<AnalyzedToken>& path) {
        if (taken) {
            return;
        }
        taken = true;
        if (!text.empty()) {
            tokens = path;
        }
    });
    cachedReading_ = reading;
    cachedTokens_ = tokens;
    cacheValid_ = true;
    return tokens;
}

std::vector<AnalyzedPath> MozcSentenceConverter::AnalyzePaths(
    const std::string& reading) const {
    std::vector<AnalyzedPath> result;
    VisitPaths(reading, [&result](const std::string& text,
                                  const std::vector<AnalyzedToken>& tokens) {
        if (!text.empty()) {
            result.push_back(AnalyzedPath{text, tokens});
        }
    });
    return result;
}

std::string MozcSentenceConverter::Conclusion(const std::string& reading) const {
    // Analyze の語の表記をつなげた文字列。= Convert の1位(I2)。
    std::string text;
    for (const AnalyzedToken& token : Analyze(reading)) {
        text += token.surface;
    }
    return text;
}
