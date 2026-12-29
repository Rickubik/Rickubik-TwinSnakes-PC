// Save states (game/src/runtime/state_file.h, and the reading of a snapshot, savestate.h): written, read and written again,
// the same file; cut or with any byte changed, refused, and what was in the slot stays when a new one cannot be written.
#include <xxhash.h>

#include <cstddef>
#include <cstring>

#include "damaged.h"
#include "savestate.h"
#include "state_file.h"

namespace {

using namespace rt;
using namespace rt::state;

struct Timer {
    u64 at;
    u32 period;
    u8 on;
};

// a snapshot of three parts, as the game's own are written
std::vector<u8> snapshot(const std::vector<u8>& memory, const std::vector<Timer>& timers) {
    Writer w;
    w.section("MEM ");
    w.vec(memory);
    w.section("TIME");
    w.vec(timers), w.pod(u64(123456789));
    w.section("END ");
    return w.buf;
}
bool readSnapshot(const std::vector<u8>& from, std::vector<u8>& memory, std::vector<Timer>& timers) {
    Reader r;
    r.p = from.data(), r.end = r.p + from.size(), r.tbDelta = 11;
    r.section("MEM ");
    r.vec(memory);
    r.section("TIME");
    r.vec(timers);
    const u64 at = r.time(r.get<u64>());
    r.section("END ");
    return r.ok && r.p == r.end && at == 123456800;
}

struct Read {
    bool known = false;  // a header, the file's size as it says, and its checksum
    bool whole = false;
    Header h{};
    std::vector<u8> payload;
};
Read readState(const fs::path& p) {
    Read r;
    FILE* f = fopen(p.string().c_str(), "rb");
    if (!f) return r;
    r.known = readHeader(f, r.h, p.string()) && r.h.version == kVersion && sealed(r.h);
    r.whole = r.known && readPayload(f, r.h, r.payload);
    fclose(f);
    return r;
}

}  // namespace

int main(int argc, char** argv) {
    const fs::path work = argc > 1 ? argv[1] : "damaged-states";
    const int rounds = argc > 2 ? atoi(argv[2]) : 4000;
    fs::remove_all(work), fs::create_directories(work);
    std::mt19937 rng(20261229);
    std::vector<u8> memory(300000);
    for (size_t i = 0; i < memory.size(); i++) memory[i] = i % 3 ? u8(i / 500) : u8(rng());
    std::vector<Timer> timers(40);
    memset(timers.data(), 0, timers.size() * sizeof(Timer));
    for (size_t i = 0; i < timers.size(); i++)
        timers[i].at = i * 1000, timers[i].period = u32(rng()), timers[i].on = i % 2;
    const std::vector<u8> payload = snapshot(memory, timers);

    Header h{};
    memcpy(h.game, "GGSPA4", 6);
    h.exeBase = 0x130000000, h.guestBase = 0x200000000, h.savedUnix = 1798500000, h.mods = 77, h.disc = 1;
    snprintf(h.place, sizeof h.place, "Tank Hangar");
    const fs::path p = work / "GGSPA4_slot1.mgsstate";
    std::string why;
    u64 bytes = 0;
    check(writeFile(p.string(), h, payload, bytes, why) == Written::Yes && bytes == fs::file_size(p),
          "a state is written");
    const Bytes file = read(p);
    const Read first = readState(p);
    check(first.whole && first.payload == payload, "and read: the same snapshot");
    check(!memcmp(first.h.game, "GGSPA4", 6) && first.h.mods == 77 && first.h.disc == 1 &&
              !strcmp(first.h.place, "Tank Hangar"),
          "with what was said of it");
    std::vector<u8> memory2;
    std::vector<Timer> timers2;
    check(readSnapshot(first.payload, memory2, timers2) && memory2 == memory && timers2.size() == timers.size() &&
              !memcmp(timers2.data(), timers.data(), timers.size() * sizeof(Timer)),
          "its parts are what they were");
    check(writeFile(p.string(), first.h, snapshot(memory2, timers2), bytes, why) == Written::Yes && read(p) == file,
          "written again: the same file");
    check(!fs::exists(work / "GGSPA4_slot1.mgsstate.tmp"), "nothing is left beside it");

    // one that cannot be written
    const fs::path taken = work / "GGSPA4_slot1.mgsstate.tmp";
    fs::create_directories(taken / "x");
    check(writeFile(p.string(), h, Bytes(1000, 9), bytes, why) == Written::Failed && !why.empty() && read(p) == file,
          "one that cannot be written leaves the slot as it was");
    fs::remove_all(taken);
    check(writeFile((work / "no-folder/x").string(), h, payload, bytes, why) == Written::Failed,
          "nor is one written where there is no folder");
    check(!readState(work / "none").known, "a state that is not there");

    everyCut(p, file, sizeof(Header) + 40, 200,
             [&](size_t n) { check(!readState(p).known, "a state cut at " + std::to_string(n) + " is refused"); });
    write(p, [&] {
        Bytes more = file;
        more.push_back(0);
        return more;
    }());
    check(!readState(p).known, "one with a byte too many is refused");
    write(p, file);
    int changed = 0;
    everyDamage(p, file, sizeof(Header), rounds, [&] {
        g_most = 0;
        const Read r = readState(p);
        const bool same = read(p) == file;
        changed += !same;
        check(r.whole == same, "a state with bytes changed is refused");
        check(g_most <= size_t(2) << 20, "and asks for " + std::to_string(g_most >> 20) + " MB");
    });
    check(changed > rounds / 2, "most of the changes changed something");
    // the header's sum made right: what it says of the snapshot is not believed either
    for (int i = 0; i < rounds / 10; i++) {
        Bytes b = file;
        const size_t at = offsetof(Header, payloadSize) + rng() % 24;
        put(b, at, rng(), 1);
        put(b, offsetof(Header, own), XXH3_64bits(b.data(), offsetof(Header, own)), 8, false);
        write(p, b);
        check(readState(p).whole == (b == file), "a header that says otherwise of its snapshot is refused");
    }
    // a snapshot that is not one: nothing past its end is read
    everyCut(payload, 200, 100,
             [&](const Bytes& b) { check(!readSnapshot(b, memory2, timers2), "a snapshot cut is refused"); });
    for (int i = 0; i < rounds; i++) {
        Bytes b = payload;
        put(b, rng() % 16, rng(), 1);
        g_most = 0;
        readSnapshot(b, memory2, timers2);
        check(g_most <= 2 * payload.size(), "a snapshot with another length asks for no more than it has");
    }
    fs::remove_all(work);
    return result();
}
