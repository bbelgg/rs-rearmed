// The render API for mods (shims/include/rs_render.h) on OpenGL, in libRSSystemGL.so beside picture_gl.c: the Metal
// core's rules (shims/opengl/src/metal/mtl_render.m) on Mesa. libRSOpenGL's rs_render_* use these on its OpenGL
// backend (rs_gfx.c finds rs_system_gl_render_*); Apple's OpenGL has none, so the Mac's OpenGL renderer has no API.
//
// An upload of level 0 of a 2D texture (glTexImage2D, glCompressedTexImage2D, a glTexSubImage2D of the whole level)
// finds its rule by size and hash: the hash of the bytes the Metal core hashes, by its function (rs_hash.h). This
// edition runs the Mac game, so the hashes a mod has for the Mac edition are this one's. The rule is kept with the
// texture's name until another upload, a sub-image of part of level 0, or the texture's deletion. Only uploads of a
// rule's size are hashed (every one, with the texture log).
//
// A draw (glDrawArrays, glDrawElements and the instanced forms the game calls) with such a texture bound to a unit's
// GL_TEXTURE_2D asks its rule: hidden, the draw is skipped; with the mod's pixels, a texture of ours that holds them
// is bound to that unit for the draw, and the game's binding and active unit are put back after it, so the game's
// texture and what it set are as they were. Ours is sampled with the filter and wrap the game gave its texture,
// without mip levels (a filter between mipmaps is taken as the same filter on the one level). A draw with no rule's
// texture bound costs one test, as does an upload with no rule made. Where the Metal core knows the units a draw's
// program samples, every unit counts here: a hidden texture left bound to a unit the program doesn't sample hides
// the draw too. (picture_gl.c keeps the units a draw samples, for its texture barrier; the rules don't ask them.)
//
// A mod gives pixels from any thread. They wait for the next draw that binds the texture, which makes ours of them on
// the thread that draws, with the client's pixel-store state pushed and popped around the upload (the game's context
// is a compatibility one) and the unpack buffer's binding put back, which Mesa's pop leaves. The records are by name,
// for one context's objects, the game's, as picture_gl.c's are; a texture of ours is made again in a context of
// another share group.
//
// The texture log, as the Metal core's (mtl_texlog.m) but for its kinds of draw (<file>.draws), off unless a switch
// is set:
//
//   RS_GL_TEX_LOG=<file>    a line for each new texture content (level 0): its hash, the checksum RSMods tags
//                           textures with (the first 20 bytes), size and format, with the seconds since the start
//                           where the Metal core has the frame; and one the first time a sub-image changes a content
//   RS_GL_TEX_DUMP=<dir>    each new content as <hash>.dds (DXT) or <hash>.raw, up to 1 GB. Game content: keep it out
//                           of the repository
//   RS_GL_TEX_MARK=<hash,…> textures with these hashes draw as solid magenta, by a rule: what changes on screen is
//                           what uses them
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <GL/gl.h>
#include <GL/glext.h>

#include "hdr_gl.h"
#include "rs_hash.h"
#include "rs_render.h"
#include "tile_gl.h"

#define EXPORT __attribute__((visibility("default")))

void *rs_system_gl_find(const char *name);  // system_gl.c
void *rs_system_gl_group(void);
// A function of Mesa's, found once
#define MESA_FN(var, type, name)  \
  static __typeof__(type) var;     \
  if (!var) var = (__typeof__(type))rs_system_gl_find(name)

// picture_gl.c's: the active unit, and the texture bound to each unit's GL_TEXTURE_2D, as the game set them
extern GLenum g_active;
extern GLuint g_bound_2d[32];
// picture_gl.c's: the units that hold the bound framebuffer's colour texture, and what a draw then needs first
extern uint32_t g_own_units;
void rs_picture_gl_own_target(void);

#define UNITS 32
#define MAX_RULES 64
#define MAX_SIDE 4096
#define SEEN_SLOTS (1u << 18)
#define DUMP_LIMIT (1ull << 30)
#define OF_UNPACK SIZE_MAX  // an upload's bytes, counted from the unpack state

struct rule {
  int w, h;  // 0: any size
  uint64_t hash;
  _Atomic int hide;
  int found;  // logged the first match
  // Under g_lock: the mod's pixels (NULL: the game's texture), and a count of the times they were given
  void *rgba;
  int rgba_w, rgba_h;
  _Atomic unsigned given;
  // The drawing thread's: ours (0 none), the share group it is of, the pixels it holds (a count of given) and
  // whether there are any, and the sampler set on it
  GLuint tex;
  void *group;
  unsigned made;
  int has;
  GLint min, mag, wrap_s, wrap_t;
};

static struct rule g_rules[MAX_RULES];
static _Atomic int g_nrules;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

// The game's textures, by name: the rule its level 0 found, its level 0 as last given, the sampler the game set
// (0: OpenGL's default), and the texture log's hash of its content
typedef struct {
  struct rule *rule;
  GLint w, h, internal;
  GLint min, mag, wrap_s, wrap_t;
  uint64_t log_id;
  int video;  // holds a video's picture (HDR's, below)
} game_tex;
static game_tex *g_tex;
static GLuint g_ntex;
static uint32_t g_rule_units;  // the units with a rule's texture bound: a draw asks only when there is one
static uint32_t g_swapped;     // the units with ours bound for this draw
static int g_moved;            // the active unit changed for it
static int g_texlog;

static game_tex *tex_of(GLuint t, int make) {
  if (!t) return NULL;
  if (t >= g_ntex) {
    if (!make) return NULL;
    GLuint n = t + 256;
    game_tex *m = realloc(g_tex, n * sizeof *m);
    if (!m) return NULL;
    memset(m + g_ntex, 0, (n - g_ntex) * sizeof *m);
    g_tex = m, g_ntex = n;
  }
  return &g_tex[t];
}

// The units with a rule's texture bound, found again after a rule changed
static void units_again(void) {
  g_rule_units = 0;
  for (unsigned u = 0; u < UNITS; u++) {
    game_tex *t = tex_of(g_bound_2d[u], 0);
    if (t && t->rule) g_rule_units |= 1u << u;
  }
}

static GLuint bound_2d(void) {
  GLuint u = g_active - GL_TEXTURE0;
  return u < UNITS ? g_bound_2d[u] : 0;
}

// --- the API (libRSOpenGL's rs_render_* on OpenGL) ---
EXPORT rs_tex_rule *rs_system_gl_render_match(int w, int h, uint64_t hash) {
  if (w < 0 || h < 0) return NULL;
  struct rule *r = NULL;
  pthread_mutex_lock(&g_lock);
  int n = atomic_load(&g_nrules);
  for (int i = 0; i < n && !r; i++)
    if (g_rules[i].w == w && g_rules[i].h == h && g_rules[i].hash == hash) r = &g_rules[i];
  if (!r && n < MAX_RULES) {
    r = &g_rules[n];
    r->w = w, r->h = h, r->hash = hash;
    atomic_store(&g_nrules, n + 1);  // the rule is complete: an upload may read it
  }
  pthread_mutex_unlock(&g_lock);
  return (rs_tex_rule *)r;
}

EXPORT int rs_system_gl_render_replace(rs_tex_rule *rule, int w, int h, const void *rgba) {
  struct rule *r = (struct rule *)rule;
  if (!r) return -1;
  void *copy = NULL;
  if (rgba) {
    if (w < 1 || h < 1 || w > MAX_SIDE || h > MAX_SIDE) return -1;
    size_t n = (size_t)w * (size_t)h * 4;
    if (!(copy = malloc(n))) return -1;
    memcpy(copy, rgba, n);
  }
  pthread_mutex_lock(&g_lock);
  void *old = r->rgba;
  r->rgba = copy, r->rgba_w = w, r->rgba_h = h;
  atomic_fetch_add(&r->given, 1);
  pthread_mutex_unlock(&g_lock);
  free(old);
  return 0;
}

EXPORT int rs_system_gl_render_hide(rs_tex_rule *rule, int on) {
  struct rule *r = (struct rule *)rule;
  if (!r) return -1;
  atomic_store(&r->hide, on != 0);
  return 0;
}

// --- the texture log ---
static FILE *g_log;
static const char *g_dump_dir;
static uint64_t g_dump_bytes;
static uint64_t *g_seen;  // hashes logged so far, open addressing
static struct timespec g_start;

__attribute__((constructor)) static void render_init(void) {
  clock_gettime(CLOCK_MONOTONIC, &g_start);
  const char *path = getenv("RS_GL_TEX_LOG");
  g_dump_dir = getenv("RS_GL_TEX_DUMP");
  if (g_dump_dir && !*g_dump_dir) g_dump_dir = NULL;
  static const uint8_t magenta[4] = {255, 0, 255, 255};
  for (const char *m = getenv("RS_GL_TEX_MARK"); m && *m;) {
    char *end;
    uint64_t v = strtoull(m, &end, 16);
    if (end == m) break;
    rs_system_gl_render_replace(rs_system_gl_render_match(0, 0, v), 1, 1, magenta);
    m = *end ? end + 1 : end;
  }
  if (path && *path) g_log = fopen(path, "w");
  if (g_log || g_dump_dir) g_seen = calloc(SEEN_SLOTS, sizeof *g_seen);
  g_texlog = g_log || g_dump_dir;
}

static double seconds(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)(t.tv_sec - g_start.tv_sec) + (t.tv_nsec - g_start.tv_nsec) / 1e9;
}

// 1 the first time a hash is seen
static int first_sight(uint64_t h) {
  if (!g_seen) return 0;
  for (uint32_t i = (uint32_t)h & (SEEN_SLOTS - 1), n = 0; n < SEEN_SLOTS; i = (i + 1) & (SEEN_SLOTS - 1), n++) {
    if (g_seen[i] == h) return 0;
    if (!g_seen[i]) {
      g_seen[i] = h;
      return 1;
    }
  }
  return 0;
}

// RSMods' QuickCheckSum(data, 20): five words
static uint32_t rsmods_tag(const void *data, size_t bytes) {
  uint32_t w[5] = {0};
  memcpy(w, data, bytes < sizeof w ? bytes : sizeof w);
  uint32_t sum = w[0];
  for (int i = 1; i < 5; i++) {
    uint32_t t = (sum >> 29) + w[i];
    t = (sum >> 17) + t;
    sum = (sum << 3) ^ t;
  }
  return sum;
}

static void dump(uint64_t hash, GLint internal, int w, int h, const void *data, size_t bytes) {
  if (g_dump_bytes + bytes > DUMP_LIMIT) return;
  const char *four = internal == 0x83F0 || internal == 0x83F1 ? "DXT1"
                     : internal == 0x83F2                     ? "DXT3"
                     : internal == 0x83F3                     ? "DXT5"
                                                              : NULL;
  char path[1200];
  snprintf(path, sizeof path, "%s/%016llx.%s", g_dump_dir, (unsigned long long)hash, four ? "dds" : "raw");
  FILE *f = fopen(path, "wb");
  if (!f) return;
  if (four) {
    uint32_t hd[32] = {0};
    memcpy(hd, "DDS ", 4);
    hd[1] = 124;
    hd[2] = 0x81007;  // caps, height, width, pixel format, linear size
    hd[3] = (uint32_t)h;
    hd[4] = (uint32_t)w;
    hd[5] = (uint32_t)bytes;
    hd[19] = 32;
    hd[20] = 4;  // a four-character code
    memcpy(&hd[21], four, 4);
    hd[27] = 0x1000;  // texture
    fwrite(hd, sizeof hd, 1, f);
  }
  fwrite(data, 1, bytes, f);
  fclose(f);
  g_dump_bytes += bytes;
}

static void texlog_upload(game_tex *t, uint64_t hash, GLint internal, GLenum format, GLenum type, int w, int h,
                          const void *data, size_t bytes) {
  t->log_id = hash;
  if (!first_sight(hash)) return;
  if (g_log) {
    fprintf(g_log, "upload time=%.3f hash=%016llx tag=%08x size=%dx%d internal=0x%04x format=0x%04x type=0x%04x bytes=%zu\n",
            seconds(), (unsigned long long)hash, rsmods_tag(data, bytes), w, h, (unsigned)internal, format, type, bytes);
    fflush(g_log);
  }
  if (g_dump_dir) dump(hash, internal, w, h, data, bytes);
}

static void texlog_update(const game_tex *t) {
  if (g_log && t->log_id && first_sight(t->log_id ^ 0x5555555555555555ull)) {
    fprintf(g_log, "update time=%.3f hash=%016llx\n", seconds(), (unsigned long long)t->log_id);
    fflush(g_log);
  }
}

// --- uploads ---
// The bytes of client memory a w x h image spans with the unpack state, counted as the Metal core counts them
// (mtl_objects.m: rsm_image_bytes), for the same bytes to be hashed; 0 for a format or type it does not take.
static int format_components(GLenum format) {
  switch (format) {
    case GL_RED: case GL_GREEN: case GL_BLUE: case GL_ALPHA: case GL_LUMINANCE: case GL_DEPTH_COMPONENT:
    case GL_STENCIL_INDEX: case GL_INTENSITY: case GL_DEPTH_STENCIL:
      return 1;
    case GL_LUMINANCE_ALPHA: case GL_RG: return 2;
    case GL_RGB: case GL_BGR: return 3;
    case GL_RGBA: case GL_BGRA: case GL_ABGR_EXT: return 4;
  }
  return 0;
}

static int packed_components(GLenum type) {  // >0: a packed type with that many fields
  switch (type) {
    case GL_UNSIGNED_BYTE_3_3_2: case GL_UNSIGNED_BYTE_2_3_3_REV: case GL_UNSIGNED_SHORT_5_6_5:
    case GL_UNSIGNED_SHORT_5_6_5_REV:
      return 3;
    case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_4_4_4_4_REV: case GL_UNSIGNED_SHORT_5_5_5_1:
    case GL_UNSIGNED_SHORT_1_5_5_5_REV: case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV:
    case GL_UNSIGNED_INT_10_10_10_2: case GL_UNSIGNED_INT_2_10_10_10_REV:
      return 4;
    case GL_UNSIGNED_INT_24_8: return 2;
    case GL_UNSIGNED_INT_10F_11F_11F_REV: return 3;
  }
  return 0;
}

static int type_size(GLenum type) {
  switch (type) {
    case GL_UNSIGNED_BYTE: case GL_BYTE: case GL_UNSIGNED_BYTE_3_3_2: case GL_UNSIGNED_BYTE_2_3_3_REV:
      return 1;
    case GL_UNSIGNED_SHORT: case GL_SHORT: case GL_HALF_FLOAT: case GL_UNSIGNED_SHORT_5_6_5:
    case GL_UNSIGNED_SHORT_5_6_5_REV: case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_4_4_4_4_REV:
    case GL_UNSIGNED_SHORT_5_5_5_1: case GL_UNSIGNED_SHORT_1_5_5_5_REV:
      return 2;
    case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT: case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV:
    case GL_UNSIGNED_INT_10_10_10_2: case GL_UNSIGNED_INT_2_10_10_10_REV: case GL_UNSIGNED_INT_24_8:
    case GL_UNSIGNED_INT_10F_11F_11F_REV:
      return 4;
  }
  return 0;
}

static size_t unpack_bytes(GLenum format, GLenum type, int w, int h) {
  int n = format_components(format), s = type_size(type);
  if (!n || !s || w <= 0 || h <= 0) return 0;
  size_t px = packed_components(type) ? (size_t)s : (size_t)(n * s);
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  GLint row_length = 0, alignment = 4, skip_rows = 0, skip_pixels = 0;
  get_integerv(GL_UNPACK_ROW_LENGTH, &row_length);
  get_integerv(GL_UNPACK_ALIGNMENT, &alignment);
  get_integerv(GL_UNPACK_SKIP_ROWS, &skip_rows);
  get_integerv(GL_UNPACK_SKIP_PIXELS, &skip_pixels);
  if (alignment < 1) alignment = 1;
  size_t row = px * (size_t)(row_length > 0 ? row_length : w);
  if (packed_components(type) || (size_t)s < (size_t)alignment)
    row = (row + (size_t)alignment - 1) / (size_t)alignment * (size_t)alignment;
  return row * ((size_t)skip_rows + (size_t)h - 1) + px * ((size_t)skip_pixels + (size_t)w);
}

// The bytes of a DXT block, 0 for another format: the compressed textures the Metal core takes
static size_t dxt_block(GLenum internal) {
  switch (internal) {
    case GL_COMPRESSED_RGB_S3TC_DXT1_EXT: case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT: case GL_COMPRESSED_SRGB_S3TC_DXT1_EXT:
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT:
      return 8;
    case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT: case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:
    case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT: case GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT:
      return 16;
  }
  return 0;
}

// The memory an upload read: its pointer, or with a buffer bound for unpacking, that buffer's bytes from the offset it
// gives, mapped for reading (*mapped: to be unmapped). NULL when there is none.
static const void *upload_memory(const void *data, size_t bytes, int *mapped) {
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  *mapped = 0;
  GLint pbo = 0;
  get_integerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &pbo);
  if (!pbo) return data;
  MESA_FN(get_buffer, void (*)(GLenum, GLenum, GLint *), "glGetBufferParameteriv");
  MESA_FN(map_range, void *(*)(GLenum, GLintptr, GLsizeiptr, GLbitfield), "glMapBufferRange");
  GLint size = 0, busy = 0;
  get_buffer(GL_PIXEL_UNPACK_BUFFER, GL_BUFFER_SIZE, &size);
  get_buffer(GL_PIXEL_UNPACK_BUFFER, GL_BUFFER_MAPPED, &busy);
  size_t off = (size_t)(uintptr_t)data;
  if (busy || size < 0 || off > (size_t)size || bytes > (size_t)size - off) return NULL;
  const void *p = map_range(GL_PIXEL_UNPACK_BUFFER, (GLintptr)off, (GLsizeiptr)bytes, GL_MAP_READ_BIT);
  *mapped = p != NULL;
  return p;
}

// Whether an upload of this size has a rule to find
static int wanted(int w, int h) {
  int n = atomic_load(&g_nrules);
  for (int i = 0; i < n; i++)
    if ((!g_rules[i].w && !g_rules[i].h) || (g_rules[i].w == w && g_rules[i].h == h)) return 1;
  return 0;
}

static struct rule *rule_of(int w, int h, uint64_t hash) {
  int n = atomic_load(&g_nrules);
  for (int i = 0; i < n; i++) {
    struct rule *r = &g_rules[i];
    if ((r->w || r->h) && (r->w != w || r->h != h)) continue;
    if (r->hash == hash) {
      if (!r->found) {
        r->found = 1;
        fprintf(stderr, "[rs-gl] render: a rule found its texture, %dx%d, hash %016llx\n", w, h, (unsigned long long)hash);
      }
      return r;
    }
  }
  return NULL;
}

// Level 0 of the texture given its content (bytes: OF_UNPACK, or a compressed upload's, 0 for none to hash): its rule
// found again, and the texture log's line
static void uploaded(game_tex *t, GLint internal, GLenum format, GLenum type, int w, int h, const void *data,
                     size_t bytes) {
  struct rule *was = t->rule;
  t->rule = NULL;
  if (g_texlog || wanted(w, h)) {
    if (bytes == OF_UNPACK) bytes = unpack_bytes(format, type, w, h);
    int mapped = 0;
    const void *p = bytes ? upload_memory(data, bytes, &mapped) : NULL;
    if (p) {
      uint64_t hash = rs_hash(p, bytes);
      if (g_texlog) texlog_upload(t, hash, internal, format, type, w, h, p, bytes);
      t->rule = rule_of(w, h, hash);
    }
    if (mapped) {
      MESA_FN(unmap, GLboolean (*)(GLenum), "glUnmapBuffer");
      unmap(GL_PIXEL_UNPACK_BUFFER);
    }
  }
  if (t->rule != was) units_again();
}

// HDR (picture_gl.c): the textures that hold a video's picture. Both games' videos are 1024 x 576. Learn & Play gives
// each picture whole, in BGRA, by a glTexSubImage2D. The Mac game gives its three planes, of one channel each (the two of
// colour are half as wide and high), by a glTexImage2D, and draws them into one picture. Nothing else that is given so
// has 512 pixels or more in a row and a height that is no power of two: not the games' fonts and pictures of 512 to 2048,
// some of which are given again in the middle of a song.
int rs_render_gl_videos;
static void is_video(game_tex *t, int video) {
  if (t && t->video != video) t->video = video, rs_render_gl_videos += video ? 1 : -1;
}
static int video_size(GLsizei w, GLsizei h) { return w >= 512 && h & (h - 1); }
int rs_render_gl_video(GLuint texture) {
  game_tex *t = tex_of(texture, 0);
  return t && t->video;
}
void rs_render_gl_made_video(GLuint texture) { is_video(tex_of(texture, 1), 1); }

// picture_gl.c's glTexImage2D: level 0 of TEXTURE, a 2D texture, given
void rs_render_gl_image(GLuint texture, GLint internal, GLsizei w, GLsizei h, GLenum format, GLenum type,
                        const void *data) {
  game_tex *t = tex_of(texture, 1);
  if (!t) return;
  t->w = w, t->h = h, t->internal = internal;
  is_video(t, rs_hdr_gl && data && type == GL_UNSIGNED_BYTE && video_size(w, h) &&
                  (format == GL_RED || format == GL_LUMINANCE || format == GL_ALPHA));
  if (g_texlog || atomic_load(&g_nrules)) uploaded(t, internal, format, type, w, h, data, OF_UNPACK);
}

// picture_gl.c's glBindTexture: TEXTURE bound to the GL_TEXTURE_2D of UNIT (below 32)
void rs_render_gl_bound(GLuint unit, GLuint texture) {
  game_tex *t = texture < g_ntex ? &g_tex[texture] : NULL;
  if (t && t->rule) g_rule_units |= 1u << unit;
  else g_rule_units &= ~(1u << unit);
}

// picture_gl.c's glTexParameteri and glTexParameterf on a 2D texture: what ours is sampled with in its place
void rs_render_gl_param(GLuint texture, GLenum pname, GLint param) {
  if (pname != GL_TEXTURE_MIN_FILTER && pname != GL_TEXTURE_MAG_FILTER && pname != GL_TEXTURE_WRAP_S &&
      pname != GL_TEXTURE_WRAP_T)
    return;
  game_tex *t = tex_of(texture, 1);
  if (!t) return;
  if (pname == GL_TEXTURE_MIN_FILTER) t->min = param;
  else if (pname == GL_TEXTURE_MAG_FILTER) t->mag = param;
  else if (pname == GL_TEXTURE_WRAP_S) t->wrap_s = param;
  else t->wrap_t = param;
}

// picture_gl.c's glDeleteTextures, the names already unbound from its units: their records cleared
void rs_render_gl_deleted(GLsizei n, const GLuint *list) {
  for (GLsizei i = 0; i < n; i++) {
    game_tex *t = tex_of(list[i], 0);
    is_video(t, 0);
    if (t) memset(t, 0, sizeof *t);
  }
  if (g_rule_units) units_again();
}

int rs_render_gl_size(GLuint texture, GLsizei *w, GLsizei *h) {
  game_tex *t = tex_of(texture, 0);
  if (!t || !t->w) return 0;
  *w = t->w, *h = t->h;
  return 1;
}

// A compressed level 0: the DXT blocks, the bytes the Metal core hashes
EXPORT void glCompressedTexImage2D(GLenum target, GLint level, GLenum internal, GLsizei w, GLsizei h, GLint border,
                                   GLsizei size, const void *data) {
  MESA_FN(real, void (*)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *), "glCompressedTexImage2D");
  if (!rs_halves_compressed(target, level, internal, w, h, border, size, data))
    real(target, level, internal, w, h, border, size, data);
  if (target != GL_TEXTURE_2D || level) return;
  game_tex *t = tex_of(bound_2d(), 1);
  if (!t) return;
  t->w = w, t->h = h, t->internal = (GLint)internal;
  is_video(t, 0);
  if (!g_texlog && !atomic_load(&g_nrules)) return;
  size_t block = dxt_block(internal);
  size_t need = block && w > 0 && h > 0 ? ((size_t)w + 3) / 4 * block * (((size_t)h + 3) / 4) : 0;
  uploaded(t, (GLint)internal, 0, 0, w, h, data, size >= 0 && need <= (size_t)size ? need : 0);
}

// A sub-image: of the whole of level 0, an upload (as Learn & Play's D3D9 layer fills a level, on the Metal core); of
// a part, another content, which ends the rule
EXPORT void glTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format,
                            GLenum type, const void *data) {
  MESA_FN(real, void (*)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *), "glTexSubImage2D");
  if (!rs_halves_sub_image(target, level, x, y, w, h, format, type, data))
    real(target, level, x, y, w, h, format, type, data);
  if (rs_hdr_gl && target == GL_TEXTURE_2D && !level && !x && !y && video_size(w, h)) {
    game_tex *t = tex_of(bound_2d(), 0);
    if (t && w == t->w && h == t->h) is_video(t, 1);
  }
  if (target != GL_TEXTURE_2D || (!g_texlog && !atomic_load(&g_nrules))) return;
  game_tex *t = tex_of(bound_2d(), 0);
  if (!t) return;
  if (!level && !x && !y && w == t->w && h == t->h && w > 0 && h > 0) {
    uploaded(t, t->internal, format, type, w, h, data, OF_UNPACK);
    return;
  }
  if (!level && t->rule) t->rule = NULL, units_again();
  if (g_texlog) texlog_update(t);
}

// --- draws ---
static GLint one_level(GLint filter) {
  return filter == GL_NEAREST_MIPMAP_NEAREST || filter == GL_NEAREST_MIPMAP_LINEAR ? GL_NEAREST
         : filter == GL_LINEAR_MIPMAP_NEAREST || filter == GL_LINEAR_MIPMAP_LINEAR ? GL_LINEAR
                                                                                  : filter;
}

// Ours, bound, sampled as the game's texture is: its filter on one level, its wrap
static void sampler(struct rule *r, const game_tex *t) {
  MESA_FN(param, void (*)(GLenum, GLenum, GLint), "glTexParameteri");
  GLint min = one_level(t->min ? t->min : GL_NEAREST_MIPMAP_LINEAR), mag = t->mag ? t->mag : GL_LINEAR;
  GLint s = t->wrap_s ? t->wrap_s : GL_REPEAT, w = t->wrap_t ? t->wrap_t : GL_REPEAT;
  if (r->min != min) param(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, r->min = min);
  if (r->mag != mag) param(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, r->mag = mag);
  if (r->wrap_s != s) param(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, r->wrap_s = s);
  if (r->wrap_t != w) param(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, r->wrap_t = w);
}

// The mod's pixels into ours, bound; the game's pixel-store state kept
static void upload(const struct rule *r) {
  MESA_FN(get_integerv, void (*)(GLenum, GLint *), "glGetIntegerv");
  MESA_FN(push, void (*)(GLbitfield), "glPushClientAttrib");
  MESA_FN(pop, void (*)(void), "glPopClientAttrib");
  MESA_FN(bind_buffer, void (*)(GLenum, GLuint), "glBindBuffer");
  MESA_FN(store, void (*)(GLenum, GLint), "glPixelStorei");
  MESA_FN(image, void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *), "glTexImage2D");
  MESA_FN(param, void (*)(GLenum, GLenum, GLint), "glTexParameteri");
  GLint pbo = 0;
  get_integerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &pbo);
  push(GL_CLIENT_PIXEL_STORE_BIT);
  if (pbo) bind_buffer(GL_PIXEL_UNPACK_BUFFER, 0);
  store(GL_UNPACK_ROW_LENGTH, 0);
  store(GL_UNPACK_SKIP_ROWS, 0);
  store(GL_UNPACK_SKIP_PIXELS, 0);
  store(GL_UNPACK_ALIGNMENT, 4);
  if (!rs_halves_image(GL_TEXTURE_2D, 0, GL_RGBA8, r->rgba_w, r->rgba_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, r->rgba))
    image(GL_TEXTURE_2D, 0, GL_RGBA8, r->rgba_w, r->rgba_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, r->rgba);
  pop();
  if (pbo) bind_buffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)pbo);
  param(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
}

// Ours bound to the active unit, with the mod's latest pixels made into it; 0 when there are none (the game's
// texture is drawn)
static int bind_ours(struct rule *r, void *group) {
  MESA_FN(bind, void (*)(GLenum, GLuint), "glBindTexture");
  if (atomic_load(&r->given) == r->made && r->group == group) {
    if (r->has) bind(GL_TEXTURE_2D, r->tex);
    return r->has;
  }
  MESA_FN(gen, void (*)(GLsizei, GLuint *), "glGenTextures");
  MESA_FN(del, void (*)(GLsizei, const GLuint *), "glDeleteTextures");
  if (r->tex && r->group != group) r->tex = 0;  // another share group's: made again in this one
  pthread_mutex_lock(&g_lock);
  r->made = atomic_load(&r->given);
  r->has = r->rgba != NULL;
  if (r->has) {
    if (!r->tex) gen(1, &r->tex), r->min = r->mag = r->wrap_s = r->wrap_t = 0;
    r->group = group;
    bind(GL_TEXTURE_2D, r->tex);
    upload(r);
  } else if (r->tex) {
    del(1, &r->tex);
    r->tex = 0;
  }
  pthread_mutex_unlock(&g_lock);
  return r->has;
}

// Before a draw with a rule's texture bound: 1 when the draw is hidden, else ours bound in place of each texture whose
// rule has pixels (draw_end puts the game's back)
static int draw_begin(void) {
  g_swapped = 0, g_moved = 0;
  for (uint32_t m = g_rule_units; m; m &= m - 1) {
    struct rule *r = g_tex[g_bound_2d[__builtin_ctz(m)]].rule;
    if (r && atomic_load_explicit(&r->hide, memory_order_relaxed)) return 1;
  }
  MESA_FN(active, void (*)(GLenum), "glActiveTexture");
  void *group = NULL;
  int asked = 0;
  for (uint32_t m = g_rule_units; m; m &= m - 1) {
    unsigned u = (unsigned)__builtin_ctz(m);
    game_tex *t = &g_tex[g_bound_2d[u]];
    struct rule *r = t->rule;
    if (!r || (!r->has && atomic_load_explicit(&r->given, memory_order_relaxed) == r->made)) continue;
    if (!asked) group = rs_system_gl_group(), asked = 1;
    active(GL_TEXTURE0 + u);
    g_moved = 1;
    if (!bind_ours(r, group)) continue;
    sampler(r, t);
    g_swapped |= 1u << u;
  }
  return 0;
}

static void draw_end(void) {
  if (!g_moved) return;
  MESA_FN(active, void (*)(GLenum), "glActiveTexture");
  MESA_FN(bind, void (*)(GLenum, GLuint), "glBindTexture");
  for (uint32_t m = g_swapped; m; m &= m - 1) {
    unsigned u = (unsigned)__builtin_ctz(m);
    active(GL_TEXTURE0 + u);
    bind(GL_TEXTURE_2D, g_bound_2d[u]);
  }
  active(g_active);
  g_swapped = 0, g_moved = 0;
}

// A draw: as it is with no rule's texture bound (one test); else skipped when hidden, or drawn with ours in place.
// One that samples the target it draws into has a texture barrier first (picture_gl.c), and the first drawn into a
// target may have it cleared (tile_gl.c, which is told of it by what follows CALL).
// With HDR on, the draws picture_gl.c looks for have its work around them: first of all, as it may put a texture of
// its own in the target's place, which tile_gl.c then leaves alone (rs_picture_gl_target).
#define DRAW(count, call, ...)                                 \
  do {                                                         \
    if (rs_halves_on) rs_halves_draw();                        \
    if (g_own_units) rs_picture_gl_own_target();               \
    int hdr = rs_hdr_gl ? rs_picture_gl_hdr_draw(count) : 0;   \
    if (!g_rule_units) {                                       \
      if (rs_tiles_fresh) rs_tiles_draw(__VA_ARGS__);          \
      call;                                                    \
    } else {                                                   \
      if (!draw_begin()) {                                     \
        if (rs_tiles_fresh) rs_tiles_draw(__VA_ARGS__);        \
        call;                                                  \
      }                                                        \
      draw_end();                                              \
    }                                                          \
    if (hdr) rs_picture_gl_hdr_drawn();                        \
  } while (0)

EXPORT void glDrawArrays(GLenum mode, GLint first, GLsizei count) {
  MESA_FN(real, void (*)(GLenum, GLint, GLsizei), "glDrawArrays");
  DRAW(count, real(mode, first, count), 1, mode, first, count, 0, NULL);
}

EXPORT void glDrawArraysInstancedARB(GLenum mode, GLint first, GLsizei count, GLsizei instances) {
  MESA_FN(real, void (*)(GLenum, GLint, GLsizei, GLsizei), "glDrawArraysInstancedARB");
  DRAW(count, real(mode, first, count, instances), 0, mode, first, instances > 0 ? count : 0, 0, NULL);
}

EXPORT void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices) {
  MESA_FN(real, void (*)(GLenum, GLsizei, GLenum, const void *), "glDrawElements");
  DRAW(count, real(mode, count, type, indices), 1, mode, 0, count, type, indices);
}

EXPORT void glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type, const void *indices, GLsizei instances) {
  MESA_FN(real, void (*)(GLenum, GLsizei, GLenum, const void *, GLsizei), "glDrawElementsInstanced");
  DRAW(count, real(mode, count, type, indices, instances), 0, mode, 0, instances > 0 ? count : 0, type, indices);
}

EXPORT void glDrawElementsInstancedARB(GLenum mode, GLsizei count, GLenum type, const void *indices, GLsizei instances) {
  MESA_FN(real, void (*)(GLenum, GLsizei, GLenum, const void *, GLsizei), "glDrawElementsInstancedARB");
  DRAW(count, real(mode, count, type, indices, instances), 0, mode, 0, instances > 0 ? count : 0, type, indices);
}
