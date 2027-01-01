#pragma once
#include "ime_common.h"
#include "engine_client.h"
#include <atomic>
#include <memory>
#include <mutex>

class CandidateWindow;
class SuggestionWindow;
class ModeBadgeWindow;

// The TSF text service: intercepts keys, owns the composition (preedit),
// asks the pinyin engine for candidates and drives the candidate window.
class TextService final : public ITfTextInputProcessor,
                          public ITfThreadMgrEventSink,
                          public ITfTextEditSink,
                          public ITfKeyEventSink,
                          public ITfCompositionSink,
                          public ITfDisplayAttributeProvider,
                          public ITfThreadFocusSink
{
public:
    TextService();
    ~TextService();

    static HRESULT CreateInstance(IUnknown* outer, REFIID riid, void** ppv);
    static bool RegisterMessageWindowClass(HINSTANCE hInst);

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfTextInputProcessor
    STDMETHODIMP Activate(ITfThreadMgr* pThreadMgr, TfClientId tfClientId) override;
    STDMETHODIMP Deactivate() override;

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr* pDocMgr) override;
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr* pDocMgr) override;
    STDMETHODIMP OnSetFocus(ITfDocumentMgr* pDocMgrFocus, ITfDocumentMgr* pDocMgrPrevFocus) override;
    STDMETHODIMP OnPushContext(ITfContext* pContext) override;
    STDMETHODIMP OnPopContext(ITfContext* pContext) override;

    // ITfTextEditSink
    STDMETHODIMP OnEndEdit(ITfContext* pContext, TfEditCookie ecReadOnly, ITfEditRecord* pEditRecord) override;

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL fForeground) override;
    STDMETHODIMP OnTestKeyDown(ITfContext* pContext, WPARAM wParam, LPARAM lParam, BOOL* pIsEaten) override;
    STDMETHODIMP OnKeyDown(ITfContext* pContext, WPARAM wParam, LPARAM lParam, BOOL* pIsEaten) override;
    STDMETHODIMP OnTestKeyUp(ITfContext* pContext, WPARAM wParam, LPARAM lParam, BOOL* pIsEaten) override;
    STDMETHODIMP OnKeyUp(ITfContext* pContext, WPARAM wParam, LPARAM lParam, BOOL* pIsEaten) override;
    STDMETHODIMP OnPreservedKey(ITfContext* pContext, REFGUID rguid, BOOL* pIsEaten) override;

    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition* pComposition) override;

    // ITfDisplayAttributeProvider
    STDMETHODIMP EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** ppEnum) override;
    STDMETHODIMP GetDisplayAttributeInfo(REFGUID guidInfo, ITfDisplayAttributeInfo** ppInfo) override;

    // ITfThreadFocusSink
    STDMETHODIMP OnSetThreadFocus() override;
    STDMETHODIMP OnKillThreadFocus() override;

private:
    enum class Action {
        Pass, StartLetter, AppendLetter, Backspace, Commit, CommitRaw, Cancel,
        SelectDigit, Prev, Next, PageUp, PageDown, Punct, Swallow, AcceptSuggestion, ToggleMode, ShiftModifier,
        Proofread
    };
    struct Decision {
        Action action = Action::Pass;
        wchar_t ch = 0;
        int digit = -1;
        std::wstring punct;
    };

    Decision Decide(UINT vk) const;
    static bool MapPunctuation(UINT vk, bool shift, std::wstring& out);
    bool IsKeyboardDisabled() const;
    bool IsComposing() const { return composition_ != nullptr; }
    void Execute(ITfContext* ctx, const Decision& d);

    void RequestEdit(ITfContext* ctx, std::function<void(TfEditCookie)> fn);
    bool StartCompositionAtSelection(TfEditCookie ec, ITfContext* ctx);
    void StartCompositionRequest(ITfContext* ctx, const std::wstring& first);
    void UpdatePreeditRequest(ITfContext* ctx);
    void CommitRequest(ITfContext* ctx, int index);
    void CommitFinalRequest(ITfContext* ctx, const std::wstring& text);
    void CancelRequest(ITfContext* ctx);

    void SetPreeditInSession(TfEditCookie ec, ITfContext* ctx);
    void ApplyAttribute(TfEditCookie ec, ITfContext* ctx, ITfRange* range) const;
    void ClearAttribute(TfEditCookie ec, ITfContext* ctx, ITfRange* range) const;
    void MoveSelectionToEnd(TfEditCookie ec, ITfContext* ctx, ITfRange* range) const;
    void UpdateCaretRect(TfEditCookie ec, ITfContext* ctx, ITfRange* range);

    void InitTextEditSink(ITfDocumentMgr* pDocMgr);
    void UninitTextEditSink();
    void TerminateCompositionAsync(ITfContext* ctx);

    void ScheduleSuggestion();
    void OnIdleTimer();
    void RequestSuggestion(const std::wstring& context, const RECT& caret, bool correction = false, size_t replaceChars = 0,
        size_t trailingWs = 0, const std::wstring& original = std::wstring());
    void RequestCorrection(ITfContext* ctx);
    void OnSuggestionResult(UINT64 seq, const std::wstring& text);
    void OnSuggestionMailbox();
    void ShowSuggestion(const std::wstring& text, const RECT& caret, bool correction = false, size_t replaceChars = 0,
        size_t trailingWs = 0, const std::wstring& original = std::wstring());
    void HideSuggestion();
    void AcceptSuggestion(ITfContext* ctx);
    bool CaptureContext(ITfContext* ctx, std::wstring& outContext, RECT& outCaret, bool& outCaretOk,
        std::wstring* outRawContext = nullptr, bool* outUsedTypedBuffer = nullptr);
    bool Win32ContextFallback(std::wstring& outContext, RECT& outCaret);
    void BufferAppend(const std::wstring& s);
    void BufferBackspace();
    void BufferClear();
    void TrackPassedKey(UINT vk);
    static LRESULT CALLBACK MsgWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void DebugLog(const wchar_t* fmt, ...);
    void ReloadConfig();
    void OnShiftPoll();
    void CompleteShiftTap();
    RECT ModeBadgeCaret() const;
    void ShowModeBadge();
    void HideModeBadge();

    void RecomputeCandidates();
    void RefreshWindow();
    void ResetLocalState();
    void MoveSelection(int delta);
    void ChangePage(int delta);

private:
    LONG refCount_ = 1;
    ITfThreadMgr* tm_ = nullptr;
    TfClientId clientId_ = TF_CLIENTID_NULL;
    DWORD threadMgrCookie_ = TF_INVALID_COOKIE;
    DWORD threadFocusCookie_ = TF_INVALID_COOKIE;
    ITfContext* editSinkContext_ = nullptr;
    DWORD editSinkCookie_ = TF_INVALID_COOKIE;
    ITfComposition* composition_ = nullptr;
    ITfContext* compContext_ = nullptr;
    // Incremented whenever a composition is started/terminated or focus moves; async edit closures
    // capture it and become no-ops if a newer composition/context has taken over.
    uint64_t compositionEpoch_ = 0;
    TfGuidAtom attrAtom_ = 0;
    std::wstring input_;
    std::vector<Candidate> candidates_;
    int sel_ = 0;       // index into candidates_ (global, not page-relative)
    int page_ = 0;
    RECT caretRect_ = {};
    bool hasCaretRect_ = false;
    std::unique_ptr<CandidateWindow> window_;

    // AI continuation
    ShellConfig ai_;
    std::unique_ptr<SuggestionWindow> suggestionWindow_;
    std::unique_ptr<ModeBadgeWindow> modeBadge_;
    std::wstring suggestionText_;
    RECT suggestionCaret_ = {};
    bool suggestionVisible_ = false;
    bool suggestionIsCorrection_ = false;
    size_t suggestionReplaceChars_ = 0;
    size_t suggestionTrailingWs_ = 0;
    std::wstring suggestionOriginal_;
    bool pendingCorrection_ = false;
    size_t pendingCorrectionChars_ = 0;
    size_t pendingTrailingWs_ = 0;
    std::wstring pendingOriginal_;
    HWND msgWnd_ = nullptr;
    UINT64 requestSeq_ = 0;
    // AI result hand-off from worker threads without passing heap pointers through window messages
    // (any local process could otherwise spoof kSuggestionResultMsg and make us dereference/delete).
    struct SuggestionMailbox {
        std::mutex mu;
        std::wstring text;
        UINT64 seq = 0;
        std::atomic<bool> inFlight{ false }; // at most one background AI request at a time
    };
    std::shared_ptr<SuggestionMailbox> suggestionMailbox_;
    bool chineseMode_ = true;   // false = English mode: keys pass through to the app
    bool shiftDown_ = false;    // we are tracking a Shift press (see Decide / OnKeyUp)
    bool shiftUsed_ = false;    // another key was pressed while Shift was down -> not a tap
    bool debugLog_ = false;
    std::wstring logPath_;
    std::wstring typedBuffer_;   // text typed in the current context; fallback context when TSF/Win32 can't read the document
    UINT lastPassVk_ = 0;
    DWORD lastPassTick_ = 0;
};
