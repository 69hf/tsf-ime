#include "engine_client.h"
#include <cstdlib>

namespace {
int ParseInt(const std::string& s, int def) {
    try { return std::stoi(s); } catch (...) { return def; }
}
}

EngineClient& EngineClient::Get() {
    static EngineClient client;
    return client;
}

EngineClient::EngineClient() : pipe_(IpcMakePipeName(L"v1")) {}

void EngineClient::SetDir(const std::wstring& dir) {
    if (dir_ != dir) dir_ = dir;
}

bool EngineClient::StartEngine() {
    std::lock_guard<std::mutex> lk(startMu_);
    if (dir_.empty()) return false;
    const std::wstring exe = dir_ + L"tsfime-engine.exe";
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    std::wstring cmd = L"\"" + exe + L"\"";
    std::vector<wchar_t> cmdLine(cmd.begin(), cmd.end());
    cmdLine.push_back(0);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    const BOOL ok = CreateProcessW(exe.c_str(), cmdLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
        nullptr, dir_.c_str(), &si, &pi);
    if (ok) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return ok != FALSE;
}

bool EngineClient::Call(const IpcMessage& req, IpcMessage& resp, DWORD totalTimeoutMs, bool allowStart, std::wstring& error) {
    error.clear();
    const ULONGLONG startTick = GetTickCount64();
    const bool degraded = startTick < slowUntil_.load();
    ULONGLONG deadline = startTick + totalTimeoutMs;
    // Circuit breaker: after one transport timeout, keep probing but never block the TSF callback
    // for the full 4-5s on every keystroke while the engine is wedged. A successful probe resets it.
    if (degraded && totalTimeoutMs > 150) deadline = startTick + 150;
    bool launched = false;
    for (;;) {
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) {
            if (error.empty()) error = L"engine timeout";
            slowUntil_.store(GetTickCount64() + 30000);
            return false;
        }
        const DWORD left = (DWORD)(deadline - now);
        const bool known = knownRunning_.load();
        // First probe is short when the engine is not known to be running, so a missing engine
        // can be lazily started without eating the whole timeout.
        const DWORD waitMs = (known || launched) ? left : (std::min)(left, (DWORD)80);
        bool sawServer = false;
        std::wstring ipcErr;
        const IpcCallResult r = IpcCallOnce(pipe_, req, resp, waitMs, ipcErr, sawServer);
        if (r == IpcCallResult::Ok) {
            knownRunning_.store(true);
            slowUntil_.store(0);
            return true;
        }
        knownRunning_.store(false);
        error = ipcErr;
        if (r == IpcCallResult::Failed) {
            slowUntil_.store(GetTickCount64() + 30000);
            return false;
        }
        if (!allowStart) return false;
        if (!launched) {
            launched = true;
            // If the exe is missing/unlaunchable, fail now instead of polling the full deadline; the
            // shell calls UiConfig/Query synchronously from TSF callbacks, so a missing engine used
            // to freeze the host UI for 4-5 seconds on every edit/keystroke.
            if (!StartEngine()) { if (error.empty()) error = L"engine not available"; return false; }
            // A successful launch needs the normal cold-start budget even while the breaker is
            // open; otherwise a 150ms degraded probe could never wait for the dictionary to load.
            if (degraded) deadline = GetTickCount64() + totalTimeoutMs;
        }
    }
}

bool EngineClient::Ping() {
    IpcMessage resp;
    std::wstring error;
    if (!Call(IpcMessage{"ping"}, resp, 2500, true, error)) return false;
    return !resp.fields.empty() && resp.fields[0] == "ok";
}

bool EngineClient::UiConfig(ShellConfig& out) {
    IpcMessage resp;
    std::wstring error;
    if (!Call(IpcMessage{"ui_config"}, resp, 4000, true, error)) return false;
    if (resp.fields.empty() || resp.fields[0] != "ok") return false;
    ShellConfig cfg;
    for (size_t i = 1; i + 1 < resp.fields.size(); i += 2) {
        const std::string& k = resp.fields[i];
        const std::string& v = resp.fields[i + 1];
        if (k == "enabled") cfg.enabled = (v == "1");
        else if (k == "idle_ms") cfg.idleMs = ParseInt(v, cfg.idleMs);
        else if (k == "ui_font_pt") cfg.uiFontPt = ParseInt(v, cfg.uiFontPt);
        else if (k == "debug_log") cfg.debugLog = (v == "1");
        else if (k == "context_chars") cfg.contextChars = ParseInt(v, cfg.contextChars);
        else if (k == "context_buffer_only") cfg.contextBufferOnly = (v == "1");
        else if (k == "max_suggestion_chars") cfg.maxSuggestionChars = ParseInt(v, cfg.maxSuggestionChars);
        else if (k == "max_tokens") cfg.maxTokens = ParseInt(v, cfg.maxTokens);
        else if (k == "timeout_ms") cfg.timeoutMs = ParseInt(v, cfg.timeoutMs);
        else if (k == "protocol") cfg.protocol = Utf8ToWide(v);
        else if (k == "endpoint") cfg.endpoint = Utf8ToWide(v);
        else if (k == "model") cfg.model = Utf8ToWide(v);
    }
    out = cfg;
    return true;
}

bool EngineClient::Query(const std::wstring& input, size_t maxCount, std::vector<Candidate>& out) {
    if (input.size() > 128) return false; // matches the engine's hard limit
    IpcMessage resp;
    std::wstring error;
    if (!Call(IpcMessage{"query", WideToUtf8(input), std::to_string(maxCount)}, resp, 5000, true, error)) return false;
    if (resp.fields.size() < 2 || resp.fields[0] != "ok") return false;
    const int count = ParseInt(resp.fields[1], -1);
    if (count < 0 || resp.fields.size() < 2 + (size_t)count * 3) return false;
    out.clear();
    out.reserve((size_t)count);
    for (int i = 0; i < count; ++i) {
        const size_t b = 2 + (size_t)i * 3;
        Candidate c;
        c.word = Utf8ToWide(resp.fields[b]);
        // Defend against a malformed/forged response: a negative consume used to be cast to a
        // huge size_t by the shell and throw std::out_of_range out of the key handler.
        int consume = ParseInt(resp.fields[b + 1], 0);
        if (consume < 0) consume = 0;
        if ((size_t)consume > input.size()) consume = (int)input.size();
        c.consume = consume;
        c.kind = ParseInt(resp.fields[b + 2], 0);
        out.push_back(std::move(c));
    }
    return true;
}

bool EngineClient::Learn(const std::wstring& pinyin, const std::wstring& word) {
    IpcMessage resp;
    std::wstring error;
    if (!Call(IpcMessage{"learn", WideToUtf8(pinyin), WideToUtf8(word)}, resp, 3000, true, error)) return false;
    return !resp.fields.empty() && resp.fields[0] == "ok";
}

bool EngineClient::Suggest(const std::wstring& context, std::wstring& suggestion, std::wstring& error) {
    suggestion.clear();
    error.clear();
    IpcMessage resp;
    std::wstring transportError;
    // The engine bounds the HTTP call with ai_timeout_ms itself; this is only a safety net.
    if (!Call(IpcMessage{"suggest", WideToUtf8(context)}, resp, 45000, true, transportError)) {
        error = transportError;
        return false;
    }
    if (resp.fields.size() < 2 || resp.fields[0] != "ok") {
        error = resp.fields.size() > 1 ? Utf8ToWide(resp.fields[1]) : L"bad engine response";
        return false;
    }
    suggestion = Utf8ToWide(resp.fields[1]);
    if (resp.fields.size() > 2) error = Utf8ToWide(resp.fields[2]);
    return !suggestion.empty();
}

bool EngineClient::Correct(const std::wstring& context, std::wstring& correction, std::wstring& error) {
    correction.clear();
    error.clear();
    IpcMessage resp;
    std::wstring transportError;
    if (!Call(IpcMessage{"correct", WideToUtf8(context)}, resp, 60000, true, transportError)) {
        error = transportError;
        return false;
    }
    if (resp.fields.size() < 2 || resp.fields[0] != "ok") {
        error = resp.fields.size() > 1 ? Utf8ToWide(resp.fields[1]) : L"bad engine response";
        return false;
    }
    correction = Utf8ToWide(resp.fields[1]);
    if (resp.fields.size() > 2) error = Utf8ToWide(resp.fields[2]);
    return !correction.empty();
}
