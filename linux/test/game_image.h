// The Mac game's image in a test's own memory, at its own addresses: its tables read there on any processor, and on
// x86-64 its functions called as they are, with the test's own functions in the place of what they import.
#ifndef LINUX_TEST_GAME_IMAGE_H
#define LINUX_TEST_GAME_IMAGE_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#define U16(p) ((uint32_t)((const uint8_t *)(p))[0] | (uint32_t)((const uint8_t *)(p))[1] << 8)
#define U32(p) (U16(p) | U16((const uint8_t *)(p) + 2) << 16)

// Where its calls of a few of its imports lead (its stubs), and the pointer to __stack_chk_guard
#define RSG_BZERO 0x1013e5cd6ull
#define RSG_STACK_FAIL 0x1013e5d1eull
#define RSG_COS 0x1013e5dd8ull
#define RSG_FLOOR 0x1013e5e38ull
#define RSG_MEMCPY 0x1013e5f70ull
#define RSG_SIN 0x1013e6162ull
#define RSG_STACK_GUARD 0x1017e7fa0ull

// The Mac image's segments at their own addresses
static inline void image(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) perror(path), exit(2);
  fseek(f, 0, SEEK_END);
  size_t size = (size_t)ftell(f), at;
  uint8_t *d = malloc(size);
  rewind(f);
  if (fread(d, 1, size, f) != size) exit(2);
  fclose(f);
  uint64_t lo = ~0ull, hi = 0;
  for (int pass = 0; pass < 2; pass++) {  // how far it goes, then what is where
    at = 32;
    for (uint32_t i = 0; i < U32(d + 16); i++, at += U32(d + at + 4)) {
      uint64_t q[4];
      if (U32(d + at) != 0x19) continue;
      memcpy(q, d + at + 24, sizeof q);  // address, size, place in the file, size there
      if (!q[0] || !q[3] || !memcmp(d + at + 8, "__LINKEDIT", 10)) continue;
      if (pass) memcpy((void *)q[0], d + q[2], q[3]);
      if (q[0] < lo) lo = q[0];
      if (q[0] + q[1] > hi) hi = q[0] + q[1];
    }
    if (!pass && mmap((void *)lo, hi - lo, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
                      -1, 0) != (void *)lo)
      perror("the image's place"), exit(2);
  }
  free(d);
}
static inline double cpu(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
#ifdef __x86_64__
static inline void lead(uint64_t from, const void *to) {
  uint8_t code[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};  // mov rax, to; jmp rax
  memcpy(code + 2, &to, 8);
  memcpy((void *)from, code, sizeof code);
}
#endif
#endif
