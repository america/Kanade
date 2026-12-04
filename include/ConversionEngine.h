// ConversionEngine.h
#pragma once

#include <string>
#include <vector>

#include "Dictionary.h"
#include "LearningStore.h"
#include "SentenceConverter.h"

// Dictionary を包む薄い層。文の変換、送り仮名、学習による並び替えのような、
// 辞書を引くだけではない処理を、Dictionary に手を入れずに置くために分けてある。
class ConversionEngine {
public:
    // learning と sentence は nullptr でもよい。どちらも借りるだけなので、
    // このエンジンより長く生きる必要がある。作ったあとに記録した内容も、
    // 次の Convert() に反映される。
    // sentence(文の変換)は、読み全体が、辞書に1語として
    // 載っていないときにだけ使う。
    explicit ConversionEngine(const Dictionary& dictionary,
                              const LearningStore* learning = nullptr,
                              const SentenceConverter* sentence = nullptr);

    std::vector<std::string> Convert(const std::string& reading) const;

    // 文の変換の対象になる読みか。ひらがな(U+3041〜U+3096)・ー・句読点6文字・
    // 半角の数字・英字・記号(, . - + * / = ( ) < >)・全角の ， ． − で、2〜60文字。
    // 全角の数字は含まない。文字の種類と長さだけを見る。辞書・結論は UsesSentenceConversion が見る。
    static bool IsEligibleReading(const std::string& reading);

    // 文の変換が呼ばれる読みか。Convert が文の候補を足す条件と、同じ判定:
    // 変換器がある、IsEligibleReading、Dictionary::Lookup が空、かつ、トリガ(ー・半角の対象の字・
    // ，．−)が立つときは、結論(Conclusion)の先頭の1文字が読みの先頭と違う。
    // Convert は呼ばない(結論は Conclusion で取る)。
    bool UsesSentenceConversion(const std::string& reading) const;

private:
    const Dictionary& dictionary_;
    const LearningStore* learning_;
    const SentenceConverter* sentence_;
};
