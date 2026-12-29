// The port's own tables inside a content pack (see pack_table.h).
#include "pack_table.h"

#include <cstring>
#include <fstream>
#include <iterator>

namespace rt {

std::vector<u8> readWhole(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

TableState readTable(const std::filesystem::path& file, const char* letters, size_t least, size_t tail,
                     std::vector<u8>& table) {
    table = readWhole(file);
    if (table.empty()) return TableState::Missing;
    if (table.size() < least || memcmp(table.data(), letters, 8) != 0) return TableState::NotOne;
    if (le32(&table[8]) != 1) return TableState::OtherVersion;
    if (crcOf(table.data(), table.size() - tail) != le32(&table[table.size() - 4])) return TableState::Damaged;
    return TableState::Good;
}

std::string tableError(TableState state, const std::string& name) {
    switch (state) {
    case TableState::Good: return {};
    case TableState::OtherVersion: return name + " is for another version of the port";
    case TableState::Damaged: return name + " is damaged";
    default: return name + " is not one";
    }
}

bool soundBeside(const std::filesystem::path& sound, const std::vector<u8>& table, u64& bytes) {
    std::error_code ec;
    bytes = std::filesystem::file_size(sound, ec);
    return !ec && table.size() >= 12 && bytes == le64(&table[table.size() - 12]);
}

const u8* TableReader::take(size_t n) {
    static const u8 zero[128] = {};
    if (bad || n > m_n - m_at) {
        bad = true;
        return n <= sizeof zero ? zero : nullptr;
    }
    const u8* p = m_p + m_at;
    m_at += n;
    return p;
}
std::string TableReader::s(size_t n) {
    const char* p = reinterpret_cast<const char*>(take(n));
    return std::string(p, strnlen(p, n));
}
u32 TableReader::count(size_t each) {
    const u32 n = w();
    if (u64(n) * each > m_n - m_at) bad = true;
    return bad ? 0 : n;
}

}  // namespace rt
