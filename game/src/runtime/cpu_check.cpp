// Windows: a CPU without the x86-64 level the program was built for (MGSTT_ARCH, x86-64-v3: AVX2,
// FMA, BMI2, MOVBE) stopped at the first such instruction with nothing on screen - not even a
// session log ("it doesn't display anything"). This file is compiled for the baseline
// (CMakeLists.txt) and runs as a C initializer, before the C++ initializers and main, which may
// already use those instructions: it says what is missing in a message box and exits.
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__)) && defined(MGSTT_CPU_CHECK)
#include <windows.h>
#include <intrin.h>

#include <cwchar>

namespace {

struct CpuFeatures {
    unsigned leaf1Ecx = 0;
    unsigned leaf7Ebx = 0;
    unsigned extended1Ecx = 0;
    bool osAvx = false;
};

CpuFeatures queryCpuFeatures() {
    CpuFeatures features;
    int registers[4]{};

    __cpuid(registers, 0);
    const unsigned maxLeaf = unsigned(registers[0]);
    if (maxLeaf >= 1) {
        __cpuid(registers, 1);
        features.leaf1Ecx = unsigned(registers[2]);
    }
    if (maxLeaf >= 7) {
        __cpuidex(registers, 7, 0);
        features.leaf7Ebx = unsigned(registers[1]);
    }

    __cpuid(registers, int(0x80000000u));
    if (unsigned(registers[0]) >= 0x80000001u) {
        __cpuid(registers, int(0x80000001u));
        features.extended1Ecx = unsigned(registers[2]);
    }

    // AVX state saved by the OS (OSXSAVE, XCR0 bits 1 and 2).
    features.osAvx = (features.leaf1Ecx & (1u << 27)) && (_xgetbv(0) & 6) == 6;
    return features;
}

int checkCpu() {
    const CpuFeatures cpu = queryCpuFeatures();
    struct Need {
        bool ok;
        const wchar_t* name;
    } const needs[] = {
        {(cpu.leaf1Ecx & (1u << 28)) && cpu.osAvx, L"AVX"},
        {(cpu.leaf7Ebx & (1u << 5)) && cpu.osAvx, L"AVX2"},
        {(cpu.leaf1Ecx & (1u << 12)) != 0, L"FMA"},
        {(cpu.leaf7Ebx & (1u << 3)) && (cpu.leaf7Ebx & (1u << 8)), L"BMI1/BMI2"},
        {(cpu.leaf1Ecx & (1u << 22)) != 0, L"MOVBE"},
        {(cpu.extended1Ecx & (1u << 5)) != 0, L"LZCNT"},
        {(cpu.leaf1Ecx & (1u << 29)) != 0, L"F16C"},
    };
    wchar_t missing[128] = L"";
    for (const Need& n : needs)
        if (!n.ok) {
            if (missing[0]) wcscat_s(missing, L", ");
            wcscat_s(missing, n.name);
        }
    // MGSTT_CPU_CHECK_TEST=1: the failure path as if something were missing, to stderr instead of a
    // message box, exit code 3 (proves the check runs before anything else)
    const bool test = GetEnvironmentVariableW(L"MGSTT_CPU_CHECK_TEST", nullptr, 0) != 0;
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
