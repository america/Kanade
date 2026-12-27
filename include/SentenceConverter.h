// SentenceConverter.h
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "Dictionary.h"
#include "MozcData.h"
#include "SentenceAnalyzer.h"

// 文の変換(1段目)。読み全体を、文として自動で区切って変換し、上位の候補を返す。
// 設計書: ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-sentence.md
// (「2. 動作」「4. アルゴリズム」「5. インターフェースと既存コードとの接続」)。
// 2段目(文節)の設計書: ~/Documents/Obsidian/LifeVault/22_設計書/ime-project-segment.md「4.2」。

// 抽象。ConversionEngine は、これを借りる。テストは、偽物を作る。
class SentenceConverter {
public:
    virtual ~SentenceConverter() = default;
    // 読みを文として変換し、上位の候補(重複なし、4.3 の順序)を返す。変換できなければ空。
    // 読みが空なら空を返す。長さ・文字の種類は、ここでは調べない(調べるのは ConversionEngine)。
    virtual std::vector<std::string> Convert(const std::string& reading) const = 0;

    // 結論(Convert の1位の候補)。ConversionEngine が、文の変換を使うかの判定(設計書 3.2)に使う。
    // 空は「結論なし」(使う、の側)。既定は、変換せずに空を返す(偽の変換器は、これを継ぐ)。
    // Convert の呼び出し回数を変えないために、Convert とは別の関数にしてある。
    virtual std::string Conclusion(const std::string& /*reading*/) const { return {}; }
};

struct SentenceOptions {
    int tokenPenalty = -1000;  // tp
    size_t nbest = 5;          // K
    int skkCost = 8000;
    int userCost = 2000;
    int unknownCost = 12000;
};

// 経路の順序(2段目の設計書 4.2 の I5)。Convert と Analyze が、同じ比較を、次の3か所で使う。
//   a が b より前 ⇔ 次の項目を、上から順に比べて、最初に差が出た項目で、a が小さい。
//   (1) 総コスト (2) 表記をつなげた文字列の UTF-8 のバイト順 (3) 語の数
//   (4) 語を先頭から順に、(終了位置、表記のバイト数、左の品詞番号、右の品詞番号) の組
//
// 1つの経路(語の並びの途中までの)。src/SentenceConverter.cpp の中だけで使う。
struct SentencePath {
    int64_t cost;
    std::string text;              // 表記をつなげた文字列
    std::vector<AnalyzedToken> tokens;
};

// (1)〜(4) の全体の順序。状態ごとの枝刈りと、最後の並びに使う。
bool SentencePathLess(const SentencePath& a, const SentencePath& b);

// 同じ表記(同じ文字列)の経路どうしの順序: (1) コスト、(3) 語の数、(4) 語の組。
// 同じ表記の経路を1本にまとめるとき(状態ごと・文末)に使う。
bool SentencePathLessSameText(const SentencePath& a, const SentencePath& b);

// MozcData の語と、SKK-JISYO.L・個人用の辞書の語を、1つの格子に並べて、ビタビで上位 K 件を出す。
class MozcSentenceConverter : public SentenceConverter, public SentenceAnalyzer {
public:
    // data と dictionary は、借りるだけ。この変換器より長く生かす。
    // dictionary は nullptr 可(SKK・個人用の語を、格子に足さない)。
    MozcSentenceConverter(const MozcData& data, const Dictionary* dictionary,
                          SentenceOptions options = {});
    std::vector<std::string> Convert(const std::string& reading) const override;

    // 最良の1経路の、語の並び(2段目の設計書 4.2)。Convert と同じ比較・同じ K・同じ枝刈りで、
    // 1位の経路の語の並びを返す。表記をつなげた文字列 = Convert の1位。
    std::vector<AnalyzedToken> Analyze(const std::string& reading) const override;

    // 上位 K 件の経路。Convert と同じ順。表記が空の経路は含めない。
    std::vector<AnalyzedPath> AnalyzePaths(const std::string& reading) const override;

    // Analyze の語の表記をつなげた文字列(= Convert の1位。I2)。
    std::string Conclusion(const std::string& reading) const override;

private:
    // 格子を作って、ビタビで上位 K 件の経路を、順に visit(表記, 語の並び) に渡す。
    template <typename Visit>
    void VisitPaths(const std::string& reading, Visit visit) const;

    const MozcData& data_;
    const Dictionary* dictionary_;
    SentenceOptions options_;
    // Analyze の直前の1回のキャッシュ(設計書 3.3)。const の関数から使うので mutable。
    // スレッドは想定しない(fcitx5 のメインループ・CLI・テストは、順に呼ぶ)。
    mutable std::string cachedReading_;
    mutable std::vector<AnalyzedToken> cachedTokens_;
    mutable bool cacheValid_ = false;
};
