#include "pack_streams.h"

#if defined(__ANDROID__)
#define ZSTD_STATIC_LINKING_ONLY
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <map>
#endif
#include <zstd.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace rt::content {
namespace fs = std::filesystem;

bool Stream::readAll(void* to, size_t size) {
    for (auto* at = static_cast<char*>(to); size;) {
        const size_t got = read(at, size);
        if (!got) return false;
        at += got, size -= got;
    }
    return true;
}

namespace {

class Parts final : public Stream {
public:
    explicit Parts(std::vector<fs::path> paths) : m_paths(std::move(paths)), m_buffer(size_t(1) << 20) {}

    size_t read(void* to, size_t size) override {
        while (m_at == m_filled)
            if (!fill()) return 0;
        const size_t part = std::min(size, m_filled - m_at);
        memcpy(to, m_buffer.data() + m_at, part);
        m_at += part;
        return part;
    }

private:
    bool fill() {
        m_at = m_filled = 0;
        if (!m_file.is_open()) {
            if (m_next == m_paths.size()) return false;
            m_file.open(m_paths[m_next++], std::ios::binary);
            if (!m_file) return false;
        }
        m_file.read(m_buffer.data(), std::streamsize(m_buffer.size()));
        m_filled = size_t(m_file.gcount());
        if (!m_filled) {
            m_file.close();
            m_file.clear();
            return m_next < m_paths.size();
        }
        return true;
    }

    std::vector<fs::path> m_paths;
    std::vector<char> m_buffer;
    std::ifstream m_file;
    size_t m_next = 0, m_at = 0, m_filled = 0;
};

#if defined(__ANDROID__)
// Some packs need a window of 1 GiB, more than a phone's system leaves a program: large blocks live in a file then
class FileMemory {
public:
    explicit FileMemory(fs::path folder) : m_folder(std::move(folder)) {}

    ZSTD_customMem calls() {
        return {[](void* self, size_t size) { return static_cast<FileMemory*>(self)->get(size); },
                [](void* self, void* block) { static_cast<FileMemory*>(self)->give(block); }, this};
    }

private:
    void* get(size_t size) {
        if (size < size_t(64) << 20) return malloc(size);
        const std::string name = (m_folder / "window").string();
        const int file = open(name.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (file < 0) return malloc(size);
        unlink(name.c_str());
        void* block = ftruncate64(file, off64_t(size)) == 0
                          ? mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0)
                          : MAP_FAILED;
        close(file);
        if (block == MAP_FAILED) return malloc(size);
        m_mapped[block] = size;
        return block;
    }
    void give(void* block) {
        if (const auto it = m_mapped.find(block); it != m_mapped.end()) {
            munmap(block, it->second);
            m_mapped.erase(it);
        } else {
            free(block);
        }
    }

    fs::path m_folder;
    std::map<void*, size_t> m_mapped;
};
#endif

class Zstd final : public Stream {
public:
    Zstd(std::unique_ptr<Stream> from, [[maybe_unused]] const fs::path& scratch)
        : m_from(std::move(from)),
#if defined(__ANDROID__)
          m_memory(scratch),
          m_context(ZSTD_createDCtx_advanced(m_memory.calls())),
#else
          m_context(ZSTD_createDCtx()),
#endif
          m_buffer(size_t(1) << 20) {
        ZSTD_DCtx_setParameter(m_context, ZSTD_d_windowLogMax, 31);  // (packed with --long=31)
    }
    ~Zstd() override { ZSTD_freeDCtx(m_context); }
    Zstd(const Zstd&) = delete;
    Zstd& operator=(const Zstd&) = delete;

    size_t read(void* to, size_t size) override {
        ZSTD_outBuffer out{to, size, 0};
        while (!out.pos) {
            if (m_in.pos == m_in.size && !m_ended) {
                m_in = {m_buffer.data(), m_from->read(m_buffer.data(), m_buffer.size()), 0};
                m_ended = !m_in.size;
            }
            if (ZSTD_isError(ZSTD_decompressStream(m_context, &out, &m_in)) || (m_ended && !out.pos)) return 0;
        }
        return out.pos;
    }

private:
    std::unique_ptr<Stream> m_from;
#if defined(__ANDROID__)
    FileMemory m_memory;
#endif
    ZSTD_DCtx* m_context;
    std::vector<char> m_buffer;
    ZSTD_inBuffer m_in{nullptr, 0, 0};
    bool m_ended = false;
};

void addUtf8(std::string& to, unsigned c) {
    if (c < 0x80) {
        to += char(c);
    } else if (c < 0x800) {
        to += char(0xC0 | c >> 6);
        to += char(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        to += char(0xE0 | c >> 12);
        to += char(0x80 | (c >> 6 & 0x3F));
        to += char(0x80 | (c & 0x3F));
    } else {
        to += char(0xF0 | c >> 18);
        to += char(0x80 | (c >> 12 & 0x3F));
        to += char(0x80 | (c >> 6 & 0x3F));
        to += char(0x80 | (c & 0x3F));
    }
}

// {"p": "path", "n": 123}: the packing tools' json.dumps, \uXXXX for anything past ASCII
bool parseHeader(const std::string& text, std::string& path, uint64_t& size) {
    const auto value = [&](const char* key) {
        size_t at = text.find(key);
        if (at == std::string::npos) return at;
        at = text.find_first_not_of(" :", at + strlen(key));
        return at;
    };
    const size_t name = value("\"p\""), number = value("\"n\"");
    if (name == std::string::npos || number == std::string::npos || text[name] != '"') return false;
    path.clear();
    const auto unit = [&](size_t at) { return unsigned(strtoul(text.substr(at, 4).c_str(), nullptr, 16)); };
    for (size_t i = name + 1; i < text.size() && text[i] != '"'; i++) {
        if (text[i] != '\\' || i + 1 == text.size()) {
            path += text[i];
            continue;
        }
        const char kind = text[++i];
        if (kind != 'u') {
            path += kind;
            continue;
        }
        unsigned c = unit(i + 1);
        i += 4;
        if (c >= 0xD800 && c < 0xDC00 && text.compare(i + 1, 2, "\\u") == 0) {
            c = 0x10000 + ((c - 0xD800) << 10) + (unit(i + 3) - 0xDC00);
            i += 6;
        }
        addUtf8(path, c);
    }
    size = strtoull(text.c_str() + number, nullptr, 10);
    return !path.empty();
}

}  // namespace

std::unique_ptr<Stream> openParts(std::vector<fs::path> parts, const std::string& codec, const fs::path& scratch) {
    std::unique_ptr<Stream> raw = std::make_unique<Parts>(std::move(parts));
    if (codec == "xz") return openXz(std::move(raw));
    if (codec == "none") return raw;
    return std::make_unique<Zstd>(std::move(raw), scratch);
}

bool PackReader::line(std::string& text) {
    text.clear();
    for (char c = 0; m_from->read(&c, 1);) {
        if (c == '\n') return true;
        text += c;
        if (text.size() > 4096) break;
    }
    m_damaged = !text.empty();
    return false;
}

bool PackReader::begin() {
    std::string text;
    return line(text) && text == "RKPK1";
}

bool PackReader::next(std::string& path, uint64_t& size) {
    std::string text;
    if (!line(text)) return false;
    if (parseHeader(text, path, size) && safeRelative(path)) return true;
    m_damaged = true;
    return false;
}

bool safeRelative(const std::string& path) {
    if (path.empty() || path[0] == '/' || path.find_first_of("\\:") != std::string::npos) return false;
    for (const auto& part : fs::path(std::u8string(path.begin(), path.end())))
        if (part == "." || part == ".." || part.empty()) return false;
    return true;
}

}  // namespace rt::content
