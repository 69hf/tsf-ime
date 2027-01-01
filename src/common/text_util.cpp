#include "ime_common.h"

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring TrimWide(const std::wstring& s) {
    size_t a = 0, b = s.size();
    auto isSpace = [](wchar_t c) {
        return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0x3000 || c == 0xFEFF;
    };
    while (a < b && isSpace(s[a])) ++a;
    while (b > a && isSpace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::wstring ToLowerAscii(std::wstring s) {
    for (wchar_t& c : s) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s;
}

bool IsLowerAsciiPinyin(const std::wstring& s) {
    if (s.empty()) return false;
    for (wchar_t c : s) if (c < L'a' || c > L'z') return false;
    return true;
}

CorrectionEdit ComputeCorrectionEdit(const std::wstring& raw, size_t maxUnits) {
    CorrectionEdit out;
    if (raw.size() < 2) return out;
    size_t start = (maxUnits > 0 && raw.size() > maxUnits) ? raw.size() - maxUnits : 0;
    // Keep a whole surrogate pair at the left edge instead of leaving a lone low surrogate.
    if (start > 0 && raw[start] >= 0xDC00 && raw[start] <= 0xDFFF &&
        raw[start - 1] >= 0xD800 && raw[start - 1] <= 0xDBFF) {
        --start;
    }
    auto ws = [](wchar_t ch) { return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == 0x3000; };
    size_t a = start, b = raw.size();
    while (a < b && ws(raw[a])) ++a;
    while (b > a && ws(raw[b - 1])) --b;
    if (b - a < 2) return out;
    out.text = raw.substr(a, b - a);
    out.trailingWs = raw.size() - b;
    out.replaceBack = raw.size() - a;
    out.ok = true;
    return out;
}
