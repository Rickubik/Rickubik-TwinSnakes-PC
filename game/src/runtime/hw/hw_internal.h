// What the console's devices share: the bus, interrupts and video (hw.cpp), the disc drive and the pads' line (hw_disc_pads.cpp),
// the memory cards and the other EXI devices (hw_card.cpp), and the DSP, ARAM and audio interface (hw_audio.cpp).
#pragma once
#include "cut60_route.h"
#include "../savestate.h"
#include "game_id.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <bit>
#include <iterator>
#include <atomic>
#include <ctime>
#include <mutex>
#include <set>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
#include <unordered_map>
#include "../code_patch.h"
#include "../os.h"
#include "../mods.h"
#include "../achievements.h"
#include "../camera.h"
#include "../realtime_codec.h"
#include "../runtime.h"
#include "../file_mods.h"
#include "../settings.h"
#include "../file_mods.h"
#include "../card_image.h"
#include "../save_sync.h"
#include "../dev_saves.h"
#include "../scene_sound.h"
#include "../vr/vr.h"
#include <SDL3/SDL_filesystem.h>
#include "gx_fifo.h"
#include "ax_dsp.h"
#include "musyx_dsp.h"

namespace rt {
extern void (*g_eventHandlers[EV_COUNT])();
void siPollAll();
void cardFlushAll();
void cardSyncTick();
void cardDevTick();
extern double s_audioSpeed;
extern bool s_audioMute;
extern double s_dvdBoost;
void setAudioSpeed(double speed, bool mute);
u32 viRetraceCount();
extern std::atomic<bool> s_discChosen;
void startDiscChange();                 // (the DI, below)
extern u32 di[0x10];
enum { DISR = 0, DICVR, DICMD0, DICMD1, DICMD2, DIMAR, DILEN, DICR, DIIMM, DICFG };
extern u32 s_diPendingErr;
extern const bool s_dvdLog;
void diUpdateIrq();
extern u8 s_ramAudioKind[0x02000000 >> 8];
extern u8 s_aramAudioKind[0x01000000 >> 8];
void markRamAudio(u32 mar, u32 len, int kind);

struct DiOp {
    bool active = false;
    u32 cmd0 = 0, off = 0, len = 0, mar = 0;
};
extern DiOp s_diOp;

void onDi();
extern int s_diWant;
extern int s_coverStep;
void onDiCover();
void wantDisc(int number);
u32 diRead(u32 off);
void diWrite(u32 off, u32 v);
extern u32 si[0x40];
extern PadState s_pad[4];
u32 siRead(u32 off);
void siWrite(u32 off, u32 v);

// =======================================================================================
// EXI: memory card in slot A, IPL ROM / RTC / SRAM
// =======================================================================================
struct ExiChan {
    u32 csr = 0, mar = 0, len = 0, cr = 0, data = 0;
};
extern ExiChan exi[3];
extern u8 s_sram[64];
struct IplDev {
    bool haveCmd = false;
    u32 cmd = 0;
    u32 pos = 0;
};
extern IplDev s_ipl;

void sramInit();

// --- memory card (EXI channel 0/1, device 0) ---------------------------------------------
// A Memory Card 59 (4 Mbit, 8 KiB sectors) behind the flash command set the SDK's CARD
// library speaks. The image is a raw dump of the card (the same layout as Dolphin's .raw).
// It reports itself unlocked, so the SDK skips the DSP-assisted unlock handshake.
struct MemCard {
    bool present = false;
    std::vector<u8> data;
    std::string path;
    u32 id = 0x00000004;  // size 4 Mbit; latency index 0 (4 bytes); sector size index 0 (8 KiB)
    u8 status = 0x41;  // ready | unlocked
    bool irqEnabled = false;
    // the transfer since the last chip select
    u32 pos = 0;
    u8 cmd = 0;
    u8 args[5] = {};
    u32 addr = 0;
    u32 dirtyLo = ~0u, dirtyHi = 0;
    FILE* file = nullptr;  // the image, open for the whole session
    bool detached = false;  // a save was imported into the file: the game's writes stay in memory
    u64 generation = 0;  // bumped by every write (cardLangView)
    const u8* readFrom = nullptr;  // where a read array command reads (the image, or its language view)
};
extern MemCard s_card[2];

void cardSyncStart(const std::string& path);
void cardInit(int slot, const std::string& path);
void cardDevLeaveView();
std::string cardImagePath(int slot);
void cardSyncSram(int slot);
u32 exiRead(u32 off);
void exiWrite(u32 off, u32 v);
extern u32 ai[4];
extern u16 dsp[0x20];
extern std::vector<u8> s_aram;
extern u32 s_mailToDsp;
extern bool s_mailToDspFull;
extern std::vector<u32> s_mailsFromDsp;
extern u32 s_mailOut;
extern bool s_mailOutValid;
enum class DspState { Reset, Rom, BootParams, Ucode };
extern DspState s_dspState;
extern u32 s_bootParams[16];
extern int s_bootParamIdx;
struct AiDma {
    bool on = false;
    u32 addr = 0, blocks = 0;
};
extern AiDma s_aiDma;

extern u64 s_aramDoneTb;
void onAram();
extern u64 s_aiDue;
void onAi();
u16 dspRead(u32 off);
void dspWrite(u32 off, u16 v);
extern u64 s_aiCountBaseTb;
extern u32 s_aiCountBase;
void onAiCount();
u32 aiRead(u32 off);
void aiWrite(u32 off, u32 v);
void piSetIrq(u32 bits, bool on);

}  // namespace rt
