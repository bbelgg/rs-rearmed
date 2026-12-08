// The network guard on Linux: the Mac's libnetguard (netguard.c) with the same rules (netguard_rules.h), linked into
// the program instead of injected. The program exports its functions (-rdynamic), so the C library's names below are
// found in it first by every library loaded into the process, a mod above all, and each calls the C library's own
// after the check (RTLD_NEXT). The game's own network imports are refused before they get here (linux/darwin/dw_net.c).
// What the Mac's does not cover, this does not either: a raw system call, or the resolver's own library.
//
//   allowed   AF_UNIX, loopback (127/8, ::1), netlink (the kernel) and unspecified-destination sends on sockets
//             already connected (their connect was checked)
//   refused   any other connect/sendto/sendmsg/sendmmsg: -1, errno ENETUNREACH
//             name lookups: gethostbyname*, getaddrinfo (EAI_NONAME), except literal loopback and localhost; the
//             reverse ones for an address that is not this machine's (getnameinfo answers with the number)
//             system() and popen() of a command that opens a web page
//
// Every refusal is logged. Environment, as the Mac's:
//   RS_NETGUARD_LOG=<file>   log file (rs_netguard_start's default; else stderr)
//   RS_NETGUARD=log          log only, allow everything (to see what something tries)
//   RS_NETGUARD_BT=1         also log each refused call's backtrace
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <execinfo.h>
#include <netdb.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "netguard_rules.h"

void rs_netguard_start(const char *default_log);

static FILE *g_log;
static int g_log_only;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct timespec g_t0;

static void logf_(const char *fmt, ...) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    long ms = (t.tv_sec - g_t0.tv_sec) * 1000 + (t.tv_nsec - g_t0.tv_nsec) / 1000000;
    pthread_mutex_lock(&g_lock);
    FILE *f = g_log ? g_log : stderr;
    fprintf(f, "%7ld ", ms);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fflush(f);
    pthread_mutex_unlock(&g_lock);
}

__attribute__((constructor)) static void netguard_init(void) {
    clock_gettime(CLOCK_MONOTONIC, &g_t0);
    const char *m = getenv("RS_NETGUARD");
    g_log_only = m && !strcmp(m, "log");
}

// The log file and the line that says the guard is on, once the program knows its home (RS_NETGUARD_LOG wins). Until
// then a refusal goes to stderr.
void rs_netguard_start(const char *default_log) {
    const char *p = getenv("RS_NETGUARD_LOG");
    if (!(p && *p)) p = default_log;
    if (p && *p && !g_log) g_log = fopen(p, "a");
    logf_("I netguard pid=%d mode=%s", getpid(), g_log_only ? "log-only" : "block");
}

static void log_bt(void) {
    static int on = -1;
    if (on < 0) on = getenv("RS_NETGUARD_BT") && *getenv("RS_NETGUARD_BT") == '1';
    if (!on) return;
    void *f[32];
    int n = backtrace(f, 32);
    for (int i = 2; i < n; i++) {
        Dl_info di = {0};  // the game's image is no library: its frames are its own addresses (it is never moved)
        const char *img = dladdr(f[i], &di) && di.dli_fname ? strrchr(di.dli_fname, '/') : NULL;
        if (!di.dli_fname)
            logf_("    #%d 0x%lx", i - 2, (unsigned long)(uintptr_t)f[i]);
        else
            logf_("    #%d %s %s+0x%lx", i - 2, img ? img + 1 : di.dli_fname, di.dli_sname ? di.dli_sname : "",
                  di.dli_saddr ? (unsigned long)((char *)f[i] - (char *)di.dli_saddr) : 0ul);
    }
}

// The C library's own function of that name, the next one after this program's.
#define REAL(name) real_##name()
#define DEFINE_REAL(ret, name, params) \
    static ret(*real_##name(void)) params { \
        static ret(*fn) params; \
        ret(*f) params = __atomic_load_n(&fn, __ATOMIC_ACQUIRE); \
        if (!f) { \
            f = (ret(*) params)dlsym(RTLD_NEXT, #name); \
            __atomic_store_n(&fn, f, __ATOMIC_RELEASE); \
        } \
        return f; \
    }

static int check(const char *what, const struct sockaddr *sa, socklen_t len, void *caller) {
    char d[256];
    if (is_local(sa, len, d, sizeof d)) return 1;
    logf_("%s %s %s caller=%p", g_log_only ? "W" : "B", what, d, caller);
    log_bt();
    if (g_log_only) return 1;
    errno = ENETUNREACH;
    return 0;
}

DEFINE_REAL(int, connect, (int, const struct sockaddr *, socklen_t))
int connect(int fd, const struct sockaddr *sa, socklen_t len) {
    if (!check("connect", sa, len, __builtin_return_address(0))) return -1;
    return REAL(connect)(fd, sa, len);
}

DEFINE_REAL(ssize_t, sendto, (int, const void *, size_t, int, const struct sockaddr *, socklen_t))
ssize_t sendto(int fd, const void *buf, size_t n, int flags, const struct sockaddr *to, socklen_t tolen) {
    if (to && !check("sendto", to, tolen, __builtin_return_address(0))) return -1;
    return REAL(sendto)(fd, buf, n, flags, to, tolen);
}

DEFINE_REAL(ssize_t, sendmsg, (int, const struct msghdr *, int))
ssize_t sendmsg(int fd, const struct msghdr *m, int flags) {
    if (m && m->msg_name && !check("sendmsg", m->msg_name, m->msg_namelen, __builtin_return_address(0))) return -1;
    return REAL(sendmsg)(fd, m, flags);
}

// Linux's several at once: refused whole when any of them goes out of this machine.
DEFINE_REAL(int, sendmmsg, (int, struct mmsghdr *, unsigned int, int))
int sendmmsg(int fd, struct mmsghdr *v, unsigned int n, int flags) {
    for (unsigned int i = 0; v && i < n; i++)
        if (v[i].msg_hdr.msg_name &&
            !check("sendmmsg", v[i].msg_hdr.msg_name, v[i].msg_hdr.msg_namelen, __builtin_return_address(0)))
            return -1;
    return REAL(sendmmsg)(fd, v, n, flags);
}

// --- name lookups -------------------------------------------------------------------------------------------------
static int lookup_allowed(const char *what, const char *name, void *caller) {
    if (local_name(name)) return 1;
    logf_("%s %s \"%s\" caller=%p", g_log_only ? "W" : "B", what, name, caller);
    log_bt();
    return g_log_only;
}

DEFINE_REAL(struct hostent *, gethostbyname, (const char *))
struct hostent *gethostbyname(const char *name) {
    if (!lookup_allowed("gethostbyname", name, __builtin_return_address(0))) { h_errno = HOST_NOT_FOUND; return NULL; }
    return REAL(gethostbyname)(name);
}

DEFINE_REAL(struct hostent *, gethostbyname2, (const char *, int))
struct hostent *gethostbyname2(const char *name, int af) {
    if (!lookup_allowed("gethostbyname2", name, __builtin_return_address(0))) { h_errno = HOST_NOT_FOUND; return NULL; }
    return REAL(gethostbyname2)(name, af);
}

// (glibc's reentrant forms: the answer is in *result, NULL when none; the return is an error number, 0 for "not found")
DEFINE_REAL(int, gethostbyname_r, (const char *, struct hostent *, char *, size_t, struct hostent **, int *))
int gethostbyname_r(const char *name, struct hostent *ret, char *buf, size_t len, struct hostent **result, int *err) {
    if (!lookup_allowed("gethostbyname_r", name, __builtin_return_address(0))) {
        if (result) *result = NULL;
        if (err) *err = HOST_NOT_FOUND;
        return 0;
    }
    return REAL(gethostbyname_r)(name, ret, buf, len, result, err);
}

DEFINE_REAL(int, gethostbyname2_r, (const char *, int, struct hostent *, char *, size_t, struct hostent **, int *))
int gethostbyname2_r(const char *name, int af, struct hostent *ret, char *buf, size_t len, struct hostent **result,
                     int *err) {
    if (!lookup_allowed("gethostbyname2_r", name, __builtin_return_address(0))) {
        if (result) *result = NULL;
        if (err) *err = HOST_NOT_FOUND;
        return 0;
    }
    return REAL(gethostbyname2_r)(name, af, ret, buf, len, result, err);
}

DEFINE_REAL(int, getaddrinfo, (const char *, const char *, const struct addrinfo *, struct addrinfo **))
int getaddrinfo(const char *node, const char *serv, const struct addrinfo *hints, struct addrinfo **res) {
    if (!lookup_allowed("getaddrinfo", node, __builtin_return_address(0))) return EAI_NONAME;
    return REAL(getaddrinfo)(node, serv, hints, res);
}

DEFINE_REAL(struct hostent *, gethostbyaddr, (const void *, socklen_t, int))
struct hostent *gethostbyaddr(const void *addr, socklen_t len, int af) {
    char d[INET6_ADDRSTRLEN + 16];
    if (!local_addr(af, addr, len, d, sizeof d)) {
        logf_("%s gethostbyaddr %s caller=%p", g_log_only ? "W" : "B", d, __builtin_return_address(0));
        log_bt();
        if (!g_log_only) { h_errno = HOST_NOT_FOUND; return NULL; }
    }
    return REAL(gethostbyaddr)(addr, len, af);
}

DEFINE_REAL(int, gethostbyaddr_r, (const void *, socklen_t, int, struct hostent *, char *, size_t, struct hostent **,
                                   int *))
int gethostbyaddr_r(const void *addr, socklen_t alen, int af, struct hostent *ret, char *buf, size_t len,
                    struct hostent **result, int *err) {
    char d[INET6_ADDRSTRLEN + 16];
    if (!local_addr(af, addr, alen, d, sizeof d)) {
        logf_("%s gethostbyaddr_r %s caller=%p", g_log_only ? "W" : "B", d, __builtin_return_address(0));
        log_bt();
        if (!g_log_only) {
            if (result) *result = NULL;
            if (err) *err = HOST_NOT_FOUND;
            return 0;
        }
    }
    return REAL(gethostbyaddr_r)(addr, alen, af, ret, buf, len, result, err);
}

DEFINE_REAL(int, getnameinfo, (const struct sockaddr *, socklen_t, char *, socklen_t, char *, socklen_t, int))
int getnameinfo(const struct sockaddr *sa, socklen_t salen, char *host, socklen_t hostlen, char *serv,
                socklen_t servlen, int flags) {
    char d[256];
    if (host && hostlen && !(flags & NI_NUMERICHOST) && !is_local(sa, salen, d, sizeof d)) {
        logf_("%s getnameinfo %s caller=%p", g_log_only ? "W" : "B", d, __builtin_return_address(0));
        log_bt();
        if (!g_log_only) {
            if (flags & NI_NAMEREQD) return EAI_NONAME;
            flags |= NI_NUMERICHOST;
        }
    }
    return REAL(getnameinfo)(sa, salen, host, hostlen, serv, servlen, flags);
}

// --- shell-outs that open web pages (xdg-open https://...) ---------------------------------------------------------
DEFINE_REAL(int, system, (const char *))
int system(const char *cmd) {
    if (opens_url(cmd)) {
        logf_("%s system \"%s\" caller=%p", g_log_only ? "W" : "B", cmd, __builtin_return_address(0));
        if (!g_log_only) return 127 << 8;  // as if the shell couldn't run it
    }
    return REAL(system)(cmd);
}

DEFINE_REAL(FILE *, popen, (const char *, const char *))
FILE *popen(const char *cmd, const char *mode) {
    if (opens_url(cmd)) {
        logf_("%s popen \"%s\" caller=%p", g_log_only ? "W" : "B", cmd, __builtin_return_address(0));
        if (!g_log_only) { errno = EACCES; return NULL; }
    }
    return REAL(popen)(cmd, mode);
}
