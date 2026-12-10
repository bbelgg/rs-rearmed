// The guard on iOS, checked on macOS: ios/mac/rc_ios_bind.c (what the runtime binds the Mac game's imports to there)
// compiled with netguard.c. Every name the guard interposes on the Mac (build.sh passes netguard.c's INTERPOSE lines'
// names), and socket, binds to its rs_netguard_ function, an x86 variant's name ($UNIX2003) too, and each call through
// what was bound is refused. The same targets as netguard_test.c: TEST-NET-1, the .invalid TLD.
//   bind_test NAME...
#include <arpa/inet.h>
#include <CoreGraphics/CGGeometry.h>
#include <dlfcn.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

void *rc_ios_bind(const char *name);
// the app's, which rc_ios_bind.c's stand-ins call
void rs_ios_screen(CGSize *pts, CGFloat *backing) { *pts = CGSizeMake(0, 0), *backing = 1; }
void rs_ios_fail(const char *msg) { (void)msg, abort(); }

static int failures;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } \
                           else { printf("ok    " __VA_ARGS__); printf("\n"); } } while (0)

int main(int argc, char **argv) {
    CHECK(argc > 10, "netguard.c's list: %d names", argc - 1);
    for (int i = 0; i <= argc; i++) {
        const char *n = i < argc - 1 ? argv[i + 1] : "socket";
        if (i == argc) n = "connect$UNIX2003";
        char fn[96];
        snprintf(fn, sizeof fn, "rs_netguard_%.*s", (int)strcspn(n, "$"), n);
        void *want = dlsym(RTLD_DEFAULT, fn);
        CHECK(want && rc_ios_bind(n) == want, "%s binds to %s", n, fn);
    }
    CHECK(rc_ios_bind("recv") == NULL, "recv isn't bound (a connected socket's)");

    struct sockaddr_in far = {.sin_len = sizeof far, .sin_family = AF_INET, .sin_port = htons(443)};
    inet_pton(AF_INET, "192.0.2.1", &far.sin_addr);
    const struct sockaddr *sa = (const struct sockaddr *)&far;
    int (*b_socket)(int, int, int) = rc_ios_bind("socket");
    int (*b_connect)(int, const struct sockaddr *, socklen_t) = rc_ios_bind("connect");
    int (*b_connectx)(int, const sa_endpoints_t *, sae_associd_t, unsigned, const struct iovec *, unsigned, size_t *,
                      sae_connid_t *) = rc_ios_bind("connectx");
    ssize_t (*b_sendto)(int, const void *, size_t, int, const struct sockaddr *, socklen_t) = rc_ios_bind("sendto");
    ssize_t (*b_sendmsg)(int, const struct msghdr *, int) = rc_ios_bind("sendmsg");
    struct hostent *(*b_gethostbyname)(const char *) = rc_ios_bind("gethostbyname");
    struct hostent *(*b_gethostbyname2)(const char *, int) = rc_ios_bind("gethostbyname2");
    int (*b_getaddrinfo)(const char *, const char *, const struct addrinfo *, struct addrinfo **) =
        rc_ios_bind("getaddrinfo");
    struct hostent *(*b_getipnodebyname)(const char *, int, int, int *) = rc_ios_bind("getipnodebyname");
    struct hostent *(*b_gethostbyaddr)(const void *, socklen_t, int) = rc_ios_bind("gethostbyaddr");
    int (*b_getnameinfo)(const struct sockaddr *, socklen_t, char *, socklen_t, char *, socklen_t, int) =
        rc_ios_bind("getnameinfo");
    int (*b_system)(const char *) = rc_ios_bind("system");
    FILE *(*b_popen)(const char *, const char *) = rc_ios_bind("popen");
    if (failures) return 1;

    int s = b_socket(AF_INET, SOCK_STREAM, 0);
    CHECK(s >= 0, "socket allowed (fd=%d)", s);
    errno = 0;
    int r = b_connect(s, sa, sizeof far);
    CHECK(r == -1 && errno == ENETUNREACH, "connect refused (r=%d errno=%d)", r, errno);
    sa_endpoints_t ep = {.sae_dstaddr = sa, .sae_dstaddrlen = sizeof far};
    errno = 0;
    r = b_connectx(s, &ep, SAE_ASSOCID_ANY, 0, NULL, 0, NULL, NULL);
    CHECK(r == -1 && errno == ENETUNREACH, "connectx refused (r=%d errno=%d)", r, errno);
    close(s);
    int u = b_socket(AF_INET, SOCK_DGRAM, 0);
    errno = 0;
    ssize_t n = b_sendto(u, "x", 1, 0, sa, sizeof far);
    CHECK(n == -1 && errno == ENETUNREACH, "sendto refused (n=%zd errno=%d)", n, errno);
    struct iovec iov = {"x", 1};
    struct msghdr m = {.msg_name = (void *)sa, .msg_namelen = sizeof far, .msg_iov = &iov, .msg_iovlen = 1};
    errno = 0;
    n = b_sendmsg(u, &m, 0);
    CHECK(n == -1 && errno == ENETUNREACH, "sendmsg refused (n=%zd errno=%d)", n, errno);
    close(u);
    CHECK(b_gethostbyname("netguard-test.invalid") == NULL, "gethostbyname refused");
    CHECK(b_gethostbyname2("netguard-test.invalid", AF_INET6) == NULL, "gethostbyname2 refused");
    struct addrinfo *ai = NULL;
    r = b_getaddrinfo("netguard-test.invalid", "443", NULL, &ai);
    CHECK(r == EAI_NONAME, "getaddrinfo refused (r=%d)", r);
    int he = 0;
    CHECK(b_getipnodebyname("netguard-test.invalid", AF_INET, 0, &he) == NULL && he == HOST_NOT_FOUND,
          "getipnodebyname refused (err=%d)", he);
    CHECK(b_gethostbyaddr(&far.sin_addr, sizeof far.sin_addr, AF_INET) == NULL, "gethostbyaddr refused");
    char host[NI_MAXHOST];
    r = b_getnameinfo(sa, sizeof far, host, sizeof host, NULL, 0, NI_NAMEREQD);
    CHECK(r == EAI_NONAME, "getnameinfo refused (r=%d)", r);
    r = b_system("true https://netguard-test.invalid/");
    CHECK(r == (127 << 8), "system refused (r=%d)", r);
    errno = 0;
    FILE *f = b_popen("true https://netguard-test.invalid/", "r");
    CHECK(f == NULL && errno == EACCES, "popen refused (errno=%d)", errno);

    printf("%s (%d failures)\n", failures ? "FAILED" : "ok", failures);
    return failures != 0;
}
