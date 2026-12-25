// The word to the player when a mod was left out as too old (rc_mods.c): the Mac's two apps, once the mods have loaded and
// before the game has a window. The player goes to the installer, which updates or removes it, or plays without it. With
// no answer in a minute the game starts: a player at a controller, or a run with nobody there. Linux's start asks the
// same before the game is run (linux/install/rs_mods.py). (Here and not beside rc_mods.c: a header added to the runtime
// has the game translated again, win-x86/install/lp_build.py.)
#ifndef RC_MODS_TELL_H
#define RC_MODS_TELL_H

#include <CoreFoundation/CoreFoundation.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>

#define RC_INSTALLER_ID "io.github.bbelgg.rs-rearmed.installer"  // tools/installer/build.sh

extern char **environ;
int rc_mods_too_old(char *names, size_t n);  // rc_mods.c

// 1 when the player chose first
static int rc_mods_alert(const char *title, const char *text, const char *first, const char *second, double seconds) {
  CFStringRef s[4];
  const char *const c[4] = {title, text, first, second};
  for (int i = 0; i < 4; i++) s[i] = c[i] ? CFStringCreateWithCString(0, c[i], kCFStringEncodingUTF8) : 0;
  CFOptionFlags r = kCFUserNotificationCancelResponse;
  SInt32 failed = CFUserNotificationDisplayAlert(seconds, kCFUserNotificationCautionAlertLevel, 0, 0, 0, s[0], s[1], s[2],
                                                 s[3], 0, &r);
  for (int i = 0; i < 4; i++)
    if (s[i]) CFRelease(s[i]);
  return !failed && (r & 3) == kCFUserNotificationDefaultResponse;
}

static void rc_mods_tell(void) {
  char names[512], title[640];
  int n = rc_mods_too_old(names, sizeof names);
  if (!n) return;
  snprintf(title, sizeof title, "%s %s with this version of RS Re-ARMed", names, n > 1 ? "don't work" : "doesn't work");
  if (!rc_mods_alert(title, n > 1 ? "The game starts without them. Update or remove them in the RS Re-ARMed Installer."
                                  : "The game starts without it. Update or remove it in the RS Re-ARMed Installer.",
                     "Update or Remove\u2026", n > 1 ? "Play Without Them" : "Play Without It", 60))
    return;
  char *const argv[] = {"open", "-b", RC_INSTALLER_ID, 0};
  pid_t pid;
  int status = -1;
  if (!posix_spawn(&pid, "/usr/bin/open", 0, 0, argv, environ)) waitpid(pid, &status, 0);
  if (!status) {
    fprintf(stderr, "[rc] the installer was opened to update or remove a mod: the game doesn't start\n");
    exit(0);  // (not _exit: a start that ends without exit's handlers counts as one of Metal's crashes, rsp_renderer.c)
  }
  rc_mods_alert("The RS Re-ARMed Installer isn't on this Mac",
                "Get it from github.com/bbelgg/rs-rearmed/releases. The game starts now, without the mod.", "OK", 0, 60);
}

#endif
