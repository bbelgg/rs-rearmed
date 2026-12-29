// Who answers each of the image's imports. See rsl.h.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "dw.h"
#include "rsl.h"
#include "../../shims/include/rs_render.h"
#include "../../shims/opengl/src/rs_tex_who.h"

#include "imports_table.inc"  // rsl_rows[], rsl_classes[]: linux/darwin-imports.tsv, through gen_import_table.py

// The answers are the same on every CPU: on x86-64 the game's own code calls them, on arm64 its translation's thunks
// (through the slots the runtime fills with them). Counting the calls (--count) puts a stub of x86-64 code in front
// of each answer, so it is x86-64's alone.

#define MAX_IMPORTS 2048
#define TRAP_STRIDE 0x2000  // a read a little past an object's start still names that object
#define STUB 32

static rsl_import g_imports[MAX_IMPORTS];
static int g_nimports;
#if defined(__x86_64__)
static int g_count;
#endif
static uint8_t *g_traps;    // no access: an unanswered import's address is in here
static uint8_t *g_stubs;    // with counting on
static uint64_t *g_counts;
static uint32_t g_surveyed[MAX_IMPORTS];  // calls of each unanswered import, in a survey

// The host's libraries that the `same` rows are in, besides the C library.
#ifdef __ANDROID__
// (bionic's own; the GNU C++ library the game was linked with is the program's: shims/libstdcxx/gnu)
static const char *const k_libs[] = {"libm.so"};
#define RTLD_DEEPBIND 0  // bionic looks a library's names up in what it was loaded with, the libraries it names
#else
static const char *const k_libs[] = {"libm.so.6", "libstdc++.so.6", "libgcc_s.so.1"};
#endif

// The project's replacement libraries, each built for Linux as a shared library beside this program and answering
// the imports of one of the Mac game's libraries. One that is not there leaves its imports without an answer.
// The Cg library's OpenGL calls go to the renderer's library it is linked with, as on the Mac, where they are bound to
// that library by name: loaded with its own libraries first (RTLD_DEEPBIND), or they would find the system's libGL,
// which the program has for the overlay, and pass the renderer by (its record of what is bound, the render API's
// swap, its call checks). Of what the Cg library asks for, only those names are found in both places.
// The Steam layer's names are for the whole process, as every library's are on the Mac: the built-in fixes find it there
// with dlsym(RTLD_DEFAULT, ...), to write the profiles of players 3 and 4 (players.c's storage()).
// The videos' library (shims/bink) has the Mac library's name: the table's rows for it are the class `game`, as the
// game's own library answers them where this one is not to (rsl_bink_native).
static struct {
  const char *library, *file;
  int flags;
  void *handle;
  int tried;
} g_shims[] = {{"libsteam_api", "libsteam_api.so", RTLD_GLOBAL, NULL, 0},
              {"OpenGL", "libRSOpenGL.so", 0, NULL, 0},
              {"Cg", "libCg.so", RTLD_DEEPBIND, NULL, 0},
              {RSL_BINK, "libRSBink.so", 0, NULL, 0}};

// What the game's calls of its Bink library get when neither that library nor the project's is there: 0. Nothing is
// called before BinkOpen, and its NULL is a video that could not be opened: the game says that it "cannot run without a
// video texture", in an alert this layer has none of, and ends (exit status 3).
static long no_video(void) { return 0; }

static void *shim_symbol(const char *library, const char *symbol) {
  for (size_t i = 0; i < sizeof g_shims / sizeof *g_shims; i++) {
    if (strcmp(g_shims[i].library, library)) continue;
    if (!g_shims[i].tried) {
      g_shims[i].tried = 1;
#ifdef __ANDROID__
      // the app's libraries, found by name (they may be in the APK, which is no folder)
      if (!(g_shims[i].handle = dlopen(g_shims[i].file, RTLD_NOW | g_shims[i].flags)))
        fprintf(stderr, "[rs-rearmed] %s\n", dlerror());
#else
      char path[PATH_MAX];
      ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
      if (n < 0) return NULL;
      path[n] = 0;
      char *slash = strrchr(path, '/');
      if (!slash || (size_t)(slash - path) + 2 + strlen(g_shims[i].file) > sizeof path) return NULL;
      strcpy(slash + 1, g_shims[i].file);
      if (access(path, R_OK) == 0 && !(g_shims[i].handle = dlopen(path, RTLD_NOW | RTLD_LOCAL | g_shims[i].flags)))
        fprintf(stderr, "[rs-rearmed] %s\n", dlerror());
#endif
    }
    return g_shims[i].handle ? dlsym(g_shims[i].handle, symbol + (symbol[0] == '_')) : NULL;
  }
  return NULL;
}

void *rsl_shim_function(const char *library, const char *name) { return shim_symbol(library, name); }

int rsl_bink_native(void) {
  static int on = -1;
  if (on < 0) {
    const char *e = getenv("RS_NATIVE_BINK");
    on = !(e && !strcmp(e, "0")) && shim_symbol(RSL_BINK, "_BinkOpen") != NULL;
  }
  return on;
}

// libRSOpenGL's render API for mods (shims/include/rs_render.h), offered by the program as the overlay API is: a mod
// finds it with dlsym(RTLD_DEFAULT, ...), which on the Mac sees every library's names, and here the renderer's library
// is loaded to itself. Without the library, version 0 and no rules.
#define RENDER_FN(var, type, name) \
  static __typeof__(type) var;     \
  if (!var) var = (__typeof__(type))shim_symbol("OpenGL", name)

int rs_render_api_version(void) {
  RENDER_FN(f, int (*)(void), "rs_render_api_version");
  return f ? f() : 0;
}

rs_tex_rule *rs_render_match(int w, int h, uint64_t hash) {
  RENDER_FN(f, rs_tex_rule *(*)(int, int, uint64_t), "rs_render_match");
  rs_tex_who(w, h, hash, __builtin_return_address(0));
  return f ? f(w, h, hash) : NULL;
}

int rs_render_replace(rs_tex_rule *rule, int w, int h, const void *rgba) {
  RENDER_FN(f, int (*)(rs_tex_rule *, int, int, const void *), "rs_render_replace");
  return f ? f(rule, w, h, rgba) : -1;
}

int rs_render_hide(rs_tex_rule *rule, int on) {
  RENDER_FN(f, int (*)(rs_tex_rule *, int), "rs_render_hide");
  return f ? f(rule, on) : -1;
}

uint64_t rs_render_hash(const void *data, size_t bytes) {
  RENDER_FN(f, uint64_t (*)(const void *, size_t), "rs_render_hash");
  return f ? f(data, bytes) : 0;
}

// (version 2: drawing on the highway)
int rs_scene_on_draw(rs_scene_fn fn, void *user) {
  RENDER_FN(f, int (*)(rs_scene_fn, void *), "rs_scene_on_draw");
  return f ? f(fn, user) : -1;
}

int rs_scene_quad(rs_scene_frame *frame, rs_scene_image *image, const float corners[4][3], const float uv[4][2],
                  const uint32_t rgba[4], uint32_t flags) {
  RENDER_FN(f, int (*)(rs_scene_frame *, rs_scene_image *, const float[4][3], const float[4][2], const uint32_t[4], uint32_t),
            "rs_scene_quad");
  return f ? f(frame, image, corners, uv, rgba, flags) : -1;
}

int rs_scene_line(rs_scene_frame *frame, const float from[3], const float to[3], float width, uint32_t rgba, uint32_t flags) {
  RENDER_FN(f, int (*)(rs_scene_frame *, const float[3], const float[3], float, uint32_t, uint32_t), "rs_scene_line");
  return f ? f(frame, from, to, width, rgba, flags) : -1;
}

rs_scene_image *rs_scene_image_create(rs_scene_frame *frame, int w, int h) {
  RENDER_FN(f, rs_scene_image *(*)(rs_scene_frame *, int, int), "rs_scene_image_create");
  return f ? f(frame, w, h) : NULL;
}

int rs_scene_image_update(rs_scene_frame *frame, rs_scene_image *image, const void *rgba, int stride) {
  RENDER_FN(f, int (*)(rs_scene_frame *, rs_scene_image *, const void *, int), "rs_scene_image_update");
  return f ? f(frame, image, rgba, stride) : -1;
}

void rs_scene_image_destroy(rs_scene_frame *frame, rs_scene_image *image) {
  RENDER_FN(f, void (*)(rs_scene_frame *, rs_scene_image *), "rs_scene_image_destroy");
  if (f) f(frame, image);
}

void rs_scene_image_size(const rs_scene_image *image, int *w, int *h) {
  RENDER_FN(f, void (*)(const rs_scene_image *, int *, int *), "rs_scene_image_size");
  if (f) f(image, w, h);
}

void rsl_imports_begin(int count_calls) {
#if defined(__x86_64__)
  g_count = count_calls;
#else
  if (count_calls) fprintf(stderr, "[rs-rearmed] --count: this build does not count calls (x86-64's alone does)\n");
  count_calls = 0;
#endif
  g_traps = mmap(NULL, (size_t)MAX_IMPORTS * TRAP_STRIDE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (g_traps == MAP_FAILED) {
    perror("[rs-rearmed] mmap");
    exit(1);
  }
  if (count_calls) {
    g_stubs = mmap(NULL, MAX_IMPORTS * STUB, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    g_counts = calloc(MAX_IMPORTS, sizeof *g_counts);
    if (g_stubs == MAP_FAILED || !g_counts) {
      perror("[rs-rearmed] mmap");
      exit(1);
    }
  }
  for (size_t i = 0; i < sizeof k_libs / sizeof *k_libs; i++)
    if (!dlopen(k_libs[i], RTLD_NOW | RTLD_GLOBAL)) fprintf(stderr, "[rs-rearmed] %s\n", dlerror());
  dw_init();
}

void rsl_imports_end(void) {
  if (g_stubs) mprotect(g_stubs, MAX_IMPORTS * STUB, PROT_READ | PROT_EXEC);
}

// `OpenGL` of .../OpenGL.framework/Versions/A/OpenGL, `libSystem` of /usr/lib/libSystem.B.dylib: the table's names.
const char *rsl_library_name(const char *path) {
  const char *base = strrchr(path, '/');
  char *name = strdup(base ? base + 1 : path);
  size_t n = strlen(name);
  if (n > 6 && !strcmp(name + n - 6, ".dylib")) {
    name[n - 6] = 0;
    char *dot = strrchr(name, '.');  // libstdc++.6, libSystem.B, libobjc.A
    if (dot && dot != name && dot[1] && (!dot[2] || strspn(dot + 1, "0123456789") == strlen(dot + 1))) *dot = 0;
  }
  return name;
}

static const struct rsl_row *row_of(const char *library, const char *symbol) {
  size_t lo = 0, hi = RSL_NROWS;
  while (lo < hi) {
    size_t mid = (lo + hi) / 2;
    int c = strcmp(rsl_rows[mid].symbol, symbol);
    if (!c) c = strcmp(rsl_rows[mid].library, library);
    if (!c) return &rsl_rows[mid];
    if (c < 0) lo = mid + 1;
    else hi = mid;
  }
  return NULL;
}

#if defined(__x86_64__)
// lock inc [the import's counter]; jmp the answer. r11 is no argument's register and no callee's to keep.
static uint64_t counting_stub(const rsl_import *im) {
  size_t i = (size_t)(im - g_imports);
  uint8_t *s = g_stubs + i * STUB;
  uint64_t counter = (uint64_t)&g_counts[i];
  s[0] = 0x49, s[1] = 0xbb;  // movabs r11, &counter
  memcpy(s + 2, &counter, 8);
  s[10] = 0xf0, s[11] = 0x49, s[12] = 0xff, s[13] = 0x03;  // lock inc qword [r11]
  s[14] = 0x49, s[15] = 0xbb;  // movabs r11, the answer
  memcpy(s + 16, &im->at, 8);
  s[24] = 0x41, s[25] = 0xff, s[26] = 0xe3;  // jmp r11
  return (uint64_t)s;
}
#endif

rsl_import *rsl_answer(int who, const char *library, const char *symbol, int lazy) {
  rsl_import *im = NULL;
  for (int i = 0; i < g_nimports && !im; i++)
    if (!strcmp(g_imports[i].symbol, symbol) && !strcmp(g_imports[i].library, library)) im = &g_imports[i];
  if (!im) {
    if (g_nimports == MAX_IMPORTS) {
      fprintf(stderr, "[rs-rearmed] more than %d imports\n", MAX_IMPORTS);
      exit(1);
    }
    im = &g_imports[g_nimports];
    const struct rsl_row *row = row_of(library, symbol);
    im->library = row ? row->library : strdup(library);
    im->symbol = row ? row->symbol : strdup(symbol);
    im->cls = row ? rsl_classes[row->cls] : "?";
    // Mach-O writes a C name with an underscore in front; the host's has none.
    void *p = dw_function(symbol);
    if (!p) p = dw_data(symbol);
    if (p) {
      im->how = RSL_LAYER;
    } else if (row && row->cls == RSL_CLASS_SAME && (p = dlsym(RTLD_DEFAULT, symbol + (symbol[0] == '_')))) {
      im->how = RSL_HOST;
    } else if (row && row->cls == RSL_CLASS_SHIM && (p = shim_symbol(library, symbol))) {
      im->how = RSL_SHIM;
    } else if (row && row->cls == RSL_CLASS_GAME && rsl_bink_native() && (p = shim_symbol(library, symbol))) {
      im->how = RSL_SHIM;
    } else if (row && row->cls == RSL_CLASS_GAME && (p = rsl_bink_symbol(symbol))) {
      im->how = RSL_GAME;
    } else if (row && row->cls == RSL_CLASS_GAME) {
      im->how = RSL_LAYER;
      p = (void *)no_video;
    } else {
      im->how = RSL_NONE;
      p = g_traps + (size_t)g_nimports * TRAP_STRIDE;
    }
    im->at = (uint64_t)p;
    g_nimports++;
  }
  im->who |= who;
  if (lazy && !(im->called & who)) {
#if defined(__x86_64__)
    if (!im->called && g_count && im->how != RSL_NONE) im->stub = counting_stub(im);
#endif
    im->called |= who;
  }
  return im;
}

const rsl_import *rsl_import_at(uint64_t addr) {
  uint64_t base = (uint64_t)g_traps;
  if (!g_traps || addr < base || addr >= base + (uint64_t)MAX_IMPORTS * TRAP_STRIDE) return NULL;
  uint64_t i = (addr - base) / TRAP_STRIDE;
  return i < (uint64_t)g_nimports ? &g_imports[i] : NULL;
}

int rsl_survey_note(const rsl_import *im) { return __atomic_fetch_add(&g_surveyed[im - g_imports], 1, __ATOMIC_RELAXED) == 0; }

void rsl_report_survey(FILE *out) {
  int n = 0;
  for (int i = 0; i < g_nimports; i++) n += g_surveyed[i] != 0;
  fprintf(out, "survey: %d functions with no answer were called\n", n);
  for (int c = 0; c <= RSL_NCLASSES; c++)
    for (int i = 0; i < g_nimports; i++) {
      if (!g_surveyed[i]) continue;
      int k = 0;
      while (k < RSL_NCLASSES && strcmp(rsl_classes[k], g_imports[i].cls)) k++;
      if (k == c) fprintf(out, "%9u  %-8s %-14s %s\n", g_surveyed[i], g_imports[i].cls, g_imports[i].library, g_imports[i].symbol);
    }
}

const rsl_import *rsl_imports(int *n) {
  *n = g_nimports;
  return g_imports;
}

uint64_t rsl_import_calls(const rsl_import *im) { return g_counts ? g_counts[im - g_imports] : 0; }

// The image's imports, and then RAD's library's (those of them the image has too are counted in both).
void rsl_report_binding(FILE *out) {
  for (int who = RSL_BY_GAME; who <= RSL_BY_BINK; who <<= 1) {
    int n = 0, called = 0, shared = 0, how[RSL_NONE + 1] = {0}, by_class[RSL_NCLASSES + 1] = {0};
    for (int i = 0; i < g_nimports; i++) {
      const rsl_import *im = &g_imports[i];
      if (!(im->who & who)) continue;
      n++;
      called += (im->called & who) != 0;
      shared += im->who != who;
      how[im->how]++;
      if (im->how != RSL_NONE) continue;
      int c = 0;
      while (c < RSL_NCLASSES && strcmp(rsl_classes[c], im->cls)) c++;
      by_class[c]++;
    }
    if (who == RSL_BY_GAME)
      fprintf(out, "imports: %d (%d called): %d the host's own, %d the Darwin layer's, %d the project's libraries', %d the "
                   "game's Bink library's, %d with no answer yet\n",
              n, called, how[RSL_HOST], how[RSL_LAYER], how[RSL_SHIM], how[RSL_GAME], how[RSL_NONE]);
    else if (n)
      fprintf(out, "the Bink library's imports: %d (%d called), %d of them the image's too: %d the host's own, %d the "
                   "Darwin layer's, %d with no answer yet\n",
              n, called, shared, how[RSL_HOST], how[RSL_LAYER], how[RSL_NONE]);
    if (!how[RSL_NONE]) continue;
    fprintf(out, "  no answer yet, by class:");
    for (int c = 0; c <= RSL_NCLASSES; c++)
      if (by_class[c]) fprintf(out, " %s %d", c < RSL_NCLASSES ? rsl_classes[c] : "not in the table", by_class[c]);
    fprintf(out, "\n");
  }
}

static int by_calls(const void *a, const void *b) {
  uint64_t x = rsl_import_calls(*(const rsl_import *const *)a), y = rsl_import_calls(*(const rsl_import *const *)b);
  if (x != y) return x < y ? 1 : -1;
  return strcmp((*(const rsl_import *const *)a)->symbol, (*(const rsl_import *const *)b)->symbol);
}

void rsl_report_calls(FILE *out) {
  if (!g_counts) return;
  const rsl_import *list[MAX_IMPORTS];
  int n = 0;
  for (int i = 0; i < g_nimports; i++)
    if (g_counts[i]) list[n++] = &g_imports[i];
  qsort(list, (size_t)n, sizeof *list, by_calls);
  fprintf(out, "imports called: %d\n", n);
  for (int i = 0; i < n; i++)
    fprintf(out, "%11llu  %-10s %-36s %-8s %s\n", (unsigned long long)rsl_import_calls(list[i]), list[i]->library,
            list[i]->symbol, list[i]->cls,
            list[i]->how == RSL_LAYER  ? "the layer's"
            : list[i]->how == RSL_SHIM ? "the project's library"
            : list[i]->how == RSL_GAME ? "the game's Bink library"
                                       : "the host's own");
}
