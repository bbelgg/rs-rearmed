// S3TC (DXT1, 3, 5) blocks decoded, and encoded again as ETC2/EAC, for a GPU without S3TC (gles.c)
#include <stdlib.h>
#include <string.h>

#include "gles.h"
#include "gles_etc.h"

static void colours(const uint8_t *b, int dxt1, uint8_t pal[4][4]) {
  unsigned c0 = (unsigned)(b[0] | b[1] << 8), c1 = (unsigned)(b[2] | b[3] << 8);
  for (int i = 0; i < 2; i++) {
    unsigned c = i ? c1 : c0, r = c >> 11, g = c >> 5 & 63, bl = c & 31;
    pal[i][0] = (uint8_t)(r << 3 | r >> 2), pal[i][1] = (uint8_t)(g << 2 | g >> 4),
    pal[i][2] = (uint8_t)(bl << 3 | bl >> 2), pal[i][3] = 255;
  }
  for (int k = 0; k < 3; k++) {
    int a = pal[0][k], c = pal[1][k];
    if (c0 > c1 || !dxt1) pal[2][k] = (uint8_t)((2 * a + c + 1) / 3), pal[3][k] = (uint8_t)((a + 2 * c + 1) / 3);
    else pal[2][k] = (uint8_t)((a + c) / 2), pal[3][k] = 0;
  }
  pal[2][3] = 255, pal[3][3] = c0 > c1 || !dxt1 ? 255 : 0;
}

static int kind(unsigned internal) {  // 1, 3 or 5
  switch (internal) {
    case 0x83F0: case 0x83F1: case 0x8C4C: case 0x8C4D: return 1;
    case 0x83F2: case 0x8C4E: return 3;
  }
  return 5;
}

// 16 texels, row by row
static void block(int k, const uint8_t *b, uint8_t o[64]) {
  uint8_t pal[4][4];
  const uint8_t *c = k == 1 ? b : b + 8;
  colours(c, k == 1, pal);
  uint32_t ix;
  memcpy(&ix, c + 4, 4);
  for (int i = 0; i < 16; i++) memcpy(o + 4 * i, pal[ix >> (2 * i) & 3], 4);
  if (k == 3) {
    for (int i = 0; i < 16; i++) o[4 * i + 3] = (uint8_t)((b[i / 2] >> (i & 1 ? 4 : 0) & 15) * 17);
  } else if (k == 5) {
    uint8_t a[8] = {b[0], b[1]};
    for (int i = 1; i < 7; i++)
      a[i + 1] = a[0] > a[1] ? (uint8_t)(((7 - i) * a[0] + i * a[1] + 3) / 7)
                 : i < 5     ? (uint8_t)(((5 - i) * a[0] + i * a[1]) / 5)
                 : i == 5    ? 0
                             : 255;
    uint64_t bits = 0;
    memcpy(&bits, b + 2, 6);
    for (int i = 0; i < 16; i++) o[4 * i + 3] = a[bits >> (3 * i) & 7];
  }
}

void rs_gles_s3tc_rgba(unsigned internal, const uint8_t *in, int w, int h, uint8_t *rgba) {
  int k = kind(internal);
  for (int y = 0; y < h; y += 4)
    for (int x = 0; x < w; x += 4, in += k == 1 ? 8 : 16) {
      uint8_t t[64];
      block(k, in, t);
      for (int j = 0; j < 4 && y + j < h; j++)
        memcpy(rgba + ((size_t)(y + j) * (size_t)w + (size_t)x) * 4, t + 16 * j, (size_t)(w - x < 4 ? w - x : 4) * 4);
    }
}

void rs_gles_s3tc_etc2(unsigned internal, const uint8_t *in, int w, int h, uint8_t *out, unsigned *etc) {
  int k = kind(internal), bw = (w + 3) / 4, bh = (h + 3) / 4;
  size_t n = (size_t)bw * (size_t)bh;
  // DXT1: opaque unless a block has its transparent colour in use
  int alpha = k != 1 || *etc == 0x9278;
  if (k == 1 && internal != 0x83F0 && !*etc)
    for (size_t i = 0; in && i < n && !alpha; i++) {
      const uint8_t *b = in + 8 * i;
      if ((b[0] | b[1] << 8) > (b[2] | b[3] << 8)) continue;
      uint32_t ix;
      memcpy(&ix, b + 4, 4);
      alpha = (ix & ix >> 1 & 0x55555555u) != 0;
    }
  if (!in) alpha = internal != 0x83F0 && *etc != 0x9274;  // (nobody knows yet)
  *etc = alpha ? 0x9278 /* RGBA8_ETC2_EAC */ : 0x9274 /* RGB8_ETC2 */;
  if (!in) return;
  for (size_t i = 0; i < n; i++, in += k == 1 ? 8 : 16) {
    uint8_t t[64];
    block(k, in, t);
    if (alpha) rs_eac_block(t, out), out += 8;
    rs_etc1_block(t, out), out += 8;
  }
}
