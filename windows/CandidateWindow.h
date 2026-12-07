#pragma once

#include <windows.h>
#include <string>
#include <vector>

namespace kanade_win {

class CandidateWindow {
public:
    CandidateWindow() = default;
    ~CandidateWindow();

    void Show(const std::vector<std::wstring>& candidates,
              int selectedIndex,
              const std::wstring& positionText,
              int anchorX,
              int anchorY);
    void Hide();

private:
    bool EnsureCreated();
    void Paint(HDC hdc);
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    std::vector<std::wstring> candidates_;
    int selectedIndex_ = -1;
    std::wstring positionText_;
};

}  // namespace kanade_win
