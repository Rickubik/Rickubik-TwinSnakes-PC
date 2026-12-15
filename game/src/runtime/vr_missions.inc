// VR Missions (MGSTT 2.1, PAL): the VR progress and records, apart from the game's saves.
// Included at the end of file_mods.cpp: the VR Missions are the file mod "vr-missions" (its
// own REL, main.dol capacity and stage.dat for Europe). The mod's VR
// code keeps its journal (cleared missions, best times: vr_card_progress_pc.c) in a mailbox in the port's arena,
// 0x8F070000, that no game code addresses; here it is loaded from Profile/vr-missions.dat when the mod is on and
// written back when the VR code changes it - never on the memory card, so the save / LOAD menus never see it.
// Countertest: MGSTT_VR_MISSIONS=0 leaves the mod out (the game as without it).
namespace rt::filemods {
namespace {
constexpr u32 kVrBox = 0x8F070000u, kVrBoxBytes = 0x40 + 4 * 300;
constexpr u32 kVrMagic = 0x56525043u;  // 'VRPC'
u32 s_vrSaved = 0;
bool s_vrLoaded = false;
u32 s_vrRetraces = 0;
fs::path vrFile() { return pathOf(mods::userDir()) / "vr-missions.dat"; }
}  // namespace

bool vrMissionsOff() {
    static const bool off = [] { const char* v = rt::envGet("MGSTT_VR_MISSIONS"); return v && !strcmp(v, "0"); }();
    return off;
}

bool vrMissionsOn() {
    // (asked every retrace by the title: once the game has started the mods no longer change, so it is kept)
    static std::atomic<int> kept{-1};
    if (kept.load() >= 0) return kept.load() != 0;
    bool on = false;
    for (const auto& m : list())
        if (lower(m.name) == "vr-missions") on = m.on && !vrMissionsOff();
    if (s_started) kept.store(on ? 1 : 0);
    return on;
}

bool vrMissionsMem32() {
    const char* v = rt::envGet("MGSTT_VR_MEM32");
    return vrMissionsOn() && !(v && !strcmp(v, "0"));
}

// mainDol: the VR Missions' main.dol is the camera mod's with the REL capacity raised (2 words, LoadGameModule
// 800068D0 / 800068E8: 0x4A6000 -> 0x4D6000); next to it main.nocamera.dol, the disc's with the same 2 words, for
// a player who turned the camera mod off
std::string vrMissionsDol(const std::string& chosen) {
    const fs::path c = pathOf(chosen);
    const fs::path alt = c.parent_path() / "main.nocamera.dol";
    bool mine = false;
    for (fs::path a = c.parent_path(); !a.empty() && a != a.parent_path(); a = a.parent_path())
        if (lower(u8str(a.filename())) == "vr-missions") { mine = true; break; }
    if (!mine) return chosen;
    bool camera = false;
    for (const auto& m : list())
        if (lower(m.name) == "camera") camera = m.on;
    std::error_code ec;
    if (camera || !fs::is_regular_file(alt, ec)) return chosen;
    logf("vr", "VR Missions: the camera mod is off: main.dol without the camera (%s)", u8str(alt).c_str());
    return u8str(alt);
}

// hw.cpp onVi: load once, then save when the journal changed (checked every second)
void vrMissionsRetrace() {
    if (++s_vrRetraces % 60) return;
    if (!s_vrLoaded) {
        s_vrLoaded = true;
        if (!vrMissionsOn()) return;
        std::ifstream in(vrFile(), std::ios::binary);
        std::vector<u8> d((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (d.size() == kVrBoxBytes && be32(d.data()) == kVrMagic) {
            std::memcpy(hp(kVrBox), d.data(), kVrBoxBytes);
            put32(hp(kVrBox + 8), 1);  // host state: loaded
            s_vrSaved = be32(d.data() + 0xC);
            u32 n = 0;
            for (u32 i = 0; i < 300; i++) n += (d[0x10 + i / 8] >> (i & 7)) & 1;
            logf("vr", "VR Missions: progress from %s (%u missions cleared)", u8str(vrFile()).c_str(), n);
        } else {
            logf("vr", "VR Missions: no progress yet (%s)", u8str(vrFile()).c_str());
        }
        return;
    }
    if (be32(hp(kVrBox)) != kVrMagic) return;
    const u32 changes = be32(hp(kVrBox + 0xC));
    if (changes == s_vrSaved) return;
    std::error_code ec;
    const fs::path tmp = vrFile().string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(hp(kVrBox)), kVrBoxBytes);
        if (!out) { logf("vr", "VR Missions: cannot write %s", u8str(tmp).c_str()); return; }
    }
    fs::rename(tmp, vrFile(), ec);
    if (ec) { logf("vr", "VR Missions: cannot replace %s (%s)", u8str(vrFile()).c_str(), ec.message().c_str()); return; }
    s_vrSaved = changes;
    logf("vr", "VR Missions: progress saved (%u changes)", changes);
}
}  // namespace rt::filemods
