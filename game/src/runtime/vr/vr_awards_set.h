// VR Missions: the port's own achievements (vr_awards.inc) as their words in a language and their pictures.
#pragma once
#include <string>

#include "vr_awards.h"
#include "vr_awards_art.h"

namespace rt::vraw {

#include "vr_awards.inc"

constexpr unsigned kFirst = 91000000;  // an achievement's id is so many on from its number: no site gives such ids
constexpr unsigned kEvery = kFirst + 999;  // kept once all of them are had

inline std::string filled(std::string s, const char* mark, const std::string& with) {
    for (size_t at = 0; (at = s.find(mark, at)) != std::string::npos; at += with.size()) s.replace(at, 3, with);
    return s;
}
inline std::string words(const Own& o, Phrase which, int language) {
    const auto name = [&](Name n) { return n == nNone ? std::string() : std::string(kNames[n].t[language]); };
    std::string s = kPhrases[which].t[language];
    s = filled(s, "{m}", name(o.m)), s = filled(s, "{x}", name(o.x)), s = filled(s, "{p}", name(o.p));
    return filled(filled(s, "{w}", name(o.w)), "{n}", std::to_string(o.many));
}

inline Pen drawing(Drawing which) {
    Pen p;
    switch (which) {
    case aCube: art::cube(p); break;
    case aSneak: art::eyes(p), art::steps(p, 14); break;
    case aSneakGun: p.at(26, 2, .7f), art::pistol(p), p.at(0, 34, .62f), art::eyes(p); break;
    case aSocom: art::pistol(p); break;
    case aFamas: art::rifle(p); break;
    case aGrenade: art::grenade(p); break;
    case aClaymore: art::claymore(p); break;
    case aC4: art::charge(p); break;
    case aNikita: art::nikita(p); break;
    case aStinger: art::stinger(p); break;
    case aPsg1: art::sniper(p); break;
    case aSneakAll:
    case aWeaponAll:
    case aAdvancedAll:
    case aSpecialAll: art::goal(p); break;
    case aRun: art::stairs(p); break;
    case aVariety: art::dice(p); break;
    case aPuzzle: art::puzzle(p); break;
    case aMystery: art::glass(p); break;
    case aNgSelection: art::clapper(p); break;
    case aNinjaGroup: art::sword(p); break;
    case aVs12: art::twelve(p); break;
    case aMinTarget: p.at(3, 4, .82f), art::target(p), art::watch(p, 76, 73, .5f); break;
    case aMinEnemy: p.at(3, 4, .82f), art::trooper(p), art::watch(p, 76, 73, .5f); break;
    case aRecord: art::watch(p, 42, 50, .95f), p.three(82, 24, 71, 42, 93, 42).box(82, 50, 4, 10); break;
    case aWatch: art::watch(p, 50, 48, 1.1f); break;
    case aFox: art::fox(p); break;
    case aOcelot: art::cylinder(p); break;
    case aMantis: art::mask(p); break;
    case aFour:
        p.at(4, 4, .46f), art::band(p), p.at(50, 4, .46f), art::fox(p), p.at(4, 50, .46f), art::cylinder(p),
            p.at(50, 50, .46f), art::mask(p);
        break;
    }
    return p;
}
inline Tint tint(const Own& o) {
    switch (o.m) {
    case nSneaking: return {96, 226, 128};
    case nWeapon: return {255, 176, 56};
    case nAdvanced: return {255, 96, 64};
    case nSpecial: return {178, 128, 255};
    default: break;
    }
    switch (o.art) {
    case aCube: return {255, 208, 92};
    case aRun: return {72, 206, 255};
    case aRecord:
    case aWatch: return {164, 216, 255};
    case aFox: return {116, 158, 214};
    case aOcelot: return {214, 170, 110};
    case aMantis: return {232, 104, 190};
    default: return {240, 232, 214};
    }
}
inline std::vector<std::uint8_t> picture(const Own& o, int n, bool had) {
    return picture(n, drawing(o.art), tint(o), o.number, o.mark == mClock, o.m == nAdvanced, had);
}

}  // namespace rt::vraw
