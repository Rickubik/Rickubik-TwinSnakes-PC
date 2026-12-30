// The Edge WebView2 runtime by hand (case_web.cpp): the few interfaces of its that are used, by the places of their
// functions, and what it calls back of ours. No SDK and no loader of Microsoft's: the runtime every Windows has.
#pragma once
#include <functional>
#include <string>

#include <windows.h>
// (after it)
#include <objbase.h>
#include <objidl.h>

namespace rt::gfx::menu_impl::cxwv {

struct Color {
    BYTE A, R, G, B;
};
#define CXS(n) virtual HRESULT STDMETHODCALLTYPE s##n() = 0;
// clang-format off: it moves one of these slots to another line at every run
struct ISettings : IUnknown {  // ICoreWebView2Settings
    CXS(0)
    CXS(1) CXS(2) CXS(3) CXS(4) CXS(5) CXS(6) virtual HRESULT STDMETHODCALLTYPE put_IsStatusBarEnabled(BOOL) = 0;  // 7
    CXS(8)
    virtual HRESULT STDMETHODCALLTYPE put_AreDevToolsEnabled(BOOL) = 0;  // 9
    CXS(10)
    virtual HRESULT STDMETHODCALLTYPE put_AreDefaultContextMenusEnabled(BOOL) = 0;  // 11
    CXS(12) CXS(13) CXS(14) virtual HRESULT STDMETHODCALLTYPE put_IsZoomControlEnabled(BOOL) = 0;  // 15
};
struct IWebView : IUnknown {  // ICoreWebView2
    virtual HRESULT STDMETHODCALLTYPE get_Settings(ISettings**) = 0;  // 0
    CXS(1)
    virtual HRESULT STDMETHODCALLTYPE Navigate(LPCWSTR) = 0;  // 2
    CXS(3)
    CXS(4) CXS(5) CXS(6) CXS(7) CXS(8) CXS(9) CXS(10) CXS(11) CXS(12) CXS(13) CXS(14) CXS(15) CXS(16) CXS(17) CXS(18)
        CXS(19) CXS(20) CXS(21) CXS(22) CXS(23) CXS(24) CXS(25) CXS(26) virtual HRESULT STDMETHODCALLTYPE
        CapturePreview(int format, IStream*, IUnknown* handler) = 0;  // 27
    CXS(28)
    virtual HRESULT STDMETHODCALLTYPE PostWebMessageAsJson(LPCWSTR) = 0;  // 29
    CXS(30) CXS(31) CXS(32) CXS(33) virtual HRESULT STDMETHODCALLTYPE get_BrowserProcessId(UINT32*) = 0;  // 34
    CXS(35)
    CXS(36) CXS(37) CXS(38) CXS(39) CXS(40) CXS(41) CXS(42) CXS(43) CXS(44) virtual HRESULT STDMETHODCALLTYPE
        get_DocumentTitle(LPWSTR*) = 0;  // 45
};
struct IController : IUnknown {  // ICoreWebView2Controller
    CXS(0)
    virtual HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL) = 0;  // 1
    CXS(2)
    virtual HRESULT STDMETHODCALLTYPE put_Bounds(RECT) = 0;  // 3
    CXS(4)
    CXS(5) CXS(6) CXS(7) CXS(8) CXS(9) CXS(10) CXS(11) CXS(12) CXS(13) CXS(14) CXS(15) CXS(16) CXS(17) CXS(18)
        CXS(19) virtual HRESULT STDMETHODCALLTYPE NotifyParentWindowPositionChanged() = 0;  // 20
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;  // 21
    virtual HRESULT STDMETHODCALLTYPE get_CoreWebView2(IWebView**) = 0;  // 22
};
struct IController2 : IController {  // ICoreWebView2Controller2
    virtual HRESULT STDMETHODCALLTYPE get_DefaultBackgroundColor(Color*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_DefaultBackgroundColor(Color) = 0;
};
struct IEnv : IUnknown {  // ICoreWebView2Environment
    virtual HRESULT STDMETHODCALLTYPE CreateCoreWebView2Controller(HWND parent, IUnknown* handler) = 0;  // 0
    CXS(1)
    virtual HRESULT STDMETHODCALLTYPE get_BrowserVersionString(LPWSTR*) = 0;  // 2
};
// clang-format on
#undef CXS
constexpr GUID kController2{0xC979903E, 0xD4CA, 0x4228, {0x92, 0xEB, 0x47, 0xEE, 0x3F, 0xA9, 0x6E, 0xAB}};
constexpr GUID kOptions{0x2FDE08A8, 0x1E9A, 0x4766, {0x8C, 0x05, 0x95, 0xA9, 0xCE, 0xB9, 0xD1, 0xC5}};
constexpr GUID kEnvDone{0x4E8A3389, 0xC9D8, 0x4BD2, {0xB6, 0xB5, 0x12, 0x4F, 0xEE, 0x6C, 0xC1, 0x4D}};
constexpr GUID kCtlDone{0x6C4819F3, 0xC9B7, 0x4260, {0x81, 0x27, 0xC9, 0xF5, 0xBD, 0xE7, 0xF6, 0x8C}};
constexpr GUID kShotDone{0x697E05E9, 0x3D8F, 0x45FA, {0x96, 0xF4, 0x8F, 0xFE, 0x1E, 0xDE, 0xDA, 0xF5}};
constexpr GUID kUnknown{0x00000000, 0x0000, 0x0000, {0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46}};

// What the browser calls of ours it calls by its place in the table of virtual functions, as COM does: each of these is
// declared in an interface, in the order of Microsoft's, and only then answered. (2.1.15 had them as plain functions of the
// two structs, nothing at those places, and the game closed as the menu's GAME page came up.) tests/webview-calls
struct IDone : IUnknown {  // every ...CompletedHandler: Invoke(HRESULT, arg)
    virtual HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, IUnknown* arg) = 0;
};
struct IOptions : IUnknown {  // ICoreWebView2EnvironmentOptions
    virtual HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Language(LPWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL) = 0;
};

// a completion handler (the capture's Invoke has no arg: the register is ignored)
struct Handler final : IDone {
    LONG ref = 1;
    GUID iid;
    std::function<void(HRESULT, IUnknown*)> fn;
    Handler(const GUID& i, std::function<void(HRESULT, IUnknown*)> f) : iid(i), fn(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** o) override {
        if (IsEqualGUID(r, kUnknown) || IsEqualGUID(r, iid)) {
            *o = this;
            AddRef();
            return S_OK;
        }
        *o = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&ref);
        if (!n) delete this;
        return ULONG(n);
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, IUnknown* arg) override {
        if (fn) fn(hr, arg);
        return S_OK;
    }
};

LPWSTR dupw(const std::wstring& s) {
    auto* p = static_cast<LPWSTR>(CoTaskMemAlloc((s.size() + 1) * sizeof(wchar_t)));
    if (p) memcpy(p, s.c_str(), (s.size() + 1) * sizeof(wchar_t));
    return p;
}

// ICoreWebView2EnvironmentOptions: the browser's arguments (only this interface is answered: the runtime takes
// defaults for the later ones)
struct Options final : IOptions {
    LONG ref = 1;
    std::wstring args;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** o) override {
        if (IsEqualGUID(r, kUnknown) || IsEqualGUID(r, kOptions)) {
            *o = this;
            AddRef();
            return S_OK;
        }
        *o = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&ref);
        if (!n) delete this;
        return ULONG(n);
    }
    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* v) override {
        *v = dupw(args);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* v) override {
        *v = dupw(L"");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* v) override {
        *v = dupw(L"86.0.616.0");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* v) override {
        *v = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL) override { return S_OK; }
};

}  // namespace rt::gfx::menu_impl::cxwv
