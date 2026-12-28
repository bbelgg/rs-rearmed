// A mod that edits one of the game's files, for test_assets.c, which loads two of it (LINE): each adds its line to the
// end of manifests/list.txt.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_mod.h"

static int add_line(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
  char *text = malloc(n + sizeof LINE);
  if (!text) return -1;
  memcpy(text, in, n);
  memcpy(text + n, LINE, sizeof LINE);
  rc_asset_set(out, text, n + sizeof LINE - 1);
  free(text);
  return 1;
}

__attribute__((constructor)) static void init(void) { rc_asset_edit("Manifests\\List.txt", add_line, NULL); }
