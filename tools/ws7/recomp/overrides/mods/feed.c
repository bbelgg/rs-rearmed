// The companion feed: what rc_game.h knows, for a program beside the game (a stream overlay, practice statistics,
// lights). RS_FEED=1 switches it on; it is off otherwise, and nothing here runs. Any number of mods or none may be
// loaded. One source for both editions; none on iPhone and iPad, where no other program could open it, and whose native
// code has no socket in it (ios/check.sh).
//
// It is a unix socket, feed.sock in the app's home (the folder the mods folder is in), which only the player's own
// account can open (0600). A unix socket never leaves the computer, and is the one kind Linux's network guard allows
// (docs/linux/DESIGN.md, "Online services"). The feed only tells: what a client sends is read and thrown away.
//
// Each line is one JSON object (docs/MODS.md, "The companion feed"). A client gets "hello" and "state" first, then
// "menu", "selected", "start", "pause", "resume", "end", "tone", "note" and "notes" as they happen, and "time" ten times a
// second while a song plays. A client may meet a kind or a field it doesn't know: it has to skip it.
//
// The game's thread only puts a line in a buffer: the feed's own thread does the rest, and a client that doesn't read
// is let go once 256 KB wait for it.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#include "feed.h"
#include "mods_shared.h"
#include "rc_game.h"
#include "rc_mod.h"

#define MAX_CLIENTS 8
#define MAX_WAITING (256 << 10)
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#if TARGET_OS_IPHONE
int rs_feed_open(const char *home) {
  (void)home;
  fprintf(stderr, "[feed] off: none on iPhone and iPad\n");
  return -1;
}
#else
typedef struct { char *at; size_t n, room; } text;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static text g_new;  // lines for every client, under g_lock
static int g_listen = -1, g_wake[2] = {-1, -1}, g_lost;

static void add(text *t, const char *s, size_t n) {
  if (t->n + n > MAX_WAITING) return;  // (the caller sees it by the size: a client that far behind is let go)
  if (t->n + n > t->room) {
    size_t room = t->room ? t->room : 4096;
    while (room < t->n + n) room *= 2;
    char *p = realloc(t->at, room);
    if (!p) return;
    t->at = p, t->room = room;
  }
  memcpy(t->at + t->n, s, n);
  t->n += n;
}

// s as a JSON string, quotes and all. The game's keys and menu names are ASCII; another byte is given by its number.
static const char *quoted(const char *s, char *out, size_t n) {
  size_t k = 0;
  out[k++] = '"';
  for (; *s && k + 8 < n; s++) {
    unsigned char b = (unsigned char)*s;
    if (b == '"' || b == '\\') out[k++] = '\\', out[k++] = (char)b;
    else if (b < 0x20 || b >= 0x7f) k += (size_t)snprintf(out + k, n - k, "\\u%04x", b);
    else out[k++] = (char)b;
  }
  out[k++] = '"';
  out[k] = 0;
  return out;
}

int rs_feed_line(const rc_game_event *e, char *out, size_t n) {
  static const struct { uint32_t kind; const char *name; } names[] = {
      {RC_GAME_MENU, "menu"},         {RC_GAME_SONG_SELECTED, "selected"}, {RC_GAME_SONG_START, "start"},
      {RC_GAME_SONG_PAUSE, "pause"},  {RC_GAME_SONG_RESUME, "resume"},     {RC_GAME_SONG_END, "end"},
      {RC_GAME_NOTES, "notes"},       {RC_GAME_TONE, "tone"},              {RC_GAME_FRAME, "time"},
      {RC_GAME_NOTE, "note"}};
  const char *name = "state";
  for (size_t k = 0; k < sizeof names / sizeof *names; k++) if (names[k].kind == e->kind) name = names[k].name;
  char menu[400], song[800];
  int len = snprintf(out, n, "{\"event\":\"%s\",\"menu\":%s,\"song\":%s,\"time\":%.3f,\"hits\":%d,\"misses\":%d", name,
                     quoted(e->menu, menu, sizeof menu), quoted(e->song, song, sizeof song), e->time, e->hits, e->misses);
  if (len > 0 && (size_t)len < n && e->kind == RC_GAME_TONE)
    len += snprintf(out + len, n - (size_t)len, ",\"player\":%d,\"tone\":%d", e->player, e->tone);
  if (len > 0 && (size_t)len < n && e->kind == RC_GAME_SONG_END)
    len += snprintf(out + len, n - (size_t)len, ",\"finished\":%s", e->finished ? "true" : "false");
  if (len > 0 && (size_t)len < n && e->kind == RC_GAME_NOTE && e->note) {
    char chord[200];
    const rc_note *t = &e->note->note;
    len += snprintf(out + len, n - (size_t)len,
                    ",\"player\":%d,\"hit\":%s,\"counted\":%s,\"at\":%.3f,\"played\":%.3f,\"chord\":%s,\"string\":%d,\"fret\":%d,"
                    "\"frets\":[%d,%d,%d,%d,%d,%d,%d,%d]",
                    e->note->player, e->note->hit ? "true" : "false", e->note->counted ? "true" : "false", t->time,
                    e->note->hit_time, quoted(t->chord, chord, sizeof chord), t->string, t->fret, t->frets[0], t->frets[1], t->frets[2],
                    t->frets[3], t->frets[4], t->frets[5], t->frets[6], t->frets[7]);
  }
  if (len < 0 || (size_t)len + 3 > n) return 0;
  memcpy(out + len, "}\n", 3);
  return len + 2;
}

static void on_event(const rc_game_event *e, void *user) {
  (void)user;
  static double told = -1;
  if (e->kind == RC_GAME_FRAME) {
    if (e->time < 0 || (e->time >= told && e->time < told + 0.1)) return;
    if (e->time == told) return;
    told = e->time;
  }
  char line[1536];
  int n = rs_feed_line(e, line, sizeof line);
  if (!n) return;
  pthread_mutex_lock(&g_lock);
  size_t had = g_new.n;
  if (had + (size_t)n > MAX_WAITING) g_lost = 1;
  else add(&g_new, line, (size_t)n);
  pthread_mutex_unlock(&g_lock);
  if (!had && write(g_wake[1], "", 1) < 0) return;  // (the pipe is full: the thread is awake)
}

static void quiet(int fd) {
  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
  fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
  int on = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
}

static void greet(text *t) {
  char line[1536], game[64];
  int n = snprintf(line, sizeof line, "{\"event\":\"hello\",\"feed\":1,\"app\":\"RS Re-ARMed\",\"game\":%s}\n",
                   quoted(rc_target(), game, sizeof game));
  add(t, line, (size_t)n);
  rc_game_state s = {.size = sizeof s};
  if (rc_game_get(&s)) return;
  rc_game_event e = {.size = sizeof e, .menu = s.menu, .song = s.song, .time = s.time, .hits = s.hits, .misses = s.misses};
  n = rs_feed_line(&e, line, sizeof line);
  add(t, line, (size_t)n);
}

static void *serve(void *arg) {
  (void)arg;
  struct { int fd; text out; } c[MAX_CLIENTS];
  int nc = 0;
  text got = {0};
  for (;;) {
    struct pollfd p[MAX_CLIENTS + 2] = {{g_wake[0], POLLIN, 0}, {nc < MAX_CLIENTS ? g_listen : -1, POLLIN, 0}};
    for (int k = 0; k < nc; k++) p[k + 2] = (struct pollfd){c[k].fd, (short)(POLLIN | (c[k].out.n ? POLLOUT : 0)), 0};
    int had = nc;
    if (poll(p, (nfds_t)(nc + 2), -1) < 0) {
      if (errno == EINTR) continue;
      break;
    }
    char junk[512];
    if (p[0].revents) while (read(g_wake[0], junk, sizeof junk) > 0) {}
    pthread_mutex_lock(&g_lock);
    text swap = got;
    got = g_new, g_new = swap, g_new.n = 0;
    int lost = g_lost;
    g_lost = 0;
    pthread_mutex_unlock(&g_lock);
    for (int k = 0; k < had; k++) {
      int gone = lost || c[k].out.n + got.n > MAX_WAITING;
      add(&c[k].out, got.at, got.n);
      if (!gone && p[k + 2].revents & (POLLIN | POLLHUP | POLLERR)) {
        ssize_t r = recv(c[k].fd, junk, sizeof junk, 0);
        gone = !r || (r < 0 && errno != EAGAIN && errno != EINTR);
      }
      if (!gone && c[k].out.n) {
        ssize_t r = send(c[k].fd, c[k].out.at, c[k].out.n, MSG_NOSIGNAL);
        if (r > 0) memmove(c[k].out.at, c[k].out.at + r, c[k].out.n -= (size_t)r);
        else gone = r < 0 && errno != EAGAIN && errno != EINTR;
      }
      if (gone) {
        close(c[k].fd);
        c[k].fd = -1;
      }
    }
    int left = 0;
    for (int k = 0; k < nc; k++) {
      if (c[k].fd >= 0) c[left++] = c[k];
      else free(c[k].out.at);
    }
    nc = left;
    if (p[1].revents & POLLIN) {
      int fd = accept(g_listen, NULL, NULL);
      if (fd >= 0) {
        quiet(fd);
        c[nc].fd = fd;
        c[nc].out = (text){0};
        greet(&c[nc++].out);
      }
    }
  }
  return NULL;
}

// What a start that failed had made: no program finds a socket that nobody answers
static int not_on(const char *path) {
  int fd[] = {g_listen, g_wake[0], g_wake[1]};
  g_listen = g_wake[0] = g_wake[1] = -1;
  for (int k = 0; k < 3; k++) if (fd[k] >= 0) close(fd[k]);
  if (path) unlink(path);
  return -1;
}

int rs_feed_open(const char *home) {
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  int len = snprintf(a.sun_path, sizeof a.sun_path, "%s/feed.sock", home && *home ? home : "");
  if (!home || !*home || len < 0 || (size_t)len >= sizeof a.sun_path) {
    fprintf(stderr, "[feed] off: %s\n", home && *home ? "the path of its socket is too long" : "this run has no home");
    return -1;
  }
  int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  // One left by a run that has ended takes no connection; one that does is another game's, and stays
  if (fd >= 0 && !connect(fd, (struct sockaddr *)&a, sizeof a)) {
    fprintf(stderr, "[feed] off: another game has %s\n", a.sun_path);
    close(fd);
    return -1;
  }
  if (fd >= 0) close(fd);
  struct stat st;
  if (!lstat(a.sun_path, &st) && S_ISSOCK(st.st_mode)) unlink(a.sun_path);
  g_listen = socket(AF_UNIX, SOCK_STREAM, 0);
  pthread_t t;
  mode_t was = umask(0177);  // the socket is made 0600: no moment in which another account could open it
  int ok = g_listen >= 0 && !bind(g_listen, (struct sockaddr *)&a, sizeof a);
  umask(was);
  if (!ok || listen(g_listen, 4) || pipe(g_wake)) {
    fprintf(stderr, "[feed] off: %s: %s\n", a.sun_path, strerror(errno));
    return not_on(ok ? a.sun_path : NULL);
  }
  quiet(g_listen), quiet(g_wake[0]), quiet(g_wake[1]);
  if (rc_game_on(~(uint32_t)RC_GAME_CHART, on_event, NULL) || pthread_create(&t, NULL, serve, NULL)) {
    fprintf(stderr, "[feed] off: the game's state isn't known here\n");
    return not_on(a.sun_path);
  }
  pthread_detach(t);
  fprintf(stderr, "[feed] on: %s\n", a.sun_path);
  return 0;
}

#endif

void rs_feed_start(const char *home) {
  if (rs_mods_env_on("RS_FEED", 0)) rs_feed_open(home);
}
