// Verifies the shell's own EngineClient (the code path used by the TSF DLL): lazy engine
// start, ui_config parsing, query parsing and (optional) AI suggestion. No TSF host needed.
#include "engine_client.h"
#include <cstdio>
#include <io.h>
#include <fcntl.h>
#include <string>
#include <vector>

namespace {
int gPass = 0;
int gFail = 0;

std::wstring ExeDir() {
    wchar_t buf[32768] = { 0 };
    const DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)_countof(buf));
    std::wstring p(buf, n);
    const size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? std::wstring() : p.substr(0, pos + 1);
}

void Check(bool ok, const std::wstring& name) {
    if (ok) { ++gPass; wprintf(L"[PASS] %ls\n", name.c_str()); }
    else { ++gFail; wprintf(L"[FAIL] %ls\n", name.c_str()); }
    fflush(stdout);
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_U8TEXT);
    bool ai = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wstring(argv[i]) == L"--ai") ai = true;
    }
    // Was the default engine already running before this test? If not, the test's Ping will
    // lazily start it and we stop it again at the end so running from a shell never leaves
    // a stray process behind.
    const std::wstring pipe = IpcMakePipeName(L"v1");
    IpcMessage probe;
    std::wstring probeErr;
    bool probeSaw = false;
    IpcCallOnce(pipe, IpcMessage{"ping"}, probe, 150, probeErr, probeSaw);
    const bool engineWasRunning = !probe.fields.empty() && probe.fields[0] == "ok";
    EngineClient& client = EngineClient::Get();
    client.SetDir(ExeDir());
    if (engineWasRunning) wprintf(L"[info] default engine already running: lazy-start path skipped (covered when no engine is running)\n");
    else wprintf(L"[info] no default engine running: Ping below exercises lazy start\n");    Check(client.Ping(), L"shell client: ping (lazy-starts tsfime-engine.exe if absent)");
    ShellConfig cfg;
    Check(client.UiConfig(cfg), L"shell client: ui_config parsed");
    wprintf(L"[info] enabled=%d ui_font_pt=%d idle_ms=%d protocol=%ls model=%ls endpoint=%ls\n",
        cfg.enabled ? 1 : 0, cfg.uiFontPt, cfg.idleMs, cfg.protocol.c_str(), cfg.model.c_str(), cfg.endpoint.c_str());
    std::vector<Candidate> cands;
    Check(client.Query(L"neng", 20, cands) && !cands.empty() && cands[0].word == L"能", L"shell client: query neng -> 能");
    Check(client.Query(L"womenyiqiquchifan", 10, cands) && !cands.empty() && cands[0].word == L"我们一起去吃饭",
        L"shell client: query womenyiqiquchifan -> 我们一起去吃饭");
    Check(client.Query(L"nihao", 10, cands) && !cands.empty() && cands[0].word == L"你好", L"shell client: query nihao -> 你好");
    if (ai) {
        std::wstring sug, err;
        const bool ok = client.Suggest(L"明天早上我", sug, err);
        wprintf(L"[info] suggest ok=%d err=%ls len=%zu\n", ok ? 1 : 0, err.c_str(), sug.size());
        if (!sug.empty()) wprintf(L"[info] suggestion: %ls\n", sug.c_str());
        fflush(stdout);
        Check(ok && !sug.empty(), L"shell client: suggest via engine returns text");
    } else {
        wprintf(L"[SKIP] shell client suggest (pass --ai)\n");
    }
    if (!engineWasRunning) {
        IpcMessage r;
        std::wstring er;
        bool saw = false;
        IpcCallOnce(pipe, IpcMessage{"quit"}, r, 2000, er, saw);
        wprintf(L"[info] stopped the engine this test lazily started\n");
    }
    wprintf(L"shell client test passed=%d failed=%d\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}