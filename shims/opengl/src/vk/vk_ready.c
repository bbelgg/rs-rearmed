// Vulkan core: pipelines made before they are drawn with.
//
// A pipeline is made from a pair of shaders and the state they are drawn with, and costs 3 to 6 ms, 30 at worst: a
// frame that needs three new ones is late. The driver keeps what it has made (on Linux on the disk as well), so the
// ones a run will need are made once at its start, off the game's thread, and the first draw finds them there. Three
// things say which:
//   - known_pipelines.tsv, built in: the pipelines the games were seen to draw with. A line has the hashes of the two
//     shaders' GLSL and the state, nothing of a game's own; linux/record_pipelines.py adds to it
//   - <dir>/shaders.glsl, the games' shaders themselves, which the setup takes from the player's own files
//     (linux/install/rs_shaders.py). Without it only what the next one has can be made
//   - <dir>/pipelines.txt, what earlier runs drew with that the list hasn't got. It is written by this file
// The helpers of vk_cache.c do it whenever no shader is waited for. What is still missing when a draw comes is made there
// and then, as ever, and noted for the next start. After the pipelines come the shaders of the rest of the games' programs,
// which have no state to go by: into SPIR-V alone, on one thread, once.
//
// <dir> is the shader cache's (vk_cache.c), and RS_METAL_CACHE_STATS=1 has the log name each pipeline made in play.
// RS_VK_READY_FIRST=1, for tests: no draw comes before all of it is done.
#include "vk_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    RSM_OWN_MOST = 1000,        // lines kept of what runs drew with: the latest
    RSM_DEPTH_STENCIL = 1,      // rsm_known::k.depth_fmt: the card's own format of depth with stencil
    RSM_GLSL_MOST = 64 << 20,
};
static const char kOwnHead[] = "RSVKPIPE1", kGlslHead[] = "RSVKGLSL1\n";

// The list built in, as it is in the source
__asm__(".section .rodata\n.globl rsm_known_text\n.hidden rsm_known_text\nrsm_known_text:\n.incbin \"" RSM_KNOWN_LIST
        "\"\n.byte 0\n.previous\n");
extern const char rsm_known_text[] __attribute__((visibility("hidden")));

typedef struct {
    uint64_t src;  // the hash of its GLSL as the game's side gives it (rsm_source_hash)
    uint64_t key;  // rsm_module::key: the name of its SPIR-V; 0: not known yet
    const char *text;  // that GLSL, in g.glsl; NULL: it isn't there
    bool fragment;
    int state;  // RSM_R_*
    int n_tex, n_attribs;  // -1: not known
    VkShaderModule mod;
} rsm_shade;

typedef struct {
    uint64_t vs, fs;  // rsm_shade::src
    rsm_pkey k;       // vs, fs and samples 0: whether a pass has MSAA follows from the player's setting and the window
} rsm_known;
typedef struct {
    rsm_known what;
    uint64_t vkey, fkey;
    int state;
    uint8_t made;    // the sample counts it was made for, a bit each (1, 2, 4, 8)
    bool own, used;  // own: not in the list built in; used: in this run
} rsm_line;

enum { RSM_R_TODO, RSM_R_BUSY, RSM_R_DONE, RSM_R_CANT };
enum { RSM_G_OFF, RSM_G_OPEN, RSM_G_LIST, RSM_G_REST };

// Under g_mu, but for what a helper has taken (RSM_R_BUSY)
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_some = PTHREAD_COND_INITIALIZER;
static struct {
    RSMContext *ctx;
    int phase, busy;
    char *glsl;
    RSM_ARRAY(rsm_shade *) shades;  // (pointers: the array may grow while a helper has one)
    RSM_ARRAY(rsm_line) lines;
    rsm_map by_src, by_what;        // -> index + 1
    uint32_t next;                  // the first line nobody has taken
    uint32_t rest;                  // the first of the shaders left
    bool dirty, rest_done;
    int made_spirv;                 // shaders of the lines that weren't on the disk
    int n_ready;
    double begun, ms;
} g;

// --- Lines ----------------------------------------------------------------------------------------------------
static int rsm_line_write(char *s, size_t n, const rsm_known *w) {
    const rsm_pkey *k = &w->k;
    int at = snprintf(s, n, "%016" PRIx64 " %016" PRIx64 " %d %d %d,%d,%d,%d,%d,%d,%d %d %d %u %u %d %x", w->vs, w->fs,
                      k->topology, k->n_tex, k->blend, k->src_rgb, k->dst_rgb, k->eq_rgb, k->src_a, k->dst_a, k->eq_a,
                      k->color_mask, k->alpha_func + 8 * k->cut, k->color_fmt, k->depth_fmt, k->lines, k->instanced);
    for (int i = 0; i < RSM_MAX_ATTRIBS && k->fmt[i]; i++)
        at += snprintf(s + at, n - (size_t)at, " %d/%d", k->fmt[i], k->stride[i]);
    return at;
}

static bool rsm_line_read(const char *s, rsm_known *w) {
    unsigned v[15];
    int end = 0;
    memset(w, 0, sizeof *w);
    if (sscanf(s, "%16" SCNx64 " %16" SCNx64 " %u %u %u,%u,%u,%u,%u,%u,%u %u %u %u %u %u %x%n", &w->vs, &w->fs, &v[0],
               &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11], &v[12], &v[13], &v[14],
               &end) != 17 ||
        !end)
        return false;
    rsm_pkey *k = &w->k;
    k->topology = (uint8_t)v[0], k->n_tex = (uint8_t)v[1], k->blend = (uint8_t)v[2];
    k->src_rgb = (uint8_t)v[3], k->dst_rgb = (uint8_t)v[4], k->eq_rgb = (uint8_t)v[5];
    k->src_a = (uint8_t)v[6], k->dst_a = (uint8_t)v[7], k->eq_a = (uint8_t)v[8];
    k->color_mask = (uint8_t)v[9], k->alpha_func = v[10] & 7, k->cut = (uint8_t)(v[10] >> 3 & 3), k->color_fmt = v[11], k->depth_fmt = v[12];
    k->lines = (uint8_t)v[13], k->instanced = (uint16_t)v[14];
    if (v[0] > VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN || v[1] > RSM_MAX_UNITS || v[2] > 1 || v[5] > VK_BLEND_OP_MAX ||
        v[8] > VK_BLEND_OP_MAX || v[9] > 15 || v[10] > 8 * RSV_CUT_LIGHT + 7 || v[13] > 1 || v[14] > 0xFFFF)
        return false;
    for (int i = 3; i < 8; i++)
        if (i != 5 && v[i] > VK_BLEND_FACTOR_SRC_ALPHA_SATURATE)
            return false;
    s += end;
    for (int i = 0; *s == ' '; i++, s += end) {
        unsigned fmt, stride;
        if (i == RSM_MAX_ATTRIBS || sscanf(s, " %u/%u%n", &fmt, &stride, &end) != 2 || !fmt || fmt > RSM_VF_LAST ||
            stride > 2048)
            return false;
        k->fmt[i] = (uint8_t)fmt, k->stride[i] = (uint16_t)stride;
    }
    return *s == 0 || *s == '\n' || *s == '\r';
}

uint64_t rsm_source_hash(const char *src) {
    size_t n = strlen(src);
    while (n && src[n - 1] == '\n')  // (one more or less makes no other shader)
        n--;
    return rsm_hash(src, n);
}

static rsm_shade *rsm_shade_of(uint64_t src, bool fragment) {
    uint64_t at = rsm_map_get(&g.by_src, &src);
    if (at)
        return g.shades.v[at - 1];
    rsm_shade *s = calloc(1, sizeof *s);
    if (!s)
        abort();
    *s = (rsm_shade){.src = src, .fragment = fragment, .n_tex = -1, .n_attribs = -1};
    *rsm_push(&g.shades) = s;
    rsm_map_put(&g.by_src, &src, g.shades.n);
    return s;
}

static rsm_line *rsm_line_add(const rsm_known *w, bool own, uint64_t vkey, uint64_t fkey) {
    if (rsm_map_get(&g.by_what, w))
        return NULL;
    rsm_line *l = rsm_push(&g.lines);
    *l = (rsm_line){.what = *w, .own = own, .vkey = vkey, .fkey = fkey};
    if (w->k.cut && !rsm_hdr_level)  // (a run with HDR drew with it, and one with HDR may again)
        l->state = RSM_R_CANT;
    rsm_map_put(&g.by_what, w, g.lines.n);
    return l;
}

// --- Files ----------------------------------------------------------------------------------------------------
static char *rsm_slurp(const char *path, size_t most, size_t *n) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    char *b = NULL;
    if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && (size_t)st.st_size <= most &&
        (b = malloc((size_t)st.st_size + 1))) {
        size_t at = 0;
        for (ssize_t r; at < (size_t)st.st_size && (r = read(fd, b + at, (size_t)st.st_size - at)) > 0;)
            at += (size_t)r;
        b[at] = 0;
        *n = at;
    }
    if (fd >= 0)
        close(fd);
    return b;
}

// The games' shaders: after the head for each a line "v" or "f" and its length, and then its text and a line's end
static void rsm_glsl_open(const char *path) {
    size_t n = 0, head = sizeof kGlslHead - 1;
    char *b = rsm_slurp(path, RSM_GLSL_MOST, &n), *p = b ? b + head : NULL, *end = b ? b + n : NULL;
    if (!b || n < head || memcmp(b, kGlslHead, head)) {
        free(b);
        return;
    }
    while (p < end) {
        char kind = *p, *q = NULL;
        unsigned long len = (kind == 'v' || kind == 'f') && p[1] == ' ' ? strtoul(p + 2, &q, 10) : 0;
        if (!len || *q != '\n' || len >= (size_t)(end - q - 1) || q[1 + len] != '\n') {
            rsm_log("%s is damaged after %zu shaders: the rest of it isn't used", path, (size_t)g.shades.n);
            unlink(path);  // (the next start makes it again: linux/install/rs_shaders.py)
            break;
        }
        q[1 + len] = 0;
        rsm_shade *s = rsm_shade_of(rsm_source_hash(q + 1), kind == 'f');
        s->text = q + 1;
        p = q + 1 + len + 1;
    }
    g.glsl = b;
}

static void rsm_own_path(char *path, size_t n) { snprintf(path, n, "%s/pipelines.txt", rsm_cache_dir()); }

static void rsm_own_open(void) {
    char path[3200];
    size_t n = 0;
    uint64_t check = 0;
    int at = 0;
    rsm_own_path(path, sizeof path);
    char *b = rsm_slurp(path, 4 << 20, &n);
    // (a hash of the lines in its head: what isn't as it was written isn't used)
    if (b && !strncmp(b, kOwnHead, sizeof kOwnHead - 1) &&
        sscanf(b + sizeof kOwnHead - 1, " %16" SCNx64 "\n%n", &check, &at) == 1 && at) {
        char *p = b + sizeof kOwnHead - 1 + at;
        if (rsm_hash(p, strlen(p)) == check)
            for (; *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : p + strlen(p)) {
                rsm_known w;
                uint64_t v, f;
                int end = 0;
                if (sscanf(p, "%16" SCNx64 " %16" SCNx64 " %n", &v, &f, &end) == 2 && end && rsm_line_read(p + end, &w))
                    rsm_line_add(&w, true, v, f);
            }
        else
            rsm_log("%s is damaged: it isn't used", path);
    }
    free(b);
}

// (under g_mu; the file's text, for rsm_ready_save) What this run drew with first, then what was there
static char *rsm_own_text(void) {
    size_t cap = 4096, n = 0;
    char *b = malloc(cap);
    int lines = 0;
    for (int pass = 0; b && pass < 2; pass++)
        for (uint32_t i = 0; i < g.lines.n && lines < RSM_OWN_MOST; i++) {
            const rsm_line *l = &g.lines.v[i];
            if (!l->own || l->used == (bool)pass)
                continue;
            if (cap - n < 1024 && !(b = realloc(b, cap *= 2)))
                abort();
            n += (size_t)sprintf(b + n, "%016" PRIx64 " %016" PRIx64 " ", l->vkey, l->fkey);
            n += (size_t)rsm_line_write(b + n, cap - n, &l->what);
            b[n++] = '\n';
            lines++;
        }
    if (b)
        b[n] = 0;
    return b;
}

static void rsm_own_save(char *text) {  // (TEXT goes)
    char path[3200], tmp[3300], head[64];
    rsm_own_path(path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.%ld.tmp", path, (long)getpid());
    int n = snprintf(head, sizeof head, "%s %016" PRIx64 "\n", kOwnHead, rsm_hash(text, strlen(text)));
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    bool ok = fd >= 0 && rsm_write_all(fd, head, (size_t)n) && rsm_write_all(fd, text, strlen(text));
    if (fd >= 0)
        ok &= !close(fd);
    if (!ok || rename(tmp, path)) {
        rsm_log("%s couldn't be written (%s): a pipeline new to this run is made in play again", path, strerror(errno));
        unlink(tmp);
    }
    free(text);
}

// --- What a helper does ----------------------------------------------------------------------------------------
static void rsm_lists_open(void) {  // (under g_mu)
    char path[3200];
    g.phase = RSM_G_LIST;
    g.begun = rsm_now_ms();
    snprintf(path, sizeof path, "%s/shaders.glsl", rsm_cache_dir());
    rsm_glsl_open(path);
    rsm_own_open();  // (first, as they are this player's)
    for (const char *p = rsm_known_text; *p;) {
        rsm_known w;
        const char *e = strchr(p, '\n');
        if (*p != '#' && rsm_line_read(p, &w) && rsm_map_get(&g.by_src, &w.vs) && rsm_map_get(&g.by_src, &w.fs))
            rsm_line_add(&w, false, 0, 0);
        p = e ? e + 1 : p + strlen(p);
    }
    // With HDR the back buffer has half floats, and with Real glow most of what the stage is drawn into (vk_hdr.c). Which
    // of the list's pipelines draw there a line doesn't say.
    for (uint32_t i = 0, n = rsm_hdr_level ? g.lines.n : 0; i < n; i++) {
        rsm_known w = g.lines.v[i].what;
        if (w.k.color_fmt != VK_FORMAT_R8G8B8A8_UNORM && w.k.color_fmt != VK_FORMAT_B8G8R8A8_UNORM)
            continue;
        w.k.color_fmt = VK_FORMAT_R16G16B16A16_SFLOAT;
        for (int cut = RSV_CUT_WHITE; cut <= (rsm_hdr_level > 1 ? RSV_CUT_LIGHT : RSV_CUT_WHITE); cut++) {
            w.k.cut = (uint8_t)cut;
            if (rsm_map_get(&g.by_src, &w.vs) && rsm_map_get(&g.by_src, &w.fs))
                rsm_line_add(&w, false, 0, 0);
        }
    }
}

// S's SPIR-V, on the disk from now on if it wasn't; and MODULE: made. PARTNER: a shader it is linked with, or NULL
static bool rsm_shade_make(rsm_shade *s, const rsm_shade *partner, uint64_t key, bool module) {
    rsv_spirv *r = calloc(1, sizeof *r);
    if (!r)
        abort();
    char *text = NULL, *err = NULL;
    rsv_places places;
    int kept = 0;
    if (s->text) {
        const char *other = partner && partner->text ? partner->text : "";
        if (rsv_varyings(s->fragment ? other : s->text, s->fragment ? s->text : other, &places))
            text = rsv_glsl(s->text, s->fragment, &places, r, &err);
        key = text ? rsm_module_key(text, s->fragment) : 0;
        s->n_tex = s->fragment ? r->n_samplers : -1, s->n_attribs = s->fragment ? -1 : r->n_attribs;
    }
    s->key = key;
    bool ok = key && rsm_spirv(key, text, s->fragment, r, &kept, &err);
    if (ok && module) {
        VkShaderModuleCreateInfo ci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = r->bytes, .pCode = r->code};
        ok = !vk.vkCreateShaderModule(rsv.dev, &ci, NULL, &s->mod);
    }
    if (ok && kept <= 0 && module)
        __atomic_add_fetch(&g.made_spirv, 1, __ATOMIC_RELAXED);
    free(text);
    free(err);
    rsv_spirv_free(r);
    return ok;
}

// (under g_mu, let go for the work) S as a module; false: it can't be had
static bool rsm_shade_ready(rsm_shade *s, const rsm_shade *partner, uint64_t key) {
    while (s->state == RSM_R_BUSY)
        pthread_cond_wait(&g_some, &g_mu);
    if (s->state == RSM_R_TODO) {
        s->state = RSM_R_BUSY;
        pthread_mutex_unlock(&g_mu);
        bool ok = rsm_shade_make(s, partner, key, true);
        pthread_mutex_lock(&g_mu);
        s->state = ok ? RSM_R_DONE : RSM_R_CANT;
        pthread_cond_broadcast(&g_some);
    }
    return s->state == RSM_R_DONE;
}

static void rsm_line_make(uint32_t i) {  // (under g_mu, as above; the line is the caller's)
    rsm_line l = g.lines.v[i];
    rsm_shade *v = rsm_shade_of(l.what.vs, false), *f = rsm_shade_of(l.what.fs, true);
    bool ok = rsm_shade_ready(v, f, l.vkey) && rsm_shade_ready(f, v, l.fkey);
    rsm_pkey k = l.what.k;
    int n = 0;
    while (n < RSM_MAX_ATTRIBS && k.fmt[n])
        n++;
    // (what the state says of the shaders has to be so, whatever wrote the line)
    ok = ok && (v->n_attribs < 0 || v->n_attribs == n) && (f->n_tex < 0 || f->n_tex == k.n_tex);
    uint8_t made = 0;
    if (ok) {
        k.depth_fmt = k.depth_fmt == RSM_DEPTH_STENCIL ? (uint32_t)rsv.depth_stencil : k.depth_fmt;
        pthread_mutex_unlock(&g_mu);
        ok = (!k.color_fmt || rsv_format_can((VkFormat)k.color_fmt, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) &&
             (!k.depth_fmt || rsv_format_can((VkFormat)k.depth_fmt, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT));
        // (and with MSAA for a pass that has it: rsm_pass_targets says which those are)
        int counts[2] = {1, k.color_fmt && k.depth_fmt ? rsm_samples(true) : 1};
        for (int c = 0; c < 2 && ok; c++) {
            if (made & counts[c])
                continue;
            k.samples = (uint8_t)counts[c];
            VkPipeline p = rsm_make(g.ctx, &k, v->mod, f->mod);
            ok = p;
            made |= p ? (uint8_t)counts[c] : 0;
            if (p)  // (what the driver made of it stays in the context's pipeline cache)
                vk.vkDestroyPipeline(rsv.dev, p, NULL);
        }
        pthread_mutex_lock(&g_mu);
    }
    g.lines.v[i].made = made;
    g.lines.v[i].state = made ? RSM_R_DONE : RSM_R_CANT;
    g.n_ready += ok;
}

static void rsm_shades_gone(void) {  // (the modules; what else is known of them stays)
    for (uint32_t i = 0; i < g.shades.n; i++) {
        if (g.shades.v[i]->mod)
            vk.vkDestroyShaderModule(rsv.dev, g.shades.v[i]->mod, NULL);
        g.shades.v[i]->mod = VK_NULL_HANDLE;
    }
}

static void rsm_all_done(void) {  // (under g_mu) Nothing is left to be made: what was read from the disk for it goes
    g.phase = RSM_G_OFF;
    for (uint32_t i = 0; i < g.shades.n; i++)
        g.shades.v[i]->text = NULL;
    free(g.glsl);
    g.glsl = NULL;
    pthread_cond_broadcast(&g_some);
}

static bool rsm_rest_there(bool make) {  // the file that says all shaders of this shaders.glsl are SPIR-V
    char path[3300];
    struct stat st;
    snprintf(path, sizeof path, "%s/shaders.glsl", rsm_cache_dir());
    if (stat(path, &st))
        return true;
    snprintf(path, sizeof path, "%s/all-%llx-%llx.spv", rsm_spirv_dir(), (unsigned long long)st.st_size,
             (unsigned long long)st.st_mtime);
    int fd = open(path, (make ? O_WRONLY | O_CREAT : O_RDONLY) | O_CLOEXEC, 0644);
    if (fd >= 0)
        close(fd);
    return fd >= 0;
}

bool rsm_ready_step(int *more) {
    bool did = false;
    pthread_mutex_lock(&g_mu);
    if (g.phase == RSM_G_OPEN) {
        rsm_lists_open();
        *more = g.lines.n > 100 ? 100 : (int)g.lines.n;
        did = true;
    } else if (g.phase == RSM_G_LIST) {
        while (g.next < g.lines.n && g.lines.v[g.next].state != RSM_R_TODO)
            g.next++;
        if (g.next < g.lines.n) {
            uint32_t i = g.next++;
            g.lines.v[i].state = RSM_R_BUSY;
            g.busy++;
            rsm_line_make(i);
            g.busy--;
            pthread_cond_broadcast(&g_some);
            did = true;
        } else if (!g.busy) {
            g.ms = rsm_now_ms() - g.begun;
            if (g.lines.n)
                rsm_log("%d of %u known pipelines made ready in %.1f s", g.n_ready, g.lines.n, g.ms / 1e3);
            rsm_shades_gone();
            // (a shader of the list that had to be made: another player's files, or another version of what makes them)
            did = g.glsl && (g.made_spirv || !rsm_rest_there(false));
            if (did)
                g.phase = RSM_G_REST;
            else
                rsm_all_done();
        }
    } else if (g.phase == RSM_G_REST && !g.busy) {  // (one helper alone: nobody waits for these)
        while (g.rest < g.shades.n && (g.shades.v[g.rest]->state != RSM_R_TODO || !g.shades.v[g.rest]->text))
            g.rest++;
        if (g.rest < g.shades.n) {
            rsm_shade *s = g.shades.v[g.rest++];
            g.busy++;
            s->state = RSM_R_BUSY;
            pthread_mutex_unlock(&g_mu);
            bool ok = rsm_shade_make(s, NULL, 0, false);
            pthread_mutex_lock(&g_mu);
            s->state = ok ? RSM_R_DONE : RSM_R_CANT;
            g.busy--;
            pthread_cond_broadcast(&g_some);
        } else {
            rsm_rest_there(true);
            rsm_all_done();
        }
        did = true;
    }
    pthread_mutex_unlock(&g_mu);
    return did;
}

bool rsm_ready_save(void) {
    pthread_mutex_lock(&g_mu);
    char *text = g.dirty ? rsm_own_text() : NULL;
    g.dirty = false;
    pthread_mutex_unlock(&g_mu);
    if (text)
        rsm_own_save(text);
    return text;
}

// --- For the contexts --------------------------------------------------------------------------------------------
void rsm_ready_open(RSMContext *ctx) {
    // (without the state that can be set with a draw every pipeline has more in it than a line says)
    if (!*rsm_cache_dir() || !rsv.eds)
        return;
    pthread_mutex_lock(&g_mu);
    if (!g.ctx) {
        memset(&g, 0, sizeof g);
        rsm_map_init(&g.by_src, sizeof(uint64_t));
        rsm_map_init(&g.by_what, sizeof(rsm_known));
        g.ctx = ctx;
        g.phase = RSM_G_OPEN;
    }
    pthread_mutex_unlock(&g_mu);
    rsm_helpers_wake(1);
    const char *first = getenv("RS_VK_READY_FIRST");
    if (!first || strcmp(first, "1"))
        return;
    pthread_mutex_lock(&g_mu);
    while (g.phase != RSM_G_OFF)
        pthread_cond_wait(&g_some, &g_mu);
    pthread_mutex_unlock(&g_mu);
}

void rsm_ready_close(RSMContext *ctx) {
    pthread_mutex_lock(&g_mu);
    if (g.ctx != ctx) {
        pthread_mutex_unlock(&g_mu);
        return;
    }
    g.phase = RSM_G_OFF;
    while (g.busy)
        pthread_cond_wait(&g_some, &g_mu);
    char *text = g.dirty ? rsm_own_text() : NULL;
    rsm_shades_gone();
    for (uint32_t i = 0; i < g.shades.n; i++)
        free(g.shades.v[i]);
    free(g.shades.v), free(g.lines.v), free(g.glsl);
    rsm_map_free(&g.by_src), rsm_map_free(&g.by_what);
    g.ctx = NULL;
    pthread_mutex_unlock(&g_mu);
    if (text)
        rsm_own_save(text);
}

bool rsm_ready_ask(RSMContext *ctx, const rsm_module *vs, const rsm_module *fs, const rsm_pkey *k) {
    if (g.ctx != ctx)  // (set as a context is made and as it goes)
        return false;
    rsm_known w = {.vs = vs->src, .fs = fs->src, .k = *k};
    char line[512];
    w.k.depth_fmt = k->depth_fmt == (uint32_t)rsv.depth_stencil ? RSM_DEPTH_STENCIL : k->depth_fmt;
    rsm_line_write(line, sizeof line, &w);
    if (!rsm_line_read(line, &w))  // (as a file's line gives it, to the byte)
        return false;
    pthread_mutex_lock(&g_mu);
    if (g.phase == RSM_G_OPEN)  // (no helper has come to it: the first frame of a run)
        rsm_lists_open();
    uint64_t at = rsm_map_get(&g.by_what, &w);
    bool known = at, ready = false, wake = false;
    if (!known && !rsm_line_add(&w, true, vs->key, fs->key))
        abort();
    at = known ? at : g.lines.n;
    if (known) {
        if (g.lines.v[at - 1].state == RSM_R_TODO)  // no helper has begun it: the draw makes it
            g.lines.v[at - 1].state = RSM_R_CANT;
        while (g.lines.v[at - 1].state == RSM_R_BUSY)
            pthread_cond_wait(&g_some, &g_mu);
        ready = g.lines.v[at - 1].state == RSM_R_DONE && g.lines.v[at - 1].made & k->samples;
    }
    rsm_line *l = &g.lines.v[at - 1];
    if (!known || (l->own && (l->vkey != vs->key || l->fkey != fs->key)))  // (another converter's: from now on this one's)
        g.dirty = wake = true;
    l->used = true;
    l->vkey = vs->key;
    l->fkey = fs->key;
    if (!known)
        l->state = RSM_R_CANT;
    if (!ready && rsm_stats()) {
        bool pair = false;
        for (uint32_t i = 0; i < g.lines.n && !pair; i++)
            pair = i + 1 != at && g.lines.v[i].what.vs == w.vs && g.lines.v[i].what.fs == w.fs;
        rsm_log("frame %llu, a pipeline is made in play: %s: %s", (unsigned long long)ctx->frame,
                known ? "known, but not made ready"
                : pair ? "a state its program isn't known in"
                       : "of a program that isn't known", line);
    }
    pthread_mutex_unlock(&g_mu);
    if (wake)
        rsm_helpers_wake(1);
    return ready;
}
