#include "nine_key_tip.h"
#include "native_session.h"
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace {
const unsigned kExtended = 0x100;
const unsigned kMainEnterScan = 0x1c;
const unsigned kNumpadEnterScan = 0x11c;
// Only the gap between a successful commit and the next first digit counts.
constexpr ULONGLONG kContextWindowMs = 4000;
const wchar_t* const kSymbols[][kCandidatePageSize] = {
    {L"？", L"！", L"、", L"；", L"：", L"……", L"，", L"。"},
    {L"（", L"）", L"【", L"】", L"“", L"”", L"‘", L"’"},
    {L"《", L"》", L"—", L"·", L"￥", L"％", L"＋", L"×"},
};

unsigned Scan(LPARAM flags) {
    return (static_cast<unsigned long>(flags) >> 16) & 0x1ff;
}

bool Repeat(LPARAM flags) {
    return (static_cast<unsigned long>(flags) & (1UL << 30)) != 0;
}

bool Held(int key) { return (GetKeyState(key) & 0x8000) != 0; }

bool Modifier(WPARAM vk) {
    return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU ||
           (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == VK_LWIN || vk == VK_RWIN || vk == VK_CAPITAL;
}

bool MainTextKey(WPARAM vk, unsigned scan) {
    if (!scan || (scan & kExtended)) return false;
    return (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') ||
           (vk >= VK_OEM_1 && vk <= VK_OEM_3) || (vk >= VK_OEM_4 && vk <= VK_OEM_8) ||
           vk == VK_OEM_102;
}

bool MainEnter(WPARAM vk, unsigned scan) {
    return vk == VK_RETURN && scan == kMainEnterScan;
}

bool ConfirmEnter(WPARAM vk, unsigned scan) {
    return vk == VK_RETURN && (scan == kMainEnterScan || scan == kNumpadEnterScan);
}

bool MainSpace(WPARAM vk, unsigned scan) {
    return vk == VK_SPACE && scan == 0x39;
}

bool CandidateNumber(WPARAM vk, unsigned scan) {
    return vk >= '1' && vk <= '8' && scan == vk - '1' + 0x02;
}

bool Arrow(unsigned scan) {
    return scan == 0x148 || scan == 0x14b || scan == 0x14d || scan == 0x150;
}

bool EraseKey(unsigned scan) {
    return scan == 0x0e || scan == 0x153;
}

bool KeypadMinus(WPARAM vk, unsigned scan) {
    return vk == VK_SUBTRACT && scan == 0x4a;
}

unsigned KeypadArrowScan(WPARAM vk, unsigned scan) {
    if (vk == VK_DIVIDE && scan == 0x135) return 0x14b;   // / -> Left
    if (vk == VK_MULTIPLY && scan == 0x37) return 0x14d;  // * -> Right
    if (vk == VK_ADD && scan == 0x4e) return 0x150;       // + -> Down
    return 0;
}

bool KeypadOperatorNav(WPARAM vk, unsigned scan) {
    return KeypadArrowScan(vk, scan) != 0;
}

char Code(unsigned scan) {
    switch (scan) {
    case 0x48: return '2'; // keypad 8
    case 0x49: return '3'; // keypad 9
    case 0x4b: return '4'; // keypad 4
    case 0x4c: return '5'; // keypad 5
    case 0x4d: return '6'; // keypad 6
    case 0x4f: return '7'; // keypad 1
    case 0x50: return '8'; // keypad 2
    case 0x51: return '9'; // keypad 3
    default: return 0;
    }
}

bool DiagnosticKey(WPARAM vk, unsigned scan) {
    return vk == VK_NUMLOCK || scan == 0x0e || (scan >= 0x02 && scan <= 0x0b) ||
           scan == 0x1c || scan == 0x35 || scan == 0x137 ||
           (scan >= 0x47 && scan <= 0x53) ||
           (scan >= 0x147 && scan <= 0x153) || scan == 0x11c || scan == 0x135;
}

// Empty text requests a Backspace edit, not an IME composition.
class DocumentEdit final : public ITfEditSession, public ITfCompositionSink {
public:
    DocumentEdit(ITfContext* context, const std::wstring& text, FILE* log)
        : context_(context), text_(text), log_(log) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (iid == IID_IUnknown || iid == IID_ITfEditSession)
            *result = static_cast<ITfEditSession*>(this);
        else if (iid == IID_ITfCompositionSink)
            *result = static_cast<ITfCompositionSink*>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto remaining = --refs_;
        if (!remaining) delete this;
        return remaining;
    }

    HRESULT STDMETHODCALLTYPE DoEditSession(TfEditCookie cookie) override {
        if (text_.empty()) return Backspace(cookie);
        ComPtr<ITfInsertAtSelection> insertion;
        ComPtr<ITfContextComposition> compositionManager;
        ComPtr<ITfComposition> composition;
        HRESULT hr = context_.As(&insertion);
        if (FAILED(hr)) return hr;

        TF_SELECTION selection = {};
        ULONG fetched = 0;
        HRESULT start = context_.As(&compositionManager);
        if (SUCCEEDED(start)) start = context_->GetSelection(
            cookie, TF_DEFAULT_SELECTION, 1, &selection, &fetched);
        if (SUCCEEDED(start) && fetched == 1) start = compositionManager->StartComposition(
            cookie, selection.range, this, &composition);
        if (selection.range) selection.range->Release();

        // The isolated app client may be unable to own a TSF composition.
        // In that case the document insertion is still a real TSF edit session.
        ComPtr<ITfRange> inserted;
        hr = insertion->InsertTextAtSelection(
            cookie, 0, text_.data(), static_cast<LONG>(text_.size()), &inserted);
        inserted_ = hr == S_OK;
        if (SUCCEEDED(hr) && inserted) {
            hr = inserted->Collapse(cookie, TF_ANCHOR_END);
            if (SUCCEEDED(hr)) {
                TF_SELECTION caret = {inserted.Get(), {TF_AE_NONE, FALSE}};
                hr = context_->SetSelection(cookie, 1, &caret);
            }
        }
        const HRESULT end = composition ? composition->EndComposition(cookie) : S_FALSE;
        if (inserted_ && hr == S_OK && SUCCEEDED(end)) insertedCaret = inserted;
        if (log_) fwprintf(log_, L"edit-session start=0x%08lx composition=%d insert=0x%08lx "
                                 L"end=0x%08lx chars=%zu\n",
                           start, !!composition, hr, end, text_.size());
        return FAILED(hr) ? hr : end;
    }

    HRESULT STDMETHODCALLTYPE OnCompositionTerminated(TfEditCookie, ITfComposition*) override {
        return S_OK;
    }

    bool HasNoPrecedingRange() const { return noPrecedingRange_; }
    bool Inserted() const { return inserted_; }
    ComPtr<ITfRange> insertedCaret;

private:
    HRESULT Backspace(TfEditCookie cookie) {
        TF_SELECTION selection = {};
        ULONG fetched = 0;
        HRESULT hr = context_->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &selection, &fetched);
        if (FAILED(hr) || fetched != 1 || !selection.range)
            return FAILED(hr) ? hr : TF_E_NOSELECTION;
        ComPtr<ITfRange> range;
        range.Attach(selection.range);

        BOOL empty = FALSE;
        hr = range->IsEmpty(cookie, &empty);
        if (FAILED(hr)) return hr;
        if (empty) {
            // Read at most two UTF-16 units so neither a surrogate pair nor
            // a CRLF is split. No surrounding text is retained or logged.
            ComPtr<ITfRange> previous;
            hr = range->Clone(&previous);
            if (FAILED(hr)) return hr;
            LONG distance = 0;
            hr = previous->ShiftStart(cookie, -2, &distance, nullptr);
            if (FAILED(hr)) return hr;
            if (distance >= 0) return NoPrecedingRange();
            wchar_t pair[2] = {};
            ULONG length = 0;
            hr = previous->GetText(cookie, 0, pair, ARRAYSIZE(pair), &length);
            if (FAILED(hr)) return hr;
            if (length == 0) return NoPrecedingRange();
            const bool both = length == 2 &&
                ((pair[0] == L'\r' && pair[1] == L'\n') ||
                 (pair[0] >= 0xd800 && pair[0] <= 0xdbff && pair[1] >= 0xdc00 && pair[1] <= 0xdfff));
            hr = range->ShiftStart(cookie, both ? -2 : -1, &distance, nullptr);
            if (FAILED(hr)) return hr;
            if (distance >= 0) return NoPrecedingRange();
        }
        hr = range->SetText(cookie, 0, L"", 0);
        if (SUCCEEDED(hr)) hr = range->Collapse(cookie, TF_ANCHOR_START);
        if (SUCCEEDED(hr)) {
            TF_SELECTION caret = {range.Get(), {TF_AE_NONE, FALSE}};
            hr = context_->SetSelection(cookie, 1, &caret);
        }
        return hr;
    }

    HRESULT NoPrecedingRange() {
        noPrecedingRange_ = true;
        return S_FALSE;
    }

    ULONG refs_ = 1;
    bool noPrecedingRange_ = false;
    bool inserted_ = false;
    ComPtr<ITfContext> context_;
    std::wstring text_;
    FILE* log_;
};
}

NineKeyTip::NineKeyTip(RimeEngine& engine, FILE* log) : engine_(engine), log_(log) {
#ifdef NINEKEY_STATS_REPLAY
    // Only the instrumented synthetic replay host reads its scratch directory.
    stats_.Attach(L".");
#endif
}

// Only the diagnostic host supplies a log. The in-process TIP has no trace sink.
NineKeyTip::NineKeyTip(std::shared_ptr<NativeSession> session)
    : native_(std::move(session)), engine_(native_->engine), log_(nullptr) {}

NineKeyTip::~NineKeyTip() = default;

HRESULT NineKeyTip::QueryInterface(REFIID iid, void** object) {
    if (!object) return E_POINTER;
    *object = nullptr;
    if (iid == IID_IUnknown || iid == IID_ITfTextInputProcessor)
        *object = static_cast<ITfTextInputProcessor*>(this);
    else if (iid == IID_ITfTextInputProcessorEx)
        *object = static_cast<ITfTextInputProcessorEx*>(this);
    else if (iid == IID_ITfKeyEventSink)
        *object = static_cast<ITfKeyEventSink*>(this);
    else if (iid == IID_ITfThreadMgrEventSink)
        *object = static_cast<ITfThreadMgrEventSink*>(this);
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

ULONG NineKeyTip::AddRef() { return ++refs_; }

ULONG NineKeyTip::Release() {
    const auto remaining = --refs_;
    if (!remaining) delete this;
    return remaining;
}

HRESULT NineKeyTip::Activate(ITfThreadMgr* manager, TfClientId client) {
    return ActivateEx(manager, client, 0);
}

HRESULT NineKeyTip::ActivateEx(ITfThreadMgr* manager, TfClientId client, DWORD flags) {
    if (!manager || client == TF_CLIENTID_NULL) return E_INVALIDARG;
    if (manager_) return E_UNEXPECTED;
    secure_ = (flags & (TF_TMAE_SECUREMODE | TF_TMAE_UIELEMENTENABLEDONLY)) != 0;
    if (native_ && secure_) return E_FAIL;
    if (native_ && !native_->Start(stats_)) return E_FAIL;
    manager_ = manager;
    client_ = client;
    auto hr = manager_.As(&keys_);
    if (SUCCEEDED(hr) && native_) {
        ComPtr<ITfSource> source;
        hr = manager_.As(&source);
        if (SUCCEEDED(hr)) hr = source->AdviseSink(
            IID_ITfThreadMgrEventSink, static_cast<ITfThreadMgrEventSink*>(this), &focusCookie_);
    }
    if (SUCCEEDED(hr)) hr = keys_->AdviseKeyEventSink(client_, this, TRUE);
    if (log_) fwprintf(log_, L"TSF AdviseKeyEventSink=0x%08lx client=%lu flags=0x%08lx\n",
                       hr, client_, flags);
    nativeSink_ = SUCCEEDED(hr);
    if (native_ && nativeSink_) {
        native_->panel.SetAnchorProvider([this](RECT& rect) {
            return IsCurrent(composingContext_.Get()) &&
                   NativeSession::CaretRect(composingContext_.Get(), client_, rect);
        });
        native_->panel.SetCaretHandler([this](size_t position, size_t reading) {
            if (SetCodeCaret(position, reading)) native_->panel.Update(GetAncestor(target_, GA_ROOT), candidates_);
        });
    }
    if (native_ && FAILED(hr)) Deactivate();
    return hr;
}

HRESULT NineKeyTip::Deactivate() {
    if (native_) {
        native_->panel.SetCaretHandler({});
        native_->panel.SetAnchorProvider({});
    }
    ResetFocus();
    if (nativeSink_) keys_->UnadviseKeyEventSink(client_);
    if (focusCookie_ != TF_INVALID_COOKIE && manager_) {
        ComPtr<ITfSource> source;
        if (SUCCEEDED(manager_.As(&source))) source->UnadviseSink(focusCookie_);
        focusCookie_ = TF_INVALID_COOKIE;
    }
    nativeSink_ = false;
    keys_.Reset();
    manager_.Reset();
    return S_OK;
}

HRESULT NineKeyTip::OnSetFocus(BOOL foreground) {
    if (log_) fwprintf(log_, L"TSF sink focus=%d\n", foreground);
    if (!foreground) ResetFocus();
    return S_OK;
}

HRESULT NineKeyTip::OnInitDocumentMgr(ITfDocumentMgr*) { return S_OK; }
HRESULT NineKeyTip::OnUninitDocumentMgr(ITfDocumentMgr*) {
    previous_ = {};
    if (composingContext_ && !IsCurrent(composingContext_.Get())) ResetFocus();
    return S_OK;
}
HRESULT NineKeyTip::OnSetFocus(ITfDocumentMgr* current, ITfDocumentMgr* previous) {
    if (current != previous) ResetFocus();
    return S_OK;
}
HRESULT NineKeyTip::OnPushContext(ITfContext*) {
    previous_ = {};
    if (composingContext_ && !IsCurrent(composingContext_.Get())) ResetFocus();
    return S_OK;
}
HRESULT NineKeyTip::OnPopContext(ITfContext* context) {
    previous_ = {};
    if (composingContext_.Get() == context) ResetFocus();
    return S_OK;
}

void NineKeyTip::ResetFocus() {
    Clear();
    stats_.ReleaseFile();
    target_ = nullptr;
    minusEditsDocument_ = false;
    // The same held Enter can repeat into another context on this thread.
    const bool mainEnterHeld = handledDown_[kMainEnterScan];
    const bool numpadEnterHeld = handledDown_[kNumpadEnterScan];
    ZeroMemory(handledDown_, sizeof(handledDown_));
    handledDown_[kMainEnterScan] = mainEnterHeld;
    handledDown_[kNumpadEnterScan] = numpadEnterHeld;
}

void NineKeyTip::Observe(const MSG& message, bool numeric, bool modified) {
    if (target_ != message.hwnd) {
        ResetFocus();
        target_ = message.hwnd;
    }
    if (numeric != numeric_ || message.wParam == VK_NUMLOCK) Clear();
    numeric_ = numeric;
    modified_ = modified;
    shortcut_ = modified;
    Trace(L"queue", message.wParam, message.lParam, FALSE);
}

bool NineKeyTip::IsCurrent(ITfContext* context) const {
    ComPtr<ITfDocumentMgr> document;
    ComPtr<ITfContext> top;
    return manager_ && context && target_ && GetFocus() == target_ &&
           (native_ ? GetForegroundWindow() == GetAncestor(target_, GA_ROOT) :
                      IsChild(GetAncestor(target_, GA_ROOT), target_)) &&
           SUCCEEDED(manager_->GetFocus(&document)) && document &&
           SUCCEEDED(document->GetTop(&top)) && top.Get() == context;
}

void NineKeyTip::ObserveNative(ITfContext* context, WPARAM vk) {
    const HWND focus = GetFocus();
    if (focus != target_) ResetFocus();
    target_ = focus;
    const bool numeric = (GetKeyState(VK_NUMLOCK) & 1) != 0;
    if (numeric != numeric_ || vk == VK_NUMLOCK ||
        (composingContext_ && composingContext_.Get() != context)) Clear();
    numeric_ = numeric;
    shortcut_ = Held(VK_CONTROL) || Held(VK_MENU) || Held(VK_LWIN) || Held(VK_RWIN);
    modified_ = Held(VK_SHIFT) || shortcut_;
}

bool NineKeyTip::CommitBeforePassthrough(ITfContext* context, WPARAM vk, LPARAM flags) const {
    return !numeric_ && !shortcut_ && !symbols_ && !candidates_.readingActive &&
           !Repeat(flags) &&
           composingContext_.Get() == context &&
           candidates_.highlighted < candidates_.items.size() &&
           (!CandidateNumber(vk, Scan(flags)) || modified_) &&
           MainTextKey(vk, Scan(flags)) && IsCurrent(context);
}

bool NineKeyTip::WantsKey(ITfContext* context, WPARAM vk, LPARAM flags) const {
    const unsigned scan = Scan(flags);
    if (CommitBeforePassthrough(context, vk, flags)) return true;
    if (Repeat(flags) && handledDown_[scan]) return true;
    if (Repeat(flags)) return false;
    if (ConfirmEnter(vk, scan)) {
        return composingContext_.Get() == context &&
               (candidates_.codeCount || !candidates_.preedit.empty() || symbols_) && IsCurrent(context);
    }
    if (numeric_ || modified_ || !IsCurrent(context)) return false;
    if (scan == 0x47 || scan == 0x52 || scan == 0x53 || Code(scan) ||
        KeypadMinus(vk, scan) || KeypadOperatorNav(vk, scan)) return true;
    if (composingContext_.Get() != context) return false;
    if (CandidateNumber(vk, scan)) return !symbols_ && !candidates_.items.empty();
    if (MainSpace(vk, scan))
        return !symbols_ && (candidates_.readingActive ||
                             candidates_.highlighted < candidates_.items.size());
    return (!symbols_ && candidates_.codeCount && (scan == 0x147 || scan == 0x14f)) ||
           EraseKey(scan) || scan == 0x01 ||
           scan == 0x14b || scan == 0x14d || scan == 0x148 ||
           scan == 0x150 || scan == 0x149 || scan == 0x151;
}

HRESULT NineKeyTip::OnTestKeyDown(ITfContext* context, WPARAM vk, LPARAM flags, BOOL* eaten) {
    ++callbacks_;
    if (native_) ObserveNative(context, vk);
    *eaten = WantsKey(context, vk, flags);
    if (!*eaten && !Repeat(flags)) {
        handledDown_[Scan(flags)] = false;
        previous_ = {};
    }
    // TSF may only call Test for a passed-through key. Invalidate stale preedit,
    // but never advance the decoder or edit the document in the test callback.
    if (native_ && !*eaten && !Modifier(vk) && !Repeat(flags) && composingContext_) Clear();
    Trace(nativeSink_ ? L"TSF test-down" : L"host test-down", vk, flags, *eaten);
    return S_OK;
}

HRESULT NineKeyTip::OnKeyDown(ITfContext* context, WPARAM vk, LPARAM flags, BOOL* eaten) {
    ++callbacks_;
    const auto scan = Scan(flags);
    if (native_) ObserveNative(context, vk);
    const bool passthrough = CommitBeforePassthrough(context, vk, flags);
    *eaten = passthrough || WantsKey(context, vk, flags);
    // Consume a hint only on the first actual coding key, never on Test,
    // repeated confirmation keys, idle editing or a different TSF context.
    PreviousCommit last;
    if (!Repeat(flags) && previous_.context) {
        if (*eaten && Code(scan) && !composingContext_ && previous_.context.Get() == context &&
            GetTickCount64() - previous_.when <= kContextWindowMs) last = std::move(previous_);
        previous_ = {};
    }
    if (*eaten && !Repeat(flags)) {
        const bool enter = ConfirmEnter(vk, scan);
        if (enter) handledDown_[scan] = true;
        const bool anchored = activeAnchor_.Present();
        const auto& anchor = anchored ? activeAnchor_ : last.anchor;
        bool continuous = false;
        if (native_ && (!native_->Editable(context, client_, anchor.caret.Get(), &continuous) ||
                        !IsCurrent(context))) {
            // Even a rejected edit must not send the application's message.
            stats_.Discard();
            if (anchored || passthrough) Clear();
            if (enter) return S_OK;
            *eaten = FALSE;
        } else if (anchor.Present()) {
            if (anchor.editPosition >= 0) continuous = NativeSession::EditCaret(target_) == anchor.editPosition;
            if (!continuous || (native_ && !native_->AllowsLearning())) {
                last = {};
                if (anchored) {
                    // A click moved the insertion point mid-word. Do not
                    // commit there or reinterpret an old confirmation key.
                    Clear();
                    if (!Code(scan)) {
                        *eaten = !passthrough;
                        handledDown_[scan] = *eaten != FALSE;
                        return S_OK;
                    }
                }
            }
        }
    }
    if (native_ && !native_->AllowsLearning()) stats_.Discard();
    if (passthrough) {
        if (!*eaten) return S_OK;
        // Keep a rejected choice ahead of the Latin key and its repeats.
        *eaten = !SelectChinese(context, candidates_.highlighted, true);
        if (*eaten) handledDown_[scan] = true;
        if (native_) native_->panel.Update(GetAncestor(target_, GA_ROOT), candidates_);
        return S_OK;
    }
    Trace(nativeSink_ ? L"TSF down" : L"host down", vk, flags, *eaten);
    if (!*eaten) {
        if (native_ && !Modifier(vk) && !Repeat(flags) && composingContext_) Clear();
        return S_OK;
    }
    const unsigned keypadArrow = KeypadArrowScan(vk, scan);
    if (Repeat(flags)) {
        const unsigned effectiveArrow = keypadArrow ? keypadArrow :
            (Arrow(scan) ? scan : (scan == 0x53 && composingContext_.Get() == context ? 0x148u : 0u));
        if (keypadArrow && composingContext_.Get() != context && !numeric_ && !modified_ && IsCurrent(context)) {
            DispatchNativeNav(keypadArrow);
        } else if ((effectiveArrow || (candidates_.readingActive && (scan == 0x149 || scan == 0x151))) &&
            !numeric_ && !modified_ && composingContext_.Get() == context &&
            IsCurrent(context)) {
            Navigate(effectiveArrow ? effectiveArrow : scan);
            if (native_) native_->panel.Update(GetAncestor(target_, GA_ROOT), candidates_);
        } else if ((KeypadMinus(vk, scan) || (candidates_.readingActive && EraseKey(scan))) &&
                   !numeric_ && !modified_ && IsCurrent(context) &&
                   (!native_ || native_->Editable(context, client_))) {
            if (native_ && !native_->AllowsLearning()) stats_.Discard();
            if (KeypadMinus(vk, scan) && minusEditsDocument_) EditDocument(context, {});
            else if (composingContext_.Get() == context) EraseCode(scan == 0x153);
            if (native_) native_->panel.Update(GetAncestor(target_, GA_ROOT), candidates_);
        }
        return S_OK;
    }
    handledDown_[scan] = true;
    if (KeypadMinus(vk, scan)) {
        minusEditsDocument_ = composingContext_.Get() != context;
        if (minusEditsDocument_) EditDocument(context, {});
        else EraseCode();
        if (native_) native_->panel.Update(GetAncestor(target_, GA_ROOT), candidates_);
        return S_OK;
    }
    if (keypadArrow && composingContext_.Get() != context) {
        DispatchNativeNav(keypadArrow);
        return S_OK;
    }
    const bool composing = composingContext_.Get() == context;
    if (!composing) Clear();
    composingContext_ = context;
    const char digit = Code(scan);

    if (scan == 0x01) {
        stats_.Cancel();
        Clear();
    } else if (CandidateNumber(vk, scan)) {
        const auto index = vk - '1';
        if (index < candidates_.items.size()) {
            candidates_.readingActive = false;
            SelectChinese(context, index);
        }
    } else if (scan == 0x47) {
        if (symbols_) RestoreChinese();
        else {
            savedChinese_ = std::move(candidates_);
            ShowSymbols(0);
        }
    } else if (scan == 0x53) {
        if (composing) Navigate(0x148);
        else InsertPunctuation(context, L"。");
    } else if (scan == 0x52 && !composing) {
        EditDocument(context, L" ");
        Clear();
    } else if (scan == 0x147 || scan == 0x14f) {
        EnterReadings();
        NavigateReading(scan);
    } else if (scan == 0x52 || ConfirmEnter(vk, scan) || MainSpace(vk, scan)) {
        if (candidates_.readingActive) {
            if (candidates_.readingIndex < candidates_.readings.size()) {
                const auto reading = candidates_.readings[candidates_.readingIndex];
                const bool constrained = engine_.ConstrainReading(reading);
                if (constrained) {
                    candidates_.readingActive = false;
                    Refresh(true);
                }
            }
        } else {
            if (symbols_) {
                const auto symbol = candidates_.items[candidates_.highlighted];
                RestoreChinese();
                InsertPunctuation(context, symbol);
            } else {
                SelectChinese(context, candidates_.highlighted);
            }
        }
    } else if (scan == 0x149 || scan == 0x151) {
        if (candidates_.readingActive) NavigateReading(scan);
        else TurnPage(scan == 0x149);
    } else if (Arrow(scan) || keypadArrow) {
        Navigate(keypadArrow ? keypadArrow : scan);
    } else if (EraseKey(scan)) {
        EraseCode(scan == 0x153);
    } else if (digit) {
        if (symbols_) RestoreChinese();
        composingContext_ = context;
        if (candidates_.readingActive) {
            EditReading(digit);
        } else {
            if (!last.tail.empty()) activeAnchor_ = std::move(last.anchor);
            if (!composing && (!native_ || native_->AllowsLearning())) stats_.Begin();
            const auto started = stats_.StartKey();
            if (!engine_.Key(digit, last.tail) && !candidates_.codeCount) {
                Clear();
                *eaten = FALSE;
                handledDown_[scan] = false;
                return S_OK;
            }
            Refresh(true);
            stats_.EndKey(started);
        }
    }
    if (native_) native_->panel.Update(GetAncestor(target_, GA_ROOT), candidates_);
    return S_OK;
}

HRESULT NineKeyTip::OnTestKeyUp(ITfContext*, WPARAM vk, LPARAM flags, BOOL* eaten) {
    ++callbacks_;
    if (native_ && ((GetKeyState(VK_NUMLOCK) & 1) != 0 || vk == VK_NUMLOCK) && composingContext_)
        Clear();
    *eaten = handledDown_[Scan(flags)];
    Trace(nativeSink_ ? L"TSF test-up" : L"host test-up", vk, flags, *eaten);
    return S_OK;
}

HRESULT NineKeyTip::OnKeyUp(ITfContext*, WPARAM vk, LPARAM flags, BOOL* eaten) {
    ++callbacks_;
    const auto scan = Scan(flags);
    *eaten = handledDown_[scan];
    handledDown_[scan] = false;
    if (KeypadMinus(vk, scan)) minusEditsDocument_ = false;
    Trace(nativeSink_ ? L"TSF up" : L"host up", vk, flags, *eaten);
    return S_OK;
}

HRESULT NineKeyTip::OnPreservedKey(ITfContext*, REFGUID, BOOL* eaten) {
    previous_ = {};
    *eaten = FALSE;
    return S_OK;
}

void NineKeyTip::Clear() {
    stats_.Discard();
    previous_ = {};
    activeAnchor_ = {};
    engine_.Clear();
    symbols_ = false;
    candidates_ = {};
    savedChinese_ = {};
    pendingPunctuation_.clear();
    composingContext_.Reset();
    if (native_) native_->panel.Hide();
}

bool NineKeyTip::SetCodeCaret(size_t position, size_t reading) {
    if (symbols_ || !candidates_.codeCount || numeric_ ||
        (native_ && (GetKeyState(VK_NUMLOCK) & 1) != 0) ||
        !IsCurrent(composingContext_.Get())) return false;
    // EnterReadings may replace the list and move focus. A failed mouse
    // preview must leave the previous Chinese selection intact as well.
    auto previous = candidates_;
    if (reading < candidates_.readings.size()) candidates_.readingIndex = reading;
    EnterReadings();
    const auto index = candidates_.readingIndex;
    if (index < candidates_.readings.size()) {
        if ((index != previous.readingIndex || index > 0 || engine_.HasReadingPreview()) && !SyncPreviewReading()) {
            candidates_ = std::move(previous);
            return false;
        }
        const auto& selected = candidates_.readings[index];
        position = std::max(selected.codeOffset, std::min(position, selected.CodeEnd()));
    }
    candidates_.codeCaret = std::min(position, candidates_.codeCount);
    return true;
}

void NineKeyTip::Refresh(bool newInput) {
    auto readings = std::move(candidates_.readings);
    const bool active = candidates_.readingActive;
    const bool wasExpanded = candidates_.readingsExpanded;
    const auto previous = candidates_.readingIndex;
    const auto caret = candidates_.codeCaret;
    engine_.LoadCandidates(candidates_);
    if (!candidates_.codeCount && candidates_.preedit.empty() && candidates_.items.empty()) {
        engine_.Clear();
        activeAnchor_ = {};
        composingContext_.Reset();
        return;
    }
    candidates_.readingActive = active && candidates_.codeCount != 0;
    if (!newInput) {
        candidates_.readings = std::move(readings);
        candidates_.readingsExpanded = wasExpanded;
        candidates_.readingIndex = previous;
        candidates_.codeCaret = std::min(caret, candidates_.codeCount);
        return;
    }
    candidates_.readingsExpanded = active && wasExpanded;
    if (!candidates_.items.empty() || !candidates_.initialLetters.empty())
        candidates_.readings = engine_.LoadReadings(candidates_.readingsExpanded);
    auto& options = candidates_.readings;
    if (!candidates_.readingActive) {
        candidates_.codeCaret = options.empty() ? candidates_.codeCount : options.front().CodeEnd();
        return;
    }

    // Keep the edited position in raw code units. Prefer the same reading,
    // then a nearby reading which still covers that position.
    candidates_.codeCaret = std::min(caret, candidates_.codeCount);
    candidates_.readingIndex = options.size();
    size_t nearest = SIZE_MAX;
    for (size_t i = 0; i < options.size(); ++i) {
        const auto& option = options[i];
        if (candidates_.codeCaret < option.codeOffset || candidates_.codeCaret > option.CodeEnd())
            continue;
        if (previous < readings.size() && option.spelling == readings[previous].spelling &&
            option.codeOffset == readings[previous].codeOffset) {
            candidates_.readingIndex = i;
            break;
        }
        const size_t distance = i > previous ? i - previous : previous - i;
        if (distance < nearest) {
            nearest = distance;
            candidates_.readingIndex = i;
        }
    }
}

void NineKeyTip::EraseCode(bool forward) {
    if (symbols_) { RestoreChinese(); return; }
    stats_.Edit();
    if (candidates_.readingActive) EditReading(0, forward);
    else {
        engine_.EraseLastCode();
        Refresh(true);
    }
    if (!candidates_.codeCount && !candidates_.readingActive) stats_.Cancel();
}

void NineKeyTip::EditReading(char insertion, bool forward) {
    auto& caret = candidates_.codeCaret;
    if (!insertion && !forward && !caret) return;
    const size_t offset = insertion || forward ? caret : caret - 1;
    if (!engine_.EditCode(offset, insertion)) return;
    stats_.Edit();
    caret = offset + (insertion != 0);
    Refresh(true);
}

bool NineKeyTip::SelectChinese(ITfContext* context, size_t index, bool passthrough) {
    if (index >= candidates_.items.size()) return false;
    bool attempted = false;
    const bool learn = !passthrough && (!native_ || native_->AllowsLearning());
    if (!learn) stats_.Discard();
    const bool firstPage = candidates_.page == 0;
    const bool carry = learn && pendingPunctuation_.empty();
    PreviousCommit next;
    const auto write = [&](const std::wstring& text) {
        attempted = true;
        if (!IsCurrent(context)) return false;
        const auto insertion = text + pendingPunctuation_;
        // Avoid starting a transitory composition when a classic Edit must
        // still receive the same physical key after the Chinese text.
        const auto result = NativeSession::TryStandardEdit(target_, insertion, passthrough && native_);
        if (result == NativeSession::EditResult::Rejected) return false;
        const bool inserted = result == NativeSession::EditResult::Inserted ||
                              EditDocument(context, insertion, carry ? next.anchor.caret.GetAddressOf() : nullptr);
        if (inserted) pendingPunctuation_.clear();
        return inserted;
    };
    const auto serial = stats_.Serial();
    const bool accepted = engine_.Confirm(index, learn, write, carry ? &next.tail : nullptr);
    // A synchronous application edit can start another composition.
    if (serial == stats_.Serial()) {
        if (accepted) stats_.Commit(index == 0, firstPage);
        else if (attempted) stats_.Discard();
        else stats_.Assisted(); // Partial selection is not a one-step commit.
    }
    if (composingContext_.Get() == context) {
        Refresh(true);
        if (!next.tail.empty() && next.anchor.caret && !composingContext_ && IsCurrent(context)) {
            next.anchor.editPosition = NativeSession::EditCaret(target_);
            if (next.anchor.editPosition >= 0) next.anchor.caret.Reset();
            next.context = context;
            next.when = GetTickCount64();
            previous_ = std::move(next);
        }
        if (!accepted && candidates_.codeCount) {
            if (attempted) candidates_.notice = L"未写入，请重试";
            else if (passthrough) candidates_.notice = L"请选完中文后重按原键";
        }
    }
    return accepted;
}

void NineKeyTip::InsertPunctuation(ITfContext* context, const std::wstring& punctuation) {
    const bool hasChinese = candidates_.highlighted < candidates_.items.size();
    if (hasChinese || !pendingPunctuation_.empty()) {
        stats_.Assisted();
        // A partial choice advances the composition; keep the separator in
        // input order until the remainder is converted.
        pendingPunctuation_ += punctuation;
        if (!hasChinese) return;
        SelectChinese(context, candidates_.highlighted);
    } else {
        EditDocument(context, punctuation);
    }
    if (!candidates_.codeCount) Clear();
}

void NineKeyTip::ShowSymbols(size_t page) {
    symbols_ = true;
    candidates_ = {};
    candidates_.preedit = L"符号";
    candidates_.items.assign(std::begin(kSymbols[page]), std::end(kSymbols[page]));
    candidates_.page = page;
    candidates_.lastPage = page + 1 == ARRAYSIZE(kSymbols);
}

void NineKeyTip::RestoreChinese() {
    symbols_ = false;
    candidates_ = std::move(savedChinese_);
    if (!candidates_.codeCount) composingContext_.Reset();
}

void NineKeyTip::Highlight(size_t index) {
    if (index >= candidates_.items.size() || index == candidates_.highlighted) return;
    if (symbols_) candidates_.highlighted = index;
    else {
        stats_.Navigate();
        engine_.Highlight(index);
        Refresh();
    }
}

bool NineKeyTip::TurnPage(bool backward) {
    if (candidates_.items.empty() ||
        (backward ? candidates_.page == 0 : candidates_.lastPage)) return false;
    const size_t page = backward ? candidates_.page - 1 : candidates_.page + 1;
    if (symbols_) {
        ShowSymbols(page);
        return true;
    }
    if (!engine_.GoToPage(page)) return false;
    stats_.Page();
    Refresh();
    return !candidates_.items.empty();
}

void NineKeyTip::Navigate(unsigned scan) {
    if (candidates_.readingActive) {
        NavigateReading(scan);
        return;
    }
    const size_t index = candidates_.highlighted;
    const size_t count = candidates_.items.size();
    if (index >= count) {
        if (scan == 0x148 && !symbols_ && candidates_.codeCount) EnterReadings();
        return;
    }
    const size_t column = index % kCandidateColumns;
    switch (scan) {
    case 0x14b:
        if (column) Highlight(index - 1);
        break;
    case 0x14d:
        if (index + 1 < count) Highlight(index + 1);
        else TurnPage(false);
        break;
    case 0x148:
        if (index >= kCandidateColumns) Highlight(index - kCandidateColumns);
        else if (TurnPage(true)) {
            const size_t last = candidates_.items.size() - 1;
            Highlight(std::min(last, last - last % kCandidateColumns + column));
        } else if (!symbols_ && !candidates_.page && candidates_.codeCount) EnterReadings();
        break;
    case 0x150:
        if ((index - column) + kCandidateColumns < count)
            Highlight(std::min(index + kCandidateColumns, count - 1));
        else if (TurnPage(false))
            Highlight(std::min(column, candidates_.items.size() - 1));
        break;
    }
}

void NineKeyTip::EnterReadings() {
    if (candidates_.readingActive || !candidates_.codeCount) return;
    stats_.Reading();
    auto& options = candidates_.readings;
    auto& index = candidates_.readingIndex;
    // The ordinary first page can contain no usable reading at all.
    if (!candidates_.readingsExpanded) {
        const auto selected = options.empty() ? PinyinReading{} : options[std::min(index, options.size() - 1)];
        auto expanded = engine_.LoadReadings(true);
        if (!expanded.empty()) {
            const auto match = std::find_if(expanded.begin(), expanded.end(), [&](const PinyinReading& reading) {
                return reading.spelling == selected.spelling && reading.codeOffset == selected.codeOffset;
            });
            index = match == expanded.end() ? 0 : match - expanded.begin();
            options = std::move(expanded);
        }
        candidates_.readingsExpanded = true;
    }
    candidates_.readingActive = true;
    if (index < options.size()) {
        const auto& selected = options[index];
        candidates_.codeCaret = std::max(selected.codeOffset,
                                        std::min(candidates_.codeCaret, selected.CodeEnd()));
    }
}

bool NineKeyTip::SyncPreviewReading() {
    if (!candidates_.readingActive || candidates_.readingIndex >= candidates_.readings.size()) return false;
    const auto reading = candidates_.readings[candidates_.readingIndex];
    if (!engine_.PreviewReading(reading)) return false;
    auto readings = std::move(candidates_.readings);
    const auto readingIndex = candidates_.readingIndex;
    const auto caret = candidates_.codeCaret;
    const bool expanded = candidates_.readingsExpanded;
    const auto initialLetters = candidates_.initialLetters;
    engine_.LoadCandidates(candidates_);
    candidates_.readings = std::move(readings);
    candidates_.readingIndex = readingIndex;
    candidates_.readingActive = true;
    candidates_.readingsExpanded = expanded;
    candidates_.codeCaret = std::min(caret, candidates_.codeCount);
    if (candidates_.initialLetters.empty()) candidates_.initialLetters = initialLetters;
    return true;
}

void NineKeyTip::DispatchNativeNav(unsigned arrowScan) {
    WORD vk = 0;
    switch (arrowScan) {
    case 0x14b: vk = VK_LEFT; break;
    case 0x14d: vk = VK_RIGHT; break;
    case 0x148: vk = VK_UP; break;
    case 0x150: vk = VK_DOWN; break;
    default: return;
    }
    if (native_) {
        NativeSession::SendNavigationKey(vk);
    } else if (target_) {
        const auto flags = static_cast<LPARAM>((arrowScan << 16) | 1);
        PostMessageW(target_, WM_KEYDOWN, vk, flags);
        PostMessageW(target_, WM_KEYUP, vk, flags | 0xc0000000);
    }
}

void NineKeyTip::NavigateReading(unsigned scan) {
    const auto& options = candidates_.readings;
    auto& index = candidates_.readingIndex;
    auto& caret = candidates_.codeCaret;
    const auto beforeIndex = index;
    const auto beforeCaret = caret;
    const size_t start = index < options.size() ? options[index].codeOffset : 0;
    const size_t end = index < options.size() ? options[index].CodeEnd() : candidates_.codeCount;
    switch (scan) {
    case 0x14b:
        if (caret > start) --caret;
        else if (index) caret = options[--index].CodeEnd();
        break;
    case 0x14d:
        if (caret < end) ++caret;
        else if (index + 1 < options.size()) caret = options[++index].codeOffset;
        break;
    case 0x149:
        if (index) caret = options[--index].CodeEnd();
        break;
    case 0x151:
        if (index + 1 < options.size()) caret = options[++index].CodeEnd();
        break;
    case 0x147: caret = start; break;
    case 0x14f: caret = end; break;
    case 0x150:
        candidates_.readingActive = false;
        if (engine_.HasReadingPreview()) {
            engine_.CommitReadingPreview();
            Refresh(true);
        }
        return;
    }
    if (index != beforeIndex && !SyncPreviewReading()) {
        index = beforeIndex;
        caret = beforeCaret;
    }
}

bool NineKeyTip::EditDocument(ITfContext* context, const std::wstring& text, ITfRange** caret) {
    if (!IsCurrent(context)) return false;
    ComPtr<DocumentEdit> edit;
    edit.Attach(new DocumentEdit(context, text, log_));
    HRESULT result = E_FAIL;
    const HRESULT hr = context->RequestEditSession(client_, edit.Get(),
                                                   TF_ES_SYNC | TF_ES_READWRITE, &result);
    if (caret && hr == S_OK && SUCCEEDED(result)) edit->insertedCaret.CopyTo(caret);
    if (native_) {
        if (text.empty() && hr == S_OK && result == S_FALSE && edit->HasNoPrecedingRange() &&
            IsCurrent(context)) {
            NativeSession::BackspaceStandardEdit(target_);
        }
    } else if (log_) {
        fwprintf(log_, L"TSF RequestEditSession=0x%08lx result=0x%08lx editor-length=%d\n",
                 hr, result, GetWindowTextLengthW(target_));
    }
    // The insertion can succeed even if subsequent caret placement or
    // composition cleanup fails. Never offer already inserted text twice.
    return edit->Inserted();
}

void NineKeyTip::Trace(const wchar_t* phase, WPARAM vk, LPARAM flags, BOOL eaten) {
    if (!log_) return;
    const unsigned scan = Scan(flags);
    if (!DiagnosticKey(vk, scan)) return;
    fwprintf(log_, L"%llu %ls vk=%02Ix scan=%02x e0=%d lock=%d repeat=%d up=%d eat=%d\n",
             GetTickCount64(), phase, vk, scan & 0xff, (scan & kExtended) != 0, numeric_, Repeat(flags),
             (static_cast<unsigned long>(flags) >> 31) != 0, eaten);
    fflush(log_);
}
