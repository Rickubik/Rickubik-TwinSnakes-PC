// The .xz container (tukaani.org/xz/xz-file-format.txt) with its LZMA2 data, read in order. The checks inside it are
// skipped: every file of a pack has its own SHA-256.
#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

#include "pack_streams.h"

namespace rt::content {
namespace {

using Probability = uint16_t;

struct RangeDecoder {
    uint32_t range = 0, code = 0;
    const uint8_t *at = nullptr, *end = nullptr;
    bool over = false;

    bool start(const uint8_t* from, size_t size) {
        if (size < 5 || from[0]) return false;
        range = 0xFFFFFFFF;
        code = uint32_t(from[1]) << 24 | uint32_t(from[2]) << 16 | uint32_t(from[3]) << 8 | from[4];
        at = from + 5, end = from + size;
        over = false;
        return true;
    }
    void normalize() {
        if (range >= 1u << 24) return;
        if (at == end) over = true;
        range <<= 8;
        code = code << 8 | (at == end ? 0 : *at++);
    }
    unsigned bit(Probability& p) {
        normalize();
        const uint32_t bound = (range >> 11) * p;
        if (code < bound) {
            range = bound;
            p = Probability(p + ((2048 - p) >> 5));
            return 0;
        }
        range -= bound, code -= bound;
        p = Probability(p - (p >> 5));
        return 1;
    }
    unsigned tree(Probability* probabilities, int bits) {
        unsigned m = 1;
        for (int i = 0; i < bits; i++) m = m << 1 | bit(probabilities[m]);
        return m - (1u << bits);
    }
    unsigned reverseTree(Probability* probabilities, int bits) {
        unsigned m = 1, value = 0;
        for (int i = 0; i < bits; i++) {
            const unsigned b = bit(probabilities[m]);
            m = m << 1 | b;
            value |= b << i;
        }
        return value;
    }
    uint32_t direct(int bits) {
        uint32_t value = 0;
        while (bits--) {
            normalize();
            range >>= 1;
            const unsigned b = code >= range;
            if (b) code -= range;
            value = value << 1 | b;
        }
        return value;
    }
};

struct LengthDecoder {
    Probability choice[2];
    Probability low[16][8], mid[16][8], high[256];

    unsigned decode(RangeDecoder& r, unsigned place) {
        if (!r.bit(choice[0])) return r.tree(low[place], 3);
        if (!r.bit(choice[1])) return 8 + r.tree(mid[place], 3);
        return 16 + r.tree(high, 8);
    }
};

struct Model {
    Probability match[12][16], repeat[12], repeat0[12], repeat1[12], repeat2[12], repeat0Long[12][16];
    Probability slot[4][64], special[128], align[16];
    LengthDecoder length, repeatLength;
    Probability literal[16 * 0x300];
};

class Xz final : public Stream {
public:
    explicit Xz(std::unique_ptr<Stream> from) : m_from(std::move(from)), m_model(std::make_unique<Model>()) {}

    size_t read(void* to, size_t size) override {
        while (m_given == m_at)
            if (!more()) return 0;
        const size_t part = std::min(size, m_at - m_given);
        memcpy(to, m_window.data() + m_given, part);
        m_given += part;
        return part;
    }

private:
    static constexpr size_t kChunk = size_t(1) << 21;  // (the most an LZMA2 chunk unpacks to)
    static constexpr size_t kRoom = size_t(32) << 20;  // beyond the dictionary: how seldom it is moved down

    bool raw(void* to, size_t size) {
        if (!m_from->readAll(to, size)) return false;
        m_blockBytes += size;
        return true;
    }
    static bool number(const std::vector<uint8_t>& from, size_t& at, uint64_t& n) {
        n = 0;
        for (int shift = 0; shift < 63; shift += 7) {
            if (at >= from.size()) return false;
            const uint8_t b = from[at++];
            n |= uint64_t(b & 0x7F) << shift;
            if (!(b & 0x80)) return true;
        }
        return false;
    }
    bool skipNumber() {
        uint8_t b = 0x80;
        for (int i = 0; b & 0x80; i++)
            if (i == 9 || !raw(&b, 1)) return false;
        return true;
    }

    // the next bytes of the window: from the next chunk, block or stream
    bool more() {
        if (m_ended) return false;
        if (m_inBlock) return chunk() || end();
        if (!m_inStream) {
            uint8_t head[12];
            if (!raw(head, sizeof head) || memcmp(head,
                                                  "\xFD"
                                                  "7zXZ\0",
                                                  6))
                return end();
            static constexpr uint8_t sizes[16] = {0, 4, 4, 4, 8, 8, 8, 16, 16, 16, 32, 32, 32, 64, 64, 64};
            m_checkBytes = sizes[head[7] & 15];
            m_inStream = true;
        }
        m_blockBytes = 0;
        uint8_t size = 0;
        if (!raw(&size, 1)) return end();
        if (!size) return index() || end();
        std::vector<uint8_t> head((size_t(size) + 1) * 4 - 1);
        if (!raw(head.data(), head.size()) || head[0] & 0x3F) return end();  // (one filter: LZMA2)
        size_t at = 1;
        uint64_t skipped = 0, filter = 0, settings = 0;
        if (head[0] & 0x40 && !number(head, at, skipped)) return end();
        if (head[0] & 0x80 && !number(head, at, skipped)) return end();
        if (!number(head, at, filter) || filter != 0x21 || !number(head, at, settings) || settings != 1 ||
            at >= head.size() || head[at] > 36)  // (a dictionary of 1 GiB at most)
            return end();
        const size_t dictionary = size_t(2 | (head[at] & 1)) << (head[at] / 2 + 11);
        if (dictionary > m_dictionary) {
            m_dictionary = dictionary;
            m_window.resize(m_dictionary + kRoom + kChunk);
        }
        m_blockBytes = 0;
        m_inBlock = true;
        return true;
    }
    bool end() {
        m_ended = true;
        return false;
    }
    bool index() {  // the sizes of the blocks, then the stream's footer
        uint8_t bytes[12];
        uint64_t records = 0;
        uint8_t b = 0x80;
        for (int shift = 0; b & 0x80; shift += 7) {
            if (shift > 56 || !raw(&b, 1)) return false;
            records |= uint64_t(b & 0x7F) << shift;
        }
        for (uint64_t i = 0; i < records * 2; i++)
            if (!skipNumber()) return false;
        while (m_blockBytes % 4)
            if (!raw(bytes, 1)) return false;
        if (!raw(bytes, 4) || !raw(bytes, 12)) return false;
        m_inStream = false;
        return true;
    }

    bool chunk() {
        uint8_t control = 0, size[5];
        if (!raw(&control, 1)) return false;
        if (!control) {
            uint8_t rest[64];
            const size_t padding = size_t(-int64_t(m_blockBytes)) & 3;
            m_inBlock = false;
            return (!padding || raw(rest, padding)) && (!m_checkBytes || raw(rest, m_checkBytes));
        }
        if (m_at + kChunk > m_window.size()) {  // (what was given already, beyond the dictionary's reach, goes)
            const size_t kept = std::min(m_at, m_dictionary);
            memmove(m_window.data(), m_window.data() + m_at - kept, kept);
            m_given -= m_at - kept, m_at = kept;
        }
        if (control < 0x80) {
            if (control > 2 || !raw(size, 2)) return false;
            if (control == 1) m_place = 0;
            const size_t bytes = (size_t(size[0]) << 8 | size[1]) + 1;
            if (!raw(m_window.data() + m_at, bytes)) return false;
            m_at += bytes, m_place += bytes;
            return true;
        }
        const int reset = control >> 5 & 3;
        if (!raw(size, reset >= 2 ? 5 : 4)) return false;
        if (reset == 3) m_place = 0;
        if (reset >= 2) {
            if (size[4] >= 9 * 5 * 5) return false;
            m_lc = size[4] % 9, m_lp = size[4] / 9 % 5, m_pb = size[4] / 45;
            if (m_lc + m_lp > 4) return false;
        }
        if (reset) {
            static_assert(sizeof(Model) % sizeof(Probability) == 0);
            std::fill_n(reinterpret_cast<Probability*>(m_model.get()), sizeof(Model) / sizeof(Probability),
                        Probability(1024));
            m_state = 0;
            m_repeat = {};
        }
        m_packed.resize((size_t(size[2]) << 8 | size[3]) + 1);
        return raw(m_packed.data(), m_packed.size()) &&
               lzma((size_t(control & 0x1F) << 16 | size_t(size[0]) << 8 | size[1]) + 1);
    }

    bool lzma(size_t bytes) {
        RangeDecoder r;
        if (!r.start(m_packed.data(), m_packed.size())) return false;
        Model& m = *m_model;
        uint8_t* const window = m_window.data();
        size_t at = m_at;
        const size_t stop = at + bytes;
        uint64_t place = m_place;
        unsigned state = m_state;
        auto repeat = m_repeat;
        const unsigned placeMask = (1u << m_pb) - 1, literalMask = (1u << m_lp) - 1;
        while (at < stop) {
            const unsigned p = unsigned(place) & placeMask;
            if (!r.bit(m.match[state][p])) {
                const unsigned before = place ? window[at - 1] : 0;
                Probability* literal =
                    m.literal + size_t(0x300) * (((unsigned(place) & literalMask) << m_lc) + (before >> (8 - m_lc)));
                unsigned symbol = 1;
                if (state >= 7) {
                    unsigned matched = window[at - repeat[0] - 1], offset = 0x100;
                    while (symbol < 0x100) {
                        matched <<= 1;
                        const unsigned expected = matched & offset, b = r.bit(literal[offset + expected + symbol]);
                        symbol = symbol << 1 | b;
                        offset &= b ? matched : ~matched;
                    }
                } else {
                    while (symbol < 0x100) symbol = symbol << 1 | r.bit(literal[symbol]);
                }
                window[at++] = uint8_t(symbol);
                place++;
                state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
                continue;
            }
            size_t length = 0;
            if (!r.bit(m.repeat[state])) {
                repeat = {0, repeat[0], repeat[1], repeat[2]};
                length = m.length.decode(r, p);
                state = state < 7 ? 7 : 10;
                const unsigned slot = r.tree(m.slot[std::min<size_t>(length, 3)], 6);
                uint32_t distance = slot;
                if (slot >= 4) {
                    const int bits = int(slot >> 1) - 1;
                    distance = (2 | (slot & 1)) << bits;
                    if (slot < 14) distance += r.reverseTree(m.special + distance - slot, bits);
                    else distance += (r.direct(bits - 4) << 4) + r.reverseTree(m.align, 4);
                }
                repeat[0] = distance;
            } else {
                if (!r.bit(m.repeat0[state])) {
                    if (!r.bit(m.repeat0Long[state][p])) {
                        if (repeat[0] >= place) return false;
                        window[at] = window[at - repeat[0] - 1];
                        at++, place++;
                        state = state < 7 ? 9 : 11;
                        continue;
                    }
                } else {
                    uint32_t distance = repeat[1];
                    if (r.bit(m.repeat1[state])) {
                        distance = repeat[2];
                        if (r.bit(m.repeat2[state])) distance = std::exchange(repeat[3], repeat[2]);
                        repeat[2] = repeat[1];
                    }
                    repeat[1] = repeat[0];
                    repeat[0] = distance;
                }
                length = m.repeatLength.decode(r, p);
                state = state < 7 ? 8 : 11;
            }
            length += 2;
            const size_t distance = size_t(repeat[0]) + 1;
            if (length > stop - at || distance > place || distance > m_dictionary) return false;
            const uint8_t* from = window + at - distance;
            uint8_t* to = window + at;
            if (distance >= length) memcpy(to, from, length);
            else
                for (size_t i = 0; i < length; i++) to[i] = from[i];
            at += length, place += length;
        }
        m_at = at, m_place = place, m_state = state, m_repeat = repeat;
        return !r.over;
    }

    std::unique_ptr<Stream> m_from;
    std::unique_ptr<Model> m_model;
    std::vector<uint8_t> m_window, m_packed;
    size_t m_dictionary = 0, m_at = 0, m_given = 0;
    uint64_t m_blockBytes = 0, m_place = 0;  // (m_place: bytes since the dictionary began)
    size_t m_checkBytes = 0;
    unsigned m_state = 0;
    int m_lc = 0, m_lp = 0, m_pb = 0;
    std::array<uint32_t, 4> m_repeat{};
    bool m_inStream = false, m_inBlock = false, m_ended = false;
};

}  // namespace

std::unique_ptr<Stream> openXz(std::unique_ptr<Stream> from) { return std::make_unique<Xz>(std::move(from)); }

}  // namespace rt::content
