// What the project's server sends: packs cut into parts, one after another a stream that is plain, zstd or xz, and in
// it "RKPK1\n", then per file a JSON line {"p": path, "n": bytes} and its bytes.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace rt::content {

class Stream {
public:
    virtual ~Stream() = default;
    virtual size_t read(void* to, size_t size) = 0;  // at least one byte, or 0 at the end (or when it is damaged)

    bool readAll(void* to, size_t size);
};

// codec: "none", "zstd" or "xz"; scratch: a folder for what would not fit in a phone's memory
std::unique_ptr<Stream> openParts(std::vector<std::filesystem::path> parts, const std::string& codec,
                                  const std::filesystem::path& scratch);
std::unique_ptr<Stream> openXz(std::unique_ptr<Stream> from);

class PackReader {
public:
    explicit PackReader(std::unique_ptr<Stream> from) : m_from(std::move(from)) {}

    bool begin();  // it is a pack
    bool next(std::string& path, uint64_t& size);  // the next file's header: false at the end, or see damaged()
    bool data(void* to, size_t size) { return m_from->readAll(to, size); }
    bool damaged() const { return m_damaged; }

private:
    bool line(std::string& text);

    std::unique_ptr<Stream> m_from;
    bool m_damaged = false;
};

// A path that stays inside the folder it is put in
bool safeRelative(const std::string& path);

}  // namespace rt::content
