#include "KanadeTextService.h"

#include <vector>
#include "KanadeEngineHost.h"
#include "KanadeGuids.h"

namespace kanade_win {

namespace {

class KanadeEditSession : public ITfEditSession {
public:
    KanadeEditSession(KanadeTextService* service, ITfContext* context, kanade::SessionOutput output)
        : service_(service), context_(context), output_(std::move(output)) {
        service_->AddRef();
        context_->AddRef();
    }

    ~KanadeEditSession() {
        service_->Release();
        context_->Release();
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        *ppvObj = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
            *ppvObj = static_cast<ITfEditSession*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }
    STDMETHODIMP_(ULONG) Release() override {
        LONG r = InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return r;
    }

    STDMETHODIMP DoEditSession(TfEditCookie ec) override {
        service_->ApplyOutputInEditSession(ec, context_, output_);
        return S_OK;
    }

private:
    LONG ref_ = 1;
    KanadeTextService* service_;
    ITfContext* context_;
    kanade::SessionOutput output_;
};

bool IsModifierHeld() {
    return (GetKeyState(VK_CONTROL) & 0x8000) != 0 ||
           (GetKeyState(VK_MENU) & 0x8000) != 0 ||
           (GetKeyState(VK_LWIN) & 0x8000) != 0 ||
           (GetKeyState(VK_RWIN) & 0x8000) != 0;
}

}  // namespace

KanadeTextService::KanadeTextService() {
    InterlockedIncrement(&g_dllRefCount);
}

KanadeTextService::~KanadeTextService() {
    Deactivate();
    InterlockedDecrement(&g_dllRefCount);
}

STDMETHODIMP KanadeTextService::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_INVALIDARG;
    *ppvObj = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, IID_ITfTextInputProcessor) ||
        IsEqualIID(riid, IID_ITfTextInputProcessorEx)) {
        *ppvObj = static_cast<ITfTextInputProcessorEx*>(this);
    } else if (IsEqualIID(riid, IID_ITfKeyEventSink)) {
        *ppvObj = static_cast<ITfKeyEventSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink)) {
        *ppvObj = static_cast<ITfThreadMgrEventSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfCompositionSink)) {
        *ppvObj = static_cast<ITfCompositionSink*>(this);
    } else {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) KanadeTextService::AddRef() {
    return InterlockedIncrement(&refCount_);
}

STDMETHODIMP_(ULONG) KanadeTextService::Release() {
    LONG r = InterlockedDecrement(&refCount_);
    if (r == 0) delete this;
    return r;
}

STDMETHODIMP KanadeTextService::Activate(ITfThreadMgr* ptim, TfClientId tid) {
    return ActivateEx(ptim, tid, 0);
}

STDMETHODIMP KanadeTextService::ActivateEx(ITfThreadMgr* ptim, TfClientId tid, DWORD /*dwFlags*/) {
    if (!ptim) return E_INVALIDARG;
    threadMgr_ = ptim;
    threadMgr_->AddRef();
    clientId_ = tid;

    ITfKeystrokeMgr* keystrokeMgr = nullptr;
    if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&keystrokeMgr))) && keystrokeMgr) {
        keystrokeMgr->AdviseKeyEventSink(clientId_, static_cast<ITfKeyEventSink*>(this), TRUE);
        TF_PRESERVEDKEY pkCtrlSpace {VK_SPACE, TF_MOD_CONTROL};
        keystrokeMgr->PreserveKey(clientId_, GUID_KanadePreservedCtrlSpace, &pkCtrlSpace, L"Kanade Ctrl+Space", 17);
        TF_PRESERVEDKEY pkAltGrave {VK_OEM_3, TF_MOD_ALT};
        keystrokeMgr->PreserveKey(clientId_, GUID_KanadePreservedAltGrave, &pkAltGrave, L"Kanade Alt+Grave", 16);
        keystrokeMgr->Release();
    }

    ITfSource* source = nullptr;
    if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&source))) && source) {
        source->AdviseSink(IID_ITfThreadMgrEventSink, static_cast<ITfThreadMgrEventSink*>(this), &threadMgrEventSinkCookie_);
        source->Release();
    }

    KanadeEngineHost::Instance().EnsureInitialized();
    return S_OK;
}

STDMETHODIMP KanadeTextService::Deactivate() {
    ResetState();

    if (threadMgr_) {
        ITfKeystrokeMgr* keystrokeMgr = nullptr;
        if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&keystrokeMgr))) && keystrokeMgr) {
            TF_PRESERVEDKEY pkCtrlSpace {VK_SPACE, TF_MOD_CONTROL};
            keystrokeMgr->UnpreserveKey(GUID_KanadePreservedCtrlSpace, &pkCtrlSpace);
            TF_PRESERVEDKEY pkAltGrave {VK_OEM_3, TF_MOD_ALT};
            keystrokeMgr->UnpreserveKey(GUID_KanadePreservedAltGrave, &pkAltGrave);
            keystrokeMgr->UnadviseKeyEventSink(clientId_);
            keystrokeMgr->Release();
        }
        if (threadMgrEventSinkCookie_ != TF_INVALID_COOKIE) {
            ITfSource* source = nullptr;
            if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&source))) && source) {
                source->UnadviseSink(threadMgrEventSinkCookie_);
                source->Release();
            }
            threadMgrEventSinkCookie_ = TF_INVALID_COOKIE;
        }
        threadMgr_->Release();
        threadMgr_ = nullptr;
    }
    clientId_ = TF_CLIENTID_NULL;
    return S_OK;
}

void KanadeTextService::ResetState() {
    swallowF7KeyUp_ = false;
    candidateWindow_.Hide();
    KanadeEngineHost::Instance().Reset();
    if (composition_) {
        composition_->Release();
        composition_ = nullptr;
    }
}

bool KanadeTextService::IsToggleKey(WPARAM wParam) const {
    constexpr WPARAM kVkDbeSbcsChar = 0xF3;  // 半角/全角 (SBCS)
    constexpr WPARAM kVkDbeDbcsChar = 0xF4;  // 半角/全角 (DBCS)
    if (wParam == kVkDbeSbcsChar || wParam == kVkDbeDbcsChar || wParam == VK_KANJI) {
        return true;
    }
    // 英語配列向け: Alt+` または Ctrl+Space
    if (wParam == VK_OEM_3 && (GetKeyState(VK_MENU) & 0x8000) != 0) {
        return true;
    }
    if (wParam == VK_SPACE && (GetKeyState(VK_CONTROL) & 0x8000) != 0 &&
        (GetKeyState(VK_MENU) & 0x8000) == 0 && (GetKeyState(VK_SHIFT) & 0x8000) == 0) {
        return true;
    }
    return false;
}

bool KanadeTextService::MapKeyToInput(WPARAM wParam, LPARAM lParam, kanade::KeyInput* outInput) const {
    if (!kanaMode_ || !outInput) return false;
    if (IsModifierHeld()) return false;

    const bool active = KanadeEngineHost::Instance().IsComposingOrCandidates();

    switch (wParam) {
        case VK_SPACE:
            if (!active) return false;
            outInput->kind = KeyKind::Space;
            return true;
        case VK_RETURN:
            if (!active) return false;
            outInput->kind = KeyKind::Enter;
            return true;
        case VK_BACK:
            if (!active) return false;
            outInput->kind = KeyKind::Backspace;
            return true;
        case VK_ESCAPE:
            if (!active) return false;
            outInput->kind = KeyKind::Escape;
            return true;
        case VK_LEFT:
            if (!active) return false;
            outInput->kind = KeyKind::Left;
            return true;
        case VK_RIGHT:
            if (!active) return false;
            outInput->kind = KeyKind::Right;
            return true;
        case VK_UP:
            if (!active) return false;
            outInput->kind = KeyKind::Up;
            return true;
        case VK_DOWN:
            if (!active) return false;
            outInput->kind = KeyKind::Down;
            return true;
        case VK_TAB:
            if (!active) return false;
            outInput->kind = KeyKind::Tab;
            return true;
        case VK_F7:
            if (!active) return false;
            outInput->kind = KeyKind::F7;
            return true;
        default:
            break;
    }

    if (active && wParam >= '1' && wParam <= '9') {
        outInput->kind = KeyKind::Digit;
        outInput->digit = static_cast<int>(wParam - '0');
        return true;
    }

    BYTE keyState[256] = {};
    if (!GetKeyboardState(keyState)) return false;
    wchar_t buf[4] = {};
    UINT scanCode = static_cast<UINT>((lParam >> 16) & 0xFF);
    int res = ToUnicode(static_cast<UINT>(wParam), scanCode, keyState, buf, 4, 0);
    if (res != 1) return false;

    wchar_t ch = buf[0];
    if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z')) {
        wchar_t lower = (ch >= L'A' && ch <= L'Z') ? static_cast<wchar_t>(ch - L'A' + L'a') : ch;
        outInput->kind = KeyKind::Letter;
        outInput->text = std::string(1, static_cast<char>(lower));
        return true;
    }
    if (ch == L'-' || ch == L',' || ch == L'.' || ch == L'/' || ch == L'[' || ch == L']' || ch == L'?' || ch == L'!') {
        outInput->kind = (ch == L'-') ? KeyKind::Letter : KeyKind::Punctuation;
        if (ch == L',') outInput->text = "、";
        else if (ch == L'.') outInput->text = "。";
        else if (ch == L'[') outInput->text = "「";
        else if (ch == L']') outInput->text = "」";
        else if (ch == L'?') outInput->text = "？";
        else if (ch == L'!') outInput->text = "！";
        else if (ch == L'-') outInput->text = "-";
        else outInput->text = "・";
        return true;
    }
    return false;
}

STDMETHODIMP KanadeTextService::OnSetFocus(BOOL fForeground) {
    if (!fForeground) {
        candidateWindow_.Hide();
    }
    return S_OK;
}

STDMETHODIMP KanadeTextService::OnTestKeyDown(ITfContext* /*pic*/, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    if (IsToggleKey(wParam)) {
        *pfEaten = TRUE;
        return S_OK;
    }
    kanade::KeyInput input {};
    *pfEaten = MapKeyToInput(wParam, lParam, &input) ? TRUE : FALSE;
    return S_OK;
}

STDMETHODIMP KanadeTextService::OnKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;

    if (IsToggleKey(wParam)) {
        kanaMode_ = !kanaMode_;
        if (!kanaMode_ && KanadeEngineHost::Instance().IsComposingOrCandidates() && pic) {
            kanade::KeyInput enter {};
            enter.kind = KeyKind::Enter;
            kanade::SessionOutput out = KanadeEngineHost::Instance().ProcessKey(enter);
            auto* session = new KanadeEditSession(this, pic, std::move(out));
            HRESULT hrSession = S_OK;
            pic->RequestEditSession(clientId_, session, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
            session->Release();
        }
        *pfEaten = TRUE;
        return S_OK;
    }

    kanade::KeyInput input {};
    if (!MapKeyToInput(wParam, lParam, &input)) {
        return S_OK;
    }

    kanade::SessionOutput out = KanadeEngineHost::Instance().ProcessKey(input);
    *pfEaten = out.consumed ? TRUE : FALSE;
    if (out.consumed && wParam == VK_F7) {
        swallowF7KeyUp_ = true;
    }
    if (out.consumed && pic) {
        auto* session = new KanadeEditSession(this, pic, std::move(out));
        HRESULT hrSession = S_OK;
        pic->RequestEditSession(clientId_, session, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
        session->Release();
    }
    return S_OK;
}

STDMETHODIMP KanadeTextService::OnTestKeyUp(ITfContext* /*pic*/, WPARAM wParam, LPARAM /*lParam*/, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = (wParam == VK_F7 && swallowF7KeyUp_) ? TRUE : FALSE;
    return S_OK;
}

STDMETHODIMP KanadeTextService::OnKeyUp(ITfContext* /*pic*/, WPARAM wParam, LPARAM /*lParam*/, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    if (wParam == VK_F7 && swallowF7KeyUp_) {
        swallowF7KeyUp_ = false;
        *pfEaten = TRUE;
        return S_OK;
    }
    *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP KanadeTextService::OnPreservedKey(ITfContext* pic, REFGUID rguid, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    if (IsEqualGUID(rguid, GUID_KanadePreservedCtrlSpace) ||
        IsEqualGUID(rguid, GUID_KanadePreservedAltGrave)) {
        kanaMode_ = !kanaMode_;
        if (!kanaMode_ && KanadeEngineHost::Instance().IsComposingOrCandidates() && pic) {
            kanade::KeyInput enter {};
            enter.kind = KeyKind::Enter;
            kanade::SessionOutput out = KanadeEngineHost::Instance().ProcessKey(enter);
            auto* session = new KanadeEditSession(this, pic, std::move(out));
            HRESULT hrSession = S_OK;
            pic->RequestEditSession(clientId_, session, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
            session->Release();
        }
        *pfEaten = TRUE;
        return S_OK;
    }
    *pfEaten = FALSE;
    return S_OK;
}

void KanadeTextService::EndCompositionIfNeeded(TfEditCookie ec) {
    if (composition_) {
        composition_->EndComposition(ec);
        composition_->Release();
        composition_ = nullptr;
    }
}

void KanadeTextService::ApplyOutputInEditSession(TfEditCookie ec, ITfContext* context, const kanade::SessionOutput& out) {
    if (!context) return;

    std::wstring committedW = Utf8ToWide(out.committed);
    std::wstring preeditW = Utf8ToWide(out.preedit);

    if (!committedW.empty()) {
        if (composition_) {
            ITfRange* range = nullptr;
            if (SUCCEEDED(composition_->GetRange(&range)) && range) {
                range->SetText(ec, 0, committedW.c_str(), static_cast<LONG>(committedW.size()));
                range->Collapse(ec, TF_ANCHOR_END);
                TF_SELECTION sel {};
                sel.range = range;
                sel.style.ase = TF_AE_NONE;
                sel.style.fInterimChar = FALSE;
                context->SetSelection(ec, 1, &sel);
                range->Release();
            }
            EndCompositionIfNeeded(ec);
        } else {
            ITfInsertAtSelection* insert = nullptr;
            if (SUCCEEDED(context->QueryInterface(IID_ITfInsertAtSelection, reinterpret_cast<void**>(&insert))) && insert) {
                ITfRange* range = nullptr;
                if (SUCCEEDED(insert->InsertTextAtSelection(ec, 0, committedW.c_str(), static_cast<LONG>(committedW.size()), &range)) && range) {
                    range->Collapse(ec, TF_ANCHOR_END);
                    TF_SELECTION sel {};
                    sel.range = range;
                    sel.style.ase = TF_AE_NONE;
                    sel.style.fInterimChar = FALSE;
                    context->SetSelection(ec, 1, &sel);
                    range->Release();
                }
                insert->Release();
            }
        }
    }

    if (preeditW.empty()) {
        if (composition_) {
            ITfRange* range = nullptr;
            if (SUCCEEDED(composition_->GetRange(&range)) && range) {
                range->SetText(ec, 0, L"", 0);
                range->Release();
            }
            EndCompositionIfNeeded(ec);
        }
        candidateWindow_.Hide();
        return;
    }

    if (!composition_) {
        ITfContextComposition* ctxComp = nullptr;
        ITfInsertAtSelection* insert = nullptr;
        if (SUCCEEDED(context->QueryInterface(IID_ITfContextComposition, reinterpret_cast<void**>(&ctxComp))) && ctxComp &&
            SUCCEEDED(context->QueryInterface(IID_ITfInsertAtSelection, reinterpret_cast<void**>(&insert))) && insert) {
            ITfRange* range = nullptr;
            if (SUCCEEDED(insert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &range)) && range) {
                ctxComp->StartComposition(ec, range, static_cast<ITfCompositionSink*>(this), &composition_);
                range->Release();
            }
        }
        if (insert) insert->Release();
        if (ctxComp) ctxComp->Release();
    }

    if (composition_) {
        ITfRange* range = nullptr;
        if (SUCCEEDED(composition_->GetRange(&range)) && range) {
            range->SetText(ec, 0, preeditW.c_str(), static_cast<LONG>(preeditW.size()));
            ITfRange* caretRange = nullptr;
            if (SUCCEEDED(range->Clone(&caretRange)) && caretRange) {
                caretRange->Collapse(ec, TF_ANCHOR_END);
                TF_SELECTION sel {};
                sel.range = caretRange;
                sel.style.ase = TF_AE_NONE;
                sel.style.fInterimChar = FALSE;
                context->SetSelection(ec, 1, &sel);
                caretRange->Release();
            }

            if (!out.candidates.empty()) {
                RECT rc {200, 200, 200, 224};
                ITfContextView* view = nullptr;
                if (SUCCEEDED(context->GetActiveView(&view)) && view) {
                    BOOL clipped = FALSE;
                    view->GetTextExt(ec, range, &rc, &clipped);
                    view->Release();
                }
                std::vector<std::wstring> cands;
                cands.reserve(out.candidates.size());
                for (const auto& c : out.candidates) {
                    cands.push_back(Utf8ToWide(c));
                }
                candidateWindow_.Show(cands, out.selectedIndex, Utf8ToWide(out.positionText), rc.left, rc.bottom + 4);
            } else {
                candidateWindow_.Hide();
            }
            range->Release();
        }
    }
}

STDMETHODIMP KanadeTextService::OnInitDocumentMgr(ITfDocumentMgr* /*pdim*/) { return S_OK; }
STDMETHODIMP KanadeTextService::OnUninitDocumentMgr(ITfDocumentMgr* /*pdim*/) { return S_OK; }
STDMETHODIMP KanadeTextService::OnPushContext(ITfContext* /*pic*/) { return S_OK; }
STDMETHODIMP KanadeTextService::OnPopContext(ITfContext* /*pic*/) { return S_OK; }

STDMETHODIMP KanadeTextService::OnSetFocus(ITfDocumentMgr* /*pdimFocus*/, ITfDocumentMgr* /*pdimPrevFocus*/) {
    candidateWindow_.Hide();
    KanadeEngineHost::Instance().Reset();
    return S_OK;
}

STDMETHODIMP KanadeTextService::OnCompositionTerminated(TfEditCookie /*ecWrite*/, ITfComposition* /*pComposition*/) {
    if (composition_) {
        composition_->Release();
        composition_ = nullptr;
    }
    candidateWindow_.Hide();
    KanadeEngineHost::Instance().Reset();
    return S_OK;
}

}  // namespace kanade_win
