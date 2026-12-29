// rs_android_sha256.h: the hash of standard input, read in pieces of the size given. check.sh compares it with
// Python's.
#include "rs_android_sha256.h"

#include <stdlib.h>

int main(int argc, char **argv) {
  static char buf[1 << 18];
  size_t piece = argc > 1 ? strtoul(argv[1], NULL, 10) : sizeof buf, n;
  char hex[65];
  rs_sha256 s;
  rs_sha256_start(&s);
  while ((n = fread(buf, 1, piece, stdin)) > 0) rs_sha256_add(&s, buf, n);
  rs_sha256_end(&s, hex);
  puts(hex);
  return 0;
}
