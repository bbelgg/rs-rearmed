// d3dx9_42.dll, native: the part of Microsoft's D3DX the game uses, in place of the translated DLL (docs/windows/DESIGN.md
// "D3DX"). The game imports 22 functions. What it calls of them, in every place seen or reachable:
//
//   matrices        D3DXMatrixMultiply, D3DXMatrixTranspose, D3DXMatrixInverse, D3DXVec4Transform (millions of calls a song)
//   shaders         D3DXCreateBuffer, D3DXGetShaderConstantTable, D3DXGetShaderVersion, D3DXGetShaderInputSemantics and
//                   the two profile names: how Gamebryo loads its compiled shaders (.vso, .pso, the .cache files)
//   effects         D3DXCreateEffect of the 23 compiled effects (.fxo) of static.psarc: win32_d3dx_effect.c
//   images          D3DXGetImageInfoFromFileInMemory, for the 13 textures whose model asks for them to be read
//                   straight into the renderer: it says it does not know them, and the game reads them itself, as it reads
//                   the other 5,430
//
// The rest is code the game has and never reaches: the HLSL compiler and assembler (every shader and effect of its files
// is compiled, and the generator of the standard material's HLSL was left out of the shipped game: a shader that is
// not in the .cache files is noted and drawn without, on Windows too), the effect compiler, the textures an
// effect names in annotations (none does), the screenshots of Gamebryo's renderer. Each says so once in the log and fails.
//
// The seam serves these when no translated d3dx9_42 is mapped (win32_dispatch.c); LP_NATIVE_D3DX picks in a build that
// has both (lp_main.c). Written from the public interface (d3dx9math.h, d3dx9shader.h, d3dx9effect.h) and from what
// the DLL answers to the same calls (win-x86/d3dx/tests/d3dx_compare.c), with nothing of its code.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "win32_d3dx.h"
#include "win32_shims.h"

// --- matrices ------------------------------------------------------------------------------------
// Row-major, row vectors on the left. The output may be an input. A product's sums are taken in the order that gives the
// DLL's bits, which was found by trying (d3dx_compare "matrix"): in pairs for the first and the last row and for a
// vector, one after the other for the two rows between.
typedef struct { float m[4][4]; } mat4;
static inline float dot4(const float *a, const mat4 *b, int j, int pairs) {
  float x = a[0] * b->m[0][j], y = a[1] * b->m[1][j], z = a[2] * b->m[2][j], w = a[3] * b->m[3][j];
  return pairs ? (x + y) + (z + w) : ((x + y) + z) + w;
}

static void d_D3DXMatrixMultiply(rc_ctx *c) {
  uint32_t out = w32_arg(c, 0);
  mat4 a, b, r;
  memcpy(&a, RC32_H(w32_arg(c, 1)), sizeof a);
  memcpy(&b, RC32_H(w32_arg(c, 2)), sizeof b);
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++) r.m[i][j] = dot4(a.m[i], &b, j, i == 0 || i == 3);
  memcpy(RC32_H(out), &r, sizeof r);
  w32_ret(c, out, 3);
}

static void d_D3DXMatrixTranspose(rc_ctx *c) {
  uint32_t out = w32_arg(c, 0);
  uint32_t a[4][4], r[4][4];  // moved as words: a NaN keeps its bits
  memcpy(a, RC32_H(w32_arg(c, 1)), sizeof a);
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++) r[i][j] = a[j][i];
  memcpy(RC32_H(out), r, sizeof r);
  w32_ret(c, out, 2);
}

// The inverse by cofactors, from the 2x2 determinants of the upper and the lower two rows; 0 (and nothing written but the
// determinant) for a singular matrix
static void d_D3DXMatrixInverse(rc_ctx *c) {
  uint32_t out = w32_arg(c, 0), pdet = w32_arg(c, 1);
  mat4 a, r;
  memcpy(&a, RC32_H(w32_arg(c, 2)), sizeof a);
  double m[4][4], s[6], t[6];
  for (int k = 0; k < 16; k++) m[k / 4][k % 4] = a.m[k / 4][k % 4];
  static const uint8_t p[6][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};
  for (int k = 0; k < 6; k++) {
    int i = p[k][0], j = p[k][1];
    s[k] = m[0][i] * m[1][j] - m[1][i] * m[0][j];
    t[k] = m[2][i] * m[3][j] - m[3][i] * m[2][j];
  }
  double det = s[0] * t[5] - s[1] * t[4] + s[2] * t[3] + s[3] * t[2] - s[4] * t[1] + s[5] * t[0];
  float fdet = (float)det;
  if (pdet) memcpy(RC32_H(pdet), &fdet, 4);
  if (fdet == 0) {
    w32_ret(c, 0, 3);
    return;
  }
  double d = 1 / det;
  r.m[0][0] = (float)((m[1][1] * t[5] - m[1][2] * t[4] + m[1][3] * t[3]) * d);
  r.m[0][1] = (float)((-m[0][1] * t[5] + m[0][2] * t[4] - m[0][3] * t[3]) * d);
  r.m[0][2] = (float)((m[3][1] * s[5] - m[3][2] * s[4] + m[3][3] * s[3]) * d);
  r.m[0][3] = (float)((-m[2][1] * s[5] + m[2][2] * s[4] - m[2][3] * s[3]) * d);
  r.m[1][0] = (float)((-m[1][0] * t[5] + m[1][2] * t[2] - m[1][3] * t[1]) * d);
  r.m[1][1] = (float)((m[0][0] * t[5] - m[0][2] * t[2] + m[0][3] * t[1]) * d);
  r.m[1][2] = (float)((-m[3][0] * s[5] + m[3][2] * s[2] - m[3][3] * s[1]) * d);
  r.m[1][3] = (float)((m[2][0] * s[5] - m[2][2] * s[2] + m[2][3] * s[1]) * d);
  r.m[2][0] = (float)((m[1][0] * t[4] - m[1][1] * t[2] + m[1][3] * t[0]) * d);
  r.m[2][1] = (float)((-m[0][0] * t[4] + m[0][1] * t[2] - m[0][3] * t[0]) * d);
  r.m[2][2] = (float)((m[3][0] * s[4] - m[3][1] * s[2] + m[3][3] * s[0]) * d);
  r.m[2][3] = (float)((-m[2][0] * s[4] + m[2][1] * s[2] - m[2][3] * s[0]) * d);
  r.m[3][0] = (float)((-m[1][0] * t[3] + m[1][1] * t[1] - m[1][2] * t[0]) * d);
  r.m[3][1] = (float)((m[0][0] * t[3] - m[0][1] * t[1] + m[0][2] * t[0]) * d);
  r.m[3][2] = (float)((-m[3][0] * s[3] + m[3][1] * s[1] - m[3][2] * s[0]) * d);
  r.m[3][3] = (float)((m[2][0] * s[3] - m[2][1] * s[1] + m[2][2] * s[0]) * d);
  memcpy(RC32_H(out), &r, sizeof r);
  w32_ret(c, out, 3);
}

static void d_D3DXVec4Transform(rc_ctx *c) {
  uint32_t out = w32_arg(c, 0);
  float v[4], r[4];
  mat4 m;
  memcpy(v, RC32_H(w32_arg(c, 1)), sizeof v);
  memcpy(&m, RC32_H(w32_arg(c, 2)), sizeof m);
  for (int j = 0; j < 4; j++) r[j] = dot4(v, &m, j, 1);
  memcpy(RC32_H(out), r, sizeof r);
  w32_ret(c, out, 3);
}

// --- objects -------------------------------------------------------------------------------------
uint64_t d3dx_query_interface(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (IID *, out): the object itself, or nothing
  // IUnknown and ID3DXEffect: the game asks an effect for the second. The others it asks for nothing.
  static const uint32_t ids[2][4] = {{0, 0, 0x000000c0, 0x46000000}, {0xf6ceb4b3, 0x40dd4e4c, 0x8d8d83b8, 0xd50ceae5}};
  d3d9_obj *o = d3d9_obj_get(a[0], -1);
  if (!o || !a[1] || !a[2]) return D3DX_INVALIDCALL;
  for (int k = 0; k < (o->kind == D3DXK_EFFECT ? 2 : 1); k++)
    if (!memcmp(RC32_H(a[1]), ids[k], 16)) {
      w32_wr32(a[2], a[0]);
      d3dx_add_ref(c, self, a);
      return 0;
    }
  w32_wr32(a[2], 0);
  return D3DX_E_NOINTERFACE;
}
uint64_t d3dx_add_ref(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c; (void)self;
  d3d9_obj *o = d3d9_obj_get(a[0], -1);
  return o ? d3d9_obj_addref(o) : 0;
}
uint64_t d3dx_release(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c; (void)self;
  d3d9_obj *o = d3d9_obj_get(a[0], -1);
  return o ? d3d9_obj_release(o) : 0;
}

uint32_t d3dx_com(rc_ctx *c, uint32_t obj, int slot, int nargs, const uint32_t *args) {
  uint32_t a[8] = {obj};
  memcpy(a + 1, args, 4 * (size_t)nargs);
  return w32_guest_call(c, w32_rd32(w32_rd32(obj) + 4 * (uint32_t)slot), W32_STDCALL, 0, a, nargs + 1, 0);
}

// ID3DXBuffer
typedef struct { d3d9_obj o; uint32_t mem, size; } buffer;
static void buffer_destroy(d3d9_obj *o) {
  buffer *b = (buffer *)o;
  w32_gfree(b->mem, b->size);
  free(b);
}
static uint64_t b_pointer(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c; (void)self;
  buffer *b = (buffer *)d3d9_obj_get(a[0], D3DXK_BUFFER);
  return b ? b->mem : 0;
}
static uint64_t b_size(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c; (void)self;
  buffer *b = (buffer *)d3d9_obj_get(a[0], D3DXK_BUFFER);
  return b ? b->size : 0;
}
static const w32_slot buffer_slots[] = {
    {"ID3DXBuffer::QueryInterface", 3, 0, d3dx_query_interface}, {"ID3DXBuffer::AddRef", 1, 0, d3dx_add_ref},
    {"ID3DXBuffer::Release", 1, 0, d3dx_release}, {"ID3DXBuffer::GetBufferPointer", 1, 0, b_pointer},
    {"ID3DXBuffer::GetBufferSize", 1, 0, b_size},
};
static void d_D3DXCreateBuffer(rc_ctx *c) {
  uint32_t n = w32_arg(c, 0), out = w32_arg(c, 1), hr = D3DX_INVALIDCALL;
  if (out) {
    buffer *b = calloc(1, sizeof *b);
    hr = D3DX_E_OUTOFMEMORY;
    if (b && (b->mem = w32_galloc(n))) {
      b->size = n;
      b->o.kind = D3DXK_BUFFER;
      b->o.destroy = buffer_destroy;
      uint32_t vt = d3d9_vtable(buffer_slots, sizeof buffer_slots / sizeof *buffer_slots);
      uint32_t g = vt ? d3d9_obj_publish(&b->o, vt) : 0;
      if (g) {
        w32_wr32(out, g);
        hr = 0;
      } else {
        w32_gfree(b->mem, n);
      }
    }
    if (hr) free(b);
  }
  w32_ret(c, hr, 2);
}

// --- shader bytecode -----------------------------------------------------------------------------
uint32_t d3dx_shader_len(const uint32_t *tok, uint32_t max) {
  uint32_t major = max ? tok[0] >> 8 & 0xff : 0;
  for (uint32_t k = 1; k < max;) {
    uint32_t t = tok[k];
    if ((t & 0xffff) == 0xffff) return k + 1;
    if ((t & 0xffff) == 0xfffe) k += 1 + (t >> 16 & 0x7fff);
    else if (major >= 2) k += 1 + (t >> 24 & 15);  // an instruction carries its length
    else for (k++; k < max && tok[k] >> 31; k++) {}  // shader model 1: its operands have the top bit
  }
  return 0;
}

const uint32_t *d3dx_comment(const uint32_t *tok, uint32_t n, uint32_t tag, uint32_t *len) {
  uint32_t major = n ? tok[0] >> 8 & 0xff : 0;
  for (uint32_t k = 1; k < n;) {
    uint32_t t = tok[k];
    if ((t & 0xffff) == 0xffff) break;
    if ((t & 0xffff) == 0xfffe) {
      uint32_t l = t >> 16 & 0x7fff;
      if (l >= 1 && l <= n - k - 1 && tok[k + 1] == tag) {
        *len = l - 1;
        return tok + k + 2;
      }
      k += 1 + l;
    } else if (major >= 2) {
      k += 1 + (t >> 24 & 15);
    } else {
      for (k++; k < n && tok[k] >> 31; k++) {}
    }
  }
  return 0;
}

static uint32_t ct32(const d3dx_ctab *t, uint32_t o) {
  uint32_t v = 0;
  if (o < t->n && t->n - o >= 4) memcpy(&v, t->p + o, 4);
  return v;
}
int d3dx_ctab_open(d3dx_ctab *t, const uint32_t *tok, uint32_t n) {
  uint32_t len;
  const uint32_t *p = d3dx_comment(tok, n, D3DX_TAG('C', 'T', 'A', 'B'), &len);
  if (!p || len < 7) return 0;
  *t = (d3dx_ctab){(const uint8_t *)p, 4 * len, 0};
  uint32_t k = ct32(t, 12), o = ct32(t, 16);
  if (k > t->n / 20 || o > t->n || t->n - o < 20 * k) return 0;
  t->constants = k;
  return 1;
}
int d3dx_ctab_get(const d3dx_ctab *t, uint32_t k, d3dx_constant *c) {
  if (k >= t->constants) return 0;
  uint32_t o = ct32(t, 16) + 20 * k, name = ct32(t, o), ty = ct32(t, o + 12);
  if (ty >= t->n || t->n - ty < 16 || name >= t->n || !memchr(t->p + name, 0, t->n - name)) return 0;
  uint32_t a = ct32(t, o + 4), b = ct32(t, o + 8), d = ct32(t, ty), e = ct32(t, ty + 4), f = ct32(t, ty + 8);
  *c = (d3dx_constant){(const char *)t->p + name, a & 0xffff, a >> 16, b & 0xffff, d & 0xffff, d >> 16,
                       e & 0xffff, e >> 16, f & 0xffff, f >> 16, ct32(t, o + 16)};
  return 1;
}

// ID3DXConstantTable, over a copy of the shader's table in guest memory: names are read from there. A constant's handle
// is the address of its entry in the copy.
typedef struct { d3d9_obj o; uint32_t mem, size, version; d3dx_ctab t; } constants;
static void constants_destroy(d3d9_obj *o) {
  constants *t = (constants *)o;
  w32_gfree(t->mem, t->size);
  free(t);
}
static uint32_t constant_handle(const constants *t, uint32_t k) { return t->mem + ct32(&t->t, 16) + 20 * k; }
static uint32_t g_ctab(const constants *t, uint32_t o) { return o ? t->mem + o : 0; }

static uint64_t c_get_desc(rc_ctx *c, uint32_t self, const uint32_t *a) {  // D3DXCONSTANTTABLE_DESC
  (void)c; (void)self;
  constants *t = (constants *)d3d9_obj_get(a[0], D3DXK_CONSTANTS);
  if (!t || !a[1]) return D3DX_INVALIDCALL;
  w32_wr32(a[1], g_ctab(t, ct32(&t->t, 4)));
  w32_wr32(a[1] + 4, t->version);
  w32_wr32(a[1] + 8, t->t.constants);
  return 0;
}
static uint64_t c_by_name(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (parent, name)
  (void)c; (void)self;
  constants *t = (constants *)d3d9_obj_get(a[0], D3DXK_CONSTANTS);
  const char *name = w32_cstr(a[2]);
  if (!t || !name || a[1]) return 0;  // a parent: a structure's member, which no shader of the game has
  d3dx_constant k;
  for (uint32_t i = 0; i < t->t.constants; i++)
    if (d3dx_ctab_get(&t->t, i, &k) && !strcmp(k.name, name)) return constant_handle(t, i);
  return 0;
}
static uint64_t c_constant_desc(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (handle, D3DXCONSTANT_DESC *, UINT *count)
  (void)c; (void)self;
  constants *t = (constants *)d3d9_obj_get(a[0], D3DXK_CONSTANTS);
  if (!t || !a[1]) return D3DX_INVALIDCALL;
  uint32_t k = (a[1] - constant_handle(t, 0)) / 20;
  d3dx_constant d;
  if (constant_handle(t, k) != a[1] || !d3dx_ctab_get(&t->t, k, &d)) return D3DX_INVALIDCALL;
  uint32_t room = a[3] ? w32_rd32(a[3]) : 1;
  if (a[3]) w32_wr32(a[3], 1);
  if (a[2] && room) {
    uint32_t bytes = d.cls == PC_OBJECT ? 4 : 4 * d.rows * d.cols;
    uint32_t v[12] = {RC32_G(d.name), d.set, d.reg, d.count, d.cls, d.type, d.rows, d.cols, d.elements, d.members,
                      bytes * (d.elements ? d.elements : 1), g_ctab(t, d.dflt)};
    memcpy(RC32_H(a[2]), v, sizeof v);
  }
  return 0;
}
static const w32_slot constants_slots[] = {
    {"ID3DXConstantTable::QueryInterface", 3, 0, d3dx_query_interface},
    {"ID3DXConstantTable::AddRef", 1, 0, d3dx_add_ref},
    {"ID3DXConstantTable::Release", 1, 0, d3dx_release},
    {"ID3DXConstantTable::GetBufferPointer", 1, 0, 0},
    {"ID3DXConstantTable::GetBufferSize", 1, 0, 0},
    {"ID3DXConstantTable::GetDesc", 2, 0, c_get_desc},
    {"ID3DXConstantTable::GetConstantDesc", 4, 0, c_constant_desc},
    {"ID3DXConstantTable::GetSamplerIndex", 2, 0, 0},
    {"ID3DXConstantTable::GetConstant", 3, 0, 0},
    {"ID3DXConstantTable::GetConstantByName", 3, 0, c_by_name},
    {"ID3DXConstantTable::GetConstantElement", 3, 0, 0},
    {"ID3DXConstantTable::SetDefaults", 2, 0, 0},
    {"ID3DXConstantTable::SetValue", 5, 0, 0},
    {"ID3DXConstantTable::SetBool", 4, 0, 0},
    {"ID3DXConstantTable::SetBoolArray", 5, 0, 0},
    {"ID3DXConstantTable::SetInt", 4, 0, 0},
    {"ID3DXConstantTable::SetIntArray", 5, 0, 0},
    {"ID3DXConstantTable::SetFloat", 4, 0, 0},
    {"ID3DXConstantTable::SetFloatArray", 5, 0, 0},
    {"ID3DXConstantTable::SetVector", 4, 0, 0},
    {"ID3DXConstantTable::SetVectorArray", 5, 0, 0},
    {"ID3DXConstantTable::SetMatrix", 4, 0, 0},
    {"ID3DXConstantTable::SetMatrixArray", 5, 0, 0},
    {"ID3DXConstantTable::SetMatrixPointerArray", 5, 0, 0},
    {"ID3DXConstantTable::SetMatrixTranspose", 4, 0, 0},
    {"ID3DXConstantTable::SetMatrixTransposeArray", 5, 0, 0},
    {"ID3DXConstantTable::SetMatrixTransposePointerArray", 5, 0, 0},
};

#define SHADER_MAX (1u << 20)  // DWORDs looked at for a shader's end: these calls are given no length

static void d_D3DXGetShaderConstantTable(rc_ctx *c) {
  uint32_t fn = w32_arg(c, 0), out = w32_arg(c, 1), hr = D3DX_INVALIDCALL;
  if (fn && out) {
    w32_wr32(out, 0);
    const uint32_t *tok = RC32_H(fn);
    d3dx_ctab t;
    constants *k = 0;
    hr = D3DX_INVALIDDATA;
    if (d3dx_ctab_open(&t, tok, d3dx_shader_len(tok, SHADER_MAX))) {
      hr = D3DX_E_OUTOFMEMORY;
      if ((k = calloc(1, sizeof *k)) && (k->mem = w32_galloc(t.n))) {
        memcpy(RC32_H(k->mem), t.p, t.n);
        k->size = t.n;
        k->version = tok[0];
        k->t = (d3dx_ctab){RC32_H(k->mem), t.n, t.constants};
        k->o.kind = D3DXK_CONSTANTS;
        k->o.destroy = constants_destroy;
        uint32_t vt = d3d9_vtable(constants_slots, sizeof constants_slots / sizeof *constants_slots);
        uint32_t g = vt ? d3d9_obj_publish(&k->o, vt) : 0;
        if (g) {
          w32_wr32(out, g);
          hr = 0;
        } else {
          w32_gfree(k->mem, t.n);
        }
      }
      if (hr) free(k);
    }
  }
  w32_ret(c, hr, 2);
}

static void d_D3DXGetShaderVersion(rc_ctx *c) {
  uint32_t fn = w32_arg(c, 0);
  w32_ret(c, fn ? w32_rd32(fn) : 0, 1);
}

// The inputs a shader declares, as D3DXSEMANTICs (usage, index), in the order of their declarations. A pixel shader before
// model 3 declares registers alone: t1 is TEXCOORD1, and v0 and v1 are both COLOR0, as the DLL has it.
static void d_D3DXGetShaderInputSemantics(rc_ctx *c) {
  uint32_t fn = w32_arg(c, 0), sem = w32_arg(c, 1), pn = w32_arg(c, 2), n = 0;
  if (!fn) {
    w32_ret(c, D3DX_INVALIDCALL, 3);
    return;
  }
  const uint32_t *tok = RC32_H(fn);
  uint32_t len = d3dx_shader_len(tok, SHADER_MAX);
  for (uint32_t k = 1; k + 2 < len;) {
    uint32_t t = tok[k];
    if ((t & 0xffff) == 0xffff) break;
    if ((t & 0xffff) == 0xfffe) {
      k += 1 + (t >> 16 & 0x7fff);
      continue;
    }
    uint32_t reg = tok[k + 2], type = (reg >> 28 & 7) | (reg >> 8 & 0x18);
    int bare = tok[0] >> 16 == 0xffff && (tok[0] >> 8 & 0xff) < 3;
    if ((t & 0xffff) == 31 && (type == 1 || (bare && type == 3))) {  // dcl of an input register, or a t register
      if (sem) {
        w32_wr32(sem + 8 * n, bare ? (type == 3 ? 5 : 10) : tok[k + 1] & 31);
        w32_wr32(sem + 8 * n + 4, !bare ? tok[k + 1] >> 16 & 15 : type == 3 ? reg & 0x7ff : 0);
      }
      n++;
    }
    if ((tok[0] >> 8 & 0xff) >= 2) k += 1 + (t >> 24 & 15);
    else for (k++; k < len && tok[k] >> 31; k++) {}
  }
  if (pn) w32_wr32(pn, n);
  w32_ret(c, 0, 3);
}

// The best profile the device takes: from its caps' shader versions
static uint32_t profile(rc_ctx *c, int ps) {
  uint32_t dev = w32_arg(c, 0);
  if (!dev) return 0;
  uint32_t caps = w32_galloc(304);
  uint32_t v = caps && !d3dx_com(c, dev, 7 /* GetDeviceCaps */, 1, &caps) ? w32_rd32(caps + (ps ? 204 : 196)) : 0;
  w32_gfree(caps, 304);
  char s[16];
  snprintf(s, sizeof s, "%cs_%u_%u", ps ? 'p' : 'v', v >> 8 & 15, v & 15);
  return v ? w32_gstr(s) : 0;
}
static void d_D3DXGetVertexShaderProfile(rc_ctx *c) { w32_ret(c, profile(c, 0), 1); }
static void d_D3DXGetPixelShaderProfile(rc_ctx *c) { w32_ret(c, profile(c, 1), 1); }

// --- effects -------------------------------------------------------------------------------------
static void left_out(const char *what);

// (device, data, size, defines, include, flags, pool, ppEffect, ppErrors)
static void d_D3DXCreateEffect(rc_ctx *c) {
  uint32_t dev = w32_arg(c, 0), data = w32_arg(c, 1), size = w32_arg(c, 2), out = w32_arg(c, 7), errors = w32_arg(c, 8);
  uint32_t g = 0, hr = D3DX_INVALIDCALL;
  if (errors) w32_wr32(errors, 0);
  if (dev && data && size) {
    if (size >= 4 && w32_rd32(data) == 0xfeff0901u) {
      hr = d3dx_effect_new(c, dev, data, size, &g);
    } else {
      left_out("D3DXCreateEffect of an effect that is not compiled");
      hr = D3DX_INVALIDDATA;
    }
  }
  if (out) w32_wr32(out, g);
  w32_ret(c, hr, 9);
}

// --- images --------------------------------------------------------------------------------------
// The one caller asks this first, for a .dds, .tga or .bmp file, and on a failure reads the file with the engine's own
// readers, as it does every texture a model doesn't ask to have read straight into the renderer. Those make the same
// texture of the 13 that do (docs/windows/TESTING.md), so there is no second reader here.
static void d_D3DXGetImageInfoFromFileInMemory(rc_ctx *c) { w32_ret(c, D3DX_INVALIDDATA, 3); }

// --- what the game never reaches -----------------------------------------------------------------
static void left_out(const char *what) {
  d3d9_log_once("d3dx: %s: the native D3DX leaves it out, as the game's own files never need it (Microsoft's has it: a "
                "build with LP_BUILD_D3DX=1, started with LP_NATIVE_D3DX=0)\n", what);
}
// first, last: the arguments that pointers to objects go to (the result, the errors' text), each cleared, as D3DX clears
// them: after a failure the game looks at the errors it was given
#define LEFT_OUT(name, words, first, last) \
  static void d_##name(rc_ctx *c) { \
    left_out(#name); \
    for (int k = first; k <= last; k++) \
      if (w32_arg(c, k)) w32_wr32(w32_arg(c, k), 0); \
    w32_ret(c, D3DX_E_NOTIMPL, words); \
  }
LEFT_OUT(D3DXAssembleShader, 7, 5, 6)
LEFT_OUT(D3DXCompileShader, 10, 7, 9)
LEFT_OUT(D3DXCreateEffectCompiler, 7, 5, 6)
LEFT_OUT(D3DXCreateTextureFromFileExA, 14, 13, 13)
LEFT_OUT(D3DXCreateTextureFromFileInMemory, 4, 3, 3)
LEFT_OUT(D3DXCreateCubeTextureFromFileInMemory, 4, 3, 3)
LEFT_OUT(D3DXCreateCubeTextureFromFileInMemoryEx, 14, 13, 13)
LEFT_OUT(D3DXCreateVolumeTextureFromFileInMemory, 4, 3, 3)
LEFT_OUT(D3DXCreateVolumeTextureFromFileInMemoryEx, 16, 15, 15)
LEFT_OUT(D3DXSaveSurfaceToFileInMemory, 5, 0, 0)

#define E(n) {#n, d_##n}
static const w32_export fns[] = {
    E(D3DXAssembleShader), E(D3DXCompileShader), E(D3DXCreateBuffer), E(D3DXCreateCubeTextureFromFileInMemory),
    E(D3DXCreateCubeTextureFromFileInMemoryEx), E(D3DXCreateEffect), E(D3DXCreateEffectCompiler),
    E(D3DXCreateTextureFromFileExA), E(D3DXCreateTextureFromFileInMemory), E(D3DXCreateVolumeTextureFromFileInMemory),
    E(D3DXCreateVolumeTextureFromFileInMemoryEx), E(D3DXGetImageInfoFromFileInMemory), E(D3DXGetPixelShaderProfile),
    E(D3DXGetShaderConstantTable), E(D3DXGetShaderInputSemantics), E(D3DXGetShaderVersion),
    E(D3DXGetVertexShaderProfile), E(D3DXMatrixInverse), E(D3DXMatrixMultiply), E(D3DXMatrixTranspose),
    E(D3DXSaveSurfaceToFileInMemory), E(D3DXVec4Transform),
};
W32_DLL(w32_dll_d3dx9_42, "d3dx9_42.dll", fns, 0);
