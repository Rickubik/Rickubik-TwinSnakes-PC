// What the tests of damaged files share: files that are whole, cut in every place and with bytes changed at random, and
// the most memory one of them made the program ask for.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <new>
#include <random>
#include <string>
#include <vector>

using Bytes = std::vector<uint8_t>;
namespace fs = std::filesystem;

inline int g_checks = 0, g_failures = 0;
inline void check(bool ok, const std::string& what) {
    g_checks++;
    if (ok) return;
    if (++g_failures <= 20) printf("FAIL %s\n", what.c_str());
}
inline int result() {
    printf("%d checks, %d fail\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}

// the largest block asked for since it was last set to 0
inline std::atomic<size_t> g_most{0};

inline void put(Bytes& to, size_t at, uint64_t v, int bytes, bool big = true) {
    for (int i = 0; i < bytes; i++) to.at(at + size_t(i)) = uint8_t(v >> 8 * (big ? bytes - 1 - i : i));
}
inline void add(Bytes& to, uint64_t v, int bytes, bool big = true) {
    to.resize(to.size() + size_t(bytes));
    put(to, to.size() - size_t(bytes), v, bytes, big);
}
inline void add(Bytes& to, const Bytes& what) { to.insert(to.end(), what.begin(), what.end()); }
inline void write(const fs::path& p, const Bytes& b) {
    std::ofstream(p, std::ios::binary | std::ios::trunc)
        .write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
inline Bytes read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// lengths to cut a file of `size` bytes to, the longest first: all but its last bytes, `more` spread over it, and every one
// of the first `dense`
inline std::vector<size_t> cuts(size_t size, size_t dense, size_t more) {
    std::vector<size_t> at;
    for (size_t n = 1; n < 5 && n < size; n++) at.push_back(size - n);
    for (size_t i = more; size > dense && i-- > 0;) at.push_back(dense + (size - dense) * i / more);
    for (size_t n = std::min(dense, size); n-- > 0;) at.push_back(n);
    return at;
}

struct Change {
    size_t at;
    Bytes now;
};
// 1 to 4 fields changed: anywhere, or in the first `head` bytes, which say how the rest is read. A field takes a value
// that breaks a sum or a limit as often as one at random
inline std::vector<Change> damage(const Bytes& whole, size_t head, std::mt19937& rng) {
    static constexpr uint32_t hard[] = {0,          1,         0x7F,       0x80,       0xFF,       0x7FFF,
                                        0x8000,     0xFFFF,    0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0xFFFFFFF,
                                        0x80000001, 0x1000000, 0xFFFFFFFC, 0x40000000};
    std::vector<Change> out;
    for (unsigned n = 1 + rng() % 4; n; n--) {
        const size_t span = rng() % 4 ? std::min(head, whole.size()) : whole.size();
        const int bytes = 1 << rng() % 3;
        size_t at = rng() % span;
        if (rng() % 2) at &= ~size_t(3);
        if (at + size_t(bytes) > whole.size()) continue;
        Bytes now;
        const uint32_t v = rng() % 2 ? hard[rng() % std::size(hard)] : uint32_t(rng());
        add(now, v, bytes, rng() % 2);
        out.push_back({at, now});
    }
    return out;
}

// The same, of what is read from memory...
inline void everyCut(const Bytes& whole, size_t dense, size_t more, const std::function<void(const Bytes&)>& f) {
    for (const size_t n : cuts(whole.size(), dense, more)) f(Bytes(whole.begin(), whole.begin() + std::ptrdiff_t(n)));
}
inline void everyDamage(const Bytes& whole, size_t head, int rounds, const std::function<void(const Bytes&)>& f) {
    std::mt19937 rng(20261229);
    for (int i = 0; i < rounds; i++) {
        Bytes b = whole;
        for (const Change& c : damage(whole, head, rng))
            std::copy(c.now.begin(), c.now.end(), b.begin() + std::ptrdiff_t(c.at));
        f(b);
    }
}
// ... and of a file, which is whole again afterwards: only what changes is written
inline void everyCut(const fs::path& p, const Bytes& whole, size_t dense, size_t more,
                     const std::function<void(size_t)>& f) {
    for (const size_t n : cuts(whole.size(), dense, more)) fs::resize_file(p, n), f(n);
    write(p, whole);
}
inline void everyDamage(const fs::path& p, const Bytes& whole, size_t head, int rounds,
                        const std::function<void()>& f) {
    std::mt19937 rng(20261229);
    for (int i = 0; i < rounds; i++) {
        const auto changes = damage(whole, head, rng);
        for (const bool back : {false, true}) {
            std::fstream file(p, std::ios::binary | std::ios::in | std::ios::out);
            for (const Change& c : changes)
                file.seekp(std::streamoff(c.at))
                    .write(reinterpret_cast<const char*>(back ? &whole[c.at] : c.now.data()),
                           std::streamsize(c.now.size()));
            file.close();
            if (!back) f();
        }
    }
}

// (every new of the program, so that the size a damaged file asks for is seen; malloc does the work, watched by the
// sanitizers as ever)
inline void* taken(size_t n) {
    for (size_t most = g_most; n > most && !g_most.compare_exchange_weak(most, n);) {}
    void* const p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
