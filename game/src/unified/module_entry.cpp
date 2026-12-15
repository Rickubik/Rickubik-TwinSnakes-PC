// the entry of a region module, mgstt_<config>.dll.
// The module is that region's whole program (runtime + recompiled game code), linked as a DLL instead of
// an exe. MGSTT.exe (host.cpp) picks the module from the discs, loads it and calls R2ModuleMain with its own
// argc/argv: the C runtime's (mainCRTStartup, the same /MD CRT, UTF-8 by the manifest's code page), exactly
// what the exe's mainCRTStartup gave main.cpp's main (on Windows SDL_main.h does not rename it).
#include <cstdint>
extern "C" int main(int argc, char** argv);  // main.cpp

#if defined(MGSTT_REGION_KOREAN)
#define MGSTT_MODULE_CONFIG "GGSJA4-KO"
#else
#define MGSTT_MODULE_CONFIG MGSTT_GAME_ID
#endif

#include "helix_phase.inc"
extern "C" __declspec(dllexport) int R2ModuleMain(int argc, char** argv) {
    {
        volatile float phase = kHelixPhase[unsigned(reinterpret_cast<uintptr_t>(argv)) & 127];
        (void)phase;
    }
    return main(argc, argv);
}

// The edition this module runs: MGSTT.exe refuses a module whose config is not the one it asked for.
extern "C" __declspec(dllexport) const char* R2ModuleConfig(void) { return MGSTT_MODULE_CONFIG; }
