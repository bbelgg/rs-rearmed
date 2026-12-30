// Adv Display Settings' list of RS Re-ARMed's rows as the native half has it on Linux (menu_options_common.c, built
// as lp.mk builds it for Learn & Play's program), one id a line, for lp-check to hold against the overlay's
// (cache_overlay.py): `lp_menu_list lp` Learn & Play's, `lp_menu_list mac` the Mac game's. With a third word, the
// default its TEXTURE FILTERING row shows where libRSSystemGL's for these graphics is that number (rs_menu_switch_default).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "menu_options.h"

void rs_mods_logf(const char *fmt, ...) { (void)fmt; }
int rs_settings_count(void) { return 0; }

static int g_default;
static int switch_default(const char *name) { return strcmp(name, "RS_METAL_ANISO") ? 0 : g_default; }

int main(int argc, char **argv) {
  if (argc < 2 || argc > 3 || (strcmp(argv[1], "lp") && strcmp(argv[1], "mac"))) {
    fprintf(stderr, "usage: lp_menu_list lp|mac [DEFAULT]\n");
    return 2;
  }
  if (argc == 3) g_default = atoi(argv[2]), rs_menu_switch_default = switch_default;
  rs_menu_opts_init(!strcmp(argv[1], "lp"));
  if (argc == 3) {
    const rs_menu_option *o = rs_menu_opt_of_id("rsTextureFiltering");
    return !o || puts(rs_menu_choice_text(o, rs_menu_choice(o))) < 0;
  }
  for (size_t i = 0; i < rs_menu_nopts; i++)
    if (rs_menu_opt_here(&rs_menu_opts[i])) puts(rs_menu_opts[i].id);
  return 0;
}
