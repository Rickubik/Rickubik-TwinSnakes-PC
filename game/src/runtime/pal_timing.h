// The European edition's timing at 60 Hz, next to config/GGSPA4/timing.txt: what is not one value in one
// instruction. Placed in the translated code by config/GGSPA4/hooks.txt; linked into the PAL module only.
#pragma once
#include "runtime.h"

namespace rt {

// The cutscene streams hold 50 packets a second on this disc, and the game's demo actors count time in packets
// (805A3230: the packets decoded this tick, less one). The life of an actor is written in the stream in packets
// and stays so; every other reader is timed by the code or the scripts, in 60ths of a second, and gets its count
// from demoCount60.
void demoTickNext(u32 owner);   // the stream player's tick begins
u32 demoCount60(u32 packets);   // the 60ths of a second this tick stands for, less one
// The count for the actors' lives. A 60-pose stream (cut60_route.h) has the disc's packets and others between them,
// about 100 a second, and the lives as on the disc: while one plays, the disc's packets.
u32 demoCountDisc(u32 packets);

// Three scenes played by frame number through a jump table: the 60 Hz frame to this edition's entry for it (any
// other frame: past the table, as there)
u32 palSceneFrameA(u32 frame);  // 7F423104
u32 palSceneFrameB(u32 frame);  // 7F428580
u32 palSceneFrameC(u32 frame);  // 7F429130

}  // namespace rt
