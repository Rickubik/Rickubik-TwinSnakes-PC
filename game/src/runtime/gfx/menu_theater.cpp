// The DEMO THEATER's page: a chapter's parts as cards (scene_library.h), and what is drawn over a part while it plays:
// its name, the speed, the tape's look at x2 and x4, Back held.
#include "menu_internal.h"
#include "../scene_library.h"
#include "../scene_remake.h"

namespace rt::gfx {
namespace menu_impl {
namespace {

// --- the cards' pictures: made on this computer from the game's own picture, kept in the cache folder ---
struct Picture {
    ImTextureID id = 0;
    int w = 0, h = 0;
    bool looked = false;
};
std::map<std::string, Picture> s_pictures;
int s_askW = 0, s_askH = 0;

const Picture& pictureOf(const LibPart& p) {
    static int seen = -1, frame = -1, loads = 0;
    if (seen != sceneLibPicturesDone()) {  // (a new one: the missing ones are looked for again)
        seen = sceneLibPicturesDone();
        for (auto& [file, x] : s_pictures)
            if (!x.id) x.looked = false;
    }
    if (frame != ImGui::GetFrameCount()) frame = ImGui::GetFrameCount(), loads = 0;
    const std::string file = sceneLibPictureFile(p);
    Picture& x = s_pictures[file];
    if (x.looked || loads >= 3) return x;  // (three a frame: the page never waits for the drive)
    x.looked = true;
    loads++;
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::path(file), ec)) return x;
    std::vector<unsigned char> rgba;
    if (readPng(std::filesystem::path(file), rgba, x.w, x.h) && x.w > 0 && x.h > 0)
        x.id = aurora_imgui_add_texture(u32(x.w), u32(x.h), rgba.data());
    return x;
}

// the picture filling a box, its middle kept (a call's: its top, where the two faces are)
void drawPicture(ImDrawList* dl, const Picture& x, ImVec2 a, ImVec2 b, ImU32 tint, bool call = false) {
    const float box = (b.x - a.x) / (b.y - a.y), pic = float(x.w) / float(x.h);
    ImVec2 u0(0, 0), u1(1, 1);
    if (pic > box) u0.x = 0.5f - 0.5f * box / pic, u1.x = 1.f - u0.x;
    else if (call) u1.y = pic / box;
    else u0.y = 0.5f - 0.5f * pic / box, u1.y = 1.f - u0.y;
    dl->AddImage(x.id, a, b, u0, u1, tint);
}

std::vector<std::string> wrapAtMost(const std::string& text, float px, float room, size_t most) {
    std::vector<std::string> lines = wrapText(text, px, room);
    if (lines.size() > most) lines.resize(most), lines.back() += "...";
    return lines;
}

std::string clockText(int seconds) {
    char b[24];
    if (seconds >= 3600) snprintf(b, sizeof b, "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else snprintf(b, sizeof b, "%d:%02d", seconds / 60, seconds % 60);
    return b;
}
// how long a part is, its calls included
std::string lengthOf(const LibPart& p) { return p.seconds ? clockText(p.seconds) : std::string(); }

std::string chapterText() {
    const LibChapter c = sceneLibChapter();
    std::string s = lang::t(c.otacon ? "OTACON CHAPTER" : "MERYL CHAPTER");
    if (c.costume) s += std::string("  -  ") + lang::t("COSTUME CHANGE");
    return s;
}

// the buttons' names as the hints say them, for a controller or the keyboard's keys
std::string gameButton(const char* name) {
    if (!s_usingPad)
        for (const ControlRow& row : controlRows())
            if (!strcmp(row.name, name)) {
                const bool pad = s_padDevice;
                s_padDevice = false;
                std::string t = bindingText(row);
                s_padDevice = pad;
                if (const size_t cut = t.find(" / "); cut != std::string::npos) t.resize(cut);
                for (char& ch : t) ch = char(toupper(u8(ch)));
                if (t == "RETURN") return lang::t("ENTER");  // (as the page's own buttons say it)
                if (t != "-") return t;
            }
    return !strcmp(name, "B") ? padName("B", "CIRCLE") : !strcmp(name, "Y") ? padName("Y", "TRIANGLE") : padStartName();
}

// a row of "KEY = WHAT", as the game's own screens write them
float hint(ImDrawList* dl, ImVec2 at, float px, const std::string& key, const char* what) {
    const std::string k = key + " ";
    drawText(dl, s_font, px, at, kAmber, k.c_str());
    float x = at.x + textWidth(s_font, px, k.c_str()) + px * 0.3f;
    drawText(dl, s_font, px, ImVec2(x, at.y), kText, what);
    return x + textWidth(s_font, px, what) + px * 1.5f;
}

float s_scroll = -1.f;
int s_sel = 0;
bool s_pageUp = false;

// The versions a card's scenes can be seen in (none: the whole chapter's), and the one they will play in: the theater's
// own choice where the card has it, or as the settings say (kSceneCustom: not all of them the same)
struct Versions {
    int ways[3] = {kSceneVanilla}, n = 1, now = kSceneVanilla;
};
Versions versionsOf(const LibPart* p) {
    Versions v;
    bool reduced = false, old = false;
    int same = -1;
    for (int i = 0; i < kSceneChoices; i++) {
        if (p && !strstr(kSceneList[i].parts, p->id)) continue;
        reduced |= sceneHas(i, kSceneReduced), old |= sceneHas(i, kScenePs1);
        const int mode = sceneModeOf(i);
        same = same < 0 || same == mode ? mode : int(kSceneCustom);
    }
    if (reduced) v.ways[v.n++] = kSceneReduced;
    if (old) v.ways[v.n++] = kScenePs1;
    if (const int own = sceneTheaterChoice(); own >= 0) {
        for (int k = 0; k < v.n; k++)
            if (v.ways[k] == own) v.now = own;
    } else if (same >= 0) {
        v.now = same;
    }
    return v;
}
const char* versionName(int mode) {
    static const char* const kNames[] = {"ORIGINAL", "REDUCED", "1998", "MIXED"};
    return lang::t(kNames[std::clamp(mode, 0, 3)]);
}
void nextVersion(const LibPart* p) {
    const Versions v = versionsOf(p);
    if (v.n < 2) return;
    int k = 0;
    while (k < v.n && v.ways[k] != v.now) k++;
    const int mode = v.ways[k < v.n ? (k + 1) % v.n : 0];
    sceneTheaterChoose(mode);
    menuCursorSound();
    static const char* const kNames[] = {"original", "reduced", "1998"};
    logf("scenes", "theater: %s, the scenes in their %s version (the story's setting stays)", p ? p->id : "the chapter",
         kNames[mode]);
}

}  // namespace

namespace {
// What the theater is drawn with: places in a frame 360 high whatever the window (k pixels each), sizes by the height of
// their capitals
struct TheaterPen {
    ImDrawList* dl;
    float k;
    ImVec2 at(float x, float y) const { return {x * k, y * k}; }
    float size(float cap) const { return cap * k / kMgsCap; }
    float wide(float cap, const char* s) const { return textWidth(s_font, size(cap), s) / k; }
    void text(float x, float y, float cap, ImU32 col, const char* s, ImU32 glow = 0) const {
        const float px = size(cap);
        drawText(dl, s_font, px, ImVec2(x * k, y * k - capTop(px)), col, s, 0.f, glow);
    }
};

void theaterKeys(int n, int kWhole, int kMake, bool input, int cols, int rows, int missing) {
    if (input) {
        const int before = s_sel;
        if (s_sel == kWhole) {
            if (s_nav[NavDown] || s_nav[NavRight]) s_sel = missing ? kMake : 0;
        } else if (s_sel == kMake) {
            if (s_nav[NavUp] || s_nav[NavLeft]) s_sel = kWhole;
            else if (s_nav[NavDown] || s_nav[NavRight]) s_sel = 0;
        } else {
            if (s_nav[NavLeft] && s_sel > 0) s_sel--;
            if (s_nav[NavRight] && s_sel < n - 1) s_sel++;
            if (s_nav[NavUp]) s_sel = s_sel >= cols ? s_sel - cols : missing ? kMake : kWhole;
            else if (s_nav[NavDown]) s_sel = s_sel + cols < n ? s_sel + cols : s_sel / cols < rows - 1 ? n - 1 : s_sel;
        }
        if (s_nav[NavPrevTab]) s_sel = std::max(s_sel - 3 * cols, 0);
        if (s_nav[NavNextTab]) s_sel = std::min(std::max(s_sel, 0) + 3 * cols, n - 1);
        if (s_sel != before) s_scrollToSel = true;
    }
}

void theaterRows(float t, const std::vector<const LibPart*>& parts, int n, const TheaterPen& pen, float gx, float top,
                 float bottom, int cols, float card, float step, auto& place, auto& mouse) {
    ImDrawList* dl = pen.dl;
    const float k = pen.k;
    for (int i = 0; i < n; i++) {
        const LibPart& p = *parts[size_t(i)];
        const float x = gx + float(i % cols) * step, y = top + place(i).x - s_scroll;
        if (y > bottom + 4.f || y + card < top - 4.f) continue;
        const bool on = s_sel == i;
        const ImVec2 a = pen.at(x, y), b = pen.at(x + card, y + card);
        mouse(i, a, b);
        if (on)  // (a soft light round the chosen card)
            for (int r = 4; r >= 1; r--)
                dl->AddRect(ImVec2(a.x - float(r) * 0.9f * k, a.y - float(r) * 0.9f * k),
                            ImVec2(b.x + float(r) * 0.9f * k, b.y + float(r) * 0.9f * k),
                            IM_COL32(120, 226, 235, int(70.f / float(r) * (0.8f + 0.2f * std::sin(t * 3.f)))), 0.f, 0,
                            k);
        const Picture& pic = pictureOf(p);
        const bool here = sceneLibDiscHere(p);
        char num[8];
        snprintf(num, sizeof num, "%02d", i + 1);
        dl->AddRectFilled(a, b, IM_COL32(3, 16, 19, 255));
        if (pic.id) {
            const ImU32 tint = !here ? IM_COL32(84, 92, 94, 255) : on ? IM_COL32_WHITE : IM_COL32(178, 190, 192, 255);
            if (p.kind == LibKind::Codec) {  // (as wide as the card, under the two plates: both faces whole)
                const float ph = std::min(card - 13.5f, card * float(pic.h) / float(pic.w));
                drawPicture(dl, pic, pen.at(x, y + 13.5f), pen.at(x + card, y + 13.5f + ph), tint, true);
            } else {
                drawPicture(dl, pic, a, b, tint);
            }
        } else {  // (not made yet: the number, on lines as a tube's)
            for (float ly = a.y; ly < b.y; ly += 3.f * std::max(1.f, k * 0.5f))
                dl->AddRectFilled(ImVec2(a.x, ly), ImVec2(b.x, ly + std::max(1.f, k * 0.4f)),
                                  IM_COL32(60, 130, 138, 26));
            const float cap = 22.f, w = pen.wide(cap, num);
            pen.text(x + (card - w) * 0.5f, y + card * 0.36f - cap * 0.5f, cap, IM_COL32(64, 128, 136, on ? 190 : 120),
                     num);
        }
        dl->AddRectFilledMultiColor(pen.at(x, y + card * 0.45f), b, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                                    IM_COL32(0, 5, 6, 238), IM_COL32(0, 5, 6, 238));
        // its number and its length, on small plates in the upper corners
        const auto plate = [&](float px0, const char* s, bool right) {
            const float w = pen.wide(4.8f, s) + 6.f, left = right ? px0 - w : px0;
            dl->AddRectFilled(pen.at(left, y + 3.f), pen.at(left + w, y + 12.6f), IM_COL32(0, 8, 10, 205));
            pen.text(left + 3.f, y + 5.4f, 4.8f, on ? kSelText : kText, s);
        };
        plate(x + 3.f, num, false);
        const std::string len = lengthOf(p);
        if (!len.empty()) plate(x + card - 3.f, len.c_str(), true);
        float cap = 5.2f;
        std::vector<std::string> lines = wrapAtMost(lang::t(p.title), pen.size(cap), (card - 10.f) * k, 9);
        const auto fits = [&] {
            return lines.size() <= 3 && std::none_of(lines.begin(), lines.end(), [&](const std::string& l) {
                       return pen.wide(cap, l.c_str()) > card - 9.f;
                   });
        };
        // (an article alone in a line, "A / SUSPEITA / DE MILLER": letters a little smaller, if that saves the line)
        for (float c = cap - 0.2f; lines.size() > 1 && c > 4.3f; c -= 0.3f)
            if (auto fewer = wrapAtMost(lang::t(p.title), pen.size(c), (card - 10.f) * k, 9);
                fewer.size() < lines.size()) {
                lines = std::move(fewer);
                cap = c;
                break;
            }
        while (!fits() && cap > 3.6f)
            lines = wrapAtMost(lang::t(p.title), pen.size(cap *= 0.95f), (card - 10.f) * k, 9);
        if (lines.size() > 3) lines.resize(3);
        for (size_t l = 0; l < lines.size(); l++)
            pen.text(x + 5.f, y + card - 5.f - cap - float(lines.size() - 1 - l) * (cap + 3.6f), cap,
                     on ? kSelText : kText, lines[l].c_str());
        if (p.kind == LibKind::Codec && !pic.id)  // (a part that is only a call says so, until its picture does)
            pen.text(x + 5.f, y + card - 5.f - 4.2f - float(lines.size()) * (cap + 3.6f), 4.2f, kAmber,
                     lang::t("CODEC"));
        dl->AddRect(a, b, on ? kSelText : IM_COL32(110, 165, 172, 90), 0.f, 0, (on ? 1.5f : 0.6f) * k);
    }
}

// the chosen one, large, in the theater's strip of film
void theaterChosen(const std::vector<const LibPart*>& parts, int n, int kWhole, const TheaterPen& pen, float x0,
                   float kSide, float top, float bottom) {
    ImDrawList* dl = pen.dl;
    const float k = pen.k;
    {
        const LibPart* p = s_sel >= 0 && s_sel < n ? parts[size_t(s_sel)] : nullptr;
        const LibPart* face = p ? p : parts.empty() ? nullptr : parts[size_t(std::clamp(sceneLibCursor(), 0, n - 1))];
        const float ph = 108.f, y = top;
        dl->AddRectFilled(pen.at(x0, y), pen.at(x0 + kSide, y + ph + 20.f), IM_COL32(6, 9, 10, 255));
        for (int i = 0; i < 14; i++) {
            const float hx = x0 + 5.f + float(i) * (kSide - 10.f) / 14.f + 2.7f;
            for (const float hy : {y + 3.f, y + ph + 13.f})
                dl->AddRectFilled(pen.at(hx, hy), pen.at(hx + 8.f, hy + 4.f), IM_COL32(110, 116, 118, 255), 0.6f * k);
        }
        const ImVec2 a = pen.at(x0, y + 10.f), b = pen.at(x0 + kSide, y + 10.f + ph);
        dl->AddRectFilled(a, b, IM_COL32(3, 16, 19, 255));
        if (face)
            if (const Picture& pic = pictureOf(*face); pic.id)
                drawPicture(dl, pic, a, b, IM_COL32_WHITE, face->kind == LibKind::Codec);
        float ty = y + ph + 32.f;
        const float room = kSide - 2.f;
        const std::string title = p                 ? std::string(lang::t(p->title))
                                  : s_sel == kWhole ? std::string(lang::t("WATCH THE WHOLE CHAPTER"))
                                                    : std::string(lang::t("MAKE THE CARDS' PICTURES"));
        if (p) {
            char num[16];
            snprintf(num, sizeof num, "%02d", s_sel + 1);
            pen.text(x0, ty, 13.f, kAmber, num, IM_COL32(90, 200, 210, 60));
            const float nw = pen.wide(13.f, num);
            snprintf(num, sizeof num, "/ %d", n);
            pen.text(x0 + nw + 6.f, ty + 7.f, 6.f, kDim, num);
            const std::string len = lengthOf(*p);
            pen.text(x0 + room - pen.wide(8.f, len.c_str()), ty + 5.f, 8.f, kText, len.c_str());
            ty += 25.f;
        }
        for (const std::string& l : wrapAtMost(title, pen.size(8.f), room * k, 4)) {
            pen.text(x0, ty, 8.f, kGold, l.c_str());
            ty += 14.f;
        }
        ty += 3.f;
        std::string info;
        char b2[96];
        if (p) {
            snprintf(b2, sizeof b2, lang::t("DISC %d"), int(p->disc));
            info = b2;
            if (p->kind == LibKind::Codec) info += std::string("  -  ") + lang::t("CODEC");
            else if (p->calls) info += std::string("  -  ") + lang::t("WITH CODEC CALLS");
            if (!sceneLibDiscHere(*p)) info = lang::t(p->disc == 2 ? "DISC 2 NOT FOUND" : "DISC 1 NOT FOUND");
        } else if (s_sel == kWhole) {
            info = lang::t("As the game plays it, with its own pages between the parts.");
        } else {
            info = lang::t(
                "The game runs by itself, unseen, and takes one picture of each part. A few minutes; it can be stopped.");
        }
        const auto lines = [&](const std::string& s, ImU32 col, size_t most) {
            for (const std::string& l : wrapAtMost(s, pen.size(5.6f), room * k, most)) {
                if (ty + 6.f > bottom) return;
                pen.text(x0, ty, 5.6f, col, l.c_str());
                ty += 10.f;
            }
        };
        lines(info, kHolo, 6);
        if (p ? p->kind != LibKind::Scenes : s_sel != kWhole) return;
        const Versions v = versionsOf(p);
        ty += 4.f;
        lines(std::string(lang::t("VERSION")) + ": " + versionName(v.now), v.n > 1 ? kAmber : kDim, 1);
        lines(lang::t(v.n < 2              ? "This part has only the original."
                      : v.now == kScenePs1 ? "What was not made again plays as the original."
                                           : ""),
              kDim, 3);
    }
}
}  // namespace

// The page. Cards: what the game's theater plays between two of its own pages; the first row is the whole chapter
static void labEnter(bool shown) {  // (the lab: when the key it pressed came)
    static const bool lab = envFlag("MGSTT_CUT_TRIM_LOG") && automatedRun();
    static bool was = false;
    if (!lab) return;
    const ImGuiKeyData* e = ImGui::GetKeyData(ImGuiKey_Enter);
    if (e->Down != was)
        logf("scenes", "lab: Enter %d (%.3f), accept %d, frame %d, shown %d", e->Down, e->DownDuration,
             s_nav[NavAccept], ImGui::GetFrameCount(), shown);
    was = e->Down;
}
void theaterPage(float t) {
    if (!sceneLibPageOpen()) {
        s_pageUp = false;
        return;
    }
    const auto& parts = sceneLibParts();
    const int n = int(parts.size());
    constexpr int kWhole = -1, kMake = -2;  // (the rows above the cards; the second only while pictures are missing)
    if (!s_pageUp) {  // (just opened: at the card last played)
        s_pageUp = true;
        s_sel = sceneLibCursor();
        s_scroll = -1.f;
        s_navFresh = true;
        for (auto& [file, x] : s_pictures)  // (those shown before stay as they are: a texture is never given back)
            if (!x.id) x.looked = false;
    }
    const bool input = !s_open && !s_exitOpen;
    pollNav(input);
    if (input) menuNavSounds();
    const ImGuiIO& io = ImGui::GetIO();
    labEnter(input);
    const ImVec2 disp = io.DisplaySize;
    const float k = std::min(disp.x / 640.f, disp.y / 360.f);
    const float W = disp.x / k, H = disp.y / k;
    const float width = std::min(W - 56.f, 776.f), x0 = (W - width) * 0.5f;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const TheaterPen pen{dl, k};
    dl->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 3, 4, 255));
    dl->AddRectFilledMultiColor(ImVec2(0, 0), disp, IM_COL32(0, 26, 30, 150), IM_COL32(0, 12, 15, 90),
                                IM_COL32(0, 4, 5, 40), IM_COL32(0, 14, 17, 110));
    // the head: the game's own names for it
    pen.text(x0, 17.f, 10.f, kGold, lang::t("DEMO THEATER"), IM_COL32(90, 200, 210, 70));
    {
        const std::string c = chapterText();
        float cap = 7.f;
        const float room = width - pen.wide(10.f, lang::t("DEMO THEATER")) - 24.f, w = pen.wide(cap, c.c_str());
        if (w > room) cap *= room / w;
        pen.text(x0 + width - pen.wide(cap, c.c_str()), 20.f, cap, kHolo, c.c_str());
    }
    dl->AddRectFilled(pen.at(x0, 36.f), pen.at(x0 + width, 36.6f), kLine);

    // the cards
    constexpr float kSide = 196.f, kGap = 7.f, kBar = 19.f;
    const float gx = x0 + kSide + 18.f, gw = width - kSide - 18.f - 9.f, top = 46.f, bottom = H - 33.f;
    const int cols = std::max(2, int((gw + kGap) / (80.f + kGap)));
    const float card = (gw - kGap * float(cols - 1)) / float(cols), step = card + kGap;
    const int rows = (n + cols - 1) / cols;
    int missing = 0;
    for (const LibPart* p : parts)
        if (pictureOf(*p).looked && !pictureOf(*p).id) missing++;
    const float head = (kBar + kGap) * (missing ? 2.f : 1.f), content = head + float(rows) * step - kGap;
    if (!missing && s_sel == kMake) s_sel = 0;
    theaterKeys(n, kWhole, kMake, input, cols, rows, missing);
    const auto place = [&](int i) {  // the row's top in the list, its height
        if (i == kWhole) return ImVec2(0.f, kBar);
        if (i == kMake) return ImVec2(kBar + kGap, kBar);
        const int row = i / cols;
        return ImVec2(head + float(row) * step, card);
    };
    const float view = bottom - top, most = std::max(0.f, content - view);
    {
        static float target = 0.f;
        const ImVec2 at = place(s_sel);
        if (s_scroll < 0.f) {
            target = std::clamp(at.x + at.y * 0.5f - view * 0.5f, 0.f, most);
            s_scroll = target;
        } else if (s_scrollToSel) {
            if (at.x - kGap < target) target = s_sel < cols ? 0.f : at.x - kGap;
            if (at.x + at.y + kGap > target + view) target = at.x + at.y + kGap - view;
        }
        if (input && io.MouseWheel != 0.f) target -= io.MouseWheel * step * 0.5f;
        target = std::clamp(target, 0.f, most);
        s_scrollToSel = false;
        s_scroll += (target - s_scroll) * std::min(1.f, io.DeltaTime * 14.f);
        if (std::abs(target - s_scroll) < 0.15f) s_scroll = target;
    }
    int clicked = INT_MIN;
    const bool moved = io.MouseDelta.x != 0.f || io.MouseDelta.y != 0.f;
    const auto mouse = [&](int i, ImVec2 a, ImVec2 b) {
        if (!input || io.MousePos.y < top * k || io.MousePos.y > bottom * k || !ImGui::IsMouseHoveringRect(a, b, false))
            return;
        if (moved) s_sel = i;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked = i, s_sel = i;
    };
    dl->PushClipRect(pen.at(gx - 6.f, top - 3.f), pen.at(gx + gw + 6.f, bottom + 3.f), true);
    const auto bar = [&](int i, const std::string& label, const std::string& value) {
        const float y = top + place(i).x - s_scroll;
        const ImVec2 a = pen.at(gx, y), b = pen.at(gx + gw, y + kBar);
        mouse(i, a, b);
        const bool on = s_sel == i;
        dl->AddRectFilled(a, b, on ? IM_COL32(16, 58, 64, 235) : IM_COL32(4, 18, 22, 220));
        dl->AddRect(a, b, on ? kSelText : kLine, 0.f, 0, (on ? 1.4f : 0.6f) * k);
        const float vw = value.empty() ? 0.f : pen.wide(5.6f, value.c_str());
        float cap = 6.4f;
        const float room = gw - 20.f - (vw ? vw + 12.f : 0.f), w = pen.wide(cap, label.c_str());
        if (w > room) cap *= room / w;
        pen.text(gx + 9.f, y + (kBar - cap) * 0.5f, cap, on ? kSelText : kText, label.c_str());
        if (vw) pen.text(gx + gw - 9.f - vw, y + (kBar - 5.6f) * 0.5f, 5.6f, on ? kAmber : kDim, value.c_str());
    };
    int total = 0;
    for (const LibPart* p : parts) total += p->seconds;
    bar(kWhole, lang::t("WATCH THE WHOLE CHAPTER"), clockText(total));
    if (missing) bar(kMake, lang::t("MAKE THE CARDS' PICTURES"), std::to_string(missing));
    theaterRows(t, parts, n, pen, gx, top, bottom, cols, card, step, place, mouse);
    dl->PopClipRect();
    if (most > 0.f) {  // where the list stands
        const float bx = gx + gw + 5.f, bh = view * view / content, by = top + (view - bh) * s_scroll / most;
        dl->AddRectFilled(pen.at(bx, top), pen.at(bx + 1.6f, bottom), IM_COL32(110, 165, 172, 40));
        dl->AddRectFilled(pen.at(bx, by), pen.at(bx + 1.6f, by + bh), kAmber);
    }

    theaterChosen(parts, n, kWhole, pen, x0, kSide, top, bottom);
    // the buttons, as the game's own theater lists them
    {
        const float px = pen.size(6.f), y = H - 21.f;
        const bool card1 = s_sel >= 0 && s_sel < n;
        std::vector<std::pair<std::string, const char*>> h;
        h.push_back(
            {s_usingPad ? padName("A", "CROSS") : lang::t("ENTER"), card1 ? lang::t("PLAY THIS PART") : lang::t("OK")});
        if (card1) h.push_back({s_usingPad ? padName("X", "SQUARE") : lang::t("DELETE"), lang::t("PLAY FROM HERE ON")});
        const LibPart* const chosen = card1 ? parts[size_t(s_sel)] : nullptr;
        const Versions v = versionsOf(chosen);
        const std::string version = std::string(lang::t("VERSION")) + ": " + versionName(v.now);
        if (s_sel != kMake && v.n > 1) h.push_back({s_usingPad ? padName("Y", "TRIANGLE") : "V", version.c_str()});
        h.push_back({s_usingPad ? padName("B", "CIRCLE") : lang::t("ESC"), lang::t("CHAPTERS")});
        float w = -px * 1.5f, fit = px;
        for (const auto& [key, what] : h)
            w += textWidth(s_font, px, (key + " ").c_str()) + px * 0.3f + textWidth(s_font, px, what) + px * 1.5f;
        if (w > width * k) fit *= width * k / w, w = width * k;
        ImVec2 at((x0 + width) * k - w, y * k - capTop(fit));
        dl->AddRectFilled(pen.at(x0, H - 29.f), pen.at(x0 + width, H - 28.4f), kLine);
        for (const auto& [key, what] : h) at.x = hint(dl, at, fit, key, what);
    }
    if (!input) return;
    const auto choose = [&](int i, bool onward) {
        if (i == kWhole) sceneLibPlay(0, true);
        else if (i == kMake) sceneLibMakePictures();
        else sceneLibPlay(i, onward);
    };
    if (clicked != INT_MIN) choose(clicked, false);
    else if (s_nav[NavAccept]) choose(s_sel, false);
    else if (s_nav[NavClear] && s_sel >= 0 && s_sel < n) choose(s_sel, true);
    else if (s_nav[NavOther] && s_sel != kMake) nextVersion(s_sel >= 0 && s_sel < n ? parts[size_t(s_sel)] : nullptr);
    else if (s_nav[NavBack] || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) sceneLibClose();
}

// Over the game: the cover while a part is on its way (or on its way out), then its name and buttons for a moment, the
// speed, and the tape's look at x2 and x4 - lines, a band of noise that rolls slowly, no flashes
void theaterOverlay(float t) {
    const LibOverlay o = sceneLibOverlay();
    if (!o.cover && !o.playing) return;
    const auto& parts = sceneLibParts();
    const LibPart* p = o.card >= 0 && o.card < int(parts.size()) ? parts[size_t(o.card)] : nullptr;
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float k = std::min(disp.x / 640.f, disp.y / 360.f);
    const float W = disp.x / k, H = disp.y / k;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const TheaterPen pen{dl, k};
    const auto centred = [&](float y, float cap, ImU32 col, const std::string& s) {
        const float room = W - 60.f, w = pen.wide(cap, s.c_str());
        if (w > room) cap *= room / w;
        pen.text((W - pen.wide(cap, s.c_str())) * 0.5f, y, cap, col, s.c_str());
    };
    char num[16];
    snprintf(num, sizeof num, "%02d", o.card + 1);
    if (o.cover) {
        dl->AddRectFilled(ImVec2(0, 0), disp, IM_COL32(0, 0, 0, 255));
        const LibState st = sceneLibState();
        const float mid = H * 0.5f;
        if (st == LibState::Pictures) {
            centred(mid - 24.f, 9.f, kGold, lang::t("MAKING THE CARDS' PICTURES"));
            const float bw = std::min(260.f, W - 80.f), bx = (W - bw) * 0.5f;
            const float part = o.toMake ? std::clamp(float(o.made) / float(o.toMake), 0.f, 1.f) : 0.f;
            dl->AddRect(pen.at(bx, mid), pen.at(bx + bw, mid + 5.f), kLine, 0.f, 0, 0.6f * k);
            dl->AddRectFilled(pen.at(bx + 1.2f, mid + 1.2f), pen.at(bx + 1.2f + (bw - 2.4f) * part, mid + 3.8f),
                              kAmber);
            char b[32];
            snprintf(b, sizeof b, "%d / %d", o.made, o.toMake);
            centred(mid + 13.f, 6.f, kText, b);
            centred(mid + 34.f, 5.6f, kDim, gameButton("B") + "  " + lang::t("HOLD: STOP"));
        } else if (st == LibState::Leaving) {
            centred(mid - 4.f, 7.f, kText, lang::t("BACK TO THE LIST"));
        } else if (p) {
            centred(mid - 22.f, 14.f, kAmber, num);
            centred(mid + 4.f, 8.f, kGold, lang::t(p->title));
        }
        if (st != LibState::Pictures) {  // (alive: a light that goes along a line)
            const float bw = 90.f, bx = (W - bw) * 0.5f, at = std::fmod(t * 0.7f, 1.f), y = H * 0.5f + 28.f;
            dl->AddRectFilled(pen.at(bx, y), pen.at(bx + bw, y + 0.6f), IM_COL32(110, 165, 172, 60));
            const float l = std::max(0.f, at - 0.22f), r = std::min(1.f, at);
            dl->AddRectFilled(pen.at(bx + bw * l, y - 0.4f), pen.at(bx + bw * r, y + 1.f), kAmber);
        }
        return;
    }
    if (o.speed > 1) {
        const float strong = o.speed == 4 ? 1.f : 0.65f;
        const float line = std::max(1.f, std::round(disp.y / 480.f));
        for (float y = 0.f; y < disp.y; y += line * 3.f)
            dl->AddRectFilled(ImVec2(0, y), ImVec2(disp.x, y + line), IM_COL32(0, 0, 0, int(46.f * strong)));
        // the noise: short light dashes in a band, new ones fifteen times a second
        u32 seed = u32(t * 15.f) * 2654435761u + 12345u;
        const auto rnd = [&seed] { return seed = seed * 1664525u + 1013904223u, float(seed >> 8) / float(1u << 24); };
        const int bands = o.speed == 4 ? 3 : 2;
        for (int i = 0; i < bands; i++) {
            const float h = (7.f + 5.f * float(i)) * k;
            const float at =
                std::fmod(t * (0.05f + 0.02f * float(i)) * float(o.speed) + 0.37f * float(i), 1.15f) - 0.08f;
            const float y = disp.y * (1.f - at);
            dl->AddRectFilled(ImVec2(0, y), ImVec2(disp.x, y + h), IM_COL32(200, 225, 230, int(13.f * strong)));
            for (int j = 0; j < 46; j++) {
                const float x = rnd() * disp.x, w = (2.f + 26.f * rnd() * rnd()) * k, dy = rnd() * h;
                dl->AddRectFilled(ImVec2(x, y + dy), ImVec2(x + w, y + dy + line),
                                  IM_COL32(225, 240, 245, int((26.f + 60.f * rnd()) * strong)));
            }
        }
        // FF, in a corner, with its arrows drawn
        char b[8];
        snprintf(b, sizeof b, "x%d", o.speed);
        const float x = W - 26.f - pen.wide(9.f, b), y = 20.f, s = 4.6f;
        const ImU32 shade = IM_COL32(0, 0, 0, 150),
                    ink = IM_COL32(232, 248, 250, int(205.f + 45.f * std::sin(t * 3.f)));
        for (const auto& [d, col] : {std::pair{0.8f, shade}, std::pair{0.f, ink}}) {
            for (int i = 0; i < 2; i++) {
                const float ax = x - 24.f + float(i) * (s * 1.55f) + d;
                dl->AddTriangleFilled(pen.at(ax, y + d), pen.at(ax + s * 1.6f, y + s + d), pen.at(ax, y + 2.f * s + d),
                                      col);
            }
            pen.text(x + d, y + d, 9.f, col, b);
        }
    }
    // its name and the buttons, for a moment
    const float a = float(std::clamp(6.0 - o.shownFor, 0.0, 1.0)) * float(std::clamp(o.shownFor * 3.0, 0.0, 1.0));
    if (a > 0.f && p) {
        // (one line at the very edge: a caption of two lines ends just above it)
        const int al = int(255.f * a);
        const float y = H - 13.f;
        float cap = 5.f;
        dl->AddRectFilled(pen.at(0, y - 4.f), disp, IM_COL32(0, 0, 0, int(170.f * a)));
        const std::string head = std::string(num) + "   " + lang::t(p->title);
        char sp[32];
        snprintf(sp, sizeof sp, "%s x%d", lang::t("SPEED"), o.speed);
        const std::pair<std::string, std::string> h[] = {{gameButton("Y"), sp},
                                                         {gameButton("START"), lang::t("SKIP")},
                                                         {gameButton("B"), lang::t("HOLD: THE LIST")}};
        const auto buttonsWide = [&] {
            float w = -cap * 1.5f;
            for (const auto& [key, what] : h)
                w += pen.wide(cap, (key + " ").c_str()) + pen.wide(cap, what.c_str()) + cap * 2.6f;
            return w;
        };
        while (cap > 3.4f && pen.wide(cap, head.c_str()) + buttonsWide() > W - 64.f) cap *= 0.96f;
        const float px = pen.size(cap);
        pen.text(20.f, y, cap, alpha(kGold, al), head.c_str());
        ImVec2 at((W - 20.f - buttonsWide()) * k, y * k - capTop(px));
        for (const auto& [key, what] : h) {
            const std::string kk = key + " ";
            drawText(dl, s_font, px, at, alpha(kAmber, al), kk.c_str());
            at.x += textWidth(s_font, px, kk.c_str()) + px * 0.3f;
            drawText(dl, s_font, px, at, alpha(kText, al), what.c_str());
            at.x += textWidth(s_font, px, what.c_str()) + px * 1.5f;
        }
    }
    if (o.hold > 0.2f) {  // Back held
        const float w = 120.f, x = (W - w) * 0.5f, y = H - 26.f;
        dl->AddRectFilled(pen.at(x - 8.f, y - 14.f), pen.at(x + w + 8.f, y + 7.f), IM_COL32(0, 8, 10, 200));
        centred(y - 9.f, 5.6f, kText, lang::t("BACK TO THE LIST"));
        dl->AddRectFilled(pen.at(x, y + 1.f), pen.at(x + w, y + 2.6f), IM_COL32(110, 165, 172, 70));
        dl->AddRectFilled(pen.at(x, y + 1.f), pen.at(x + w * o.hold, y + 2.6f), kAmber);
    }
}

}  // namespace menu_impl

// --- the card's picture ---
// The game's own picture (nothing of the port's over it), small; the cutscenes' black bars left out
void theaterPictureAsk() {
    u32 w = 0, h = 0;
    AuroraGetRenderSize(&w, &h);
    s_askW = 512;
    s_askH = w && h ? std::clamp(int(512.0 * h / w + 0.5), 128, 512) : 384;
    aurora_picture_ask(u32(s_askW), u32(s_askH));
}

bool theaterPicture(const char* file, bool lastTry, LibKind kind) {
    const bool call = kind == LibKind::Codec,
               credits = kind == LibKind::Credits;  // (white letters on black, all of it)
    std::vector<u8> px(size_t(s_askW) * size_t(s_askH) * 4);
    if (px.empty() || !aurora_picture_take(px.data(), px.size())) return false;
    const auto brightest = [&](int y) {
        int m = 0;
        for (int x = 0; x < s_askW; x++) {
            const u8* c = &px[(size_t(y) * size_t(s_askW) + size_t(x)) * 4];
            m = std::max({m, int(c[0]), int(c[1]), int(c[2])});
        }
        return m;
    };
    int bar = 0;  // (the cutscenes' bar above; the one below is higher, and may hold a caption: dark at its two ends)
    while (!credits && bar < s_askH / 3 && brightest(bar) < 8) bar++;
    const bool black = bar >= s_askH / 3;
    if (black) bar = 0;
    int h = s_askH - bar;
    const auto darkEnds = [&](int y) {
        const int side = s_askW / 14;
        int m = 0;
        for (int x = 0; x < side; x++)
            for (const int at : {x, s_askW - 1 - x}) {
                const u8* c = &px[(size_t(y) * size_t(s_askW) + size_t(at)) * 4];
                m = std::max({m, int(c[0]), int(c[1]), int(c[2])});
            }
        return m < 8;
    };
    while (bar && h > s_askH / 2 && darkEnds(bar + h - 1)) h--;
    // (a night's own black corners are not the bar: the game's window is 320 of its 448 lines, 32 from the top)
    if (bar) h = std::max(h, std::min(s_askH - bar, s_askH * 320 / 448));
    u64 sum = 0;
    for (int y = bar; y < bar + h; y++)
        for (int x = 0; x < s_askW; x++) {
            const u8* c = &px[(size_t(y) * size_t(s_askW) + size_t(x)) * 4];
            sum += c[0] * 54u + c[1] * 183u + c[2] * 19u;
        }
    const double mean = double(sum) / 256.0 / double(h) / double(s_askW);
    if ((black || mean < 13.0) && !credits && !lastTry) {
        logf("scenes", "picture: too dark (%.1f), another in a moment", mean);
        return false;
    }
    int left = 0, w = s_askW;
    if (call) {  // the Codec's screen without the dark round it (on a wide screen it stands in the middle)
        const auto dark = [&](int x) {
            int m = 0;
            for (int y = bar; y < bar + h; y++) {
                const u8* c = &px[(size_t(y) * size_t(s_askW) + size_t(x)) * 4];
                m = std::max({m, int(c[0]), int(c[1]), int(c[2])});
            }
            return m < 40;
        };
        int right = s_askW;
        while (left < s_askW / 4 && dark(left)) left++;
        while (right > s_askW * 3 / 4 && dark(right - 1)) right--;
        left = std::max(0, left - 8), right = std::min(s_askW, right + 8);
        w = right - left;
    }
    // Small, a night scene is a black card: the whole picture by one factor, until its lights are as bright as a day's
    u32 count[256] = {};
    const auto each = [&](auto&& f) {
        for (int y = bar; y < bar + h; y++)
            for (int x = left; x < left + w; x++) f(&px[(size_t(y) * size_t(s_askW) + size_t(x)) * 4]);
    };
    each([&](const u8* c) { count[std::max({c[0], c[1], c[2]})]++; });
    int level = 255;
    for (u32 rest = u32(w) * u32(h) / 50; level > 1 && rest >= count[level]; level--) rest -= count[level];
    const float gain = std::clamp(205.f / float(level), 1.f, 1.9f);
    if (gain > 1.f)
        each([&](u8* c) {
            for (int i = 0; i < 3; i++) c[i] = u8(std::min(255.f, float(c[i]) * gain + 0.5f));
        });
    png_image img{};
    img.version = PNG_IMAGE_VERSION;
    img.width = png_uint_32(w);
    img.height = png_uint_32(h);
    img.format = PNG_FORMAT_RGBA;
    const u8* first = &px[(size_t(bar) * size_t(s_askW) + size_t(left)) * 4];
    const png_int_32 stride = png_int_32(s_askW) * 4;
    png_alloc_size_t size = 0;
    if (!png_image_write_to_memory(&img, nullptr, &size, 0, first, stride, nullptr)) return true;
    std::vector<u8> out(size);
    if (!png_image_write_to_memory(&img, out.data(), &size, 0, first, stride, nullptr)) return true;
    std::error_code ec;
    const std::filesystem::path path(file);
    std::filesystem::create_directories(path.parent_path(), ec);
    if (FILE* f = fopen(path.string().c_str(), "wb")) {
        fwrite(out.data(), 1, size, f);
        fclose(f);
    }
    logf("scenes", "picture: %dx%d, %.1f KB, brightness %.0f, by %.2f: %s", w, h, double(size) / 1024.0, mean, gain,
         file);
    return true;
}

}  // namespace rt::gfx
