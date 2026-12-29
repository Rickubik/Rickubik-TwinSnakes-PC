// The game's case in 3D: GAME > the case's PREVIEW. It draws with the menu's
// theme, fonts and drawText (menu_internal.h). The case: one model per
// box (bin/caixa/<box>/caixa.bin + tex_<n>.png, generated); the box follows the
// language (PT-BR: the PAL UK box when it is there, else the American one; Korean: the Japanese one).
// Drawn with ImGui's own textured triangles: the model is turned and projected here and its triangles sorted back to
// front (3.5 K of them, large faces cut finer so the pictures do not bend), so it is the same under DX12 and Vulkan
// and needs no pipeline of its own. Controls: left stick / mouse drag / arrows turn it, triggers / wheel / + - zoom,
// A / Enter / click OPEN opens and closes the lid, X the disc tray, Y turns it over, B / Esc back.
// (later) the web case collection replaces it where it can run (case_web.cpp, at menu.cpp's end):
// this one stays for no Edge / no Data\caixa3d, and as MGSTT_CASE_WEB=0.
#include "menu_internal.h"
#include "art_pack.h"

namespace rt::gfx {
namespace menu_impl {

namespace caseview {

struct Node {
    int parent = -1, mesh = -1;
    float t[3] = {}, r[4] = {0, 0, 0, 1}, s[3] = {1, 1, 1};
};
struct Vtx {
    float p[3], n[3], uv[2];
};
struct Prim {
    int mat = -1;
    std::vector<Vtx> v;
    std::vector<u32> idx;
};
struct Mat {
    float col[4] = {1, 1, 1, 1};
    int tex = -1;
    bool twoSided = false;
};
struct Anim {
    std::string name;
    int node = -1;
    float q0[4] = {}, q1[4] = {}, secs = 1.f;
};
struct Model {
    std::string box;  // the folder (usa, fr, de, it, es, jp, uk)
    std::vector<Node> nodes;
    std::vector<std::vector<Prim>> meshes;
    std::vector<Mat> mats;
    std::vector<Anim> anims;
    std::vector<ImTextureID> tex;
    float centre[3] = {}, radius = 0.1f;
    bool ok = false;
};

Model s_model;
bool s_caseShown = false;
float s_yaw = -0.45f, s_pitch = 0.18f, s_zoom = 1.f;      // the view (radians, 1 = the whole case)
float s_yawTo = -0.45f, s_pitchTo = 0.18f, s_zoomTo = 1.f;  // where it eases to
float s_lid = 0.f, s_lidTo = 0.f, s_tray = 0.f, s_trayTo = 0.f;
u64 s_lastTick = 0;
bool s_mouseDrag = false;
ImVec2 s_mouseAt{};
u32 s_padWas = 0;
u64 s_openedTick = 0;  // (MGSTT_CASE_AT's demo: its clock)

// the box for the language (PT-BR the PAL UK box, Korean the Japanese one)
std::string boxFor(const std::string& lang) {
    const std::filesystem::path dir = artDir("caixa");  // (next to the program, or the optional art in Data/arte)
    if (dir.empty()) return {};
    auto have = [&](const char* b) { return std::filesystem::exists(dir / b / "caixa.bin"); };
    const char* want = lang == "fr"                   ? "fr"
                       : lang == "de"                 ? "de"
                       : lang == "it"                 ? "it"
                       : lang == "es"                 ? "es"
                       : lang == "ja" || lang == "ko" ? "jp"
                       : lang == "pt-br"              ? "uk"
                                                      : "usa";
    if (have(want)) return want;
    if (!strcmp(want, "uk") && have("usa")) return "usa";  // (no UK box yet: the English one)
    return have("usa") ? "usa" : std::string();
}

template <typename T>
bool rd(const std::vector<unsigned char>& b, size_t& at, T& out) {
    if (at + sizeof(T) > b.size()) return false;
    memcpy(&out, b.data() + at, sizeof(T));
    at += sizeof(T);
    return true;
}

// large faces cut finer: ImGui's triangles take their pictures without perspective (a cover in one piece would bend)
// R3.3's shell is long thin triangles (edges of 18 cm): 6 passes left them ~2 cm long, their
// middles off the face, and the black plastic came over the cover in splinters. Now cut until no edge is past `most`
// (a roof of 60 thousand triangles a piece). MGSTT_CASE_REFINE_PASSES=6: the old cut.
void refine(Prim& p, float most) {
    static const int passes = rt::envGet("MGSTT_CASE_REFINE_PASSES") && atoi(rt::envGet("MGSTT_CASE_REFINE_PASSES")) > 0
                                  ? atoi(rt::envGet("MGSTT_CASE_REFINE_PASSES"))
                                  : 24;
    for (int pass = 0; pass < passes && p.idx.size() < 3 * 60000; pass++) {
        std::vector<u32> out;
        bool cut = false;
        for (size_t i = 0; i + 2 < p.idx.size(); i += 3) {
            const u32 a = p.idx[i], b = p.idx[i + 1], c = p.idx[i + 2];
            auto len = [&](u32 x, u32 y) {
                float d = 0.f;
                for (int k = 0; k < 3; k++) d += (p.v[x].p[k] - p.v[y].p[k]) * (p.v[x].p[k] - p.v[y].p[k]);
                return std::sqrt(d);
            };
            const float ab = len(a, b), bc = len(b, c), ca = len(c, a);
            const float m = std::max({ab, bc, ca});
            if (m <= most) {
                out.insert(out.end(), {a, b, c});
                continue;
            }
            cut = true;
            u32 x = a, y = b, z = c;  // the longest edge x-y, cut in its middle
            if (bc == m) x = b, y = c, z = a;
            else if (ca == m) x = c, y = a, z = b;
            Vtx mid;
            for (int k = 0; k < 3; k++)
                mid.p[k] = (p.v[x].p[k] + p.v[y].p[k]) * 0.5f, mid.n[k] = (p.v[x].n[k] + p.v[y].n[k]) * 0.5f;
            for (int k = 0; k < 2; k++) mid.uv[k] = (p.v[x].uv[k] + p.v[y].uv[k]) * 0.5f;
            const u32 n = u32(p.v.size());
            p.v.push_back(mid);
            out.insert(out.end(), {x, n, z, n, y, z});
        }
        p.idx.swap(out);
        if (!cut) break;
    }
}

bool load(const std::string& box) {
    s_model = Model{};
    const std::filesystem::path dir = artDir("caixa") / u8path(box);
    std::vector<unsigned char> b;
    if (FILE* f = fopen((dir / "caixa.bin").string().c_str(), "rb")) {
        fseek(f, 0, SEEK_END);
        const long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (n > 0) {
            b.resize(size_t(n));
            if (fread(b.data(), 1, b.size(), f) != b.size()) b.clear();
        }
        fclose(f);
    }
    size_t at = 8;
    u32 count = 0;
    if (b.size() < 8 || memcmp(b.data(), "MGCX", 4)) return false;
    Model& m = s_model;
    m.box = box;
    if (!rd(b, at, count) || count > 256) return false;
    m.nodes.resize(count);
    for (Node& n : m.nodes) {
        if (!rd(b, at, n.parent) || !rd(b, at, n.t) || !rd(b, at, n.r) || !rd(b, at, n.s) || !rd(b, at, n.mesh))
            return false;
    }
    if (!rd(b, at, count) || count > 256) return false;
    m.meshes.resize(count);
    for (auto& mesh : m.meshes) {
        u32 prims = 0;
        if (!rd(b, at, prims) || prims > 64) return false;
        mesh.resize(prims);
        for (Prim& p : mesh) {
            u32 nv = 0, ni = 0;
            if (!rd(b, at, p.mat) || !rd(b, at, nv) || !rd(b, at, ni) || nv > 200000 || ni > 600000) return false;
            if (at + size_t(nv) * sizeof(Vtx) + size_t(ni) * 4 > b.size()) return false;
            p.v.resize(nv);
            memcpy(p.v.data(), b.data() + at, size_t(nv) * sizeof(Vtx));
            at += size_t(nv) * sizeof(Vtx);
            p.idx.resize(ni);
            memcpy(p.idx.data(), b.data() + at, size_t(ni) * 4);
            at += size_t(ni) * 4;
        }
    }
    if (!rd(b, at, count) || count > 256) return false;
    m.mats.resize(count);
    for (Mat& mt : m.mats) {
        u32 two = 0;
        if (!rd(b, at, mt.col) || !rd(b, at, mt.tex) || !rd(b, at, two)) return false;
        mt.twoSided = two != 0;
    }
    if (!rd(b, at, count) || count > 16) return false;
    m.anims.resize(count);
    for (Anim& a : m.anims) {
        char name[17] = {};
        if (at + 16 > b.size()) return false;
        memcpy(name, b.data() + at, 16);
        at += 16;
        a.name = name;
        if (!rd(b, at, a.node) || !rd(b, at, a.q0) || !rd(b, at, a.q1) || !rd(b, at, a.secs)) return false;
    }
    if (!rd(b, at, count) || count > 32) return false;
    for (u32 i = 0; i < count; i++) {
        char name[33] = {};
        if (at + 32 > b.size()) return false;
        memcpy(name, b.data() + at, 32);
        at += 32;
        std::vector<unsigned char> rgba;
        int w = 0, h = 0;
        m.tex.push_back(readPng(dir / name, rgba, w, h) ? aurora_imgui_add_texture(u32(w), u32(h), rgba.data())
                                                        : ImTextureID{});
    }
    // every face cut to ~1/30 of the case: the pictures do not bend, and the triangles sorted back to front are small
    // enough that the black plastic behind the cover is never drawn over it
    for (auto& mesh : m.meshes)
        for (Prim& p : mesh) refine(p, 0.007f);
    size_t tris = 0;
    for (const auto& mesh : m.meshes)
        for (const Prim& p : mesh) tris += p.idx.size() / 3;
    m.ok = true;
    logf("menu", "case viewer: box %s loaded (%zu nodes, %zu pictures, %zu triangles cut)", box.c_str(), m.nodes.size(),
         m.tex.size(), tris);
    return true;
}

// --- small math (column vectors, row-major 3x4) ---
Xf mul(const Xf& a, const Xf& b) {
    Xf r;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            r.m[i * 4 + j] = a.m[i * 4] * b.m[j] + a.m[i * 4 + 1] * b.m[4 + j] + a.m[i * 4 + 2] * b.m[8 + j] +
                             (j == 3 ? a.m[i * 4 + 3] : 0.f);
    return r;
}
Xf trs(const float t[3], const float q[4], const float s[3]) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    Xf r;
    const float R[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
                        2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                        2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y)};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) r.m[i * 4 + j] = R[i * 3 + j] * s[j];
        r.m[i * 4 + 3] = t[i];
    }
    return r;
}
void slerp(const float a[4], const float b[4], float t, float out[4]) {
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    float bb[4] = {b[0], b[1], b[2], b[3]};
    if (d < 0.f) {
        d = -d;
        for (float& v : bb) v = -v;
    }
    float ka = 1.f - t, kb = t;
    if (d < 0.9995f) {
        const float th = std::acos(std::clamp(d, -1.f, 1.f)), sn = std::sin(th);
        ka = std::sin((1.f - t) * th) / sn;
        kb = std::sin(t * th) / sn;
    }
    float l = 0.f;
    for (int i = 0; i < 4; i++) out[i] = a[i] * ka + bb[i] * kb, l += out[i] * out[i];
    l = std::sqrt(l);
    for (int i = 0; i < 4; i++) out[i] /= l;
}
float ease(float t) { return t * t * (3.f - 2.f * t); }
// (a double hinge) the spine turns with the lid, as in his viewer (both to -90 degrees
// together); the R1 case has only OPEN_LID
bool lidAnim(const Anim& a) { return a.name == "OPEN_LID" || a.name == "OPEN_SPINE"; }

std::vector<Xf> world(float lid, float tray) {
    const Model& m = s_model;
    std::vector<Xf> w(m.nodes.size());
    std::vector<int> done(m.nodes.size(), 0);
    for (size_t pass = 0; pass < m.nodes.size(); pass++)
        for (size_t i = 0; i < m.nodes.size(); i++) {
            if (done[i]) continue;
            const Node& n = m.nodes[i];
            if (n.parent >= 0 && !done[size_t(n.parent)]) continue;
            float q[4] = {n.r[0], n.r[1], n.r[2], n.r[3]};
            for (const Anim& a : m.anims)
                if (a.node == int(i)) slerp(a.q0, a.q1, ease(lidAnim(a) ? lid : tray), q);
            const Xf local = trs(n.t, q, n.s);
            w[i] = n.parent >= 0 ? mul(w[size_t(n.parent)], local) : local;
            done[i] = 1;
        }
    return w;
}

void measure() {  // the closed case's middle and size (the view turns around it)
    const auto w = world(0.f, 0.f);
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (size_t i = 0; i < s_model.nodes.size(); i++) {
        const int mi = s_model.nodes[i].mesh;
        if (mi < 0 || mi >= int(s_model.meshes.size())) continue;
        for (const Prim& p : s_model.meshes[size_t(mi)])
            for (const Vtx& v : p.v)
                for (int k = 0; k < 3; k++) {
                    const float x = w[i].m[k * 4] * v.p[0] + w[i].m[k * 4 + 1] * v.p[1] + w[i].m[k * 4 + 2] * v.p[2] +
                                    w[i].m[k * 4 + 3];
                    lo[k] = std::min(lo[k], x), hi[k] = std::max(hi[k], x);
                }
    }
    float r = 0.f;
    for (int k = 0; k < 3; k++) s_model.centre[k] = (lo[k] + hi[k]) * 0.5f, r += (hi[k] - lo[k]) * (hi[k] - lo[k]);
    s_model.radius = std::max(0.02f, std::sqrt(r) * 0.5f);
}

}  // namespace caseview

void caseViewerOpen() {
    using namespace caseview;
    if (caseWebOpen()) return;  // (the collection)
    const std::string box = boxFor(settings::languageNow());
    if (box.empty()) {
        logf("menu", "case viewer: no case in bin/caixa");
        return;
    }
    if (!s_model.ok || s_model.box != box) {
        if (!load(box)) {
            logf("menu", "case viewer: bin/caixa/%s could not be read", box.c_str());
            return;
        }
        measure();
    }
    s_caseShown = true;
    s_yaw = s_yawTo = -0.45f, s_pitch = s_pitchTo = 0.18f, s_zoom = s_zoomTo = 1.f;
    s_lid = s_lidTo = s_tray = s_trayTo = 0.f;
    s_lastTick = 0;
    s_padWas = ~0u;  // (the A that opened it is not a press here)
    s_openedTick = SDL_GetTicks();
    logf("menu", "case viewer opened (box %s)", box.c_str());
}
bool caseViewerActive() { return caseview::s_caseShown || caseWebActive(); }

namespace caseview {
bool caseWebTick(const ImVec2& D) {
    if (caseWebActive()) {  // (the collection's own window is over the game: a veil under it while it comes and goes)
        // (the page's colour faded in / out over the menu, a spinner while it loads - no black cut)
        float spin = 0.f;
        const float veil = caseWebVeil(&spin);
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        if (veil > 0.f) dl->AddRectFilled(ImVec2(0, 0), D, IM_COL32(11, 12, 14, int(255.f * veil)));
        if (spin > 0.f) {
            const float t = float(double(SDL_GetTicks()) / 1000.0), R = D.y * 0.03f, th = std::max(2.f, D.y * 0.004f);
            const ImVec2 c(D.x * 0.5f, D.y * 0.5f);
            dl->AddCircle(c, R, IM_COL32(70, 255, 192, int(40.f * spin * veil)), 48, th);
            dl->PathArcTo(c, R, t * 5.2f, t * 5.2f + 1.9f, 32);
            dl->PathStroke(IM_COL32(70, 255, 192, int(210.f * spin * veil)), 0, th);
        }
        caseWebFrame();
        return true;
    }
    return false;
}

void turnByStick(u32& pad, float& lx, float& ly, float& rx, float& ry, float& lt, float& rt) {
    if (input::JoystickAccess joy; joy) {
        int n = 0;
        if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) {
            for (int i = 0; i < n; i++) {
                SDL_Gamepad* g = SDL_GetGamepadFromID(ids[i]);
                if (!g) continue;
                for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT && b < 32; b++)
                    if (SDL_GetGamepadButton(g, SDL_GamepadButton(b))) pad |= 1u << b;
                auto ax = [g](SDL_GamepadAxis a) {
                    const float v = float(SDL_GetGamepadAxis(g, a)) / 32767.f;
                    return std::abs(v) < 0.18f ? 0.f : v;
                };
                lx += ax(SDL_GAMEPAD_AXIS_LEFTX), ly += ax(SDL_GAMEPAD_AXIS_LEFTY);
                rx += ax(SDL_GAMEPAD_AXIS_RIGHTX), ry += ax(SDL_GAMEPAD_AXIS_RIGHTY);
                lt += std::max(0.f, ax(SDL_GAMEPAD_AXIS_LEFT_TRIGGER)),
                    rt += std::max(0.f, ax(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
            }
            SDL_free(ids);
        }
    }
}

void caseDemo(u64 now, float dt, bool& doLid, bool& doTray, bool& doTurn, bool& doBack) {
    if (static const bool demo = rt::envGet("MGSTT_CASE_AT") != nullptr; demo) {  // (test: the viewer plays by itself)
        static int stepDone = 0;
        const float at = float(now - s_openedTick) / 1000.f;
        const struct {
            float t;
            int what;
        } script[] = {{2.f, 1}, {5.f, 2}, {9.f, 2}, {11.f, 1}, {13.f, 3}, {15.f, 4}, {19.f, 5}, {22.f, 6}};
        for (const auto& sc : script)
            if (at >= sc.t && stepDone < int(&sc - script) + 1) {
                stepDone = int(&sc - script) + 1;
                if (sc.what == 1) doLid = true;
                if (sc.what == 2) doTray = true;
                if (sc.what == 3) doTurn = true;
                if (sc.what == 4) s_zoomTo = 1.7f;
                if (sc.what == 5) s_zoomTo = 1.f;
                if (sc.what == 6) doBack = true;
                logf("menu", "case viewer demo: step %d at %.1f s", sc.what, at);
            }
        if (at < 2.f) s_yawTo += dt * 0.6f;
    }
}

void drawCaseModel(const ImGuiIO& io, float ui, ImDrawList* dl, const ImVec2& v0, const ImVec2& v1, float vw,
                   float vh) {
    if (s_model.ok && vw > 10.f && vh > 10.f) {
        const auto w = world(s_lid, s_tray);
        const float fov =
            0.32f;  // (half the vertical angle's tangent: ~35 degrees - little perspective, the pictures stay flat)
        const float dist = s_model.radius / fov * 1.15f / s_zoom;
        const float cy = std::cos(s_yaw), sy = std::sin(s_yaw), cp = std::cos(s_pitch), sp = std::sin(s_pitch);
        const float f = (vh * 0.5f) / fov;
        const ImVec2 mid(v0.x + vw * 0.5f, v0.y + vh * 0.5f);
        const float L[3] = {-0.35f, 0.55f, 0.76f};  // the light: from the viewer, above, a little to the left
        struct Tri {
            ImVec2 p[3];
            ImVec2 uv[3];
            ImU32 col[3];
            float z;
            ImTextureID tex;
        };
        static std::vector<Tri> tris;
        tris.clear();
        const ImTextureID white = io.Fonts->TexID;
        const ImVec2 whiteUv = ImGui::GetFontTexUvWhitePixel();
        for (size_t i = 0; i < s_model.nodes.size(); i++) {
            const int mi = s_model.nodes[i].mesh;
            if (mi < 0 || mi >= int(s_model.meshes.size())) continue;
            const Xf& X = w[i];
            for (const Prim& p : s_model.meshes[size_t(mi)]) {
                const Mat mt = p.mat >= 0 && p.mat < int(s_model.mats.size()) ? s_model.mats[size_t(p.mat)] : Mat{};
                const bool textured = mt.tex >= 0 && mt.tex < int(s_model.tex.size()) && s_model.tex[size_t(mt.tex)];
                for (size_t t = 0; t + 2 < p.idx.size(); t += 3) {
                    Tri tri;
                    float zs = 0.f;
                    bool behind = false;
                    float nview[3] = {};
                    for (int c = 0; c < 3; c++) {
                        const Vtx& v = p.v[p.idx[t + c]];
                        float q[3], nn[3];
                        for (int r = 0; r < 3; r++) {
                            q[r] = X.m[r * 4] * v.p[0] + X.m[r * 4 + 1] * v.p[1] + X.m[r * 4 + 2] * v.p[2] +
                                   X.m[r * 4 + 3] - s_model.centre[r];
                            nn[r] = X.m[r * 4] * v.n[0] + X.m[r * 4 + 1] * v.n[1] + X.m[r * 4 + 2] * v.n[2];
                        }
                        // the view: yaw about Y, then pitch about X, then back along Z
                        const float x1 = cy * q[0] + sy * q[2], z1 = -sy * q[0] + cy * q[2];
                        const float y2 = cp * q[1] - sp * z1, z2 = sp * q[1] + cp * z1;
                        const float nx1 = cy * nn[0] + sy * nn[2], nz1 = -sy * nn[0] + cy * nn[2];
                        const float ny2 = cp * nn[1] - sp * nz1, nz2 = sp * nn[1] + cp * nz1;
                        const float depth = dist - z2;
                        if (depth < 0.01f) behind = true;
                        tri.p[c] = ImVec2(mid.x + x1 * f / depth, mid.y - y2 * f / depth);
                        zs += depth;
                        const float nl = std::sqrt(nx1 * nx1 + ny2 * ny2 + nz2 * nz2) + 1e-6f;
                        nview[0] += nx1 / nl, nview[1] += ny2 / nl, nview[2] += nz2 / nl;
                        tri.uv[c] = textured ? ImVec2(v.uv[0], v.uv[1]) : whiteUv;
                        float lit = 0.42f + 0.58f * std::max(0.f, (nx1 * L[0] + ny2 * L[1] + nz2 * L[2]) / nl);
                        if (mt.twoSided)
                            lit = std::max(lit,
                                           0.42f + 0.58f * std::max(0.f, -(nx1 * L[0] + ny2 * L[1] + nz2 * L[2]) / nl));
                        // the black plastic would vanish against the dark panel: a little lifted
                        float rgb[3];
                        for (int k3 = 0; k3 < 3; k3++)
                            rgb[k3] = textured ? mt.col[k3] : std::max(mt.col[k3], 0.045f) * 1.6f;
                        tri.col[c] = IM_COL32(int(std::clamp(rgb[0] * lit, 0.f, 1.f) * 255.f),
                                              int(std::clamp(rgb[1] * lit, 0.f, 1.f) * 255.f),
                                              int(std::clamp(rgb[2] * lit, 0.f, 1.f) * 255.f),
                                              int(std::clamp(mt.col[3], 0.f, 1.f) * 255.f));
                    }
                    if (behind) continue;
                    // faces turned away: left out (one-sided materials)
                    const float area = (tri.p[1].x - tri.p[0].x) * (tri.p[2].y - tri.p[0].y) -
                                       (tri.p[1].y - tri.p[0].y) * (tri.p[2].x - tri.p[0].x);
                    if (!mt.twoSided && area > 0.f) continue;
                    tri.z =
                        zs -
                        (textured
                             ? 0.03f
                             : 0.f);  // (3 depths summed: ~1 cm)  // (the pictures lie on the plastic: they win a tie)
                    tri.tex = textured ? s_model.tex[size_t(mt.tex)] : white;
                    tris.push_back(tri);
                }
            }
        }
        std::sort(tris.begin(), tris.end(), [](const Tri& a, const Tri& b) { return a.z > b.z; });
        // no cut at 20 thousand any more: the "farthest" left out were the front face's own far
        // half when the case turns (the box showed a ragged hole). ImGui 1.91 + the WGPU/SDL renderers honour VtxOffset
        // (RendererHasVtxOffset): PrimReserve opens a new vertex window past 64K by itself. Only a safety roof stays.
        // MGSTT_CASE_TRI_CAP=20000: the old cut.
        static const size_t kMostTris = [] {
            const char* e = rt::envGet("MGSTT_CASE_TRI_CAP");
            return e && atoi(e) > 0 ? size_t(atoi(e)) : size_t(600000);
        }();
        const size_t skip = tris.size() > kMostTris ? tris.size() - kMostTris : 0;
        static size_t s_trisLogged = 0;
        if (tris.size() > s_trisLogged + s_trisLogged / 4) {
            s_trisLogged = tris.size();
            logf("menu", "case viewer: %zu triangles drawn (%zu left out, roof %zu)", tris.size() - skip, skip,
                 kMostTris);
        }
        dl->PushClipRect(v0, v1, true);
        ImTextureID cur = white;
        dl->PushTextureID(cur);
        for (size_t ti = skip; ti < tris.size(); ti++) {
            const Tri& t = tris[ti];
            if (t.tex != cur) {
                dl->PopTextureID();
                dl->PushTextureID(cur = t.tex);
            }
            // each triangle grown 0.6 pixel from its middle: the cut faces' seams (T junctions) are not seen through
            const ImVec2 g((t.p[0].x + t.p[1].x + t.p[2].x) / 3.f, (t.p[0].y + t.p[1].y + t.p[2].y) / 3.f);
            dl->PrimReserve(3, 3);
            for (int c = 0; c < 3; c++) {
                const float dx = t.p[c].x - g.x, dy = t.p[c].y - g.y, l = std::sqrt(dx * dx + dy * dy);
                const float k = l > 0.01f ? (l + 0.6f) / l : 1.f;
                dl->PrimVtx(ImVec2(g.x + dx * k, g.y + dy * k), t.uv[c], t.col[c]);
            }
        }
        dl->PopTextureID();
        dl->PopClipRect();
    } else {
        drawText(dl, s_font, 28.f * ui, ImVec2(v0.x + 20.f * ui, v0.y + 20.f * ui), kAlert,
                 "The case could not be read.", 1.f);
    }
}
}  // namespace caseview

// the viewer, over everything (menuDraw calls it while it is open, instead of the menu)
void caseViewerDraw() {
    using namespace caseview;
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 D = io.DisplaySize;
    if (caseWebTick(D)) return;
    const float ui = std::clamp(D.y / 1080.f, 0.6f, 3.f);
    const u64 now = SDL_GetTicks();
    const float dt = s_lastTick ? std::min(0.1f, float(now - s_lastTick) / 1000.f) : 0.f;
    s_lastTick = now;

    // --- input: the controllers, the keyboard, the mouse ---
    u32 pad = 0;
    float lx = 0.f, ly = 0.f, rx = 0.f, ry = 0.f, lt = 0.f, rt = 0.f;
    turnByStick(pad, lx, ly, rx, ry, lt, rt);
    if (s_padWas == ~0u) s_padWas = pad;
    const u32 pressed = pad & ~s_padWas;
    s_padWas = pad;
    auto key = [](ImGuiKey k) { return ImGui::IsKeyPressed(k, false); };
    auto held = [](ImGuiKey k) { return ImGui::IsKeyDown(k); };
    bool doLid = (pressed & (1u << SDL_GAMEPAD_BUTTON_SOUTH)) || key(ImGuiKey_Enter) || key(ImGuiKey_Space);
    bool doTray = (pressed & (1u << SDL_GAMEPAD_BUTTON_WEST)) || key(ImGuiKey_D);
    bool doTurn = (pressed & (1u << SDL_GAMEPAD_BUTTON_NORTH)) || key(ImGuiKey_T);
    bool doBack = (pressed & ((1u << SDL_GAMEPAD_BUTTON_EAST) | (1u << SDL_GAMEPAD_BUTTON_BACK))) ||
                  key(ImGuiKey_Escape) || key(ImGuiKey_Backspace);
    const float turn = 2.4f * dt;
    s_yawTo +=
        (lx + rx) * turn + ((held(ImGuiKey_RightArrow) ? 1.f : 0.f) - (held(ImGuiKey_LeftArrow) ? 1.f : 0.f)) * turn;
    s_pitchTo +=
        (ly + ry) * turn + ((held(ImGuiKey_DownArrow) ? 1.f : 0.f) - (held(ImGuiKey_UpArrow) ? 1.f : 0.f)) * turn;
    s_zoomTo *= std::pow(2.f, (rt - lt) * dt * 1.6f);
    if (held(ImGuiKey_Equal) || held(ImGuiKey_KeypadAdd) || (pad & (1u << SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)))
        s_zoomTo *= std::pow(2.f, dt * 1.6f);
    if (held(ImGuiKey_Minus) || held(ImGuiKey_KeypadSubtract) || (pad & (1u << SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)))
        s_zoomTo /= std::pow(2.f, dt * 1.6f);
    if (io.MouseWheel != 0.f) s_zoomTo *= std::pow(1.15f, io.MouseWheel);

    // --- the screen: a full panel in our menu's colours, the title, the case, the buttons under it ---
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilledMultiColor(ImVec2(0, 0), D, IM_COL32(2, 14, 18, 255), IM_COL32(2, 14, 18, 255),
                                IM_COL32(1, 6, 9, 255), IM_COL32(1, 6, 9, 255));
    const float m = 0.035f * D.y;
    dl->AddRect(ImVec2(m, m), ImVec2(D.x - m, D.y - m), kLine, 0.f, 0, 1.5f * ui);
    dl->AddLine(ImVec2(m, m), ImVec2(D.x - m, m), kHolo, 2.f * ui);
    const char* title = "THE GAME CASE";
    const float tpx = 40.f * ui;
    drawText(dl, s_fontBig ? s_fontBig : s_font, tpx,
             ImVec2((D.x - textWidth(s_fontBig, tpx, title, 3.f * ui)) * 0.5f, m + 18.f * ui), kGold, title, 3.f * ui);
    // the buttons: what each does, with this controller's / the keyboard's names; a click does it too
    struct Btn {
        const char* pad;
        const char* keys;
        const char* what;
        bool* act;
    };
    const char* lidWhat = s_lidTo > 0.5f ? "CLOSE" : "OPEN";
    const char* trayWhat = s_trayTo > 0.5f ? "TRAY BACK" : "THE DISCS";
    Btn btns[] = {{padName("A", "CROSS"), "ENTER", lidWhat, &doLid},
                  {padName("X", "SQUARE"), "D", trayWhat, &doTray},
                  {padName("Y", "TRIANGLE"), "T", "TURN OVER", &doTurn},
                  {padName("LT / RT", "L2 / R2"), "WHEEL", "ZOOM", nullptr},
                  {padName("B", "CIRCLE"), "ESC", "BACK", &doBack}};
    const bool kb = !SDL_HasGamepad() || input::kbmPromptsInUse();
    float bpx = 24.f * ui, gap = 34.f * ui, padIn = 14.f * ui;
    const float bh = 46.f * ui, by = D.y - m - 26.f * ui - bh;
    float total = 0.f;
    float widths[std::size(btns)];
    for (int fit = 0; fit < 2; fit++) {  // (narrower than the frame: the text made smaller to fit)
        total = 0.f;
        for (size_t i = 0; i < std::size(btns); i++) {
            const char* name = kb ? btns[i].keys : btns[i].pad;
            widths[i] = textWidth(s_font, bpx, name, 1.2f * ui) + bpx * 0.6f +
                        textWidth(s_font, bpx, btns[i].what, 1.2f * ui) + padIn * 2.f;
            total += widths[i] + (i ? gap : 0.f);
        }
        const float room = D.x - 4.f * m;
        if (total <= room || fit) break;
        const float k = room / total;
        bpx *= k, gap *= k, padIn *= k;
    }
    float bx = (D.x - total) * 0.5f;
    const ImVec2 mouse = io.MousePos;
    bool overButton = false;
    for (size_t i = 0; i < std::size(btns); i++) {
        const ImVec2 a(bx, by), b(bx + widths[i], by + bh);
        const bool over = mouse.x >= a.x && mouse.x < b.x && mouse.y >= a.y && mouse.y < b.y;
        overButton |= over;
        dl->AddRectFilled(a, b, over ? IM_COL32(20, 64, 72, 235) : IM_COL32(6, 26, 32, 235), 3.f * ui);
        dl->AddRect(a, b, over ? kAmber : kLine, 3.f * ui, 0, 1.5f * ui);
        const char* name = kb ? btns[i].keys : btns[i].pad;
        drawText(dl, s_font, bpx, ImVec2(a.x + padIn, a.y + (bh - bpx) * 0.5f), kAmber, name, 1.2f * ui);
        const float nw = textWidth(s_font, bpx, name, 1.2f * ui) + bpx * 0.6f;
        drawText(dl, s_font, bpx, ImVec2(a.x + padIn + nw, a.y + (bh - bpx) * 0.5f), kText, btns[i].what, 1.2f * ui);
        if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && btns[i].act) *btns[i].act = true;
        bx += widths[i] + gap;
    }
    // the mouse: drag to turn
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !overButton) s_mouseDrag = true, s_mouseAt = mouse;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) s_mouseDrag = false;
    if (s_mouseDrag) {
        s_yawTo += (mouse.x - s_mouseAt.x) * 0.008f;
        s_pitchTo += (mouse.y - s_mouseAt.y) * 0.008f;
        s_mouseAt = mouse;
    }
    caseDemo(now, dt, doLid, doTray, doTurn, doBack);
    if (doLid) s_lidTo = s_lidTo > 0.5f ? 0.f : 1.f;
    if (doTray) {
        if (s_trayTo < 0.5f) s_lidTo = 1.f;  // (the discs: the lid opens first)
        s_trayTo = s_trayTo > 0.5f ? 0.f : 1.f;
    }
    if (doTurn) s_yawTo += 3.14159265f;
    s_pitchTo = std::clamp(s_pitchTo, -1.35f, 1.35f);
    s_zoomTo = std::clamp(s_zoomTo, 0.6f, 6.f);
    const float k = 1.f - std::exp(-dt * 9.f);
    s_yaw += (s_yawTo - s_yaw) * k, s_pitch += (s_pitchTo - s_pitch) * k, s_zoom += (s_zoomTo - s_zoom) * k;
    auto step = [dt](float& v, float to, float secs) {
        const float d = dt / std::max(0.05f, secs);
        v = to > v ? std::min(to, v + d) : std::max(to, v - d);
    };
    float lidSecs = 1.f, traySecs = 1.f;
    for (const Anim& a : s_model.anims) (lidAnim(a) ? lidSecs : traySecs) = a.secs;
    // the tray goes back before the lid closes
    if (s_lidTo < 0.5f && s_tray > 0.f) step(s_tray, 0.f, traySecs);
    else step(s_lid, s_lidTo, lidSecs);
    if (s_lid >= 0.999f || s_trayTo < s_tray) step(s_tray, s_trayTo, traySecs);

    // --- the case ---
    const ImVec2 v0(m * 2.f, m + 80.f * ui), v1(D.x - m * 2.f, by - 20.f * ui);
    const float vw = v1.x - v0.x, vh = v1.y - v0.y;
    drawCaseModel(io, ui, dl, v0, v1, vw, vh);
    if (doBack) {
        s_caseShown = false;
        // the FPS counter's window starts again: the game stood still under the case, and its
        // first half second back read "FPS 1.3 / 786 ms" (the whole visit counted as one slow picture)
        s_fpsFrames = 0;
        s_fpsTb = tbNow();
        logf("menu", "case viewer closed");
    }
}

}  // namespace menu_impl
}  // namespace rt::gfx
