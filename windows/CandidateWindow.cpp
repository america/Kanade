#include "CandidateWindow.h"

#include <algorithm>
#include "KanadeGuids.h"

namespace kanade_win {

namespace {
constexpr const wchar_t* kCandidateClass = L"KanadeTSFCandidateWindow";
constexpr int kRowHeight = 28;
constexpr int kPaddingX = 12;
constexpr int kPaddingY = 6;
constexpr int kFooterHeight = 22;
constexpr int kMinWidth = 220;
constexpr int kMaxWidth = 420;
}  // namespace

CandidateWindow::~CandidateWindow() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
}

bool CandidateWindow::EnsureCreated() {
    if (hwnd_) return true;

    WNDCLASSEXW wc {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &CandidateWindow::WndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kCandidateClass;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kCandidateClass,
        L"",
        WS_POPUP | WS_BORDER,
        0, 0, kMinWidth, 100,
        nullptr, nullptr, g_hInst, this);
    if (!hwnd_) return false;

    font_ = CreateFontW(
        -16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Yu Gothic UI");
    return true;
}

void CandidateWindow::Show(const std::vector<std::wstring>& candidates,
                           int selectedIndex,
                           const std::wstring& positionText,
                           int anchorX,
                           int anchorY) {
    if (candidates.empty()) {
        Hide();
        return;
    }
    if (!EnsureCreated()) return;

    candidates_ = candidates;
    selectedIndex_ = selectedIndex;
    positionText_ = positionText;

    int rows = static_cast<int>(candidates_.size());
    int height = kPaddingY * 2 + rows * kRowHeight + (positionText_.empty() ? 0 : kFooterHeight);
    int width = kMinWidth;

    HDC hdc = GetDC(hwnd_);
    if (hdc) {
        HGDIOBJ old = font_ ? SelectObject(hdc, font_) : nullptr;
        for (int i = 0; i < rows; ++i) {
            std::wstring line = std::to_wstring(i + 1) + L". " + candidates_[static_cast<size_t>(i)];
            SIZE sz {};
            if (GetTextExtentPoint32W(hdc, line.c_str(), static_cast<int>(line.size()), &sz)) {
                width = std::max(width, static_cast<int>(sz.cx) + kPaddingX * 2 + 16);
            }
        }
        if (old) SelectObject(hdc, old);
        ReleaseDC(hwnd_, hdc);
    }
    width = std::min(width, kMaxWidth);

    // Keep inside current monitor work area
    POINT pt {anchorX, anchorY};
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi {};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi)) {
        if (anchorX + width > mi.rcWork.right) {
            anchorX = std::max(static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right) - width);
        }
        if (anchorY + height > mi.rcWork.bottom) {
            anchorY = std::max(static_cast<int>(mi.rcWork.top), anchorY - height - 28);
        }
    }

    SetWindowPos(hwnd_, HWND_TOPMOST, anchorX, anchorY, width, height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void CandidateWindow::Hide() {
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void CandidateWindow::Paint(HDC hdc) {
    RECT rc {};
    GetClientRect(hwnd_, &rc);

    // Kanade Indigo theme (#1B1E42 bg, #5860D8 selected, #F3F5FF text)
    HBRUSH bgBrush = CreateSolidBrush(RGB(0x1B, 0x1E, 0x42));
    FillRect(hdc, &rc, bgBrush);
    DeleteObject(bgBrush);

    HGDIOBJ oldFont = font_ ? SelectObject(hdc, font_) : nullptr;
    SetBkMode(hdc, TRANSPARENT);

    int pageSelected = (selectedIndex_ >= 0) ? (selectedIndex_ % 9) : -1;
    for (int i = 0; i < static_cast<int>(candidates_.size()); ++i) {
        RECT rowRc {
            4,
            kPaddingY + i * kRowHeight,
            rc.right - 4,
            kPaddingY + (i + 1) * kRowHeight
        };
        if (i == pageSelected) {
            HBRUSH selBrush = CreateSolidBrush(RGB(0x58, 0x60, 0xD8));
            FillRect(hdc, &rowRc, selBrush);
            DeleteObject(selBrush);
            SetTextColor(hdc, RGB(0xFF, 0xFF, 0xFF));
        } else {
            SetTextColor(hdc, RGB(0xF3, 0xF5, 0xFF));
        }
        std::wstring line = std::to_wstring(i + 1) + L". " + candidates_[static_cast<size_t>(i)];
        RECT textRc = rowRc;
        textRc.left += kPaddingX - 4;
        textRc.right -= kPaddingX - 4;
        DrawTextW(hdc, line.c_str(), static_cast<int>(line.size()), &textRc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    if (!positionText_.empty()) {
        RECT footRc {
            kPaddingX,
            rc.bottom - kFooterHeight - 2,
            rc.right - kPaddingX,
            rc.bottom - 2
        };
        SetTextColor(hdc, RGB(0xAA, 0xB2, 0xDF));
        std::wstring footer = L"Kanade  " + positionText_;
        DrawTextW(hdc, footer.c_str(), static_cast<int>(footer.size()), &footRc,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    if (oldFont) SelectObject(hdc, oldFont);
}

LRESULT CALLBACK CandidateWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    auto* self = reinterpret_cast<CandidateWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_PAINT && self) {
        PAINTSTRUCT ps {};
        HDC hdc = BeginPaint(hwnd, &ps);
        self->Paint(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace kanade_win
