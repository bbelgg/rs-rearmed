// Which libraries asked the render API (rs_render.h) for a texture: two mods that change the same one are named in the
// log, once a pair, as the last to change it wins and neither can see the other.
#ifndef RS_TEX_WHO_H
#define RS_TEX_WHO_H

#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static inline void rs_tex_who(int w, int h, uint64_t hash, const void *caller) {
    static struct { uint64_t hash; int w, h; const void *base; } seen[64];
    static int n;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    Dl_info me = {0}, was = {0};
    if (!caller || !dladdr(caller, &me) || !me.dli_fbase || (!w && !h))
        return;
    pthread_mutex_lock(&lock);
    int known = 0;
    const void *other = NULL;
    for (int k = 0; k < n; k++) {
        if (seen[k].hash != hash || seen[k].w != w || seen[k].h != h)
            continue;
        if (seen[k].base == me.dli_fbase)
            known = 1;
        else if (!other)
            other = seen[k].base;
    }
    if (!known && n < 64) {
        seen[n].hash = hash, seen[n].w = w, seen[n].h = h;
        seen[n++].base = me.dli_fbase;
        if (other && dladdr(other, &was) && was.dli_fname) {
            const char *a = strrchr(was.dli_fname, '/'), *b = strrchr(me.dli_fname, '/');
            fprintf(stderr, "[render] %s and %s both change the game's %dx%d texture %016llx: the last to change it wins\n",
                    a ? a + 1 : was.dli_fname, b ? b + 1 : me.dli_fname, w, h, (unsigned long long)hash);
        }
    }
    pthread_mutex_unlock(&lock);
}

#endif
