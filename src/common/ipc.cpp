#include "ipc.h"
#include <sddl.h>

namespace {

const DWORD kMaxFrame = 8u * 1024u * 1024u;

void PutU32(std::vector<char>& b, unsigned v) {
    for (int i = 0; i < 4; ++i) b.push_back((char)((v >> (8 * i)) & 0xFF));
}

unsigned GetU32(const unsigned char* p) {
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

bool BuildFrame(const IpcMessage& msg, std::vector<char>& out) {
    if (msg.fields.size() > 4096) return false;
    out.clear();
    PutU32(out, (unsigned)msg.fields.size());
    for (const std::string& f : msg.fields) {
        if (f.size() > kMaxFrame) return false;
        PutU32(out, (unsigned)f.size());
        out.insert(out.end(), f.begin(), f.end());
        if (out.size() > kMaxFrame) return false;
    }
    return true;
}

bool WriteAllSync(HANDLE h, const char* data, size_t len) {
    size_t done = 0;
    while (done < len) {
        DWORD w = 0;
        if (!WriteFile(h, data + done, (DWORD)(len - done), &w, nullptr) || w == 0) return false;
        done += w;
    }
    return true;
}

// Server side: blocking reads gated by PeekNamedPipe so a silent client cannot block forever.
bool SyncReadExact(HANDLE h, char* dst, size_t len, DWORD timeoutMs) {
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    size_t done = 0;
    while (done < len) {
        // Enforce the deadline on every iteration too, not only while no bytes are available:
        // a client trickling one byte at a time would otherwise keep avail > 0 past the deadline.
        if (GetTickCount64() >= deadline) return false;
        DWORD avail = 0;
        if (!PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr)) return false;
        if (avail == 0) {
            if (GetTickCount64() >= deadline) return false;
            Sleep(2);
            continue;
        }
        DWORD got = 0;
        const DWORD want = (DWORD)(((len - done) < (size_t)avail) ? (len - done) : (size_t)avail);
        if (!ReadFile(h, dst + done, want, &got, nullptr) || got == 0) return false;
        done += got;
    }
    return true;
}

// Client side: overlapped I/O so connect/write/read can be bounded by one overall deadline.
bool OverlappedIo(HANDLE h, bool isWrite, void* buf, DWORD len, DWORD timeoutMs, DWORD& done) {
    done = 0;
    OVERLAPPED ov = {};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) return false;
    BOOL ok = isWrite ? WriteFile(h, buf, len, &done, &ov) : ReadFile(h, buf, len, &done, &ov);
    if (!ok) {
        const DWORD e = GetLastError();
        if (e != ERROR_IO_PENDING) { CloseHandle(ov.hEvent); return false; }
        if (WaitForSingleObject(ov.hEvent, timeoutMs) != WAIT_OBJECT_0) {
            // CancelIoEx is asynchronous: wait for the cancelled/completed IRP before destroying the
            // stack OVERLAPPED and closing its event, otherwise the kernel can still write through
            // the freed stack frame when a server stalls past the timeout.
            CancelIoEx(h, &ov);
            DWORD ignored = 0;
            GetOverlappedResult(h, &ov, &ignored, TRUE);
            CloseHandle(ov.hEvent);
            return false;
        }
        if (!GetOverlappedResult(h, &ov, &done, FALSE)) { CloseHandle(ov.hEvent); return false; }
    }
    CloseHandle(ov.hEvent);
    return true;
}

bool ClientWriteAll(HANDLE h, const char* data, size_t len, ULONGLONG deadline) {
    size_t done = 0;
    while (done < len) {
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) return false;
        DWORD wrote = 0;
        if (!OverlappedIo(h, true, const_cast<char*>(data + done), (DWORD)(len - done), (DWORD)(deadline - now), wrote) || wrote == 0) {
            return false;
        }
        done += wrote;
    }
    return true;
}

bool ClientReadExact(HANDLE h, char* dst, size_t len, ULONGLONG deadline) {
    size_t done = 0;
    while (done < len) {
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) return false;
        DWORD got = 0;
        if (!OverlappedIo(h, false, dst + done, (DWORD)(len - done), (DWORD)(deadline - now), got) || got == 0) {
            return false;
        }
        done += got;
    }
    return true;
}

// SID string of the account running the engine. The pipe must only be usable by this user's
// processes (plus SYSTEM/Administrators); granting Authenticated Users gave every other local
// account access to quit/learn/suggest.
std::wstring CurrentUserSidString() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return std::wstring();
    DWORD needed = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    if (needed == 0) { CloseHandle(token); return std::wstring(); }
    std::vector<unsigned char> buf(needed);
    const BOOL ok = GetTokenInformation(token, TokenUser, buf.data(), needed, &needed);
    CloseHandle(token);
    if (!ok) return std::wstring();
    TOKEN_USER* user = reinterpret_cast<TOKEN_USER*>(buf.data());
    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(user->User.Sid, &sid) || !sid) return std::wstring();
    std::wstring out(sid);
    LocalFree(sid);
    return out;
}
} // namespace

std::wstring IpcMakePipeName(const std::wstring& instance) {
    DWORD session = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    return L"\\\\.\\pipe\\TsfIME.Engine.s" + std::to_wstring(session) + L"." + instance;
}

HANDLE IpcCreateServerPipe(const std::wstring& pipeName, std::wstring& error) {
    error.clear();
    PSECURITY_DESCRIPTOR sd = nullptr;
    // Only the engine's own user can talk to the engine, plus SYSTEM/Administrators. The pipe is
    // labelled Low with No-Write-Up so low-integrity processes of the same user (browser renderers,
    // etc.) can still use the IME. Previously the DACL granted GA to AU (every local user).
    const std::wstring userSid = CurrentUserSidString();
    std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)";
    if (!userSid.empty()) sddl += L"(A;;GA;;;" + userSid + L")";
    else sddl += L"(A;;GA;;;AU)"; // extremely unlikely token failure: keep the IME working
    sddl += L"S:(ML;;NW;;;LW)";
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr)) {
        error = L"security descriptor failed err=" + std::to_wstring(GetLastError());
        return INVALID_HANDLE_VALUE;
    }
    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = sd;
    sa.bInheritHandle = FALSE;
    // FILE_FLAG_FIRST_PIPE_INSTANCE only on the first creation: if another process already squatted
    // the pipe name, startup fails instead of connecting to the squatter's permissive instance.
    static bool firstInstance = true;
    const DWORD openMode = PIPE_ACCESS_DUPLEX | (firstInstance ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
    HANDLE h = CreateNamedPipeW(pipeName.c_str(), openMode,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES,
        65536, 65536, 0, &sa);
    const DWORD e = GetLastError();
    LocalFree(sd);
    if (h == INVALID_HANDLE_VALUE) error = L"CreateNamedPipe failed err=" + std::to_wstring(e);
    else firstInstance = false;
    return h;
}

bool IpcWriteMessage(HANDLE pipe, const IpcMessage& msg) {
    std::vector<char> frame;
    if (!BuildFrame(msg, frame)) return false;
    if (!WriteAllSync(pipe, frame.data(), frame.size())) return false;
    return FlushFileBuffers(pipe) != FALSE;
}

bool IpcReadMessage(HANDLE pipe, IpcMessage& msg, DWORD timeoutMs) {
    msg.fields.clear();
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    auto remain = [&]() -> DWORD {
        const ULONGLONG now = GetTickCount64();
        return now >= deadline ? 0 : (DWORD)(deadline - now);
    };
    if (remain() == 0) return false;
    unsigned char b4[4];
    if (!SyncReadExact(pipe, reinterpret_cast<char*>(b4), 4, remain())) return false;
    const unsigned count = GetU32(b4);
    if (count > 4096) return false;
    size_t total = 0;
    for (unsigned i = 0; i < count; ++i) {
        unsigned char lb[4];
        DWORD left = remain();
        if (left == 0 || !SyncReadExact(pipe, reinterpret_cast<char*>(lb), 4, left)) return false;
        const unsigned len = GetU32(lb);
        total += len;
        if (total > kMaxFrame) return false;
        std::string f;
        f.resize(len);
        left = remain();
        if (len && (left == 0 || !SyncReadExact(pipe, &f[0], len, left))) return false;
        msg.fields.push_back(std::move(f));
    }
    return true;
}

IpcCallResult IpcCallOnce(const std::wstring& pipeName, const IpcMessage& request, IpcMessage& response,
                          DWORD timeoutMs, std::wstring& error, bool& sawServer) {
    error.clear();
    sawServer = false;
    const ULONGLONG deadline = GetTickCount64() + timeoutMs;
    HANDLE h = INVALID_HANDLE_VALUE;
    for (;;) {
        h = CreateFileW(pipeName.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h != INVALID_HANDLE_VALUE) { sawServer = true; break; }
        const DWORD e = GetLastError();
        if (e == ERROR_PIPE_BUSY) {
            sawServer = true;
            const ULONGLONG now = GetTickCount64();
            if (now >= deadline) { error = L"engine busy"; return IpcCallResult::NotConnected; }
            const DWORD wait = (DWORD)(((deadline - now) > 50) ? 50 : (deadline - now));
            WaitNamedPipeW(pipeName.c_str(), wait);
            continue;
        }
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PIPE_NOT_CONNECTED) {
            if (GetTickCount64() >= deadline) { error = L"engine not running"; return IpcCallResult::NotConnected; }
            Sleep(5);
            continue;
        }
        error = L"pipe open failed err=" + std::to_wstring(e);
        return IpcCallResult::Failed;
    }
    std::vector<char> frame;
    if (!BuildFrame(request, frame)) {
        CloseHandle(h);
        error = L"request too large";
        return IpcCallResult::Failed;
    }
    if (!ClientWriteAll(h, frame.data(), frame.size(), deadline)) {
        CloseHandle(h);
        error = L"pipe write failed";
        return IpcCallResult::Failed;
    }
    unsigned char b4[4];
    if (!ClientReadExact(h, reinterpret_cast<char*>(b4), 4, deadline)) {
        CloseHandle(h);
        error = L"engine response timeout";
        return IpcCallResult::Failed;
    }
    const unsigned count = GetU32(b4);
    if (count > 4096) {
        CloseHandle(h);
        error = L"bad response";
        return IpcCallResult::Failed;
    }
    response.fields.clear();
    size_t total = 0;
    for (unsigned i = 0; i < count; ++i) {
        unsigned char lb[4];
        if (!ClientReadExact(h, reinterpret_cast<char*>(lb), 4, deadline)) {
            CloseHandle(h);
            error = L"engine response truncated";
            return IpcCallResult::Failed;
        }
        const unsigned len = GetU32(lb);
        total += len;
        if (total > kMaxFrame) {
            CloseHandle(h);
            error = L"response too large";
            return IpcCallResult::Failed;
        }
        std::string f;
        f.resize(len);
        if (len && !ClientReadExact(h, &f[0], len, deadline)) {
            CloseHandle(h);
            error = L"engine response truncated";
            return IpcCallResult::Failed;
        }
        response.fields.push_back(std::move(f));
    }
    CloseHandle(h);
    return IpcCallResult::Ok;
}
