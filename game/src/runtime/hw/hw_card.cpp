// The memory cards, the clock's memory and the IPL's fonts: what the game finds on the EXI bus.
#include "hw_internal.h"

namespace rt {
ExiChan exi[3];
u8 s_sram[64];
IplDev s_ipl;
namespace {
void exiUpdateIrq() {
    bool on = false;
    for (auto& c : exi)
        if (((c.csr & 0x002) && (c.csr & 0x001)) || ((c.csr & 0x008) && (c.csr & 0x004)) ||
            ((c.csr & 0x800) && (c.csr & 0x400)))
            on = true;
    piSetIrq(PI_EXI, on);
}

// OSSramEx (SRAM 0x14..0x3F): flashID[2][12] at 0x14, flashIDCheckSum[2] at 0x3A. CARD
// mounts an unlocked card only if each checksum is the inverted byte sum of its flash ID.
void sramSetFlashId(int slot, const u8* id) {
    u8 sum = 0;
    for (int i = 0; i < 12; i++) {
        s_sram[0x14 + 12 * slot + i] = id[i];
        sum = u8(sum + id[i]);
    }
    s_sram[0x3A + slot] = u8(~sum);
}

}  // namespace

void sramInit() {
    memset(s_sram, 0, sizeof s_sram);
    const u8 zero[12] = {};
    sramSetFlashId(0, zero);
    sramSetFlashId(1, zero);
    s_sram[0x13] = 0x2C;  // flags: stereo
#ifdef MGSTT_REGION_PAL
    s_sram[0x12] = u8(settings::languageIpl());  // the language the game starts in (settings language)
#else
    s_sram[0x12] = 0;     // English
#endif
    u16 sum = 0, inv = 0;
    for (int i = 0; i < 4; i++) {
        const u16 w = u16(s_sram[0x0C + 2 * i] << 8 | s_sram[0x0D + 2 * i]);
        sum = u16(sum + w);
        inv = u16(inv + u16(~w));
    }
    s_sram[0] = u8(sum >> 8);
    s_sram[1] = u8(sum);
    s_sram[2] = u8(inv >> 8);
    s_sram[3] = u8(inv);
}
namespace {
u8 iplReadByte() {
    const u32 a = (s_ipl.cmd & 0x7FFFFFFF) >> 6;
    u8 v = 0;
    if ((s_ipl.cmd & 0x7FFFFF00) == 0x20000000) {  // RTC
        // since 2000-01-01, in the PC's local time: the GameCube's clock is set to local time, and the saves' date
        // and hour come from it (UTC made them 3 h ahead in Brazil; MGSTT_RTC_UTC=1: as before)
        time_t now = time(nullptr);
        static const bool utc = rt::envGet("MGSTT_RTC_UTC") && atoi(rt::envGet("MGSTT_RTC_UTC")) == 1;
        if (!utc) {
            tm lt = rt::os::localTime(now);
            now = rt::os::utcSeconds(lt);
        }
        const u32 secs = u32(now - 946684800);
        v = u8(secs >> (24 - 8 * (s_ipl.pos & 3)));
    } else if ((s_ipl.cmd & 0x7FFFFF00) == 0x20000100) {  // SRAM
        v = s_sram[s_ipl.pos & 63];
    } else {
        (void)a;  // IPL ROM: not available (fonts come from the game)
    }
    s_ipl.pos++;
    return v;
}
void iplWriteByte(u8 b) {
    if ((s_ipl.cmd & 0x7FFFFF00) == 0x20000100) s_sram[s_ipl.pos & 63] = b;
    s_ipl.pos++;
}

}  // namespace

MemCard s_card[2];
namespace {
std::vector<u8> s_cardPersonal;
int s_devFiles = 0;
u64 s_devLastSeenTb = 0;
constexpr u32 kCardLatency = 4;  // dummy bytes between a read command and its data

u32 cardAddr(const u8* a) { return (u32(a[1] & 0x7F) << 17) | (u32(a[2]) << 9) | (u32(a[3] & 3) << 7) | (a[4] & 0x7F); }

void cardMarkDirty(MemCard& m, u32 lo, u32 hi) {
    m.generation++;
    m.dirtyLo = std::min(m.dirtyLo, lo);
    m.dirtyHi = std::max(m.dirtyHi, hi);
}

// Changes reach the image file once a frame (cardFlushAll from the retrace) through a handle
// kept open: opening the file for every 128-byte page program cost several milliseconds each
// on Windows (file-open scanning), so saving stalled the game for seconds.
void cardFlush(MemCard& m) {
    if (m.dirtyLo >= m.dirtyHi || m.path.empty() || m.detached || (&m == &s_card[0] && s_devFiles != 0)) return;
    if (!m.file) m.file = fopen(m.path.c_str(), "r+b");
    if (m.file && fseek(m.file, long(m.dirtyLo), SEEK_SET) == 0 &&
        fwrite(m.data.data() + m.dirtyLo, 1, m.dirtyHi - m.dirtyLo, m.file) == m.dirtyHi - m.dirtyLo &&
        fflush(m.file) == 0) {
        m.dirtyLo = ~0u;
        m.dirtyHi = 0;
    } else {
        static bool warned = false;
        if (!warned) logf("card", "cannot write %s", m.path.c_str());
        warned = true;
    }
}

}  // namespace
void cardFlushAll() {
    for (auto& m : s_card)
        if (m.present) cardFlush(m);
}
namespace {
// --- the card on several computers (save_sync.h) ---
// Received or joined before the game opens it, sent three seconds after the game's last write to it, on its own thread
// (the folder may be a slow share), and once more when the game closes. Only the player's own card: not one given by
// MGSTT_CARD_A, not the DEV view, not a card a save was imported into.
constexpr u32 kSyncIdle = 180;  // retraces
std::mutex s_syncMutex;
std::string s_syncStatus;
std::thread s_syncThread;
std::atomic<bool> s_syncBusy{false};
u64 s_syncSent = 0, s_syncSeen = 0;  // the card's generation last sent / last looked at
u32 s_syncStill = 0;  // retraces it has not been written to

bool cardSyncOn() {
    const auto& s = settings::get();
    const char* other = rt::envGet("MGSTT_CARD_A");
    return s.saveSync && !s.saveSyncFolder.empty() && !(other && *other);
}
void cardSyncSay(savesync::Result r, const std::string& detail) {
    logf("card", "save sync: %s%s%s", savesync::name(r), detail.empty() ? "" : ": ", detail.c_str());
    const char* text = r == savesync::Result::Failed     ? "THE FOLDER CANNOT BE USED"
                       : r == savesync::Result::Waiting  ? "WAITING FOR THE OTHER COMPUTER'S CARD"
                       : r == savesync::Result::Conflict ? "THE TWO CARDS DO NOT FIT IN ONE"
                                                         : "UP TO DATE";
    std::lock_guard lock(s_syncMutex);
    s_syncStatus = text;
}

}  // namespace
void cardSyncStart(const std::string& path) {
    if (!cardSyncOn()) return;
    std::string detail;
    const auto r = savesync::start(path, settings::get().saveSyncFolder, detail);
    cardSyncSay(r, detail);
}
namespace {
bool cardSyncPending() {
    const MemCard& m = s_card[0];
    return cardSyncOn() && m.present && !m.detached && !s_devFiles && m.generation != s_syncSent &&
           m.dirtyLo >= m.dirtyHi;
}
// (the file itself: the image in memory may hold a stamp the file does not, cardRestampTts)
std::vector<u8> cardSyncImage(const MemCard& m) {
    std::vector<u8> image(m.data.size());
    FILE* f = fopen(m.path.c_str(), "rb");
    if (!f || fread(image.data(), 1, image.size(), f) != image.size()) image.clear();
    if (f) fclose(f);
    return image;
}
void cardSyncSend() {
    const MemCard& m = s_card[0];
    std::string detail;
    const auto r = savesync::send(m.path, cardSyncImage(m), settings::get().saveSyncFolder, detail);
    s_syncSent = m.generation;
    cardSyncSay(r, detail);
}

}  // namespace
void cardSyncTick() {
    const MemCard& m = s_card[0];
    if (m.generation != s_syncSeen) s_syncSeen = m.generation, s_syncStill = 0;
    else if (s_syncStill < kSyncIdle) ++s_syncStill;
    if (s_syncStill < kSyncIdle || s_syncBusy.load() || !cardSyncPending()) return;
    if (s_syncThread.joinable()) s_syncThread.join();
    s_syncBusy.store(true);
    s_syncSent = m.generation;
    s_syncThread = std::thread([path = m.path, image = cardSyncImage(m), folder = settings::get().saveSyncFolder] {
        std::string detail;
        const auto r = savesync::send(path, image, folder, detail);
        cardSyncSay(r, detail);
        s_syncBusy.store(false);
    });
}
namespace {
void cardSyncEnd() {
    if (s_syncThread.joinable()) s_syncThread.join();
    if (cardSyncPending()) cardSyncSend();
}

// A new card is made formatted and empty, as Dolphin makes its new cards: a fresh
// installation's first start found an erased card, which the game calls corrupted ("needs to be formatted").
// The SDK's layout (CARDFormat): the header (serial: a flash ID scrambled by the format time - cardSyncSram
// takes it back -, the size, the encoding), two empty directories and two
// block allocation tables, each with the card's checksum pair (16-bit sums of the words, and of their inverses).
void cardChecksum(const u8* p, u32 bytes, u16& a, u16& b) {
    a = b = 0;
    for (u32 i = 0; i + 1 < bytes; i += 2) {
        u16 raw;
        std::memcpy(&raw, p + i, sizeof raw);
        const u16 w = std::endian::native == std::endian::little ? __builtin_bswap16(raw) : raw;
        a = u16(a + w);
        b = u16(b + u16(~w));
    }
    if (a == 0xFFFF) a = 0;
    if (b == 0xFFFF) b = 0;
}
void cardPut16(u8* p, u16 v) { p[0] = u8(v >> 8), p[1] = u8(v); }
void cardFormatBlank(std::vector<u8>& d, u32 mbit) {
    constexpr u32 kBlock = 0x2000;
    std::fill(d.begin(), d.end(), u8(0xFF));
    u8* h = d.data();
    memset(h, 0, 0x200);
    const u64 t = u64(std::time(nullptr)) * 40500000ull;  // (the format time, in the console's ticks; any will do)
    s64 rnd = s64(t);
    for (int i = 0; i < 12; i++) {  // (a flash ID of zeros, scrambled)
        rnd = s64(u64(rnd) * 1103515245u + 12345u) >> 16;
        h[i] = u8(rnd);
        rnd = (s64(u64(rnd) * 1103515245u + 12345u) >> 16) & 0x7FFF;
    }
    for (int i = 0; i < 8; i++) h[12 + i] = u8(t >> (56 - 8 * i));
    cardPut16(h + 0x20, 0);  // device: formatted in slot A
    cardPut16(h + 0x22, u16(mbit));  // size in megabits
    // the encoding the game's OSGetFontEncode works out: SJIS only on a Japanese console (VISEL bit 1); ours
    // answers VISEL 0 on every disc, so ANSI - an SJIS card made the Japanese disc call it corrupted
    cardPut16(h + 0x24, 0);
    memset(h + 0x26, 0xFF, 0x1FC - 0x26);
    u16 a, b;
    cardChecksum(h, 0x1FC, a, b);
    cardPut16(h + 0x1FC, a);
    cardPut16(h + 0x1FE, b);
    for (int k = 0; k < 2; k++) {  // the directories (blocks 1, 2): no files
        u8* dir = d.data() + (1 + k) * kBlock;
        cardPut16(dir + 0x1FFA, u16(k));  // (update counter)
        cardChecksum(dir, 0x1FFC, a, b);
        cardPut16(dir + 0x1FFC, a);
        cardPut16(dir + 0x1FFE, b);
    }
    const u32 blocks = u32(d.size() / kBlock);
    for (int k = 0; k < 2; k++) {  // the allocation tables (blocks 3, 4): every block after the first five free
        u8* bat = d.data() + (3 + k) * kBlock;
        memset(bat, 0, kBlock);
        cardPut16(bat + 4, u16(k));  // update counter
        cardPut16(bat + 6, u16(blocks - 5));  // free blocks
        cardPut16(bat + 8, 4);  // last allocated
        cardChecksum(bat + 4, 0x1FFC, a, b);
        cardPut16(bat, a);
        cardPut16(bat + 2, b);
    }
}

// A Twin Snakes save carries codec.dat's first word as a
// stamp (USA 0x7F313B20; outside its CRC) and the game refuses one with another stamp. Saves the region's game wrote
// while the PT-BR codec (Europe's stamp) was in use, or another region's stamp: given this region's, in memory, on
// load (they are this region's layout; another region's card is converted first).
// MGSTT_CARD_RESTAMP=0: as they are.
void cardRestampTts(std::vector<u8>& d) {
    if (envFlag("MGSTT_CARD_RESTAMP") == false && rt::envGet("MGSTT_CARD_RESTAMP")) return;
#if defined(MGSTT_REGION_PAL)
    constexpr u32 kStamp = 0x402291D9, kMain = 0x1B68;
    constexpr char kCode = 'P';
#elif defined(MGSTT_REGION_JAPAN)
    constexpr u32 kStamp = 0x4021AA44, kMain = 0x1B68;
    constexpr char kCode = 'J';
#else
    constexpr u32 kStamp = 0x401C5CC3, kMain = 0x1B64;
    constexpr char kCode = 'E';
#endif
    constexpr u32 kKnown[] = {0x402291D9, 0x401C5CC3, 0x4021AA44};
    constexpr u32 B = 0x2000;
    if (d.size() < 5 * B) return;
    int fixed = 0;
    for (int blk = 1; blk <= 2; blk++)
        for (u32 i = 0; i < 127; i++) {
            const u8* e = d.data() + blk * B + i * 0x40;
            if (memcmp(e, "GGS", 3) || e[3] != kCode || memcmp(e + 4, "A4", 2)) continue;
            const u32 first = u32(e[0x36]) << 8 | e[0x37], n = u32(e[0x38]) << 8 | e[0x39];
            if (n < 3 || u64(first + n) * B > d.size()) continue;
            u8* f = d.data() + u64(first) * B;
            const u32 mark = 0x2020 + kMain;
            if (f[mark] != 0xAA || f[mark + 8] != 0x55) continue;
            const u32 st = u32(f[mark + 4]) << 24 | u32(f[mark + 5]) << 16 | u32(f[mark + 6]) << 8 | f[mark + 7];
            if (st == kStamp || std::find(std::begin(kKnown), std::end(kKnown), st) == std::end(kKnown)) continue;
            f[mark + 4] = u8(kStamp >> 24), f[mark + 5] = u8(kStamp >> 16), f[mark + 6] = u8(kStamp >> 8),
                     f[mark + 7] = u8(kStamp);
            fixed++;
        }
    if (fixed)
        logf("card", "%d saves with another stamp (codec.dat of another language or region) given this region's",
             fixed);
}

}  // namespace

void cardInit(int slot, const std::string& path) {
    MemCard& m = s_card[slot];
    m = MemCard{};
    m.path = path;
    // An image of another standard size (Dolphin's and Nintendont's cards are usually 251 or 2043
    // blocks) is that card: the card ID reports its size, as CARDMount checks it against the
    // header's (a 2 MiB card read as 4 Mbit was "corrupted data, needs to be formatted").
    FILE* f = fopen(path.c_str(), "rb");
    if (f && fseek(f, 0, SEEK_END) == 0) {
        const long bytes = ftell(f);
        for (u32 mbit = 4; mbit <= 128; mbit *= 2)
            if (bytes == long(mbit) * 1024 * 1024 / 8) m.id = mbit;  // (latency and sector size bits 0)
        if (bytes != long(m.id & 0xFC) * 1024 * 1024 / 8)
            logf("card", "slot %c: %s has %ld bytes, no memory card size: read as a 4 Mbit (59-block) card", 'A' + slot,
                 path.c_str(), bytes);
        fseek(f, 0, SEEK_SET);
    }
    if (!f) m.id = 16;  // a new card: 16 Mbit (251 blocks), Dolphin's own size
    const u32 size = (m.id & 0xFC) * 1024 * 1024 / 8;
    m.data.assign(size, 0xFF);  // erased flash
    if (f) {
        fread(m.data.data(), 1, size, f);
        fclose(f);
        logf("card", "slot %c: %s (%u Mbit, %u blocks)", 'A' + slot, path.c_str(), m.id & 0xFC, size / 0x2000 - 5);
        cardRestampTts(m.data);
    } else if (FILE* f2 = fopen(path.c_str(), "wb")) {
        cardFormatBlank(m.data, m.id & 0xFC);  // formatted and empty (MGSTT_CARD_UNFORMATTED=1: erased)
        if (envFlag("MGSTT_CARD_UNFORMATTED")) std::fill(m.data.begin(), m.data.end(), u8(0xFF));
        fwrite(m.data.data(), 1, size, f2);
        fclose(f2);
        logf("card", "slot %c: new card %s (%u Mbit, %s)", 'A' + slot, path.c_str(), m.id & 0xFC,
             envFlag("MGSTT_CARD_UNFORMATTED") ? "unformatted" : "formatted, empty");
    } else {
        logf("card", "slot %c: cannot create %s; no card", 'A' + slot, path.c_str());
        return;
    }
    m.present = true;
    m.file = fopen(path.c_str(), "r+b");
    static const bool atExit = [] { return std::atexit(cardFlushAll) == 0; }();
    (void)atExit;
}

void cardDevTick() {
    if (s_devFiles && !s_card[0].pos && (gameInPlay() || tbNow() - s_devLastSeenTb > 3 * kTbClock)) cardDevLeaveView();
}

int cardDevLoadView() {
    if (!devSavesOn()) return 0;
    if (s_devFiles) return s_devFiles;
    auto& m = s_card[0];
    if (!m.present || m.detached || m.pos) return 0;
    cardFlush(m);
    if (m.dirtyLo < m.dirtyHi) return 0;
    std::string err;
    std::vector<u8> view;
    int inserted = 0;
    if (!card::buildDevView(m.data, devSavesCard(), std::string(MGSTT_CARD_FILE).substr(0, 6), view, inserted, err)) {
        static std::string told;  // (asked again every frame of the title)
        if (told != err) logf("card", "dev saves: exclusive view refused: %s", err.c_str()), told = err;
        return 0;
    }
    cardRestampTts(view);
    s_cardPersonal = std::move(m.data);
    m.data = std::move(view);
    m.readFrom = nullptr;
    ++m.generation;
    s_devFiles = inserted;
    cardDevKeepView();
    logf("card", "dev saves: %d DEV-only entries; personal card hidden and preserved", inserted);
    return inserted;
}
void cardDevKeepView() {
    if (s_devFiles) s_devLastSeenTb = tbNow();
}
void cardDevLeaveView() {
    if (!s_devFiles) return;
    auto& m = s_card[0];
    m.data = std::move(s_cardPersonal);
    m.readFrom = nullptr;
    m.dirtyLo = ~0u;
    m.dirtyHi = 0;
    ++m.generation;
    s_devFiles = 0;
    logf("card", "dev saves: personal card restored; view discarded");
}

// the disc change (runtime.h; above, next to the DI). The menu's choice is taken on the guest's
// thread at the next retrace (onVi), where the drive's events run.
void diWantDisc(int number) { wantDisc(number); }
void diDiscChosen() { s_discChosen = true; }

// --- card images for the save importer (runtime.h) ----------------------------------------
std::string cardImagePath(int slot) {
    if (slot != 0) return {};
    const char* env = rt::envGet("MGSTT_CARD_A");
    if (env && *env) return env;
    // a data folder given (--data, the launcher's {data}): its saves folder, whatever the platform
    if (mods::dataDirGiven()) return mods::userDir() + "saves" MGSTT_SLASH MGSTT_CARD_FILE;
    // Windows: the portable user folder's (else saves\ of the working folder, as before)
    if (mods::portable()) return mods::userDir() + "saves" MGSTT_SLASH MGSTT_CARD_FILE;
    return "saves/" MGSTT_CARD_FILE;
}

bool cardCurrentImage(int slot, std::vector<u8>& out) {
    MemCard& m = s_card[slot & 1];
    if (!m.present) return false;
    cardFlush(m);
    out = (slot == 0 && s_devFiles) ? s_cardPersonal : m.data;
    return true;
}

// a change of the card's file made outside the game: everything written first, and the file closed
static bool cardLetGo(MemCard& m, std::string& error) {
    cardFlush(m);
    if (m.dirtyLo < m.dirtyHi) {
        error = "card flush failed";
        return false;
    }
    if (m.file) {
        fclose(m.file);
        m.file = nullptr;
    }
    return true;
}
static void cardNow(MemCard& m, std::vector<u8>& image) {
    m.data.swap(image);
    m.readFrom = nullptr;
    ++m.generation;
}

// Called only after a fresh native row identity confirmation on the title LOAD list.
// No DEV overlay, no active EXI command, no detached image, no stale disk overwrite.
bool cardDuplicateConfirmed(const std::vector<u8>& expected, std::string& error) {
    auto& m = s_card[0];
    // Duplicating stays locked to a disposable test card until native load verification.
    if (!envFlag("MGSTT_BACKGROUND") || !envFlag("MGSTT_TEST_CARD_DUPLICATE") || !isTestCard(m.path) || !m.present ||
        m.detached || m.pos || s_devFiles || devSavesOn() || !gameInTitle() || m.path.empty()) {
        error = "card not ready for duplicate";
        return false;
    }
    if (!cardLetGo(m, error)) return false;
    std::vector<u8> after;
    std::string backup, name;
    const bool ok = card::persistConfirmedDuplicate(m.path, m.data, expected, after, backup, name, error);
    if (ok) {
        cardNow(m, after);
        logf("card", "duplicate: transaction committed, new native name %s, original backup %s", name.c_str(),
             backup.c_str());
    }
    m.file = fopen(m.path.c_str(), "r+b");
    return ok;
}
bool cardDeleteConfirmed(const std::vector<u8>& expected, std::string& error) {
    auto& m = s_card[0];
    if (!m.present || m.detached || m.pos || s_devFiles || devSavesOn() || !gameInTitle() ||
        m.path.empty()) {
        error = "card is not ready for deletion";
        return false;
    }
    if (!cardLetGo(m, error)) return false;
    std::vector<u8> after;
    std::string backup;
    const bool ok = card::persistConfirmedDeletion(m.path, m.data, expected, after, backup, error);
    if (ok) {
        cardNow(m, after);
        logf("card", "delete: transaction committed; original backup %s", backup.c_str());
    }
    m.file = fopen(m.path.c_str(), "r+b");
    return ok;
}

// The importer wrote a new image to the file: the running game keeps the card it mounted
// (its save is already in RAM and would be written back over the import), so from now on the
// card lives in memory only. The player restarts to play with the imported save.
void cardDetach(int slot) {
    MemCard& m = s_card[slot & 1];
    m.detached = true;
    if (m.file) {
        fclose(m.file);
        m.file = nullptr;
    }
}

void cardFlushNow() {
    cardFlushAll();
    cardSyncEnd();
}
std::string cardSyncStatus() {
    std::lock_guard lock(s_syncMutex);
    return s_syncStatus;
}

// Commands the game has sent to a memory card (Skip intro logos ends its fast-forward at the
// game's first: the card check after the logos, which may ask the player something).
static u32 s_cardCommands = 0;
u32 cardCommandCount() { return s_cardCommands; }

// A formatted card's header serial is the console's flash ID scrambled by a generator seeded
// with the format time (CARDFormat; checked by VerifyID). Recover the flash ID from it so a
// card formatted elsewhere (another console, an emulator) mounts here.
void cardSyncSram(int slot) {
    const MemCard& m = s_card[slot];
    if (!m.present || m.data.size() < 0x200) return;
    const u8* h = m.data.data();
    const u16 deviceId = u16(h[0x20] << 8 | h[0x21]);
    if (deviceId != 0) return;  // not formatted
    u64 t = 0;
    for (int i = 0; i < 8; i++) t = (t << 8) | h[12 + i];
    s64 rnd = s64(t);
    u8 flash[12];
    for (int i = 0; i < 12; i++) {
        rnd = s64(u64(rnd) * 1103515245u + 12345u) >> 16;
        flash[i] = u8(h[i] - u8(rnd));
        rnd = (s64(u64(rnd) * 1103515245u + 12345u) >> 16) & 0x7FFF;
    }
    sramSetFlashId(slot, flash);
}
namespace {
void cardRaiseIrq(int ch) {
    if (!s_card[ch].irqEnabled) return;
    exi[ch].csr |= 0x002;  // EXIINT: the erase/program finished
    exiUpdateIrq();
}

void cardSelect(int ch) {
    MemCard& m = s_card[ch];
    m.pos = 0;
    m.cmd = 0;
}

// Chip select released: erase and program commands take effect now.
void cardDeselect(int ch) {
    MemCard& m = s_card[ch];
    if (!m.present || m.pos == 0) return;
    s_cardCommands++;
    static const bool log = envFlag("MGSTT_CARD_LOG");
    if (log)
        logf("card", "cmd %02X args %02X %02X %02X %02X addr %06X: %u bytes, status %02X", m.cmd, m.args[1], m.args[2],
             m.args[3], m.args[4], cardAddr(m.args), m.pos, m.status);
    const u32 size = u32(m.data.size());
    switch (m.cmd) {
    case 0xF1: {  // erase sector
        const u32 a = ((u32(m.args[1] & 0x7F) << 17) | (u32(m.args[2]) << 9)) & ~0x1FFFu & (size - 1);
        memset(&m.data[a], 0xFF, 0x2000);
        cardMarkDirty(m, a, a + 0x2000);
        cardRaiseIrq(ch);
        break;
    }
    case 0xF2:  // page program (bytes were stored as they arrived)
        cardRaiseIrq(ch);
        break;
    case 0xF4:  // erase card
        std::fill(m.data.begin(), m.data.end(), u8(0xFF));
        cardMarkDirty(m, 0, size);
        cardRaiseIrq(ch);
        break;
    default: break;
    }
    m.pos = 0;
}

}  // namespace

// The card screen's language: the European disc's saves each keep
// the language they were written in (+0xE0 of the save's 0x1B68-byte main block, big-endian: 1 English, 2 French,
// 3 German, 4 Italian, 5 Spanish - PT-BR's), and the load list shows each save's mission log in its own: a card of
// English saves read English in PT-BR. The game reads the card from a copy in which every valid save carries the
// language chosen, re-encoded and with its CRC redone as the game's own codec does (mgso_pal.rel FUN_80423614,
// FUN_80423528, FUN_80423c98). The card file, and what the game writes, are never changed: a save keeps the
// language it was written in. Rebuilt when the card was written or the language changed. MGSTT_NO_CARD_LANG=1: off.
#if defined(MGSTT_REGION_PAL)
namespace cardlang {
constexpr u32 kBlock = 0x2000, kMainAt = 0x2020, kMainLen = 0x1B68, kVarsLen = 0x1C00, kMark = kMainAt + kMainLen,
              kLangAt = 0xE0;
u16 rd16(const u8* p) { return u16((p[0] << 8) | p[1]); }
u32 rd32b(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3]; }
void wr32b(u8* p, u32 v) { p[0] = u8(v >> 24), p[1] = u8(v >> 16), p[2] = u8(v >> 8), p[3] = u8(v); }
u32 step(u32 s) {  // the save codec's LFSR
    static const unsigned taps[] = {0, 1, 3, 4, 6, 7, 9, 10, 11, 15, 21, 22, 31, 25};
    u32 bit = 0;
    for (unsigned t : taps) bit ^= (s >> t) & 1u;
    return (s << 1) | bit;
}
u32 decode(const u8* in, u8* out, u32 n, u32 seed) {  // byte = encoded - previous encoded - LFSR
    u8 prev = 0;
    for (u32 i = 0; i < n; i++) {
        seed = step(seed);
        out[i] = u8(in[i] - prev - u8(seed));
        prev = in[i];
    }
    return seed;
}
void encode(const u8* in, u8* out, u32 n, u32 seed) {
    u8 prev = 0;
    for (u32 i = 0; i < n; i++) {
        seed = step(seed);
        prev = u8(in[i] + prev + u8(seed));
        out[i] = prev;
    }
}
u32 crc(const u8* p, u32 n) {  // CRC-32 over sign-extended bytes
    u32 s = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; i++) {
        s ^= u32(s32(s8(p[i])));
        for (int k = 0; k < 8; k++) s = (s >> 1) ^ ((s & 1u) ? 0xEDB88320u : 0u);
    }
    return ~s;
}
bool dirOk(const u8* d) {
    u16 a = 0, b = 0;
    for (u32 i = 0; i + 1 < 0x1FFC; i += 2) {
        const u16 w = rd16(d + i);
        a = u16(a + w), b = u16(b + u16(~w));
    }
    if (a == 0xFFFF) a = 0;
    if (b == 0xFFFF) b = 0;
    return rd16(d + 0x1FFC) == a && rd16(d + 0x1FFE) == b;
}
// how many saves were changed; seen: valid saves, bad: save files that did not check out
u32 patch(const std::vector<u8>& img, std::vector<u8>& out, u32 want, u32& seen, u32& bad) {
    static u8 m[kMainLen], v[kVarsLen];
    static const u8 build[4] = {0x40, 0x22, 0x91, 0xD9};  // (the European build's mark)
    seen = bad = 0;
    out = img;
    const u32 total = u32(img.size()) / kBlock;
    if (want < 1 || want > 7 || total < 5) return 0;
    const u8 *d0 = img.data() + kBlock, *d1 = img.data() + 2 * kBlock;
    const bool ok0 = dirOk(d0), ok1 = dirOk(d1);
    const u8* dir = ok0 && ok1 ? (s16(u16(rd16(d0 + 0x1FFA) - rd16(d1 + 0x1FFA))) < 0 ? d1 : d0)
                    : ok0      ? d0
                    : ok1      ? d1
                               : nullptr;
    if (!dir) return 0;
    u32 changed = 0;
    for (u32 i = 0; i < 127; i++) {
        const u8* e = dir + i * 0x40;
        const u32 first = rd16(e + 0x36), n = rd16(e + 0x38);
        if (memcmp(e, "GGSPA4", 6) || n != 3 || first < 5 || first + n > total) continue;
        const u8* f = img.data() + size_t(first) * kBlock;
        if (f[kMark] != 0xAA || f[kMark + 8] != 0x55 || memcmp(f + kMark + 4, build, 4)) {
            bad++;
            continue;
        }
        const u32 seed = rd32b(f + kMark + 9);
        const u32 state = decode(f + kMainAt, m, kMainLen, seed);
        decode(f + kMark + 17, v, kVarsLen, state);
        const u32 varsCrc = crc(v, kVarsLen);
        if ((crc(m, kMainLen) ^ varsCrc) != rd32b(f + kMark + 13)) {
            bad++;
            continue;
        }
        seen++;
        const u32 lang = rd16(m + kLangAt);
        if (lang < 1 || lang > 7 || lang == want) continue;
        m[kLangAt] = 0;
        m[kLangAt + 1] = u8(want);
        // (the LFSR does not depend on the data: the variables block keeps its encoding)
        encode(m, out.data() + size_t(first) * kBlock + kMainAt, kMainLen, seed);
        wr32b(out.data() + size_t(first) * kBlock + kMark + 13, crc(m, kMainLen) ^ varsCrc);
        changed++;
    }
    return changed;
}
}  // namespace cardlang
#endif
namespace {
// the bytes a read array command reads from: the image, or its copy with the saves in the language chosen
const u8* cardLangView(int ch) {
    MemCard& m = s_card[ch];
#if defined(MGSTT_REGION_PAL)
    static const bool off = envFlag("MGSTT_NO_CARD_LANG");
    static std::vector<u8> view[2];
    static u64 gen[2] = {~0ull, ~0ull};
    static u32 lang[2] = {~0u, ~0u};
    static bool use[2] = {false, false};
    if (off) return m.data.data();
    const std::string l = settings::languageNow();
    const u32 want = l == "fr" ? 2 : l == "de" ? 3 : l == "it" ? 4 : (l == "es" || l == "pt-br") ? 5 : 1;
    if (want != lang[ch] || m.generation != gen[ch] || view[ch].size() != m.data.size()) {
        u32 seen = 0, bad = 0;
        const u32 changed = cardlang::patch(m.data, view[ch], want, seen, bad);
        use[ch] = changed != 0;
        if (want != lang[ch] || changed)
            logf(
                "card",
                "slot %c read in language %u: %u saves, %u shown in it instead of their own, %u unreadable left as they are",
                'A' + ch, want, seen, changed, bad);
        lang[ch] = want;
        gen[ch] = m.generation;
    }
    return use[ch] ? view[ch].data() : m.data.data();
#else
    return m.data.data();
#endif
}

u8 cardByte(int ch, u8 in) {
    MemCard& m = s_card[ch];
    const u32 p = m.pos++;
    const u32 size = u32(m.data.size());
    if (p == 0) {
        m.cmd = in;
        if (in == 0x89) m.status &= ~0x18u;  // clear status: program/erase error bits
        static bool seen[256];
        if (!seen[in] && in != 0x00 && in != 0x52 && in != 0x83 && in != 0x89 && in != 0x81 && in != 0xF1 &&
            in != 0xF2 && in != 0xF4) {
            seen[in] = true;
            logf("card", "unhandled command %02X", in);
        }
        return 0xFF;
    }
    switch (m.cmd) {
    case 0x00:  // ID (EXIGetID: 2 command bytes, then the 32-bit id)
        return p >= 2 && p < 6 ? u8(m.id >> (8 * (5 - p))) : 0;
    case 0x83:  // read status
        return p >= 2 ? m.status : 0;
    case 0x81:  // interrupt enable
        if (p == 1) m.irqEnabled = in & 1;
        return 0;
    case 0x52:  // read array: address, latency bytes, data
        if (p <= 4) {
            m.args[p] = in;
            if (p == 4) m.addr = cardAddr(m.args), m.readFrom = cardLangView(ch);
            return 0;
        }
        if (p < 5 + kCardLatency) return 0;
        return (m.readFrom ? m.readFrom : m.data.data())[(m.addr++) & (size - 1)];
    case 0xF2:  // page program: address, then up to 128 bytes within the page
        if (p <= 4) {
            m.args[p] = in;
            if (p == 4) m.addr = cardAddr(m.args);
            return 0;
        } else {
            const u32 a = m.addr & (size - 1);
            m.data[a] = in;
            cardMarkDirty(m, a, a + 1);
            m.addr = (m.addr & ~0x7Fu) | ((m.addr + 1) & 0x7F);
            return 0;
        }
    case 0xF1:  // erase sector: 2 address bytes
    case 0xF4:  // erase card
        if (p < 5) m.args[p] = in;
        return 0;
    default: return 0;
    }
}

int exiDevice(int ch) {
    const u32 cs = (exi[ch].csr >> 7) & 7;
    if (!cs) return -1;
    if (ch == 0 && (cs & 2)) return 1;  // IPL/RTC/SRAM
    if (ch < 2 && (cs & 1) && s_card[ch].present) return 2;  // memory card
    return 0;  // absent
}

void exiTransfer(int ch) {
    ExiChan& c = exi[ch];
    const int dev = exiDevice(ch);
    const bool dma = c.cr & 2;
    const u32 rw = (c.cr >> 2) & 3;  // 0 read, 1 write, 2 read/write
    if (dev == 1) {
        if (dma) {
            u8* p = physPtr(c.mar, c.len);
            if (p) {
                for (u32 i = 0; i < c.len; i++) {
                    if (rw == 0) p[i] = iplReadByte();
                    else iplWriteByte(p[i]);
                }
            }
        } else {
            const u32 n = ((c.cr >> 4) & 3) + 1;
            if (!s_ipl.haveCmd && rw == 1) {
                s_ipl.cmd = c.data;
                s_ipl.haveCmd = true;
                s_ipl.pos = 0;
            } else if (rw == 1) {
                for (u32 i = 0; i < n; i++) iplWriteByte(u8(c.data >> (24 - 8 * i)));
            } else {
                u32 v = 0;
                for (u32 i = 0; i < n; i++) v |= u32(iplReadByte()) << (24 - 8 * i);
                c.data = v;
            }
        }
    } else if (dev == 2) {  // memory card: one byte stream per chip select
        if (dma) {
            if (u8* p = physPtr(c.mar, c.len)) {
                for (u32 i = 0; i < c.len; i++) {
                    if (rw == 0) p[i] = cardByte(ch, 0);
                    else cardByte(ch, p[i]);
                }
            }
        } else {
            const u32 n = ((c.cr >> 4) & 3) + 1;
            u32 v = 0;
            for (u32 i = 0; i < n; i++) {
                const u8 out = cardByte(ch, rw == 0 ? 0 : u8(c.data >> (24 - 8 * i)));
                v |= u32(out) << (24 - 8 * i);
            }
            if (rw != 1) c.data = v;
        }
    } else if (!dma && rw != 1) {
        c.data = dev < 0 ? 0 : 0xFFFFFFFF;
    }
    c.cr &= ~1u;
    c.csr |= 0x008;  // TCINT
    exiUpdateIrq();
}

}  // namespace

u32 exiRead(u32 off) {
    const int ch = int(off / 0x14);
    if (ch > 2) return 0;
    ExiChan& c = exi[ch];
    switch (off % 0x14) {
    case 0x00: {
        u32 v = c.csr;
        v &= ~0x1000u;
        if (ch < 2 && s_card[ch].present) v |= 0x1000u;  // EXT: a memory card is inserted
        return v;
    }
    case 0x04: return c.mar;
    case 0x08: return c.len;
    case 0x0C: return c.cr;
    default: return c.data;
    }
}
void exiWrite(u32 off, u32 v) {
    const int ch = int(off / 0x14);
    if (ch > 2) return;
    ExiChan& c = exi[ch];
    switch (off % 0x14) {
    case 0x00: {
        const u32 oldCs = (c.csr >> 7) & 7;
        const u32 ack = v & (0x002 | 0x008 | 0x800);
        c.csr = (c.csr & (0x002 | 0x008 | 0x800)) | (v & ~(0x002u | 0x008u | 0x800u));
        c.csr &= ~ack;
        const u32 newCs = (c.csr >> 7) & 7;
        if (ch == 0 && (newCs & 2) && !(oldCs & 2)) s_ipl.haveCmd = false;  // IPL selected: new command
        if (ch < 2 && (newCs & 1) && !(oldCs & 1)) cardSelect(ch);
        if (ch < 2 && (oldCs & 1) && !(newCs & 1)) cardDeselect(ch);
        exiUpdateIrq();
        break;
    }
    case 0x04: c.mar = v & 0x03FFFFE0; break;
    case 0x08: c.len = v & 0x03FFFFE0; break;
    case 0x0C:
        c.cr = v;
        if (v & 1) exiTransfer(ch);
        break;
    default: c.data = v; break;
    }
}

}  // namespace rt
