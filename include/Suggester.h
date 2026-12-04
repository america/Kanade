// Suggester.h
//
// サジェスト(入力中の候補)。打っている途中の読みから、候補を作る。
// fcitx5 に依存しない。借りた物は、作るときに渡す(先に作った物を借りるだけで、所有しない)。
#pragma once

#include <list>
#include <memory>
#include <string>
#include <vector>

#include "Composition.h"
#include "Dictionary.h"
#include "LearningStore.h"
#include "MozcData.h"
#include "RomajiConverter.h"
#include "SentenceAnalyzer.h"
#include "SentenceConverter.h"

// 候補の出どころ。個人用の辞書の語も、ほかの辞書の語と同じく Dictionary。
enum class SuggestionSource { History, Realtime, Dictionary };

// 候補の1件。reading は、学習に記録する読み。
struct Suggestion {
    std::string reading;
    std::string surface;
    SuggestionSource source = SuggestionSource::Dictionary;
};

// 候補を引く問い合わせ。
//   key     : 候補を引く読み(base に、打ちかけが画面で仮名なら、その仮名を足した物)
//   base    : 打ちかけを除いた読み
//   pending : 打ちかけのローマ字
struct SuggestQuery {
    std::string key;
    std::string base;
    std::string pending;
};

// 入力中の文字列から、問い合わせを作る。次の全部を満たさなければ false を返す。
//
// - 入力中の文字列に、英字のモードで打った文字と、数字が無い。
// - 打ちかけがあるときは、カーソルが末尾にある(打ちかけが無ければ、カーソルの位置に関係なく、全体を使う)。
// - key が、ひらがな(U+3041〜U+3096)、ー、`、。？！「」` だけでできていて、ひらがなを1文字以上含む。
bool MakeSuggestQuery(const Composition& composition, SuggestQuery* query);

// 入力中の候補を作る。どれも借りるだけ。romaji 以外は nullptr 可(無い出どころは使わない)。
class Suggester {
public:
    // 全文変換は、MozcData と Dictionary がそろっていれば、1位だけを出す変換器(nbest = 1)を
    // 自分で作って使う(速さのため。表記は nbest 5 の1位と同じ)。そろっていなければ analyzer を
    // 使う(Mozc のデータが無いときは nullptr を渡す)。
    // romaji は、打ちかけの続きになれる仮名に使う。
    Suggester(const LearningStore* learning, const Dictionary* dictionary,
              const MozcData* mozc, const SentenceAnalyzer* analyzer,
              const RomajiConverter& romaji);

    // サジェストの窓の候補(最大3件)。同じ表記は、先に来た1件だけ。順に返す。
    std::vector<Suggestion> Suggest(const SuggestQuery& query) const;

    // 予測の一覧(最大100件)。先頭は、Suggest と同じ並び。同じ表記は、先に出た1件だけ。
    // 順に返す。
    std::vector<Suggestion> Predict(const SuggestQuery& query) const;

private:
    // 学習の記録の候補。並び替えた全部(同じ表記は、先の1件だけ)。
    // allowed は、打ちかけの続きになれる仮名(打ちかけが無ければ空)。
    void History(const SuggestQuery& query, const std::list<std::string>& allowed,
                 std::vector<Suggestion>* out) const;
    // 全文変換の結果。1件、または空。
    void Realtime(const SuggestQuery& query, std::vector<Suggestion>* out) const;
    // 辞書の候補。コストの小さい順(同じ表記は1件)。
    // applyFilter が真のときだけ、サジェストだけの除外をする。allowed は、打ちかけの続き。
    void DictionaryWords(const SuggestQuery& query, const std::list<std::string>& allowed,
                         bool applyFilter, std::vector<Suggestion>* out) const;

    // 全文変換の、nbest = 1 の変換器(速さのため)。Mozc のデータと辞書が
    // 両方あるときだけ作る(変換器は、どちらも借りる)。
    std::unique_ptr<MozcSentenceConverter> realtimeConverter_;
    const LearningStore* learning_;
    const Dictionary* dictionary_;
    const MozcData* mozc_;
    const SentenceAnalyzer* analyzer_;
    const RomajiConverter& romaji_;
};
