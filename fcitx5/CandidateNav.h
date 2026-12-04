// CandidateNav.h
#pragma once

#include <fcitx/candidatelist.h>

#include <string>

namespace kanade {
namespace CandidateNav {

// 候補を全部入れたあとに呼ぶ。一覧の設定をして、候補が1件以上あれば、全体の0番を選択する。
// 空のリストでは、何も選択しない(例外を投げない)。
void Configure(fcitx::CommonCandidateList &list);

// 次の候補へ。末尾の次は先頭に回り込む。ページは、選択に付いてくる。
void Next(fcitx::CandidateList &list);

// 前の候補へ。先頭の前は末尾に回り込む。ページは、選択に付いてくる。
void Previous(fcitx::CandidateList &list);

// 次のページの先頭を選択する。最終ページでは、何もしない(回り込まない。選択も動かさない)。
void NextPage(fcitx::CandidateList &list);

// 前のページの先頭を選択する。最初のページでは、何もしない(同上)。
void PreviousPage(fcitx::CandidateList &list);

// 選択中の候補の、全体の添字(0 始まり)。選択が無ければ -1。
int SelectedIndex(const fcitx::CandidateList &list);

// 数字キーの数字(1〜9)に対応する候補の、全体の添字。
// 今表示しているページの、1〜9 は1〜9番目。0 は選択の番号ではないので -1。
// そのページに無い番号や、範囲外の数字(0〜9 以外)も -1。
int IndexForDigit(const fcitx::CandidateList &list, int digit);

// 位置と総数の表示。「選択中の番号/総数」(例: 1/26)。
// 番号は、全体の通し番号(1始まり)。リストが空、または選択が無ければ空文字列。
std::string PositionText(const fcitx::CandidateList &list);

// 全体の添字 index の候補を選択する(ページも、その候補があるページにする)。
// index が負、または範囲外(totalSize() 以上)、またはリストが空なら、何もしない(例外を投げない)。
// 呼んだあと、SelectedIndex(list) == index。ページを動かしたあとに setGlobalCursorIndex を呼ぶ
// (setGlobalCursorIndex は、ページを動かさない)。
void SelectIndex(fcitx::CommonCandidateList &list, int index);

}  // namespace CandidateNav
}  // namespace kanade
