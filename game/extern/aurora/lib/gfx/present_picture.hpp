#pragma once

#include <webgpu/webgpu_cpp.h>

// For tests: MGSTT_PICTURE=<file> keeps the picture sent to the display, menus included, as a PPM file whenever
// <file>.ask exists (removed once written). Reads the picture itself, so it does not depend on the window being visible
// nor on what the system captures of it. MGSTT_FILM=<folder> keeps every picture sent to the display while <folder>/on
// exists, about 320 wide, in <folder>/film.raw: each one its time (ns since 1970, u64), width, height (u32), RGB rows.
namespace aurora::gfx::present {

bool picture_enabled() noexcept;
// Records the copy of `texture` when a picture was asked for; `picture_write` ends it after the submission.
void picture_copy(const wgpu::CommandEncoder& encoder, const wgpu::Texture& texture);
void picture_write();

// A small copy of the game's own picture, before the interface goes over it (the DEMO THEATER's cards). Asked once,
// drawn from the next picture sent to the display, given back once: aurora/gfx.h aurora_picture_ask / _take.
void thumb_copy(const wgpu::CommandEncoder& encoder, const wgpu::BindGroup& source);
void thumb_write();

} // namespace aurora::gfx::present
