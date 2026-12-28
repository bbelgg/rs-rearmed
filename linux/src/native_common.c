// What the app's native code that touches the game (the override modules, the built-in fixes) needs of the Linux
// program, on either CPU: on x86-64, where the game's own code runs (beside direct.c, the runtime's functions there),
// and on arm64, where it is translated and the recompiler's runtime is linked (linux/mac/mac.mk).
#include <stddef.h>

// The game's allocator, which the fixes use for objects the game frees: the C++ library's operator new and
// delete. The Mac's sources name them as Mach-O writes them, with one more underscore than ELF has.
void *_Znwm(size_t size);
void _ZdlPv(void *p);
void *__Znwm(size_t size) { return _Znwm(size); }
void __ZdlPv(void *p) { _ZdlPv(p); }

// The Mac shell's answer to whether the renderer was chosen by the environment (rsp_renderer.h): here it always
// is, as there is one, and the fixes' settings menu shows its renderer row locked.
int rsp_renderer_env_given(void) { return 1; }

// The Mac shell's way to hand a changed switch on as the game runs (rsp_present.h, Adv Display Settings): 1 when it
// takes effect at once. The shell's (upscale.c: rsl_live_switch, which Learn & Play's window calls too); none in a
// build without it, nor in a test of this file.
__attribute__((weak)) int rsl_live_switch(const char *name, const char *value);

int rsp_live_switch(const char *name, const char *value) { return rsl_live_switch ? rsl_live_switch(name, value) : 0; }

// The default of a switch that depends on the graphics, for the same menu: libRSOpenGL's (rs_gfx_switch_default), 0 for
// none and in a test of this file.
__attribute__((weak)) void *rsl_shim_function(const char *library, const char *name);

int rsp_switch_default(const char *name) {
  int (*ask)(const char *) = rsl_shim_function ? (int (*)(const char *))rsl_shim_function("OpenGL", "rs_gfx_switch_default") : NULL;
  return ask ? ask(name) : 0;
}

// Whether Vulkan draws, for the same menu: libRSOpenGL's (rs_gfx_backend, whose 2 is rs_gfx.h's RS_GFX_VULKAN).
int rsp_vulkan_draws(void) {
  int (*ask)(void) = rsl_shim_function ? (int (*)(void))rsl_shim_function("OpenGL", "rs_gfx_backend") : NULL;
  return ask && ask() == 2;
}
