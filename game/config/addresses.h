// The game's addresses the runtime names itself, all of them here: its code has none loose (tests/structure.py). Those
// found by name are in config/<edition>/symbols.txt (gameSym), those of the VR Missions in vr_addresses.inc.
#pragma once

#include <cstdint>

namespace rt::addr {

// ---- the console's system, at the start of memory, the same for every GameCube program
constexpr uint32_t kBootMagic = 0x80000020;
constexpr uint32_t kBootVersion = 0x80000024;
constexpr uint32_t kMemorySize = 0x80000028;
constexpr uint32_t kConsoleType = 0x8000002C;
constexpr uint32_t kArenaLow = 0x80000030;
constexpr uint32_t kArenaHigh = 0x80000034;
constexpr uint32_t kFileTable = 0x80000038;  // the disc's FST in memory
constexpr uint32_t kFileTableMax = 0x8000003C;
constexpr uint32_t kVideoMode = 0x800000CC;
constexpr uint32_t kAramSize = 0x800000D0;
constexpr uint32_t kCurrentContext = 0x800000D4;  // OSCurrentContext
constexpr uint32_t kThreadList = 0x800000DC;      // the first thread
constexpr uint32_t kDebugMonitor = 0x800000EC;
constexpr uint32_t kSimulatedMemory = 0x800000F0;
constexpr uint32_t kBi2 = 0x800000F4;
constexpr uint32_t kBusClockWord = 0x800000F8;
constexpr uint32_t kCpuClockWord = 0x800000FC;
constexpr uint32_t kVectors = 0x80000100;     // the exception vectors, to 80001800
constexpr uint32_t kDsiVector = 0x80000300;
constexpr uint32_t kLastVector = 0x80001000;  // nothing reads it once the system has started
constexpr uint32_t kFreeLow = 0x80001800;     // free in this game, to kHandlers
constexpr uint32_t kFreeText = 0x80002F00;    // its last 256 bytes: the Options screen's help line
constexpr uint32_t kHandlers = 0x80003000;    // the table of exception handlers
constexpr uint32_t kMem1End = 0x81800000;     // 24 MiB
constexpr uint32_t kMem1EndCharacter = 0x81B80000;
constexpr uint32_t kMem1EndMissions = 0x82000000;

// ---- the game's memory, near enough the same in every edition
constexpr uint32_t kMainText = 0x80003100;    // main.dol's code, to kMainTextEnd
constexpr uint32_t kMainTextEnd = 0x80062240;
constexpr uint32_t kMainDataEnd = 0x80280000;
constexpr uint32_t kModuleText = 0x7F0080EC;  // the module's code (its end: symbols.txt, ModuleTextEnd)
constexpr uint32_t kGameData = 0x80500000;
constexpr uint32_t kHeaps = 0x80600000;
constexpr uint32_t kMemcpy = 0x8000519C;
constexpr uint32_t kKoreanLetters = 0x801B7400;  // the Korean disc's letters (the build's own shift taken off)

// ---- the camera mod's program, in a cave of the main program's, the same on every disc
constexpr uint32_t kCameraMod = 0x80004C20;
constexpr uint32_t kCameraModBack = 0x800045DC;    // its b back into C_MTXLookAt
constexpr uint32_t kCameraModPitch = 0x80003940;   // its pitch's sine and cosine as it starts
constexpr uint32_t kCameraModMode = 0x80004D8C;    // 0: its camera; anything else: the game's
constexpr uint32_t kCameraModAside = 0x80004D94;   // it does not drive this picture, by its own reasons
constexpr uint32_t kCameraModFar = 0x80004DCC;     // how far a camera of the game's may look before it is a scene's
constexpr uint32_t kCameraModLow = 0x80004CBC;     // under how low a ceiling it gives the picture to the game's
constexpr uint32_t kCameraModCells = 0x80004E1C;   // the holding cells' share
constexpr uint32_t kCameraModTaken = 0x800047E4;   // its andis. on his status: an action of the game's own, whose picture it leaves alone

// ---- the graphics library in the European main program (hle_memory_card.cpp adds the other discs' shift)
constexpr uint32_t kGXBegin = 0x80042458;
constexpr uint32_t kGXSetTevDirect = 0x80044C2C;
constexpr uint32_t kGXSetTevColorIn = 0x80044E64;
constexpr uint32_t kGXSetTevAlphaIn = 0x80044EA8;
constexpr uint32_t kGXSetTevColorOp = 0x80044EEC;
constexpr uint32_t kGXSetTevAlphaOp = 0x80044F54;
constexpr uint32_t kGXSetTevKColor = 0x800450B4;
constexpr uint32_t kGXSetTevKColorSel = 0x80045128;
constexpr uint32_t kGXSetTevSwapMode = 0x800451E0;
constexpr uint32_t kGXSetTevSwapModeTable = 0x80045228;
constexpr uint32_t kGXSetTevOrder = 0x80045378;
constexpr uint32_t kGXSetNumTevStages = 0x80045514;
constexpr uint32_t kGXSetBlendMode = 0x80045884;
constexpr uint32_t kGXGetFifoPtrs = 0x800410FC, kGXGetFifoPtrsCaller = 0x8004DC04;  // (diagnosis: gx_fifo.cpp)

// ---- the codec's renderer, for diagnosis (Europe)
constexpr uint32_t kRenderList = 0x80583990;  // its first object, how many, its last
constexpr uint32_t kRenderWords = 0x80588000, kCameraRecord = 0x80596CFC, kStageWords = 0x80556C00;

// ---- per edition
#if defined(MGSTT_REGION_PAL)
constexpr uint32_t kResidentInit = 0x7F0FE528, kResidentTop = 0x805718A4;  // what is kept from one area to the next
constexpr uint32_t kStrandTick = 0x7F19B114;                               // the bandana's tails
constexpr uint32_t kMailBoxes = 0x8056F570;                                // the actors' messages
constexpr uint32_t kResetRead = 0x8004E74C;                                // what the scheduler calls after each actor
constexpr uint32_t kObjectSetup = 0x7F2C84B8, kObjectBefore = 0x7F12AE88;  // the renderer, before each object
constexpr uint32_t kScriptOption = 0x7F0FA3BC;                             // a script command's option, by its letter
constexpr uint32_t kLoadCommand = 0x7F011878, kOtherDiscCommand = 0x7F011AD0, kLoadWord = 0x80556C90;
#else
#if defined(MGSTT_REGION_JAPAN)  // (Korea runs the same module)
constexpr uint32_t kResidentInit = 0x7F3CA6D0, kResidentTop = 0x805ACC14;
constexpr uint32_t kStrandTick = 0x7F301EA0;
constexpr uint32_t kMailBoxes = 0x805AA8E0;
constexpr uint32_t kObjectSetup = 0x7F1DEEA0, kObjectBefore = 0x7F3BA5A0;
constexpr uint32_t kScriptOption = 0x7F3C67F4;
#else
constexpr uint32_t kResidentInit = 0x7F3CA528, kResidentTop = 0x805ACC04;
constexpr uint32_t kStrandTick = 0x7F301D2C;
constexpr uint32_t kMailBoxes = 0x805AA8D0;
constexpr uint32_t kObjectSetup = 0x7F1DED48, kObjectBefore = 0x7F3BA3F8;
constexpr uint32_t kScriptOption = 0x7F3C664C;
#endif
constexpr uint32_t kResetRead = 0x8004DCDC;
constexpr uint32_t kLoadCommand = 0x7F0190E0, kOtherDiscCommand = 0x7F019338, kLoadWord = 0x80556CC0;
#endif

}  // namespace rt::addr
