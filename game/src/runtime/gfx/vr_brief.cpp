// The window with a VR mission's orders before it begins, drawn by the port over the picture as the ones it ends with are
// (vr_end.cpp): thin lines and the menu's letters at the window's own resolution. The words are the disc's, and the port's own
// in the languages it did not have, from the content's briefings.txt: "b <stage> <variant>" and a line a language, its
// pieces apart by tabs: two of the title, the orders ("|": a new line), and what is counted, name and number.
#include "../runtime.h"
#include "../settings.h"
#include "../vr/vr.h"
#include "vr_canvas.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace rt::gfx {
using namespace vrui;
namespace {
using Pieces = std::vector<std::string>;
struct Orders {
    std::vector<std::string> languages;
    std::map<int, std::vector<Pieces>> of;  // stage * 4 + variant: a language each
};

const Orders& orders() {
    static const Orders all = [] {
        Orders o;
        const std::vector<u8> d = vr::contentAdded("shared/briefings.txt");
        std::istringstream in(std::string(d.begin(), d.end()));
        std::string line, word;
        if (!std::getline(in, line) || line.rfind("mgstt-briefings 1 ", 0) != 0) return o;
        std::istringstream first(line.substr(18));
        while (first >> word) o.languages.push_back(word);
        std::vector<Pieces>* to = nullptr;
        while (std::getline(in, line)) {
            if (int stage = 0, variant = 0;
                sscanf(line.c_str(), "b %d %d", &stage, &variant) == 2 && line.find('\t') == std::string::npos) {
                to = &o.of[stage * 4 + variant];
                continue;
            }
            if (!to) continue;
            Pieces p;
            for (size_t at = 0, end; at != std::string::npos; at = end == std::string::npos ? end : end + 1)
                end = line.find('\t', at), p.push_back(line.substr(at, end == std::string::npos ? end : end - at));
            if (p.size() >= 3) to->push_back(std::move(p));
        }
        return o;
    }();
    return all;
}

const Pieces* wordsOf(int stage, int variant) {
    const Orders& o = orders();
    const auto it = o.of.find(stage * 4 + variant);
    if (it == o.of.end() || it->second.size() != o.languages.size()) return nullptr;
    const std::string now = settings::languageNow();
    size_t i = 0;
    for (size_t k = 0; k < o.languages.size(); k++)
        if (o.languages[k] == now) i = k;
    return &it->second[i];
}

// the orders in lines of the window's width
std::vector<std::string> broken(const Canvas& c, const std::string& text, float size, float wide) {
    std::vector<std::string> lines;
    std::string line;
    const auto ends = [&] {
        if (!line.empty()) lines.push_back(line);
        line.clear();
    };
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find_first_of(" |", at), text.size());
        const std::string word = text.substr(at, end - at), with = line.empty() ? word : line + " " + word;
        if (c.width(with, size) > wide) ends(), line = word;
        else line = with;
        if (end < text.size() && text[end] == '|') ends();
        at = end + 1;
    }
    ends();
    return lines;
}

vr::BriefLook s_look;  // as last seen: it closes with what it said
u64 s_since = 0, s_last = 0;
bool s_on = false;
float s_open = 0;

void window(Canvas& c, float t) {
    const Pieces* said = wordsOf(s_look.stage, s_look.variant);
    if (!said) return;
    const Pieces& w = *said;
    constexpr float x0 = 500, x1 = 1420, side = 64, wide = x1 - x0 - 2 * side, kStep = 50, kRow = 52;
    float size = 35;
    std::vector<std::string> lines = broken(c, w[2], size, wide);
    for (const auto& l : lines)
        if (const float k = c.width(l, size); k > wide) size *= wide / k;  // (a line with nowhere to break)
    const int counted = int(w.size() - 3) / 2;
    const float body = float(lines.size()) * kStep + (lines.empty() || !counted ? 0 : 14) + float(counted) * kRow;
    const float h = 188 + body + 78, y0 = 540 - h / 2, y1 = y0 + h;
    c.all = s_open;
    panel(c, x0, y0, x1, y1, kGreen, s_on ? ease(0, 260, t) : 1);
    const float words = s_on ? ease(180, 400, t) : 1;
    if (words <= 0) return;
    const auto fits = [&](const std::string& s, float most) {
        return std::min(most, most * wide / std::max(1.f, c.width(s, most)));
    };
    c.text(w[0], 960, y0 + 58, fits(w[0], 54), kGreen, words);
    c.text(w[1], 960, y0 + 112, fits(w[1], 36), kWhite, words * .92f);
    const float run = s_on ? ease(240, 600, t) : 1, ly = y0 + 148;
    c.fade(960 - 390 * run, ly, 960, ly + 2, kGreen, 0, .9f * words),
        c.fade(960, ly, 960 + 390 * run, ly + 2, kGreen, .9f * words, 0);
    float y = y0 + 188 + kStep / 2;
    int n = 0;
    const auto comes = [&] { return s_on ? ease(300.f + 90 * float(n), 560.f + 90 * float(n), t) : 1.f; };
    for (const auto& l : lines) c.text(l, x0 + side, y, size, kWhite, comes(), -1), y += kStep, n++;
    if (!lines.empty() && counted) y += 14;
    for (int i = 0; i < counted; i++, y += kRow, n++) {
        const float a = comes();
        c.text(w[size_t(3 + 2 * i)], x0 + side, y, 34, kGrey, a, -1),
            c.text(w[size_t(4 + 2 * i)], x1 - side, y, 38, kGreen, a, 1);
        c.line(x0 + side, y + kRow / 2 - 1, x1 - side, y + kRow / 2 - 1, kLine, .16f * a, 1);
    }
    const float ready = s_on ? ease(520, 760, t) : 1;
    c.text("START", x1 - side, y1 - 42, 28, kGold, ready * (.70f + .30f * std::sin(t * .005f)), 1);
}

}  // namespace

bool vrBriefHas(int stage, int variant) { return wordsOf(stage, variant) != nullptr; }
void vrBriefLetters(const std::function<void(const char*)>& add) {
    for (const auto& [at, languages] : orders().of)
        for (const Pieces& p : languages)
            for (const std::string& s : p) add(s.c_str());
}

// menu_letters.cpp, each frame, under the port's own windows
void vrBriefDraw() {
    const u64 now = SDL_GetTicks();
    const vr::BriefLook look = vr::briefLook();
    const float dt = s_last ? std::min(100.f, float(now - s_last)) : 0;
    s_last = now;
    if (look.on && (!s_on || look.stage != s_look.stage || look.variant != s_look.variant)) s_since = now;
    s_on = look.on;
    if (look.on) s_look = look;
    s_open = std::clamp(s_open + (s_on ? dt / 180 : -dt / 180), 0.f, 1.f);
    if (s_open <= 0) return;
    Canvas c = canvas();
    window(c, float(now - s_since));
}

}  // namespace rt::gfx
