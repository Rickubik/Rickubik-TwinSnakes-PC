// The game's own EXTRA CONTENT page (content.cpp: Linux, the Steam Deck, Android, the RecompLauncher), with a server that is a
// table in here: new, updated from the version before, with a file damaged, with a server that sends something else, removed.
// What an update must not do is fetch again what is here already: the soundtrack's new pieces are 88 MB beside 2.3 GB of voices.
#include <zstd.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "content/content.h"
#include "content/sha256.h"
#include "file_mods.h"
#include "http.h"
#include "mods.h"
#include "runtime.h"

namespace fs = std::filesystem;
char g_listSha[65];

namespace {
int s_checks = 0, s_failures = 0;
void check(bool ok, const std::string& what) {
    s_checks++;
    if (!ok) s_failures++, printf("FAIL %s\n", what.c_str());
}

fs::path s_user;
std::map<std::string, std::string> s_server;  // what it has, by name
std::vector<std::string> s_asked;

std::string sha(const std::string& data) {
    rt::content::Sha256 s;
    s.add(data.data(), data.size());
    return s.hex();
}
std::string readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void writeAll(const fs::path& p, const std::string& data) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary | std::ios::trunc) << data;
}

using Files = std::map<std::string, std::string>;
struct Made {
    std::string name;
    Files files;
    int times = 1;  // (a pack made again has other bytes)
};
std::string bytesOf(const Made& m) {
    std::string all = "RKPK1\n";
    for (const auto& [path, data] : m.files)
        all += "{\"p\": \"" + path + "\", \"n\": " + std::to_string(data.size()) + "}\n" + data;
    std::string out(ZSTD_compressBound(all.size()), '\0');
    out.resize(ZSTD_compress(out.data(), out.size(), all.data(), all.size(), m.times));
    return out;
}
// the server has these packs and a list of them, and the program is made for that list
void serve(const std::vector<Made>& packs) {
    s_server.clear();
    std::string list = "{\"packs\": [";
    for (const auto& m : packs) {
        const std::string data = bytesOf(m), file = m.name + ".000.rkz";
        s_server[file] = data;
        size_t unpacked = 0;
        std::string files;
        for (const auto& [path, d] : m.files) {
            files += std::string(files.empty() ? "" : ", ") + "{\"path\": \"" + path +
                     "\", \"bytes\": " + std::to_string(d.size()) + ", \"sha256\": \"" + sha(d) + "\"}";
            unpacked += d.size();
        }
        list += std::string(&m == packs.data() ? "" : ", ") + "{\"name\": \"" + m.name +
                "\", \"codec\": \"zstd\", \"unpacked\": " + std::to_string(unpacked) + ", \"parts\": [{\"file\": \"" +
                file + "\", \"bytes\": " + std::to_string(data.size()) + ", \"sha256\": \"" + sha(data) +
                "\"}], \"files\": [" + files + "]}";
    }
    list += "], \"patches\": []}";
    s_server["list.json"] = list;
    strcpy(g_listSha, sha(list).c_str());
}

rt::content::State wait() {
    using rt::content::State;
    for (int i = 0; i < 3000; i++) {
        const State s = rt::content::progress().state;
        if (s != State::Listing && s != State::Working) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));  // (the worker's last lines)
            return s;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(false, "the worker never ends");
    return rt::content::progress().state;
}
rt::content::Item audio() {
    for (const auto& i : rt::content::items())
        if (i.id == "audio") return i;
    return {};
}
rt::content::State list() {
    s_asked.clear();
    rt::content::list();
    return wait();
}
// everything unticked but the audio, and started
rt::content::State install() {
    for (const auto& i : rt::content::items()) rt::content::choose(i.id, i.id == "audio");
    s_asked.clear();
    rt::content::start("", "");
    return wait();
}
int asked(const std::string& name) {
    int n = 0;
    for (const auto& a : s_asked) n += a.find(name) == 0;
    return n;
}
void inPlace(const Files& files, const std::string& when) {
    for (const auto& [path, data] : files) check(readAll(s_user / path) == data, when + ": " + path);
}
std::string noise(size_t n, unsigned seed) {
    std::string s(n, '\0');
    for (char& c : s) c = char((seed = seed * 1103515245u + 12345u) >> 16);
    return s;
}
}  // namespace

const char* SDL_GetBasePath() { return nullptr; }
bool SDL_SetHint(const char*, const char*) { return true; }
void SDL_Delay(uint32_t) {}  // (its waits between tries)

namespace rt {
void logf(const char*, const char*, ...) {}
const char* envGet(const char*) { return nullptr; }
std::string discPath(int) { return ""; }
std::string mods::userDir() { return s_user.string(); }
std::string mods::texturesDir() { return (s_user / "textures").string(); }
std::string filemods::modsDir() { return (s_user / "mods").string(); }
http::Response http::fetch(const Request& r) {
    const std::string name = r.url.substr(strlen("https://test.invalid/"));
    s_asked.push_back(name);
    Response res;
    res.ok = true;
    const auto it = s_server.find(name);
    res.status = it == s_server.end() ? 404 : 200;
    if (it == s_server.end()) return res;
    if (r.file) fwrite(it->second.data(), 1, it->second.size(), r.file);
    else res.body = it->second;
    if (r.progress) r.progress(it->second.size(), it->second.size());
    return res;
}
}  // namespace rt

int main(int argc, char** argv) {
    using rt::content::State;
    s_user = fs::absolute(argc > 1 ? argv[1] : "extra-content-work");
    fs::remove_all(s_user);
    fs::create_directories(s_user);
    const std::string stream = "mods/ps1-soundtrack/";
    const Made each{
        "vr24-soundtrack",
        {{stream + "disc1/audio/stream/0037L", noise(9000, 1)}, {stream + "disc2/audio/stream/0049L", noise(8000, 2)}}};
    const Made lines{"vr24-ps1-voices-2116-r3", {{"mods/ps1-voices/voices.bin", noise(40000, 8)}}};
    const Made voices{"vr24-ps1-effects-2116-r3", {{"mods/ps1-voices/effects.bin", noise(70000, 3)}}};
    const Made spanish{"vr24-voice-es",
                       {{"mods/voice-es/disc1/demo.dat", noise(50000, 4)}, {"mods/voice-es/mod.txt", "es"}}};
    const Made both{"classic-ost-v14-shared-2115-r1",
                    {{stream + "common/shared/audio/stream/0004L", noise(30000, 5)},
                     {stream + "common/shared/audio/stream/0004R", noise(30000, 6)}}};
    const std::vector<Made> now{each, lines, voices, spanish, both};
    const std::string record = "content/audio.txt";
    size_t room = 0;
    for (const auto& m : now)
        for (const auto& [path, data] : m.files) room += data.size();

    // --- new
    serve(now);
    check(list() == State::Ready, "the list is read");
    check(!audio().installed && !audio().outdated && audio().room == room && audio().more == room,
          "nothing is here yet");
    check(install() == State::Done, "new: installed");
    for (const auto& m : now) inPlace(m.files, "new"), check(asked(m.name) == 1, "new: " + m.name + " fetched once");
    check(audio().installed && audio().download == 0 && audio().more == 0, "new: in place, nothing more to download");
    const std::string whole = readAll(s_user / record);
    check(std::count(whole.begin(), whole.end(), '\n') == 9, "new: the record has its version and eight files");
    check(rt::content::progress().done == rt::content::progress().total, "new: the bar is full");
    check(install() == State::Done && s_asked.empty(), "again: nothing is asked of the server");

    // --- as the version before left it: the record of its three packs, without the soundtrack's shared pieces
    const auto before = [&] {
        fs::remove_all(s_user);
        std::string version, files;
        for (const Made* m : {&each, &lines, &voices, &spanish}) {
            version += sha(bytesOf(*m)).substr(0, 16);
            for (const auto& [path, data] : m->files) writeAll(s_user / path, data), files += path + "\n";
        }
        writeAll(s_user / record, version + "\n" + files);
        writeAll(s_user / "mods/mine/readme.txt", "the player's");
    };
    before();
    check(list() == State::Ready && audio().outdated && !audio().installed,
          "from the last version: there is something new");
    check(audio().download == s_server[both.name + ".000.rkz"].size() && audio().more == 60000 && audio().room == room,
          "from the last version: only the new pack is to download");
    check(install() == State::Done, "from the last version: installed");
    check(s_asked == std::vector<std::string>{both.name + ".000.rkz"},
          "from the last version: one pack fetched, and no other");
    for (const auto& m : now) inPlace(m.files, "from the last version");
    check(readAll(s_user / record).size() == whole.size() && audio().installed,
          "from the last version: the same record as new");
    check(rt::content::progress().done == rt::content::progress().total, "from the last version: the bar is full");
    check(readAll(s_user / "mods/mine/readme.txt") == "the player's",
          "from the last version: the player's own mod stays");

    // --- a file of the same size with something else in it, and one that is gone
    before();
    writeAll(s_user / "mods/ps1-voices/effects.bin", noise(70000, 99));
    fs::remove(s_user / "mods/voice-es/mod.txt");
    check(list() == State::Ready &&
              audio().download == s_server[both.name + ".000.rkz"].size() + s_server[spanish.name + ".000.rkz"].size(),
          "one gone: its pack is to download too");
    check(install() == State::Done && asked(voices.name) == 1 && asked(spanish.name) == 1 && asked(both.name) == 1 &&
              asked(each.name) == 0,
          "one changed and one gone: their packs, and not the one that is whole");
    for (const auto& m : now) inPlace(m.files, "one changed and one gone");
    check(rt::content::progress().done == rt::content::progress().total, "one changed and one gone: the bar is full");

    // --- a pack made anew takes the place of its last one
    Made louder = voices;
    louder.files = {{"mods/ps1-voices/effects.bin", noise(70000, 7)}};
    before();
    serve({each, lines, louder, spanish, both});
    check(list() == State::Ready &&
              audio().download == s_server[both.name + ".000.rkz"].size() + s_server[voices.name + ".000.rkz"].size(),
          "a pack made anew, its file of the same size: to download");
    check(install() == State::Done, "a pack made anew: installed");
    check(asked(voices.name) == 1 && asked(both.name) == 1 && s_asked.size() == 2,
          "a pack made anew: it and the new one are fetched");
    inPlace(louder.files, "a pack made anew");

    // --- as 2.1.15 left it: the voices' pack under its first name, with the guards' cries of other characters in it
    {
        fs::remove_all(s_user);
        const std::string cries = "mods/ps1-voices/effects.bin";
        const Made first{"vr24-ps1-voices", {{cries, noise(70000, 17)}, *lines.files.begin()}};
        std::string version, files;
        for (const Made* m : {&each, &first, &spanish, &both}) {
            version += sha(bytesOf(*m)).substr(0, 16);
            for (const auto& [path, data] : m->files) writeAll(s_user / path, data), files += path + "\n";
        }
        writeAll(s_user / record, version + "\n" + files);
        serve(now);
        check(list() == State::Ready && audio().outdated &&
                  audio().download ==
                      s_server[lines.name + ".000.rkz"].size() + s_server[voices.name + ".000.rkz"].size(),
              "from 2.1.15: only the voices and the effects are to download");
        check(install() == State::Done &&
                  s_asked == std::vector<std::string>{lines.name + ".000.rkz", voices.name + ".000.rkz"},
              "from 2.1.15: their two new packs fetched, and no other");
        for (const auto& m : now) inPlace(m.files, "from 2.1.15");
        const std::string record2 = readAll(s_user / record);
        check(record2.find(cries) != std::string::npos && record2.find(cries) == record2.rfind(cries),
              "from 2.1.15: their file is in the record once");
    }

    // --- a server that sends something else
    before();
    serve(now);
    list();
    s_server[both.name + ".000.rkz"][100] ^= 1;
    const std::string had = readAll(s_user / record);
    check(install() == State::Failed && asked(both.name) == 6, "a damaged pack: refused after its tries");
    check(readAll(s_user / record) == had && !fs::exists(s_user / (stream + "common/shared/audio/stream/0004L")),
          "a damaged pack: nothing of it is put in place");
    inPlace(voices.files, "a damaged pack: what was here stays");
    s_server["list.json"] += " ";
    check(list() == State::Failed, "another list: refused");
    serve({each, lines, voices, spanish});
    check(list() == State::Ready && audio().installed, "a list without the new pack: what is here is all of it");
    fs::remove(s_user / record);
    check(install() == State::Failed && !fs::exists(s_user / record),
          "a list without the new pack, to install: refused");

    // --- taken away
    before();
    serve(now);
    check(list() == State::Ready && install() == State::Done, "to take away: installed");
    rt::content::remove("audio");
    for (const auto& m : now)
        for (const auto& [path, data] : m.files) check(!fs::exists(s_user / path), "taken away: " + path);
    check(!fs::exists(s_user / "mods/ps1-soundtrack") && fs::exists(s_user / "mods/mine/readme.txt"),
          "taken away: the empty folders too, and not the player's");
    check(!audio().installed && !audio().outdated && audio().more == room && audio().download > 0,
          "taken away: all of it is to download again");

    fs::remove_all(s_user);
    printf("%d checks, %d failures\n", s_checks, s_failures);
    return s_failures != 0;
}
