#pragma once
#include "ime_common.h"

// Small topmost popup that shows the AI continuation suggestion next to the caret.
class SuggestionWindow {
public:
    SuggestionWindow();
    ~SuggestionWindow();

    static bool RegisterWindowClass(HINSTANCE hInst);

    bool EnsureCreated(HWND owner);
    void Destroy();
    void Show(const std::wstring& suggestion, const RECT& caret, const wchar_t* label = L"续写");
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
    HFONT chipFont_ = nullptr;
    int fontPt_ = 12;
    std::wstring text_;
    std::wstring label_ = L"续写";
};