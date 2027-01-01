// TsfIME end-to-end test harness.
// Creates a RichEdit window, activates the TsfIME text service for this process,
// types real keystrokes with SendInput, reads the resulting text back and
// captures screenshots (BMP, whole screen including topmost popups).
//
// Usage: ime_harness.exe [--ai] [--caps] [--proofread] [--keys]
//   --ai : after typing, wait for the AI suggestion popup (expects a mock or real
//          OpenAI-compatible server at the configured endpoint) and press Tab.
//   --proofread : put a known homophone typo in the edit box, press F8, wait for the
//          "纠错" suggestion, press Tab, and verify the replaced text.
//   --keys : verify Enter commits the selected candidate, punctuation while composing yields
//          Chinese punctuation, and punctuation while idle stays ASCII.
#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <msctf.h>
#include <richedit.h>
#include <string>
#include <vector>
#include <cstdio>

static const CLSID kClsid = { 0xd3b5d1a0, 0x6c1f, 0x4e3a, { 0x9b, 0x2d, 0x5a, 0x7c, 0x8e, 0x4f, 0x1a, 0x01 } };
static const GUID kProfile = { 0xd3b5d1a0, 0x6c1f, 0x4e3a, { 0x9b, 0x2d, 0x5a, 0x7c, 0x8e, 0x4f, 0x1a, 0x02 } };

enum class ActType { Key, Toggle, ShiftKey, Capture, Wait };
struct Act {
    ActType type = ActType::Key;
    WORD vk = 0;
    int ticks = 0;
    std::wstring name;
};

static HWND g_hwnd = nullptr;
static HWND g_edit = nullptr;
static HFONT g_font = nullptr;
static std::wstring g_dir;
static std::wstring g_expected;
static bool g_capsTest = false;
static int g_capsInitial = -1;
static bool g_capsTouched = false;
static bool g_proofread = false;
static bool g_keysTest = false;
static const std::wstring g_proofInput = L"我明天去核算检测";
static const std::wstring g_proofExpected = L"我明天去核酸检测";

static bool CapsOn() { return (GetKeyState(VK_CAPITAL) & 1) != 0; }

// Restore the user's Caps Lock state if the test toggled it (called from Finish/Abort/close).
static void RestoreCaps() {
    if (!g_capsTouched || g_capsInitial < 0) return;
    if ((CapsOn() ? 1 : 0) != g_capsInitial) {
        INPUT in[2] = {};
        in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_CAPITAL;
        in[1] = in[0]; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT));
    }
    g_capsTouched = false;
}
static std::wstring g_base;
static bool g_ai = false;
static HRESULT g_activateHr = E_FAIL;
static bool g_inited = false;
static bool g_aborted = false;
static bool g_done = false;
static std::wstring g_error;
static std::vector<Act> g_script;
static size_t g_pc = 0;
static int g_wait = 0;

static std::wstring ExeDir() {
    wchar_t b[MAX_PATH] = { 0 };
    DWORD n = GetModuleFileNameW(nullptr, b, MAX_PATH);
    std::wstring s(b, n);
    size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? std::wstring() : s.substr(0, p + 1);
}

static void WriteUtf8(const std::wstring& path, const std::wstring& text) {
    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string u((size_t)(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &u[0], n, nullptr, nullptr);
    FILE* f = nullptr;
    _wfopen_s(&f, path.c_str(), L"wb");
    if (f) {
        if (!u.empty()) fwrite(u.data(), 1, u.size(), f);
        fclose(f);
    }
}

static void ForceForeground() {
    HWND fg = GetForegroundWindow();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD myThread = GetCurrentThreadId();
    const bool attached = (fgThread != 0 && fgThread != myThread && AttachThreadInput(myThread, fgThread, TRUE));
    ShowWindow(g_hwnd, SW_SHOW);
    SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(g_hwnd);
    if (GetForegroundWindow() != g_hwnd) {
        // Release the foreground lock with a synthetic ALT tap (goes to the current foreground window).
        INPUT in[2] = {};
        in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_MENU;
        in[1] = in[0]; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, in, sizeof(INPUT));
        Sleep(30);
        SetForegroundWindow(g_hwnd);
    }
    if (GetForegroundWindow() != g_hwnd) {
        typedef void (WINAPI* SwitchFn)(HWND, BOOL);
        HMODULE user = GetModuleHandleW(L"user32.dll");
        if (user) {
            SwitchFn sw = reinterpret_cast<SwitchFn>(GetProcAddress(user, "SwitchToThisWindow"));
            if (sw) sw(g_hwnd, TRUE);
        }
    }
    BringWindowToTop(g_hwnd);
    SetFocus(g_edit);
    if (attached) AttachThreadInput(myThread, fgThread, FALSE);
    {
        HWND fgNow = GetForegroundWindow();
        wchar_t cls[64] = { 0 };
        if (fgNow) GetClassNameW(fgNow, cls, 64);
        FILE* f = nullptr;
        _wfopen_s(&f, (g_dir + L"harness_debug.txt").c_str(), L"ab");
        if (f) {
            fprintf(f, "forcefg: attached=%d fg_before=%p(%ls) fg_after=%p(%ls) want=%p\n", (int)attached, (void*)fg, cls, (void*)fgNow, cls, (void*)g_hwnd);
            fclose(f);
        }
    }
}

static bool EnsureForeground() {
    if (GetForegroundWindow() != g_hwnd) ForceForeground();
    if (GetForegroundWindow() != g_hwnd) return false;
    if (GetFocus() != g_edit) SetFocus(g_edit);
    return true;
}

static bool SendKey(WORD vk) {
    if (!EnsureForeground()) return false;
    INPUT in[2] = {};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wVk = vk;
    in[0].ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    in[0].ki.dwFlags = 0;
    in[1] = in[0];
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(2, in, sizeof(INPUT)) == 2;
}

static bool SendShiftTap() {
    if (!EnsureForeground()) return false;
    INPUT in[2] = {};
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_LSHIFT; in[0].ki.wScan = (WORD)MapVirtualKeyW(VK_LSHIFT, MAPVK_VK_TO_VSC);
    in[1] = in[0]; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(2, in, sizeof(INPUT)) == 2;
}

static bool SendShiftKey(WORD vk) {
    if (!EnsureForeground()) return false;
    INPUT in[4] = {};
    in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_LSHIFT; in[0].ki.wScan = (WORD)MapVirtualKeyW(VK_LSHIFT, MAPVK_VK_TO_VSC);
    in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = vk; in[1].ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    in[2] = in[1]; in[2].ki.dwFlags = KEYEVENTF_KEYUP;
    in[3] = in[0]; in[3].ki.dwFlags = KEYEVENTF_KEYUP;
    return SendInput(4, in, sizeof(INPUT)) == 4;
}

static void CaptureScreen(const std::wstring& path) {
    const int w = GetSystemMetrics(SM_CXSCREEN);
    const int h = GetSystemMetrics(SM_CYSCREEN);
    if (w <= 0 || h <= 0) return;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, w, h, screen, 0, 0, SRCCOPY);
    BITMAPINFOHEADER bi = {};
    bi.biSize = sizeof(bi);
    bi.biWidth = w;
    bi.biHeight = -h;
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    bi.biCompression = BI_RGB;
    std::vector<BYTE> pixels((size_t)w * (size_t)h * 4);
    GetDIBits(mem, bmp, 0, (UINT)h, pixels.data(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS);
    BITMAPFILEHEADER fh = {};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(bi);
    fh.bfSize = fh.bfOffBits + (DWORD)pixels.size();
    FILE* f = nullptr;
    _wfopen_s(&f, path.c_str(), L"wb");
    if (f) {
        fwrite(&fh, 1, sizeof(fh), f);
        fwrite(&bi, 1, sizeof(bi), f);
        fwrite(pixels.data(), 1, pixels.size(), f);
        fclose(f);
    }
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

static std::wstring GetEditText() {
    GETTEXTLENGTHEX gtl = {};
    gtl.flags = GTL_NUMCHARS | GTL_PRECISE;
    gtl.codepage = 1200;
    const LRESULT len = SendMessageW(g_edit, EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&gtl), 0);
    if (len <= 0) return std::wstring();
    std::wstring buf((size_t)len + 1, L'\0');
    GETTEXTEX gt = {};
    gt.cb = (DWORD)((len + 1) * sizeof(wchar_t));
    gt.flags = GT_DEFAULT;
    gt.codepage = 1200;
    const LRESULT copied = SendMessageW(g_edit, EM_GETTEXTEX, reinterpret_cast<WPARAM>(&gt), reinterpret_cast<LPARAM>(&buf[0]));
    if (copied < 0) return std::wstring();
    buf.resize((size_t)copied);
    return buf;
}

static std::wstring Hex(HRESULT hr) {
    wchar_t b[16] = { 0 };
    swprintf_s(b, L"%08X", (unsigned)hr);
    return b;
}

static void ActivateOurProfile() {
    ITfInputProcessorProfileMgr* mgr = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
        IID_ITfInputProcessorProfileMgr, reinterpret_cast<void**>(&mgr));
    if (SUCCEEDED(hr) && mgr) {
        g_activateHr = mgr->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, 0x0804, kClsid, kProfile, nullptr, TF_IPPMF_FORPROCESS);
        mgr->Release();
    } else {
        g_activateHr = hr;
    }
}

static void Finish() {
    if (g_done) return;
    g_done = true;
    RestoreCaps();
    CaptureScreen(g_dir + L"shot_final.bmp");
    const std::wstring text = GetEditText();
    std::wstring report;
    report += L"activate_hr=" + Hex(g_activateHr) + L"\n";
    if (g_proofread) report += L"input=" + g_proofInput + L"\n";
    report += L"text=" + text + L"\n";
    if (g_ai) {
        const bool baseOk = text.size() > g_base.size() && text.compare(0, g_base.size(), g_base) == 0;
        report += L"base=" + g_base + L"\n";
        report += L"ai_appended=" + (baseOk ? text.substr(g_base.size()) : std::wstring(L"<none>")) + L"\n";
        report += L"match=" + std::wstring(baseOk ? L"YES(base+AI)" : L"NO") + L"\n";
    } else {
        report += L"expected=" + g_expected + L"\n";
        report += L"match=" + std::wstring(text == g_expected ? L"YES" : L"NO") + L"\n";
    }
    WriteUtf8(g_dir + L"harness_result.txt", report);
    PostQuitMessage(0);
}

static void AbortWith(const std::wstring& why) {
    if (g_aborted) return;
    g_aborted = true;
    RestoreCaps();
    g_error = why;
    std::wstring report;
    report += L"activate_hr=" + Hex(g_activateHr) + L"\n";
    report += L"error=" + g_error + L"\n";
    report += L"text=" + GetEditText() + L"\n";
    report += L"expected=" + g_expected + L"\n";
    report += L"match=NO\n";
    WriteUtf8(g_dir + L"harness_result.txt", report);
    PostQuitMessage(1);
}

static void OnTimer() {
    if (g_done) return;
    if (!g_inited) {
        g_inited = true;
        ForceForeground();
        SetFocus(g_edit);
        ActivateOurProfile();
        if (g_proofread) {
            SetWindowTextW(g_edit, g_proofInput.c_str());
            const int len = GetWindowTextLengthW(g_edit);
            SendMessageW(g_edit, EM_SETSEL, (WPARAM)len, (LPARAM)len);
        }
        return;
    }
    if (g_aborted) return;
    if (GetForegroundWindow() != g_hwnd) {
        ForceForeground();
        if (GetForegroundWindow() != g_hwnd) {
            AbortWith(L"window could not be brought to foreground");
            return;
        }
    }
    if (g_wait > 0) {
        --g_wait;
        return;
    }
    if (g_pc >= g_script.size()) {
        Finish();
        return;
    }
    const Act a = g_script[g_pc++];
    switch (a.type) {
    case ActType::Key:
        if (a.vk == VK_CAPITAL) g_capsTouched = true;
        if (!SendKey(a.vk)) AbortWith(L"SendInput failed while sending a key");
        break;
    case ActType::Toggle:
        if (!SendShiftTap()) AbortWith(L"SendInput failed while tapping Shift");
        break;
    case ActType::ShiftKey:
        if (!SendShiftKey(a.vk)) AbortWith(L"SendInput failed while sending Shift+key");
        break;
    case ActType::Capture:
        CaptureScreen(g_dir + a.name);
        break;
    case ActType::Wait:
        g_wait = a.ticks;
        break;
    }
}

static void AddKeys(const std::wstring& s) {
    for (wchar_t ch : s) {
        Act a;
        a.type = ActType::Key;
        a.vk = (WORD)towupper(ch);
        g_script.push_back(a);
    }
}
static void AddKey(WORD vk) { Act a; a.type = ActType::Key; a.vk = vk; g_script.push_back(a); }
static void AddToggle() { Act a; a.type = ActType::Toggle; g_script.push_back(a); }
static void AddShiftKey(wchar_t ch) { Act a; a.type = ActType::ShiftKey; a.vk = (WORD)towupper(ch); g_script.push_back(a); }
static void AddWait(int ticks) { Act a; a.type = ActType::Wait; a.ticks = ticks; g_script.push_back(a); }
static void AddCapture(const wchar_t* name) { Act a; a.type = ActType::Capture; a.name = name; g_script.push_back(a); }

static void BuildScript(bool ai) {
    if (g_keysTest) {
        AddKeys(L"nihao"); AddKey(VK_RETURN);
        AddKeys(L"pengyou"); AddKey(VK_SPACE);
        AddKey(VK_OEM_COMMA);
        AddKeys(L"diannao"); AddKey(VK_OEM_COMMA);
        AddWait(3);
        return;
    }
    if (g_proofread) {
        AddWait(6);
        AddKey(VK_F8);
        AddWait(14);
        AddCapture(L"shot_proofread.bmp");
        AddKey(VK_TAB);
        AddWait(5);
        return;
    }
    // Phase 1: Chinese words, each committed with Space.
    AddKeys(L"nihao"); AddCapture(L"shot_preedit.bmp"); AddKey(VK_SPACE);
    AddKeys(L"women"); AddKey(VK_SPACE);
    AddKeys(L"xihuan"); AddKey(VK_SPACE);
    AddKeys(L"pengyou"); AddKey(VK_SPACE);
    // Phase 2: sentence conversion: whole pinyin + Space commits the whole sentence.
    AddKeys(L"womenyiqiquchifan"); AddKey(VK_SPACE);
    AddKeys(L"woxihuanni"); AddKey(VK_SPACE);
    AddWait(4);
    // Phase 3: English mode via Shift tap, type hello + Space, then tap Shift again.
    AddToggle();
    AddKeys(L"hello"); AddKey(VK_SPACE);
    AddWait(3);
    AddCapture(L"shot_english.bmp");
    AddToggle();
    // Phase 4: Chinese again: nihao + Space -> 你好, then Shift+A (uppercase paste-through).
    AddKeys(L"nihao"); AddKey(VK_SPACE);
    AddWait(3);
    AddShiftKey(L'A');
    AddWait(2);
    if (g_capsTest) {
        // Caps Lock on -> letters must pass through as uppercase Latin, not start pinyin composition.
        AddKey(VK_CAPITAL);
        AddWait(1);
        AddKeys(L"abc");
        AddWait(2);
        AddKey(VK_CAPITAL);
        AddWait(1);
    }
    if (ai) {
        // Wait for idle -> /v1/chat/completions -> suggestion popup, then accept with Tab.
        AddWait(12);
        AddCapture(L"shot_suggestion.bmp");
        AddKey(VK_TAB);
        AddWait(5);
    }
    AddWait(2);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_edit = CreateWindowExW(0, L"RichEditD2DPT", L"",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
            0, 0, 880, 280, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        {
            FILE* f = nullptr;
            _wfopen_s(&f, (g_dir + L"harness_debug.txt").c_str(), L"ab");
            if (f) { fprintf(f, "create RichEditD2DPT -> %p (err=%lu)\n", (void*)g_edit, GetLastError()); fclose(f); }
        }
        if (!g_edit) {
            g_edit = CreateWindowExW(0, L"RICHEDIT50W", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
                0, 0, 880, 280, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        }
        g_font = CreateFontW(-30, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
        if (g_edit) SendMessageW(g_edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
        return 0;
    }
    case WM_SIZE:
        if (g_edit) MoveWindow(g_edit, 0, 0, LOWORD(lParam), HIWORD(lParam), TRUE);
        return 0;
    case WM_SETFOCUS:
        if (g_edit) SetFocus(g_edit);
        return 0;
    case WM_TIMER:
        OnTimer();
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        RestoreCaps();
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int APIENTRY wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR lpCmdLine, int) {
    const bool ai = (lpCmdLine && wcsstr(lpCmdLine, L"--ai") != nullptr);
    const bool capsWanted = (lpCmdLine && wcsstr(lpCmdLine, L"--caps") != nullptr);
    g_proofread = (lpCmdLine && wcsstr(lpCmdLine, L"--proofread") != nullptr);
    g_keysTest = (lpCmdLine && wcsstr(lpCmdLine, L"--keys") != nullptr);
    g_capsInitial = CapsOn() ? 1 : 0;
    g_capsTest = capsWanted && g_capsInitial == 0; // only test when Caps Lock starts off
    SetProcessDPIAware();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    LoadLibraryW(L"Msftedit.dll");
    LoadLibraryW(L"riched20.dll");
    g_dir = ExeDir();

    g_ai = ai;
    g_base = L"你好我们喜欢朋友我们一起去吃饭我喜欢你hello 你好A";
    if (g_capsTest) g_base += L"ABC"; // Caps Lock scenario: abc must come out as ABC
    g_expected = g_base;
    if (g_keysTest) { g_base = L"你好朋友,电脑，"; g_expected = g_base; }
    if (g_proofread) { g_base = g_proofInput; g_expected = g_proofExpected; }
    if (ai) g_base += L"";

    BuildScript(ai);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"TsfImeHarnessWnd";
    RegisterClassExW(&wc);

    g_hwnd = CreateWindowExW(WS_EX_TOPMOST, L"TsfImeHarnessWnd", L"TsfIME test harness",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 150, 900, 320, nullptr, nullptr, hInst, nullptr);
    if (!g_hwnd) return 1;
    ShowWindow(g_hwnd, SW_SHOW);
    UpdateWindow(g_hwnd);
    SetTimer(g_hwnd, 1, 140, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CoUninitialize();
    return 0;
}
