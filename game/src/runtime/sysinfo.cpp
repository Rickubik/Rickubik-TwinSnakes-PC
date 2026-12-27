// The session log's start lines the port rules ask for, beyond the header (main.cpp) and what
// Aurora logs itself (CPU model, OS, the graphics API and adapter): the build's commit and
// package, how the game was started, the CPU's cores and AVX2, memory, the GPU's driver and video
// memory (Windows: DXGI, the adapter Aurora asks for: high performance), a Steam Deck, and once
// the window is up the display it is on.
#include "sysinfo.h"

#include <SDL3/SDL_video.h>
#include <aurora/aurora.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#if defined(_WIN32)
#include <wrl/client.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dxgi1_6.h>
#include <intrin.h>
#include <tlhelp32.h>
#else
#include <fstream>
#include <unistd.h>
#endif

#include "build_info.h"
#include "mods.h"
#include "runtime.h"
#include "settings.h"
#include "update.h"

#ifndef MGSTT_GIT_DATE
#define MGSTT_GIT_DATE "?"
#endif
#ifndef MGSTT_GIT_COMMIT
#define MGSTT_GIT_COMMIT "?"
#endif
namespace rt::sysinfo {
namespace {

#if !defined(_WIN32)
bool hasAvx2() {
#if defined(__x86_64__)
    return __builtin_cpu_supports("avx2");
#else
    return false;
#endif
}

std::string firstLine(const std::string& path) {
    std::string line;
    std::getline(std::ifstream(path) >> std::ws, line);
    return line;
}

std::string parentName() { return firstLine("/proc/" + std::to_string(getppid()) + "/comm"); }

// "MemTotal" or "MemAvailable" of /proc/meminfo, in MiB
unsigned long long memoryMiB(const std::string& name) {
    std::ifstream in("/proc/meminfo");
    std::string key, unit;
    for (unsigned long long kib = 0; in >> key >> kib; std::getline(in, unit))
        if (key == name + ":") return kib >> 10;
    return 0;
}

// (the renderer's log names the card and its driver; here, the cards the system has)
std::string gpuLine() {
    std::string cards;
    for (int i = 0; i < 4; i++) {
        const std::string device = "/sys/class/drm/card" + std::to_string(i) + "/device/";
        const std::string vendor = firstLine(device + "vendor"), id = firstLine(device + "device");
        if (!vendor.empty()) cards += (cards.empty() ? "" : "; ") + vendor + ":" + id;
    }
    return "GPU: " + (cards.empty() ? std::string("none listed by the system") : cards);
}
#else
bool hasAvx2() {
    int r[4];
    __cpuidex(r, 7, 0);
    return (r[1] >> 5) & 1;
}


// the program that started this one (its executable's name)
std::string parentName() {
    const DWORD me = GetCurrentProcessId();
    DWORD parent = 0;
    std::string name;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return {};
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
        if (e.th32ProcessID == me) parent = e.th32ParentProcessID;
    e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(snap, &e); ok && parent; ok = Process32NextW(snap, &e))
        if (e.th32ProcessID == parent) {
            char b[MAX_PATH * 3];
            WideCharToMultiByte(CP_UTF8, 0, e.szExeFile, -1, b, sizeof b, nullptr, nullptr);
            name = b;
            break;
        }
    CloseHandle(snap);
    return name;
}

#endif

bool contains(const std::string& s, const char* w) {
    std::string a = s;
    for (char& ch : a) ch = char(tolower(static_cast<unsigned char>(ch)));
    return a.find(w) != std::string::npos;
}

// An environment variable's value for the log: short, printable (the launcher's version and mode)
std::string envText(const char* name) {
    std::string v;
    if (const char* e = rt::envGet(name))
        for (const char* p = e; *p && v.size() < 40; p++) v += (*p >= 0x20 && *p < 0x7F) ? *p : '?';
    return v;
}

std::string startedBy() {
    const std::string parent = parentName();
    const bool steam = rt::envGet("SteamGameId") || rt::envGet("SteamAppId") || rt::envGet("SteamClientLaunch") ||
                       contains(parent, "steam");
    // MGSTT Launcher sets MGSTTLAUNCHER=1 for what it starts (with its version and desktop / bigpicture
    // mode), also when it runs from Steam itself
    std::string how;
    if (rt::envGet("MGSTTLAUNCHER") || contains(parent, "mgsttlauncher")) {
        how = "through the launcher";
        if (const std::string v = envText("MGSTTLAUNCHER_VERSION"); !v.empty()) how += " " + v;
        if (const std::string m = envText("MGSTTLAUNCHER_MODE"); !m.empty()) how += ", " + m + " mode";
        if (steam) how += ", itself started through Steam (Steam Input may sit between the controllers and the game)";
    } else {
        how = steam ? "through Steam (Steam Input may sit between the controllers and the game)" : "directly";
    }
    if (!parent.empty()) how += " (parent " + parent + ")";
    return how;
}

#if defined(_WIN32)
// The adapter Aurora asks Dawn for (high performance): its name, driver and video memory.
std::string gpuLine() {
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(factory.GetAddressOf()))))
        return "GPU: DXGI not available";

    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
    Microsoft::WRL::ComPtr<IDXGIFactory6> factory6;
    if (SUCCEEDED(factory.As(&factory6))) {
        factory6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, __uuidof(IDXGIAdapter1),
                                             reinterpret_cast<void**>(adapter.GetAddressOf()));
    }
    if (!adapter) factory->EnumAdapters1(0, adapter.GetAddressOf());
    if (!adapter) return "GPU: no adapter";

    DXGI_ADAPTER_DESC1 d{};
    adapter->GetDesc1(&d);
    LARGE_INTEGER umd{};
    const bool haveVer = SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd));
    char name[256];
    WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, name, sizeof name, nullptr, nullptr);
    char ver[96] = "?";
    if (haveVer) {
        const unsigned p1 = HIWORD(umd.HighPart), p2 = LOWORD(umd.HighPart), p3 = HIWORD(umd.LowPart),
                       p4 = LOWORD(umd.LowPart);
        if (d.VendorId == 0x10DE)  // NVIDIA's own numbering: the last five digits, e.g. 32.0.16.1088 = 610.88
            snprintf(ver, sizeof ver, "%u.%u.%u.%u (NVIDIA %u.%02u)", p1, p2, p3, p4, ((p3 % 10) * 10000 + p4) / 100,
                     ((p3 % 10) * 10000 + p4) % 100);
        else snprintf(ver, sizeof ver, "%u.%u.%u.%u", p1, p2, p3, p4);
    }
    char b[512];
    snprintf(b, sizeof b, "GPU: %s (vendor %04X, device %04X), driver %s, %llu MiB video memory, %llu MiB shared", name,
             d.VendorId, d.DeviceId, ver, (unsigned long long)(d.DedicatedVideoMemory >> 20),
             (unsigned long long)(d.SharedSystemMemory >> 20));
    return b;
}
#endif

}  // namespace

void logStart() {
    const char* package = update::releaseBuild() ? "release" : "built from source";
    const std::string pkg =
        std::string(package) + (mods::dataDirGiven() ? ", its data in the folder given (--data or the launcher's)"
                                : mods::portable()   ? ", portable (user folder next to the program)"
                                                     : ", installed");
    logf("session", "build %s of %s, %s; started %s", MGSTT_GIT_COMMIT, MGSTT_GIT_DATE, pkg.c_str(),
         startedBy().c_str());

    const unsigned cores = std::thread::hardware_concurrency();
#if defined(_WIN32)
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof ms;
    GlobalMemoryStatusEx(&ms);
    const unsigned long long ram = ms.ullTotalPhys >> 20, freeRam = ms.ullAvailPhys >> 20;
#else
    const unsigned long long ram = memoryMiB("MemTotal"), freeRam = memoryMiB("MemAvailable");
#endif
    logf("pc", "%u hardware threads, AVX2 %s; RAM %llu MiB, %llu MiB free", cores, hasAvx2() ? "yes" : "no", ram,
         freeRam);
    logf("pc", "%s", gpuLine().c_str());
    if (const char* deck = rt::envGet("SteamDeck"); deck && *deck == '1') logf("pc", "a Steam Deck");
}

void logDisplay() {
    SDL_Window* w = aurora_get_window();
    if (!w) return;
    const SDL_DisplayID id = SDL_GetDisplayForWindow(w);
    int count = 0;
    if (SDL_DisplayID* all = SDL_GetDisplays(&count)) SDL_free(all);
    const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(id);
    const char* name = SDL_GetDisplayName(id);
    const bool hdr = SDL_GetBooleanProperty(SDL_GetDisplayProperties(id), SDL_PROP_DISPLAY_HDR_ENABLED_BOOLEAN, false);
    int ww = 0, wh = 0, pw = 0, ph = 0;
    SDL_GetWindowSize(w, &ww, &wh);
    SDL_GetWindowSizeInPixels(w, &pw, &ph);
    const bool full = SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN;
    logf("display", "%s: %dx%d at %.2f Hz, scale %.2f, HDR %s at the display (the port renders SDR); %d display%s",
         name ? name : "?", m ? m->w : 0, m ? m->h : 0, m ? double(m->refresh_rate) : 0.0,
         double(SDL_GetWindowDisplayScale(w)), hdr ? "on" : "off", count, count == 1 ? "" : "s");
    // fullscreen: SDL's borderless window over the desktop, unless a display mode was set (exclusive)
    const SDL_DisplayMode* fm = full ? SDL_GetWindowFullscreenMode(w) : nullptr;
    char kind[96];
    if (!full) snprintf(kind, sizeof kind, "windowed");
    else if (!fm) snprintf(kind, sizeof kind, "fullscreen (borderless, over the desktop)");
    else
        snprintf(kind, sizeof kind, "fullscreen (exclusive, %dx%d at %.2f Hz)", fm->w, fm->h, double(fm->refresh_rate));
    logf("display", "window %dx%d (%dx%d pixels), %s; V-Sync %s", ww, wh, pw, ph, kind,
         settings::get().vsync ? "on" : "off");
}

}  // namespace rt::sysinfo
