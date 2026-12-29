// cl /std:c++20 /EHsc /I game/src/runtime tests/handheld/handheld_test.cpp
#include "handheld.h"

#include <cstdio>

int main() {
    static const struct {
        const char *maker, *product, *family;
        bool is;
    } kAll[] = {
        {"Valve", "Jupiter", "Aerith", true},
        {"Valve", "Galileo", "Sephiroth", true},
        {"ASUSTeK COMPUTER INC.", "ROG Ally RC71L_RC71L", "ROG Ally", true},
        {"ASUSTeK COMPUTER INC.", "ROG Ally X RC72LA_RC72LA", "ROG Ally", true},
        {"ASUSTeK COMPUTER INC.", "ROG Xbox Ally RC73YA_RC73YA", "ROG Xbox Ally", true},
        {"asustek computer inc.", "rog ally rc71l_rc71l", "", true},
        {"LENOVO", "83E1", "Legion Go 8APU1", true},
        {"LENOVO", "83L3", "Legion Go S 8APU1", true},
        {"Micro-Star International Co., Ltd.", "Claw A1M", "Claw", true},
        {"AYANEO", "AYANEO 2S", "", true},
        {"ONE-NETBOOK", "ONEXPLAYER F1", "", true},
        {"GPD", "G1618-04", "", true},
        // and what is none
        {"ASUSTeK COMPUTER INC.", "ROG Zephyrus G14 GA402XZ", "ROG Zephyrus G14", false},
        {"ASUS", "System Product Name", "To be filled by O.E.M.", false},
        {"LENOVO", "82WQ", "Legion Pro 7 16IRX8H", false},
        {"LENOVO", "83DE", "Legion 7 16IRX9", false},
        {"Micro-Star International Co., Ltd.", "MS-7C91", "", false},
        {"Micro-Star International Co., Ltd.", "Raider GE78", "GE", false},
        {"GPD", "P2 MAX", "", false},
        {"Someone", "Claw A1M", "", false},
        {"Gigabyte Technology Co., Ltd.", "X670E AORUS MASTER", "X670 MB", false},
        {"", "", "", false},
        {"ROG Ally", "", "", false},
    };
    int bad = 0, done = 0;
    for (const auto& a : kAll) {
        done++;
        if (rt::knownHandheld(a.maker, a.product, a.family) != a.is)
            bad++, printf("FAILS: %s, %s, %s: wanted %d\n", a.maker, a.product, a.family, int(a.is));
    }
    printf("%d checks, %d bad\n", done, bad);
    return bad ? 1 : 0;
}
