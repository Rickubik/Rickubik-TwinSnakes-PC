// Function discovery for a DOL without symbols.
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <unordered_set>

#include "image.h"

struct JumpTable {
    uint32_t table = 0;
    std::vector<uint32_t> targets;
    bool guessed = false;  // no bounds check found: size inferred from the entries
};

struct Function {
    uint32_t entry = 0;
    std::vector<uint32_t> insns;            // sorted
    std::set<uint32_t> labels;              // branch targets inside the body
    std::map<uint32_t, JumpTable> tables;   // bctr address -> table
    std::set<uint32_t> tailEntries;         // fallthrough/branch into another entry: call + return
    // Code addresses the function loads into LR itself (lis/addi + mtlr) before branching away:
    // the blr that ends the branch target "returns" into this function (hand-written assembly).
    // Labels in the body; every return checks LR.
    std::set<uint32_t> lrTargets;
};

struct Config {
    std::map<uint32_t, std::string> names;   // symbols.txt: addr -> name
    std::map<uint32_t, std::string> hooks;   // hooks.txt: replaced by hle_<name>
    std::set<uint32_t> saveCtx;              // functions that return twice (OSSaveContext)
    std::set<uint32_t> extraEntries;         // entries the analysis cannot see
    std::set<uint32_t> notEntries;           // false positives to drop
    std::set<uint32_t> idleLoops;            // spin-wait loop heads: block until an event is due
    // hooks.txt "inject before|after <addr> <statement>": a runtime call placed around one guest
    // instruction, written against the Ctx (c.r[N]) like the emitted code before register caching
    struct Inject {
        bool after;
        std::string code;
    };
    std::multimap<uint32_t, Inject> injects;
    std::vector<std::string> includes;       // hooks.txt "include <header>": added to every code file
    std::vector<uint32_t> embedded;          // layout.txt "embedded <addr>": DOL images inside the DOL
    // layout.txt "rel <disc path> <module addr> <bss addr>": a module linked ahead of time
    struct Rel {
        std::string path;
        uint32_t addr, bss;
    };
    std::vector<Rel> rels;
    // timing.txt (optional): values the translation gives in place of the disc's, at one instruction each
    struct Timing {
        enum Kind { Imm, Word, F32, F64 } kind;
        uint32_t addr;
        int32_t from, to;  // Imm: the immediate operand on the disc, and as translated
        uint32_t word;     // Word: the instruction
        double was, value; // F32 / F64: the constant the lfs / lfd loads on the disc, and as translated
    };
    std::vector<Timing> timing;
    std::map<uint32_t, double> constants;  // the F32 / F64 lines, by address
    struct DataPatch {
        uint32_t addr, from, to;
    };
    std::vector<DataPatch> dataPatches;  // "data" lines: the runtime writes them once the module is linked
    bool load(const std::string& dir);
    bool applyTiming(Image& img) const;  // the Imm and Word lines into the image; every line checked against it
};

class Analysis {
public:
    Analysis(const Image& img, const Config& cfg) : img_(img), cfg_(cfg) {}
    void run();

    std::set<uint32_t> entries;
    std::map<uint32_t, Function> funcs;
    std::map<uint32_t, uint32_t> codeLimit;  // section start -> end of code (data follows)
    std::vector<std::string> notes;

private:
    bool inText(uint32_t a) const;
    bool inCode(uint32_t a) const;
    bool walk(uint32_t entry, Function* out, std::vector<uint32_t>* calls, bool limitToCode);
    bool findJumpTable(uint32_t bctr, JumpTable& jt) const;
    void scanConstants(std::set<uint32_t>& cands) const;
    void scanData(std::set<uint32_t>& cands, const std::unordered_set<uint32_t>& tableWords) const;
    void scanGaps(std::set<uint32_t>& cands) const;

    const Image& img_;
    const Config& cfg_;
};
