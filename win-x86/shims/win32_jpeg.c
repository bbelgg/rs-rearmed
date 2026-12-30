// The game's libjpeg (8d, Scaleform's reader of JPEG pictures) by the host's: on Linux libjpeg-turbo with libjpeg 8's
// interface (linux/pictures/build-pictures.sh), the one the Mac game's Linux program has for that game's copy. These
// are all the functions of it the game calls.
//
// The game has the jpeg_decompress_struct, its error manager and its source in its own memory, as libjpeg 8 lays them
// out for a 32-bit Windows program (448, 132 and 28 bytes, a boolean one byte): cinfo32, err32 and src32 below. The
// host's stand beside them, in a block the game's `mem` names, which nothing of the game's looks into. Before each
// call the host's take over what a program may set, and after it the game's have what a program may read; around each
// call back into the game the same goes for what that function deals with. An error takes the game's way out: libjpeg
// calls the error manager's error_exit, the game's, which has the message made and calls the C runtime's longjmp back
// to where the game called _setjmp3; the host frames between are dropped (runtime/rc32_seh.c), as libjpeg expects.
//
// Of the struct Scaleform reads and writes only err, src, global_state (202: the header is read) and the output's
// width and height. Two things a program could ask for aren't given: colormap, for a picture of few colours, and the
// arrays of jpeg_read_coefficients, whose result the game only keeps.
//
// The switch is LP_NATIVE_JPEG (win32_native.h): 0, the game's own; there is no check of the two as the game runs
// (win-x86/test/pictures_compare holds them to each other). Neither game has a JPEG in its files, and none of this
// has been seen to run in the game. On the Mac and iOS, whose builds have no such library beside these shims, the
// game's own runs (docs/windows/details/PLAN.md).
//
// Image VAs: in tools/targets/win-x86/symbols.map, all cdecl, with libjpeg's own prototypes, size_t 32 bits.
#include "win32_efd.h"
#include "win32_native.h"

#define FUNCTIONS(F) \
  F(jpeg_std_error) F(jpeg_CreateDecompress) F(jpeg_destroy_decompress) F(jpeg_abort_decompress) \
  F(jpeg_read_header) F(jpeg_start_decompress) F(jpeg_read_scanlines) F(jpeg_finish_decompress) \
  F(jpeg_read_coefficients) F(jpeg_resync_to_restart)
#define OWN(name) W32_OWN(name);
FUNCTIONS(OWN)

#ifndef LP_PICTURES  // (a build without the library)
#define PASS(name) \
  void RC_FN(name)(rc_ctx *c) { RC_WFN(name)(c); }
FUNCTIONS(PASS)
#else
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>

#include <jpeglib.h>
#include <jerror.h>

w32_native w32_native_jpeg = {.name = "LP_NATIVE_JPEG", .what = "JPEG pictures", .mode = -1, .original = RC_WFN(jpeg_read_header)};
#define OWN_RUNS(name) \
  if (w32_native_mode(&w32_native_jpeg, RC_WFN(name) != 0) != W32_NATIVE) { \
    RC_WFN(name)(c); \
    return; \
  }
// Argument k of the call
static inline uint32_t stack(rc_ctx *c, int k) { return w32_rd32((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k); }
static inline void *host(uint32_t g) { return g ? RC32_H(g) : NULL; }

// --- the game's structs --------------------------------------------------------------------------------------------
typedef struct {
  uint32_t err, mem, progress, client_data;
  uint8_t is_decompressor, pad0[3];
  int32_t global_state;
  uint32_t src;
  uint32_t image_width, image_height;
  int32_t num_components, jpeg_color_space, out_color_space;
  uint32_t scale_num, scale_denom;
  double output_gamma;
  uint8_t buffered_image, raw_data_out, pad1[2];
  int32_t dct_method;
  uint8_t do_fancy_upsampling, do_block_smoothing, quantize_colors, pad2;
  int32_t dither_mode;
  uint8_t two_pass_quantize, pad3[3];
  int32_t desired_number_of_colors;
  uint8_t enable_1pass_quant, enable_external_quant, enable_2pass_quant, pad4;
  uint32_t output_width, output_height;
  int32_t out_color_components, output_components, rec_outbuf_height, actual_number_of_colors;
  uint32_t colormap;
  uint32_t output_scanline;
  int32_t input_scan_number;
  uint32_t input_iMCU_row;
  int32_t output_scan_number;
  uint32_t output_iMCU_row;
  uint8_t rest[0x1c0 - 0x8c];
} cinfo32;
typedef struct {
  uint32_t error_exit, emit_message, output_message, format_message, reset_error_mgr;
  int32_t msg_code;
  union {
    int32_t i[8];
    char s[JMSG_STR_PARM_MAX];
  } msg_parm;
  int32_t trace_level, num_warnings;
  uint32_t jpeg_message_table;
  int32_t last_jpeg_message;
  uint32_t addon_message_table;
  int32_t first_addon_message, last_addon_message;
} err32;
typedef struct {
  uint32_t next_input_byte, bytes_in_buffer, init_source, fill_input_buffer, skip_input_data, resync_to_restart,
      term_source;
} src32;
_Static_assert(sizeof(cinfo32) == 0x1c0 && offsetof(cinfo32, global_state) == 0x14 && offsetof(cinfo32, src) == 0x18 &&
                   offsetof(cinfo32, dct_method) == 0x44 && offsetof(cinfo32, output_width) == 0x5c &&
                   offsetof(cinfo32, output_height) == 0x60 && offsetof(cinfo32, output_iMCU_row) == 0x88 &&
                   sizeof(err32) == 0x84 && offsetof(err32, trace_level) == 0x68 && sizeof(src32) == 0x1c,
               "libjpeg 8's structs in a 32-bit Windows program");

// What `mem` names: the host's
#define JPEG_MAGIC 0x47504a4cu
typedef struct {
  uint64_t of;  // a state
  uint32_t magic, zero;
} mem32;
typedef struct {
  struct jpeg_decompress_struct c;  // (first: a j_decompress_ptr is the state's)
  struct jpeg_error_mgr err;
  struct jpeg_source_mgr src;
  uint32_t game;  // the game's struct
} state;
static state *state_of(uint32_t cinfo) {
  const cinfo32 *g = host(cinfo);
  const mem32 *m = host(g ? g->mem : 0);
  return m && m->magic == JPEG_MAGIC ? (state *)(uintptr_t)m->of : NULL;
}
static inline cinfo32 *game(const state *s) { return RC32_H(s->game); }
static inline src32 *source(const state *s) { return host(game(s)->src); }
static inline err32 *errors(const state *s) { return host(game(s)->err); }
static uint32_t call(uint32_t fn, const uint32_t *a, int n) {
  return w32_guest_call(rc32_thread_ctx(), fn, W32_CDECL, 0, a, n, 0);
}

// The source: where the next byte is and how many there are, the game's to the host's and back
static void take_source(state *s) {
  const src32 *g = source(s);
  s->c.src = g ? &s->src : NULL;
  if (g) s->src.next_input_byte = RC32_H(g->next_input_byte), s->src.bytes_in_buffer = g->bytes_in_buffer;
}
static void give_source(state *s) {
  src32 *g = source(s);
  if (g && s->c.src)
    g->next_input_byte = (uint32_t)((const uint8_t *)s->src.next_input_byte - rc_mem),
    g->bytes_in_buffer = (uint32_t)s->src.bytes_in_buffer;
}
// What a program may set, taken over before a call
#define SET(F) \
  F(out_color_space) F(scale_num) F(scale_denom) F(output_gamma) F(buffered_image) F(raw_data_out) F(dct_method) \
  F(do_fancy_upsampling) F(do_block_smoothing) F(quantize_colors) F(dither_mode) F(two_pass_quantize) \
  F(desired_number_of_colors) F(enable_1pass_quant) F(enable_external_quant) F(enable_2pass_quant)
// And what one may read, given after it
#define READ(F) \
  F(global_state) F(image_width) F(image_height) F(num_components) F(jpeg_color_space) F(output_width) \
  F(output_height) F(out_color_components) F(output_components) F(rec_outbuf_height) F(actual_number_of_colors) \
  F(output_scanline) F(input_scan_number) F(input_iMCU_row) F(output_scan_number) F(output_iMCU_row)
static void take(state *s) {
  const cinfo32 *g = game(s);
#define TAKE(f) s->c.f = (__typeof__(s->c.f))g->f;
  SET(TAKE)
  take_source(s);
}
static void give(state *s) {
  cinfo32 *g = game(s);
#define GIVE(f) g->f = (__typeof__(g->f))s->c.f;
  SET(GIVE)
  READ(GIVE)
  give_source(s);
}

// --- the host's calls back into the game ---------------------------------------------------------------------------
static void h_init_source(j_decompress_ptr c) {
  state *s = (state *)c;
  give_source(s);
  if (source(s)->init_source) call(source(s)->init_source, &s->game, 1);
  take_source(s);
}
static boolean h_fill_input_buffer(j_decompress_ptr c) {
  state *s = (state *)c;
  give_source(s);
  // (a source that has all there is, for a header alone, names no function: the original would call address 0)
  if (!source(s)->fill_input_buffer) ERREXIT(c, JERR_INPUT_EMPTY);
  boolean r = (uint8_t)call(source(s)->fill_input_buffer, &s->game, 1);
  take_source(s);
  return r;
}
static void h_skip_input_data(j_decompress_ptr c, long n) {
  state *s = (state *)c;
  give_source(s);
  if (!source(s)->skip_input_data) ERREXIT(c, JERR_INPUT_EMPTY);
  call(source(s)->skip_input_data, (uint32_t[]){s->game, (uint32_t)n}, 2);
  take_source(s);
}
static boolean h_resync_to_restart(j_decompress_ptr c, int desired) {
  state *s = (state *)c;
  const uint32_t fn = source(s)->resync_to_restart;
  // (the library's own, as Scaleform has it)
  if (!fn || fn == RC_ADDR(jpeg_resync_to_restart)) return jpeg_resync_to_restart(c, desired);
  give(s);
  boolean r = (uint8_t)call(fn, (uint32_t[]){s->game, (uint32_t)desired}, 2);
  take(s);
  return r;
}
static void h_term_source(j_decompress_ptr c) {
  state *s = (state *)c;
  give_source(s);
  if (source(s)->term_source) call(source(s)->term_source, &s->game, 1);
  take_source(s);
}

// The error manager. Its message's number and parameters are the game's too, for its error_exit and format_message.
static struct jpeg_error_mgr k_std;
enum { ERROR_EXIT, EMIT_MESSAGE, OUTPUT_MESSAGE, FORMAT_MESSAGE, RESET_ERROR_MGR, ERROR_FUNCTIONS };
static uint32_t k_cells[ERROR_FUNCTIONS];  // the game's addresses of the functions jpeg_std_error gives it, ours

static void give_message(state *s) {
  err32 *g = errors(s);
  g->msg_code = s->err.msg_code;
  memcpy(&g->msg_parm, &s->err.msg_parm, sizeof g->msg_parm);
}
static void h_error_exit(j_common_ptr c) {
  state *s = (state *)c;
  if (s->c.mem) give(s);
  give_message(s);
  call(errors(s)->error_exit, &s->game, 1);
  rc_fail("lp: a JPEG picture's error, and nowhere to go back to", s->game);
}
static void h_emit_message(j_common_ptr c, int level) {
  state *s = (state *)c;
  err32 *g = errors(s);
  // (the library's own: a count)
  if (g->emit_message == k_cells[EMIT_MESSAGE] && g->output_message == k_cells[OUTPUT_MESSAGE]) {
    if (level < 0) s->err.num_warnings++, g->num_warnings++;
    return;
  }
  give_message(s);
  call(g->emit_message, (uint32_t[]){s->game, (uint32_t)level}, 2);
  s->err.num_warnings = g->num_warnings;
}
static void h_reset_error_mgr(j_common_ptr c) {
  state *s = (state *)c;
  s->err.num_warnings = 0, s->err.msg_code = 0;
  call(errors(s)->reset_error_mgr, &s->game, 1);
}

// The five as the game may call them, with its own struct
static void message_text(uint32_t cinfo, char text[JMSG_LENGTH_MAX]) {
  struct jpeg_common_struct common = {0};
  struct jpeg_error_mgr e = k_std;
  const cinfo32 *g = host(cinfo);
  const err32 *ge = host(g->err);
  common.err = &e;
  e.msg_code = ge->msg_code;
  memcpy(&e.msg_parm, &ge->msg_parm, sizeof e.msg_parm);
  e.msg_parm.s[JMSG_STR_PARM_MAX - 1] = 0;
  k_std.format_message(&common, text);
}
static uint64_t g_format_message(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  char text[JMSG_LENGTH_MAX] = "";
  message_text(a[0], text);
  strcpy(RC32_H(a[1]), text);
  return 0;
}
static uint64_t g_output_message(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  char text[JMSG_LENGTH_MAX] = "";
  message_text(a[0], text);
  if (w32_log) fprintf(stderr, "lp: a JPEG picture: %s\n", text);  // (the original's went to a console nobody has)
  return 0;
}
static uint64_t g_emit_message(rc_ctx *c, uint32_t self, const uint32_t *a) {
  const cinfo32 *g = host(a[0]);
  err32 *e = host(g->err);
  const int level = (int)a[1];
  if (level < 0 ? e->num_warnings++ == 0 || e->trace_level >= 3 : e->trace_level >= level) {
    if (e->output_message == k_cells[OUTPUT_MESSAGE]) g_output_message(c, self, a);
    else if (e->output_message) call(e->output_message, a, 1);
  }
  return 0;
}
static uint64_t g_reset_error_mgr(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  err32 *e = host(((const cinfo32 *)host(a[0]))->err);
  e->num_warnings = 0, e->msg_code = 0;
  return 0;
}
static uint64_t g_error_exit(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (the original ends the program too)
  w32_log |= 1;
  g_output_message(c, self, a);
  rc_fail("lp: a JPEG picture's error that the game doesn't take", a[0]);
}

void RC_FN(jpeg_std_error)(rc_ctx *c) {
  OWN_RUNS(jpeg_std_error)
  static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
  const uint32_t at = stack(c, 0);
  err32 *g = RC32_H(at);
  pthread_mutex_lock(&mu);
  if (!k_cells[0]) {
    jpeg_std_error(&k_std);
    k_cells[RESET_ERROR_MGR] = w32_hostfn_new("jpeg reset_error_mgr", W32_CDECL, 1, g_reset_error_mgr, 0);
    k_cells[FORMAT_MESSAGE] = w32_hostfn_new("jpeg format_message", W32_CDECL, 2, g_format_message, 0);
    k_cells[OUTPUT_MESSAGE] = w32_hostfn_new("jpeg output_message", W32_CDECL, 1, g_output_message, 0);
    k_cells[EMIT_MESSAGE] = w32_hostfn_new("jpeg emit_message", W32_CDECL, 2, g_emit_message, 0);
    k_cells[ERROR_EXIT] = w32_hostfn_new("jpeg error_exit", W32_CDECL, 1, g_error_exit, 0);
  }
  pthread_mutex_unlock(&mu);
  g->error_exit = k_cells[ERROR_EXIT], g->emit_message = k_cells[EMIT_MESSAGE],
  g->output_message = k_cells[OUTPUT_MESSAGE];
  g->format_message = k_cells[FORMAT_MESSAGE], g->reset_error_mgr = k_cells[RESET_ERROR_MGR];
  g->trace_level = g->num_warnings = 0, g->msg_code = 0;
  g->jpeg_message_table = g->addon_message_table = 0;  // (the texts are the host's)
  g->last_jpeg_message = k_std.last_jpeg_message, g->first_addon_message = g->last_addon_message = 0;
  w32_guest_ret(c, at, 0);
}

// For an error on a struct that has no state, its error manager's as any other
static j_decompress_ptr nobody(uint32_t cinfo) {
  static __thread state none;
  memset(&none, 0, sizeof none);
  none.game = cinfo;
  jpeg_std_error(&none.err);
  none.err.error_exit = h_error_exit;
  none.c.err = &none.err;
  return &none.c;
}

// --- one and its end -----------------------------------------------------------------------------------------------
void RC_FN(jpeg_CreateDecompress)(rc_ctx *c) {
  OWN_RUNS(jpeg_CreateDecompress)
  const uint32_t at = stack(c, 0), version = stack(c, 1), size = stack(c, 2);
  cinfo32 *g = RC32_H(at);
  const uint32_t err = g->err, client_data = g->client_data;
  g->mem = 0;  // so jpeg_destroy_decompress knows there is none
  j_decompress_ptr none = nobody(at);  // (the error macros name their struct several times)
  if (version != JPEG_LIB_VERSION) ERREXIT2(none, JERR_BAD_LIB_VERSION, JPEG_LIB_VERSION, (int)version);
  if (size != sizeof(cinfo32)) ERREXIT2(none, JERR_BAD_STRUCT_SIZE, (int)sizeof(cinfo32), (int)size);
  state *s = calloc(1, sizeof *s);
  const uint32_t m = s ? w32_galloc(sizeof(mem32)) : 0;
  if (!m) {
    free(s);
    ERREXIT1(none, JERR_OUT_OF_MEMORY, 0);
  }
  s->game = at;
  s->c.err = jpeg_std_error(&s->err);
  s->err.error_exit = h_error_exit, s->err.emit_message = h_emit_message, s->err.reset_error_mgr = h_reset_error_mgr;
  jpeg_create_decompress(&s->c);
  s->src = (struct jpeg_source_mgr){.init_source = h_init_source,
                                    .fill_input_buffer = h_fill_input_buffer,
                                    .skip_input_data = h_skip_input_data,
                                    .resync_to_restart = h_resync_to_restart,
                                    .term_source = h_term_source};
  *(mem32 *)RC32_H(m) = (mem32){(uint64_t)(uintptr_t)s, JPEG_MAGIC, 0};
  memset(g, 0, sizeof *g);
  g->err = err, g->client_data = client_data, g->mem = m, g->is_decompressor = 1;
  give(s);
  w32_guest_ret(c, 0, 0);
}
void RC_FN(jpeg_destroy_decompress)(rc_ctx *c) {
  OWN_RUNS(jpeg_destroy_decompress)
  cinfo32 *g = RC32_H(stack(c, 0));
  state *s = state_of(stack(c, 0));
  if (s) {
    const uint32_t m = g->mem;
    jpeg_destroy_decompress(&s->c);
    free(s);
    memset(RC32_H(m), 0, sizeof(mem32));
    w32_gfree(m, sizeof(mem32));
  }
  g->mem = 0, g->global_state = 0;  // as libjpeg leaves it
  w32_guest_ret(c, 0, 0);
}

// --- reading -------------------------------------------------------------------------------------------------------
// The state of a call's struct; a call without one, on a struct that was never made or is gone, is an error as 8d has
// it
static state *begin(rc_ctx *c) {
  const uint32_t at = stack(c, 0);
  state *s = state_of(at);
  if (!s) {
    j_decompress_ptr none = nobody(at);
    ERREXIT1(none, JERR_BAD_STATE, ((const cinfo32 *)RC32_H(at))->global_state);
  }
  w32_fence_read();
  take(s);
  return s;
}
static void end(rc_ctx *c, state *s, uint32_t r) {
  give(s);
  w32_fence_write();
  w32_guest_ret(c, r, 0);
}
void RC_FN(jpeg_abort_decompress)(rc_ctx *c) {
  OWN_RUNS(jpeg_abort_decompress)
  state *s = state_of(stack(c, 0));
  if (s) take(s), jpeg_abort_decompress(&s->c), give(s);
  w32_guest_ret(c, 0, 0);
}
void RC_FN(jpeg_read_header)(rc_ctx *c) {
  OWN_RUNS(jpeg_read_header)
  state *s = begin(c);
  end(c, s, (uint32_t)jpeg_read_header(&s->c, (uint8_t)stack(c, 1)));
}
void RC_FN(jpeg_start_decompress)(rc_ctx *c) {
  OWN_RUNS(jpeg_start_decompress)
  state *s = begin(c);
  end(c, s, (uint32_t)jpeg_start_decompress(&s->c));
}
void RC_FN(jpeg_read_scanlines)(rc_ctx *c) {
  OWN_RUNS(jpeg_read_scanlines)
  state *s = begin(c);
  const uint32_t rows = stack(c, 1);
  JSAMPROW row[16];
  JDIMENSION n = stack(c, 2);
  if (n > 16) n = 16;  // (one call may read fewer lines than it is asked for)
  for (JDIMENSION k = 0; k < n; k++) row[k] = host(w32_rd32(rows + 4 * k));
  end(c, s, jpeg_read_scanlines(&s->c, row, n));
}
void RC_FN(jpeg_finish_decompress)(rc_ctx *c) {
  OWN_RUNS(jpeg_finish_decompress)
  state *s = begin(c);
  end(c, s, (uint32_t)jpeg_finish_decompress(&s->c));
}
void RC_FN(jpeg_read_coefficients)(rc_ctx *c) {
  OWN_RUNS(jpeg_read_coefficients)
  state *s = begin(c);
  end(c, s, jpeg_read_coefficients(&s->c) ? game(s)->mem : 0);
}
void RC_FN(jpeg_resync_to_restart)(rc_ctx *c) {
  OWN_RUNS(jpeg_resync_to_restart)
  state *s = begin(c);
  end(c, s, (uint32_t)jpeg_resync_to_restart(&s->c, (int)stack(c, 1)));
}
#endif
