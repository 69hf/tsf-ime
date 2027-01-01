#include "text_service.h"
#include "candidate_window.h"
#include "suggestion_window.h"
#include "mode_badge_window.h"
#include <thread>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <richedit.h>

namespace {

constexpr int kPageSize = 9;
// Bound the pinyin composition; the engine rejects query inputs longer than 128 code units.
constexpr size_t kMaxCompositionLetters = 128;
constexpr UINT kSuggestionResultMsg = WM_APP + 0x51;
constexpr UINT kShowModeBadgeMsg = WM_APP + 0x52;
constexpr UINT_PTR kIdleTimerId = 1;
constexpr UINT_PTR kShiftPollTimerId = 2;
constexpr UINT_PTR kModeBadgeTimerId = 3;
constexpr UINT kModeBadgeMs = 1300;

// ---------------------------------------------------------------------------
// Display attribute ("input" style: dotted blue underline)
// ---------------------------------------------------------------------------
class DisplayAttributeInfo final : public ITfDisplayAttributeInfo {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfDisplayAttributeInfo)) {
            *ppv = static_cast<ITfDisplayAttributeInfo*>(this);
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
    STDMETHODIMP GetGUID(GUID* pguid) override {
        if (!pguid) return E_INVALIDARG;
        *pguid = g_guidDisplayAttrInput;
        return S_OK;
    }
    STDMETHODIMP GetDescription(BSTR* pbstrDesc) override {
        if (!pbstrDesc) return E_INVALIDARG;
        *pbstrDesc = SysAllocString(L"TsfIME 输入");
        return *pbstrDesc ? S_OK : E_OUTOFMEMORY;
    }
    STDMETHODIMP GetAttributeInfo(TF_DISPLAYATTRIBUTE* p) override {
        if (!p) return E_INVALIDARG;
        p->crText.type = TF_CT_COLORREF;
        p->crText.cr = RGB(0, 103, 206);
        p->crBk.type = TF_CT_NONE;
        p->crBk.cr = 0;
        p->lsStyle = TF_LS_DOT;
        p->fBoldLine = FALSE;
        p->crLine.type = TF_CT_COLORREF;
        p->crLine.cr = RGB(0, 103, 206);
        p->bAttr = TF_ATTR_INPUT;
        return S_OK;
    }
    STDMETHODIMP SetAttributeInfo(const TF_DISPLAYATTRIBUTE*) override { return E_NOTIMPL; }
    STDMETHODIMP Reset() override { return S_OK; }
private:
    LONG ref_ = 1;
};

class DisplayAttributeEnumerator final : public IEnumTfDisplayAttributeInfo {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IEnumTfDisplayAttributeInfo)) {
            *ppv = static_cast<IEnumTfDisplayAttributeInfo*>(this);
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
    STDMETHODIMP Clone(IEnumTfDisplayAttributeInfo** ppEnum) override {
        if (!ppEnum) return E_POINTER;
        DisplayAttributeEnumerator* e = new (std::nothrow) DisplayAttributeEnumerator();
        if (!e) return E_OUTOFMEMORY;
        e->index_ = index_;
        *ppEnum = e;
        return S_OK;
    }
    STDMETHODIMP Next(ULONG ulCount, ITfDisplayAttributeInfo** rgInfo, ULONG* pcFetched) override {
        if (pcFetched) *pcFetched = 0;
        if (!rgInfo && ulCount > 0) return E_INVALIDARG;
        if (ulCount == 0) return S_OK;
        if (index_ >= 1) return S_FALSE;
        rgInfo[0] = new (std::nothrow) DisplayAttributeInfo();
        if (!rgInfo[0]) return E_OUTOFMEMORY;
        index_ = 1;
        if (pcFetched) *pcFetched = 1;
        return (ulCount == 1) ? S_OK : S_FALSE;
    }
    STDMETHODIMP Reset() override { index_ = 0; return S_OK; }
    STDMETHODIMP Skip(ULONG count) override {
        index_ = (std::min)(1UL, index_ + count);
        return S_OK;
    }
private:
    LONG ref_ = 1;
    ULONG index_ = 0;
};

// ---------------------------------------------------------------------------
// One-shot edit session that runs a closure inside a read/write edit cookie.
// ---------------------------------------------------------------------------
class EditSession final : public ITfEditSession {
public:
    EditSession(TextService* svc, ITfContext* ctx, std::function<void(TfEditCookie)> fn)
        : svc_(svc), ctx_(ctx), fn_(std::move(fn)) {
        if (svc_) svc_->AddRef();
        if (ctx_) ctx_->AddRef();
    }
    ~EditSession() {
        if (ctx_) ctx_->Release();
        if (svc_) svc_->Release();
    }
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
            *ppv = static_cast<ITfEditSession*>(this);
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
    STDMETHODIMP DoEditSession(TfEditCookie ec) override {
        if (fn_) fn_(ec);
        return S_OK;
    }
private:
    LONG ref_ = 1;
    TextService* svc_;
    ITfContext* ctx_;
    std::function<void(TfEditCookie)> fn_;
};

} // namespace

// ---------------------------------------------------------------------------
// Construction / IUnknown
// ---------------------------------------------------------------------------
TextService::TextService() {
    window_ = std::make_unique<CandidateWindow>();
    suggestionWindow_ = std::make_unique<SuggestionWindow>();
    modeBadge_ = std::make_unique<ModeBadgeWindow>();
}

TextService::~TextService() {
    if (composition_) {
        composition_->Release();
        composition_ = nullptr;
    }
    if (compContext_) {
        compContext_->Release();
        compContext_ = nullptr;
    }
    if (window_) window_->Destroy();
    if (suggestionWindow_) suggestionWindow_->Destroy();
    if (modeBadge_) modeBadge_->Destroy();
}

LRESULT CALLBACK TextService::MsgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    TextService* self = reinterpret_cast<TextService*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const CREATESTRUCTW* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<TextService*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return TRUE;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_TIMER && wParam == kIdleTimerId) {
        self->OnIdleTimer();
        return 0;
    }
    if (msg == WM_TIMER && wParam == kShiftPollTimerId) {
        self->OnShiftPoll();
        return 0;
    }
    if (msg == WM_TIMER && wParam == kModeBadgeTimerId) {
        self->HideModeBadge();
        return 0;
    }
    if (msg == kShowModeBadgeMsg) {
        self->ShowModeBadge();
        return 0;
    }
    if (msg == kSuggestionResultMsg) {
        self->OnSuggestionMailbox();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool TextService::RegisterMessageWindowClass(HINSTANCE hInst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &TextService::MsgWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"TsfIMEServiceWindow";
    ATOM a = RegisterClassExW(&wc);
    return a != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

void TextService::DebugLog(const wchar_t* fmt, ...) {
    if (!debugLog_ || logPath_.empty()) return;
    wchar_t buf[1024] = { 0 };
    va_list args;
    va_start(args, fmt);
    _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, fmt, args);
    va_end(args);
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    wchar_t line[1200] = { 0 };
    swprintf_s(line, L"%02d:%02d:%02d.%03d %s\r\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
    const std::string u = WideToUtf8(line);
    FILE* f = nullptr;
    _wfopen_s(&f, logPath_.c_str(), L"ab");
    if (f) {
        fwrite(u.data(), 1, u.size(), f);
        fclose(f);
    }
}

void TextService::OnShiftPoll() {
    if (!shiftDown_) return;
    const bool down = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    if (down) return;
    CompleteShiftTap();
}

void TextService::CompleteShiftTap() {
    if (msgWnd_) KillTimer(msgWnd_, kShiftPollTimerId);
    const bool used = shiftUsed_;
    shiftDown_ = false;
    shiftUsed_ = false;
    DebugLog(L"Shift released used=%d composing=%d", used ? 1 : 0, composition_ ? 1 : 0);
    if (!used && !composition_) {
        chineseMode_ = !chineseMode_;
        HideSuggestion();
        ++requestSeq_;
        DebugLog(L"ShiftTap toggle chinese=%d", chineseMode_ ? 1 : 0);
        // Never create/show a window inside a TSF key callback: WinUI apps (Windows 11 Notepad) hang
        // when a text service shows a topmost window synchronously from OnKeyUp/OnSetFocus. Defer it.
        if (msgWnd_) PostMessageW(msgWnd_, kShowModeBadgeMsg, 0, 0);
    }
}

RECT TextService::ModeBadgeCaret() const {
    if (composition_ && hasCaretRect_) return caretRect_;
    HWND focus = GetFocus();
    if (focus) {
        POINT pt = {};
        if (GetCaretPos(&pt)) {
            ClientToScreen(focus, &pt);
            RECT r = { pt.x, pt.y, pt.x, pt.y };
            return r;
        }
    }
    if (hasCaretRect_) return caretRect_;
    POINT cur = {};
    GetCursorPos(&cur);
    RECT r = { cur.x, cur.y, cur.x, cur.y };
    return r;
}

void TextService::ShowModeBadge() {
    if (!msgWnd_ || composition_) return;
    HWND owner = GetFocus();
    if (!owner) owner = GetForegroundWindow();
    if (!modeBadge_) modeBadge_ = std::make_unique<ModeBadgeWindow>();
    if (!modeBadge_->EnsureCreated(owner)) return;
    modeBadge_->SetFontPt(ai_.uiFontPt);
    modeBadge_->Show(ModeBadgeCaret(), chineseMode_);
    KillTimer(msgWnd_, kModeBadgeTimerId);
    SetTimer(msgWnd_, kModeBadgeTimerId, kModeBadgeMs, nullptr);
    DebugLog(L"ModeBadge chinese=%d", chineseMode_ ? 1 : 0);
}

void TextService::HideModeBadge() {
    if (msgWnd_) KillTimer(msgWnd_, kModeBadgeTimerId);
    if (modeBadge_) modeBadge_->Hide();
}

HRESULT TextService::CreateInstance(IUnknown* outer, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    TextService* svc = new (std::nothrow) TextService();
    if (!svc) return E_OUTOFMEMORY;
    HRESULT hr = svc->QueryInterface(riid, ppv);
    svc->Release();
    return hr;
}

STDAPI TextService::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfTextInputProcessor)) {
        *ppv = static_cast<ITfTextInputProcessor*>(this);
    } else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink)) {
        *ppv = static_cast<ITfThreadMgrEventSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfTextEditSink)) {
        *ppv = static_cast<ITfTextEditSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfKeyEventSink)) {
        *ppv = static_cast<ITfKeyEventSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfCompositionSink)) {
        *ppv = static_cast<ITfCompositionSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfDisplayAttributeProvider)) {
        *ppv = static_cast<ITfDisplayAttributeProvider*>(this);
    } else if (IsEqualIID(riid, IID_ITfThreadFocusSink)) {
        *ppv = static_cast<ITfThreadFocusSink*>(this);
    }
    if (*ppv) {
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDAPI_(ULONG) TextService::AddRef() {
    return (ULONG)InterlockedIncrement(&refCount_);
}

STDAPI_(ULONG) TextService::Release() {
    LONG c = InterlockedDecrement(&refCount_);
    if (c == 0) delete this;
    return (ULONG)c;
}

// ---------------------------------------------------------------------------
// ITfTextInputProcessor
// ---------------------------------------------------------------------------
STDAPI TextService::Activate(ITfThreadMgr* pThreadMgr, TfClientId tfClientId) {
    if (!pThreadMgr) return E_INVALIDARG;
    if (tm_) return E_FAIL;
    tm_ = pThreadMgr;
    tm_->AddRef();
    clientId_ = tfClientId;

    {
        wchar_t dllPath[MAX_PATH] = { 0 };
        const DWORD plen = GetModuleFileNameW(g_hInst, dllPath, MAX_PATH);
        std::wstring dllDir(dllPath, plen);
        const size_t slash = dllDir.find_last_of(L"\\/");
        dllDir = (slash == std::wstring::npos) ? std::wstring() : dllDir.substr(0, slash + 1);
        logPath_ = dllDir + L"tsfime_debug.log";
        // The shell keeps no dictionary/AI state: config, candidates and continuation all come
        // from tsfime-engine.exe over the named pipe (started lazily if it is not running).
        EngineClient::Get().SetDir(dllDir);
        ReloadConfig();
        DebugLog(L"Activate clientId=%u engineDir=%s", (unsigned)tfClientId, dllDir.c_str());
        if (!msgWnd_) {
            msgWnd_ = CreateWindowExW(0, L"TsfIMEServiceWindow", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, g_hInst, this);
        }
    }

    ITfSource* source = nullptr;
    if (SUCCEEDED(tm_->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&source))) && source) {
        if (FAILED(source->AdviseSink(IID_ITfThreadMgrEventSink,
                static_cast<ITfThreadMgrEventSink*>(this), &threadMgrCookie_))) {
            threadMgrCookie_ = TF_INVALID_COOKIE;
            source->Release();
            Deactivate();
            return E_FAIL;
        }
        if (FAILED(source->AdviseSink(IID_ITfThreadFocusSink,
                static_cast<ITfThreadFocusSink*>(this), &threadFocusCookie_))) {
            threadFocusCookie_ = TF_INVALID_COOKIE;
        }
        source->Release();
    }

    ITfKeystrokeMgr* ksm = nullptr;
    if (SUCCEEDED(tm_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&ksm))) && ksm) {
        const HRESULT hr = ksm->AdviseKeyEventSink(clientId_, static_cast<ITfKeyEventSink*>(this), TRUE);
        ksm->Release();
        if (FAILED(hr)) {
            Deactivate();
            return E_FAIL;
        }
    } else {
        Deactivate();
        return E_FAIL;
    }

    ITfCategoryMgr* cm = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
            IID_ITfCategoryMgr, reinterpret_cast<void**>(&cm))) && cm) {
        cm->RegisterGUID(g_guidDisplayAttrInput, &attrAtom_);
        cm->Release();
    }

    ITfDocumentMgr* focusDoc = nullptr;
    if (SUCCEEDED(tm_->GetFocus(&focusDoc)) && focusDoc) {
        InitTextEditSink(focusDoc);
        focusDoc->Release();
    }
    return S_OK;
}

STDAPI TextService::Deactivate() {
    ++compositionEpoch_; // also invalidate any queued closures when there is no composition_ yet
    if (composition_) {
        TerminateCompositionAsync(compContext_);
    }

    UninitTextEditSink();

    ++requestSeq_;
    if (msgWnd_) {
        KillTimer(msgWnd_, kIdleTimerId);
        DestroyWindow(msgWnd_);
        msgWnd_ = nullptr;
    }
    HideSuggestion();
    if (suggestionWindow_) suggestionWindow_->Destroy();
    HideModeBadge();
    if (modeBadge_) modeBadge_->Destroy();
    ResetLocalState();

    if (tm_) {
        ITfSource* source = nullptr;
        if (SUCCEEDED(tm_->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&source))) && source) {
            if (threadMgrCookie_ != TF_INVALID_COOKIE) source->UnadviseSink(threadMgrCookie_);
            if (threadFocusCookie_ != TF_INVALID_COOKIE) source->UnadviseSink(threadFocusCookie_);
            source->Release();
        }
        if (clientId_ != TF_CLIENTID_NULL) {
            ITfKeystrokeMgr* ksm = nullptr;
            if (SUCCEEDED(tm_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&ksm))) && ksm) {
                ksm->UnadviseKeyEventSink(clientId_);
                ksm->Release();
            }
        }
        tm_->Release();
        tm_ = nullptr;
    }
    threadMgrCookie_ = TF_INVALID_COOKIE;
    threadFocusCookie_ = TF_INVALID_COOKIE;
    clientId_ = TF_CLIENTID_NULL;
    if (window_) window_->Destroy();
    return S_OK;
}

// ---------------------------------------------------------------------------
// ITfThreadMgrEventSink
// ---------------------------------------------------------------------------
STDAPI TextService::OnInitDocumentMgr(ITfDocumentMgr*) { return S_OK; }
STDAPI TextService::OnUninitDocumentMgr(ITfDocumentMgr*) { return S_OK; }
STDAPI TextService::OnPushContext(ITfContext*) { return S_OK; }
STDAPI TextService::OnPopContext(ITfContext*) { return S_OK; }

STDAPI TextService::OnSetFocus(ITfDocumentMgr* pDocMgrFocus, ITfDocumentMgr*) {
    ++requestSeq_;
    HideSuggestion();
    BufferClear();
    if (msgWnd_) KillTimer(msgWnd_, kShiftPollTimerId);
    shiftDown_ = false;
    shiftUsed_ = false;
    InitTextEditSink(pDocMgrFocus);
    if (composition_) {
        // Compare the top contexts, not just their document managers: switching between contexts
        // in the same document also invalidates the old composition's edit cookie.
        ITfContext* top = nullptr;
        bool same = false;
        if (pDocMgrFocus && SUCCEEDED(pDocMgrFocus->GetTop(&top)) && top) {
            same = (top == compContext_);
            top->Release();
        }
        if (!same) {
            // Focus moved to another context: cancel the old composition asynchronously.
            TerminateCompositionAsync(compContext_);
        }
    } else {
        // No live composition: invalidate an async Start that was queued for the previous context.
        ++compositionEpoch_;
    }
    return S_OK;
}

// ---------------------------------------------------------------------------
// ITfTextEditSink
// ---------------------------------------------------------------------------
STDAPI TextService::OnEndEdit(ITfContext* pContext, TfEditCookie ecReadOnly, ITfEditRecord* pEditRecord) {
    if (!pContext || !pEditRecord) return S_OK;
    if (composition_ && pContext == compContext_) {
        BOOL selChanged = FALSE;
        if (SUCCEEDED(pEditRecord->GetSelectionStatus(&selChanged)) && selChanged) {
            TF_SELECTION sel = {};
            ULONG fetched = 0;
            if (SUCCEEDED(pContext->GetSelection(ecReadOnly, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) && fetched == 1) {
                ITfRange* compRange = nullptr;
                bool covered = true;
                if (SUCCEEDED(composition_->GetRange(&compRange)) && compRange) {
                    LONG r1 = 0, r2 = 0;
                    covered = SUCCEEDED(compRange->CompareStart(ecReadOnly, sel.range, TF_ANCHOR_START, &r1)) && r1 <= 0 &&
                              SUCCEEDED(compRange->CompareEnd(ecReadOnly, sel.range, TF_ANCHOR_END, &r2)) && r2 >= 0;
                    compRange->Release();
                }
                sel.range->Release();
                if (!covered) {
                    // The caret jumped outside the composition: cancel it.
                    TerminateCompositionAsync(pContext);
                }
            }
        }
        return S_OK;
    }
    if (!composition_) {
        if (pContext != editSinkContext_) return S_OK;
        // Re-read config.ini on every edit so toggling AI on/off or changing model/font applies immediately.
        ReloadConfig();
        DebugLog(L"OnEndEdit(no comp) aiEnabled=%d", ai_.enabled ? 1 : 0);
        // Any completed edit invalidates pending / displayed AI suggestions; restart the idle timer.
        ++requestSeq_;
        HideSuggestion();
        if (ai_.enabled) ScheduleSuggestion();
    }
    return S_OK;
}

void TextService::InitTextEditSink(ITfDocumentMgr* pDocMgr) {
    UninitTextEditSink();
    if (!pDocMgr) { DebugLog(L"InitTextEditSink: null doc"); return; }
    ITfContext* ctx = nullptr;
    if (FAILED(pDocMgr->GetTop(&ctx)) || !ctx) { DebugLog(L"InitTextEditSink: no top ctx"); return; }
    ITfSource* source = nullptr;
    if (SUCCEEDED(ctx->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&source))) && source) {
        DWORD cookie = TF_INVALID_COOKIE;
        if (SUCCEEDED(source->AdviseSink(IID_ITfTextEditSink, static_cast<ITfTextEditSink*>(this), &cookie))) {
            editSinkContext_ = ctx;
            editSinkCookie_ = cookie;
            ctx = nullptr;
            DebugLog(L"InitTextEditSink ok");
        } else {
            DebugLog(L"InitTextEditSink advise failed");
        }
        source->Release();
    } else {
        DebugLog(L"InitTextEditSink no source");
    }
    if (ctx) ctx->Release();
}

void TextService::UninitTextEditSink() {
    if (editSinkCookie_ != TF_INVALID_COOKIE && editSinkContext_) {
        ITfSource* source = nullptr;
        if (SUCCEEDED(editSinkContext_->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&source))) && source) {
            source->UnadviseSink(editSinkCookie_);
            source->Release();
        }
    }
    editSinkCookie_ = TF_INVALID_COOKIE;
    if (editSinkContext_) {
        editSinkContext_->Release();
        editSinkContext_ = nullptr;
    }
}

// Ends the current composition asynchronously: clears the preedit text and releases
// the service's references. Local state is cleared immediately so new keystrokes
// are not mixed into the dying composition.
void TextService::TerminateCompositionAsync(ITfContext* ctx) {
    ITfComposition* comp = composition_;
    ITfContext* c = compContext_;
    composition_ = nullptr;
    compContext_ = nullptr;
    ++compositionEpoch_; // stale queued closures for this composition must not run
    ResetLocalState();
    if (!comp) {
        if (c) c->Release();
        return;
    }
    // Own the composition with a shared_ptr: if the host refuses the edit session (or discards it
    // without DoEditSession), the captured lambda is destroyed and the reference is still released.
    std::shared_ptr<ITfComposition> compOwn(comp, [](ITfComposition* p) { if (p) p->Release(); });
    if (!c) {
        c = ctx;
        if (c) c->AddRef();
    }
    if (!c) return;
    auto* es = new EditSession(this, c, [this, c, compOwn](TfEditCookie ec) {
        ITfRange* range = nullptr;
        if (SUCCEEDED(compOwn->GetRange(&range)) && range) {
            ClearAttribute(ec, c, range);
            range->SetText(ec, 0, L"", 0);
            range->Release();
        }
        compOwn->EndComposition(ec);
    });
    HRESULT hrSession = S_OK;
    const HRESULT hr = c->RequestEditSession(clientId_, es, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
    if (FAILED(hr) || FAILED(hrSession)) DebugLog(L"TerminateComposition session hr=0x%08X session=0x%08X", (unsigned)hr, (unsigned)hrSession);
    es->Release();
    c->Release();
}
// ---------------------------------------------------------------------------
// ITfKeyEventSink// ---------------------------------------------------------------------------
// ITfKeyEventSink
// ---------------------------------------------------------------------------
STDAPI TextService::OnSetFocus(BOOL fForeground) {
    // No window creation here: this runs inside TSF focus handling and used to hang Windows 11 Notepad.
    (void)fForeground;
    return S_OK;
}

bool TextService::IsKeyboardDisabled() const {
    if (!tm_) return true;
    ITfDocumentMgr* pdm = nullptr;
    if (FAILED(tm_->GetFocus(&pdm)) || !pdm) return true;
    ITfContext* ctx = nullptr;
    const HRESULT hr = pdm->GetTop(&ctx);
    pdm->Release();
    if (FAILED(hr) || !ctx) return true;
    ctx->Release();

    bool disabled = false;
    ITfCompartmentMgr* cm = nullptr;
    if (SUCCEEDED(tm_->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void**>(&cm))) && cm) {
        auto readBool = [cm](REFGUID guid, bool& out) {
            ITfCompartment* c = nullptr;
            if (SUCCEEDED(cm->GetCompartment(guid, &c)) && c) {
                VARIANT v;
                VariantInit(&v);
                if (SUCCEEDED(c->GetValue(&v)) && v.vt == VT_I4) out = (v.lVal != 0);
                VariantClear(&v);
                c->Release();
            }
        };
        bool d = false, e = false;
        readBool(GUID_COMPARTMENT_KEYBOARD_DISABLED, d);
        readBool(GUID_COMPARTMENT_EMPTYCONTEXT, e);
        cm->Release();
        disabled = d || e;
    }
    return disabled;
}

bool TextService::MapPunctuation(UINT vk, bool shift, std::wstring& out) {
    if (shift) {
        switch (vk) {
        case '1': out = L"！"; return true;
        case '6': out = L"……"; return true;
        case '9': out = L"（"; return true;
        case '0': out = L"）"; return true;
        case VK_OEM_COMMA: out = L"《"; return true;
        case VK_OEM_PERIOD: out = L"》"; return true;
        case VK_OEM_1: out = L"："; return true;
        case VK_OEM_2: out = L"？"; return true;
        default: return false;
        }
    }
    switch (vk) {
    case VK_OEM_COMMA: out = L"，"; return true;
    case VK_OEM_PERIOD: out = L"。"; return true;
    case VK_OEM_1: out = L"；"; return true;
    case VK_OEM_2: out = L"、"; return true;
    case VK_OEM_3: out = L"·"; return true;
    case VK_OEM_4: out = L"【"; return true;
    case VK_OEM_5: out = L"、"; return true;
    case VK_OEM_6: out = L"】"; return true;
    case VK_OEM_7: out = L"’"; return true;
    default: return false;
    }
}

TextService::Decision TextService::Decide(UINT vk) const {
    Decision d;
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool win = ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
    if (ctrl && !alt && !win && vk == VK_SPACE && !IsComposing()) {
        d.action = Action::ToggleMode;
        return d;
    }
    if (ctrl || alt || win) return d;

    // Shift: track taps (press+release without another key) to toggle Chinese/English.
    if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) {
        if (!IsComposing()) {
            d.action = Action::ShiftModifier;
            return d;
        }
        return d; // composing: let Shift pass through
    }
    // Always let the Caps Lock key itself through (system toggles the state; works while composing too).
    if (vk == VK_CAPITAL) return d;

    // F8 requests AI proofreading of the recent text (not while composing). Must be checked before
    // the !IsComposing early-return below. Tab then replaces the tail; nothing auto-applies.
    if (vk == VK_F8 && !IsComposing() && ai_.enabled && chineseMode_) {
        d.action = Action::Proofread;
        return d;
    }

    wchar_t letter = 0;
    if (vk >= 'A' && vk <= 'Z') letter = (wchar_t)(L'a' + (vk - 'A'));

    if (!IsComposing()) {
        if (suggestionVisible_ && vk == VK_TAB) {
            d.action = Action::AcceptSuggestion;
            return d;
        }
        if (!chineseMode_) return d; // English mode: pass keys through untouched
        // Caps Lock on: letters are Latin text, not pinyin. Pass them through so the app produces
        // uppercase (Shift+Caps -> lowercase). Without this, Caps Lock appeared to be broken.
        if (letter && caps) return d;
        if (letter && !shift) {
            d.action = Action::StartLetter;
            d.ch = letter;
            return d;
        }
        // In Chinese mode, punctuation keys should stay Chinese even after the previous word was
        // committed. Shift+number/OEM keys give the common full-width alternatives.
        if (!letter) {
            std::wstring punct;
            if (MapPunctuation(vk, shift, punct)) {
                d.action = Action::Punct;
                d.punct = punct;
                return d;
            }
        }
        return d;
    }

    if (letter) { d.action = Action::AppendLetter; d.ch = letter; return d; }
    if (vk == VK_BACK) { d.action = Action::Backspace; return d; }
    if (vk == VK_SPACE || vk == VK_TAB) { d.action = Action::Commit; return d; }
    if (vk == VK_RETURN) { d.action = Action::CommitRaw; return d; }
    if (vk == VK_ESCAPE) { d.action = Action::Cancel; return d; }

    if (vk >= '1' && vk <= '9') {
        if (shift) {
            std::wstring p;
            if (MapPunctuation(vk, true, p)) { d.action = Action::Punct; d.punct = p; return d; }
            d.action = Action::Swallow;
            return d;
        }
        d.action = Action::SelectDigit;
        d.digit = (int)(vk - '1');
        return d;
    }
    if (vk >= VK_NUMPAD1 && vk <= VK_NUMPAD9) {
        d.action = Action::SelectDigit;
        d.digit = (int)(vk - VK_NUMPAD1);
        return d;
    }
    if (vk == VK_LEFT || vk == VK_UP) { d.action = Action::Prev; return d; }
    if (vk == VK_RIGHT || vk == VK_DOWN) { d.action = Action::Next; return d; }
    if (vk == VK_PRIOR || vk == VK_OEM_MINUS) { d.action = Action::PageUp; return d; }
    if (vk == VK_NEXT || vk == VK_OEM_PLUS) { d.action = Action::PageDown; return d; }

    {
        std::wstring punct;
        if (MapPunctuation(vk, shift, punct)) {
            d.action = Action::Punct;
            d.punct = punct;
            return d;
        }
    }
    if (vk >= VK_F1 && vk <= VK_F24) return d; // let function keys through
    d.action = Action::Swallow;
    return d;
}

STDAPI TextService::OnTestKeyDown(ITfContext* pContext, WPARAM wParam, LPARAM, BOOL* pIsEaten) {
    if (!pIsEaten) return E_INVALIDARG;
    *pIsEaten = FALSE;
    if (!tm_ || !pContext || IsKeyboardDisabled()) return S_OK;
    const Decision d = Decide((UINT)wParam);
    if (shiftDown_ && d.action != Action::ShiftModifier) {
        shiftDown_ = false;
        shiftUsed_ = true;
        if (msgWnd_) KillTimer(msgWnd_, kShiftPollTimerId);
    }
    if (suggestionVisible_ && d.action != Action::AcceptSuggestion) HideSuggestion();
    if (d.action == Action::Pass && !IsComposing() && !((GetKeyState(VK_CONTROL) | GetKeyState(VK_MENU) | GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000)) {
        TrackPassedKey((UINT)wParam);
    }
    *pIsEaten = (d.action != Action::Pass) ? TRUE : FALSE;
    return S_OK;
}

STDAPI TextService::OnKeyDown(ITfContext* pContext, WPARAM wParam, LPARAM, BOOL* pIsEaten) {
    if (!pIsEaten) return E_INVALIDARG;
    *pIsEaten = FALSE;
    if (!tm_ || !pContext || IsKeyboardDisabled()) return S_OK;
    const Decision d = Decide((UINT)wParam);
    if (d.action == Action::Pass) return S_OK;
    *pIsEaten = TRUE;
    if (d.action == Action::ShiftModifier) {
        if (!shiftDown_) {
            shiftDown_ = true;
            shiftUsed_ = false;
            if (msgWnd_) SetTimer(msgWnd_, kShiftPollTimerId, 20, nullptr);
            DebugLog(L"ShiftKey down (polling for release)");
        }
        return S_OK;
    }
    DebugLog(L"KeyDown vk=0x%02X action=%d composing=%d chinese=%d", (unsigned)wParam, (int)d.action, composition_ ? 1 : 0, chineseMode_ ? 1 : 0);
    Execute(pContext, d);
    return S_OK;
}

STDAPI TextService::OnTestKeyUp(ITfContext*, WPARAM wParam, LPARAM, BOOL* pIsEaten) {
    if (!pIsEaten) return E_INVALIDARG;
    *pIsEaten = FALSE;
    const UINT vk = (UINT)wParam;
    if (shiftDown_ && (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT)) *pIsEaten = TRUE;
    return S_OK;
}

STDAPI TextService::OnKeyUp(ITfContext*, WPARAM wParam, LPARAM, BOOL* pIsEaten) {
    if (!pIsEaten) return E_INVALIDARG;
    *pIsEaten = FALSE;
    const UINT vk = (UINT)wParam;
    if (shiftDown_ && (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT)) {
        *pIsEaten = TRUE;
        DebugLog(L"ShiftKey up (from TSF)");
        CompleteShiftTap();
        return S_OK;
    }
    return S_OK;
}

STDAPI TextService::OnPreservedKey(ITfContext*, REFGUID, BOOL* pIsEaten) {
    if (pIsEaten) *pIsEaten = FALSE;
    return S_OK;
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------
void TextService::Execute(ITfContext* ctx, const Decision& d) {
    switch (d.action) {
    case Action::ToggleMode:
        chineseMode_ = !chineseMode_;
        HideSuggestion();
        ++requestSeq_;
        DebugLog(L"ToggleMode chinese=%d", chineseMode_ ? 1 : 0);
        break;
    case Action::AcceptSuggestion:
        AcceptSuggestion(ctx);
        break;
    case Action::Proofread:
        RequestCorrection(ctx);
        break;
    case Action::StartLetter:
        HideSuggestion();
        ++requestSeq_;
        StartCompositionRequest(ctx, std::wstring(1, d.ch));
        break;
    case Action::AppendLetter:
        if (!composition_) break;
        if (input_.size() >= kMaxCompositionLetters) break;
        input_.push_back(d.ch);
        sel_ = 0;
        page_ = 0;
        RecomputeCandidates();
        UpdatePreeditRequest(ctx);
        break;
    case Action::Backspace:
        if (!composition_ || input_.empty()) break;
        input_.pop_back();
        if (input_.empty()) {
            CancelRequest(ctx);
        } else {
            sel_ = 0;
            page_ = 0;
            RecomputeCandidates();
            UpdatePreeditRequest(ctx);
        }
        break;
    case Action::CommitRaw:
        if (!composition_) break;
        CommitFinalRequest(ctx, input_);
        break;
    case Action::Commit:
        CommitRequest(ctx, sel_);
        break;
    case Action::Cancel:
        CancelRequest(ctx);
        break;
    case Action::SelectDigit: {
        const int idx = page_ * kPageSize + d.digit;
        if (idx >= 0 && idx < (int)candidates_.size()) CommitRequest(ctx, idx);
        break;
    }
    case Action::Prev:
        MoveSelection(-1);
        break;
    case Action::Next:
        MoveSelection(1);
        break;
    case Action::PageUp:
        ChangePage(-1);
        break;
    case Action::PageDown:
        ChangePage(1);
        break;
    case Action::Punct: {
        std::wstring base;
        if (candidates_.empty()) {
            base = input_;
        } else {
            const int idx = (std::min)(sel_, (int)candidates_.size() - 1);
            base = candidates_[(size_t)idx].word;
        }
        CommitFinalRequest(ctx, base + d.punct);
        break;
    }
    default:
        break;
    }
}

// All edit-session helpers below run with a write cookie.
void TextService::ApplyAttribute(TfEditCookie ec, ITfContext* ctx, ITfRange* range) const {
    if (!range || attrAtom_ == 0) return;
    ITfProperty* prop = nullptr;
    if (SUCCEEDED(ctx->GetProperty(GUID_PROP_ATTRIBUTE, &prop)) && prop) {
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_I4;
        v.lVal = (LONG)attrAtom_;
        prop->SetValue(ec, range, &v);
        prop->Release();
    }
}

void TextService::ClearAttribute(TfEditCookie ec, ITfContext* ctx, ITfRange* range) const {
    if (!range) return;
    ITfProperty* prop = nullptr;
    if (SUCCEEDED(ctx->GetProperty(GUID_PROP_ATTRIBUTE, &prop)) && prop) {
        prop->Clear(ec, range);
        prop->Release();
    }
}

void TextService::MoveSelectionToEnd(TfEditCookie ec, ITfContext* ctx, ITfRange* range) const {
    if (!range) return;
    ITfRange* sel = nullptr;
    if (SUCCEEDED(range->Clone(&sel)) && sel) {
        sel->Collapse(ec, TF_ANCHOR_END);
        TF_SELECTION ts = {};
        ts.range = sel;
        ts.style.ase = TF_AE_NONE;
        ts.style.fInterimChar = FALSE;
        ctx->SetSelection(ec, 1, &ts);
        sel->Release();
    }
}

void TextService::UpdateCaretRect(TfEditCookie ec, ITfContext* ctx, ITfRange* range) {
    if (!range) return;
    ITfContextView* view = nullptr;
    if (SUCCEEDED(ctx->GetActiveView(&view)) && view) {
        RECT rc = { 0, 0, 0, 0 };
        BOOL clipped = FALSE;
        if (SUCCEEDED(view->GetTextExt(ec, range, &rc, &clipped))) {
            caretRect_ = rc;
            hasCaretRect_ = true;
        }
        view->Release();
    }
}

void TextService::SetPreeditInSession(TfEditCookie ec, ITfContext* ctx) {
    if (!composition_) return;
    ITfRange* range = nullptr;
    if (FAILED(composition_->GetRange(&range)) || !range) return;
    range->SetText(ec, 0, input_.c_str(), (LONG)input_.size());
    ApplyAttribute(ec, ctx, range);
    MoveSelectionToEnd(ec, ctx, range);
    UpdateCaretRect(ec, ctx, range);
    range->Release();
}

// Runs fn inside a read/write edit session. Sync is attempted first (deterministic,
// keeps rapid typing ordered); if the host refuses a synchronous session we fall back
// to TF_ES_ASYNCDONTCARE (the flag the TSF sample and Weasel use). Sessions are
// self-contained: all state / window updates happen inside the session, never in
// code that runs after RequestEditSession returns.
void TextService::RequestEdit(ITfContext* ctx, std::function<void(TfEditCookie)> fn) {
    if (!ctx || !fn) return;
    HRESULT hrSession = S_OK;
    auto* es = new EditSession(this, ctx, fn);
    const HRESULT hr = ctx->RequestEditSession(clientId_, es, TF_ES_SYNC | TF_ES_READWRITE, &hrSession);
    es->Release();
    if (SUCCEEDED(hr) && SUCCEEDED(hrSession)) return;
    DebugLog(L"sync edit refused hr=0x%08X session=0x%08X -> async", (unsigned)hr, (unsigned)hrSession);
    hrSession = S_OK;
    auto* es2 = new EditSession(this, ctx, std::move(fn));
    const HRESULT hr2 = ctx->RequestEditSession(clientId_, es2, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
    es2->Release();
    DebugLog(L"async edit hr=0x%08X session=0x%08X", (unsigned)hr2, (unsigned)hrSession);
}

// Creates a composition at the current selection, makes it ours and writes the
// preedit text from input_. Must be called inside a write edit session. Returns
// true when composition_ is now active.
bool TextService::StartCompositionAtSelection(TfEditCookie ec, ITfContext* ctx) {
    ITfInsertAtSelection* ias = nullptr;
    ITfRange* insertRange = nullptr;
    ITfContextComposition* cc = nullptr;
    ITfComposition* comp = nullptr;
    bool ok = false;
    if (SUCCEEDED(ctx->QueryInterface(IID_ITfInsertAtSelection, reinterpret_cast<void**>(&ias))) && ias) {
        if (SUCCEEDED(ias->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &insertRange)) && insertRange) {
            if (SUCCEEDED(ctx->QueryInterface(IID_ITfContextComposition, reinterpret_cast<void**>(&cc))) && cc) {
                if (SUCCEEDED(cc->StartComposition(ec, insertRange, static_cast<ITfCompositionSink*>(this), &comp)) && comp) {
                    composition_ = comp;
                    compContext_ = ctx;
                    compContext_->AddRef();
                    SetPreeditInSession(ec, ctx);
                    ok = true;
                }
                cc->Release();
            }
            insertRange->Release();
        }
        ias->Release();
    }
    return ok;
}

void TextService::StartCompositionRequest(ITfContext* ctx, const std::wstring& first) {
    HideSuggestion();
    HideModeBadge();
    ++requestSeq_;
    const uint64_t epoch = ++compositionEpoch_;
    input_ = first;
    sel_ = 0;
    page_ = 0;
    RecomputeCandidates();
    RequestEdit(ctx, [this, ctx, epoch](TfEditCookie ec) {
        if (epoch != compositionEpoch_ || composition_ || input_.empty()) return;
        const bool ok = StartCompositionAtSelection(ec, ctx);
        DebugLog(L"StartComposition ok=%d input=%s", ok ? 1 : 0, input_.c_str());
        if (!ok) {
            ResetLocalState();
            return;
        }
        RefreshWindow();
    });
}

void TextService::UpdatePreeditRequest(ITfContext* ctx) {
    const uint64_t epoch = compositionEpoch_;
    RequestEdit(ctx, [this, ctx, epoch](TfEditCookie ec) {
        if (epoch != compositionEpoch_ || !composition_ || ctx != compContext_) return;
        SetPreeditInSession(ec, ctx);
        RefreshWindow();
    });
}

void TextService::CommitRequest(ITfContext* ctx, int index) {
    if (!composition_) return;
    if (index < 0 || index >= (int)candidates_.size()) {
        CommitFinalRequest(ctx, input_);
        return;
    }
    const Candidate c = candidates_[(size_t)index];
    const std::wstring word = c.word;
    const int consume = (std::min)(c.consume, (int)input_.size());
    const std::wstring remainder = input_.substr((size_t)consume);
    // Learn what the user actually picked. Skip kind 1 (partial-prefix word), kind 3 (literal
    // English/raw letters) and kind 4 (typo-corrected candidates): learning the mistyped pinyin
    // would permanently pollute the user dictionary with the wrong spelling.
    const std::wstring learnPinyin = (c.kind == 1 || c.kind == 3 || c.kind == 4) ? std::wstring() : input_.substr(0, (size_t)consume);
    DebugLog(L"Commit idx=%d word=%s consume=%d remainder=%d", index, word.c_str(), consume, (int)remainder.size());
    const uint64_t epoch = ++compositionEpoch_;
    RequestEdit(ctx, [this, ctx, word, remainder, learnPinyin, epoch](TfEditCookie ec) {
        if (epoch != compositionEpoch_ || !composition_ || ctx != compContext_) return;
        ITfComposition* comp = composition_;
        ITfRange* range = nullptr;
        if (SUCCEEDED(comp->GetRange(&range)) && range) {
            range->SetText(ec, 0, word.c_str(), (LONG)word.size());
            ClearAttribute(ec, ctx, range);
            MoveSelectionToEnd(ec, ctx, range);
            range->Release();
        }
        comp->EndComposition(ec);
        comp->Release();
        composition_ = nullptr;
        if (compContext_) {
            compContext_->Release();
            compContext_ = nullptr;
        }
        BufferAppend(word);
        if (!learnPinyin.empty() && !EngineClient::Get().Learn(learnPinyin, word)) DebugLog(L"Engine learn failed pinyin=%s", learnPinyin.c_str());
        if (remainder.empty()) {
            ResetLocalState();
            return;
        }
        input_ = remainder;
        if (!StartCompositionAtSelection(ec, ctx)) {
            ResetLocalState();
            return;
        }
        sel_ = 0;
        page_ = 0;
        RecomputeCandidates();
        RefreshWindow();
    });
}

void TextService::CommitFinalRequest(ITfContext* ctx, const std::wstring& text) {
    if (!composition_) return;
    const uint64_t epoch = ++compositionEpoch_;
    RequestEdit(ctx, [this, ctx, text, epoch](TfEditCookie ec) {
        if (epoch != compositionEpoch_ || !composition_ || ctx != compContext_) return;
        ITfComposition* comp = composition_;
        ITfRange* range = nullptr;
        if (SUCCEEDED(comp->GetRange(&range)) && range) {
            range->SetText(ec, 0, text.c_str(), (LONG)text.size());
            ClearAttribute(ec, ctx, range);
            MoveSelectionToEnd(ec, ctx, range);
            range->Release();
        }
        comp->EndComposition(ec);
        comp->Release();
        composition_ = nullptr;
        if (compContext_) {
            compContext_->Release();
            compContext_ = nullptr;
        }
        BufferAppend(text);
        ResetLocalState();
    });
}

void TextService::CancelRequest(ITfContext* ctx) {
    if (!composition_) {
        ResetLocalState();
        return;
    }
    const uint64_t epoch = ++compositionEpoch_;
    RequestEdit(ctx, [this, ctx, epoch](TfEditCookie ec) {
        if (epoch != compositionEpoch_ || !composition_ || ctx != compContext_) return;
        ITfComposition* comp = composition_;
        ITfRange* range = nullptr;
        if (SUCCEEDED(comp->GetRange(&range)) && range) {
            ClearAttribute(ec, ctx, range);
            range->SetText(ec, 0, L"", 0);
            range->Release();
        }
        comp->EndComposition(ec);
        comp->Release();
        composition_ = nullptr;
        if (compContext_) {
            compContext_->Release();
            compContext_ = nullptr;
        }
        ResetLocalState();
    });
}

void TextService::RecomputeCandidates() {
    std::vector<Candidate> fresh;
    if (EngineClient::Get().Query(input_, 81, fresh)) {
        candidates_ = std::move(fresh);
    } else {
        candidates_.clear();
        DebugLog(L"Engine query failed input=%s", input_.c_str());
    }
    if (candidates_.empty()) {
        sel_ = 0;
        page_ = 0;
    } else if (sel_ >= (int)candidates_.size()) {
        sel_ = 0;
    }
}

void TextService::ResetLocalState() {
    input_.clear();
    candidates_.clear();
    sel_ = 0;
    page_ = 0;
    hasCaretRect_ = false;
    if (window_) window_->Hide();
}

void TextService::RefreshWindow() {
    if (!IsComposing()) {
        if (window_) window_->Hide();
        return;
    }
    const int total = (int)candidates_.size();
    if (total <= 0 || !hasCaretRect_) {
        if (window_) window_->Hide();
        return;
    }
    if (page_ < 0) page_ = 0;
    const int pages = (total + kPageSize - 1) / kPageSize;
    if (page_ >= pages) page_ = pages - 1;
    const int start = page_ * kPageSize;
    if (sel_ < start) sel_ = start;
    if (sel_ >= start + kPageSize || sel_ >= total) sel_ = total - 1;
    const int count = (std::min)(kPageSize, total - start);

    std::vector<std::wstring> items;
    items.reserve((size_t)count);
    for (int i = 0; i < count; ++i) items.push_back(candidates_[(size_t)(start + i)].word);

    HWND owner = nullptr;
    ITfContextView* view = nullptr;
    if (compContext_ && SUCCEEDED(compContext_->GetActiveView(&view)) && view) {
        view->GetWnd(&owner);
        view->Release();
    }
    if (!owner) owner = GetFocus();
    if (!window_) window_ = std::make_unique<CandidateWindow>();
    if (!window_->EnsureCreated(owner)) return;
    window_->Show(items, sel_ - start, caretRect_);
}

void TextService::MoveSelection(int delta) {
    if (candidates_.empty()) return;
    const int total = (int)candidates_.size();
    sel_ = (std::max)(0, (std::min)(total - 1, sel_ + delta));
    page_ = sel_ / kPageSize;
    RefreshWindow();
}

void TextService::ChangePage(int delta) {
    if (candidates_.empty()) return;
    const int total = (int)candidates_.size();
    const int pages = (total + kPageSize - 1) / kPageSize;
    page_ = (std::max)(0, (std::min)(pages - 1, page_ + delta));
    sel_ = page_ * kPageSize;
    RefreshWindow();
}

// ---------------------------------------------------------------------------
// ITfCompositionSink
// ---------------------------------------------------------------------------
STDAPI TextService::OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition* pComposition) {
    (void)ecWrite;
    DebugLog(L"OnCompositionTerminated match=%d input=%s", (pComposition == composition_) ? 1 : 0, input_.c_str());
    if (pComposition && pComposition == composition_) {
        ++compositionEpoch_;
        composition_->Release();
        composition_ = nullptr;
        if (compContext_) {
            compContext_->Release();
            compContext_ = nullptr;
        }
        ResetLocalState();
    }
    return S_OK;
}

// ---------------------------------------------------------------------------
// ITfDisplayAttributeProvider
// ---------------------------------------------------------------------------
STDAPI TextService::EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** ppEnum) {
    if (!ppEnum) return E_POINTER;
    *ppEnum = new (std::nothrow) DisplayAttributeEnumerator();
    return *ppEnum ? S_OK : E_OUTOFMEMORY;
}

STDAPI TextService::GetDisplayAttributeInfo(REFGUID guidInfo, ITfDisplayAttributeInfo** ppInfo) {
    if (!ppInfo) return E_POINTER;
    *ppInfo = nullptr;
    if (!IsEqualGUID(guidInfo, g_guidDisplayAttrInput)) return E_INVALIDARG;
    *ppInfo = new (std::nothrow) DisplayAttributeInfo();
    return *ppInfo ? S_OK : E_OUTOFMEMORY;
}

// ---------------------------------------------------------------------------
// AI continuation
// ---------------------------------------------------------------------------
void TextService::ScheduleSuggestion() {
    DebugLog(L"ScheduleSuggestion enabled=%d msgWnd=%d idle=%d", ai_.enabled ? 1 : 0, msgWnd_ ? 1 : 0, ai_.idleMs);
    if (!ai_.enabled || !msgWnd_) return;
    KillTimer(msgWnd_, kIdleTimerId);
    SetTimer(msgWnd_, kIdleTimerId, (UINT)ai_.idleMs, nullptr);
}

void TextService::ReloadConfig() {
    ShellConfig fresh;
    if (!EngineClient::Get().UiConfig(fresh)) {
        DebugLog(L"ReloadConfig: engine unavailable");
        return;
    }
    debugLog_ = fresh.debugLog;
    ai_ = fresh;
    // Always apply the configured size; the windows default to 12pt while ShellConfig defaults to
    // 16pt, so an unchanged value used to leave the first-created windows at 12pt until a change.
    if (window_) window_->SetFontPt(ai_.uiFontPt);
    if (suggestionWindow_) suggestionWindow_->SetFontPt(ai_.uiFontPt);
    if (modeBadge_) modeBadge_->SetFontPt(ai_.uiFontPt);
}

void TextService::OnIdleTimer() {
    if (msgWnd_) KillTimer(msgWnd_, kIdleTimerId);   // one-shot: re-armed by the next OnEndEdit
    ReloadConfig();
    DebugLog(L"OnIdleTimer enabled=%d tm=%d comp=%d sugVis=%d", ai_.enabled ? 1 : 0, tm_ ? 1 : 0, composition_ ? 1 : 0, suggestionVisible_ ? 1 : 0);
    if (!ai_.enabled || !tm_ || composition_ || suggestionVisible_) return;
    ITfDocumentMgr* pdm = nullptr;
    if (FAILED(tm_->GetFocus(&pdm)) || !pdm) { DebugLog(L"OnIdleTimer: no focus doc"); return; }
    ITfContext* ctx = nullptr;
    if (FAILED(pdm->GetTop(&ctx)) || !ctx) {
        pdm->Release();
        DebugLog(L"OnIdleTimer: no top ctx");
        return;
    }
    pdm->Release();
    std::wstring context;
    RECT caret = {};
    bool caretOk = false;
    const bool ok = CaptureContext(ctx, context, caret, caretOk);
    DebugLog(L"CaptureContext ok=%d ctxLen=%zu caretOk=%d", ok ? 1 : 0, context.size(), caretOk ? 1 : 0);
    if (ok && caretOk && !context.empty()) {
        RequestSuggestion(context, caret);
    }
    ctx->Release();
}

void TextService::BufferAppend(const std::wstring& s) {
    if (s.empty()) return;
    typedBuffer_ += s;
    const size_t kMax = 800;
    if (typedBuffer_.size() > kMax) typedBuffer_ = typedBuffer_.substr(typedBuffer_.size() - kMax);
}

void TextService::BufferBackspace() {
    if (typedBuffer_.empty()) return;
    const wchar_t last = typedBuffer_.back();
    typedBuffer_.pop_back();
    if (last >= 0xDC00 && last <= 0xDFFF && !typedBuffer_.empty()) {
        const wchar_t prev = typedBuffer_.back();
        if (prev >= 0xD800 && prev <= 0xDBFF) typedBuffer_.pop_back();
    }
}

void TextService::BufferClear() {
    typedBuffer_.clear();
}

void TextService::TrackPassedKey(UINT vk) {
    const DWORD now = GetTickCount();
    if (vk == lastPassVk_ && (now - lastPassTick_) < 8) return;
    lastPassVk_ = vk;
    lastPassTick_ = now;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
    if (vk >= 'A' && vk <= 'Z') {
        wchar_t ch = (wchar_t)vk;
        if (!(shift ^ caps)) ch = (wchar_t)(ch - 'A' + 'a');
        BufferAppend(std::wstring(1, ch));
        return;
    }
    if (vk >= '0' && vk <= '9') {
        if (shift) {
            static const wchar_t* kShiftDigits = L")!@#$%^&*(";
            BufferAppend(std::wstring(1, kShiftDigits[vk - '0']));
        } else {
            BufferAppend(std::wstring(1, (wchar_t)vk));
        }
        return;
    }
    if (vk == VK_SPACE) { BufferAppend(L" "); return; }
    if (vk == VK_BACK) { BufferBackspace(); return; }
    if (vk == VK_RETURN) { BufferClear(); return; }
    switch (vk) {
    case VK_OEM_COMMA: BufferAppend(shift ? L"<" : L","); break;
    case VK_OEM_PERIOD: BufferAppend(shift ? L">" : L"."); break;
    case VK_OEM_1: BufferAppend(shift ? L":" : L";"); break;
    case VK_OEM_2: BufferAppend(shift ? L"?" : L"/"); break;
    case VK_OEM_7: BufferAppend(shift ? L"\"" : L"'"); break;
    case VK_OEM_4: BufferAppend(shift ? L"{" : L"["); break;
    case VK_OEM_6: BufferAppend(shift ? L"}" : L"]"); break;
    case VK_OEM_MINUS: BufferAppend(shift ? L"_" : L"-"); break;
    case VK_OEM_PLUS: BufferAppend(shift ? L"+" : L"="); break;
    case VK_OEM_3: BufferAppend(shift ? L"~" : std::wstring(1, (wchar_t)0x60)); break;
    default: break;
    }
}

bool TextService::Win32ContextFallback(std::wstring& outContext, RECT& outCaret) {
    outContext.clear();
    HWND hwnd = GetFocus();
    if (!hwnd) return false;
    wchar_t cls[64] = { 0 };
    GetClassNameW(hwnd, cls, 64);
    const bool isRich = wcsstr(cls, L"RichEdit") != nullptr || wcsstr(cls, L"RICHEDIT") != nullptr;
    const bool isEdit = _wcsicmp(cls, L"Edit") == 0;
    DebugLog(L"Win32FB: hwnd=%p class=%s isRich=%d isEdit=%d", reinterpret_cast<void*>(hwnd), cls, isRich ? 1 : 0, isEdit ? 1 : 0);
    {
        POINT pt = {};
        if (GetCaretPos(&pt)) {
            ClientToScreen(hwnd, &pt);
            outCaret.left = pt.x;
            outCaret.top = pt.y;
            outCaret.right = pt.x + 1;
            outCaret.bottom = pt.y + 24;
        }
    }
    if (!isRich && !isEdit) return false;

    int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) { DebugLog(L"Win32FB: empty length"); return false; }
    if (len > 32000) len = 32000;
    std::wstring text((size_t)len + 2, L'\0');
    const int got = GetWindowTextW(hwnd, &text[0], len + 1);
    DebugLog(L"Win32FB: len=%d got=%d", len, got);
    if (got <= 0) return false;
    text.resize((size_t)got);

    LONG cstart = 0, cend = 0;
    if (isRich) {
        CHARRANGE cr = {};
        SendMessageW(hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr));
        cstart = cr.cpMin;
        cend = cr.cpMax;
    } else {
        DWORD a = 0, b = 0;
        SendMessageW(hwnd, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b));
        cstart = (LONG)a;
        cend = (LONG)b;
    }
    DebugLog(L"Win32FB: cstart=%ld cend=%ld textLen=%zu", cstart, cend, text.size());
    if (cstart != cend) return false;
    if (cstart > (LONG)text.size()) cstart = (LONG)text.size();

    std::wstring prefix = text.substr(0, (size_t)cstart);
    size_t a = 0, b = prefix.size();
    auto ws = [](wchar_t ch) { return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == 0x3000; };
    while (a < b && ws(prefix[a])) ++a;
    while (b > a && ws(prefix[b - 1])) --b;
    prefix = prefix.substr(a, b - a);
    const size_t maxChars = (size_t)ai_.contextChars;
    if (maxChars > 0 && prefix.size() > maxChars) prefix = prefix.substr(prefix.size() - maxChars);
    if (prefix.size() < 2) return false;

    outContext = prefix;
    return true;
}

bool TextService::CaptureContext(ITfContext* ctx, std::wstring& outContext, RECT& outCaret, bool& outCaretOk,
    std::wstring* outRawContext, bool* outUsedTypedBuffer) {
    outContext.clear();
    outCaret = {};
    outCaretOk = false;
    if (outRawContext) outRawContext->clear();
    if (outUsedTypedBuffer) *outUsedTypedBuffer = false;
    if (!ctx) return false;
    const LONG maxChars = (LONG)ai_.contextChars;
    auto* es = new EditSession(this, ctx, [&](TfEditCookie ec) {
        TF_SELECTION sel = {};
        ULONG fetched = 0;
        const HRESULT hrSel = ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched);
        if (FAILED(hrSel) || fetched != 1) {
            DebugLog(L"Capture: GetSelection failed hr=0x%08X fetched=%lu", (unsigned)hrSel, fetched);
            return;
        }
        // Caret rectangle (screen coordinates) for positioning the suggestion popup.
        ITfContextView* view = nullptr;
        if (SUCCEEDED(ctx->GetActiveView(&view)) && view) {
            RECT rc = {};
            BOOL clipped = FALSE;
            if (SUCCEEDED(view->GetTextExt(ec, sel.range, &rc, &clipped))) {
                outCaret = rc;
                outCaretOk = true;
            }
            view->Release();
        }
        BOOL empty = FALSE;
        if (FAILED(sel.range->IsEmpty(ec, &empty)) || !empty) {
            sel.range->Release();
            DebugLog(L"Capture: selection not empty -> no suggestion");
            return;
        }
        // Build the range [document start, caret) the way the TSF sample does:
        // GetStart() + ShiftEndToRange(selection, TF_ANCHOR_START). (A ShiftStart
        // on a collapsed selection range is a no-op in RichEdit: shifted=0.)
        ITfRange* ahead = nullptr;
        if (SUCCEEDED(ctx->GetStart(ec, &ahead)) && ahead) {
            const HRESULT hrShift = ahead->ShiftEndToRange(ec, sel.range, TF_ANCHOR_START);
            // Keep only the last maxChars characters. GetText returns text from the
            // start of the range, so if the range is longer than the buffer, move its
            // start forward and retry until the tail fits.
            std::wstring text;
            for (int iter = 0; iter < 64; ++iter) {
                wchar_t buf[512] = { 0 };
                ULONG got = 0;
                const HRESULT hrGet = ahead->GetText(ec, 0, buf, 511, &got);
                if (iter == 0) DebugLog(L"Capture: first GetText hr=0x%08X got=%lu", (unsigned)hrGet, got);
                if (FAILED(hrGet) || got == 0) break;
                if ((LONG)got <= maxChars) {
                    text.assign(buf, got);
                    break;
                }
                LONG moved = 0;
                const LONG step = (LONG)got - maxChars; // carefully small steps: at least 1
                const HRESULT hrMove = ahead->ShiftStart(ec, step > 0 ? step : 1, &moved, nullptr);
                if (FAILED(hrMove) || moved <= 0) break;
            }
            DebugLog(L"Capture: [start,caret) shift=0x%08X len=%zu caretOk=%d", (unsigned)hrShift, text.size(), outCaretOk ? 1 : 0);
            if (!text.empty()) outContext = text;
            ahead->Release();
        }
        sel.range->Release();
    });
    HRESULT hrSession = S_OK;
    const HRESULT hrRead = ctx->RequestEditSession(clientId_, es, TF_ES_SYNC | TF_ES_READWRITE, &hrSession);
    es->Release();
    if (FAILED(hrRead) || FAILED(hrSession)) {
        DebugLog(L"CaptureContext session failed hr=0x%08X sessionHr=0x%08X", (unsigned)hrRead, (unsigned)hrSession);
    }
    // Fallback for hosts whose TSF text store does not support range shifting
    // (e.g. the classic RichEdit50W control): read the focused Edit/RichEdit
    // window directly with Win32. TSF (Chromium, Word, RichEdit8 apps, ...) is
    // always tried first above.
    if (ai_.contextBufferOnly) outContext.clear();
    if (outContext.empty() || !outCaretOk) {
        std::wstring fb;
        RECT fbRect = {};
        bool fbText = Win32ContextFallback(fb, fbRect);
        if (ai_.contextBufferOnly) {
            outContext.clear();
            fbText = false;
        }
        if (fbText && outContext.empty()) {
            outContext = fb;
            DebugLog(L"Win32 fallback got ctxLen=%zu", outContext.size());
        }
        if (!outCaretOk && fbRect.right > fbRect.left) {
            outCaret = fbRect;
            outCaretOk = true;
        }
    }
    // Last resort: apps like WeChat (Qt) expose composition but cannot return document text.
    if (outContext.empty() && !typedBuffer_.empty()) {
        std::wstring b = typedBuffer_;
        size_t a = 0, bb = b.size();
        auto ws = [](wchar_t ch) { return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == 0x3000; };
        while (a < bb && ws(b[a])) ++a;
        while (bb > a && ws(b[bb - 1])) --bb;
        b = b.substr(a, bb - a);
        if (maxChars > 0 && (LONG)b.size() > maxChars) b = b.substr(b.size() - (size_t)maxChars);
        if (b.size() >= 2) {
            outContext = b;
            if (outUsedTypedBuffer) *outUsedTypedBuffer = true;
            DebugLog(L"TypedBuffer fallback got ctxLen=%zu", outContext.size());
        }
    } else if (!outContext.empty() && outContext.size() >= 2) {
        typedBuffer_ = outContext;
    }
    if (outRawContext) *outRawContext = outContext;
    if (!outContext.empty()) {
        size_t a = 0, b = outContext.size();
        auto ws = [](wchar_t ch) { return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == 0x3000; };
        while (a < b && ws(outContext[a])) ++a;
        while (b > a && ws(outContext[b - 1])) --b;
        outContext = outContext.substr(a, b - a);
        if (maxChars > 0 && (LONG)outContext.size() > maxChars) {
            outContext = outContext.substr(outContext.size() - (size_t)maxChars);
        }
    }
    DebugLog(L"CaptureContext ok=%d ctxLen=%zu caretOk=%d", (!outContext.empty() && outContext.size() >= 2) ? 1 : 0, outContext.size(), outCaretOk ? 1 : 0);
    return outContext.size() >= 2;
}

void TextService::RequestSuggestion(const std::wstring& context, const RECT& caret, bool correction, size_t replaceChars,
    size_t trailingWs, const std::wstring& original) {
    if (!ai_.enabled || context.empty() || !msgWnd_) return;
    const UINT64 seq = ++requestSeq_;
    suggestionCaret_ = caret;
    pendingCorrection_ = correction;
    pendingCorrectionChars_ = replaceChars;
    pendingTrailingWs_ = trailingWs;
    pendingOriginal_ = original;
    DebugLog(L"AI request seq=%llu mode=%s ctxLen=%zu endpoint=%s", (unsigned long long)seq,
        correction ? L"correct" : L"continue", context.size(), ai_.endpoint.c_str());
    const HWND hwnd = msgWnd_;
    // The engine owns the model request, the config, and context.txt (user background notes);
    // it reads both fresh on every request, so settings/context edits apply without any restart.
    if (!suggestionMailbox_) suggestionMailbox_ = std::make_shared<SuggestionMailbox>();
    const auto mailbox = suggestionMailbox_;
    // A slow/hung engine must not accumulate one detached thread per idle pause. Only one request
    // may be in flight; a later edit simply waits for it to finish (its result will be stale and
    // discarded by the sequence check, then the next pause starts a fresh one).
    if (mailbox->inFlight.exchange(true)) return;
    try {
        std::thread([hwnd, seq, context, mailbox, correction]() {
            std::wstring suggestion, err;
            bool ok = false;
            try {
                if (correction) ok = EngineClient::Get().Correct(context, suggestion, err);
                else ok = EngineClient::Get().Suggest(context, suggestion, err);
            } catch (...) { ok = false; }
            {
                std::lock_guard<std::mutex> lk(mailbox->mu);
                mailbox->seq = seq;
                mailbox->text = ok ? suggestion : std::wstring();
            }
            mailbox->inFlight.store(false);
            // The message only wakes the service; the result itself stays in the mutex-protected
            // mailbox, so a forged message cannot make us dereference/delete an arbitrary pointer.
            PostMessageW(hwnd, kSuggestionResultMsg, 0, 0);
        }).detach();
    } catch (...) {
        mailbox->inFlight.store(false);
        DebugLog(L"AI suggestion thread create failed");
    }
}

// F8: proofread up to the last 80 UTF-16 units before the caret. Trailing whitespace is kept
// outside the replacement range; leading whitespace and a split emoji boundary are handled too.
// Tab will verify the passage and caret are unchanged before replacing it.
void TextService::RequestCorrection(ITfContext* ctx) {
    if (!ai_.enabled || !ctx) return;
    std::wstring context, raw;
    RECT caret = {};
    bool caretOk = false;
    bool usedTypedBuffer = false;
    CaptureContext(ctx, context, caret, caretOk, &raw, &usedTypedBuffer);
    // A typed-buffer fallback is not guaranteed to equal the document text, and a missing caret
    // rectangle makes it impossible to verify that Tab still targets the right place.
    if (!caretOk || usedTypedBuffer || raw.size() < 2) {
        DebugLog(L"Correction skipped caretOk=%d typedFallback=%d rawLen=%zu", caretOk ? 1 : 0, usedTypedBuffer ? 1 : 0, raw.size());
        return;
    }
    const CorrectionEdit edit = ComputeCorrectionEdit(raw, 80);
    if (!edit.ok) return;
    HideSuggestion();
    RequestSuggestion(edit.text, caret, true, edit.replaceBack, edit.trailingWs, edit.text);
}
void TextService::OnSuggestionMailbox() {
    if (!suggestionMailbox_) return;
    UINT64 seq = 0;
    std::wstring text;
    {
        std::lock_guard<std::mutex> lk(suggestionMailbox_->mu);
        seq = suggestionMailbox_->seq;
        text = std::move(suggestionMailbox_->text);
        suggestionMailbox_->seq = 0;
        suggestionMailbox_->text.clear();
    }
    if (seq != 0) OnSuggestionResult(seq, text);
}
void TextService::OnSuggestionResult(UINT64 seq, const std::wstring& text) {
    DebugLog(L"AI result seq=%llu current=%llu len=%zu", (unsigned long long)seq, (unsigned long long)requestSeq_, text.size());
    if (seq != requestSeq_ || text.empty() || !ai_.enabled) return;
    if (composition_ || suggestionVisible_) return;
    ShowSuggestion(text, suggestionCaret_, pendingCorrection_, pendingCorrectionChars_, pendingTrailingWs_, pendingOriginal_);
}

void TextService::ShowSuggestion(const std::wstring& text, const RECT& caret, bool correction, size_t replaceChars,
    size_t trailingWs, const std::wstring& original) {
    if (text.empty()) {
        HideSuggestion();
        return;
    }
    suggestionText_ = text;
    suggestionCaret_ = caret;
    suggestionVisible_ = true;
    suggestionIsCorrection_ = correction;
    suggestionReplaceChars_ = replaceChars;
    suggestionTrailingWs_ = trailingWs;
    suggestionOriginal_ = original;

    HWND owner = nullptr;
    ITfDocumentMgr* pdm = nullptr;
    ITfContext* ctx = nullptr;
    ITfContextView* view = nullptr;
    if (tm_ && SUCCEEDED(tm_->GetFocus(&pdm)) && pdm) {
        if (SUCCEEDED(pdm->GetTop(&ctx)) && ctx) {
            if (SUCCEEDED(ctx->GetActiveView(&view)) && view) {
                view->GetWnd(&owner);
                view->Release();
            }
            ctx->Release();
        }
        pdm->Release();
    }
    if (!owner) owner = GetFocus();
    if (!suggestionWindow_) suggestionWindow_ = std::make_unique<SuggestionWindow>();
    if (!suggestionWindow_->EnsureCreated(owner)) {
        suggestionVisible_ = false;
        return;
    }
    suggestionWindow_->Show(text, caret, correction ? L"纠错" : L"续写");
}

void TextService::HideSuggestion() {
    if (!suggestionVisible_) return;
    suggestionVisible_ = false;
    suggestionText_.clear();
    suggestionIsCorrection_ = false;
    suggestionReplaceChars_ = 0;
    suggestionTrailingWs_ = 0;
    suggestionOriginal_.clear();
    if (suggestionWindow_) suggestionWindow_->Hide();
}

void TextService::AcceptSuggestion(ITfContext* ctx) {
    if (!suggestionVisible_ || suggestionText_.empty() || !ctx) {
        HideSuggestion();
        return;
    }
    const std::wstring text = suggestionText_;
    const bool correction = suggestionIsCorrection_;
    const size_t replaceBack = suggestionReplaceChars_;
    const size_t trailingWs = suggestionTrailingWs_;
    const std::wstring original = suggestionOriginal_;
    const RECT expectedCaret = suggestionCaret_;
    HideSuggestion();
    RequestEdit(ctx, [this, ctx, text, correction, replaceBack, trailingWs, original, expectedCaret](TfEditCookie ec) {
        TF_SELECTION sel = {};
        ULONG fetched = 0;
        if (FAILED(ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) || fetched != 1) return;
        BOOL empty = FALSE;
        if (FAILED(sel.range->IsEmpty(ec, &empty)) || !empty) { sel.range->Release(); return; }
        if (correction) {
            ITfContextView* view = nullptr;
            if (FAILED(ctx->GetActiveView(&view)) || !view) { DebugLog(L"Correction aborted: no view"); sel.range->Release(); return; }
            RECT now = {};
            BOOL clipped = FALSE;
            const HRESULT hrExt = view->GetTextExt(ec, sel.range, &now, &clipped);
            view->Release();
            if (FAILED(hrExt) || now.left != expectedCaret.left || now.top != expectedCaret.top ||
                now.right != expectedCaret.right || now.bottom != expectedCaret.bottom) {
                DebugLog(L"Correction aborted: caret moved");
                sel.range->Release();
                return;
            }
        }
        if (correction && replaceBack > 0) {
            if (replaceBack > (size_t)0x7FFFFFFF || trailingWs > replaceBack) { sel.range->Release(); return; }
            LONG moved = 0;
            // Move back over the trimmed passage plus any trailing whitespace, then move the end
            // back over that whitespace so only the passage sent to the model is replaced.
            if (FAILED(sel.range->ShiftStart(ec, -(LONG)replaceBack, &moved, nullptr)) || moved != -(LONG)replaceBack) {
                DebugLog(L"Correction replace range failed moved=%ld want=%ld", (long)moved, -(long)replaceBack);
                sel.range->Release();
                return;
            }
            if (trailingWs > 0) {
                LONG movedEnd = 0;
                if (FAILED(sel.range->ShiftEnd(ec, -(LONG)trailingWs, &movedEnd, nullptr)) || movedEnd != -(LONG)trailingWs) {
                    DebugLog(L"Correction trim range failed moved=%ld want=%ld", (long)movedEnd, -(long)trailingWs);
                    sel.range->Release();
                    return;
                }
            }
            wchar_t before[512] = {};
            ULONG got = 0;
            if (original.empty() || original.size() > 400 ||
                FAILED(sel.range->GetText(ec, 0, before, 511, &got)) || got != original.size() ||
                (got > 0 && memcmp(before, original.data(), got * sizeof(wchar_t)) != 0)) {
                DebugLog(L"Correction aborted: passage changed");
                sel.range->Release();
                return;
            }
        }
        if (SUCCEEDED(sel.range->SetText(ec, 0, text.c_str(), (LONG)text.size()))) {
            sel.range->Collapse(ec, TF_ANCHOR_END);
            TF_SELECTION ts = {};
            ts.range = sel.range;
            ts.style.ase = TF_AE_NONE;
            ts.style.fInterimChar = FALSE;
            ctx->SetSelection(ec, 1, &ts);
            if (!correction) BufferAppend(text);
        }
        sel.range->Release();
    });
}

// ---------------------------------------------------------------------------
// ITfThreadFocusSink
// ---------------------------------------------------------------------------
STDAPI TextService::OnSetThreadFocus() {
    if (composition_) RefreshWindow();
    return S_OK;
}

STDAPI TextService::OnKillThreadFocus() {
    ++requestSeq_;
    HideSuggestion();
    HideModeBadge();
    BufferClear();
    if (msgWnd_) KillTimer(msgWnd_, kShiftPollTimerId);
    shiftDown_ = false;
    shiftUsed_ = false;
    if (window_) window_->Hide();
    return S_OK;
}
