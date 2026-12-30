// settings.ini's keys (settings_table.cpp) without the game: every one is written, read back the same, and left alone by
// what is not one of its values; every member of Settings has a key or is named here as one that is not kept.
//   settings_test <settings.h> <settings_table.cpp> [a settings.ini as an older version writes it the first time]
#include <cstdio>
#include <cstdarg>
#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <set>
#include <string>

#include "runtime.h"
#include "scene_remake.h"
#include "settings_table.h"

using namespace rt::settings;

namespace {
int s_checks = 0, s_failed = 0;
void check(bool ok, const std::string& what) {
    s_checks++;
    if (!ok) s_failed++, printf("FAIL %s\n", what.c_str());
}
std::map<std::string, std::string> valuesOf(const std::string& text) {
    std::map<std::string, std::string> v;
    size_t at = 0;
    while (at < text.size()) {
        const size_t end = text.find('\n', at), eq = text.find('=', at);
        if (text[at] != '#' && eq < end) v[text.substr(at, eq - at)] = text.substr(eq + 1, end - eq - 1);
        at = end + 1;
    }
    return v;
}
void readAll(Settings& s, const std::string& text) {
    for (const auto& [k, v] : valuesOf(text)) take(s, k, v);
}
std::string fileAt(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

// what a value of this key can be: each of these is offered, and what is taken must be written and read back the same
const char* const kOffers[] = {"0",           "1",
                               "2",           "3",
                               "4",           "5",
                               "8",           "10",
                               "16",          "30",
                               "45",          "60",
                               "75",          "90",
                               "100",         "110",
                               "150",         "250",
                               "-1",          "-60",
                               "999999",      "-999999",
                               "true",        "off",
                               "auto",        "manual",
                               "yellow",      "blue",
                               "modern",      "classic",
                               "shortcuts",   "walk",
                               "dpad",        "none",
                               "sticks",      "gamecube",
                               "mgs2",        "mc_a",
                               "mc_b",        "r3",
                               "both",        "l3",
                               "items",       "map",
                               "melee",       "all",
                               "few",         "many",
                               "warm",        "game",
                               "stereo",      "5.1",
                               "7.1",         "xbox",
                               "playstation", "smooth",
                               "linear",      "ja",
                               "pt-br",       "en-psx",
                               "naomi|ninja", "a folder/with = and spaces"};

void eachKey() {
    const Settings first;
    for (const std::string& key : fileKeys()) {
        const std::string was = valuesOf(fileText(first))[key];
        Settings s;
        check(take(s, key, was) == Taken::Yes, key + "=" + was + ", its own first value, is not taken");
        check(fileText(s) == fileText(first), key + ": reading its first value changed the settings");
        std::set<std::string> seen;
        for (const char* offer : kOffers) {
            Settings a;
            const Taken t = take(a, key, offer);
            if (t == Taken::NotAValue) {
                check(fileText(a) == fileText(first), key + "=" + offer + " was refused and changed something");
                continue;
            }
            const std::string text = fileText(a);
            Settings b;
            readAll(b, text);
            check(fileText(b) == text, key + "=" + offer + " is not read back as it was written");
            auto changed = valuesOf(text), before = valuesOf(fileText(first));
            seen.insert(changed[key]);
            changed.erase(key), before.erase(key);
            check(changed == before, key + "=" + offer + " changed another key");
        }
        check(seen.size() > 1 || key == "perf_defaults" || key == "scene_modes" || key == "cheat_items" ||
                  key == "cheat_weapons",
              key + ": no value but the first was ever kept");
        // nonsense: a number, a word or a flag stays as it was; text takes anything
        Settings n;
        if (take(n, key, "\x01 nonsense \xff") == Taken::NotAValue)
            check(fileText(n) == fileText(first), key + ": nonsense changed it");
    }
}

void theRest() {
    Settings s;
    check(take(s, "no_such_key", "1") == Taken::NoSuchKey, "an unknown key is said to be unknown");
    check(take(s, "camera_fov", "abc") == Taken::NotAValue && s.cameraFov == Settings{}.cameraFov,
          "a word is no field of view");
    check(take(s, "camera_fov", "500") == Taken::Yes && s.cameraFov == 130, "too much is the most");
    check(take(s, "msaa", "5") == Taken::Yes && s.msaa == 4, "between two steps: the lower");
    check(take(s, "aspect", "77") == Taken::NotAValue && s.aspect == Settings{}.aspect, "no such aspect");
    check(take(s, "scene_modes", std::string(rt::kSceneList[0].key) + ":2|nobody:1") == Taken::Yes &&
              s.sceneModes[0] == 2,
          "a scene of its own");
    check(valuesOf(fileText(s))["scene_modes"] == std::string(rt::kSceneList[0].key) + ":2", "and only it is written");
    check(take(s, "cheat_items", "nothing,like,this") == Taken::Yes && !s.cheatItems, "no such item");
    const std::string all = cheatItemNames(~0ull);
    check(take(s, "cheat_items", all) == Taken::Yes && cheatItemNames(s.cheatItems) == all, "every item");
    check(take(s, "hotkey_save_state_pad", "back + a") == Taken::Yes && s.hotkeyPad[0] == "back + a", "a hotkey");
    check(take(s, "pad_weapon", "x") == Taken::Yes && s.padBinds[0] == "x", "a button");
    check(take(s, "controller_port", "9") == Taken::Yes && s.controllerPort == 4 &&
              !valuesOf(fileText(s)).count("controller_port"),
          "tests' own key is not written");
    check(take(s, "apply_preset", "custom") == Taken::Yes && g_applyPresetOnce == -1 &&
              fileText(s).find("apply_preset") == std::string::npos,
          "one shot");
    check(take(s, "xbox_buttons", "0") == Taken::Yes && s.buttonPrompts == ButtonPrompts::GameCube,
          "an old key still counts");
    Settings back;
    readAll(back, fileText(s));
    check(fileText(back) == fileText(s), "all of it together, read back");
}

// a member nobody writes is a setting that is lost at the next start
void everyMember(const std::string& header, const std::string& table) {
    const std::set<std::string> notKept = {"fullscreenSession", "controllerPort"};
    const size_t from = header.find("struct Settings {"), to = header.find("\n};", from);
    std::string body = std::regex_replace(header.substr(from, to - from), std::regex("//[^\n]*"), "");
    int members = 0;
    const std::regex declaration(
        R"(\n    (?:bool|int|unsigned long long|unsigned|std::string|Resolution|Aspect|GyroMode|Speakers|ButtonPrompts|StickCurve|std::array<[^>]+>) ([^;]+);)");
    for (std::sregex_iterator i(body.begin(), body.end(), declaration), end; i != end; ++i) {
        // (a comma before each, the first too: for an older library ^ is the start of any line, and a value on its own is a name)
        std::string names = "," + std::regex_replace((*i)[1].str(), std::regex(R"(\{[^}]*\}|"[^"]*")"), "");
        const std::regex name(R"(,\s*(\w+))");
        for (std::sregex_iterator n(names.begin(), names.end(), name); n != std::sregex_iterator(); ++n) {
            const std::string m = (*n)[1];
            if (m == "operator") continue;
            members++;
            const bool there = table.find("::" + m) != table.npos || table.find("s." + m) != table.npos;
            check(there != (m == "fullscreenSession"),
                  m + (notKept.count(m) ? ": said not to be kept" : ": no key in settings_table.cpp"));
        }
    }
    check(members > 150, "the members of Settings were found: " + std::to_string(members));
}
}  // namespace

namespace rt {
const char* envGet(const char*) { return nullptr; }
}  // namespace rt

int main(int argc, char** argv) {
    if (argc < 3) return printf("settings_test <settings.h> <settings_table.cpp>\n"), 2;
    eachKey();
    theRest();
    everyMember(fileAt(argv[1]), fileAt(argv[2]));
    if (argc > 3) check(fileText(Settings{}) == fileAt(argv[3]), "the file is the old version's, byte for byte");
    printf("%zu keys; %d checks, %d fail\n", fileKeys().size(), s_checks, s_failed);
    return s_failed ? 1 : 0;
}
