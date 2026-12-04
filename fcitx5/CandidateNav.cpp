#include "CandidateNav.h"

#include <fcitx-utils/key.h>

#include "../include/CandidateBuilder.h"

namespace kanade {
namespace CandidateNav {

namespace {

// 今のページ番号(0 始まり)。ページを持たないリストでは 0。
int CurrentPage(const fcitx::CandidateList &list) {
    if (const auto *pageable = list.toPageable()) {
        const int page = pageable->currentPage();
        return page < 0 ? 0 : page;
    }
    return 0;
}

// 全体の件数。分からなければ -1。
int ListTotalSize(const fcitx::CandidateList &list) {
    if (const auto *bulk = list.toBulk()) {
        return bulk->totalSize();
    }
    return -1;
}

}  // namespace

void Configure(fcitx::CommonCandidateList &list) {
    list.setPageSize(static_cast<int>(kCandidatePageSize));
    list.setSelectionKey(fcitx::Key::keyListFromString("1 2 3 4 5 6 7 8 9"));
    list.setCursorPositionAfterPaging(
        fcitx::CursorPositionAfterPaging::ResetToFirst);
    list.setCursorIncludeUnselected(false);
    list.setCursorKeepInSamePage(false);
    if (list.totalSize() > 0) {
        list.setGlobalCursorIndex(0);
    }
}

void Next(fcitx::CandidateList &list) {
    const int total = ListTotalSize(list);
    if (total <= 0) {
        return;
    }
    if (auto *movable = list.toCursorMovable()) {
        movable->nextCandidate();
    }
}

void Previous(fcitx::CandidateList &list) {
    const int total = ListTotalSize(list);
    if (total <= 0) {
        return;
    }
    if (auto *movable = list.toCursorMovable()) {
        movable->prevCandidate();
    }
}

void NextPage(fcitx::CandidateList &list) {
    auto *pageable = list.toPageable();
    if (pageable && pageable->hasNext()) {
        pageable->next();
    }
}

void PreviousPage(fcitx::CandidateList &list) {
    auto *pageable = list.toPageable();
    if (pageable && pageable->hasPrev()) {
        pageable->prev();
    }
}

int SelectedIndex(const fcitx::CandidateList &list) {
    const int cursor = list.cursorIndex();
    if (cursor < 0) {
        return -1;
    }
    return CurrentPage(list) * static_cast<int>(kCandidatePageSize) + cursor;
}

int IndexForDigit(const fcitx::CandidateList &list, int digit) {
    if (digit < 1 || digit > 9) {
        return -1;
    }
    const int slot = digit - 1;
    if (slot >= list.size()) {
        return -1;
    }
    return CurrentPage(list) * static_cast<int>(kCandidatePageSize) + slot;
}

std::string PositionText(const fcitx::CandidateList &list) {
    const int total = ListTotalSize(list);
    if (total <= 0) {
        return "";
    }
    const int index = SelectedIndex(list);
    if (index < 0) {
        return "";
    }
    return std::to_string(index + 1) + "/" + std::to_string(total);
}

void SelectIndex(fcitx::CommonCandidateList &list, int index) {
    if (index < 0 || index >= list.totalSize()) {
        return;
    }
    // ページを先に動かす。setGlobalCursorIndex は、ページを動かさない。
    list.setPage(index / static_cast<int>(kCandidatePageSize));
    list.setGlobalCursorIndex(index);
}

}  // namespace CandidateNav
}  // namespace kanade
