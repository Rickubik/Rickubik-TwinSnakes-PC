// Which edition of Twin Snakes a disc image is, and which of its two discs: for the programs that start the game's
// (unified/host_linux.cpp, android/start.cpp). As main.cpp's discConfigName.
#pragma once
#include <cstdint>
#include <string>

#include "disc_image.h"

namespace disc {

struct Edition {
    std::string config, error;  // config/<config>; or why the image will not do
    int number = -1;            // 0: disc 1
};

inline Edition edition(const std::string& path) {
    Edition d;
    std::string err;
    const auto image = open(path, err);
    uint8_t header[8] = {};
    if (!image || !image->read(0, header, sizeof header)) {
        d.error = "cannot read it as a disc image (.iso, .gcm, .rvz, .wia, .gcz)" + (err.empty() ? "" : ": " + err);
        return d;
    }
    const std::string id(reinterpret_cast<const char*>(header), 6);
    std::string dol;
    if (id != "GGSEA4" && id != "GGSPA4" && id != "GGSJA4") d.error = "it is not Metal Gear Solid: The Twin Snakes";
    else if (header[7] != 0) d.error = "it is another revision of the disc: MGSTT was made from revision 0";
    else if (header[6] > 1) d.error = "its disc number is not valid";
    else if (!readDol(*image, dol, err)) d.error = "the image is incomplete or damaged";
    if (!d.error.empty()) return d;
    d.number = header[6];
    d.config = id;
    if (id == "GGSJA4") {  // (the Korean patch: told by its main.dol)
        uint64_t h = 0xCBF29CE484222325ull;
        for (const char c : dol) h = (h ^ uint8_t(c)) * 0x100000001B3ull;
        if (h == 0x27F71E462A5E1335ull) d.config = "GGSJA4-KO";
    }
    return d;
}

}  // namespace disc
