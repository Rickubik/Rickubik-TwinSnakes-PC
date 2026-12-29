// The memory card kept the same on two computers (game/src/runtime/save_sync.h), with cards made here: two saves
// folders, one shared folder, and what each start and each save must do.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "card_image.h"
#include "save_sync.h"

namespace fs = std::filesystem;
using namespace rt;
using savesync::Result;
using Bytes = std::vector<uint8_t>;

static int failures = 0, checks = 0;
static void check(bool ok, const char* what) {
    checks++;
    if (!ok) failures++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

static Bytes save(const char* name, uint32_t time, uint8_t fill, int blocks = 3) {
    Bytes g(0x40 + size_t(blocks) * card::kBlockSize, fill);
    std::fill(g.begin(), g.begin() + 0x40, uint8_t(0));
    memcpy(g.data(), "GGSEA4", 6);
    g[6] = 0xFF;
    snprintf(reinterpret_cast<char*>(g.data()) + 8, 32, "%s", name);
    for (int i = 0; i < 4; i++) g[0x28 + size_t(i)] = uint8_t(time >> (24 - 8 * i));
    g[0x39] = uint8_t(blocks);
    memset(g.data() + 0x3C, 0xFF, 4);
    return g;
}
static Bytes blank() {
    Bytes c(512 * 1024);
    card::format(c, 123456789);
    return c;
}
static void put(Bytes& c, const Bytes& s) {
    std::string e;
    if (!card::putFile(c, s, e)) printf("FAIL put: %s\n", e.c_str()), failures++;
}
static Bytes read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), {});
}
static void write(const fs::path& p, const Bytes& b) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
static int count(const fs::path& dir) {
    int n = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir, ec)) n += e.is_regular_file();
    return n;
}
// the fill byte of a save on a card, -1 without it
static int has(const Bytes& c, const char* name) {
    std::vector<Bytes> v;
    std::string e;
    card::listFiles(c, v, e);
    for (const Bytes& g : v)
        if (card::info(g.data()).fileName == name) return g[0x40];
    return -1;
}

int main(int argc, char** argv) {
    const fs::path root = fs::path(argc > 1 ? argv[1] : "save-sync-test") / fs::path(u8"t\u00e9st \u65e5\u672c");
    fs::remove_all(root);
    const fs::path a = root / "a/saves/GGSEA4_A.raw", b = root / "b/saves/GGSEA4_A.raw", shared = root / "cloud";
    const fs::path remote = shared / "MGSTT/GGSEA4_A.raw", mark = shared / "MGSTT/GGSEA4_A.raw.sync";
    const auto u8 = [](const fs::path& p) {
        const auto s = p.u8string();
        return std::string(s.begin(), s.end());
    };
    std::string d;
    const auto start = [&](const fs::path& card) { return savesync::start(u8(card), u8(shared), d); };
    const auto send = [&](const fs::path& card) { return savesync::send(u8(card), read(card), u8(shared), d); };

    Bytes c = blank();
    put(c, save("one", 100, 1));
    write(a, c);
    check(start(a) == Result::Failed && read(a) == c, "without the folder nothing changes");
    fs::create_directories(shared);
    check(start(a) == Result::Sent && read(remote) == c, "the first start sends the card");
    check(start(a) == Result::Same, "a start with nothing new");
    check(start(b) == Result::Received && read(b) == c, "a new computer receives it");

    put(c, save("two", 200, 2));
    write(a, c);
    check(send(a) == Result::Sent && read(remote) == c, "a save goes to the folder");
    check(send(a) == Result::Same, "the same card again");
    check(count(shared / "MGSTT/history") == 1, "the card it replaced is in the history");
    check(start(b) == Result::Received && has(read(b), "two") == 2, "the other computer gets it at its start");
    check(count(b.parent_path() / "backup") == 1, "and keeps its old card");

    // both played
    Bytes ca = read(a), cb = read(b);
    put(ca, save("one", 300, 11));
    put(ca, save("three", 300, 3));
    put(cb, save("one", 400, 21));
    put(cb, save("four", 400, 4));
    write(a, ca), write(b, cb);
    check(send(a) == Result::Sent, "one computer sends its saves");
    check(send(b) == Result::Waiting && read(remote) == ca, "the other does not write over them");
    check(start(b) == Result::Joined, "its next start joins the cards");
    Bytes j = read(b);
    check(has(j, "one") == 21 && has(j, "two") == 2 && has(j, "three") == 3 && has(j, "four") == 4,
          "every save is there, the newer of the one both changed");
    check(read(remote) == j && start(a) == Result::Received && read(a) == j, "and both sides end with that card");

    // both played again: the folder's is the newer one this time, and a clock set back does not undo a save of one side
    ca = read(a), cb = read(b);
    put(ca, save("one", 900, 31));
    put(cb, save("one", 800, 41));
    put(cb, save("three", 50, 13));
    write(a, ca), write(b, cb);
    check(send(a) == Result::Sent && start(b) == Result::Joined, "both played again");
    check(has(read(b), "one") == 31, "the newer save is the folder's");
    check(has(read(b), "three") == 13, "what only this side changed stays, whatever its date");
    start(a);

    // a save deleted on one side and left alone on the other goes; the two sides play on
    ca = read(a), cb = read(b);
    std::vector<Bytes> v;
    card::listFiles(ca, v, d);
    for (const Bytes& g : v)
        if (card::info(g.data()).fileName == "two") check(card::removeConfirmedFile(ca, g, d), "a save deleted");
    put(cb, save("five", 500, 5));
    write(a, ca), write(b, cb);
    check(
        send(a) == Result::Sent && start(b) == Result::Joined && has(read(b), "two") == -1 && has(read(b), "five") == 5,
        "a deleted save stays deleted");
    start(a);

    // the folder's card only partly arrived
    c = read(a);
    put(c, save("six", 600, 6));
    Bytes half(c.begin(), c.begin() + long(c.size() / 2));
    write(remote, half);
    const Bytes before = read(b);
    check(start(b) == Result::Waiting && read(b) == before, "half a card is left alone");
    write(remote, c);
    check(start(b) == Result::Waiting && read(b) == before, "a card without its own mark too");
    write(mark, Bytes{'x'});
    check(start(a) == Result::Waiting, "or with a mark that is not one");

    // two full cards that do not fit in one
    fs::remove_all(shared), fs::remove_all(root / "a"), fs::remove_all(root / "b"), fs::create_directories(shared);
    ca = blank(), cb = blank();
    for (int i = 0; i < 2; i++) {
        put(ca, save(("a" + std::to_string(i)).c_str(), 1, 7, 20));
        put(cb, save(("b" + std::to_string(i)).c_str(), 1, 8, 20));
    }
    write(a, ca), write(b, cb);
    check(start(a) == Result::Sent && start(b) == Result::Conflict && read(a) == ca && read(b) == cb &&
              read(remote) == ca,
          "cards that do not fit together: each side keeps its own");
    check(count(b.parent_path() / "backup") == 2, "with both in the backups");

    for (int i = 0; i < 30; i++) {
        Bytes n = read(a);
        put(n, save("a0", uint32_t(10 + i), uint8_t(i), 20));
        write(a, n);
        if (send(a) != Result::Sent) check(false, "a run of saves");
    }
    check(count(shared / "MGSTT/history") == 10, "the history keeps the last ten");
    fs::remove_all(root);
    printf("%d checks, %d fail\n", checks, failures);
    return failures ? 1 : 0;
}
