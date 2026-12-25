// A recording of the OpenGL calls of a game's run (RS_GL_RECORD, linux/gl/glrec.c, in the Android port's branch) drawn
// again. The same calls each time, so two renderers' pictures can be compared pixel by pixel and the frames' times one with
// the other. By libRSOpenGL.so: with whatever renderer RS_GL_BACKEND names, OpenGL or Vulkan. Or by libRSSystemGL.so: the
// driver it is on, with no renderer of ours between.
//
//   glreplay LIBRARY FILE [--out PREFIX] [--pics N,N,..] [--every N] [--from A --to B] [--window WxH] [--stop N]
//            [--draw-from N] [--win N] [--finish] [--times FILE] [--memory] [--fps N]
//
// --pics, --every: those frames as PREFIX.NNNNNN.ppm. --from, --to: the frames timed (CPU for the calls, and with
// --finish the whole frame with the GPU's part). --times: every frame's times, in ms: its number, the CPU for the calls, the
// whole frame, its draws, the writing into memory (left out of the CPU's), the CPU over all threads. --draw-from: the frames
// before it draw nothing (what a frame keeps from one before is then missing, in every renderer alike). --win, with --every:
// only the last N frames before each picture draw, for a look into a whole recording on a slow driver. --memory: each
// buffer's contents in this program's memory first, as Learn & Play has them (below), for times. --fps: no more frames a
// second than that, so that what a renderer does on threads of its own has the time it has in play.
#include <EGL/egl.h>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>

#define GLREC_IDS
#include "glrec_replay.inc"
#undef GLREC_IDS

static const uint8_t *cur, *end;
// FILE "-": the standard input, through a window that always has the largest call in it
#define STREAM (256u << 20)
static uint8_t *stream;
static int stream_ended;
static double stream_ms;
static double now_ms(void);
static void refill(void) {
  if (!stream || stream_ended || (size_t)(end - cur) > STREAM / 2) return;
  double t = now_ms();
  size_t n = (size_t)(end - cur);
  memmove(stream, cur, n);
  while (n < STREAM) {
    ssize_t k = read(0, stream + n, STREAM - n);
    if (k <= 0) {
      stream_ended = 1;
      break;
    }
    n += (size_t)k;
  }
  cur = stream, end = stream + n;
  stream_ms += now_ms() - t;
}
static uint32_t get_u32(void) { uint32_t v; memcpy(&v, cur, 4); cur += 4; return v; }
static uint64_t get_u64(void) { uint64_t v; memcpy(&v, cur, 8); cur += 8; return v; }
static float get_f32(void) { float v; memcpy(&v, cur, 4); cur += 4; return v; }
static double get_f64(void) { double v; memcpy(&v, cur, 8); cur += 8; return v; }
static const void *get_blob(uint32_t *n) {
  uint32_t k = get_u32();
  if (n) *n = k == 0xffffffffu ? 0 : k;
  if (k == 0xffffffffu) return NULL;
  const void *p = cur;
  cur += (k + 3u) & ~3u;
  return p;
}
static const void *get_ptr(void) { return get_u32() ? get_blob(NULL) : (const void *)(uintptr_t)get_u64(); }
static void *scratch(size_t n) {
  static void *p;
  static size_t have;
  if (n > have) p = realloc(p, have = n);
  return p;
}

static void *(*find)(const char *);

// --draw-from N: frames before N upload, link and set, but draw nothing, for a frame far into a recording on a slow driver.
// --win N: so do all but the last N before each picture of --every
static long draw_from, win, every;
static int skipping;
static int skips(long frame) { return frame < draw_from || (win && every && (every - frame % every) % every > win); }
static __typeof__(glClear) *r_clear;
static __typeof__(glDrawArrays) *r_arrays;
static __typeof__(glDrawElements) *r_elements;
static __typeof__(glDrawElementsInstanced) *r_elements_n;
static void s_clear(GLbitfield m) { if (!skipping) r_clear(m); }
static void s_arrays(GLenum m, GLint f, GLsizei n) { if (!skipping) r_arrays(m, f, n); }
static void s_elements(GLenum m, GLsizei n, GLenum t, const void *i) { if (!skipping) r_elements(m, n, t, i); }
static void s_elements_n(GLenum m, GLsizei n, GLenum t, const void *i, GLsizei k) { if (!skipping) r_elements_n(m, n, t, i, k); }

// --memory: a recording's data comes from a file. The game's comes from its own memory: Learn & Play's Direct3D layer has a copy
// of every buffer there, which the game writes into, and the renderer is given a part of it, or reads it where it is
// (rs_gfx_buffer_memory). So the data is written into such a copy first, and that is what the calls get. The writing is the
// game's part and no renderer's: the frames' CPU times leave it out, as they do a mapped buffer's
static int in_memory;
static double writing;  // ms, in this frame
static struct { uint8_t *p; size_t n; int told; } *kept;
static uint32_t nkept, bound_array, bound_element[1024], bound_vao;
static int (*tell)(unsigned, const void *, size_t);
static __typeof__(glBindBuffer) *r_bind;
static __typeof__(glBindVertexArray) *r_vao;
static __typeof__(glBufferData) *r_data;
static __typeof__(glBufferSubData) *r_subdata;
static void write_there(void *to, const void *from, size_t n) {
  double t = now_ms();
  memcpy(to, from, n);
  writing += now_ms() - t;
}
static uint32_t kept_of(GLenum target) {  // the number of the buffer bound there, with a place in KEPT; 0 none
  uint32_t b = target == GL_ARRAY_BUFFER ? bound_array : target == GL_ELEMENT_ARRAY_BUFFER ? bound_element[bound_vao & 1023] : 0;
  if (b >= nkept) {
    kept = realloc(kept, (b + 256) * sizeof *kept);
    memset(kept + nkept, 0, (b + 256 - nkept) * sizeof *kept);
    nkept = b + 256;
  }
  return b;
}
static void m_bind(GLenum target, GLuint b) {
  if (target == GL_ARRAY_BUFFER) bound_array = b;
  if (target == GL_ELEMENT_ARRAY_BUFFER) bound_element[bound_vao & 1023] = b;
  r_bind(target, b);
}
static void m_vao(GLuint v) { r_vao(bound_vao = v); }
static void m_data(GLenum target, GLsizeiptr n, const void *data, GLenum usage) {
  uint32_t b = kept_of(target);
  if (!b || n <= 0) { r_data(target, n, data, usage); return; }
  uint8_t *was = NULL;
  if (kept[b].n != (size_t)n) was = kept[b].p, kept[b].p = calloc(1, (size_t)n), kept[b].n = (size_t)n, kept[b].told = 0;
  if (data) write_there(kept[b].p, data, (size_t)n);
  r_data(target, n, tell || !data ? NULL : kept[b].p, usage);
  if (tell && !kept[b].told) kept[b].told = tell(b, kept[b].p, (size_t)n);
  else if (tell && data) r_subdata(target, 0, n, kept[b].p);
  free(was);
}
static void m_subdata(GLenum target, GLintptr at, GLsizeiptr n, const void *data) {
  uint32_t b = kept_of(target);
  if (!b || !data || at < 0 || (size_t)(at + n) > kept[b].n) { r_subdata(target, at, n, data); return; }
  write_there(kept[b].p + at, data, (size_t)n);
  r_subdata(target, at, n, kept[b].p + at);
}

static void *driver(const char *name) {
  void *f = find(name);
  if (in_memory) {
    if (!strcmp(name, "glBindBuffer")) return r_bind = (__typeof__(r_bind))f, (void *)m_bind;
    if (!strcmp(name, "glBindVertexArray")) return r_vao = (__typeof__(r_vao))f, (void *)m_vao;
    if (!strcmp(name, "glBufferData") || !strcmp(name, "glBufferSubData")) {
      r_data = (__typeof__(r_data))find("glBufferData"), r_subdata = (__typeof__(r_subdata))find("glBufferSubData");
      return !strcmp(name, "glBufferData") ? (void *)m_data : (void *)m_subdata;
    }
  }
  if (!draw_from && !win) return f;
  if (!strcmp(name, "glClear")) return r_clear = (__typeof__(r_clear))f, (void *)s_clear;
  if (!strcmp(name, "glDrawArrays")) return r_arrays = (__typeof__(r_arrays))f, (void *)s_arrays;
  if (!strcmp(name, "glDrawElements")) return r_elements = (__typeof__(r_elements))f, (void *)s_elements;
  if (!strcmp(name, "glDrawElementsInstanced")) return r_elements_n = (__typeof__(r_elements_n))f, (void *)s_elements_n;
  return f;
}

// --- through libRSOpenGL.so ---
// What was recorded is what the driver was asked for, below that library, and a few of those calls it doesn't have by the
// same name, or at all.
static void *renderer, *context;
static void (*show_frame)(void *);
static void nothing(void) {}
static void blend_equations(GLenum rgb, GLenum a) {
  if (rgb != a) fprintf(stderr, "glreplay: two blend equations: the first is taken for both\n");
  ((__typeof__(glBlendEquation) *)driver("glBlendEquation"))(rgb);
}
static void unknown_call(void) { fprintf(stderr, "glreplay: a call libRSOpenGL hasn't got\n"), exit(1); }
static void *find_in_renderer(const char *name) {
  static const struct { const char *name, *ours; void *fn; } k[] = {
      {"glVertexAttribDivisor", "glVertexAttribDivisorARB", NULL}, {"glDrawArraysInstanced", "glDrawArraysInstancedARB", NULL},
      {"glDrawBuffer", NULL, (void *)nothing},      // (colour attachment 0, always)
      {"glTextureBarrier", NULL, (void *)nothing},  // (the renderer sees by itself that a draw samples its target)
      {"glBlendEquationSeparate", NULL, (void *)blend_equations}};
  for (size_t i = 0; i < sizeof k / sizeof *k; i++)
    if (!strcmp(k[i].name, name)) return k[i].fn ? k[i].fn : dlsym(renderer, k[i].ours);
  void *f = dlsym(renderer, name);
  return f ? f : (void *)unknown_call;
}

enum { M_TEX, M_BUF, M_FBO, M_RBO, M_VAO, M_PRG, M_SHD, M_N };
typedef struct { uint32_t *p, n; } map;
static map maps[M_N];  // (fbo and vao names are per context; the games have one)
static uint32_t mapped(int m, uint32_t id) { return id < maps[m].n ? maps[m].p[id] : 0; }
static void map_set(int m, uint32_t id, uint32_t to) {
  map *t = &maps[m];
  if (id >= t->n) {
    uint32_t n = id + 1024;
    t->p = realloc(t->p, n * 4);
    memset(t->p + t->n, 0, (n - t->n) * 4);
    t->n = n;
  }
  t->p[id] = to;
}
static uint32_t current_program, window_fbo;
static struct { uint32_t prog; int32_t *loc; int n; } *locs;
static uint32_t nlocs;
static void location_set(uint32_t prog, int32_t was, int32_t now) {
  if (was < 0) return;
  if (prog >= nlocs) {
    locs = realloc(locs, (prog + 256) * sizeof *locs);
    memset(locs + nlocs, 0, (prog + 256 - nlocs) * sizeof *locs);
    nlocs = prog + 256;
  }
  if (was >= locs[prog].n) {
    int n = was + 64;
    locs[prog].loc = realloc(locs[prog].loc, (size_t)n * 4);
    for (int i = locs[prog].n; i < n; i++) locs[prog].loc[i] = -1;
    locs[prog].n = n;
  }
  locs[prog].loc[was] = now;
}
static int32_t location_of(int32_t was) {
  return was >= 0 && current_program < nlocs && was < locs[current_program].n ? locs[current_program].loc[was] : -1;
}
static int bad_shaders, bad_programs;
static long draws, frame_draws;
static void drawn(void) { frame_draws++, draws++; }
static void linked(uint32_t p) {
  __typeof__(glGetProgramiv) *get = (__typeof__(get))driver("glGetProgramiv");
  GLint ok = 0;
  get(p, GL_LINK_STATUS, &ok);
  if (!ok) bad_programs++;
}
static void compiled(uint32_t s) {
  __typeof__(glGetShaderiv) *get = (__typeof__(get))driver("glGetShaderiv");
  GLint ok = 0;
  get(s, GL_COMPILE_STATUS, &ok);
  if (!ok) bad_shaders++;
}

static double now_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
static double cpu_ms(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
static double all_cpu_ms(void) {  // of every thread: an OpenGL driver has some of its own
  struct timespec t;
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
  return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
// What the graphics chip has worked for this process so far, by the kernel's own count (/proc/self/fdinfo, "drm-engine-gfx:
// 123 ns"): its own work alone, whatever else the chip draws in between. -1: this driver doesn't count
static double gpu_ms(void) {
  double sum = -1;
  char seen[64][32], path[300], line[256];
  int nseen = 0;
  DIR *d = opendir("/proc/self/fdinfo");
  for (struct dirent *e; d && (e = readdir(d));) {
    snprintf(path, sizeof path, "/proc/self/fdinfo/%s", e->d_name);
    FILE *f = fopen(path, "r");
    int fresh = 0;
    while (f && fgets(line, sizeof line, f)) {
      char id[32];
      unsigned long long ns;
      if (sscanf(line, "drm-client-id: %31s", id) == 1) {  // (one client may have several files)
        fresh = nseen < 64;
        for (int i = 0; i < nseen; i++) fresh &= strcmp(seen[i], id) != 0;
        if (fresh) strcpy(seen[nseen++], id);
      } else if (fresh && !strncmp(line, "drm-engine-", 11) && strncmp(line, "drm-engine-capacity", 19) &&
                 sscanf(strchr(line, ':') ? strchr(line, ':') : "", ": %llu ns", &ns) == 1) {
        sum = (sum < 0 ? 0 : sum) + (double)ns / 1e6;
      }
    }
    if (f) fclose(f);
  }
  if (d) closedir(d);
  return sum;
}
static int by_value(const void *a, const void *b) { double d = *(const double *)a - *(const double *)b; return d < 0 ? -1 : d > 0; }
static void say(const char *what, double *v, int n) {
  if (!n) return;
  double s = 0;
  for (int i = 0; i < n; i++) s += v[i];
  qsort(v, (size_t)n, sizeof *v, by_value);
  printf("%s: %d frames, mean %.3f ms, median %.3f, 95%% %.3f, 99%% %.3f, most %.3f\n", what, n, s / n, v[n / 2], v[n * 95 / 100], v[n * 99 / 100], v[n - 1]);
}

static int ww = 1280, wh = 720;
static void window(void) {
  GLuint c, d;
  __typeof__(glGenFramebuffers) *gf = (__typeof__(gf))driver("glGenFramebuffers");
  __typeof__(glGenTextures) *gt = (__typeof__(gt))driver("glGenTextures");
  __typeof__(glBindTexture) *bt = (__typeof__(bt))driver("glBindTexture");
  __typeof__(glTexImage2D) *ti = (__typeof__(ti))driver("glTexImage2D");
  __typeof__(glGenRenderbuffers) *gr = (__typeof__(gr))driver("glGenRenderbuffers");
  __typeof__(glBindRenderbuffer) *br = (__typeof__(br))driver("glBindRenderbuffer");
  __typeof__(glRenderbufferStorage) *rs = (__typeof__(rs))driver("glRenderbufferStorage");
  __typeof__(glBindFramebuffer) *bf = (__typeof__(bf))driver("glBindFramebuffer");
  __typeof__(glFramebufferTexture2D) *ft = (__typeof__(ft))driver("glFramebufferTexture2D");
  __typeof__(glFramebufferRenderbuffer) *fr = (__typeof__(fr))driver("glFramebufferRenderbuffer");
  __typeof__(glClear) *cl = (__typeof__(cl))driver("glClear");
  gf(1, &window_fbo), gt(1, &c), gr(1, &d);
  bt(GL_TEXTURE_2D, c), ti(GL_TEXTURE_2D, 0, GL_RGBA8, ww, wh, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL), bt(GL_TEXTURE_2D, 0);
  br(GL_RENDERBUFFER, d), rs(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, ww, wh), br(GL_RENDERBUFFER, 0);
  bf(GL_FRAMEBUFFER, window_fbo);
  ft(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c, 0);
  fr(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, d);
  cl(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}
static void picture(const char *prefix, long frame) {
  __typeof__(glReadPixels) *rp = (__typeof__(rp))driver("glReadPixels");
  __typeof__(glBindFramebuffer) *bf = (__typeof__(bf))driver("glBindFramebuffer");
  __typeof__(glGetIntegerv) *gi = (__typeof__(gi))driver("glGetIntegerv");
  GLint was = 0;
  gi(GL_READ_FRAMEBUFFER_BINDING, &was);
  bf(GL_READ_FRAMEBUFFER, window_fbo);
  uint8_t *p = malloc((size_t)ww * (size_t)wh * 4);
  rp(0, 0, ww, wh, GL_RGBA, GL_UNSIGNED_BYTE, p);
  bf(GL_READ_FRAMEBUFFER, (GLuint)was);
  char path[4096];
  snprintf(path, sizeof path, "%s.%06ld.ppm", prefix, frame);
  FILE *f = fopen(path, "wb");
  if (f) {
    fprintf(f, "P6\n%d %d\n255\n", ww, wh);
    for (int y = wh - 1; y >= 0; y--)
      for (int x = 0; x < ww; x++) fwrite(p + ((size_t)y * (size_t)ww + (size_t)x) * 4, 1, 3, f);
    fclose(f);
  }
  free(p);
}

// --targets N: in frame N, what each run of draws left in the framebuffer it drew into (as wide as the viewport)
static void target(const char *prefix, int n, long drawn_so_far) {
  __typeof__(glReadPixels) *rp = (__typeof__(rp))driver("glReadPixels");
  __typeof__(glGetIntegerv) *gi = (__typeof__(gi))driver("glGetIntegerv");
  __typeof__(glBindFramebuffer) *bf = (__typeof__(bf))driver("glBindFramebuffer");
  __typeof__(glGetError) *ge = (__typeof__(ge))driver("glGetError");
  GLint v[4], d = 0, r = 0;
  gi(GL_VIEWPORT, v), gi(GL_DRAW_FRAMEBUFFER_BINDING, &d), gi(GL_READ_FRAMEBUFFER_BINDING, &r);
  bf(GL_READ_FRAMEBUFFER, (GLuint)d);
  int w = v[0] + v[2], h = v[1] + v[3];
  float *p = calloc((size_t)w * (size_t)h, 16);
  rp(0, 0, w, h, GL_RGBA, GL_FLOAT, p);  // (a target of bytes: not to be read as floats in OpenGL ES)
  int floats = ge() == 0;
  uint8_t *b = (uint8_t *)p;
  if (!floats) rp(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p), ge();
  bf(GL_READ_FRAMEBUFFER, (GLuint)r);
  char path[4096];
  snprintf(path, sizeof path, "%s.t%03d.d%04ld.%d.ppm", prefix, n, drawn_so_far, d);
  FILE *f = fopen(path, "wb");
  if (f) {
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; y--)
      for (int x = 0; x < w; x++)
        for (int c = 0; c < 3; c++) {
          size_t i = ((size_t)y * (size_t)w + (size_t)x) * 4 + (size_t)c;
          float g = floats ? p[i] : (float)b[i] / 255;
          fputc(g != g ? 200 : g < 0 ? 0 : g > 1 ? 255 : (int)(g * 255 + 0.5f), f);
        }
    fclose(f);
  }
  free(p);
}

// REPLAY_CONTROL=FIFO: a profiler that waits there (perf record -D -1 --control fifo:FIFO) sees the timed frames alone
static void profile(const char *what) {
  const char *f = getenv("REPLAY_CONTROL");
  int fd = f ? open(f, O_WRONLY | O_CLOEXEC) : -1;
  if (fd < 0) return;
  if (write(fd, what, strlen(what)) < 0) perror(f);
  close(fd);
}

int main(int argc, char **argv) {
  long targets = -1, target_draws = 0;
  int ntargets = 0;
  const char *out = "frame", *times = NULL;
  long pics[256], npics = 0, from = -1, to = -1, stop = -1;
  int finish = 0;
  double fps = 0, due = 0;
  for (int i = 3; i < argc; i++) {
    const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
    if (!strcmp(a, "--out")) out = v, i++;
    else if (!strcmp(a, "--every")) every = atol(v), i++;
    else if (!strcmp(a, "--from")) from = atol(v), i++;
    else if (!strcmp(a, "--to")) to = atol(v), i++;
    else if (!strcmp(a, "--stop")) stop = atol(v), i++;
    else if (!strcmp(a, "--draw-from")) draw_from = atol(v), i++;
    else if (!strcmp(a, "--win")) win = atol(v), i++;
    else if (!strcmp(a, "--targets")) targets = atol(v), i++;
    else if (!strcmp(a, "--times")) times = v, i++;
    else if (!strcmp(a, "--fps")) fps = atof(v), i++;
    else if (!strcmp(a, "--window")) sscanf(v, "%dx%d", &ww, &wh), i++;
    else if (!strcmp(a, "--finish")) finish = 1;
    else if (!strcmp(a, "--memory")) in_memory = 1;
    else if (!strcmp(a, "--pics")) {
      for (char *s = strtok(argv[++i], ","); s && npics < 256; s = strtok(NULL, ",")) pics[npics++] = atol(s);
    }
  }
  void *lib = dlopen(argv[1], RTLD_NOW);
  if (!lib) return fprintf(stderr, "%s\n", dlerror()), 2;
  find = (void *(*)(const char *))dlsym(lib, "rs_system_gl_find");
  int (*choose)(const int *, void **, int *) = (int (*)(const int *, void **, int *))dlsym(lib, "CGLChoosePixelFormat");
  int (*create)(void *, void *, void **) = (int (*)(void *, void *, void **))dlsym(lib, "CGLCreateContext");
  int (*setcur)(void *) = (int (*)(void *))dlsym(lib, "CGLSetCurrentContext");
  struct stat st = {0};
  if (!strcmp(argv[2], "-")) {
    cur = end = stream = malloc(STREAM);
    refill();
  } else {
    int fd = open(argv[2], O_RDONLY);
    if (fd < 0 || fstat(fd, &st)) return perror(argv[2]), 2;
    cur = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    end = cur + st.st_size;
  }
  void *pf, *ctx;
  int n, none = 0;
  if (!find && !dlsym(lib, "rs_gfx_create_offscreen")) {  // (libRSSystemGL without that look-up: EGL's own)
    void *egl = dlopen("libEGL.so.1", RTLD_NOW);
    find = egl ? (void *(*)(const char *))dlsym(egl, "eglGetProcAddress") : NULL;
  }
  if (!find) {
    renderer = lib;
    find = find_in_renderer;
    void *(*offscreen)(int, int) = (void *(*)(int, int))dlsym(lib, "rs_gfx_create_offscreen");
    void (*current)(void *) = (void (*)(void *))dlsym(lib, "rs_gfx_make_current");
    show_frame = (void (*)(void *))dlsym(lib, "rs_gfx_present");
    // (of the window's size: multisampling, RS_METAL_MSAA, is for targets as large as that)
    if (!offscreen || !current || !show_frame || !(context = offscreen(ww, wh))) return fprintf(stderr, "no context\n"), 2;
    current(context);
    int (*backend)(void) = (int (*)(void))dlsym(lib, "rs_gfx_backend");  // (OpenGL, 0, takes no memory)
    if (in_memory && backend && backend()) tell = (int (*)(unsigned, const void *, size_t))dlsym(lib, "rs_gfx_buffer_memory");
  } else if (choose(&none, &pf, &n) || create(pf, NULL, &ctx) || setcur(ctx)) {
    return fprintf(stderr, "no context\n"), 2;
  }
  window();
  skipping = skips(0);
  // (desktop OpenGL filters a cube map within a face; OpenGL ES 3 always across its edges, as REPLAY_SEAMLESS=1 has it)
  if (getenv("REPLAY_SEAMLESS")) ((__typeof__(glEnable) *)driver("glEnable"))(GL_TEXTURE_CUBE_MAP_SEAMLESS);
  void (*do_finish)(void) = (void (*)(void))driver("glFinish");
  void (*do_flush)(void) = (void (*)(void))driver("glFlush");
  GLenum (*error)(void) = (GLenum(*)(void))driver("glGetError");
  int check = getenv("REPLAY_CHECK") != NULL;
  static double *cpu, *all, *whole;
  cpu = calloc(1 << 20, 8), all = calloc(1 << 20, 8), whole = calloc(1 << 20, 8);
  int timed = 0, errors = 0;
  double gpu_from = -1, gpu_to = -1;
  long frame = 0, tdraws = 0;
  FILE *tf = times ? fopen(times, "w") : NULL;
  double t0 = now_ms(), c0 = cpu_ms(), p0 = all_cpu_ms(), start = t0;
  static unsigned long op_n[256];
  static uint32_t last_draw[6];
  static unsigned long long op_bytes[256];
  while (cur < end) {
    if (stream && !stream_ended && (size_t)(end - cur) < STREAM / 4) {  // (in a frame: its time goes on from there)
      double a = now_ms(), b = cpu_ms();
      refill();
      t0 += now_ms() - a, c0 += cpu_ms() - b;
    }
    const uint8_t *at = cur;
    uint32_t op = get_u32();
    static int each = -1;  // REPLAY_EACH=A-B: after each of those draws, not each target alone; and what each draws with
    static long each_a, each_b;
    if (each < 0) each = getenv("REPLAY_EACH") && sscanf(getenv("REPLAY_EACH"), "%ld-%ld", &each_a, &each_b) == 2;
    if (each && frame == targets && frame_draws > target_draws && frame_draws >= each_a && frame_draws <= each_b) {
      if (!renderer) {  // (libRSOpenGL hasn't all the questions)
      __typeof__(glGetIntegerv) *gi = (__typeof__(gi))driver("glGetIntegerv");
      __typeof__(glGetVertexAttribiv) *ga = (__typeof__(ga))driver("glGetVertexAttribiv");
      printf("draw %ld: program %u\n", frame_draws, current_program);
      for (int i = 0; i < 16; i++) {
        GLint on = 0, size = 0, type = 0, norm = 0, stride = 0, div = 0;
        ga((GLuint)i, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &on);
        if (!on) continue;
        ga((GLuint)i, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size), ga((GLuint)i, GL_VERTEX_ATTRIB_ARRAY_TYPE, &type);
        ga((GLuint)i, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &norm), ga((GLuint)i, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
        ga((GLuint)i, GL_VERTEX_ATTRIB_ARRAY_DIVISOR, &div);
        GLint buf = 0, bytes = 0, was = 0;
        ga((GLuint)i, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buf);
        gi(GL_ARRAY_BUFFER_BINDING, &was);
        ((__typeof__(glBindBuffer) *)driver("glBindBuffer"))(GL_ARRAY_BUFFER, (GLuint)buf);
        ((__typeof__(glGetBufferParameteriv) *)driver("glGetBufferParameteriv"))(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bytes);
        ((__typeof__(glBindBuffer) *)driver("glBindBuffer"))(GL_ARRAY_BUFFER, (GLuint)was);
        printf("  attribute %d: %d x 0x%x%s, stride %d, divisor %d, buffer of %d bytes\n", i, size, type, norm ? " normalized" : "", stride, div, bytes);
      }
      if (getenv("REPLAY_SOURCES")) {
        GLuint sh[4];
        GLsizei got = 0;
        ((__typeof__(glGetAttachedShaders) *)driver("glGetAttachedShaders"))(mapped(M_PRG, current_program) ? mapped(M_PRG, current_program) : current_program, 4, &got, sh);
        for (GLsizei i = 0; i < got; i++) {
          char *text = malloc(65536);
          ((__typeof__(glGetShaderSource) *)driver("glGetShaderSource"))(sh[i], 65536, NULL, text);
          printf("--- shader %u\n%s\n", sh[i], text), free(text);
        }
        for (int i = 0; i < 40; i++) {
          char name[40];
          float v[4];
          snprintf(name, sizeof name, "rs_fp_local[%d]", i);
          GLint l = ((__typeof__(glGetUniformLocation) *)driver("glGetUniformLocation"))(current_program, name);
          if (l < 0) continue;
          ((__typeof__(glGetUniformfv) *)driver("glGetUniformfv"))(current_program, l, v);
          printf("  %s = %g %g %g %g\n", name, v[0], v[1], v[2], v[3]);
        }
      }
      for (int u = 0; u < 16; u++) {
        GLint a = 0, t2 = 0, v[6] = {0};
        gi(GL_ACTIVE_TEXTURE, &a);
        ((__typeof__(glActiveTexture) *)driver("glActiveTexture"))((GLenum)(GL_TEXTURE0 + u));
        gi(GL_TEXTURE_BINDING_2D, &t2);
        static const GLenum k[] = {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_WRAP_S, GL_TEXTURE_MAX_LEVEL};
        for (int i = 0; t2 && i < 4; i++) ((__typeof__(glGetTexParameteriv) *)driver("glGetTexParameteriv"))(GL_TEXTURE_2D, k[i], &v[i]);
        if (t2 && getenv("REPLAY_SOURCES"))
          for (int l = 0; l < 12; l++) {
            GLint w = 0, h = 0, f = 0;
            __typeof__(glGetTexLevelParameteriv) *gl = (__typeof__(gl))driver("glGetTexLevelParameteriv");
            gl(GL_TEXTURE_2D, l, GL_TEXTURE_WIDTH, &w), gl(GL_TEXTURE_2D, l, GL_TEXTURE_HEIGHT, &h), gl(GL_TEXTURE_2D, l, GL_TEXTURE_INTERNAL_FORMAT, &f);
            if (w) printf("    level %d: %dx%d 0x%x\n", l, w, h, f);
          }
        if (t2) printf("  unit %d: texture %d, filters 0x%x 0x%x, wrap 0x%x, last level %d\n", u, t2, v[0], v[1], v[2], v[3]);
        ((__typeof__(glActiveTexture) *)driver("glActiveTexture"))((GLenum)a);
      }
      GLint ib = 0, sc = 0, cu = 0;
      ((__typeof__(glGetBufferParameteriv) *)driver("glGetBufferParameteriv"))(GL_ELEMENT_ARRAY_BUFFER, GL_BUFFER_SIZE, &ib);
      gi(GL_SCISSOR_TEST, &sc), gi(GL_CULL_FACE, &cu);
      printf("  mode, count, type, at: 0x%x %u 0x%x %u; indices' buffer of %d bytes; scissor %d, cull %d, error 0x%x\n", last_draw[0], last_draw[1], last_draw[2], last_draw[4], ib, sc, cu, error());
      }
      target(out, ntargets++, target_draws = frame_draws);
    } else if (!each && frame == targets && frame_draws > target_draws && (op == R_glBindFramebuffer || op == R_glFramebufferTexture2D || op == R_FRAME))
      target(out, ntargets++, target_draws = frame_draws);
    switch (op) {
#include "glrec_replay.inc"
      case R_glShaderSource: {
        static __typeof__(glShaderSource) *real;
        if (!real) real = (__typeof__(real))driver("glShaderSource");
        uint32_t s = mapped(M_SHD, get_u32());
        const GLchar *src = get_blob(NULL);
        real(s, 1, &src, NULL);
        break;
      }
      case R_glUnmapBuffer: {
        static __typeof__(glMapBuffer) *mb;
        static __typeof__(glMapBufferRange) *mr;
        static __typeof__(glUnmapBuffer) *um;
        if (!mb) mb = (__typeof__(mb))driver("glMapBuffer"), mr = (__typeof__(mr))driver("glMapBufferRange"), um = (__typeof__(um))driver("glUnmapBuffer");
        uint32_t target = get_u32(), whole = get_u32(), access = get_u32(), len;
        uint64_t offset = get_u64();
        const void *d = get_blob(&len);
        if (renderer && !whole) {  // (libRSOpenGL maps a whole buffer or none)
          ((__typeof__(glBufferSubData) *)driver("glBufferSubData"))(target, (GLintptr)offset, len, d);
          break;
        }
        void *p = whole ? mb(target, access) : mr(target, (GLintptr)offset, len, access);
        if (p) write_there(p, d, len), um(target);
        break;
      }
      case R_CONTEXT: get_u64(); break;
      case R_WINDOW: get_u32(), get_u32(); break;
      case R_FRAME: {
        if (renderer) show_frame(context);
        double c1 = cpu_ms();
        if (finish && frame >= draw_from) do_finish();  // (not for the frames that draw nothing: on a busy card each would wait)
        else if (!renderer) do_flush();
        double t1 = now_ms();
        if (frame >= from && (to < 0 || frame < to) && from >= 0 && timed < 1 << 20) cpu[timed] = c1 - c0 - writing, whole[timed] = all_cpu_ms() - p0 - writing, all[timed++] = t1 - t0, tdraws += frame_draws;
        if (tf) fprintf(tf, "%ld\t%.3f\t%.3f\t%ld\t%.3f\t%.3f\n", frame, c1 - c0 - writing, t1 - t0, frame_draws, writing, all_cpu_ms() - p0 - writing);
        writing = 0;
        int want = every && frame % every == 0;
        for (long k = 0; k < npics; k++) want |= pics[k] == frame;
        if (want) picture(out, frame);
        frame++, frame_draws = 0, skipping = skips(frame);
        if (frame == from) gpu_from = gpu_ms(), profile("enable\n");
        if (frame == to) gpu_to = gpu_ms(), profile("disable\n");
        if (stop >= 0 && frame >= stop) stream_ended = 1, cur = end;
        refill();
        if (fps > 0) {
          double at = now_ms(), rest = (due += 1e3 / fps) - at;
          if (rest > 0) nanosleep(&(struct timespec){(time_t)(rest / 1e3), (long)(rest * 1e6) % 1000000000}, NULL);
          else due = at;  // (late: the next one isn't hurried for it)
        }
        t0 = now_ms(), c0 = cpu_ms(), p0 = all_cpu_ms();
        break;
      }
      default:
        fprintf(stderr, "glreplay: call %u at %ld is not known\n", op, (long)(end - at));
        return 1;
    }
    if (op < 256 && frame >= from && from >= 0 && cur >= at) op_n[op]++, op_bytes[op] += (unsigned long long)(cur - at);
    if (op == R_glDrawElements && frame == targets) memcpy(last_draw, at + 4, sizeof last_draw);
    if (check) {
      GLenum e = error();
      if (e && errors++ < 40) fprintf(stderr, "frame %ld: %s: error 0x%x\n", frame, op < sizeof k_names / sizeof *k_names ? k_names[op] : "?", e);
    }
  }
  if (renderer) ((void (*)(void *))dlsym(renderer, "rs_gfx_destroy"))(context);
  if (tf) fclose(tf);
  printf("%ld frames, %ld draws, %.1f s; shaders not compiled %d, programs not linked %d%s\n", frame, draws, (now_ms() - start) / 1e3, bad_shaders, bad_programs, check ? "" : " (errors not checked)");
  if (check) printf("errors %d\n", errors);
  if (getenv("REPLAY_OPS"))
    for (int i = 0; i < (int)(sizeof k_names / sizeof *k_names) && timed; i++)
      if (op_n[i]) printf("%-32s %8.1f a frame, %10.0f bytes a frame\n", k_names[i], (double)op_n[i] / timed, (double)op_bytes[i] / timed);
  if (timed) printf("draws a frame, timed: %.0f\n", (double)tdraws / timed);
  say("CPU", cpu, timed);
  say("CPU, all threads", whole, timed);
  if (gpu_from >= 0 && gpu_to >= 0) printf("GPU, this process: %.3f ms a frame\n", (gpu_to - gpu_from) / timed);
  say(finish ? "frame, finished" : "frame, submitted", all, timed);
  return check && (errors || bad_shaders || bad_programs) ? 1 : 0;
}
