// Text for the overlay API (shims/include/rs_overlay.h, version 2), over its images: a string becomes a bitmap once and
// is drawn as an image for as long as it is asked for. Core Text makes the bitmap here, FreeType on Linux
// (linux/src/overlay_text.c), both as rearmed-mods drew its own: Helvetica Bold in the text's colour over a soft
// dark shadow, so it reads on any background.
#ifdef __APPLE__
#include <CoreText/CoreText.h>
#endif
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../include/rs_overlay.h"

#define RSO_EXPORT __attribute__((visibility("default"), used))
#define MAX_TEXTS 128
#define IDLE_FRAMES 120  // a text not drawn for this many frames is let go

// px is the font's size in pixels. The bitmap (to free) has PAD(px) around the text for its shadow; NULL: none.
void *rsp_text_bitmap(const char *text, int px, uint32_t rgba, int *w, int *h);
#define PAD(px) ((px) / 6 + 2)

typedef struct {
  char text[256];
  int px, w, h;
  uint32_t rgba, last;
  rs_overlay_image *img;
} entry;
static entry g_text[MAX_TEXTS];  // the drawing thread's alone

static entry *find(rs_overlay_frame *f, const char *text, float size, uint32_t rgba) {
  if (!f || !text || !*text || !(size >= 1) || size > 2048) return NULL;
  static uint32_t swept;
  if (swept != f->index) {
    swept = f->index;
    for (entry *e = g_text; e < g_text + MAX_TEXTS; e++)
      if (e->img && f->index - e->last > IDLE_FRAMES) rs_overlay_image_destroy(f, e->img), e->img = NULL;
  }
  char cut[sizeof g_text->text];
  snprintf(cut, sizeof cut, "%s", text);
  int px = (int)lroundf(size);
  entry *to = NULL;
  for (entry *e = g_text; e < g_text + MAX_TEXTS; e++) {
    if (e->img && e->px == px && e->rgba == rgba && !strcmp(e->text, cut)) return e->last = f->index, e;
    if (!to || (to->img && (!e->img || (int32_t)(e->last - to->last) < 0))) to = e;
  }
  int w = 0, h = 0;
  void *bits = rsp_text_bitmap(cut, px, rgba, &w, &h);
  rs_overlay_image *img = bits ? rs_overlay_image_create(f, w, h) : NULL;
  if (img && rs_overlay_image_update(f, img, bits, w * 4)) rs_overlay_image_destroy(f, img), img = NULL;
  free(bits);
  if (!img) return NULL;
  if (to->img) rs_overlay_image_destroy(f, to->img);
  memcpy(to->text, cut, sizeof cut);
  to->px = px, to->w = w, to->h = h, to->rgba = rgba, to->last = f->index, to->img = img;
  return to;
}

RSO_EXPORT int rs_overlay_text_size(rs_overlay_frame *f, const char *text, float size, float *w, float *h) {
  entry *e = find(f, text, size, 0xffffffff);
  if (w) *w = e ? (float)(e->w - 2 * PAD(e->px)) : 0;
  if (h) *h = e ? (float)(e->h - 2 * PAD(e->px)) : 0;
  return e ? 0 : -1;
}

RSO_EXPORT int rs_overlay_draw_text(rs_overlay_frame *f, const char *text, float x, float y, float size, int align,
                                    uint32_t rgba) {
  entry *e = find(f, text, size, rgba);
  if (!e) return -1;
  float pad = (float)PAD(e->px), width = (float)e->w - 2 * pad;
  if (align == RS_OVERLAY_CENTER) x -= width / 2;
  else if (align == RS_OVERLAY_RIGHT) x -= width;
  return rs_overlay_draw_image(f, e->img, floorf(x - pad), floorf(y - pad), (float)e->w, (float)e->h, 1);
}

#ifdef __APPLE__
void *rsp_text_bitmap(const char *text, int px, uint32_t rgba, int *out_w, int *out_h) {
  CFStringRef str = CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);
  if (!str) return NULL;  // (not UTF-8, or cut within a character)
  // Helvetica Neue Bold for what Helvetica Bold lacks (the flat sign), whose glyphs sit as its own do
  CTFontDescriptorRef more = CTFontDescriptorCreateWithNameAndSize(CFSTR("HelveticaNeue-Bold"), px);
  CFArrayRef cascade = CFArrayCreate(NULL, (const void **)&more, 1, &kCFTypeArrayCallBacks);
  const void *fkeys[] = {kCTFontNameAttribute, kCTFontCascadeListAttribute}, *fvals[] = {CFSTR("Helvetica-Bold"), cascade};
  CFDictionaryRef fattrs =
      CFDictionaryCreate(NULL, fkeys, fvals, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CTFontDescriptorRef desc = CTFontDescriptorCreateWithAttributes(fattrs);
  CTFontRef font = CTFontCreateWithFontDescriptor(desc, px, NULL);
  CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
  CGFloat comp[4] = {(rgba >> 24 & 0xff) / 255.0, (rgba >> 16 & 0xff) / 255.0, (rgba >> 8 & 0xff) / 255.0,
                     (rgba & 0xff) / 255.0};
  CGColorRef color = CGColorCreate(cs, comp);
  const void *keys[] = {kCTFontAttributeName, kCTForegroundColorAttributeName}, *vals[] = {font, color};
  CFDictionaryRef attrs =
      CFDictionaryCreate(NULL, keys, vals, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFAttributedStringRef as = CFAttributedStringCreate(NULL, str, attrs);
  CTLineRef line = CTLineCreateWithAttributedString(as);
  CGFloat ascent, descent, leading;
  double width = CTLineGetTypographicBounds(line, &ascent, &descent, &leading);
  int pad = PAD(px), w = (int)ceil(width) + 2 * pad, h = (int)ceil(ascent + descent) + 2 * pad;
  void *bits = w <= 16384 && h <= 16384 ? calloc((size_t)w * (size_t)h, 4) : NULL;
  CGContextRef g = bits ? CGBitmapContextCreate(bits, (size_t)w, (size_t)h, 8, (size_t)w * 4, cs,
                                                (CGBitmapInfo)kCGImageAlphaPremultipliedLast) : NULL;
  if (g) {
    const CGFloat dark[4] = {0, 0, 0, 0.9};
    CGColorRef shadow = CGColorCreate(cs, dark);
    CGContextSetShadowWithColor(g, CGSizeZero, pad * 0.8, shadow);
    for (int pass = 0; pass < 2; pass++) {  // twice: a darker shadow
      CGContextSetTextPosition(g, pad, pad + descent);  // (CTLineDraw moves it)
      CTLineDraw(line, g);
    }
    CGContextFlush(g);
    CGColorRelease(shadow);
    CGContextRelease(g);
    *out_w = w, *out_h = h;
  } else {
    free(bits);
    bits = NULL;
  }
  CFRelease(line), CFRelease(as), CFRelease(attrs), CGColorRelease(color), CGColorSpaceRelease(cs);
  CFRelease(font), CFRelease(desc), CFRelease(fattrs), CFRelease(cascade), CFRelease(more), CFRelease(str);
  return bits;
}
#endif
