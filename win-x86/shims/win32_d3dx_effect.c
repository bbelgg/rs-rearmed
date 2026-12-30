// D3DXCreateEffect and ID3DXEffect, native (win32_d3dx.c says what of D3DX is here and why).
//
// The game's effects are files a compiler made (.fxo, "fx_2_0"): parameters with annotations, techniques of one pass, each
// with a vertex and a pixel shader and a few render states; samplers that name their texture; and, in nine of the 23,
// preshaders: arithmetic on parameters that the compiler moved out of a shader, whose results are constants of it.
// Gamebryo (NiD3DXEffectShader) reads what an effect has when it is loaded, and for each draw sets parameters by their
// handles and goes through Begin, BeginPass, CommitChanges, EndPass and End. It gives each effect a state manager of
// its own (ID3DXEffectStateManager) and asks for no state to be saved.
//
// The file, all in little-endian DWORDs: 0xfeff0901, then the offset (from byte 8) of the second part. The first part has
// what that one points into: names, types, values. The second part has:
//   4 counts            parameters, techniques, (unused), objects
//   a parameter         type, value, flags, annotation count; the annotations (type, value)
//   a technique         name, annotation count, pass count; the annotations; the passes
//   a pass              name, annotation count, state count; the annotations; the states (operation, index, type, value)
//   2 counts            strings, resources
//   a string            object, size, bytes to a multiple of 4
//   a resource          technique, pass, element, state, usage, size, bytes: usage 0 a pass's shader; with technique -1
//                       (then "pass" is a parameter's number) and usage 1 the name of a sampler's texture
// A type is: type, class, name, semantic, elements, then a number's two dimensions. Anything else (structures, expressions
// for states, shaders in parameters) no effect of the game has: the effect is refused, with a line in the log.
//
// Every offset and count is checked: the bytes are a file's.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "win32_d3dx.h"
#include "win32_shims.h"

typedef struct node node;
typedef struct { uint32_t op; node *tex; uint32_t value; } sampler_state;  // tex: the texture parameter of a "Texture"

// Everything a handle can stand for
enum { N_PARAM, N_TECHNIQUE, N_PASS };
struct node {
  int what;
  uint32_t name, sem;           // guest strings
  uint32_t first_ann, nann;     // its annotations, by number
  // a parameter or an annotation
  uint32_t cls, type, rows, cols, elements, flags, bytes;
  uint32_t *v, nv;              // a number's DWORDs, as the API copies them; or a texture's guest object, a string's address
  uint32_t string;              // the object a string is, until its bytes are found (then 0)
  sampler_state *st;            // a sampler's states
  uint32_t nst;
  // a technique: its passes; a pass: its states and shaders
  uint32_t first_pass, npass;
  uint32_t (*rs)[2], nrs;       // render states: which, value
  struct shader *vs, *ps;
  uint32_t vs_id, ps_id;        // which state each shader is, for the resources
};

typedef struct { node *p; uint32_t set, reg, count, cls; } binding;  // a constant (or a sampler) of a shader and its parameter

// A preshader's instruction: a result of n components, from up to three arguments
typedef struct { uint32_t type, at; } pre_operand;  // which bank, and the component in it
typedef struct { uint32_t op, n, nargs; pre_operand a[3], out; } pre_ins;
enum { PRE_LITERAL = 1, PRE_INPUT = 2, PRE_FLOAT = 4, PRE_BOOL = 5, PRE_TEMP = 7 };

typedef struct shader {
  int ps;
  uint32_t code;                // guest address of its bytecode
  uint32_t obj;                 // the device's shader
  binding *b;
  uint32_t nb;
  // the preshader: its instructions, its inputs (bindings of its own registers), its literals and its other banks
  pre_ins *ins;
  binding *in;
  double *lit, *tmp;
  uint32_t nins, nin, nlit, ntmp;
  float *inp;                   // 4 a register
  uint32_t ninp;
} shader;

#define FLOAT_REGS 256
#define BOOL_REGS 16

typedef struct {
  d3d9_obj o;
  uint32_t dev, manager;        // guest objects
  uint32_t file, size;          // the file's copy, in guest memory: names, strings and bytecode are read from there
  uint32_t scratch;             // guest memory for the constants handed to the device: FLOAT_REGS registers
  node *n;
  uint32_t nn, cap;
  uint32_t nparam, ntech;       // n[0..nparam) the parameters, the techniques after them, then passes and annotations
  uint32_t handles;             // guest address the handles count from, a DWORD each: only an address, nothing is there
  node *tech, *pass;            // the current ones
  uint32_t version, applied;    // of the parameters' values
} effect;

static effect *effect_of(const uint32_t *a) { return (effect *)d3d9_obj_get(a[0], D3DXK_EFFECT); }
static uint32_t handle(const effect *e, const node *n) { return n ? e->handles + 4 * (uint32_t)(n - e->n) : 0; }
static node *by_name(effect *e, uint32_t first, uint32_t count, const char *name) {
  for (uint32_t k = first; name && k < first + count; k++)
    if (e->n[k].name && !strcmp(RC32_H(e->n[k].name), name)) return &e->n[k];
  return 0;
}
// A D3DXHANDLE: one this effect gave out, or a parameter's name, which every method takes too
static node *node_of(effect *e, uint32_t h, int what) {
  uint32_t k = (h - e->handles) / 4;
  node *n = k < e->nn && h == e->handles + 4 * k ? &e->n[k]
            : h < 0x10000                        ? 0
            : what == N_PARAM                    ? by_name(e, 0, e->nparam, RC32_H(h))
            : what == N_TECHNIQUE                ? by_name(e, e->nparam, e->ntech, RC32_H(h))
                                                 : 0;
  return n && n->what == what ? n : 0;
}

// --- reading the file ----------------------------------------------------------------------------
typedef struct { effect *e; const uint8_t *d; uint32_t at, end; const char *bad; } reader;

static uint32_t rd(reader *r, uint32_t at) {
  uint32_t v = 0;
  if (at <= r->end && r->end - at >= 4) memcpy(&v, r->d + at, 4);
  else if (!r->bad) r->bad = "an offset outside the file";
  return v;
}
static uint32_t next(reader *r) { uint32_t v = rd(r, r->at); r->at += 4; return v; }
// a count of things of `size` bytes or more each still to come in the file
static uint32_t next_count(reader *r, uint32_t size) {
  uint32_t n = next(r);
  if (r->bad || n <= (r->end - r->at) / size) return r->bad ? 0 : n;
  r->bad = "a count larger than the file";
  return 0;
}
// the offsets of the file's first part are from its byte 8
static uint32_t part1(reader *r, uint32_t off) {
  if (off <= r->end - 8) return off + 8;
  if (!r->bad) r->bad = "an offset outside the file";
  return r->end;
}
// a string of the first part: its length, then its bytes with the terminating 0; 0 for an empty one, as D3DX gives it
static uint32_t name_at(reader *r, uint32_t off) {
  uint32_t at = part1(r, off), n = rd(r, at);
  if (r->bad || !n) return 0;
  if (n <= r->end - at - 4 && memchr(r->d + at + 4, 0, n)) return r->d[at + 4] ? r->e->file + at + 4 : 0;
  r->bad = "a name outside the file";
  return 0;
}
static void *grab(reader *r, size_t n, size_t size) {
  void *p = calloc(n ? n : 1, size);
  if (!p && !r->bad) r->bad = "out of memory";
  return p;
}
static node *node_new(reader *r, int what) {
  effect *e = r->e;
  if (e->nn == e->cap) {  // (counted before: the array never moves once handles and pointers into it exist)
    if (!r->bad) r->bad = "more than was counted";
    return 0;
  }
  node *n = &e->n[e->nn++];
  n->what = what;
  return n;
}

// A number's dimensions: a vector's columns come first, a matrix's rows
static int dims(node *n, uint32_t a, uint32_t b) {
  n->rows = n->cls == PC_VECTOR ? b : a;
  n->cols = n->cls == PC_VECTOR ? a : b;
  return n->rows && n->rows <= 4 && n->cols && n->cols <= 4;
}

static void read_param(reader *r, node *n, uint32_t type_off, uint32_t value_off) {
  uint32_t t = part1(r, type_off), v = part1(r, value_off);
  n->type = rd(r, t);
  n->cls = rd(r, t + 4);
  n->name = name_at(r, rd(r, t + 8));
  n->sem = name_at(r, rd(r, t + 12));
  n->elements = rd(r, t + 16);
  if (r->bad) return;
  uint32_t count = n->elements ? n->elements : 1;
  if (n->cls <= PC_MATRIX_COLUMNS && n->type >= PT_BOOL && n->type <= PT_FLOAT) {
    if (!dims(n, rd(r, t + 20), rd(r, t + 24)) || count > r->end / 4) {
      if (!r->bad) r->bad = "a parameter's size";
      return;
    }
    n->nv = n->rows * n->cols * count;
    n->bytes = 4 * n->nv;
    if (v > r->end || r->end - v < n->bytes) {
      r->bad = "a value outside the file";
      return;
    }
    if ((n->v = grab(r, n->nv, 4))) memcpy(n->v, r->d + v, n->bytes);
  } else if (n->cls == PC_OBJECT && n->type >= PT_STRING && n->type <= PT_TEXTURECUBE && !n->elements) {
    n->nv = 1;
    n->bytes = 4;
    n->string = n->type == PT_STRING ? rd(r, v) : 0;
    n->v = grab(r, 1, 4);
  } else if (n->cls == PC_OBJECT && n->type >= PT_SAMPLER && n->type <= PT_SAMPLERCUBE && !n->elements) {
    uint32_t k = rd(r, v);
    if (k > (r->end - v) / 16) {
      if (!r->bad) r->bad = "a sampler's states";
      return;
    }
    n->nst = k;
    n->st = grab(r, k, sizeof *n->st);
    for (uint32_t i = 0; n->st && i < k; i++) {
      uint32_t s = v + 4 + 16 * i, op = rd(r, s), ty = part1(r, rd(r, s + 8)), val = part1(r, rd(r, s + 12));
      n->st[i].op = op;
      if (op < 164 || op > 177 || (op != 164 && rd(r, ty + 4) > PC_MATRIX_COLUMNS)) {
        if (!r->bad) r->bad = "a sampler's state";
        return;
      }
      if (op != 164) n->st[i].value = rd(r, val);  // its texture comes with the resources
    }
  } else {
    r->bad = "a parameter's type";
  }
}

static void read_annotations(reader *r, node *n, uint32_t count) {
  n->first_ann = r->e->nn;
  for (uint32_t k = 0; k < count && !r->bad; k++) {
    node *a = node_new(r, N_PARAM);
    uint32_t t = next(r), v = next(r);
    if (!a) return;
    n->nann++;
    a->flags = 4;  // D3DX_PARAMETER_ANNOTATION
    read_param(r, a, t, v);
  }
}

// The render states a pass sets, by the operation's number (D3DRENDERSTATETYPE): what the game's effects have, and the
// rest of the plain ones around them
static const uint8_t rs_of_op[] = {
    7 /* ZENABLE */, 8 /* FILLMODE */, 9, 14 /* ZWRITEENABLE */, 15 /* ALPHATESTENABLE */, 16, 19 /* SRCBLEND */,
    20 /* DESTBLEND */, 22 /* CULLMODE */, 23 /* ZFUNC */, 24, 25, 26, 27 /* ALPHABLENDENABLE */, 28, 29, 34, 35, 36, 37, 38,
    48, 52, 53, 54, 55, 56, 57, 58, 59, 60,
};
enum { OP_VERTEXSHADER = 146, OP_PIXELSHADER = 147, OP_TEXTURE = 164 };

static void read_pass(reader *r, node *p) {
  p->name = name_at(r, next(r));
  uint32_t na = next_count(r, 8), ns = next_count(r, 16);
  p->vs_id = p->ps_id = 0xffffffffu;
  read_annotations(r, p, na);
  p->rs = grab(r, ns, sizeof *p->rs);
  for (uint32_t k = 0; k < ns && !r->bad; k++) {
    uint32_t op = next(r), index = next(r), t = part1(r, next(r)), v = part1(r, next(r));
    if (op == OP_VERTEXSHADER) p->vs_id = k;
    else if (op == OP_PIXELSHADER) p->ps_id = k;
    else if (op < sizeof rs_of_op && !index && rd(r, t + 4) <= PC_MATRIX_COLUMNS) {
      p->rs[p->nrs][0] = rs_of_op[op];
      p->rs[p->nrs++][1] = rd(r, v);
    } else if (!r->bad) {
      r->bad = "a pass's state";
    }
  }
}

// --- shaders -------------------------------------------------------------------------------------
static int bind_constants(reader *r, const uint32_t *tok, uint32_t n, binding **out, uint32_t *nout) {
  d3dx_ctab t;
  *out = 0;
  *nout = 0;
  if (!d3dx_ctab_open(&t, tok, n)) return 1;  // a shader without constants has no table
  binding *b = grab(r, t.constants, sizeof *b);
  *out = b;
  for (uint32_t k = 0; b && k < t.constants; k++) {
    d3dx_constant c;
    node *p = d3dx_ctab_get(&t, k, &c) ? by_name(r->e, 0, r->e->nparam, c.name) : 0;
    int sampler = p && p->type >= PT_SAMPLER && p->type <= PT_SAMPLERCUBE;
    uint32_t room = c.set == RS_FLOAT4 ? FLOAT_REGS : 16;
    if (!p || c.members || c.set == RS_INT4 || sampler != (c.set == RS_SAMPLER) || (!sampler && !p->v) ||
        c.reg > room || c.count > room - c.reg) {
      if (!r->bad) r->bad = "a shader's constant";
      return 0;
    }
    b[(*nout)++] = (binding){p, c.set, c.reg, c.count, c.cls};
  }
  return b != 0;
}

// The preshader in a shader's bytecode: a PRES comment, itself a version and comments: CTAB its inputs, CLIT its
// literals (doubles), FXLC its instructions, PRSI the registers it writes (which FXLC says too)
static int pre_known(uint32_t op) {
  switch (op) {
    case 0x100: case 0x101: case 0x103: case 0x300: case 0x500: case 0xa00: case 0xa01: case 0xa04: case 0xa05: return 1;
  }
  return 0;
}
static void read_preshader(reader *r, shader *s, const uint32_t *p, uint32_t n) {
  uint32_t nl, nf;
  const uint32_t *lit = d3dx_comment(p, n, D3DX_TAG('C', 'L', 'I', 'T'), &nl);
  const uint32_t *f = d3dx_comment(p, n, D3DX_TAG('F', 'X', 'L', 'C'), &nf);
  if (!f || !nf || !bind_constants(r, p, n, &s->in, &s->nin)) {
    if (!r->bad) r->bad = "a preshader";
    return;
  }
  if (lit && nl && lit[0] <= (nl - 1) / 2 && (s->lit = grab(r, lit[0], sizeof *s->lit))) {
    s->nlit = lit[0];
    memcpy(s->lit, lit + 1, 8 * (size_t)s->nlit);
  }
  for (uint32_t k = 0; k < s->nin; k++) {
    uint32_t top = 4 * (s->in[k].reg + s->in[k].count);
    if (s->in[k].set != RS_FLOAT4) r->bad = "a preshader's input";
    if (top > s->ninp) s->ninp = top;
  }
  s->inp = grab(r, s->ninp, sizeof *s->inp);
  uint32_t count = f[0], k = 1;
  if (count > nf / 8) r->bad = "a preshader's length";
  if (r->bad || !(s->ins = grab(r, count, sizeof *s->ins))) return;
  for (uint32_t i = 0; i < count; i++) {
    pre_ins *q = &s->ins[i];
    uint32_t left = nf - k;
    if (left < 2) break;
    q->op = f[k] >> 20;
    q->n = f[k] & 0xffff;
    q->nargs = f[k + 1];
    k += 2;
    if (!pre_known(q->op) || !q->n || q->n > 4 || q->nargs > 3 || left - 2 < 3 * (q->nargs + 1)) break;
    if (q->nargs != (q->op < 0x200 ? 1u : q->op == 0x300 ? 3u : 2u)) break;
    int ok = 1;
    for (uint32_t a = 0; a <= q->nargs; a++, k += 3) {
      pre_operand o = {f[k + 1], f[k + 2]};
      int out = a == q->nargs;
      // the first argument of a scalar instruction (0xa..) and a dot product's result have one component
      uint32_t top = o.at + (out && q->op == 0x500 ? 1 : !out && a == 0 && (q->op & 0xf00) == 0xa00 ? 1 : q->n);
      ok &= !f[k] && o.at < 0x10000;  // f[k]: an array's index beside it, which none has
      if (out) ok &= o.type == PRE_TEMP || (o.type == PRE_FLOAT && top <= 4 * FLOAT_REGS) || (o.type == PRE_BOOL && top <= 4 * BOOL_REGS);
      else ok &= o.type == PRE_TEMP || (o.type == PRE_LITERAL && top <= s->nlit) || (o.type == PRE_INPUT && top <= s->ninp);
      if (ok && o.type == PRE_TEMP && top > s->ntmp) s->ntmp = top;
      if (out) q->out = o;
      else q->a[a] = o;
    }
    if (!ok) break;
    s->nins++;
  }
  if (s->nins != count && !r->bad) r->bad = "a preshader's instruction";
  s->tmp = grab(r, s->ntmp, sizeof *s->tmp);
}

static void read_shader(reader *r, node *pass, uint32_t state, uint32_t at, uint32_t size) {
  int ps = state == pass->ps_id;
  shader **slot = ps ? &pass->ps : &pass->vs;
  if ((!ps && state != pass->vs_id) || *slot) {
    r->bad = "a shader of no state";
    return;
  }
  uint32_t n = size / 4;
  uint32_t *tok = grab(r, n, 4);
  if (!tok) return;
  memcpy(tok, r->d + at, 4 * (size_t)n);
  shader *s = *slot = grab(r, 1, sizeof *s);
  if (s && (!(n = d3dx_shader_len(tok, n)) || (tok[0] >> 16) != (ps ? 0xffffu : 0xfffeu))) r->bad = "a shader's bytecode";
  if (s && !r->bad) {
    s->ps = ps;
    s->code = r->e->file + at;
    uint32_t len;
    const uint32_t *pre = d3dx_comment(tok, n, D3DX_TAG('P', 'R', 'E', 'S'), &len);
    if (bind_constants(r, tok, n, &s->b, &s->nb) && pre) read_preshader(r, s, pre, len);
  }
  free(tok);
}

static node *pass_at(effect *e, uint32_t tech, uint32_t pass) {
  if (tech >= e->ntech || pass >= e->n[e->nparam + tech].npass) return 0;
  return &e->n[e->n[e->nparam + tech].first_pass + pass];
}

// How many nodes the file has, to have the array whole before anything points into it: read_effect's first walk
static uint32_t count_nodes(reader *r) {
  uint32_t at = r->at, np = next_count(r, 16), nt = next_count(r, 12), n = np + nt;
  r->at += 8;
  for (uint32_t k = 0; k < np && !r->bad; k++) {
    r->at += 12;
    uint32_t a = next_count(r, 8);
    n += a;
    r->at += 8 * a;
  }
  for (uint32_t k = 0; k < nt && !r->bad; k++) {
    r->at += 4;
    uint32_t a = next_count(r, 8), p = next_count(r, 12);
    n += a + p;
    r->at += 8 * a;
    for (uint32_t i = 0; i < p && !r->bad; i++) {
      r->at += 4;
      uint32_t b = next_count(r, 8), s = next_count(r, 16);
      n += b;
      if (b > (r->end - r->at) / 8) break;
      r->at += 8 * b + 16 * s;
    }
  }
  r->at = at;
  return n;
}

static void read_effect(reader *r) {
  effect *e = r->e;
  r->at = 4;
  r->at = part1(r, next(r));
  e->cap = count_nodes(r);
  if (r->bad || !(e->n = grab(r, e->cap, sizeof *e->n))) return;
  uint32_t np = next(r), nt = next(r);
  r->at += 8;
  for (uint32_t k = 0; k < np; k++) node_new(r, N_PARAM);
  for (uint32_t k = 0; k < nt; k++) node_new(r, N_TECHNIQUE);
  e->nparam = np;
  e->ntech = nt;
  for (uint32_t k = 0; k < np && !r->bad; k++) {
    uint32_t t = next(r), v = next(r);
    e->n[k].flags = next(r);
    uint32_t na = next(r);
    read_param(r, &e->n[k], t, v);
    read_annotations(r, &e->n[k], na);
  }
  for (uint32_t k = np; k < np + nt && !r->bad; k++) {
    node *t = &e->n[k];
    t->name = name_at(r, next(r));
    uint32_t na = next(r);
    t->npass = next(r);
    read_annotations(r, t, na);
    t->first_pass = e->nn;
    for (uint32_t i = 0; i < t->npass; i++) node_new(r, N_PASS);
    for (uint32_t i = 0; i < t->npass && !r->bad; i++) read_pass(r, &e->n[t->first_pass + i]);
  }
  uint32_t ns = next_count(r, 8), nr = next_count(r, 24);
  for (uint32_t k = 0; k < ns && !r->bad; k++) {
    uint32_t id = next(r), size = next_count(r, 1), at = r->at;
    for (uint32_t i = 0; i < e->nn; i++) {
      node *n = &e->n[i];
      if (!id || n->string != id) continue;
      if (size && !memchr(r->d + at, 0, size)) r->bad = "a string without an end";
      n->v[0] = size ? e->file + at : w32_gstr("");
      n->string = 0;
    }
    r->at += (size + 3) & ~3u;
  }
  for (uint32_t k = 0; k < e->nn && !r->bad; k++)
    if (e->n[k].type == PT_STRING && !e->n[k].v[0]) r->bad = "a string that isn't there";
  for (uint32_t k = 0; k < nr && !r->bad; k++) {
    uint32_t tech = next(r), index = next(r);
    next(r);
    uint32_t state = next(r), usage = next(r), size = next_count(r, 1), at = r->at;
    if (r->bad) return;
    if (tech == 0xffffffffu && usage == 1 && index < np && state < e->n[index].nst && size && memchr(r->d + at, 0, size)) {
      node *tex = by_name(e, 0, np, (const char *)r->d + at);
      if (!tex || tex->type < PT_TEXTURE || tex->type > PT_TEXTURECUBE || e->n[index].st[state].op != OP_TEXTURE)
        r->bad = "a sampler's texture";
      e->n[index].st[state].tex = tex;
    } else if (tech != 0xffffffffu && usage == 0 && pass_at(e, tech, index)) {
      read_shader(r, pass_at(e, tech, index), state, at, size);
    } else {
      r->bad = "a resource";
    }
    r->at += (size + 3) & ~3u;
  }
}

// --- applying a pass -----------------------------------------------------------------------------
// Through the state manager when the effect has one, else on the device. The slots of both:
enum { SET_RS, SET_TEXTURE, SET_SAMPLER, SET_VS, SET_VS_F, SET_VS_B, SET_PS, SET_PS_F, SET_PS_B };
static const uint8_t manager_slot[] = {7, 8, 10, 13, 14, 16, 17, 18, 20};
static const uint8_t device_slot[] = {57, 65, 69, 92, 94, 98, 107, 109, 113};
static uint32_t set_state(rc_ctx *c, effect *e, int what, int nargs, uint32_t a0, uint32_t a1, uint32_t a2) {
  uint32_t a[3] = {a0, a1, a2};
  return d3dx_com(c, e->manager ? e->manager : e->dev, (e->manager ? manager_slot : device_slot)[what], nargs, a);
}

static float as_float(const node *p, uint32_t w) {
  float f;
  memcpy(&f, &w, 4);
  return p->type == PT_FLOAT ? f : p->type == PT_BOOL ? w != 0 : (float)(int32_t)w;
}
// A parameter's value into its registers, four floats each: a row of it a register, or a column (the class the shader's
// table gives: the matrices are kept by rows, and the shaders read them by columns)
static void put_floats(const binding *b, float *reg) {
  const node *p = b->p;
  int by_columns = b->cls == PC_MATRIX_COLUMNS;
  uint32_t lines = by_columns ? p->cols : p->rows, width = by_columns ? p->rows : p->cols, per = p->rows * p->cols;
  for (uint32_t k = 0; k < b->count; k++, reg += 4) {
    uint32_t line = k % lines, at = k / lines * per;
    for (uint32_t i = 0; i < 4; i++) {
      uint32_t w = at + (by_columns ? i * p->cols + line : line * p->cols + i);
      reg[i] = i < width && w < p->nv ? as_float(p, p->v[w]) : 0;
    }
  }
}

// The preshader, in doubles: its results into the float and boolean registers
static void run_preshader(shader *s, float *regs, uint8_t *fset, uint32_t *bools, uint32_t *bset) {
  for (uint32_t k = 0; k < s->nin; k++) put_floats(&s->in[k], s->inp + 4 * s->in[k].reg);
  for (uint32_t k = 0; k < s->nins; k++) {
    const pre_ins *q = &s->ins[k];
    double a[3][4] = {{0}}, r[4] = {0};
    for (uint32_t i = 0; i < q->nargs; i++)
      for (uint32_t j = 0; j < q->n; j++) {
        uint32_t at = q->a[i].at + (i == 0 && (q->op & 0xf00) == 0xa00 ? 0 : j);  // 0xa..: the first is one number for all
        a[i][j] = q->a[i].type == PRE_LITERAL ? s->lit[at] : q->a[i].type == PRE_INPUT ? s->inp[at] : s->tmp[at];
      }
    uint32_t n = q->op == 0x500 ? 1 : q->n;
    for (uint32_t j = 0; j < n; j++) {
      double x = a[0][j], y = a[1][j];
      switch (q->op) {
        case 0x100: r[j] = x; break;                          // mov
        case 0x101: r[j] = -x; break;                         // neg
        case 0x103: r[j] = 1 / x; break;                      // rcp
        case 0x300: r[j] = x >= 0 ? y : a[2][j]; break;       // cmp
        case 0x500:                                           // dot
          for (uint32_t i = 0; i < q->n; i++) r[0] += a[0][i] * a[1][i];
          break;
        case 0xa00: r[j] = x < y ? x : y; break;              // min
        case 0xa01: r[j] = x > y ? x : y; break;              // max
        case 0xa04: r[j] = x + y; break;                      // add
        case 0xa05: r[j] = x * y; break;                      // mul
      }
    }
    for (uint32_t j = 0; j < n; j++) {
      uint32_t at = q->out.at + j;
      if (q->out.type == PRE_TEMP) {
        s->tmp[at] = r[j];
      } else if (q->out.type == PRE_FLOAT) {
        if (!fset[at / 4]) memset(regs + (at & ~3u), 0, 16);
        fset[at / 4] = 1;
        regs[at] = (float)r[j];
      } else {
        bools[at / 4] = r[j] != 0;
        *bset |= 1u << at / 4;
      }
    }
  }
}

static void apply_shader(rc_ctx *c, effect *e, shader *s) {
  float *regs = RC32_H(e->scratch);
  uint32_t bools[BOOL_REGS], bset = 0;
  uint8_t fset[FLOAT_REGS + 1] = {0};  // the last stays 0: it ends the last run
  if (s->nins) run_preshader(s, regs, fset, bools, &bset);
  for (uint32_t k = 0; k < s->nb; k++) {
    binding *b = &s->b[k];
    if (b->set == RS_FLOAT4) {
      put_floats(b, regs + 4 * b->reg);
      memset(fset + b->reg, 1, b->count);
    } else if (b->set == RS_BOOL) {
      for (uint32_t i = 0; i < b->count && i < b->p->nv; i++) {
        bools[b->reg + i] = as_float(b->p, b->p->v[i]) != 0;
        bset |= 1u << (b->reg + i);
      }
    } else {
      uint32_t unit = b->reg + (s->ps ? 0 : 257);  // D3DVERTEXTEXTURESAMPLER0
      for (uint32_t i = 0; i < b->p->nst; i++) {
        sampler_state *t = &b->p->st[i];
        if (t->op == OP_TEXTURE) set_state(c, e, SET_TEXTURE, 2, unit, t->tex ? t->tex->v[0] : 0, 0);
        else set_state(c, e, SET_SAMPLER, 3, unit, t->op - OP_TEXTURE, t->value);  // D3DSAMP_* in the operations' order
      }
    }
  }
  for (uint32_t k = 0; k < FLOAT_REGS; k++) {  // a call for each run of registers
    if (!fset[k]) continue;
    uint32_t n = 1;
    while (fset[k + n]) n++;
    set_state(c, e, s->ps ? SET_PS_F : SET_VS_F, 3, k, e->scratch + 16 * k, n);
    k += n;
  }
  for (uint32_t k = 0; k < BOOL_REGS; k++) {
    if (!(bset >> k & 1)) continue;
    w32_wr32(e->scratch, bools[k]);  // (the floats have been read)
    set_state(c, e, s->ps ? SET_PS_B : SET_VS_B, 3, k, e->scratch, 1);
  }
}
static void apply_values(rc_ctx *c, effect *e) {
  if (e->pass->vs) apply_shader(c, e, e->pass->vs);
  if (e->pass->ps) apply_shader(c, e, e->pass->ps);
  e->applied = e->version;
}

// --- ID3DXEffect ---------------------------------------------------------------------------------
#define METHOD(name) static uint64_t name(rc_ctx *c, uint32_t self, const uint32_t *a)
#define EFFECT effect *e = effect_of(a); (void)c; (void)self; if (!e) return D3DX_INVALIDCALL

static void put(uint32_t g, const uint32_t *v, int n) { memcpy(RC32_H(g), v, 4 * (size_t)n); }

METHOD(m_desc) {  // D3DXEFFECT_DESC
  EFFECT;
  if (!a[1]) return D3DX_INVALIDCALL;
  put(a[1], (uint32_t[]){w32_gstr("RS Re-ARMed"), e->nparam, e->ntech, 0}, 4);
  return 0;
}
METHOD(m_param_desc) {  // D3DXPARAMETER_DESC
  EFFECT;
  node *n = node_of(e, a[1], N_PARAM);
  if (!n || !a[2]) return D3DX_INVALIDCALL;
  put(a[2], (uint32_t[]){n->name, n->sem, n->cls, n->type, n->rows, n->cols, n->elements, n->nann, 0, n->flags, n->bytes}, 11);
  return 0;
}
METHOD(m_technique_desc) {  // D3DXTECHNIQUE_DESC
  EFFECT;
  node *n = a[1] ? node_of(e, a[1], N_TECHNIQUE) : e->tech;
  if (!n || !a[2]) return D3DX_INVALIDCALL;
  put(a[2], (uint32_t[]){n->name, n->npass, n->nann}, 3);
  return 0;
}
METHOD(m_pass_desc) {  // D3DXPASS_DESC
  EFFECT;
  node *n = node_of(e, a[1], N_PASS);
  if (!n || !a[2]) return D3DX_INVALIDCALL;
  put(a[2], (uint32_t[]){n->name, n->nann, n->vs ? n->vs->code : 0, n->ps ? n->ps->code : 0}, 4);
  return 0;
}
METHOD(m_parameter) {  // (parent, index): no parameter of these effects has members
  EFFECT;
  return !a[1] && a[2] < e->nparam ? handle(e, &e->n[a[2]]) : 0;
}
METHOD(m_parameter_by_name) {  // (parent, name)
  EFFECT;
  return !a[1] && a[2] ? handle(e, by_name(e, 0, e->nparam, RC32_H(a[2]))) : 0;
}
METHOD(m_technique) {
  EFFECT;
  return a[1] < e->ntech ? handle(e, &e->n[e->nparam + a[1]]) : 0;
}
METHOD(m_technique_by_name) {
  EFFECT;
  return a[1] ? handle(e, by_name(e, e->nparam, e->ntech, RC32_H(a[1]))) : 0;
}
METHOD(m_pass) {  // (technique, index)
  EFFECT;
  node *t = node_of(e, a[1], N_TECHNIQUE);
  return t && a[2] < t->npass ? handle(e, &e->n[t->first_pass + a[2]]) : 0;
}
static node *annotated(effect *e, uint32_t h) {
  uint32_t k = (h - e->handles) / 4;
  return k < e->nn && h == e->handles + 4 * k ? &e->n[k] : node_of(e, h, N_PARAM);
}
METHOD(m_annotation) {  // (object, index)
  EFFECT;
  node *n = annotated(e, a[1]);
  return n && a[2] < n->nann ? handle(e, &e->n[n->first_ann + a[2]]) : 0;
}
METHOD(m_annotation_by_name) {
  EFFECT;
  node *n = annotated(e, a[1]);
  return n && a[2] ? handle(e, by_name(e, n->first_ann, n->nann, RC32_H(a[2]))) : 0;
}

// The numbers. A parameter keeps its own type; a value of another goes through the change C makes, a boolean is 0 or 1.
static uint32_t convert(uint32_t to, uint32_t from, uint32_t w) {
  float f;
  memcpy(&f, &w, 4);
  if (to == from && to != PT_BOOL) return w;
  if (to == PT_BOOL) return from == PT_FLOAT ? f != 0 : w != 0;
  if (to == PT_INT) return from == PT_FLOAT ? (uint32_t)(int32_t)f : w != 0;
  f = from == PT_BOOL ? w != 0 : (float)(int32_t)w;
  memcpy(&w, &f, 4);
  return w;
}
static node *numbers(effect *e, uint32_t h) {
  node *n = node_of(e, h, N_PARAM);
  return n && n->cls <= PC_MATRIX_COLUMNS ? n : 0;
}
// count numbers of type `type` at guest address g into the parameter, or out of it
static uint32_t set_numbers(effect *e, uint32_t h, uint32_t type, uint32_t g, uint32_t count) {
  node *n = numbers(e, h);
  if (!n || !g) return D3DX_INVALIDCALL;
  for (uint32_t k = 0; k < count && k < n->nv; k++) n->v[k] = convert(n->type, type, w32_rd32(g + 4 * k));
  e->version++;
  return 0;
}
static uint32_t get_numbers(effect *e, uint32_t h, uint32_t type, uint32_t g, uint32_t count) {
  node *n = numbers(e, h);
  if (!n || !g) return D3DX_INVALIDCALL;
  for (uint32_t k = 0; k < count && k < n->nv; k++) w32_wr32(g + 4 * k, convert(type, n->type, n->v[k]));
  return 0;
}
// the one-number calls: a parameter of more than one number has none
static uint32_t set_one(effect *e, uint32_t h, uint32_t type, uint32_t w) {
  node *n = numbers(e, h);
  if (!n || n->nv != 1) return D3DX_INVALIDCALL;
  n->v[0] = convert(n->type, type, w);
  e->version++;
  return 0;
}
static uint32_t get_one(effect *e, uint32_t h, uint32_t type, uint32_t g) {
  node *n = numbers(e, h);
  return n && n->nv == 1 ? get_numbers(e, h, type, g, 1) : D3DX_INVALIDCALL;
}
METHOD(m_set_bool) { EFFECT; return set_one(e, a[1], PT_BOOL, a[2]); }
METHOD(m_get_bool) { EFFECT; return get_one(e, a[1], PT_BOOL, a[2]); }
METHOD(m_set_int) { EFFECT; return set_one(e, a[1], PT_INT, a[2]); }
METHOD(m_get_int) { EFFECT; return get_one(e, a[1], PT_INT, a[2]); }
METHOD(m_set_float) { EFFECT; return set_one(e, a[1], PT_FLOAT, a[2]); }
METHOD(m_get_float) { EFFECT; return get_one(e, a[1], PT_FLOAT, a[2]); }
METHOD(m_set_float_array) { EFFECT; return set_numbers(e, a[1], PT_FLOAT, a[2], a[3]); }
METHOD(m_get_float_array) { EFFECT; return get_numbers(e, a[1], PT_FLOAT, a[2], a[3]); }

// Vectors and matrices: blocks of 4 x lines floats, of which the parameter takes its rows and columns (a matrix's
// transposed, when asked; what the parameter lacks reads as 0). count: ONE for the calls for one, which take no array;
// else the calls for an array, which take one of vectors or matrices alone, and no more of them than it has.
#define ONE 0xffffffffu
static uint32_t blocks(effect *e, uint32_t h, uint32_t g, uint32_t count, int matrix, int transposed, int get) {
  node *n = numbers(e, h);
  if (!n || !g || matrix != (n->cls == PC_MATRIX_ROWS || n->cls == PC_MATRIX_COLUMNS)) return D3DX_INVALIDCALL;
  if (count == ONE ? n->elements : !n->elements || n->cls == PC_SCALAR || count > n->elements) return D3DX_INVALIDCALL;
  if (count == ONE) count = 1;
  for (uint32_t k = 0; k < count; k++, g += matrix ? 64 : 16) {
    if (get) memset(RC32_H(g), 0, matrix ? 64 : 16);
    for (uint32_t i = 0; i < n->rows; i++)
      for (uint32_t j = 0; j < n->cols; j++) {
        uint32_t at = g + 4 * (transposed ? 4 * j + i : 4 * i + j), *v = &n->v[(k * n->rows + i) * n->cols + j];
        if (get) w32_wr32(at, convert(PT_FLOAT, n->type, *v));
        else *v = convert(n->type, PT_FLOAT, w32_rd32(at));
      }
  }
  if (!get) e->version++;
  return 0;
}
METHOD(m_set_vector) { EFFECT; return blocks(e, a[1], a[2], ONE, 0, 0, 0); }
METHOD(m_get_vector) { EFFECT; return blocks(e, a[1], a[2], ONE, 0, 0, 1); }
METHOD(m_set_vector_array) { EFFECT; return blocks(e, a[1], a[2], a[3], 0, 0, 0); }
METHOD(m_get_vector_array) { EFFECT; return blocks(e, a[1], a[2], a[3], 0, 0, 1); }
METHOD(m_set_matrix) { EFFECT; return blocks(e, a[1], a[2], ONE, 1, 0, 0); }
METHOD(m_get_matrix) { EFFECT; return blocks(e, a[1], a[2], ONE, 1, 0, 1); }
METHOD(m_set_matrix_array) { EFFECT; return blocks(e, a[1], a[2], a[3], 1, 0, 0); }
METHOD(m_set_matrix_transpose) { EFFECT; return blocks(e, a[1], a[2], ONE, 1, 1, 0); }
METHOD(m_get_matrix_transpose) { EFFECT; return blocks(e, a[1], a[2], ONE, 1, 1, 1); }
METHOD(m_set_matrix_transpose_array) { EFFECT; return blocks(e, a[1], a[2], a[3], 1, 1, 0); }

METHOD(m_get_string) {
  EFFECT;
  node *n = node_of(e, a[1], N_PARAM);
  if (!n || n->type != PT_STRING || !a[2]) return D3DX_INVALIDCALL;
  w32_wr32(a[2], n->v[0]);
  return 0;
}
static node *texture_param(effect *e, uint32_t h) {
  node *n = node_of(e, h, N_PARAM);
  return n && n->type >= PT_TEXTURE && n->type <= PT_TEXTURECUBE ? n : 0;
}
enum { UNK_ADDREF = 1, UNK_RELEASE = 2 };
METHOD(m_set_texture) {
  EFFECT;
  node *n = texture_param(e, a[1]);
  if (!n) return D3DX_INVALIDCALL;
  uint32_t old = n->v[0];
  if (old == a[2]) return 0;
  if (a[2]) d3dx_com(c, a[2], UNK_ADDREF, 0, a);
  n->v[0] = a[2];
  if (old) d3dx_com(c, old, UNK_RELEASE, 0, a);
  e->version++;
  return 0;
}
METHOD(m_get_texture) {
  EFFECT;
  node *n = texture_param(e, a[1]);
  if (!n || !a[2]) return D3DX_INVALIDCALL;
  if (n->v[0]) d3dx_com(c, n->v[0], UNK_ADDREF, 0, a);
  w32_wr32(a[2], n->v[0]);
  return 0;
}

METHOD(m_set_technique) {
  EFFECT;
  node *n = node_of(e, a[1], N_TECHNIQUE);
  if (!n) return D3DX_INVALIDCALL;
  e->tech = n;
  return 0;
}
METHOD(m_current_technique) { EFFECT; return handle(e, e->tech); }
METHOD(m_validate_technique) {  // its shaders were made with the effect
  EFFECT;
  return node_of(e, a[1], N_TECHNIQUE) ? 0 : D3DX_INVALIDCALL;
}
static int shader_uses(const shader *s, const node *p) {
  for (int pre = 0; s && pre < 2; pre++)
    for (uint32_t k = 0; k < (pre ? s->nin : s->nb); k++) {
      const node *q = pre ? s->in[k].p : s->b[k].p;
      if (q == p) return 1;
      for (uint32_t i = 0; i < q->nst; i++)
        if (q->st[i].tex == p) return 1;
    }
  return 0;
}
METHOD(m_is_used) {  // (parameter, technique)
  EFFECT;
  node *p = node_of(e, a[1], N_PARAM), *t = node_of(e, a[2], N_TECHNIQUE);
  for (uint32_t k = 0; p && t && k < t->npass; k++) {
    node *q = &e->n[t->first_pass + k];
    if (shader_uses(q->vs, p) || shader_uses(q->ps, p)) return 1;
  }
  return 0;
}

// (UINT *passes, DWORD flags): the game's flags, 7, ask that no state is saved. Without them nothing is saved either,
// which is said once.
METHOD(m_begin) {
  EFFECT;
  if (!e->tech) return D3DX_INVALIDCALL;
  if ((a[2] & 7) != 7) d3d9_log_once("d3dx: an effect's Begin with flags 0x%x: the device's state is not saved\n", a[2]);
  if (a[1]) w32_wr32(a[1], e->tech->npass);
  e->pass = 0;
  return 0;
}
METHOD(m_begin_pass) {
  EFFECT;
  if (!e->tech || a[1] >= e->tech->npass) return D3DX_INVALIDCALL;
  node *p = e->pass = &e->n[e->tech->first_pass + a[1]];
  for (uint32_t k = 0; k < p->nrs; k++) set_state(c, e, SET_RS, 2, p->rs[k][0], p->rs[k][1], 0);
  if (p->vs) set_state(c, e, SET_VS, 1, p->vs->obj, 0, 0);
  if (p->ps) set_state(c, e, SET_PS, 1, p->ps->obj, 0, 0);
  apply_values(c, e);
  return 0;
}
METHOD(m_commit) {
  EFFECT;
  if (!e->pass) return D3DX_INVALIDCALL;
  if (e->applied != e->version) apply_values(c, e);
  return 0;
}
METHOD(m_end_pass) {
  EFFECT;
  if (!e->pass) return D3DX_INVALIDCALL;
  e->pass = 0;
  return 0;
}
METHOD(m_end) { EFFECT; e->pass = 0; return 0; }
METHOD(m_get_device) {
  EFFECT;
  if (!a[1]) return D3DX_INVALIDCALL;
  d3dx_com(c, e->dev, UNK_ADDREF, 0, a);
  w32_wr32(a[1], e->dev);
  return 0;
}
METHOD(m_device_event) { EFFECT; return 0; }  // lost, reset: nothing of an effect's is in the default pool
METHOD(m_set_manager) {
  EFFECT;
  uint32_t old = e->manager;
  if (a[1]) d3dx_com(c, a[1], UNK_ADDREF, 0, a);
  e->manager = a[1];
  if (old) d3dx_com(c, old, UNK_RELEASE, 0, a);
  return 0;
}

#define S(name, words, fn) {"ID3DXEffect::" name, words, 0, fn}
static const w32_slot slots[] = {
    S("QueryInterface", 3, d3dx_query_interface), S("AddRef", 1, d3dx_add_ref), S("Release", 1, d3dx_release),
    S("GetDesc", 2, m_desc), S("GetParameterDesc", 3, m_param_desc), S("GetTechniqueDesc", 3, m_technique_desc),
    S("GetPassDesc", 3, m_pass_desc), S("GetFunctionDesc", 3, 0), S("GetParameter", 3, m_parameter),
    S("GetParameterByName", 3, m_parameter_by_name), S("GetParameterBySemantic", 3, 0), S("GetParameterElement", 3, 0),
    S("GetTechnique", 2, m_technique), S("GetTechniqueByName", 2, m_technique_by_name), S("GetPass", 3, m_pass),
    S("GetPassByName", 3, 0), S("GetFunction", 2, 0), S("GetFunctionByName", 2, 0), S("GetAnnotation", 3, m_annotation),
    S("GetAnnotationByName", 3, m_annotation_by_name), S("SetValue", 4, 0), S("GetValue", 4, 0),
    S("SetBool", 3, m_set_bool), S("GetBool", 3, m_get_bool), S("SetBoolArray", 4, 0), S("GetBoolArray", 4, 0),
    S("SetInt", 3, m_set_int), S("GetInt", 3, m_get_int), S("SetIntArray", 4, 0), S("GetIntArray", 4, 0),
    S("SetFloat", 3, m_set_float), S("GetFloat", 3, m_get_float), S("SetFloatArray", 4, m_set_float_array),
    S("GetFloatArray", 4, m_get_float_array), S("SetVector", 3, m_set_vector), S("GetVector", 3, m_get_vector),
    S("SetVectorArray", 4, m_set_vector_array), S("GetVectorArray", 4, m_get_vector_array), S("SetMatrix", 3, m_set_matrix),
    S("GetMatrix", 3, m_get_matrix), S("SetMatrixArray", 4, m_set_matrix_array), S("GetMatrixArray", 4, 0),
    S("SetMatrixPointerArray", 4, 0), S("GetMatrixPointerArray", 4, 0), S("SetMatrixTranspose", 3, m_set_matrix_transpose),
    S("GetMatrixTranspose", 3, m_get_matrix_transpose), S("SetMatrixTransposeArray", 4, m_set_matrix_transpose_array),
    S("GetMatrixTransposeArray", 4, 0), S("SetMatrixTransposePointerArray", 4, 0), S("GetMatrixTransposePointerArray", 4, 0),
    S("SetString", 3, 0), S("GetString", 3, m_get_string), S("SetTexture", 3, m_set_texture),
    S("GetTexture", 3, m_get_texture), S("GetPixelShader", 3, 0), S("GetVertexShader", 3, 0), S("SetArrayRange", 4, 0),
    S("GetPool", 2, 0), S("SetTechnique", 2, m_set_technique), S("GetCurrentTechnique", 1, m_current_technique),
    S("ValidateTechnique", 2, m_validate_technique), S("FindNextValidTechnique", 3, 0), S("IsParameterUsed", 3, m_is_used),
    S("Begin", 3, m_begin), S("BeginPass", 2, m_begin_pass), S("CommitChanges", 1, m_commit), S("EndPass", 1, m_end_pass),
    S("End", 1, m_end), S("GetDevice", 2, m_get_device), S("OnLostDevice", 1, m_device_event),
    S("OnResetDevice", 1, m_device_event), S("SetStateManager", 2, m_set_manager), S("GetStateManager", 2, 0),
    S("BeginParameterBlock", 1, 0), S("EndParameterBlock", 1, 0), S("ApplyParameterBlock", 2, 0),
    S("DeleteParameterBlock", 2, 0), S("CloneEffect", 4, 0), S("SetRawValue", 5, 0),
};

// --- making and ending one -----------------------------------------------------------------------
static void shader_free(shader *s) {
  if (!s) return;
  if (s->obj) d3dx_com(rc32_thread_ctx(), s->obj, UNK_RELEASE, 0, &s->obj);
  free(s->b);
  free(s->in);
  free(s->ins);
  free(s->lit);
  free(s->tmp);
  free(s->inp);
  free(s);
}
static void effect_destroy(d3d9_obj *o) {
  effect *e = (effect *)o;
  rc_ctx *c = rc32_thread_ctx();
  for (uint32_t k = 0; k < e->nn; k++) {
    node *n = &e->n[k];
    if (n->what == N_PARAM && n->type >= PT_TEXTURE && n->type <= PT_TEXTURECUBE && n->v && n->v[0])
      d3dx_com(c, n->v[0], UNK_RELEASE, 0, n->v);
    shader_free(n->vs);
    shader_free(n->ps);
    free(n->v);
    free(n->st);
    free(n->rs);
  }
  free(e->n);
  if (e->manager) d3dx_com(c, e->manager, UNK_RELEASE, 0, &e->manager);
  if (e->dev) d3dx_com(c, e->dev, UNK_RELEASE, 0, &e->dev);
  w32_gfree(e->file, e->size);
  w32_gfree(e->scratch, 16 * FLOAT_REGS);
  w32_gfree(e->handles, 4 * e->cap);
  free(e);
}

static uint32_t make_shaders(rc_ctx *c, effect *e) {
  uint32_t out = e->scratch;
  for (uint32_t k = 0; k < e->nn; k++)
    for (int ps = 0; ps < 2; ps++) {
      shader *s = ps ? e->n[k].ps : e->n[k].vs;
      if (!s) continue;
      w32_wr32(out, 0);
      uint32_t hr = d3dx_com(c, e->dev, ps ? 106 : 91, 2, (uint32_t[]){s->code, out});
      if (hr >> 31) return hr;
      s->obj = w32_rd32(out);
    }
  return 0;
}

uint32_t d3dx_effect_new(rc_ctx *c, uint32_t dev, uint32_t data, uint32_t size, uint32_t *out) {
  effect *e = calloc(1, sizeof *e);
  if (!e) return D3DX_E_OUTOFMEMORY;
  e->file = w32_galloc(size);
  e->size = size;
  e->scratch = w32_galloc(16 * FLOAT_REGS);
  uint32_t hr = D3DX_E_OUTOFMEMORY;
  if (e->file && e->scratch) {
    memcpy(RC32_H(e->file), RC32_H(data), size);
    reader r = {e, RC32_H(e->file), 0, size, 0};
    if (size < 8) r.bad = "its length";
    else read_effect(&r);
    if (r.bad) {
      fprintf(stderr, "d3dx: an effect of %u bytes is not made: %s\n", size, r.bad);
      hr = D3DX_INVALIDDATA;
    } else {
      e->dev = dev;
      d3dx_com(c, dev, UNK_ADDREF, 0, &dev);
      hr = make_shaders(c, e);
      if (hr) fprintf(stderr, "d3dx: an effect's shader is not made: 0x%x\n", hr);
    }
  }
  if (!hr) {
    hr = D3DX_E_OUTOFMEMORY;
    e->tech = e->ntech ? &e->n[e->nparam] : 0;
    e->o.kind = D3DXK_EFFECT;
    e->o.destroy = effect_destroy;
    e->handles = w32_galloc(4 * e->cap);
    uint32_t vt = d3d9_vtable(slots, sizeof slots / sizeof *slots);
    *out = e->handles && vt ? d3d9_obj_publish(&e->o, vt) : 0;
    if (*out) return 0;
  }
  effect_destroy(&e->o);
  return hr;
}
