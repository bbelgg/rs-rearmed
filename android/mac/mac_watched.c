// The Mac game has the fault of its own that lp_watched.c (Learn & Play's) tells of: the game's list of sound
// parameters its menus watch, a tree in its AudioService (at +0x268 here), is walked by the sound thread once a buffer,
// in a callback of Wwise's under Wwise's lock, while the menus' thread adds to it and takes from it with no lock. The
// two that change it hold that lock here. The third, the service's end, empties the list before it takes the callback
// back: here the callback goes first, and what the game does after that finds it gone.
//
// They run in front of the translated functions by the linker's --wrap (mac-link.sh), so the translation stays as it
// is.
#include <stdint.h>

#include "rc.h"
#include "rc_rt.h"

#define SOUND_LOCK \
  0x101907c50ull  // Wwise's lock, a recursive one: what registers a callback and what calls them hold it
#define SOUND_CALLBACK 0x1013280b0ull  // the walk
#define UNREGISTER 0x100ab5f60ull      // AK::SoundEngine::UnregisterGlobalCallback

int dw_pthread_mutex_lock(void *m);  // dw_pthread.c, as the game's own calls of it have it
int dw_pthread_mutex_unlock(void *m);

void __real_F_101336910(rc_ctx *c);  // watch (service, string)
void __real_F_101336aa0(rc_ctx *c);  // and no more
void __real_F_1013281c0(rc_ctx *c);  // the service's end (service)

static void *lock(void) { return (void *)(uintptr_t)(rc_slide + SOUND_LOCK); }

void __wrap_F_101336910(rc_ctx *c) {
  dw_pthread_mutex_lock(lock());
  __real_F_101336910(c);
  dw_pthread_mutex_unlock(lock());
}

void __wrap_F_101336aa0(rc_ctx *c) {
  dw_pthread_mutex_lock(lock());
  __real_F_101336aa0(c);
  dw_pthread_mutex_unlock(lock());
}

void __wrap_F_1013281c0(rc_ctx *c) {
  const uint64_t callback = rc_slide + SOUND_CALLBACK;
  rc_call_guest(rc_slide + UNREGISTER, &callback, 1, NULL, 0, NULL);  // (which leaves C as it was)
  __real_F_1013281c0(c);
}
