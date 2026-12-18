// A third and a fourth player in a song (RS_MODS_PLAYERS, players.h): the scene their parts of it are in.
// Written as a mod is (rc_mod.h), one source for every edition; nothing here runs with the switch unset.
//
// A song for two has a scene of its own (base/game_split.psarc) with, for each player, a place in the world for the
// highway, a camera that follows it and an object the player's part of the song starts from. The installer's overlay
// (tools/play-native/cache_overlay.py) makes a copy with the same for players 3 and 4, Update/game_split.psarc. The
// engine opens that archive as a file, not by a name in the patch container as the overlay's others, so it is given
// the copy's bytes for it here (rc_file.h). Without the copy a song is for the game's two.
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rc_mod.h"

#include "rc_file.h"

#include "mods_shared.h"
#include "players_song.h"

static int g_there;  // looked for as the game opens its first archive; the scene's is opened as a song begins
int rs_players_scene(void) { return g_there; }

static int copy_beside(const char *path, const char *own, char *copy, size_t n) {
  const size_t k = strlen(path), m = strlen(own);
  if (k <= m || strcasecmp(path + k - m, own)) return 0;
  return snprintf(copy, n, "%.*s/Update/game_split.psarc", (int)(k - m), path) < (int)n;
}

int rs_players_scene_path(const char *path, char *copy, size_t n) {
  return copy_beside(path, "/base/game_split.psarc", copy, n);
}

static int info_of(int fd, rc_file_info *info) {
  struct stat st;
  if (fstat(fd, &st) || !S_ISREG(st.st_mode)) return 0;
  info->size = st.st_size;
  info->mtime = st.st_mtime;
  return 1;
}

static void *scene_open(void *user, const char *path, rc_file_info *info) {
  (void)user;
  char copy[1024];
  if (!g_there && copy_beside(path, "/cache.psarc", copy, sizeof copy)) {
    g_there = !access(copy, R_OK);
    if (!g_there)
      rs_mods_logf("players: no Update/game_split.psarc (made without RS_MODS_PLAYERS): songs are for two");
    return 0;
  }
  if (!g_there || !rs_players_scene_path(path, copy, sizeof copy)) return 0;
  int fd = open(copy, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return 0;
  if (!info_of(fd, info)) {
    close(fd);
    return 0;
  }
  return (void *)(intptr_t)(fd + 1);
}

static int64_t scene_read(void *user, void *file, void *buf, uint64_t n, int64_t off) {
  (void)user;
  return pread((int)(intptr_t)file - 1, buf, (size_t)n, (off_t)off);
}

static void scene_close(void *user, void *file) {
  (void)user;
  close((int)(intptr_t)file - 1);
}

static int scene_stat(void *user, const char *path, rc_file_info *info) {
  (void)user;
  char copy[1024];
  if (!g_there || !rs_players_scene_path(path, copy, sizeof copy)) return 0;
  int fd = open(copy, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return 0;
  const int is = info_of(fd, info);
  close(fd);
  return is;
}

int rs_players_scene_start(void) {
  static const rc_file_provider p = {.open = scene_open, .read = scene_read, .close = scene_close, .stat = scene_stat};
  if (!rc_file_provide(&p)) return 1;
  rs_mods_logf("players: no scene for players 3 and 4 (too many file providers)");
  return 0;
}
