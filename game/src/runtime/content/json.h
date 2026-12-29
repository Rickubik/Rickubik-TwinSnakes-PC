// Just enough JSON for the server's lists (dados.json): objects, arrays, strings and numbers
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rt::content {

struct Json {
    enum Kind { Null, Bool, Number, Text, List, Object } kind = Null;
    double number = 0;
    std::string text;
    std::vector<Json> list;
    std::vector<std::string> names;  // (an object: its fields' names and values)
    std::vector<Json> values;

    const Json& operator[](const char* name) const {
        static const Json none;
        for (size_t i = 0; i < names.size(); i++)
            if (names[i] == name) return values[i];
        return none;
    }
    // a number of bytes: 0 for what is none (up to 2^53 a double has every whole number)
    uint64_t size() const { return kind == Number && number > 0 && number < 9007199254740992.0 ? uint64_t(number) : 0; }

    static bool parse(const std::string& from, Json& out);
};

}  // namespace rt::content
