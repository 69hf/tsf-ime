// TsfIME resident engine: owns the dictionary, sentence conversion, personal dictionary,
// AI configuration and HTTP calls. The TSF shell (TsfIME.dll, inside every app) talks to
// this process over a named pipe, so changing any of this only requires restarting the
// engine - never the apps that host the input method.
#include "pinyin_engine.h"
#include "ai/completion.h"
#include "ipc.h"
#include <shellapi.h>
#include <atomic>
#include <algorithm>
#include <mutex>
#include <thread>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

const wchar_t* kEngineVersion = L"0.3.0";
// Query input is bounded (the shell also caps its composition): the prefix fallback loops are
// O(n^2) in the input length, so an unchecked 8 MB pipe frame could pin the engine for hours.
constexpr size_t kMaxQueryInputChars = 128;
// A single user normally has one or two connections at a time; cap worker threads as a guard
// against a local client opening many idle pipes.
constexpr int kMaxActiveConnections = 64;
std::atomic<int> g_activeConnections{ 0 };

std::wstring g_dir;
std::wstring g_exePath;
std::wstring g_pipe;
std::wstring g_logPath;
std::wstring g_dictsDir;      // build\dicts\ : external pack files (<id>.tsv)
std::wstring g_baseDictText;  // build\dict.tsv kept in memory so packs can be merged on change
std::wstring g_packSig;       // ids + file stamps of the packed dictionary currently loaded
long long g_ownStamp = 0;
PinyinEngine* g_engine = nullptr;
std::mutex g_engineMutex;
std::mutex g_logMutex;

std::wstring DirOf(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring() : path.substr(0, pos + 1);
}

std::wstring ModulePath() {
    wchar_t buf[32768] = { 0 };
    const DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)_countof(buf));
    return std::wstring(buf, n);
}

long long FileStamp(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return 0;
    const long long t = ((long long)fad.ftLastWriteTime.dwHighDateTime << 32) | (unsigned long long)fad.ftLastWriteTime.dwLowDateTime;
    const long long sz = ((long long)fad.nFileSizeHigh << 32) | (unsigned long long)fad.nFileSizeLow;
    return t ^ (sz * 1099511628211LL);
}

void EngineLog(const wchar_t* fmt, ...) {
    wchar_t buf[2048] = { 0 };
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, fmt, ap);
    va_end(ap);
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    wchar_t line[2400] = { 0 };
    swprintf_s(line, L"%02d:%02d:%02d.%03d [pid %lu] %s\r\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        GetCurrentProcessId(), buf);
    std::lock_guard<std::mutex> lk(g_logMutex);
    FILE* f = nullptr;
    if (_wfopen_s(&f, g_logPath.c_str(), L"ab") == 0 && f) {
        const std::string u = WideToUtf8(line);
        fwrite(u.data(), 1, u.size(), f);
        fclose(f);
    }
}

// --- external dictionary packs (industry lexicons) -------------------------------
std::wstring ReadWholeFile(const std::wstring& path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return std::wstring();
    std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (raw.size() >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB && (unsigned char)raw[2] == 0xBF) raw.erase(0, 3);
    return Utf8ToWide(raw);
}
std::vector<std::wstring> ParseDictPacks(const std::wstring& raw) {
    std::vector<std::wstring> out;
    std::wstring cur;
    auto flush = [&]() {
        if (!cur.empty() && cur.size() <= 48) {
            bool ok = true;
            for (wchar_t c : cur) {
                if (!((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_')) { ok = false; break; }
            }
            if (ok && std::find(out.begin(), out.end(), cur) == out.end()) out.push_back(cur);
        }
        cur.clear();
    };
    for (wchar_t c : raw) {
        if (c == L',' || c == L';' || c == L' ' || c == L'\t' || c == L'|') { flush(); continue; }
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
        cur.push_back(c);
    }
    flush();
    return out;
}
std::wstring PackSignature(const std::vector<std::wstring>& ids) {
    std::wstring sig;
    for (const std::wstring& id : ids) {
        sig += id; sig += L':';
        sig += std::to_wstring(FileStamp(g_dictsDir + id + L".tsv"));
        sig += L';';
    }
    return sig;
}
// Rebuild the merged base+pack index only when the selected list or a selected pack file changes.
// Called on startup and before every query, so toggling packs (or editing a pack) applies to the next
// keystroke without restarting the engine or any application. Caller must not hold g_engineMutex.
void EnsureDictionaryPacks(const std::wstring& raw) {
    const std::vector<std::wstring> ids = ParseDictPacks(raw);
    const std::wstring sig = PackSignature(ids);
    std::lock_guard<std::mutex> lk(g_engineMutex);
    if (sig == g_packSig) return;
    std::wstring merged = g_baseDictText;
    std::wstring loaded;
    for (const std::wstring& id : ids) {
        const std::wstring text = ReadWholeFile(g_dictsDir + id + L".tsv");
        if (text.empty()) { EngineLog(L"dictionary pack missing/empty: %s", id.c_str()); continue; }
        merged += L"\n";
        merged += text;
        loaded += id; loaded += L' ';
    }
    const bool ok = g_engine && g_engine->LoadFromText(merged);
    g_packSig = sig;
    EngineLog(L"dictionary packs loaded [%s] ok=%d entries=%zu", loaded.c_str(), ok ? 1 : 0, g_engine ? g_engine->EntryCount() : 0);
}
int ToInt(const std::string& s, int def) {
    try { return std::stoi(s); } catch (...) { return def; }
}

// User background notes (context.txt): re-read on every AI request so edits made in the
// context editor apply immediately. Trimmed and capped at 2000 characters.
std::wstring ReadUserContext() {
    std::wstring out;
    FILE* f = nullptr;
    if (_wfopen_s(&f, (g_dir + L"context.txt").c_str(), L"rb") == 0 && f) {
        fseek(f, 0, SEEK_END);
        const long len = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (len > 0 && len <= 64 * 1024) {
            std::string raw((size_t)len, '\0');
            if (fread(&raw[0], 1, (size_t)len, f) == (size_t)len) out = Utf8ToWide(raw);
        }
        fclose(f);
    }
    size_t a = 0, b = out.size();
    auto ws = [](wchar_t ch) { return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == 0x3000; };
    while (a < b && ws(out[a])) ++a;
    while (b > a && ws(out[b - 1])) --b;
    out = out.substr(a, b - a);
    if (out.size() > 2000) out = out.substr(0, 2000);
    return out;
}

void AppendCfgFields(IpcMessage& resp, const AiConfig& cfg) {
    auto kv = [&resp](const char* k, const std::wstring& v) {
        resp.fields.emplace_back(k);
        resp.fields.emplace_back(WideToUtf8(v));
    };
    auto kvi = [&resp](const char* k, int v) {
        resp.fields.emplace_back(k);
        resp.fields.emplace_back(std::to_string(v));
    };
    kvi("enabled", cfg.enabled ? 1 : 0);
    kvi("idle_ms", cfg.idleMs);
    kvi("ui_font_pt", cfg.uiFontPt);
    kvi("debug_log", cfg.debugLog ? 1 : 0);
    kvi("context_chars", cfg.contextChars);
    kvi("context_buffer_only", cfg.contextBufferOnly ? 1 : 0);
    kvi("english_candidates", cfg.englishCandidates ? 1 : 0);
    kvi("typo_candidates", cfg.typoCandidates ? 1 : 0);
    kvi("max_suggestion_chars", cfg.maxSuggestionChars);
    kvi("max_tokens", cfg.maxTokens);
    kvi("timeout_ms", cfg.timeoutMs);
    kv("protocol", cfg.protocol);
    kv("endpoint", cfg.endpoint);
    kv("model", cfg.model);
    kv("dict_packs", cfg.dictPacks);
}

bool Dispatch(const IpcMessage& req, IpcMessage& resp, bool& quit) {
    quit = false;
    const std::string cmd = req.fields.empty() ? std::string() : req.fields[0];
    if (cmd == "ping") {
        resp = IpcMessage{"ok", WideToUtf8(std::wstring(L"TsfIME engine ") + kEngineVersion)};
        return true;
    }
    if (cmd == "ui_config") {
        const AiConfig cfg = LoadAiConfig(g_dir + L"config.ini");
        resp.fields = {"ok"};
        AppendCfgFields(resp, cfg);
        return true;
    }
    if (cmd == "query") {
        if (req.fields.size() < 2) { resp = IpcMessage{"error", "query needs input"}; return true; }
        const std::wstring input = Utf8ToWide(req.fields[1]);
        if (input.size() > kMaxQueryInputChars) { resp = IpcMessage{"error", "query input too long"}; return true; }
        int maxCount = req.fields.size() > 2 ? ToInt(req.fields[2], 81) : 81;
        if (maxCount < 1) maxCount = 1;
        if (maxCount > 200) maxCount = 200;
        // Config is re-read per query so toggling "English candidates" in the settings window applies
        // without restarting the engine or any app.
        const AiConfig qcfg = LoadAiConfig(g_dir + L"config.ini");
        EnsureDictionaryPacks(qcfg.dictPacks);
        std::vector<Candidate> cands;
        {
            std::lock_guard<std::mutex> lk(g_engineMutex);
            cands = g_engine->Query(input, (size_t)maxCount, qcfg.englishCandidates, qcfg.typoCandidates);
        }
        resp.fields = {"ok", std::to_string(cands.size())};
        for (const Candidate& c : cands) {
            resp.fields.push_back(WideToUtf8(c.word));
            resp.fields.push_back(std::to_string(c.consume));
            resp.fields.push_back(std::to_string(c.kind));
        }
        return true;
    }
    if (cmd == "learn") {
        if (req.fields.size() < 3) { resp = IpcMessage{"error", "learn needs pinyin and word"}; return true; }
        bool learned = false;
        {
            std::lock_guard<std::mutex> lk(g_engineMutex);
            learned = g_engine->LearnWord(Utf8ToWide(req.fields[1]), Utf8ToWide(req.fields[2]));
        }
        resp = learned ? IpcMessage{"ok"} : IpcMessage{"error", "invalid pinyin or word"};
        return true;
    }
    if (cmd == "suggest") {
        if (req.fields.size() < 2) { resp = IpcMessage{"error", "suggest needs context"}; return true; }
        std::wstring context = Utf8ToWide(req.fields[1]);
        const AiConfig cfg = LoadAiConfig(g_dir + L"config.ini");
        if (!cfg.enabled) { resp = IpcMessage{"ok", "", "disabled"}; return true; }
        // Never trust the client to respect ai_context_chars; an 8 MB frame could otherwise be sent
        // to a paid API endpoint. Keep only the configured tail.
        if (cfg.contextChars > 0 && context.size() > (size_t)cfg.contextChars) {
            context = context.substr(context.size() - (size_t)cfg.contextChars);
        }
        const std::wstring userCtx = ReadUserContext();
        const ULONGLONG t0 = GetTickCount64();
        std::wstring suggestion, error;
        const bool ok = RequestContinuation(cfg, context, suggestion, error, userCtx);
        const ULONGLONG elapsed = GetTickCount64() - t0;
        if (!ok) {
            suggestion.clear();
            if (error.empty()) error = L"request failed";
        }
        if (cfg.debugLog) {
            EngineLog(L"suggest proto=%s model=%s ctxLen=%zu userCtxLen=%zu ok=%d elapsedMs=%llu sugLen=%zu err=%s",
                cfg.protocol.c_str(), cfg.model.c_str(), context.size(), userCtx.size(), ok ? 1 : 0, elapsed,
                suggestion.size(), error.c_str());
        }
        resp = IpcMessage{"ok", WideToUtf8(suggestion), WideToUtf8(error)};
        return true;
    }
    if (cmd == "correct") {
        if (req.fields.size() < 2) { resp = IpcMessage{"error", "correct needs text"}; return true; }
        const std::wstring text = Utf8ToWide(req.fields[1]);
        if (text.empty() || text.size() > 400) { resp = IpcMessage{"error", "correct text must be 1..400 chars"}; return true; }
        const AiConfig cfg = LoadAiConfig(g_dir + L"config.ini");
        if (!cfg.enabled) { resp = IpcMessage{"ok", "", "disabled"}; return true; }
        const ULONGLONG t0 = GetTickCount64();
        std::wstring correction, error;
        const bool ok = RequestCorrection(cfg, text, correction, error);
        const ULONGLONG elapsed = GetTickCount64() - t0;
        if (!ok) { correction.clear(); if (error.empty()) error = L"request failed"; }
        if (cfg.debugLog) {
            EngineLog(L"correct proto=%s model=%s len=%zu ok=%d elapsedMs=%llu corrLen=%zu err=%s",
                cfg.protocol.c_str(), cfg.model.c_str(), text.size(), ok ? 1 : 0, elapsed, correction.size(), error.c_str());
        }
        resp = IpcMessage{"ok", WideToUtf8(correction), WideToUtf8(error)};
        return true;
    }
    if (cmd == "quit") {
        quit = true;
        resp = IpcMessage{"ok"};
        return true;
    }
    resp = IpcMessage{"error", "unknown command"};
    return true;
}

void HandleConnection(HANDLE pipe) {
    IpcMessage req, resp;
    if (IpcReadMessage(pipe, req, 5000)) {
        // Hot upgrade: if build\tsfime-engine.exe on disk was replaced, serve this request
        // and exit; the next request lazily starts the new engine.
        const bool stale = (FileStamp(g_exePath) != g_ownStamp);
        bool quit = false;
        Dispatch(req, resp, quit);
        if (IpcWriteMessage(pipe, resp)) {
            if (quit || stale) {
                EngineLog(stale ? L"engine executable changed on disk; exiting after serving request" : L"quit requested; exiting");
                Sleep(80);
                DisconnectNamedPipe(pipe);
                CloseHandle(pipe);
                ExitProcess(0);
            }
        }
    }
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
}

bool AcquireSingleInstance(const std::wstring& instance, HANDLE& mutexOut) {
    mutexOut = nullptr;
    // Include the session so a new-build engine can coexist with a surviving legacy engine during
    // an in-place update; neither build can then claim the other's single-instance mutex.
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    const std::wstring name = L"Local\\TsfIMEEngine.s" + std::to_wstring(session) + L"." + instance;
    // A replaced engine may still be exiting; wait briefly for the old instance to release
    // the name so the fresh engine can take over without a failed request.
    for (int i = 0; i < 20; ++i) {
        // Clear last error first: on a brand-new mutex CreateMutex may leave a stale error
        // code behind, which must not be mistaken for ERROR_ALREADY_EXISTS.
        SetLastError(0);
        HANDLE m = CreateMutexW(nullptr, TRUE, name.c_str());
        if (!m) return false;
        if (GetLastError() != ERROR_ALREADY_EXISTS) {
            mutexOut = m;
            return true;
        }
        CloseHandle(m);
        Sleep(100);
    }
    return false;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    std::wstring instance = L"v1";
    std::wstring dataDir;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            const std::wstring a = argv[i];
            if (a == L"--instance" && i + 1 < argc) instance = argv[++i];
            else if (a == L"--data-dir" && i + 1 < argc) dataDir = argv[++i];
        }
        LocalFree(argv);
    }
    g_exePath = ModulePath();
    const std::wstring exeDir = DirOf(g_exePath);
    g_dir = dataDir.empty() ? exeDir : dataDir;
    if (!g_dir.empty() && g_dir.back() != L'\\' && g_dir.back() != L'/') g_dir += L'\\';
    g_pipe = IpcMakePipeName(instance);
    g_logPath = g_dir + L"engine_debug.log";

    HANDLE instanceMutex = nullptr;
    if (!AcquireSingleInstance(instance, instanceMutex)) return 0;
    g_ownStamp = FileStamp(g_exePath);

    PinyinEngine engine;
    std::wstring dictPath = g_dir + L"dict.tsv";
    if (GetFileAttributesW(dictPath.c_str()) == INVALID_FILE_ATTRIBUTES) dictPath = g_dir + L"..\\data\\dict.tsv";
    g_baseDictText = ReadWholeFile(dictPath);
    if (g_baseDictText.empty() || !engine.LoadFromText(g_baseDictText)) {
        EngineLog(L"failed to load dictionary from %s", dictPath.c_str());
        return 2;
    }
    g_dictsDir = g_dir + L"dicts\\";
    engine.LoadTypoGuard(DirOf(dictPath) + L"english_guard.txt");
    engine.LoadUserDictionary(g_dir + L"user_dict.tsv");
    g_engine = &engine;
    EnsureDictionaryPacks(LoadAiConfig(g_dir + L"config.ini").dictPacks);
    EngineLog(L"engine %s started pid=%lu dir=%s pipe=%s entries=%zu", kEngineVersion, GetCurrentProcessId(),
        g_dir.c_str(), g_pipe.c_str(), engine.EntryCount());

    for (;;) {
        std::wstring err;
        HANDLE pipe = IpcCreateServerPipe(g_pipe, err);
        if (pipe == INVALID_HANDLE_VALUE) {
            EngineLog(L"pipe create failed: %s", err.c_str());
            Sleep(200);
            continue;
        }
        const BOOL connected = ConnectNamedPipe(pipe, nullptr) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (!connected) {
            CloseHandle(pipe);
            continue;
        }
        if (g_activeConnections.fetch_add(1) >= kMaxActiveConnections) {
            g_activeConnections.fetch_sub(1);
            DisconnectNamedPipe(pipe);
            CloseHandle(pipe);
            continue;
        }
        try {
            std::thread([pipe]() {
                try { HandleConnection(pipe); }
                catch (...) { EngineLog(L"connection handler exception"); }
                g_activeConnections.fetch_sub(1);
            }).detach();
        } catch (...) {
            g_activeConnections.fetch_sub(1);
            DisconnectNamedPipe(pipe);
            CloseHandle(pipe);
            EngineLog(L"failed to create connection thread");
        }    }
    return 0;
}
