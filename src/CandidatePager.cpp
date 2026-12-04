#include "../include/CandidatePager.h"

#include <algorithm>

namespace kanade {
namespace CandidatePager {

int PageOf(int selected) {
    if (selected < 0) {
        return 0;
    }
    return selected / kPageSize;
}

int PageSizeAt(int selected, int total) {
    if (total <= 0) {
        return 0;
    }
    const int page = PageOf(selected < 0 ? 0 : selected);
    const int start = page * kPageSize;
    if (start >= total) {
        return 0;
    }
    return std::min(kPageSize, total - start);
}

int Next(int selected, int total) {
    if (total <= 0 || selected < 0 || selected >= total) {
        return selected;
    }
    return (selected + 1) % total;
}

int Previous(int selected, int total) {
    if (total <= 0 || selected < 0 || selected >= total) {
        return selected;
    }
    return (selected - 1 + total) % total;
}

int NextPage(int selected, int total) {
    if (total <= 0 || selected < 0 || selected >= total) {
        return selected;
    }
    const int page = selected / kPageSize;
    const int next = (page + 1) * kPageSize;
    return next < total ? next : selected;
}

int PreviousPage(int selected, int total) {
    if (total <= 0 || selected < 0 || selected >= total) {
        return selected;
    }
    const int page = selected / kPageSize;
    return page > 0 ? (page - 1) * kPageSize : selected;
}

int IndexForDigit(int selected, int total, int digit) {
    if (digit < 1 || digit > 9 || selected < 0 || selected >= total) {
        return -1;
    }
    const int slot = digit - 1;
    if (slot >= PageSizeAt(selected, total)) {
        return -1;
    }
    return PageOf(selected) * kPageSize + slot;
}

std::string PositionText(int selected, int total) {
    if (total <= 0 || selected < 0 || selected >= total) {
        return "";
    }
    return std::to_string(selected + 1) + "/" + std::to_string(total);
}

}  // namespace CandidatePager
}  // namespace kanade
