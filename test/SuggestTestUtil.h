// サジェストのテストで使う補助。
#pragma once

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "../include/Composition.h"
#include "../include/RomajiConverter.h"
#include "../include/Suggester.h"

// 候補の表記だけを、順に取り出す。
inline std::vector<std::string> SurfacesOf(const std::vector<Suggestion>& suggestions) {
    std::vector<std::string> surfaces;
    for (const Suggestion& suggestion : suggestions) {
        surfaces.push_back(suggestion.surface);
    }
    return surfaces;
}

// ローマ字を1キーずつ打った入力中の文字列から、問い合わせを作る。作れなければ、テストを失敗にする。
inline SuggestQuery QueryFromTyping(const RomajiConverter& romaji, const std::string& keys) {
    Composition composition(romaji);
    for (const char key : keys) {
        composition.Type(key);
    }
    SuggestQuery query;
    EXPECT_TRUE(MakeSuggestQuery(composition, &query)) << keys;
    return query;
}
