// The game's data through one door: a path is looked up on the disk first (a loose file, a player's own mod), then
// in the sealed .rkp packages (rkpak_core.h) found next to the program and in its Data folder. Readers that took
// std::filesystem / fopen use these instead (mods.cpp textures, file_mods.cpp disc mods, the videos, the 3D case).
// Implementation: vfs_impl.inc (compiled inside mods.cpp).
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rt::vfs {

namespace fs = std::filesystem;

void mount();               // once (later calls do nothing): the packages next to the program and in ../Data
std::string mountNote();    // what was mounted, for the session log
bool anyPackage();          // some package is mounted

bool isFile(const fs::path& p);
bool isDir(const fs::path& p);
bool fileSize(const fs::path& p, uint64_t& size);
bool packed(const fs::path& p);  // the file is in a package (not on the disk)

struct Child {
    std::string name;  // as stored (case kept)
    bool dir = false;
    uint64_t size = 0;
};
// a folder's own entries, the disk's and the packages' merged (the disk's win by name, case-insensitive)
std::vector<Child> list(const fs::path& dir);
// every file under root (recursive), with its path and size; the disk's first, then the packages' not on the disk
void walk(const fs::path& root, const std::function<void(const fs::path& file, uint64_t size)>& fn);

bool readAll(const fs::path& p, std::vector<uint8_t>& out);

// a file opened for reads at any offset (thread-safe)
class Reader {
public:
    Reader();
    ~Reader();
    Reader(Reader&&) noexcept;
    Reader& operator=(Reader&&) noexcept;
    bool open(const fs::path& p);
    void close();
    bool readAt(uint64_t at, void* dst, size_t n) const;  // false if short (the rest zeroed)
    uint64_t size() const;
    bool isOpen() const;
    const fs::path& path() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

}  // namespace rt::vfs
