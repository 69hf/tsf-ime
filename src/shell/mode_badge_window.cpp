#include "mode_badge_window.h"

namespace {
const wchar_t* kWindowClass = L"TsfIMEModeBadge";
const int kPadX = 12;
const int kPadY = 6;
const int kDot = 7;
const int kDotGap = 8;

inline int S(int v, UINT dpi) { return MulDiv(v, (int)dpi, 96); }
}

ModeBadgeWindow::ModeBadgeWindow() = default;

ModeBadgeWindow::~ModeBadgeWindow() {
    Destroy();
}

bool ModeBadgeWindow::RegisterWindowClass(HINSTANCE hInst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = &ModeBadgeWindow::WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClass;
    ATOM a = RegisterClassExW(&wc);
    return a != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void ModeBadgeWindow::RecreateFonts() {
    if (font_) { DeleteObject(font_); font_ = nullptr; }
    font_ = CreateFontW(-S(fontPt_, dpi_), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
}

void ModeBadgeWindow::SetFontPt(int pt) {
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

bool ModeBadgeWindow::EnsureCreated(HWND owner) {
    if (hwnd_ && IsWindow(hwnd_)) return true;
    owner_ = owner;
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        kWindowClass, L"", WS_POPUP, 0, 0, 10, 10, owner, nullptr, g_hInst, this);
    if (!hwnd_) return false;
    dpi_ = GetDpiForWindow(owner ? owner : hwnd_);
    if (!dpi_) dpi_ = 96;
    RecreateFonts();
    return true;
}

void ModeBadgeWindow::Destroy() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (font_) { DeleteObject(font_); font_ = nullptr; }
}

void ModeBadgeWindow::Hide() {
    if (hwnd_ && IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
}

void ModeBadgeWindow::Measure(int& outW, int& outH) const {
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = nullptr;
    TEXTMETRICW tm = {};
    SIZE sz = {};
    if (font_) {
        old = SelectObject(dc, font_);
        GetTextMetricsW(dc, &tm);
        GetTextExtentPoint32W(dc, chinese_ ? L"中文" : L"英文", 2, &sz);
    }
    if (old) SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    const int textH = tm.tmHeight > 0 ? tm.tmHeight : S(18, dpi_);
    outW = S(kPadX * 2 + kDot + kDotGap, dpi_) + sz.cx;
    outH = textH + S(kPadY * 2, dpi_) + 1;
}

void ModeBadgeWindow::Paint(HDC hdc) const {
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

    const COLORREF accent = chinese_ ? RGB(0, 78, 175) : RGB(70, 70, 70);
    const COLORREF border = chinese_ ? RGB(178, 204, 240) : RGB(200, 200, 200);
    const COLORREF dot = chinese_ ? RGB(64, 130, 230) : RGB(140, 140, 140);

    HPEN borderPen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldPen = SelectObject(mem, borderPen);
    HGDIOBJ oldBrush = SelectObject(mem, GetStockObject(NULL_BRUSH));
    RoundRect(mem, 0, 0, w, h, S(9, dpi_), S(9, dpi_));
    SetBkMode(mem, TRANSPARENT);

    // Small coloured status dot.
    const int d = S(kDot, dpi_);
    const int x0 = S(kPadX, dpi_);
    const int cy = h / 2;
    HBRUSH dotBrush = CreateSolidBrush(dot);
    HGDIOBJ oldB = SelectObject(mem, dotBrush);
    HGDIOBJ oldP = SelectObject(mem, GetStockObject(NULL_PEN));
    Ellipse(mem, x0, cy - d / 2, x0 + d, cy - d / 2 + d);
    SelectObject(mem, oldP);
    SelectObject(mem, oldB);
    DeleteObject(dotBrush);

    SetTextColor(mem, accent);
    if (font_) SelectObject(mem, font_);
    RECT tr = { x0 + d + S(kDotGap, dpi_), 0, w - S(kPadX - 2, dpi_), h };
    DrawTextW(mem, chinese_ ? L"中文" : L"英文", -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(mem, oldBrush);
    SelectObject(mem, oldPen);
    DeleteObject(borderPen);
    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

LRESULT CALLBACK ModeBadgeWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ModeBadgeWindow* self = reinterpret_cast<ModeBadgeWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const CREATESTRUCTW* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<ModeBadgeWindow*>(cs->lpCreateParams);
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
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ModeBadgeWindow::Show(const RECT& caret, bool chinese) {
    if ((!hwnd_ || !IsWindow(hwnd_)) && !EnsureCreated(GetFocus())) return;
    chinese_ = chinese;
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
