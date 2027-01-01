#pragma once
#include "ime_common.h"

// Small transient topmost badge near the caret that says "中文" or "英文", so the user can
// always see the current input mode (especially after a Shift tap). It never takes focus
// and hides itself after a short time (timer lives in TextService).
class ModeBadgeWindow {
public:
    ModeBadgeWindow();
    ~ModeBadgeWindow();

    static bool RegisterWindowClass(HINSTANCE hInst);

    bool EnsureCreated(HWND owner);
    void Destroy();
    void Show(const RECT& caret, bool chinese);
    void Hide();
    bool IsVisible() const { return hwnd_ != nullptr && IsWindowVisible(hwnd_); }
    void SetFontPt(int pt);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void Paint(HDC hdc) const;
    void Measure(int& outW, int& outH) const;
    void RecreateFonts();

    HWND hwnd_ = nullptr;
    HWND owner_ = nullptr;
    UINT dpi_ = 96;
    HFONT font_ = nullptr;
    int fontPt_ = 16;
    bool chinese_ = true;
};
