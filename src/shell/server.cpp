#include "ime_common.h"
#include "text_service.h"

extern "C" {
STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv);
}

namespace {
class ClassFactory final : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&ref_); }
    STDMETHODIMP_(ULONG) Release() override {
        LONG c = InterlockedDecrement(&ref_);
        if (c == 0) delete this;
        return (ULONG)c;
    }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        return TextService::CreateInstance(outer, riid, ppv);
    }
    STDMETHODIMP LockServer(BOOL) override { return S_OK; }
private:
    LONG ref_ = 1;
};

ClassFactory* g_factory = nullptr;
} // namespace

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (!IsEqualCLSID(rclsid, g_clsidTextService)) return CLASS_E_CLASSNOTAVAILABLE;
    if (!g_factory) g_factory = new ClassFactory();
    return g_factory->QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow() {
    // Keep the DLL loaded for the lifetime of the host process: simple and safe.
    return S_FALSE;
}
