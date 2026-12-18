// Stand-ins for the names of Learn & Play's sound layer (win-x86/shims/audio, with its Linux backends), for
// `make -C linux lp-check` while lp.mk's LP_SOUND_OBJ does not have it: no import of winmm.dll or the MMDevice
// enumerator is the sound layer's, so the game would get no sound. Nothing of the check reaches them.
#include "audio/audio.h"
#include "rc_hook.h"

uint32_t audio_import(const char *name) { (void)name; return 0; }
int audio_dispatch(rc_ctx *c, const char *name) { (void)c, (void)name; return 0; }
int wasapi_has_class(uint32_t clsid) { (void)clsid; return 0; }
uint32_t wasapi_cocreate(uint32_t clsid, uint32_t iid, uint32_t out) { (void)clsid, (void)iid, (void)out; return 0x80040154; }
int wa_taskmem_owns(uint32_t p) { (void)p; return 0; }
void wa_taskmem_free(uint32_t p) { (void)p; }
uint32_t wa_propvariant_clear(uint32_t p) { (void)p; return 0; }
int wa_si_io_hook(rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) { (void)pre, (void)post, (void)user; return -1; }
void wa_default_changed(void) {}
