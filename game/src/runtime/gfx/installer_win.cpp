// The installer's Windows calls (menu.cpp pageInstall), apart from menu.cpp so its
// names stay clear of windows.h's macros.
#include <string>

#include <windows.h>
#include <shellapi.h>

namespace rt::gfx {

// a program run and waited for, with no window: its exit code (-1: it could not start)
int installRunHidden(const std::wstring& cmd) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::wstring c = cmd;
    if (!CreateProcessW(nullptr, c.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return int(code);
}

// Windows' System32 folder (its tar.exe: .zip, .7z and .rar)
std::wstring installSystemDir() {
    wchar_t sys[MAX_PATH] = L"C:\\Windows\\System32";
    GetSystemDirectoryW(sys, MAX_PATH);
    return sys;
}

// a program started on its own (the installed game)
void installStart(const std::wstring& exe, const std::wstring& dir, const wchar_t* args) {
    ShellExecuteW(nullptr, L"open", exe.c_str(), args, dir.c_str(), SW_SHOWNORMAL);
}

}  // namespace rt::gfx
