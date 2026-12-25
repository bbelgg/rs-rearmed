# Windows port: status and plan

Where the Learn & Play edition stands, what is known to be wrong, and what comes next. Each item in full, with what
was measured and why: [the plan in full](details/PLAN.md). How things are checked: [TESTING.md](TESTING.md). The
other editions' plans: [Mac](../mac/PLAN.md), [Linux](../linux/PLAN.md). Earlier releases are on the
[Releases](https://github.com/bbelgg/rs-rearmed/releases) page.

## Status

| | |
|---|---|
| **Release** | Released. It has had far less testing than the Mac edition. |
| **The game** | Played offline: songs to the end, Score Attack, the Guitarcade, Session Mode, Nonstop Play, the video lessons and the Tone Designer. Custom songs and DLC load. The Uplay screens are skipped. |
| **Songs of the first Rocksmith** | Shown for the packs your account owns, as in the Mac edition. |
| **Two players** | Each player on their own input. |
| **Three and four players** | A beta (new in 1.24.0), on by default: Play a Song and Nonstop Play for up to four on one screen. |
| **Sound and input** | The Real Tone cable, the microphone and audio interfaces through Direct Connect, with each channel of an interface listed. Two identical interfaces can both be used: the second is listed as "NAME 2" (new in 1.24.0). The sound goes to the system's output. |
| **Picture** | Metal only. A window or full screen, at any shape, on a Retina screen, with render scale, colour and sharpening as in the Mac edition. The game's ADV DISPLAY SETTINGS has eleven picture settings. |
| **Performance** | A song holds the display's rate. It uses more CPU and memory than the Mac edition. The title is up in about 7 s ([Performance](PERFORMANCE.md)). |
| **Built-in fixes** | The Mac edition's, with the same switches: custom songs, faster loading of large libraries, the intro and Auto Save skips, the frame rate fixes, Skip Tuner in the Guitarcade and the song lists' scroll bars. |
| **Install** | The Mac edition's installer. It has Steam download the Windows game and your DLC, and updates itself. |
| **Mods** | Mods go in `learn-play/mods/`. The Mac's rearmed-mods file works here as it is. |
| **iPhone and iPad** | Experimental and not released. Each owner builds it ([ios/README.md](../../ios/README.md)). It was played on an iPhone 15 Plus. |
| **Linux** | This game plays on x86-64 Linux, and as a beta on arm64 Linux (new in 1.24.0). The Linux edition's installer builds it on your PC ([how](../linux/INSTALL.md#learn--play)). |

### Tested on

| Device | Screen |
|---|---|
| An M2 MacBook Air (16 GB) | its own 60 Hz Retina screen, and a 75 Hz 2560x1440 display |
| An iPhone 15 Plus | its own, before the iPhone app was shared with the Mac edition |

Each item in full: [Status](details/PLAN.md#status).

## Open issues

| Issue | State |
|---|---|
| Two crashes, each seen once | Neither has come back. |
| The game could crash now and then as a menu opened or closed | Fixed (not released). It was the original game's fault. The fix has run on Linux, not on a Mac yet. |
| A large library loads slower than in the Mac edition: 2,250 song archives take 19 to 20 s | Three possible causes, not measured apart. |
| It uses more CPU and memory than the Mac edition | 7-8% more of one core, and 0.11 GB more memory. Where it goes: [Performance](PERFORMANCE.md#cpu-and-memory). |
| A song's start stops the picture for 2.2 s, against 0.8 s in the Mac edition | Found in a 30-minute run, with a library a mod mostly serves. Not measured without the mod. |
| A shader the install didn't prepare stalls the picture for about 0.25 s, once | Likely in the Guitarcade's games and some venues. The install prepares only the shaders seen in test runs, which had one venue and only the Guitarcade's effects. |
| After a macOS update, the first play stutters while the shaders are compiled again | Prepare them again ([Known issues](INSTALL.md#known-issues)). |
| On a heavily loaded Mac, a song went back to its page a few seconds in | Not looked into. |
| The fixes for the white loading screen and for Learn a Song's long songs | Built from the Mac edition's code; not run in this game yet. |
| Sharpening, Low latency and the performance overlay | Built from the Mac edition's code; not run in this game yet. |
| ANTI-ALIASING changed in the game's menu may leave the note highway, the menus and the text without it until the next start | Read in the code, not run on a Mac. Fixed on Linux (not released). |
| Only the PC song archives (`*_p.psarc`) load | RS Re-ARMed has no converter. |
| The DLC of an account that has only Learn & Play (new in 1.24.0) | Checked against Steam's caches. Not yet tried with such an account. |
| If Steam gets a new build of the Windows game | The installer keeps downloading the supported build. A newer build needs a new RS Re-ARMed release. |

Not tried yet:

- the Workshop, apart from the Tone Designer;
- the DLC preview;
- two players on two interfaces, or on a cable and an interface;
- calibration with a guitar above 60 Hz;
- a 30-minute run since the memory fix of 1.17.0;
- an ultrawide screen;
- the latest releases' published installer;
- on a Mac: a microphone chosen by its name in Multiplayer, and the faster menus below.

Every issue in full: [Open issues](details/PLAN.md#open-issues).

## Next work

With no promise of when:

- Three and four players (new in 1.24.0): play it with what was chosen in an earlier run. Measure what three and four
  highways cost, and hear from more players.
- Try the faster menus (new in 1.24.0) on a Mac. On a Linux PC with about 2,000 songs, Learn a Song opens in 0.12 s
  instead of 0.49, and Lessons in 0.07 s instead of 0.49.
- iPhone and iPad: finish the touch layout, play a song to the end, and restore the sound after a call. Then test the
  shared app on a device.
- The checks the Mac edition has had: long sessions, and the guitar's delay measured.
- An INPUT row for two players on the Multiplayer screen when **Players** is set to **2 (off)**. With Players at its
  default, the row is there (new in 1.24.0).
- Linux: more speed on a Raspberry Pi 5, Steam on Fedora Asahi Remix, and mods for arm64.
- Less guitar delay: the Mac edition's Lower guitar latency switch, and a change Linux already has.
- LOW LATENCY and PERFORMANCE OVERLAY taking effect at once in the game's menu.
- Less CPU use. On Linux the game's own thread takes about a tenth less (not released). The same C has to be built and
  played on a Mac, an iPhone and an iPad before they get it.

Every item in full: [Next work](details/PLAN.md#next-work).

## Decisions

- **Offline.** The game can't go online, and mods load only with the network guard on.
- **Your Steam game and saves are only read.**
- **Built from your own copy of the game**, on your Mac.
- **One build of the Windows game**, which the installer has Steam download.
- **No Rosetta, Homebrew or .NET.**
- **Metal only.** Every Apple Silicon Mac has it.

The rest, and why: [Decisions](details/PLAN.md#decisions). The risks: [Risks](details/PLAN.md#risks).
