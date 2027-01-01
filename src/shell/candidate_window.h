#pragma once
#include "ime_common.h"

// A tiny topmost popup that draws the candidate list next to the caret.
class CandidateWindow {
public:
    CandidateWindow();
    ~CandidateWindow();

    static bool RegisterWindowClass(HINSTANCE hInst);

    bool EnsureCreated(HWND owner);
    void Destroy();
    void Show(const std::vector<std::wstring>& items, int selected, const RECT& caret);
    void Hide();
    bool IsVisible() const { return hwnd_ != nullptr && IsWindowVisible(hwnd_); }
    void SetFontPt(int pt);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void Paint(HDC hdc) const;
    void RecreateFonts();
    void Measure(int& outW, int& outH) const;

    HWND hwnd_ = nullptr;
    HWND owner_ = nullptr;
    UINT dpi_ = 96;
    HFONT font_ = nullptr;
    HFONT smallFont_ = nullptr;
    std::vector<std::wstring> items_;
    int selected_ = 0;
    int fontPt_ = 12;
};