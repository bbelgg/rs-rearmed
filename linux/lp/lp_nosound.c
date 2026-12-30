// Learn & Play's program without sound, where it is built with no ALSA to build with (lp.mk takes this in place of
// LP_SOUND_OBJ, as the Mac game's program leaves its sound out there): stand-ins for the names of its sound layer
// (win-x86/shims/audio and its host, lp_audio.c). No import of winmm.dll or the MMDevice enumerator is the sound
// layer's, so the game gets no sound.
#include <math.h>
#include <stdio.h>

#include "audio/audio.h"
#include "lp_audio.h"
#include "rc_hook.h"

void lp_audio_init(const char *user_dir, const char *game_dir) {
  (void)user_dir, (void)game_dir;
  fprintf(stderr, "[audio] built without ALSA: no sound\n");
}
void lp_audio_use(void) {}
double lp_audio_notes_early(unsigned refills) { (void)refills; return NAN; }
uint32_t audio_import(const char *name) { (void)name; return 0; }
int audio_dispatch(rc_ctx *c, const char *name) { (void)c, (void)name; return 0; }
int wasapi_has_class(uint32_t clsid) { (void)clsid; return 0; }
uint32_t wasapi_cocreate(uint32_t clsid, uint32_t iid, uint32_t out) { (void)clsid, (void)iid, (void)out; return 0x80040154; }
int wa_taskmem_owns(uint32_t p) { (void)p; return 0; }
void wa_taskmem_free(uint32_t p) { (void)p; }
uint32_t wa_propvariant_clear(uint32_t p) { (void)p; return 0; }
int wa_si_io_hook(rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order) { (void)pre, (void)post, (void)user, (void)order; return -1; }
void wa_default_changed(void) {}
int wa_host_asks(void) { return 0; }
int wa_host_lean(void) { return 0; }
