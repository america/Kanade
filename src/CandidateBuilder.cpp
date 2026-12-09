#include "../include/CandidateBuilder.h"

#include <algorithm>

// 辞書の候補に、カタカナを足す。
//   - katakana が空: 辞書の候補だけ。すべて learnable = true。
//   - katakana が辞書の候補のどれかと同じ文字列: 足さない(その候補が元の位置に残る)。
//   - それ以外: 辞書の候補を、渡された順に全部並べたあと(最後)に、カタカナを1件足す。
// 足したカタカナも learnable = true とし、選択時に学習対象にする。
std::vector<CandidateEntry> BuildCandidates(
    const std::vector<std::string>& dictionaryCandidates,
    const std::string& katakana) {
    std::vector<CandidateEntry> entries;
    entries.reserve(dictionaryCandidates.size() + (katakana.empty() ? 0 : 1));

    for (const std::string& candidate : dictionaryCandidates) {
        entries.push_back({candidate, true});
    }

    if (!katakana.empty() &&
        std::find(dictionaryCandidates.begin(), dictionaryCandidates.end(),
                  katakana) == dictionaryCandidates.end()) {
        entries.push_back({katakana, true});
    }

    return entries;
}
