// The network guard on Linux: the Mac's libnetguard (netguard.c) with the same rules (netguard_rules.h), linked into
// the program instead of injected. The program exports its functions (-rdynamic), so the C library's names below are
// found in it first by every library loaded into the process, a mod above all, and each calls the C library's own
// after the check (RTLD_NEXT). The game's own network imports are refused before they get here (linux/darwin/dw_net.c).
// What the Mac's does not cover, a raw system call and a program the game or a mod starts, Linux's system-call filter
// does (rs_netguard_filter, below): from main's start, no socket but a local one is made in the process or in any
// program it starts.
//
//   allowed   AF_UNIX, loopback (127/8, ::1), netlink (the kernel) and unspecified-destination sends on sockets
//             already connected (their connect was checked); connect to AF_UNSPEC, a disconnect
//   refused   any other connect/sendto/sendmsg/sendmmsg: -1, errno ENETUNREACH (a send's AF_UNSPEC address is
//             judged as each address the kernel can read it as: IPv4, and IPv6 from 24 bytes)
//             name lookups: gethostbyname*, getaddrinfo (EAI_NONAME), except literal loopback and localhost; the
//             reverse ones for an address that is not this machine's (getnameinfo answers with the number)
//             system() and popen() of a command that opens a web page
//   and, with the filter on: socket() of any family but AF_UNIX and netlink, loopback IP included: -1, errno EACCES
//
// Every refusal is logged. Environment, as the Mac's:
//   RS_NETGUARD_LOG=<file>   log file (rs_netguard_start's default; else stderr)
//   RS_NETGUARD=log          log only, allow everything (to see what something tries)
//   RS_NETGUARD_BT=1         also log each refused call's backtrace
#define _GNU_SOURCE
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif
#include <dlfcn.h>
#include <errno.h>
#include <execinfo.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <netdb.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "netguard_rules.h"

void rs_netguard_start(const char *default_log);
int rs_netguard_filter(void);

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

#if defined(__ANDROID__) && __ANDROID_API__ < 33
// bionic has backtrace from Android 13: the unwinder's own, as it has it
#include <unwind.h>
struct bt { void **at; int n, max; };
static _Unwind_Reason_Code bt_frame(struct _Unwind_Context *c, void *arg) {
    struct bt *b = arg;
    if (b->n == b->max) return _URC_END_OF_STACK;
    b->at[b->n++] = (void *)_Unwind_GetIP(c);
    return _URC_NO_REASON;
}
static int backtrace(void **at, int max) {
    struct bt b = {at, 0, max};
    _Unwind_Backtrace(bt_frame, &b);
    return b.n;
}
#endif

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

// --- the system-call filter -------------------------------------------------------------------------------------
// What the forms below can't see: a system call made without the C library (a mod's own, or io_uring's), and a
// program the game or a mod starts (curl, a script, a mod's helper), which has the C library's own functions and no
// guard. A seccomp filter, set by main before any mod loads, holds for every thread and every program started from
// then on: socket() makes only the families that stay on this machine (netguard_rules.h: unix and netlink), so IP,
// loopback included, packet, vsock and the rest are refused when the socket is made; io_uring, which can make a
// socket of its own, is not there; a call of another ABI (i386's int 0x80, x32's numbers) is refused whole. A refusal
// is an error, EACCES (io_uring's ENOSYS, as from a kernel without it, so a library goes on without), never the end
// of the process. A filter needs no_new_privs, which a program started from then keeps: a setuid program, or one
// with file capabilities, runs with the user's own. With RS_NETGUARD=log the same calls go through and the kernel
// logs them (the audit log). socket() through the C library is refused first by its form below, with a log line.
#ifndef SECCOMP_RET_LOG
#define SECCOMP_RET_LOG 0x7ffc0000u
#endif
#ifndef __NR_io_uring_setup
#define __NR_io_uring_setup 425
#endif
#if defined(__x86_64__)
#define NETGUARD_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define NETGUARD_ARCH AUDIT_ARCH_AARCH64
#endif
static int g_filter;  // 1 once the filter is on

// 0 with the filter on, or -1 with a line in the log (the process goes on with the forms below alone)
int rs_netguard_filter(void) {
#ifdef NETGUARD_ARCH
#if defined(__ANDROID__) && defined(__aarch64__)
    // Android's emulator on an x86-64 PC runs arm64 code by translating it, and hands its system calls to its own
    // x86-64 kernel: there the filter would find every call another ABI's and refuse them all
    char abi[PROP_VALUE_MAX] = "";
    __system_property_get("ro.product.cpu.abi", abi);
    if (!strncmp(abi, "x86", 3)) {
      logf_("I netguard filter not set: arm64 code translated on an x86 system (%s), whose kernel sees its own calls",
            abi);
      return -1;
    }
#endif
    enum { LOCAL = sizeof netguard_local_families / sizeof *netguard_local_families };
    const uint32_t refuse = g_log_only ? SECCOMP_RET_LOG : SECCOMP_RET_ERRNO | EACCES;
    struct sock_filter f[12 + LOCAL];
    int n = 0;
#define PUT(insn) (f[n++] = (struct sock_filter)insn)
    PUT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)));
    PUT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NETGUARD_ARCH, 1, 0));
    PUT(BPF_STMT(BPF_RET | BPF_K, refuse));  // another ABI's call
    PUT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)));
#ifdef __x86_64__
    PUT(BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000u, 0, 1));  // x32's numbers (__X32_SYSCALL_BIT)
    PUT(BPF_STMT(BPF_RET | BPF_K, refuse));
#endif
    PUT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_io_uring_setup, 0, 1));
    PUT(BPF_STMT(BPF_RET | BPF_K, g_log_only ? SECCOMP_RET_LOG : SECCOMP_RET_ERRNO | ENOSYS));
    PUT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_socket, 0, LOCAL + 2));  // any other call: allowed
    PUT(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[0])));  // the family (an int: the low half)
    for (int i = 0; i < LOCAL; i++) PUT(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (uint32_t)netguard_local_families[i], LOCAL - i, 0));
    PUT(BPF_STMT(BPF_RET | BPF_K, refuse));
    PUT(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
#undef PUT
    struct sock_fprog prog = {(unsigned short)n, f};
    // Every thread there is already (TSYNC) as well as this one, and so every thread and program started after
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) ||
        syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &prog)) {
        logf_("I netguard filter not set (%s): a raw system call and a program started from this one are not covered",
              strerror(errno));
        return -1;
    }
    __atomic_store_n(&g_filter, 1, __ATOMIC_RELEASE);
    logf_("I netguard filter pid=%d mode=%s: no socket but unix and netlink, no io_uring, here and in every program "
          "started from here%s", getpid(), g_log_only ? "log-only" : "block",
          g_log_only ? " (logged by the kernel, nothing refused)" : "");
    return 0;
#else
    logf_("I netguard filter not set: not written for this processor");
    return -1;
#endif
}

static const char *family_name(int family, char *buf, size_t n) {
    switch (family) {
    case AF_INET: return "inet";
    case AF_INET6: return "inet6";
    case AF_PACKET: return "packet";
    default: snprintf(buf, n, "family %d", family); return buf;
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

// With the filter on, a socket of a family it refuses is refused here first, so that a mod's or a library's call is in
// the log (one made without the C library, or by a program started from here, is refused by the kernel alone).
DEFINE_REAL(int, socket, (int, int, int))
int socket(int family, int type, int protocol) {
    if (__atomic_load_n(&g_filter, __ATOMIC_ACQUIRE) && !local_family(family)) {
        char b[32];
        logf_("%s socket %s caller=%p", g_log_only ? "W" : "B", family_name(family, b, sizeof b),
              __builtin_return_address(0));
        log_bt();
        if (!g_log_only) {
            errno = EACCES;
            return -1;
        }
    }
    return REAL(socket)(family, type, protocol);
}

// A send's destination, as the kernel reads it. Linux's IPv4 datagram and raw sends take an unspecified address
// (AF_UNSPEC) of an IPv4 one's size for AF_INET (net/ipv4/udp.c's udp_sendmsg, raw.c's raw_sendmsg), and an IPv6 raw
// send one of 24 bytes or more for AF_INET6 (net/ipv6/raw.c's rawv6_sendmsg), so it is local only when each reading
// its size allows is; a shorter one, like any family the rules don't know, is refused. (An IPv6 datagram send takes
// it for no address, the one its connect gave: read so, it is refused at most where the kernel would let it go.)
static int check_send(const char *what, const struct sockaddr *sa, socklen_t len, void *caller) {
    struct sockaddr_in in;
    if (len < sizeof in || sa->sa_family != AF_UNSPEC) return check(what, sa, len, caller);
    memcpy(&in, sa, sizeof in);
    in.sin_family = AF_INET;
    char d[256];
    if (len >= offsetof(struct sockaddr_in6, sin6_scope_id) &&
        is_local((const struct sockaddr *)&in, sizeof in, d, sizeof d)) {
        struct sockaddr_in6 in6 = {0};
        memcpy(&in6, sa, len < sizeof in6 ? len : sizeof in6);
        in6.sin6_family = AF_INET6;
        return check(what, (const struct sockaddr *)&in6, sizeof in6, caller);
    }
    return check(what, (const struct sockaddr *)&in, sizeof in, caller);
}

// An unspecified address dissolves a socket's association, connect's way to disconnect (inet_dgram_connect,
// __inet_stream_connect, unix_dgram_connect, netlink_connect): it goes nowhere, whatever follows the family. Only
// here: a send reads such an address otherwise (check_send).
DEFINE_REAL(int, connect, (int, const struct sockaddr *, socklen_t))
int connect(int fd, const struct sockaddr *sa, socklen_t len) {
    int disconnect = sa && len >= offsetof(struct sockaddr, sa_data) && sa->sa_family == AF_UNSPEC;
    if (!disconnect && !check("connect", sa, len, __builtin_return_address(0))) return -1;
    return REAL(connect)(fd, sa, len);
}

DEFINE_REAL(ssize_t, sendto, (int, const void *, size_t, int, const struct sockaddr *, socklen_t))
ssize_t sendto(int fd, const void *buf, size_t n, int flags, const struct sockaddr *to, socklen_t tolen) {
    if (to && !check_send("sendto", to, tolen, __builtin_return_address(0))) return -1;
    return REAL(sendto)(fd, buf, n, flags, to, tolen);
}

DEFINE_REAL(ssize_t, sendmsg, (int, const struct msghdr *, int))
ssize_t sendmsg(int fd, const struct msghdr *m, int flags) {
    if (m && m->msg_name && !check_send("sendmsg", m->msg_name, m->msg_namelen, __builtin_return_address(0)))
        return -1;
    return REAL(sendmsg)(fd, m, flags);
}

// Linux's several at once: refused whole when any of them goes out of this machine.
#ifdef __ANDROID__
#define MMSG const struct mmsghdr  // (bionic's prototypes: this one's, and getnameinfo's sizes below)
#define NAME_LEN size_t
#else
#define MMSG struct mmsghdr
#define NAME_LEN socklen_t
#endif
DEFINE_REAL(int, sendmmsg, (int, MMSG *, unsigned int, int))
int sendmmsg(int fd, MMSG *v, unsigned int n, int flags) {
    for (unsigned int i = 0; v && i < n; i++)
        if (v[i].msg_hdr.msg_name &&
            !check_send("sendmmsg", v[i].msg_hdr.msg_name, v[i].msg_hdr.msg_namelen, __builtin_return_address(0)))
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

DEFINE_REAL(int, getnameinfo, (const struct sockaddr *, socklen_t, char *, NAME_LEN, char *, NAME_LEN, int))
int getnameinfo(const struct sockaddr *sa, socklen_t salen, char *host, NAME_LEN hostlen, char *serv,
                NAME_LEN servlen, int flags) {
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
