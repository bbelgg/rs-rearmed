// The owner's PC to the app's folder and back (android/deploy.py): the app listens on a local socket of its own
// (abstract, so no file and no network), which `adb forward` joins to the PC's side of the USB cable. Android offers no
// other good way in: a folder `adb push` makes in the app's shared storage is the shell's, and the app can't open it
// (seen on Android 16), its private storage only a debuggable app opens to adb (run-as), and there the game's files are
// faster and can have links. Only adb is answered: the peer is asked for its user, the shell's or root's. Another app
// is turned away, first by Android's own rules (SELinux keeps the apps' sockets apart), then here. And of adb only the
// deploy.py that started the app: any program of the PC's can reach the port that adb forwards, and any app of the
// device's can take the socket's name first. So each side shows the other that it has the word the app was started with
// (am start --es deploy WORD), without saying it, before anything else.
//
// The app does this alone when started for it, with no game, until the PC says END, or for half a minute without one.
// A line for each request, UTF-8, a path within the home last on it; an answer's line begins OK or NO. The connection
// ends at a line that isn't one of these:
//   HELLO <SHA-256 of "pc WORD">  OK 4 <free bytes> <SHA-256 of "app WORD">
//   LIST <path>                 OK, a line "<size> <mtime> <path>" for each file under it, then a line "."
//   HAVE <size> <mtime> <path>  OK <bytes of an unfinished copy of that very file>
//   PUT <from> <size> <mtime> <path>  the bytes from FROM to SIZE follow, then a line with the SHA-256 the whole file
//                               has at the PC; OK <the SHA-256 of what came>. When the two are the same, the file is in
//                               its place, in one step; else what came is deleted
//   HASH <path>                 OK <SHA-256>
//   GET <path>                  OK <size>, then its bytes
//   LINK <to> game/static.psarc the title logo's link, to static.psarc.rearmed or static.psarc.original
//   DELETE <path>               a file
//   KEEP <name>                 (steam, userdata, players.txt) <name>.incoming takes the place of <name>, which has no
//   file
//                               in it or isn't there
//   SWAP <name>                 the same, and a <name> with files stays beside it: OK <name>.before-<time>
//   END
// The saves (steam/, userdata/, and players.txt: what players 3 and 4 have that is in no profile) that are on the
// device are the player's: nothing here writes over one or deletes it. And no stored Ubisoft login (crd) is taken. No
// path goes through a link.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "rs_android.h"
#include "rs_android_sha256.h"

#define LOG(fmt, ...) fprintf(stderr, "deploy: " fmt, ##__VA_ARGS__)
#ifndef SHELL_UID  // (test/deploy_host.c has another)
#define SHELL_UID 2000
#endif

#ifndef WAIT_S
#define WAIT_S 30  // for the PC
#endif

static FILE *g_in, *g_out;

// PATH, of the PC's, within the home: 0 when it leads out of it, or through a link
static int in_home(const char *path, char *out, size_t n) {
  if (!*path || *path == '/' || strstr(path, "//")) return 0;
  for (const char *p = path; p; p = strchr(p, '/')) {
    if (*p == '/') p++;
    size_t len = strcspn(p, "/");
    if ((len == 1 && *p == '.') || (len == 2 && !strncmp(p, "..", 2))) return 0;
  }
  if (snprintf(out, n, "%s/%s", rs_android_home(), path) >= (int)n) return 0;
  for (char *p = out + strlen(rs_android_home()) + 1; (p = strchr(p, '/')); p++) {
    struct stat s;
    *p = 0;
    int link = !lstat(out, &s) && S_ISLNK(s.st_mode);
    *p = '/';
    if (link) return 0;
  }
  return 1;
}

static void parents(const char *path) {
  char p[1200];
  snprintf(p, sizeof p, "%s", path);
  for (char *s = p + strlen(rs_android_home()) + 1; *s; s++)
    if (*s == '/') *s = 0, mkdir(p, 0700), *s = '/';
}

static void no(const char *why) { fprintf(g_out, "NO %s\n", why); }

// The player's saves, as the PC may not change them: where the game has them and those SWAP kept, not their .incoming
static const char *const SAVES[] = {"steam", "userdata", "players.txt"};
static int save(const char *rel) {
  for (int i = 0; i < 3; i++) {
    size_t n = strlen(SAVES[i]);
    if (!strncmp(rel, SAVES[i], n) && (!rel[n] || rel[n] == '/' || !strncmp(rel + n, ".before-", 8))) return 1;
  }
  return 0;
}
static int login(const char *rel) {
  const char *name = strrchr(rel, '/');
  return !strcasecmp(name ? name + 1 : rel, "crd");
}

static int hash_of(int fd, rs_sha256 *s) {  // -1: it can't be read to its end
  static char buf[1 << 18];
  ssize_t n;
  rs_sha256_start(s);
  while ((n = read(fd, buf, sizeof buf)) > 0) rs_sha256_add(s, buf, (size_t)n);
  return n ? -1 : 0;
}

static void word_hash(const char *who, const char *word, char hex[65]) {
  rs_sha256 s;
  rs_sha256_start(&s), rs_sha256_add(&s, who, strlen(who)), rs_sha256_add(&s, word, strlen(word));
  rs_sha256_end(&s, hex);
}

static void list(const char *rel) {
  char at[1200];
  struct stat s;
  if (!in_home(rel, at, sizeof at) || lstat(at, &s)) return;
  if (!S_ISDIR(s.st_mode)) {
    fprintf(g_out, "%lld %lld %s\n", (long long)s.st_size, (long long)s.st_mtime, rel);
    return;
  }
  DIR *d = opendir(at);
  for (struct dirent *e; d && (e = readdir(d));) {
    char sub[1200];
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    if (snprintf(sub, sizeof sub, "%s/%s", rel, e->d_name) < (int)sizeof sub) list(sub);
  }
  if (d) closedir(d);
}

static void keep_time(int fd, long long mtime) {
  struct timespec t[2] = {{mtime, 0}, {mtime, 0}};
  futimens(fd, t);
}

// An unfinished copy has the file's size and time in its name: what is left of one is never taken for another's
static int part_name(char *out, size_t n, const char *at, long long size, long long mtime) {
  return snprintf(out, n, "%s.%lld-%lld.part", at, size, mtime) < (int)n;
}

// 0: the connection is of no more use (part of the bytes unread)
static int put(long long from, long long size, long long mtime, const char *rel) {
  static char buf[1 << 18];
  char at[1200], part[1260], hex[65], pc[67];
  int ok = in_home(rel, at, sizeof at) && part_name(part, sizeof part, at, size, mtime), e = EINVAL;
  int fd = -1;
  rs_sha256 sum;
  rs_sha256_start(&sum);
  if (ok && (save(rel) || login(rel))) ok = 0, e = EPERM;
  if (ok) {
    parents(at);
    fd = open(part, O_RDWR | O_CREAT | O_NOFOLLOW | (from ? 0 : O_TRUNC), 0600);
    struct stat s;
    if (fd < 0 || fstat(fd, &s) || s.st_size < from || ftruncate(fd, from) || lseek(fd, 0, SEEK_SET)) ok = 0, e = errno;
    else hash_of(fd, &sum);  // (what came before; the rest follows it)
  }
  for (long long left = size - from; left > 0;) {  // (read to the end though it can't be kept: the line stays in step)
    size_t n = fread(buf, 1, left < (long long)sizeof buf ? (size_t)left : sizeof buf, g_in);
    if (!n) {  // what came stays, for HAVE
      if (fd >= 0) close(fd);
      return 0;
    }
    if (ok) rs_sha256_add(&sum, buf, n);
    for (size_t k = 0; ok && k < n;) {
      ssize_t w = write(fd, buf + k, n - k);
      if (w <= 0) ok = 0, e = errno;
      else k += (size_t)w;
    }
    left -= (long long)n;
  }
  if (fd >= 0) {
    keep_time(fd, mtime);
    close(fd);
  }
  // (no such line, as the cable was pulled: it stays unfinished, since a later copy goes by a file's size and time)
  if (!fgets(pc, sizeof pc, g_in) || strcspn(pc, "\n") != 64 || !pc[64]) return 0;
  pc[64] = 0;
  if (ok) rs_sha256_end(&sum, hex);
  if (ok && (strcmp(hex, pc) ? unlink(part) : rename(part, at))) ok = 0, e = errno;
  if (ok) fprintf(g_out, "OK %s\n", hex);
  else no(strerror(e));
  return 1;
}

// 0: it couldn't be read to its end, so the connection ends in place of the rest
static int get(const char *rel) {
  static char buf[1 << 18];
  char at[1200];
  struct stat s;
  int fd = in_home(rel, at, sizeof at) ? open(at, O_RDONLY) : -1;
  if (fd < 0 || fstat(fd, &s) || !S_ISREG(s.st_mode)) {
    if (fd >= 0) close(fd);
    no("no such file");
    return 1;
  }
  fprintf(g_out, "OK %lld\n", (long long)s.st_size);
  for (long long left = s.st_size; left > 0;) {  // (its size as said: a log still written grows)
    ssize_t n = read(fd, buf, left < (long long)sizeof buf ? (size_t)left : sizeof buf);
    if (n <= 0) {
      LOG("%s: %s\n", rel, n ? strerror(errno) : "it got shorter");
      close(fd);
      return 0;
    }
    fwrite(buf, 1, (size_t)n, g_out);
    left -= n;
  }
  close(fd);
  return 1;
}

static void hash(const char *rel) {
  char at[1200], hex[65];
  struct stat s;
  int fd = in_home(rel, at, sizeof at) ? open(at, O_RDONLY) : -1;
  rs_sha256 sum;
  if (fd < 0 || fstat(fd, &s) || !S_ISREG(s.st_mode)) no("no such file");
  else if (hash_of(fd, &sum)) no(strerror(errno));
  else rs_sha256_end(&sum, hex), fprintf(g_out, "OK %s\n", hex);
  if (fd >= 0) close(fd);
}

// AT's empty folders removed, itself the last: 0 when it is gone, or was never there
static int remove_empty(const char *at) {
  DIR *d = opendir(at);
  if (!d) return errno == ENOENT ? 0 : -1;
  for (struct dirent *e; (e = readdir(d));) {
    char sub[1200];
    struct stat s;
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    if (snprintf(sub, sizeof sub, "%s/%s", at, e->d_name) >= (int)sizeof sub || lstat(sub, &s) || !S_ISDIR(s.st_mode))
      break;
    remove_empty(sub);
  }
  closedir(d);
  return rmdir(at);
}

static void keep(const char *rel, int swap) {
  char at[1200], from[1210], old[1240] = "";
  if (!save(rel) || strchr(rel, '/') || strstr(rel, ".before-") || !in_home(rel, at, sizeof at)) no("not the saves");
  else if (snprintf(from, sizeof from, "%s.incoming", at), access(from, F_OK)) no("nothing came");
  else if (remove_empty(at) &&
           (!swap || (snprintf(old, sizeof old, "%s.before-%lld", at, (long long)time(NULL)), rename(at, old))))
    no("the device has its own");
  else if (rename(from, at)) no(strerror(errno));
  else fprintf(g_out, "OK %s\n", *old ? strrchr(old, '/') + 1 : "");
}

// 1: END was said. OURS: the PC has shown that it has WORD
static int serve(const char *word, int *ours) {
  char line[2600], at[1200], pc[65], app[65];
  word_hash("pc ", word, pc), word_hash("app ", word, app);
  while (fgets(line, sizeof line, g_in)) {
    line[strcspn(line, "\n")] = 0;
    char *arg = strchr(line, ' ');
    if (arg) *arg++ = 0;
    else arg = line + strlen(line);
    if (!*ours) {
      if (strcmp(line, "HELLO") || strcmp(arg, pc)) return 0;
      *ours = 1;
      setsockopt(fileno(g_in), SOL_SOCKET, SO_RCVTIMEO, &(struct timeval){0}, sizeof(struct timeval));
    }
    if (!strcmp(line, "END")) {  // (on the storage before the phone is taken off its cable, or its battery ends)
      int d = open(rs_android_home(), O_RDONLY | O_DIRECTORY);
      if (d >= 0) syncfs(d), close(d);
      return 1;
    }
    if (!strcmp(line, "HELLO")) {
      struct statvfs v = {0};
      statvfs(rs_android_home(), &v);
      fprintf(g_out, "OK 4 %llu %s\n", (unsigned long long)v.f_bavail * v.f_frsize, app);
    } else if (!strcmp(line, "LIST")) {
      fprintf(g_out, "OK\n"), list(arg), fprintf(g_out, ".\n");
    } else if (!strcmp(line, "HAVE")) {
      long long size, mtime;
      int used = 0;
      struct stat s;
      char part[1260];
      int there = sscanf(arg, "%lld %lld %n", &size, &mtime, &used) == 2 && used &&
                  in_home(arg + used, at, sizeof at) && part_name(part, sizeof part, at, size, mtime) &&
                  !stat(part, &s);
      fprintf(g_out, "OK %lld\n", there ? (long long)s.st_size : 0);
    } else if (!strcmp(line, "HASH")) {
      hash(arg);
    } else if (!strcmp(line, "KEEP") || !strcmp(line, "SWAP")) {
      keep(arg, *line == 'S');
    } else if (!strcmp(line, "PUT")) {
      long long from, size, mtime;
      int used = 0;
      if (sscanf(arg, "%lld %lld %lld %n", &from, &size, &mtime, &used) != 3 || !used || from < 0 || size < from)
        return 0;
      if (!put(from, size, mtime, arg + used)) return 0;
    } else if (!strcmp(line, "GET")) {
      if (!get(arg)) return 0;
    } else if (!strcmp(line, "LINK")) {
      char *path = strchr(arg, ' ');
      if (path) *path++ = 0;
      if (!path || strcmp(path, "game/static.psarc") ||
          (strcmp(arg, "static.psarc.rearmed") && strcmp(arg, "static.psarc.original")) ||
          !in_home(path, at, sizeof at))
        no("not the title logo's link");
      else if ((unlink(at), symlink(arg, at))) no(strerror(errno));
      else fprintf(g_out, "OK\n");
    } else if (!strcmp(line, "DELETE")) {
      if (!in_home(arg, at, sizeof at) || save(arg) || unlink(at)) no("not deleted");
      else fprintf(g_out, "OK\n");
    } else {
      return 0;
    }
    fflush(g_out);
  }
  return 0;
}

// NAME: the app's package. WORD: what the PC started the app with. 0 once the PC said END, -1 when none came.
int rs_android_deploy(const char *name, const char *word) {
  int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  int n = snprintf(a.sun_path + 1, sizeof a.sun_path - 1, "%s.deploy", name);
  if (s < 0 || bind(s, (struct sockaddr *)&a, (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + (size_t)n)) ||
      listen(s, 1)) {
    LOG("no socket: %s\n", strerror(errno));
    return -1;
  }
  LOG("waiting for the PC\n");
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  time_t until = t.tv_sec + WAIT_S;
  int ended = 0;
  while (!ended) {
    clock_gettime(CLOCK_MONOTONIC, &t);
    struct pollfd p = {s, POLLIN, 0};
    if (t.tv_sec >= until) break;
    if (poll(&p, 1, (int)(until - t.tv_sec) * 1000) <= 0) continue;
    int c = accept4(s, NULL, NULL, SOCK_CLOEXEC);
    if (c < 0) continue;
    struct ucred who = {0};
    socklen_t len = sizeof who;
    if (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &who, &len) || (who.uid != SHELL_UID && who.uid != 0)) {
      LOG("another program (user %d) was turned away\n", (int)who.uid);
      close(c);
      continue;
    }
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &(struct timeval){.tv_sec = 5}, sizeof(struct timeval));  // (for its HELLO)
    int ours = 0;
    g_in = fdopen(c, "r"), g_out = fdopen(dup(c), "w");
    if (g_in && g_out) ended = serve(word, &ours);
    if (g_in) fclose(g_in);
    if (g_out) fclose(g_out);
    if (!ours) LOG("a program without this start's word was turned away\n");
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (ours) until = t.tv_sec + WAIT_S;
  }
  close(s);
  LOG("%s\n", ended ? "done" : "no PC came: ended");
  return ended ? 0 : -1;
}
