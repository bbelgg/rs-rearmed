// Learn & Play's program on Linux: what its start (win-x86/app/lp_main.c, in its __linux__ branches) does that the
// Mac's does with macOS's own calls (lp_host.c), and its window on SDL 3 (lp_window.c).
#ifndef LP_HOST_H
#define LP_HOST_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>

// The folder the program is in, from /proc/self/exe (compat's _NSGetExecutablePath answers with the Mac game's).
void lp_host_exe_dir(char *dir, size_t n);
// --warm-shaders, the Mac's Metal warm-up: nothing to warm on Linux; says so. An exit status (0).
int lp_host_warm_shaders(void);
// The home: LP_HOME, else learn-play/ in the Linux edition's own (RS_NATIVE_HOME, else rs-rearmed under
// XDG_DATA_HOME, else ~/.local/share/rs-rearmed), as linux/src/main.c finds that.
void lp_host_home(char *home, size_t n);
// The network guard, before anything else: its log in <home>/logs/netguard.log (RS_NETGUARD_LOG wins), its system-
// call filter, and the Linux program's two lines about them. 0 with the filter in force (mods may load), else -1.
int lp_host_guard(const char *home);
// Installed: the program is in <home>/image, beside the game's image and the DLLs (stage 3's setup puts it there).
int lp_host_installed(const char *exe_dir, const char *home);
// A message box (SDL's, which needs no window and no SDL_Init; without a display only the log has it), then exit 1.
void lp_host_fail(const char *msg) __attribute__((noreturn));
// TARGET is on a drive (/media/<user>/<drive>, /media/<drive>, /run/media/<user>/<drive>, /mnt/<drive>) that is not
// mounted: 1, with the drive's name in NAME. Linux's counterpart of the Mac's /Volumes.
int lp_host_drive_missing(const char *target, char *name, size_t n);
// Steam's list of accounts: $RS_STEAM_DIR/config/loginusers.vdf, else in the first of the usual Steam folders that
// has a library (shims/steam/src/shim.cpp: linux_steam_root).
void lp_host_loginusers(char *path, size_t n);
// A fault: where in the guest window, and the host stack (the pc, the word at the stack pointer, the frame-pointer
// chain), as offsets in the program for addr2line. MEM: the guest window's base (rc_mem).
void lp_host_fault(int sig, siginfo_t *si, void *uc, const uint8_t *mem);

// The window (lp_window.c): SDL's start on the main thread before the game's thread, then its events there.
void lp_window_init(void);
void lp_window_loop(void);  // (never returns: the game's thread ends the process)

#endif
