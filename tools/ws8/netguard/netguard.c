// Network guard for game runs: injected with DYLD_INSERT_LIBRARIES, it keeps the
// game (and anything loaded into it) from reaching the network. The game's own
// network imports are connect, gethostbyname, sendto, socket and system (curl
// for UbiServices, Quazal over UDP, `system("open <url>")` for web pages); the
// interposed set below also covers the other common entry points of libc. It
// does not cover the resolver library (res_query), dns_sd (DNSService*) or
// CFHost: nothing of the game or the port calls them, and whatever address
// they gave would still be refused at connect and sendto.
//
//   allowed   AF_UNIX, loopback (127/8, ::1) and unspecified-destination sends
//             on already-connected sockets (their connect was checked)
//   refused   any other connect/connectx/sendto/sendmsg: -1, errno ENETUNREACH
//             (an address shorter than its family's is not local)
//             name lookups: gethostbyname*, getipnodebyname -> NULL
//             (HOST_NOT_FOUND), getaddrinfo -> EAI_NONAME, except for literal
//             loopback/localhost; the reverse ones for an address that is not
//             this machine's: gethostbyaddr -> NULL, getnameinfo answers with
//             the number and asks nobody
//             system() and popen() of a command that opens a URL (any
//             scheme://, www., or the `open` command)
//
// Every decision is logged. Environment:
//   RS_NETGUARD_LOG=<file>   log file (default: stderr)
//   RS_NETGUARD=log          log only, allow everything (to see what it tries)
//   RS_NETGUARD_BT=1         also log each refused call's backtrace; frames in
//                            the main executable are given as unslid addresses
//
// Each decision is a function of its own, rs_netguard_<name>, with the libc
// function's prototype: on macOS dyld interposes them on the game's calls; on
// iOS, where nothing can be injected, the runtime binds the Mac game's imports
// of these names to them (ios/mac/rc_ios_bind.c), the app calls
// rs_netguard_init once RS_NETGUARD_LOG is set (no constructor there), and
// system() and popen(), which iOS doesn't have, refuse every command. On iOS
// rs_netguard_socket also logs each socket made (allowed: what it reaches is
// checked at connect and sendto).
#include <TargetConditionals.h>
#include <arpa/inet.h>
#include <dlfcn.h>
#include <execinfo.h>
#include <mach-o/dyld.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "../../../shims/include/interpose.h"
#if TARGET_OS_IPHONE
#define INTERPOSE(replacement, replacee)  // bound by the runtime instead (ios/mac/rc_ios_bind.c)
#else
#define INTERPOSE RS_INTERPOSE
#endif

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

#if !TARGET_OS_IPHONE
__attribute__((constructor))
#endif
void rs_netguard_init(void) {
    clock_gettime(CLOCK_MONOTONIC, &g_t0);
    const char *m = getenv("RS_NETGUARD");
    g_log_only = m && !strcmp(m, "log");
    const char *p = getenv("RS_NETGUARD_LOG");
    if (p && *p) g_log = fopen(p, "a");
    logf_("I netguard pid=%d mode=%s", getpid(), g_log_only ? "log-only" : "block");
}

// Returns 1 for destinations that stay on this machine.
static int is_local(const struct sockaddr *sa, socklen_t len, char *desc, size_t dsz) {
    if (!sa) { snprintf(desc, dsz, "(none)"); return 1; }
    // The caller's length is what the kernel reads: nothing past it is looked at here (a path that fills
    // sun_path has no NUL), and an address too short for its family is not taken as local.
    if (len < offsetof(struct sockaddr, sa_data)) { snprintf(desc, dsz, "address of %u bytes", (unsigned)len); return 0; }
    switch (sa->sa_family) {
    case AF_UNIX: {
        size_t at = offsetof(struct sockaddr_un, sun_path);
        snprintf(desc, dsz, "unix:%.*s", len > at ? (int)(len - at) : 0, ((const struct sockaddr_un *)sa)->sun_path);
        return 1;
    }
    case AF_INET: {
        const struct sockaddr_in *in = (const void *)sa;
        if (len < sizeof *in) { snprintf(desc, dsz, "inet address of %u bytes", (unsigned)len); return 0; }
        char a[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &in->sin_addr, a, sizeof a);
        snprintf(desc, dsz, "%s:%u", a, ntohs(in->sin_port));
        return (ntohl(in->sin_addr.s_addr) >> 24) == 127;
    }
    case AF_INET6: {
        const struct sockaddr_in6 *in6 = (const void *)sa;
        if (len < sizeof *in6) { snprintf(desc, dsz, "inet6 address of %u bytes", (unsigned)len); return 0; }
        char a[INET6_ADDRSTRLEN];
        inet_ntop(AF_INET6, &in6->sin6_addr, a, sizeof a);
        snprintf(desc, dsz, "[%s]:%u", a, ntohs(in6->sin6_port));
        if (IN6_IS_ADDR_LOOPBACK(&in6->sin6_addr)) return 1;
        if (IN6_IS_ADDR_V4MAPPED(&in6->sin6_addr)) return in6->sin6_addr.s6_addr[12] == 127;
        return 0;
    }
    default:
        snprintf(desc, dsz, "family %d", sa->sa_family);
        return 0;
    }
}

// Backtrace of the current call, main-image frames unslid (0x100000000-based).
static void log_bt(void) {
    static int on = -1;
    if (on < 0) on = getenv("RS_NETGUARD_BT") && *getenv("RS_NETGUARD_BT") == '1';
    if (!on) return;
    void *f[32];
    int n = backtrace(f, 32);
    intptr_t slide = _dyld_get_image_vmaddr_slide(0);
    for (int i = 2; i < n; i++) {
        Dl_info di = {0};  // a frame in no image (translated code keeps no frame pointer chain) leaves it so
        const char *img = dladdr(f[i], &di) && di.dli_fname ? strrchr(di.dli_fname, '/') : NULL;
        if (di.dli_fbase && di.dli_fbase == _dyld_get_image_header(0))
            logf_("    #%d main 0x%lx", i - 2, (unsigned long)((uintptr_t)f[i] - slide));
        else
            logf_("    #%d %s %s+0x%lx", i - 2, img ? img + 1 : "?", di.dli_sname ? di.dli_sname : "",
                  di.dli_saddr ? (unsigned long)((char *)f[i] - (char *)di.dli_saddr) : 0ul);
    }
}

static int check(const char *what, const struct sockaddr *sa, socklen_t len, void *caller) {
    char d[256];
    int local = is_local(sa, len, d, sizeof d);
    if (local) return 1;
    logf_("%s %s %s caller=%p", g_log_only ? "W" : "B", what, d, caller);
    log_bt();
    if (g_log_only) return 1;
    errno = ENETUNREACH;
    return 0;
}

int rs_netguard_connect(int fd, const struct sockaddr *sa, socklen_t len) {
    if (!check("connect", sa, len, __builtin_return_address(0))) return -1;
    return connect(fd, sa, len);
}
INTERPOSE(rs_netguard_connect, connect);

int rs_netguard_connectx(int fd, const sa_endpoints_t *ep, sae_associd_t aid, unsigned int flags,
                       const struct iovec *iov, unsigned int iovcnt, size_t *len, sae_connid_t *cid) {
    if (ep && !check("connectx", ep->sae_dstaddr, ep->sae_dstaddrlen, __builtin_return_address(0))) return -1;
    return connectx(fd, ep, aid, flags, iov, iovcnt, len, cid);
}
INTERPOSE(rs_netguard_connectx, connectx);

ssize_t rs_netguard_sendto(int fd, const void *buf, size_t n, int flags, const struct sockaddr *to,
                         socklen_t tolen) {
    if (to && !check("sendto", to, tolen, __builtin_return_address(0))) return -1;
    return sendto(fd, buf, n, flags, to, tolen);
}
INTERPOSE(rs_netguard_sendto, sendto);

ssize_t rs_netguard_sendmsg(int fd, const struct msghdr *m, int flags) {
    if (m && m->msg_name && !check("sendmsg", m->msg_name, m->msg_namelen, __builtin_return_address(0))) return -1;
    return sendmsg(fd, m, flags);
}
INTERPOSE(rs_netguard_sendmsg, sendmsg);

// --- name lookups ----------------------------------------------------------------
static int local_name(const char *name) {
    if (!name) return 1;  // getaddrinfo(NULL, port): a local bind address
    if (!strcmp(name, "localhost")) return 1;
    struct in_addr a4;
    struct in6_addr a6;
    if (inet_pton(AF_INET, name, &a4) == 1) return (ntohl(a4.s_addr) >> 24) == 127;
    if (inet_pton(AF_INET6, name, &a6) == 1) return IN6_IS_ADDR_LOOPBACK(&a6);
    return 0;
}

static int lookup_allowed(const char *what, const char *name, void *caller) {
    if (local_name(name)) return 1;
    logf_("%s %s \"%s\" caller=%p", g_log_only ? "W" : "B", what, name, caller);
    log_bt();
    return g_log_only;
}

struct hostent *rs_netguard_gethostbyname(const char *name) {
    if (!lookup_allowed("gethostbyname", name, __builtin_return_address(0))) { h_errno = HOST_NOT_FOUND; return NULL; }
    return gethostbyname(name);
}
INTERPOSE(rs_netguard_gethostbyname, gethostbyname);

struct hostent *rs_netguard_gethostbyname2(const char *name, int af) {
    if (!lookup_allowed("gethostbyname2", name, __builtin_return_address(0))) { h_errno = HOST_NOT_FOUND; return NULL; }
    return gethostbyname2(name, af);
}
INTERPOSE(rs_netguard_gethostbyname2, gethostbyname2);

int rs_netguard_getaddrinfo(const char *node, const char *serv, const struct addrinfo *hints,
                          struct addrinfo **res) {
    if (!lookup_allowed("getaddrinfo", node, __builtin_return_address(0))) return EAI_NONAME;
    return getaddrinfo(node, serv, hints, res);
}
INTERPOSE(rs_netguard_getaddrinfo, getaddrinfo);

// The older lookup by name, and the reverse lookups: an address that is not this machine's is not asked about.
struct hostent *rs_netguard_getipnodebyname(const char *name, int af, int flags, int *err) {
    if (!lookup_allowed("getipnodebyname", name, __builtin_return_address(0))) {
        if (err) *err = HOST_NOT_FOUND;
        return NULL;
    }
    return getipnodebyname(name, af, flags, err);
}
INTERPOSE(rs_netguard_getipnodebyname, getipnodebyname);

static int local_addr(int af, const void *addr, socklen_t len, char *desc, size_t dsz) {
    snprintf(desc, dsz, "family %d", af);
    if (!addr) return 0;
    if (af == AF_INET && len >= sizeof(struct in_addr)) {
        inet_ntop(AF_INET, addr, desc, (socklen_t)dsz);
        return *(const uint8_t *)addr == 127;
    }
    if (af == AF_INET6 && len >= sizeof(struct in6_addr)) {
        const struct in6_addr *a6 = addr;
        inet_ntop(AF_INET6, addr, desc, (socklen_t)dsz);
        return IN6_IS_ADDR_LOOPBACK(a6) || (IN6_IS_ADDR_V4MAPPED(a6) && a6->s6_addr[12] == 127);
    }
    return 0;
}

struct hostent *rs_netguard_gethostbyaddr(const void *addr, socklen_t len, int af) {
    char d[INET6_ADDRSTRLEN + 16];
    if (!local_addr(af, addr, len, d, sizeof d)) {
        logf_("%s gethostbyaddr %s caller=%p", g_log_only ? "W" : "B", d, __builtin_return_address(0));
        log_bt();
        if (!g_log_only) { h_errno = HOST_NOT_FOUND; return NULL; }
    }
    return gethostbyaddr(addr, len, af);
}
INTERPOSE(rs_netguard_gethostbyaddr, gethostbyaddr);

int rs_netguard_getnameinfo(const struct sockaddr *sa, socklen_t salen, char *host, socklen_t hostlen, char *serv,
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
    return getnameinfo(sa, salen, host, hostlen, serv, servlen, flags);
}
INTERPOSE(rs_netguard_getnameinfo, getnameinfo);

// --- shell-outs that open web pages (system("open http://...")) -----------------
#if TARGET_OS_IPHONE
// iOS runs no other program: every command is refused (and logged), as if the shell couldn't run it.
int rs_netguard_system(const char *cmd) {
    logf_("B system \"%s\" caller=%p", cmd ? cmd : "(null)", __builtin_return_address(0));
    log_bt();
    return 127 << 8;
}

FILE *rs_netguard_popen(const char *cmd, const char *mode) {
    (void)mode;
    logf_("B popen \"%s\" caller=%p", cmd ? cmd : "(null)", __builtin_return_address(0));
    log_bt();
    errno = EACCES;
    return NULL;
}
#else
// A URL of any scheme (steam://, ftp://), a bare www. address, or the `open` command, which takes a bare address
// or a file that is a link to one.
static int opens_url(const char *cmd) {
    if (!cmd) return 0;
    if (strstr(cmd, "://") || strstr(cmd, "www.")) return 1;
    for (const char *p = cmd; (p = strstr(p, "open")); p += 4) {
        int starts = p == cmd || strchr(" \t;&|(/'\"", p[-1]) != NULL;
        if (starts && (p[4] == ' ' || p[4] == '\t')) return 1;
    }
    return 0;
}

int rs_netguard_system(const char *cmd) {
    if (opens_url(cmd)) {
        logf_("%s system \"%s\" caller=%p", g_log_only ? "W" : "B", cmd, __builtin_return_address(0));
        if (!g_log_only) return 127 << 8;  // as if the shell couldn't run it
    }
    return system(cmd);
}
INTERPOSE(rs_netguard_system, system);

FILE *rs_netguard_popen(const char *cmd, const char *mode) {
    if (opens_url(cmd)) {
        logf_("%s popen \"%s\" caller=%p", g_log_only ? "W" : "B", cmd, __builtin_return_address(0));
        if (!g_log_only) { errno = EACCES; return NULL; }
    }
    return popen(cmd, mode);
}
INTERPOSE(rs_netguard_popen, popen);
#endif

// Sockets are allowed (where they send is checked); on iOS, where the runtime binds the game's socket import here,
// each one is logged. Not interposed on macOS.
int rs_netguard_socket(int domain, int type, int protocol) {
    int fd = socket(domain, type, protocol);
    logf_("I socket domain=%d type=%d protocol=%d -> %d caller=%p", domain, type, protocol, fd,
          __builtin_return_address(0));
    return fd;
}
