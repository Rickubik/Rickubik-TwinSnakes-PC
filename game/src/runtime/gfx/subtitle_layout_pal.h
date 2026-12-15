// Caption layout of the PAL disc, in 512 x 448 guest coordinates.
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace rt::gfx::pal_caption {

inline constexpr unsigned MGS_CAPTION_W = 512u;
inline constexpr unsigned MGS_CAPTION_H = 256u;
typedef struct MgsCaptionLayout {
 unsigned width,height,words,lines;
 float x,y,w,h;
} MgsCaptionLayout;

static inline int mgs_caption_lit(uint32_t pixel)
{return (pixel>>24)>16u;}

/* Reflow words from the game's own rendered glyph bitmap, preserving every
 * nonzero source texel. This is layout, not OCR or replacement translation.
 * Source spaces are detected only between complete occupied columns; a long
 * unbroken word is split at a glyph gap or, as a last resort, at the canvas
 * edge. All destination writes are bounded by the fixed 512x256 arena. */
static inline int mgs_caption_layout(const uint32_t* src,unsigned sw,unsigned sh,
 unsigned scale,uint32_t* dst,size_t capacity,MgsCaptionLayout* out, unsigned maxSourceWidth=0)
{
 if(!src||!dst||!out||sw!=504u||sh!=80u||scale<75u||scale>150u||scale%25u||
    capacity<(size_t)MGS_CAPTION_W*MGS_CAPTION_H)return 0;
 memset(dst,0,capacity*sizeof *dst);memset(out,0,sizeof *out);
 unsigned maxw=48000u/scale;
 if(maxw>MGS_CAPTION_W)maxw=MGS_CAPTION_W;
 if(maxSourceWidth)maxw=maxSourceWidth<MGS_CAPTION_W?maxSourceWidth:MGS_CAPTION_W;
 if(!maxw)return 0;
 unsigned dy=0,usedw=0,lines=0,words=0;
 unsigned row=0;
 while(row<sh){
  unsigned y0=row,y1;
  int found=0;
  for(;y0<sh;++y0){for(unsigned x=0;x<sw;++x)if(mgs_caption_lit(src[y0*sw+x])){found=1;break;}if(found)break;}
  if(!found)break;
  y1=y0+1;unsigned last=y0;
  for(unsigned y=y0+1;y<sh;++y){int lit=0;for(unsigned x=0;x<sw;++x)if(mgs_caption_lit(src[y*sw+x])){lit=1;break;}
   if(lit){last=y;y1=y+1;}else if(y-last>5u)break;}
  unsigned lh=y1-y0,dx=0,x=0;int line_used=0;
  if(dy+lh>MGS_CAPTION_H)return 0;
  while(x<sw){
   unsigned x0=x,x1;found=0;
   for(;x0<sw;++x0){for(unsigned y=y0;y<y1;++y)if(mgs_caption_lit(src[y*sw+x0])){found=1;break;}if(found)break;}
   if(!found)break;
   x1=x0+1;last=x0;
   for(unsigned xx=x0+1;xx<sw;++xx){int lit=0;for(unsigned y=y0;y<y1;++y)if(mgs_caption_lit(src[y*sw+xx])){lit=1;break;}
    /* Captured native 22px glyphs have intra-word gaps of 2..5px and
     * 12px spaces. Eight empty columns separate complete words. */
    if(lit){last=xx;x1=xx+1;}else if(xx-last>=9u)break;}
   unsigned at=x0;
   while(at<x1){unsigned ww=x1-at;if(ww>maxw)ww=maxw;
    if(dx&&dx+ww>maxw){if(dx>usedw)usedw=dx;dy+=lh+6u;dx=0;++lines;line_used=0;}
    if(dy+lh>MGS_CAPTION_H||dx+ww>MGS_CAPTION_W)return 0;
    for(unsigned yy=0;yy<lh;++yy)for(unsigned xx=0;xx<ww;++xx){uint32_t a=src[(y0+yy)*sw+at+xx]&0xFF000000u;dst[(dy+yy)*MGS_CAPTION_W+dx+xx]=a|0xFFFFFFu;}
    dx+=ww;at+=ww;line_used=1;++words;
    if(at<x1){if(dx>usedw)usedw=dx;dy+=lh+6u;dx=0;++lines;line_used=0;}
   }
   if(dx<maxw)dx+=12u;
   x=x1;
  }
  if(dx>usedw)usedw=dx;if(line_used){dy+=lh+6u;++lines;}
  row=y1;
 }
 if(!words)return 1;
 if(dy>=6u)dy-=6u;if(usedw>maxw)usedw=maxw;
 out->width=usedw;out->height=dy;out->words=words;out->lines=lines;
 out->w=(float)usedw*(float)scale/100.0f;
 out->h=(float)dy*(float)scale/100.0f;
 out->x=(512.0f-out->w)*0.5f;out->y=430.0f-out->h;
 return out->y>=8.0f;
}
/* Preserve native glyph pixels, line breaks and screen-space proportions at
 * 100%. The source quad can extend outside the viewport because it includes
 * blank texture padding. Only visible glyph coverage owns the new box. */
static inline int mgs_caption_native_layout(const uint32_t* src,unsigned sw,unsigned sh,
 unsigned scale,float qx,float qy,float qw,float qh,uint32_t* dst,size_t capacity,MgsCaptionLayout* out)
{
 if(!src||!dst||!out||sw!=504||sh!=80||qw<=0||qh<=0||scale<75||scale>150||scale%25||capacity<512u*256u)return 0;
 memset(dst,0,capacity*sizeof *dst);memset(out,0,sizeof *out);
 unsigned x0=sw,y0=sh,x1=0,y1=0;
 for(unsigned y=0;y<sh;++y)for(unsigned x=0;x<sw;++x)if(src[y*sw+x]>>24){
  if(x<x0)x0=x;if(y<y0)y0=y;if(x+1>x1)x1=x+1;if(y+1>y1)y1=y+1;
 }
 if(x0>=x1||y0>=y1)return 1;
 float sx=qw/sw,sy=qh/sh,k=scale/100.f;
 unsigned w=x1-x0,h=y1-y0;
 if(w*sx*k>488.f){
  /* Reflow only when a user-enlarged line cannot fit; never squeeze glyphs. */
  const float bound=488.f/(sx*k);
  if(bound<1.f)return 0;
  const unsigned maxSourceWidth=(unsigned)bound;
  if(!mgs_caption_layout(src,sw,sh,100,dst,capacity,out,maxSourceWidth))return 0;
 }else{
  for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++)dst[y*512+x]=(src[(y0+y)*sw+x0+x]&0xff000000u)|0xffffffu;
  out->width=w;out->height=h;out->words=1;out->lines=1;
 }
 out->w=out->width*sx*k;out->h=out->height*sy*k;
 float center=qx+(x0+w*.5f)*sx;
 out->x=center-out->w*.5f;
 if(out->x<12)out->x=12;if(out->x+out->w>500)out->x=500-out->w;
 float bottom=qy+y1*sy;if(bottom>438)bottom=438;
 out->y=bottom-out->h;
 return out->y>=8 && out->w<=488;
}

}  // namespace rt::gfx::pal_caption
