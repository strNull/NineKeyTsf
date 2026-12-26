#pragma once

#include <windows.h>
#include <msctf.h>
#include <cstdio>
#include <memory>
#include <wrl/client.h>
#include "rime_engine.h"
#include "input_stats.h"

class NativeSession;

class NineKeyTip final : public ITfTextInputProcessorEx, public ITfKeyEventSink,
                         public ITfThreadMgrEventSink {
public:
    NineKeyTip(RimeEngine& engine, FILE* log);
    explicit NineKeyTip(std::shared_ptr<NativeSession> session);
    ~NineKeyTip();
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE Activate(ITfThreadMgr* manager, TfClientId client) override;
    HRESULT STDMETHODCALLTYPE ActivateEx(ITfThreadMgr*, TfClientId, DWORD flags) override;
    HRESULT STDMETHODCALLTYPE Deactivate() override;
    HRESULT STDMETHODCALLTYPE OnSetFocus(BOOL foreground) override;
    HRESULT STDMETHODCALLTYPE OnTestKeyDown(ITfContext*, WPARAM, LPARAM, BOOL*) override;
    HRESULT STDMETHODCALLTYPE OnKeyDown(ITfContext*, WPARAM, LPARAM, BOOL*) override;
    HRESULT STDMETHODCALLTYPE OnTestKeyUp(ITfContext*, WPARAM, LPARAM, BOOL*) override;
    HRESULT STDMETHODCALLTYPE OnKeyUp(ITfContext*, WPARAM, LPARAM, BOOL*) override;
    HRESULT STDMETHODCALLTYPE OnPreservedKey(ITfContext*, REFGUID, BOOL*) override;
    HRESULT STDMETHODCALLTYPE OnInitDocumentMgr(ITfDocumentMgr*) override;
    HRESULT STDMETHODCALLTYPE OnUninitDocumentMgr(ITfDocumentMgr*) override;
    HRESULT STDMETHODCALLTYPE OnSetFocus(ITfDocumentMgr*, ITfDocumentMgr*) override;
    HRESULT STDMETHODCALLTYPE OnPushContext(ITfContext*) override;
    HRESULT STDMETHODCALLTYPE OnPopContext(ITfContext*) override;

    void Observe(const MSG& message, bool numeric, bool modified);
    void Clear();
    bool SetCodeCaret(size_t position, size_t reading = SIZE_MAX);
    const Candidates& Options() const { return candidates_; }
    unsigned Callbacks() const { return callbacks_; }
    bool NativeSink() const { return nativeSink_; }
    void UseHostClient(TfClientId client) { client_ = client; }

private:
    bool IsCurrent(ITfContext* context) const;
    bool WantsKey(ITfContext*, WPARAM, LPARAM) const;
    bool CommitBeforePassthrough(ITfContext*, WPARAM, LPARAM) const;
    void ObserveNative(ITfContext*, WPARAM);
    void ResetFocus();
    void Navigate(unsigned scan);
    void EnterReadings();
    void NavigateReading(unsigned scan);
    bool SyncPreviewReading();
    void DispatchNativeNav(unsigned arrowScan);
    void EditReading(char insertion, bool forward = false);
    bool TurnPage(bool backward);
    void Highlight(size_t index);
    void EraseCode(bool forward = false);
    void Refresh(bool newInput = false);
    bool SelectChinese(ITfContext*, size_t index, bool passthrough = false);
    void InsertPunctuation(ITfContext*, const std::wstring&);
    void ShowSymbols(size_t page);
    void RestoreChinese();
    bool EditDocument(ITfContext*, const std::wstring&, ITfRange** caret = nullptr);
    void Trace(const wchar_t* phase, WPARAM, LPARAM, BOOL eaten);

    ULONG refs_ = 1;
    TfClientId client_ = TF_CLIENTID_NULL;
    Microsoft::WRL::ComPtr<ITfThreadMgr> manager_;
    Microsoft::WRL::ComPtr<ITfKeystrokeMgr> keys_;
    Microsoft::WRL::ComPtr<ITfContext> composingContext_;
    DWORD focusCookie_ = TF_INVALID_COOKIE;
    HWND target_ = nullptr;
    bool numeric_ = true;
    bool modified_ = false;
    bool shortcut_ = false;
    bool symbols_ = false;
    bool nativeSink_ = false;
    bool secure_ = false;
    bool minusEditsDocument_ = false;
    unsigned callbacks_ = 0;
    bool handledDown_[512] = {};
    Candidates candidates_;
    Candidates savedChinese_;
    std::wstring pendingPunctuation_;
    // Keep checking the insertion point until this composition ends.
    struct Anchor {
        Microsoft::WRL::ComPtr<ITfRange> caret;
        LONG editPosition = -1;
        bool Present() const { return caret || editPosition >= 0; }
    } activeAnchor_;
    // One successful commit, local to this TIP. Never read surrounding text.
    struct PreviousCommit {
        std::wstring tail;
        Microsoft::WRL::ComPtr<ITfContext> context;
        Anchor anchor;
        ULONGLONG when = 0;
    } previous_;
    std::shared_ptr<NativeSession> native_;
    InputStats stats_;
    RimeEngine& engine_;
    FILE* log_;
};
