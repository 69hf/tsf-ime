#include "suggestion_window.h"

namespace {
const wchar_t* kWindowClass = L"TsfIMESuggestionWindow";
const int kPadX = 8;
const int kPadY = 6;
const int kChipPadX = 6;
const int kChipGap = 8;
const int kLabelGap = 6;

inline int S(int v, UINT dpi) { return MulDiv(v, (int)dpi, 96); }
}

SuggestionWindow::SuggestionWindow() = default;

SuggestionWindow::~SuggestionWindow() {
    Destroy();
}

bool SuggestionWindow::RegisterWindowClass(HINSTANCE hInst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = &SuggestionWindow::WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClass;
    ATOM a = RegisterClassExW(&wc);
    return a != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void SuggestionWindow::RecreateFonts() {
    if (font_) { DeleteObject(font_); font_ = nullptr; }
    if (chipFont_) { DeleteObject(chipFont_); chipFont_ = nullptr; }
    font_ = CreateFontW(-S(fontPt_, dpi_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    int cp = fontPt_ - 4;
    if (cp < 8) cp = 8;
    chipFont_ = CreateFontW(-S(cp, dpi_), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void SuggestionWindow::SetFontPt(int pt) {
    if (pt < 8) pt = 8;
    if (pt > 48) pt = 48;
    if (pt == fontPt_) return;
    fontPt_ = pt;
    if (hwnd_) {
        if (dpi_ == 0) dpi_ = 96;
        RecreateFonts();
        if (IsWindowVisible(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
            UpdateWindow(hwnd_);
        }
    }
}

bool SuggestionWindow::EnsureCreated(HWND owner) {
    if (hwnd_ && IsWindow(hwnd_)) return true;
    owner_ = owner;
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        kWindowClass, L"", WS_POPUP, 0, 0, 10, 10, owner, nullptr, g_hInst, this);
    if (!hwnd_) return false;
    dpi_ = GetDpiForWindow(owner ? owner : hwnd_);
    if (!dpi_) dpi_ = 96;
    RecreateFonts();
    return true;
}

void SuggestionWindow::Destroy() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (font_) { DeleteObject(font_); font_ = nullptr; }
    if (chipFont_) { DeleteObject(chipFont_); chipFont_ = nullptr; }
    text_.clear();
}

void SuggestionWindow::Hide() {
    if (hwnd_ && IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
}

void SuggestionWindow::Measure(int& outW, int& outH) const {
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = nullptr;
    TEXTMETRICW tm = {};
    if (font_) {
        old = SelectObject(dc, font_);
        GetTextMetricsW(dc, &tm);
    }
    const int textH = tm.tmHeight > 0 ? tm.tmHeight : S(16, dpi_);

    SIZE chip = {}, textSz = {}, labelSz = {};
    if (chipFont_) {
        SelectObject(dc, chipFont_);
        GetTextExtentPoint32W(dc, L"Tab", 3, &chip);
    }
    if (font_) {
        SelectObject(dc, font_);
        GetTextExtentPoint32W(dc, text_.c_str(), (int)text_.size(), &textSz);
        GetTextExtentPoint32W(dc, label_.c_str(), (int)label_.size(), &labelSz);
    }
    if (old) SelectObject(dc, old);
    ReleaseDC(nullptr, dc);

    const int chipW = chip.cx + S(kChipPadX * 2, dpi_);
    const int labelW = labelSz.cx + 2;
    int w = S(kPadX * 2, dpi_) + chipW + S(kChipGap, dpi_) + labelW + S(kLabelGap, dpi_) + textSz.cx + S(4, dpi_);
    const int maxW = S(720, dpi_);
    if (w > maxW) w = maxW;
    outW = w;
    outH = textH + S(kPadY * 2, dpi_) + 2;
}

void SuggestionWindow::Paint(HDC hdc) const {
    RECT rc = {};
    GetClientRect(hwnd_, &rc);
    const int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) return;

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);

    HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(mem, &rc, bg);
    DeleteObject(bg);

    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(178, 204, 240));
    HGDIOBJ oldPen = SelectObject(mem, borderPen);
    HGDIOBJ oldBrush = SelectObject(mem, GetStockObject(NULL_BRUSH));
    RoundRect(mem, 0, 0, w, h, S(8, dpi_), S(8, dpi_));
    SetBkMode(mem, TRANSPARENT);

    // "Tab" key chip
    SIZE chip = {}, labelSz = {}, textSz = {};
    SelectObject(mem, chipFont_);
    GetTextExtentPoint32W(mem, L"Tab", 3, &chip);
    SelectObject(mem, font_);
    GetTextExtentPoint32W(mem, label_.c_str(), (int)label_.size(), &labelSz);
    GetTextExtentPoint32W(mem, text_.c_str(), (int)text_.size(), &textSz);

    const int chipW = chip.cx + S(kChipPadX * 2, dpi_);
    const int chipH = chip.cy + S(4, dpi_);
    const int cy = h / 2;
    const RECT cr = { S(kPadX, dpi_), cy - chipH / 2, S(kPadX, dpi_) + chipW, cy - chipH / 2 + chipH };
    HBRUSH cb = CreateSolidBrush(RGB(235, 242, 253));
    HPEN cp = CreatePen(PS_SOLID, 1, RGB(188, 210, 242));
    HGDIOBJ ob = SelectObject(mem, cb);
    HGDIOBJ op = SelectObject(mem, cp);
    RoundRect(mem, cr.left, cr.top, cr.right, cr.bottom, S(5, dpi_), S(5, dpi_));
    SelectObject(mem, ob);
    SelectObject(mem, op);
    DeleteObject(cb);
    DeleteObject(cp);

    SetTextColor(mem, RGB(64, 96, 150));
    SelectObject(mem, chipFont_);
    RECT crt = cr;
    DrawTextW(mem, L"Tab", -1, &crt, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    int x = cr.right + S(kChipGap, dpi_);
    SetTextColor(mem, RGB(138, 143, 153));
    SelectObject(mem, font_);
    RECT lr = { x, 0, x + labelSz.cx + 2, h };
    DrawTextW(mem, label_.c_str(), (int)label_.size(), &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    x += labelSz.cx + S(kLabelGap, dpi_);

    SetTextColor(mem, RGB(0, 78, 175));
    RECT tr = { x, 0, w - S(kPadX, dpi_) + 2, h };
    DrawTextW(mem, text_.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

    SelectObject(mem, oldBrush);
    SelectObject(mem, oldPen);
    DeleteObject(borderPen);
    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

LRESULT CALLBACK SuggestionWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SuggestionWindow* self = reinterpret_cast<SuggestionWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const CREATESTRUCTW* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<SuggestionWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return TRUE;
    }
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        if (self) {
            PAINTSTRUCT ps = {};
            HDC hdc = BeginPaint(hwnd, &ps);
            self->Paint(hdc);
            EndPaint(hwnd, &ps);
        }
        return 0;
    }
    case WM_PRINTCLIENT: {
        if (self) self->Paint(reinterpret_cast<HDC>(wParam));
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void SuggestionWindow::Show(const std::wstring& suggestion, const RECT& caret, const wchar_t* label) {
    if (suggestion.empty()) {
        Hide();
        return;
    }
    if ((!hwnd_ || !IsWindow(hwnd_)) && !EnsureCreated(GetFocus())) return;
    label_ = (label && *label) ? label : L"续写";
    text_ = suggestion;
    int w = 0, h = 0;
    Measure(w, h);

    int x = caret.left;
    int y = caret.bottom + S(5, dpi_);
    HMONITOR mon = MonitorFromPoint(POINT{ caret.left, caret.bottom }, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        const RECT wa = mi.rcWork;
        if (x + w > wa.right) x = wa.right - w;
        if (x < wa.left) x = wa.left;
        if (y + h > wa.bottom) y = caret.top - h - S(5, dpi_);
        if (y < wa.top) y = wa.top;
    }
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);
}