// pair_probe's part for msvcr100's native exceptions and types (win-x86/shims/win32_crteh.c) against the translated
// exports they replace, where a call can be made both ways: std::exception's members, on the same bytes, with objects that
// one side made and the other copies, reads and ends; type_info's comparisons, over made-up names; and what setjmp writes.
// What runs a program's own code (throwing, catching, casting) is compared by what the program says (pair_cases_eh.h).
// -bench: ns for each kind of work of pair_cases.cpp, in the run it is given to.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "win32_shims.h"

int crt_eh_probe(rc_ctx *c);
rc_fn rc32_image_translated(const char *dll, const char *name);  // rc32_image.c
#define SENT 0xfffffff0u

enum { NONE, TEXT, KEPT, COPY, END, WHAT, EQ, NE, NAME, TIEND, UNCAUGHT, HOOK, FILTER, NF };
static const char *const names[NF] = {
    "??0exception@std@@QAE@XZ", "??0exception@std@@QAE@ABQBD@Z", "??0exception@std@@QAE@ABQBDH@Z",
    "??0exception@std@@QAE@ABV01@@Z", "??1__non_rtti_object@std@@UAE@XZ", "?what@exception@std@@UBEPBDXZ",
    "??8type_info@@QBE_NABV0@@Z", "??9type_info@@QBE_NABV0@@Z",
    "?_name_internal_method@type_info@@QBEPBDPAU__type_info_node@@@Z", "?_type_info_dtor_internal_method@type_info@@QAEXXZ",
    "__uncaught_exception", "_crt_debugger_hook", "_XcptFilter"};
// the words each takes off the stack
static const uint8_t takes[NF] = {[TEXT] = 1, [KEPT] = 2, [COPY] = 1, [EQ] = 1, [NE] = 1, [NAME] = 1};
static rc_fn side[2][NF];  // 0 translated, 1 native
static long calls, wrong;
#define FAIL(...) (wrong++ < 20 ? fprintf(stderr, "FAIL exceptions: " __VA_ARGS__), fputc('\n', stderr) : 0)

static uint32_t run(rc_ctx *c, int by, int f, uint32_t self, uint32_t a0, uint32_t a1) {
  uint32_t esp = (uint32_t)c->r[4], sp = esp - 12;
  uint64_t keep[4] = {0x1111, 0x2222, 0x3333, 0x4444};
  w32_wr32(sp, SENT), w32_wr32(sp + 4, a0), w32_wr32(sp + 8, a1);
  c->r[4] = sp;
  c->r[1] = self;
  c->r[3] = keep[0], c->r[5] = keep[1], c->r[6] = keep[2], c->r[7] = keep[3];
  int top = c->fpu.top;
  side[by][f](c);
  if (c->ret_to != SENT || (uint32_t)c->r[4] != sp + 4 + 4 * takes[f])
    FAIL("%s returned to 0x%x, or with another esp", names[f], c->ret_to);
  if (c->r[3] != keep[0] || c->r[5] != keep[1] || c->r[6] != keep[2] || c->r[7] != keep[3] || c->fpu.top != top)
    FAIL("%s changed a register it has to keep", names[f]);
  c->r[4] = esp;
  calls++;
  return (uint32_t)c->r[0];
}
#define H(g) ((char *)RC32_H(g))

// Two objects made alike by the two sides: the same table, the same flag, and texts that are the same one or equal copies
static void alike(uint32_t a, uint32_t b, const char *how) {
  uint32_t t = w32_rd32(a + 4), n = w32_rd32(b + 4);
  int own = H(a)[8];
  if (w32_rd32(a) != w32_rd32(b) || own != H(b)[8]) FAIL("%s: another table or flag", how);
  if (!t != !n || (t && strcmp(H(t), H(n))) || (!own && t != n) || (own && t && t == n)) FAIL("%s: another text", how);
  if (memcmp(H(a) + 12, H(b) + 12, 4) || (w32_rd32(b + 8) & ~1u))
    FAIL("%s: it writes past the object, or no whole flag", how);
}
// The end of an object: its own text goes back to the heap, another's stays
static void ends(rc_ctx *c, int by, uint32_t o) {
  uint32_t t = w32_rd32(o + 4), own = (uint8_t)H(o)[8];
  if (own && t && w32_heap_size(t) != strlen(H(t)) + 1) FAIL("a text that is no block of the heap");
  run(c, by, END, o, 0, 0);
  if (own && t && w32_heap_size(t) != 0xffffffffu) FAIL("a text that isn't given back");
}
static void objects(rc_ctx *c) {
  static const char *const texts[] = {0, "", "a", "a longer text, for a block of its own from the heap", "\xff\x80\x01"};
  uint32_t o = w32_heap_alloc(256), p = w32_heap_alloc(8);
  for (int round = 0; round < 40; round++)
    for (int k = 0; k < 5; k++) {
      uint32_t text = texts[k] ? w32_gstr(texts[k]) : 0;
      memset(H(o), 0xa5 ^ round, 256);
      w32_wr32(p, text);
      for (int f = NONE; f <= KEPT; f++) {
        for (int by = 0; by < 2; by++) {
          uint32_t at = o + 64 * (uint32_t)by, r = run(c, by, f, at, p, 1);
          if (r != at) FAIL("%s answers 0x%x, not the object", names[f], r);
        }
        alike(o, o + 64, names[f]);
        for (int from = 0; from < 2; from++) {  // each side copies what either made, reads and ends it
          uint32_t one = o + 64 * (uint32_t)from;
          for (int by = 0; by < 2; by++) run(c, by, COPY, o + 128 + 64 * (uint32_t)by, one, 0);
          alike(o + 128, o + 192, "a copy");
          for (int by = 0; by < 2; by++) {
            uint32_t w[2] = {run(c, 0, WHAT, one, 0, 0), run(c, 1, WHAT, one, 0, 0)};
            if (strcmp(H(w[0]), H(w[1])) || (w32_rd32(one + 4) && w[0] != w[1]))
              FAIL("what: \"%s\", not \"%s\"", H(w[1]), H(w[0]));
            ends(c, by ^ from, o + 128 + 64 * (uint32_t)by);
          }
        }
        for (int by = 0; by < 2; by++) ends(c, by ^ (round & 1), o + 64 * (uint32_t)by);
      }
    }
}
static void types(rc_ctx *c) {
  static const char *const all[] = {".H", ".I", ".?AVa@@", ".?AVa@b@@", ".?AUa@@", ".?AVaa@@", "x?AVa@@", ".?AV\xe9@@",
                                    ".?AVa@@x", "."};
  uint32_t t = w32_heap_alloc(64 * 12), node = w32_heap_alloc(8);
  for (int k = 0; k < 10; k++) strcpy(H(t + 64 * (uint32_t)k + 8), all[k]);
  strcpy(H(t + 640 + 8), all[2]);  // the same name at another place
  for (uint32_t a = 0; a < 11; a++)
    for (uint32_t b = 0; b < 11; b++)
      for (int f = EQ; f <= NE; f++) {
        uint32_t r = run(c, 0, f, t + 64 * a, t + 64 * b, 0) & 0xff;
        uint32_t n = run(c, 1, f, t + 64 * a, t + 64 * b, 0) & 0xff;
        if (r != n) FAIL("%s of \"%s\" and \"%s\": %u, not %u", names[f], H(t + 64 * a + 8), H(t + 64 * b + 8), n, r);
      }
  for (uint32_t k = 2; k < 5; k++)
    for (int first = 0; first < 2; first++) {  // a name asked of one side, then of the other, and given back by either
      uint32_t ti = t + 64 * k, a = run(c, first, NAME, ti, node, 0), b = run(c, !first, NAME, ti, node, 0);
      if (a != b || a != w32_rd32(ti + 4)) FAIL("the name of \"%s\": 0x%x and 0x%x", H(ti + 8), a, b);
      for (int again = 0; again < 2; again++) run(c, first ^ again, TIEND, ti, 0, 0);
      if (w32_rd32(ti + 4)) FAIL("a name that is left");
    }
}
static void rest(rc_ctx *c) {
  uint32_t r = w32_heap_alloc(96), p = w32_heap_alloc(8);
  static const uint32_t codes[] = {0xe06d7363u, 0xc0000005u, 0xc0000094u, 0xc000001du, 0x80000003u, 0xc000008cu, 0xc000008du,
                                   0xc0000093u, 0xc00000fdu, 0};
  w32_wr32(p, r);
  for (int k = 0; k < 10; k++) {
    w32_wr32(r, codes[k]);
    uint32_t a = run(c, 0, FILTER, 0, codes[k], p), b = run(c, 1, FILTER, 0, codes[k], p);
    if (a != b) FAIL("_XcptFilter of 0x%x: %d, not %d", codes[k], (int)b, (int)a);
  }
  for (int by = 0; by < 2; by++) {
    if (run(c, by, UNCAUGHT, 0, 0, 0) & 0xff) FAIL("something uncaught");
    run(c, by, HOOK, 0, 1, 0);
  }
}

int crt_eh_probe(rc_ctx *c) {
  uint32_t base = rc32_image_base("msvcr100.dll");
  uint64_t r[8];
  for (int k = 0; k < NF; k++) {
    side[0][k] = rc32_image_translated("msvcr100.dll", names[k]);
    side[1][k] = side[0][k] ? rc32_lookup(rc32_image_export(base, names[k])) : 0;
    if (side[0][k] == side[1][k]) return FAIL("%s is not overridden (LP_NATIVE_EH)", names[k]), 1;
  }
  memcpy(r, c->r, sizeof r);
  objects(c), types(c), rest(c);
  memcpy(c->r, r, sizeof r);
  fprintf(stderr, "exceptions: %d functions by both sides, %ld calls: %ld wrong\n", NF, calls, wrong);
  return wrong != 0;
}
