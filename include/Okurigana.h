// include/Okurigana.h
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "Dictionary.h"

// 語尾(切れ目より後ろ)の最大の文字数。これより長い語尾の切れ目は、試さない。
constexpr size_t kOkuriMaxTailChars = 6;

// ConversionEngine が、送り仮名の候補を入れる位置。単語の候補の先頭から、この件数のあと。
constexpr size_t kOkuriInsertIndex = 3;

// 語尾(ひらがなの UTF-8 文字列)の最初の1文字から、辞書の英字を決める。
// 決められなければ、空のベクタ。
std::vector<char> OkuriganaLetters(const std::string& tail);

// 送り仮名の最初の1文字より後ろ(rest)が、よくある活用語尾か。
bool IsNaturalOkuriEnding(const std::string& rest);

struct OkuriganaGroups {
    std::vector<std::string> natural;
    std::vector<std::string> other;
};

OkuriganaGroups OkuriganaCandidateGroups(const Dictionary& dictionary,
                                         const std::string& reading);

// 読み(ひらがな)に対する、送り仮名つきの候補。
std::vector<std::string> OkuriganaCandidates(const Dictionary& dictionary,
                                              const std::string& reading);
