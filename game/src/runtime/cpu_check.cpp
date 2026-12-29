// Windows: a CPU without the x86-64 level the program was built for (MGSTT_ARCH, x86-64-v3: AVX2,
// FMA, BMI2, MOVBE) stopped at the first such instruction with nothing on screen - not even a
// session log ("it doesn't display anything"). This file is compiled for the baseline
// (CMakeLists.txt) and runs as a C initializer, before the C++ initializers and main, which may
// already use those instructions: it says what is missing in a message box and exits. (A package with the
// baseline module, mgstt_<config>_base.dll, never gets here: MGSTT.exe loads that one, src/unified/host.cpp.)
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__)) && defined(MGSTT_CPU_CHECK)
#include <windows.h>

#include <cwchar>

#include "../common/cpu_level.h"

namespace {

int checkCpu() {
    wchar_t missing[128];
    cpuMissingV3(missing);
    // MGSTT_CPU_CHECK_TEST=1 (with MGSTT_DEV=1): the failure path as if something were missing, to stderr instead of
    // a message box, exit code 3 (proves the check runs before anything else)
    const bool test = GetEnvironmentVariableW(L"MGSTT_DEV", nullptr, 0) != 0 &&
                      GetEnvironmentVariableW(L"MGSTT_CPU_CHECK_TEST", nullptr, 0) != 0;
    if (!missing[0] && !test) return 0;
    if (!missing[0]) wcscpy_s(missing, L"nothing (MGSTT_CPU_CHECK_TEST)");
    wchar_t msg[512];
    swprintf_s(msg,
               L"MGSTT needs a processor with AVX2 (Intel Haswell / 4th generation Core, AMD Ryzen or "
               L"newer).\n\nThis processor lacks: %ls.",
               missing);
    if (test) {
        char line[600];
        const int n = WideCharToMultiByte(CP_UTF8, 0, msg, -1, line, sizeof line - 2, nullptr, nullptr);
        DWORD written = 0;
        if (n > 0) WriteFile(GetStdHandle(STD_ERROR_HANDLE), line, DWORD(n - 1), &written, nullptr);
        ExitProcess(3);
    }
    MessageBoxW(nullptr, msg, L"MGSTT", MB_OK | MB_ICONERROR);
    ExitProcess(1);
}

}  // namespace

// C initializers (.CRT$XI*) run before the C++ ones (.CRT$XC*) and main
#pragma section(".CRT$XIY", long, read)
extern "C" __declspec(allocate(".CRT$XIY")) int (*const mgsttCpuCheck)(void) = checkCpu;
#endif
