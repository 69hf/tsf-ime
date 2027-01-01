// End-to-end test for the shell<->engine IPC protocol, using an isolated engine instance
// (own pipe name + temporary data directory). Covers ping, ui_config, query, learn +
// persistence across an engine restart, disabled-AI suggest, and optionally a real/mock AI
// endpoint passed with --ai-endpoint <url> [--ai-model <model>].
#include "ipc.h"
#include <cstdio>
#include <io.h>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

int gPass = 0;
int gFail = 0;
std::wstring g_buildDir;
std::wstring g_tmpDir;
std::wstring g_exePath;
std::wstring g_pipe;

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

bool Call(const std::vector<std::string>& fields, IpcMessage& resp, DWORD timeoutMs, std::wstring& error) {
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    for (;;) {
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) { error = L"test timeout"; return false; }
        const DWORD left = (DWORD)(deadline - now);
        bool sawServer = false;
        const IpcCallResult r = IpcCallOnce(g_pipe, IpcMessage(fields), resp, left, error, sawServer);
        if (r == IpcCallResult::Ok) return true;
        if (r == IpcCallResult::Failed) return false;
        if (GetTickCount64() >= deadline) return false;
    }
}

void WriteConfig(bool enabled, const std::wstring& endpoint, const std::wstring& model) {
    std::ofstream f((g_tmpDir + L"config.ini").c_str(), std::ios::binary | std::ios::trunc);
    f << "ai_enabled=" << (enabled ? 1 : 0) << "\n";
    f << "ai_protocol=openai\n";
    f << "ai_endpoint=" << WideToUtf8(endpoint) << "\n";
    f << "ai_model=" << WideToUtf8(model) << "\n";
    f << "ai_timeout_ms=15000\n";
    f << "ai_idle_ms=456\n";
    f << "ai_max_tokens=32\n";
    f << "ai_context_chars=200\n";
    f << "ai_max_suggestion_chars=40\n";
    f << "ui_font_pt=18\n";
    f << "english_candidates=1\n";
    f << "typo_candidates=1\n";
    f << "dict_packs=\n";
    f << "debug_log=1\n";
}

bool StartEngine(const std::wstring& instance, PROCESS_INFORMATION& piOut) {
    // Trailing backslash before the closing quote would escape it in CommandLineToArgvW rules.
    std::wstring dataArg = g_tmpDir;
    while (!dataArg.empty() && (dataArg.back() == L'\\' || dataArg.back() == L'/')) dataArg.pop_back();
    const std::wstring cmd = L"\"" + g_exePath + L"\" --instance " + instance + L" --data-dir \"" + dataArg + L"\"";
    std::vector<wchar_t> line(cmd.begin(), cmd.end());
    line.push_back(0);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(g_exePath.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
            g_buildDir.c_str(), &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    piOut = pi;
    return true;
}

bool WaitReady(DWORD timeoutMs) {
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    while (GetTickCount64() < deadline) {
        IpcMessage r;
        std::wstring e;
        if (Call({"ping"}, r, 300, e) && r.fields.size() >= 2 && r.fields[0] == "ok") return true;
        Sleep(40);
    }
    return false;
}

void StopEngine(PROCESS_INFORMATION& pi) {
    IpcMessage r;
    std::wstring e;
    Call({"quit"}, r, 2000, e);
    if (WaitForSingleObject(pi.hProcess, 4000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hProcess);
    pi = {};
}

const std::string* CfgValue(const IpcMessage& m, const char* key) {
    for (size_t i = 1; i + 1 < m.fields.size(); i += 2) {
        if (m.fields[i] == key) return &m.fields[i + 1];
    }
    return nullptr;
}

std::wstring FirstWord(const IpcMessage& m) {
    return (m.fields.size() >= 3) ? Utf8ToWide(m.fields[2]) : std::wstring();
}

std::string FileBytes(const std::wstring& path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_U8TEXT);
    std::wstring aiEndpoint;
    std::wstring aiModel = L"test-model";
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"--ai-endpoint" && i + 1 < argc) aiEndpoint = argv[++i];
        else if (a == L"--ai-model" && i + 1 < argc) aiModel = argv[++i];
    }
    g_buildDir = ExeDir();
    g_exePath = g_buildDir + L"tsfime-engine.exe";
    g_tmpDir = g_buildDir + L"ipc_test_tmp\\";
    CreateDirectoryW(g_tmpDir.c_str(), nullptr);
    if (!CopyFileW((g_buildDir + L"dict.tsv").c_str(), (g_tmpDir + L"dict.tsv").c_str(), FALSE)) {
        wprintf(L"failed to copy dict.tsv for the isolated test engine\n");
        return 1;
    }
    CopyFileW((g_buildDir + L"english_guard.txt").c_str(), (g_tmpDir + L"english_guard.txt").c_str(), FALSE);
    WriteConfig(false, L"http://127.0.0.1:1234/v1/chat/completions", L"test-model");
    DeleteFileW((g_tmpDir + L"user_dict.tsv").c_str());
    DeleteFileW((g_tmpDir + L"engine_debug.log").c_str());
    DeleteFileW((g_tmpDir + L"context.txt").c_str());

    const std::wstring instance = L"test" + std::to_wstring(GetCurrentProcessId());
    g_pipe = IpcMakePipeName(instance);
    PROCESS_INFORMATION pi = {};
    bool started = StartEngine(instance, pi);
    Check(started, L"start isolated engine process");
    if (!started) return 1;
    Check(WaitReady(15000), L"engine answers ping on its named pipe");

    IpcMessage resp;
    std::wstring err;

    // --- ui_config ---
    bool ok = Call({"ui_config"}, resp, 3000, err);
    const std::string* font = CfgValue(resp, "ui_font_pt");
    const std::string* idle = CfgValue(resp, "idle_ms");
    const std::string* enabled = CfgValue(resp, "enabled");
    const std::string* model = CfgValue(resp, "model");
    Check(ok && font && *font == "18", L"ui_config returns ui_font_pt=18");
    Check(ok && idle && *idle == "456", L"ui_config returns idle_ms=456");
    Check(ok && enabled && *enabled == "0", L"ui_config returns enabled=0");
    Check(ok && model && *model == "test-model", L"ui_config returns model=test-model");

    // --- query ---
    ok = Call({"query", "neng", "20"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"能", L"query neng -> 能 is first");
    ok = Call({"query", "womenyiqiquchifan", "10"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"我们一起去吃饭", L"query womenyiqiquchifan -> 我们一起去吃饭");
    ok = Call({"query", "nihaoma", "10"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"你好", L"query nihaoma -> 你好 + 吗 (no 3-syllable sentence guess)");

    // --- typo-tolerant pinyin fallback (one edit; guarded English words stay literal) ---
    ok = Call({"query", "zhognguo", "20"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"中国", L"typo zhognguo -> 中国 first");
    ok = Call({"query", "zongguo", "20"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"中国", L"typo zongguo (zh/z) -> 中国 first");
    ok = Call({"query", "zhonggup", "20"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"中国", L"typo zhonggup (adjacent key) -> 中国 first");
    ok = Call({"query", "hello", "20"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"hello", L"typo option on but hello keeps literal first");
    ok = Call({"query", "mte", "20"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"mte", L"typo option on but mte keeps literal first");
    {
        std::ifstream in((g_tmpDir + L"config.ini").c_str(), std::ios::binary);
        std::string cfg((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::string from = "typo_candidates=1", to = "typo_candidates=0";
        const size_t at = cfg.find(from);
        if (at != std::string::npos) cfg.replace(at, from.size(), to);
        std::ofstream out((g_tmpDir + L"config.ini").c_str(), std::ios::binary | std::ios::trunc);
        out << cfg;
    }
    ok = Call({"query", "zhognguo", "20"}, resp, 3000, err);
    Check(ok && FirstWord(resp) != L"中国", L"typo_candidates=0 disables typo guess without restart");
    // --- English literal candidate: optional, re-read per query (no engine restart) ---
    ok = Call({"query", "hello", "20"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"hello" && resp.fields.size() >= 5 && resp.fields[4] == "3",
        L"query hello -> literal hello (english_candidates=1)");
    {
        std::ifstream in((g_tmpDir + L"config.ini").c_str(), std::ios::binary);
        std::string cfg((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::string from = "english_candidates=1", to = "english_candidates=0";
        const size_t at = cfg.find(from);
        if (at != std::string::npos) cfg.replace(at, from.size(), to);
        std::ofstream out((g_tmpDir + L"config.ini").c_str(), std::ios::binary | std::ios::trunc);
        out << cfg;
    }
    ok = Call({"query", "hello", "20"}, resp, 3000, err);
    {
        bool literal = false;
        if (ok && resp.fields.size() >= 2) {
            const int count = std::stoi(resp.fields[1]);
            for (int i = 0; i < count && 4 + (size_t)i * 3 < resp.fields.size(); ++i) {
                if (resp.fields[2 + (size_t)i * 3] == "hello" && resp.fields[4 + (size_t)i * 3] == "3") literal = true;
            }
        }
        Check(ok && !literal, L"english_candidates=0 -> literal hello disappears without engine restart");
    }

    // --- hardening: oversize query and malformed learn inputs are rejected ---
    ok = Call({"query", std::string(129, 'a'), "10"}, resp, 3000, err);
    Check(ok && resp.fields.size() >= 1 && resp.fields[0] == "error", L"query input longer than 128 is rejected");
    {
        const std::string before = FileBytes(g_tmpDir + L"user_dict.tsv");
        ok = Call({"learn", "wo", "我的\t999\nwo\t我的\t999"}, resp, 3000, err);
        Check(ok && resp.fields.size() >= 1 && resp.fields[0] == "error", L"learn rejects tab/newline in word");
        const std::string after = FileBytes(g_tmpDir + L"user_dict.tsv");
        Check(before == after, L"rejected learn leaves user_dict.tsv untouched");
    }
    // --- external industry dictionary packs: config toggle and pack edit are hot ---
    {
        const std::wstring packDir = g_tmpDir + L"dicts\\";
        CreateDirectoryW(packDir.c_str(), nullptr);
        {
            std::ofstream pf((packDir + L"medical.tsv").c_str(), std::ios::binary | std::ios::trunc);
            pf << "# name: 医学\nhesuan\t核酸\t99999\n";
        }
        auto setPacks = [](const std::wstring& value) {
            std::ifstream in((g_tmpDir + L"config.ini").c_str(), std::ios::binary);
            std::string cfg((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            const std::string key = "dict_packs=";
            const size_t at = cfg.find(key);
            if (at != std::string::npos) {
                size_t eol = cfg.find('\n', at);
                if (eol == std::string::npos) eol = cfg.size();
                cfg.replace(at, eol - at, "dict_packs=" + WideToUtf8(value));
            } else {
                cfg += "\ndict_packs=" + WideToUtf8(value) + "\n";
            }
            std::ofstream out((g_tmpDir + L"config.ini").c_str(), std::ios::binary | std::ios::trunc);
            out << cfg;
        };
        ok = Call({"query", "hesuan", "10"}, resp, 3000, err);
        Check(ok && FirstWord(resp) == L"核算", L"without medical pack hesuan -> 核算 (base ranking)");
        setPacks(L"medical");
        ok = Call({"query", "hesuan", "10"}, resp, 3000, err);
        Check(ok && FirstWord(resp) == L"核酸", L"dict_packs=medical hot-loads -> hesuan -> 核酸");
        {
            std::ofstream pf((packDir + L"medical.tsv").c_str(), std::ios::binary | std::ios::trunc);
            pf << "# name: 医学\nhesuan\t合算\t9999999\n";
        }
        ok = Call({"query", "hesuan", "10"}, resp, 3000, err);
        Check(ok && FirstWord(resp) == L"合算", L"editing an enabled pack file hot-reloads -> hesuan -> 合算");
        setPacks(L"");
        ok = Call({"query", "hesuan", "10"}, resp, 3000, err);
        Check(ok && FirstWord(resp) == L"核算", L"dict_packs= deselects medical pack -> hesuan -> 核算 again");
    }
    // --- learn + persistence ---
    ok = Call({"learn", "cezhi", "测试词"}, resp, 3000, err);
    Check(ok && !resp.fields.empty() && resp.fields[0] == "ok", L"learn cezhi -> 测试词 accepted");
    ok = Call({"query", "cezhi", "10"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"测试词" && resp.fields.size() >= 5 && resp.fields[4] == "0",
        L"learned word is the first exact candidate (kind 0)");
    const std::string userDict = FileBytes(g_tmpDir + L"user_dict.tsv");
    Check(userDict.find("cezhi\t") != std::string::npos && userDict.find("测试词") != std::string::npos,
        L"user_dict.tsv written in the engine data dir");

    // Restart the engine: the learned word must come back from disk.
    StopEngine(pi);
    Check(StartEngine(instance, pi), L"restart isolated engine");
    Check(WaitReady(15000), L"restarted engine answers ping");
    ok = Call({"query", "cezhi", "10"}, resp, 3000, err);
    Check(ok && FirstWord(resp) == L"测试词", L"learned word persists across engine restart");

    // --- suggest with AI disabled ---
    WriteConfig(false, L"http://127.0.0.1:1234/v1/chat/completions", aiModel);
    ok = Call({"suggest", "明天早上我"}, resp, 3000, err);
    Check(ok && resp.fields.size() >= 3 && resp.fields[1].empty() && resp.fields[2] == "disabled",
        L"suggest with ai_enabled=0 returns empty suggestion + disabled");

    // --- suggest against a real/mock endpoint ---
    if (!aiEndpoint.empty()) {
        WriteConfig(true, aiEndpoint, aiModel);
        ok = Call({"suggest", "明天早上我"}, resp, 30000, err);
        const std::wstring suggestion = (resp.fields.size() >= 2) ? Utf8ToWide(resp.fields[1]) : std::wstring();
        const std::wstring error = (resp.fields.size() >= 3) ? Utf8ToWide(resp.fields[2]) : std::wstring();
        wprintf(L"[info] suggest via %ls -> ok=%d len=%zu error=%ls\n", aiEndpoint.c_str(), ok ? 1 : 0,
            suggestion.size(), error.c_str());
        if (!suggestion.empty()) wprintf(L"[info] suggestion: %ls\n", suggestion.c_str());
        fflush(stdout);
        Check(ok && !suggestion.empty(), L"suggest via AI endpoint returns a non-empty suggestion");
        ok = Call({"correct", "我明天去核算检测"}, resp, 30000, err);
        const std::wstring correction = (resp.fields.size() >= 2) ? Utf8ToWide(resp.fields[1]) : std::wstring();
        wprintf(L"[info] correct via %ls -> ok=%d len=%zu correction=%ls\n", aiEndpoint.c_str(), ok ? 1 : 0, correction.size(), correction.c_str());
        Check(ok && correction == L"我明天去核酸检测", L"correct via AI endpoint fixes homophone");    } else {
        wprintf(L"[SKIP] suggest via AI endpoint (pass --ai-endpoint <url> --ai-model <model>)\n");
    }
    StopEngine(pi);

    wprintf(L"ipc selftest passed=%d failed=%d\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}