// Wwise's Vorbis decoder, native, for both games (include/rs_vorbis.h). Made from Tremor, its low-memory branch
// (https://gitlab.xiph.org/xiph/tremor, 89a7534bf2e70112e0354452b17a78675ca92dbf: codebook.c, floor1.c, res012.c,
// mapping0.c, mdct.c, dsp.c), which is
//
//   Copyright (c) 1994-2002 the Xiph.Org Foundation (THIRD_PARTY_NOTICES.md, Tremor)
//
// with what Audiokinetic changed changed here too:
// - the packing: books by their number in a library, short fields, packets with a two-byte length and no type, one bit for
//   the mode, floor type 1 alone; the books' own format is the one ww2ogg documents;
// - the arithmetic: the residue in whole numbers as Tremor has it (8 bits of fraction), the floor, the transform and the
//   window in floats, each product and sum in Tremor's order. So the samples are the game's to the bit, and the compiler
//   must not join a product and a sum into one (-ffp-contract=off);
// and with checks Audiokinetic's has not: a custom song may say anything in here.
#include "rs_vorbis.h"

#include <stdlib.h>
#include <string.h>

typedef int32_t __attribute__((may_alias)) whole;  // the work buffer while it holds whole numbers

// --- bits, the lowest first ---

typedef struct {
  const uint8_t *data;
  size_t size;  // what may be read; past it there are zeros
  size_t at;    // in bits
} bits;

static inline uint64_t peek(const bits *b) {  // 57 bits at least
  size_t byte = b->at >> 3;
  uint64_t v = 0;
  if (__builtin_expect(byte + 8 <= b->size, 1)) {
    memcpy(&v, b->data + byte, 8);
  } else {
    for (size_t i = 0; byte + i < b->size && i < 8; i++) v |= (uint64_t)b->data[byte + i] << (8 * i);
  }
  return v >> (b->at & 7);
}
static inline uint32_t take(bits *b, int n) {
  uint32_t v = (uint32_t)(peek(b) & ((1ull << n) - 1));
  b->at += (size_t)n;
  return v;
}
static inline int past(const bits *b) { return (b->at >> 3) > b->size; }  // over the end by a byte, as the game looks

static int ilog(uint32_t v) {
  int n = 0;
  for (; v; v >>= 1) n++;
  return n;
}

// --- books ---

enum { FAST = 9 };
typedef struct {
  uint32_t value;  // an entry, or the packed columns of its values
  uint32_t length;
} code;
typedef struct {
  int dim, entries, used, longest;
  int columns;       // of the lattice: 0 for a book of plain entries
  int pack;          // bits of a column's number
  int fast_bits;
  uint32_t *tree;    // two words a node: the top bit marks a leaf
  size_t nodes;
  code *fast;        // the tree walked for every value of the first bits
  int32_t *column;   // a column's value, 8 bits of fraction
} book;

static void book_free(book *k) {
  free(k->tree);
  free(k->fast);
  free(k->column);
}

// a number of a book: 21 bits, a sign, an exponent; how Tremor keeps it, so that what falls off its end is the same
static int32_t number(uint32_t v, int *point) {
  uint32_t mant = v & 0x1fffff;
  *point = (int)((v >> 21) & 0x3ff) - 788;
  if (!mant) {
    *point = -9999;
    return 0;
  }
  for (; !(mant & 0x40000000); mant <<= 1) --*point;
  return v & 0x80000000 ? -(int32_t)mant : (int32_t)mant;
}
static inline int32_t left(int32_t v, int by) { return (int32_t)((uint32_t)v << (by & 31)); }
static inline int32_t times(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }

static int columns_of(int entries, int dim) {  // the most whose dim-th power fits
  int v = 1;
  for (;;) {
    int64_t p = 1;
    for (int i = 0; i < dim && p <= entries; i++) p *= v + 1;
    if (p > entries) return v;
    v++;
  }
}

static int leaf_of(const book *k, int entry, uint32_t *leaf) {
  *leaf = (uint32_t)entry;
  if (!k->columns) return 1;
  uint64_t v = 0;
  for (int i = 0; i < k->dim; i++) {
    v |= (uint64_t)(entry % k->columns) << (k->pack * i);
    entry /= k->columns;
  }
  *leaf = (uint32_t)v;
  return v < 0x80000000u;
}

static int book_tree(book *k, const uint8_t *length) {
  uint32_t marker[33] = {0}, top = 0, count = 0;
  uint32_t *r = k->tree;
  if (k->entries < 2) {
    r[0] = r[1] = 0x80000000u;
    return 1;
  }
  for (int i = 0; i < k->entries; i++) {
    int n = length[i], j;
    if (!n) continue;
    if (n > 32) return 0;
    uint32_t entry = marker[n], chase = 0;
    if (count && !entry) return 0;  // more codes than there is room for
    for (j = 0; j < n - 1; j++) {
      uint32_t bit = (entry >> (n - j - 1)) & 1;
      if (chase >= top) {
        if (++top >= k->nodes) return 0;
        r[chase * 2] = top;
        r[chase * 2 + 1] = 0;
      } else if (!r[chase * 2 + bit]) {
        r[chase * 2 + bit] = top;
      }
      chase = r[chase * 2 + bit];
      if (chase >= k->nodes) return 0;
    }
    uint32_t bit = (entry >> (n - j - 1)) & 1, leaf;
    if (chase >= top) {
      top++;
      r[chase * 2 + 1] = 0;
    }
    if (!leaf_of(k, i, &leaf)) return 0;
    r[chase * 2 + bit] = leaf | 0x80000000u;
    count++;
    for (j = n; j > 0; j--) {
      if (marker[j] & 1) {
        marker[j] = marker[j - 1] << 1;
        break;
      }
      marker[j]++;
    }
    for (j = n + 1; j < 33; j++) {
      if ((marker[j] >> 1) != entry) break;
      entry = marker[j];
      marker[j] = marker[j - 1] << 1;
    }
  }
  return 1;
}

// the tree walked: the leaf, and how many bits it took; one more than the longest code when there is none
static inline uint32_t walk(const book *k, uint32_t v, uint32_t node, int from, uint32_t *length) {
  int i = from;
  for (; i < k->longest; i++) {
    node = k->tree[node * 2 + ((v >> i) & 1)];
    if (node & 0x80000000u) break;
  }
  *length = (uint32_t)i + 1;
  return node & 0x7fffffff;
}

static int book_read(book *k, const uint8_t *data, size_t size) {
  bits in = {data, size, 0}, *b = &in;
  uint8_t *length = NULL;
  int ok = 0;
  memset(k, 0, sizeof *k);
  k->dim = (int)take(b, 4);
  k->entries = (int)take(b, 14);
  if (!k->dim || !k->entries || !(length = calloc((size_t)k->entries, 1))) goto out;
  if (take(b, 1)) {  // in order of their length
    int n = (int)take(b, 5);
    k->used = k->entries;
    for (int i = 0; i < k->entries;) {
      if (++n > 32 || past(b)) goto out;
      int many = (int)take(b, ilog((uint32_t)(k->entries - i)));
      for (; many > 0 && i < k->entries; many--) length[i++] = (uint8_t)n;
      k->longest = n;
    }
  } else {
    int width = (int)take(b, 3), some = (int)take(b, 1);
    for (int i = 0; i < k->entries; i++) {
      if (some && !take(b, 1)) continue;
      length[i] = (uint8_t)(take(b, width) + 1);
      k->used++;
      if (length[i] > k->longest) k->longest = length[i];
    }
  }
  if (take(b, 1)) {
    int min_point, del_point;
    int32_t min = number(take(b, 32), &min_point), del = number(take(b, 32), &del_point);
    int width = (int)take(b, 4) + 1;
    take(b, 1);  // sums along a vector: read, and not done
    del >>= width;
    del_point += width;
    k->columns = columns_of(k->entries, k->dim);
    k->pack = ilog((uint32_t)(k->columns - 1));
    // (room for every number its bits can say: bits that are no code of the book lead to one)
    if (k->pack * k->dim > 32 || !(k->column = calloc((size_t)1 << k->pack, sizeof *k->column))) goto out;
    int add_by = -8 - min_point, by = -8 - del_point;
    int32_t add = add_by > 0 ? min >> (add_by & 31) : left(min, -add_by);
    for (int i = 0; i < k->columns; i++) {
      int32_t v = times((int32_t)take(b, width), del);
      k->column[i] = (int32_t)((uint32_t)add + (uint32_t)(by > 0 ? v >> (by & 31) : left(v, -by)));
    }
  }
  if (past(b) || !k->used) goto out;
  k->nodes = (size_t)k->used + 1;
  k->tree = calloc(k->nodes * 2, sizeof *k->tree);
  k->fast_bits = k->longest < FAST ? k->longest : FAST;
  k->fast = malloc(sizeof *k->fast << k->fast_bits);
  if (!k->tree || !k->fast || !book_tree(k, length)) goto out;
  for (uint32_t v = 0; v < 1u << k->fast_bits; v++) {
    uint32_t node = 0;
    int i = 0;
    for (; i < k->fast_bits; i++) {
      node = k->tree[node * 2 + ((v >> i) & 1)];
      if (node & 0x80000000u) break;
      if (node >= k->nodes) goto out;
    }
    if (i == k->fast_bits && i < k->longest)
      k->fast[v] = (code){node, 0};  // longer: goes on from this node
    else
      k->fast[v] = (code){node & 0x7fffffff, (uint32_t)i + 1};
  }
  ok = 1;
out:
  free(length);
  return ok;
}

static inline uint32_t book_decode(const book *k, bits *b) {
  uint32_t v = (uint32_t)peek(b);
  code c = k->fast[v & ((1u << k->fast_bits) - 1)];
  if (__builtin_expect(!c.length, 0)) c.value = walk(k, v, c.value, k->fast_bits, &c.length);
  b->at += c.length;
  return c.value;
}

// --- the setup ---

enum { POSTS = 65, PARTITIONS = 64 };
typedef struct {
  int partitions, posts, mult;
  uint8_t partition_class[32];
  struct {
    uint8_t dim, subs, book, sub[8];
  } cls[16];
  uint16_t post[POSTS];
  uint8_t order[POSTS], lo[POSTS], hi[POSTS];
} floor1;
typedef struct {
  int type, begin, end, grouping, partitions, stages;
  uint8_t phrase, mask[PARTITIONS], books[PARTITIONS][8];
} residue;
typedef struct {
  int submaps, steps;
  uint8_t mux[RSV_CHANNELS], mag[256], ang[256], floor[16], residue[16];
} mapping;

struct rsv_setup {
  rsv_tables t;
  int channels, block[2];
  int books, floors, residues, maps, modes;
  book *book;
  floor1 *floor;
  residue *residue;
  mapping *map;
  struct {
    uint8_t flag, map;
  } mode[64];
};

static int floor_read(rsv_setup *s, floor1 *f, bits *b) {
  int most = -1, count = 0, range;
  f->partitions = (int)take(b, 5);
  for (int i = 0; i < f->partitions; i++) {
    f->partition_class[i] = (uint8_t)take(b, 4);
    if (f->partition_class[i] > most) most = f->partition_class[i];
  }
  for (int i = 0; i <= most; i++) {
    f->cls[i].dim = (uint8_t)(take(b, 3) + 1);
    f->cls[i].subs = (uint8_t)take(b, 2);
    if (f->cls[i].subs) f->cls[i].book = (uint8_t)take(b, 8);
    if (f->cls[i].book >= s->books) return 0;
    for (int k = 0; k < 1 << f->cls[i].subs; k++) {
      f->cls[i].sub[k] = (uint8_t)(take(b, 8) - 1);
      if (f->cls[i].sub[k] != 0xff && f->cls[i].sub[k] >= s->books) return 0;
    }
  }
  f->mult = (int)take(b, 2) + 1;
  range = (int)take(b, 4);
  f->post[0] = 0;
  f->post[1] = (uint16_t)(1 << range);
  for (int i = 0; i < f->partitions; i++) {
    int dim = f->cls[f->partition_class[i]].dim;
    if (count + dim > POSTS - 2) return 0;
    for (; dim; dim--) f->post[2 + count++] = (uint16_t)take(b, range);
  }
  if (past(b)) return 0;
  f->posts = count + 2;
  for (int i = 0; i < f->posts; i++) {  // the posts' order; no two in one place
    int j = i;
    for (; j && f->post[f->order[j - 1]] > f->post[i]; j--) f->order[j] = f->order[j - 1];
    f->order[j] = (uint8_t)i;
  }
  for (int i = 1; i < f->posts; i++)
    if (f->post[f->order[i]] == f->post[f->order[i - 1]]) return 0;
  for (int i = 2; i < f->posts; i++) {
    int lo = 0, hi = 1;
    for (int k = 0; k < i; k++) {
      int x = f->post[k];
      if (x > f->post[lo] && x < f->post[i]) lo = k;
      if (x < f->post[hi] && x > f->post[i]) hi = k;
    }
    f->lo[i] = (uint8_t)lo;
    f->hi[i] = (uint8_t)hi;
  }
  return 1;
}

static int residue_read(rsv_setup *s, residue *r, bits *b) {
  r->type = (int)take(b, 2);
  r->begin = (int)take(b, 24);
  r->end = (int)take(b, 24);
  r->grouping = (int)take(b, 24) + 1;
  r->partitions = (int)take(b, 6) + 1;
  r->phrase = (uint8_t)take(b, 8);
  if (r->phrase >= s->books || s->book[r->phrase].columns) return 0;
  for (int i = 0; i < r->partitions; i++) {
    uint32_t m = take(b, 3);
    if (take(b, 1)) m |= take(b, 5) << 3;
    r->mask[i] = (uint8_t)m;
  }
  for (int i = 0; i < r->partitions; i++)
    for (int k = 0; k < 8; k++) {
      if (!((r->mask[i] >> k) & 1)) continue;
      r->books[i][k] = (uint8_t)take(b, 8);
      if (r->books[i][k] >= s->books || !s->book[r->books[i][k]].columns) return 0;
      if (k + 1 > r->stages) r->stages = k + 1;
    }
  return !past(b);
}

static int mapping_read(rsv_setup *s, mapping *m, bits *b) {
  int width = ilog((uint32_t)s->channels - 1);
  m->submaps = take(b, 1) ? (int)take(b, 4) + 1 : 1;
  if (take(b, 1)) {
    m->steps = (int)take(b, 8) + 1;
    for (int i = 0; i < m->steps; i++) {
      m->mag[i] = (uint8_t)take(b, width);
      m->ang[i] = (uint8_t)take(b, width);
      if (m->mag[i] == m->ang[i] || m->mag[i] >= s->channels || m->ang[i] >= s->channels) return 0;
    }
  }
  if (take(b, 2)) return 0;
  if (m->submaps > 1)
    for (int i = 0; i < s->channels; i++)
      if ((m->mux[i] = (uint8_t)take(b, 4)) >= m->submaps) return 0;
  for (int i = 0; i < m->submaps; i++) {
    take(b, 8);
    m->floor[i] = (uint8_t)take(b, 8);
    m->residue[i] = (uint8_t)take(b, 8);
    if (m->floor[i] >= s->floors || m->residue[i] >= s->residues) return 0;
  }
  return 1;
}

void rsv_setup_free(rsv_setup *s) {
  if (!s) return;
  for (int i = 0; s->book && i < s->books; i++) book_free(&s->book[i]);
  free(s->book);
  free(s->floor);
  free(s->residue);
  free(s->map);
  free(s);
}

rsv_setup *rsv_setup_new(const rsv_tables *t, const uint8_t *packet, size_t size, int channels, int short_bits,
                         int long_bits) {
  bits in = {packet, size, 0}, *b = &in;
  if (channels < 1 || channels > RSV_CHANNELS) return NULL;
  if (short_bits < 8 || long_bits > 12 || short_bits > long_bits) return NULL;  // the sizes there is a window for
  rsv_setup *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  s->t = *t;
  s->channels = channels;
  s->block[0] = 1 << short_bits;
  s->block[1] = 1 << long_bits;
  s->books = (int)take(b, 8) + 1;
  if (!(s->book = calloc((size_t)s->books, sizeof *s->book))) goto bad;
  for (int i = 0; i < s->books; i++) {
    size_t many = 0;
    const uint8_t *p = t->book(take(b, 10), &many);
    if (past(b) || !p || !book_read(&s->book[i], p, many)) goto bad;
  }
  s->floors = (int)take(b, 6) + 1;
  if (!(s->floor = calloc((size_t)s->floors, sizeof *s->floor))) goto bad;
  for (int i = 0; i < s->floors; i++)
    if (!floor_read(s, &s->floor[i], b)) goto bad;
  s->residues = (int)take(b, 6) + 1;
  if (!(s->residue = calloc((size_t)s->residues, sizeof *s->residue))) goto bad;
  for (int i = 0; i < s->residues; i++)
    if (!residue_read(s, &s->residue[i], b)) goto bad;
  s->maps = (int)take(b, 6) + 1;
  if (!(s->map = calloc((size_t)s->maps, sizeof *s->map))) goto bad;
  for (int i = 0; i < s->maps; i++)
    if (!mapping_read(s, &s->map[i], b)) goto bad;
  s->modes = (int)take(b, 6) + 1;
  for (int i = 0; i < s->modes; i++) {
    s->mode[i].flag = (uint8_t)take(b, 1);
    s->mode[i].map = (uint8_t)take(b, 8);
    if (s->mode[i].map >= s->maps) goto bad;
  }
  if (past(b)) goto bad;
  return s;
bad:
  rsv_setup_free(s);
  return NULL;
}

// --- the floor ---

static int floor_fit(const rsv_setup *s, const floor1 *f, bits *b, int32_t *fit) {
  static const int steps[4] = {256, 128, 86, 64};
  int quant = steps[f->mult - 1], width = ilog((uint32_t)quant - 1);
  if (!take(b, 1)) return 0;
  fit[0] = (int32_t)take(b, width);
  fit[1] = (int32_t)take(b, width);
  for (int i = 0, j = 2; i < f->partitions; i++) {
    int c = f->partition_class[i], subs = f->cls[c].subs;
    uint32_t cval = 0;
    if (subs) {
      const book *k = &s->book[f->cls[c].book];
      if (k->columns) return 0;
      cval = book_decode(k, b);
    }
    for (int k = 0; k < f->cls[c].dim; k++) {
      int sub = f->cls[c].sub[cval & ((1u << subs) - 1)];
      cval >>= subs;
      fit[j + k] = 0;
      if (sub == 0xff) continue;
      if (s->book[sub].columns) return 0;
      fit[j + k] = (int32_t)book_decode(&s->book[sub], b);
    }
    j += f->cls[c].dim;
  }
  for (int i = 2; i < f->posts; i++) {
    int lo = f->lo[i], hi = f->hi[i];
    int x0 = f->post[lo], y0 = fit[lo] & 0x7fff, dy = (fit[hi] & 0x7fff) - y0;
    int off = abs(dy) * (f->post[i] - x0) / (f->post[hi] - x0);
    int predicted = dy < 0 ? y0 - off : y0 + off, val = fit[i];
    if (!val) {
      fit[i] = predicted | 0x8000;
      continue;
    }
    int above = quant - predicted, below = predicted, room = 2 * (above < below ? above : below);
    if (val >= room)
      val = above > below ? val - below : -1 - (val - above);
    else
      val = val & 1 ? -((val + 1) >> 1) : val >> 1;
    fit[i] = val + predicted;
    fit[lo] &= 0x7fff;
    fit[hi] &= 0x7fff;
  }
  return 1;
}

static inline int step_of(int y) { return y < 0 ? 0 : y > 255 ? 255 : y; }

// the curve laid on the residue, whole numbers to floats
static void floor_lay(const rsv_setup *s, const floor1 *f, const int32_t *fit, int n, float *out) {
  const float *table = s->t.floor;
  const whole *in = (const whole *)out;
  int lx = 0, ly = step_of(fit[0] * f->mult);
  for (int j = 1; j < f->posts; j++) {
    int at = f->order[j], hy = fit[at] & 0x7fff;
    if (hy != fit[at]) continue;
    hy = step_of(hy * f->mult);
    int hx = f->post[at], adx = hx - lx, dy = hy - ly, base = dy / adx, sy = dy < 0 ? base - 1 : base + 1;
    int ady = abs(dy) - abs(base * adx), err = 0, y = ly, end = hx < n ? hx : n;
    for (int x = lx; x < end; x++) {
      out[x] = (float)in[x] * table[y];
      err += ady;
      if (err >= adx) {
        err -= adx;
        y += sy;
      } else {
        y += base;
      }
    }
    lx = hx;
    ly = hy;
  }
  for (int x = lx; x < n; x++) out[x] = 0;
}

// --- the residue ---

// A partition of one channel: values one after another. The last vector may go over the partition's end, as it does
// in the game, and never over the block's.
static inline void add_one(const book *k, bits *b, whole *a, int n, int room) {
  uint32_t mask = (1u << k->pack) - 1;
  int dim = k->dim;
  for (int i = 0; i < n; i += dim) {
    uint32_t v = book_decode(k, b);
    if (__builtin_expect(i + dim <= room, 1)) {
      for (int j = 0; j < dim; j++, v >>= k->pack) a[i + j] += k->column[v & mask];
    } else {
      for (int j = 0; i + j < room; j++, v >>= k->pack) a[i + j] += k->column[v & mask];
    }
  }
}
// Of several channels at once: a value for each in turn.
static inline void add_all(const book *k, bits *b, whole **a, int ch, int i, int n, int room) {
  uint32_t mask = (1u << k->pack) - 1;
  int c = 0, end = i + n;
  while (i < end) {
    uint32_t v = book_decode(k, b);
    for (int j = 0; j < k->dim; j++, v >>= k->pack) {
      if (__builtin_expect(i < room, 1)) a[c][i] += k->column[v & mask];
      if (++c == ch) c = 0, i++;
    }
  }
}

// a word of the phrase book: the class of each of the next partitions
static inline int classes(const residue *r, const book *phrase, bits *b, size_t packet, uint8_t *to) {
  int8_t div[16];
  int dim = phrase->dim;
  div[dim - 1] = 1;
  for (int k = dim - 2; k >= 0; k--) div[k] = (int8_t)(div[k + 1] * r->partitions);
  uint32_t word = book_decode(phrase, b);
  if ((b->at >> 3) > packet) return 0;  // over the packet's end: what is there is what there is
  for (int k = 0; k < dim; k++) {
    if (!div[k]) return 0;
    uint32_t c = word / (uint32_t)(int32_t)div[k];
    word -= (uint32_t)((int8_t)c * div[k]);
    if (c >= (uint32_t)r->partitions) return 0;
    to[k] = (uint8_t)c;
  }
  return 1;
}

enum { MOST_PARTITIONS = 2048 * RSV_CHANNELS + 16 };
static void residue_add(const rsv_setup *s, const residue *r, bits *b, size_t packet, int half, whole **in,
                        const int *some, int ch) {
  const book *phrase = &s->book[r->phrase];
  int each = r->grouping, per_word = phrase->dim, used = 0;
  whole *a[RSV_CHANNELS];
  if (r->type < 2) {
    int end = r->end < half ? r->end : half, parts = (end - r->begin) / each;
    uint8_t cls[RSV_CHANNELS][2048 + 16];
    for (int j = 0; j < ch; j++)
      if (some[j]) a[used++] = in[j];
    if (end <= r->begin || !used) return;
    for (int stage = 0; stage < r->stages; stage++)
      for (int i = 0; i < parts;) {
        if (!stage)
          for (int j = 0; j < used; j++)
            if (!classes(r, phrase, b, packet, &cls[j][i])) return;
        for (int k = 0; k < per_word && i < parts; k++, i++) {
          int at = r->begin + i * each;
          for (int j = 0; j < used; j++)
            if ((r->mask[cls[j][i]] >> stage) & 1)
              add_one(&s->book[r->books[cls[j][i]][stage]], b, a[j] + at, each, half - at);
        }
      }
  } else {
    int most = half * ch, end = r->end < most ? r->end : most, parts = (end - r->begin) / each;
    uint8_t cls[MOST_PARTITIONS];
    for (int j = 0; j < ch; j++) used |= some[j];
    if (end <= r->begin || !used) return;
    each /= ch;
    for (int stage = 0; stage < r->stages; stage++)
      for (int i = 0; i < parts;) {
        if (!stage && !classes(r, phrase, b, packet, &cls[i])) return;
        for (int k = 0; k < per_word && i < parts; k++, i++)
          if ((r->mask[cls[i]] >> stage) & 1)
            add_all(&s->book[r->books[cls[i]][stage]], b, in, ch, r->begin / ch + i * each, each, half);
      }
  }
}

// --- the transform ---

#define PI1 0.92387953f  // the cosine of one eighth of half a turn, of two, of three
#define PI2 0.70710677f
#define PI3 0.38268343f

// x = a*t + b*v, y = b*t - a*v
#define XPROD(a, b, t, v, x, y) \
  do { \
    float A = (a), B = (b); \
    *(x) = A * (t) + B * (v); \
    *(y) = B * (t) - A * (v); \
  } while (0)
// x = a*t - b*v, y = b*t + a*v
#define XNPROD(a, b, t, v, x, y) \
  do { \
    float A = (a), B = (b); \
    *(x) = A * (t) - B * (v); \
    *(y) = B * (t) + A * (v); \
  } while (0)

static void presymmetry(const float *table, float *in, int n2, int step) {
  int n4 = n2 >> 1;
  float *aX = in + n2 - 3, *bX;
  const float *T = table;
  do {
    XPROD(aX[0], aX[2], T[0], T[1], &aX[0], &aX[2]);
    T += step;
    aX -= 4;
  } while (aX >= in + n4);
  do {
    XPROD(aX[0], aX[2], T[1], T[0], &aX[0], &aX[2]);
    T -= step;
    aX -= 4;
  } while (aX >= in);
  aX = in + n2 - 4;
  bX = in;
  T = table;
  do {
    float ri0 = aX[0], ri2 = aX[2], ro0 = bX[0], ro2 = bX[2];
    XNPROD(ro2, ro0, T[1], T[0], &aX[0], &aX[2]);
    T += step;
    XNPROD(ri2, ri0, T[0], T[1], &bX[0], &bX[2]);
    aX -= 4;
    bX += 4;
  } while (aX >= in + n4);
}

static inline void butterfly_8(float *x) {
  float r0 = x[0] + x[1], r1 = x[0] - x[1], r2 = x[2] + x[3], r3 = x[2] - x[3];
  float r4 = x[4] + x[5], r5 = x[4] - x[5], r6 = x[6] + x[7], r7 = x[6] - x[7];
  x[0] = r5 + r3;
  x[1] = r7 - r1;
  x[2] = r5 - r3;
  x[3] = r7 + r1;
  x[4] = r4 - r0;
  x[5] = r6 - r2;
  x[6] = r4 + r0;
  x[7] = r6 + r2;
}
static inline void butterfly_16(float *x) {
  float r0, r1, r2, r3;
  r0 = x[8] - x[9], x[8] += x[9];
  r1 = x[10] - x[11], x[10] += x[11];
  r2 = x[1] - x[0], x[9] = x[1] + x[0];
  r3 = x[3] - x[2], x[11] = x[3] + x[2];
  x[0] = (r0 - r1) * PI2;
  x[1] = (r2 + r3) * PI2;
  x[2] = (r0 + r1) * PI2;
  x[3] = (r3 - r2) * PI2;
  r2 = x[12] - x[13], x[12] += x[13];
  r3 = x[14] - x[15], x[14] += x[15];
  r0 = x[4] - x[5], x[13] = x[5] + x[4];
  r1 = x[7] - x[6], x[15] = x[7] + x[6];
  x[4] = r2, x[5] = r1, x[6] = r3, x[7] = r0;
  butterfly_8(x);
  butterfly_8(x + 8);
}
static inline void butterfly_32(float *x) {
  float r0, r1, r2, r3;
  r0 = x[16] - x[17], x[16] += x[17];
  r1 = x[18] - x[19], x[18] += x[19];
  r2 = x[1] - x[0], x[17] = x[1] + x[0];
  r3 = x[3] - x[2], x[19] = x[3] + x[2];
  XNPROD(r0, r1, PI3, PI1, &x[0], &x[2]);
  XPROD(r2, r3, PI1, PI3, &x[1], &x[3]);
  r0 = x[20] - x[21], x[20] += x[21];
  r1 = x[22] - x[23], x[22] += x[23];
  r2 = x[5] - x[4], x[21] = x[5] + x[4];
  r3 = x[7] - x[6], x[23] = x[7] + x[6];
  x[4] = (r0 - r1) * PI2;
  x[5] = (r3 + r2) * PI2;
  x[6] = (r0 + r1) * PI2;
  x[7] = (r3 - r2) * PI2;
  r0 = x[24] - x[25], x[24] += x[25];
  r1 = x[26] - x[27], x[26] += x[27];
  r2 = x[9] - x[8], x[25] = x[9] + x[8];
  r3 = x[11] - x[10], x[27] = x[11] + x[10];
  XNPROD(r0, r1, PI1, PI3, &x[8], &x[10]);
  XPROD(r2, r3, PI3, PI1, &x[9], &x[11]);
  r0 = x[28] - x[29], x[28] += x[29];
  r1 = x[30] - x[31], x[30] += x[31];
  r2 = x[12] - x[13], x[29] = x[13] + x[12];
  r3 = x[15] - x[14], x[31] = x[15] + x[14];
  x[12] = r0, x[13] = r3, x[14] = r1, x[15] = r2;
  butterfly_16(x);
  butterfly_16(x + 16);
}

static void butterfly(const float *table, float *x, int points, int step) {
  const float *T = table;
  float *x1 = x + points - 4, *x2 = x + (points >> 1) - 4, r0, r1, r2, r3;
  do {
    r0 = x1[0] - x1[1], x1[0] += x1[1];
    r1 = x1[3] - x1[2], x1[2] += x1[3];
    r2 = x2[1] - x2[0], x1[1] = x2[1] + x2[0];
    r3 = x2[3] - x2[2], x1[3] = x2[3] + x2[2];
    XPROD(r1, r0, T[0], T[1], &x2[0], &x2[2]);
    XPROD(r2, r3, T[0], T[1], &x2[1], &x2[3]);
    T += step;
    x1 -= 4;
    x2 -= 4;
  } while (T < table + 1024);
  do {
    r0 = x1[0] - x1[1], x1[0] += x1[1];
    r1 = x1[2] - x1[3], x1[2] += x1[3];
    r2 = x2[0] - x2[1], x1[1] = x2[1] + x2[0];
    r3 = x2[3] - x2[2], x1[3] = x2[3] + x2[2];
    XNPROD(r0, r1, T[0], T[1], &x2[0], &x2[2]);
    XNPROD(r3, r2, T[0], T[1], &x2[1], &x2[3]);
    T -= step;
    x1 -= 4;
    x2 -= 4;
  } while (T > table);
}

static inline int turned(int x) {  // 12 bits, the other way round
  static const uint8_t rev[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
  return rev[x >> 8] | rev[(x >> 4) & 15] << 4 | rev[x & 15] << 8;
}
static void bit_reverse(float *x, int n, int shift) {
  float *w = x + (n >> 1);
  int bit = 0;
  do {
    float *xx = x + (turned(bit++) >> shift), r;
    w -= 2;
    if (w <= xx) continue;
    r = xx[0], xx[0] = w[0], w[0] = r;
    r = xx[1], xx[1] = w[1], w[1] = r;
  } while (w > x);
}

static void step_7(const rsv_tables *t, float *x, int n, int step) {
  float *w0 = x, *w1 = x + (n >> 1), r0, r1, r2, r3;
  const float *T = step >= 4 ? t->sincos0 + (step >> 1) : t->sincos1, *top = T + 1024;
  do {
    w1 -= 2;
    r0 = w0[0] + w1[0];
    r1 = w1[1] - w0[1];
    r2 = (r0 * T[1] + r1 * T[0]) * .5f;
    r3 = (r1 * T[1] - r0 * T[0]) * .5f;
    T += step;
    r0 = (w0[1] + w1[1]) * .5f;
    r1 = (w0[0] - w1[0]) * .5f;
    w0[0] = r0 + r2;
    w0[1] = r1 + r3;
    w1[0] = r0 - r2;
    w1[1] = r3 - r1;
    w0 += 2;
  } while (T < top);
  do {
    w1 -= 2;
    r0 = w0[0] + w1[0];
    r1 = w1[1] - w0[1];
    T -= step;
    r2 = (r0 * T[0] + r1 * T[1]) * .5f;
    r3 = (r1 * T[0] - r0 * T[1]) * .5f;
    r0 = (w0[1] + w1[1]) * .5f;
    r1 = (w0[0] - w1[0]) * .5f;
    w0[0] = r0 + r2;
    w0[1] = r1 + r3;
    w1[0] = r0 - r2;
    w1[1] = r3 - r1;
    w0 += 2;
  } while (w0 < w1);
}

static void step_8(const rsv_tables *t, float *x, int n, int step) {
  float *end = x + (n >> 1);
  step >>= 2;
  if (step > 1) {
    const float *T = step >= 4 ? t->sincos0 + (step >> 1) : t->sincos1;
    do {
      XPROD(x[0], -x[1], T[0], T[1], x, x + 1);
      T += step;
      x += 2;
    } while (x < end);
  } else {  // blocks of 4096: between two of the table's places
    const float *T = t->sincos0, *V = t->sincos1;
    float t0 = *T++ * .5f, t1 = *T++ * .5f, v0, v1;
    do {
      t0 += (v0 = *V++ * .5f);
      t1 += (v1 = *V++ * .5f);
      XPROD(x[0], -x[1], t0, t1, x, x + 1);
      v0 += (t0 = *T++ * .5f);
      v1 += (t1 = *T++ * .5f);
      XPROD(x[2], -x[3], v0, v1, x + 2, x + 3);
      x += 4;
    } while (x < end);
  }
}

void rsv_transform(const rsv_tables *t, int n, float *x) {
  int shift = 13 - (ilog((uint32_t)n) - 1), step = 2 << shift, points = n >> 1;
  presymmetry(t->sincos0, x, points, step);
  for (int i = 0; i < 7 - shift; i++)
    for (int j = 0; j < 1 << i; j++) butterfly(t->sincos0, x + (points >> i) * j, points >> i, 4 << (i + shift));
  for (int j = 0; j < points; j += 32) butterfly_32(x + j);
  bit_reverse(x, n, shift);
  step_7(t, x, n, step);
  step_8(t, x, n, step);
}

// --- the blocks laid over each other, 16 bits ---

static inline int16_t sample(float v) {
  v *= 1.f / 512;
  if (!(v > -2147483904.f && v < 2147483648.f)) return -32768;  // as SSE's conversion, on any processor
  int i = (int)v;
  return (int16_t)(i > 32767 ? 32767 : i < -32768 ? -32768 : i);
}
static inline int least(int a, int b) { return a < b ? a : b; }

static const float *window_of(const rsv_tables *t, int half) { return t->window + (half - 128); }

// Frames start to end of the two blocks' common stretch: the right side of the one before, falling, and the left side of
// this one, rising.
static void lay_over(const rsv_setup *s, const rsv_state *d, int c, int16_t *out) {
  int n0 = s->block[0], n1 = s->block[1], start = d->out_begin, end = d->out_end, ch = d->channels, n, off;
  int both = d->lW && d->W, size = both ? n1 : n0;
  const float *w = window_of(&s->t, size >> 1);
  const float *l = d->work[c] + (size >> 1), *r = d->right[c] + (d->lW ? n1 >> 2 : n0 >> 2);
  const float *wR = w + (size >> 1), *wL = w;
  int before = d->lW && !d->W ? (n1 >> 2) - (n0 >> 2) : 0, after = !d->lW && d->W ? (n1 >> 2) - (n0 >> 2) : 0;
  int half = size >> 2;
  if (before) {
    n = least(end, before), off = least(start, before);
    for (int i = off; i < n; i++, out += ch) *out = sample(r[-1 - i]);
    r -= n > off ? n : off;
    start -= off, end -= n;
  }
  n = least(end, half), off = least(start, half);
  for (int i = off; i < n; i++, out += ch) *out = sample(l[-2 - 2 * i] * wL[i] + r[-1 - i] * wR[-1 - i]);
  int at = n > off ? n : off;
  l -= 2 * at, r -= at, wR -= at, wL += at;
  start -= off, end -= n;
  n = least(end, half), off = least(start, half);
  for (int i = off; i < n; i++, out += ch) *out = sample(r[i] * wR[-1 - i] - l[2 * i] * wL[i]);
  at = n > off ? n : off;
  l += 2 * at;
  start -= off, end -= n;
  if (after) {
    n = least(end, after), off = least(start, after);
    for (int i = off; i < n; i++, out += ch) *out = sample(-l[2 * i]);
  }
}

static int hand_out(const rsv_setup *s, rsv_state *d, int16_t *out, int want) {
  int n = d->out_end - d->out_begin;
  if (n <= 0 || d->out_begin < 0) return 0;
  if (!out) return n;
  if (n > want) n = want;
  rsv_state part = *d;
  part.out_end = part.out_begin + n;
  for (int c = 0; c < d->channels; c++) lay_over(s, &part, c, out + c);
  d->out_begin += n;
  return n;
}

// --- a packet ---

static void block(const rsv_setup *s, rsv_state *d, const mapping *m, bits *b, size_t packet) {
  int half = s->block[d->W] >> 1, ch = d->channels, some[RSV_CHANNELS], has[RSV_CHANNELS];
  int32_t fit[RSV_CHANNELS][POSTS];
  for (int c = 0; c < ch; c++) {
    has[c] = some[c] = floor_fit(s, &s->floor[m->floor[m->mux[c]]], b, fit[c]);
    memset(d->work[c], 0, (size_t)half * sizeof(float));
  }
  for (int i = 0; i < m->steps; i++)
    if (some[m->mag[i]] || some[m->ang[i]]) some[m->mag[i]] = some[m->ang[i]] = 1;
  for (int i = 0; i < m->submaps; i++) {
    whole *in[RSV_CHANNELS];
    int with[RSV_CHANNELS], n = 0;
    for (int c = 0; c < ch; c++)
      if (m->mux[c] == i) with[n] = some[c], in[n++] = (whole *)d->work[c];
    if (n) residue_add(s, &s->residue[m->residue[i]], b, packet, half, in, with, n);
  }
  for (int i = m->steps - 1; i >= 0; i--) {
    whole *mag = (whole *)d->work[m->mag[i]], *ang = (whole *)d->work[m->ang[i]];
    for (int j = 0; j < half; j++) {
      uint32_t p = (uint32_t)mag[j], q = (uint32_t)ang[j];
      uint32_t up = p + q, down = p - q, other = (mag[j] > 0) == (ang[j] > 0) ? down : up;
      int rise = ang[j] > 0;
      mag[j] = (int32_t)(rise ? p : other);
      ang[j] = (int32_t)(rise ? other : p);
    }
  }
  for (int c = 0; c < ch; c++) {
    if (has[c]) {
      floor_lay(s, &s->floor[m->floor[m->mux[c]]], fit[c], half, d->work[c]);
      rsv_transform(&s->t, half * 2, d->work[c]);
    } else {
      memset(d->work[c], 0, (size_t)half * sizeof(float));
    }
  }
}

static void packet_in(const rsv_setup *s, rsv_state *d, const uint8_t *data, size_t packet, size_t readable, int last) {
  bits in = {data, readable, 0}, *b = &in;
  int mode = (int)take(b, 1), quarter;
  if (mode >= s->modes) mode = 0;
  d->lW = d->W;
  d->W = s->mode[mode].flag;
  quarter = s->block[d->lW] >> 2;
  for (int c = 0; c < d->channels; c++)
    for (int i = 0; i < quarter; i++) d->right[c][i] = d->work[c][2 * i + 1];
  if (d->out_begin == -1) {
    d->out_begin = d->out_end = 0;
    if (d->skip_begin >= s->block[1] >> 1) return;  // nothing of the next block is heard
  } else {
    int end = (s->block[d->lW] >> 2) + (s->block[d->W] >> 2);
    d->out_begin = 0;
    d->out_end = end;
    if (d->skip_begin > end) {
      d->out_begin = end;
      d->skip_begin = (uint16_t)(d->skip_begin - end);
      if (d->skip_begin >= s->block[1] >> 1) return;
    } else {
      d->out_begin = d->skip_begin;
      d->skip_begin = 0;
    }
    if (last) {
      end -= d->skip_end;
      d->out_end = end < d->out_begin ? d->out_begin : end;
    }
  }
  block(s, d, &s->map[s->mode[mode].map], b, packet);
}

void rsv_decode(const rsv_setup *s, rsv_state *d, rsv_result *r, uint32_t max_packet, const uint8_t *data, uint32_t size,
                int last, int16_t *out, uint32_t frames) {
  uint32_t at = 0, want = frames;
  if (d->channels != s->channels || (d->W | d->lW) & ~1 || d->out_end > s->block[1] >> 1 || d->out_begin < -1 ||
      frames > INT32_MAX) {
    r->returned = 0;
    r->code = RSV_FAIL;
    return;
  }
  do {
    int n = hand_out(s, d, out, (int)want);
    if (n) {
      out += n * d->channels;
      want -= (uint32_t)n;
      continue;
    }
    if (size - at < 2) break;
    uint32_t length = data[at] | (uint32_t)data[at + 1] << 8;
    if (length > max_packet) {
      r->returned = 0;
      r->code = RSV_FAIL;
      return;
    }
    if (r->status == RSV_LAST_PACKET || size - at - 2 < length) break;
    int final = last && at + 2 + length == size;
    if (final) r->status = RSV_LAST_PACKET;
    packet_in(s, d, data + at + 2, length, size - at - 2, final);
    at += 2 + length;
  } while (want);
  r->returned = frames - want;
  r->consumed = at;
  if (r->status == RSV_LAST_PACKET && !hand_out(s, d, NULL, 0))
    r->code = RSV_NO_MORE;
  else
    r->code = r->returned ? RSV_READY : RSV_NEEDED;
}
