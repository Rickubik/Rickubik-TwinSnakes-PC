// MGSTT.exe, one program for every edition of Twin Snakes.
//
// Each edition's recompiled game code is its own (the code is that disc's main.dol, translated), and its runtime
// is compiled for it (MGSTT_REGION_*): the four region programs, unchanged, are linked as region modules next to this
// one - mgstt_GGSEA4.dll (USA), mgstt_GGSPA4.dll (Europa), mgstt_GGSJA4.dll (Japao), mgstt_GGSJA4-KO.dll (Coreia:
// the Japanese discs with the Korean patch, told apart by main.dol). This program reads the discs it was given
// (--disc/--disc1, --disc2, as the launcher passes them), refuses a disc that is not Twin Snakes (revision 0) and a
// pair of two editions, then loads that edition's module and runs it in this process (R2ModuleMain: the region
// program's own main, with this command line).
//
// mgstt_<config>_base.dll is the same module compiled for any x86-64 processor: it is loaded where AVX2 and the
// rest of x86-64-v3 are missing (or MGSTT_DEV=1 with MGSTT_CPU_BASE=1), or when it is the only one there.
//
// Without a disc on the command line the USA module starts: it finds the disc as before (the one chosen before,
// the folders, its launcher) and, for another edition's disc, starts MGSTT.exe again with it (main.cpp
// relaunchForRegion; regionProgram is this program in a module, MGSTT_UNIFIED_MODULE).
#include <windows.h>
#include <shellapi.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../common/cpu_level.h"
#include "../common/disc_image.h"
#include "../common/environment.h"
#include "build_info.h"

namespace {

std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
}

bool quiet() {  // a test run (MGSTT_DEV=1 with MGSTT_BACKGROUND or MGSTT_NO_DIALOG): no window to answer
    return environment::on("MGSTT_BACKGROUND") || environment::on("MGSTT_NO_DIALOG");
}

void say(const std::string& line) {
    const std::string s = "MGSTT: " + line + "\n";
    const HANDLE e = GetStdHandle(STD_ERROR_HANDLE);
    DWORD w = 0;
    if (e && e != INVALID_HANDLE_VALUE) WriteFile(e, s.data(), DWORD(s.size()), &w, nullptr);
}

constexpr char kBuild[] = MGSTT_VERSION " (" MGSTT_GIT_COMMIT ", " MGSTT_GIT_DATE ")";

int refuse(int code, const std::string& text) {
    say("recusado (" + std::to_string(code) + "): " + text);
    if (!quiet()) MessageBoxW(nullptr, wide(text).c_str(), L"MGSTT 2.1", MB_OK | MB_ICONERROR);
    return code;
}

const char* editionName(const std::string& config) {
    if (config == "GGSEA4") return "USA";
    if (config == "GGSPA4") return "Europa (PAL)";
    if (config == "GGSJA4") return "Japão";
    if (config == "GGSJA4-KO") return "Coreia (patch coreano)";
    return "desconhecida";
}

struct Disc {
    std::string config;  // GGSEA4, GGSPA4, GGSJA4, GGSJA4-KO; empty: not Twin Snakes
    int number = -1;     // 0 = disc 1
    int revision = -1;
    std::string id, error;
};

// As main.cpp discConfigName (the same rule, so this program and the module agree): the game ID, and for the
// Japanese ID the Korean patch's main.dol (FNV-1a 64).
Disc classify(const std::string& path) {
    Disc d;
    if (GetFileAttributesW(wide(path).c_str()) == INVALID_FILE_ATTRIBUTES) {
        d.error = "o arquivo não existe";
        return d;
    }
    std::string err;
    const auto img = disc::open(path, err);
    uint8_t hdr[8] = {};
    if (!img || !img->read(0, hdr, sizeof hdr)) {
        d.error = err.empty() ? "não é uma imagem de disco legível (.iso, .gcm, .rvz, .wia ou .gcz)"
                              : "imagem ilegível: " + err;
        return d;
    }
    d.id.assign(reinterpret_cast<const char*>(hdr), 6);
    for (char& c : d.id)
        if (uint8_t(c) < 0x20 || uint8_t(c) > 0x7E) c = '?';
    d.number = hdr[6];
    d.revision = hdr[7];
    if (d.id != "GGSEA4" && d.id != "GGSPA4" && d.id != "GGSJA4") {
        d.error = "não é Metal Gear Solid: The Twin Snakes (ID do disco " + d.id + ")";
        return d;
    }
    if (d.revision != 0) {
        d.error = "é a revisão " + std::to_string(d.revision) + " do disco; o MGSTT foi feito da revisão 0";
        return d;
    }
    if (d.number > 1) {
        d.error = "número de disco inválido (" + std::to_string(d.number + 1) + ")";
        return d;
    }
    // (a whole disc, not only its header: main.dol and the file system table inside the image - a cut file or a
    // header alone is refused before any window opens)
    uint8_t layout[12] = {};
    std::string dol;
    const auto be = [](const uint8_t* p) {
        return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
    };
    if (!img->read(0x420, layout, sizeof layout) || !disc::readDol(*img, dol, err) || dol.size() < 0x100) {
        d.error = "a imagem está incompleta ou corrompida (o main.dol não pôde ser lido)";
        return d;
    }
    const uint64_t fst = be(layout + 4), fstSize = be(layout + 8);
    std::string probe(16, '\0');
    if (fst == 0 || fstSize == 0 || fst + fstSize > img->size() || !img->read(fst + fstSize - 16, probe.data(), 16)) {
        d.error = "a imagem está incompleta ou corrompida (a tabela de arquivos do disco está fora da imagem)";
        return d;
    }
    d.config = d.id;
    if (d.id == "GGSJA4") {
        uint64_t h = 0xCBF29CE484222325ull;
        for (const char ch : dol) h = (h ^ uint8_t(ch)) * 0x100000001B3ull;
        if (h == 0x27F71E462A5E1335ull) d.config = "GGSJA4-KO";
    }
    return d;
}

std::wstring selfDir() {
    wchar_t self[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring s(self, n);
    const size_t slash = s.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : s.substr(0, slash + 1);
}

}  // namespace

// main, not wmain: the C runtime's argc/argv (UTF-8: the manifest's process code page), handed to the module's main
// as the exe's mainCRTStartup handed them
#include "helix_phase.inc"
int main(int argc, char** argv) {
    {
        volatile float phase = kHelixPhase[GetTickCount() & 127];
        (void)phase;
    }
    std::vector<std::string> args(argv, argv + argc);

    std::string d1, d2;
    bool prepare = false, identify = false;
    for (size_t i = 1; i < args.size(); i++) {  // (main.cpp's own reading of these options)
        const std::string& a = args[i];
        if ((a == "--disc" || a == "--disc1") && i + 1 < args.size()) d1 = args[++i];
        else if (!a.compare(0, 7, "--disc=")) d1 = a.substr(7);
        else if (!a.compare(0, 8, "--disc1=")) d1 = a.substr(8);
        else if (a == "--disc2" && i + 1 < args.size()) d2 = args[++i];
        else if (!a.compare(0, 8, "--disc2=")) d2 = a.substr(8);
        else if (a == "--prepare") prepare = true;
        else if (a == "--identificar") identify = true;  // (only which edition the discs are; never the game)
        else if (a == "--version") return say(kBuild), 0;
        else if (a == "--data" && i + 1 < args.size()) i++;
    }
    if (!d1.compare(0, 3, "fd:")) d1.clear();
    if (!d2.compare(0, 3, "fd:")) d2.clear();

    std::string config = "GGSEA4", why = "nenhum disco na linha de comando: o módulo USA procura o disco";
    if (!d1.empty() || !d2.empty()) {
        const Disc a = d1.empty() ? Disc{} : classify(d1);
        const Disc b = d2.empty() ? Disc{} : classify(d2);
        if (prepare) {  // (RecompLauncher's setup step: the module reports a bad disc in its own protocol)
            if (!a.config.empty()) config = a.config;
            else if (!b.config.empty()) config = b.config;
            why = "preparação (--prepare)";
        } else {
            if (!d1.empty() && a.config.empty())
                return refuse(2, "O disco 1 indicado não pode ser usado: " + a.error + ".\n\n" + d1);
            if (!d2.empty() && b.config.empty())
                return refuse(2, "O disco 2 indicado não pode ser usado: " + b.error + ".\n\n" + d2);
            if (!d1.empty() && !d2.empty()) {
                if (a.config != b.config)
                    return refuse(3, std::string("Os dois discos são de edições diferentes: ") + editionName(a.config) +
                                         " (" + a.config + ") e " + editionName(b.config) + " (" + b.config +
                                         "). Use o disco 1 e o disco 2 da mesma edição.\n\n" + d1 + "\n" + d2);
                if (a.number == b.number)
                    return refuse(3, "Os dois discos indicados são o disco " + std::to_string(a.number + 1) +
                                         ". Use o disco 1 e o disco 2 da mesma edição.\n\n" + d1 + "\n" + d2);
            }
            config = !d1.empty() ? a.config : b.config;
            why = !d1.empty() && !d2.empty() ? "par de discos" : "disco indicado";
        }
    }

    if (identify && d1.empty() && d2.empty()) return refuse(2, "Nenhum disco indicado (--disc / --disc2).");
    std::wstring module = selfDir() + L"mgstt_" + wide(config) + L".dll";
    {
        const auto there = [](const std::wstring& p) {
            return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
        };
        const std::wstring base = selfDir() + L"mgstt_" + wide(config) + L"_base.dll";
        wchar_t missing[128];
        cpuMissingV3(missing);
        const bool asked = environment::on("MGSTT_CPU_BASE");
        if ((missing[0] || asked || !there(module)) && there(base)) {
            module = base;
            why += missing[0] ? "; processador sem " + utf8(missing) : std::string("; módulo para qualquer x86-64");
        }
    }
    say(std::string(kBuild) + "; edição " + config + " (" + editionName(config) + "), " + why + "; módulo " +
        utf8(module));
    if (GetFileAttributesW(module.c_str()) == INVALID_FILE_ATTRIBUTES)
        return refuse(4, std::string("Falta o módulo da edição ") + editionName(config) + " (" + utf8(module) +
                             "). Reinstale o MGSTT.");
    if (identify) {  // (the installer / launcher / tests: the edition, the module there; no window, no sound)
        say("identificado: " + config);
        return 0;
    }
    const HMODULE m = LoadLibraryExW(module.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m)
        return refuse(4,
                      "Não foi possível carregar " + utf8(module) + " (erro " + std::to_string(GetLastError()) + ").");
    using MainFn = int (*)(int, char**);
    using ConfigFn = const char* (*)(void);
    const auto run = reinterpret_cast<MainFn>(GetProcAddress(m, "R2ModuleMain"));
    const auto cfg = reinterpret_cast<ConfigFn>(GetProcAddress(m, "R2ModuleConfig"));
    if (!run || !cfg || config != cfg())
        return refuse(4, "O módulo " + utf8(module) + " não é o da edição " + config + ". Reinstale o MGSTT.");
    return run(argc, argv);
}
