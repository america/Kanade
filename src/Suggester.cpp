// サジェストの中の作り(fcitx5 に依存しない部分)。
#include "../include/Suggester.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

// サジェストの窓の件数。
constexpr size_t kMaxSuggestions = 3;
// 予測の一覧の件数。
constexpr size_t kMaxPredictions = 100;
// 辞書の候補を出し始める、key の文字数(Mozc と同じ)。
constexpr size_t kDictionaryMinimumCharacters = 3;
// 全文変換の key の、最大の文字数(Space の文の変換と同じ)。
constexpr size_t kRealtimeMaximumCharacters = 60;

// サジェストだけの除外の値。
constexpr size_t kFilterMinimumWords = 10;  // 当たった語が、この数以上
constexpr size_t kFilterMinimumReadingCharacters = 8;
constexpr int32_t kFilterMaximumLm = 5000;
constexpr double kFilterMaximumRatio = 0.4;

// text が prefix で始まるか。
bool StartsWith(const std::string& text, const std::string& prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

// 個人用の辞書の語の、語のコスト(SentenceOptions.userCost)。
constexpr int32_t kUserWordCost = 2000;

// UTF-8 の1文字の符号位置。壊れた並びは、そのバイトの値。
uint32_t NextCodePoint(const std::string& text, size_t index, size_t* next) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(text.data()) + index;
    const size_t remaining = text.size() - index;
    size_t length = 1;
    uint32_t code = bytes[0];
    if ((bytes[0] & 0xE0) == 0xC0) {
        length = 2;
        code = bytes[0] & 0x1F;
    } else if ((bytes[0] & 0xF0) == 0xE0) {
        length = 3;
        code = bytes[0] & 0x0F;
    } else if ((bytes[0] & 0xF8) == 0xF0) {
        length = 4;
        code = bytes[0] & 0x07;
    }
    if (length > remaining) {
        length = 1;
        code = bytes[0];
    }
    for (size_t i = 1; i < length; ++i) {
        code = (code << 6) | (bytes[i] & 0x3F);
    }
    *next = index + length;
    return code;
}

// UTF-8 の文字数。
size_t Utf8Length(const std::string& text) {
    size_t count = 0;
    for (size_t i = 0; i < text.size();) {
        size_t next = i;
        NextCodePoint(text, i, &next);
        i = next;
        ++count;
    }
    return count;
}

// 読みに使ってよい字か: ひらがな(U+3041〜U+3096)、ー、`、。？！「」`。
bool IsAllowedReadingCharacter(uint32_t code) {
    return (code >= 0x3041 && code <= 0x3096) || code == 0x30FC ||
           code == 0x3001 || code == 0x3002 || code == 0xFF1F || code == 0xFF01 ||
           code == 0x300C || code == 0x300D;  // 、。？！「」
}

bool IsHiragana(uint32_t code) { return code >= 0x3041 && code <= 0x3096; }

// text の先頭の1文字の符号位置。
uint32_t FirstCodePoint(const std::string& text) {
    if (text.empty()) {
        return 0;
    }
    size_t next = 0;
    return NextCodePoint(text, 0, &next);
}

// 、。？！(学習の記録を、key がこれで始まるときは出さない)。
bool IsSentencePunctuation(uint32_t code) {
    return code == 0x3001 || code == 0x3002 || code == 0xFF1F || code == 0xFF01;
}

// 打ちかけの綴りの続きになれる仮名を、表で引く。打ちかけが無ければ空。
// 打ちかけの n は、な行と ん が返る。
std::list<std::string> AllowedKana(const RomajiConverter& romaji, const std::string& pending) {
    const std::vector<std::string> continuations = romaji.ContinuationsOfPending(pending);
    return std::list<std::string>(continuations.begin(), continuations.end());
}

// 打ちかけの絞り込み。読み reading が base で始まり、その続きが allowed のどれかで始まるか。
bool MatchesPending(const std::string& reading, const std::string& base,
                    const std::list<std::string>& allowed) {
    if (!StartsWith(reading, base)) {
        return false;
    }
    const std::string rest = reading.substr(base.size());
    return std::any_of(allowed.begin(), allowed.end(), [&rest](const std::string& kana) {
        return !kana.empty() && StartsWith(rest, kana);
    });
}

}  // namespace

bool MakeSuggestQuery(const Composition& composition, SuggestQuery* query) {
    if (query == nullptr) {
        return false;
    }
    // 英字のモードで打った文字と、数字が無い。
    if (composition.ContainsEnglish() || composition.ContainsDigit()) {
        return false;
    }
    // 打ちかけは、カーソルの位置にある。カーソルが末尾でなければ、途中の打ちかけなので、
    // 問い合わせを作らない。打ちかけが無ければ、カーソルの位置によらず、全体を使う。
    const std::string& pending = composition.PendingRaw();
    if (!pending.empty() && composition.CursorByte() != composition.Preedit().size()) {
        return false;
    }
    // 画面は、全体(打ちかけが無ければ、カーソルの位置に関係なく、全体を使う)。
    const std::string picture = composition.Preedit();
    // 打ちかけの画面(ん の ん。英字の打ちかけなら、英字)。
    const std::string& pendingText = composition.PendingText();
    // base は、画面から、打ちかけの表示を除いた物。
    const std::string base =
        pendingText.empty() ? picture : picture.substr(0, picture.size() - pendingText.size());

    // key は、base に、打ちかけが画面で仮名なら、その仮名を足した物。英字なら足さない。
    // 画面に仮名で見えるのは、打ちかけの表示が、仮名か ー のとき(ん)だけ。
    std::string key = base;
    const uint32_t shownCode = FirstCodePoint(pendingText);
    if (!pending.empty() && !pendingText.empty() &&
        (IsHiragana(shownCode) || shownCode == 0x30FC)) {
        key += pendingText;
    }

    // key が、ひらがな、ー、`、。？！「」` だけでできていて、ひらがなを1文字以上含む。
    bool hasHiragana = false;
    for (size_t i = 0; i < key.size();) {
        size_t next = i;
        const uint32_t code = NextCodePoint(key, i, &next);
        i = next;
        if (!IsAllowedReadingCharacter(code)) {
            return false;
        }
        if (IsHiragana(code)) {
            hasHiragana = true;
        }
    }
    if (!hasHiragana || key.empty()) {
        return false;
    }

    query->key = key;
    query->base = base;
    query->pending.assign(pending);
    return true;
}

Suggester::Suggester(const LearningStore* learning, const Dictionary* dictionary,
                     const MozcData* mozc, const SentenceAnalyzer* analyzer,
                     const RomajiConverter& romaji)
    : realtimeConverter_(nullptr),
      learning_(learning),
      dictionary_(dictionary),
      mozc_(mozc),
      analyzer_(analyzer),
      romaji_(romaji) {
    // 全文変換の、nbest = 1 の変換器(速さのため)。Mozc のデータと辞書が
    // 両方あるときだけ作る(変換器は、どちらも借りる)。
    if (mozc != nullptr && dictionary != nullptr) {
        SentenceOptions options;
        options.nbest = 1;
        realtimeConverter_ = std::make_unique<MozcSentenceConverter>(*mozc, dictionary, options);
    }
}

std::vector<Suggestion> Suggester::Suggest(const SuggestQuery& query) const {
    // 上から順に足して、3件になったら終わる。同じ表記は、先の1件だけ。
    const std::list<std::string> allowed = AllowedKana(romaji_, query.pending);
    std::vector<Suggestion> history;
    std::vector<Suggestion> realtime;
    std::vector<Suggestion> dictionary;
    // 1. 学習の記録。
    History(query, allowed, &history);
    // 2. 全文変換。
    Realtime(query, &realtime);
    // 3. 辞書の前方一致(除外つき)。
    DictionaryWords(query, allowed, /*applyFilter=*/true, &dictionary);

    // 上から順に足して、3件まで。同じ表記は、先の1件だけ。
    std::vector<Suggestion> result;
    const auto addAll = [&result](const std::vector<Suggestion>& candidates) {
        for (const Suggestion& candidate : candidates) {
            if (result.size() >= kMaxSuggestions) {
                return;
            }
            const bool duplicate =
                std::any_of(result.begin(), result.end(), [&candidate](const Suggestion& other) {
                    return other.surface == candidate.surface;
                });
            if (!duplicate) {
                result.push_back(candidate);
            }
        }
    };
    addAll(history);
    addAll(realtime);
    addAll(dictionary);
    return result;
}

std::vector<Suggestion> Suggester::Predict(const SuggestQuery& query) const {
    // サジェストの候補(同じ順)のあとに、学習の残り、全文変換、辞書(1文字目から。
    // 除外はしない)を足す。全体で、同じ表記は、先に出た1件だけ。最大100件。
    const std::list<std::string> allowed = AllowedKana(romaji_, query.pending);
    std::vector<Suggestion> result;
    const auto addAll = [&result](const std::vector<Suggestion>& added) {
        for (const Suggestion& candidate : added) {
            if (result.size() >= kMaxPredictions) {
                return;
            }
            const bool duplicate =
                std::any_of(result.begin(), result.end(), [&candidate](const Suggestion& other) {
                    return other.surface == candidate.surface;
                });
            if (!duplicate) {
                result.push_back(candidate);
            }
        }
    };

    addAll(Suggest(query));
    std::vector<Suggestion> more;
    History(query, allowed, &more);
    addAll(more);
    more.clear();
    Realtime(query, &more);
    addAll(more);
    more.clear();
    DictionaryWords(query, allowed, /*applyFilter=*/false, &more);
    addAll(more);
    return result;
}

void Suggester::History(const SuggestQuery& query, const std::list<std::string>& allowed,
                        std::vector<Suggestion>* out) const {
    out->clear();
    if (learning_ == nullptr || query.key.empty()) {
        return;
    }
    // key が 、。？！ で始まるときは、使わない。
    if (IsSentencePunctuation(FirstCodePoint(query.key))) {
        return;
    }
    // 学習の記録の、読みの絞り込み。打ちかけが無ければ、読みが key で始まる物だけ。
    std::vector<LearnedWord> words;
    for (const LearnedWord& word : learning_->PrefixMatches(query.base)) {
        const bool matched =
            query.pending.empty()
                ? StartsWith(word.reading, query.key)
                : MatchesPending(word.reading, query.base, allowed);
        if (matched) {
            words.push_back(word);
        }
    }
    // 回数の多い順、読みの文字数の少ない順、読みのバイト順、表記のバイト順。
    std::stable_sort(words.begin(), words.end(), [](const LearnedWord& a, const LearnedWord& b) {
        if (a.count != b.count) {
            return a.count > b.count;
        }
        const size_t aCharacters = Utf8Length(a.reading);
        const size_t bCharacters = Utf8Length(b.reading);
        if (aCharacters != bCharacters) {
            return aCharacters < bCharacters;
        }
        if (a.reading != b.reading) {
            return a.reading < b.reading;
        }
        return a.text < b.text;
    });
    // 表記が key と同じ物は除く。同じ表記は、この並びの先の1件だけ。
    for (const LearnedWord& word : words) {
        if (word.text == query.key) {
            continue;
        }
        const bool duplicate =
            std::any_of(out->begin(), out->end(),
                        [&word](const Suggestion& other) { return other.surface == word.text; });
        if (duplicate) {
            continue;
        }
        out->push_back(Suggestion{word.reading, word.text, SuggestionSource::History});
    }
}

void Suggester::Realtime(const SuggestQuery& query, std::vector<Suggestion>* out) const {
    out->clear();
    if (query.key.empty()) {
        return;
    }
    // key が60文字以下で、Mozc のデータがあるとき。
    if (realtimeConverter_ == nullptr && analyzer_ == nullptr) {
        return;
    }
    if (Utf8Length(query.key) > kRealtimeMaximumCharacters) {
        return;
    }
    std::string surface;
    if (realtimeConverter_ != nullptr) {
        const std::vector<std::string> converted = realtimeConverter_->Convert(query.key);
        if (!converted.empty()) {
            surface = converted.front();  // 1位だけ
        }
    } else {
        for (const AnalyzedToken& token : analyzer_->Analyze(query.key)) {
            surface += token.surface;
        }
    }
    // 表記が key と同じでも出す。
    if (surface.empty()) {
        return;
    }
    out->push_back(Suggestion{query.key, surface, SuggestionSource::Realtime});
}

void Suggester::DictionaryWords(const SuggestQuery& query, const std::list<std::string>& allowed,
                                bool applyFilter, std::vector<Suggestion>* out) const {
    out->clear();
    if ((dictionary_ == nullptr && mozc_ == nullptr) || query.key.empty()) {
        return;
    }
    // 窓は、key が3文字から。一覧は、1文字から。
    if (applyFilter && Utf8Length(query.key) < kDictionaryMinimumCharacters) {
        return;
    }
    const BoundaryRules* rules = mozc_ != nullptr ? mozc_->boundaryRules() : nullptr;
    const size_t keyCharacters = Utf8Length(query.key);

    struct Candidate {
        Suggestion suggestion;
        int32_t cost;
        int32_t lm;
        size_t readingCharacters;
    };
    std::vector<Candidate> candidates;
    size_t matched = 0;
    // 辞書(Dictionary)が無ければ、Mozc の語だけを集める。
    std::deque<DictionaryWord> found;
    if (dictionary_ != nullptr) {
        found = dictionary_->PrefixMatches(query.key, mozc_);
    } else if (mozc_ != nullptr) {
        mozc_->ForEachReadingWithPrefix(
            query.key, [&found, this](const std::string& reading, const MozcData::Word& word) {
                found.push_back(DictionaryWord{reading, mozc_->SurfaceOf(word), true, word.lid,
                                               word.rid, word.cost});
            });
    }
    for (const DictionaryWord& word : found) {
        // 表記が key と同じ語、表記が空の語、読みが当たらない語は除く。
        const bool sameAsKey = word.surface == query.key;
        const bool matchesReading =
            query.pending.empty()
                ? StartsWith(word.reading, query.key)
                : MatchesPending(word.reading, query.base, allowed);
        if (sameAsKey || !matchesReading || word.surface.empty()) {
            continue;
        }
        ++matched;
        // LM = TransitionCost(0, lid) + 語のコスト + SuffixPenalty(rid)。
        // 個人用の辞書の語は、lid と rid が一般名詞、語のコストが userCost(2000)。
        // Mozc のデータが無いときは、LM = 2000。
        int32_t lm = kUserWordCost;
        if (word.mozc) {
            lm = mozc_->TransitionCost(0, word.lid) + word.cost;
            if (rules != nullptr) {
                lm += rules->SuffixPenalty(word.rid);
            }
        }
        const size_t readingCharacters = Utf8Length(word.reading);
        const size_t rest =
            readingCharacters > keyCharacters ? readingCharacters - keyCharacters : 0;
        const int32_t cost =
            lm - static_cast<int32_t>(std::floor(500.0 * std::log(1.0 + static_cast<double>(rest))));
        candidates.push_back(Candidate{{word.reading, word.surface, SuggestionSource::Dictionary},
                                       cost, lm, readingCharacters});
    }

    // コストの小さい順。同じなら、表記のバイト順、読みのバイト順。
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate& a, const Candidate& b) {
                         if (a.cost != b.cost) {
                             return a.cost < b.cost;
                         }
                         if (a.suggestion.surface != b.suggestion.surface) {
                             return a.suggestion.surface < b.suggestion.surface;
                         }
                         return a.suggestion.reading < b.suggestion.reading;
                     });

    // サジェストだけの除外: 当たった語が10以上あるとき、読みが8字以上、LM が 5000 以上で、
    // key の字数が、読みの字数の 0.4 倍以下の語は出さない。
    // 同じ表記は、先に出た1件だけ。コストの小さい順に、まだ無い表記を、out に足す。
    // 予測の一覧(applyFilter が偽)は、先頭の100件だけ使われるので、100件そろったら止める。
    // 同じ表記の判定は、表記の集合(std::unordered_set)で行う(表記の数が多いので、1件ずつ
    // 前と比べると、時間がかかる)。
    std::unordered_set<std::string> seen;
    for (const Candidate& candidate : candidates) {
        if (!applyFilter && out->size() >= kMaxPredictions) {
            break;
        }
        const bool tooLong =
            applyFilter && matched >= kFilterMinimumWords &&
            candidate.readingCharacters >= kFilterMinimumReadingCharacters &&
            candidate.lm >= kFilterMaximumLm &&
            static_cast<double>(keyCharacters) <=
                kFilterMaximumRatio * static_cast<double>(candidate.readingCharacters);
        if (!tooLong && seen.insert(candidate.suggestion.surface).second) {
            out->push_back(candidate.suggestion);
        }
    }
}
