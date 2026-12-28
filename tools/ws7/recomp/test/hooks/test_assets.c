// The edits of the game's files (runtime/rc_asset.h), on archives made here (archives.h): two mods' edits of one file,
// edits that fail, damaged archives, a movie, where the file is taken from, threads, and nothing registered; and the
// archives the game opens as files (audio.psarc, the scenes), read through runtime/rc_file.c as it reads them. As the
// Mac's runtime has it and as Learn & Play's (RC_GUEST32), which gives the game the file by another name.
//
// The first file the game opens closes the registrations and the files made are kept for the run, so each case is a
// process of its own.
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "archives.h"
#include "rc_asset_help.h"
#include "rc_asset_int.h"
#include "rc_file.h"
#include "rc_psarc.h"
#include "rs_crypto.h"

#ifdef __APPLE__
#define SO "dylib"
#else
#define SO "so"
#endif
#ifdef RC_GUEST32
#define BITS "32"
#define DISK "Update/mod-edits-"
#define GAME "c:\\rocksmith2014\\update\\mod-edits-"
#else
#define BITS "64"
#define DISK "mod-edits/"
#define GAME "mod-edits/"
#endif

static int bad, checks;
#define CHECK(x)                                                                 \
  do {                                                                           \
    checks++;                                                                    \
    if (!(x)) bad++, fprintf(real_err, "test_assets" BITS ":%d: failed: %s\n", __LINE__, #x); \
  } while (0)
static FILE *real_err;
static char out_dir[1024];

// --- the game's image, as far as rc_asset.c asks: the key, a made-up one
static const char KEY[] = "00112233445566778899aabbccddeeff102132435465768798a9bacbdcedfe0f";
uint64_t rc_slide = 0;
uint64_t rc_addr(const char *name) { return strcmp(name, "key_psarc_hex") ? 0 : (uint64_t)(uintptr_t)KEY; }

static void encrypt_table(uint8_t *b, size_t n) {
  uint8_t key[32], prev[16] = {0}, s[16];
  uint32_t rk[60];
  rc_psarc_key_from_hex(KEY, key);
  const int nr = rsg_rijndael_key_setup_enc(rk, key, 256);
  for (size_t i = 0; i < n; i += 16) {
    rsg_rijndael_encrypt(rk, nr, prev, s);
    for (size_t k = 0; k < 16 && i + k < n; k++) prev[k] = b[i + k] ^= s[k];
  }
}

// --- the log, kept beside the case's files
static char logged[32768];
static void read_log(void) {
  fflush(stderr);
  buf l = read_all("log");
  snprintf(logged, sizeof logged, "%s", l.b ? (char *)l.b : "");
  free(l.b);
}
static int lines(const char *what) {
  int n = 0;
  read_log();
  for (const char *p = logged; (p = strstr(p, what)); p++) n++;
  return n;
}

// --- the game's files
static const char LIST[] = "first\nsecond\n", OTHER[] = "{ \"other\" : 1 }", MOVIE[] = "GFX of the game";
static char big[200000];

static buf cache7(const char *list) {
  return make_7z((member[]){{"manifests/list.txt", list, strlen(list)},
                            {"manifests/other.json", OTHER, sizeof OTHER - 1},
                            {"big.bin", big, sizeof big}}, 3);
}
static void write_psarc(const char *path, const member *m, int n) {
  buf p = make_psarc(m, n, encrypt_table);
  CHECK(write_all(path, p.b, p.n));
  free(p.b);
}
static void game_files(void) {
  buf seven = cache7(LIST), none = make_7z((member[]){{"other.txt", "x", 1}}, 1);
  write_psarc("cache.psarc", (member[]){{"cache7.7z", seven.b, seven.n}, {"cache0.7z", none.b, none.n}}, 2);
  write_psarc("static.psarc", (member[]){{"gfxassets/views/ge_game.gfx", MOVIE, sizeof MOVIE - 1},
                                         {"big.bin", big, sizeof big}}, 2);
  free(seven.b), free(none.b);
}

// What the game reads of `path`: the file given for it, NULL when it opens its own
static const char *disk(const char *file) {
  static char p[256];
  if (strncmp(file, GAME, sizeof GAME - 1)) return "(not where the mods' files are)";
  snprintf(p, sizeof p, DISK "%s", file + sizeof GAME - 1);
  return p;
}
static int file_has(const char *file, const char *name, const void *want, size_t n) {
  buf b = file ? read_all(disk(file)) : (buf){0};
  int ok = 0;
  if (name && b.b) {
    rc_7z *z = rc_7z_open(b.b, b.n, (char[128]){0}, 128);
    size_t len = 0;
    uint8_t *d = z ? rc_7z_read(z, rc_7z_find(z, name), &len) : NULL;
    ok = d && len == n && !memcmp(d, want, n);
    free(d);
    rc_7z_close(z);
  } else if (b.b) {
    ok = b.n == n && !memcmp(b.b, want, n);
  }
  free(b.b);
  return ok;
}
#define LIST_IS(file, text) file_has(file, "manifests/list.txt", text, strlen(text))

// --- edits
static int runs;
static int add(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
  char t[512];
  CHECK(!in[n]);  // a NUL after it, as the header says
  rc_asset_set(out, "a first version, which the second replaces", 42);
  rc_asset_set(out, t, (size_t)snprintf(t, sizeof t, "%s%s", (const char *)in, (const char *)user));
  runs++;
  return 1;
}
static int fails(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
  rc_asset_set(out, "x", 1);
  return -1;
}
static int gives_nothing(void *user, const uint8_t *in, size_t n, rc_asset_out *out) { return 1; }
static int gives_empty(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
  rc_asset_set(out, "", 0);
  return 1;
}
static int leaves(void *user, const uint8_t *in, size_t n, rc_asset_out *out) { return 0; }

// ------------------------------------------------------------------------------------------------
// The cases
// ------------------------------------------------------------------------------------------------
static void two_mods(void) {
  char p[1200];
  buf before = read_all("cache.psarc");
  for (int i = 0; i < 2; i++) {
    snprintf(p, sizeof p, "%s/assets/%s_edit." SO, out_dir, i ? "b" : "a");
    CHECK(dlopen(p, RTLD_NOW | RTLD_GLOBAL));
  }
  CHECK(rc_asset_edit("manifests/other.json", add, " and more") == 0);
  CHECK(rc_asset_nedits == 3);
  const char *f = rc_asset_file("cache7.7z", NULL, 0);
  CHECK(f && !strcmp(f, GAME "cache7.7z"));
  CHECK(LIST_IS(f, "first\nsecond\nfrom a\nfrom b\n"));
  CHECK(file_has(f, "manifests/other.json", "{ \"other\" : 1 } and more", 24));
  CHECK(file_has(f, "big.bin", big, sizeof big));
  CHECK(lines("[rc] file edit: a_edit." SO ": manifests/list.txt in cache7.7z, 13 -> 20 bytes\n") == 1);
  CHECK(lines("[rc] file edit: b_edit." SO ": manifests/list.txt in cache7.7z, 20 -> 27 bytes\n") == 1);
  CHECK(lines("[rc] file edit: test_assets" BITS ": manifests/other.json in cache7.7z, 15 -> 24 bytes\n") == 1);
  CHECK(lines("[rc] file edits: cache7.7z, from cache.psarc: " DISK "cache7.7z written for the game\n") == 1);
  // opened again, in the other case too: the same file, nothing run again
  CHECK(rc_asset_file("cache7.7z", NULL, 0) == f && rc_asset_file("Cache7.7Z", NULL, 0) == f && runs == 1);
  CHECK(lines("\n") == 4);
  // an archive no edited file is in, and one the game doesn't have: opened as before
  CHECK(!rc_asset_file("cache0.7z", NULL, 0) && access(DISK "cache0.7z", F_OK));
  CHECK(lines("\n") == 4);
  CHECK(!rc_asset_file("cache9.7z", NULL, 0) && lines("cache9.7z") == 0);
  // no other file is one, nor what is made here or the overlay's name for it
  CHECK(!rc_asset_file("manifests/other.json", NULL, 0) && !rc_asset_file(f, NULL, 0));
  CHECK(!rc_asset_file("patchupdate/cache7.7z", NULL, 0) && !rc_asset_file("cache7.7z.x", NULL, 0));
  CHECK(!rc_asset_file("cache.7z", NULL, 0) && !rc_asset_file("", NULL, 0) && !rc_asset_file(NULL, NULL, 0));
  buf after = read_all("cache.psarc");
  CHECK(after.n == before.n && !memcmp(after.b, before.b, after.n));  // the game's own is never written
}

static void failing(void) {
  rc_asset_edit("manifests/list.txt", add, "one\n");
  rc_asset_edit("manifests/list.txt", fails, NULL);
  rc_asset_edit("manifests/list.txt", gives_nothing, NULL);
  rc_asset_edit("manifests/list.txt", gives_empty, NULL);
  rc_asset_edit("manifests/list.txt", leaves, NULL);
  rc_asset_edit("manifests/list.txt", add, "two\n");
  rc_asset_edit("manifests/other.json", fails, NULL);
  rc_asset_edit("manifests/in_no_archive.json", add, "never");
  const char *f = rc_asset_file("cache7.7z", NULL, 0);
  CHECK(LIST_IS(f, "first\nsecond\none\ntwo\n") && file_has(f, "manifests/other.json", OTHER, sizeof OTHER - 1));
  CHECK(lines("[rc] file edit skipped: test_assets" BITS ": manifests/list.txt in cache7.7z: it failed\n") == 1);
  CHECK(lines(": manifests/list.txt in cache7.7z: it gave no new version\n") == 2);
  CHECK(lines(": manifests/list.txt in cache7.7z left as it is\n") == 1);
  CHECK(lines(": manifests/other.json in cache7.7z: it failed\n") == 1);
  CHECK(lines("in_no_archive") == 0);  // documented: not to be told
}

static void none_changes(void) {
  rc_asset_edit("manifests/list.txt", fails, NULL);
  rc_asset_edit("manifests/other.json", leaves, NULL);
  rc_asset_edit("gfxassets/views/ge_game.gfx", leaves, NULL);
  CHECK(!rc_asset_file("cache7.7z", NULL, 0) && !rc_asset_file("cache7.7z", NULL, 0));
  CHECK(!rc_asset_file("gfxassets/views/ge_game.gfx", NULL, 0));
  CHECK(lines("\n") == 3 && access(DISK "cache7.7z", F_OK));
}

static void nothing_registered(void) {
  mkdir("mod-edits", 0755), mkdir("Update", 0755);
  write_all(DISK "cache7.7z", "old", 3);
  unlink("cache.psarc");
  CHECK(!rc_asset_file("cache7.7z", NULL, 0) && !rc_asset_file("data/gfxassets/views/ge_game.gfx", NULL, 0));
  CHECK(!access(DISK "cache7.7z", F_OK) && lines("\n") == 0);
  CHECK(rc_asset_edit("manifests/list.txt", add, "") == 0);  // and none of it closed the registrations
}

static void movie(void) {
  CHECK(rc_asset_edit("GFXassets\\views\\GE_Game.gfx", add, ", edited") == 0);
  CHECK(!rc_asset_file("cache7.7z", NULL, 0));  // no edit is for a file of an archive: none is read
  CHECK(!rc_asset_file("data\\gfxassets\\views\\xge_game.gfx", NULL, 0));
  CHECK(!rc_asset_file("data\\xgfxassets\\views\\ge_game.gfx", NULL, 0));
  CHECK(!rc_asset_file("views\\ge_game.gfx", NULL, 0));
  CHECK(!rc_asset_file("patchupdate/gfxassets/views/ge_game.gfx", NULL, 0) && lines("\n") == 0);
  const char *f = rc_asset_file("data\\gfxassets\\views\\GE_GAME.gfx", NULL, 0);
  CHECK(f && !strcmp(f, GAME "gfxassets-views-ge_game.gfx"));
  CHECK(file_has(f, NULL, "GFX of the game, edited", 23));
  CHECK(rc_asset_file("gfxassets/views/ge_game.gfx", NULL, 0) == f && runs == 1);
  CHECK(!rc_asset_file(f, NULL, 0));
  CHECK(lines("gfxassets/views/ge_game.gfx in static.psarc, 15 -> 23 bytes\n") == 1);
}

// The players' file, then the overlay's, then the game's: the first that has it
static void sources(void) {
  buf players = cache7("players\n"), overlay = cache7("overlay\n");
  mkdir("Update", 0755);
  write_psarc("Update/patcharchives.psarc",
              (member[]){{"players/cache7.7z", players.b, players.n}, {"cache7.7z", overlay.b, overlay.n}}, 2);
  static const rc_asset_source all[] = {{"Update/patcharchives.psarc", "players/cache7.7z"},
                                        {"Update/patcharchives.psarc", "cache7.7z"}},
                               missing[] = {{"Update/patcharchives.psarc", "players/cache0.7z"},
                                            {"Update/patcharchives.psarc", "cache0.7z"}};
  rc_asset_edit("manifests/list.txt", add, "edited\n");
  rc_asset_edit("other.txt", add, "yz");
  pid_t child = fork();  // (with the overlay's alone)
  if (!child) {
    CHECK(LIST_IS(rc_asset_file("cache7.7z", all + 1, 1), "overlay\nedited\n"));
    fflush(NULL);
    _exit(bad != 0);
  }
  int st = 1;
  waitpid(child, &st, 0);
  CHECK(st == 0);
  const char *f = rc_asset_file("cache7.7z", all, 2);
  CHECK(LIST_IS(f, "players\nedited\n") && lines("cache7.7z, from Update/patcharchives.psarc: ") == 2);
  // neither of the first two has it: the game's
  CHECK(file_has(rc_asset_file("cache0.7z", missing, 2), "other.txt", "xyz", 3));
  CHECK(lines("cache0.7z, from cache.psarc: ") == 1);
}

static void write_fails(void) {
  rc_asset_edit("manifests/list.txt", add, "x");
#ifdef RC_GUEST32
  write_all("Update", "a file where the folder should be", 33);
#else
  write_all("mod-edits", "a file where the folder should be", 33);
#endif
  CHECK(!rc_asset_file("cache7.7z", NULL, 0));
  CHECK(lines("cache7.7z can't be written: the game's own, without edits\n") == 1);
}

// Files of an earlier run go when the first is made, others in the folder stay; no edit is taken any more; and a file
// the game can't open is given once
static void old_and_late(void) {
  mkdir("mod-edits", 0755), mkdir("Update", 0755);
  static const char *const old[] = {DISK "cache3.7z", DISK "gfxassets-views-x.gfx", DISK "cache3.7z.part"};
  for (int i = 0; i < 3; i++) write_all(old[i], "old", 3);
  write_all(DISK "notes.txt", "a player's", 10);
  write_all("Update/patch.7z", "not ours", 8);
  rc_asset_edit("manifests/list.txt", add, "x");
  CHECK(!access(old[0], F_OK));
  const char *f = rc_asset_file("cache7.7z", NULL, 0);
  CHECK(f);
  for (int i = 0; i < 3; i++) CHECK(access(old[i], F_OK));
  CHECK(!access(DISK "notes.txt", F_OK) && !access("Update/patch.7z", F_OK) && access(DISK "cache7.7z.part", F_OK));
  CHECK(rc_asset_edit("manifests/list.txt", add, "late") == -1 && rc_asset_nedits == 1);
  CHECK(lines("[rc] file edit refused: test_assets" BITS ": manifests/list.txt: too late") == 1);
  rc_asset_unopened(f);
  CHECK(!rc_asset_file("cache7.7z", NULL, 0) && lines("the game can't open " GAME "cache7.7z") == 1);
}

static void refusals(void) {
  char name[400];
  memset(name, 'a', sizeof name - 1);
  name[sizeof name - 1] = 0;
  CHECK(rc_asset_edit(NULL, add, NULL) == -1 && rc_asset_edit("", add, NULL) == -1);
  CHECK(rc_asset_edit("manifests/list.txt", NULL, NULL) == -1 && rc_asset_edit(name, add, NULL) == -1);
  CHECK(!rc_asset_nedits && lines("[rc] file edit refused: ") == 4);
}

// The game opens files from more than one thread: one makes the file, the others wait for it. An edit that opens the
// same file through the game gets the game's own.
static atomic_int slow_runs;
static int slow(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
  atomic_fetch_add(&slow_runs, 1);
  usleep(100000);
  CHECK(!rc_asset_file("cache7.7z", NULL, 0));
  rc_asset_set(out, "slow", 4);
  return 1;
}
static void *opener(void *arg) { return (void *)(uintptr_t)rc_asset_file("cache7.7z", NULL, 0); }
static void threads(void) {
  pthread_t t[8];
  void *f[8];
  rc_asset_edit("manifests/list.txt", slow, NULL);
  for (int i = 0; i < 8; i++) pthread_create(&t[i], NULL, opener, NULL);
  for (int i = 0; i < 8; i++) pthread_join(t[i], &f[i]);
  for (int i = 0; i < 8; i++) CHECK(f[i] && f[i] == f[0]);
  CHECK(slow_runs == 1 && LIST_IS(f[0], "slow"));
}

// ------------------------------------------------------------------------------------------------
// The archives the game opens as files. What it reads is compared with the archive as archives.h packs it with the
// changed files in it, byte for byte: the table, the order and the files that didn't change are then right too.
// ------------------------------------------------------------------------------------------------
static buf read_served(const char *path, int *served) {
  buf o = {0};
  uint8_t b[7001];
  struct stat st, by_name;
  int fd = rc_file_open(path, O_RDONLY);
  *served = fd >= 0 && rc_file_served(fd);
  CHECK(!rc_file_stat(path, &by_name) == (fd >= 0));
  if (fd < 0) return o;
  for (ssize_t k; (k = rc_file_read(fd, b, sizeof b)) > 0;) put(&o, b, (size_t)k);
  CHECK(!rc_file_fstat(fd, &st) && (size_t)st.st_size == o.n && by_name.st_size == st.st_size);
  CHECK(by_name.st_mtime == st.st_mtime && by_name.st_ino == st.st_ino);
  for (size_t at = 0; at < o.n; at += 1 + o.n / 97) {  // from anywhere, as the game does
    const size_t want = o.n - at < sizeof b ? o.n - at : sizeof b;
    CHECK(rc_file_pread(fd, b, sizeof b, (off_t)at) == (ssize_t)want && !memcmp(b, o.b + at, want));
  }
  rc_file_close(fd);
  return o;
}
static int served_is(const char *path, const member *m, int n) {
  int served;
  buf want = make_psarc(m, n, encrypt_table), got = read_served(path, &served);
  const int ok = served && got.n == want.n && !memcmp(got.b, want.b, want.n);
  free(want.b), free(got.b);
  return ok;
}
static int as_it_is(const char *path) {  // the game's own, not through the edits
  int served;
  buf want = read_all(path), got = read_served(path, &served);
  const int ok = !served && got.n == want.n && !memcmp(got.b, want.b, want.n);
  free(want.b), free(got.b);
  return ok;
}

static int grow(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {  // over a block's end
  char *t = malloc(n + 70000);
  memcpy(t, in, n), memset(t + n, 'g', 70000);
  rc_asset_set(out, t, n + 70000);
  free(t);
  return 1;
}

static void archive(void) {
  static const char bank[] = "BKHD BKHD BKHD BKHD BKHD BKHD of the game", longer[] = "shorter, no more, and more, and more, and more of it";
  static char grown[sizeof bank - 1 + 70000];
  memcpy(grown, bank, sizeof bank - 1), memset(grown + sizeof bank - 1, 'g', 70000);
  member m[] = {{"audio/mac/first.bnk", "the first one", 13}, {"audio/mac/init.bnk", bank, sizeof bank - 1},
                {"audio/mac/1.wem", big + 100000, 100000}, {"audio/mac/2.wem", "short", 5},
                {"audio/mac/big.bnk", big, sizeof big}, {"audio/mac/last.bnk", "the last one", 12}};
  write_psarc("audio.psarc", m, 6);
  buf before = read_all("audio.psarc");
  rc_asset_edit("audio\\mac\\INIT.bnk", grow, NULL);
  rc_asset_edit("audio/mac/2.wem", add, "er, no more, and more, and more, and more");  // zlib would shrink it
  rc_asset_edit("audio/mac/2.wem", add, " of it");
  rc_asset_edit("audio/mac/last.bnk", fails, NULL);
  CHECK(as_it_is("audio.psarc"));  // the mods are loading yet: one that reads an archive ends nothing
  CHECK(rc_asset_edit("audio/mac/first.bnk", leaves, NULL) == 0);
  rc_asset_mods_loaded();
  m[1].data = grown, m[1].n = sizeof grown, m[3].data = longer, m[3].n = sizeof longer - 1;
  CHECK(served_is("audio.psarc", m, 6) && runs == 2);
  char path[1300];
  CHECK(getcwd(path, 1200) && strcat(path, "/audio.psarc") && served_is(path, m, 6) && runs == 2);
  CHECK(lines(": audio/mac/init.bnk in audio.psarc, 41 -> 70041 bytes\n") == 1);
  CHECK(lines(": audio/mac/2.wem in audio.psarc, ") == 2 && lines(": audio/mac/last.bnk in audio.psarc: it failed\n") == 1);
  CHECK(lines(": audio/mac/first.bnk in audio.psarc left as it is\n") == 1);
  CHECK(lines("[rc] file edits: audio.psarc: served to the game with 2 files changed, ") == 1 && lines("\n") == 6);
  CHECK(rc_asset_edit("audio/mac/2.wem", add, "late") == -1);
  buf after = read_all("audio.psarc");
  CHECK(after.n == before.n && !memcmp(after.b, before.b, after.n) && access("mod-edits", F_OK));
  // written since: what is there now, not the new table over other bytes
  write_all("audio.psarc", before.b, before.n - 1);
  int fd = rc_file_open("audio.psarc", O_RDONLY);
  CHECK(fd >= 0 && !rc_file_served(fd) && lines("audio.psarc has changed") == 1);
  rc_file_close(fd);
  struct stat st;
  CHECK(!rc_file_stat("audio.psarc", &st) && (size_t)st.st_size == before.n - 1);  // and its size
}

// A scene: a file of a .7z in an archive in a folder. And a movie that only such an archive has.
#define SCENE "gamexblocks/games/game_split.xblock"
static void scene(void) {
  static const char *const dirs[] = {"base", "dlc", "dlc/mine", "Update", "Update/deep"};
  for (int i = 0; i < 5; i++) mkdir(dirs[i], 0755);
  buf seven = make_7z((member[]){{SCENE, "<scene>", 7}, {"flatmodels/a.flat", "flat", 4}}, 2);
  member m[] = {{SCENE ".7z", seven.b, seven.n}, {"gfxassets/views/split.gfx", "GFX", 3}, {"a.dds", big, 1000}};
  write_psarc("base/game_split.psarc", m, 3), write_psarc("base/other.psarc", m + 2, 1);
  write_psarc("dlc/song_m.psarc", m, 3), write_psarc("dlc/mine/song_m.psarc", m, 3);
  write_psarc("Update/deep/x.psarc", m, 3);
  rc_asset_edit(SCENE, add, ", edited");
  rc_asset_edit("gfxassets/views/split.gfx", add, " too");
  rc_asset_edit("gfxassets/views/ge_game.gfx", add, " by name");
  rc_asset_edit("manifests/list.txt", add, "by name\n");
  rc_asset_mods_loaded();
  int served;
  uint8_t key[32];
  size_t n7 = 0, ns = 0;
  buf got = read_served("base/game_split.psarc", &served);
  rc_psarc_key_from_hex(KEY, key);
  write_all("got.bin", got.b, got.n);
  rc_psarc *a = rc_psarc_open("got.bin", key);
  uint8_t *d = a ? rc_psarc_read(a, rc_psarc_find(a, SCENE ".7z"), &n7) : NULL;
  rc_7z *z = d ? rc_7z_open(d, n7, (char[128]){0}, 128) : NULL;
  uint8_t *s = z ? rc_7z_read(z, rc_7z_find(z, SCENE), &ns) : NULL;
  CHECK(served && s && ns == 15 && !memcmp(s, "<scene>, edited", 15));
  free(s), rc_7z_close(z);
  m[0].data = d, m[0].n = n7, m[1].data = "GFX too", m[1].n = 7;
  CHECK(d && served_is("base/game_split.psarc", m, 3));
  rc_psarc_close(a), free(d), free(got.b), free(seven.b);
  CHECK(lines(": " SCENE " in base/game_split.psarc/game_split.xblock.7z, 7 -> 15 bytes\n") == 1);
  CHECK(lines("base/game_split.psarc: served to the game with 2 files changed") == 1 && runs == 2);
  // the DLC's songs, what is deeper, and archives with no edited file: the game's own
  CHECK(as_it_is("dlc/song_m.psarc") && as_it_is("dlc/mine/song_m.psarc") && as_it_is("Update/deep/x.psarc"));
  CHECK(as_it_is("base/other.psarc") && rc_file_open("base/none.psarc", O_RDONLY) < 0 && runs == 2);
  // those whose files are opened by name, with their edits: not edited twice
  CHECK(as_it_is("static.psarc") && as_it_is("cache.psarc") && runs == 2);
  CHECK(file_has(rc_asset_file("gfxassets/views/ge_game.gfx", NULL, 0), NULL, "GFX of the game by name", 23));
  CHECK(LIST_IS(rc_asset_file("cache7.7z", NULL, 0), "first\nsecond\nby name\n") && runs == 4);
}

// The overlay's copy of a file for players 3 and 4 gets its edits as the game's own does
static void overlay(void) {
  mkdir("Update", 0755);
  buf seven = cache7(LIST);
  member game[] = {{"audio/mac/init.bnk", "game's", 6}},
         over[] = {{"cache7.7z", seven.b, seven.n}, {"players/audio/mac/init.bnk", "players'", 8},
                   {"gfxassets/views/ge_game.gfx", "GFX", 3}};
  write_psarc("audio.psarc", game, 1), write_psarc("Update/patcharchives.psarc", over, 3);
  rc_asset_edit("audio/mac/init.bnk", add, " own");
  rc_asset_edit("manifests/list.txt", add, "x"), rc_asset_edit("gfxassets/views/ge_game.gfx", add, "x");
  rc_asset_mods_loaded();
  game[0].data = "game's own", game[0].n = 10, over[1].data = "players' own", over[1].n = 12;
  CHECK(served_is("audio.psarc", game, 1) && served_is("Update/patcharchives.psarc", over, 3) && runs == 2);
  CHECK(lines(": audio/mac/init.bnk in update/patcharchives.psarc, 8 -> 12 bytes\n") == 1);
  free(seven.b);
}

// An archive a mod serves, registered before the edits or after them: edited as it is served
static int mods_reads;
static void *mods_open(void *user, const char *path, rc_file_info *info) {
  if (!strstr(path, user)) return NULL;
  FILE *f = fopen("mods.bin", "rb");
  *info = (rc_file_info){(fseek(f, 0, SEEK_END), ftell(f)), 1234567};
  return f;
}
static int64_t mods_read(void *user, void *file, void *b, uint64_t n, int64_t off) {
  mods_reads++;
  return pread(fileno(file), b, n, off);
}
static void mods_close(void *user, void *file) { fclose(file); }
static void over_a_mods(void) {
  rc_file_provider p = {.open = mods_open, .read = mods_read, .close = mods_close, .user = "/audio.psarc"};
  mkdir("base", 0755);
  member m[] = {{"a.bnk", "the mod's", 9}, {"b.wem", big, 80000}};
  write_psarc("mods.bin", m, 2);
  m[0].data = "the game's", m[0].n = 10;
  write_psarc("audio.psarc", m, 2);
  CHECK(!rc_file_provide(&p));
  rc_asset_edit("a.bnk", add, ", edited");
  rc_asset_mods_loaded();
  p.user = "/base/new.psarc";  // (one there is no file of)
  CHECK(!rc_file_provide(&p) && rc_file_nproviders == 2);  // the edits' own is not one of the mods'
  m[0].data = "the mod's, edited", m[0].n = 17;
  CHECK(served_is("audio.psarc", m, 2) && served_is("base/new.psarc", m, 2) && runs == 2 && mods_reads);
  struct stat st;
  CHECK(!rc_file_stat("audio.psarc", &st) && st.st_mtime == 1234567);
  for (int i = 2; i < 8; i++) CHECK(!rc_file_provide(&p));
  CHECK(rc_file_provide(&p) == -1);
}

static void bad_archives(void) {
  const member m[] = {{"a.bnk", big, 70000}, {"b.wem", big, 80000}};
  mkdir("base", 0755);
  rc_asset_edit("a.bnk", grow, NULL);
  rc_asset_mods_loaded();
  write_psarc("base/cut.psarc", m, 2), write_psarc("base/data.psarc", m, 2);
  truncate("base/cut.psarc", 100);
  buf d = read_all("base/data.psarc");
  truncate("base/data.psarc", (off_t)d.n - 10);  // the file that isn't edited runs over the end
  write_all("base/no.psarc", "text", 4);
  CHECK(as_it_is("base/cut.psarc") && as_it_is("base/data.psarc") && as_it_is("base/no.psarc"));
  CHECK(lines(".psarc can't be read: the game's own, without edits\n") == 2);
  CHECK(lines("base/data.psarc can't be made again: the game's own, without edits\n") == 1);
  free(d.b);
}

// Many threads open an archive while its edits are made, and an edit that reads the same archive gets the game's own
static int reads_itself(void *user, const uint8_t *in, size_t n, rc_asset_out *out) {
  atomic_fetch_add(&slow_runs, 1);
  usleep(100000);
  CHECK(as_it_is("audio.psarc") && !rc_asset_file("cache7.7z", NULL, 0));
  rc_asset_set(out, "slow", 4);
  return 1;
}
static void *archive_opener(void *arg) {
  struct stat st;
  int fd = rc_file_open("audio.psarc", O_RDONLY);
  void *n = fd >= 0 && rc_file_served(fd) && !rc_file_fstat(fd, &st) ? (void *)(uintptr_t)st.st_size : NULL;
  rc_file_close(fd);
  return n;
}
static void archive_threads(void) {
  pthread_t t[8];
  void *n[8];
  write_psarc("audio.psarc", (member[]){{"a.bnk", "quick", 5}, {"b.wem", big, 80000}}, 2);
  rc_asset_mods_loaded();
  rc_asset_edit("a.bnk", reads_itself, NULL);  // the first edit, once the mods have loaded: the game has opened nothing
  for (int i = 0; i < 8; i++) pthread_create(&t[i], NULL, archive_opener, NULL);
  for (int i = 0; i < 8; i++) pthread_join(t[i], &n[i]);
  for (int i = 0; i < 8; i++) CHECK(n[i] && n[i] == n[0]);
  CHECK(slow_runs == 1);
}

// --- the helpers (rc_asset_help.h)
static int json_is(const char *text, const char *path, const char *want) {
  size_t len = 0;
  const char *v = rc_json_find(text, strlen(text), path, &len);
  return want ? v && len == strlen(want) && !memcmp(v, want, len) : !v;
}
static void helpers(void) {
  static const char t[] = "\xEF\xBB\xBF{ \"a\" : { \"b}\" : \"x\\\",]\", \"c\":[1 , [2,{}],\t-3.5e1, {\"d\":null}]\r\n}, \"e\":true}";
  CHECK(json_is(t, "a/b}", "\"x\\\",]\"") && json_is(t, "a/c/0", "1") && json_is(t, "a/c/1", "[2,{}]"));
  CHECK(json_is(t, "a/c/2", "-3.5e1") && json_is(t, "a/c/3/d", "null") && json_is(t, "e", "true"));
  CHECK(json_is(t, "a/c/1/1", "{}") && json_is(t, "", t + 3) && json_is(" 5", "", "5"));
  static const char *const none[] = {"b", "A", "a/c/4", "a/c/x", "a/c/-1", "a/c//", "a/c/1/1/x", "e/x", "a/b}/x", "/a"};
  for (size_t i = 0; i < sizeof none / sizeof *none; i++) CHECK(json_is(t, none[i], NULL));
  CHECK(json_is("", "a", NULL) && json_is("", "", NULL) && json_is("{}", "a", NULL) && json_is("[]", "0", NULL));
  size_t n = 0, len = 0;
  char *r = rc_json_replace(t, sizeof t - 1, "a/c", "\"new\"", &n);
  CHECK(r && n == strlen(r) && json_is(r, "a/c", "\"new\"") && json_is(r, "e", "true") && json_is(r, "a/b}", "\"x\\\",]\""));
  free(r);
  CHECK(!rc_json_replace(t, sizeof t - 1, "a/z", "1", &n));
  for (size_t cut = 0; cut < sizeof t - 1; cut++) {  // cut anywhere: nothing past the end (run it with -fsanitize=address)
    char *c = malloc(cut ? cut : 1);
    memcpy(c, t, cut);
    CHECK(!rc_json_find(c, cut, "e", &len) || cut > sizeof t - 7);
    rc_json_find(c, cut, "a/c/3/d", &len);
    free(c);
  }
  static const uint8_t b[] = "BKHD\3\0\0\0abcHIRC\0\0\0\0DATA\2\0\0\0xy";
  const uint8_t *p = rc_bnk_find(b, sizeof b - 1, "DATA", &len);
  CHECK(p == b + 27 && len == 2 && rc_bnk_find(b, sizeof b - 1, "HIRC", &len) == b + 19 && len == 0);
  CHECK(!rc_bnk_find(b, sizeof b - 1, "DIDX", &len) && !rc_bnk_find(b, sizeof b - 2, "DATA", &len) &&
        !rc_bnk_find(b, 3, "BKHD", &len) && !rc_bnk_find(b, 0, "BKHD", &len));
}

// --- damaged archives
static void damaged(const char *line) {
  rc_asset_edit("manifests/list.txt", add, "x");
  rc_asset_edit("manifests/other.json", add, "y");
  rc_asset_edit("gfxassets/views/ge_game.gfx", add, "z");
  CHECK(!rc_asset_file("cache7.7z", NULL, 0) && lines(line) == 1);
}
static void cut_archive(void) {
  buf p = read_all("cache.psarc");
  write_all("cache.psarc", p.b, p.n / 2);
  damaged("cache7.7z can't be read from cache.psarc: the game's own, without edits\n");
}
static void cut_table(void) {
  truncate("cache.psarc", 60);
  damaged("no cache7.7z to be read from cache.psarc: the game's own, without edits\n");
  write_all("static.psarc", "PSAR", 4);
  CHECK(!rc_asset_file("gfxassets/views/ge_game.gfx", NULL, 0) && lines("no gfxassets/views/ge_game.gfx") == 1);
}
static void no_archive(void) {
  unlink("cache.psarc");
  damaged("no cache7.7z to be read from cache.psarc: the game's own, without edits\n");
}
static void bad_7z(void) {
  buf seven = cache7(LIST);
  seven.b[seven.n - 9] ^= 1;  // its header
  write_psarc("cache.psarc", (member[]){{"cache7.7z", seven.b, seven.n}}, 1);
  damaged("[rc] file edits: cache7.7z: ");
}
static void bad_file(void) {  // one file's packed bytes: its edits are left out, the other file's are made
  buf seven = cache7(LIST);
  seven.b[36] ^= 1;
  write_psarc("cache.psarc", (member[]){{"cache7.7z", seven.b, seven.n}}, 1);
  rc_asset_edit("manifests/list.txt", add, "x");
  rc_asset_edit("manifests/other.json", add, "y");
  const char *f = rc_asset_file("cache7.7z", NULL, 0);
  CHECK(file_has(f, "manifests/other.json", "{ \"other\" : 1 }y", 16) && file_has(f, "big.bin", big, sizeof big));
  CHECK(lines("manifests/list.txt in cache7.7z can't be read: its edits are skipped\n") == 1);
}

// Any byte changed and any length cut: read or refused, and nothing more (run it with -fsanitize=address,undefined)
static void try_7z(const uint8_t *b, size_t n) {
  uint8_t *copy = malloc(n ? n : 1);  // exactly as long as it is
  memcpy(copy, b, n);
  char why[128];
  rc_7z *z = rc_7z_open(copy, n, why, sizeof why);
  for (int i = 0; z && i < rc_7z_files(z); i++) {
    size_t len, out_len;
    uint8_t *d = rc_7z_read(z, i, &len);
    if (d) free(rc_7z_rewrite(z, 1, &i, (const uint8_t *const[]){d}, &len, &out_len));
    free(d);
  }
  rc_7z_close(z);
  free(copy);
}
static void try_psarc(const buf *p, size_t n) {
  uint8_t key[32];
  rc_psarc_key_from_hex(KEY, key);
  write_all("x.psarc", p->b, n);
  rc_psarc *a = rc_psarc_open("x.psarc", key);
  for (int i = 0; a && i < 2; i++) {
    size_t len;
    free(rc_psarc_read(a, i, &len));
  }
  rc_psarc_new *w = a ? rc_psarc_edit(a, 1, (int[]){1}, (const uint8_t *const[]){(const uint8_t *)"new"},
                                      (size_t[]){3}, key) : NULL;
  int fd = w ? rc_file_open("x.psarc", O_RDONLY) : -1;
  for (int64_t at = 0, got = 1; fd >= 0 && got > 0; at += got) {
    char b[5000];
    got = rc_psarc_new_read(w, fd, b, sizeof b, at);
  }
  if (fd >= 0) rc_file_close(fd);
  rc_psarc_new_free(w);
  rc_psarc_close(a);
}
static void any_damage(void) {
  static const char text[] = "a few words, a few words more";
  static const uint8_t flips[] = {0x01, 0x80, 0xFF};
  buf z = make_7z((member[]){{"a.txt", text, sizeof text}, {"b.txt", text + 3, 9}}, 2);
  for (size_t i = 0; i < z.n; i++) {
    try_7z(z.b, i);
    for (int k = 0; k < 3; k++) {
      z.b[i] ^= flips[k];
      try_7z(z.b, z.n);
      // past the checksums, which would refuse most of it: the header's and the start's made right again
      buf y = {0};
      put(&y, z.b, z.n);
      uint64_t at = 0, len = 0;
      for (int j = 7; j >= 0; j--) at = at << 8 | y.b[12 + j], len = len << 8 | y.b[20 + j];
      if (at < y.n && len <= y.n && 32 + at + len <= y.n) {
        const uint32_t h = (uint32_t)crc32(0, y.b + 32 + at, (uInt)len);
        for (int j = 0; j < 4; j++) y.b[28 + j] = (uint8_t)(h >> (8 * j));
      }
      const uint32_t s = (uint32_t)crc32(0, y.b + 12, 20);
      for (int j = 0; j < 4; j++) y.b[8 + j] = (uint8_t)(s >> (8 * j));
      try_7z(y.b, y.n);
      free(y.b);
      z.b[i] ^= flips[k];
    }
  }
  for (int enc = 0; enc < 2; enc++) {
    buf p = make_psarc((member[]){{"a.txt", text, sizeof text}, {"b.bin", big, 70000}}, 2, enc ? encrypt_table : NULL);
    for (size_t i = 0; i < p.n; i += i < 300 ? 1 : 997) {
      try_psarc(&p, i);
      for (int k = 0; k < 3; k++) p.b[i] ^= flips[k], try_psarc(&p, p.n), p.b[i] ^= flips[k];
    }
    free(p.b);
  }
  free(z.b);
  CHECK(1);
}

static const struct {
  const char *name;
  void (*run)(void);
} CASES[] = {{"two_mods", two_mods}, {"failing", failing}, {"none_changes", none_changes},
             {"nothing_registered", nothing_registered}, {"movie", movie}, {"sources", sources},
             {"write_fails", write_fails}, {"old_and_late", old_and_late}, {"refusals", refusals},
             {"archive", archive}, {"scene", scene}, {"overlay", overlay}, {"over_a_mods", over_a_mods},
             {"bad_archives", bad_archives}, {"threads", threads}, {"archive_threads", archive_threads}, {"helpers", helpers}, {"cut_archive", cut_archive}, {"cut_table", cut_table}, {"no_archive", no_archive},
             {"bad_7z", bad_7z}, {"bad_file", bad_file}, {"any_damage", any_damage}};

int main(int argc, char **argv) {
  int failed = 0;
  char work[1100];
  if (argc < 2 || !realpath(argv[1], out_dir)) return 2;
  snprintf(work, sizeof work, "%s/assets-work" BITS, out_dir);
  uint32_t s = 7;
  for (size_t i = 0; i < sizeof big; i++) s = s * 1103515245u + 12345u, big[i] = (char)(s >> (i < 70000 ? 16 : 28));
  for (size_t i = 0; i < sizeof CASES / sizeof *CASES; i++) {
    fflush(NULL);
    pid_t p = fork();
    if (!p) {
      char dir[1200], rm[1300];
      snprintf(dir, sizeof dir, "%s/%s", work, CASES[i].name);
      snprintf(rm, sizeof rm, "rm -rf '%s' && mkdir -p '%s'", dir, dir);
      if (system(rm) || chdir(dir)) _exit(2);
      real_err = fdopen(dup(2), "w");
      if (!freopen("log", "w", stderr)) _exit(2);
      game_files();
      CASES[i].run();
      read_log();
      if (bad) fprintf(real_err, "%s's log:\n%s", CASES[i].name, logged);
      else if (system(rm)) _exit(2);
      fflush(real_err);
      _exit(bad != 0);
    }
    int st = 0;
    waitpid(p, &st, 0);
    if (st) failed++, fprintf(stderr, "test_assets" BITS ": %s: status 0x%x\n", CASES[i].name, st);
  }
  printf("test_assets" BITS ": %zu cases, %s\n", sizeof CASES / sizeof *CASES, failed ? "FAILED" : "ok");
  return failed != 0;
}
