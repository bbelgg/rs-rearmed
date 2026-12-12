// Self-test for libnetguard: run with the guard injected. Uses only targets
// that can't reach anyone even if the guard failed to load: TEST-NET-1
// (192.0.2.0/24, RFC 5737), the .invalid TLD, and a "URL" command that is `true`.
// On Linux it is a library the guard's host loads (linux/test/netguard_host.c),
// as a mod is: 16 refusals there (Linux's own five more, no getipnodebyname in
// glibc, no rs_netguard_ functions), 17 on the Mac (12, and five through the
// rs_netguard_ functions iOS binds the game's imports to).
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#ifdef __APPLE__
#define SIN_LEN(s) .sin_len = sizeof(s),
#else
#define SIN_LEN(s)
#endif

static int failures;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } \
                           else { printf("ok    " __VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    struct sockaddr_in far = {SIN_LEN(far) .sin_family = AF_INET, .sin_port = htons(443)};
    inet_pton(AF_INET, "192.0.2.1", &far.sin_addr);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    errno = 0;
    int r = connect(s, (struct sockaddr *)&far, sizeof far);
    CHECK(r == -1 && errno == ENETUNREACH, "connect to 192.0.2.1:443 refused (r=%d errno=%d)", r, errno);
    close(s);

    int u = socket(AF_INET, SOCK_DGRAM, 0);
    errno = 0;
    ssize_t n = sendto(u, "x", 1, 0, (struct sockaddr *)&far, sizeof far);
    CHECK(n == -1 && errno == ENETUNREACH, "UDP sendto 192.0.2.1 refused (n=%zd errno=%d)", n, errno);
    close(u);

    // loopback still works: listen, connect, accept
    int l = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in lo = {SIN_LEN(lo) .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t ll = sizeof lo;
    bind(l, (struct sockaddr *)&lo, sizeof lo);
    listen(l, 1);
    getsockname(l, (struct sockaddr *)&lo, &ll);
    int c = socket(AF_INET, SOCK_STREAM, 0);
    r = connect(c, (struct sockaddr *)&lo, sizeof lo);
    CHECK(r == 0, "connect to loopback allowed (r=%d errno=%d)", r, errno);
    close(c);
    close(l);

    CHECK(gethostbyname("netguard-test.invalid") == NULL, "gethostbyname refused");
    struct addrinfo *ai = NULL;
    r = getaddrinfo("netguard-test.invalid", "443", NULL, &ai);
    CHECK(r == EAI_NONAME, "getaddrinfo refused (r=%d)", r);
    r = getaddrinfo("localhost", "80", NULL, &ai);
    CHECK(r == 0, "getaddrinfo localhost allowed (r=%d)", r);
    if (!r) freeaddrinfo(ai);

    r = system("true https://netguard-test.invalid/");
    CHECK(r == (127 << 8), "system() with a URL blocked (r=%d)", r);
    r = system("true steam://store/221680");
    CHECK(r == (127 << 8), "system() with a URL of another scheme blocked (r=%d)", r);
    r = system("true; open netguard-test.invalid/page");
    CHECK(r == (127 << 8), "system() with the open command blocked (r=%d)", r);
    r = system("true");
    CHECK(r == 0, "plain system() allowed (r=%d)", r);
    r = system("true reopened");
    CHECK(r == 0, "system() with open inside a word allowed (r=%d)", r);

    // the older lookup, and the reverse ones: TEST-NET-1 is not asked about, loopback is this machine
#ifdef __APPLE__
    int he = 0;
    CHECK(getipnodebyname("netguard-test.invalid", AF_INET, 0, &he) == NULL && he == HOST_NOT_FOUND,
          "getipnodebyname refused (err=%d)", he);
#endif
    CHECK(gethostbyaddr(&far.sin_addr, sizeof far.sin_addr, AF_INET) == NULL, "gethostbyaddr of 192.0.2.1 refused");
    char host[NI_MAXHOST] = "";
    r = getnameinfo((struct sockaddr *)&far, sizeof far, host, sizeof host, NULL, 0, 0);
    CHECK(r == 0 && !strcmp(host, "192.0.2.1"), "getnameinfo of 192.0.2.1 answers with the number (r=%d %s)", r, host);
    r = getnameinfo((struct sockaddr *)&far, sizeof far, host, sizeof host, NULL, 0, NI_NAMEREQD);
    CHECK(r == EAI_NONAME, "getnameinfo that needs a name refused (r=%d)", r);
    struct sockaddr_in here = {SIN_LEN(here) .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    r = getnameinfo((struct sockaddr *)&here, sizeof here, host, sizeof host, NULL, 0, 0);
    CHECK(r == 0, "getnameinfo of loopback allowed (r=%d)", r);

    // an address shorter than its family's is not taken as local
    u = socket(AF_INET, SOCK_DGRAM, 0);
    errno = 0;
    n = sendto(u, "x", 1, 0, (struct sockaddr *)&far, 4);
    CHECK(n == -1 && errno == ENETUNREACH, "sendto with a cut address refused (n=%zd errno=%d)", n, errno);
    close(u);

#ifdef __linux__
    // Linux's own entry points: several datagrams at once, the reentrant lookup, its URL opener, and the local sockets
    // a desktop's libraries live on (PipeWire, D-Bus, Wayland) left alone
    u = socket(AF_INET, SOCK_DGRAM, 0);
    struct iovec iov = {.iov_base = "x", .iov_len = 1};
    struct mmsghdr mm = {.msg_hdr = {.msg_name = &far, .msg_namelen = sizeof far, .msg_iov = &iov, .msg_iovlen = 1}};
    errno = 0;
    r = sendmmsg(u, &mm, 1, 0);
    CHECK(r == -1 && errno == ENETUNREACH, "sendmmsg to 192.0.2.1 refused (r=%d errno=%d)", r, errno);
    close(u);
    struct hostent hb, *hr = &hb;
    char buf[1024];
    int herr = 0;
    r = gethostbyname_r("netguard-test.invalid", &hb, buf, sizeof buf, &hr, &herr);
    CHECK(hr == NULL && herr == HOST_NOT_FOUND, "gethostbyname_r refused (r=%d err=%d)", r, herr);
    r = system("true; xdg-open netguard-test.invalid/page");
    CHECK(r == (127 << 8), "system() with xdg-open blocked (r=%d)", r);
    int sv[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0 && send(sv[0], "x", 1, 0) == 1, "local sockets work");
    struct sockaddr_un un = {.sun_family = AF_UNIX};
    snprintf(un.sun_path, sizeof un.sun_path, "/tmp/rs-netguard-%d.sock", (int)getpid());
    unlink(un.sun_path);
    l = socket(AF_UNIX, SOCK_STREAM, 0);
    bind(l, (struct sockaddr *)&un, sizeof un);
    listen(l, 1);
    c = socket(AF_UNIX, SOCK_STREAM, 0);
    r = connect(c, (struct sockaddr *)&un, sizeof un);
    CHECK(r == 0, "connect to a unix socket allowed (r=%d errno=%d)", r, errno);
    close(c), close(l), close(sv[0]), close(sv[1]);
    unlink(un.sun_path);

    // An unspecified family (AF_UNSPEC): Linux's IPv4 send reads such an address as AF_INET, and an IPv6 raw send one
    // of 24 bytes or more as AF_INET6, so a send is judged as each; connect with it only disconnects, wherever it says
    struct sockaddr_in unspec = far;
    unspec.sin_family = AF_UNSPEC;
    u = socket(AF_INET, SOCK_DGRAM, 0);
    errno = 0;
    n = sendto(u, "x", 1, 0, (struct sockaddr *)&unspec, sizeof unspec);
    CHECK(n == -1 && errno == ENETUNREACH, "UDP sendto 192.0.2.1 with an unspecified family refused (n=%zd errno=%d)",
          n, errno);
    // and one that reads as loopback goes, to a port bound here
    int lu = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in bound = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t bl = sizeof bound;
    bind(lu, (struct sockaddr *)&bound, sizeof bound);
    getsockname(lu, (struct sockaddr *)&bound, &bl);
    bound.sin_family = AF_UNSPEC;
    errno = 0;
    n = sendto(u, "x", 1, 0, (struct sockaddr *)&bound, sizeof bound);
    CHECK(n == 1, "UDP sendto loopback with an unspecified family allowed (n=%zd errno=%d)", n, errno);
    close(lu);
    struct sockaddr_in6 both = {.sin6_family = AF_UNSPEC, .sin6_port = htons(9)};
    memcpy(&both.sin6_flowinfo, "\x7f\0\0\1", 4);  // read as IPv4, 127.0.0.1
    inet_pton(AF_INET6, "2001:db8::1", &both.sin6_addr);  // read as IPv6, the documentation prefix (RFC 3849)
    errno = 0;
    n = sendto(u, "x", 1, 0, (struct sockaddr *)&both, sizeof both);
    CHECK(n == -1 && errno == ENETUNREACH, "sendto with an unspecified family, loopback as IPv4 but 2001:db8::1 as "
          "IPv6, refused (n=%zd errno=%d)", n, errno);
    struct sockaddr_in here4 = {.sin_family = AF_INET, .sin_port = htons(9), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    r = connect(u, (struct sockaddr *)&here4, sizeof here4);
    CHECK(r == 0, "UDP connect to loopback allowed (r=%d errno=%d)", r, errno);
    errno = 0;
    r = connect(u, (struct sockaddr *)&unspec, sizeof unspec);
    CHECK(r == 0, "connect with an unspecified family allowed: a disconnect (r=%d errno=%d)", r, errno);
    errno = 0;
    n = send(u, "x", 1, 0);
    CHECK(n == -1 && errno == EDESTADDRREQ, "and the socket is left unconnected, not connected to 192.0.2.1 "
          "(n=%zd errno=%d)", n, errno);
    close(u);
#endif

#ifdef __APPLE__
    // the decisions as functions of their own (rs_netguard_*), which iOS binds the game's imports to: each of the
    // guard's list is there, and they refuse as the interposed calls do (the Mac's and iOS's file alone: Linux's
    // guard is the C library's names themselves)
    static const char *const fns[] = {"init", "connect", "connectx", "sendto", "sendmsg", "gethostbyname",
                                      "gethostbyname2", "getaddrinfo", "getipnodebyname", "gethostbyaddr",
                                      "getnameinfo", "system", "popen", "socket"};
    for (size_t i = 0; i < sizeof fns / sizeof *fns; i++) {
        char name[64];
        snprintf(name, sizeof name, "rs_netguard_%s", fns[i]);
        CHECK(dlsym(RTLD_DEFAULT, name) != NULL, "%s is there", name);
    }
    int (*g_socket)(int, int, int) = dlsym(RTLD_DEFAULT, "rs_netguard_socket");
    int (*g_connect)(int, const struct sockaddr *, socklen_t) = dlsym(RTLD_DEFAULT, "rs_netguard_connect");
    ssize_t (*g_sendto)(int, const void *, size_t, int, const struct sockaddr *, socklen_t) =
        dlsym(RTLD_DEFAULT, "rs_netguard_sendto");
    struct hostent *(*g_gethostbyname)(const char *) = dlsym(RTLD_DEFAULT, "rs_netguard_gethostbyname");
    int (*g_getaddrinfo)(const char *, const char *, const struct addrinfo *, struct addrinfo **) =
        dlsym(RTLD_DEFAULT, "rs_netguard_getaddrinfo");
    int (*g_system)(const char *) = dlsym(RTLD_DEFAULT, "rs_netguard_system");
    if (g_socket && g_connect && g_sendto && g_gethostbyname && g_getaddrinfo && g_system) {
        s = g_socket(AF_INET, SOCK_STREAM, 0);
        CHECK(s >= 0, "rs_netguard_socket makes a socket (fd=%d)", s);
        errno = 0;
        r = g_connect(s, (struct sockaddr *)&far, sizeof far);
        CHECK(r == -1 && errno == ENETUNREACH, "rs_netguard_connect to 192.0.2.1:443 refused (r=%d errno=%d)", r, errno);
        close(s);
        u = socket(AF_INET, SOCK_DGRAM, 0);
        errno = 0;
        n = g_sendto(u, "x", 1, 0, (struct sockaddr *)&far, sizeof far);
        CHECK(n == -1 && errno == ENETUNREACH, "rs_netguard_sendto 192.0.2.1 refused (n=%zd errno=%d)", n, errno);
        close(u);
        CHECK(g_gethostbyname("netguard-test.invalid") == NULL, "rs_netguard_gethostbyname refused");
        r = g_getaddrinfo("netguard-test.invalid", "443", NULL, &ai);
        CHECK(r == EAI_NONAME, "rs_netguard_getaddrinfo refused (r=%d)", r);
        r = g_system("true https://netguard-test.invalid/");
        CHECK(r == (127 << 8), "rs_netguard_system with a URL blocked (r=%d)", r);
    }
#endif

    printf("%s (%d failures)\n", failures ? "FAILED" : "ok", failures);
    return failures != 0;
}
