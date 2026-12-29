// The game module: the mod camera's ceilings, the PSX title and Game Over, the alert radar.
#include "../../config/addresses.h"
#include "hle_game_internal.h"
#include "camera.h"
#include "dev_saves.h"

namespace rt {

// --- The ceilings with the mod camera ---------------------------------------------------------------------------------
// The ceilings with the mod camera (PAL: the camera mod is a PAL DOL). The game hides
// a room's ceiling from its own top-down camera while Snake is under it: the map model's flags (+0x50) get the camera
// 0 bit 0x1000 (0xD019 <-> 0xC019 as he walks in and out). With the mod's camera behind Snake that leaves the cells,
// the corridors and the hangars without a roof. The game tests the bit in three places, each with the mask
// 0x1000 << camera id (+0x3AC of the camera record): the object pass ObjSelect (per object, 7F135F38: the bit marks
// it +0x60 = 2, skipped), the draw list ObjDrawList (7F11BB70, the camera's list at +0x38C: count +4, array +8) and
// RenderView's own pass (7F11D1FC, the test at 7F11D408). While the mod camera drives (its core at 0x80004C20 up,
// not first person, no codec), static map models with that hide pattern lose the camera 0 bit for the call and get
// it back after it: the game's own logic sees its flags as it left them. MGSTT_CAM_ROOF=0: off.
namespace hle {
// the game's addresses the fix reads, per
// edition in config/<id>/symbols.txt (mapped from the PAL ones by masked code matching over the linked main.dol +
// mgso.rel images); the mod's own (0x80004C20 core, 0x80004D8C / D94 switches) sit in its cave, the same on every disc.
struct RoofAddrs {
    u32 cull, camRec, view, codec, zoneMask, zoneSkip, snake, link;
    u32 fnRenderView, fnObjDrawList, fnObjSelect;
};
const RoofAddrs kRoof{gameSym("CullFlags"),        gameSym("CameraRecord"), gameSym("ViewMode"),
                      gameSym("DemoStreamPlayer"), gameSym("ZoneMask"),     gameSym("ZoneSkip"),
                      gameSym("PlayerSlot"),       gameSym("CardVars"),     gameSym("RenderView"),
                      gameSym("ObjDrawList"),      gameSym("ObjSelect")};
struct RoofStats {
    u64 revealed = 0, calls = 0, refused = 0, widened = 0, wideOut = 0, zones = 0;
    u32 lastLog = 0;
};
RoofStats s_roof;
bool roofOn() {
    static const bool on = [] {
        const char* e = rt::envGet("MGSTT_CAM_ROOF");
        return !(e && e[0] == '0' && !e[1]);
    }();
    return on;
}
// The mod camera drives the view (the gates)
bool modCameraDriving() {
    if (!s_inPlay || codecOpen()) return false;
    // the mod's own off / script switches (on its way back to the game's camera the picture is still not the game's)
    if ((rd32(addr::kCameraModMode) || rd32(addr::kCameraModAside)) && !cameraPassing()) return false;
    const u32 core = addr::kCameraMod;
    // (+0x88: its field of view while it drives, 1.0 while not - 0.8 as it comes, camera_fov / aiming change it)
    if (rd32(core) != 0x4D475322u || !rd32(core + 0xC) || rd32(core + 0x88) == 0x3F800000u) return false;
    if (rd32(kRoof.view) == 0x22) return false;  // first person
    if (rd32(kRoof.codec)) return false;
    return true;
}
bool roofCandidate(u32 obj, u32 flags) {
    if (!(flags & 0x1000)) return false;
    // 0x1000 and 0x2000 together: hidden from every camera, so not a ceiling. (A trap door of the armory found open on
    // coming back keeps its shut lid that way: shown, it covered the pit, and Snake fell through a floor.)
    if (flags & 0x2000) return false;
    if ((flags & 0x7F) != 0x19 && (flags & 0xF000) != 0xD000) return false;
    const u32 model = rd32(obj + 0x48);
    if (!isMem1(model) && !isVm(model)) return false;
    static const bool anyModel = envFlag("MGSTT_CAM_ROOF_ANYMODEL");
    if (!anyModel && rd32(model) != 0x01B253A3u) return false;
    return rd16(obj + 0x5C) != 0;
}
// Clears the camera 0 bit on the list's candidates; returns how many (their addresses in out)
size_t roofClearList(u32 list, std::vector<u32>& out) {
    if (!isMem1(list) && !isVm(list)) return 0;
    const u32 n = rd32(list + 4), arr = rd32(list + 8);
    if (n > 4096 || (!isMem1(arr) && !isVm(arr))) return 0;
    for (u32 i = 0; i < n; i++) {
        const u32 obj = rd32(arr + 4 * i);
        if (!isMem1(obj) && !isVm(obj)) continue;
        const u32 flags = rd32(obj + 0x50);
        if (!roofCandidate(obj, flags)) continue;
        wr32(obj + 0x50, flags & ~0x1000u);
        out.push_back(obj);
    }
    return out.size();
}
void roofRestore(const std::vector<u32>& objs) {
    for (u32 obj : objs) wr32(obj + 0x50, rd32(obj + 0x50) | 0x1000u);
}
// the mod draws with a wider field of view (its 0.8 on the drawn projection, the camera record's +0xC0) than the
// game culls with (+0x180 -> +0x300, copied for each camera pass to the culling global 0x805718C4): things at the
// picture's edges went missing. On a fresh copy (the global equal to the record's +0x300 byte for byte) its x and y
// rows are scaled by the record's own drawn / culled ratios; once per copy, any other matrix left alone. Records 0
// and 1 (slot 1 at +0x3B4). MGSTT_CAM_FOV=0: off.
float u2fRoof(u32 u) {
    float f;
    memcpy(&f, &u, 4);
    return f;
}
// (the heliport's one-picture holes when the mod camera swings: diagnosis, MGSTT_CULL_LAG_LOG=1)
// the view the culling copy was made with (camera record 0's rotation, +0x40) against the one RenderView draws with
float s_cullView[12];
u32 s_cullViewVi = 0;
bool s_cullViewSet = false;
void cullViewNote(u32 rec) {
    for (u32 i = 0; i < 12; i++) s_cullView[i] = u2fRoof(rd32(rec + 0x40 + 4 * i));
    s_cullViewVi = viRetraceCount();
    s_cullViewSet = true;
}
float viewAngleDeg(const float* a, const float* b) {  // the angle between two views' forward rows (row 2)
    const float d = a[8] * b[8] + a[9] * b[9] + a[10] * b[10];
    return std::acos(std::fmin(1.f, std::fmax(-1.f, d))) * 57.2957795f;
}
void cullLagCheck(u32 rec) {
    static const bool on = envFlag("MGSTT_CULL_LAG_LOG");
    if (!on || !s_cullViewSet) return;
    float v[12];
    for (u32 i = 0; i < 12; i++) v[i] = u2fRoof(rd32(rec + 0x40 + 4 * i));
    const float a = viewAngleDeg(v, s_cullView);
    static float lastV[12];
    static bool haveLast = false;
    const float step = haveLast ? viewAngleDeg(v, lastV) : 0.f;
    memcpy(lastV, v, sizeof v);
    haveLast = true;
    static u64 n = 0, big = 0;
    n++;
    if (a > 1.5f) big++;
    if (a > 1.5f || step > 8.f || n % 600 == 1)
        logf("cull",
             "render view vs culled view %.2f deg (culled at vi %u, now %u), step %.2f deg since the last view; "
             "%llu of %llu over 1.5 deg",
             a, s_cullViewVi, viRetraceCount(), step, (unsigned long long)big, (unsigned long long)n);
}
void roofWidenSlot(u32 rec, u32 id) {
    const u32 g = kRoof.cull;
    if (rd32(rec + 0x3AC) != id) return;
    {
        static const bool dump = [] {
            const char* e = rt::envGet("MGSTT_CAM_ROOF_LOG");
            return e && e[0] == '2';
        }();
        static u32 last[2] = {};
        if (dump && viRetraceCount() - last[id & 1] > 300) {
            last[id & 1] = viRetraceCount();
            logf(
                "roof",
                "widen slot %u: global %08X %08X %08X %08X %08X | +300 %08X %08X %08X %08X %08X | +200 %08X | +180 %08X",
                id, rd32(g), rd32(g + 4), rd32(g + 8), rd32(g + 12), rd32(g + 16), rd32(rec + 0x300), rd32(rec + 0x304),
                rd32(rec + 0x308), rd32(rec + 0x30C), rd32(rec + 0x310), rd32(rec + 0x200), rd32(rec + 0x180));
        }
    }
    for (u32 i = 0; i < 16; i++)
        if (rd32(g + 4 * i) != rd32(rec + 0x300 + 4 * i)) return;  // (not this record's copy right now)
    for (u32 i = 0; i < 16; i++)
        if ((rd32(g + 4 * i) & 0x7F800000u) == 0x7F800000u) return;
    const float kx = u2fRoof(rd32(rec + 0xC0)) / u2fRoof(rd32(rec + 0x180));
    const float ky = u2fRoof(rd32(rec + 0xC0 + 20)) / u2fRoof(rd32(rec + 0x180 + 20));
    if (!(kx >= 0.5f && kx <= 1.0f && ky >= 0.5f && ky <= 1.0f) || std::fabs(kx - ky) > 0.01f) {
        s_roof.wideOut++;
        return;
    }
    if (kx > 0.999f && ky > 0.999f) return;  // (drawn and culled alike: the game's own camera)
    for (u32 i = 0; i < 8; i++) {
        const float f = u2fRoof(rd32(g + 4 * i)) * (i < 4 ? kx : ky);
        u32 u;
        memcpy(&u, &f, 4);
        wr32(g + 4 * i, u);
    }
    s_roof.widened++;
}
void roofWiden() {
    static const bool on = [] {
        const char* e = rt::envGet("MGSTT_CAM_FOV");
        return !(e && e[0] == '0' && !e[1]);
    }();
    if (!on || ((rd32(addr::kCameraModMode) || rd32(addr::kCameraModAside)) && !cameraPassing())) return;
    roofWidenSlot(kRoof.camRec, 0);
    roofWidenSlot(kRoof.camRec + 0x3B4, 1);
}
// the draw list queues an object only when its zone bits (+0x54) meet the camera's zone mask (the record's
// +0x388, copied to 0x8059CDD8 for each pass; 0x8059CDD4 nonzero skips the test): the map system gives the mask of
// Snake's own map, so with the mod camera the next map's static models (the cell block's ceiling at the B1 junction)
// were not drawn. While the mod camera drives, camera 0's static KMY map models (with meshes, not hidden from every
// camera) of another zone get the mask's bits for the call. MGSTT_CAM_ZONES=0: off.
void roofZonesList(u32 list, std::vector<std::pair<u32, u32>>& out) {
    static const bool on = [] {
        const char* e = rt::envGet("MGSTT_CAM_ZONES");
        return !(e && e[0] == '0' && !e[1]);
    }();
    const u32 mask = rd32(kRoof.zoneMask);
    if (!on || !mask || rd32(kRoof.zoneSkip) || (!isMem1(list) && !isVm(list))) return;
    const u32 n = rd32(list + 4), arr = rd32(list + 8);
    if (n > 4096 || (!isMem1(arr) && !isVm(arr))) return;
    for (u32 i = 0; i < n; i++) {
        const u32 obj = rd32(arr + 4 * i);
        if (!isMem1(obj) && !isVm(obj)) continue;
        const u32 zones = rd32(obj + 0x54);
        if (!zones || (zones & mask) || (rd32(obj + 0x50) & 0xF000u) == 0xF000u || !rd16(obj + 0x5C)) continue;
        const u32 model = rd32(obj + 0x48);
        if ((!isMem1(model) && !isVm(model)) || rd32(model) != 0x01B253A3u) continue;
        wr32(obj + 0x54, zones | mask);
        out.emplace_back(obj, zones);
    }
    s_roof.zones += out.size();
}
void roofLog(const char* where, size_t n) {
    s_roof.revealed += n;
    s_roof.calls++;
    static const bool trace = envFlag("MGSTT_CAM_ROOF_LOG");
    const u32 now = viRetraceCount();
    if (trace && now - s_roof.lastLog > 120) {
        s_roof.lastLog = now;
        logf("roof",
             "%s: %zu ceilings shown to the mod camera (total %llu in %llu calls, refused %llu); culling widened %llu "
             "(ratio out %llu), models of other zones drawn %llu",
             where, n, (unsigned long long)s_roof.revealed, (unsigned long long)s_roof.calls,
             (unsigned long long)s_roof.refused, (unsigned long long)s_roof.widened, (unsigned long long)s_roof.wideOut,
             (unsigned long long)s_roof.zones);
        const u32 actor = rd32(kRoof.snake);
        if (isMem1(actor) && isMem1(actor + 0x4C))
            logf("roof", "Snake at %.0f %.0f %.0f, zone mask %08X (skip %u)", u2fRoof(rd32(actor + 0x40)),
                 u2fRoof(rd32(actor + 0x44)), u2fRoof(rd32(actor + 0x48)), rd32(kRoof.zoneMask), rd32(kRoof.zoneSkip));
    }
}
// (MGSTT_CAM_ROOF_LOG=2) what the camera 0 list hides, once per few seconds: to check the classifier on new areas
void roofDump(u32 cam) {
    static const bool dump = [] {
        const char* e = rt::envGet("MGSTT_CAM_ROOF_LOG");
        return e && e[0] == '2';
    }();
    static u32 last = 0;
    if (!dump || viRetraceCount() - last < 300) return;
    last = viRetraceCount();
    const u32 list = rd32(cam + 0x38C);
    if (!isMem1(list) && !isVm(list)) return;
    const u32 n = rd32(list + 4), arr = rd32(list + 8);
    logf("roof", "camera list %08X: %u objects; gates core %08X +C %08X +88 %08X ADC %08X 3000 %08X D8C %08X D94 %08X",
         list, n, rd32(addr::kCameraMod), rd32(addr::kCameraMod + 0x0C), rd32(addr::kCameraMod + 0x88), rd32(kRoof.view), rd32(kRoof.codec),
         rd32(addr::kCameraModMode), rd32(addr::kCameraModAside));
    {
        const u32 g = kRoof.cull, link = rd32(kRoof.link);
        logf(
            "roof",
            "fov: +C0 %.4f %.4f +180 %.4f %.4f | global %.4f %.4f %.4f %.4f | +300 %.4f %.4f %.4f %.4f | +200 %.4f %.4f "
            "| link %08X (global by link %08X) zones %08X skip %08X rec+388 %08X",
            u2fRoof(rd32(cam + 0xC0)), u2fRoof(rd32(cam + 0xC0 + 20)), u2fRoof(rd32(cam + 0x180)),
            u2fRoof(rd32(cam + 0x180 + 20)), u2fRoof(rd32(g)), u2fRoof(rd32(g + 4)), u2fRoof(rd32(g + 8)),
            u2fRoof(rd32(g + 12)), u2fRoof(rd32(cam + 0x300)), u2fRoof(rd32(cam + 0x304)), u2fRoof(rd32(cam + 0x308)),
            u2fRoof(rd32(cam + 0x30C)), u2fRoof(rd32(cam + 0x200)), u2fRoof(rd32(cam + 0x204)), link,
            link - 0x1C410 + 0x27744, rd32(kRoof.zoneMask), rd32(kRoof.zoneSkip), rd32(cam + 0x388));
    }
    {  // the zones of the list's objects (static KMY map models apart)
        std::vector<std::pair<u32, int>> hist;
        for (u32 i = 0; i < n && i < 4096; i++) {
            const u32 obj = rd32(arr + 4 * i);
            if (!isMem1(obj) && !isVm(obj)) continue;
            const u32 model = rd32(obj + 0x48);
            const bool kmy = (isMem1(model) || isVm(model)) && rd32(model) == 0x01B253A3u && rd16(obj + 0x5C);
            const u32 key = rd32(obj + 0x54) ^ (kmy ? 0 : 0x80000000u);
            auto it = std::find_if(hist.begin(), hist.end(), [&](auto& h) { return h.first == key; });
            if (it == hist.end()) hist.emplace_back(key, 1);
            else it->second++;
        }
        std::string s;
        for (auto& [k, cnt] : hist) {
            char b[48];
            snprintf(b, sizeof b, " %s%08X x%d", (k & 0x80000000u) ? "other:" : "map:", k & 0x7FFFFFFFu, cnt);
            s += b;
        }
        logf("roof", "zones:%s", s.c_str());
    }
    for (u32 i = 0; i < n && i < 4096; i++) {
        const u32 obj = rd32(arr + 4 * i);
        if (!isMem1(obj) && !isVm(obj)) continue;
        const u32 flags = rd32(obj + 0x50);
        if (!(flags & 0xF000)) continue;
        const u32 model = rd32(obj + 0x48);
        logf("roof", "  obj %08X flags %05X model %08X [%08X %08X] +5C %d +60 %d", obj, flags, model,
             isMem1(model) || isVm(model) ? rd32(model) : 0, isMem1(model) || isVm(model) ? rd32(model + 4) : 0,
             (int)(s16)rd16(obj + 0x5C), (int)(s16)rd16(obj + 0x60));
    }
}
}  // namespace hle

// (MGSTT_CAM_ZONES_TEST=<hex>: the camera's zone mask taken as that zone for the call - the test where the
// map system would not change it)
static u32 roofZonesTestMask() {
    static const u32 m = [] {
        const char* e = rt::envGet("MGSTT_CAM_ZONES_TEST");
        return e ? u32(strtoul(e, nullptr, 16)) : 0u;
    }();
    return m;
}

// RenderView(camera record r3, r4, r5, r6): one camera's picture (its own pass draws the map's models: the same
// hide bit and zone tests as ObjDrawList)
static void roofRenderView(Ctx& c, GuestFn orig) {
    const u32 cam = c.r[3];
    if (!roofOn() || !isMem1(cam + 0x3B0) || rd32(cam + 0x3AC) != 0) {
        orig(c);
        return;
    }
    roofDump(cam);
    cullLagCheck(cam);
    if (!modCameraDriving()) {
        s_roof.refused++;
        orig(c);
        return;
    }
    std::vector<u32> objs;
    std::vector<std::pair<u32, u32>> zoned;
    const u32 testMask = roofZonesTestMask(), mask = rd32(kRoof.zoneMask);
    if (testMask) wr32(kRoof.zoneMask, testMask);
    roofClearList(rd32(cam + 0x38C), objs);
    roofZonesList(rd32(cam + 0x38C), zoned);
    orig(c);
    if (testMask) wr32(kRoof.zoneMask, mask);
    roofRestore(objs);
    for (const auto& [obj, zones] : zoned) wr32(obj + 0x54, zones);
    roofLog("view", objs.size());
}
// ObjDrawList(camera record r3): its list's objects drawn (a pass callback)
static void roofObjDrawList(Ctx& c, GuestFn orig) {
    const u32 cam = c.r[3];
    if (!roofOn() || !isMem1(cam + 0x3B0) || rd32(cam + 0x3AC) != 0 || !modCameraDriving()) {
        orig(c);
        return;
    }
    std::vector<u32> objs;
    std::vector<std::pair<u32, u32>> zoned;
    const u32 testMask = roofZonesTestMask(), mask = rd32(kRoof.zoneMask);
    if (testMask) wr32(kRoof.zoneMask, testMask);
    roofClearList(rd32(cam + 0x38C), objs);
    roofZonesList(rd32(cam + 0x38C), zoned);
    orig(c);
    if (testMask) wr32(kRoof.zoneMask, mask);
    roofRestore(objs);
    for (const auto& [obj, zones] : zoned) wr32(obj + 0x54, zones);
}
// ObjSelect(object r3): one object's matrix and visibility for the camera being set up (its mask at 0x80571A70)
static void roofObjSelect(Ctx& c, GuestFn orig) {
    const u32 obj = c.r[3];
    if (s_cullViewVi != viRetraceCount() || !s_cullViewSet)
        cullViewNote(kRoof.camRec);  // (diagnosis: the view culled with)
    if (roofOn()) roofWiden();  // (before the object's frustum test)
    if (!roofOn() || !isMem1(obj + 0x64) || rd32(kRoof.cull + 0x1AC) != 0x1000u) {
        orig(c);
        return;
    }
    const u32 flags = rd32(obj + 0x50);
    if (!roofCandidate(obj, flags) || !modCameraDriving()) {
        orig(c);
        return;
    }
    wr32(obj + 0x50, flags & ~0x1000u);
    orig(c);
    wr32(obj + 0x50, rd32(obj + 0x50) | 0x1000u);
}
#if defined(MGSTT_REGION_PAL)
void hle_RenderView(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("RenderView"));
    if (!orig) fatal("hle_RenderView: RenderView is not hooked at its symbols.txt address");
    roofRenderView(c, orig);
}
void hle_ObjDrawList(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("ObjDrawList"));
    if (!orig) fatal("hle_ObjDrawList: ObjDrawList is not hooked at its symbols.txt address");
    roofObjDrawList(c, orig);
}
void hle_ObjSelect(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("ObjSelect"));
    if (!orig) fatal("hle_ObjSelect: ObjSelect is not hooked at its symbols.txt address");
    roofObjSelect(c, orig);
}
#else
// (the other regions' builds have no hle hooks there: the generated functions' entry flag, cpu.cpp fnEntry bit 8,
// runs the same bodies with the translated function as the original - no recompile of the game's code)
namespace hle {
u32 s_roofIdx[4] = {~0u, ~0u, ~0u, ~0u};
int s_roofFound = 0;
// the save's load (USA 0x7F313C70, Japan / Korea 0x7F313E18; buffer r3)
// refuses a save whose stamp is not the one the game took from stage.dat (its global): a language mod's stage.dat
// (PT-BR: Europe's) changes it, so a save written in one language was "corrupted" in another. A save with any of the
// three regions' stamps gets the running one's for the check (the save itself is left as it is). MGSTT_SAVE_STAMP=0: off.
const u32 kSaveLoad = gameSym("SaveLoad"), kStampGlobal = gameSym("SaveStamp");
#if defined(MGSTT_REGION_JAPAN)
constexpr u32 kSaveMain = 0x1B68;  // (the save's main block in its buffer)
#else
constexpr u32 kSaveMain = 0x1B64;
#endif
bool saveStampOn() {
    static const bool on = !(rt::envGet("MGSTT_SAVE_STAMP") && !strcmp(rt::envGet("MGSTT_SAVE_STAMP"), "0"));
    return on;
}
void saveStampFix(Ctx& c) {
    const u32 buf = c.r[3];
    if (!isMem1(buf) || !isMem1(buf + kSaveMain + 8)) return;
    if (rd8(buf + kSaveMain) != 0xAA || rd8(buf + kSaveMain + 8) != 0x55) return;
    auto rdU = [](u32 a) { return u32(rd8(a)) << 24 | u32(rd8(a + 1)) << 16 | u32(rd8(a + 2)) << 8 | rd8(a + 3); };
    const u32 st = rdU(buf + kSaveMain + 4), want = rd32(kStampGlobal);
    auto known = [](u32 v) { return v == 0x402291D9u || v == 0x401C5CC3u || v == 0x4021AA44u; };
    if (st == want || !known(st) || !known(want)) return;
    for (u32 i = 0; i < 4; i++) wr8(buf + kSaveMain + 4 + i, u8(want >> (24 - 8 * i)));
    logf("card",
         "save loaded with stamp %08X, the game's now %08X (another language's or region's): taken as this one's", st,
         want);
}
}  // namespace hle
// (called from main before the log is open: it logs nothing; the first wrapped call says how many it found)
void roofFlagsApply() {
    const bool r = roofOn();
    const u32 want[4] = {r ? kRoof.fnRenderView : 0u, r ? kRoof.fnObjDrawList : 0u, r ? kRoof.fnObjSelect : 0u,
                         saveStampOn() ? kSaveLoad : 0u};
    int found = 0;
    for (u32 i = 0; i < g_funcCount; i++)
        for (int k = 0; k < 4; k++)
            if (g_funcTable[i].addr == want[k]) {
                s_roofIdx[k] = i;
                g_fnFlags[i] |= 8;
                found++;
            }
    s_roofFound = found;
}
bool roofFlagEntry(Ctx& c, u32 index) {
    int k = 0;
    while (k < 4 && s_roofIdx[k] != index) k++;
    if (k == 4) return false;
    static bool said = false;
    if (!said) {
        said = true;
        logf("roof", "mod camera ceilings: %d of 4 entries wrapped (passes %08X %08X %08X, save load)", s_roofFound,
             kRoof.fnRenderView, kRoof.fnObjDrawList, kRoof.fnObjSelect);
    }
    const GuestFn fn = g_funcTable[index].fn;
    g_fnFlags[index] &= u8(~8u);
    struct Back {
        u32 i;
        ~Back() { g_fnFlags[i] |= 8; }
    } back{index};
    if (k == 0) roofRenderView(c, fn);
    else if (k == 1) roofObjDrawList(c, fn);
    else if (k == 2) roofObjSelect(c, fn);
    else {
        saveStampFix(c);
        fn(c);
    }
    return true;
}
#endif


namespace hle {

// The level-6 main-menu actor. The original constructor allocates 0xE4 bytes in each region.
const u32 kTitleActorLists = gameSym("ActorLists"), kMainMenuUpdate = gameSym("MainMenuUpdate"),
          kMainMenuFree = gameSym("MainMenuFree");
std::atomic<unsigned> s_titleExitObservation{0}, s_titleExitFlags{0};
// the main menu actor is there, whatever its state: the
// PT-BR labels' scale and the EXIT row hold through its animations too (they went back to the native size, EXIT gone)
std::atomic<bool> s_titleMenuUp{false};
bool s_titleMenuSeen = false;

unsigned observeTitleExit() {
    const auto valid = [](u32 p, u32 n) { return (p & 3u) == 0 && isMem1(p) && isMem1(p + n - 1); };
    u32 previous = kTitleActorLists + 6 * 0x44;
    for (u32 node = rd32(previous), n = 0; node && n < 256; node = rd32(node), ++n) {
        if (!valid(node, 0x20) || node == previous || rd32(node + 0x10) != previous) return 0;
        if (rd32(node + 4) == kMainMenuUpdate) {
            if (!valid(node, 0xE4) || rd32(node + 0x14) != kMainMenuFree || !(rd32(node + 8) & 0x80)) return 0;
            const u32 state = rd32(node + 0x44), selection = rd32(node + 0xDC);
            if (selection > 4) return 0;
            s_titleMenuSeen = true;  // only the validated root-menu actor enables the title overlay
            return 1 | (rd32(node + 0x34) ? 2u : 0u) | (state ? 4u : 0u) | (selection << 4);
        }
        previous = node;
    }
    return 0;
}

}  // namespace hle

unsigned titleExitFlags() {
    static const bool syncFixOn = !rt::envGet("MGSTT_TITLE_MENU_SYNC_FIX") || atoi(rt::envGet("MGSTT_TITLE_MENU_SYNC_FIX")) != 0;
    if (!syncFixOn) return s_titleExitFlags.load();
    unsigned flags = s_titleExitFlags.load();
    const unsigned observed = s_titleExitObservation.load();
    if (!(observed & 1u)) return 0u;
    const unsigned selected = (observed >> 4) & 15u;
    if (selected > 4u) return 0u;
    // Render against the newest game selection; pad processing can publish flags one input poll later.
    flags = (flags & ~0xF0u) | MGS_MENU_EXIT_ACTIVE | (selected << 4);
    if (selected != 4u) flags &= ~(MGS_MENU_EXIT_FOCUS | MGS_MENU_EXIT_MUTE);
    static const bool trace = rt::envGet("MGSTT_TITLE_FOCUS_TRACE") && atoi(rt::envGet("MGSTT_TITLE_FOCUS_TRACE")) != 0;
    if (trace) {
        static unsigned last = ~0u;
        if (last != (flags | (observed << 16))) {
            last = flags | (observed << 16);
            logf("title", "focus: selected=%u focus=%u mute=%u observed=%X flags=%X", selected,
                 !!(flags & MGS_MENU_EXIT_FOCUS), !!(flags & MGS_MENU_EXIT_MUTE), observed, flags);
        }
    }
    return flags;
}
bool titleMenuUp() { return s_titleMenuUp.load(); }
// the title actor is up, whatever
// its state: the main menu's labels are recognised by their textures alone (the state left 5-8 while the list came
// back from the difficulty and the labels went back to their native size for those frames)
std::atomic<bool> s_titleAlive{false};
bool titleScreenUp() { return s_titleAlive.load(); }

// The original five-row menu is supported without the additional EXIT row.
// own five rows, as on the disc (a GameCube menu has no QUIT; the game is left from our menu, Select/F1 > SAIR). Nothing
// steers the cursor to it and nothing draws it (menu.cpp drawTitleExit). MGSTT_TITLE_EXIT=1: back.
bool titleExitRowOn() {
    // (VR Missions) the sixth row is the VR Missions' (MISSIONS VR) while that mod is on: the game is left from our menu
    if (filemods::vrMissionsOn()) return false;
    // The optional EXIT row uses the same confirmation as Alt+F4 and is drawn only in the frames the game draws EXTRAS (menu.cpp drawTitleExit, the
    // flicker's cause). MGSTT_TITLE_EXIT=0: the five rows of the disc.
    static const bool on = !rt::envGet("MGSTT_TITLE_EXIT") || atoi(rt::envGet("MGSTT_TITLE_EXIT")) != 0;
    return on;
}

void titleExitPad(u16& buttons, s8& stickY) {
    if (!titleExitRowOn()) {
        s_titleExitFlags.store(0);
        return;
    }
    static MgsMenuExit state{};
    const unsigned value = s_titleExitObservation.load();
    // Native GameCube A (0x0100). Capture the actual LOAD row's selection before
    // the native actor starts its transition; expire if it never creates a card actor.
    if (cardGlassProbe() && envFlag("MGSTT_SAVE_MENU_SCENE") && (value & 1u) && ((value >> 4) & 15u) == 1 &&
        (buttons & 0x0100u) && !gfx::menuOpen()) {
        const u64 now = SDL_GetTicks();
        if (now >= s_titleLoadIntentUntil.load() && envFlag("MGSTT_CARD_GLASS_TRACE"))
            logf("card", "glass: LOAD intent selected, VI=%u", viRetraceCount());
        s_titleLoadIntentUntil.store(now + 1600);
    }
    const MgsMenuExitObs observed{int(value & 1), value >> 4, value & 4 ? 0x10u : 0u, (value >> 1) & 1};
    if (value && gfx::menuOpen()) return;
    int open = 0;
    const u64 pad = u64(buttons) | (u64(int(stickY) + 128) << 24);
    const u64 filtered = mgs_menu_exit_step(&state, &observed, pad, &open);
    buttons = u16(filtered);
    stickY = s8(int((filtered >> 24) & 0xFFu) - 128);
    s_titleExitFlags.store(mgs_menu_exit_flags(&state, &observed));
    if (open) gfx::menuRequestTitleExit();
}

// --- The PSX title screen -------------------------------------------------------------------------------------------
// With the PSX title mod on, the title screen (PRESS START) is
// covered by the PlayStation one (gfx/psx_title.cpp); the game's own runs underneath as it is. Its actor (r3):
// TitleUpdate (+0x34 initialized, +0x280 the state: 2-4 the PRESS START screen; +0x48C the state's ticks), TitleFree.
// the held title is still drawn
// but the game no longer runs its update (an actor waiting for its end): the scene's three updates TitleUpdate runs
// (above, the same calls) are run here once a retrace, from its draw. MGSTT_CARD_DIARY_ANIM=0: frozen.
void titleHeldTick(const Ctx& c, u32 obj) {
    static const bool on = !rt::envGet("MGSTT_CARD_DIARY_ANIM") || atoi(rt::envGet("MGSTT_CARD_DIARY_ANIM")) != 0;
    if (!on || !obj || s_titleEndHeld.load() != obj || !isMem1(obj + 0x490)) return;
    static u32 lastVI = ~0u;
    const u32 vi = viRetraceCount();
    if (vi == lastVI) return;
    lastVI = vi;
    const u32 title = gameSym("TitleUpdate");
    if (!title) return;
    const u32 st = rd32(obj + 0x280);
    wr32(obj + 0x280, 6);
    if (envFlag("MGSTT_SAVE_MENU_SCENE")) {
        cardGuestCall(c, title - 0x170u, {obj});
        cardGuestCall(c, title - 0x904u, {obj});
    }
    cardGuestCall(c, title - 0xE88u, {obj});
    wr32(obj + 0x280, st);
}

void titleEndCheck(Ctx& c, u32 obj) {  // (after TitleUpdate: the title ends itself, as actors do)
    if (!obj || s_titleEndHeld.load() != obj) return;
    const u32 st = s_cardList.prev;
    if (gameInTitle() && (st == 10 || (st >= 19 && st <= 21))) return;
    logf("card", "diary: the title's held end done (card state %u)", st);
    s_titleEndHeld.store(0);
    titleEndNow(c, obj);
}

// Entering the translucent LOAD, the title runs its state 7 (the fade to LOAD, the red scene) and, in the update that
// creates the card screen, one update in state 6 before 7 again: one picture of the root menu (the blue-green snakes)
// between the red ones, behind the glass, on every entry. The game's own logic keeps its state 6; only that picture is
// drawn as 7: the state goes back to 6 before the title's next update. MGSTT_CARD_ENTRY_STATE_HOLD=0: as before.
u32 s_entryStateHeld = 0;  // (the title actor drawn as state 7 over its own 6)

void hle_TitleUpdate(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("TitleUpdate"));
    if (!orig) fatal("hle_TitleUpdate: TitleUpdate is not hooked at its symbols.txt address");
    const u32 obj = c.r[3];
    if (s_entryStateHeld) {
        const u32 held = s_entryStateHeld;
        s_entryStateHeld = 0;
        if (held == obj && isMem1(obj + 0x490) && rd32(obj + 0x280) == 7) wr32(obj + 0x280, 6);
    }
    // the title itself checks the card before exposing LOAD GAME.
    // Keep the temporary card during the entire title lifetime, including its child Load actor.
    if (devSavesOn()) {
        cardDevLoadView();
        cardDevKeepView();
    } else if (!cardListShown()) {
        cardDevLeaveView();
    }
    // glass PAL experiment: title state 7 suppresses the native hue update.
    // Advance the actual native HUE2 animation once, using its own actor and timebase.
    if (cardGlassProbe() && cardTitleLoadActive() && isMem1(obj + 0x490) && rd32(obj + 0x34) &&
        rd32(obj + 0x280) == 7) {
        wr32(obj + 0x280, 6);
        if (envFlag("MGSTT_SAVE_MENU_SCENE")) {
            // These are the three scene updates called by TitleUpdate for every state
            // except 7. Reuse them on the existing title actor, not a copy or screenshot.
            const u32 title = gameSym("TitleUpdate");
            if (title) {
                cardGuestCall(c, title - 0x170u, {obj});
                cardGuestCall(c, title - 0x904u, {obj});
            }
        }
        if (const u32 title = gameSym("TitleUpdate")) cardGuestCall(c, title - 0xE88u, {obj});
        wr32(obj + 0x280, 7);
    }
    const u32 stateBefore = isMem1(obj + 0x490) ? rd32(obj + 0x280) : ~0u;
    orig(c);
    unsigned titleExit = 0;
    if (isMem1(obj) && isMem1(obj + 0x490)) {
        const u32 initialized = rd32(obj + 0x34), state = rd32(obj + 0x280);
        // while one of our menus is
        // open over the title, the game sees idle pads and its waiting screens count on to the intro: their state's
        // ticks (+0x48C) are held where they were when the menu opened. MGSTT_TITLE_HOLD=0: not held.
        {
            static const bool hold = !rt::envGet("MGSTT_TITLE_HOLD") || strcmp(rt::envGet("MGSTT_TITLE_HOLD"), "0") != 0;
            static u32 heldState = ~0u, heldTicks = 0;
            static u64 holds = 0;
            const bool waiting = state == 2 || state == 3 || (state >= 5 && state <= 8);
            // the game's own menu (states 5-8, past PRESS START) holds its ticks always, not only under ours
            static const bool menuHold =
                !rt::envGet("MGSTT_TITLE_MENU_HOLD") || strcmp(rt::envGet("MGSTT_TITLE_MENU_HOLD"), "0") != 0;
            const bool gameMenu = menuHold && state >= 5 && state <= 8;
            if (hold && initialized && waiting && (gameMenu || gfx::menuOpen() || gfx::bootRemakePlaying())) {
                if (heldState != state) {
                    heldState = state;
                    heldTicks = rd32(obj + 0x48C);
                    logf("title",
                         "a menu of ours is open on the title (state %u): its ticks held at %u (no intro meanwhile)",
                         state, heldTicks);
                } else if (rd32(obj + 0x48C) > heldTicks) {
                    wr32(obj + 0x48C, heldTicks);
                    holds++;
                }
            } else if (heldState != ~0u) {
                logf("title", "title ticks free again (held %llu times)", (unsigned long long)holds);
                heldState = ~0u;
                holds = 0;
            }
        }
        gfx::psxTitleUpdate(obj, initialized, state, rd32(obj + 0x48C));
        s_titleMenuSeen = false;
        if (initialized && state >= 5 && state <= 8) titleExit = observeTitleExit();
        s_titleMenuUp.store(initialized && state >= 5 && state <= 8 && s_titleMenuSeen);
        s_titleAlive.store(initialized != 0);
    }
    s_titleExitObservation.store(titleExit);
    static const bool entryHold =
        !rt::envGet("MGSTT_CARD_ENTRY_STATE_HOLD") || atoi(rt::envGet("MGSTT_CARD_ENTRY_STATE_HOLD")) != 0;
    if (entryHold && stateBefore == 7 && cardGlassProbe() && isMem1(obj + 0x490) && rd32(obj + 0x34) &&
        rd32(obj + 0x280) == 6 && cardTitleLoadActive()) {
        wr32(obj + 0x280, 7);
        s_entryStateHeld = obj;
        if (envFlag("MGSTT_CARD_GLASS_TRACE"))
            logf("card", "entry: the title's one update in state 6 drawn as 7 (VI=%u)", viRetraceCount());
    }
    titleEndCheck(c, obj);  // (last, the actor may be gone after it)
}

// (diagnosis) with MGSTT_CARD_TEN_KEEP=1 MGSTT_CARD_TEN_POISON=1: who writes into the copies after the teardown
void tenPoisonCheck(const char* when) {
    if (!s_tenPoisonBlock) return;
    unsigned n = 0;
    for (u32 p = 0; p < s_tenPoisonSize; p += 4) {
        const u32 w = rd32(s_tenPoisonBlock + p);
        if (w != (0xDEAD0000u | (p & 0xFFFC)) && n++ < 16)
            logf("card", "ten a page poison (%s): +%04X = %08X", when, p, w);
    }
    logf("card", "ten a page poison (%s): %u word(s) written after the teardown", when, n);
}
void hle_TitleFree(Ctx& c) {
    if (s_titleEndHeld.load() == c.r[3]) s_titleEndHeld.store(0);
    static const GuestFn orig = lookupOrig(gameSym("TitleFree"));
    if (!orig) fatal("hle_TitleFree: TitleFree is not hooked at its symbols.txt address");
    if (envFlag("MGSTT_TITLE_FREE_TRACE"))  // (test: who ends the title, the diary's way in)
        logf("title", "TitleFree actor %08X lr %08X state %u; %s", c.r[3], u32(c.lr),
             isMem1(c.r[3] + 0x490) ? rd32(c.r[3] + 0x280) : 0, guestBacktrace().c_str());
    s_titleLoadIntentUntil.store(0);
    gfx::psxTitleFreed(c.r[3]);
    s_titleExitObservation.store(0);
    s_titleExitFlags.store(0);
    s_titleMenuUp.store(false);
    s_titleAlive.store(false);
    tenPoisonCheck("before TitleFree");
    orig(c);
    tenPoisonCheck("after TitleFree");
}

// --- The PSX Game Over --------------------------------------------------------------------------------
// With the PSX Game Over mod on, the Game Over screen is
// covered by the PlayStation one (gfx/psx_gameover.cpp); the game's own runs underneath as it is. Its actor:
// GameOverUpdate (r3; +0x3A2BC the state, 2 once a choice is confirmed; +0x34 the choice, 0 CONTINUE / 1 EXIT),
// GameOverFree (r3, when it ends).
void hle_GameOverUpdate(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("GameOverUpdate"));
    if (!orig) fatal("hle_GameOverUpdate: GameOverUpdate is not hooked at its symbols.txt address");
    const u32 obj = c.r[3];
    orig(c);
    if (isMem1(obj) && isMem1(obj + 0x3A2C0)) gfx::psxGameOverUpdate(obj, rd32(obj + 0x3A2BC), rd32(obj + 0x34));
}

void hle_GameOverFree(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("GameOverFree"));
    if (!orig) fatal("hle_GameOverFree: GameOverFree is not hooked at its symbols.txt address");
    gfx::psxGameOverFreed(c.r[3]);
    orig(c);
}

// --- Radar in alert mode -----------------------------------------------------------------------------
// During an alert, evasion or caution the radar shows the alert instead of the map. Dolphin's "keep
// radar in alert mode" code writes `li r0,0` over the alert start's `li r0,1` (7F171820), and this port's
// first version put the phase (the record + 0x13E) back to 0 every retrace: either way the game started
// a new alert every frame (the alert code, the music, the alert count 60 a second) and the enemies, who
// read the phase in some 300 places, never went through a real alert. That left the Communication Tower
// B elevator's ambush unfinished (the ride never ended). Now the phase is
// left alone and only the radar sees sneaking: RadarUpdate (7F2ED5A8, its object's act function) is the
// radar's only reader of the phase (its mode getter 7F2EBC94 and 7F2ED0DC); the phase is 0 while it runs
// and back to what it was after. The jammed radar (game flags 16 / 128: mode 4) stays jammed.
void hle_RadarUpdate(Ctx& c) {
    static const GuestFn orig = lookupOrig(gameSym("RadarUpdate"));
    if (!orig) fatal("hle_RadarUpdate: RadarUpdate is not hooked at its symbols.txt address");
    const u32 rec = settings::get().radarAlert && s_inPlay ? statusRecord() : 0;
    const s16 phase = rec ? rd16s(rec + kAlertPhase) : 0;
    static s16 s_told = 0;
    if (phase < 1 || phase > 3) {
        if (rec) s_told = 0;
        orig(c);
        return;
    }
    if (phase != s_told) {
        s_told = phase;
        logf("cheat", "radar in alert mode: the radar shows the map (the game's phase: %s)",
             phase == 1   ? "alert"
             : phase == 2 ? "evasion"
                          : "caution");
    }
    wr16(rec + kAlertPhase, 0);
    orig(c);
    if (rd16s(rec + kAlertPhase) == 0) wr16(rec + kAlertPhase, u16(phase));
}

}  // namespace rt
