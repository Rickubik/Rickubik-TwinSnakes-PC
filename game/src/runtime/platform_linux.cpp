// What the Windows build does with the system's own services (shortcut_icons.cpp, installer_win.cpp, case_web.cpp,
// menu_music.cpp) and this system does not have, or does not have yet.
#include "gfx/menu_internal.h"
#if defined(__ANDROID__)
#include "../android/app.h"
#endif

#include <dlfcn.h>
#include <spawn.h>
#include <unistd.h>

#include <filesystem>
#include <memory>
#include <type_traits>

extern char** environ;

namespace rt::gfx {

// the shortcuts' icon is the desktop entry's own here
void shortcutIcons(const std::wstring&) {}

// the installer is the Windows launcher's: a package here is unpacked as it is
int installRunHidden(const std::wstring&) { return 1; }
std::wstring installSystemDir() { return {}; }

#if defined(__ANDROID__)
void installStart(const std::wstring&, const std::wstring&, const wchar_t*) {}
#else
void installStart(const std::wstring& exe, const std::wstring& dir, const wchar_t* args) {
    const std::filesystem::path program(exe), folder(dir), argument(args ? args : L"");
    std::string file = program.string(), option = argument.string();
    char* argv[] = {file.data(), option.empty() ? nullptr : option.data(), nullptr};
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (!folder.empty()) posix_spawn_file_actions_addchdir_np(&actions, folder.c_str());
    pid_t started = 0;
    if (const int error = posix_spawn(&started, file.c_str(), &actions, nullptr, argv, environ))
        logf("main", "cannot start %s: %s", file.c_str(), strerror(error));
    posix_spawn_file_actions_destroy(&actions);
}
#endif

namespace menu_impl {

// The 3D case is a web page in Edge's WebView on Windows; the menu shows the one drawn by the game (case_viewer.cpp)
bool caseWebOpen() { return false; }
bool caseWebActive() { return false; }
void caseWebFrame() {}
float caseWebThemeGain(float) { return 1.f; }
float caseWebVeil(float*) { return 0.f; }

#if defined(__ANDROID__)
bool mp3Decode(const std::string& path, std::vector<int16_t>& out, int& rate, int& channels) {
    return android::decodeAudio(path, out, rate, channels);
}
#else
namespace {

// The system's MP3 decoder (Windows has its own, menu_music.cpp): without it those sounds stay silent
struct Mpg123 {
    using Handle = void*;
    int (*init)() = nullptr;
    Handle (*create)(const char*, int*) = nullptr;
    int (*open)(Handle, const char*) = nullptr;
    int (*getFormat)(Handle, long*, int*, int*) = nullptr;
    int (*formatNone)(Handle) = nullptr;
    int (*format)(Handle, long, int, int) = nullptr;
    int (*read)(Handle, void*, size_t, size_t*) = nullptr;
    void (*destroy)(Handle) = nullptr;
    bool ready = false;
    static constexpr int kSigned16 = 0xD0, kOk = 0, kDone = -12;

    Mpg123() {
        void* lib = dlopen("libmpg123.so.0", RTLD_NOW | RTLD_LOCAL);
        const auto get = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)> >(dlsym(lib, name));
            return f != nullptr;
        };
        ready = lib && get(init, "mpg123_init") && get(create, "mpg123_new") && get(open, "mpg123_open") &&
                get(getFormat, "mpg123_getformat") && get(formatNone, "mpg123_format_none") &&
                get(format, "mpg123_format") && get(read, "mpg123_read") && get(destroy, "mpg123_delete") &&
                init() == kOk;
        if (!ready) logf("audio", "libmpg123 is not installed: the achievement and secret menu sounds are silent");
    }
};

}  // namespace

bool mp3Decode(const std::string& path, std::vector<int16_t>& out, int& rate, int& channels) {
    static const Mpg123 mpg;
    out.clear();
    if (!mpg.ready) return false;
    const std::unique_ptr<void, void (*)(void*)> file(mpg.create(nullptr, nullptr), mpg.destroy);
    long hz = 0;
    int encoding = 0;
    if (!file || mpg.open(file.get(), path.c_str()) != Mpg123::kOk ||
        mpg.getFormat(file.get(), &hz, &channels, &encoding) != Mpg123::kOk ||
        mpg.formatNone(file.get()) != Mpg123::kOk ||
        mpg.format(file.get(), hz, channels, Mpg123::kSigned16) != Mpg123::kOk)
        return false;
    rate = int(hz);
    std::vector<int16_t> part(32768);
    for (int state = Mpg123::kOk; state == Mpg123::kOk;) {
        size_t bytes = 0;
        state = mpg.read(file.get(), part.data(), part.size() * sizeof part[0], &bytes);
        out.insert(out.end(), part.begin(), part.begin() + ptrdiff_t(bytes / sizeof part[0]));
        if (state != Mpg123::kOk && state != Mpg123::kDone) return false;
    }
    return !out.empty();
}
#endif

}  // namespace menu_impl
}  // namespace rt::gfx
