#include "save_sync.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>

#include "card_image.h"

namespace rt::savesync {
namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
constexpr size_t kLargestCard = 16 * 1024 * 1024;

fs::path path(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

uint64_t hash(const Bytes& b) {  // FNV-1a
    uint64_t h = 0xCBF29CE484222325ull;
    for (const uint8_t c : b) h = (h ^ c) * 0x100000001B3ull;
    return h;
}

std::string mark(const Bytes& b) {
    char text[96];
    snprintf(text, sizeof text, "mgstt-save-sync 1\nsize=%zu\nhash=%016llx\n", b.size(), (unsigned long long)hash(b));
    return text;
}

// nothing: no such file; empty: there, but not a card's size or not readable
std::optional<Bytes> read(const fs::path& p, size_t largest = kLargestCard) {
    std::error_code ec;
    if (!fs::exists(p, ec) && !ec) return std::nullopt;
    const auto size = fs::file_size(p, ec);
    if (ec || size == 0 || size > largest) return Bytes{};
    Bytes b(static_cast<size_t>(size));
    std::ifstream f(p, std::ios::binary);
    if (!f.read(reinterpret_cast<char*>(b.data()), std::streamsize(b.size()))) return Bytes{};
    return b;
}

// Written next to its place and moved over it: nobody sees half a file
bool write(const fs::path& p, const void* data, size_t size) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    fs::path part = p;
    part += ".part";
    {
        std::ofstream f(part, std::ios::binary | std::ios::trunc);
        f.write(static_cast<const char*>(data), std::streamsize(size));
        f.flush();
        if (!f) {
            f.close();
            fs::remove(part, ec);
            return false;
        }
    }
    const auto back = read(part);
    if (!back || back->size() != size || memcmp(back->data(), data, size) != 0) return fs::remove(part, ec), false;
    fs::rename(part, p, ec);
    if (!ec) return true;
    fs::remove(part, ec);
    return false;
}
bool write(const fs::path& p, const Bytes& b) { return write(p, b.data(), b.size()); }

// A card kept under <dir>/<prefix><time>-<hash>.raw; the oldest past `most` go
bool keep(const fs::path& dir, const std::string& prefix, const Bytes& card, size_t most) {
    const auto now =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    char tail[64];
    snprintf(tail, sizeof tail, "%013lld-%08x.raw", (long long)now, unsigned(hash(card)));
    if (!write(dir / (prefix + tail), card)) return false;
    std::error_code ec;
    std::vector<fs::path> kept;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        const std::string n = e.path().filename().string();
        if (n.rfind(prefix, 0) == 0 && n.size() == prefix.size() + strlen(tail) && e.is_regular_file(ec))
            kept.push_back(e.path());
    }
    std::sort(kept.begin(), kept.end());
    for (size_t i = 0; i + most < kept.size(); i++) fs::remove(kept[i], ec);
    return true;
}

struct Places {
    fs::path card, base, backup, remote, remoteMark, history;
    std::string name;
};
Places places(const std::string& card, const std::string& folder) {
    Places p;
    p.card = path(card);
    p.name = p.card.filename().string();
    const fs::path saves = p.card.parent_path();
    p.base = saves / "sync" / p.name;
    p.backup = saves / "backup";
    const fs::path shared = path(folder) / "MGSTT";
    p.remote = shared / p.name;
    p.remoteMark = shared / (p.name + ".sync");
    p.history = shared / "history";
    return p;
}

bool arrived(const Places& p, const Bytes& remote) {
    const auto m = read(p.remoteMark, 4096);
    const std::string want = mark(remote);
    return m && m->size() == want.size() && memcmp(m->data(), want.data(), want.size()) == 0;
}

// the folder's card replaced by this one, the one that was there kept in the history first
bool publish(const Places& p, const Bytes& card, const std::optional<Bytes>& there) {
    if (there && !there->empty() && *there != card && !keep(p.history, p.name + ".", *there, 10)) return false;
    if ((!there || *there != card) && !write(p.remote, card)) return false;
    const std::string m = mark(card);
    return write(p.remoteMark, m.data(), m.size());
}

// --- joining two cards ---
struct Save {
    Bytes gci;
    std::string id() const { return std::string(gci.begin(), gci.begin() + 6) + name(); }
    std::string name() const { return card::info(gci.data()).fileName; }
    uint32_t time() const { return card::info(gci.data()).modTime; }
};
// (the first block and the copy count are the card's own, not the save's)
bool sameSave(const Save* a, const Save* b) {
    if (!a || !b) return a == b;
    if (a->gci.size() != b->gci.size()) return false;
    for (size_t i = 0; i < a->gci.size(); i++)
        if (a->gci[i] != b->gci[i] && i != 0x35 && i != 0x36 && i != 0x37) return false;
    return true;
}
bool savesOf(const Bytes& card, std::vector<Save>& out) {
    std::vector<Bytes> files;
    std::string err;
    if (!card::listFiles(card, files, err)) return false;
    for (auto& f : files) out.push_back({std::move(f)});
    return true;
}
const Save* find(const std::vector<Save>& v, const std::string& id) {
    for (const Save& s : v)
        if (s.id() == id) return &s;
    return nullptr;
}

bool join(const Bytes& here, const Bytes& there, const Bytes& base, Bytes& out, std::string& detail) {
    std::vector<Save> mine, theirs, before;
    if (!savesOf(here, mine) || !savesOf(there, theirs)) {
        detail = "one of the cards cannot be read";
        return false;
    }
    if (!base.empty() && !savesOf(base, before)) before.clear();
    std::vector<std::string> ids;
    for (const auto* v : {&mine, &theirs})
        for (const Save& s : *v)
            if (std::find(ids.begin(), ids.end(), s.id()) == ids.end()) ids.push_back(s.id());
    out = here;
    std::vector<const Save*> in;
    int taken = 0, removed = 0, both = 0;
    for (const std::string& id : ids) {
        const Save *m = find(mine, id), *t = find(theirs, id), *b = find(before, id);
        const Save* pick = m;
        if (sameSave(m, t) || sameSave(t, b)) pick = m;
        else if (sameSave(m, b)) pick = t;
        else if (!m || !t) pick = m ? m : t;  // (deleted on one side, played on the other: it stays)
        else both++, pick = t->time() > m->time() ? t : m;
        if (pick == m) continue;
        if (!pick) {
            std::string err;
            if (!card::removeConfirmedFile(out, m->gci, err)) return detail = err, false;
            removed++;
        } else {
            in.push_back(pick);
        }
    }
    for (const Save* s : in) {  // (after the removals: their blocks are free)
        std::string err;
        if (!card::putFile(out, s->gci, err)) return detail = err, false;
        taken++;
    }
    detail = std::to_string(taken) + " saves taken, " + std::to_string(removed) + " removed, " + std::to_string(both) +
             " changed on both sides (the newer kept)";
    return true;
}

}  // namespace

const char* name(Result r) {
    switch (r) {
    case Result::Same: return "the same on both sides";
    case Result::Sent: return "sent to the folder";
    case Result::Received: return "received from the folder";
    case Result::Joined: return "both had changed: joined";
    case Result::Waiting: return "waiting";
    case Result::Conflict: return "both had changed and cannot be joined: each side keeps its own";
    case Result::Failed: return "failed";
    }
    return "";
}

Result start(const std::string& card, const std::string& folder, std::string& detail) {
    detail.clear();
    const Places p = places(card, folder);
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(path(folder), ec))
        return detail = "the folder is not there", Result::Failed;
    const auto here = read(p.card), there = read(p.remote);
    const Bytes base = read(p.base).value_or(Bytes{});
    if (here && here->empty()) return detail = "this card cannot be read", Result::Failed;
    if (!here && !there) return detail = "no card yet", Result::Same;
    if (!there) {
        if (!publish(p, *here, there) || !write(p.base, *here))
            return detail = "the folder cannot be written", Result::Failed;
        return Result::Sent;
    }
    if (here && *here == *there) {
        if (!arrived(p, *there) && !publish(p, *here, there))
            return detail = "the folder cannot be written", Result::Failed;
        if (base != *here && !write(p.base, *here)) return detail = "saves/sync cannot be written", Result::Failed;
        return Result::Same;
    }
    // (the folder's card is the one this computer left there: whatever its mark says, it is whole)
    if (here && *there == base) {
        if (!publish(p, *here, there) || !write(p.base, *here))
            return detail = "the folder cannot be written", Result::Failed;
        return Result::Sent;
    }
    if (there->empty() || !arrived(p, *there)) return detail = "the folder's card has not all arrived", Result::Waiting;
    if (!card::isFormatted(*there)) return detail = "the folder's file is not a memory card", Result::Failed;
    if (!here || *here == base) {
        if (here && !keep(p.backup, "sync-", *here, 20))
            return detail = "saves/backup cannot be written", Result::Failed;
        if (!write(p.card, *there) || !write(p.base, *there))
            return detail = "the card cannot be written", Result::Failed;
        return Result::Received;
    }
    if (!keep(p.backup, "sync-", *here, 20) || !keep(p.backup, "sync-", *there, 20))
        return detail = "saves/backup cannot be written", Result::Failed;
    Bytes joined;
    if (!join(*here, *there, base, joined, detail)) return Result::Conflict;
    if (!write(p.card, joined)) return detail = "the card cannot be written", Result::Failed;
    if (!publish(p, joined, there) || !write(p.base, joined))
        return detail = "the folder cannot be written", Result::Failed;
    return Result::Joined;
}

Result send(const std::string& card, const std::vector<uint8_t>& image, const std::string& folder,
            std::string& detail) {
    detail.clear();
    const Places p = places(card, folder);
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(path(folder), ec))
        return detail = "the folder is not there", Result::Failed;
    if (image.empty() || !card::isFormatted(image)) return detail = "the card is not formatted", Result::Failed;
    const auto there = read(p.remote);
    const Bytes base = read(p.base).value_or(Bytes{});
    if (there && *there == image && base == image && arrived(p, image)) return Result::Same;
    if (there && *there != base && *there != image)
        return detail = "another computer's card is in the folder: the next start joins them", Result::Waiting;
    if (!publish(p, image, there) || !write(p.base, image))
        return detail = "the folder cannot be written", Result::Failed;
    return Result::Sent;
}

}  // namespace rt::savesync
