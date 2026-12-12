// The network guard's rules, one source for its two forms: the Mac's libnetguard (netguard.c, injected with
// DYLD_INSERT_LIBRARIES; on iOS the same file, its functions bound to the game's imports by the runtime) and the Linux
// program's (netguard_linux.c, linked into it). What stays on this machine, which names may be looked up, and which
// commands open a web page. Each form decides with these and logs the same way.
#ifndef RS_NETGUARD_RULES_H
#define RS_NETGUARD_RULES_H

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>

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
#ifdef __linux__
    // Linux's own: a netlink socket talks to the kernel (the C library's interface list, udev's device events). An
    // unspecified address (AF_UNSPEC) is no destination here: connect's disconnect is allowed by the Linux form's
    // connect alone, and a send's is read as the kernel reads it (netguard_linux.c).
    case AF_NETLINK:
        snprintf(desc, dsz, "netlink");
        return 1;
#endif
    default:
        snprintf(desc, dsz, "family %d", sa->sa_family);
        return 0;
    }
}

#ifdef __linux__
// The families of socket that cannot leave this machine, the only ones the Linux program's system-call filter lets
// be made (netguard_linux.c: rs_netguard_filter), in it and in every program it starts: is_local's own, AF_UNIX and
// netlink. An IP socket is refused when it is made, so loopback is too there; packet, vsock and the rest likewise.
static const int netguard_local_families[] = {AF_UNIX, AF_NETLINK};

static int local_family(int family) {
    for (size_t i = 0; i < sizeof netguard_local_families / sizeof *netguard_local_families; i++)
        if (netguard_local_families[i] == family) return 1;
    return 0;
}
#endif

// A name that is this machine's: no name (a local bind address), localhost, or a literal loopback address. Any other
// literal address is refused too, though turning it into an address sends nothing (AI_NUMERICHOST or not): what the
// caller means to do with it would be refused at connect anyway, and the log names it at the first sign.
static int local_name(const char *name) {
    if (!name) return 1;  // getaddrinfo(NULL, port): a local bind address
    if (!strcmp(name, "localhost")) return 1;
    struct in_addr a4;
    struct in6_addr a6;
    if (inet_pton(AF_INET, name, &a4) == 1) return (ntohl(a4.s_addr) >> 24) == 127;
    if (inet_pton(AF_INET6, name, &a6) == 1) return IN6_IS_ADDR_LOOPBACK(&a6);
    return 0;
}

// An address of this machine, for the reverse lookups.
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

// A command that opens a web page: a URL of any scheme (steam://, ftp://), a bare www. address, or the `open`
// command, which takes a bare address or a file that is a link to one; on Linux also xdg-open and kde-open. (iOS's
// guard has no use for it: it runs no other program, and refuses every command.)
#ifdef __linux__
#define NETGUARD_OPEN_STARTS " \t;&|(/'\"-"
#else
#define NETGUARD_OPEN_STARTS " \t;&|(/'\""
#endif
__attribute__((unused)) static int opens_url(const char *cmd) {
    if (!cmd) return 0;
    if (strstr(cmd, "://") || strstr(cmd, "www.")) return 1;
    for (const char *p = cmd; (p = strstr(p, "open")); p += 4) {
        int starts = p == cmd || strchr(NETGUARD_OPEN_STARTS, p[-1]) != NULL;
        if (starts && (p[4] == ' ' || p[4] == '\t')) return 1;
    }
    return 0;
}

#endif
