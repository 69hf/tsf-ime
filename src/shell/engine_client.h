#pragma once
#include "ime_common.h"
#include "candidate.h"
#include "ipc.h"
#include <atomic>
#include <mutex>

// UI-relevant configuration snapshot returned by the engine's "ui_config" command.
struct ShellConfig {
    bool enabled = false;
    int idleMs = 700;
    int uiFontPt = 16;
    bool debugLog = false;
    int contextChars = 300;
    bool contextBufferOnly = false;
    int maxSuggestionChars = 60;
    int maxTokens = 64;
    int timeoutMs = 2500;
    std::wstring protocol;
    std::wstring endpoint;
    std::wstring model;
};

// Thin IPC client used by the TSF shell. Every call opens its own pipe connection, so the
// engine can be restarted or hot-upgraded at any time without touching host apps.
// The engine is lazily started (tsfime-engine.exe next to the DLL) when it is not running.
class EngineClient {
public:
    static EngineClient& Get();
    void SetDir(const std::wstring& dir);
    const std::wstring& Dir() const { return dir_; }

    bool Ping();
    bool UiConfig(ShellConfig& out);
    bool Query(const std::wstring& input, size_t maxCount, std::vector<Candidate>& out);
    bool Learn(const std::wstring& pinyin, const std::wstring& word);
    bool Suggest(const std::wstring& context, std::wstring& suggestion, std::wstring& error);
    bool Correct(const std::wstring& context, std::wstring& correction, std::wstring& error);

private:
    EngineClient();
    bool Call(const IpcMessage& req, IpcMessage& resp, DWORD totalTimeoutMs, bool allowStart, std::wstring& error);
    bool StartEngine();

    std::wstring dir_;
    std::wstring pipe_;
    std::atomic<bool> knownRunning_{ false };
    // After a transport timeout the engine may be wedged. For the next 30s calls are capped at
    // ~150ms instead of blocking the TSF callback for 4-5s on every keystroke; a successful probe
    // clears the breaker immediately.
    std::atomic<unsigned long long> slowUntil_{ 0 };
    std::mutex startMu_;
};
