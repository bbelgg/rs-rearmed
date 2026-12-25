// Vulkan core: when it can't go on. A graphics card that is lost (its driver was reset, it hung) takes the game's pictures
// with it, and one that is out of memory may have none for a frame's own. Then the game ends, with a line in the log that
// says why, and its next start draws with OpenGL and says so. The one after that tries Vulkan again. The same goes for a
// run that had no memory left for some of its pictures and went on without them.
//
// What carries the word from one start to the next is a line in a file of the home, vulkan-stopped (LP_HOME, Learn & Play's
// own part of it, or RS_NATIVE_HOME; without a home, a test's or a tool's, there is none). It is read and removed as Vulkan is asked for.
#include "vk_internal.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool rsm_stop_file(char *path, size_t n) {
    const char *home = getenv("LP_HOME");
    home = home && *home ? home : getenv("RS_NATIVE_HOME");
    return home && *home && snprintf(path, n, "%s/vulkan-stopped", home) < (int)n;
}

static bool rsm_stop_note(const char *why) {
    char path[4096];
    FILE *f = rsm_stop_file(path, sizeof path) ? fopen(path, "w") : NULL;
    if (!f)
        return false;
    bool ok = fprintf(f, "%s\n", why) > 0;
    return !fclose(f) && ok;
}

void rsm_stop(const char *fmt, ...) {
    static _Atomic int first;
    char why[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, sizeof why, fmt, ap);
    va_end(ap);
    if (atomic_fetch_add(&first, 1))
        for (;;)
            pause();  // (another thread has said it, and ends the process)
    rsm_log("%s: the game can't go on%s", why, rsm_stop_note(why) ? ", and its next start draws with OpenGL" : "");
    abort();
}

void rsm_no_room(const char *fmt, ...) {
    static _Atomic int told;
    char what[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(what, sizeof what, fmt, ap);
    va_end(ap);
    if (atomic_fetch_add(&told, 1))
        return;
    rsm_log("the graphics card has no memory left for %s: the game goes on without%s", what,
            rsm_stop_note("the graphics card ran out of memory") ? ", and its next start draws with OpenGL" : "");
}

// The word a run left behind, once: NULL, there is none. (Whoever asks again in this process gets the same answer.)
const char *rsm_stopped(void) {
    static char why[200];
    static int asked;
    char path[4096];
    if (!asked++ && rsm_stop_file(path, sizeof path)) {
        FILE *f = fopen(path, "r");
        if (f) {
            if (!fgets(why, sizeof why, f))
                snprintf(why, sizeof why, "it doesn't say why");
            fclose(f);
            unlink(path);
            for (char *c = why; *c; c++)
                if (!isprint((unsigned char)*c))
                    *c = 0;
        }
    }
    return *why ? why : NULL;
}
