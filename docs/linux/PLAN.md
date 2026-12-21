# Linux: status and plan

Where the Linux edition stands, what is known to be wrong, and what comes next. Each item in full, with what was
measured and why: [the plan in full](details/PLAN.md). What has been done, by date: [LOG.md](LOG.md). The other
editions' plans: [Mac](../mac/PLAN.md), [Windows](../windows/PLAN.md).

## Status

| | |
|---|---|
| **Release** | Released from 1.23.0: an AppImage beside the Mac installer ([INSTALL.md](INSTALL.md#1-get-the-installer)). It can also be built from git. |
| **The game** | Played: menus, official and custom songs from a library of about 2,000, the tuner, calibration, note detection, lessons with their videos, full screen. |
| **Sound** | PipeWire, JACK or PulseAudio, or the sound cards through ALSA, with an exclusive mode. About 21 ms from the string to the game's sound ([Performance](PERFORMANCE.md)). |
| **Picture** | OpenGL through EGL, on Mesa or NVIDIA's driver: render scale, sharpening, MSAA, anisotropic filtering, the performance overlay (MangoHud's). |
| **Fixes and mods** | The built-in fixes all run. Mods load as `.so` files, behind the network guard. rearmed-mods has a Linux build from its 0.22.0, with every mod but ToneHost and Song Stems. |
| **Install** | The installer sets the game up from your own Steam, in a window like the Mac installer's. The program is an AppImage for glibc 2.35 and up. |
| **Learn & Play** | Plays (not released): the Windows game, built on your PC by the installer ([INSTALL.md](INSTALL.md#learn--play), [details](details/PLAN.md#status)). |
| **arm64** | Beta (not released): the arm64 AppImage sets up either game, built on your PC ([INSTALL.md](INSTALL.md#arm64-beta)). Learn & Play plays on the two arm64 PCs below. The Mac game plays smoothly on the M1, with a Real Tone Cable and the lessons' videos ([ARM64.md](ARM64.md#where-the-mac-game-stands)); not tried on the Raspberry Pi. |

The edition was asked for in the project's issue 18, by a player on Bazzite. It was first played on 2026-11-28.

### Tested on

| PC | CPU and graphics | Sound | Steam |
|---|---|---|---|
| The Bazzite PC (Bazzite 45), where it is played | AMD Ryzen 5 PRO 4650GE with its Radeon graphics | PipeWire | Valve's |
| A Steam Deck (SteamOS 3.9) | its own | PipeWire | Valve's |
| An Arch desktop | Intel Core i7-6850K, NVIDIA GeForce RTX 2080 Ti | PulseAudio, then PipeWire | Valve's |
| An Ubuntu 24.04 PC | Intel Core i7-4790S with its HD Graphics 4600 | Ubuntu's default | Canonical's snap |
| An Ubuntu 26.04.1 PC | Intel Core i7-7700 with its HD Graphics 630 | Ubuntu's default | Canonical's snap |
| The Linux Mint PC (Linux Mint 21.3) | Intel Core i7-4790S with its HD Graphics 4600 | PulseAudio | Ubuntu's package |
| A Raspberry Pi 5 (64-bit Raspberry Pi OS), arm64 beta: Learn & Play | its own, with V3D 7.1 graphics | PipeWire | Canonical's snap, run by FEX |
| An M1 MacBook Air (Fedora Asahi Remix), arm64 beta: both games | Apple M1 | PipeWire | not recorded |

Songs have been played on each. Details: [Status](details/PLAN.md#status).

## Open issues

| Issue | State |
|---|---|
| The Steam Deck's PipeWire crashed once while the game ran | Not understood yet. |
| PulseAudio itself, with the desktop's Sound settings window open: in some starts the guitar's sound waits 12 to 21 ms before the game reads it, instead of 3 to 9, until the game is restarted | Found on the Linux Mint PC, worst after PulseAudio's output had run dry. With the window closed it stayed at 3 to 7 ms ([Known issues](INSTALL.md#known-issues)). |
| Sound stops for about 0.4 s, at most once every two minutes, on one PC | Caused by a Wi-Fi card that is on but not connected, not by the game. Turning the Wi-Fi off fixes it. |
| Exclusive mode with an interface split into one input per channel (Behringer UMC, MOTU M2 and M4): a mono input hears the device's channels averaged, and a stereo pair is refused | Found by reading the code; not yet seen. |
| A cable pulled out and put back while the game runs wasn't heard again | Fixed for PulseAudio and exclusive mode; still to try through PipeWire. Rarer cases found by reading the code. |
| A sound server restarted while the game runs | Found by reading the code: no sound until the game is restarted. |
| One player sees their DLC's songs but not the game's own (issue 18) | Not seen here; waiting for their answer. |
| No renderer choice, no COLOR option, no ToneHost | These need macOS or the Metal renderer. |
| arm64 (not released): on a Raspberry Pi 5, about 19 frames a second at 1920x1080 | The Pi's GPU is the limit. A lower resolution is faster. |

Not tried yet: a standalone JACK server (jackd), Steam as a Flatpak or Debian's package, a second screen on GNOME,
two players with **Players** at 2, the mouse pointer with **Full resolution** on a real scaled desktop, the main menu's
ENUMERATE, and the AppImage on a desktop without FUSE. Every issue in full: [Open issues](details/PLAN.md#open-issues).

## Next work

With no promise of when:

- The first release's AppImage, downloaded from its page, played.
- A third and a fourth player (not released): a beta, on by default, from the Mac's code, and played on Linux. What it
  costs on a Steam Deck's graphics is still to be measured.
- Song Stems on Linux: its helper is on branches of rearmed-mods' fork, with work left.
- Steam as a Flatpak, and Debian's own package.
- JACK: its delay measured, and its input handled as PipeWire's is.
- RS Re-ARMed's copy of the game on another drive than the home folder, as the Mac's **Game files** choice allows.
- Steady latency for USB audio on by default, once more interfaces have been tried.
- Buffers of 32 frames, and one PipeWire loop for all the game's inputs.
- One case-insensitive file lookup shared with the iPhone and iPad app.
- arm64: the Mac game on a Raspberry Pi 5, its setup with Steam's own download, and the sound of its lessons' videos.
- The review's smaller points: the guard's list of link openers, the program checking the image itself, and
  edge cases in exclusive mode and the real-time limits.

Every item in full: [Next work](details/PLAN.md#next-work).

## Decisions

- **The Mac game first.** Its 64-bit code runs as it is on an x86-64 Linux PC, and the Mac edition's fixes, hook
  points and names fit it. Learn & Play follows, translated and built on your PC as on the Mac (not released). So is the
  Mac game on arm64, whose processor can't run the game's own code.
- **Run the code, don't translate it**, behind the same interface the Mac edition's translated code has, so the fixes
  and mods stay one source.
- **A Darwin layer of our own**, not an existing macOS layer for Linux: the game needs a few hundred functions, most of
  them the C library's.
- **OpenGL, and no Vulkan backend.**
- **An AppImage built on Ubuntu 22.04**, with a `Makefile` of its own, not the Mac's CMake.
- **Offline by construction**, and no mods without the network guard's system-call filter.
- **Song Stems stays the Mac's for now.**
- **One release for every edition**, and the Mac edition unchanged by what Linux needs.

Why each was decided: [Decisions](details/PLAN.md#decisions).

## For the maintainer

- **Mods** find a few things different on Linux: the home is `~/.local/share/rs-rearmed`, the process is
  `rs-rearmed`, `rc_slide` is 0, and the network guard is in the program, not a library, with a system-call filter
  that keeps the game, and any program a mod starts, from opening a network socket, loopback included.
- **Shared code**: the edition's changes that reach the Mac and Learn & Play came first, in commits of their own,
  each checked on the Mac; its changes outside `linux/` that only Linux uses came with the edition's own commit.
- **Learn & Play on Linux** (not released): its changes to shared code leave the Mac's builds as they were, except
  two that are meant (`LP_THREAD_CPU`'s thread reading, and the 32-bit differential test setting rounding). Its mods
  are `.so` files in `learn-play/mods/`.

Each in full: [For the maintainer](details/PLAN.md#for-the-maintainer). The risks, the arm64 steps and the open
questions: [Risks](details/PLAN.md#risks), [arm64: the steps](details/PLAN.md#arm64-the-steps),
[Open questions](details/PLAN.md#open-questions).
