// What of x86-64-v3 (AVX2, FMA, BMI2, MOVBE...: CMake's MGSTT_ARCH) this processor lacks. Included only by code
// compiled for the baseline (src/unified/host.cpp, src/runtime/cpu_check.cpp).
#pragma once
#include <windows.h>
#include <intrin.h>

#include <cwchar>

// The missing instruction sets' names, separated by commas; empty: none
inline void cpuMissingV3(wchar_t (&missing)[128]) {
    missing[0] = 0;
    unsigned leaf1Ecx = 0, leaf7Ebx = 0, extended1Ecx = 0;
    int registers[4]{};

    __cpuid(registers, 0);
    const unsigned maxLeaf = unsigned(registers[0]);
    if (maxLeaf >= 1) {
        __cpuid(registers, 1);
        leaf1Ecx = unsigned(registers[2]);
    }
    if (maxLeaf >= 7) {
        __cpuidex(registers, 7, 0);
        leaf7Ebx = unsigned(registers[1]);
    }
    __cpuid(registers, int(0x80000000u));
    if (unsigned(registers[0]) >= 0x80000001u) {
        __cpuid(registers, int(0x80000001u));
        extended1Ecx = unsigned(registers[2]);
    }
    // AVX state saved by the OS (OSXSAVE, XCR0 bits 1 and 2).
    const bool osAvx = (leaf1Ecx & (1u << 27)) && (_xgetbv(0) & 6) == 6;

    const struct {
        bool ok;
        const wchar_t* name;
    } needs[] = {
        {(leaf1Ecx & (1u << 28)) && osAvx, L"AVX"},
        {(leaf7Ebx & (1u << 5)) && osAvx, L"AVX2"},
        {(leaf1Ecx & (1u << 12)) != 0, L"FMA"},
        {(leaf7Ebx & (1u << 3)) && (leaf7Ebx & (1u << 8)), L"BMI1/BMI2"},
        {(leaf1Ecx & (1u << 22)) != 0, L"MOVBE"},
        {(extended1Ecx & (1u << 5)) != 0, L"LZCNT"},
        {(leaf1Ecx & (1u << 29)) != 0, L"F16C"},
    };
    for (const auto& n : needs)
        if (!n.ok) {
            if (missing[0]) wcscat_s(missing, L", ");
            wcscat_s(missing, n.name);
        }
}
