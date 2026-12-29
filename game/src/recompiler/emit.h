#pragma once
#include <map>
#include <string>

#include "analysis.h"

// A build that tests which registers the markers leave out (regflow.h): Changed compares what a
// write-back leaves out with the Ctx, Needed ruins what a read-back leaves out
enum class RegCheck { Off, Changed, Needed };

class Emitter {
public:
    Emitter(const Image& img, const Analysis& an, const Config& cfg) : img_(img), an_(an), cfg_(cfg) {}
    bool write(const std::string& outDir, int files);
    void setRegCache(bool on) { regCache_ = on; }
    void setRegCheck(RegCheck check) { regCheck_ = check; }

private:
    using u32 = uint32_t;
    std::string fn(u32 a) const;
    std::string callTo(u32 t, u32 pc, bool needJb) const;
    // a return: to a local LR target, else to the caller; flush: write the cached registers back
    // first (not right after a call, whose results are in the Ctx: see function)
    std::string ret(const Function& f, bool flush = true) const;
    std::string cacheRegisters(const std::string& body, const std::string& start, std::string& decl) const;
    void function(const Function& f, std::string& o, const std::string& name, size_t index) const;
    bool insn(const Function& f, u32 pc, u32 w, std::string& o, bool& usesJb) const;
    void branchTo(const Function& f, u32 pc, u32 t, const std::string& c, std::string& o) const;
    bool branch(const Function& f, u32 pc, u32 w, std::string& o, bool& usesJb) const;
    bool loadStore(u32 pc, u32 w, std::string& o) const;
    bool op31(u32 pc, u32 w, std::string& o) const;
    bool op31Arithmetic(u32 w, std::string& o) const;
    bool op31Memory(u32 w, std::string& o) const;
    bool fp59(u32 w, std::string& o) const;
    bool fp63(u32 w, std::string& o) const;
    bool ps(const Function& f, u32 pc, u32 w, std::string& o) const;
    static bool writeFile(const std::string& path, const std::string& text);

    const Image& img_;
    const Analysis& an_;
    const Config& cfg_;
    bool regCache_ = true;
    RegCheck regCheck_ = RegCheck::Off;
    mutable size_t handed_ = 0, full_ = 0;  // registers the markers hand over, and without the analysis
    mutable int unplanned_ = 0;             // functions whose flow it does not follow
    mutable std::map<u32, int> injected_;  // hooks.txt injections placed, by address
};
