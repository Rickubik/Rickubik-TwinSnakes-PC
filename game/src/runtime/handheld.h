// Whether a computer is one of the handheld ones, by what its maker wrote in it (SMBIOS: the system's maker, product and
// family; Windows keeps them in the registry, Linux in /sys): the presets then pick what fits its screen and the memory its
// graphics share (settings.cpp handheld). Pure: tests/handheld
#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace rt {

inline bool knownHandheld(std::string_view maker, std::string_view product, std::string_view family) {
    const auto has = [](std::string_view in, std::string_view what) {  // (whatever the case)
        for (size_t i = 0; i + what.size() <= in.size(); i++) {
            size_t k = 0;
            while (k < what.size() && std::tolower((unsigned char)in[i + k]) == std::tolower((unsigned char)what[k]))
                k++;
            if (k == what.size()) return true;
        }
        return false;
    };
    const auto starts = [&](std::string_view in, std::string_view what) {
        return in.size() >= what.size() && has(in.substr(0, what.size()), what);
    };
    if (product == "Jupiter" || product == "Galileo") return true;  // Steam Deck, LCD and OLED
    if (has(product, "ROG Ally") || has(product, "ROG Xbox Ally")) return true;
    if (starts(maker, "LENOVO") && (has(family, "Legion Go") || has(product, "Legion Go"))) return true;
    if (starts(maker, "Micro-Star") && has(product, "Claw")) return true;
    if (starts(maker, "AYANEO") || starts(maker, "AYN") || starts(maker, "ONE-NETBOOK") || starts(maker, "AOKZOE"))
        return true;
    return maker == "GPD" &&
           (starts(product, "G1618") || starts(product, "G1617") || starts(product, "G1619"));  // Win 4, Mini, Max 2
}

}  // namespace rt
