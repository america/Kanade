// BoundaryRules.h
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// 文の変換の、2つの規則のファイル(boundary.def・segmenter.def)。
//
// segmenter.def: 隣り合う2語の間が、文節の区切りか(IsBoundary)。
// boundary.def:  文頭・文末の語の罰則(PrefixPenalty・SuffixPenalty)。PrefixPenalty はまだ使っていない。SuffixPenalty はサジェストが使う。
class BoundaryRules {
public:
    // posNames[i] = 品詞番号 i の品詞名(id.def の2列目。名前の無い番号は空文字列)。
    // posNames.size() が表の大きさ N。2つのテキストは、ファイルの中身そのもの。
    // 壊れていれば nullptr を返し、理由を *error に入れる。例外を外へ出さない。
    static std::unique_ptr<BoundaryRules> Parse(const std::vector<std::string>& posNames,
                                                const std::string& boundaryDefText,
                                                const std::string& segmenterDefText,
                                                std::string* error);

    // 組み立て済みの表(boundaryBits・prefixPenalties・suffixPenalties)から作る。
    // mozc.bin の boundary 区間から読む側(src/MozcData.cpp の mmap 経路)が使う。
    // 大きさが N と合わなければ nullptr。例外を外へ出さない。
    static std::unique_ptr<BoundaryRules> FromBuilt(int32_t n,
                                                    const std::vector<uint64_t>& boundaryBits,
                                                    const std::vector<int32_t>& prefixPenalties,
                                                    const std::vector<int32_t>& suffixPenalties);

    // 組み立て済みの表。Build が mozc.bin の boundary 区間を書くために読む。
    const std::vector<uint64_t>& boundaryBits() const { return boundaryBits_; }
    const std::vector<int32_t>& prefixPenalties() const { return prefixPenalties_; }
    const std::vector<int32_t>& suffixPenalties() const { return suffixPenalties_; }

    // 左の語の右の品詞番号 rid と、右の語の左の品詞番号 lid の間が、文節の区切りか。
    // rid か lid が 0 か、0 以上 N 未満でない: true。
    // そうでなければ、segmenter.def の最初に当たった行の結果。どれにも当たらなければ true。
    bool IsBoundary(int32_t rid, int32_t lid) const;

    // boundary.def の罰則。最初に当たった行のコスト。当たらない・範囲外は 0。
    // SuffixPenalty はサジェストが使う。
    int32_t PrefixPenalty(int32_t lid) const;
    int32_t SuffixPenalty(int32_t rid) const;

    int32_t partOfSpeechCount() const;  // N

private:
    BoundaryRules() = default;

    int32_t n_ = 0;
    // N×N の境界表。rid が外側、lid が内側。1マス1ビット。
    std::vector<uint64_t> boundaryBits_;
    std::vector<int32_t> prefixPenalties_;
    std::vector<int32_t> suffixPenalties_;
};
