// "%f"'s 17 digits (win32_crtfmt.c): the way in whole numbers against the one from the C library's 25 digits, on doubles
// of every kind a profile has and the ones near a tie. Both leave the same digits, or both leave them to the CRT.
#include <math.h>

#include "../win32_crtfmt.c"

int w32_log;  // win32_guestobj.c's log level (win32_ksync.c has it in the game)

static uint64_t seed = 88172645463325252ull;
static uint64_t rnd(void) {
  seed ^= seed << 13;
  seed ^= seed >> 7;
  seed ^= seed << 17;
  return seed;
}
static double number(void) {
  double x;
  switch (rnd() % 8) {
    case 0: { uint64_t b = rnd(); memcpy(&x, &b, 8); return x; }         // any bits
    case 1: return (double)(int64_t)(rnd() >> (rnd() % 63));             // whole
    case 2: return (double)(rnd() % 100000000) / 1e6;
    case 3: return (float)((double)(rnd() % 100000000) / 1e5);           // a float's
    case 4: return ldexp((double)(rnd() >> 11), -(int)(rnd() % 75));
    case 5: return ((double)(rnd() % 200000) + 0.5) / pow(10, (double)(rnd() % 9));  // on and beside a tie
    case 6: return pow(10, (double)(rnd() % 24) - 6) * (1 + ((double)(rnd() % 5) - 2) * 0x1p-53);  // beside a power of ten
    default: return (double)(rnd() % 1000000007) / (double)(1 + rnd() % 100003);
  }
}

int main(void) {
  long n = 0, fast = 0, left = 0, bad = 0;
  while (n < 4000000) {
    double x = number();
    if (x != x || x - x != 0 || x == 0) continue;
    if (n++ & 1) x = -x;
    char a[19], b[19];
    int da, db, ra = digits17(x, a, &da), rb = digits17_any(x, b, &db, 0);
    double m = x < 0 ? -x : x;
    if (ra) fast++;
    if (!rb) left++;
    if (ra ? !rb || da != db || strcmp(a, b) : rb && m >= 1e-5 && m < 1e17) {
      if (bad++ < 10) printf("%.17g: %d %.17s e%d, %d %.17s e%d\n", x, ra, ra ? a : "", da, rb, rb ? b : "", db);
    }
  }
  printf("test_digits: %ld doubles, %ld in whole numbers, %ld left to the CRT, %ld bad\n", n, fast, left, bad);
  return bad != 0;
}
