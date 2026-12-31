// Vulkan core: shaders made ready off the game's thread, and kept on disk.
//
// glslang takes 4 to 5 ms for a shader, and a game links some hundred programs in a run. So linking a program only queues
// what it hasn't met yet, for up to 8 helper threads ("rs.vk.shaders", shared by the contexts, gone when there is nothing
// left to do). The first draw with a program waits for its two shaders, or makes one itself that no helper has begun.
//
// On disk each shader is a file of its own, <dir>/spirv<format>-<glslang's version>/<hash>.spv: a head that says what
// it is, and the SPIR-V. Whatever is wrong with one costs nothing but the time to make the shader again:
//   - it is written under another name and renamed, so no other process ever sees half of one
//   - its head has the length and a hash of what follows, and the length and a second hash of the text it was made of.
//     One that doesn't fit (cut off, damaged, another shader's) isn't used, and a good one takes its place
//   - another format or another glslang has another folder; the old ones go. So does a file nobody has used for 90 days
//   - a folder that can't be written is the same as none
//
//   RS_METAL_CACHE=0              nothing is kept
//   RS_METAL_CACHE_DIR=<d>        where; else cache/vulkan in the home (LP_HOME, Learn & Play's own part of it, or
//                                 RS_NATIVE_HOME), else nothing is kept (a test, a tool)
//   RS_METAL_CACHE_STATS=1        a line of counts as a context goes, and one for each pipeline made in play
//   RS_MTL_COMPILE_THREADS=<n>    so many helpers at most (else the processors less 2, 2 to 8); 0: none, all is made at
//                                 the link
#include "vk_internal.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum {
    RSM_SPIRV_FORMAT = 1,  // one more with a change of the head, or of what rsv_compile asks glslang for
    RSM_SPIRV_MOST = 4 << 20,
    RSM_KEEP_DAYS = 90,
};

typedef struct {
    char magic[8];
    uint32_t bytes;     // of the SPIR-V after this
    uint32_t text_len;  // of the text it was made of
    uint64_t text;      // that text by another hash than the file's name
    uint64_t check;     // of the SPIR-V
} rsm_spv_head;
static const char kMagic[8] = {'R', 'S', 'V', 'K', 'S', 'P', 'V', '1'};

// --- Files -------------------------------------------------------------------------------------------
static char g_base[2048], g_mine[64], g_dir[2200];  // the last is the other two; empty: nothing is kept
static void rsm_files_open(void);

const char *rsm_cache_dir(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, rsm_files_open);
    return *g_dir ? g_base : "";
}
const char *rsm_spirv_dir(void) { return g_dir; }

static uint64_t rsm_other_hash(const char *s, size_t n) {  // (FNV-1a)
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (uint8_t)s[i]) * 1099511628211ull;
    return h;
}

static bool rsm_ends(const char *s, const char *with) {
    size_t n = strlen(s), k = strlen(with);
    return n >= k && !strcmp(s + n - k, with);
}

// DIR's files that are ours and older than AGE seconds; and the folder, when nothing is left in it and AGE is 0.
static void rsm_dir_clean(const char *dir, double age) {
    DIR *d = opendir(dir);
    if (!d)
        return;
    time_t now = time(NULL);
    for (struct dirent *e; (e = readdir(d));) {
        bool tmp = rsm_ends(e->d_name, ".tmp");
        struct stat st;
        if (!(tmp || rsm_ends(e->d_name, ".spv")) || fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) ||
            !S_ISREG(st.st_mode))
            continue;
        if (difftime(now, st.st_mtime) >=
            (tmp && age > 3600 ? 3600 : age))  // (.tmp: a process that was cut off left it)
            unlinkat(dirfd(d), e->d_name, 0);
    }
    closedir(d);
    if (!age)
        rmdir(dir);
}

static bool rsm_make_dirs(char *path) {
    for (char *p = path + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            int bad = mkdir(path, 0755) && errno != EEXIST;
            *p = '/';
            if (bad)
                return false;
        }
    return !mkdir(path, 0755) || errno == EEXIST;
}

static void rsm_files_open(void) {
    const char *on = getenv("RS_METAL_CACHE"), *dir = getenv("RS_METAL_CACHE_DIR"), *home = getenv("LP_HOME");
    char version[32];
    home = home && *home ? home : getenv("RS_NATIVE_HOME");
    if ((on && !strcmp(on, "0")) || (!(dir && *dir) && !(home && *home)))
        return;
    int n = dir && *dir ? snprintf(g_base, sizeof g_base, "%s", dir)
                        : snprintf(g_base, sizeof g_base, "%s/cache/vulkan", home);
    if (n >= (int)sizeof g_base)
        return;
    rsv_compiler(version, sizeof version);
    snprintf(g_mine, sizeof g_mine, "spirv%d-%s", RSM_SPIRV_FORMAT, version);
    snprintf(g_dir, sizeof g_dir, "%s/%s", g_base, g_mine);
    if (!rsm_make_dirs(g_dir)) {
        rsm_log("shaders aren't kept: %s can't be made (%s)", g_dir, strerror(errno));
        *g_dir = 0;
    }
}

// What is out of use goes: the first helper with nothing to do sees to it.
static void rsm_files_clean(void) {
    if (!*g_dir)
        return;
    rsm_dir_clean(g_dir, RSM_KEEP_DAYS * 86400.0);
    DIR *d = opendir(g_base);
    for (struct dirent *e; d && (e = readdir(d));) {
        char old[3072];
        int n[4], end = 0;  // (a folder named as ours are, to the letter: RS_METAL_CACHE_DIR may be anyone's)
        if (sscanf(e->d_name, "spirv%d-%d.%d.%d%n", &n[0], &n[1], &n[2], &n[3], &end) != 4 || e->d_name[end] ||
            !strcmp(e->d_name, g_mine))
            continue;
        snprintf(old, sizeof old, "%s/%s", g_base, e->d_name);
        rsm_dir_clean(old, 0);
    }
    if (d)
        closedir(d);
}

// The kept SPIR-V of TEXT (NULL: whatever it was), whose hash is KEY, into R. 1: there; 0: there is none; -1: there was a
// file, no good.
static int rsm_file_read(uint64_t key, const char *text, rsv_spirv *r) {
    char path[3200];
    snprintf(path, sizeof path, "%s/%016llx.spv", g_dir, (unsigned long long)key);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return 0;
    struct stat st;
    rsm_spv_head h;
    size_t n = text ? strlen(text) : 0;
    uint32_t *code = NULL;
    bool ok = !fstat(fd, &st) && st.st_size > (off_t)sizeof h && st.st_size <= RSM_SPIRV_MOST &&
              read(fd, &h, sizeof h) == (ssize_t)sizeof h && !memcmp(h.magic, kMagic, sizeof kMagic) &&
              (off_t)(sizeof h + h.bytes) == st.st_size && !(h.bytes & 3) && h.bytes >= 20 &&
              (!text || (h.text_len == n && h.text == rsm_other_hash(text, n))) && (code = malloc(h.bytes)) &&
              read(fd, code, h.bytes) == (ssize_t)h.bytes && rsm_hash(code, h.bytes) == h.check &&
              code[0] == 0x07230203;
    if (ok && difftime(time(NULL), st.st_mtime) > 86400)
        futimens(fd, NULL);  // (used: it stays)
    close(fd);
    if (!ok) {
        free(code);
        return -1;
    }
    r->code = code;
    r->bytes = h.bytes;
    return 1;
}

bool rsm_write_all(int fd, const void *p, size_t n) {
    for (const char *b = p; n;) {
        ssize_t w = write(fd, b, n);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return false;
        b += w;
        n -= (size_t)w;
    }
    return true;
}

static void rsm_file_write(uint64_t key, const char *text, const rsv_spirv *r) {
    char tmp[3200], path[3200];
    size_t n = strlen(text);
    rsm_spv_head h = {.bytes = (uint32_t)r->bytes,
                      .text_len = (uint32_t)n,
                      .text = rsm_other_hash(text, n),
                      .check = rsm_hash(r->code, r->bytes)};
    memcpy(h.magic, kMagic, sizeof kMagic);
    snprintf(path, sizeof path, "%s/%016llx.spv", g_dir, (unsigned long long)key);
    snprintf(tmp, sizeof tmp, "%s/%016llx.%ld.tmp", g_dir, (unsigned long long)key, (long)syscall(SYS_gettid));
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    bool ok = fd >= 0 && rsm_write_all(fd, &h, sizeof h) && rsm_write_all(fd, r->code, r->bytes);
    if (fd >= 0)
        ok &= !close(fd);
    if (ok && !rename(tmp, path))
        return;
    static _Atomic int told;
    if (!told++)
        rsm_log("a shader couldn't be kept in %s (%s): it will be made again", g_dir, strerror(errno));
    if (fd >= 0)
        unlink(tmp);
}

bool rsm_spirv(uint64_t key, const char *text, bool fragment, rsv_spirv *r, int *kept, char **err) {
    *kept = *g_dir ? rsm_file_read(key, text, r) : 0;
    bool ok = *kept > 0 || (text && rsv_compile(text, fragment, r, err));
    if (ok && *kept <= 0 && *g_dir)
        rsm_file_write(key, text, r);
    return ok;
}

uint64_t rsm_module_key(const char *text, bool fragment) {
    return rsm_hash(text, strlen(text)) ^ (fragment ? 0x5555555555555555ull : 0);
}

bool rsm_stats(void) {
    const char *e = getenv("RS_METAL_CACHE_STATS");
    return e && *e && *e != '0';
}

// --- Making one ---------------------------------------------------------------------------------------
// Under g_mu: every module's state, the queue and the counts
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_more = PTHREAD_COND_INITIALIZER, g_built = PTHREAD_COND_INITIALIZER;
static rsm_module *g_first, *g_last;
static int g_queued, g_threads, g_idle;
static bool g_closing, g_cleaned, g_ready;

// Out of the queue: a helper takes the first, a thread that waits for one takes that one
static void rsm_unqueue(rsm_module *m) {
    rsm_module *before = NULL;
    for (rsm_module *q = g_first; q; before = q, q = q->next)
        if (q == m) {
            *(before ? &before->next : &g_first) = m->next;
            if (g_last == m)
                g_last = before;
            m->next = NULL;
            g_queued--;
            return;
        }
}

static void rsm_module_build(rsm_module *m) {  // (its state is RSM_M_BUILDING, and the caller's)
    double t = rsm_now_ms();
    char *err = NULL;
    int kept;
    bool ok = rsm_spirv(m->key, m->text, m->fragment, m->refl, &kept, &err);
    if (ok) {
        VkShaderModuleCreateInfo ci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = m->refl->bytes,
                                       .pCode = m->refl->code};
        VkResult r = vk.vkCreateShaderModule(rsv.dev, &ci, NULL, &m->mod);
        if (r) {
            m->mod = VK_NULL_HANDLE;
            rsm_log("vkCreateShaderModule failed (%d)", r);
        }
        ok = !r;
    } else {
        rsm_log("a %s shader: %s\n%s", m->fragment ? "fragment" : "vertex", err ? err : "?", m->text);
    }
    free(err);
    free(m->refl->code);
    m->refl->code = NULL;
    free(m->text);
    m->text = NULL;
    rsm_end_after_me();
    t = rsm_now_ms() - t;
    pthread_mutex_lock(&g_mu);
    rsm_shader_counts *c = &m->ctx->shaders;
    c->kept += kept > 0;
    c->damaged += kept < 0;
    c->made += kept <= 0;
    c->ms += t;
    m->state = ok ? RSM_M_DONE : RSM_M_FAILED;
    pthread_cond_broadcast(&g_built);
    pthread_mutex_unlock(&g_mu);
}

static void *rsm_helper(void *arg) {
    (void)arg;
    // (at no lower priority than others: both games draw with nearly every program in the frame they link it in, so there
    // is a draw waiting for this. A busy PC would keep it waiting, and on Linux nothing lifts a thread up again)
    pthread_setname_np(pthread_self(), "rs.vk.shaders");
    pthread_mutex_lock(&g_mu);
    for (bool waited = false; !g_closing;) {
        rsm_module *m = g_first;
        if (m) {
            rsm_unqueue(m);
            m->state = RSM_M_BUILDING;
            pthread_mutex_unlock(&g_mu);
            rsm_module_build(m);
            pthread_mutex_lock(&g_mu);
            waited = false;
            continue;
        }
        // (nobody waits for one: then what later draws will need)
        int more = 0;
        pthread_mutex_unlock(&g_mu);
        bool did = rsm_ready_step(&more);
        if (did)
            rsm_end_after_me();
        if (more)
            rsm_helpers_wake(more);
        pthread_mutex_lock(&g_mu);
        if (did) {
            waited = false;
            continue;
        }
        if (g_first)
            continue;
        if (!g_cleaned) {
            g_cleaned = true;
            pthread_mutex_unlock(&g_mu);
            rsm_files_clean();
            pthread_mutex_lock(&g_mu);
            continue;
        }
        if (waited && !g_ready) {
            // (what was on the disk needed no glslang. A shader that isn't, met in play, shall not wait for its start)
            g_ready = true;
            pthread_mutex_unlock(&g_mu);
            rsv_compile_ready();
            pthread_mutex_lock(&g_mu);
            continue;
        }
        if (waited) {
            pthread_mutex_unlock(&g_mu);
            did = rsm_ready_save();
            pthread_mutex_lock(&g_mu);
            if (g_first || did)
                continue;
            break;
        }
        struct timespec until;
        clock_gettime(CLOCK_MONOTONIC, &until);
        until.tv_sec += 5;
        g_idle++;
        waited = pthread_cond_clockwait(&g_more, &g_mu, CLOCK_MONOTONIC, &until) == ETIMEDOUT;
        g_idle--;
    }
    g_threads--;
    pthread_cond_broadcast(&g_built);
    pthread_mutex_unlock(&g_mu);
    return NULL;
}

static int rsm_helpers_most(void) {
    const char *e = getenv("RS_MTL_COMPILE_THREADS");
    long n = e && *e ? atol(e) : sysconf(_SC_NPROCESSORS_ONLN) - 2;
    return e && *e ? (n < 0 ? 0 : n > 8 ? 8 : (int)n) : n < 2 ? 2 : n > 8 ? 8 : (int)n;
}

// N more things to do than there were: helpers that sleep are told, and there are more of them
static void rsm_helpers_want(int n) {
    int most = rsm_helpers_most();
    pthread_t t;
    pthread_cond_broadcast(&g_more);
    for (int i = g_idle; i < n && g_threads < most && !g_closing; i++) {
        if (!rsm_start_thread(&t, rsm_helper, NULL, true))
            break;
        g_threads++;
    }
}
void rsm_helpers_wake(int n) {
    pthread_mutex_lock(&g_mu);
    rsm_helpers_want(n);
    pthread_mutex_unlock(&g_mu);
}

// As the process ends by exit(), with a context left or a helper at work: its libraries take their things down, under
// any thread that still uses them. So what is queued stays undone, and nothing goes on until our threads are at rest.
// (The games end by _exit, and get none of this.)
static void rsm_at_end(void) {
    static bool gave_up;  // (it is called many times, see below: a thread that is stuck is waited for once)
    if (gave_up)
        return;
    pthread_mutex_lock(&g_mu);
    g_closing = true;
    pthread_cond_broadcast(&g_more);
    struct timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_sec += 2;
    while (g_threads && pthread_cond_clockwait(&g_built, &g_mu, CLOCK_MONOTONIC, &until) != ETIMEDOUT)
        ;
    gave_up = g_threads;
    pthread_mutex_unlock(&g_mu);
    gave_up |= !rsm_contexts_rest(2);
}
// What is registered last is called first, and a library makes some of its things only when they are first used, by one
// of those threads. So this is registered again after each of their first pieces of work.
void rsm_end_after_me(void) {
    static _Atomic int times;
    if (times < 40 && times++ < 40)
        atexit(rsm_at_end);
}

bool rsm_start_thread(pthread_t *t, void *(*fn)(void *), void *arg, bool detached) {
    // (the process's signals are for the threads that expect them)
    static const int kOwn[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGABRT};
    sigset_t all, was;
    sigfillset(&all);
    for (size_t i = 0; i < sizeof kOwn / sizeof *kOwn; i++)
        sigdelset(&all, kOwn[i]);
    pthread_attr_t a;
    pthread_attr_init(&a);
    if (detached)
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_sigmask(SIG_BLOCK, &all, &was);
    bool ok = !pthread_create(t, &a, fn, arg);
    pthread_sigmask(SIG_SETMASK, &was, NULL);
    pthread_attr_destroy(&a);
    return ok;
}

// --- For the contexts ----------------------------------------------------------------------------------
rsm_module *rsm_module_own(RSMContext *ctx, const char *text, bool fragment) {
    rsv_spirv *r = calloc(1, sizeof *r);
    char *t = strdup(text);
    if (!r || !t)
        abort();
    return rsm_module_new(ctx, rsm_source_hash(t), rsm_module_key(t, fragment), t, fragment, r);
}

// (TEXT and REFL are the module's from now on)
rsm_module *rsm_module_new(RSMContext *ctx, uint64_t src, uint64_t key, char *text, bool fragment, rsv_spirv *refl) {
    rsm_cache_dir();
    rsm_module *m = calloc(1, sizeof *m);
    if (!m)
        abort();
    *m = (rsm_module){.ctx = ctx,
                      .uid = ++ctx->next_module,
                      .src = src,
                      .key = key,
                      .text = text,
                      .fragment = fragment,
                      .refl = refl,
                      .state = RSM_M_QUEUED};
    int most = rsm_helpers_most();
    if (!most) {
        m->state = RSM_M_BUILDING;
        rsm_module_build(m);
        return m;
    }
    pthread_mutex_lock(&g_mu);
    if (g_last)
        g_last->next = m;
    else
        g_first = m;
    g_last = m;
    g_queued++;
    pthread_cond_signal(&g_more);
    pthread_t t;
    if (g_queued > g_idle && g_threads < most)  // (should none start, the first draw makes it)
        g_threads += rsm_start_thread(&t, rsm_helper, NULL, true);
    pthread_mutex_unlock(&g_mu);
    return m;
}

int rsm_module_state(const rsm_module *m) { return atomic_load_explicit(&m->state, memory_order_acquire); }

bool rsm_module_wait(rsm_module *m) {
    int s = rsm_module_state(m);
    if (s == RSM_M_DONE || s == RSM_M_FAILED)
        return s == RSM_M_DONE;
    double t = rsm_now_ms();
    pthread_mutex_lock(&g_mu);
    if (m->state == RSM_M_QUEUED) {
        rsm_unqueue(m);
        m->state = RSM_M_BUILDING;
        pthread_mutex_unlock(&g_mu);
        rsm_module_build(m);
        pthread_mutex_lock(&g_mu);
    }
    while (m->state == RSM_M_BUILDING)
        pthread_cond_wait(&g_built, &g_mu);
    bool ok = m->state == RSM_M_DONE;
    rsm_shader_counts *c = &m->ctx->shaders;
    t = rsm_now_ms() - t;
    c->waits++;
    c->waited_ms += t;
    c->waited_most = t > c->waited_most ? t : c->waited_most;
    pthread_mutex_unlock(&g_mu);
    return ok;
}

void rsm_module_free(rsm_module *m) {
    if (!m)
        return;
    pthread_mutex_lock(&g_mu);
    if (m->state == RSM_M_QUEUED)
        rsm_unqueue(m);
    while (m->state == RSM_M_BUILDING)
        pthread_cond_wait(&g_built, &g_mu);
    pthread_mutex_unlock(&g_mu);
    if (m->mod)
        vk.vkDestroyShaderModule(rsv.dev, m->mod, NULL);
    rsv_spirv_free(m->refl);
    free(m->text);
    free(m);
}
