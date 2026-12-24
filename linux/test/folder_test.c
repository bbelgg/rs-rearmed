// A name in a folder whatever its letter case, with the folder's names kept (tools/ws7/recomp/runtime/rc_folder.c), on
// folders of its own: every answer is the one that reading the folder again gives, whoever changed it and however
// coarse its file system's times are, for the reads it should take and no more; two threads at once; and a slow folder
// holds up no question about another. The clocks and the folders' times are the test's.
//
//   folder_test       the names kept
//   folder_test off   RS_FOLDER_CACHE=0: every question reads the folder
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

// The world as rc_folder.c sees it: this clock (ms), and each folder's time as its file system would have set it
#define DIRS 40
static _Atomic long long now_ms = 1000000000000ll;
static long long set_at[DIRS];     // when a folder changed last, by its number (the last digits of its name)
static int grain_ms = 1;           // the file system's times are a multiple of this
static int times_stand;            // a file system that sets no times
static atomic_int reads;           // folders read
static atomic_int slow = -1;       // the folder whose reading waits
static atomic_int slow_waits;
static int number(const char *dir) { return atoi(dir + strlen(dir) - 2); }

static int t_stat(const char *dir, struct stat *st) {
  int r = stat(dir, st);
  long long set = __atomic_load_n(&set_at[number(dir)], __ATOMIC_ACQUIRE) / grain_ms * grain_ms / 1000;
  st->st_mtime = st->st_ctime = (time_t)(times_stand ? 1 : set);
  return r;
}
static DIR *t_opendir(const char *dir) {
  atomic_fetch_add(&reads, 1);
  if (number(dir) == atomic_load(&slow)) {
    atomic_store(&slow_waits, 1);
    while (atomic_load(&slow) >= 0) usleep(1000);
  }
  return opendir(dir);
}
static time_t t_time(void) { return (time_t)(atomic_load(&now_ms) / 1000); }
static int t_clock(struct timespec *t) {
  long long ms = atomic_load(&now_ms) + 12345678;
  *t = (struct timespec){ms / 1000, ms % 1000 * 1000000};
  return 0;
}
#define stat(dir, st) t_stat(dir, st)
#define opendir(dir) t_opendir(dir)
#define time(p) t_time()
#define clock_gettime(which, t) t_clock(t)
#include "../../tools/ws7/recomp/runtime/rc_folder.c"
#undef stat
#undef opendir
#undef time
#undef clock_gettime

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

static char root[512], dir[DIRS][600];

static void changed(int d) { __atomic_store_n(&set_at[d], atomic_load(&now_ms), __ATOMIC_RELEASE); }
static void put(int d, const char *name) {
  char p[1024];
  snprintf(p, sizeof p, "%s/%s", dir[d], name);
  FILE *f = fopen(p, "w");
  CHECK(f && !fclose(f));
  changed(d);
}
static void gone(int d, const char *name) {
  char p[1024];
  snprintf(p, sizeof p, "%s/%s", dir[d], name);
  CHECK(!unlink(p));
  changed(d);
}
static void renamed(int d, const char *from, const char *to) {
  char a[1024], b[1024];
  snprintf(a, sizeof a, "%s/%s", dir[d], from);
  snprintf(b, sizeof b, "%s/%s", dir[d], to);
  CHECK(!rename(a, b));
  changed(d);
}
// asks for a name: what is found, "" when nothing is
static const char *ask(int d, const char *name) {
  static _Thread_local char out[NAME_MAX + 1];
  snprintf(out, sizeof out, "%s", name);
  if (rc_folder_find(dir[d], out)) return out;
  CHECK(!strcmp(out, name));  // left as it was
  return "";
}
#define IS(d, name, want) CHECK(!strcmp(ask(d, name), want))
static void later(int ms) { atomic_fetch_add(&now_ms, ms); }
static int reads_of(void) { return atomic_exchange(&reads, 0); }

// One thread's questions about a folder of its own that it changes as it goes, and about one that nobody does
static void *asker(void *arg) {
  int d = (int)(intptr_t)arg;
  for (int k = 0; k < 400; k++) {
    char a[64], b[64];
    snprintf(a, sizeof a, "Song %d_p.psarc", k);
    snprintf(b, sizeof b, "sONG %d_P.PSARC", k);
    put(d, a);
    IS(d, b, a);
    IS(30, "ONE.TXT", "One.txt");
    IS(30, "two.txt", "");
    gone(d, a);
    IS(d, b, "");
  }
  return 0;
}
static void *slow_reader(void *arg) {
  (void)arg;
  IS(25, "NEW.TXT", "New.txt");
  return 0;
}
static void *slow_asker(void *arg) {
  (void)arg;
  IS(31, "ONE.TXT", "One.txt");
  return 0;
}

int main(int argc, char **argv) {
  int off = argc > 1 && !strcmp(argv[1], "off");
  setenv("RS_FOLDER_CACHE", off ? "0" : "1", 1);
  const char *tmp = getenv("TMPDIR");
  snprintf(root, sizeof root, "%s/folder_test_XXXXXX", tmp && *tmp ? tmp : "/tmp");
  CHECK(mkdtemp(root));
  for (int d = 0; d < DIRS; d++) {
    snprintf(dir[d], sizeof dir[d], "%s/%02d", root, d);
    CHECK(!mkdir(dir[d], 0700));
    changed(d);
  }

  // 1. a folder of songs that has been as it is for a while: every name in other capitals and a hundred that aren't
  // there, for one reading of the folder; of two names that differ in case alone, the first in byte order
  char a[128], b[128];
  for (int k = 0; k < 3000; k++) {
    snprintf(a, sizeof a, "%05d - Some Band - A Song%d_p.psarc", k * 7, k);
    put(0, a);
  }
  put(0, "Both_p.psarc"), put(0, "both_p.psarc"), put(0, "BOTH_p.psarc");
  put(0, "caf\xc3\xa9.txt");
  later(5000);
  reads_of();
  for (int k = 0; k < 3000; k++) {
    snprintf(a, sizeof a, "%05d - Some Band - A Song%d_p.psarc", k * 7, k);
    snprintf(b, sizeof b, "%05d - some band - a song%d_P.PSARC", k * 7, k);
    IS(0, b, a);
  }
  for (int k = 0; k < 100; k++) {
    snprintf(b, sizeof b, "%05d - some band - no song%d_p.psarc", k * 7, k);
    IS(0, b, "");
  }
  IS(0, "bOTH_P.psarc", "BOTH_p.psarc");
  IS(0, "CAF\xc3\xa9.TXT", "caf\xc3\xa9.txt");
  IS(0, "", "");
  int n = reads_of();
  CHECK(off ? n == 3103 : n == 1);
  printf("%s: 3,003 questions of a folder of 3,004 names, %d readings of it\n", off ? "off" : "on", n);

  // 2. a song put in while the game runs, renamed and removed again: seen by the next question
  later(5000);
  put(0, "New Song_p.psarc");
  IS(0, "new song_p.psarc", "New Song_p.psarc");
  later(200);
  renamed(0, "New Song_p.psarc", "Newer_p.psarc");
  IS(0, "new song_p.psarc", "");
  IS(0, "NEWER_p.psarc", "Newer_p.psarc");
  later(5000);
  IS(0, "NEWER_p.psarc", "Newer_p.psarc");
  gone(0, "Newer_p.psarc");
  IS(0, "NEWER_p.psarc", "");
  later(5000);
  if (!off) {
    reads_of();
    for (int k = 0; k < 50; k++) IS(0, "nothing", "");  // settled again: read once and kept
    CHECK(reads_of() == 1);
    later(2000);
    IS(0, "nothing", "");  // and after 2 s once more
    CHECK(reads_of() == 1);
  }
  // a folder that isn't there, and one that goes and comes back (another folder under its name)
  snprintf(a, sizeof a, "x");
  CHECK(!rc_folder_find("/no such folder/00", a) && !strcmp(a, "x"));
  put(1, "Old.txt");
  later(5000);
  IS(1, "OLD.TXT", "Old.txt");
  gone(1, "Old.txt");
  CHECK(!rmdir(dir[1]));
  IS(1, "OLD.TXT", "");
  CHECK(!mkdir(dir[1], 0700));
  put(1, "New.txt");
  IS(1, "OLD.TXT", "");
  IS(1, "NEW.TXT", "New.txt");

  // 3. made-up file systems: a random walk of changes and questions, each answer held to the folder read again.
  // Times that are a multiple of 1 ms, 10 ms (exFAT), 1 s, 2 s (FAT)
  unsigned asked = 0, seen = 0;
  srandom(1);
  reads_of();
  for (int g = 0; g < 4; g++) {
    grain_ms = (int[]){1, 10, 1000, 2000}[g];
    for (int k = 0; k < 60000; k++) {
      int d = 2 + (int)(random() % 20);  // (more folders than are kept)
      static char have[DIRS][8];
      int w = (int)(random() % 8);  // name w, in one of two spellings
      snprintf(a, sizeof a, have[d][w] == 2 ? "NAME%d" : "Name%d", w);
      switch (random() % 40) {
      case 0:
        if (have[d][w]) {
          gone(d, a);
          have[d][w] = 0;
        } else {
          have[d][w] = (char)(1 + random() % 2);
          snprintf(a, sizeof a, have[d][w] == 2 ? "NAME%d" : "Name%d", w);
          put(d, a);
        }
        break;
      case 1:
        later((int)(random() % 3000));
        break;
      default:
        snprintf(b, sizeof b, "nAmE%d", w);
        IS(d, b, have[d][w] ? a : "");
        asked++, seen += have[d][w] != 0;
        if (!(random() % 4)) later(1);
      }
    }
  }
  CHECK(seen > asked / 4 && seen < asked * 3 / 4);
  n = reads_of();
  CHECK(off ? n == (int)asked : n < (int)asked);
  printf("%s: %u questions of folders that change, %d readings\n", off ? "off" : "on", asked, n);
  grain_ms = 1;

  // 4. a file system that sets no times: a new name is found 2 s later at the latest
  times_stand = 1;
  later(5000);
  IS(25, "new.txt", "");
  put(25, "New.txt");
  later(2000);
  IS(25, "new.txt", "New.txt");
  // and at once when the game made it, or has listed the folder since
  put(25, "Newer.txt");
  IS(25, "newer.txt", off ? "Newer.txt" : "");
  rc_folder_forget();
  IS(25, "newer.txt", "Newer.txt");
  // also when the folder's names were being read meanwhile, by a question begun before it: those count for that one alone
  atomic_store(&slow, 25), atomic_store(&slow_waits, 0);
  rc_folder_forget();
  pthread_t reader;
  CHECK(!pthread_create(&reader, 0, slow_reader, 0));
  while (!atomic_load(&slow_waits)) usleep(1000);
  gone(25, "Newer.txt");
  rc_folder_forget();
  atomic_store(&slow, -1);
  pthread_join(reader, 0);
  reads_of();
  IS(25, "newer.txt", "");
  CHECK(reads_of() == 1);
  times_stand = 0;

  // 5. threads, each with a folder it changes and all with one that stays
  put(30, "One.txt"), put(31, "One.txt");
  later(5000);
  pthread_t t[4];
  for (intptr_t k = 0; k < 4; k++) CHECK(!pthread_create(&t[k], 0, asker, (void *)(26 + k)));
  for (int k = 0; k < 4; k++) pthread_join(t[k], 0);

  // 6. a folder that takes its time to be read holds up no question about another
  atomic_store(&slow, 31), atomic_store(&slow_waits, 0);
  CHECK(!pthread_create(&t[0], 0, slow_asker, 0));
  while (!atomic_load(&slow_waits)) usleep(1000);
  IS(30, "ONE.TXT", "One.txt");
  IS(0, "bOTH_P.psarc", "BOTH_p.psarc");
  atomic_store(&slow, -1);
  pthread_join(t[0], 0);

  char cmd[600];
  snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
  CHECK(!system(cmd));
  printf("%s: ok\n", off ? "off" : "on");
  return 0;
}
