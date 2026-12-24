// Host test of the native D3DX (win-x86/shims/win32_d3dx.c, win32_d3dx_effect.c): no game, no DLL and no graphics. The
// calls go as the guest's do, arguments on a guest stack; the device and the effect's state manager are objects of the
// test's that write down what they are told. The shaders and the compiled effect are made here, word by word.
//
//   test_d3dx    the matrices, a buffer, a shader's constant table and inputs, the effect (its descriptions, its values,
//                what a pass sets: states, a sampler's texture, constants by columns and in arrays, a preshader's), what is
//                left out, and the effect damaged: cut off at every length, and with bytes changed. "N passed, 0 failed"
//
// Held to Microsoft's DLL itself it is by d3dx_compare (win-x86/d3dx/tests), which needs the DLL and the game's files.
#include <math.h>
#include <sanitizer/common_interface_defs.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "win32_d3dx.h"
#include "win32_shims.h"

void rc32_hostfn_hook_add(rc32_hostfn_hook h) { (void)h; }
int w32_log;
uint32_t rc32_call(rc_ctx *c, uint32_t fn, const uint32_t *args, int nargs, uint32_t ecx, uint32_t edx, uint32_t *hi) {
  (void)c; (void)args; (void)nargs; (void)ecx; (void)edx; (void)hi;
  fprintf(stderr, "rc32_call(0x%x) in the D3DX test\n", fn);
  abort();
}
_Noreturn void rc_fail(const char *what, uint64_t addr) {
  fprintf(stderr, "rc_fail: %s at 0x%llx\n", what, (unsigned long long)addr);
  abort();
}
static rc_ctx ctx;
rc_ctx *rc32_thread_ctx(void) { return &ctx; }

// The guest memory the native D3DX asks for (the Makefile gives its two files these in the place of w32_galloc and
// w32_gfree), as the address sanitizer doesn't watch the guest's window: a block ends where a page nobody may read
// begins, and a freed one can't be read either until all the other places have had their turn. So a read past the end of
// a file's copy, or of one that is gone, ends the test.
#define ROOM 65536u  // of a place, and what nobody may read after it
#define PLACES 64
static uint32_t places, sizes[PLACES];
uint32_t test_galloc(uint32_t size) {
  static uint32_t turn;
  uint32_t page = (uint32_t)getpagesize(), n = size ? size : 1;
  if (!places) {
    places = (rc32_alloc((2 * PLACES + 1) * ROOM) + ROOM - 1) & ~(ROOM - 1);
    rc32_mem_guard(places, 2 * PLACES * ROOM);
  }
  for (int k = 0; k < PLACES && n <= ROOM; k++) {
    uint32_t at = turn++ % PLACES, end = places + (2 * at + 1) * ROOM;
    if (sizes[at]) continue;
    sizes[at] = n;
    rc32_mem_fresh(end - ((n + page - 1) & ~(page - 1)), (n + page - 1) & ~(page - 1));
    return end - n;
  }
  return 0;
}
void test_gfree(uint32_t g, uint32_t size) {
  if (!g) return;
  uint32_t at = (g - places) / (2 * ROOM), n = size ? size : 1;
  if (at >= PLACES || sizes[at] != n || g != places + (2 * at + 1) * ROOM - n) {
    fprintf(stderr, "no block of %u bytes at 0x%x to free in the D3DX test\n", size, g);
    abort();
  }
  sizes[at] = 0;
  rc32_mem_guard(places + 2 * at * ROOM, ROOM);
}

static int passed, failed;
static void check(int ok, const char *fmt, ...) {
  if (ok) { passed++; return; }
  failed++;
  va_list ap;
  va_start(ap, fmt);
  printf("FAIL ");
  vprintf(fmt, ap);
  printf("\n");
  va_end(ap);
}

// --- calls ---------------------------------------------------------------------------------------
extern const w32_dll w32_dll_d3dx9_42;
static uint32_t dx_(const char *name, int n, const uint32_t *a) {
  for (int k = 0; k < w32_dll_d3dx9_42.n; k++) {
    if (strcmp(w32_dll_d3dx9_42.fns[k].name, name)) continue;
    uint32_t esp = (uint32_t)ctx.r[4];
    ctx.r[4] = esp - 4 * (uint32_t)n;
    memcpy(RC32_H((uint32_t)ctx.r[4]), a, 4 * (size_t)n);
    w32_dll_d3dx9_42.fns[k].fn(&ctx);
    check((uint32_t)ctx.r[4] == esp, "%s removed its %d arguments", name, n);
    ctx.r[4] = esp;
    return (uint32_t)ctx.r[0];
  }
  check(0, "%s is there", name);
  return 0;
}
#define N(...) (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4), (uint32_t[]){__VA_ARGS__}
#define DX(name, ...) dx_(name, N(__VA_ARGS__))
static uint32_t com_(uint32_t obj, int slot, int n, const uint32_t *a) { return d3dx_com(&ctx, obj, slot, n, a); }
#define COM(obj, slot, ...) com_(obj, slot, N(__VA_ARGS__))
#define COM0(obj, slot) com_(obj, slot, 0, (uint32_t[]){0})
static uint32_t gcopy(const void *p, uint32_t n) { uint32_t g = w32_galloc(n); memcpy(RC32_H(g), p, n); return g; }
static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float gf(uint32_t g) { float f; memcpy(&f, RC32_H(g), 4); return f; }
static int is(uint32_t g, const char *s) { return g && !strcmp(RC32_H(g), s); }

// --- the device and the state manager --------------------------------------------------------------
static struct {
  uint32_t rs[256], tex[16], ss[16][16], vs, ps, b[16];
  float vc[256][4], pc[256][4];
  int commits;
} S;
static int refs[4], no_shader;  // of the device, the manager, the texture; shaders alive
#define FN(name) static uint64_t name(rc_ctx *c, uint32_t self, const uint32_t *a)
FN(ref_add) { (void)c; (void)self; return (uint64_t)++refs[w32_rd32(a[0] + 4)]; }
FN(ref_drop) { (void)c; (void)self; return (uint64_t)--refs[w32_rd32(a[0] + 4)]; }
static uint32_t object_of(uint32_t kind);
FN(dev_caps) {
  (void)c; (void)self;
  memset(RC32_H(a[1]), 0, 304);
  w32_wr32(a[1] + 196, 0xfffe0300);
  w32_wr32(a[1] + 204, 0xffff0300);
  return 0;
}
FN(dev_shader) {  // CreateVertexShader, CreatePixelShader: the version says which
  (void)c; (void)self;
  if (no_shader) return D3DX_INVALIDCALL;
  uint32_t g = object_of(3);
  w32_wr32(g + 8, w32_rd32(a[1]));
  w32_wr32(a[2], g);
  refs[3]++;
  return 0;
}
FN(set_rs) { (void)c; (void)self; S.rs[a[1] & 255] = a[2]; return 0; }
FN(set_tex) { (void)c; (void)self; S.tex[a[1] & 15] = a[2]; return 0; }
FN(set_ss) { (void)c; (void)self; S.ss[a[1] & 15][a[2] & 15] = a[3]; return 0; }
FN(set_vs) { (void)c; (void)self; S.vs = a[1]; return 0; }
FN(set_ps) { (void)c; (void)self; S.ps = a[1]; return 0; }
FN(set_vc) { (void)c; (void)self; S.commits++; memcpy(S.vc[a[1]], RC32_H(a[2]), 16 * (size_t)a[3]); return 0; }
FN(set_pc) { (void)c; (void)self; S.commits++; memcpy(S.pc[a[1]], RC32_H(a[2]), 16 * (size_t)a[3]); return 0; }
FN(set_pb) { (void)c; (void)self; for (uint32_t k = 0; k < a[3]; k++) S.b[a[1] + k] = w32_rd32(a[2] + 4 * k); return 0; }
static w32_slot device_slots[110] = {{"QueryInterface", 3, 0, 0}, {"AddRef", 1, 0, ref_add}, {"Release", 1, 0, ref_drop}};
static const w32_slot manager_slots[21] = {
    {"QueryInterface", 3, 0, 0}, {"AddRef", 1, 0, ref_add}, {"Release", 1, 0, ref_drop}, {"3", 3, 0, 0}, {"4", 2, 0, 0},
    {"5", 3, 0, 0}, {"6", 3, 0, 0}, {"SetRenderState", 3, 0, set_rs}, {"SetTexture", 3, 0, set_tex}, {"9", 4, 0, 0},
    {"SetSamplerState", 4, 0, set_ss}, {"11", 2, 0, 0}, {"12", 2, 0, 0}, {"SetVertexShader", 2, 0, set_vs},
    {"SetVertexShaderConstantF", 4, 0, set_vc}, {"15", 4, 0, 0}, {"16", 4, 0, 0}, {"SetPixelShader", 2, 0, set_ps},
    {"SetPixelShaderConstantF", 4, 0, set_pc}, {"19", 4, 0, 0}, {"SetPixelShaderConstantB", 4, 0, set_pb},
};
static uint32_t object_of(uint32_t kind) {
  uint32_t g = w32_galloc(16);
  w32_wr32(g, kind == 1 ? w32_vtable(manager_slots, 21, W32_STDCALL, 0xbad) : w32_vtable(device_slots, 110, W32_STDCALL, 0xbad));
  w32_wr32(g + 4, kind);
  return g;
}

// --- a compiled effect -----------------------------------------------------------------------------
typedef struct { uint32_t w[4096], n; } words;
static uint32_t put(words *w, uint32_t v) { w->w[w->n] = v; return w->n++; }
static uint32_t puts_(words *w, const char *s) {  // a string: its bytes, padded
  uint32_t at = w->n, n = (uint32_t)strlen(s) + 1;
  memset(w->w + at, 0, (n + 3) & ~3u);
  memcpy(w->w + at, s, n);
  w->n += (n + 3) / 4;
  return at;
}
static void put_all(words *w, const uint32_t *v, uint32_t n) { memcpy(w->w + w->n, v, 4 * (size_t)n); w->n += n; }

typedef struct { const char *name; uint32_t set, reg, count, cls, type, rows, cols, elements; } con;
static void comment(words *w, uint32_t tag, const words *body) {
  put(w, 0xfffe | (body->n + 1) << 16);
  put(w, tag);
  put_all(w, body->w, body->n);
}
static void ctab(words *w, uint32_t version, const con *c, uint32_t n) {
  static words t;
  t.n = 7 + 5 * n;
  uint32_t head[7] = {28, 0, version, n, 28, 0, 0};
  head[1] = 4 * puts_(&t, "the test");
  memcpy(t.w, head, sizeof head);
  for (uint32_t k = 0; k < n; k++) {
    uint32_t name = 4 * puts_(&t, c[k].name), type = 4 * t.n;
    put(&t, c[k].cls | c[k].type << 16);
    put(&t, c[k].rows | c[k].cols << 16);
    put(&t, c[k].elements);
    put(&t, 0);
    uint32_t e[5] = {name, c[k].set | c[k].reg << 16, c[k].count, type, 0};
    memcpy(t.w + 7 + 5 * k, e, sizeof e);
  }
  comment(w, D3DX_TAG('C', 'T', 'A', 'B'), &t);
}
static void vertex_shader(words *w) {
  static const con c[] = {{"WVP", RS_FLOAT4, 0, 4, PC_MATRIX_COLUMNS, PT_FLOAT, 4, 4, 1},
                          {"Offsets", RS_FLOAT4, 4, 2, PC_VECTOR, PT_FLOAT, 1, 2, 3}};  // two of its three are used
  put(w, 0xfffe0300);
  ctab(w, 0xfffe0300, c, 2);
  static const uint32_t code[] = {0x0200001f, 0x80000000, 0x900f0000, 0x0200001f, 0x80020005, 0x900f0001,  // POSITION0, TEXCOORD2
                                  0x0200001f, 0x80000000, 0xe00f0000, 0x03000014, 0xe00f0000, 0x90e40000, 0xa0e40000, 0xffff};
  put_all(w, code, sizeof code / 4);
}
// Its preshader: b0 = (Tint.x >= 0) != 0, by cmp; c3.xy = Tint.yz * 2 + On; c5.x = dot(Tint.xyzw, Tint.xyzw)
static void pixel_shader(words *w) {
  static const con in[] = {{"Tint", RS_FLOAT4, 0, 1, PC_VECTOR, PT_FLOAT, 1, 4, 1}, {"On", RS_FLOAT4, 1, 1, PC_SCALAR, PT_BOOL, 1, 1, 1}};
  static const con c[] = {{"Tint", RS_FLOAT4, 0, 1, PC_VECTOR, PT_FLOAT, 1, 4, 1}, {"On", RS_BOOL, 2, 1, PC_SCALAR, PT_BOOL, 1, 1, 1},
                          {"TexS", RS_SAMPLER, 1, 1, PC_OBJECT, PT_SAMPLER2D, 1, 1, 1}};
  static words p, t;
  p.n = t.n = 0;
  put(&p, 0x46580200);
  ctab(&p, 0x46580200, in, 2);
  double lit[4] = {2, 2, 0, 1};
  put(&t, 4);
  memcpy(t.w + t.n, lit, sizeof lit);
  t.n += 8;
  comment(&p, D3DX_TAG('C', 'L', 'I', 'T'), &t);
  t.n = 0;
  static const uint32_t ins[] = {5,
      0x30000001, 3, 0, 2, 0, 0, 1, 3, 0, 1, 2, 0, 5, 0,         // cmp b0, Tint.x, 1, 0
      0xa0500002, 2, 0, 1, 0, 0, 2, 1, 0, 7, 0,                  // mul r0.xy, 2, Tint.yz
      0xa0400002, 2, 0, 2, 4, 0, 7, 0, 0, 4, 12,                 // add c3.xy, On, r0.xy
      0x50000004, 2, 0, 2, 0, 0, 2, 0, 0, 7, 2,                  // dot r0.z, Tint, Tint
      0x10000001, 1, 0, 7, 2, 0, 4, 20};                         // mov c5.x, r0.z
  put_all(&t, ins, sizeof ins / 4);
  comment(&p, D3DX_TAG('F', 'X', 'L', 'C'), &t);
  put(w, 0xffff0300);
  comment(w, D3DX_TAG('P', 'R', 'E', 'S'), &p);
  ctab(w, 0xffff0300, c, 3);
  static const uint32_t code[] = {0x0200001f, 0x80020005, 0x900f0000, 0x02000001, 0x800f0800, 0xa0e40000, 0xffff};
  put_all(w, code, sizeof code / 4);
}

static uint32_t name_(words *f, const char *s) {  // of the first part: a length, the bytes; its offset
  uint32_t at = put(f, *s ? (uint32_t)strlen(s) + 1 : 0);
  if (*s) puts_(f, s);
  else put(f, 0);
  return 4 * at - 8;
}
static uint32_t type_(words *f, uint32_t type, uint32_t cls, const char *name, const char *sem, uint32_t elements, uint32_t a, uint32_t b) {
  uint32_t n = name_(f, name), s = name_(f, sem), at = f->n;
  put_all(f, (uint32_t[]){type, cls, n, s, elements, a, b}, cls <= PC_MATRIX_COLUMNS ? 7 : 5);
  return 4 * at - 8;
}
static uint32_t values(words *f, const uint32_t *v, uint32_t n) { uint32_t at = f->n; put_all(f, v, n); return 4 * at - 8; }
#define V(f, ...) values(f, (uint32_t[]){__VA_ARGS__}, sizeof((uint32_t[]){__VA_ARGS__}) / 4)

static uint32_t effect_file(words *f) {
  static words s;  // the second part
  s.n = f->n = 0;
  put(f, 0xfeff0901);
  put(f, 0);
  put_all(&s, (uint32_t[]){6, 1, 0, 8}, 4);
  float m[16];
  for (int k = 0; k < 16; k++) m[k] = (float)k;
  uint32_t mat[16];
  memcpy(mat, m, sizeof mat);
#define PARAM(t, v, ann) do { uint32_t t_ = (t), v_ = (v); put_all(&s, (uint32_t[]){t_, v_, 0, ann}, 4); } while (0)
#define PAIR(t, v) do { uint32_t t_ = (t), v_ = (v); put(&s, t_); put(&s, v_); } while (0)
  PARAM(type_(f, PT_FLOAT, PC_MATRIX_ROWS, "WVP", "WORLDVIEWPROJECTION", 0, 4, 4), values(f, mat, 16), 0);
  PARAM(type_(f, PT_FLOAT, PC_VECTOR, "Tint", "", 0, 4, 1), V(f, bits(1), bits(0.5f), bits(0.25f), bits(3)), 0);
  PARAM(type_(f, PT_FLOAT, PC_VECTOR, "Offsets", "", 3, 2, 1), V(f, bits(1), bits(2), bits(3), bits(4), bits(5), bits(6)), 0);
  PARAM(type_(f, PT_BOOL, PC_SCALAR, "On", "", 0, 1, 1), V(f, 1), 0);
  PARAM(type_(f, PT_TEXTURE, PC_OBJECT, "Tex", "", 0, 0, 0), V(f, 1), 2);
  PAIR(type_(f, PT_STRING, PC_OBJECT, "NTM", "", 0, 0, 0), V(f, 2));
  PAIR(type_(f, PT_INT, PC_SCALAR, "NTMIndex", "", 0, 1, 1), V(f, 7));
  uint32_t of_tex = type_(f, PT_TEXTURE, PC_OBJECT, "", "", 0, 0, 0), of_int = type_(f, PT_INT, PC_SCALAR, "", "", 0, 1, 1);
  uint32_t v_tex = V(f, 3), v_two = V(f, 2), v_three = V(f, 3), v_zero = V(f, 0), v_five = V(f, 5);
  PARAM(type_(f, PT_SAMPLER2D, PC_OBJECT, "TexS", "", 0, 0, 0),
        V(f, 3, 164, 256, of_tex, v_tex, 165, 256, of_int, v_three, 170, 256, of_int, v_two), 0);
  uint32_t of_vs = type_(f, PT_VERTEXSHADER, PC_OBJECT, "", "", 0, 0, 0), of_ps = type_(f, PT_PIXELSHADER, PC_OBJECT, "", "", 0, 0, 0);
  uint32_t v_vs = V(f, 4), v_ps = V(f, 5), tn = name_(f, "Draw"), pn = name_(f, "P0");
  put_all(&s, (uint32_t[]){tn, 1, 1}, 3);
  PAIR(type_(f, PT_BOOL, PC_SCALAR, "Shown", "", 0, 1, 1), V(f, 1));
  put_all(&s, (uint32_t[]){pn, 0, 4, 146, 0, of_vs, v_vs, 147, 0, of_ps, v_ps, 0, 0, of_int, v_zero, 6, 0, of_int, v_five}, 19);
  static words vs, ps;
  vs.n = ps.n = 0;
  vertex_shader(&vs);
  pixel_shader(&ps);
  put_all(&s, (uint32_t[]){2, 3, 1, 0, 2, 5}, 6);
  puts_(&s, "base");
  put_all(&s, (uint32_t[]){0, 0, 0xffffffff, 1, 0, 4 * ps.n}, 6);
  put_all(&s, ps.w, ps.n);
  put_all(&s, (uint32_t[]){0, 0, 0xffffffff, 0, 0, 4 * vs.n}, 6);
  put_all(&s, vs.w, vs.n);
  put_all(&s, (uint32_t[]){0xffffffff, 5, 0, 0, 1, 4}, 6);
  puts_(&s, "Tex");
  f->w[1] = 4 * f->n - 8;
  put_all(f, s.w, s.n);
  return 4 * f->n;
}

// --- the tests -----------------------------------------------------------------------------------
static void matrices(void) {
  float a[16] = {2, 0.5f, -1, 0, 0.25f, 3, 0, 1, 1, -2, 4, 0.5f, 0, 1, 0.75f, 1}, id;
  uint32_t ga = gcopy(a, 64), go = w32_galloc(64), gi = w32_galloc(64), gd = w32_galloc(4);
  uint32_t got = DX("D3DXMatrixInverse", gi, gd, ga);
  check(got == gi && fabsf(gf(gd) - 12.546875f) < 1e-5f, "an inverse, determinant %g", gf(gd));
  check(DX("D3DXMatrixMultiply", go, ga, gi) == go, "a product");
  float worst = 0;
  for (int k = 0; k < 16; k++) {
    id = fabsf(gf(go + 4 * k) - (k % 5 == 0));
    if (id > worst) worst = id;
  }
  check(worst < 1e-6f, "a matrix times its inverse is off by %g", worst);
  check(DX("D3DXMatrixTranspose", ga, ga) == ga && gf(ga + 4) == 0.25f && gf(ga + 16) == 0.5f, "transposed in place");
  const float zero[16] = {1};
  check(DX("D3DXMatrixInverse", go, gd, gcopy(zero, 64)) == 0 && gf(gd) == 0, "a singular matrix has no inverse");
  uint32_t v = gcopy((float[]){1, 2, 3, 1}, 16);
  const float shift[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 20, 30, 1};
  DX("D3DXVec4Transform", v, v, gcopy(shift, 64));
  check(gf(v) == 11 && gf(v + 4) == 22 && gf(v + 8) == 33 && gf(v + 12) == 1, "a point moved");
}

static void shaders(uint32_t dev) {
  uint32_t p = w32_galloc(4), n = w32_galloc(4), sem = w32_galloc(128), d = w32_galloc(48);
  check(DX("D3DXCreateBuffer", 100, p) == 0 && COM0(w32_rd32(p), 4) == 100 && COM0(w32_rd32(p), 3), "a buffer");
  check(COM0(w32_rd32(p), 2) == 0, "its last reference");
  static words vs;
  vs.n = 0;
  vertex_shader(&vs);
  uint32_t g = gcopy(vs.w, 4 * vs.n);
  check(DX("D3DXGetShaderVersion", g) == 0xfffe0300, "a version");
  check(DX("D3DXGetShaderInputSemantics", g, sem, n) == 0 && w32_rd32(n) == 2 && w32_rd32(sem) == 0 && w32_rd32(sem + 8) == 5 &&
            w32_rd32(sem + 12) == 2, "two inputs, and no output among them");
  check(DX("D3DXGetShaderConstantTable", g, p) == 0, "a constant table");
  uint32_t t = w32_rd32(p), h = COM(t, 9, 0, w32_gstr("Offsets"));
  w32_wr32(n, 1);
  check(h && COM(t, 6, h, d, n) == 0 && is(w32_rd32(d), "Offsets") && w32_rd32(d + 4) == RS_FLOAT4 && w32_rd32(d + 8) == 4 &&
            w32_rd32(d + 12) == 2 && w32_rd32(d + 32) == 3 && w32_rd32(d + 40) == 24, "a constant by name, and its description");
  check(COM(t, 9, 0, w32_gstr("offsets")) == 0 && COM(t, 6, h + 1, d, n) == D3DX_INVALIDCALL, "one that isn't there");
  check(COM0(t, 2) == 0, "the table's last reference");
  static const uint32_t bare[] = {0xffff0200, 0x02000001, 0x800f0800, 0xa0e40000, 0xffff};
  check(DX("D3DXGetShaderConstantTable", gcopy(bare, sizeof bare), p) == D3DX_INVALIDDATA && !w32_rd32(p), "a shader without a table");
  check(is(DX("D3DXGetVertexShaderProfile", dev), "vs_3_0") && is(DX("D3DXGetPixelShaderProfile", dev), "ps_3_0"), "the profiles");
}

enum {
  FX_GetDesc = 3, FX_GetParameterDesc, FX_GetTechniqueDesc, FX_GetPassDesc, FX_GetParameter = 8, FX_GetParameterByName,
  FX_GetTechnique = 12, FX_GetPass = 14, FX_GetAnnotation = 18, FX_GetAnnotationByName, FX_SetBool = 22, FX_GetBool, FX_GetInt = 27,
  FX_SetFloat = 30, FX_SetFloatArray = 32, FX_SetVector = 34, FX_GetVector, FX_SetVectorArray, FX_GetVectorArray, FX_SetMatrix, FX_GetMatrix,
  FX_SetMatrixTranspose = 44, FX_GetString = 51, FX_SetTexture, FX_GetTexture, FX_SetTechnique = 58, FX_IsParameterUsed = 62,
  FX_Begin, FX_BeginPass, FX_CommitChanges, FX_EndPass, FX_End, FX_SetStateManager = 71,
};
static uint32_t make(uint32_t dev, const void *file, uint32_t size, uint32_t *hr) {
  static uint32_t out;
  if (!out) out = w32_galloc(4);
  uint32_t g = test_galloc(size);
  memcpy(RC32_H(g), file, size);
  *hr = DX("D3DXCreateEffect", dev, g, size, 0, 0, 7, 0, out, 0);
  test_gfree(g, size);  // the effect has a copy
  return w32_rd32(out);
}
static void effects(uint32_t dev, const words *f, uint32_t size) {
  uint32_t hr, e = make(dev, f->w, size, &hr), d = w32_galloc(64);
  check(!hr && e && refs[0] == 1 && refs[3] == 2, "an effect, its two shaders and its hold on the device");
  if (!e) return;
  check(!COM(e, FX_GetDesc, d) && w32_rd32(d + 4) == 6 && w32_rd32(d + 8) == 1, "its description");
  uint32_t wvp = COM(e, FX_GetParameter, 0, 0), tint = COM(e, FX_GetParameterByName, 0, w32_gstr("Tint")),
           off = COM(e, FX_GetParameter, 0, 2), on = COM(e, FX_GetParameter, 0, 3), tex = COM(e, FX_GetParameter, 0, 4),
           smp = COM(e, FX_GetParameter, 0, 5), t = COM(e, FX_GetTechnique, 0), pass = COM(e, FX_GetPass, t, 0);
  check(!COM(e, FX_GetParameterDesc, wvp, d) && is(w32_rd32(d), "WVP") && is(w32_rd32(d + 4), "WORLDVIEWPROJECTION") &&
            w32_rd32(d + 8) == PC_MATRIX_ROWS && w32_rd32(d + 40) == 64, "a matrix described");
  check(!COM(e, FX_GetParameterDesc, off, d) && !w32_rd32(d + 4) && w32_rd32(d + 16) == 1 && w32_rd32(d + 20) == 2 &&
            w32_rd32(d + 24) == 3 && w32_rd32(d + 40) == 24, "an array described, with no semantic");
  uint32_t ntm = COM(e, FX_GetAnnotation, tex, 0), index = COM(e, FX_GetAnnotationByName, tex, w32_gstr("NTMIndex"));
  check(!COM(e, FX_GetString, ntm, d) && is(w32_rd32(d), "base"), "a string annotation");
  check(!COM(e, FX_GetInt, index, d) && w32_rd32(d) == 7 && !COM(e, FX_GetAnnotation, tex, 2), "a number, and no third annotation");
  check(!COM(e, FX_GetTechniqueDesc, t, d) && is(w32_rd32(d), "Draw") && w32_rd32(d + 4) == 1 && w32_rd32(d + 8) == 1, "the technique");
  check(!COM(e, FX_GetPassDesc, pass, d) && is(w32_rd32(d), "P0") && w32_rd32(w32_rd32(d + 8)) == 0xfffe0300 &&
            w32_rd32(w32_rd32(d + 12)) == 0xffff0300, "the pass and its bytecode");
  check(COM(e, FX_IsParameterUsed, wvp, t) == 1 && COM(e, FX_IsParameterUsed, tex, t) == 1 && COM(e, FX_IsParameterUsed, on, t) == 1 &&
            COM(e, FX_IsParameterUsed, smp, t) == 1 && !COM(e, FX_IsParameterUsed, ntm, t), "what the technique uses");
  check(!COM(e, FX_GetVector, tint, d) && gf(d + 4) == 0.5f && !COM(e, FX_GetBool, on, d) && w32_rd32(d) == 1, "values from the file");

  uint32_t manager = object_of(1), texture = object_of(2);
  COM(e, FX_SetStateManager, manager);
  check(refs[1] == 1, "the state manager held");
  memset(&S, 0, sizeof S);
  check(!COM(e, FX_SetTechnique, t) && !COM(e, FX_Begin, d, 7) && w32_rd32(d) == 1 && !COM(e, FX_BeginPass, 0), "a pass begun");
  check(S.rs[7] == 0 && S.rs[19] == 5 && S.vs && S.ps && w32_rd32(S.vs + 8) == 0xfffe0300 && w32_rd32(S.ps + 8) == 0xffff0300,
        "its states and its shaders");
  check(S.ss[1][1] == 3 && S.ss[1][6] == 2 && !S.tex[1], "its sampler, with no texture yet");
  int columns = 1;
  for (int k = 0; k < 16; k++) columns &= S.vc[k / 4][k % 4] == (float)(4 * (k % 4) + k / 4);
  check(columns, "a matrix goes to the registers by columns");
  check(S.vc[4][0] == 1 && S.vc[4][1] == 2 && S.vc[4][2] == 0 && S.vc[5][0] == 3 && S.vc[6][0] == 0, "an array, as far as the shader reads it");
  check(S.pc[0][3] == 3 && S.b[2] == 1, "a vector and a boolean");
  check(S.pc[3][0] == 2 && S.pc[3][1] == 1.5f && S.pc[3][2] == 0 && S.pc[5][0] == 1 + 0.25f + 0.0625f + 9 && S.b[0] == 1,
        "the preshader's results: %g %g %g %u", S.pc[3][0], S.pc[3][1], S.pc[5][0], S.b[0]);
  int before = S.commits;
  check(!COM0(e, FX_CommitChanges) && S.commits == before, "nothing changed, nothing committed");
  COM(e, FX_SetVector, tint, gcopy((float[]){-1, 4, 5, 6}, 16));
  COM(e, FX_SetTexture, tex, texture);
  COM(e, FX_SetBool, on, 0);
  COM(e, FX_SetMatrixTranspose, wvp, gcopy((float[]){0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, 64));
  COM(e, FX_SetVectorArray, off, gcopy((float[]){9, 8, 7, 6, 5, 4, 3, 2}, 32), 2);
  check(refs[2] == 1 && !COM0(e, FX_CommitChanges), "changes committed");
  check(S.pc[0][0] == -1 && S.pc[3][0] == 8 && S.pc[3][1] == 10 && S.b[0] == 0 && S.b[2] == 0 && S.tex[1] == texture &&
            S.vc[0][1] == 1 && S.vc[1][0] == 4 && S.vc[4][1] == 8 && S.vc[5][0] == 5 && S.vc[5][1] == 4, "and what they reached");
  check(!COM0(e, FX_EndPass) && !COM0(e, FX_End) && COM(e, FX_BeginPass, 1) == D3DX_INVALIDCALL, "the pass ended, and no second");
  check(COM(e, FX_SetFloat, tint, bits(1)) && COM(e, FX_SetMatrix, tint, d) && COM(e, FX_SetVector, off, d) && COM(e, FX_SetTexture, wvp, 0),
        "calls of the wrong kind refused");
  uint32_t four = gcopy((float[]){1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}, 64);
  check(COM(e, FX_SetVectorArray, off, four, 4) == D3DX_INVALIDCALL && !COM(e, FX_GetVectorArray, off, d, 3) && gf(d) == 9 &&
            gf(d + 16) == 5, "more elements than the array has, refused whole");
  check(!COM(e, FX_GetTexture, tex, d) && w32_rd32(d) == texture && refs[2] == 2, "a texture back, with a reference");
  check(COM0(e, 2) == 0 && refs[0] == 0 && refs[1] == 0 && refs[2] == 1 && refs[3] == 0, "the last reference: %d %d %d %d", refs[0], refs[1],
        refs[2], refs[3]);
  no_shader = 1;
  check(!make(dev, f->w, size, &hr) && hr == D3DX_INVALIDCALL && refs[0] == 0, "an effect whose shader the device refuses");
  no_shader = 0;
}

// Any damage gives an effect or an error, and neither reads outside the file nor leaves anything held
static void damaged(uint32_t dev, const words *f, uint32_t size) {
  int fd_errors = 0, made = 0;
  uint32_t hr, rng = 1;
  for (uint32_t n = 0; n < size; n++) {
    uint32_t e = make(dev, f->w, n, &hr);
    fd_errors += !e && hr;
    if (e) COM0(e, 2);
  }
  check(fd_errors == (int)size, "cut off at any length it is refused: %d of %u", fd_errors, size);
  static words w;
  for (int k = 0; k < 60000; k++) {
    w = *f;
    for (int j = 0; j < 1 + k % 3; j++) {
      rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
      uint32_t at = rng % (size / 4), v = (rng >> 12) % 6;
      w.w[at] = v == 0 ? 0xffffffff : v == 1 ? 0 : v == 2 ? w.w[at] + 1 : v == 3 ? rng : v == 4 ? w.w[at] ^ 1u << rng % 32 : size;
    }
    uint32_t e = make(dev, w.w, size, &hr);
    if (!e) continue;
    made++;
    uint32_t t = COM(e, FX_GetTechnique, 0);
    if (t && !COM(e, FX_SetTechnique, t) && !COM(e, FX_Begin, 0, 7) && refs[0] > 0) {
      COM(e, FX_SetStateManager, object_of(1));
      COM(e, FX_BeginPass, 0);
    }
    COM0(e, 2);
  }
  check(refs[0] == 0 && refs[3] == 0, "changed at random it holds nothing after: %d %d (%d made)", refs[0], refs[3], made);
}

static void left_out(uint32_t dev) {
  uint32_t p = w32_galloc(16), src = w32_gstr("float4 main() : COLOR { return 0; }"), hr;
  // the game leaves the places for the objects as they were, and looks at the errors after a failure
#define CLEARED(n, name, ...) do { \
    for (int k = 0; k < 4; k++) w32_wr32(p + 4 * k, 0xdeadbeef); \
    hr = DX(name, __VA_ARGS__); \
    int c = 0; \
    for (int k = 0; k < 4; k++) c += !w32_rd32(p + 4 * k); \
    check(hr >> 31 && c == n, name ": 0x%x, %d of its " #n " objects none", hr, c); \
  } while (0)
  CLEARED(3, "D3DXCompileShader", src, 35, 0, 0, w32_gstr("main"), w32_gstr("ps_3_0"), 0, p, p + 4, p + 8);
  CLEARED(1, "D3DXCompileShader", src, 35, 0, 0, w32_gstr("main"), w32_gstr("ps_3_0"), 0, p, 0, 0);
  CLEARED(2, "D3DXAssembleShader", src, 35, 0, 0, 0, p, p + 4);
  CLEARED(2, "D3DXCreateEffectCompiler", src, 35, 0, 0, 0, p, p + 4);
  CLEARED(2, "D3DXCreateEffect", dev, src, 35, 0, 0, 0, 0, p, p + 4);
  CLEARED(1, "D3DXCreateTextureFromFileInMemory", dev, src, 35, p);
  CLEARED(1, "D3DXSaveSurfaceToFileInMemory", p, 3, dev, 0, 0);
  check(DX("D3DXGetImageInfoFromFileInMemory", src, 35, p) >> 31, "an image is left to the game's readers");
}

int main(void) {
  if (rc32_mem_init()) return 2;
  uint32_t stack = rc32_alloc(1 << 20);
  ctx.r[4] = stack + (1 << 20) - 64;
  device_slots[7] = (w32_slot){"GetDeviceCaps", 2, 0, dev_caps};
  device_slots[91] = (w32_slot){"CreateVertexShader", 3, 0, dev_shader};
  device_slots[106] = (w32_slot){"CreatePixelShader", 3, 0, dev_shader};
  uint32_t dev = object_of(0);
  static words f;
  uint32_t size = effect_file(&f);
  matrices();
  shaders(dev);
  effects(dev, &f, size);
  left_out(dev);
  __sanitizer_set_report_fd((void *)(intptr_t)dup(2));
  if (!freopen("/dev/null", "w", stderr)) return 2;  // (a line for each refused file; not a fault's report)
  damaged(dev, &f, size);
  printf("test_d3dx: %d passed, %d failed\n", passed, failed);
  return failed != 0;
}
