// The game's extra content (content.cpp) where the game installs it itself (Linux, the Steam Deck, Android): the same
// packs from the project's server as the Windows installer, chosen one by one, downloaded (a stop resumes where it was),
// checked by SHA-256 and put in place; the language mods are made from the player's own disc files.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rt::content {

// What the player chooses: textures, the mods made from the discs, the extra audio, the art, the Codec's faces
struct Item {
    std::string id;
    uint64_t download = 0;  // bytes still to download (parts already here do not count)
    uint64_t room = 0;  // bytes it takes on the disk
    uint64_t more = 0;  // and of those, what is not here yet
    bool installed = false;  // this version is in place
    bool outdated = false;  // an older one is (the server has a newer)
    bool chosen = false;
};

enum class State { Idle, Listing, Ready, Working, Done, Failed };
struct Progress {
    State state = State::Idle;
    uint64_t done = 0, total = 0;  // bytes downloaded and written so far, of all that the work does
    std::string doing;  // the item or step now (an English key for lang::t)
    std::string why;  // what went wrong (English, for the log and the page)
    bool changed = false;  // something was put in place this session: a restart takes it up
};

bool here();  // this build installs its content itself
void list();  // the server's list, on a worker (State::Listing, then Ready or Failed)
std::vector<Item> items();
void choose(const std::string& id, bool chosen);
uint64_t freeRoom();  // on the disk the content goes to
// the chosen ones that are not in place, on a worker; the discs the mods are made from (the launcher's choice)
void start(const std::string& disc1, const std::string& disc2);
void cancel();
void remove(const std::string& id);  // an installed item's files go
Progress progress();
bool anyInstalled();
void init();  // at start: the controller mappings that came with the content

}  // namespace rt::content
