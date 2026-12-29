// The cutscenes that can be had three ways (scene_remake.h), and the streams each is made of.
#include "scene_remake.h"

namespace rt {
const SceneChoice kSceneList[kSceneChoices] = {
    {"meryl-escape",
     "MERYL GETS AWAY",
     0,
     "p01 p02",
     {{"fugaA", 0x11d18, 0xf938},
      {"fugaB", 0x126d3, 0x101e4},
      {"fuga3", 0x13065, 0x10a6f},
      {"fuga5", 0x137c1, 0x11111}}},
    {"ocelot", "REVOLVER OCELOT", 0, "p03 p04", {{"ocelot", 0x13dbd, 0x1165f}, {"ocelot2", 0x15333, 0x1297a}}},
    {"baker", "KENNETH BAKER", 0, "p04", {{"bakert", 0x188b1, 0x15884}}},
    {"raven-tank", "RAVEN'S TANK", 0, "p06 p07", {{"tanque", 0x1c11c, 0x18b36}, {"tanque3", 0x1cb8a, 0x19468}}},
    {"ninja", "OTACON AND THE NINJA", 0, "p09 p10", {{"ninja3", 0x2004d, 0x1b3c0}, {"ninja4", 0x2117a, 0x1c2e8}}},
    {"meryl-shot", "MERYL IS SHOT", 0, "p16", {{"meryl", 0x2fec5, 0x295c8}}},
    {"tower", "THE TOWER ROOF", 1, "p21", {{"torreA", 0xc300, 0xa96f}, {"torreB", 0xd31f, 0xb794}}},
    {"hind", "THE HIND FALLS", 1, "p26", {{"hind", 0x1002b, 0xe04b}}},
    {"wolf", "WOLF'S FAREWELL", 1, "p29", {{"wolft", 0x11532, 0xf2ed}}},
    {"raven", "VULCAN RAVEN", 1, "p31", {{"raven", 0x17d38, 0x14d1b}, {"ravenB", 0x1d175, 0x19ad4}}},
    {"liquid-ocelot", "LIQUID AND OCELOT", 1, "p34", {{"porta", 0x28671, 0x23e40}}},
    {"jeep", "THE JEEP CHASE", 1, "m45 o45", {{"jipe", 0x3d7d4, 0x36906}, {"jipeB", 0x3f6d1, 0x38407}}},
};
}  // namespace rt
