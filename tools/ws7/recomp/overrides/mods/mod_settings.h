// The mods' settings page (mod_settings.c), for the parts of RS Re-ARMed around it
#ifndef RS_MOD_SETTINGS_H
#define RS_MOD_SETTINGS_H

#include "rc_keys.h"

int rs_settings_count(void);
int rs_settings_is_open(void);
// A key while the page is open, which takes them all
void rs_settings_key(const rc_key_event *e);
// 1 when the keys come by here (mod_keys.c): without them nothing would close the page
int rs_keys_ready(void);

#endif
