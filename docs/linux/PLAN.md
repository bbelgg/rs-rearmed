# Linux: status and plan

Where the Linux edition stands, what is known to be wrong, and what comes next. Each item in full, with what was
measured and why: [the plan in full](details/PLAN.md). What has been done, by date: [LOG.md](LOG.md). The other
editions' plans: [Mac](../mac/PLAN.md), [Windows](../windows/PLAN.md).

## Status

| | |
|---|---|
| **Release** | Released from 1.23.0, as an AppImage beside the Mac installer ([INSTALL.md](INSTALL.md#1-get-the-installer)). It can also be built from git. |
| **The game** | Played: menus, official and custom songs from a library of about 2,000, the tuner, calibration, note detection, lessons with their videos, full screen. |
| **Sound** | PipeWire, JACK or PulseAudio, or the sound cards through ALSA, with an exclusive mode. About 21 ms from the string to the game's sound ([Performance](PERFORMANCE.md)). |
| **Picture** | OpenGL through EGL, on Mesa or NVIDIA's driver. Render scale, sharpening, MSAA, anisotropic filtering, low-latency presentation, and MangoHud as the performance overlay. |
| **HDR** | Auto HDR, Real glow and Vivid colours on a Wayland desktop, off by default (not released). Seen on one HDR projector so far ([INSTALL.md](INSTALL.md#hdr)). |
| **Fixes and mods** | All the built-in fixes run. Mods load as `.so` files, behind the network guard. rearmed-mods has a Linux build from its 0.22.0, with every mod but ToneHost and Song Stems. |
| **Install** | The installer sets the game up from your own Steam, in a window like the Mac installer's. The program is an AppImage for glibc 2.35 and up. |
| **Learn & Play** | Plays (new in 1.24.0): the Windows game, built on your PC by the installer ([INSTALL.md](INSTALL.md#learn--play), [details](details/PLAN.md#status)). |
| **arm64** | Beta (new in 1.24.0): the arm64 AppImage sets up either game, built on your PC ([INSTALL.md](INSTALL.md#arm64-beta)). Learn & Play plays on the two arm64 PCs below. The Mac game plays smoothly on the M1, with a Real Tone Cable and the lessons' videos ([ARM64.md](ARM64.md#where-the-mac-game-stands)). On the Raspberry Pi 5 it has played songs in unattended runs, unseen and silent (not released). |
| **Android** | Beta (not released): the installer on an x86-64 PC builds either game's app and puts it on your phone ([INSTALL.md](INSTALL.md#on-an-android-phone-beta), [its status](../../android/README.md#status)). |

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
| The Steam Deck's PipeWire crashed once while the game ran. | Not understood yet. |
| The game could crash now and then as a menu opened or closed. | Fixed (not released). It was the original game's fault. The fix has run on x86-64. On arm64 the Mac game has been played with it. |
| PulseAudio: in some starts the guitar lags until you restart the game. | Seen on the Linux Mint PC, mostly with the desktop's Sound settings window open. Close it while you play ([Known issues](INSTALL.md#known-issues)). |
| The sound stops for about 0.4 s, at most once every two minutes, on one PC. | A Wi-Fi card that is on but not connected causes it, not the game. Turning the Wi-Fi off fixes it. |
| Exclusive mode reads some interfaces wrong (Behringer UMC, MOTU M2 and M4). | Predicted from the code; not seen yet. Use PipeWire or PulseAudio with them. |
| A cable pulled out and put back while the game runs wasn't heard again. | Fixed for PulseAudio and exclusive mode. Still to try through PipeWire. Some rarer cases are predicted from the code. |
| A sound server restarted while the game runs. | Predicted from the code: no sound until the game is restarted. |
| One player sees their DLC's songs but not the game's own (issue 18). | Not seen here. Waiting for their answer. |
| No renderer choice in the game's menu, no ToneHost. | These need macOS or the Metal renderer. The menu has HDR in COLOR's place (not released): COLOR's Vivid is one of its levels. |
| arm64 (new in 1.24.0): on a Raspberry Pi 5, about 20 frames a second at 1920x1080. | The Pi's GPU is the limit. 1280x720 is about twice as fast. |

Not tried yet: a standalone JACK server (jackd), Steam as a Flatpak or Debian's package, a second screen on GNOME, two
players with **Players** at 2, the mouse pointer with **Full resolution** on a real scaled desktop, the main menu's
ENUMERATE, and the AppImage on a desktop without FUSE. Every issue in full: [Open issues](details/PLAN.md#open-issues).

## Next work

With no promise of when:

- Play the 1.23.0 AppImage as downloaded from the release page.
- HDR (not released): look at it on more HDR screens, and on GNOME, Hyprland and sway.
- A third and a fourth player (new in 1.24.0): a beta, on by default, from the Mac's code, and played on Linux. What it
  costs a Steam Deck's graphics is still to be measured.
- Try the installer's third-party mods page (not released) on a real PC, and play with the mods it installed.
- Song Stems on Linux. Its helper is on branches of rearmed-mods' fork, with work left.
- Try Steam as a Flatpak, and Debian's own package.
- Measure JACK's delay, and handle its input as PipeWire's is.
- Turn Steady latency for USB audio on by default, once more interfaces have been tried.
- arm64: the Mac game on a Raspberry Pi 5 with a screen and a guitar, its setup with Steam's own download, and the sound of its lessons' videos.
- Android (not released): other phones than the one tried, one without an Adreno chip first, and the app's parts made by
  the Release workflow, without which its AppImage has no button for a phone.
- Smaller fixes inside the program, among them 32-frame buffers and the points left from the code review.

Every item in full: [Next work](details/PLAN.md#next-work).

## Decisions

- **The Mac game first.** It is 64-bit and runs on an x86-64 Linux PC as it is. Learn & Play follows, translated and
  built on your PC as on the Mac (new in 1.24.0). So is the Mac game on arm64, whose processor can't run the game's own
  code.
- **On x86-64 the game's code runs as it is**, not translated, so fixes and mods stay one source with the Mac's.
- **A Darwin layer of our own**, not an existing macOS layer for Linux. The game needs a few hundred functions.
- **OpenGL on Mesa.** A Vulkan renderer is there beside it, as a trial ([how it works](DESIGN.md#the-vulkan-renderer),
  not released). OpenGL stays the default and the way back.
- **An AppImage built on Ubuntu 22.04**, with a `Makefile` of its own, not the Mac's CMake. It runs on any
  distribution with glibc 2.35 or newer.
- **Offline.** The game can't go online, and mods load only while their network access is blocked too.
- **Song Stems stays the Mac's for now.** The Mac edition keeps one feature of its own for a while. The Linux helper
  waits on a branch.
- **One release for every edition**, and the Mac edition unchanged by what Linux needs.

Why each was decided: [Decisions](details/PLAN.md#decisions).

What differs from the Mac for mods, the network guard and the shared code:
[For the maintainer](details/PLAN.md#for-the-maintainer). The risks, the arm64 steps and the open
questions: [Risks](details/PLAN.md#risks), [arm64: the steps](details/PLAN.md#arm64-the-steps),
[Open questions](details/PLAN.md#open-questions).
