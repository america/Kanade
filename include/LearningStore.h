// LearningStore.h
#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <string>

// 学習の1件(読みと表記と、選ばれた回数)。field 名は、読みが reading、表記が text。
struct LearnedWord {
    std::string reading;
    std::string text;
    uint32_t count;
};

// 読みごとに、どの候補が何回選ばれたかを覚えて、タブ区切りのファイルに
// 保存・読み込みする。使うのは標準ライブラリだけで、ファイルの場所は
// 呼び出す側(fcitx5 の層など)が決める。
class LearningStore {
public:
    // 読み reading で、候補 candidate が選ばれた回数を 1 増やす。
    // 記録できたら true。記録できない入力なら、何も変えずに false。
    bool Record(const std::string& reading, const std::string& candidate);

    // 選ばれた回数。記録が無ければ 0。
    uint32_t Count(const std::string& reading, const std::string& candidate) const;

    // 読みが prefix で始まる記録を、すべて集める。
    // 並びは、std::map の順(読みのバイト順、同じ読みの中は表記のバイト順)。prefix が空なら空。
    // std::deque を返すのは、受け取る側(Suggester)が、値をコピーせずに回せるため。
    std::deque<LearnedWord> PrefixMatches(const std::string& prefix) const;

    // ファイルから読み込む。成功なら true。
    bool Load(const std::string& path);

    // ファイルへ保存する。成功なら true。このオブジェクトは変えない。
    bool Save(const std::string& path) const;

    // 保存先のパスを決める純粋関数。環境変数も、ファイルも見ない。
    static std::string DefaultPath(const std::string& xdgDataHome,
                                   const std::string& home);

private:
    std::map<std::string, std::map<std::string, uint32_t>> counts_;
};
