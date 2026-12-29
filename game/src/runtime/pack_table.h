// The port's own tables inside a content pack (scenes.idx, voices.idx, scenes98.cap...): eight letters that say what it
// is, a version, what it holds, and at the end the checksum of all that. Little-endian.
#pragma once
#include "bytes.h"
#include "ctx.h"

#include <filesystem>
#include <string>
#include <vector>

namespace rt {

// a whole file; empty: it is not there
std::vector<u8> readWhole(const std::filesystem::path& file);

enum class TableState { Missing, NotOne, OtherVersion, Damaged, Good };
// `letters`: its first eight; `least`: the smallest it can be; `tail`: the bytes at its end that the checksum does not
// cover, the checksum itself being their last four
TableState readTable(const std::filesystem::path& file, const char* letters, size_t least, size_t tail,
                     std::vector<u8>& table);
std::string tableError(TableState state, const std::string& name);  // the same, in words for the log

// A table with a sound file beside it ends with that file's size (64 bits) and the checksum: true and the size when the
// file is there, whole
bool soundBeside(const std::filesystem::path& sound, const std::vector<u8>& table, u64& bytes);

// A table read from its start to its end: past the end `bad` is set, and what is read is zero
class TableReader {
public:
    TableReader(const u8* p, size_t n) : m_p(p), m_n(n) {}
    const u8* take(size_t n);  // (128 at most past the end)
    u8 b() { return *take(1); }
    u16 h() { return u16(le16(take(2))); }
    u32 w() { return le32(take(4)); }
    u64 d() { return le64(take(8)); }
    std::string s(size_t n);  // a name in n bytes
    u32 count(size_t each);   // a list's length: never more than the table has room for
    bool bad = false;

private:
    const u8* m_p;
    size_t m_n, m_at = 0;
};

}  // namespace rt
