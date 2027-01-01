#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <objbase.h>
#include <initguid.h>
#include <msctf.h>
#include <ctffunc.h>

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <functional>
#include <memory>
#include <cassert>

extern HINSTANCE g_hInst;
extern const CLSID g_clsidTextService;
extern const GUID g_guidProfile;
extern const GUID g_guidDisplayAttrInput;
extern const wchar_t* const kServiceDesc;

inline void SafeRelease(IUnknown* p) { if (p) p->Release(); }

// common/text_util.cpp -- small string helpers shared by the shell and the engine.
std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);
std::wstring TrimWide(const std::wstring& s);
std::wstring ToLowerAscii(std::wstring s);
bool IsLowerAsciiPinyin(const std::wstring& s);

// Proofreading (F8) caption logic shared by the shell and unit tests. Takes the raw text before
// the caret and returns the trimmed passage plus the distance from the caret to its start
// (including trailing whitespace that must remain outside the replacement).
struct CorrectionEdit {
    bool ok = false;
    size_t replaceBack = 0;
    size_t trailingWs = 0;
    std::wstring text;
};
CorrectionEdit ComputeCorrectionEdit(const std::wstring& raw, size_t maxUnits = 80);
