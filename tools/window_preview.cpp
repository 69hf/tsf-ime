// Renders the candidate window with sample data and captures the window itself
// (PrintWindow, not a screen grab) so the GDI drawing can be checked headlessly.
#include "../src/shell/candidate_window.h"
#include "../src/shell/suggestion_window.h"
#include "../src/shell/mode_badge_window.h"
#include <cstdio>
#include <vector>

static bool SaveBmp(const wchar_t* path, HDC src, int x, int y, int w, int h) {
    HDC mem = CreateCompatibleDC(src);
    HBITMAP bmp = CreateCompatibleBitmap(src, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, w, h, src, x, y, SRCCOPY);
    BITMAPINFOHEADER bi = {};
    bi.biSize = sizeof(bi);
    bi.biWidth = w;
    bi.biHeight = -h;
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    bi.biCompression = BI_RGB;
    std::vector<BYTE> px((size_t)w * (size_t)h * 4);
    GetDIBits(mem, bmp, 0, (UINT)h, px.data(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS);
    BITMAPFILEHEADER fh = {};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(bi);
    fh.bfSize = fh.bfOffBits + (DWORD)px.size();
    FILE* f = nullptr;
    _wfopen_s(&f, path, L"wb");
    bool ok = false;
    if (f) {
        fwrite(&fh, 1, sizeof(fh), f);
        fwrite(&bi, 1, sizeof(bi), f);
        fwrite(px.data(), 1, px.size(), f);
        fclose(f);
        ok = true;
    }
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    return ok;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int) {
    g_hInst = hInst;
    SetProcessDPIAware();
    CandidateWindow::RegisterWindowClass(hInst);
    SuggestionWindow::RegisterWindowClass(hInst);
    ModeBadgeWindow::RegisterWindowClass(hInst);

    CandidateWindow win;
    std::vector<std::wstring> items = { L"你好", L"拟好", L"你", L"泥", L"尼", L"拟", L"逆", L"呢", L"嗯" };
    RECT caret = { 120, 140, 300, 172 };
    if (!win.EnsureCreated(nullptr)) {
        return 1;
    }
    win.Show(items, 0, caret);

    SuggestionWindow swin;
    swin.EnsureCreated(nullptr);
    RECT caret2 = { 120, 200, 320, 232 };
    swin.Show(L"，想先去学校把手续办了", caret2);

    ModeBadgeWindow badge;
    badge.EnsureCreated(nullptr);
    badge.SetFontPt(16);
    RECT caret3 = { 120, 260, 300, 292 };
    badge.Show(caret3, true);

    {
        FILE* dbg = nullptr;
        _wfopen_s(&dbg, L"window_preview_debug.txt", L"wb");
        if (dbg) { fprintf(dbg, "created show returned\n"); fclose(dbg); }
    }
    bool captured = false;
    bool badgeEnCaptured = false;
    DWORD start = GetTickCount();
    while (GetTickCount() - start < 700) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!captured && GetTickCount() - start > 250) {
            captured = true;
            HWND hwnd = FindWindowW(L"TsfIMECandidateWindow", nullptr);
            {
                FILE* dbg = nullptr;
                _wfopen_s(&dbg, L"window_preview_debug.txt", L"ab");
                if (dbg) { fprintf(dbg, "capture tick hwnd=%p err=%lu\n", (void*)hwnd, GetLastError()); fclose(dbg); }
            }
            if (hwnd) {
                RECT wr = {};
                GetWindowRect(hwnd, &wr);
                const int w = wr.right - wr.left;
                const int h = wr.bottom - wr.top;
                HDC screen = GetDC(nullptr);
                HDC mem = CreateCompatibleDC(screen);
                HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
                HGDIOBJ old = SelectObject(mem, bmp);
                LRESULT pw = SendMessageW(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(mem), PRF_CLIENT);
                const bool saved = SaveBmp(L"window_preview.bmp", mem, 0, 0, w, h);
                SelectObject(mem, old);
                DeleteObject(bmp);
                DeleteDC(mem);
                FILE* f = nullptr;
                _wfopen_s(&f, L"window_preview.txt", L"wb");
                if (f) {
                    fprintf(f, "printclient_ret=%ld saved=%d width=%d height=%d selected=0 items=9\n", (long)pw, (int)saved, w, h);
                    fclose(f);
                }
                HWND sh = FindWindowW(L"TsfIMESuggestionWindow", nullptr);
                if (sh) {
                    RECT sr = {}; GetWindowRect(sh, &sr);
                    const int sw = sr.right - sr.left, shh = sr.bottom - sr.top;
                    HDC smem = CreateCompatibleDC(screen);
                    HBITMAP sbmp = CreateCompatibleBitmap(screen, sw, shh);
                    HGDIOBJ sold = SelectObject(smem, sbmp);
                    SendMessageW(sh, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(smem), PRF_CLIENT);
                    const bool ssaved = SaveBmp(L"suggestion_preview.bmp", smem, 0, 0, sw, shh);
                    SelectObject(smem, sold);
                    DeleteObject(sbmp);
                    DeleteDC(smem);
                    FILE* sf = nullptr;
                    _wfopen_s(&sf, L"suggestion_preview.txt", L"wb");
                    if (sf) { fprintf(sf, "saved=%d width=%d height=%d\n", (int)ssaved, sw, shh); fclose(sf); }
                }
                HWND mh = FindWindowW(L"TsfIMEModeBadge", nullptr);
                if (mh) {
                    RECT mr = {}; GetWindowRect(mh, &mr);
                    const int mw = mr.right - mr.left, mhh = mr.bottom - mr.top;
                    HDC mmem = CreateCompatibleDC(screen);
                    HBITMAP mbmp = CreateCompatibleBitmap(screen, mw, mhh);
                    HGDIOBJ mold = SelectObject(mmem, mbmp);
                    SendMessageW(mh, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(mmem), PRF_CLIENT);
                    const bool msaved = SaveBmp(L"mode_badge_cn.bmp", mmem, 0, 0, mw, mhh);
                    SelectObject(mmem, mold);
                    DeleteObject(mbmp);
                    DeleteDC(mmem);
                    FILE* mf = nullptr;
                    _wfopen_s(&mf, L"mode_badge_cn.txt", L"wb");
                    if (mf) { fprintf(mf, "saved=%d width=%d height=%d chinese=1\n", (int)msaved, mw, mhh); fclose(mf); }
                }
                badge.Show(caret3, false);
                ReleaseDC(nullptr, screen);
            }
        }
        if (!badgeEnCaptured && GetTickCount() - start > 550) {
            badgeEnCaptured = true;
            HDC screen = GetDC(nullptr);
            HWND mh = FindWindowW(L"TsfIMEModeBadge", nullptr);
            if (mh) {
                RECT mr = {}; GetWindowRect(mh, &mr);
                const int mw = mr.right - mr.left, mhh = mr.bottom - mr.top;
                HDC mmem = CreateCompatibleDC(screen);
                HBITMAP mbmp = CreateCompatibleBitmap(screen, mw, mhh);
                HGDIOBJ mold = SelectObject(mmem, mbmp);
                SendMessageW(mh, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(mmem), PRF_CLIENT);
                const bool msaved = SaveBmp(L"mode_badge_en.bmp", mmem, 0, 0, mw, mhh);
                SelectObject(mmem, mold);
                DeleteObject(mbmp);
                DeleteDC(mmem);
                FILE* mf = nullptr;
                _wfopen_s(&mf, L"mode_badge_en.txt", L"wb");
                if (mf) { fprintf(mf, "saved=%d width=%d height=%d chinese=0\n", (int)msaved, mw, mhh); fclose(mf); }
            }
            ReleaseDC(nullptr, screen);
        }
        Sleep(10);
    }
    badge.Destroy();
    win.Destroy();
    return 0;
}