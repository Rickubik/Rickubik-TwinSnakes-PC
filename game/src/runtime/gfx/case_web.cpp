// The case opens INSIDE the game's window (WebView2, below: case collection in the
// game's window); the Edge app window here stays as an alternative (MGSTT_CASE_HOST=edge / MGSTT_CASE_CX=0) and as the
// fallback where there is no WebView2 runtime. Its three entry points are caseEdgeOpen / caseEdgeActive /
// caseEdgeFrame; caseWebOpen / caseWebActive / caseWebFrame choose.
// the web game-case collection as the game's case viewer (its own file: windows.h stays out of the
// rest of the menu).
//
// requirements,
// with the controller (sticks turned round wind the discs: green sparks, a coin spin as strong as the winding), the
// medal at once and gone on the next start, sounds on everything. The collection is a three.js page (bloom, shadows,
// the arena's physics, its procedural sound): Edge's engine (on every Windows 10/11) draws it, in a window of its own
// with no frame or browser bar, laid exactly over the game's picture and owned by the game's window (it stays over
// it, moves with it). The page ships in Data\caixa3d ( index-mgstt.html, viewer-mgstt.js
// - the viewer + our controller part). The game sits paused under the menu meanwhile.
// It closes on B / Esc / its X (the page sets its title to "MGSTT:FECHAR"), or when its window goes.
// MGSTT_CASE_WEB=0: the earlier built-in viewer (case_viewer.cpp) - also where there is no Edge or no Data\caixa3d.
// MGSTT_CASE3D_DIR: the page's folder. Tests: MGSTT_CASE_SHOTS=<dir> saves the viewer's window every 2 s (case_<s>.bmp),
// MGSTT_CASE_CLOSE_AT=<s> closes it that long after it opened.
// the
// page (a 32 MB case, 4K textures: 6-13 s to draw) is started hidden as soon as the menu's Game page is up, and kept
// hidden between openings (released when the menu closes): the case opens at once. Under it while it comes and goes,
// a veil in the page's own colour fades in / out (0.22 s) with a spinner after 0.3 s - no black screen; the page's
// browser process is watched (gone: the veil fades the menu back). The game's mouse is sent to the page too (used
// only when the page gets none of its own). MGSTT_CASE_PREWARM=0 / MGSTT_CASE_KEEP=0: no early start / no keeping
// (alternatives). Tests: MGSTT_CASE_PREWARM_AT=<s> the hidden start, MGSTT_CASE_AT2=<s> the case asked for again; the
// pad script's MOUSE / CIRCULO lines play the mouse as Windows messages to the page's window.
#include "menu_internal.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <filesystem>
#include <string>

namespace rt::gfx {
namespace menu_impl {

struct CaseWeb {
    bool active = false;
    PROCESS_INFORMATION pi{};
    HWND hwnd = nullptr;
    DWORD hwndPid = 0;
    u64 openedTicks = 0, lastShot = 0;
    RECT placed{};
    bool closing = false;
    u64 closingTicks = 0;
} s_web;

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::filesystem::path caseWebDir() {
    if (const char* e = rt::envGet("MGSTT_CASE3D_DIR"); e && *e) return u8path(e);
    const char* base = SDL_GetBasePath();
    const std::filesystem::path b = u8path(base ? base : "");
    for (const auto& p : {b / ".." / "Data" / "caixa3d", b / "caixa3d"}) {
        std::error_code ec;
        if (std::filesystem::exists(p / "index-mgstt.html", ec)) return std::filesystem::weakly_canonical(p, ec);
    }
    return {};
}

std::wstring edgePath() {
    for (const char* env : {"ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA"}) {
        const char* root = rt::envGet(env);
        if (!root) continue;
        const std::filesystem::path p = u8path(root) / "Microsoft" / "Edge" / "Application" / "msedge.exe";
        std::error_code ec;
        if (std::filesystem::exists(p, ec)) return p.wstring();
    }
    return {};
}

HWND gameHwnd() {
    if (SDL_Window* w = aurora_get_window())
        return static_cast<HWND>(
            SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    return nullptr;
}

std::wstring titleOf(HWND h) {
    wchar_t t[128] = {};
    GetWindowTextW(h, t, 127);
    return t;
}

// the page's window: Chromium's top-level window titled "MGSTT..." (mgstt-lang.js sets it at once)
BOOL CALLBACK findPage(HWND h, LPARAM out) {
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 63);
    if (wcscmp(cls, L"Chrome_WidgetWin_1") != 0) return TRUE;
    if (titleOf(h).rfind(L"MGSTT", 0) != 0) return TRUE;
    *reinterpret_cast<HWND*>(out) = h;
    return FALSE;
}

// the game's picture on the screen (its client area)
RECT gameScreenRect(HWND game) {
    RECT r{};
    GetClientRect(game, &r);
    POINT a{r.left, r.top}, b{r.right, r.bottom};
    ClientToScreen(game, &a);
    ClientToScreen(game, &b);
    return RECT{a.x, a.y, b.x, b.y};
}

// Edge's
// app window draws its own caption inside its client area (taking WS_CAPTION away does not remove it): the page's own
// area is its render widget (a child window). The window is laid so that THAT area covers the game's picture, and a
// window region cuts everything else away (the caption, the borders). MGSTT_CASE_CROP=0: the whole window as before.
BOOL CALLBACK findContent(HWND h, LPARAM out) {
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 63);
    if (wcscmp(cls, L"Chrome_RenderWidgetHostHWND") != 0 || !IsWindowVisible(h)) return TRUE;
    *reinterpret_cast<HWND*>(out) = h;
    return FALSE;
}

// the page's area inside its window: the edges' widths (left, top, right, bottom); false: not known yet
bool contentInsets(RECT& in) {
    HWND c = nullptr;
    EnumChildWindows(s_web.hwnd, findContent, LPARAM(&c));
    RECT w{}, r{};
    if (!c || !GetWindowRect(s_web.hwnd, &w) || !GetWindowRect(c, &r) || r.right <= r.left || r.bottom <= r.top)
        return false;
    in = RECT{r.left - w.left, r.top - w.top, w.right - r.right, w.bottom - r.bottom};
    // (a page that is not laid out yet, or a child that is not the page: nothing that big is a caption)
    return in.left >= 0 && in.top >= 0 && in.right >= 0 && in.bottom >= 0 && in.top < 200 && in.left < 100;
}

void place(HWND game) {
    if (!s_web.hwnd || !game) return;
    static const bool crop = !rt::envGet("MGSTT_CASE_CROP") || atoi(rt::envGet("MGSTT_CASE_CROP")) != 0;
    const RECT g = gameScreenRect(game);
    RECT in{};
    if (crop && !contentInsets(in)) in = RECT{};
    const RECT want{g.left - in.left, g.top - in.top, g.right + in.right, g.bottom + in.bottom};
    if (EqualRect(&want, &s_web.placed)) return;
    s_web.placed = want;
    SetWindowPos(s_web.hwnd, HWND_TOP, want.left, want.top, want.right - want.left, want.bottom - want.top,
                 SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (crop) {
        // the region in the window's own coordinates: exactly the page's area (the window takes the region over)
        SetWindowRgn(s_web.hwnd,
                     CreateRectRgn(in.left, in.top, in.left + (g.right - g.left), in.top + (g.bottom - g.top)), TRUE);
        static RECT told{-1, -1, -1, -1};
        if (!EqualRect(&told, &in)) {
            told = in;
            logf("menu", "case collection: page area %ld,%ld,%ld,%ld inside its window (the rest cut away)", in.left,
                 in.top, in.right, in.bottom);
        }
    }
}

// test: the viewer's window as it shows (PrintWindow takes it also off screen)
void shot(const char* dir) {
    RECT r{};
    GetClientRect(s_web.hwnd, &r);
    const int w = r.right, h = r.bottom;
    if (w <= 0 || h <= 0) return;
    HDC wdc = GetDC(s_web.hwnd), mdc = CreateCompatibleDC(wdc);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mdc, bmp);
    PrintWindow(s_web.hwnd, mdc, 2 /* PW_RENDERFULLCONTENT */);
    GdiFlush();
    char name[64];
    snprintf(name, sizeof name, "/case_%05.1f.bmp", double(SDL_GetTicks() - s_web.openedTicks) / 1000.0);
    if (FILE* f = fopen((std::string(dir) + name).c_str(), "wb")) {
        const int stride = (w * 3 + 3) & ~3;
        BITMAPFILEHEADER fh{};
        fh.bfType = 0x4D42;
        fh.bfOffBits = sizeof fh + sizeof bi.bmiHeader;
        fh.bfSize = fh.bfOffBits + DWORD(stride) * DWORD(h);
        fwrite(&fh, sizeof fh, 1, f);
        fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f);
        fwrite(bits, size_t(stride), size_t(h), f);
        fclose(f);
    }
    SelectObject(mdc, old);
    DeleteObject(bmp);
    DeleteDC(mdc);
    ReleaseDC(s_web.hwnd, wdc);
}

void finish(const char* why) {
    logf("menu", "case collection closed (%s) after %.1f s", why, double(SDL_GetTicks() - s_web.openedTicks) / 1000.0);
    if (s_web.hwndPid) {
        if (HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, s_web.hwndPid)) {
            TerminateProcess(p, 0);
            CloseHandle(p);
        }
    }
    if (s_web.pi.hProcess) {
        TerminateProcess(s_web.pi.hProcess, 0);
        CloseHandle(s_web.pi.hProcess);
        CloseHandle(s_web.pi.hThread);
    }
    s_web = CaseWeb{};
    if (HWND g = gameHwnd()) SetForegroundWindow(g);
}

}  // namespace menu_impl

namespace menu_impl {

bool caseEdgeOpen() {
    static const bool off = rt::envGet("MGSTT_CASE_WEB") && atoi(rt::envGet("MGSTT_CASE_WEB")) == 0;
    if (off || s_web.active) return s_web.active;
    const std::filesystem::path dir = caseWebDir();
    const std::wstring edge = edgePath();
    HWND game = gameHwnd();
    if (dir.empty() || edge.empty() || !game) {
        logf("menu", "case collection: %s; the built-in viewer instead",
             dir.empty()    ? "no Data\\caixa3d"
             : edge.empty() ? "no Edge"
                            : "no window");
        return false;
    }
    const auto page = (dir / "index-mgstt.html").generic_u8string();
    std::string url = "file:///" + std::string(page.begin(), page.end()) + "?lang=" + settings::languageNow();
    for (size_t i = 0; (i = url.find(' ', i)) != std::string::npos;) url.replace(i, 1, "%20");
    const RECT r = gameScreenRect(game);
    const std::filesystem::path profile = u8path(mods::userDir()) / "caixa3d-edge";
    wchar_t size[96];
    swprintf(size, 96, L" --window-position=%ld,%ld --window-size=%ld,%ld", r.left, r.top, r.right - r.left,
             r.bottom - r.top);
    std::wstring cmd =
        L"\"" + edge + L"\" --app=\"" + widen(url) + L"\" --user-data-dir=\"" + profile.wstring() +
        L"\" --no-first-run --no-default-browser-check --allow-file-access-from-files"
        L" --autoplay-policy=no-user-gesture-required --disable-sync --disable-extensions"
        L" --disable-features=Translate,msEdgeSidebarV2,msUndersideButton,EdgeCollections,CalculateNativeWinOcclusion"
        L" --disable-backgrounding-occluded-windows --disable-renderer-backgrounding" +
        size;
    // the game silent (volume 0, or a test's MGSTT_NO_AUDIO): the case too
    if (settings::get().volume == 0 || (rt::envGet("MGSTT_NO_AUDIO") && atoi(rt::envGet("MGSTT_NO_AUDIO")) != 0))
        cmd += L" --mute-audio";
    // MGSTT_CASE_CDP=<port>: Edge's DevTools port, so a test captures the page exactly as it
    // renders over the game (PrintWindow gives black for Edge's GPU window). Without it nothing changes.
    if (const char* cdp = rt::envGet("MGSTT_CASE_CDP"); cdp && atoi(cdp) > 0)
        cmd += L" --remote-debugging-port=" + std::to_wstring(atoi(cdp));
    STARTUPINFOW si{};
    si.cb = sizeof si;
    // Edge in a job that dies with the game: the game closed (or crashed) with the case open
    // left Edge's processes running (21 left). MGSTT_CASE_JOB=0: as before.
    static const bool useJob = !rt::envGet("MGSTT_CASE_JOB") || atoi(rt::envGet("MGSTT_CASE_JOB")) != 0;
    static HANDLE job = nullptr;
    if (useJob && !job) {
        job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job && !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li)) {
            CloseHandle(job);
            job = nullptr;
        }
    }
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, job ? CREATE_SUSPENDED : 0, nullptr, nullptr, &si,
                        &s_web.pi)) {
        logf("menu", "case collection: Edge did not start (%lu); the built-in viewer instead", GetLastError());
        s_web = CaseWeb{};
        return false;
    }
    if (job) {
        const bool in = AssignProcessToJobObject(job, s_web.pi.hProcess) != 0;
        ResumeThread(s_web.pi.hThread);
        logf("menu", "case collection: Edge %s the game's job (closes with the game)", in ? "in" : "NOT in");
    }
    s_web.active = true;
    s_web.openedTicks = SDL_GetTicks();
    logf("menu", "case collection opened: %s", url.c_str());
    return true;
}

bool caseEdgeActive() { return s_web.active; }

// every frame while it is open (menuDraw, instead of the menu): its window found, laid over the game, closed
void caseEdgeFrame() {
    if (!s_web.active) return;
    HWND game = gameHwnd();
    const u64 now = SDL_GetTicks();
    if (!s_web.hwnd) {
        HWND h = nullptr;
        EnumWindows(findPage, LPARAM(&h));
        if (h) {
            s_web.hwnd = h;
            GetWindowThreadProcessId(h, &s_web.hwndPid);
            // a plain window over the game's picture: no frame, owned by the game's window (above it, not the desktop)
            LONG_PTR st = GetWindowLongPtrW(h, GWL_STYLE);
            st &= ~LONG_PTR(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
            SetWindowLongPtrW(h, GWL_STYLE, st | WS_POPUP | WS_VISIBLE);
            LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
            SetWindowLongPtrW(h, GWL_EXSTYLE, ex & ~LONG_PTR(WS_EX_APPWINDOW));
            if (game) SetWindowLongPtrW(h, GWLP_HWNDPARENT, LONG_PTR(game));
            s_web.placed = RECT{};
            place(game);
            SetForegroundWindow(h);
            logf("menu", "case collection window found after %.1f s", double(now - s_web.openedTicks) / 1000.0);
        } else if (now - s_web.openedTicks > 20000) {
            finish("its window never came");
            return;
        }
    }
    if (s_web.hwnd) {
        if (!IsWindow(s_web.hwnd)) {
            finish("its window went");
            return;
        }
        if (titleOf(s_web.hwnd).rfind(L"MGSTT:FECHAR", 0) == 0) {
            finish("closed by the player");
            return;
        }
        place(game);
        if (const char* dir = rt::envGet("MGSTT_CASE_SHOTS"); dir && *dir && now - s_web.lastShot >= 2000) {
            s_web.lastShot = now;
            shot(dir);
        }
    }
    if (const char* at = rt::envGet("MGSTT_CASE_CLOSE_AT"); at && now - s_web.openedTicks >= u64(atof(at) * 1000.0)) {
        finish("test");
        return;
    }
}

}  // namespace menu_impl
}  // namespace rt::gfx

// ===== the case INSIDE the game's window: WebView2, the game's controller, the music =====
// Requirements: it works with the controller; its theme plays 6% lower; in the disc battle the theme fades out
// before Encounter starts, and when the battle ends Encounter fades out and the music that was playing fades back in.
// Why an embedded WebView2 (and not the Edge app window above, nor the page drawn offscreen into our frame, nor the
// built-in ImGui viewer):
//  - a WebView2 controller is a CHILD window of the game's own window: no top-level window, no frame or caption to
//    cut away, no taskbar entry, no focus taken from the game, nothing placed over the game each frame (it moves and
//    resizes with it by construction); it stays hidden (black background) until the page says it has drawn the case,
//    so nothing blinks;
//  - the host speaks to the page directly (PostWebMessageAsJson): the game's own SDL controllers (every pad SDL knows,
//    with the game's mappings and the test's virtual one) go to the page every frame - the browser's Gamepad API only
//    sees a pad while the browser window has the focus, which the old window lost to the game; the page answers
//    through its title (MGSTT[:PRONTO][:BATALHA][:ENC], MGSTT:FECHAR);
//  - the WebView2 runtime ships with Windows 10/11 (the Edge engine the page was made for: three.js, bloom,
//    rapier, WebAudio), so the page runs 1:1; drawing it offscreen into our frame would copy a 4K picture per frame
//    through the CPU (DevTools screencast, JPEG) and lose its frame pacing; the ImGui viewer has none of the collection.
// No WebView2 SDK on the build machine: the runtime's EmbeddedBrowserWebView.dll is called directly, as the loader
// does, and only the vtable slots used are declared - their order and IIDs checked against the published interop
// (Microsoft.Web.WebView2.Core.dll's Raw interfaces, Visual Studio 18).
// MGSTT_CASE_HOST=edge: the Edge app window above; MGSTT_CASE_CX=0: that window and the page's earlier logic
// and music (?cx=0); MGSTT_CASE_WEB=0: the built-in viewer. No WebView2 runtime: the Edge window, as before.
// Tests: MGSTT_CASE_SHOTS=<dir> (the page every 2 s through CapturePreview, case_<s>.png), MGSTT_CASE_CLOSE_AT=<s>, MGSTT_CASE_PAD_SCRIPT=<file> (a virtual SDL controller played from the
// moment the page shows: "<s> PAD <sdl button> [held s]", "<s> GIRO <l|r> <turns> <turns/s> <+1|-1>",
// "<s> EIXO <l|r> <x> <y> <s>", "<s> FECHAR").
#include <objbase.h>
#include <tlhelp32.h>
#include <unknwn.h>
#include <functional>
#include <set>
#include <vector>

namespace rt::gfx {
namespace menu_impl {
namespace cxwv {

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

// a completion handler: IUnknown + Invoke(HRESULT, arg) (the capture's Invoke has no arg: the register is ignored)
struct Handler final : IUnknown {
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
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, IUnknown* arg) {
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
struct Options final : IUnknown {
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
    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR* v) {
        *v = dupw(args);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR) { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* v) {
        *v = dupw(L"");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR) { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR* v) {
        *v = dupw(L"86.0.616.0");
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR) { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL* v) {
        *v = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL) { return S_OK; }
};

// the newest WebView2 runtime: <root>\Microsoft\EdgeWebView\Application\<version>\EBWebView\x64\EmbeddedBrowserWebView.dll
std::filesystem::path runtimeDll() {
    if (const char* e = rt::envGet("MGSTT_CASE_WV2_DLL"); e && *e) return u8path(e);
    std::filesystem::path best;
    std::vector<int> bestV;
    for (const char* env : {"ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA"}) {
        const char* root = rt::envGet(env);
        if (!root) continue;
        std::error_code ec;
        const auto app = u8path(root) / "Microsoft" / "EdgeWebView" / "Application";
        for (const auto& d : std::filesystem::directory_iterator(app, ec)) {
            const auto dll = d.path() / "EBWebView" / "x64" / "EmbeddedBrowserWebView.dll";
            std::error_code ec2;
            if (!std::filesystem::exists(dll, ec2)) continue;
            std::vector<int> v;
            const std::string name = d.path().filename().string();
            for (size_t i = 0; i < name.size();) {
                v.push_back(atoi(name.c_str() + i));
                const size_t dot = name.find('.', i);
                if (dot == std::string::npos) break;
                i = dot + 1;
            }
            if (best.empty() || v > bestV) best = dll, bestV = v;
        }
    }
    return best;
}

}  // namespace cxwv

struct CaseWv {
    bool active = false, shown = false, failed = false, closing = false;
    cxwv::IEnv* env = nullptr;
    cxwv::IController* ctl = nullptr;
    cxwv::IWebView* wv = nullptr;
    HWND parent = nullptr;
    RECT bounds{};
    u64 openedTicks = 0, shownTicks = 0, lastShot = 0, closingTicks = 0, proofAt = 0;
    std::wstring title;
    std::string url;
    bool battle = false, enc = false;
    int proofs = 0;
    // the page lives on hidden: started early (prewarm, the menu's Game page) and kept between
    // openings; live = the WebView exists or is coming (active or not)
    bool live = false, reopenWait = false, readyLogged = false, prewarmed = false;
    u64 createdTicks = 0, parkedTicks = 0, menuGoneTicks = 0, watchTicks = 0;
    HANDLE proc = nullptr;
    float mx = -1.f, my = -1.f;
    int mb = 0;
    std::string why;
} s_wv;
bool s_cxWarmGaveUp = false;  // (prewarm failed once: no more tries this run)
float s_cxTheme = 1.f;  // the theme's level (1 = playing; 0 = faded out for the battle)
bool s_cxThemeWasOut = false;
u64 s_cxThemeT0 = 0;

bool cxOld() {
    static const bool off = rt::envGet("MGSTT_CASE_CX") && atoi(rt::envGet("MGSTT_CASE_CX")) == 0;
    return off;
}
bool cxEdgeHost() {
    static const bool edge =
        cxOld() || (rt::envGet("MGSTT_CASE_HOST") && !strcmp(rt::envGet("MGSTT_CASE_HOST"), "edge"));
    return edge;
}
double cxSecs(u64 since) { return double(SDL_GetTicks() - since) / 1000.0; }

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// the page's title, read back: its tokens
void cxTitle(const std::wstring& t, const char* who) {
    if (t == s_wv.title) return;
    s_wv.title = t;
    const bool battle = t.find(L":BATALHA") != std::wstring::npos, enc = t.find(L":ENC") != std::wstring::npos;
    logf("menu", "case page (%s): title %s at %.2f s%s%s", who, narrow(t).c_str(),
         cxSecs(s_wv.openedTicks ? s_wv.openedTicks : 1),
         battle && !s_wv.battle ? " - the CD battle: the theme fades out" : "",
         enc && !s_wv.enc   ? " - the page's Encounter is playing"
         : !enc && s_wv.enc ? " - the Encounter is fading out"
                            : "");
    s_wv.battle = battle;
    s_wv.enc = enc;
}

// --- the controllers: every pad SDL knows (the strongest stick wins, buttons OR-ed), the keyboard while the game
// has it; the standard Gamepad mapping (0 A, 1 B, 2 X, 3 Y, 4 LB, 5 RB, 6 LT, 7 RT, 8 View, 9 Start, 10 LS, 11 RS,
// 12-15 d-pad, 16 Guide) ---
struct CxPad {
    float a[4] = {};
    float b[17] = {};
};
SDL_Joystick* s_cxVpad = nullptr;
void cxReadPads(CxPad& p) {
    if (input::JoystickAccess joy; joy) {
        int n = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
            for (int i = 0; i < n; i++) {
                SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i]);
                if (!g) g = SDL_OpenGamepad(ids[i]);  // (a pad the game has not opened yet: the test's virtual one)
                if (!g) continue;
                static const SDL_GamepadButton map[17] = {
                    SDL_GAMEPAD_BUTTON_SOUTH,      SDL_GAMEPAD_BUTTON_EAST,          SDL_GAMEPAD_BUTTON_WEST,
                    SDL_GAMEPAD_BUTTON_NORTH,      SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
                    SDL_GAMEPAD_BUTTON_INVALID,    SDL_GAMEPAD_BUTTON_INVALID,       SDL_GAMEPAD_BUTTON_BACK,
                    SDL_GAMEPAD_BUTTON_START,      SDL_GAMEPAD_BUTTON_LEFT_STICK,    SDL_GAMEPAD_BUTTON_RIGHT_STICK,
                    SDL_GAMEPAD_BUTTON_DPAD_UP,    SDL_GAMEPAD_BUTTON_DPAD_DOWN,     SDL_GAMEPAD_BUTTON_DPAD_LEFT,
                    SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_GUIDE};
                for (int b = 0; b < 17; b++)
                    if (map[b] != SDL_GAMEPAD_BUTTON_INVALID && SDL_GetGamepadButton(g, map[b])) p.b[b] = 1.f;
                const float lt = std::max(0.f, float(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER)) / 32767.f);
                const float rt = std::max(0.f, float(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) / 32767.f);
                p.b[6] = std::max(p.b[6], lt), p.b[7] = std::max(p.b[7], rt);
                for (int s = 0; s < 2; s++) {
                    const float x =
                        float(SDL_GetGamepadAxis(g, s ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX)) / 32767.f;
                    const float y =
                        float(SDL_GetGamepadAxis(g, s ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_LEFTY)) / 32767.f;
                    if (x * x + y * y > p.a[s * 2] * p.a[s * 2] + p.a[s * 2 + 1] * p.a[s * 2 + 1])
                        p.a[s * 2] = std::clamp(x, -1.f, 1.f), p.a[s * 2 + 1] = std::clamp(y, -1.f, 1.f);
                }
            }
            SDL_free(ids);
        }
    }
    // the keyboard (ImGui has it only while the game's window has the focus; a click into the page gives the page
    // the keyboard, and it answers its own keys)
    auto key = [&](ImGuiKey k, int b) {
        if (ImGui::IsKeyDown(k)) p.b[b] = 1.f;
    };
    key(ImGuiKey_Enter, 0), key(ImGuiKey_Space, 0), key(ImGuiKey_Escape, 1), key(ImGuiKey_Backspace, 1),
        key(ImGuiKey_1, 2), key(ImGuiKey_2, 3), key(ImGuiKey_PageUp, 4), key(ImGuiKey_PageDown, 5),
        key(ImGuiKey_Tab, 8), key(ImGuiKey_Home, 13);
    if (ImGui::IsKeyDown(ImGuiKey_LeftArrow)) p.a[0] = -1.f;
    if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) p.a[0] = 1.f;
    if (ImGui::IsKeyDown(ImGuiKey_UpArrow)) p.a[1] = -1.f;
    if (ImGui::IsKeyDown(ImGuiKey_DownArrow)) p.a[1] = 1.f;
    if (ImGui::IsKeyDown(ImGuiKey_Equal) || ImGui::IsKeyDown(ImGuiKey_KeypadAdd)) p.b[7] = 1.f;
    if (ImGui::IsKeyDown(ImGuiKey_Minus) || ImGui::IsKeyDown(ImGuiKey_KeypadSubtract)) p.b[6] = 1.f;
}

// --- test: a virtual SDL controller played by a script (MGSTT_CASE_PAD_SCRIPT), from the moment the page shows ---
struct CxStep {
    double at = 0, len = 0, turns = 0, rate = 0, x = 0, y = 0, r = 0;
    int kind = 0, stick = 0, dir = 1, down = 0;  // kind 1 PAD, 2 GIRO, 3 EIXO, 4 FECHAR, 5 MOUSE, 6 CIRCULO
    SDL_GamepadButton b = SDL_GAMEPAD_BUTTON_INVALID;
};
std::vector<CxStep> s_cxScript;
// the mouse as Windows delivers it: messages to the deepest window of the page under the point (the
// WebView's own windows, children of the game's); the real cursor does not move
void cxTestMouse(double x, double y, int down) {
    static int was = 0;
    static POINT last{-1, -1};
    if (!s_wv.parent) return;
    POINT p{LONG(x * (s_wv.bounds.right - s_wv.bounds.left)), LONG(y * (s_wv.bounds.bottom - s_wv.bounds.top))};
    HWND h = s_wv.parent;
    for (int i = 0; i < 8; i++) {  // (down the children under the point)
        POINT q = p;
        MapWindowPoints(s_wv.parent, h, &q, 1);
        HWND c = ChildWindowFromPointEx(h, q, CWP_ALL);
        if (!c || c == h) break;
        h = c;
    }
    if (h == s_wv.parent) return;
    POINT q = p;
    MapWindowPoints(s_wv.parent, h, &q, 1);
    const LPARAM lp = MAKELPARAM(q.x, q.y);
    static bool told = false;
    if (!told) {
        told = true;
        wchar_t cls[64] = {};
        GetClassNameW(h, cls, 63);
        logf("menu", "case test: the mouse goes to the page's window %s", narrow(cls).c_str());
    }
    if (p.x != last.x || p.y != last.y) PostMessageW(h, WM_MOUSEMOVE, down ? MK_LBUTTON : 0, lp);
    if (down && !was) PostMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, lp);
    if (!down && was) PostMessageW(h, WM_LBUTTONUP, 0, lp);
    was = down, last = p;
}
bool cxTestScript(double t) {  // true: the script asks to close
    static bool loaded = false;
    const char* path = rt::envGet("MGSTT_CASE_PAD_SCRIPT");
    if (!path || !*path) return false;
    if (!loaded) {
        loaded = true;
        if (FILE* f = fopen(path, "rb")) {
            char line[160];
            while (fgets(line, sizeof line, f)) {
                CxStep s;
                char cmd[16] = {}, a1[40] = {};
                double v[5] = {};
                const int n = sscanf(line, "%lf %15s %39s %lf %lf %lf %lf %lf", &s.at, cmd, a1, &v[0], &v[1], &v[2],
                                     &v[3], &v[4]);
                if (n < 2) continue;
                const std::string c = cmd;
                if (c == "PAD") s.kind = 1, s.b = SDL_GetGamepadButtonFromString(a1), s.len = n >= 4 ? v[0] : 0.15;
                else if (c == "GIRO")
                    s.kind = 2, s.stick = a1[0] == 'r', s.turns = v[0], s.rate = v[1] > 0 ? v[1] : 2,
                    s.dir = v[2] < 0 ? -1 : 1, s.len = s.turns / s.rate;
                else if (c == "EIXO") s.kind = 3, s.stick = a1[0] == 'r', s.x = v[0], s.y = v[1], s.len = v[2];
                else if (c == "FECHAR") s.kind = 4;
                // (cx3) the mouse, in the window's 0..1 coordinates, as Windows messages to the page's own window:
                // "<s> MOUSE <x> <y> <down 0/1> <len>", "<s> CIRCULO <cx> <cy> <r> <turns> <rps> <+-1>" (button held)
                else if (c == "MOUSE") s.kind = 5, s.x = atof(a1), s.y = v[0], s.down = v[1] != 0, s.len = v[2];
                else if (c == "CIRCULO")
                    s.kind = 6, s.x = atof(a1), s.y = v[0], s.r = v[1], s.turns = v[2], s.rate = v[3] > 0 ? v[3] : 1,
                    s.dir = v[4] < 0 ? -1 : 1, s.len = s.turns / s.rate, s.down = 1;
                if (s.kind) s_cxScript.push_back(s);
            }
            fclose(f);
        }
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.vendor_id = 0x045E;
        desc.product_id = 0x0B12;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "Test virtual controller (case)";
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        s_cxVpad = id ? SDL_OpenJoystick(id) : nullptr;
        logf("menu", "case test: %zu scripted steps on a virtual controller %u (%s)", s_cxScript.size(), unsigned(id),
             s_cxVpad ? "attached" : SDL_GetError());
    }
    if (!s_cxVpad) return false;
    bool btn[SDL_GAMEPAD_BUTTON_COUNT] = {};
    float ax[4] = {};
    bool close = false, mouse = false;
    double mx = 0, my = 0;
    int md = 0;
    static size_t told = 0;
    for (size_t i = 0; i < s_cxScript.size(); i++) {
        const CxStep& s = s_cxScript[i];
        if (t < s.at) continue;
        if (i >= told) {
            told = i + 1;
            logf("menu", "case test: step %zu at %.2f s (kind %d)", i + 1, t, s.kind);
        }
        if (s.kind == 4) {  // (once: the clock runs on across a close and a reopening)
            static std::vector<char> fired;
            fired.resize(s_cxScript.size());
            if (!fired[i]) fired[i] = 1, close = true;
        }
        if (t >= s.at + s.len) continue;
        if (s.kind == 1 && s.b != SDL_GAMEPAD_BUTTON_INVALID) btn[s.b] = true;
        if (s.kind == 2) {
            const double a = s.dir * 2.0 * 3.14159265358979 * s.rate * (t - s.at);
            ax[s.stick * 2] = float(cos(a)), ax[s.stick * 2 + 1] = float(sin(a));
        }
        if (s.kind == 3) ax[s.stick * 2] = float(s.x), ax[s.stick * 2 + 1] = float(s.y);
        if (s.kind == 5) mouse = true, mx = s.x, my = s.y, md = s.down;
        if (s.kind == 6) {
            const double a = s.dir * 2.0 * 3.14159265358979 * s.rate * (t - s.at);
            const double aspect =
                double(s_wv.bounds.right - s_wv.bounds.left) / std::max(1L, s_wv.bounds.bottom - s_wv.bounds.top);
            mouse = true, mx = s.x + s.r * cos(a) / aspect, my = s.y + s.r * sin(a), md = 1;
        }
    }
    if (mouse) cxTestMouse(mx, my, md);
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) SDL_SetJoystickVirtualButton(s_cxVpad, b, btn[b]);
    const SDL_GamepadAxis axes[4] = {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX,
                                     SDL_GAMEPAD_AXIS_RIGHTY};
    for (int k = 0; k < 4; k++)
        SDL_SetJoystickVirtualAxis(s_cxVpad, axes[k], Sint16(std::clamp(ax[k], -1.f, 1.f) * 32767.f));
    return close;
}

// --- proof: no window of the page's own on the screen; its window is a child of the game's ---
void cxProof(const char* when) {
    UINT32 pid = 0;
    if (s_wv.wv) s_wv.wv->get_BrowserProcessId(&pid);
    std::set<DWORD> tree{pid};
    if (HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); snap != INVALID_HANDLE_VALUE) {
        for (int pass = 0; pass < 3; pass++) {
            PROCESSENTRY32W e{};
            e.dwSize = sizeof e;
            for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
                if (tree.count(e.th32ParentProcessID)) tree.insert(e.th32ProcessID);
        }
        CloseHandle(snap);
    }
    struct Ctx {
        std::set<DWORD>* tree;
        int visible = 0;
        std::string names{};
    } ctx{&tree};
    EnumWindows(
        [](HWND h, LPARAM l) -> BOOL {
            auto* c = reinterpret_cast<Ctx*>(l);
            DWORD p = 0;
            GetWindowThreadProcessId(h, &p);
            if (!c->tree->count(p) || !IsWindowVisible(h)) return TRUE;
            wchar_t cls[64] = {};
            GetClassNameW(h, cls, 63);
            c->visible++;
            c->names += " " + narrow(cls);
            return TRUE;
        },
        LPARAM(&ctx));
    struct Kid {
        HWND game;
        std::string what{};
    } kid{s_wv.parent};
    EnumChildWindows(
        s_wv.parent,
        [](HWND h, LPARAM l) -> BOOL {
            auto* k = reinterpret_cast<Kid*>(l);
            DWORD p = 0;
            GetWindowThreadProcessId(h, &p);
            wchar_t cls[64] = {};
            GetClassNameW(h, cls, 63);
            RECT r{};
            GetWindowRect(h, &r);
            if (GetParent(h) == k->game) {
                char b[200];
                snprintf(b, sizeof b, " [%s %ldx%ld visible %d, root = the game's window: %s]", narrow(cls).c_str(),
                         r.right - r.left, r.bottom - r.top, IsWindowVisible(h) ? 1 : 0,
                         GetAncestor(h, GA_ROOT) == k->game ? "yes" : "NO");
                k->what += b;
            }
            return TRUE;
        },
        LPARAM(&kid));
    logf(
        "menu",
        "case proof (%s): WebView2 processes %zu, their top-level windows on screen: %d%s; the game window's children:%s",
        when, tree.size(), ctx.visible, ctx.names.c_str(), kid.what.empty() ? " none" : kid.what.c_str());
}

// --- test shots: the page (CapturePreview, PNG); the game's window as composed is the test's own shot (PrintWindow)
void cxShot(const char* dir) {
    const double t = cxSecs(s_wv.shownTicks ? s_wv.shownTicks : s_wv.openedTicks);
    char name[64];
    if (s_wv.wv) {
        IStream* st = nullptr;
        if (SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &st))) {
            snprintf(name, sizeof name, "/case_%05.1f.png", t);
            const std::string path = std::string(dir) + name;
            auto* h = new cxwv::Handler(cxwv::kShotDone, [st, path](HRESULT hr, IUnknown*) {
                HGLOBAL g = nullptr;
                if (SUCCEEDED(hr) && SUCCEEDED(GetHGlobalFromStream(st, &g))) {
                    STATSTG ss{};
                    st->Stat(&ss, STATFLAG_NONAME);
                    if (void* p = GlobalLock(g)) {
                        if (FILE* f = fopen(path.c_str(), "wb")) {
                            fwrite(p, 1, size_t(ss.cbSize.QuadPart), f);
                            fclose(f);
                        }
                        GlobalUnlock(g);
                    }
                }
                st->Release();
            });
            if (FAILED(s_wv.wv->CapturePreview(0 /* PNG */, st, h))) st->Release();
            h->Release();
        }
    }
}

void cxRelease() {
    if (s_wv.ctl) s_wv.ctl->Close();
    if (s_wv.wv) s_wv.wv->Release();
    if (s_wv.ctl) s_wv.ctl->Release();
    if (s_wv.env) s_wv.env->Release();
    if (s_wv.proc) CloseHandle(s_wv.proc);
    s_wv.wv = nullptr, s_wv.ctl = nullptr, s_wv.env = nullptr, s_wv.proc = nullptr;
    s_wv.live = false;
}

// (cx3) keep the page between openings (hidden, its sound suspended, the table as it was): the next opening is
// immediate. MGSTT_CASE_KEEP=0: released on every close, as before
bool cxKeep() {
    static const bool keep = !(rt::envGet("MGSTT_CASE_KEEP") && atoi(rt::envGet("MGSTT_CASE_KEEP")) == 0);
    return keep;
}
// (cx3) the page started hidden ahead of time while the menu's Game page (the case's row) is up. MGSTT_CASE_PREWARM=0:
// only when the case is asked for
bool cxPrewarmOn() {
    static const bool on = !(rt::envGet("MGSTT_CASE_PREWARM") && atoi(rt::envGet("MGSTT_CASE_PREWARM")) == 0);
    return on;
}
void cxPost(const char* json) {
    if (s_wv.wv) s_wv.wv->PostWebMessageAsJson(widen(json).c_str());
}

void cxFinish(const char* why) {
    logf("menu", "case collection (in the game's window) closed (%s) after %.1f s", why, cxSecs(s_wv.openedTicks));
    if (cxKeep() && s_wv.wv && !s_wv.failed) {
        s_wv.ctl->put_IsVisible(FALSE);
        cxPost("{\"cx\":\"fechar\"}");
        s_wv.parkedTicks = SDL_GetTicks();
        logf("menu", "case collection: kept hidden for the next opening");
    } else {
        cxRelease();
    }
    if (s_wv.parent) SetFocus(s_wv.parent);
    // (the button that closed it still held: the menu under it must not take it as a press - kept until let go;
    // the veil fades the menu back in meanwhile)
    s_wv.closing = true;
    s_wv.closingTicks = SDL_GetTicks();
    s_wv.shown = false;
    s_wv.battle = s_wv.enc = false;
}

RECT cxClient() {
    RECT r{};
    GetClientRect(s_wv.parent, &r);
    return r;
}

// When the game window receives a close request while the case viewer is open,
// close the viewer instead of terminating the game,
// and log the request source. MGSTT_CASE_CLOSE_GUARD=0: off.
WNDPROC s_cxGameProc = nullptr;
std::atomic<int> s_cxCloseAsked{0};
LRESULT CALLBACK cxGameProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if ((m == WM_CLOSE || (m == WM_SYSCOMMAND && (w & 0xFFF0) == SC_CLOSE)) && s_wv.active && !s_wv.closing) {
        const DWORD how = InSendMessageEx(nullptr);
        HWND fg = GetForegroundWindow(), focus = GetFocus();
        wchar_t c1[64] = {}, c2[64] = {};
        if (fg) GetClassNameW(fg, c1, 63);
        if (focus) GetClassNameW(focus, c2, 63);
        DWORD fgPid = 0;
        if (fg) GetWindowThreadProcessId(fg, &fgPid);
        logf(
            "menu",
            "case guard: the game's window was asked to close (%s, %s%s%s) - Alt %d F4 %d Esc %d; foreground %s (pid %lu%s), "
            "focus %s: the case closes instead",
            m == WM_CLOSE ? "WM_CLOSE" : "SC_CLOSE",
            how == ISMEX_NOSEND  ? "posted or from this thread"
            : (how & ISMEX_SEND) ? "sent from another thread"
                                 : "sent",
            (how & ISMEX_REPLIED) ? ", replied" : "",
            m == WM_SYSCOMMAND ? (l ? ", by the mouse" : ", by the keyboard") : "",
            (GetAsyncKeyState(VK_MENU) & 0x8000) ? 1 : 0, (GetAsyncKeyState(VK_F4) & 0x8000) ? 1 : 0,
            (GetAsyncKeyState(VK_ESCAPE) & 0x8000) ? 1 : 0, narrow(c1).c_str(), fgPid,
            fgPid == GetCurrentProcessId() ? ", the game" : "", narrow(c2).c_str());
        s_cxCloseAsked = 1;
        return 0;
    }
    return CallWindowProcW(s_cxGameProc, h, m, w, l);
}
void cxGuardWindow(HWND game) {
    static const bool off = rt::envGet("MGSTT_CASE_CLOSE_GUARD") && atoi(rt::envGet("MGSTT_CASE_CLOSE_GUARD")) == 0;
    if (off || s_cxGameProc || !game) return;
    s_cxGameProc =
        reinterpret_cast<WNDPROC>(SetWindowLongPtrW(game, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(cxGameProc)));
    logf("menu", "case guard: on the game's window (%s)", s_cxGameProc ? "chained" : "failed");
}

// the WebView, created hidden (why: "opened" - the player asked; "prewarm" - ahead of time)
bool cxCreate(const char* why) {
    static bool comTried = false, comOk = false;
    if (!comTried) {
        comTried = true;
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        comOk = SUCCEEDED(hr);
        if (!comOk)
            logf("menu", "case collection: COM apartment 0x%08lx (not a single-threaded one): the Edge window instead",
                 hr);
    }
    if (!comOk) return false;
    const std::filesystem::path dir = caseWebDir(), dll = cxwv::runtimeDll();
    HWND game = gameHwnd();
    if (dir.empty() || dll.empty() || !game) {
        logf("menu", "case collection: %s; the Edge window instead",
             dir.empty()   ? "no Data\\caixa3d"
             : dll.empty() ? "no WebView2 runtime"
                           : "no window");
        return false;
    }
    static HMODULE lib = nullptr;
    if (!lib) lib = LoadLibraryExW(dll.wstring().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    using CreateFn = HRESULT(STDMETHODCALLTYPE*)(bool, int, PCWSTR, IUnknown*, IUnknown*);
    auto create = lib ? reinterpret_cast<CreateFn>(
                            reinterpret_cast<void*>(GetProcAddress(lib, "CreateWebViewEnvironmentWithOptionsInternal")))
                      : nullptr;
    if (!create) {
        logf("menu", "case collection: %s could not be loaded (%lu); the Edge window instead",
             narrow(dll.wstring()).c_str(), GetLastError());
        return false;
    }
    const auto page = (dir / "index-mgstt.html").generic_u8string();
    std::string url =
        "file:///" + std::string(page.begin(), page.end()) + "?lang=" + settings::languageNow() + "&host=wv2";
    if (const char* q = rt::envGet("MGSTT_CASE_URLQ"); q && *q)
        url += std::string("&") + q;  // (tests: page options, e.g. cxdbg=1)
    for (size_t i = 0; (i = url.find(' ', i)) != std::string::npos;) url.replace(i, 1, "%20");
    cxGuardWindow(game);
    s_wv = CaseWv{};
    s_wv.live = true;
    s_wv.why = why;
    s_wv.parent = game;
    s_wv.url = url;
    s_wv.openedTicks = s_wv.createdTicks = SDL_GetTicks();
    auto* opt = new cxwv::Options;
    opt->args =
        L"--autoplay-policy=no-user-gesture-required --allow-file-access-from-files"
        L" --disable-features=CalculateNativeWinOcclusion,msSmartScreenProtection,Translate"
        L" --disable-backgrounding-occluded-windows --disable-renderer-backgrounding --disable-background-timer-throttling";
    if (settings::get().volume == 0 || (rt::envGet("MGSTT_NO_AUDIO") && atoi(rt::envGet("MGSTT_NO_AUDIO")) != 0))
        opt->args += L" --mute-audio";
    SetEnvironmentVariableW(L"WEBVIEW2_DEFAULT_BACKGROUND_COLOR",
                            L"FF0B0C0E");  // (nothing white before the page draws)
    const std::wstring profile = (u8path(mods::userDir()) / "caixa3d-webview2").wstring();
    auto* envDone = new cxwv::Handler(cxwv::kEnvDone, [](HRESULT hr, IUnknown* e) {
        if (!s_wv.live) return;
        if (FAILED(hr) || !e) {
            logf("menu", "case collection: WebView2 environment failed (0x%08lx)", hr);
            s_wv.failed = true;
            return;
        }
        s_wv.env = static_cast<cxwv::IEnv*>(e);
        s_wv.env->AddRef();
        LPWSTR ver = nullptr;
        if (SUCCEEDED(s_wv.env->get_BrowserVersionString(&ver)) && ver) {
            logf("menu", "case collection: WebView2 runtime %s after %.2f s", narrow(ver).c_str(),
                 cxSecs(s_wv.createdTicks));
            CoTaskMemFree(ver);
        }
        auto* ctlDone = new cxwv::Handler(cxwv::kCtlDone, [](HRESULT hr2, IUnknown* c) {
            if (!s_wv.live) return;
            if (FAILED(hr2) || !c) {
                logf("menu", "case collection: WebView2 controller failed (0x%08lx)", hr2);
                s_wv.failed = true;
                return;
            }
            s_wv.ctl = static_cast<cxwv::IController*>(c);
            s_wv.ctl->AddRef();
            s_wv.ctl->put_IsVisible(FALSE);  // (hidden until the page has drawn the case: nothing blinks)
            cxwv::IController2* c2 = nullptr;
            if (SUCCEEDED(s_wv.ctl->QueryInterface(cxwv::kController2, reinterpret_cast<void**>(&c2))) && c2) {
                c2->put_DefaultBackgroundColor(cxwv::Color{255, 11, 12, 14});
                c2->Release();
            }
            s_wv.bounds = cxClient();
            s_wv.ctl->put_Bounds(s_wv.bounds);
            if (FAILED(s_wv.ctl->get_CoreWebView2(&s_wv.wv)) || !s_wv.wv) {
                logf("menu", "case collection: no CoreWebView2");
                s_wv.failed = true;
                return;
            }
            cxwv::ISettings* st = nullptr;
            if (SUCCEEDED(s_wv.wv->get_Settings(&st)) && st) {
                st->put_AreDevToolsEnabled(rt::envGet("MGSTT_CASE_DEVTOOLS") ? TRUE : FALSE);
                st->put_AreDefaultContextMenusEnabled(FALSE);
                st->put_IsZoomControlEnabled(FALSE);
                st->put_IsStatusBarEnabled(FALSE);
                st->Release();
            }
            UINT32 pid = 0;  // (the watchdog: the page's browser process)
            if (SUCCEEDED(s_wv.wv->get_BrowserProcessId(&pid)) && pid) s_wv.proc = OpenProcess(SYNCHRONIZE, FALSE, pid);
            const HRESULT nav = s_wv.wv->Navigate(widen(s_wv.url).c_str());
            logf("menu",
                 "case collection: page loading inside the game's window (hidden until drawn) after %.2f s (0x%08lx)",
                 cxSecs(s_wv.createdTicks), nav);
        });
        const HRESULT hc = s_wv.env->CreateCoreWebView2Controller(s_wv.parent, ctlDone);
        ctlDone->Release();
        if (FAILED(hc)) {
            logf("menu", "case collection: CreateCoreWebView2Controller 0x%08lx", hc);
            s_wv.failed = true;
        }
    });
    HRESULT hr = create(true, 1, profile.c_str(), opt, envDone);
    if (FAILED(hr)) hr = create(true, 0, profile.c_str(), opt, envDone);
    envDone->Release();
    opt->Release();
    if (FAILED(hr)) {
        logf("menu", "case collection: WebView2 not started (0x%08lx); the Edge window instead", hr);
        s_wv = CaseWv{};
        return false;
    }
    logf("menu", "case collection %s in the game's window (WebView2 %s, hidden): %s",
         !strcmp(why, "prewarm") ? "started ahead of time (the menu's Game page)" : "opened",
         narrow(dll.parent_path().parent_path().parent_path().filename().wstring()).c_str(), url.c_str());
    return true;
}

bool cxOpen() {
    s_cxTheme = 1.f, s_cxThemeWasOut = false;
    if (s_wv.live && !s_wv.failed) {  // (the page is there already, hidden: prewarmed or kept from the last time)
        const u64 now = SDL_GetTicks();
        logf("menu", "case collection opened from the page %s (%s, %.1f s old)",
             s_wv.parkedTicks ? "kept since the last time" : "started ahead of time",
             s_wv.readyLogged ? "ready"
             : s_wv.wv        ? "still loading"
                              : "still starting",
             cxSecs(s_wv.createdTicks));
        s_wv.active = true;
        s_wv.closing = false;
        s_wv.shown = false;
        s_wv.openedTicks = now;
        s_wv.reopenWait = true;  // (its title may still say FECHAR from the last time)
        s_wv.proofAt = 0;
        s_wv.mx = s_wv.my = -1.f, s_wv.mb = 0;
        cxPost("{\"cx\":\"abrir\"}");
        return true;
    }
    if (s_wv.live) cxRelease();
    if (!cxCreate("opened")) return false;
    s_wv.active = true;
    return true;
}

// the page's title, read every frame while it lives (shown or not)
void cxReadTitle(std::wstring& title) {
    LPWSTR t = nullptr;
    if (!s_wv.wv || FAILED(s_wv.wv->get_DocumentTitle(&t)) || !t) return;
    title = t;
    CoTaskMemFree(t);
    if (s_wv.active) cxTitle(title, "WebView2");
    if (!s_wv.readyLogged && title.find(L":PRONTO") != std::wstring::npos) {
        s_wv.readyLogged = true;
        logf("menu", "case collection: the page is ready (%s) %.2f s after it was started",
             s_wv.active ? "the player waiting" : "in the background", cxSecs(s_wv.createdTicks));
    }
}

// the watchdog: the page's browser process gone (a crash, killed) - no waiting on a page that will never come
bool cxDead() {
    if (!s_wv.proc) return false;
    const u64 now = SDL_GetTicks();
    if (now - s_wv.watchTicks < 500) return false;
    s_wv.watchTicks = now;
    if (WaitForSingleObject(s_wv.proc, 0) != WAIT_OBJECT_0) return false;
    DWORD code = 0;
    GetExitCodeProcess(s_wv.proc, &code);
    logf("menu", "case collection: the page's browser process is gone (exit 0x%08lx) - released", code);
    return true;
}

// every frame from the menu (caseWebThemeGain): the hidden page's life when it is not on screen
void cxTick() {
    const u64 now = SDL_GetTicks();
    static const u64 t0 = now;
    static const char* testPrewarm = rt::envGet("MGSTT_CASE_PREWARM_AT");  // (test: the hidden start at that time)
    static const char* testReopen = rt::envGet("MGSTT_CASE_AT2");  // (test: the case asked for again at that time)
    const bool testHold = (testPrewarm && *testPrewarm) || (testReopen && *testReopen);
    if (testReopen && *testReopen && !s_wv.active) {
        static bool done = false;
        if (!done && now - t0 >= u64(atof(testReopen) * 1000.0)) {
            done = true;
            logf("menu", "case test: the case asked for again");
            caseViewerOpen();
        }
    }
    if (s_wv.active || cxEdgeHost()) return;
    const bool menuGame = s_open && !s_launcher && !s_secret && s_section == Game;
    const bool testNow = testPrewarm && *testPrewarm && now - t0 >= u64(atof(testPrewarm) * 1000.0);
    if (!s_wv.live) {
        if (cxPrewarmOn() && !s_cxWarmGaveUp && (menuGame || testNow)) {
            if (!cxCreate("prewarm")) s_cxWarmGaveUp = true;
        }
        return;
    }
    std::wstring title;
    cxReadTitle(title);
    if (s_wv.failed || cxDead()) {
        if (s_wv.failed)
            logf("menu", "case collection: the hidden page could not start - released (no more early starts)");
        s_cxWarmGaveUp = s_wv.failed;
        cxRelease();
        s_wv = CaseWv{};
        return;
    }
    // the game back (the menu closed): the hidden page goes, the game gets its memory back
    if (s_open || testHold) {
        s_wv.menuGoneTicks = 0;
    } else if (!s_wv.menuGoneTicks) {
        s_wv.menuGoneTicks = now;
    } else if (now - s_wv.menuGoneTicks > 1500) {
        logf("menu", "case collection: the menu closed - the hidden page released (%.1f s old)",
             cxSecs(s_wv.createdTicks));
        cxRelease();
        s_wv = CaseWv{};
    }
}

void cxFrame() {
    const u64 now = SDL_GetTicks();
    if (s_wv.closing) {  // (until every button and Esc is let go and the veil is out; at most 1.5 s)
        CxPad p;
        cxReadPads(p);
        bool any = false;
        for (float v : p.b) any |= v > 0.5f;
        for (int vk : {VK_ESCAPE, VK_BACK, VK_RETURN, VK_SPACE}) any |= (GetAsyncKeyState(vk) & 0x8000) != 0;
        if ((!any && now - s_wv.closingTicks >= 220) || now - s_wv.closingTicks > 1500) {
            if (s_cxVpad && !(rt::envGet("MGSTT_CASE_AT2") && *rt::envGet("MGSTT_CASE_AT2"))) {
                SDL_CloseJoystick(s_cxVpad);
                s_cxVpad = nullptr;
            }
            s_wv.closing = false;
            s_wv.active = false;
            if (!s_wv.live) s_wv = CaseWv{};
        }
        return;
    }
    if (s_cxCloseAsked.exchange(0)) {
        cxFinish("the game's window was asked to close: the case closes, the game stays");
        return;
    }
    if (s_wv.failed) {
        cxRelease();
        s_wv = CaseWv{};
        logf("menu", "case collection: the Edge window instead");
        caseEdgeOpen();
        return;
    }
    if (cxDead()) {
        cxRelease();
        s_wv.closing = true;  // (the veil fades the menu back in)
        s_wv.closingTicks = now;
        s_wv.shown = false;
        return;
    }
    if (!s_wv.wv) {
        if (now - s_wv.openedTicks > 25000) cxFinish("WebView2 never came");
        return;
    }
    const RECT r = cxClient();
    if (!EqualRect(&r, &s_wv.bounds)) {
        s_wv.bounds = r;
        s_wv.ctl->put_Bounds(r);
    }
    s_wv.ctl->NotifyParentWindowPositionChanged();
    std::wstring title;
    cxReadTitle(title);
    const bool closeTitle = title.rfind(L"MGSTT:FECHAR", 0) == 0;
    if (s_wv.reopenWait && !title.empty() && !closeTitle) s_wv.reopenWait = false;
    if (closeTitle && !s_wv.reopenWait) {
        cxFinish("closed by the player");
        return;
    }
    const bool ready = !s_wv.reopenWait && title.find(L":PRONTO") != std::wstring::npos;
    if (!s_wv.shown && (ready || now - s_wv.openedTicks > 20000)) {
        s_wv.ctl->put_Bounds(s_wv.bounds);
        s_wv.ctl->put_IsVisible(TRUE);
        s_wv.shown = true;
        s_wv.shownTicks = now;
        s_wv.proofAt = now + 3000;
        logf("menu", "case collection shown inside the game's picture after %.2f s (%s)", cxSecs(s_wv.openedTicks),
             ready ? "the page has drawn the case" : "no word from the page: shown anyway");
        cxProof("at once");
    }
    if (s_wv.shown && s_wv.proofAt && now >= s_wv.proofAt) {
        s_wv.proofAt = 0;
        cxProof("3 s later");
    }
    bool testClose = false;
    if (s_wv.shown) {  // (the test's script: one clock from the first showing on, across a close and a reopening)
        static u64 firstShown = 0;
        if (!firstShown) firstShown = s_wv.shownTicks;
        testClose = cxTestScript(cxSecs(firstShown));
    }
    // the game's controllers and the theme's level, every frame
    CxPad p;
    cxReadPads(p);
    char json[512];
    int n =
        snprintf(json, sizeof json, "{\"pad\":{\"a\":[%.4f,%.4f,%.4f,%.4f],\"b\":[", p.a[0], p.a[1], p.a[2], p.a[3]);
    for (int b = 0; b < 17; b++) n += snprintf(json + n, sizeof json - size_t(n), b ? ",%.3g" : "%.3g", p.b[b]);
    snprintf(json + n, sizeof json - size_t(n), "]},\"tema\":%.3f}", s_cxTheme);
    s_wv.wv->PostWebMessageAsJson(widen(json).c_str());
    {  // (the first controller input that reaches the page, logged once: the joystick path proven)
        static bool told = false;
        bool any = false;
        for (float v : p.b) any |= v > 0.5f;
        for (float v : p.a) any |= std::abs(v) > 0.5f;
        if (any && !told) {
            told = true;
            logf("menu", "case collection: the game's controller reaches the page (%s)", json);
        }
    }
    // (cx3) the mouse, when the game's window has it and not the page's own (the page uses it only then): the
    // game's copy, as the page's own pointer events
    if (s_wv.shown) {
        const ImGuiIO& io = ImGui::GetIO();
        const bool has = ImGui::IsMousePosValid(&io.MousePos) && io.DisplaySize.x > 0 && io.DisplaySize.y > 0;
        const int b = (io.MouseDown[0] ? 1 : 0) | (io.MouseDown[1] ? 4 : 0);
        const float x = has ? io.MousePos.x / io.DisplaySize.x : -1.f,
                    y = has ? io.MousePos.y / io.DisplaySize.y : -1.f;
        if (has && x >= 0.f && x <= 1.f && y >= 0.f && y <= 1.f) {
            if (x != s_wv.mx || y != s_wv.my || b != s_wv.mb || io.MouseWheel != 0.f) {
                char m[128];
                snprintf(m, sizeof m, "{\"m\":[%.5f,%.5f,%d,%.3f]}", x, y, b, io.MouseWheel);
                cxPost(m);
                s_wv.mx = x, s_wv.my = y, s_wv.mb = b;
                static bool told = false;
                if (!told) {
                    told = true;
                    logf("menu", "case collection: the game's mouse reaches the page (%s)", m);
                }
            }
        }
    }
    if (const char* dir = rt::envGet("MGSTT_CASE_SHOTS"); dir && *dir && s_wv.shown && now - s_wv.lastShot >= 2000) {
        s_wv.lastShot = now;
        cxShot(dir);
    }
    if (testClose) {
        cxFinish("test script");
        return;
    }
    if (const char* at = rt::envGet("MGSTT_CASE_CLOSE_AT"); at && now - s_wv.openedTicks >= u64(atof(at) * 1000.0))
        cxFinish("test");
}

// (cx3) the veil under the page while it comes and goes: 0..1, and the spinner's own 0..1 (only after 0.3 s:
// an immediate opening shows none). The page's own colour (0B0C0E), faded in / out over 0.22 s.
float cxVeil(float* spin) {
    const u64 now = SDL_GetTicks();
    *spin = 0.f;
    if (s_wv.closing) return std::clamp(1.f - float(now - s_wv.closingTicks) / 220.f, 0.f, 1.f);
    if (s_wv.shown) return 1.f;
    const float t = float(now - s_wv.openedTicks);
    *spin = std::clamp((t - 300.f) / 250.f, 0.f, 1.f);
    return std::clamp(t / 220.f, 0.f, 1.f);
}

}  // namespace menu_impl
}  // namespace rt::gfx

namespace rt::gfx {
namespace menu_impl {

bool caseWebOpen() {
    static const bool off = rt::envGet("MGSTT_CASE_WEB") && atoi(rt::envGet("MGSTT_CASE_WEB")) == 0;
    if (off) return false;
    if (s_wv.active || caseEdgeActive()) return true;
    if (!cxEdgeHost() && cxOpen()) return true;
    return caseEdgeOpen();
}

bool caseWebActive() { return s_wv.active || caseEdgeActive(); }

void caseWebFrame() {
    if (s_wv.active) {
        cxFrame();
        return;
    }
    caseEdgeFrame();
    if (caseEdgeActive() && s_web.hwnd) cxTitle(titleOf(s_web.hwnd), "Edge");
}

// (cx3, case_viewer.cpp caseViewerDraw) the veil under the page: 0..1, spin: the spinner's 0..1
float caseWebVeil(float* spin) {
    *spin = 0.f;
    if (s_wv.active) return cxVeil(spin);
    return caseWebActive() ? 1.f : 0.f;
}

// (menu.cpp caseMusicFrame, every frame) the case's theme: its gain, ~6% lower than before; faded out
// (1.2 s) when the page asks for the CD battle (title :BATALHA) - the page starts the Encounter only once the level
// it is sent reaches 0 - and back in (1.6 s) when the page lets the battle go (after its Encounter's own fade).
// MGSTT_CASE_CX=0: 1 always (as before).
float caseWebThemeGain(float dt) {
    if (!cxOld()) cxTick();  // (cx3: the hidden page's life, every menu frame)
    if (cxOld()) return 1.f;
    const bool out = s_wv.battle && caseWebActive();
    const float before = s_cxTheme;
    const float step = std::clamp(dt, 0.f, 0.1f);
    s_cxTheme = std::clamp(s_cxTheme + (out ? -step / 1.2f : step / 1.6f), 0.f, 1.f);
    if (out && before >= 1.f && s_cxTheme < 1.f) {
        s_cxThemeT0 = SDL_GetTicks();
        logf("menu", "case music: the CD battle - the theme fades out");
    }
    if (out && s_cxTheme <= 0.f && !s_cxThemeWasOut) {
        s_cxThemeWasOut = true;
        logf("menu", "case music: the theme is out after %.2f s - the page may start the Encounter",
             cxSecs(s_cxThemeT0));
    }
    if (!out && before <= 0.f && s_cxTheme > 0.f) {
        s_cxThemeT0 = SDL_GetTicks();
        logf("menu", "case music: the battle is over - the theme fades back in");
    }
    if (!out && s_cxThemeWasOut && s_cxTheme >= 1.f) {
        s_cxThemeWasOut = false;
        logf("menu", "case music: the theme is back after %.2f s", cxSecs(s_cxThemeT0));
    }
    return 0.94f * s_cxTheme;
}

}  // namespace menu_impl
}  // namespace rt::gfx
