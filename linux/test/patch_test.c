// What the program writes into the game's code (linux/src/patch.c), on code of the test's own: an edit group's four
// forms (bytes changed inside a range, new instructions that fit, longer ones behind a jump with the instructions
// after the range moved, and behind a breakpoint), a group that cannot be written whole taken back, and a mid point
// by a jump, by a breakpoint, and at an instruction an edit moved, and nothing written once the start's writes are
// done (the stubs read and run only). And the mods (linux/src/mods.c): loaded only with the network guard's system-call
// filter in force. `make -C linux check` runs it.
#define RSL_PATCH_TEST
#include "../src/patch.c"
#include "../src/mods.c"

#include <stdlib.h>

static int g_failed;
#define CHECK(what, cond) \
  do { \
    if (!(cond)) { \
      printf("FAILED: %s\n", what); \
      g_failed++; \
    } \
  } while (0)

// The made-up image: a megabyte at an address of its own, as the game's is, so the stubs go just past it.
#define IMAGE 0x200000000ull
#define IMAGE_SIZE 0x100000ull
uint64_t rsl_image_end(void) { return IMAGE + IMAGE_SIZE; }

// What the stubs call (the program's are in patch.c's tables part, which this test leaves out).
void rsl_hook_dispatch(rc_ctx *c, int index) { (void)c, (void)index; }
static int g_mid_point, g_mid_calls;
static uint64_t g_mid_rax;
uint64_t rsl_mid_dispatch(int point, rc_ctx *c, uint64_t *flags) {
  (void)flags;
  g_mid_point = point, g_mid_calls++, g_mid_rax = c->r[0];
  c->r[0] += 1000;
  return 0;
}

// The runtime's mods folder (rc_mods.c), as rsl_load_mods meets it: MODS mods there, and how often they were loaded.
static int g_mods, g_mods_loaded;
const char *rc_mods_where(const char *dflt) { return dflt; }
int rc_mods_count(const char *where) { return (void)where, g_mods; }
void rc_mods_load(const char *where) { (void)where, g_mods_loaded++; }
// rsl_load_mods with a mods folder of MODS mods, GUARDED or not: how many it found, and what it said into SAID.
static int load_mods(int mods, int guarded, char *said, size_t n) {
  g_mods = mods;
  fflush(stderr);
  int saved = dup(2);
  FILE *f = tmpfile();
  dup2(fileno(f), 2);
  int found = rsl_load_mods("/nowhere", NULL, guarded);
  fflush(stderr);
  dup2(saved, 2);
  close(saved);
  rewind(f);
  said[0] = 0;
  if (!fgets(said, (int)n, f)) said[0] = 0;
  fclose(f);
  return found;
}

static uint8_t *at(unsigned off) { return (uint8_t *)(uintptr_t)(IMAGE + off); }
#define CODE(off, ...) \
  do { \
    static const uint8_t b[] = {__VA_ARGS__}; \
    memcpy(at(off), b, sizeof b); \
  } while (0)
// The protection of the page at ADDRESS, as /proc/self/maps has it ("r-xp"), or "" if none.
static const char *protection(uint64_t address) {
  static char perms[8];
  char line[512];
  perms[0] = 0;
  FILE *f = fopen("/proc/self/maps", "r");
  while (f && fgets(line, sizeof line, f)) {
    unsigned long long lo, hi;
    if (sscanf(line, "%llx-%llx %7s", &lo, &hi, perms) == 3 && address >= lo && address < hi) break;
    perms[0] = 0;
  }
  if (f) fclose(f);
  return perms;
}
typedef int (*fn)(int);
static int call(unsigned off, int arg) { return ((fn)(uintptr_t)(IMAGE + off))(arg); }
static void rel32(uint8_t *p, uint64_t from_end, uint64_t target) { put32(p, (int64_t)target - (int64_t)from_end); }

enum { F1 = 0x100, F2 = 0x200, F3 = 0x300, F4 = 0x400, H = 0x480, F5 = 0x500, F6 = 0x600, F7 = 0x700, F8 = 0x800, F9 = 0x900, FA = 0xa00 };

int main(void) {
  void *image = mmap((void *)IMAGE, IMAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
  if (image != (void *)IMAGE) {
    perror("no memory for the made-up image");
    return 1;
  }
  CHECK("the check is the SHA-256's first four bytes", check_of((const uint8_t *)"abc", 3) == 0xba7816bfu);
  CHECK("and of more than one block's worth", check_of((const uint8_t *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56) == 0x248d6a61u);

  // F1, F2, F3: mov eax, 1; ret
  CODE(F1, 0xb8, 1, 0, 0, 0, 0xc3);
  CODE(F2, 0xb8, 1, 0, 0, 0, 0xc3);
  CODE(F3, 0xb8, 1, 0, 0, 0, 0xc3);
  // F4: xor eax, eax; mov ecx, [rip + 0x38] (F4 + 0x40: 40); add eax, ecx; ret.  H: add eax, 1; ret
  CODE(F4, 0x31, 0xc0, 0x8b, 0x0d, 0x38, 0, 0, 0, 0x01, 0xc8, 0xc3);
  CODE(F4 + 0x40, 40, 0, 0, 0);
  CODE(H, 0x83, 0xc0, 0x01, 0xc3);
  // F5: xor eax, eax; L: add eax, edi; dec edi; jnz L; ret  (a branch goes to the instruction after the first)
  CODE(F5, 0x31, 0xc0, 0x01, 0xf8, 0xff, 0xcf, 0x75, 0xfa, 0xc3);
  // F6: mov eax, 7; ret.  F7: mov eax, 7; add eax, 1; add eax, 1; ret
  CODE(F6, 0xb8, 7, 0, 0, 0, 0xc3);
  CODE(F7, 0xb8, 7, 0, 0, 0, 0x83, 0xc0, 0x01, 0x83, 0xc0, 0x01, 0xc3);
  // F8: xor eax, eax; add eax, 5; add eax, 1; ret
  CODE(F8, 0x31, 0xc0, 0x83, 0xc0, 0x05, 0x83, 0xc0, 0x01, 0xc3);
  // F9, FA: mov eax, 1; ret
  CODE(F9, 0xb8, 1, 0, 0, 0, 0xc3);
  CODE(FA, 0xb8, 1, 0, 0, 0, 0xc3);
  if (mprotect(image, IMAGE_SIZE, PROT_READ | PROT_EXEC)) return 1;
  CHECK("the made-up functions run", call(F1, 0) == 1 && call(F4, 0) == 40 && call(F5, 3) == 6 && call(F8, 0) == 6);

  // The edits, from the highest address down as the build's table has them.
  static const uint8_t f1_change[] = {1, 1, 7};                       // at +1, one byte: mov eax, 7
  static const uint8_t f2_new[] = {0x31, 0xc0};                       // xor eax, eax
  static const uint8_t f3_new[] = {0xb8, 2, 0, 0, 0, 0x83, 0xc0, 3};  // mov eax, 2; add eax, 3
  // mov eax, 2; test edi, edi; je F4+2 (the instruction after the range, which the jump covers); add eax, 100; call H
  static uint8_t f4_new[] = {0xb8, 2, 0, 0, 0, 0x85, 0xff, 0x74, 0xf9, 0x83, 0xc0, 100, 0xe8, 0, 0, 0, 0};
  rel32(f4_new + 13, IMAGE + F4 + 17, IMAGE + H);
  static const uint8_t f5_new[] = {0xb8, 100, 0, 0, 0};  // mov eax, 100
  static const uint8_t f8_new[] = {0xb8, 10, 0, 0, 0};   // mov eax, 10
  static const uint8_t f9_change[] = {1, 1, 9};
  rsl_edit edits[] = {
      {"bad", IMAGE + FA, 5, 0, 0, 5, 0, 1, sizeof f9_change, f9_change},
      {"bad", IMAGE + F9, 5, 0, 0, 5, 0, 1, sizeof f9_change, f9_change},
      {"moved", IMAGE + F8, 2, 0, 1, 5, 0, 1, sizeof f8_new, f8_new},
      {"good", IMAGE + F5, 2, 0, 1, 2, 0, 0, sizeof f5_new, f5_new},
      {"good", IMAGE + F4, 2, 0, 1, 8, 3, 1, sizeof f4_new, f4_new},
      {"good", IMAGE + F3, 5, 0, 1, 5, 0, 1, sizeof f3_new, f3_new},
      {"good", IMAGE + F2, 5, 0, 1, 5, 0, 1, sizeof f2_new, f2_new},
      {"good", IMAGE + F1, 5, 0, 0, 5, 0, 1, sizeof f1_change, f1_change},
  };
  int count = (int)(sizeof edits / sizeof *edits);
  for (int i = 0; i < count; i++) edits[i].check = check_of((const uint8_t *)edits[i].address, edits[i].range);
  edits[1].check ^= 1;  // F9's bytes are not the ones its edit was made for

  CHECK("a group is written", edits_write(edits, count, "good") == 5);
  CHECK("bytes changed inside a range", call(F1, 0) == 7);
  CHECK("new instructions shorter than the range", call(F2, 0) == 0 && at(F2)[2] == 0x90 && at(F2)[5] == 0xc3);
  CHECK("longer ones, the range holding a jump", call(F3, 0) == 5 && at(F3)[0] == 0xe9);
  CHECK("longer ones in a range under five bytes: the next instruction moved, its distance and the new call's corrected",
        call(F4, 1) == 143);
  CHECK("and a new branch to that instruction going to its moved copy", call(F4, 0) == 42);
  CHECK("longer ones where no jump can be written: a breakpoint, and the branch into the next instruction still lands",
        at(F5)[0] == 0xcc && call(F5, 3) == 106 && call(F5, 1) == 101);
  CHECK("a group of another name is left alone", call(F8, 0) == 6 && call(F9, 0) == 1);

  uint8_t before[6];
  memcpy(before, at(FA), sizeof before);
  CHECK("a group with an edit the game's bytes are not right for is refused", edits_write(edits, count, "bad") == -1);
  CHECK("and the edits of it that were written are taken back", call(FA, 0) == 1 && !memcmp(before, at(FA), sizeof before) && call(F9, 0) == 1);
  edits[2].covered = 6;
  CHECK("an edit this build reads otherwise than its table is refused", edits_write(edits, count, "moved") == -1 && call(F8, 0) == 6);
  edits[2].covered = 5;
  CHECK("the group with the mid point's instruction in it is written", edits_write(edits, count, "moved") == 1 && call(F8, 0) == 16);

  // Mid points: by a jump, by a breakpoint at a one-byte instruction, and at an instruction an edit moved.
  CHECK("a mid point by a jump", mid_point(IMAGE + F7 + 5, 2, "by a jump", 0) == 0 && call(F7, 0) == 1009 && g_mid_point == 2 && g_mid_rax == 7);
  CHECK("a mid point by a breakpoint", mid_point(IMAGE + F6 + 5, 3, "by a breakpoint", 1) == 0 && at(F6)[5] == 0xcc && call(F6, 0) == 1007 &&
                                           g_mid_point == 3 && g_mid_rax == 7);
  uint64_t copy = moved_address(IMAGE + F8 + 2);
  CHECK("an instruction an edit moved is found at its copy", copy && copy != IMAGE + F8 + 2 && in_stubs(copy));
  CHECK("a mid point there", mid_point(copy, 4, "at a moved instruction", 0) == 0 && call(F8, 0) == 1016 && g_mid_point == 4 && g_mid_rax == 10);
  CHECK("each ran once", g_mid_calls == 3);
  CHECK("an address in a replaced range leads nowhere", moved_address(IMAGE + F3 + 2) == 0);

  // The start's writes done (rsl_protect_code; the image's own pages are loader.c's): the stubs read and run only,
  // and nothing written after.
  CHECK("the stubs are read and run only once the start's writes are done",
        seal_stubs() == 0 && !strcmp(protection((uint64_t)(uintptr_t)g_near), "r-xp") && call(F7, 0) == 1009 && g_mid_calls == 4);
  memcpy(before, at(FA), sizeof before);
  CHECK("a mid point after is refused, its code left as it was",
        mid_point(IMAGE + FA, 5, "after", 0) == -1 && !memcmp(before, at(FA), sizeof before) && call(FA, 0) == 1 && g_mid_calls == 4);
  static const uint8_t two[2] = {0xb8, 2};
  CHECK("and so is any write", write_code(IMAGE + FA, two, sizeof two, "after") == -1 && call(FA, 0) == 1);

  // The mods: none loaded without the system-call filter, and the line that says so; nothing said with none to load.
  char said[256];
  CHECK("mods are not loaded without the network guard's system-call filter",
        load_mods(2, 0, said, sizeof said) == 2 && g_mods_loaded == 0 &&
            !strcmp(said, "[rc] mods not loaded: the network guard's system-call filter could not be set\n"));
  CHECK("and nothing is said when there are none",
        load_mods(0, 0, said, sizeof said) == 0 && !*said && g_mods_loaded == 0);
  CHECK("with the filter in force they are", load_mods(2, 1, said, sizeof said) == 2 && !*said && g_mods_loaded == 1);

  if (g_failed) return 1;
  printf("patch test: an edit group's four forms, a refused group taken back, mid points by a jump, by a breakpoint and at a moved instruction, "
         "and none after the start's writes; mods only with the system-call filter\n");
  return 0;
}
