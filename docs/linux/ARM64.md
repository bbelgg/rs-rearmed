# arm64 Linux: what a port there needs

What each part of RS Re-ARMed takes from macOS, and what arm64 Linux has in its place, where the game's code is
translated as the Mac edition translates it. First read from the tree at 1.20.0 on 2026-11-26, before the x86-64 edition
ran: the x86-64 edition, which runs the game's code as it is, is in [DESIGN.md](DESIGN.md), and much of what this page
proposes for the ring around the game (the Darwin layer, the shell, the renderer on EGL, the sound on PipeWire, the
install) has been built there since. The headings follow [how the Mac port works](../mac/DESIGN.md), so the two can be
read side by side; the steps that come out of it are in [the plan in full](details/PLAN.md#arm64-the-steps).

The Mac game has been translated and linked for arm64 Linux on an x86-64 PC, and its initializers run, under emulation
there and on an Apple M1 with Fedora Asahi Remix, where the setup builds it and it plays, with the Real Tone Cable and
the lessons' videos (not released, [where it stands](#where-the-mac-game-stands)); Learn & Play is built for it too and
plays on that M1 and on a Raspberry Pi 5 ([Learn & Play](#learn--play)). What was measured, and how, is [at the
end](#how-this-was-found); a statement that rests on general knowledge of Linux and not on this tree says "to check".

## Overview

```
game image (the same file)                tools/targets/mac-x64 (the same tables)
   |  gen_image.py: the same C
   v
libgame_rc.a + overrides + runtime (rc_*)    a dozen Darwin calls, the va_list, two assembly files
   + import thunks                           prototypes from the Darwin layer's code, not from the macOS SDK
   + the Darwin layer            NEW         the game's 681 imports answered (darwin-imports.tsv)
   + platform shell              NEW         a Linux twin of shims/platform's Objective-C half
   + libRSOpenGL                             its OpenGL path, on EGL and Mesa; Cg, Bink and Steam shims as .so
   + audio devices               NEW         CoreAudio's device calls on PipeWire
   v  link (clang, lld)
rs-rearmed (ELF)  +  game files  +  a launcher script and a .desktop file, under ~/.local/share
```

The game, the recompiler and its tables stay as they are. The work is in the ring around the translated game: on
macOS that ring is mostly macOS itself.

| Piece | Today | On Linux | Size of the new work |
|---|---|---|---|
| Translated game | C from `gen_image.py` | the same C | none |
| Recompiler, tables, image decryption | Python | the same | none; off the Mac `macho.py` reads the image's tables itself, with no `objdump` or `nm` |
| Runtime (`rc_*`, 6,200 lines) | C, a little Darwin | small changes | tens of lines in 8 files |
| The game's imports | macOS's own arm64 libraries | the Darwin layer | none: x86-64's answers all 681 ([below](#the-mac-games-imports)) |
| Shell | `rsp_shell.m`, `rsp_present_metal.m` (AppKit, 1,400 lines) | a new shell | about 1,500 lines |
| Renderer | `libRSOpenGL`: Metal (8,900 lines), or Apple's OpenGL | its OpenGL path on EGL | 500-800 lines for a picture |
| Audio | the game's own CoreAudio calls, steered by 1,800 lines of overrides and policy | the same calls on PipeWire | about 1,500 lines |
| Bink, Cg, Steam, the game's libraries | portable C and C++ | a build | a few lines each |
| Network guard | a library inserted by dyld | nothing linked, or `LD_PRELOAD` | small |
| Build | shell, CMake, Apple's tools | Linux counterparts | every script touched |
| Install | `gamefiles.py`, `install.sh`, `launch.sh`, a Swift app | the same Python, new paths, a command line | moderate |
| Mods | `.dylib` from `mods/` | `.so` | the loader: small; each mod: its own project's build |

## Where the Mac game stands

[Step 1](details/PLAN.md#1-the-tree-builds-on-linux-and-the-games-initializers-run) is done (not released,
2026-12-19): the game translated, compiled and linked for arm64 Linux on an x86-64 PC, and run there under qemu-user and
on an Apple M1 with Fedora Asahi Remix ([The machine](#the-machine)). Offscreen, it reaches the title screen, the
profiles and the main menu under qemu-user (at about a frame a second), and on the M1's GPU those, the song list, the
tuner, calibration and a song's note highway at 60 frames a second, and ends cleanly
([step 2](details/PLAN.md#2-a-picture), and below).

- **One program for both CPUs.** It is the x86-64 edition's `rs-rearmed` with one piece swapped: where x86-64 runs the
  image's own code (`linux/src/loader.c`, `patch.c`, `direct.c`), arm64 runs its translation on the Mac edition's
  64-bit runtime (`linux/src/translated.c`). `main.c`, the import table, the Darwin layer, the shell, the sound and the
  network guard are the same sources.
- **Built in two halves**, as Learn & Play's program is: `make -C linux mac` builds all but the game into one object
  (`mac-game/mac-host.o`, with `mac-link.sh` and `modules.txt` beside it), and `linux/install/mac_build_linux.py`
  translates the player's decrypted image with the Mac's choices, compiles it, makes the imports' thunks and links the
  program. The arm64 AppImage's setup runs it on the player's PC ([the setup](#the-setup-on-arm64)).
- **The imports** are bound from x86-64's table (`darwin-imports.tsv`), in its order, through `rc_image_bind`. The
  image sits at its own address, so `rc_slide` is 0, as on x86-64.
- **The built-in fixes** come as in the Mac's translated build: x86-64's override modules (zlib, crypto, online, audio,
  mods, hooks) linked natively and left out of the translation, and the edits and mid points written into the
  translation. The Mac's other modules (lua, png, jpeg, efd, efd_qi, dsp) are for speed and stay translated for now.
- **The videos** are played by the game's own Bink library, RAD's, translated beside the game and loaded from the same
  file as on x86-64 ([Video](#video-bink)), checked on the M1 too.

Measured: the build on the x86-64 PC (12 cores), cross-compiled with clang 23 at `-j8`; the runs under qemu-user there
and on the M1:

| | |
|---|---|
| Translation | 142 s (91 s of it the no-return analysis, which runs on one core): 63,110 functions in 248 parts |
| Compile | 491 s, 249 objects; `libgame_rc.a` 138 MB |
| Thunks and link | 2.5 s and 0.2 s: 1,383 slots, 445 typed, 57 untyped (each a `stub` row) |
| The program | 108 MB, with its host part's debug information; 145 MB on the M1 with its libraries and the image |
| `--bind-only` | `imports: 681 (597 called)`: 243 the host's own, 178 the Darwin layer's, 146 the project's libraries', 16 Bink's, 98 stubs, and Bink's own 49. (On the M1 a program built before the videos had Bink's 16 among the layer's 194, as no video.) The same lines as x86-64's on the same image, under qemu-user and on the M1. 40 functions replaced, 21 hook points, 25 mid points with a hook |
| `--init-only` | 3,487 of 3,487 initializers ran, translated: in 2.2 s under qemu-user (the whole run 2.4 s), in 2-5 ms on the M1 (110 MB resident). x86-64's own code takes 2 ms on the PC |

On the M1 (16 KB pages, Fedora's glibc 2.44), with the program's libraries beside it as the AppImage has them (the
build's SDL 3, the renderer, Cg, Steam, the sound modules) and in a home of its own, nothing of the program had to
change for the machine. (That program had its own copy of the cross build's maths library, which an absolute link in
the sysroot made the linker take from `libm.a`, in the system's place for every library in the process. Since fixed,
and `mac-check` holds the program to the system's: [TESTING.md](TESTING.md#the-recompiler).)

- **The image** is at its own address, and the game's code is made read only in whole 16 KB pages: 1,272 of them,
  where qemu-user's 4 KB pages make 5,093.
- **The system-call filter** is set ("no socket but a local one"), which qemu-user can't do, and so mods load: a test
  mod (the hook tests' `probe_mod`) loaded in `--init-only`, with every hook point it asked for.
- **The checks** of arm64's `make -C linux check`, built on the PC: the network guard's with its filter, the Darwin
  layer's own (`layer_test`, which held the layer to x86-64's sysctl answers until then, and is now in arm64's check),
  its vector maths, `rt64_test` with and without the image, and mac-check's program on the image. `rt_test` skips over
  SSH, as wherever no thread can be made real-time. The renderer's offscreen tests (`check-gl`'s: 125 and 14 checks,
  and Cg's programs on both its backends) pass on the machine's Mesa.

**The game on the M1** (2026-12-20; the program with the thread, libm and `strncpy` fixes, the game files without
`etudes.psarc` and `guitarcade/`, offscreen and in a home of its own; x86-64's from the same keys and saves on the
x86-64 PC, with all the game files):

| | Apple M1, arm64 | x86-64 PC |
|---|---|---|
| Renderer | Mesa 26.3.2's asahi driver on the GPU (`Apple M1 (G13G B1)`), OpenGL 4.6 compatibility | radeonsi |
| Screens | the title by frame 300, the profiles, the main menu by 2100 (its lit room), LEARN A SONG's list (Walk This Way first), the song's page and, by 4200, the tuner ([the keys](TESTING.md#the-recompiler)) | the same |
| Frames a second | 60, title to tuner (300 frames in 5.0 s) | 60 |
| CPU | 20 s user and 3 s system of 78 s for 4,500 frames | |
| Peak memory | 653 MB resident | 553 MB |
| Sound | with `RS_AUDIO_BACKEND=pipewire` and a made-up cable: 128 frames (2.7 ms) each way, the cable found | the same |
| The game's own log to the tuner, every level on | about 15,850 messages, with the same errors and warnings as x86-64's | about 15,700 |
| rearmed-mods 0.22.0 | its arm64 library (not released; one file for either game) loads behind the filter with every hook point it asks for; to the tuner its log is x86-64's: Autoload Last Used Profile, Control Game Volume's text, Toggle Loft. A test mod's hooks, added in its constructor: the same 73 mid points reached as often, `si_io` on PipeWire's thread | the same |

Until the `strncpy` fix the M1 differed: the room was dark, the game slept 28-29 ms a frame (33 frames a second),
the preloader's threads were never stopped, the song list had a first entry x86-64 doesn't show, and Play Song did
nothing. One cause, found with the game's log: the game takes "/./" out of a path with `strncpy` over the same buffer,
and glibc's arm64 `strncpy` pads before it copies, which cut every animated model's `.nif` and `.kf` path two
characters short. Those models never loaded, so the game's boot never finished: the 30 ms frame time it sets, the
preloader and the tuner's service all wait on its end (the extra song went with the same fix; how the unfinished boot
put it in the list was not traced). The Darwin layer's `strncpy` now copies first, as macOS's does
([libSystem](#libsystem-263)). The sysctl answers an Intel Mac gives (`hw.optional.sse2` and the rest, `hw.machine`
`x86_64`) were tried in their place and changed none of it. x86-64 had the same fault with glibc 2.35 (Ubuntu 22.04,
Linux Mint 21) on a processor without AVX2, whose `strncpy` garbles some of these paths: the released 1.23.0, run there
with AVX2 masked off, ran at about 34 frames a second and Play Song did nothing; with the fix it reaches the tuner.

The tuner's peg to turn (the low E) was not drawn red on the M1's GPU, where Mesa's llvmpipe on the same machine and
x86-64 draw it. The game blurs the peg's glow in place: two draws over a 640x360 texture that sample the texture they
draw into, which OpenGL leaves undefined. The asahi driver keeps a pass's pixels in the GPU's tile memory until the
pass ends, so the blur read the texture as the pass before left it, and the glow never reached the picture: the case
the Metal core met on the Mac, where these draws sample a copy. Found with the renderer's call trace and a pixel read
back after each draw, which split the passes and brought the red back; a `glFlush` after the draws into that texture
alone did too, after the others' did not. Not the driver's fault, as the result is undefined: Linux's OpenGL library
now puts a texture barrier before a draw that samples its own target (`linux/gl/picture_gl.c`), and the peg is red on
the M1's GPU with either Cg backend, at 60 frames a second (two barriers a frame at the tuner). x86-64 draws it as
before. `check-gl`'s offscreen test has the tuner's pattern, which fails without the barrier on the M1's GPU, and on
radeonsi on x86-64 too.

**Into a song** (2026-12-20; the same set-up with the made-up cable on a private PipeWire, the program with the stack
size fix below, tones played into the cable by a script that follows the pictures;
[the route](TESTING.md#into-a-song-on-the-m1)):

| | Apple M1, arm64 | x86-64 PC |
|---|---|---|
| Screens | Path/Input's input set to REAL TONE CABLE, LEARN A SONG, Walk This Way, Play Song, the tuner, its "Volume Too High" asking for calibration, calibration (MUTE THE STRINGS, MAKE SOME NOISE, twice: about 2,600 frames, x86-64's 1,900), the tuner again, each string taken, "Your guitar is in tune", and the song: its note highway with notes scrolling | the same |
| Frames a second | 60.0 in the song (each 300 frames from 8,400 to 12,600), 60.0 at the tuner, 59.6 in the menus with their loading | 60 |
| Note detection | the tuner read the script's tones, swept a few cents around each string, as E +3, A +6, D +1 cents, then 0, and took all six; a wrong one as far off (110 Hz on the E string: +504 cents); in the song the open A played was not the notes asked for, which showed MISS | the 110 Hz tone +507 cents; the strings' readings not compared; MISS the same |
| The sound engine's renders | 0.15 ms each on average, the worst 2.64 ms; 10 of 91,239 over half the 2.67 ms period; no empty read of the input in 210 s | 0.09 ms, the worst 2.69 ms; 1 of 82,535; 3 empty reads |
| Real-time thread | refused by RTKit (`AccessDenied`) to a run started over SSH | given (the run started on the desktop) |
| CPU, memory | 87 s user and 9 s system of 213 s for 12,600 frames; 687 MB resident at the most | |

The M1 first crashed as the input was set to the cable (a segmentation fault at 0x78 by way of `tone_change`): the
tone change has an object start a thread with a 64 KB stack, which glibc's arm64 `pthread_attr_setstacksize` refuses,
its least being 128 KB (x86-64's 16 KB); the game gave the thread up and then used it. The Darwin layer now takes a
stack size as Darwin does ([libSystem](#libsystem-263)). The tuner and calibration took longer there (calibration
2,600 frames against 1,900, the tuning 4,400 against 3,300, the song from the calibrated saves at 8,400 against 7,100),
and the 110 Hz tone read 3 cents apart, but not from arm64's pitch detection: with the same samples at the cable's
input (put in the game in the cable's place, past PipeWire and `audio_in.c`), its readings on the M1 are x86-64's, bit
for bit. The test's tone feed made the difference: a pipe holds 256 KB on the M1 kernel's 16 KB pages against 64 KB on
4 KB pages, so every tone change reached the game about 2.5 s later. Fed without gaps inside the game, both took about
1,260 to 1,280 frames to tune.

**With the Real Tone Cable** (2026-12-20): the program, started in a window on the M1's KDE Plasma desktop, with
the real cable plugged in. The cable is found and works, and the game was played with it and runs smoothly, by the
player who ran it. Nothing more was recorded: no log, no frame times, no score.

Not done yet:

- **A song's run written up**: its notes matched from the input, with a guitar on the real cable or tones from its
  arrangement, its sound and its score. The tuner said the cable was unplugged until the input was set to the
  cable: these saves' profile had DIRECT CONNECT with no input. The mods' parts that need a song (the mid points at its
  load, `seven_pp1` and `plain_pp_sngd`, and the highway's mods) haven't run here: the song runs loaded no mods.
- Whether the initializers leave the same data as on x86-64 (only that none faulted), and the menus by mouse. How the
  checks run: [TESTING.md](TESTING.md#the-recompiler).

### The setup on arm64

A beta (not released). The arm64 AppImage (`linux/install/container-build.sh aarch64`) carries the program's part
(`usr/lib/rs-rearmed/mac-game/`: `mac-host.o`, `mac-link.sh`, `libz.a`, `modules.txt` and the thunks' prototypes,
`protos.json`), and its setup builds the program on the player's PC from their own copy of the game. `MAC_GAME=0` makes
an AppImage without the part, which offers Learn & Play alone.

- **Offered** where the AppImage has the part (or `MAC_HOST_DIR` names one), or the home has the program built
  (`rs_mac.offered`). An AppImage without the part, run on a home with the game built, starts that program, and
  its Install Again says to use a release's AppImage.
- **Before Steam** the setup checks that a compiler is there (`$RS_CC`, or clang, gcc or cc on the PATH) and that the
  build folder's path has no space (the build's `build.ninja` and `mac-link.sh` take paths as one word), and says
  the time and room the build takes (`tools/targets/mac-x64/target.toml`).
- **The game's files** as on x86-64: Steam's download or `--game`, the copy, the decrypted image and the game's Bink
  library beside it. No processor check.
- **The build** (`linux/install/rs_mac.py`, through `mac_driver.py` to `mac_build_linux.py build`): a Python for the
  translator with the pinned capstone wheel; the driver's lock and its copy of the tools (`WORK/kit`); the compiler
  chosen once and kept (`$RS_CC`, else clang, else gcc or cc, each tried on the runtime's headers and a PIE link;
  none is downloaded, and with none the setup says to install clang or gcc); the translation, the compile (a part
  gcc fails on with an internal error is compiled again at `-O1`), the thunks from `protos.json` (the PC needs no
  clang, headers or `nm` for them) and the link. Each stage has a key, so a stopped build goes on where it stopped.
  At the end only what a relink needs is kept.
- **The videos' library** is a stage of its own, after the game's compile: the copy of `libBink2Macx64.dylib` in
  `image/` is translated and compiled, with its own key. A game folder without the file, or with one that isn't the
  library as Steam has it, gives a program without videos. That program closes when it opens one, as a lesson does.
  The build says so, and the program says so at each start. Once the file is there, Install Again builds only the
  library, the thunks and the link, as the translated game is kept.
- **The build folder** is `<home>/build/mac`, or `$RS_BUILD_DIR/mac-arm64/mac`. One given with `RS_BUILD_DIR` is
  recorded in `<home>/build-dir`, so starts from the menu and the window's Install Again use it too (Learn & Play's in
  `learn-play/build-dir`, by the same code); where its disk isn't connected, the setup
  and the relink ask for it.
- **Installed** into `<home>/image/`, beside the image: the program, the AppImage's libraries it loads, and `.linked`
  (the SHA-256 of `mac-host.o` and of each library, and the version).
- **At each start**: the program linked again when `mac-host.o` changed, its lines in `logs/relink.log`; only the
  libraries copied again when they alone changed. A relink with nothing to link from, or an archive made against
  another translator, tables, runtime headers, override modules or build options (exit 3 or 4), opens a window
  saying to install again. Any failure starts the program built before.
- **Mods** load from `<home>/mods` as on x86-64. The network guard and its filter are in `mac-host.o`.

What was run (2026-12-21 and 22):

- **The setup on an arm64 PC**: the AppImage on the M1 (8 GB, Fedora Asahi Remix, gcc 16), given a copy of the game's
  folder and no DLC, twice in the same test home: before the videos' library was built, and with it. Each took 33
  minutes at one job, with a peak of 723 and 685 MB for all of the build's processes, and left a 103 MB program that
  starts and runs offscreen. A gcc job counted 1.2 GB then; it counts 0.8 GB now, so that PC gets two or three jobs.
- **A lesson from that home**: its video played, looked at in the run's pictures ([Video](#video-bink)).
- The installer's Python tests (318; the window's under xvfb), the build driver's and the thunks' tests, and x86-64's
  `make -C linux check`.
- The arm64 AppImage built on the x86-64 PC, with its checks under emulation: `mac-check` (40 game
  functions in `mac-host.o`, 49 names a mod looks up exported), the installer's tests, glibc 2.34 at most.
- A player's build run from that AppDir on the x86-64 PC with a cross clang at 8 jobs: 633 s, a 107 MB program, then a
  relink; the program's 3,487 initializers ran under qemu-user (`mac-init-check`). gcc 11 compiled the three largest
  parts under emulation, in 125 to 174 s and about 0.5 GB each. Clang 14 (the build container's) and clang 23 make
  the same thunks, byte for byte.
- The translation alone at 4 jobs peaked at about 150 MB in its largest process, so on a small PC the compile is what
  needs memory; the jobs are set by the free memory.

Left: the setup and the game on a Raspberry Pi 5, where the build may take hours (an estimate); the build's time at more
than one job; the route from Steam's download on arm64; and a song played from a home the setup made.

## The machine

Fedora Asahi Remix on an Apple silicon Mac is the first target. The first three points were read on an Apple M1 with
Fedora Asahi Remix 45 (8 cores, 8 GB, 2026-12-19); the last two are from Fedora's and Asahi's pages:

- **arm64, 16 KB pages**, as on macOS. Other arm64 Linux has 4 KB pages, and so has qemu-user on an x86-64 PC. Nothing
  here depended on the size: the runtime maps the game image as one writable piece (`rc_image.c`) and rounds what it
  makes read only to the page (`translated.c`), and step 1's checks pass there ([Where the Mac game
  stands](#where-the-mac-game-stands)). Its glibc is 2.44; the program, built against Ubuntu 22.04's, runs on it.
- **Mesa** 26.3.2 gives OpenGL 4.6 in both the core and the compatibility profile, OpenGL ES 3.2, the ARB assembly
  programs (`ARB_vertex_program`, `ARB_fragment_program`) and S3TC (`EXT_texture_compression_s3tc`): what the
  renderer's OpenGL path takes on x86-64 ([Renderer](#renderer)). Asahi's pages list Vulkan 1.4 too.
- **PipeWire** (1.6) for sound, with its JACK and ALSA faces; **Wayland** (KDE Plasma).
- **Steam** only as an x86 program: Fedora's package runs it with FEX inside a small virtual machine (muvm), because
  x86 programs expect 4 KB pages. That route also plays the Windows game through Proton, and is why a native port is
  worth having here: it takes memory an 8 GB machine does not have, and puts a virtual machine between the guitar
  and the game.
- **External displays on a MacBook Air.** Asahi's feature page lists DisplayPort over USB-C as work in progress for
  the M1 (read 2026-11-26), and an Air has no HDMI port. Until that lands the game shows on the built-in screen.

## Getting the game image

Unchanged. `tools/steamless/decrypt.py` is standard-library Python and reads only the game's file. Where the game's
files come from on Linux is under [Installer and build](#installer-and-build).

## Translation

- **The generated C is host-neutral.** Every one of the 243 parts of a 1.20.0 build passes
  `clang --target=aarch64-unknown-linux-gnu -fsyntax-only` with the build's own switches, and in step 1 the whole of
  it was compiled and linked for arm64 Linux ([Where the Mac game stands](#where-the-mac-game-stands)). The parts
  include `rc_gen.h` alone, which takes `stdint.h`, `stddef.h`, `string.h` and `arm_neon.h` from the system.
- **The fences** (`dmb ishld`, `dmb ishst`), the NEON helpers, `__int128` and the vector types are the same on
  Linux. clang stays the compiler: the optimised build is ThinLTO and instrumented PGO.
- **`char`.** Plain `char` is signed on macOS and unsigned on arm64 Linux. The generated C has none (fixed-width
  types throughout), but the runtime, the overrides and the shims were written and tested with a signed one, and
  `thunks/sigs.py` reads a prototype's `char` as signed. Everything is compiled with `-fsigned-char` (the Makefile's
  compilers, and `$CC` in `mac_build_linux.py`).
- **Flags.** `-arch arm64` goes; `libtool -static` becomes `llvm-ar`; `sysctl -n hw.ncpu` becomes `nproc`
  ([Installer and build](#installer-and-build)).
- **Memory order, later.** Step 1's build fences the whole image, as the Mac's does (`--tso-ranges`). Asahi's kernel
  can switch a process to the CPU's own x86 memory order (`PR_SET_MEM_MODEL`, which FEX uses; to check). With it the
  fences could go on Apple silicon, which macOS does not allow an ordinary process. Not needed for a port; a possible
  gain once it runs ([the plan](details/PLAN.md#5-parity-and-performance),
  [PERFORMANCE.md](../mac/PERFORMANCE.md#where-the-cpu-goes)).

## Per-game tables

Unchanged, and the point of them: `tools/targets` describes the game, not the host. A Linux build of the Mac game is
target `mac-x64` (`rc_target()` says so to a mod); a Linux build of Learn & Play would be `win-x86`. No table gets a
third column.

## Runtime

`tools/ws7/recomp/runtime` is plain C but for these. The last column is what the Linux builds do; step 1's part of it
(not released) is under `__linux__` or off `__APPLE__`, so the Mac and iOS builds do as before:

| Where | What is Darwin's | On Linux |
|---|---|---|
| `rc_image.c` | `<mach-o/loader.h>` for the game image's own format | the same names from a header of ours (`linux/compat/mach-o/loader.h`): the format is the game's, on any host |
| `rc_image.c` `handle_for`, `resolve` | binds an import with `dlopen("/System/…")` and `dlsym` | `rc_image_bind`, the program's (`translated.c`): x86-64's answer from the Darwin layer's table ([below](#the-mac-games-imports)). No `dlsym` and no `$` stripping, as plain `dlsym` bound 71 imports to glibc's functions with glibc's layouts. A weak bind takes the image's own definition or keeps the slot, as x86-64's loader does |
| `rc_image.c` `fixup_section` | registers the image's selectors with `sel_registerName`, and fails without the runtime | not done: nothing left sends a message ([Objective-C](#objective-c-libobjc-foundation-appkit-62)) |
| `rc_va.c`, the `printf` thunks | a `va_list` is a pointer to 8-byte slots | AAPCS64's `va_list` struct, made to read every argument from such slots (`__gr_offs` and `__vr_offs` 0). An x87 `long double` goes as glibc's 16-byte one, of the `double` the Mac prints. A trampoline for a variadic callback (`RC_TR_VA`, `rc_tramp.c`) reads x0-x7 and d0-d7, then the stack |
| `rc_tramp_arm64.S`, `rc_native_arm64.S` | `_name` symbols, `@PAGE`/`@PAGEOFF` | a `SYM()` macro: no underscore, `.type` and `.size`, `:lo12:` |
| `rc_thread.c` | `pthread_threadid_np`, `pthread_get_stackaddr_np`, `pthread_get_stacksize_np` | `gettid`, `pthread_getattr_np`; and a new thread's FPCR set to the default, as a Linux thread starts with its maker's |
| `rc_thread.c` `live_records` | walks the frame-pointer chain, "mandatory on Darwin" | our code built with `-fno-omit-frame-pointer`; a chain it cannot follow is already handled (records kept) |
| `rc_setjmp.c` | a host `jmp_buf` of at most 256 bytes (Darwin's is 192) | glibc's is 312 bytes on arm64: the record holds it whole, and the longjmp value stays in word 32, in the signal mask `_setjmp` doesn't save, so the generated code is unchanged (checked once at run time) |
| `rc_file.c` | `funopen`; `st_mtimespec` | `fopencookie`; `st_mtim`. The game's file imports go to the Darwin layer, which converts Darwin's flags and layouts and calls `rc_file_*` |
| `rc_native.c` `__invert_f4`, `rc_va.c`'s CFString text | Apple's functions, by `dlsym` | the Darwin layer's `dw_invert_f4` and `dw_CFStringGetCString`, which the program exports |
| `rc_objc.c` | the Objective-C runtime, for struct-returning sends | left out of the build; those two imports' thunks go to stubs |
| `rc_mods.c` | `*.dylib` | `*.so` (as on x86-64) |
| `rc_nofile.h` | `sysctl` for the open-file limit | `linux/compat`'s `sysctlbyname`: the hard limit (as on x86-64) |
| `rc32_image.c`, `rc32_teb.c` (Learn & Play) | `mach_absolute_time`, `pthread_mach_thread_np` | `clock_gettime`, `gettid` |
| `app/rc_main.c` | the bundle's path (CoreFoundation), `_NSGetExecutablePath`, the crash handler's `__ss.__pc`, `DYLD_INSERT_LIBRARIES`, `fix_objc` | not built: x86-64's `linux/src/main.c` (`/proc/self/exe`, [the guard](#online-services) linked in), and `translated.c`'s crash report with arm64's registers and frame chain |
| `app/build.sh` | a 256 MB main stack from the linker (`-stack_size`): the initializers and the bootstrap run on the main thread | no such switch for ELF: `app/seam_platform.c` runs them on a 256 MB stack of its own, as it does other threads' calls into the game |
| `app/seam_platform.c` `call_on_stack` | x18 is the platform's, so the inline call onto that stack does not list it | x18 is an ordinary temporary that the code called may change: listed as clobbered off Apple |

**The thunks.** `thunks/gen_thunks.py` makes one function per import that reads the x86-64 arguments from the guest
and calls the native function by its C prototype. Two things tie it to a Mac:

- The prototypes come from the macOS SDK: `sigs.py` has clang dump the AST of `hdr_system.m`, which includes
  libc, Mach, the Objective-C runtime and eleven frameworks. On Linux (`gen_thunks.py --host linux`) the functions
  called are mostly ours, so the prototypes come from the Darwin layer's own code: the function of each
  `DW_FUNCTION("_sym", fn)` pair, read from clang's AST for arm64 Linux, then `thunks/hdr_linux.c` (the C library,
  pthreads, libm, GL) and `protos_extra.c` (Cg, Steam, the C++ runtime). So each cast matches the function the slot
  holds, Darwin's widths and arm64's narrow arguments included. No SDK is needed and nothing of Apple's headers is
  copied. The layer types the callbacks it calls itself (Core Audio's listeners and I/O procedure) as function
  pointers, so the thunk hands it a trampoline.
- `imports.py` asked `xcrun objdump --macho` for the bind tables. Off the Mac it now has them from
  `tools/ws7/vtables/macho.py`'s own reader, which prints them as LLVM's `objdump` does, line for line on the game's
  image (`test_macho.py`), as the translator has its rebases, binds, function starts and symbols.

The thunks themselves carry over: the universal bridge (`rc_native_call`) passes only registers; a thunk for
`open` or `fcntl` calls through a variadic prototype, which the compiler handles on either system; the generator's
`__attribute__((weak_import))` becomes `weak`. What differs: the file functions and the `$` names (`stat$INODE64`) go
through the slot to the Darwin layer, which converts Darwin's flags and layouts, where the Mac's thunks call
`rc_file_*` themselves.

**Darwin's arm64 ABI against Linux's**, where native code meets the guest:

| | macOS arm64 | Linux arm64 | Reaches |
|---|---|---|---|
| Variadic arguments | all on the stack, 8-byte slots | registers first, a `va_list` struct | `rc_va.c`, the `printf` family's thunks, a trampoline for a variadic callback (`RC_TR_VA`) |
| `char` | signed | unsigned | everything, hence `-fsigned-char` |
| `long double` | 64 bits | 128 bits | `%Lf` in `rc_va.c` |
| `wchar_t` | signed 32 bits | unsigned 32 bits | the `wchar_t` string imports of libstdc++ (the same width) |
| Stack arguments under 8 bytes | packed | 8-byte slots | nothing: calls go through C prototypes |
| Frame pointer | always | by flag | `rc_thread.c` |

## The Mac game's imports

This is the largest finding. The Mac app maps the game's image and binds its imports to **macOS's own arm64
libraries** through the thunks ([Mac design](../mac/DESIGN.md#overview)). The image imports 681 symbols from
19 libraries: 597 it calls and 84 it holds as data (variables, classes, vtables, function pointers).
[darwin-imports.tsv](../../linux/darwin-imports.tsv) has a row for each with what a Linux build does about it;
`import_census.py` counts it:

| Library | Call | Data | same | adapt | emulate | runtime | shim | game | layer | refuse | stub |
|---|---|---|---|---|---|---|---|---|---|---|---|
| libSystem | 254 | 9 | 153 | 43 | 36 | 11 | | | | 15 | 5 |
| OpenGL | 107 | | | | | | 105 | | | | 2 |
| libstdc++ | 64 | 29 | 90 | 3 | | | | | | | |
| libobjc | 31 | 11 | | | | | | | | | 42 |
| CoreFoundation | 21 | 16 | | | 29 | | | | | | 8 |
| Cg | 29 | | | | | | 29 | | | | |
| Bink | 16 | | | | | | | 16 | | | |
| AppKit, Foundation | 2 | 18 | | | | | | | | | 20 |
| ApplicationServices | 13 | | | | | | | | 6 | | 7 |
| Steam | 12 | | | | | | 12 | | | | |
| AudioToolbox, CoreAudio, AudioUnit | 25 | | | | | | | | 25 | | |
| IOKit | 8 | 1 | | | 5 | | | | | | 4 |
| CoreVideo | 7 | | | | | | | | | | 7 |
| Accelerate | 5 | | | | 5 | | | | | | |
| Carbon, CoreServices | 3 | | | | | | | | | | 3 |
| **Total** | **597** | **84** | **243** | **46** | **75** | **11** | **146** | **16** | **31** | **15** | **98** |

The classes: **same**, the host's own function of that name; **adapt**, a function of ours with Darwin's prototype
over the host's; **emulate**, a Darwin-only facility written anew; **runtime**, the recompiler runtime's own;
**shim**, one of the project's replacement libraries; **game**, the game's own library beside the image (RAD's Bink);
**layer**, part of a stand-in for a macOS service; **refuse**, the network; **stub**, nothing the app runs calls it.
The counts are the table's today, as running the game on x86-64 Linux and on arm64 settled them; the first reading
had 259 `same`, 30 `adapt` and Bink's 16 among the shims.

The x86-64 edition answers all 681, and the arm64 program binds them from the same table in the same order: 243 the
host's own, 178 the Darwin layer's, 146 the project's libraries', 98 stubs that stop the run and name themselves. On
arm64 the other 16 are Bink's too, answered by RAD's library translated ([Video](#video-bink)); in a program built
without it they are the layer's (194), answered as no video.

**What a stub rests on.** The Mac app replaces the game's own `main` and its Cocoa shell classes, and never starts
the ARC support code linked into the game. The call sites in a build's generated C show which imports only those
three call: 58 of the 597, among them all 31 of `libobjc`, the display link, the sleep assertion, the cursor, the
alerts, `Gestalt`, `NSLog` and the two CGL locks. Fourteen more have no call site at all. None of the game's 3,487 static
initializers is in the ARC code or calls one of these imports, and nothing of the game proper calls into that code.
A call through a pointer would not show in such a count, so a run of the Mac app with its imports counted remains
the proof ([step 0 of the plan](details/PLAN.md#0-count-what-a-session-reaches-on-the-mac)).

### The shape of the layer

One table, name to address, made from `darwin-imports.tsv` at build time and read by `rc_image.c`'s binder in the
place of `dlsym`. A `same` row is the host's symbol; every other row is a function or object of ours under a prefix
(`dw_stat`, `dw_pthread_mutex_lock`), so nothing of ours takes glibc's names. Why not something existing: Darling
runs macOS programs on Linux, but as whole processes under its own loader and kernel server; its libraries are
Mach-O and are not made to be linked into an ELF program. The game needs a few hundred functions, most of them
libc's.

### libSystem (263)

- **Same, 153.** The string, memory, math, time and stdio functions with one meaning on both systems, called as
  they are. A `FILE *` is opaque to the game (it imports `fputc`, `feof` and `fileno` as functions and none of the
  inline `getc` internals), `struct tm` has the same layout, `CLOCKS_PER_SEC` is the same. `rand` is another
  generator with the same range.
- **Adapt, 43.** Where a number or a layout differs:
  - `open`, `fcntl`, `sem_open`: the `O_` flags (`O_CREAT` is 0x200 on Darwin, 0x40 here).
  - `stat`, `fstat`, `readdir`: Darwin's `struct stat` (144 bytes) and `struct dirent` (a 1,024-byte name, `d_namlen`).
    The game's file imports already go through the runtime's `rc_file_*`, so the conversion has one place.
  - `select`: `timeval`'s microseconds are 4 bytes on Darwin. `poll`: the band bits. `setlocale`: the categories.
  - `sigaction`, `signal`: the struct, the flags, the signal numbers.
  - **pthreads.** The types fit: glibc's mutex, condition and attribute objects are no larger than Darwin's (48,
    48 and 64 bytes in 64, 48 and 64). What differs: a mutex or condition with Darwin's **static initializer**
    carries a signature glibc would read as a locked mutex, so the lock and wait functions make such an object on
    first use; the constants (`PTHREAD_MUTEX_RECURSIVE` is 2 on Darwin, 1 here; the detach state, scheduling
    policies and scope); `pthread_key_t` is 8 bytes on Darwin and 4 here; `pthread_setname_np` takes one argument;
    `pthread_cond_timedwait` returns `ETIMEDOUT`, 60 there and 110 here.
  - Found by running the game on x86-64: `malloc` and `realloc` (a block of up to 32 KiB zeroed, as macOS's allocator
    gives one), the paths of `chdir`, `mkdir`, `rename`, `remove` and `unlink` (found whatever their letter case),
    `strerror` (Darwin's numbers) and `system` (never runs a command); found on arm64: `strncpy`, which the game
    calls over itself, and glibc's arm64 one pads before it copies; `pthread_attr_setstacksize`, which glibc's arm64
    refuses below 128 KB, where the game asks for 64 KB ([Where the Mac game stands](#where-the-mac-game-stands)); and
    `memcpy` and `__memcpy_chk`, made `memmove` as macOS's are: the game moves a wide string of 452 bytes 448 bytes
    forward over itself, and glibc's arm64 `memcpy` ends that copy with 4 bytes wrong (x86-64's gives it whole).
- **`errno`.** The game reads it through `__error()`, with Darwin's numbers (`EAGAIN` is 35, 11 here; the first 34
  agree but for `EDEADLK`). One per-thread value of ours: at each look, a host `errno` that is set is translated
  into it and cleared.
- **Emulate, 36.** `OSAtomic*` (C atomics), `mach_absolute_time` and its timebase, the four Mach semaphore calls
  (POSIX semaphores behind port numbers), `sysctl` and `sysctlbyname` for the fourteen names in the image (`hw.memsize`,
  `hw.logicalcpu`, `hw.cachelinesize`, `hw.optional.sse2`, `kern.osrelease`, ...), each answered as an Apple silicon Mac
  answers it, since that is what the Mac app is tested with (on x86-64, where the game's own code runs, as an
  Intel Mac answers: [DESIGN.md](DESIGN.md)); the rune table the C library's `isalpha` family reads inline
  (`_DefaultRuneLocale`, `__maskrune`), `__stderrp` and its two siblings, `__stack_chk_guard`, `memset_pattern16`,
  `__sincosf_stret`, `__invert_f4`, `__exp10`, and `tcgetattr`, which answers that there is no terminal.
- **Refuse, 15.** `socket`, `connect`, `gethostbyname` and the rest answer as a machine with no network. The Mac
  app lets the game make these calls and refuses them in the guard; here they are our functions, so nothing that
  can reach a network is linked for the game, as in Learn & Play. If a run shows the game needs a local socket,
  these become adapters (`sockaddr` has a length byte on Darwin) under the guard's rule.
- **Stub, 5.** `_Block_copy`, `hash_create`, `hash_search` and `_dyld_register_func_for_add_image`, which only the
  ARC support code calls, and `dyld_stub_binder`.

### libstdc++ (93): the system's own

The game links GNU libstdc++ 4.2.1, which macOS still carries, and the Mac app binds to it
(`shims/libstdcxx`). Linux's `libstdc++.so.6` is the same library a few versions on and keeps that ABI
(`GLIBCXX_3.4`): the copy-on-write `std::string` members, the stream classes' vtables and VTTs, the tree and list
helpers, `operator new`, the `__cxxabiv1` type_info vtables that the game's 361 type_info objects point at, and
`__cxa_pure_virtual` in 1,834 vtable slots. 90 are `same`; the three `operator new` are `adapt`, the host's with the
block zeroed up to 32 KiB, as `malloc`.

- **The empty string.** Apple built its libstdc++ with fully dynamic strings; upstream does not, and hands out one
  shared empty representation that must never be freed. The game's inlined code is the upstream kind: of its 283
  calls of `_Rep::_M_destroy`, 217 show the test against `_S_empty_rep_storage` within 14 instructions before the
  count is dropped, and the others are the cold halves of such a test. So the game's strings and Linux's library
  agree.
- **Exceptions** behave as on the Mac: `__cxa_throw` is a thunk to the real one, the translator makes no landing
  pads (the image's exception tables are not read), and a throw ends in `terminate`. The 83 functions that throw
  are all in the online library, behind the online stub; elsewhere only the length and allocation error paths.
- **To check on a Linux machine first**: that all 93 names are there under their default version (an old name
  kept only as a compatibility symbol needs its version spelled out), and the two places where Apple's 4.2.1 and
  today's library could differ in layout, `mbstate_t` inside a stream position and the signedness of `wchar_t`.
- `shims/libstdcxx`'s tests (`abi_test.cpp` with `gnu_abi.h`) are the check to run first against the Linux
  library; the shim itself, a link stub and a forwarder for macOS, is not needed.

### Objective-C (libobjc, Foundation, AppKit: 62)

No Objective-C runtime is needed. In the translated game 63 functions touch a selector or a class reference:

| Functions | | |
|---|---|---|
| The game's `main` | 1 | replaced by the app's own |
| Its Cocoa shell classes (`AppDelegate`, `MainController`, `OpenGLView`) | 36 | replaced by `shims/platform`; the classes are never registered |
| The ARC support code linked into it | 22 | started by a class's `+load`, which never runs; holds 29 of the 31 `libobjc` calls |
| The clipboard's text | 1 | the engine calls it: `NSPasteboard` |
| `MessageBox` | 2 | the engine's alert, which the Mac app redirects to a native class (`rc_main.c` `fix_objc`) |
| A folder's listing, for Gamebryo's shader libraries | 1 | `NSFileManager` |

The last four are all of the engine's Objective-C. Each becomes a native function in the override way (a name in
`tools/targets`, the function left out of the translation): the clipboard from the shell, the alert as the shell's
message box, the listing with `readdir`. Then every one of the 62 imports is a stub, `rc_image.c` no longer
registers the image's 131 selectors, and `fix_objc` has nothing to do. The engine does hold the `NSOpenGLContext`
the shell hands it (`h_gl_context`), but only copies the pointer; nothing reads it (`rsp_shell.m`, where Metal
passes nil).

### CoreFoundation, IOKit, the displays (65)

What the game proper calls of these is little, and each caller is known:

- **The display's modes.** At every start the renderer lists them: two functions call `CGMainDisplayID`,
  `CGDisplayCopyAllDisplayModes`, `CGDisplayModeGetWidth` and `GetHeight`, `CGDisplayModeCopyPixelEncoding`,
  `CGDisplayIDToOpenGLDisplayMask`, with `CFArrayGetCount`, `CFArrayGetValueAtIndex` and `CFStringCompare`. The
  Linux shell answers with its display's modes (the six `layer` rows).
- **Strings**: audio device names and UIDs (`CFStringGetCString`, `GetLength`, `Compare`, `CFRelease`), Wwise's
  conversion (`CFStringCreateWithBytes`, `CFStringGetBytes`), `efd`'s UUIDs (`CFUUIDCreateWithBytes`,
  `CFUUIDCreateString`). A small CoreFoundation of ours: counted strings (the image's 39 constant strings have a
  known layout), arrays, a dictionary, UUIDs. 29 rows, a few lines each.
- **The locale** (`CFLocaleCopyCurrent`, `CFLocaleGetValue`) is asked by two functions in the online library's area;
  a run has to say whether they are reached.
- **IOKit's registry**: one function reads the primary Ethernet interface's address (`IOServiceMatching`,
  `IORegistryEntryCreateCFProperty` on the parent). It gets the answer of a machine with no such interface, unless
  a run shows the game wants one.
- **The rest are the shell's or `main`'s**: the display link (7), the sleep assertion, the cursor, the window
  level, the Carbon alerts, `Gestalt`, `NSLog`, `NSApplicationMain`. Stubs.

### Accelerate (5)

The note detection calls `vDSP_fft_zop` with setups from `vDSP_create_fftsetup` (the built-in fix keeps one a size).
An FFT of ours with vDSP's scaling and split-complex layout; `vcosf` and `vpowf` are four calls each. The results
need not match Apple's to the bit: the Intel original's do not match the arm64 library's either.

## Platform

`shims/platform` is the game's Cocoa shell rewritten, in two halves.

- **The C half is portable** and stays, 741 lines: the engine boundary (`rsp_engine.c` and the 14 hooks of
  `rsp_engine_hooks` in `include/rsp_platform.h`: bootstrap, frame, input, focus, resolution, full screen, quality,
  vsync, quit, shutdown), the key and scroll rules (`rsp_logic.c`), the paths (`rsp_paths.c`), `Rocksmith.ini`
  (`rsp_config.c`). Beside it the renderer choice (`rsp_renderer.c`), the frame-rate and scale rules (`rsp_fps.h`,
  whose clock is Mach's; `rsp_scale.h`) and the overlay (`rsp_overlay.c`, plain OpenGL).
- **The Objective-C half is the Mac's**, 1,388 lines: `rsp_shell.m` (the app, the window and view, full screen, the
  display link and render thread, keys, pointer, scrolling, focus, the sleep assertion, the alert) and
  `rsp_present_metal.m`. A Linux shell does the same against the same hooks.

What the Linux shell has to give, as the Mac's does:

- **Window and full screen**: 1280x720 at first, no smaller than 800x600, any shape; full screen as a borderless
  window on the window's display. A mode change is asked for on the main thread and applied at the start of a frame.
  Ten times a second the shell follows the engine's full-screen flag and takes a resized window as the engine's
  resolution.
- **The frame clock**: a render thread with an 8 MB stack that runs `rsp_game_frame` once a refresh with the GL
  context current, at the display's rate, or at `RS_FPS`'s on its own clock with no vsync.
- **Input in the game's terms.** `rsp_post_input(type, a, b)` takes the **macOS virtual key code** and the UTF-16
  character as Cocoa reports it (arrows and function keys as its 0xF700 code points, Command in bit 31): Scaleform's
  key table is indexed by that code, and the mod hook point `input_sink` documents the same. So the shell maps
  Linux key codes to macOS's, and the contract stays. Pointer positions have their origin bottom left, times the
  render scale; the wheel is one step an event, a touchpad 25 pixels a step (`rsp_logic.c`).
- **Focus** (`rsp_set_focus`), the pointer hidden after 10 s without a move, no screen saver while the game is open.
- **The three things the engine asked Cocoa for**: the clipboard's text, an alert, and (not the shell's) a folder
  listing ([Objective-C](#objective-c-libobjc-foundation-appkit-62)); and the display's modes
  ([the displays](#corefoundation-iokit-the-displays-65)).

SDL 3 covers the list and gives an OpenGL compatibility context on both Wayland and X11, so the shell is about
1,500 lines of C on it; the alternative is Wayland and EGL by hand. Learn & Play's window
(`win-x86/app/lp_window.m`, 579 lines) would stand on the same shell.

**Paths.** The home is `~/Library/Application Support/RS Re-ARMed` in about ten places (`RS_NATIVE_HOME` overrides
most), the caches `~/Library/Caches/rs-rearmed` in four. On Linux: `$XDG_DATA_HOME/rs-rearmed` and
`$XDG_CACHE_HOME/rs-rearmed`, from one helper. The folder's layout inside (`game/`, `mods/`, `steam/`, `logs/`,
`settings.env`, `options.env`) stays, since mods and their installers use it, and so does the process name.

## Renderer

`libRSOpenGL` (`shims/opengl`) takes the game's 105 `gl*` calls and two CGL locks and runs them on one of two
backends. The split matters for Linux:

- **There is no backend-neutral GL state.** The shared part is the wrapper table and a few specials (`rsgl.c`,
  812 lines). On the OpenGL backend the state lives in Apple's driver; on Metal the whole GL 2.1 state machine is
  inside `src/metal/` (8,900 lines of Objective-C against Metal objects), and the shader translator
  (`src/msl/`, 3,000 lines) writes Metal's language only.
- **The OpenGL backend is thin.** Apple-specific in it: the context (`NSOpenGLContext` in the shell, CGL for
  offscreen in `rs_gfx.c`), the framework's path for `dlsym` (`rsgl.c`), the SDK's headers for the generated
  table, and `nsgl_hook.m`.

**First: the OpenGL path on Mesa, through EGL.**

- **A compatibility context is required.** The Mac shell makes a legacy 2.1 context
  (`rsp_shell.m`: no profile attribute), and the stream needs one: `glAlphaFunc` every frame, GLSL `#version 120`
  from Scaleform, and ARB assembly programs from the Cg shim in its default mode on OpenGL.
- **The context should report what Apple's does.** Scaleform carries three shader sets and chooses by the GL
  version (`tools/metal/extract_scaleform.py`); on a 4.6 compatibility context the game would take a path no Mac
  ever ran. The Metal core already answers as Apple's legacy context does (version 2.1, GLSL 1.20, its extension
  list and limits, `mtl_context.m`, `mtl_state.m`); the wrappers can do the same in front of Mesa.
- **What changes**: EGL in the place of CGL in `rs_gfx.c` (a window surface, surfaceless for the tests; the
  framebuffer-0 stand-in is plain GL and stays), `eglGetProcAddress` for the loader, the twelve CGL names answered
  by the library as the Metal core does, the table generated from Khronos's headers, the three `APPLE` vertex-array
  names aliased, OpenGL as the default backend. About 500-800 lines.
- **The Cg shim** (`shims/cg`, 2,600 lines) is portable C++ but for about 20 lines. Its `glsl` mode, which every
  Metal player already runs, needs only GLSL 1.20; `arb` stays as a cross-check where Mesa has the ARB programs.
- **Nothing of the shader corpus or the warm-up is needed**: both exist for Metal's compiler and cache.
- **Tests that carry over**: `gfx_offscreen_test`, the 44 GL sequences of `metal_core_test` (single-backend),
  `msl.unit`, the Cg render tests once they make their contexts through `rs_gfx`.

**What the picture loses at first.** Every extra is Metal's: MetalFX upscaling and Retina, the render scale, MSAA,
16x anisotropic filtering, the colour tagging, the performance overlay, low-latency presentation, the
render API for mods, and the copy that gives the tuner's peg its glow (on OpenGL that draw is left to the driver).
The overlay API works on OpenGL. For parity each would be written again on GL (a scaled target and a present pass,
an anisotropy override, MSAA twins); `MANGOHUD` or `GALLIUM_HUD` can stand in for the overlay with no code.

**Not planned: a Vulkan backend.** It would be the Metal core again, 10,000 lines or more, plus a SPIR-V stage for
the translator, and its tests would want the OpenGL backend as their reference anyway. The Metal backend exists
because Apple deprecated OpenGL; Mesa has not.

**Risks**: a tile-based GPU and draws that sample their own target (the tuner's glow); Mesa's stricter GLSL compiler;
an EGL context current on one thread at a time, where the Mac shell shares one under the CGL lock; `libRSOpenGL.so`
exporting `glClear` beside Mesa's. The first risk read here, no compatibility profile or ARB programs on the Apple
GPU's driver, is gone: Mesa there has both ([The machine](#the-machine)).

## Libraries

`shims/game` (the native zlib, libpng, libjpeg, Lua, crypto and `efd` in the place of the game's own) is portable
C and C++: no Mach, dispatch, CoreFoundation or blocks. One Apple call: CommonCrypto's SHA-1 in
`src/crypto_dsa.c`, a few lines to replace. Its differential harness is another matter ([Tests](#tests)).

## Audio

Nothing replaces CoreAudio today. The game's Wwise engine calls it itself, and the override module
(`overrides/src/audio_*.c`, 980 lines) with `shims/coreaudio` (780) is policy in front of those calls, through
the thunks' hooks (`gen_thunks.py` `HOOKS`): each channel of an interface as an input of its own, the gain, the
buffer sizes, stable identifiers, the default output followed. All 25 calls end in the real framework. On Linux
that framework's part has to exist:

- **The devices** (`AudioObjectGetPropertyData` and its five siblings). The game asks the system object for the
  device list and the default output, with listeners on both, and each device for its UID, name and maker (as
  strings), its channels in and out, its buffer size and range, its sample rate, its stream format and latency, its
  input volume and an overload listener: about 16 selectors, and four more the port's own code asks.
- **The guitar input** (`AudioDeviceCreateIOProcID`, `AudioDeviceStart`, `Stop`): one callback per open device on
  the device's thread, 128 frames, of which the overrides queue mono floats for the Wwise thread; ten slots.
- **The output** (the eleven `AUGraph` calls and four of `AudioUnit`): a graph of two nodes, the hardware output
  unit and a matrix mixer, whose render callback is a game function that copies from the sink's ring. 48 kHz,
  32-bit float, not interleaved; a device buffer of 256 frames, 128 on an interface that also has inputs.
- **Around them**: Mach semaphores between the callback and the Wwise thread, which the Mac app makes a real-time
  thread in the device's workgroup.

So Linux needs **CoreAudio's device model, as much as those calls use, on PipeWire**: one library that both the
import thunks and the override module call, with the device objects and their selectors, the I/O callbacks, and a
stand-in graph that pulls the render callback and applies the mixer's volumes. About 1,500 lines. Two precedents
are in the project: the iPhone and iPad app (`ios/`) answers the same device calls from iOS's audio session
(`ios/compat/CoreAudio/CoreAudio.h`, `rs_hal_ios.m`, 401 lines, the selectors' values kept so the audio code stays
one source), and Learn & Play's WASAPI face on CoreAudio is the same job in the other direction
(`win-x86/shims/audio`, 3,000 lines).

What stays as it is: `audio_in.c`, `audio_ring.c`; against the stand-in's header, `audio_devs.c`, `audio_chan.c`,
`audio_trace.c`; with small changes, `audio_out.c` (a dispatch queue), `rs_audio_input.c` (`os_unfair_lock`, a
locale call, the `~/Library` paths) and `rs_audio_host.c` (the thread policy and the workgroup). The `si_io` hook
hands mods an `AudioBufferList`, so that struct's layout is part of the mod interface and stays.

Choices inside the layer, to settle with a guitar in hand:

- **PipeWire's own API or its JACK face.** JACK gives the callback, the ports and the latency figures with the
  least code, and is PipeWire underneath on Fedora; PipeWire's streams need no extra package and see devices as the
  desktop does.
- **Latency.** PipeWire takes a per-stream request for the buffer (`node.latency`); whether a class-compliant
  interface holds 128 frames without dropouts on this machine is the measurement to make. A direct ALSA device is
  the fallback, as WASAPI's exclusive mode is on Windows.
- **The Real Tone Cable** is told by its name: the game looks for "Rocksmith USB" in a device's name and maker, and
  the port's own check adds the cable's USB ids from the device's model UID. It is a class-compliant USB audio
  device and should appear as one more input, under the name ALSA gives it (to check).
- **Real-time threads**: Linux has no audio workgroups; `SCHED_FIFO` through the desktop's real-time broker.

## Video (Bink)

The game's own Bink library plays the videos, as on x86-64 ([DESIGN.md](DESIGN.md#video-bink)). It is x86-64 code,
`libBink2Macx64.dylib` in the player's Mac game. So the build translates it beside the game, as Learn & Play translates
`bink2w32.dll`. Nothing new is shipped or downloaded. (The Mac edition has FFmpeg with a Bink 2 patch instead,
`shims/bink`. The Linux edition had it too, and dropped it.)

**How it works**

- `tools/ws7/recomp/library/gen_library.py` moves the library's addresses to 0x101c00000, just after the game's image,
  and translates its 321 functions with the game's translator. One slide (`rc_slide`) serves both.
- The library's code needs three things that the game's doesn't: `pmaddubsw`, `emms`, and a switch whose table is one
  entry shorter than its mask says. They are in `library/`, not in `xlat/` or `runtime/`. Those two folders are in the
  key of every translated game, and a change there builds each player's games again.
- The result is one more archive, `libbink_rc.a`. The program finds it by one name, `rc_library_bink`.
- At the start the runtime (`rc_image.c`) loads the player's file from beside the image: its segments, its pointers, its
  imports. It takes only the file the program was built with (its length and a hash). Its functions go in the game's
  table for indirect calls, so the library can call the game back, and the other way.
- The game's 16 imports of Bink go through `rc_slot_call`. The slot holds the library's function, or `no_video` when
  there is no library. Without it the game runs as far as its first video, a lesson's say, and ends there, as on
  x86-64: its alert is that it "cannot run without a video texture".
- The library's own imports are answered from x86-64's tables: 39 are the game's too, 10 are in `bink-imports.tsv`. Its
  one thread, which reads ahead, is made as the game's threads are.
- The build takes one file, the game's library as Steam has it (its SHA-256 in `tools/targets/mac-x64/target.toml`),
  and refuses another: a damaged one often translates whole too, and would stop the game in the middle of a video. One
  that can't be translated whole is refused with the function and the reason (`gen_library.py --any-file`, a
  developer's, takes any file and does the same).

**What was checked** (2026-12-21 and 22, on x86-64 PCs with the arm64 program under qemu-user, but for the two rows of
the M1; [how](TESTING.md#the-games-videos-on-arm64)):

| | |
|---|---|
| Every video of the game, read whole first | 394 of 394 the same as RAD's own code: 301,688 frames and 2,412 MB of sound |
| A sample as the game streams them | every 8th video, 50 of 50 the same: 36,879 frames and 295 MB of sound |
| On the M1, with the program its setup built (gcc 16) | 34 of 34 videos the same as x86-64's |
| A lesson on the M1, from the home its setup made | its video looked at in the run's pictures, drawn on the M1's GPU. The game took about 28% of one core over the run and 600 MB. Offscreen, with silent sound |
| The library compiled with gcc 13 for arm64 | 11 of 11 videos of one lesson the same, 5,979 frames |
| A lesson played by the game | Attaching Your Strap, with the drawing switched off for speed: 1,360 luma and 2,719 chroma pictures the game gave to OpenGL, the same as x86-64's and in the same order. It covers the game's own reader and upload |
| The import report | x86-64's, with the library: 16 Bink's, and the library's own 49 |
| The game's own translation | not touched: the same C, the same keys |

Not done yet: a video's sound heard on arm64, and one played with mods loaded.

**What it costs**

| | |
|---|---|
| Build | 5 s to translate, about 20 s of one core to compile; 7 s in all with 10 jobs on the x86-64 PC |
| A home built before, Install Again | 14 s on that PC, as the game's part is kept |
| Room | 7 MB while it builds, 0.9 MB kept; the program is 0.5 MB larger |

**Decoding speed on a real arm64 PC: not measured.** An estimate, for the 1024x576 videos, which need 24 or 25 frames a
second:

- Compiled for x86-64, the translation decodes 400 to 800 frames a second on one core of the PC, with about 20 million
  instructions a frame. RAD's own code decodes 1,100 to 2,200. Under qemu-user the translation decodes about 50.
- On arm64 the memory fences come on top: about 2 million of the game's loads and stores a frame.
- A Raspberry Pi 5 may then do 50 to 120 frames a second, and an M1 150 to 400. The slowest frames take about twice the
  average on the PC, which a Pi 5 would just make.

## Steam

`shims/steam` is C++17 with no Objective-C, 1,700 lines. The Mac's in it: Steam's folder
(`~/Library/Application Support/Steam`, with `config/loginusers.vdf` under it; on Linux `~/.local/share/Steam`, and
a Flatpak's own), `copyfile` and `removefile`, a `sysctl` for the boot time, `_NSGetExecutablePath` with its
`.app/Contents/MacOS` test, and the Makefile. The interfaces it shows the game are Itanium vtables, the same on
Linux.

The saves are the Mac game's on either system: a profile from the Mac app's `steam/<account>/221680/remote` plays
in a Linux build as it is, and the other way.

## Online services

Three layers keep the Mac app offline; each has its Linux form.

- **The offline Steam layer and the online stub** are the project's own code and come along.
- **The network guard** (`tools/ws8/netguard`, 286 lines) is inserted by dyld and interposes thirteen calls of the
  whole process (`connect`, `sendto`, the resolver, `system`, `popen`), and the app starts itself again when it is
  not there (`netguard_start`). On Linux the game's own socket imports are functions of ours that refuse
  ([libSystem](#libsystem-263)), so the game has no route to a socket at all, as Learn & Play has none. The guard is
  then for what else is in the process: a mod. Its Linux form can be the same rules as an `LD_PRELOAD` library,
  required whenever mods load, as Learn & Play requires it; a filter on the process's own system calls, set before
  mods load, or a network namespace of its own is stronger and needs no second start. Either has to leave local
  sockets open: PipeWire and Wayland are reached through them.
- `Rocksmith.ini`'s forced keys and the launcher's rules are shell and carry over.

## Input

The shell's work ([Platform](#platform)). The keys the Mac app adds (`mods.c`'s keyboard table) are in terms of
macOS key codes and stay.

## Built-in fixes and mods

- **The built-in fixes** are C against the game's names and the runtime, and come along. Two lean on macOS: the
  FFT setups (`fftsetup.c`, vDSP) and the worker-thread priorities (`mods.c`, macOS's two usable values); both get
  their Linux rule in the Darwin layer.
- **The mod loader** takes every `.dylib` of `mods/`; on Linux every `.so`. The headers a mod includes
  (`rc_mod.h` and the rest) are plain C; the app has no export list and exports the whole runtime, with
  `-rdynamic` on Linux, and a mod is built `-shared -fPIC`. What a mod sees stays the Mac's on any host: the
  `rc_ctx` layout, the hook names, macOS key codes at `input_sink`, an `AudioBufferList` at `si_io`.
- **The mods players have are Mach-O.** rearmed-mods and RS Companion would each need a Linux
  build of their own, in their own projects; their apps beside the game (the settings app, ToneHost's Audio Unit
  host, RS Companion's app) are Mac programs. Nothing breaks for a Mac player; a Linux player has no mods until
  then. This is for the maintainer and those projects to know before a Linux build is offered to anyone.

## Installer and build

**Build.** The scripts name Apple's tools throughout (`clang` by name in 37 files, `-arch arm64` in 22,
`codesign` in 11, `.dylib` in 30), and no file has a platform conditional today.

| macOS | Linux |
|---|---|
| `-arch arm64`, `-mmacosx-version-min` | nothing |
| `libtool -static` | `llvm-ar rcs` |
| `lipo`, `codesign`, `install_name_tool` | nothing; `-Wl,-rpath,'$ORIGIN'` |
| `-framework …` | the Linux libraries by pkg-config |
| `-Wl,-undefined,error`, `-Wl,-export_dynamic` | `-Wl,--no-undefined`, `-rdynamic` |
| `-Wl,-stack_size,0x10000000` | the engine on a thread with that stack |
| ThinLTO's cache and PGO through `xcrun` | lld's `--thinlto-cache-dir`, `llvm-profdata` |
| `sysctl -n hw.ncpu`, `hw.memsize` | `nproc`, `/proc/meminfo` |
| the `.app` bundle, `Info.plist`, the icon | a folder with the program and its `.so` files |
| `nm … \| grep '^_F_'`, ld64's undefined-symbol text | no underscore; lld's wording |

The root CMake project declares Objective-C and asks `xcrun` for the SDK at configure, so none of it configures on
Linux as it is; by source, the game's libraries, the online stub and the shader translator's unit test would build.

**The game's files.** `tools/play-native/gamefiles.py` holds nearly all of it in Python and is shared by both
editions. For Linux:

- **Where the Mac game comes from.** Steam for Linux does not offer the Mac depot in its library, but the route the
  installer already uses does not need it to: `download_depot 221680 221682 <manifest>` in Steam's console, the way
  the Mac installer fetches Learn & Play's Windows depot. On Asahi that Steam is the x86 one in its virtual machine
  (to check: where its files land on the host). Other routes: a copy of the game folder from macOS, on the same
  machine or another (to check: Linux reads the Mac's APFS volume only with an extra driver), or a depot downloader.
- **The copy**: `clonefile` becomes a reflink copy on btrfs, Fedora's default; the real-copy fallback exists.
- **Steam's facts** (`loginusers.vdf`, the ownership tickets, the package cache) are files with the same formats
  under Steam's Linux folder. Asking Valve's library who owns the first Rocksmith's DLC cannot work (an x86
  library); the three file sources remain.
- **DLC** are depots with both platforms' archives, fetched the same way.

**Install and start.** `install.sh` and `launch.sh` are shell; the Linux forms drop the bundle, `open -n -a`,
`launchctl` and the launch stub (which exists for macOS's privacy prompts), and add a `.desktop` file. The
settings files (`settings.env` with 9 keys, `options.env` with 38) are read by the launcher's shell, which carries
over; about ten of the keys are Metal's or CoreAudio's and have no meaning on Linux.

**The installer app** is Swift and AppKit. Its steps are shell commands a command-line installer can run in the
same order; its self-update (a signed zip of an app) has no Linux form yet.

## Learn & Play

Learn & Play's game calls nothing of the host: its imports go to the project's Win32 seam
(`win-x86/shims`, 20,500 lines of C on POSIX), and its C and C++ libraries are Microsoft's own, translated. Of
macOS it has:

| | Lines | On Linux |
|---|---|---|
| `win-x86/app/lp_window.m` | 579 | the Linux shell |
| `win-x86/shims/audio/wa_engine.c` (CoreAudio units) | 813 | the audio layer |
| The renderer: Metal only, no window on OpenGL | | the OpenGL path with a window, which the D3D9 tests already use offscreen |
| `clock_gettime_nsec_np`, QoS classes, Mach semaphores, `st_mtimespec`, `arc4random` | about 50 lines in 14 files | small replacements |
| `lp_main.c`: the bundle, paths | 540 | paths |

So once the shell, the renderer's window on OpenGL and the audio layer exist for the Mac game, Learn & Play is mostly a
build. Its 4 GB guest window needs no particular place: the runtime reserves it wherever the system puts 4 GB
(`rc32_mem.c`, an `mmap` with no address asked for) and reads every guest address as an offset from its start, as on the
Mac. What has to stay out of the low 4 GB is the program's own memory: a mod's call into the game takes a value there
for a guest's word, not a pointer (`rc32_hook.c`, `guest_word`), so the program and its translated code have to be
position-independent (on x86-64 Linux `build.ninja` and the tests build them so: [the plan](details/PLAN.md#status)). It
needs its game image too, which comes from a release's seed as on the Mac. On x86-64 Linux, Learn & Play's window
(`linux/lp/lp_window.c`), sound (`linux/lp/lp_audio.c`) and setup exist and play (not released).

**Built, and started under emulation (not released).** Learn & Play's Linux program, written for x86-64, builds for
arm64 from the same tree (2026-12-19): `make -C linux` takes the architecture from the compiler, so a cross compiler
builds it too, and on arm64 builds Learn & Play's part alone. What arm64 needed:

- **Plain char**, unsigned on arm64 Linux and signed where the shared sources are written: everything is compiled
  with `-fsigned-char` (the Makefile's compilers, and each compiler the setup chooses for the game).
- **The registers** of the crash report (`lp_host.c`), the setup's sysroot (`lp-sysroot.sh`: arm64's dynamic linker,
  no libmvec), the setup's probe (NEON), its pinned clang (LLVM's arm64 release) and the translator's wheels.
- **A new thread's FPCR**, which a Linux thread inherits from the one that made it (seen under qemu-user), set to
  the default as a Windows thread's MXCSR is (`rc32_teb.c`); the stack guard a page at least.
- **The Darwin layer's** two SSE files are the Mac game's, of which Learn & Play's program takes nothing; they build
  for arm64 now too (not released: PFFFT's NEON form, and `vcosf` and `vpowf` four calls of `cosf` and `powf`). The
  network guard's filter had its arm64 branch already (`netguard_linux.c`); the runtime's fences and the FPCR
  mapping are the Mac's code.

The game was translated and compiled for arm64 on an x86-64 PC (clang `--target=aarch64-linux-gnu`, the same translation
as x86-64's, 22 minutes), and started under qemu-user in an arm64 Ubuntu 22.04 container with Xvfb and Mesa's llvmpipe,
by the setup's own `run`: it reaches the title screen in about three minutes at 640x360. So did a program linked by the
setup's driver with the AppImage's route: the host part built by gcc 11 in that container and the game linked with the
AppImage's sysroot by the pinned clang, which the driver downloaded, checked and unpacked itself. The checks that are
Learn & Play's pass there (`make check`, `lp-check`, `check-d3d9`, `check-gl`), but for what `EMULATED=1` leaves out:
the system-call filter, which qemu-user has not got (so no mods load under emulation), and the setup's test of a stopped
build, whose signal qemu-user loses. `container-build.sh aarch64` makes an arm64 AppImage of it (6 MB, glibc 2.34 at
most), with the Mac game's part too since. Learn & Play's setup takes PyPI's arm64 wheels for the translator, and builds
with the system's compiler or the pinned clang.

On arm64 PCs (2026-12-19 and 20), with the program the AppImage builds: on the Asahi machine (16 KB pages, the Apple
GPU) the setup and the game work, with the Real Tone Cable. On a Raspberry Pi 5 (64-bit Raspberry Pi OS, V3D 7.1 with
OpenGL 3.1, Mesa 24.2.8) the AppImage set the game up with the Steam snap, which runs Steam's x86-64 client with FEX,
once the setup counted a process by the program it was started as; a song plays at about 19 frames a second at
1920x1080 and the menus at about 31, the GPU the limit, and exclusive mode couldn't open the output (card 0), so the
game played through PipeWire. A release builds the AppImage as a beta (not released). Still to see: Steam under FEX
and muvm on the Asahi machine (whether the setup's depot download reaches it; a game folder copied from elsewhere,
`--game`, needs no Steam), mods on arm64, and other arm64 PCs.

## Tests

| | Suites |
|---|---|
| Run on Linux as they are, or nearly | `targets.check`, `steamless.decrypt`, `release.tools`, `play-native.cache_overlay`, `play-native.settings`, `msl.unit`, `lp.screen`, `lp.unpack`, `win-x86.shaders`, `linux.imports`; `play-native.gamefiles` but for its clone and Valve-library cases |
| After the runtime builds there | `recomp.hooks` (both runtimes), the seam test, the 32-bit `handcases` and `innercases` (Unicorn); `recomp.inner64` needs a Mach-O linker for its made-up image |
| After the renderer's EGL path | `opengl.gfx.offscreen.gl`, the 44 `metal_core_test` sequences, the Cg render tests, `lp.d3d9` on OpenGL |
| The Mac's alone | everything Metal, `opengl.system.*`, `shim.*.macho`, `libstdcxx.*`, `installer.update`, the measured runs |
| Need Rosetta | `game.difftest.x86_64`, `platform.difftest.x86_64`, every `*.x86_64` variant |
| On arm64 Linux now, the Mac game's (not released; by hand, under qemu-user and on the Asahi machine) | `make -C linux check`'s `rt64_test` (the 64-bit runtime with no game, and with the image its binds), `layer_test`, `vector_test`, `mac-check` (the program with no game) and `mac-init-check` (the game's program, given a build); `linux.mac_build` anywhere ([TESTING.md](TESTING.md#the-recompiler)) |

The differential harness (`shims/game/harness`) starts an x86-64 program that maps the game image and runs original
functions against the rewrites; macOS runs it under Rosetta. Linux has no such thing for a Mach-O. The rewrites do
not change with the host, so their check stays a Mac's; a Linux build runs the native half against answers a Mac
made (which are the game's output and cannot be in the repository), or leaves it out and says so.

Two checks would pass without checking on ELF, where symbols have no leading underscore: the no-network test of
the game's libraries (`shims/game/test/no_network.cmake`) and the build's count of translated functions
(`app/build-m4.sh`). `mac_build_linux.py` does build-m4.sh's count of dropped functions by the ELF names.

## How this was found

- **Read**: `AGENTS.md`, the README, `docs/` (both editions' design, plan, install and testing pages, the
  recompiler, the release pages), `win-x86/README.md`, `tools/targets/README.md`, and the sources named above.
  The iPhone and iPad app (`ios/`, upstream's `ios-port` branch before it was merged) for how a second host was added.
- **The imports**: `linux/import_census.py` on the decrypted image of the pinned build (`image_sha256` in
  `tools/targets/mac-x64/target.toml`): 597 called and 84 data imports, the same 597 as the thunk report of a
  1.20.0 build.
- **Who calls each import**: the call sites of every import's thunk in that build's generated C, by the calling
  function's place in the image (the game's `main`, its shell classes, the ARC support code, the rest), and the
  same for the functions that touch a selector or a class reference. The image's initializer list and class lists
  were read for entries into that code. Static: a call through a pointer does not show.
- **The generated C**: the 243 parts of that build, each through
  `clang --target=aarch64-unknown-linux-gnu -fsyntax-only` with the build's defines and a five-line `string.h`
  (no Linux headers were at hand); no diagnostics. One part compiled to an ELF object at `-O1`.
- **The empty string**: counted in a disassembly of the image.
- **Not done then** (2026-11-26): nothing was built for Linux beyond that check, nothing ran on Linux, the game was
  not run for this, and no Linux machine was at hand. The Mesa, PipeWire, Steam and kernel statements are from those
  projects' pages and general knowledge, not from the machine. The sizes of new code are estimates from the Mac's
  counterparts.
- **Since** (to 2026-12-19): the x86-64 edition built and played ([DESIGN.md](DESIGN.md)); Learn & Play and the Mac
  game built for arm64 on the x86-64 PC with clang 23 (`--target=aarch64-linux-gnu`, an Ubuntu 22.04 arm64 sysroot)
  and run under qemu-user ([Where the Mac game stands](#where-the-mac-game-stands), [Learn & Play](#learn--play));
  `macho.py`'s reader compared line for line with LLVM 23's `llvm-objdump --macho` and `llvm-nm` on the image. On the
  Asahi machine the page size and Mesa's answer were read, and the Mac game's program and step 1's checks, built on
  the PC, were run there (no window, no sound, no game files).
