// CandidatePager.h
#pragma once

#include <string>

// 候補のページ・添字の計算。fcitx5 の CandidateNav(共通候補リストの上で動く)の式を、
// fcitx5 に依存しない純関数にしたもの。Android の JNI セッション(KanadeSession)が使う。
// 式は fcitx5/CandidateNav.cpp と同じ(1 ページ 9 件 = CandidateBuilder.h の
// kCandidatePageSize)。
//
// どの関数も例外を投げない。範囲外の selected・total は、防衛的に扱う
// (KanadeSession からは、その範囲外の selected を渡さない)。

namespace kanade {
namespace CandidatePager {

constexpr int kPageSize = 9;  // CandidateBuilder.h の kCandidatePageSize と同じ値

// 全体の添字の、今のページ番号(0 始まり)。selected < 0 は 0。
int PageOf(int selected);

// そのページの件数(1〜9)。total <= 0 は 0。
int PageSizeAt(int selected, int total);

// 次の候補。末尾の次は先頭。範囲外は selected をそのまま返す。
int Next(int selected, int total);

// 前の候補。先頭の前は末尾。範囲外は selected をそのまま返す。
int Previous(int selected, int total);

// 次のページの先頭。最終ページでは変えない。範囲外は selected をそのまま返す。
int NextPage(int selected, int total);

// 前のページの先頭。最初のページでは変えない。範囲外は selected をそのまま返す。
int PreviousPage(int selected, int total);

// 数字 1〜9 に対応する全体の添字。1〜9 以外、selected < 0、selected >= total、
// そのページに無い番号は -1。式は page*9 + (digit-1)。
int IndexForDigit(int selected, int total, int digit);

// 「番号/総数」。total <= 0 か selected < 0 か selected >= total は空文字列。
std::string PositionText(int selected, int total);

}  // namespace CandidatePager
}  // namespace kanade
