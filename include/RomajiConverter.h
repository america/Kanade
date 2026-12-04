// RomajiConverter.h
#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// 1キーずつ足していく変換の結果。
struct RomajiStep {
    std::string settled;      // これ以上変わらない、画面の文字(0文字以上)
    std::string pending;      // まだ決まらない綴り(打った文字)
    std::string pendingText;  // pending を、今、画面に見せる文字列
};

// キーボードで打ったローマ字を、Mozc の表と読み方の規則でひらがなに変える。
class RomajiConverter {
public:
    RomajiConverter();

    std::string ToHiragana(const std::string& romaji) const;

    // 1キーずつ足していく API。入力は「今の保留 + 新しい1文字」。
    // settled は、これ以上変わらない画面の文字。pending・pendingText は、新しい保留と、
    // 今、画面に見せる文字列。ToHiragana と、1キーずつ足した結果は一致する。
    RomajiStep Advance(const std::string& pendingAndNewKey) const;

    // 打ちかけの綴り spelling の続きになれる仮名。
    // 表で spelling を打ち終えた時点の保留に、次に打てる1文字を足して行が出たら、その行の出力の
    // 全部。"k" なら か き く け こ と きゃ などの拗音と っ。"ky" なら きゃ きぃ きゅ きぇ きょ だけ。
    // 出力の重複は1つ。表で進めないとき(空の綴りなど)は空。
    std::vector<std::string> ContinuationsOfPending(const std::string& spelling) const;

    // ひらがな(UTF-8)を、ひらがなのブロックの各コードポイントをずらして
    // カタカナに変える。ブロックの外の文字(もともとカタカナ、句読点など)は、
    // そのまま通す。
    std::string ToKatakana(const std::string& hiragana) const;

private:
    struct Entry {
        std::string output;
        std::string next;
    };

    // 表の木を、先頭の文字からたどってキーを探す。
    // 行が見つかれば true。`used` は、木をどこまでたどれたか
    // (先頭の文字が木に無ければ 0)。
    bool LookUpPrefix(const std::string& key, std::string* output,
                      std::string* next, size_t* used, bool* fixed) const;

    std::unordered_map<std::string, Entry> table_;
    // 表のキーの、すべての真の接頭辞(木の中間の節)。
    std::unordered_set<std::string> prefixes_;
};
