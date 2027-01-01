#include "candidate_window.h"

namespace {
const wchar_t* kWindowClass = L"TsfIMECandidateWindow";
const int kPadX = 6;
const int kPadY = 5;
const int kItemPadX = 8;
const int kNumGap = 5;

inline int S(int v, UINT dpi) { return MulDiv(v, (int)dpi, 96); }
}

CandidateWindow::CandidateWindow() = default;

CandidateWindow::~CandidateWindow() {
    Destroy();
}

bool CandidateWindow::RegisterWindowClass(HINSTANCE hInst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = &CandidateWindow::WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClass;
    ATOM a = RegisterClassExW(&wc);
    return a != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void CandidateWindow::RecreateFonts() {
    if (font_) { DeleteObject(font_); font_ = nullptr; }
    if (smallFont_) { DeleteObject(smallFont_); smallFont_ = nullptr; }
    font_ = CreateFontW(-S(fontPt_, dpi_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    int sp = fontPt_ * 3 / 4;
    if (sp < 8) sp = 8;
    smallFont_ = CreateFontW(-S(sp, dpi_), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void CandidateWindow::SetFontPt(int pt) {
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

bool CandidateWindow::EnsureCreated(HWND owner) {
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

void CandidateWindow::Destroy() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (font_) { DeleteObject(font_); font_ = nullptr; }
    if (smallFont_) { DeleteObject(smallFont_); smallFont_ = nullptr; }
    items_.clear();
}

void CandidateWindow::Hide() {
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void CandidateWindow::Measure(int& outW, int& outH) const {
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = nullptr;
    if (font_) old = SelectObject(dc, font_);
    TEXTMETRICW tm = {};
    if (font_) GetTextMetricsW(dc, &tm);
    int textH = tm.tmHeight > 0 ? tm.tmHeight : S(16, dpi_);
    int total = S(kPadX * 2, dpi_);
    for (size_t i = 0; i < items_.size(); ++i) {
        SIZE s1 = {}, s2 = {};
        std::wstring num = std::to_wstring(i + 1);
        if (smallFont_) {
            SelectObject(dc, smallFont_);
            GetTextExtentPoint32W(dc, num.c_str(), (int)num.size(), &s1);
        }
        if (font_) {
            SelectObject(dc, font_);
            GetTextExtentPoint32W(dc, items_[i].c_str(), (int)items_[i].size(), &s2);
        }
        total += S(kItemPadX * 2 + 4, dpi_) + s1.cx + S(kNumGap, dpi_) + s2.cx;
    }
    if (old) SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    outW = total;
    outH = textH + S(kPadY * 2, dpi_) + 2;
}

void CandidateWindow::Paint(HDC hdc) const {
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

    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(206, 210, 219));
    HGDIOBJ oldPen = SelectObject(mem, borderPen);
    HGDIOBJ oldBrush = SelectObject(mem, GetStockObject(NULL_BRUSH));
    Rectangle(mem, 0, 0, w, h);
    SetBkMode(mem, TRANSPARENT);

    int x = S(kPadX, dpi_);
    for (size_t i = 0; i < items_.size(); ++i) {
        const std::wstring num = std::to_wstring(i + 1);
        SIZE s1 = {}, s2 = {};
        SelectObject(mem, smallFont_);
        GetTextExtentPoint32W(mem, num.c_str(), (int)num.size(), &s1);
        SelectObject(mem, font_);
        GetTextExtentPoint32W(mem, items_[i].c_str(), (int)items_[i].size(), &s2);

        const int numGap = S(kNumGap, dpi_);
        const int itemPad = S(kItemPadX, dpi_);
        const int itemW = itemPad * 2 + s1.cx + numGap + s2.cx + S(4, dpi_);
        const RECT ir = { x, 1, x + itemW, h - 1 };
        const bool selected = ((int)i == selected_);
        if (selected) {
            HBRUSH sb = CreateSolidBrush(RGB(226, 240, 255));
            HPEN sp = CreatePen(PS_SOLID, 1, RGB(191, 219, 250));
            HGDIOBJ ob = SelectObject(mem, sb);
            HGDIOBJ op = SelectObject(mem, sp);
            RoundRect(mem, ir.left + S(2, dpi_), ir.top + S(3, dpi_), ir.right - S(2, dpi_), ir.bottom - S(2, dpi_),
                S(8, dpi_), S(8, dpi_));
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(sb);
            DeleteObject(sp);
        }
        SetTextColor(mem, selected ? RGB(0, 102, 204) : RGB(138, 143, 153));
        SelectObject(mem, smallFont_);
        RECT nr = { x + itemPad, 0, x + itemPad + s1.cx + 2, h };
        DrawTextW(mem, num.c_str(), -1, &nr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SetTextColor(mem, selected ? RGB(0, 82, 180) : RGB(32, 33, 36));
        SelectObject(mem, font_);
        RECT wr = { x + itemPad + s1.cx + numGap, 0, x + itemPad + s1.cx + numGap + s2.cx + 2, h };
        DrawTextW(mem, items_[i].c_str(), -1, &wr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        x += itemW;
    }
    SelectObject(mem, oldBrush);
    SelectObject(mem, oldPen);
    DeleteObject(borderPen);
    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

LRESULT CALLBACK CandidateWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    CandidateWindow* self = reinterpret_cast<CandidateWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const CREATESTRUCTW* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<CandidateWindow*>(cs->lpCreateParams);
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

void CandidateWindow::Show(const std::vector<std::wstring>& items, int selected, const RECT& caret) {
    if (items.empty()) {
        Hide();
        return;
    }
    if ((!hwnd_ || !IsWindow(hwnd_)) && !EnsureCreated(GetFocus())) return;
    items_ = items;
    selected_ = selected;
    int w = 0, h = 0;
    Measure(w, h);

    int x = caret.left;
    int y = caret.bottom + S(4, dpi_);
    HMONITOR mon = MonitorFromPoint(POINT{ caret.left, caret.bottom }, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        const RECT wa = mi.rcWork;
        if (x + w > wa.right) x = wa.right - w;
        if (x < wa.left) x = wa.left;
        if (y + h > wa.bottom) y = caret.top - h - S(4, dpi_);
        if (y < wa.top) y = wa.top;
    }
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);
}