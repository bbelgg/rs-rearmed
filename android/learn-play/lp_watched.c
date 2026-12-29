// The game's list of sound parameters its menus watch (Wwise RTPCs, a tree in its AudioService at +0x160), kept from
// changing while the sound thread reads it. The game's own fault, on every system: the sound thread walks the list once
// a buffer (0x17cf690, a callback of Wwise's, which holds the sound engine's lock around it), and the menus' thread
// adds to it and takes from it with no lock. A walk that is in the list's end as its last entry goes reads a null
// pointer (guest address 0xc), and one that is at an entry just freed writes a float into it. The two that change the
// list hold the same lock here. The third, the service's end, empties the list before it takes the callback back: here
// the callback goes first, and what the game does after that finds it gone.
//
// They run in front of the translated functions by the linker's --wrap (lp-link.sh), so the translation stays as it is.
#include <stdint.h>

#include "rc32.h"

#define SOUND_LOCK 0x1ed2814u       // Wwise's lock: what registers a callback and what calls them hold it
#define SOUND_CALLBACK 0x17cf690u   // the walk
#define UNREGISTER 0x1a43e60u       // AK::SoundEngine::UnregisterGlobalCallback (cdecl)

void w32_cs_enter(rc_ctx *c, uint32_t cs);  // win32_ksync.c
void w32_cs_leave(uint32_t cs);

void __real_F_17cf760(rc_ctx *c);  // watch (string in eax; service)
void __real_F_17cf7e0(rc_ctx *c);  // and no more
void __real_F_17cb520(rc_ctx *c);  // the service's end (service in ecx)

void __wrap_F_17cf760(rc_ctx *c) {
  w32_cs_enter(c, SOUND_LOCK);
  __real_F_17cf760(c);
  w32_cs_leave(SOUND_LOCK);
}

void __wrap_F_17cf7e0(rc_ctx *c) {
  w32_cs_enter(c, SOUND_LOCK);
  __real_F_17cf7e0(c);
  w32_cs_leave(SOUND_LOCK);
}

void __wrap_F_17cb520(rc_ctx *c) {
  const uint32_t callback = SOUND_CALLBACK;
  const uint64_t service = c->r[1];
  rc32_call(c, UNREGISTER, &callback, 1, 0, 0, 0);
  c->r[1] = service;
  __real_F_17cb520(c);
}
