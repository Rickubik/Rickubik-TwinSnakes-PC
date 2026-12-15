/* The two programs a player sees: MGS Twin Snakes.exe starts the game, MGS Twin Snakes - Launcher.exe its launcher (--launcher).
   Both start the real program in bin\ - the universal host selects the region module:
   MGSTT.exe selects the appropriate regional module
   (main.cpp relaunchForRegion) - pass their own arguments on, and wait for it (its exit code is theirs).
   Built with -DMGSTT_LAUNCHER for the launcher's, -DMGSTT_INSTALLER for the installer's (the package's own). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

#define BIG 32768

static const wchar_t* skipArg0(const wchar_t* c) {
    if (*c == L'"') {
        c++;
        while (*c && *c != L'"') c++;
        if (*c) c++;
    } else
        while (*c && *c != L' ' && *c != L'\t') c++;
    while (*c == L' ' || *c == L'\t') c++;
    return c;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR cmdLine, int show) {
    (void)inst, (void)prev, (void)cmdLine, (void)show;
    static wchar_t dir[BIG], exe[BIG], cmd[BIG];
    DWORD n = GetModuleFileNameW(NULL, dir, BIG);
    if (!n || n >= BIG) return 1;
    wchar_t* slash = wcsrchr(dir, L'\\');
    if (!slash) return 1;
    wcscpy(slash, L"\\bin");
    _snwprintf(exe, BIG, L"%ls\\MGSTT.exe", dir);
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(NULL,
                    L"bin\\MGSTT.exe is missing: reinstall MGS Twin Snakes.\n\n"
                    L"bin\\MGSTT.exe não foi encontrado: reinstale o MGS Twin Snakes.",
                    L"MGS Twin Snakes", MB_ICONERROR);
        return 1;
    }
#ifdef MGSTT_LAUNCHER
    _snwprintf(cmd, BIG, L"\"%ls\" --launcher %ls", exe, skipArg0(GetCommandLineW()));
#elif defined(MGSTT_INSTALLER) /* the installer: Instalar MGS Twin Snakes.exe, next to the package */
    _snwprintf(cmd, BIG, L"\"%ls\" --install %ls", exe, skipArg0(GetCommandLineW()));
#else
    _snwprintf(cmd, BIG, L"\"%ls\" %ls", exe, skipArg0(GetCommandLineW()));
#endif
    /* the game in a job that ends with this process: closed from outside, this one takes it along */
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
        ZeroMemory(&li, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    STARTUPINFOW si;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, dir, &si, &pi)) {
        MessageBoxW(NULL, L"MGS Twin Snakes could not start.\n\nO MGS Twin Snakes não pôde iniciar.",
                    L"MGS Twin Snakes", MB_ICONERROR);
        return 1;
    }
    if (job && !AssignProcessToJobObject(job, pi.hProcess)) {
        CloseHandle(job);
        job = NULL;
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    for (;;) { /* a restart of it (a reset, another region's program) still running: wait for that too */
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION ai;
        if (!job || !QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &ai, sizeof ai, NULL) ||
            ai.ActiveProcesses == 0)
            break;
        Sleep(250);
    }
    return (int)code;
}
