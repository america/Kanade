// mozc.bin の形式と、組み立てる側(変換の実行ファイルと、受け入れテストが使う)。
// 読む側(mmap 経路)は src/MozcData.cpp。このヘッダの定数と ReadingHead を、読む側も参照する。
#pragma once

#include <cstdint>
#include <string>

#include "MozcData.h"  // Word

namespace MozcDataBin {

// 形式の番号。mozc.bin の先頭に書く。Load(mmap 経路)が一致を確かめる。形式を変えたら 1 上げる。
constexpr uint32_t kFormatVersion = 1;

// マジック(mozc.bin の先頭 8 バイト)。
constexpr const char* kMagic = "KANADEMZ";

// 読みの索引の1つ(16バイト)。読みのバイト順に並ぶ。
struct ReadingHead {
    uint32_t keyOffset;   // readingKeys 区間の中の位置
    uint32_t keyLength;   // 読みのバイト数
    uint32_t wordOffset;  // words 区間の語の番号(0 始まり)
    uint32_t wordCount;   // 語の数
};

// dir の文字の Mozc データから、mozc.bin を組み立てて outPath に書く。成功なら true。失敗なら
// false と *error(例外を投げない)。途中のファイルは残さない(書き終わってから outPath に置く)。
// 途中の一時ファイルは outPath と同じディレクトリに作る(入力の dir には何も作らない。
// 失敗しても一時ファイルを残さない)。
// 読むのは、connection_single_column.txt と dictionary00〜09.txt(必須)と、id.def・boundary.def・
// segmenter.def(任意。区切り規則の組み立てに使う。無ければ、区切り規則の無い mozc.bin を作る)。
// 区切り規則は、文字の経路と同じコード(BoundaryRules::Parse。品詞名は id.def の2列目)で組み立て、
// 組み立て済みの表と status 文字列を mozc.bin の boundary 区間に入れる。
// つながり表の値が int16 に収まらない(-32768 未満・32767 超)なら、失敗にする。
bool Build(const std::string& dir, const std::string& outPath, std::string* error);

}  // namespace MozcDataBin
