// A 4x4 block of RGBA8 texels (row by row) as an ETC2 colour block (ETC1's two modes and the planar one) and an EAC
// alpha block: quick, as textures are encoded while the game loads. Each half's average colour, and the table whose
// steps along the grey axis fit its texels' luma best.
#ifndef RS_GLES_ETC_H
#define RS_GLES_ETC_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static const int16_t k_etc_mod[8][4] = {{2, 8, -2, -8},       {5, 17, -5, -17},    {9, 29, -9, -29},
                                        {13, 42, -13, -42},   {18, 60, -18, -60},  {24, 80, -24, -80},
                                        {33, 106, -33, -106}, {47, 183, -47, -183}};

static inline int etc_clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

// the best table and the selectors of 8 texels round BASE; the error
static uint32_t etc_half(const uint8_t *t, const uint8_t *who, const int base[3], int *table, uint32_t *bits) {
  int d[8];
  for (int i = 0; i < 8; i++) {
    const uint8_t *p = t + 4 * who[i];
    d[i] = (77 * (p[0] - base[0]) + 151 * (p[1] - base[1]) + 28 * (p[2] - base[2])) / 256;
  }
  uint32_t best = ~0u;
  for (int k = 0; k < 8; k++) {
    int a = k_etc_mod[k][0], b = k_etc_mod[k][1], mid = (a + b) / 2;
    uint32_t e = 0;
    for (int i = 0; i < 8; i++) {
      int m = abs(d[i]), q = m > mid ? m - b : m - a;
      e += (uint32_t)(q * q);
    }
    if (e < best) best = e, *table = k;
  }
  int mid = (k_etc_mod[*table][0] + k_etc_mod[*table][1]) / 2;
  *bits = 0;
  for (int i = 0; i < 8; i++) {
    int x = who[i] & 3, y = who[i] >> 2, at = x * 4 + y;  // (selectors go down the columns)
    uint32_t lsb = abs(d[i]) > mid, msb = d[i] < 0;
    *bits |= lsb << at | msb << (at + 16);
  }
  return best;
}

// The planar mode of ETC2: colours that go evenly across the block (a sky, a wall, the menus' backgrounds), which the
// two flat halves of ETC1 show as steps. The error of it, and the block in OUT where it is less than MOST.
static uint32_t etc_planar(const uint8_t *t, uint32_t most, uint8_t out[8]) {
  int q[3][3],
      e8[3][3];  // the origin's, the right's and the lower corner's colours: quantised (6, 7, 6 bits), and as bytes
  for (int c = 0; c < 3; c++) {
    int sum = 0, sx = 0, sy = 0, bits = c == 1 ? 7 : 6, top = (1 << bits) - 1;
    for (int i = 0; i < 16; i++) {
      int v = t[4 * i + c], x = i & 3, y = i >> 2;
      sum += v, sx += (2 * x - 3) * v, sy += (2 * y - 3) * v;
    }
    float bx = (float)sx / 40.0f, by = (float)sy / 40.0f, a = (float)sum / 16.0f - 1.5f * (bx + by);
    float at[3] = {a, a + 4 * bx, a + 4 * by};
    for (int k = 0; k < 3; k++) {
      int v = (int)(at[k] * (float)top / 255.0f + 0.5f);
      q[k][c] = v = v < 0 ? 0 : v > top ? top : v;
      e8[k][c] = bits == 7 ? v << 1 | v >> 6 : v << 2 | v >> 4;
    }
  }
  uint32_t e = 0;
  for (int i = 0; i < 16; i++)
    for (int c = 0; c < 3; c++) {
      int x = i & 3, y = i >> 2,
          v = etc_clamp((x * (e8[1][c] - e8[0][c]) + y * (e8[2][c] - e8[0][c]) + 4 * e8[0][c] + 2) >> 2) - t[4 * i + c];
      e += (uint32_t)(v * v);
    }
  if (e >= most) return e;
  uint64_t b = (uint64_t)q[0][0] << 57 | (uint64_t)(q[0][1] >> 6) << 56 | (uint64_t)(q[0][1] & 63) << 49 |
               (uint64_t)(q[0][2] >> 5) << 48 | (uint64_t)(q[0][2] >> 3 & 3) << 43 | (uint64_t)(q[0][2] & 7) << 39 |
               (uint64_t)(q[1][0] >> 1) << 34 | (uint64_t)1 << 33 | (uint64_t)(q[1][0] & 1) << 32 |
               (uint64_t)q[1][1] << 25 | (uint64_t)q[1][2] << 19 | (uint64_t)q[2][0] << 13 | (uint64_t)q[2][1] << 6 |
               (uint64_t)q[2][2];
  // told from ETC1's difference mode by its blue: a sum out of range there, and not in red or green
#define ETC_SUM(at) ((int)(b >> ((at) + 3) & 31) + ((int)(b >> (at) & 7) ^ 4) - 4)
  if (ETC_SUM(56) < 0) b |= (uint64_t)1 << 63;
  if (ETC_SUM(48) < 0) b |= (uint64_t)1 << 55;
  if (((b >> 43 & 3) + (b >> 40 & 3)) >= 4) b |= (uint64_t)7 << 45;  // 28 to 31 and more: over
  else b |= (uint64_t)1 << 42;                                        // 0 to 3 and less: under
#undef ETC_SUM
  for (int i = 0; i < 8; i++) out[i] = (uint8_t)(b >> (56 - 8 * i));
  return e;
}

static void rs_etc1_block(const uint8_t *t, uint8_t out[8]) {
  static const uint8_t who[2][2][8] = {{{0, 1, 4, 5, 8, 9, 12, 13}, {2, 3, 6, 7, 10, 11, 14, 15}},
                                       {{0, 1, 2, 3, 4, 5, 6, 7}, {8, 9, 10, 11, 12, 13, 14, 15}}};
  uint32_t best = ~0u;
  uint8_t o[8] = {0};
  for (int flip = 0; flip < 2; flip++) {
    int avg[2][3], q5[2][3], base[2][3];
    for (int h = 0; h < 2; h++)
      for (int c = 0; c < 3; c++) {
        int s = 0;
        for (int i = 0; i < 8; i++) s += t[4 * who[flip][h][i] + c];
        avg[h][c] = (s + 4) / 8;
        q5[h][c] = (avg[h][c] * 31 + 127) / 255;
      }
    int diff = 1;
    for (int c = 0; c < 3; c++) {
      int dd = q5[1][c] - q5[0][c];
      if (dd < -4 || dd > 3) diff = 0;
    }
    uint8_t b[3];
    for (int c = 0; c < 3; c++) {
      if (diff) {
        b[c] = (uint8_t)(q5[0][c] << 3 | ((q5[1][c] - q5[0][c]) & 7));
        for (int h = 0; h < 2; h++) base[h][c] = q5[h][c] << 3 | q5[h][c] >> 2;
      } else {
        int a4 = (avg[0][c] * 15 + 127) / 255, b4 = (avg[1][c] * 15 + 127) / 255;
        b[c] = (uint8_t)(a4 << 4 | b4);
        base[0][c] = a4 * 17, base[1][c] = b4 * 17;
      }
    }
    int k[2];
    uint32_t bits[2],
        e = etc_half(t, who[flip][0], base[0], &k[0], &bits[0]) + etc_half(t, who[flip][1], base[1], &k[1], &bits[1]);
    if (e >= best) continue;
    best = e;
    uint32_t v = bits[0] | bits[1];
    o[0] = b[0], o[1] = b[1], o[2] = b[2];
    o[3] = (uint8_t)(k[0] << 5 | k[1] << 2 | diff << 1 | flip);
    o[4] = (uint8_t)(v >> 24), o[5] = (uint8_t)(v >> 16), o[6] = (uint8_t)(v >> 8), o[7] = (uint8_t)v;
  }
  memcpy(out, o, 8);
  // its error in the colours themselves, for the planar mode
  uint32_t e = 0;
  int flip = o[3] & 1, diff = o[3] >> 1 & 1;
  uint32_t v = (uint32_t)o[4] << 24 | (uint32_t)o[5] << 16 | (uint32_t)o[6] << 8 | o[7];
  for (int i = 0; i < 16; i++) {
    int x = i & 3, y = i >> 2, h = flip ? y > 1 : x > 1, at = x * 4 + y, k = h ? o[3] >> 2 & 7 : o[3] >> 5;
    int m = k_etc_mod[k][(v >> at & 1) | (v >> (at + 16) & 1) << 1];
    for (int c = 0; c < 3; c++) {
      int b = diff ? (o[c] >> 3) + (h ? ((o[c] & 7) ^ 4) - 4 : 0) : (h ? o[c] & 15 : o[c] >> 4);
      b = diff ? b << 3 | b >> 2 : b * 17;
      int w = etc_clamp(b + m) - t[4 * i + c];
      e += (uint32_t)(w * w);
    }
  }
  if (e) etc_planar(t, e, out);
}

static const int8_t k_eac[16][8] = {
    {-3, -6, -9, -15, 2, 5, 8, 14}, {-3, -7, -10, -13, 2, 6, 9, 12}, {-2, -5, -8, -13, 1, 4, 7, 12},
    {-2, -4, -6, -13, 1, 3, 5, 12}, {-3, -6, -8, -12, 2, 5, 7, 11},  {-3, -7, -9, -11, 2, 6, 8, 10},
    {-4, -7, -8, -11, 3, 6, 7, 10}, {-3, -5, -8, -11, 2, 4, 7, 10},  {-2, -6, -8, -10, 1, 5, 7, 9},
    {-2, -5, -8, -10, 1, 4, 7, 9},  {-2, -4, -8, -10, 1, 3, 7, 9},   {-2, -5, -7, -10, 1, 4, 6, 9},
    {-3, -4, -7, -10, 2, 3, 6, 9},  {-1, -2, -3, -10, 0, 1, 2, 9},   {-4, -6, -8, -9, 3, 5, 7, 8},
    {-3, -5, -7, -9, 2, 4, 6, 8}};

static void rs_eac_block(const uint8_t *t, uint8_t out[8]) {
  int lo = 255, hi = 0;
  for (int i = 0; i < 16; i++) {
    int a = t[4 * i + 3];
    lo = a < lo ? a : lo, hi = a > hi ? a : hi;
  }
  if (lo == hi) {
    out[0] = (uint8_t)lo, out[1] = 1 << 4 | 13;  // table 13 has a step of 0 (selector 4)
    uint64_t v = 0;
    for (int i = 0; i < 16; i++) v = v << 3 | 4;
    for (int i = 0; i < 6; i++) out[2 + i] = (uint8_t)(v >> (40 - 8 * i));
    return;
  }
  int best = 1 << 30, bt = 0, bm = 1, bb = 0;
  for (int k = 0; k < 16; k++) {
    int span = k_eac[k][7] - k_eac[k][3], m = (hi - lo + span / 2) / span;
    m = m < 1 ? 1 : m > 15 ? 15 : m;
    int base = etc_clamp((lo - k_eac[k][3] * m + hi - k_eac[k][7] * m + 1) / 2), e = 0;
    for (int i = 0; i < 16 && e < best; i++) {
      int a = t[4 * i + 3], b = 1 << 30;
      for (int s = 0; s < 8; s++) {
        int q = etc_clamp(base + k_eac[k][s] * m) - a;
        b = q * q < b ? q * q : b;
      }
      e += b;
    }
    if (e < best) best = e, bt = k, bm = m, bb = base;
  }
  out[0] = (uint8_t)bb, out[1] = (uint8_t)(bm << 4 | bt);
  uint64_t v = 0;
  for (int x = 0; x < 4; x++)
    for (int y = 0; y < 4; y++) {
      int a = t[4 * (4 * y + x) + 3], b = 1 << 30, w = 0;
      for (int s = 0; s < 8; s++) {
        int q = abs(etc_clamp(bb + k_eac[bt][s] * bm) - a);
        if (q < b) b = q, w = s;
      }
      v = v << 3 | (uint64_t)w;
    }
  for (int i = 0; i < 6; i++) out[2 + i] = (uint8_t)(v >> (40 - 8 * i));
}
#endif
