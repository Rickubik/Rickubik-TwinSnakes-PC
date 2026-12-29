// mgsrecomp: translates the game's main.dol, and the modules layout.txt names (shared/mgso.rel,
// the game's own code), into C++ (one function per guest entry point).
//
//   mgsrecomp <disc image | main.dol> <config dir> <out dir> [--files N]
//
// Writes <out>/funcs.h, <out>/code_NNN.cpp, <out>/table.cpp and <out>/functions.txt.
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "analysis.h"
#include "emit.h"

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(
            stderr,
            "usage: mgsrecomp <main.dol> <config dir> <out dir> [--files N] [--no-regcache] [--regcheck changed|needed]\n");
        return 2;
    }
    int files = 48;
    bool regCache = true;
    RegCheck regCheck = RegCheck::Off;
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "--files")) {
            if (i + 1 >= argc) {
                fprintf(stderr, "--files requires a positive integer\n");
                return 2;
            }
            const char* value = argv[++i];
            char* end = nullptr;
            errno = 0;
            const long parsed = strtol(value, &end, 10);
            if (errno == ERANGE || end == value || *end != '\0' || parsed <= 0 || parsed > INT_MAX) {
                fprintf(stderr, "invalid --files value: %s (expected a positive integer)\n", value);
                return 2;
            }
            files = int(parsed);
        } else if (!strcmp(argv[i], "--no-regcache")) {
            regCache = false;  // guest registers in Ctx throughout (emit.cpp)
        } else if (!strcmp(argv[i], "--regcheck") && i + 1 < argc) {
            regCheck = !strcmp(argv[++i], "needed") ? RegCheck::Needed : RegCheck::Changed;
        }
    }

    const auto t0 = std::chrono::steady_clock::now();
    Image img;
    if (!img.load(argv[1])) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    Config cfg;
    if (!cfg.load(argv[2])) return 1;
    for (uint32_t at : cfg.embedded) {
        if (!img.addEmbedded(at)) {
            fprintf(stderr, "no embedded image at %08X\n", at);
            return 1;
        }
    }
    for (auto& r : cfg.rels) {
        std::string err;
        if (!img.addRel(r.path, r.addr, r.bss, err)) {
            fprintf(stderr, "module %s: %s\n", r.path.c_str(), err.c_str());
            return 1;
        }
    }
    if (!cfg.applyTiming(img)) return 1;
    if (!cfg.timing.empty())
        printf("  timing.txt: %zu instructions and %zu data words\n", cfg.timing.size(), cfg.dataPatches.size());
    for (auto& s : img.sections)
        printf("  %-4s %08X-%08X %s\n", s.name.c_str(), s.addr, s.end(), s.text ? "text" : "data");
    Analysis an(img, cfg);
    an.run();

    std::filesystem::create_directories(argv[3]);
    Emitter em(img, an, cfg);
    em.setRegCache(regCache);
    em.setRegCheck(regCheck);
    if (!em.write(argv[3], files)) return 1;

    size_t insns = 0, tables = 0;
    for (auto& [e, f] : an.funcs) {
        insns += f.insns.size();
        tables += f.tables.size();
    }
    {
        const std::string listPath = std::string(argv[3]) + "/functions.txt";
        std::ofstream lst(listPath, std::ios::binary);
        if (!lst) {
            fprintf(stderr, "cannot write %s\n", listPath.c_str());
            return 1;
        }
        for (auto& [e, f] : an.funcs) {
            char buf[128];
            snprintf(buf, sizeof buf, "%08X %6zu", e, f.insns.size());
            lst << buf;
            if (auto it = cfg.names.find(e); it != cfg.names.end()) lst << " " << it->second;
            lst << "\n";
        }
        for (auto& n : an.notes) lst << "# " << n << "\n";
        lst.flush();
        if (!lst) {
            fprintf(stderr, "failed writing %s\n", listPath.c_str());
            return 1;
        }
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("mgsrecomp: %zu functions, %zu instructions (with overlap), %zu jump tables, %zu notes, %.1fs\n",
           an.funcs.size(), insns, tables, an.notes.size(), secs);
    for (auto& [s, end] : an.codeLimit) printf("  code %08X-%08X\n", s, end);
    return 0;
}
