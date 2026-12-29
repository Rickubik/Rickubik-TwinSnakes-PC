#include "json.h"

#include <cstdlib>
#include <cstring>

namespace rt::content {
namespace {

struct Parser {
    const std::string& s;
    size_t at = 0;

    void space() {
        while (at < s.size() && (s[at] == ' ' || s[at] == '\n' || s[at] == '\r' || s[at] == '\t')) at++;
    }
    bool literal(const char* word) {
        const size_t n = strlen(word);
        if (s.compare(at, n, word)) return false;
        at += n;
        return true;
    }
    void unicode(std::string& to, unsigned c) {
        if (c < 0x80) to += char(c);
        else if (c < 0x800) to += char(0xC0 | c >> 6), to += char(0x80 | (c & 0x3F));
        else if (c < 0x10000)
            to += char(0xE0 | c >> 12), to += char(0x80 | (c >> 6 & 0x3F)), to += char(0x80 | (c & 0x3F));
        else
            to += char(0xF0 | c >> 18), to += char(0x80 | (c >> 12 & 0x3F)), to += char(0x80 | (c >> 6 & 0x3F)),
                to += char(0x80 | (c & 0x3F));
    }
    bool text(std::string& to) {
        if (at >= s.size() || s[at] != '"') return false;
        for (at++; at < s.size(); at++) {
            const char c = s[at];
            if (c == '"') {
                at++;
                return true;
            }
            if (c != '\\') {
                to += c;
                continue;
            }
            if (++at >= s.size()) return false;
            switch (s[at]) {
            case 'n': to += '\n'; break;
            case 't': to += '\t'; break;
            case 'r': to += '\r'; break;
            case 'b': to += '\b'; break;
            case 'f': to += '\f'; break;
            case 'u': {
                if (at + 4 >= s.size()) return false;
                unsigned c16 = unsigned(strtoul(s.substr(at + 1, 4).c_str(), nullptr, 16));
                at += 4;
                if (c16 >= 0xD800 && c16 < 0xDC00 && s.compare(at + 1, 2, "\\u") == 0 && at + 6 < s.size()) {
                    c16 = 0x10000 + ((c16 - 0xD800) << 10) +
                          (unsigned(strtoul(s.substr(at + 3, 4).c_str(), nullptr, 16)) - 0xDC00);
                    at += 6;
                }
                unicode(to, c16);
                break;
            }
            default: to += s[at];
            }
        }
        return false;
    }
    bool value(Json& v, int depth) {
        if (depth > 32) return false;
        space();
        if (at >= s.size()) return false;
        const char c = s[at];
        if (c == '{') {
            v.kind = Json::Object;
            at++;
            space();
            if (at < s.size() && s[at] == '}') return ++at, true;
            while (true) {
                space();
                std::string key;
                if (!text(key)) return false;
                space();
                if (at >= s.size() || s[at++] != ':') return false;
                v.names.push_back(std::move(key));
                v.values.emplace_back();
                if (!value(v.values.back(), depth + 1)) return false;
                space();
                if (at < s.size() && s[at] == ',') {
                    at++;
                    continue;
                }
                return at < s.size() && s[at++] == '}';
            }
        }
        if (c == '[') {
            v.kind = Json::List;
            at++;
            space();
            if (at < s.size() && s[at] == ']') return ++at, true;
            while (true) {
                v.list.emplace_back();
                if (!value(v.list.back(), depth + 1)) return false;
                space();
                if (at < s.size() && s[at] == ',') {
                    at++;
                    continue;
                }
                return at < s.size() && s[at++] == ']';
            }
        }
        if (c == '"') return v.kind = Json::Text, text(v.text);
        if (literal("true")) return v.kind = Json::Bool, v.number = 1, true;
        if (literal("false")) return v.kind = Json::Bool, true;
        if (literal("null")) return true;
        char* end = nullptr;
        v.kind = Json::Number;
        v.number = strtod(s.c_str() + at, &end);
        if (end == s.c_str() + at) return false;
        at = size_t(end - s.c_str());
        return true;
    }
};

}  // namespace

bool Json::parse(const std::string& from, Json& out) {
    Parser p{from};
    out = Json{};
    if (!p.value(out, 0)) return false;
    p.space();
    return p.at == from.size();
}

}  // namespace rt::content
