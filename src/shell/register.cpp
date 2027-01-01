#include "ime_common.h"
#include <strsafe.h>

extern "C" {
STDAPI DllRegisterServer();
STDAPI DllUnregisterServer();
}

namespace {

const LANGID kLangId = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED); // 0x0804

std::wstring GuidToString(REFGUID g) {
    wchar_t buf[64] = { 0 };
    StringFromGUID2(g, buf, 64);
    return std::wstring(buf);
}

bool SetRegString(HKEY key, LPCWSTR name, const std::wstring& value) {
    return RegSetValueExW(key, name, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(value.c_str()),
        (DWORD)((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

std::wstring ClsidRegPath() {
    return L"SOFTWARE\\Classes\\CLSID\\" + GuidToString(g_clsidTextService);
}

bool WriteClsidRegistration() {
    HKEY hk = nullptr;
    const std::wstring path = ClsidRegPath();
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hk, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = SetRegString(hk, nullptr, kServiceDesc);
    HKEY hk2 = nullptr;
    if (ok && RegCreateKeyExW(hk, L"InProcServer32", 0, nullptr, 0, KEY_WRITE, nullptr, &hk2, nullptr) == ERROR_SUCCESS) {
        wchar_t dllPath[MAX_PATH] = { 0 };
        const DWORD n = GetModuleFileNameW(g_hInst, dllPath, MAX_PATH);
        ok = (n > 0 && n < MAX_PATH) && SetRegString(hk2, nullptr, dllPath) && SetRegString(hk2, L"ThreadingModel", L"Apartment");
        RegCloseKey(hk2);
    } else {
        ok = false;
    }
    RegCloseKey(hk);
    return ok;
}

void DeleteClsidRegistration() {
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, ClsidRegPath().c_str());
}

const GUID kCategories[] = {
    GUID_TFCAT_TIP_KEYBOARD,
    GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER,
    GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
    GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT,
};

} // namespace

STDAPI DllRegisterServer() {
    if (!WriteClsidRegistration()) {
        return E_FAIL;
    }

    HRESULT hr = E_FAIL;
    ITfInputProcessorProfileMgr* mgr = nullptr;
    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
        IID_ITfInputProcessorProfileMgr, reinterpret_cast<void**>(&mgr));
    if (FAILED(hr) || !mgr) {
        DeleteClsidRegistration();
        return FAILED(hr) ? hr : E_FAIL;
    }

    wchar_t dllPath[MAX_PATH] = { 0 };
    DWORD len = GetModuleFileNameW(g_hInst, dllPath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        mgr->Release();
        DeleteClsidRegistration();
        return E_FAIL;
    }
    const size_t descLen = wcslen(kServiceDesc);
    hr = mgr->RegisterProfile(g_clsidTextService, kLangId, g_guidProfile,
        kServiceDesc, (ULONG)descLen, dllPath, len, 0, nullptr, 0, TRUE, 0);
    mgr->Release();
    if (FAILED(hr)) {
        DeleteClsidRegistration();
        return hr;
    }

    ITfCategoryMgr* cat = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
            IID_ITfCategoryMgr, reinterpret_cast<void**>(&cat))) && cat) {
        for (const GUID& c : kCategories) {
            cat->RegisterCategory(g_clsidTextService, c, g_clsidTextService);
        }
        cat->Release();
    }
    return S_OK;
}

STDAPI DllUnregisterServer() {
    ITfInputProcessorProfileMgr* mgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
            IID_ITfInputProcessorProfileMgr, reinterpret_cast<void**>(&mgr))) && mgr) {
        mgr->UnregisterProfile(g_clsidTextService, kLangId, g_guidProfile, 0);
        mgr->Release();
    }
    ITfCategoryMgr* cat = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
            IID_ITfCategoryMgr, reinterpret_cast<void**>(&cat))) && cat) {
        for (const GUID& c : kCategories) {
            cat->UnregisterCategory(g_clsidTextService, c, g_clsidTextService);
        }
        cat->Release();
    }
    DeleteClsidRegistration();
    return S_OK;
}
