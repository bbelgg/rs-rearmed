// Self-test for libnetguard: run with the guard injected. Uses only targets
// that can't reach anyone even if the guard failed to load: TEST-NET-1
// (192.0.2.0/24, RFC 5737), the .invalid TLD, and a "URL" command that is `true`.
#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } \
                           else { printf("ok    " __VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    struct sockaddr_in far = {.sin_len = sizeof far, .sin_family = AF_INET, .sin_port = htons(443)};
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
    struct sockaddr_in lo = {.sin_len = sizeof lo, .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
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
    int he = 0;
    CHECK(getipnodebyname("netguard-test.invalid", AF_INET, 0, &he) == NULL && he == HOST_NOT_FOUND,
          "getipnodebyname refused (err=%d)", he);
    CHECK(gethostbyaddr(&far.sin_addr, sizeof far.sin_addr, AF_INET) == NULL, "gethostbyaddr of 192.0.2.1 refused");
    char host[NI_MAXHOST] = "";
    r = getnameinfo((struct sockaddr *)&far, sizeof far, host, sizeof host, NULL, 0, 0);
    CHECK(r == 0 && !strcmp(host, "192.0.2.1"), "getnameinfo of 192.0.2.1 answers with the number (r=%d %s)", r, host);
    r = getnameinfo((struct sockaddr *)&far, sizeof far, host, sizeof host, NULL, 0, NI_NAMEREQD);
    CHECK(r == EAI_NONAME, "getnameinfo that needs a name refused (r=%d)", r);
    struct sockaddr_in here = {.sin_len = sizeof here, .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    r = getnameinfo((struct sockaddr *)&here, sizeof here, host, sizeof host, NULL, 0, 0);
    CHECK(r == 0, "getnameinfo of loopback allowed (r=%d)", r);

    // an address shorter than its family's is not taken as local
    u = socket(AF_INET, SOCK_DGRAM, 0);
    errno = 0;
    n = sendto(u, "x", 1, 0, (struct sockaddr *)&far, 4);
    CHECK(n == -1 && errno == ENETUNREACH, "sendto with a cut address refused (n=%zd errno=%d)", n, errno);
    close(u);

    // the decisions as functions of their own (rs_netguard_*), which iOS binds the game's imports to: each of the
    // guard's list is there, and they refuse as the interposed calls do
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

    printf("%s (%d failures)\n", failures ? "FAILED" : "ok", failures);
    return failures != 0;
}
