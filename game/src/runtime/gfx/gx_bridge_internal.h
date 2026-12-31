#pragma once
// The GX bridge's parts: what gx_bridge.cpp and the parts' .cpp files share. What one part keeps to
// itself stays in it.
#include "../bytes.h"
#include "../sysinfo.h"
#include "../realtime_codec.h"
#include "codec_hud.h"
#include "gx_bridge.h"

#include "../discord_presence.h"
#include "loading_scene.h"
#include "scene_end.h"
#include "../scene_library.h"

#include <aurora/aurora.h>
#include <aurora/event.h>
#include <aurora/gfx.h>
#include <aurora/gfx.hpp>
#include <dolphin/gx/GXStruct.h>
#include <aurora/texture.hpp>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>
#include <xxhash.h>

#include <atomic>
#include <dolphin/gx/GXAurora.h>
#include <dolphin/gx/GXCommandList.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <tuple>
#include <mutex>
#include <string>
#include <initializer_list>
#include <unordered_map>
#include <unordered_set>

#include "../../../extern/aurora/lib/dolphin/vi/vi_internal.hpp"
#include "../../../extern/aurora/lib/gx/fifo.hpp"
#include "../../../extern/aurora/lib/gfx/recording.hpp"
#include "../../../extern/aurora/lib/webgpu/gpu.hpp"

#if defined(_WIN32)
// user32 SetWindowPos without pulling <windows.h> into this file (its macros clash with GX names).
extern "C" __declspec(dllimport) int __stdcall SetWindowPos(void*, void*, int, int, int, int, unsigned);
extern "C" __declspec(dllimport) long long __stdcall GetWindowLongPtrW(void*, int);
extern "C" __declspec(dllimport) long long __stdcall SetWindowLongPtrW(void*, int, long long);
extern "C" __declspec(dllimport) int __stdcall GetSystemMetrics(int);
extern "C" __declspec(dllimport) int __stdcall ShowWindow(void*, int);
#endif
#include "../achievements.h"
#include "../hw/gx_fifo.h"
#include "../audio.h"
#include "../hotkeys.h"
#include "../mods.h"
#include "tex_dump.h"
#include "../runtime.h"
#include "../savestate.h"
#include "../settings.h"
#include "../title_exit.h"

extern "C" void AuroraCardPacketNoPresent();

namespace rt::gfx {
namespace gx_impl {}  // namespace gx_impl
using namespace gx_impl;
}  // namespace rt::gfx

namespace rt::gfx {
namespace fifo = aurora::gx::fifo;
extern "C" void aurora_set_present_hook(void (*hook)());
extern "C" void aurora_set_pre_present_hook(void (*hook)());  // (our Aurora frame.cpp: the present pacer)
extern "C" void aurora_set_present_filter(bool (*filter)());  // (our Aurora frame.cpp)
void discScreenNoteTexture(const u8* data, u32 bytes);  // (intro4k.cpp: the disc change screen's logo)
}  // namespace rt::gfx

namespace rt::gfx::gx_impl {
void gpuLogStart();  // (gx_frames.cpp: MGSTT_GPU_LOG)
extern bool s_inFrame;
extern u64 s_lastFrameTb;
extern u64 s_frames;
extern u32 s_codecFaceTexAt;
bool codecOverlayTexture(u32 addr);
extern u64 s_vblanks;
extern u32 s_frameDraws;
extern bool s_hasDisplayCopy;
extern bool s_topCopied;
extern std::string s_skyFrameNote;
extern bool s_skyFrameOdd;
extern int s_skyFrameMains;
extern bool s_efbFresh;
extern u64 s_recopies;
extern u32 s_lastPictureDest;
extern u32 s_lastPictureFlips;
extern u32 s_hiddenRun;
extern u64 s_hiddenRuns;
extern u32 s_lastCopyClear;
extern u32 s_drawsAtLastCopy;
extern bool s_greyHeld;
extern bool s_hiddenRunInPlay;
extern u32 s_frameWorldDraws;
extern u32 s_xfbLines;
extern u32 s_bpMask;
extern u32 s_bp[256];
extern u32 s_captionColourRA;
extern u32 s_captionColourBG;
extern u32 s_vcdLo;
extern u32 s_vcdHi;
extern u32 s_vatA[8];
extern u32 s_vatB[8];
extern u32 s_vatC[8];
extern u32 s_cpMtxA;
extern float s_xfMtx[256];
extern std::bitset<256> s_bpValid;
extern u32 s_cp[256];
extern std::bitset<256> s_cpValid;
constexpr u32 kXfShadow = 0x1058;  // XF memory (matrices, lights) and registers
extern u32 s_xfMem[kXfShadow];
extern u16 s_xfBlock[kXfShadow];
struct Array {
    u32 base = 0;  // physical
    u32 stride = 0;
    u32 sentSize = 0;  // size Aurora has; 0 = not sent since the base changed
};
extern Array s_arrays[16];
struct TexMap {
    u64 frame = ~0ull;  // frame the map was last sent
    u32 tlutSlot = ~0u, tlutId = 0;  // a palette texture's Aurora palette slot and its object, as sent
};
extern TexMap s_tex[8];
extern u8 s_texDirty;  // the maps whose registers were written since they were sent, a bit each
extern u32 s_tlutEpoch;  // goes up with every palette loaded, and every one given a slot of Aurora's
struct TlutLoad {
    u32 addr = 0, entries = 0;
    // The palette's contents, hashed once after the load (bindTlut). The hardware copies a palette
    // into TMEM when it is loaded: draws until the next load use that copy, so neither does memory
    // changed since then count. Hashing at every draw cost the dock ~7 ms a frame on a Steam Deck
    // (~7,500 draws, each binding its palettes again).
    u64 hash = 0;
    bool hashed = false;
};
extern std::unordered_map<u32, TlutLoad> s_tlutLoads;
struct TlutSlot {
    u32 tmem = ~0u, fmt = 0, addr = 0, entries = 0, id = 0;
};
extern TlutSlot s_tlutSlots[16];
extern u32 s_tlutNext;
extern std::unordered_map<u64, u32> s_tlutIds;
extern u32 s_nextTlutId;
void aur(u16 sub);
extern u64 s_lastPollTb;
extern bool s_pauseRequested;
extern bool s_paused;
void pollEvents();
void loadingFrame();
void loadingWait();
void precompileShaders();
bool launcherWanted(int argc, char** argv);
void runLauncher();
extern bool s_testClear;
extern bool s_xfb;
extern bool s_copyLog;
extern bool s_gxThread;
void gpSync();
void ensureFrame();
void presentPace();
bool presentFilter30();
bool presentPaceOn();
void tileFrameEnd();
void msaaCheckFrame(u64 frames);  // (below: the 4x MSAA start check)
void endFrame();
void pauseLoop();
extern u64 s_arraySends;
extern u64 s_arrayBytes;
void sendArray(u32 n, u32 need);
u32 compSize(u32 fmt);
void prepareArrays(const u8* p);
void vertexFormatChanged(u32 formats);  // a VCD or VAT register has another value: the formats it is of, a bit each
u32 texRegBase(u32 map);
// Texture identity for Aurora's cache: one object id per (address, size, format, mips), and a
// version that changes when the texture's bytes do (hashed at most once per frame).
struct TexInfo {
    u32 id = 0, version = 0;
    u64 hash = 0, frame = ~0ull;
    u64 hashTb = 0;  // when the contents were last hashed
};
extern std::unordered_map<u64, TexInfo> s_texInfo;
u32 texelBits(u32 fmt);
// EFB copy destinations. Their contents live on the GPU (Aurora's copy textures, keyed by the
// destination's host pointer), not in guest memory, and Aurora samples the copy for any texture
// at that address - also after the game put other textures there: the Millennium Falcon's
// cockpit (The Asteroid Field) drew scraps of a rendered frame, or nothing, after the space slug
// cinematic. What the memory held at the copy is hashed; a texture read from there once it
// changed, with another size or texel depth than the copy, is what the game loaded there: the
// copy is dropped and the address is an ordinary texture again (Dolphin's texture cache drops
// its EFB copies the same way). Memory changes alone are not enough: guest memory does not
// hold what the hardware's copies would have written there (display copies never reach it),
// and leaving SELECT GAME the game draws a 640x452 texture at the second XFB's address, where
// it made a 640x450 copy at boot before filling memory with junk (that junk showed, full
// screen). Display copy destinations therefore always keep their copy.
struct CopyDest {
    u32 bytes = 0;  // the largest copy made there, in memory
    u32 w = 0, h = 0, bits = 0;  // the last copy: texels and bits a texel
    u64 hash = 0;  // of those bytes in guest memory, at the last copy
    u64 checked = ~0ull;  // frame of the last comparison
};
extern std::unordered_map<u32, CopyDest> s_copyDests;
extern std::unordered_set<u32> s_dispDests;
u32 textureBytes(u32 fmt, u32 w, u32 h, u32 levels);
// label memory can be reused inside one host frame or the 60 Hz hash interval.
// Keep the throttle for large gameplay textures; inspect these small title/options labels at each bind.
// MGSTT_MENU_TEX_LIVE=0 restores the old throttle. Trace alone observes a stale change without adopting it.
bool optionsScreenUp();
void textureIdentity(u32 addr, u32 image0, bool mips, u32 levels, const u8* host, u32& id, u32& version);
void prepareTextures();
void prepareCopy(u32 cp);
extern FILE* s_dump;
extern u64 s_dumpFrame;
extern u64 s_dumpCount;
extern u64 s_dumpAtTb;
extern std::vector<u64> s_dumpTimes;
extern u64 s_dumpLast;
// indexed XF loads seen in the dump: their memory is printed again when the dump closes, to
// compare what the GP read with what the CPU had written by the end of the frame
struct DumpedLoad {
    u32 addr, words;
};
extern std::vector<DumpedLoad> s_dumpLoads;
void dumpCommand(const u8* p, u32 len);
extern u32 s_xfVp[6];
extern u8 s_viewportWords;
extern u32 s_xfProj[7];
bool codecOverlayTexture(u32 addr);
extern u8 s_projectionWords;
inline bool projectionKnown() { return s_projectionWords == 0x7F; }
extern s32 s_boxOffX;
extern s32 s_boxOffY;
extern float s_projShiftX;
extern float s_projShiftY;
extern float s_vpSent[6];
float asFloat(u32 b);
u32 asBits(float f);
extern bool s_boxBiasSent;
void bpFull(u32 v);
void sendScissor();
void sendViewport();
struct OrthoAdjustment {
    float scaleX = 1.f, scaleY = 1.f, shiftX = 0.f, shiftY = 0.f;
};
void sendProjection(float shiftX = 0.f, bool mirror = false, float axis = 0.f,
                    const OrthoAdjustment* adjustment = nullptr);
// The targeting computer (cockpit view, Y) draws its orange screen as a 2D quad in 640x480
// screen units at corners the game projected from 3D with the camera's own projection, which
// widescreen already made wide: those are positions on the widened screen, and Aurora's 4:3
// layout for 2D squeezed the quad a second time (the screen came out narrower than its frame by
// the widening, and the targets it shows did not line up). hle_TargetingPass brackets that
// drawing with a BP write to an unused register (never forwarded); orthographic draws in
// screen units (not the identity projection: the centered reticle diamond keeps its shape)
// inside it go to Aurora as screen space (GX_AURORA_SET_SCREEN_SPACE_2D).
constexpr u8 kScreenSpaceMarker = 0x7E;
constexpr u32 kScreenSpaceMagic = 0x5C5200;
// hle_OverlayDraw's bracket: the game's 2D overlay pass (the radar's box, the first-person tint
// and head shadow, the crawl view's dark ring). Its ring quads (ringKind) go to Aurora as screen
// space - one layer stretched to the screen's width, not 64 HUD pieces laid out one by one - or
// are dropped (kDropMagic: the setting crawl_shade off; the GX state they set still goes through).
// The rest of the pass keeps the usual 2D treatment.
constexpr u32 kScreenSpaceAllMagic = 0x5C5220;
constexpr u32 kDropMagic = 0x5C5230;
// The live Codec: around each object of the codec's own in the game's 2D list (realtime_codec.cpp realtimeCodecObject).
// The game's HUD is in the same list, between them.
constexpr u32 kCodecObjectMagic = 0x5C5240;
extern bool s_codecObject;  // the draws that come now are the codec's
extern u64 s_codecObjectFrame;  // the last frame that had one
extern bool s_dropWindow;
extern bool s_ringDraw;
extern bool s_scopeDraw;
extern u32 s_scopeDraws;
extern u32 s_scopeSeenAt;
extern u32 s_maskDraws;
extern u32 s_maskSeenAt;
extern u32 s_ringDraws;
extern std::atomic<u32> s_ringSeenAt, s_shownXfb;
extern bool s_screenSpaceWindow;
extern bool s_screenSpaceAllWindow;
int ringKind(const u8* p, u32 len);
void pushMaskSides(u8* q);
void pushScopeOuter(u8* q);
constexpr u32 kRingQuadsMin = 16;  // ring quads in one pass: the crawl view (it draws 64)
extern u32 s_codecSnapshotAddr;
extern u32 s_codecSnapshotImage;
extern u32 s_codecTextureId;
extern u32 s_codecTextureVersion;
bool preIntroFeedbackSkip(const u8* p);
bool preIntroFogBackdrop(const u8* p, u32 len);
bool samplesCodecSnapshot();
void codecLayerStart();
bool drawExtent(const u8* p, u32 len, float& minX, float& maxX, float* minY, float* maxY, bool ownMatrix);
bool gameSaveGlassOn();  // gx_menus.cpp: the save list in play in the codec's green glass
void gameSaveBackdrop(float x0, float x1, float y0, float y1, float alpha);
void codecFaceNote();
void codecLayerLog(const u8* p, u32 len);
bool gamesOwnDraw();  // (a draw of the game's own between the live call's pieces)
bool codecLayerHidden();  // (the live call frozen by a chase: its pieces left out this frame)
bool codecLayerClip(const u8* p, u32 len);
void codecNativeNote();  // the game's Codec screen drew its frozen picture this frame
bool codecCenterClip(const u8* p, u32 len);  // (setting codec_center: the panel in the middle, no text box)
void screenSpace2D();
// Cutscene movies are quads in the 3D scene that cover the game's own view with some margin. A
// wider screen (or, for a letterboxed cinematic, a narrower one) showed the scene past their
// edges. hle_CutsceneVideoDraw brackets their drawing with BP writes to the unused register the
// targeting computer uses (another magic value); draws inside go to Aurora with
// GX_AURORA_SET_FILL_SCREEN: edges that stop inside the screen move out to it. The NDC shift a
// scissor box offset put into the projection (two-pass frames: sendProjection) goes along, so
// the frame's edges count, not the pass's.
constexpr u32 kFillMagic = 0x5C5210;
extern bool s_fillWindow;
extern bool s_fillSent;
extern u8 s_screenSpaceSent;
void fillScreen();
bool skipDraw(u8 op);
extern bool s_menuTiling;
struct TileTex {
    u64 lastFrame;
};
extern std::unordered_map<u64, TileTex> s_tileTex;
extern std::vector<u64> s_tileRun;
extern u32 s_tileRunLast;
extern bool s_tileRunOk;
extern bool s_seamPending;
int tileCopies();
void tileDraw(const u8* p, u32 len);
bool isTileDraw();
void seamBlend();
void blackFill();
bool skyNightActive();
void skyAfterDraw(const u8* p, u32 len);
extern SceneEnd s_sceneEnd;  // (gx_commands.cpp)
void snowBeforeDraw();
void snowAtCopy();
void aoBeforeDraw();
void aoAtCopy();
void pictureBeforeDraw();  // (gx_scene_picture.cpp: the PlayStation game's own picture over a cutscene made again)
void pictureBeforeGrab(u32 w, u32 h);
void pictureAtCopy(u32 left, u32 top, u32 w, u32 h, u32 line, u32 lines);
void pictureFrameEnd();
extern bool s_wingOffsetKnown;
bool drawExtent(const u8* p, u32 len, float& minX, float& maxX, float* minY = nullptr, float* maxY = nullptr,
                bool ownMatrix = false);
bool nativeCaption(const u8* p, u32 len);
bool tapeMark(const u8* p, u32 len);
void openingCardTrace(const u8* p, u32 len);
bool openingCardProjection(const u8* p, u32 len, OrthoAdjustment& a);
bool nativeOptionsLayer();
extern std::atomic<u64> s_extrasFrame;
extern std::atomic<float> s_extrasOffsetX;
extern std::atomic<float> s_extrasOffsetY;
extern std::atomic<u32> s_extrasFrameAlpha;
u32 drawVertexAlpha(const u8* p, u32 len);
const u8* titleExtrasWatch(const u8* p, u32 len, std::vector<u8>& patched);
bool optionsScreenUp();
void optionsDrawLog(const u8* p, u32 len);
bool optionsRowProjection(const u8* p, u32 len, OrthoAdjustment& adjustment);
bool optionsHiddenDraw(OrthoAdjustment& adjustment);
bool titleLabelProjection(const u8* p, u32 len, OrthoAdjustment& adjustment);
void xwingDraw(const u8* p, u32 len);
void cardFill(const u8* p, u32 len);
void tileFrameEnd();
void onCommand(const u8* p, u32 len);
void sendToBack(void* hwnd);
void msaaCheckFrame(u64 frames);
}  // namespace rt::gfx::gx_impl

namespace rt::gfx {
u64 frames();
}  // namespace rt::gfx
