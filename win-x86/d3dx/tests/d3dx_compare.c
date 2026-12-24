// The native D3DX (win-x86/shims/win32_d3dx*.c) held to the DLL it stands in for: d3dx9_42.dll translated, in the same
// process, given the same calls with the same inputs, and the answers compared.
//
//   matrix    D3DXMatrixMultiply, Transpose, Inverse and D3DXVec4Transform on random matrices, transforms and a record
//             of a game's (MATRICES: 132 bytes each, the function's number and its two inputs): how many answers have
//             the same bits, and the largest difference in units of the last place
//   shader    for each shader in the FILEs (bytecode found wherever it is in them): its version, its input semantics, and
//             its constant table: every constant's description by name
//   effect    for each compiled effect (.fxo) of the FILEs: every description, annotation and default value, which
//             parameter each technique uses, and then ROUNDS times random values set through the calls the game makes, each
//             technique's pass begun and committed, and what reached the state manager compared: the shaders, the render
//             and sampler states, the textures and every constant register, bit by bit
//
// usage: d3dx_compare MODULES [-v] [-r ROUNDS] [-m MATRICES] FILE...
//   MODULES  a Learn & Play build's modules folder (of a setup with LP_BUILD_D3DX=1 LP_MSCRT=1): in/*.dll and each DLL's library
//   FILE     .fxo, .vso, .pso and .cache files of the player's static.psarc, or anything with bytecode in it
// Built by compare.sh beside this file. The inputs are the player's own and stay with them.
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "d3d9_internal.h"
#include "probe.h"
#include "win32_shims.h"

static rc_ctx *C;
static int verbose;
static uint64_t checks, fails;
static void differ(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  if (++fails <= 1000) {
    fprintf(stderr, "DIFFERS ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
  }
  va_end(ap);
}
#define SAME(a, b, ...) do { checks++; if ((a) != (b)) differ(__VA_ARGS__); } while (0)

static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static float rndf(void) {  // everyday sizes, with some large, some tiny and some plain
  uint32_t k = rnd() % 16;
  float f = (float)((int32_t)rnd() / 2147483648.0);
  return k == 0 ? 0 : k == 1 ? 1 : k == 2 ? -1 : k == 3 ? f * 1e6f : k == 4 ? f * 1e-6f : k < 10 ? f * 100 : f;
}

// an export of either side, with its arguments on the guest's stack
extern const w32_dll w32_dll_d3dx9_42;
static uint32_t dx(int native, const char *name, int n, const uint32_t *a) {
  if (!native) {
    uint32_t f = probe_export(&probe_img[IMG_D3DX], name);
    if (!f) { fprintf(stderr, "no export %s\n", name); exit(2); }
    return w32_guest_call(C, f, W32_STDCALL, 0, a, n, 0);
  }
  for (int k = 0; k < w32_dll_d3dx9_42.n; k++) {
    if (strcmp(w32_dll_d3dx9_42.fns[k].name, name)) continue;
    uint32_t esp = (uint32_t)C->r[4];
    C->r[4] = esp - 4 * (uint32_t)n;
    memcpy(RC32_H((uint32_t)C->r[4]), a, 4 * (size_t)n);
    w32_dll_d3dx9_42.fns[k].fn(C);
    if ((uint32_t)C->r[4] != esp) differ("%s: %d bytes of arguments left", name, (int)(esp - (uint32_t)C->r[4]));
    C->r[4] = esp;
    return (uint32_t)C->r[0];
  }
  fprintf(stderr, "no native %s\n", name);
  exit(2);
}
#define DX(native, name, ...) dx(native, name, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4), (uint32_t[]){__VA_ARGS__})
static uint32_t com_(uint32_t obj, int slot, int n, const uint32_t *args) {
  uint32_t a[16] = {obj};
  memcpy(a + 1, args, 4 * (size_t)n);
  return w32_guest_call(C, w32_rd32(w32_rd32(obj) + 4 * (uint32_t)slot), W32_STDCALL, 0, a, n + 1, 0);
}
#define COM(obj, slot, ...) com_(obj, slot, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4), (uint32_t[]){__VA_ARGS__})
#define COM0(obj, slot) com_(obj, slot, 0, (uint32_t[]){0})
static const char *str(uint32_t g) { return g ? (const char *)RC32_H(g) : "(null)"; }

// --- matrices ------------------------------------------------------------------------------------
static uint32_t bits_of(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static int64_t ulps(float a, float b) {
  int32_t x, y;
  memcpy(&x, &a, 4);
  memcpy(&y, &b, 4);
  if (isnan(a) || isnan(b)) return isnan(a) && isnan(b) ? 0 : 1LL << 40;
  int64_t p = x < 0 ? -(int64_t)(x & 0x7fffffff) : x, q = y < 0 ? -(int64_t)(y & 0x7fffffff) : y;
  return p > q ? p - q : q - p;
}
enum { FN_INVERSE = 17, FN_MULTIPLY = 18, FN_TRANSPOSE = 19, FN_VEC4 = 21 };
static struct { uint64_t n, same; int64_t worst; double rel; uint64_t nearer[2]; } mats[32];
// how far r is from the inverse of a: the largest element of the difference to it, over the inverse's largest
static double inverse_error(const float *a, const float *r) {
  long double m[4][8] = {{0}}, big = 0, err = 0;
  for (int i = 0; i < 4; i++) { for (int j = 0; j < 4; j++) m[i][j] = a[4 * i + j]; m[i][4 + i] = 1; }
  for (int c = 0; c < 4; c++) {
    int p = c;
    for (int i = c + 1; i < 4; i++) if (fabsl(m[i][c]) > fabsl(m[p][c])) p = i;
    for (int j = 0; j < 8; j++) { long double t = m[c][j]; m[c][j] = m[p][j]; m[p][j] = t; }
    if (m[c][c] == 0) return 0;
    for (int i = 0; i < 4; i++) {
      long double f = i == c ? 0 : m[i][c] / m[c][c];
      for (int j = c; j < 8 && f != 0; j++) m[i][j] -= f * m[c][j];
    }
  }
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++) {
      long double x = m[i][4 + j] / m[i][i], d = fabsl(x - r[4 * i + j]);
      if (fabsl(x) > big) big = fabsl(x);
      if (d > err) err = d;
    }
  return big > 0 ? (double)(err / big) : 0;
}
static void one_matrix(int fn, const float *a, const float *b, int verdict) {
  static uint32_t ga, gb, go[2], gd[2];
  if (!ga) { ga = w32_galloc(64); gb = w32_galloc(64); for (int k = 0; k < 2; k++) { go[k] = w32_galloc(64); gd[k] = w32_galloc(4); } }
  memcpy(RC32_H(ga), a, fn == FN_VEC4 ? 16 : 64);
  if (b) memcpy(RC32_H(gb), b, 64);
  uint32_t r[2];
  for (int k = 0; k < 2; k++) {
    memset(RC32_H(go[k]), 0, 64);
    w32_wr32(gd[k], 0);
    r[k] = fn == FN_INVERSE    ? DX(k, "D3DXMatrixInverse", go[k], gd[k], ga)
           : fn == FN_MULTIPLY ? DX(k, "D3DXMatrixMultiply", go[k], ga, gb)
           : fn == FN_VEC4     ? DX(k, "D3DXVec4Transform", go[k], ga, gb)
                               : DX(k, "D3DXMatrixTranspose", go[k], ga);
  }
  if (!r[0] != !r[1]) {
    float da, db;
    memcpy(&da, RC32_H(gd[0]), 4);
    memcpy(&db, RC32_H(gd[1]), 4);
    differ("matrix function %d: 0x%x and 0x%x (determinants %g %g)", fn, r[0], r[1], da, db);
    return;
  }
  const float *x = RC32_H(go[0]), *y = RC32_H(go[1]);
  int n = fn == FN_VEC4 ? 4 : 16;
  int64_t w = 0;
  double big = 0, err = 0;
  for (int k = 0; k < n; k++) {
    int64_t u = ulps(x[k], y[k]);
    if (u > w) w = u;
    if (fabs(x[k]) > big) big = fabs(x[k]);
    if (fabs((double)x[k] - y[k]) > err) err = fabs((double)x[k] - y[k]);
  }
  mats[fn].n++;
  mats[fn].same += !memcmp(x, y, 4 * (size_t)n);
  if (w > mats[fn].worst) mats[fn].worst = w;
  if (big > 0 && isfinite(big) && err / big > mats[fn].rel) mats[fn].rel = err / big;
  if (fn == FN_INVERSE) {
    double e0 = inverse_error(a, x), e1 = inverse_error(a, y);
    mats[fn].nearer[0] += e0 < e1;
    mats[fn].nearer[1] += e1 < e0;
  }
  checks++;
  if (verdict && fn != FN_INVERSE && w) differ("matrix function %d: %lld ulps", fn, (long long)w);
}
static void step_matrix(const char *record) {
  float a[16], b[16];
  for (int k = 0; k < 200000; k++) {
    for (int i = 0; i < 16; i++) { a[i] = rndf(); b[i] = rndf(); }
    if (k & 1) { a[3] = a[7] = a[11] = 0; a[15] = 1; b[3] = b[7] = b[11] = 0; b[15] = 1; }  // transforms
    one_matrix(FN_MULTIPLY, a, b, 1);
    one_matrix(FN_TRANSPOSE, a, 0, 1);
    one_matrix(FN_INVERSE, a, 0, 1);
    one_matrix(FN_VEC4, a, b, 1);
  }
  const float s[16] = {1, 2, 3, 4, 2, 4, 6, 8, 0, 0, 1, 0, 0, 0, 0, 1}, z[16] = {0};
  one_matrix(FN_INVERSE, s, 0, 1);
  one_matrix(FN_INVERSE, z, 0, 1);
  static const struct { int fn; const char *name; } f[] = {
      {FN_MULTIPLY, "multiply"}, {FN_TRANSPOSE, "transpose"}, {FN_INVERSE, "inverse"}, {FN_VEC4, "vector x matrix"}};
  for (int turn = 0; turn < 2; turn++) {
    for (int k = 0; k < 4; k++)
      if (mats[f[k].fn].n)
        printf("matrix: %-16s %s: %llu answers, %llu with the same bits, at most %lld ulps apart, %.2g of the largest element\n",
               f[k].name, turn ? "of the record" : "made up", (unsigned long long)mats[f[k].fn].n,
               (unsigned long long)mats[f[k].fn].same, (long long)mats[f[k].fn].worst, mats[f[k].fn].rel);
    if (mats[FN_INVERSE].n)
      printf("matrix: of the inverses, the DLL's is the nearer to the exact one %llu times, the native one %llu\n",
             (unsigned long long)mats[FN_INVERSE].nearer[0], (unsigned long long)mats[FN_INVERSE].nearer[1]);
    memset(mats, 0, sizeof mats);
    FILE *r = record && !turn ? fopen(record, "rb") : 0;
    struct { uint32_t fn; float a[16], b[16]; } m;
    while (r && fread(&m, sizeof m, 1, r) == 1) one_matrix((int)(m.fn & 255), m.a, m.b, 1);
    if (r) fclose(r);
  }
}

// --- shaders -------------------------------------------------------------------------------------
static uint64_t nshaders, nconstants;
static void one_shader(const char *what, const uint32_t *tok, uint32_t n) {
  uint32_t g = w32_galloc(4 * n), sem[2] = {w32_galloc(1024), w32_galloc(1024)}, cnt[2] = {w32_galloc(4), w32_galloc(4)};
  memcpy(RC32_H(g), tok, 4 * n);
  uint32_t t[2], out[2] = {w32_galloc(4), w32_galloc(4)}, r[2];
  nshaders++;
  for (int k = 0; k < 2; k++) {
    r[k] = DX(k, "D3DXGetShaderVersion", g);
    t[k] = DX(k, "D3DXGetShaderInputSemantics", g, sem[k], cnt[k]);
  }
  SAME(r[0], r[1], "%s: version 0x%x, 0x%x", what, r[0], r[1]);
  SAME(t[0], t[1], "%s: input semantics 0x%x, 0x%x", what, t[0], t[1]);
  SAME(w32_rd32(cnt[0]), w32_rd32(cnt[1]), "%s: %u input semantics, %u", what, w32_rd32(cnt[0]), w32_rd32(cnt[1]));
  for (uint32_t i = 0; i < 2 * w32_rd32(cnt[0]) && i < 256; i++)
    SAME(w32_rd32(sem[0] + 4 * i), w32_rd32(sem[1] + 4 * i), "%s: input semantics, word %u: %u, %u", what, i,
         w32_rd32(sem[0] + 4 * i), w32_rd32(sem[1] + 4 * i));
  for (int k = 0; k < 2; k++) r[k] = DX(k, "D3DXGetShaderConstantTable", g, out[k]);
  SAME(r[0], r[1], "%s: constant table 0x%x, 0x%x", what, r[0], r[1]);
  uint32_t ct[2] = {w32_rd32(out[0]), w32_rd32(out[1])};
  if (!r[0] && !r[1]) {
    uint32_t d[2] = {w32_galloc(48), w32_galloc(48)}, one = w32_galloc(4);
    for (int k = 0; k < 2; k++) COM(ct[k], 5, d[k]);
    SAME(strcmp(str(w32_rd32(d[0])), str(w32_rd32(d[1]))), 0, "%s: creator %s, %s", what, str(w32_rd32(d[0])), str(w32_rd32(d[1])));
    for (int i = 1; i < 3; i++) SAME(w32_rd32(d[0] + 4 * i), w32_rd32(d[1] + 4 * i), "%s: table description %d", what, i);
    uint32_t count = w32_rd32(d[0] + 8);
    for (uint32_t i = 0; i < count; i++) {
      uint32_t h = COM(ct[0], 8, 0, i);  // GetConstant, the DLL's alone: every name of the table
      w32_wr32(one, 1);
      COM(ct[0], 6, h, d[0], one);
      char name[256];
      snprintf(name, sizeof name, "%s", str(w32_rd32(d[0])));
      uint32_t gn = w32_gstr(name), hr[2], got[2];
      for (int k = 0; k < 2; k++) {
        uint32_t hk = COM(ct[k], 9, 0, gn);
        memset(RC32_H(d[k]), 0, 48);
        w32_wr32(one, 1);
        hr[k] = COM(ct[k], 6, hk, d[k], one);
        got[k] = w32_rd32(one);
      }
      nconstants++;
      SAME(hr[0], hr[1], "%s: %s: description 0x%x, 0x%x", what, name, hr[0], hr[1]);
      SAME(got[0], got[1], "%s: %s: %u descriptions, %u", what, name, got[0], got[1]);
      SAME(strcmp(str(w32_rd32(d[0])), str(w32_rd32(d[1]))), 0, "%s: name %s, %s", what, str(w32_rd32(d[0])), str(w32_rd32(d[1])));
      for (int w = 1; w < 11; w++)
        SAME(w32_rd32(d[0] + 4 * w), w32_rd32(d[1] + 4 * w), "%s: %s: description word %d: %u, %u", what, name, w,
             w32_rd32(d[0] + 4 * w), w32_rd32(d[1] + 4 * w));
      uint32_t v0 = w32_rd32(d[0] + 44), v1 = w32_rd32(d[1] + 44), bytes = w32_rd32(d[0] + 40);
      SAME(!v0, !v1, "%s: %s: default value", what, name);
      if (v0 && v1) SAME(memcmp(RC32_H(v0), RC32_H(v1), bytes), 0, "%s: %s: default value", what, name);
    }
    for (int k = 0; k < 2; k++) SAME(COM(ct[k], 9, 0, w32_gstr("no such constant")), 0, "%s: a constant that isn't there", what);
    for (int k = 0; k < 2; k++) SAME(COM0(ct[k], 2), 0, "%s: references left", what);
    for (int k = 0; k < 2; k++) w32_gfree(d[k], 48);
    w32_gfree(one, 4);
  }
  w32_gfree(g, 4 * n);
  for (int k = 0; k < 2; k++) { w32_gfree(sem[k], 1024); w32_gfree(cnt[k], 4); w32_gfree(out[k], 4); }
}

// --- effects -------------------------------------------------------------------------------------
enum {
  FX_Release = 2, FX_GetDesc, FX_GetParameterDesc, FX_GetTechniqueDesc, FX_GetPassDesc, FX_GetParameter = 8,
  FX_GetParameterByName, FX_GetTechnique = 12, FX_GetTechniqueByName, FX_GetPass, FX_GetAnnotation = 18,
  FX_GetAnnotationByName, FX_SetBool = 22, FX_GetBool, FX_SetInt = 26, FX_GetInt, FX_SetFloat = 30, FX_GetFloat,
  FX_SetFloatArray, FX_GetFloatArray, FX_SetVector, FX_GetVector, FX_SetVectorArray, FX_GetVectorArray, FX_SetMatrix,
  FX_GetMatrix, FX_SetMatrixArray, FX_SetMatrixTranspose = 44, FX_GetMatrixTranspose, FX_SetMatrixTransposeArray,
  FX_GetString = 51, FX_SetTexture, FX_GetTexture, FX_SetTechnique = 58, FX_GetCurrentTechnique, FX_ValidateTechnique,
  FX_IsParameterUsed = 62, FX_Begin, FX_BeginPass, FX_CommitChanges, FX_EndPass, FX_End, FX_SetStateManager = 71,
};
// what reaches a state manager: the state after it, whatever the calls were
typedef struct {
  uint32_t rs[256], ss[512][16], tex[512], shader[2];
  uint8_t rs_set[256], ss_set[512][16], tex_set[512];
  uint32_t f[2][256][4], b[2][16], i[2][16][4];
  uint8_t f_set[2][256], b_set[2][16], i_set[2][16];
  uint64_t calls;
} model;
static model M[2];
static uint32_t managers[2];
static model *model_of(uint32_t g) { return &M[g == managers[1]]; }
#define ON(name) static uint64_t name(rc_ctx *c, uint32_t self, const uint32_t *a) { model *m = model_of(a[0]); (void)c; (void)self; m->calls++;
ON(on_unk) return 1; }
ON(on_other) fprintf(stderr, "an unexpected call of the state manager\n"); fails++; return 0; }
ON(on_rs) m->rs[a[1] & 255] = a[2]; m->rs_set[a[1] & 255] = 1; return 0; }
ON(on_tex) m->tex[a[1] & 511] = a[2]; m->tex_set[a[1] & 511] = 1; return 0; }
ON(on_ss) m->ss[a[1] & 511][a[2] & 15] = a[3]; m->ss_set[a[1] & 511][a[2] & 15] = 1; return 0; }
ON(on_vs) m->shader[0] = a[1]; return 0; }
ON(on_ps) m->shader[1] = a[1]; return 0; }
static void consts(model *m, int ps, const uint32_t *a, int what) {
  for (uint32_t k = 0; k < a[3]; k++) {
    uint32_t r = a[1] + k;
    if (what == 0 && r < 256) { memcpy(m->f[ps][r], RC32_H(a[2] + 16 * k), 16); m->f_set[ps][r] = 1; }
    if (what == 1 && r < 16) { memcpy(m->i[ps][r], RC32_H(a[2] + 16 * k), 16); m->i_set[ps][r] = 1; }
    if (what == 2 && r < 16) { m->b[ps][r] = w32_rd32(a[2] + 4 * k); m->b_set[ps][r] = 1; }
  }
}
ON(on_vf) consts(m, 0, a, 0); return 0; }
ON(on_vi) consts(m, 0, a, 1); return 0; }
ON(on_vb) consts(m, 0, a, 2); return 0; }
ON(on_pf) consts(m, 1, a, 0); return 0; }
ON(on_pi) consts(m, 1, a, 1); return 0; }
ON(on_pb) consts(m, 1, a, 2); return 0; }
static const w32_slot manager_slots[] = {
    {"QueryInterface", 3, 0, on_other}, {"AddRef", 1, 0, on_unk}, {"Release", 1, 0, on_unk}, {"SetTransform", 3, 0, on_other},
    {"SetMaterial", 2, 0, on_other}, {"SetLight", 3, 0, on_other}, {"LightEnable", 3, 0, on_other},
    {"SetRenderState", 3, 0, on_rs}, {"SetTexture", 3, 0, on_tex}, {"SetTextureStageState", 4, 0, on_other},
    {"SetSamplerState", 4, 0, on_ss}, {"SetNPatchMode", 2, 0, on_other}, {"SetFVF", 2, 0, on_other},
    {"SetVertexShader", 2, 0, on_vs}, {"SetVertexShaderConstantF", 4, 0, on_vf}, {"SetVertexShaderConstantI", 4, 0, on_vi},
    {"SetVertexShaderConstantB", 4, 0, on_vb}, {"SetPixelShader", 2, 0, on_ps}, {"SetPixelShaderConstantF", 4, 0, on_pf},
    {"SetPixelShaderConstantI", 4, 0, on_pi}, {"SetPixelShaderConstantB", 4, 0, on_pb},
};

static uint32_t make_device(void) {
  uint32_t d3d = d3d9_create(32), pp = w32_galloc(56), pdev = w32_galloc(4);
  uint32_t v[14] = {64, 64, FMT_X8R8G8B8, 1, 0, 0, 1, 0x10001, 1, 1, FMT_D24S8, 0, 0, 0};
  memcpy(RC32_H(pp), v, sizeof v);
  uint32_t hr = COM(d3d, 16, 0, 1, 0x10001, 0x40, pp, pdev);
  if (hr) { fprintf(stderr, "no device: 0x%x\n", hr); exit(2); }
  return w32_rd32(pdev);
}
static uint64_t shader_hash(uint32_t g) {  // of the bytecode a device's shader was made of
  d3d9_shader *s = (d3d9_shader *)d3d9_obj_get(g, -1);
  if (!s) return 0;
  const uint8_t *p = (const uint8_t *)d3d9_sm_tokens(s->sm);
  uint64_t h = 0xcbf29ce484222325ull;
  for (uint32_t k = 0; k < 4 * d3d9_sm_get_info(s->sm)->ntokens; k++) h = (h ^ p[k]) * 0x100000001b3ull;
  return h;
}

static uint32_t buf[2];  // 16 KB each, for whatever a call answers
static const char *fxname;
static void same_words(const char *what, const char *of, int first, int n) {
  for (int w = first; w < n; w++)
    SAME(w32_rd32(buf[0] + 4 * w), w32_rd32(buf[1] + 4 * w), "%s: %s of %s: word %d: 0x%x, 0x%x", fxname, what, of, w,
         w32_rd32(buf[0] + 4 * w), w32_rd32(buf[1] + 4 * w));
}
static void same_value(const uint32_t *e, const uint32_t *h, const char *name, uint32_t cls, uint32_t type, uint32_t bytes) {
  uint32_t r[2];
#define BOTH(what, slot, ...) do { for (int k = 0; k < 2; k++) { memset(RC32_H(buf[k]), 0xee, 4096); r[k] = COM(e[k], slot, h[k], buf[k], ##__VA_ARGS__); } \
    SAME(r[0], r[1], "%s: %s of %s: 0x%x, 0x%x", fxname, what, name, r[0], r[1]); if (!r[0]) same_words(what, name, 0, 1024); } while (0)
  if (cls <= 3) {
    uint32_t n = bytes / 4;
    BOTH("GetFloatArray", FX_GetFloatArray, n);
    BOTH("GetFloat", FX_GetFloat);
    BOTH("GetBool", FX_GetBool);
    if (!cls) BOTH("GetInt", FX_GetInt);  // (of a vector the DLL's gives a D3DCOLOR, which the game has no use for)
    if (cls == 1) { BOTH("GetVector", FX_GetVector); BOTH("GetVectorArray", FX_GetVectorArray, 4); }
    if (cls >= 2) { BOTH("GetMatrix", FX_GetMatrix); BOTH("GetMatrixTranspose", FX_GetMatrixTranspose); }
  } else if (type == 4) {
    for (int k = 0; k < 2; k++) r[k] = COM(e[k], FX_GetString, h[k], buf[k]);
    SAME(r[0], r[1], "%s: GetString of %s", fxname, name);
    SAME(strcmp(str(w32_rd32(buf[0])), str(w32_rd32(buf[1]))), 0, "%s: string %s: '%s', '%s'", fxname, name,
         str(w32_rd32(buf[0])), str(w32_rd32(buf[1])));
  } else if (type >= 5 && type <= 9) {
    for (int k = 0; k < 2; k++) r[k] = COM(e[k], FX_GetTexture, h[k], buf[k]);
    SAME(r[0], r[1], "%s: GetTexture of %s", fxname, name);
    SAME(w32_rd32(buf[0]), w32_rd32(buf[1]), "%s: texture of %s", fxname, name);
    for (int k = 0; k < 2; k++) if (w32_rd32(buf[k])) COM0(w32_rd32(buf[k]), 2);
  }
}
typedef struct { uint32_t h[2], cls, type, rows, cols, elements, bytes; char name[128]; } param;
static void same_param(const uint32_t *e, uint32_t h0, uint32_t h1, const char *of, param *out);
static void same_annotations(const uint32_t *e, uint32_t h0, uint32_t h1, const char *of, uint32_t n) {
  for (uint32_t i = 0; i < n; i++) {
    uint32_t h[2] = {COM(e[0], FX_GetAnnotation, h0, i), COM(e[1], FX_GetAnnotation, h1, i)};
    param p;
    same_param(e, h[0], h[1], of, &p);
    uint32_t g = w32_gstr(p.name);
    SAME(COM(e[0], FX_GetAnnotationByName, h0, g) == h[0], COM(e[1], FX_GetAnnotationByName, h1, g) == h[1],
         "%s: annotation %s of %s by name", fxname, p.name, of);
  }
  SAME(COM(e[1], FX_GetAnnotation, h1, n), 0, "%s: an annotation more of %s", fxname, of);
}
static void same_param(const uint32_t *e, uint32_t h0, uint32_t h1, const char *of, param *p) {
  uint32_t h[2] = {h0, h1}, r[2];
  for (int k = 0; k < 2; k++) r[k] = COM(e[k], FX_GetParameterDesc, h[k], buf[k]);
  SAME(r[0], r[1], "%s: description of a parameter of %s: 0x%x, 0x%x", fxname, of, r[0], r[1]);
  uint32_t d[11];
  memcpy(d, RC32_H(buf[0]), sizeof d);
  *p = (param){{h0, h1}, d[2], d[3], d[4], d[5], d[6], d[10], ""};
  snprintf(p->name, sizeof p->name, "%s", str(d[0]));
  SAME(strcmp(str(d[0]), str(w32_rd32(buf[1]))), 0, "%s: names %s, %s", fxname, str(d[0]), str(w32_rd32(buf[1])));
  SAME(strcmp(str(d[1]), str(w32_rd32(buf[1] + 4))), 0, "%s: semantics of %s: %s, %s", fxname, p->name, str(d[1]), str(w32_rd32(buf[1] + 4)));
  same_words("description", p->name, 2, 11);
  same_value(e, h, p->name, p->cls, p->type, p->bytes);
  same_annotations(e, h0, h1, p->name, d[7]);
}

static uint32_t textures[8];
static void set_random(const uint32_t *e, const param *p) {
  uint32_t r[2], n = p->bytes / 4, g = buf[0];
  float *v = RC32_H(g);
  for (int k = 0; k < 1024; k++) v[k] = rndf();
#define SET(slot, ...) do { for (int k = 0; k < 2; k++) r[k] = COM(e[k], slot, p->h[k], __VA_ARGS__); \
    SAME(r[0], r[1], "%s: slot %d on %s: 0x%x, 0x%x", fxname, slot, p->name, r[0], r[1]); } while (0)
  uint32_t w = rnd();
  if (p->cls == 4) {
    if (p->type >= 5 && p->type <= 9) SET(FX_SetTexture, textures[w % 8]);
    return;
  }
  uint32_t have = p->elements ? p->elements : 1;
  switch (w % 8) {
    case 0: if (p->cls == 0) { memcpy(&w, v, 4); SET(FX_SetFloat, w); break; }  // fall through
    case 1: SET(FX_SetFloatArray, g, n); break;
    case 2: if (p->cls == 0) { SET(FX_SetInt, w >> 24); break; }  // fall through
    case 3: if (p->cls == 0) { SET(FX_SetBool, w >> 30); break; }  // fall through
    default:
      if (p->cls == 0) { memcpy(&w, v, 4); SET(FX_SetFloat, w); }
      else if (p->cls == 1 && p->elements) SET(FX_SetVectorArray, g, have);
      else if (p->cls == 1) SET(FX_SetVector, g);
      else if (p->elements && w & 0x100) SET(FX_SetMatrixTransposeArray, g, have);
      else if (p->elements) SET(FX_SetMatrixArray, g, have);
      else if (w & 0x100) SET(FX_SetMatrixTranspose, g);
      else SET(FX_SetMatrix, g);
  }
}
// Calls that don't fit the parameter: another count than it has, another kind of value. What each side answers, and what
// is then in the parameter, or in the caller's memory. Not compared, as the two differ and the game makes no such call:
// a count of 0 and GetMatrixTranspose of a number or a vector, which the DLL takes for done and the native one refuses;
// SetInt of a vector, a D3DCOLOR for the DLL; and SetFloatArray of fewer floats than a matrix has, a corner of it there.
static void same_misfits(const uint32_t *e, const param *p) {
  static const struct { int slot, get, counted; } f[] = {
      {FX_SetFloatArray, 0, 1}, {FX_SetVectorArray, 0, 1}, {FX_SetMatrixArray, 0, 1}, {FX_SetMatrixTransposeArray, 0, 1},
      {FX_GetFloatArray, 1, 1}, {FX_GetVectorArray, 1, 1}, {FX_SetVector, 0, 0}, {FX_SetMatrix, 0, 0},
      {FX_SetMatrixTranspose, 0, 0}, {FX_GetVector, 1, 0}, {FX_GetMatrix, 1, 0}, {FX_GetMatrixTranspose, 1, 0}};
  uint32_t r[2], n = p->bytes / 4, have = p->elements ? p->elements : 1;
  const uint32_t counts[] = {1, have - 1, have, have + 1, have + 7, n - 1, n, n + 1, 4 * n};
  if (p->cls == 4 && p->type == 4) return;  // (a string)
  for (int i = 0; i < (int)(sizeof f / sizeof f[0]); i++)
    for (int j = 0; j < (f[i].counted ? 9 : 1); j++) {
      if (!counts[j] || counts[j] > 250 || (f[i].slot == FX_GetMatrixTranspose && p->cls < 2) ||  // (250: buf's room)
          ((f[i].slot == FX_SetFloatArray || f[i].slot == FX_GetFloatArray) && p->cls >= 2 && counts[j] < n)) continue;
      for (int w = 0; w < 4000; w++) w32_wr32(buf[0] + 4 * w, f[i].get ? 0xeeeeeeee : bits_of(rndf()));
      memcpy(RC32_H(buf[1]), RC32_H(buf[0]), 16000);
      for (int k = 0; k < 2; k++) r[k] = COM(e[k], f[i].slot, p->h[k], buf[k], counts[j]);
      SAME(r[0], r[1], "%s: slot %d with a count of %u on %s (class %u, %u of %ux%u): 0x%x, 0x%x", fxname, f[i].slot,
           counts[j], p->name, p->cls, p->elements, p->rows, p->cols, r[0], r[1]);
      if (!f[i].get)
        for (int k = 0; k < 2; k++) COM(e[k], FX_GetFloatArray, p->h[k], buf[k], n);
      char what[64];
      snprintf(what, sizeof what, "what slot %d with a count of %u left", f[i].slot, counts[j]);
      if (p->cls <= 3) same_words(what, p->name, 0, 4000);
    }
  uint32_t w = rnd() >> 24, t = p->cls <= 3 ? 0 : textures[1];
  for (int k = 0; k < 2; k++) r[k] = COM(e[k], FX_SetBool, p->h[k], w & 1);
  SAME(r[0], r[1], "%s: SetBool of %s: 0x%x, 0x%x", fxname, p->name, r[0], r[1]);
  for (int k = 0; k < 2; k++) r[k] = COM(e[k], FX_SetFloat, p->h[k], w);
  SAME(r[0], r[1], "%s: SetFloat of %s: 0x%x, 0x%x", fxname, p->name, r[0], r[1]);
  for (int k = 0; k < 2; k++) r[k] = COM(e[k], FX_SetTexture, p->h[k], t);
  SAME(r[0], r[1], "%s: SetTexture of %s: 0x%x, 0x%x", fxname, p->name, r[0], r[1]);
}
static void same_models(const char *tech, int round) {
  for (int k = 0; k < 256; k++) {
    SAME(M[0].rs_set[k], M[1].rs_set[k], "%s: %s: render state %d set: %d, %d", fxname, tech, k, M[0].rs_set[k], M[1].rs_set[k]);
    if (M[0].rs_set[k]) SAME(M[0].rs[k], M[1].rs[k], "%s: %s: render state %d: %u, %u", fxname, tech, k, M[0].rs[k], M[1].rs[k]);
  }
  for (int k = 0; k < 512; k++) {
    SAME(M[0].tex_set[k], M[1].tex_set[k], "%s: %s: texture %d set: %d, %d", fxname, tech, k, M[0].tex_set[k], M[1].tex_set[k]);
    SAME(M[0].tex[k], M[1].tex[k], "%s: %s: texture %d: 0x%x, 0x%x", fxname, tech, k, M[0].tex[k], M[1].tex[k]);
    for (int i = 0; i < 16; i++) {
      SAME(M[0].ss_set[k][i], M[1].ss_set[k][i], "%s: %s: sampler %d state %d set: %d, %d", fxname, tech, k, i, M[0].ss_set[k][i], M[1].ss_set[k][i]);
      SAME(M[0].ss[k][i], M[1].ss[k][i], "%s: %s: sampler %d state %d: %u, %u", fxname, tech, k, i, M[0].ss[k][i], M[1].ss[k][i]);
    }
  }
  for (int p = 0; p < 2; p++) {
    SAME(shader_hash(M[0].shader[p]), shader_hash(M[1].shader[p]), "%s: %s: %s shader", fxname, tech, p ? "pixel" : "vertex");
    for (int k = 0; k < 256; k++) {
      SAME(M[0].f_set[p][k], M[1].f_set[p][k], "%s: %s: round %d: %cs c%d set: %d, %d", fxname, tech, round, p ? 'p' : 'v', k,
           M[0].f_set[p][k], M[1].f_set[p][k]);
      if (M[0].f_set[p][k] && M[1].f_set[p][k]) {
        checks++;
        if (memcmp(M[0].f[p][k], M[1].f[p][k], 16)) {
          float x[4], y[4];
          memcpy(x, M[0].f[p][k], 16);
          memcpy(y, M[1].f[p][k], 16);
          differ("%s: %s: round %d: %cs c%d: %.9g %.9g %.9g %.9g, %.9g %.9g %.9g %.9g", fxname, tech, round, p ? 'p' : 'v', k, x[0],
                 x[1], x[2], x[3], y[0], y[1], y[2], y[3]);
        }
      }
    }
    for (int k = 0; k < 16; k++) {
      SAME(M[0].b_set[p][k], M[1].b_set[p][k], "%s: %s: %cs b%d set: %d, %d", fxname, tech, p ? 'p' : 'v', k, M[0].b_set[p][k], M[1].b_set[p][k]);
      SAME(!M[0].b[p][k], !M[1].b[p][k], "%s: %s: %cs b%d: %u, %u", fxname, tech, p ? 'p' : 'v', k, M[0].b[p][k], M[1].b[p][k]);
      SAME(M[0].i_set[p][k], M[1].i_set[p][k], "%s: %s: %cs i%d set", fxname, tech, p ? 'p' : 'v', k);
    }
  }
}

static uint64_t neffects, npasses, ncalls[2];
static void one_effect(const char *name, const uint8_t *d, uint32_t size, uint32_t dev, int rounds) {
  uint32_t g = w32_galloc(size), out[2] = {w32_galloc(4), w32_galloc(4)}, err = w32_galloc(4), r[2], e[2];
  memcpy(RC32_H(g), d, size);
  fxname = name;
  neffects++;
  for (int k = 0; k < 2; k++) r[k] = DX(k, "D3DXCreateEffect", dev, g, size, 0, 0, 0, 0, out[k], err);
  SAME(r[0], r[1], "%s: D3DXCreateEffect 0x%x, 0x%x", name, r[0], r[1]);
  if (r[0] || r[1]) return;
  memset(RC32_H(g), 0xdd, size);  // the caller's copy is not needed any more
  for (int k = 0; k < 2; k++) e[k] = w32_rd32(out[k]);
  for (int k = 0; k < 2; k++) COM(e[k], FX_GetDesc, buf[k]);
  if (verbose) printf("%s: creator '%s', '%s'\n", name, str(w32_rd32(buf[0])), str(w32_rd32(buf[1])));
  same_words("description", "the effect", 1, 4);
  uint32_t np = w32_rd32(buf[0] + 4), nt = w32_rd32(buf[0] + 8);
  static const uint32_t ids[4][4] = {{0, 0, 0x000000c0, 0x46000000}, {0x017c18ac, 0x4417103f, 0xf66b518c, 0xbe561eef},
                                     {0xf6ceb4b3, 0x40dd4e4c, 0x8d8d83b8, 0xd50ceae5}, {1, 2, 3, 4}};
  for (int i = 0; i < 4; i++) {
    uint32_t id = w32_galloc(16);
    memcpy(RC32_H(id), ids[i], 16);
    for (int k = 0; k < 2; k++) r[k] = COM(e[k], 0, id, buf[k]);
    SAME(r[0], r[1], "%s: QueryInterface %d: 0x%x, 0x%x", name, i, r[0], r[1]);
    for (int k = 0; k < 2; k++) {
      if (r[k]) continue;
      SAME(w32_rd32(buf[k]), e[k], "%s: QueryInterface %d", name, i);
      COM0(e[k], FX_Release);
    }
    w32_gfree(id, 16);
  }
  param *p = calloc(np + 1, sizeof *p);
  for (uint32_t i = 0; i < np; i++) {
    same_param(e, COM(e[0], FX_GetParameter, 0, i), COM(e[1], FX_GetParameter, 0, i), "the effect", &p[i]);
    uint32_t gn = w32_gstr(p[i].name);
    for (int k = 0; k < 2; k++) SAME(COM(e[k], FX_GetParameterByName, 0, gn), p[i].h[k], "%s: %s by name", name, p[i].name);
  }
  uint32_t t[64][2], pass[64][2];
  char tn[64][128];
  for (uint32_t i = 0; i < nt && i < 64; i++) {
    for (int k = 0; k < 2; k++) {
      t[i][k] = COM(e[k], FX_GetTechnique, i);
      r[k] = COM(e[k], FX_GetTechniqueDesc, t[i][k], buf[k]);
    }
    SAME(r[0], r[1], "%s: technique %u", name, i);
    snprintf(tn[i], sizeof tn[i], "%s", str(w32_rd32(buf[0])));
    SAME(strcmp(tn[i], str(w32_rd32(buf[1]))), 0, "%s: technique %s", name, tn[i]);
    same_words("description", tn[i], 1, 3);
    same_annotations(e, t[i][0], t[i][1], tn[i], w32_rd32(buf[0] + 8));
    uint32_t gn = w32_gstr(tn[i]);
    for (int k = 0; k < 2; k++) {
      SAME(COM(e[k], FX_GetTechniqueByName, gn), t[i][k], "%s: %s by name", name, tn[i]);
      SAME(COM(e[k], FX_ValidateTechnique, t[i][k]), 0, "%s: ValidateTechnique of %s", name, tn[i]);
      pass[i][k] = COM(e[k], FX_GetPass, t[i][k], 0);
      COM(e[k], FX_GetPassDesc, pass[i][k], buf[k]);
    }
    SAME(strcmp(str(w32_rd32(buf[0])), str(w32_rd32(buf[1]))), 0, "%s: pass of %s", name, tn[i]);
    same_words("pass", tn[i], 1, 2);
    for (int w = 2; w < 4; w++) {
      uint32_t x = w32_rd32(buf[0] + 4 * w), y = w32_rd32(buf[1] + 4 * w);
      SAME(!x, !y, "%s: a shader of %s", name, tn[i]);
      if (x && y) SAME(memcmp(RC32_H(x), RC32_H(y), 64), 0, "%s: a shader's bytecode of %s", name, tn[i]);
    }
    for (uint32_t j = 0; j < np; j++) {
      for (int k = 0; k < 2; k++) r[k] = COM(e[k], FX_IsParameterUsed, p[j].h[k], t[i][k]);
      SAME(!r[0], !r[1], "%s: %s used by %s: %u, %u", name, p[j].name, tn[i], r[0], r[1]);
    }
  }
  for (int k = 0; k < 2; k++) {
    SAME(COM(e[k], FX_SetStateManager, managers[k]), 0, "%s: SetStateManager", name);
  }
  for (int round = 0; round < rounds; round++) {
    uint32_t i = rnd() % (nt ? nt : 1), some = round ? rnd() % 4 : 0;
    // the first round has the file's own values; a later one changes each parameter, or some of them
    for (uint32_t j = 0; j < np && round; j++)
      if (!some || rnd() % 4 == 0) set_random(e, &p[j]);
    memset(M, 0, sizeof M);
    for (int k = 0; k < 2; k++) {
      SAME(COM(e[k], FX_SetTechnique, t[i][k]), 0, "%s: SetTechnique", name);
      SAME(COM0(e[k], FX_GetCurrentTechnique), t[i][k], "%s: GetCurrentTechnique", name);
      SAME(COM(e[k], FX_Begin, buf[k], 7), 0, "%s: Begin", name);
      SAME(COM(e[k], FX_BeginPass, 0), 0, "%s: BeginPass", name);
      SAME(COM0(e[k], FX_CommitChanges), 0, "%s: CommitChanges", name);
    }
    same_words("passes", tn[i], 0, 1);
    same_models(tn[i], round);
    if (rnd() % 3 == 0) {  // a change inside the pass, which CommitChanges takes
      for (uint32_t j = 0; j < np; j++) if (rnd() % 3 == 0) set_random(e, &p[j]);
      for (int k = 0; k < 2; k++) SAME(COM0(e[k], FX_CommitChanges), 0, "%s: CommitChanges", name);
      same_models(tn[i], round);
    }
    for (int k = 0; k < 2; k++) {
      SAME(COM0(e[k], FX_EndPass), 0, "%s: EndPass", name);
      SAME(COM0(e[k], FX_End), 0, "%s: End", name);
      ncalls[k] += M[k].calls;
    }
    npasses++;
    for (uint32_t j = 0; j < np && round % 8 == 1; j++) same_value(e, p[j].h, p[j].name, p[j].cls, p[j].type, p[j].bytes);
  }
  for (uint32_t j = 0; j < np; j++) same_misfits(e, &p[j]);
  for (int k = 0; k < 2; k++) SAME(COM0(e[k], FX_Release), 0, "%s: references left", name);
  free(p);
  w32_gfree(g, size);
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: d3dx_compare MODULES [-v] [-r ROUNDS] [-m MATRICES] FILE...\n"); return 2; }
  const char *record = 0;
  int rounds = 400, first = 2;
  for (; first < argc && argv[first][0] == '-'; first++) {
    if (argv[first][1] == 'v') verbose = 1;
    if (argv[first][1] == 'r' && first + 1 < argc) rounds = atoi(argv[++first]);
    else if (argv[first][1] == 'm' && first + 1 < argc) record = argv[++first];
  }
  if (rc32_mem_init()) return 2;
  for (int k = 0; k < IMG_N; k++) {
    char p[1024];
    snprintf(p, sizeof p, "%s/in/%s", argv[1], probe_img[k].name);
    if (probe_image_map(&probe_img[k], p)) return 2;
  }
  probe_bind();
  C = rc32_thread_ctx();
  if (!probe_attach(&probe_img[IMG_CRT]) || !probe_attach(&probe_img[IMG_D3DX])) return 2;

  step_matrix(record);
  uint32_t dev = make_device(), pt = w32_galloc(4);
  for (int k = 0; k < 2; k++) {
    buf[k] = w32_galloc(16384);
    managers[k] = w32_object(w32_vtable(manager_slots, sizeof manager_slots / sizeof *manager_slots, W32_STDCALL, 0), 4);
  }
  for (int k = 1; k < 8; k++) {  // textures[0] is none
    if (COM(dev, 23, 4, 4, 1, 0, FMT_A8R8G8B8, 1, pt, 0)) { fprintf(stderr, "no texture\n"); return 2; }
    textures[k] = w32_rd32(pt);
  }
  for (int ps = 0; ps < 2; ps++) {
    const char *f = ps ? "D3DXGetPixelShaderProfile" : "D3DXGetVertexShaderProfile";
    const char *x = str(DX(0, f, dev)), *y = str(DX(1, f, dev));
    printf("%s: %s, %s\n", f, x, y);
    SAME(strcmp(x, y), 0, "%s: %s, %s", f, x, y);
  }
  static const uint32_t made[][16] = {  // ps_2_0 with v0 and t1; vs_1_1 with a position and a second texture coordinate
      {0xffff0200, 0x0200001f, 0x80000000, 0x900f0000, 0x0200001f, 0x80000000, 0xb0030001, 0x02000001, 0x800f0800, 0x90e40000, 0xffff},
      {0xfffe0101, 0x1f, 0x80000000, 0x900f0000, 0x1f, 0x80010005, 0x900f0003, 0x01, 0xc00f0000, 0x90e40000, 0xffff},
  };
  one_shader("a made-up ps_2_0", made[0], 11);
  one_shader("a made-up vs_1_1", made[1], 11);
  for (int k = first; k < argc; k++) {
    FILE *f = fopen(argv[k], "rb");
    if (!f) { perror(argv[k]); return 2; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    uint8_t *d = malloc((size_t)n + 4);
    if (fread(d, 1, (size_t)n, f) != (size_t)n) return 2;
    fclose(f);
    const char *name = strrchr(argv[k], '/');
    name = name ? name + 1 : argv[k];
    if (n > 8 && !memcmp(d, "\1\t\xff\xfe", 4)) one_effect(name, d, (uint32_t)n, dev, rounds);
    for (long o = 0; o + 12 < n; o++) {  // bytecode at any offset: a version, then what parses to its end
      uint32_t v;
      memcpy(&v, d + o, 4);
      uint32_t kind = v >> 16, major = v >> 8 & 255, minor = v & 255;
      if ((kind != 0xfffe && kind != 0xffff) || major < 1 || major > 3 || minor > 4) continue;
      uint32_t most = (uint32_t)(n - o) / 4;
      char msg[128];
      uint32_t *tok = malloc(4 * (size_t)most);
      memcpy(tok, d + o, 4 * (size_t)most);
      d3d9_sm *sm = d3d9_sm_parse(tok, most, msg, sizeof msg);
      if (sm) {
        uint32_t len = d3d9_sm_get_info(sm)->ntokens;
        char what[256];
        snprintf(what, sizeof what, "%s at 0x%lx", name, o);
        one_shader(what, tok, len);
        o += 4 * (long)len - 1;
        d3d9_sm_free(sm);
      }
      free(tok);
    }
    free(d);
  }
  printf("shaders: %llu, with %llu constants\n", (unsigned long long)nshaders, (unsigned long long)nconstants);
  printf("effects: %llu, %llu passes; calls of the state manager: %llu, %llu\n", (unsigned long long)neffects,
         (unsigned long long)npasses, (unsigned long long)ncalls[0], (unsigned long long)ncalls[1]);
  printf("%llu compared, %llu differ\n", (unsigned long long)checks, (unsigned long long)fails);
  return fails != 0;
}
