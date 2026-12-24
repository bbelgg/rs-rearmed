// A made-up image and a made-up library beside it (test_library.py), loaded by the runtime's rc_image.c as the Mac game
// and its Bink library are on arm64 Linux, and called through each other. The library's functions are its translation,
// linked in; the image's are written here as translated code is. No game, and no other part of the runtime.
//
//     library_run IMAGE LIBRARY [taken]      taken: something is at the image's own address already
//
// Prints one line, "name value" words, which the test reads.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "rc_library.h"
#include "rc_library_gen.h"
#include "rc_rt.h"

// The image's functions, at the made-up image's addresses (test_first_run.py's: its code at 0x100000f00, the lazy
// pointer of its import _BinkOpen at 0x100001000).
#define IMAGE_CODE 0x100000f00ull
#define IMAGE_SLOT 0x100001000ull
void F_100000f00(rc_ctx *c) {  // a callback given to the library: its argument and 1000
  c->r[0] = c->r[7] + 1000;
  c->r[4] += 8;
}
typedef struct {
  uint64_t vmaddr;
  rc_fn fn;
} rc_entry;
const rc_entry rc_table[] = {{IMAGE_CODE, F_100000f00}};
const int rc_table_len = 1;

// The library's import, _getpid, as gen_thunks.py makes a thunk: what the slot holds, called.
void LIBRARY_THUNK(rc_ctx *c) { c->r[0] = (uint64_t)((pid_t (*)(void))RC_LD(uint64_t, RC_A(LIBRARY_SLOT)))(); }

// linux/compat's: the made-up image is on ordinary pages
size_t rs_huge_page(void) { return 0; }

// rc_native.c's bridge, for functions of one argument
void rc_native_generic(rc_ctx *c, uint64_t fn, unsigned stack_off) {
  (void)stack_off;
  c->r[0] = ((uint64_t (*)(uint64_t))fn)(c->r[7]);
}

static uint64_t native_callback(uint64_t n) { return n + 2000; }
static uint64_t no_video(uint64_t n) { return (void)n, 77; }
static int g_library_asked, g_image_asked;
void *rc_image_bind(const char *dylib, const char *name, int lazy) {
  if (rc_library_binding) {
    g_library_asked += !strcmp(name, "_getpid") && lazy && dylib && strstr(dylib, "libSystem");
    return (void *)getpid;
  }
  g_image_asked++;
  if (strcmp(name, "_BinkOpen")) return (void *)stderr;
  if (!dylib || !strstr(dylib, "libBink2Macx64")) printf("(the image's library is %s) ", dylib ? dylib : "none");
  uint64_t at = rc_library_symbol(name);
  return at ? (void *)(uintptr_t)at : (void *)no_video;
}

static uint64_t g_stack[512];
static uint64_t call(uint64_t at, uint64_t a, uint64_t b, uint64_t d) {
  rc_ctx c = {0};
  c.r[7] = a, c.r[6] = b, c.r[2] = d;
  c.r[4] = (uint64_t)(uintptr_t)&g_stack[400] - 8;  // as a call leaves it: a return address at rsp, 16 bytes aligned above
  uint64_t rsp = c.r[4] + 8;
  rc_icall(&c, at);
  if (c.r[4] != rsp) printf("(rsp off by %lld) ", (long long)(c.r[4] - rsp));
  return c.r[0];
}

int main(int argc, char **argv) {
  if (argc < 3) return 2;
  if (argc > 3 && mmap((void *)0x100000000ull, 4096, PROT_READ, MAP_ANON | MAP_PRIVATE | MAP_FIXED, -1, 0) == MAP_FAILED)
    return 2;
  rc_library_path = argv[2];
  if (rc_image_load(argv[1])) return 1;
  printf("state %d slide %d in %d asked %d %d ", rc_library_state, rc_slide != 0, rc_in_image(RC_A(rc_library_bink.base)),
         g_library_asked, g_image_asked);
  // the image's import of the library, by the thunk gen_thunks.py makes
  rc_ctx c = {0};
  c.r[4] = (uint64_t)(uintptr_t)&g_stack[400];
  rc_slot_call(&c, IMAGE_SLOT);
  printf("slot %s rsp %d ", c.r[0] == (uint64_t)getpid() ? "pid" : c.r[0] == 77 ? "none" : "wrong",
         c.r[4] == (uint64_t)(uintptr_t)&g_stack[400]);
  if (rc_library_state != RC_LIBRARY_LOADED) {
    printf("symbol %d\n", rc_library_symbol("_BinkOpen") != 0);
    return 0;
  }
  // a function the library's file points to, called through the pointer
  printf("open %d ", call(rc_library_symbol("_BinkOpen"), 0, 0, 0) == (uint64_t)getpid());
  // pmaddubsw, against its description
  uint8_t a[16];
  int8_t b[16];
  int16_t got[8];
  uint32_t seed = 1;
  int wrong = 0;
  for (int n = 0; n < 4000; n++) {
    for (int i = 0; i < 16; i++) {
      seed = seed * 1103515245u + 12345u;
      a[i] = n & 1 ? 255 : (uint8_t)(seed >> 16), b[i] = n & 2 ? (seed >> 16 & 1 ? 127 : -128) : (int8_t)(seed >> 20);
    }
    call(rc_library_symbol("_BinkDoFrame"), (uint64_t)(uintptr_t)a, (uint64_t)(uintptr_t)b, (uint64_t)(uintptr_t)got);
    for (int i = 0; i < 8; i++) {
      int s = a[2 * i] * b[2 * i] + a[2 * i + 1] * b[2 * i + 1];
      wrong += got[i] != (s > 32767 ? 32767 : s < -32768 ? -32768 : s);
    }
  }
  printf("maddubs %d switch", wrong);
  for (uint64_t v = 0; v < 5; v++) printf(" %d", (int)call(rc_library_symbol("_BinkWait"), v, 0, 0));
  // a callback: the image's own function, and a native one
  printf(" callback %d %d\n", (int)call(rc_library_symbol("_BinkSetIO"), RC_A(IMAGE_CODE), 5, 0),
         (int)call(rc_library_symbol("_BinkSetIO"), (uint64_t)(uintptr_t)native_callback, 5, 0));
  return 0;
}
