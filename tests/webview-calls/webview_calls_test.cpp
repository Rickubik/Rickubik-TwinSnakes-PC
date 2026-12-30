// cl /std:c++20 /EHsc /I game/src/runtime/gfx tests/webview-calls/webview_calls_test.cpp ole32.lib
// The Edge WebView2 runtime knows what is ours only by the places of the functions in its table (COM). Here they are called
// as it calls them. In 2.1.15 there was nothing at those places, and the game closed as the menu's GAME page came up.
#include "webview2_calls.h"

#include <cstdio>

using namespace rt::gfx::menu_impl;

static int bad = 0, done = 0;
static void want(bool ok, const char* what) {
    done++;
    if (!ok) bad++, printf("FAILS: %s\n", what);
}

// how many functions the table of an object has, up to `most`: each is code of this program
static int places(IUnknown* o, int most) {
    void** const table = *reinterpret_cast<void***>(o);
    int n = 0;
    MEMORY_BASIC_INFORMATION m{};
    while (n < most && VirtualQuery(table[n], &m, sizeof m) && (m.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ))) n++;
    return n;
}
template <typename... A>
static HRESULT call(IUnknown* o, int place, A... a) {
    using F = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, A...);
    return reinterpret_cast<F>((*reinterpret_cast<void***>(o))[place])(o, a...);
}

int main() {
    auto* const o = new cxwv::Options;
    o->args = L"--one --two";
    // ICoreWebView2EnvironmentOptions: IUnknown's three, then eight
    want(places(o, 11) == 11, "the options: eleven functions");
    if (!bad) {
        IUnknown* as = nullptr;
        want(o->QueryInterface(cxwv::kOptions, reinterpret_cast<void**>(&as)) == S_OK && as,
             "the options, by their id");
        LPWSTR s = nullptr;
        want(call(as, 3, &s) == S_OK && s && std::wstring(s) == L"--one --two", "3: the browser's arguments");
        CoTaskMemFree(s);
        want(call(as, 5, &s) == S_OK && s && !*s, "5: no language of ours");
        CoTaskMemFree(s);
        want(call(as, 7, &s) == S_OK && s && std::wstring(s) == L"86.0.616.0", "7: the oldest browser that will do");
        CoTaskMemFree(s);
        BOOL sso = TRUE;
        want(call(as, 9, &sso) == S_OK && !sso, "9: no signing in");
        want(call(as, 4, L"x") == S_OK && call(as, 6, L"x") == S_OK && call(as, 8, L"x") == S_OK &&
                 call(as, 10, TRUE) == S_OK,
             "4, 6, 8, 10: set by nobody");
        want(as->Release() == 1, "the options are held once again");
        IUnknown* later = nullptr;
        want(o->QueryInterface(cxwv::kController2, reinterpret_cast<void**>(&later)) == E_NOINTERFACE && !later,
             "no later interface of theirs");
    }
    // every ...CompletedHandler: IUnknown's three, then Invoke
    int came = 0;
    auto* const h = new cxwv::Handler(cxwv::kEnvDone, [&](HRESULT hr, IUnknown* a) { came += hr == E_FAIL && a == o; });
    want(places(h, 4) == 4, "a handler: four functions");
    if (!bad) {
        IUnknown* as = nullptr;
        want(h->QueryInterface(cxwv::kEnvDone, reinterpret_cast<void**>(&as)) == S_OK && as, "the handler, by its id");
        want(call(as, 3, HRESULT(E_FAIL), static_cast<IUnknown*>(o)) == S_OK && came == 1,
             "3: told once, of what came");
        want(as->Release() == 1, "the handler is held once again");
    }
    want(h->Release() == 0 && o->Release() == 0, "both go");
    printf("%d checks, %d failures\n", done, bad);
    return bad != 0;
}
