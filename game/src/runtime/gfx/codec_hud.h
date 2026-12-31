#pragma once

#include "../ctx.h"

namespace rt::gfx {

bool codecHudPreviewEnabled();
bool& codecHudPreviewVisible();
void codecHudBegin();
void codecHudEnd();
void codecHudNoteTexture(u32 address, u32 format, u32 width, u32 height, const u8* pixels, u64 hash);
void codecHudDraw(bool hdSubtitles);
// (the chosen card) gx_bridge codecLayerClip hands the HUD the call's words (the
// codec's 512x120 I4 picture) and the card it laid out (frame fractions: the face's top, the card's bottom, the strip's
// top; side 0 the caller on the left, 1 Snake on the right; the frame's aspect)
void codecLiveText(const u8* i4, u32 width, u32 height);
void codecPlayFrameLogArm();
// how long the words on screen take to read, in seconds
float codecLiveTextReading();
// what a phone keeps at the picture's sides (the camera's hole), of its width: the card stays off it
float codecLiveSide();
u64 codecLivePortraitAge();  // (gx_bridge: frames since the codec's screen last drew a face - the call's lines over)  // (gx_bridge: MGSTT_CODEC_LIVE_DRAWLOG logs the frame of START + A, the play before the codec)
// (inner: how far in from its side the card reaches where it rests, for the words beside it)
void codecLiveCard(int side, float x0, float y0, float x1, float y1, float stripY, float aspect, float inner);
// (the centered Codec, gx_stream codecCenterClip) its words go to a band under the panel: half its width in the 4:3
// picture's NDC, its top and bottom in frame fractions; codecLiveText takes the words as for the live call
void codecCenteredWords(float halfWidth43, float top, float bottom);
bool codecCenteredWordsShown();

}  // namespace rt::gfx
