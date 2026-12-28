// Adv Display Settings' list of RS Re-ARMed's rows as the native half has it on Linux (menu_options_common.c, built
// as lp.mk builds it for Learn & Play's program), one id a line, for lp-check to hold against the overlay's
// (cache_overlay.py): `lp_menu_list lp` Learn & Play's, `lp_menu_list mac` the Mac game's.
#include <stdio.h>
#include <string.h>

#include "menu_options.h"

void rs_mods_logf(const char *fmt, ...) { (void)fmt; }
int rs_settings_count(void) { return 0; }

int main(int argc, char **argv) {
  if (argc != 2 || (strcmp(argv[1], "lp") && strcmp(argv[1], "mac"))) {
    fprintf(stderr, "usage: lp_menu_list lp|mac\n");
    return 2;
  }
  rs_menu_opts_init(!strcmp(argv[1], "lp"));
  for (size_t i = 0; i < rs_menu_nopts; i++)
    if (rs_menu_opt_here(&rs_menu_opts[i])) puts(rs_menu_opts[i].id);
  return 0;
}
