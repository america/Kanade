#include <windows.h>
#include <msctf.h>
#include <olectl.h>
#include <string>

#include "KanadeGuids.h"
#include "KanadeTextService.h"

HINSTANCE g_hInst = nullptr;
LONG g_dllRefCount = 0;

namespace {

constexpr LANGID kJapaneseLangId = MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT);
constexpr const wchar_t* kProfileDesc = L"Kanade";

std::wstring GuidToString(REFGUID guid) {
    wchar_t buf[64] = {};
    StringFromGUID2(guid, buf, 64);
    return buf;
}

class KanadeClassFactory : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        *ppvObj = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppvObj = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&g_dllRefCount); }
    STDMETHODIMP_(ULONG) Release() override { return InterlockedDecrement(&g_dllRefCount); }

    STDMETHODIMP CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        *ppvObj = nullptr;
        if (pUnkOuter != nullptr) return CLASS_E_NOAGGREGATION;

        auto* svc = new (std::nothrow) kanade_win::KanadeTextService();
        if (!svc) return E_OUTOFMEMORY;
        HRESULT hr = svc->QueryInterface(riid, ppvObj);
        svc->Release();
        return hr;
    }

    STDMETHODIMP LockServer(BOOL fLock) override {
        if (fLock) InterlockedIncrement(&g_dllRefCount);
        else InterlockedDecrement(&g_dllRefCount);
        return S_OK;
    }
};

KanadeClassFactory g_classFactory;

const GUID kCategories[] = {
    GUID_TFCAT_TIP_KEYBOARD,
    GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
    GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT,
    GUID_TFCAT_TIPCAP_UIELEMENTENABLED,
    GUID_TFCAT_TIPCAP_COMLESS,
};

}  // namespace

BOOL WINAPI DllMain(HINSTANCE hInstance, DWORD dwReason, LPVOID /*lpReserved*/) {
    if (dwReason == DLL_PROCESS_ATTACH) {
        g_hInst = hInstance;
        DisableThreadLibraryCalls(hInstance);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    if (!IsEqualCLSID(rclsid, CLSID_KanadeTextService)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    return g_classFactory.QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow() {
    return (g_dllRefCount == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer() {
    wchar_t modulePath[MAX_PATH] = {};
    if (GetModuleFileNameW(g_hInst, modulePath, MAX_PATH) == 0) {
        return E_FAIL;
    }

    std::wstring clsidKey = L"CLSID\\" + GuidToString(CLSID_KanadeTextService);
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, clsidKey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return E_FAIL;
    }
    RegSetValueExW(hKey, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(kProfileDesc),
                   static_cast<DWORD>((wcslen(kProfileDesc) + 1) * sizeof(wchar_t)));

    HKEY hInproc = nullptr;
    if (RegCreateKeyExW(hKey, L"InprocServer32", 0, nullptr, 0, KEY_WRITE, nullptr, &hInproc, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hInproc, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(modulePath),
                       static_cast<DWORD>((wcslen(modulePath) + 1) * sizeof(wchar_t)));
        constexpr const wchar_t* kModel = L"Apartment";
        RegSetValueExW(hInproc, L"ThreadingModel", 0, REG_SZ, reinterpret_cast<const BYTE*>(kModel),
                       static_cast<DWORD>((wcslen(kModel) + 1) * sizeof(wchar_t)));
        RegCloseKey(hInproc);
    }
    RegCloseKey(hKey);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    ITfInputProcessorProfileMgr* profileMgr = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_ITfInputProcessorProfileMgr, reinterpret_cast<void**>(&profileMgr));
    if (SUCCEEDED(hr) && profileMgr) {
        hr = profileMgr->RegisterProfile(
            CLSID_KanadeTextService,
            kJapaneseLangId,
            GUID_KanadeProfile,
            kProfileDesc,
            static_cast<ULONG>(wcslen(kProfileDesc)),
            modulePath,
            static_cast<ULONG>(wcslen(modulePath)),
            0, nullptr, 0, TRUE, 0);
        profileMgr->Release();
    }

    ITfCategoryMgr* catMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_ITfCategoryMgr, reinterpret_cast<void**>(&catMgr))) && catMgr) {
        for (const auto& cat : kCategories) {
            catMgr->RegisterCategory(CLSID_KanadeTextService, cat, CLSID_KanadeTextService);
        }
        catMgr->Release();
    }

    CoUninitialize();
    return SUCCEEDED(hr) ? S_OK : hr;
}

STDAPI DllUnregisterServer() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    ITfCategoryMgr* catMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_ITfCategoryMgr, reinterpret_cast<void**>(&catMgr))) && catMgr) {
        for (const auto& cat : kCategories) {
            catMgr->UnregisterCategory(CLSID_KanadeTextService, cat, CLSID_KanadeTextService);
        }
        catMgr->Release();
    }

    ITfInputProcessorProfileMgr* profileMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_ITfInputProcessorProfileMgr, reinterpret_cast<void**>(&profileMgr))) && profileMgr) {
        profileMgr->UnregisterProfile(CLSID_KanadeTextService, kJapaneseLangId, GUID_KanadeProfile, 0);
        profileMgr->Release();
    }

    CoUninitialize();

    std::wstring clsidKey = L"CLSID\\" + GuidToString(CLSID_KanadeTextService);
    RegDeleteTreeW(HKEY_CLASSES_ROOT, clsidKey.c_str());
    return S_OK;
}
