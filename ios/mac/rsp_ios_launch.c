// tools/play-native/launch.sh's work, for the Mac edition on iOS: what the Mac's launcher does before it starts the
// game, done by the app before rcapp_main, for the app's Documents folder (the Mac's RS Re-ARMed folder, RS_NATIVE_HOME):
//   - the game's copy in game/ is complete (.rearmed/manifest.json, written last by the copy), else the failure alert;
//   - settings.env and options.env, then the copy's Steam facts (.rearmed/steam.env), read by Learn & Play's reader
//     (win-x86/app/lp_settings.c, which tools/play-native/test_settings.py holds to the launcher's), and logged at the
//     top of last-run.log as the launcher does;
//   - static.psarc linked to the title logo's copy (RS_REARMED), Rocksmith.ini's forced keys ([Net] AutoLogin=0,
//     [Renderer.MacOS] DisableBrowser=1, [Audio] LatencyBuffer: rsp_ios_ini, which test_settings.py runs beside the
//     launcher's awk on the same files);
//   - stored Ubisoft credentials (crd) taken out of steam/ (the deploy refuses them; a second guard, as on the Mac);
//   - the Steam layer in stub mode with its cloud in steam/, and, without Steam's list of accounts (iOS never has
//     one), the account whose saves are there;
//   - the network guard's log, logs/netguard.log, and the guard started (on iOS its decisions are bound, not
//     injected: rc_ios_bind.c).
// What the Mac launcher does and this doesn't: the drive and privacy checks (a device has no drives), the seeding from
// Steam's folder (ios/deploy_mac.sh copies the Mac's, once), the renderer's choice (iOS has only Metal), and a second
// game already running (iOS runs one).
#include <dirent.h>
#include <errno.h>
#include <fts.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "lp_settings.h"

void rs_ios_fail(const char *msg);  // ios/app/rs_ios.h
void rs_netguard_init(void);        // tools/ws8/netguard/netguard.c

// 1-16, as a string, or "" (launch.sh's ^([1-9]|1[0-6])$)
static const char *latency(const char *v) {
  if (!v) return "";
  size_t n = strlen(v);
  if (n == 1 && v[0] >= '1' && v[0] <= '9') return v;
  if (n == 2 && v[0] == '1' && v[1] >= '0' && v[1] <= '6') return v;
  return "";
}

static int starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }

// Rocksmith.ini in GAME, as launch.sh writes it: what the game saved stays (the copy's file, else the one the copy
// came with, .rearmed/Rocksmith.ini, else none), with [Net] AutoLogin=0 and [Renderer.MacOS] DisableBrowser=1 forced,
// and [Audio] LatencyBuffer from RS_LATENCY_BUFFER (1-16) when set, else what the game saved. Each forced key goes
// first in its section, every section that has none is added at the end, and line ends are \n. 0, or -1 (errno).
int rsp_ios_ini(const char *game) {
  char path[1200], src[1200], tmp[1200], lbuf[8] = "";
  snprintf(path, sizeof path, "%s/Rocksmith.ini", game);
  const char *lb = latency(getenv("RS_LATENCY_BUFFER"));
  char *line = NULL;
  size_t cap = 0;
  ssize_t len;
  FILE *f;
  if (!*lb && (f = fopen(path, "r"))) {  // the game's own choice, in the copy's file only
    char sec[256] = "";
    while ((len = getline(&line, &cap, f)) > 0) {
      line[strcspn(line, "\n")] = 0;
      if ((len = (ssize_t)strlen(line)) && line[len - 1] == '\r') line[--len] = 0;
      if (line[0] == '[') snprintf(sec, sizeof sec, "%s", line);
      if (!strcmp(sec, "[Audio]") && starts(line, "LatencyBuffer=")) {
        snprintf(lbuf, sizeof lbuf, "%s", latency(line + 14));
        break;
      }
    }
    fclose(f);
    lb = lbuf;
  }
  snprintf(src, sizeof src, "%s", path);
  if (access(src, F_OK)) snprintf(src, sizeof src, "%s/.rearmed/Rocksmith.ini", game);
  snprintf(tmp, sizeof tmp, "%s.new", path);
  FILE *out = fopen(tmp, "w");
  if (!out) return -1;
  int net = 0, ren = 0, aud = 0;
  char sec[256] = "";
  if ((f = fopen(src, "r"))) {
    while ((len = getline(&line, &cap, f)) > 0) {
      if (line[len - 1] == '\n') line[--len] = 0;
      // awk's records: \n ends one, and a \r before it goes (only the last: sub(/\r$/, ""))
      if (len && line[len - 1] == '\r') line[--len] = 0;
      if (line[0] == '[') snprintf(sec, sizeof sec, "%s", line);
      if (!strcmp(sec, "[Net]") && starts(line, "AutoLogin=")) continue;
      if (!strcmp(sec, "[Renderer.MacOS]") && starts(line, "DisableBrowser=")) continue;
      if (!strcmp(sec, "[Audio]") && *lb && starts(line, "LatencyBuffer=")) continue;
      fprintf(out, "%s\n", line);
      if (!strcmp(line, "[Net]")) fprintf(out, "AutoLogin=0\n"), net = 1;
      if (!strcmp(line, "[Renderer.MacOS]")) fprintf(out, "DisableBrowser=1\n"), ren = 1;
      if (!strcmp(line, "[Audio]") && *lb) fprintf(out, "LatencyBuffer=%s\n", lb), aud = 1;
    }
    fclose(f);
  }
  free(line);
  if (!net) fprintf(out, "[Net]\nAutoLogin=0\n");
  if (!ren) fprintf(out, "[Renderer.MacOS]\nDisableBrowser=1\n");
  if (!aud && *lb) fprintf(out, "[Audio]\nLatencyBuffer=%s\n", lb);
  if (fclose(out)) return -1;
  return rename(tmp, path);
}

// Every file named crd under DIR deleted (launch.sh: find steam -name crd -type f -delete).
static void no_credentials(const char *dir) {
  char *const roots[] = {(char *)dir, NULL};
  FTS *t = fts_open(roots, FTS_PHYSICAL | FTS_NOCHDIR, NULL);
  for (FTSENT *e; t && (e = fts_read(t));)
    if (e->fts_info == FTS_F && !strcmp(e->fts_name, "crd")) {
      unlink(e->fts_path);
      fprintf(stderr, "launch: %s: stored credentials taken out\n", e->fts_path);
    }
  if (t) fts_close(t);
}

// The account whose saves are in STEAM, when there is one only (steam/<account>/221680): its 64-bit Steam ID.
static void the_one_account(const char *steam) {
  const char *now = getenv("RS_STEAM_ID");
  if (now && *now) return;
  DIR *d = opendir(steam);
  unsigned long long acct = 0;
  int n = 0;
  for (struct dirent *e; d && (e = readdir(d));) {
    char p[1300];
    struct stat st;
    if (!e->d_name[0] || strspn(e->d_name, "0123456789") != strlen(e->d_name)) continue;
    snprintf(p, sizeof p, "%s/%s/221680", steam, e->d_name);
    if (stat(p, &st) || !S_ISDIR(st.st_mode)) continue;
    acct = strtoull(e->d_name, NULL, 10);
    n++;
  }
  if (d) closedir(d);
  if (n != 1) return;
  char id[32];
  snprintf(id, sizeof id, "%llu", 76561197960265728ull + acct);
  setenv("RS_STEAM_ID", id, 1);
}

// HOME: Documents. GAME_RUN: the game is to start (not a check run, not the stub engine), so its copy must be there.
void rsp_ios_launch(const char *home, int game_run) {
  char game[1100], p[1200], steam[1100], msg[1400];
  snprintf(game, sizeof game, "%s/game", home);
  snprintf(steam, sizeof steam, "%s/steam", home);
  if (game_run) {
    snprintf(p, sizeof p, "%s/.rearmed/manifest.json", game);
    if (access(p, F_OK)) {
      struct stat st;
      snprintf(p, sizeof p, "%s/.rearmed", game);
      if (!lstat(game, &st) && S_ISLNK(st.st_mode) && stat(game, &st))
        snprintf(msg, sizeof msg, "The game files are not where the link to them points (%s). Copy them again with "
                 "ios/deploy_mac.sh.", game);
      else if (!access(p, F_OK))
        snprintf(msg, sizeof msg, "The copy of the game files is incomplete (a copy was stopped). Copy them again "
                 "with ios/deploy_mac.sh.");
      else
        snprintf(msg, sizeof msg, "RS Re-ARMed has no copy of the game files yet. Copy them from the Mac with "
                 "ios/deploy_mac.sh.");
      fprintf(stderr, "launch: %s\n", msg);
      rs_ios_fail(msg);
    }
  }
  mkdir(steam, 0755);

  char settings[1200], options[1200], steam_env[1200];
  snprintf(settings, sizeof settings, "%s/settings.env", home);
  snprintf(options, sizeof options, "%s/options.env", home);
  snprintf(steam_env, sizeof steam_env, "%s/.rearmed/steam.env", game);
  lp_settings_apply(settings);
  lp_options_apply(options);
  lp_steam_env_apply(steam_env);
  lp_settings_log(settings, stderr);
  lp_options_log(options, stderr);
  lp_steam_env_log(stderr);

  if (game_run) {
    // the title logo: static.psarc is a link to one of the two copies
    char logo[1200];
    const char *r = getenv("RS_REARMED");
    snprintf(logo, sizeof logo, "%s/static.psarc.rearmed", game);
    const char *to = !access(logo, F_OK) && !(r && !strcmp(r, "0")) ? "static.psarc.rearmed" : "static.psarc.original";
    snprintf(p, sizeof p, "%s/static.psarc", game);
    unlink(p);
    if (symlink(to, p)) fprintf(stderr, "launch: static.psarc: %s\n", strerror(errno));
    if (rsp_ios_ini(game)) fprintf(stderr, "launch: Rocksmith.ini not written: %s\n", strerror(errno));
  }
  no_credentials(steam);
  the_one_account(steam);

  setenv("RS_STEAM_MODE", "stub", 1);
  setenv("RS_STEAM_DATA_DIR", steam, 1);
  setenv("RS_STEAM_GAME_DIR", game, 1);  // GetAppInstallDir, where the game looks for dlc/: not the app's bundle
  setenv("RS_NATIVE_HOME", home, 1);
  snprintf(p, sizeof p, "%s/logs/netguard.log", home);
  setenv("RS_NETGUARD_LOG", p, 1);
  rs_netguard_init();
}
