// The register analysis (game/src/recompiler/regflow.h) against a run that hands over everything:
// random functions are written both as text, for the analysis, and as steps that run here. The run
// with the analysis' sets must leave the same Ctx at every write-back and read the same values.
#include "regflow.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

using regflow::Plan;
using regflow::Regs;

namespace {

constexpr int kRegs = 8;  // r0..r7; r1 goes to the Ctx with every assignment

struct Op {
    enum Kind { Set, Maybe, Use, Branch, Goto, Switch, WriteBack, ReadBack, Call, Return } kind;
    int dst = 0, a = 0, b = 0;
    int to = -1;             // Branch: where a false test goes; Goto: the label
    int mark = -1;
    std::vector<int> cases{};  // Switch
    int after = -1;          // Switch: past its end
};

uint32_t mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    return x ^ x >> 16;
}

struct Function {
    std::string text;
    std::vector<Op> ops;
    std::vector<int> labels;
    int marks = 0;
};

class Writer {
public:
    explicit Writer(uint32_t seed) : rng_(seed) {}

    Function make() {
        const int labels = pick(4);
        f_.labels.assign(size_t(labels), -1);
        block(3 + pick(8), 0);
        for (int i = 0; i < labels; i++) {
            f_.text += "L_" + std::to_string(i) + ":\n";
            f_.labels[size_t(i)] = int(f_.ops.size());
            block(1 + pick(6), 0);
        }
        mark(Op::WriteBack);  // (falling off the end: a return)
        add({Op::Return});
        return std::move(f_);
    }

private:
    int pick(int n) { return int(rng_() % uint32_t(n)); }
    int reg() { return pick(kRegs); }
    static std::string r(int n) { return "r" + std::to_string(n); }
    int add(Op op) {
        f_.ops.push_back(std::move(op));
        return int(f_.ops.size()) - 1;
    }

    void mark(Op::Kind kind) {
        f_.text += kind == Op::WriteBack ? "@F@ " : "@R@ ";
        Op op{kind};
        op.mark = f_.marks++;
        add(op);
    }

    void block(int count, int depth) {
        for (int i = 0; i < count; i++) statement(depth);
    }

    void statement(int depth) {
        Op op{Op::Set, reg(), reg(), reg()};
        const int kind = pick(depth < 3 ? 14 : 9);
        if (kind < 4) {
            f_.text += r(op.dst) + " = " + r(op.a) + " + " + r(op.b) + ";";
            if (op.dst == 1) f_.text += " c.r[1] = r1;";
            f_.text += "  // r9 = 0\n";
            add(op);
        } else if (kind == 4) {
            if (op.dst == 1) op.dst = 2;
            op.kind = Op::Maybe;
            f_.text += "test(" + r(op.a) + ") && (" + r(op.dst) + " = " + r(op.b) + ");\n";
            add(op);
        } else if (kind == 5) {
            op.kind = Op::Use;
            f_.text += "wr32((" + r(op.a) + " + 4u), " + r(op.b) + ");\n";
            add(op);
        } else if (kind < 8) {
            mark(Op::WriteBack);
            f_.text += "f_80001000(c); ";
            add({Op::Call});
            mark(Op::ReadBack);
            f_.text += "\n";
        } else if (kind == 8) {
            if (f_.labels.empty()) return;
            op.kind = Op::Goto;
            op.to = pick(int(f_.labels.size()));
            f_.text += "goto L_" + std::to_string(op.to) + ";\n";
            add(op);
        } else if (kind < 12) {
            op.kind = Op::Branch;
            f_.text += "if (test(" + r(op.a) + ")) " + (pick(2) ? "[[unlikely]] {\n" : "{\n");
            const int test = add(op);
            block(1 + pick(3), depth + 1);
            f_.text += "}";
            if (pick(2)) {
                Op over{Op::Goto};
                over.after = 0;
                const int end = add(over);
                f_.ops[size_t(test)].to = int(f_.ops.size());
                f_.text += " else {\n";
                block(1 + pick(3), depth + 1);
                f_.text += "}";
                f_.ops[size_t(end)].after = int(f_.ops.size());
            } else {
                f_.ops[size_t(test)].to = int(f_.ops.size());
            }
            f_.text += "\n";
        } else if (kind == 12) {
            op.kind = Op::Switch;
            f_.text += "switch (" + r(op.a) + ") {\n";
            const int head = add(op);
            const int cases = 1 + pick(3);
            const bool other = pick(2) != 0;
            for (int i = 0; i < cases; i++) {
                f_.text += other && i == cases - 1 ? std::string("default: ") : "case " + std::to_string(i) + "u: ";
                f_.ops[size_t(head)].cases.push_back(int(f_.ops.size()));
                block(1 + pick(2), depth + 1);  // (falls into the next case)
            }
            f_.text += "}\n";
            if (!other) f_.ops[size_t(head)].cases.push_back(int(f_.ops.size()));
        } else {
            mark(Op::WriteBack);
            f_.text += "return;\n";
            add({Op::Return});
        }
    }

    std::mt19937 rng_;
    Function f_;
};

// What a run shows outside: the values it uses, and the Ctx at each write-back
std::vector<uint32_t> run(const Function& f, int start, const Plan* plan, uint32_t seed) {
    std::vector<uint32_t> seen;
    uint32_t ctx[kRegs], local[kRegs];
    for (int i = 0; i < kRegs; i++) {
        ctx[i] = mix(seed + uint32_t(i));
        local[i] = !plan || plan->entry.has(0, uint32_t(i)) ? ctx[i] : 0xDEAD0000u + uint32_t(i);
    }
    size_t at = size_t(start);
    for (uint32_t step = 0; step < 400; step++) {
        const Op& op = f.ops[at++];
        const auto test = [&](int reg) { return (mix(local[reg] ^ seed ^ step * 77u) & 1) != 0; };
        const auto assign = [&](uint32_t value) {
            local[op.dst] = value;
            if (op.dst == 1) ctx[1] = value;
        };
        switch (op.kind) {
        case Op::Set: assign(mix(local[op.a] + local[op.b] * 3 + 1)); break;
        case Op::Maybe:
            if (test(op.a)) assign(local[op.b]);
            break;
        case Op::Use:
            seen.push_back(local[op.a]);
            seen.push_back(local[op.b]);
            break;
        case Op::Branch:
            if (!test(op.a)) at = size_t(op.to);
            break;
        case Op::Goto: at = size_t(op.after >= 0 ? op.after : f.labels[size_t(op.to)]); break;
        case Op::Switch: at = size_t(op.cases[(local[op.a] ^ step) % op.cases.size()]); break;
        case Op::WriteBack:
            for (uint32_t i = 0; i < kRegs; i++)
                if (!plan || plan->marks[size_t(op.mark)].has(0, i)) ctx[i] = local[i];
            seen.insert(seen.end(), ctx, ctx + kRegs);
            break;
        case Op::ReadBack:
            for (uint32_t i = 0; i < kRegs; i++)
                if (!plan || plan->marks[size_t(op.mark)].has(0, i)) local[i] = ctx[i];
            break;
        case Op::Call:
            for (uint32_t i = 0; i < kRegs; i++)
                if (mix(seed * 31 + step * 8 + i) % 3 == 0) ctx[i] = mix(ctx[i] + step);
            break;
        case Op::Return: return seen;
        }
    }
    return seen;
}

int failures = 0;

void check(bool ok, const char* what) {
    if (ok) return;
    failures++;
    printf("FAIL %s\n", what);
}

Regs regs(std::initializer_list<uint32_t> list) {
    Regs out;
    for (const uint32_t n : list) out.add(0, n);
    return out;
}

void fixed() {
    Plan p;
    check(regflow::plan("r3 = 1u; @F@ f(c); @R@ r4 = r3; @F@ return;", "", p) && p.marks.size() == 3 &&
              p.entry.empty() && p.marks[0] == regs({3}) && p.marks[1] == regs({3}) && p.marks[2] == regs({4}),
          "a call hands over what changed and reads back what is needed");
    check(regflow::plan("r1 = r1 + 8u; c.r[1] = r1; @F@ return;", "", p) && p.entry == regs({1}) && p.marks[0].empty(),
          "r1 is never out of date in the Ctx");
    check(regflow::plan("f1 = f2; p1 = p2; @F@ return;", "", p) && p.entry.has(1, 2) && p.entry.has(2, 2) &&
              p.marks[0].has(1, 1) && p.marks[0].has(2, 1) && p.marks[0].count() == 2,
          "the FPRs and the second lanes have their own banks");
    check(regflow::plan("r3 = 1u; L_A: r4 = r5; @F@ return;", "L_A", p) && p.entry == regs({5}) &&
              p.marks[0] == regs({4}),
          "a function that starts at a label");
    check(!regflow::plan("for (;;) { r3 = 1u; }", "", p), "a loop statement is refused");
    check(!regflow::plan("goto L_B; @F@ return;", "", p), "a label that is not there is refused");
    check(!regflow::plan("r3 = 1u; @F@ return;", "L_B", p), "a start that is not there is refused");
}

}  // namespace

int main(int argc, char** argv) {
    fixed();
    const uint32_t count = argc > 1 ? uint32_t(atoi(argv[1])) : 50000;
    uint64_t full = 0, kept = 0;
    for (uint32_t seed = 1; seed <= count && failures < 5; seed++) {
        const Function f = Writer(seed).make();
        const bool inside = !f.labels.empty() && seed % 4 == 0;
        Plan plan;
        if (!regflow::plan(f.text, inside ? "L_0" : "", plan) || plan.marks.size() != size_t(f.marks)) {
            failures++;
            printf("FAIL seed %u: not understood\n%s\n", seed, f.text.c_str());
            continue;
        }
        for (const Regs& m : plan.marks) kept += uint64_t(m.count());
        full += plan.marks.size() * kRegs;
        const int start = inside ? f.labels[0] : 0;
        for (uint32_t input = 0; input < 8; input++)
            if (run(f, start, nullptr, seed * 8 + input) != run(f, start, &plan, seed * 8 + input)) {
                failures++;
                printf("FAIL seed %u: differs from the full hand-over\n%s\n", seed, f.text.c_str());
                break;
            }
    }
    printf("%u functions, %.1f%% of the hand-overs kept\n%u checks, %d fail\n", count,
           full ? 100.0 * double(kept) / double(full) : 0.0, count, failures);
    return failures ? 1 : 0;
}
