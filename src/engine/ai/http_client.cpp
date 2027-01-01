#include "http_client.h"
#include <winhttp.h>

namespace {
bool HttpRequest(const wchar_t* verb, const std::wstring& url, const std::string* body,
                 const std::wstring& extraHeaders, int timeoutMs, std::string& response, std::wstring& error) {
    response.clear();
    error.clear();
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = { 0 };
    wchar_t path[2048] = { 0 };
    wchar_t extra[1024] = { 0 };
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2048;
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = 1024;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) {
        error = L"bad endpoint url";
        return false;
    }
#ifdef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
    HINTERNET session = WinHttpOpen(L"TsfIME/0.3", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
#else
    HINTERNET session = nullptr;
#endif
    if (!session) {
        session = WinHttpOpen(L"TsfIME/0.3", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session) {
        error = L"WinHttpOpen failed";
        return false;
    }
    WinHttpSetTimeouts(session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
    HINTERNET conn = WinHttpConnect(session, host, uc.nPort, 0);
    if (!conn) {
        WinHttpCloseHandle(session);
        error = L"WinHttpConnect failed";
        return false;
    }
    std::wstring fullPath = std::wstring(path) + extra;
    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET req = WinHttpOpenRequest(conn, verb, fullPath.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!req) {
        WinHttpCloseHandle(conn);
        WinHttpCloseHandle(session);
        error = L"WinHttpOpenRequest failed";
        return false;
    }
    std::wstring headers = L"Content-Type: application/json; charset=utf-8\r\nAccept: application/json\r\n";
    headers += extraHeaders;

    bool ok = false;
    BOOL sent = FALSE;
    if (body) {
        sent = WinHttpSendRequest(req, headers.c_str(), (DWORD)-1L,
            const_cast<char*>(body->data()), (DWORD)body->size(), (DWORD)body->size(), 0);
    } else {
        sent = WinHttpSendRequest(req, headers.c_str(), (DWORD)-1L,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    }
    if (!sent) {
        error = L"WinHttpSendRequest failed";
    } else if (!WinHttpReceiveResponse(req, nullptr)) {
        error = L"WinHttpReceiveResponse failed";
    } else {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
        std::string raw;
        for (;;) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req, &avail)) break;
            if (avail == 0) break;
            std::string chunk(avail, '\0');
            DWORD read = 0;
            if (!WinHttpReadData(req, &chunk[0], avail, &read) || read == 0) break;
            raw.append(chunk.data(), read);
            if (raw.size() > (4u << 20)) break;
        }
        if (status >= 200 && status < 300) {
            response = raw;
            ok = true;
        } else {
            error = L"HTTP " + std::to_wstring(status);
        }
    }
    WinHttpCloseHandle(req);
    WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);
    return ok;
}

} // namespace

bool HttpPostJson(const std::wstring& url, const std::string& body, const std::wstring& extraHeaders,
                  int timeoutMs, std::string& response, std::wstring& error) {
    return HttpRequest(L"POST", url, &body, extraHeaders, timeoutMs, response, error);
}

bool HttpGetJson(const std::wstring& url, const std::wstring& extraHeaders,
                 int timeoutMs, std::string& response, std::wstring& error) {
    return HttpRequest(L"GET", url, nullptr, extraHeaders, timeoutMs, response, error);
}

