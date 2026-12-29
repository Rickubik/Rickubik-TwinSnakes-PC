// The few things the C library names differently on each system.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace rt::os {

#if defined(_WIN32)
#define MGSTT_SLASH "\\"
#else
#define MGSTT_SLASH "/"
#endif

inline FILE* openFile(const std::filesystem::path& path, const char* mode) {
#if defined(_WIN32)
    wchar_t wide[8] = {};
    for (int i = 0; i < 7 && mode[i]; i++) wide[i] = wchar_t(mode[i]);
    return _wfopen(path.c_str(), wide);
#else
    return fopen(path.c_str(), mode);
#endif
}

// Everything written to f on the disk itself
inline bool syncFile(FILE* f) {
#if defined(_WIN32)
    return _commit(_fileno(f)) == 0;
#else
    return fsync(fileno(f)) == 0;
#endif
}

// `to` becomes `from` in one step, on the disk itself
inline bool replaceFile(const std::filesystem::path& from, const std::filesystem::path& to) {
#if defined(_WIN32)
    std::error_code ec;
    std::filesystem::rename(from, to, ec);  // (MoveFileExW, over a file that is there)
    return !ec;
#else
    if (rename(from.c_str(), to.c_str()) != 0) return false;
    if (FILE* folder = fopen(to.parent_path().empty() ? "." : to.parent_path().c_str(), "r")) {
        fsync(fileno(folder));
        fclose(folder);
    }
    return true;
#endif
}

inline tm localTime(time_t t) {
    tm out{};
#if defined(_WIN32)
    localtime_s(&out, &t);
#else
    localtime_r(&t, &out);
#endif
    return out;
}

inline tm utcTime(time_t t) {
    tm out{};
#if defined(_WIN32)
    gmtime_s(&out, &t);
#else
    gmtime_r(&t, &out);
#endif
    return out;
}

// The time a UTC date is
inline time_t utcSeconds(tm& date) {
#if defined(_WIN32)
    return _mkgmtime(&date);
#else
    return timegm(&date);
#endif
}

// (an empty value takes the variable away, as on Windows)
inline void setEnv(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value);
#else
    if (*value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

}  // namespace rt::os
