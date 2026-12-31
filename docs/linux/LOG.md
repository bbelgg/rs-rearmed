# Linux: log

What has been done on the Linux edition, and when, with what was measured and how. What is still to do, and where
things stand, is in [PLAN.md](PLAN.md); how the edition works is in [DESIGN.md](DESIGN.md). This page is the
Linux edition's alone, as [ARM64.md](ARM64.md) is: the plan kept it at its end until the edition came near `main`.

- [How the x86-64 edition was reached](#how-the-x86-64-edition-was-reached): the order the plan proposed and the
  steps X0 to X5, each with what was done in it, as they stood when the game was first played.
- [Questions answered](#questions-answered): the plan's open questions that have their answer.
- [The Log](#log): dated, the oldest first.

A path here that starts with `src/`, `darwin/`, `gl/`, `compat/`, `install/` or `test/` is under `linux/`; one that
starts with `runtime/`, `overrides/` or `thunks/` is the recompiler's, under `tools/ws7/recomp`.

## How the x86-64 edition was reached

The plan's order for the two hosts, and its steps for x86-64, each with the work that ended it. The steps for arm64,
still to come, are in [the plan](details/PLAN.md#arm64-the-steps).

### Two hosts, one order

Both ports need the same four pieces around the game: the Darwin layer that answers its imports, the shell, the
renderer's OpenGL path and the audio layer, with the install. They differ in what runs the game's code: on x86-64
the code itself, on arm64 its translation with the thunks and the runtime in front of the layer.

Proposed, and taken on 2026-11-28 when a Linux build was asked for: **x86-64 first, running the original code**,
then arm64.

- It needs the least to boot: a loader the project already has in its test harness, and the layer. No recompiler
  work, no thunks.
- It proves the shared pieces with code known to be right. A fault on arm64 could be the layer's, the thunks' or
  the translation's; on x86-64 run directly it can only be the layer's or the shell's.
- Its machine needs no reinstall, and its OpenGL driver is not a question.
- What arm64 then adds is [its step 1](details/PLAN.md#1-the-tree-builds-on-linux-and-the-games-initializers-run) without the
  layer, and the questions that are Asahi's own.

The cost is the second mechanism for hooks, mid points and edits ([x86-64, step 5](#x5-fixes-and-mods)), which can
be put off, or avoided by translating there too.

### The x86-64 steps

[What differs](DESIGN.md). Each step ends in something that runs.

#### X0. The first run, with nothing built

On the machine itself, with Python and Steam alone:

- **The game's files**: Steam's console (`steam://open/console`, or Steam started with `-console`) and
  `download_depot 221680 221682 2035751420671775739`, the Mac game's depot at the build the tables are for
  (`tools/targets/mac-x64/target.toml`): 6.4 GB. Steam says where it put it, or that the account's license lacks
  the depot.
- **The image**: `python3 tools/steamless/decrypt.py --game <that folder>`.
- **The machine**: `python3 linux/first_run.py --machine` says what the open questions ask: the image's address
  free, the 259 `same` imports in the host's libraries, what OpenGL context EGL gives and with which of the game's
  extensions, PipeWire and its clock, Steam's folders, FUSE for an AppImage, what there is to build with.
- **The run**: `python3 linux/first_run.py`. Every import is counted; one that nothing answers stops the run and
  is named.

Done when: all 3,487 initializers run on x86-64 Linux, and the machine's report is in hand.

**Done 2026-11-28 on Bazzite**, first with the image decrypted on a Mac and copied over, then by this route whole:
`download_depot` in Steam on Bazzite puts the depot in
`~/.local/share/Steam/steamrt64/steamapps/content/app_221680/depot_221682` (Steam names the folder when it is
done), and `decrypt.py` there writes the same image, byte for byte. The run: 3,487 of 3,487, and the same 16 imports with the same counts as on the Mac. The
report:

| Asked | Bazzite 45, AMD Renoir graphics |
|---|---|
| The image's place | 0x100000000 is free, and memory may be made executable |
| The `same` imports | 259 of 259 found in the host's libraries (GNU libstdc++: 93 of 93) |
| OpenGL | a compatibility context from EGL with no window: 4.6 on Mesa 26.3.1 (radeonsi), GLSL 4.60 |
| The game's extensions | all six: the ARB vertex and fragment programs, `EXT_gpu_program_parameters`, S3TC, `EXT_bgra`, `ARB_get_program_binary` |
| Vulkan | 1.4 (RADV), were Zink ever wanted |
| Sound | PipeWire 1.6.11 at 48,000 Hz; its quantum is 1,024 frames by default and 32 at the least, so 128 and 256 are for the game to ask |
| Libraries on the host | `libpipewire-0.3`, `libjack`, `libasound` and `libSDL3` are all there |
| AppImage | `/dev/fuse` and `fusermount3` are there |
| To build with | `gcc` and the C library's headers on the host itself (enough for X1); no headers for EGL, SDL or PipeWire, so the later steps build in a distrobox |

#### X1. The game's initializers run

- **The loader**, from `shims/game/harness/rsimage.c`: the image mapped at its own address, rebased, bound, its
  3,487 initializers run, an unanswered import named. About 400 lines.
- **The Darwin layer, first cut**, as in [arm64's step 1](details/PLAN.md#1-the-tree-builds-on-linux-and-the-games-initializers-run),
  bound by name with no thunks: the `same` rows, the `adapt` and `emulate` rows the initializers reach, and
  a function that names itself for every other row.
- **Tests without the game**: small programs built as x86-64 Mach-O (clang's Darwin target, LLVM's Mach-O linker;
  to check) that call the imports with Darwin's layouts and numbers and are run through the loader. The same
  programs serve arm64 through the translator.
- **`shims/libstdcxx`'s ABI test** against the system's library.

Done when: `--init-only` runs all 3,487 on an x86-64 Linux machine.

**Done 2026-11-28 on Bazzite.** `make -C linux` builds `build/linux/rs-rearmed` with the host's `gcc`, `make` and
Python and no other package; `rs-rearmed --init-only` maps the image at 0x100000000, binds its 681 imports and runs
all 3,487 initializers (a millisecond; the load takes 18).

- **The loader** (`src/loader.c`, `src/imports.c`, 492 lines). Nothing is rebased: the image is at its own
  address or the run stops. An import is the Darwin layer's where it has one, the host's own where the table
  says `same`, and otherwise an address in a region with no access, one per import: the first call or read of
  it stops the run with its name, its class, where it was called from and in which initializer (exit status 3).
  So a `same` row is the one way to the host's function: a name the table lacks is not bound by accident.
  `--count` puts a counter in front of every called import and lists the calls; `--bind-only` stops before
  the initializers.
- **Who answers today**: 259 the host's own, 15 the layer's, 407 nothing yet (adapt 26, emulate 64, runtime 11,
  shim 162, layer 31, refuse 15, stub 98).
- **The Darwin layer's first cut** (`darwin`, 9 functions and 6 objects): the five the initializers call
  (`pthread_key_create`, `pthread_mutexattr_settype`, `sched_get_priority_min` and `max`, `__bzero`), `__error`
  with the errno rule and its table of numbers, the rune table with `__maskrune`, `__tolower` and `__toupper`,
  the stack guard, the three standard streams and the task port. A function registers under its import's name
  where it is defined (`DW_FUNCTION`), gathered by the linker.
- **Unwinding.** The image's `__eh_frame` is registered with the host's unwinder (libgcc's, looked up at run
  time so that it is the one libstdc++ throws through). It finds a frame description for 3,275 of the 3,487
  initializers. No throw through the game's code has been tried yet.
- **Tests** (`test_loader.py`, ctest `linux.loader`): the build without a warning, the layer's own test
  (`test/layer_test.c`: each function called with Darwin's layouts and numbers), a made-up image whose
  initializer calls one import, an import with no answer named, and the real image's initializers with the
  counts `first_run.py` has.
- **Left for later**: the test programs built as Mach-O (the layer's own test and the made-up image stand in
  until arm64 needs them through the translator), and `shims/libstdcxx`'s ABI test against the system's library
  (it comes with the shims, in X2).

#### X2. A picture

As [arm64's step 2](details/PLAN.md#2-a-picture) on a desktop GPU: the OpenGL path on EGL, the shims built as x86-64 libraries,
the shell, a silent audio layer. The seam's calls into the game are plain calls. The three functions in the place
of the engine's Objective-C and the online stub's nine go in as jumps at their functions' entries, the first of
[the patches](DESIGN.md).

Done when: the title screen, the menus, and a song's note highway without sound.

**Begun 2026-11-28: the game's start runs.** `rs-rearmed --boot DIR` calls the game's `GameBootstrap` after the
initializers, with DIR as the game's folder (the depot as Steam downloaded it), and it runs to its end: the game's
root, Lua, `Rocksmith.ini`, the display settings, the file system with `cache.psarc` opened, the main service.

- **The layer has 84 functions** now (`linux/darwin`): pthreads (objects with Darwin's static initializers made
  on first use, the numbers, scheduling accepted and not applied), Mach's clock, semaphores and port type, the
  `OSAtomic` calls, `sysctl` for the fourteen names and the one numbered question, the files (`open`'s flags,
  Darwin's `struct stat` and `struct dirent`, `fcntl`, `poll`, `select`, `sem_open`), `setjmp`, signals, the
  locale, `strerror`, and the fifteen network calls, refused. Who answers now: 259 the host, 90 the layer, 332
  nothing yet (emulate 41, shim 162, layer 31, stub 98).
- **Names in any letter case.** The game lower-cases the paths it builds (a `Steam` folder becomes `steam`), which
  macOS's file system forgives. The layer's `dw_path` finds a path that is not there as written by looking for
  each missing part under another case. Without it the game finds none of its files on Linux.
- **`sysctl` answers as an Intel Mac** on x86-64 (SSE2 and the rest present, `x86_64`, the CPU's frequency), not as
  the Apple silicon Mac the Mac app runs on: these are the answers the game's code was written against.
- **A survey** (`--survey`): a function with no answer is noted and returns 0, and the run goes on, so one run
  lists what a stage asks for. What follows such a call proves nothing; it is for making the list.
  `--frames N` then calls `GameFrame`. The first frame asks for the Steam library (`SteamAPI_Init`, its
  callbacks and contexts) and CoreAudio's devices; then the renderer.
- **The Steam library** (`shims/steam`, the Mac app's own sources) builds for Linux as `libsteam_api.so` beside the
  program, and the loader binds a `shim` row to the library of its name. Its three tests pass there as on the
  Mac (the vtable slots, the DLC folder, the library's behaviour). The game's interfaces are called straight
  through their vtables, and its callbacks straight back. What it took: `linux/compat`, four headers and one file
  with the macOS functions it calls (`copyfile`, `removefile`, `_NSGetExecutablePath`, the boot time), and one
  `#if defined(__linux__)` in `shims/steam/src/shim.cpp` for where Steam keeps its files. The saves go to
  `steam/` in the port's folder (`RS_NATIVE_HOME`, else `rs-rearmed` under XDG's data folder).
- **With it, three frames run in a survey**, and ask for the display's modes (`CGMainDisplayID`,
  `CGDisplayCopyAllDisplayModes`, CoreFoundation's arrays), CoreAudio's devices, and Cg: the renderer starts.
- **The display's modes and a small CoreFoundation** (`dw_display.c`, `dw_cf.c`): one display whose modes the
  shell will give; strings that read the image's own constant strings as well as the layer's, arrays, UUIDs, the
  locale; IOKit's registry answering that there is no Ethernet interface. The layer has 114 functions and 16
  objects; who answers: 259 the host, 130 the layer, 12 the Steam library, 280 nothing yet (emulate 7: vDSP and
  two matrix helpers; shim 150: Cg 29, OpenGL 105, Bink 16; layer 25: the audio devices and graph; stub 98).
- **The first three frames then stop at two things only**: CoreAudio's devices and `cgCreateContext`, where the
  renderer starts.
- **The renderer's libraries build from their own sources** (`make -C linux gl`, in a distrobox with Mesa's and
  EGL's headers): `libRSOpenGL.so` from `shims/opengl` (the wrapper table, the tracing and checking tools, the
  offscreen contexts) and `libCg.so` from `shims/cg`, unchanged. Under them is one new library,
  `libRSSystemGL.so` (`linux/gl/system_gl.c`): Mesa as the OpenGL backend expects Apple's framework to be. It
  answers CGL over EGL (an offscreen context is an EGL context on Mesa's surfaceless display; the current
  context is whichever EGL context is current), reports Apple's legacy identity (version 2.1, GLSL 1.20, the
  extension list the Metal core answers, with the ARB assembly programs where the driver has them), and has a
  forwarder for each of the table's 144 OpenGL names, since libglvnd does not export every older alias. The
  Mac build's generators make the table from Khronos's headers, put in the form they read
  (`gl/khronos_headers.py`). `linux/compat` gained Apple's OpenGL header names, Mach's clock, and
  `rs_linux.h`, which maps the two places the shared code names a macOS library. No shared source is changed.
- **Their own tests pass on the Bazzite PC's Radeon** (`make -C linux check-gl`): the offscreen context's 52
  checks with every call checked for an OpenGL error, and the Cg library's render test on its `arb` and `glsl`
  backends.
- **The shell** (`src/shell.c`, SDL 3): a window with a compatibility context made through EGL, the frame loop
  (one frame a refresh, or 60 a second where the swap does not wait), keys as macOS key codes with Cocoa's
  characters, the pointer, the wheel, focus, the window's size as the engine's resolution, the display's modes
  for the renderer's list. It stands on the Mac shell's C half (`rsp_engine.c`, `rsp_logic.c`, `rsp_paths.c`,
  `rsp_config.c`) and the app's seam (`seam_platform.c`), compiled as they are against the runtime's `rc.h`,
  `rc_abi.h` and `rc_rt.h` with the meaning they have where nothing is translated (an image address is the
  address; calling the game is a call): at first shadow copies in `linux/direct`, since the runtime's own headers
  with `src/direct.c` (below). So far one thread makes the context, starts the game and
  runs its frames, and the window is never full screen.
- **The audio layer's silent form** (`dw_audio.c`): one output device and the game's graph, its callback called
  on the clock and the sound dropped.
- **The game draws** (2026-11-28): `rs-rearmed --run GAME` goes through the intro (the publisher's logo, the
  brands) to the title screen, "Rocksmith 2014 Edition Remastered, Enter: Begin", and stays there: 3,600
  frames, a minute, with no fault and no import without an answer. Seen through `--picture`, which saves a
  frame as a file; with SDL's offscreen driver the run needs no display. Who answers: 259 the host, 157 the
  layer, 146 the project's libraries, 119 nothing yet (vDSP's 5, Bink's 16, and the 98 stubs).
- **Input works, and the first patches are in** (2026-11-28). `--keys 1300:return` types Enter on the title
  screen from a script. With the game's functions all its own, that opens the Uplay sign-in dialog. With the Mac
  app's `online` override module in place it opens the profiles' menu, over the rehearsal room in 3D.
  - **The module is the Mac app's, compiled as it is**: `overrides/src/online_glue.c`, `overrides/gen/online.c`
    and `shims/game/src/online_stub.cpp`, against the runtime's own headers (`rc.h`, `rc_abi.h`, `rc_rt.h`,
    `rc_ov.h`), which compile on Linux unchanged. `src/direct.c` has the runtime's functions as they are where
    nothing is translated: the slide is zero, `rc_call_guest` and a virtual call are calls, and the adapters
    between the game's functions and native ones do nothing. The seam uses the same headers.
  - **A patch is a jump at a function's entry** (`src/patch.c`): 13 bytes to a stub that puts the CPU's
    registers into an `rc_ctx`, calls the override, and returns its results to the game's caller. The nine
    functions are replaced whole, so no instruction of theirs is moved. This is the first form of
    [X5](#x5-fixes-and-mods)'s patches; hook points and mid points, which run the function's own instructions
    after the native code, still need the moving.
- **The menus go on** (scripted): a profile is made and saved (its `_PRFLDB` file and `LocalProfiles.json`, through
  the Steam library's storage), the auto-save notice, the choice of path with its pictures, the input selection.
  Two faults on the way were threads: the game asks for stacks sized for macOS, and glibc, which takes each
  thread's thread-local storage out of its stack, refused one once more libraries were loaded; the game then
  joined the thread it never got. A thread now has 1 MB at the least, and joining or detaching a handle of zero
  is `ESRCH`, as on macOS.
- **Videos play**: the Bink library builds from `shims/bink/bink_shim.c` as `libBink2.so` (`make -C linux bink`),
  over the same FFmpeg 7.1.2 with the same Bink 2 patch; `linux/bink/build-ffmpeg.sh` reads the version and
  the checksum from the Mac's script. The calibration screen's tutorial video is drawn. (Since 2026-12-10 the game's
  own library plays them, and FFmpeg is gone from the Linux build: [the Log](#log).)
- **Since then** (2026-11-28): songs played (the note highway), full screen, and the built-in fixes at hook points
  ([X5](#x5-fixes-and-mods)).

#### X3. Sound and the guitar

**Sound out works** (2026-11-28). The audio graph's sound goes to a PipeWire stream (`src/audio_pipewire.c`, the
backend of `dw_audio.c`; the silent clock stays for a build or a machine without PipeWire, and `RS_AUDIO=silent`).
The stream asks for the game's buffer, 256 frames at 48,000 Hz, as its latency, and on the Bazzite PC PipeWire
gives it: 256 frames a call, 5.3 ms. The game is asked in buffers of its own size and PipeWire's requests are
met from a small queue between. The intro and the title play (the loudest sample of each five seconds is
logged with `RS_AUDIO_LOG=1`). Not measured yet: the latency end to end, and underruns under load (both since
measured: [the Log](#log), 2026-11-28).

**The Real Tone Cable is heard** (2026-11-28). The inputs are PipeWire's capture devices (`Audio/Source` nodes),
each a CoreAudio device to the game: named as its ALSA card is, which for the cable is "Rocksmith USB Guitar
Adapter", the name the game knows it by (open question 5: answered), with the maker the card's long name has
in front of that ("Hercules") and a model of the name and the USB ids. The game lists them, reads each one's
identifier, channels, name, maker, buffer range, rate and formats, sets a 128-frame buffer, makes an I/O
procedure and starts it; that opens a capture stream on the node asking for 128 frames, and PipeWire gives 128
(2.7 ms) on the Bazzite PC. The game opened the cable and the PC's own analog input, and at the calibration
screen its meter follows the cable. The FFT its note detection runs is `dw_accelerate.c` (vDSP's
`vDSP_fft_zop`, vDSP's scaling; radix 2 then, PFFFT since 2026-12-08). Done since (the Log, 2026-11-28 and 29): devices coming and going while
the game runs, each channel of an interface as an input of its own and the rest of the app's device policy
(`shims/coreaudio`, the `audio` override module), and real-time
scheduling for the game's audio thread.

**The input's level** (2026-11-28, from a player's first calibration on Linux). The game sets a level from 0 to 1
on an input (`volm`), starting a device at 0.375 and raising it during calibration. On the Mac that moves the
cable's own gain. Linux leaves the cable's capture control at its top, +10 dB of a range from -8 to +10, and
with the level not applied the guitar came in 11 dB hotter than the game expects: calibration passed on a soft
strum, and the game reported a sudden change of signal when it ended. Now, as the Mac app has it: the cable's
level is its ALSA capture control, the level being the control's place in its range (`src/audio_alsa.c`; 0.375
is step 14 of 37, -1.2 dB), read back from the hardware; any other input's level is a gain of ours on what is
captured, unity at 0.375 and +24 dB at 1.

[arm64's step 3](details/PLAN.md#3-sound-and-the-guitar) as it is: the audio layer on PipeWire, the FFT, latency measured, here
against the same machine's Proton route as well.

#### X4. Install and play

[arm64's step 4](details/PLAN.md#4-install-and-play-from-a-clean-machine), with Steam at hand: the depot through its console or
`steamcmd`. No build of the game: the install decrypts the image.

**As an AppImage**, as asked. Run untranslated, the program holds none of the game's code: the loader, the Darwin
layer, the shell, the shims and the tools. So unlike a translated app it can be a download, made once, and the
player's part is the game's files from their own Steam. It is built as a folder that runs from wherever it is
(its libraries beside it, nothing installed), and the AppImage is that folder packed; a plain archive of the
same folder would serve a system without FUSE, or one that drops AppImages (none is made yet). The host's C
library, libstdc++, OpenGL driver and PipeWire are used, not carried. On an image-based system such as Bazzite
the build itself happens in a container (distrobox), since the host has no compiler.

**Done (2026-11-28): the setup and the start**, `install/rs_install.py`
([INSTALL.md](INSTALL.md#install-with-the-installer)).
The Mac's install tools run as they are (`tools/play-native/gamefiles.py`: the depot's download with Steam's
steps and progress, the DLC, the copy with its manifest and checks; `tools/steamless/decrypt.py`: the image),
with Linux's answers set from outside, so the Mac's code and its tests are untouched:

- **Steam's files** are where the Mac's are but for the downloads: `steamapps/content` is under the folder the
  client runs in (`steamrt64` on Bazzite 45). Its logs read the same, line for line, so the Mac's progress and
  failure reading works unchanged.
- **A command for the running Steam** is written into its pipe (`~/.steam/steam.pipe`), as `steam`'s own program
  hands on its command line when Steam runs (`'steam' '+download_depot' ...`, a line); the program itself
  (`steam +download_depot ...`, as on the Mac) only where no Steam reads the pipe, as each start of it shows a
  "Starting Steam..." window. The Flatpak's and the Snap's pipes are in their own homes, not yet tried.
- **The DLC.** Steam for Linux installs the Windows archives; the Mac ones are in each DLC's own depot, fetched
  one by one as Learn & Play's are. The list of what the account owns is the ownership ticket on the Mac. Steam
  writes that when a game is started through it, so a Linux machine that never ran the Windows game has none:
  there the list is the apps of the licenses in Steam's package cache that its app info gives the game as their
  parent (`appinfo.vdf`: binary, the keys as numbers into a string table since version 0x29). On the Bazzite PC:
  219 such apps, of which 187 have a depot (the songs) and 32 have none (the packs); all 187 came, in about
  eight minutes.
- **Clones** by `FICLONE`, tried with a real file and not ruled out by the device number first, as the Mac's
  check does: btrfs gives each subvolume its own. 312 files, 7.7 GB, cloned in eight seconds.
- **The start** is the Mac launcher's, in Python: `settings.env` and `options.env`, the copy's `steam.env`, the
  offline keys in `Rocksmith.ini`, the saves seeded from Steam's without `crd`, one game at a time (a lock the
  game's process holds), the output to `logs/last-run.log` (a copy of it where it goes to a terminal or a file),
  the run before's kept as `previous-run.log`, as the Mac's and Learn & Play's are. The setup's and refresh's
  output is in `logs/installer.log` however they run (the window, zenity's, a terminal), the one before kept as
  `previous-installer.log`. Each log starts with the version and the commit built (the package's `BUILD`, which
  `container-build.sh` writes).
- **With no terminal** the setup's progress and Steam's steps are in a window (zenity), and so is what went
  wrong.

**Done (2026-11-28): the packaged build.** `make -C linux appdir` lays the program, its libraries, the setup and
the Mac's tools it uses out as an AppImage's folder (`usr/bin/rs-rearmed` the command, `usr/lib/rs-rearmed` the
program with its libraries beside it, as it looks for them, `usr/share/rs-rearmed` the setup); `make -C linux
appimage` packs it with appimagetool 1.9.1 and the runtime of 2025-11-08, each downloaded once and checked
against its SHA-256. 3.2 MB, nothing of the game in it. On the Bazzite host (not the build's container) it set
the game up in the player's real folder and started it. The build system's SDL 3 is carried, the one library a
system may lack; the system's Python 3 runs the setup. Built on Fedora 45 it needs glibc 2.44, so the one to hand
out is built on an old base: `install/container-build.sh`, in a container of Ubuntu 22.04 with SDL 3 from source
(glibc 2.35; the log, 2026-11-28).

**Done (2026-11-28): the title logo.** The Mac draws the tag with Pillow, numpy, etcpak and a font of macOS's,
none of which a Linux desktop is sure to have. The tag itself is our own artwork and no part of the game, so it
is in the tree as a picture (`tools/loadscreen/tag.png`, which a test holds to what `rearmed.py` draws), and
`tools/loadscreen/logo.py` puts it on the two logo textures with the standard library alone: a PNG reader, DXT5
blocks decoded and encoded (the blocks under the tag only; its encoder is closer to the uncompressed picture
than the Mac build's, 30.7 dB against 27.0), the archive rewritten by `psarc_pack.py`. Four seconds in the
setup or a refresh, and each start links `static.psarc` to it.

**Done (2026-11-28): the installer's window**, `install/rs_gui.py`, after the Mac installer's, in GTK 3
through PyGObject (on the Bazzite host as on most desktops; Tk and the Qt bindings are not). The work is still
`rs_install.py`'s commands, run as a child that writes progress lines, as the Mac installer runs its scripts.
What differs from the Mac's window is what Linux has no use for: no build folder, no renderer choice, no second
game. Settings and switches is the Mac's page from the Mac's lists (`install/rs_settings.py`, which a test holds
to the Swift source: keys, titles, details, groups, defaults), each option with whether the Linux build has it.
The page greyed what was still to do; nothing is greyed now (the guitar input's channel, gain and list, the
frame rate, the window's shape and mode, mods at startup, the file log all came since). `RS_AUDIO_FRAMES` is the
output's buffer asked of PipeWire. Install puts the game in the applications menu. The window takes the Mac
installer's look since 2026-11-29: its proportions, quiet fields, a darker inset log, the sheet's title and
button strip, Advanced as a section that opens.

**The account** a copy plays as: Steam for Linux keeps no ownership tickets in `localconfig.vdf`, and the Mac game
is not installed in it, so the Mac's ways to choose find nothing; the account Steam last signed in
(`loginusers.vdf`, as the offline Steam layer plays as) is taken then, and recorded. Several accounts on one Steam
with no tickets: still that one. **The first Rocksmith's DLC** are not asked of Steam on Linux (the question needs
Valve's library, which Steam for Linux does not ship); Steam's package cache answers, and on the PC it gives what
the Mac's question gave (3 of 141). Not done: a copy on another drive than the home folder; Steam as a Flatpak.

#### X5. Fixes and mods

**Hook points, mid points, edits, the overlay API and the whole fixes module are in, and `rearmed-mods` builds
for Linux and loads** (2026-11-28).

- **A hook point** is a 5-byte jump at the function's entry to a stub near the image (`src/patch.c`). The stub
  makes an `rc_ctx` of the CPU's registers and calls the runtime's own `rc_hook_call`; its `orig` runs the
  function from the context: the argument registers loaded, eight words of stack arguments copied, then the
  instructions the jump covered, moved behind the stubs, and a jump to the rest. The mover reads the few kinds
  of instruction a function starts with (pushes, moves, a stack adjustment, a `call`), corrects a displacement
  from the instruction pointer, and refuses anything else with a line naming the function. All 21 hook points'
  first instructions are of those kinds. The stubs' memory is just past the image, so that 32-bit displacements
  reach both ways; an override's jump is 5 bytes now too.
- **The runtime's `rc_hook.c` and the target's `rc_target.c` are compiled as they are**, and so is the fixes
  module (`overrides/mods`: `mods.c`, `mods_shared.c`, `framerate.c`, `menu_options*.c`, `fftsetup.c`). Its hooks
  register and run: no intro screens (the title is up in 5 seconds for 17), the Auto Save notice skipped, a
  song in `dlc/` counting as owned, the cache overlay's file opening, Player 2's input mode. Nine of the
  eleven functions it replaces are replaced (the keyboard's two, the mouse wheel, the thread priority, the path
  MD5 cache, the JSON-number hash's three, the `.sng` signature check, whose override runs the game's own
  check for other callers through its moved start).
- **A mid point** (a hook before one instruction inside a function) is the same jump, to a stub that steps over
  the 128 bytes a function may use below its stack pointer, saves the flags and every register into an `rc_ctx`,
  calls the runtime's own `rc_mid_call` (`rc_mid.c`, compiled as it is), takes the registers and flags back, and
  goes on: to the moved instruction and then the rest, or to the continuation a hook chose. The mover reads more
  kinds here (compares, branches, calls through memory, SSE arithmetic); a short branch becomes its long form.
  A continuation that lands among the covered instructions goes to the moved copy: `fs_exists` skips the call
  at its point that way. Only a point that has a hook is patched: the fixes' thirteen, all of which go in, and
  with them the two functions of the batched DLC mounting. The module then says: frame rate on at 8 of 8
  points, the Guitarcade Skip Tuner on, 12 options in Adv Display Settings.
- **Where a jump may be written** is not told by the bytes at the site: a branch of the function could land
  inside the five bytes. `linux/check_patch_sites.py` reads each site's whole function with the recompiler's
  disassembler and writes `linux/patch-sites.tsv` (address, bytes covered, yes or no; none of the game's bytes).
  It reads the function as the recompiler does (its discovery, which follows a switch's table), with the
  target's edits in, so an edit's own branches count. Of the 157 sites of the tables (21 hook points, 136 mid
  points) a jump cannot be written at five, all of the Seven-String mod's.
- **A breakpoint is the way in at those five**: the one byte at the point becomes `int3`, and the signal's handler
  goes on at the point's stub with every register as it was. It covers nothing but the instruction itself, so
  what goes to the instructions after it still lands. It costs a signal each time the point is reached (the five
  together: 125 times in the game's first hundred frames); should one prove hot in play, the faster forms are a
  two-byte jump to five free bytes nearby, or the instructions before the point moved as well.
- **An edit** (other instructions in the place of some: 620 on this game, 618 Seven-String's and 2 Plain
  Packages') is written into the loaded code when a mod switches its group on, from the highest address down.
  459 change bytes inside their range and 11 are new instructions that fit it. 150 are longer than their range:
  the new instructions go to a stub, corrected for where they are now, and the range becomes a jump to them;
  where the range is under five bytes (80 of them) the jump covers the instructions after it too, which are
  moved behind the new ones. `linux/patch-edits.tsv` has, for each longer edit, what the jump covers, how many
  instructions hold a distance to correct, and whether a jump can be written at all (it can at all 150; a
  breakpoint is written for a `no`). The program compares its own reading with the table's and checks the
  game's bytes against the edit's check; if one edit of a group cannot be written, those written are taken back
  and the group is refused, as on a game that has not got it. The mid points are written after the mods have
  loaded: one among an edit's bytes moves what the edit left, and one at an instruction an edit's jump covers
  (two of Seven-String's) goes in at the moved copy.
- **The mods themselves** are `rearmed-mods`' to build (its `linux/build.sh`). With Seven-String's edits on and
  no mod behind them the game stops early, as it must: the edits send it to arrays that the mod's hooks fill.
  With the mod, it runs.
- **Three things the build needed**: gcc reads a weak constant's default where it is used when optimizing, so
  `rc_hook.c` is built at `-O0` for the hook points' table to be the one `patch.c` gives; the fixes name the
  C++ allocator as Mach-O writes it (`__Znwm`); and `rc_nofile.h` asks `sysctlbyname` for the open-file limit
  (`linux/compat`).

The built-in fixes and mods are written against the runtime's hook points, mid points and edits. Two ways, decided
here with figures:

- **Patches** (taken): entry jumps for the 21 hook points and the overrides, the 459 in-place edits as byte
  patches, and a plan made at build time for the 136 mid points and the 161 edits that replace a range. First the
  built-in fixes' share (13 mid points), then the mods'.
- **Translate on x86-64 too**: the arm64 mechanism as it is, once arm64's step 1 exists. Measure its speed against
  the original first.

## Questions answered

With the numbers they had in the plan, whose [open questions](details/PLAN.md#open-questions) are the rest.

- **5.** **The cable's name** as ALSA gives it, against the name the game looks for. (Answered: "Rocksmith USB Guitar
  Adapter", the name the game knows it by; [X3](#x3-sound-and-the-guitar).)
- **7.** **Which host first.** Proposed: x86-64 ([above](#two-hosts-one-order)). (Decided 2026-11-28: x86-64.)
- **8.** **On x86-64, patches or translation** for the fixes and mods ([X5](#x5-fixes-and-mods)). (Decided: patches.)
- **9.** **Where the Linux code lives.** Upstream's iPhone port has a folder of its own (`ios/app`, `ios/compat`) and
  compiled-out changes in the shared code. The same here: `linux/` for the build, the loader, the shell and the
  Darwin layer. (So it is, with the docs in `docs/linux`.)
- **10.** **SDL 3, or Wayland and EGL by hand**, for the shell. SDL 3 is proposed: it is the smaller shell and brings X11.
  (Decided on x86-64: SDL 3, `src/shell.c`.)
- **11.** **PipeWire's own API or its JACK face** for the audio layer. (Decided on x86-64: PipeWire's own API,
  `src/audio_pipewire.c`, with JACK a backend of its own beside it, `src/audio_jack.c`.)

## Log

- **2026-11-26.** Branch `port/linux-arm64` from 1.20.0. Read the docs and the sources; wrote `import_census.py`
  with its test and ran it on the pinned image (597 called imports, 84 data, as the thunk report has them);
  classed every import (`darwin-imports.tsv`) from the names, the sources and the call sites in a 1.20.0 build's
  generated C; checked the generated C for arm64 Linux (243 parts, no diagnostics); wrote the findings and this
  plan. Next: step 0's counting switch.
- **2026-11-26, x86-64.** Branch `port/linux-x86_64` on top of the arm64 one. Checked the generated C for x86-64
  Linux (243 parts, no diagnostics, through the runtime's per-lane helpers); read the image's load commands and
  counted its instructions (no system call, segment register or AVX; 4 KB segments; DWARF unwind tables); read the
  harness's loader; counted the edits and mid points by form and the overrides by purpose. Wrote `X86-64.md` (now
  [DESIGN.md](DESIGN.md)) and the x86-64 steps here. Next, if x86-64 goes first: X1's loader and the layer's
  first cut, with a script to run it.
- **2026-11-28.** A Linux build was asked for (issue 18: Bazzite, an AppImage), so x86-64 goes first. Wrote
  `first_run.py` and its test: the image mapped, bound and its initializers run in a Python process, each import
  counted; and `--machine`, the report of what the plan asks of a machine. Run on a Mac in an Intel process:
  3,487 of 3,487 initializers, 16 imports called (11 `same`, 5 with stand-ins); with Linux's rule on the Mac's
  libraries the same; an import with no answer stops it by name. The rune table the script makes for
  `_DefaultRuneLocale` equals macOS's own for all 256 characters, and macOS gives 15 and 47 as the priority range
  of every policy. Next: X0 on a Bazzite machine.
- **2026-11-28, X0 on Bazzite.** A PC with Bazzite 45 (KDE, Wayland; AMD Renoir graphics). With the decrypted image
  copied from the Mac: `import_census.py --check` agrees, `first_run.py` runs 3,487 of 3,487 initializers with the
  same 16 imports and counts as on the Mac, and both tests pass there (the three that need an x86-64 process
  included). The machine's report is in [X0](#x0-the-first-run-with-nothing-built): the address free, a
  compatibility context with all six extensions, PipeWire at 48 kHz. The report's OpenGL question had a mistake
  this run found: asked for no surface type, EGL looks for a window config, which a surfaceless display has not;
  it now asks for none. Not yet tried: `download_depot` in Steam on Linux. Next: X1's loader.
- **2026-11-28, X1.** The loader in C (`linux/src`), the Darwin layer's first cut (`linux/darwin`), a `Makefile`
  and `test_loader.py`, built and run on the Bazzite PC: 3,487 of 3,487 initializers, the 16 imports and counts
  of the first run, the image's unwind tables registered. Two things the run corrected: the decrypted image's
  `__LINKEDIT` ends where its bytes do, not on a page, so the mapping is rounded up; and Darwin's `_RuneLocale`
  is 3,208 bytes (checked against the Mac's own header). The operators new and delete are bound by the ordinary
  table though the image calls them, so a call's pointer is told by its section. Next: X2, which needs the
  game's files on the machine.
- **2026-11-28, the game's start.** The Mac depot downloaded by Steam on the Bazzite PC (`download_depot`; the
  folder is under `steamrt64`, which `first_run.py --machine` now finds; its paths no longer carry the account's
  name where the home folder is a link). Decrypted there: the same image as the Mac's. The layer grew from 9
  functions to 84 in one batch, led by a survey run, and `GameBootstrap` then ran whole on the first try with
  them, once paths were found in any letter case. `GameFrame` stops at the Steam library. Next: the Steam shim.
- **2026-11-28, the Steam library.** `shims/steam` built for Linux from its own sources (`linux/compat` for four
  macOS functions; one Linux branch in `shim.cpp`). Its tests pass on Bazzite. The game's first frames then
  initialize Steam and go on to the display's modes, the audio devices and Cg.
- **2026-11-28, CoreFoundation and the display.** `dw_cf.c` and `dw_display.c`, with their tests. What the first
  frames still ask for and do not get: CoreAudio's devices (two calls) and Cg.
- **2026-11-28, a picture.** A distrobox on the Bazzite PC for the headers. The renderer's libraries and the Cg
  library built from their sources over `libRSSystemGL.so`, their tests passing on the PC's GPU; the shell on
  SDL 3 over the Mac shell's C half and the seam; the audio layer silent. The game then drew its intro and its
  title screen. Two things the runs found: the game asks `pthread_mach_thread_np` for a thread it has not made
  (no port, not a fault), and the renderer needs `__invert_f4`.
- **2026-11-28, the first menu.** Keys from a script; the `online` override module from its own sources with a
  jump at each of its nine functions; the runtime's headers used as they are (the shadow copies in
  `linux/direct` of the step before are gone). Enter on the title screen opens the profiles' menu.
- **2026-11-28, sound.** A profile made by script, and the menus after it. Threads get a stack of 1 MB at the
  least. The graph's sound to PipeWire, which grants the 256 frames asked for.
- **2026-11-28, the cable, videos, the FFT.** With a Real Tone Cable plugged into the Bazzite PC: PipeWire's
  capture devices as the game's inputs, the Bink library over FFmpeg built for Linux, and vDSP's FFT. The
  scripted new-player flow reaches the calibration screen with its video playing and its meter live; 9,900
  frames without a fault. The loader then answers 583 imports, and the 98 left are the stubs.
- **2026-11-28, played.** A player calibrated with the cable on the Bazzite PC: notes are detected. The cable
  was too sensitive and calibration ended with the game's notice of a sudden change: the input's level was not
  applied. It is now (the cable's hardware control; a gain for other inputs). For a first song, the account's
  purchased DLC was copied into the game's `dlc` folder with the list of the DLC it owns in
  `.rearmed/steam_shim.ini`, as the Mac install records it; the Steam library then reports them owned. Getting
  DLC through Steam on Linux is the install's work (X4).
- **2026-11-28, a song, and the first fixes.** The player calibrated again (no notice this time) and played a
  song through headphones: no crackle, the notes detected, the latency at least as good as on Windows by his
  ear. Then hook points in the patch engine, and the fixes module compiled as it is: the intro is skipped.
- **2026-11-28, mid points.** The 13 mid points of the built-in fixes, through the runtime's `rc_mid.c`; the
  table of where a jump can be written, from the recompiler's disassembler. One fault on the way: a
  continuation inside the bytes a jump covers, now sent to the moved copy. The whole fixes module runs.
- **2026-11-28, the setup.** `install/rs_install.py`: the Mac's install tools with Linux's answers. On the
  Bazzite PC a full setup into a test folder: the game found in Steam's download, 187 DLC fetched through the
  running Steam, the copy cloned, the image decrypted, and the game started from that folder to its profile
  screen. (The real folder waits: a game was running, and the setup refuses then.)
- **2026-11-28, a crash in the display settings.** The player opened Visual Settings and the game stopped: the
  fixes' input handlers for those screens hand the game's own handler its eight arguments, and a call into the
  game passed six (`src/direct.c`). Arguments past the sixth now go on the stack, as the convention has them, and
  the runtime's general form (`rc_call_guest_regs`) is there too; `test/call_test.c` checks up to twelve, both
  kinds, the results and the stack's alignment. Checked in the game with scripted keys: both screens open, and
  their rows move and change.
- **2026-11-28, the AppImage.** The packaged build, and the player's first run of it on the Bazzite PC: the
  setup into the real folder (the game found, 312 files cloned, the image decrypted; the DLC had come in the
  test before), then the game.
- **2026-11-28, the title logo.** `tools/loadscreen/logo.py` and `tag.png`; made in the player's copy on the
  Bazzite PC by a refresh, and the title screen shows it.
- **2026-11-28, the installer's window.** `install/rs_gui.py` and `rs_settings.py`; on the Bazzite PC, under a
  display of its own, the window ran an install into a test folder to "RS Re-ARMed is installed", and the
  settings page shows the Mac's switches. `RS_AUDIO_FRAMES` in the audio layer.
- **2026-11-28, the window's switches.** The shell follows the engine's window mode, as the Mac's does (the
  game's Windowed Mode setting; F11 and Alt+Enter turn it over; `RS_FULLSCREEN` forces it), keeps a window to
  16:9 with `RS_WINDOW_ANY_SHAPE=0`, starts frames on its own clock with `RS_FPS`, and hides a resting pointer.
  A frame a refresh is now the display's own rate where the swap does not hold it, not 60: a 144 Hz screen was
  held to 60. `RS_GL_MTENGINE=1` is Mesa's multithreaded OpenGL (`mesa_glthread`), in the place of Apple's.
  Checked without a display for the pacing (600 frames: 20 s at 30, 10 s at the default) and on a virtual X
  display with a window manager for the mode (1600 x 900 full screen, 1280 x 720 as a window).
- **2026-11-28, Adv Display Settings on Linux.** The game's own four rows and three of ours: Frame Rate, Any
  Window Shape, Multithreaded GL Engine. The renderer's choice and Metal's eight rows are not in the Linux list
  (`cache_overlay.py` LINUX_MENU_OPTIONS for the menu's definition; `menu_options_common.c` for the fixes'
  half). A start with a newer program makes the copy's menu overlay again (its tool's hash is kept beside it),
  where the Mac's installer would have. Candidates for rows of their own later, each needing work in the
  renderer's OpenGL backend: anti-aliasing, texture filtering, a render scale.
- **2026-11-28, the guitar input.** The Mac app's policy file (`shims/coreaudio/rs_audio_input.c`) is compiled
  as it is, with `compat`'s CoreAudio names, and the audio layer shows the game its entries: the cable, each
  channel of an interface as an input of one channel ("HX Stomp channel 5"), the rest, ten in all; a device
  whose channel `guitar-input.ini` or `RS_AUDIO_INPUT_CHANNEL` names is one entry of that channel; a gain from
  the same settings; samples kept within -1 and 1. The level of an input that is not the cable is the Mac's rule
  now: a gain of ours that counts once calibration has run with it (`input-level-calibrated` in the home
  folder), and `RS_AUDIO_INPUT_LEVEL=0` leaves it out. An interface is a USB device that plays as well as
  records (PipeWire's sinks tell); a USB microphone is not one. Checked in the layer's test with a made-up
  interface of eight channels; **not yet with a real interface**. `RS_AUDIO_INPUT_TRIM` (the game's own queue
  of input buffers, a hook in the game's code) is not in.
- **2026-11-28, the audio module's game half.** `overrides/src/audio_in.c` and `audio_ring.c` compiled as they
  are (two more functions replaced, a hook on the sound engine's start): the input queue is read without its
  stale buffers (`RS_AUDIO_INPUT_TRIM`), and at the game's audio setting 1 the engine keeps two refills while the
  output's ring has one. The output's buffer is capped at half that ring, as the Mac's module caps it: 128
  frames at setting 1, 256 at the default 4 (seen in a run without sound). The module's third function, the
  engine thread's real-time policy in the device's workgroup, is macOS's; a real-time engine thread here would
  go through PipeWire's own way to one.
- **2026-11-28, mods load.** The Mac app's loader (`runtime/rc_mods.c`, with `.so` for `.dylib` here) runs
  between the hook points and the mid points: a mod's constructor asks for its hooks with the image mapped, and
  the mid points are written for the ones that have a hook by then. The program is linked to offer its functions
  to what it loads. The files a mod serves (`runtime/rc_file.c`, with glibc's `fopencookie` for `funopen` and
  Linux's structure fields) are behind the layer's nine file functions, the same nine the Mac's thunks send
  there; `RS_FILE_LOG=1` logs what is served. A test mod (`test/mods/test_mod.c`) is loaded from the mods
  folder, its hook runs around the game's frame, its provider is asked for the game's files and adds a name to
  the dlc folder's listing. Not in: edit groups (`rc_edit_enable`), refused with a log line for now. On this host an
  edit is bytes to change in the loaded code. Of the game's 620 (618 Seven-String's, 2 Plain Packages'): 470
  change bytes in place or fit their range; 70 are longer and their range holds a jump to a detour; 80 are
  longer in a range under five bytes, so the detour takes the next instructions too (5 of those run into
  another edit's range, to be made one detour); 3 lie under a mid point's jump (in-place ones, to be applied
  before the mid points are written). No branch lands inside any of the ranges. With the 5 mid points a jump
  cannot be written at ([patch-sites.tsv](../../linux/patch-sites.tsv), all Seven-String's), that is the work
  Seven-String needs here; Plain Packages needs its two edits.
- **2026-11-28, edit groups and the last five mid points.** `rc_edit_enable` writes a group into the game's code
  (`src/patch.c`), and a mid point where no jump can be written has a breakpoint. `check_patch_sites.py` now reads
  each function with the recompiler's own discovery and makes `patch-edits.tsv` beside `patch-sites.tsv`;
  `gen_edits.py` makes the build's table from `edits.map` and it. On the PC: all 620 edits written with a test mod
  that switches both groups on, the program's reading of the 150 longer ones agreeing with the table's; all 136 mid
  points hooked by a function that changes nothing (five by a breakpoint) and the game starting as it does
  without; and the forms one by one on code of the test's own (`test/patch_test.c`, in `make check`). What is
  left for a mod of `rearmed-mods` is its own build: a `.so` from its sources, and whatever of macOS it uses.
- **2026-11-28, the overlay API.** A mod draws over the game's frame through `shims/include/rs_overlay.h`, which
  the Mac shell's `rsp_overlay.c` implements on OpenGL with only calls the game makes too. It is compiled into the
  program as it is (two Apple names of calls mapped to the standard ones) and run by `src/shell.c` after the
  game's frame, before the frame is shown or saved. The test mod draws a square and an image and reads the frame
  back: the colours it drew, in the saved picture as well. Not there: the render API (`rs_render.h`), which is the
  Metal renderer's on the Mac; a mod finds it absent, as on the Mac's OpenGL renderer.
- **2026-11-28, rearmed-mods on Linux, and 1.21.0.** The mods library builds from its own sources as
  `rearmed-mods.so` (its repository's `linux/`: AES and SHA-256 for CommonCrypto, Mach's memory calls, the
  overlay's text with FreeType). Everything it asks of the program was there but the overlay API (above) and one
  thing a translated build has for nothing: **the image is writable**. The fixes and the mods change constants
  among the code's (`__TEXT`'s `__const`), which on the Mac is data like the rest of the image; the loader now
  maps every segment writable as well as what the file asks. The port was merged up to upstream 1.21.0, which
  rearmed-mods 0.20.0 is made for (new mid points, the edit groups `seven_line`, more names): the tables made
  again (186 sites, the same five by a breakpoint; 153 longer edits). On the PC, with Seven-String Guitar and
  Plain Packages on: 623 edits written, 165 mid points hooked, and the game through the title, the profiles and
  the main menu into Learn a Song's list, where with the edits and no mod it stopped at the first guitar. A
  volume key reaches the volume mod, which reads the game's mixer and draws its line of text over the frame. A
  fault outside the game's code is reported with its library and function now. Not there: the mods written
  against a Mac framework (Sunlight, Secondary Monitor, Override Input Volume), the ones that need the Metal
  renderer's render API (note and highway colours), the helpers that are Mac programs (Song Stems, Tone Host),
  and the mods' settings app.
- **2026-11-28, the Pro Audio profile and a lean input queue.** `latency_test.py --interface` sends clicks
  through the same cable loop, the game hearing the loop's left channel and its left output muted, so that each
  start of the game can be measured without a player. Clicks read about 2 ms more than plucks (a click's edge is
  sharp; a pluck's is not), so the figures below are a little above the ones further down. Each is a separate
  start of the game:

  | Linux, audio engine setting 1, PipeWire at 128 frames | from the interface's input to its output |
  |---|---|
  | the interface's default profile | 27.1, 28.2, 29.0, 29.0, 30.2 ms |
  | the default profile, `RS_AUDIO_INPUT_LEAN=1` | 26.1 ms, three starts of three |
  | the Pro Audio profile | 25.4 ms, five starts of five |
  | the Pro Audio profile, `RS_AUDIO_INPUT_LEAN=1` | **22.7 ms**, eight starts of eight |

  On the default profile PipeWire drives the interface's input and output as two devices, each on its own timer,
  and where the two fall against each other is set again at each start: the 23.8 ms below was a good start of
  that lottery. On Pro Audio the two share one clock, so every start is the same; one pluck run for each profile
  could not show it. The lean queue keeps no spare slot of guitar input (2.7 ms), and waits up to 0.8 ms for a
  buffer due in that time; without the wait it read the queue empty hundreds of times a start. A
  64-frame output buffer (`RS_AUDIO_FRAMES=64`) took nothing more off on Pro Audio. A player's three quarters of
  an hour of songs on Pro Audio with the lean queue: no empty reads in the queue's log, nothing heard.
- **2026-11-28, the latency a player hears, with a cable, on both systems.** `tools/latency/loop_test.py`: a cable
  from an output of the interface to a spare input, the guitar on another input, and the interface records the
  pluck beside the game's sound through one converter. The same mixer (a 12-channel USB one), the same cable, the
  game in its Tone Designer, audio engine setting 1:

  | | from the string to the game's sound |
  |---|---|
  | The Mac edition (Apple silicon, macOS) | 22.9 ms (22.0 to 24.1 of ten plucks); 38 ms at setting 4 |
  | Linux (Bazzite, PipeWire at 128 frames, the interface's default profile) | 23.8 ms (23.1 to 26.0 of eleven) |
  | Linux, the interface's Pro Audio profile | 23.3 ms (21.9 to 25.0 of nine) |

  The two are within a millisecond (but see the entry above on the default profile), and the estimate below (15.6 ms through the game and 8 by PipeWire's figures)
  was right. The first Linux run said 35.7 ms, and the 12 more were not the port's: the USB audio driver still
  had a switch set from finding out why this mixer was silent (`quirk_flags`, PLAYBACK_FIRST, which has the driver
  send its whole queue of output packets ahead of the sound: up to 12 ms that stays in front of everything). A
  click sent round the cable through a bare PipeWire link showed it (22.9 ms a trip at 128 frames with the
  switch, 13.9 without), and a restart cleared it. Worth knowing for anyone who tries that switch on a device
  with implicit feedback.
- **2026-11-28, the latency measured.** `latency_test.py` runs a second, windowless copy of the game on a copy of
  the player's folder, between two made-up PipeWire devices (a loopback pair as its input, a null sink as its
  output), takes it into the Tone Designer with scripted keys, plays clicks into the input and records what the
  game hears beside what it plays on one clock. On the PC, at audio engine setting 1 (the output 128 frames a
  call, the ring 256) and PipeWire at 128 frames: **15.6 ms** from the input to the output, the same for every
  click (15.6 to 15.8 of twelve, three runs). PipeWire's own figures for the interface (a buffer and 64 frames
  each way) add 8 ms: 23.6 ms, and the converters and USB besides, which nothing in the machine can see. No
  layer between the game and the sound system is in that: the game's CoreAudio calls are PipeWire streams. Two
  switches came with it, for a test's devices: `RS_AUDIO_ONLY_INPUT` (the one input listed) and
  `RS_AUDIO_OUTPUT_NODE` (the output's node; PipeWire's `PIPEWIRE_NODE` sends the inputs' streams there too,
  which had the game hearing itself). Not tried: smaller buffers than 128, and the same measure on the Mac.
- **2026-11-28, the AppImage on an old base.** `install/container-build.sh` builds the packaged edition in a
  container of Ubuntu 22.04 (`install/Containerfile`: gcc 11, glibc 2.35, PipeWire 0.3.48's headers, SDL 3.4.20
  from its source with Wayland and X11). The result asks for glibc 2.35 at most, and for the C++ library of gcc
  11. What the old system showed: PipeWire's buffer had no `requested` field yet (read by its place now, where
  the library that runs has it); and glibc's `exp10` was not exact before 2.39, so `__exp10` is `pow(10, x)`, as
  Apple's compiler means it (the layer's test caught 10 to the 3rd a hair off a thousand). The build's tests
  pass in the container, the setup's on its Python 3.10; on the Bazzite host the AppImage's `status` runs, and
  the program from that build goes through the menus into the Tone Designer with the same 15.6 ms from input to
  output. Not tried: a desktop that old with a display and a graphics driver (a container has neither).
- **2026-11-28, a real interface.** A mixer with a 12-channel USB input (TC-Helicon Blender) on the Bazzite PC:
  the game lists "Blender channel 1" to "channel 10" and opens them, 128 frames each. An input may have up to 32
  channels now (it was eight; the layer's buffer for what the game hears is the entry's own, not a thread's).
  The device itself needed help below the game: it sends no audio until it is sent the standard request that
  sets its sampling frequency, which Linux's USB audio driver leaves out for a device that already reports the
  rate; found with the kernel's USB monitor and by asking the device directly. That is the system's to fix (a
  request at plug-in, or a quirk in the kernel's driver), not the port's.
- **2026-11-29, inputs that come and go.** The game asks to be told when the system's device list changes and
  reads it again then; the layer took the request and never answered. Now the PipeWire backend counts the audio
  nodes that appear and go (a registry listener of its own), a watcher in the layer looks at that count while
  the game listens, counts the entries again, and calls the game's listener when the list is another. An entry
  whose device went while it was open has its capture ended, and a capture is not moved to another device.
  In the layer's test: a made-up interface pulled out while its input runs. With PipeWire: a virtual input made
  to appear while the game ran, and the game was told. Not tried by hand: a cable plugged in and pulled out.
- **2026-11-29, the engine thread real-time.** The audio module's third function, the sound engine's thread,
  which the Mac runs real-time in the output device's workgroup: here the layer calls the audio backend as that
  thread starts (`dw_thread_special`), and the backend asks for round robin at 20 as PipeWire's own threads have
  it: the scheduler itself where the user's limits allow, else the desktop's portal, else RTKit, over D-Bus with
  the system's own library (PipeWire's helper for this serves only threads it made). `RS_AUDIO_RT=0`: an
  ordinary thread, as the original. Seen granted where PipeWire's own threads are; in a session RTKit turns
  away (a remote login) both stay ordinary. To do: the game's ten inputs are ten PipeWire loops, each with a
  real-time thread of its own, of the 25 RTKit gives a user; one loop for all streams would do.
- **2026-11-28 and 29, the three mods of a Mac framework, and a colour grade.** Override Input Volume runs the
  Mac's source as it is: its Core Audio calls reach the program's own layer (exported as `dw_AudioObject…`), so
  it sees the inputs by the game's names and sets the level the game's calibration sets. Secondary Monitor moves
  SDL's window: full screen goes to the chosen screen, a window moves there on X11 (Wayland places windows
  itself). Sunlight hands its colour cube to the shell, which grades the shown frame after the overlay
  (`src/picture_grade.c`, `rs_picture_grade`: the frame copied to a texture and drawn back through a 3D one, the
  game's state written back; the overlay's own OpenGL keeps to the game's calls, for the Mac's Metal core, and a
  3D texture is not one of them). Checked in the game on a copy of the player's folder: the input kept at 40%, full
  screen sent to the screen at 0, 0, the main menu lifted by Sunlight's bright and back as it was with its key.
- **2026-11-29, the installer.** Its window follows the Mac installer's look (see [X4](#x4-install-and-play));
  `rs_gui.py` asks for GTK 3's Gdk itself, as PyGObject 3.58 otherwise loads Gdk 4 first when the window is
  started on its own. The account a copy plays as comes from `loginusers.vdf` where Steam for Linux has nothing
  else, and the setup says plainly that Steam is not asked about the first Rocksmith's DLC on Linux.
- **2026-11-29, exclusive mode.** As the Windows game's ExclusiveMode: with `RS_AUDIO_EXCLUSIVE=1` (the installer's
  Exclusive mode) or `ExclusiveMode=1` in Rocksmith.ini, the sound cards the game uses are opened through ALSA for
  it alone (`src/audio_exclusive.c`), taken from WirePlumber by the D-Bus device reservation and given back when the
  game ends. The output's period is the game's frames, two of them in the card's buffer. Measured through the
  12-channel mixer and its cable loop (`latency_test.py --exclusive`: the game's backend clicks and records, the card
  being the game's): at 64 frames 22.0 to 25.3 ms over four starts, as through PipeWire on the Pro Audio profile
  (20.0 to 22.7); at 128 frames 28.0 to 29.7, two whole periods in the card where PipeWire keeps about one. So on
  Linux exclusive mode is the Windows game's feature, not a quicker path than Pro Audio; it may be one where the
  desktop puts more in the way (SteamOS's loopback devices, a default profile's separate clocks). Tried and left out:
  periods of half the game's buffer (the output ran dry all along), and the card's input read on the output's
  thread, as JACK does (the delay then varied from click to click).
- **2026-11-29, supersampling.** The render scale goes up to 200% on Linux too, as on the Mac (the shared
  `rsp_scale.h`, merged from the Mac's change): above 100% the game's framebuffer 0 is a texture of ours at the
  render size with a depth and stencil buffer (`gl/picture_gl.c`: `rs_system_gl_screen`, bound wherever the game
  binds 0, the game told 0 when it asks), and the shell scales it down to the window before the overlay
  (`src/upscale.c`, the Mac's `rsm_downscale_fs` in GLSL: each pixel the mean of its footprint in linear light). The
  shell's passes, the mods' overlay and the colour grade draw to the window itself, the texture held back while
  they do (`rs_system_gl_screen_hold`). MSAA's twins follow the render size. On the Bazzite PC's Radeon (Ryzen 5
  PRO 4650GE), 1920 x 1080, the Tone Designer at 60 frames a second: the GPU busy 36% at 100%, 72% at 150% (2880 x
  1620) and 99% at 200% (3840 x 2160); its pictures show the edges' steps gone at 150% and the fine textures kept.
  `test_loader.py`'s picture tests pass at 200% and 50%, the test mod's overlay read back from the window.
- **2026-11-29, sharpening.** `RS_METAL_SHARPEN` (the installer's Sharpening, and its row in Adv Display
  Settings, at once through `rsp_live_switch`): the shown frame sharpened after any scaling and before the overlay
  (`src/upscale.c`, the Mac's `rsm_sharpen_fs` in GLSL: each pixel moved away from its four neighbours' mean by the
  percent / 200, kept within their range). At 100% on the Bazzite PC, 1080p: 6 points more of the GPU's time, the
  edges and lettering visibly harder.
- **2026-11-29, full resolution.** `RS_METAL_RETINA=1` (the Mac's Full Retina; the installer's and Adv Display
  Settings' Full Resolution, from the next start): on a desktop scaled above 100% the window asks for every pixel of
  the screen (SDL's high pixel density), the game is told the window's size in pixels, and the pointer's points are
  turned into them. Off, as before: the desktop enlarges the game's points. The upscaling row stays the render
  scale's alone. Checked on a virtual KWin screen at 200% (its own settings folder): a 1280 x 720 window drew at
  1280 x 674 off and 2560 x 1348 on. Not yet checked: the pointer on a real scaled desktop.
- **2026-11-29, every sound system.** A desktop on PulseAudio had a silent game with no inputs (the program was linked
  to PipeWire and found no daemon). Now each sound server's backend is a module beside the program
  (`libRSAudioPipeWire.so`, `libRSAudioJack.so`, `libRSAudioPulse.so`, each linked to its server's library alone), and
  `src/audio_select.c` takes the installer's Sound system (`RS_AUDIO_BACKEND`), else the first that answers of
  PipeWire (only where it has sound), JACK (at 48,000 Hz) and PulseAudio, else ALSA itself, the cards opened as
  exclusive mode opens them with ALSA's own device list. On the Bazzite PC, the latency test's made-up devices at 64
  frames: PipeWire 15.6 ms; PulseAudio (PipeWire's service) 31.6 ms, with the input queue's room for its 256-frame
  fragments (no empty reads); JACK (PipeWire's JACK library) and ALSA ran the game with sound and inputs. Not yet run
  on a PulseAudio daemon or a jackd server: the first is a player's Arch PC.
- **2026-11-30, a Steam Deck.** SteamOS 3.9 (PipeWire 1.6.8, clock.min-quantum 256, a loopback in front of every
  input, and no Pro Audio profile for a 12-channel USB mixer) with the mixer and a loop cable: 37.5 ms as SteamOS
  ships, 33.9 to 36.2 without the loopback, 29.2 at a minimum quantum of 128, 26.5 at 64; exclusive mode 30.2 at 128
  frames and 24.5 at 64. Found there: the device watch and the game listed the inputs at once and PipeWire crashed in
  its listing (the listings take turns now); `latency_test.py` needs the copy's profile in Direct Connect
  (`InputMode` 3, `DirectConnectDefaultInput` the device's name), as its made-up and named devices are no cable.
- **2026-12-01, exclusive mode on the Deck and on PulseAudio.** The game's end could hang in D-Bus (a blocking
  release of the card's name while the answering thread read the same connection): the two take turns now. The
  mixer's input, whose buffer the kernel ties to its output's (implicit feedback), overran with two periods: the
  output now has eight periods' room and keeps two queued (27.9 ms at 128 frames, no dropout in the test), and one
  more after a dropout. On an Arch desktop with a PulseAudio daemon: its record stream refused twelve channels
  without a channel map, and exclusive mode played on the computer's own card (an interface must be a USB card now).
  A newer Steam there keeps its app info in `appcache/appinfo/appinfo_00.vdf` to `_ff.vdf` (version 0x2a), and the
  setup found no DLC until it read them. The log has the guitar's loudest sample each second and each dropout's
  time. Seen, not yet understood: a blank second before the main menu's room, a cabinet texture missing on the Deck
  and the Arch desktop, and once a crash of the Deck's PipeWire daemon.
- **2026-12-08, upstream 1.22.0, and what a release asks for.** Merged 1.22.0 (13 new hook and mid points, each
  found and patched). The network guard is in the program now (`tools/ws8/netguard/netguard_linux.c`, the Mac's
  rules from `netguard_rules.h`): its `connect`, name lookups and `system` win over the C library's for every mod,
  and it logs to `logs/netguard.log` as the Mac's does; `make check` has a mod-like library try what the Mac's test
  tries (14 refusals). The logs are written on every run, the run before kept; the AppImage carries FFmpeg's licence
  and its build leaves FFmpeg's source beside it; an account Steam won't give the Mac depot is told that Learn &
  Play can't be used yet. Each frame now starts black, as the game's own drawView starts it on the Mac (a clear
  through the renderer's library before the game's frame, after supersampling's start). Tried against the blank
  second before the main menu's room: offscreen, with and without the clear, every fifth frame from the start to
  the room shows none (the profile's loading panel goes straight into the room's fade), so it is not shown fixed;
  it may want a real display, where the profile's settings could change the window as they load. What the clear
  did change offscreen: a frame drawn smaller than the window (a scripted `--size`) no longer has the buffer's old
  contents around it.
- **2026-12-08, the song list against the Mac's.** The Bazzite PC's copy and the Mac's have the same 1,987 archives
  (names and sizes), an identical `songs.psarc`, and the same three of the first Rocksmith's DLC owned
  (`RS_STEAM_OWNED`). Their `RS_STEAM_DLC` differ (220 AppIDs against 188, the Mac's all in the PC's), which changes
  nothing shown: during a mount the built-in CDLC signature skip has every archive of `dlc/` count as owned, whatever
  AppID it carries. The AppImage of this branch, offscreen, mounted the 1,987 and listed 2,089: 62 of the game's own
  songs, 52 of the first Rocksmith, the 3 of its DLC owned, 1,301 from archives without the custom song toolkit's
  mark (official DLC), 668 from archives with it, and 3 keys that both kinds give. The Mac listed 2,090: the same
  keys and one more, Nine Inch Nails' HYPERPOWER!, a custom song. Its one arrangement, a Lead, has the ID of another
  custom song's Lead (the same band's Only, which also has a Bass). The game keeps one arrangement an ID: of two
  archives that give it, the one later in the folder's listing keeps it (the DLC install step takes the list from its
  end, so that one is mounted first). The listing is the host's, unsorted (`rc_file_readdir`, `dw_readdir`): APFS's
  on the Mac, where Only comes first, and on the PC the order the files were written in, where HYPERPOWER! comes
  first. Recomputed from every archive's manifests, the shared IDs account for the whole difference. They also hide
  one song on both, Linkin Park's Given Up, whose two arrangements share their IDs with Somewhere I Belong's. And two
  custom songs give the same song key (TheDownwardSpiral: Hurt and March of the Pigs), so one of them is listed:
  Hurt on the PC, March of the Pigs on the Steam Deck. As far as the code shows this is not a port bug: the port hands
  the game the folder's names in the host's order, and what is kept is the game's own doing (not checked with the
  original game under Rosetta, nor in Learn & Play). New IDs for one song of a pair should end the clash (not tried).
  Known issues in INSTALL.md. The Steam Deck, given the same 1,987 archives, mounted them all and listed 2,088: one of
  the game's own songs fewer (Sabaka's Monochromic). Its own copy of the profile, last written on 2026-12-02, doesn't
  show that song. With a copy of the PC's profile it listed the PC's 2,089, the same keys from the same sources.
- **2026-12-08, vDSP's FFT by PFFFT** (new in 1.23.0). The layer's `vDSP_fft_zop` was a plain radix-2 transform in C;
  it is now PFFFT's (Julien Pommier's, FFTPACK's licence, `linux/third_party/pffft` as it is, its notice in
  THIRD_PARTY_NOTICES.md, which the AppImage carries), not FFTW, whose GPL the project's MIT licence can't take.
  Measured alone, a call with its copies is 5 to 6 times as fast: 8,192 points in 22.6 us on the Bazzite PC and
  42.0 us on the Steam Deck, against 136.9 and 238.2 ([PERFORMANCE.md](details/PERFORMANCE.md#where-the-cpu-goes)). The
  layer test checks it against a DFT in doubles, forward and inverse, with a stride and the output over the input,
  and the radix-2 path below 16 points the same way (which, as the old code was, did not allow the output over the
  input: fixed). One PFFFT setup a size serves the run, as the game makes new vDSP setups for each song and destroys
  none. In the game (offscreen, a copy of the PC's home, no mods): at the tuner, a 110 Hz tone into a made-up input
  named as the Real Tone Cable gave `vDSP_fft_zop: 4096 points, by PFFFT` and "Loosen the String!" on the low E at
  +507 cents, as the radix-2 build gave on the same run ([TESTING.md](TESTING.md#unattended-runs)). Not played with
  a guitar yet. The Mac edition has Apple's Accelerate and Learn & Play an FFT of its own, so neither has a
  counterpart.
- **2026-12-08, vForce by libmvec** (new in 1.23.0). The game calls vForce's `vcosf` and `vpowf` tens of thousands of
  times a second at the tuner (13.9 and 3.6 million calls in 6,000 frames); the layer did each as four calls of
  `cosf` and `powf`. They are glibc's vector functions now (libmvec, a part of glibc on x86-64): 4 to 5 times and 1.5
  times as fast, within 2 and 0.6 units in the last place of double precision (the layer test holds them to vForce's
  4). The Mac has Accelerate's vForce itself, so there is no counterpart.
- **2026-12-08, zlib-ng and AES-NI** (new in 1.23.0). Two more of the native library swaps. The game's zlib (its own
  zlib 1.2, plain C) is answered by zlib-ng 2.3.3, through the Mac's `zlib` override module, all eight functions;
  built static from its release (checked against its SHA-256, which matches Fedora's record of the same file), its
  names `rs_z_*` and kept out of the program's exported names. Its AES (the game's Crypto++ has no AES-NI) by the
  processor's instructions, through four functions of the Mac's `crypto` module: a new path of
  `shims/game/src/crypto_aes.c`, for x86-64 Linux alone. The new `linux/test/crypto_test.c` runs the shared crypto
  cases and every block of 49 archives through the game's functions and the replacements: 140,848 checks the same.
  Inflating is 1.9 times as fast, AES-CTR 5 and CFB 7. Mounting the library did not change measurably. In the game
  (offscreen, a copy of the PC's home): the tuner read the 110 Hz tone as before (+507 cents), and the song started,
  played and was heard. No mod names these functions (the other projects' mods checked).
  FFmpeg's x86 assembly, also on the list, was tried and left out: no difference to the Bink decoder
  ([PERFORMANCE.md](details/PERFORMANCE.md#opportunities-by-expected-payoff)). The Mac's rewrites are these same modules; its
  AES is the reference algorithm, and ARMv8's AES instructions are recorded as open work in its plan.
- **2026-12-08, the engine's render in the output's callback** (new in 1.23.0), a trial, off by default. The engine's
  thread (`ak_lengine_thread`) is Linux's own now, as the Mac's is (`linux/src/audio_glue.c`): as the game has it, and
  with `RS_AUDIO_LOG=1` each five seconds' renders timed. With `RS_AUDIO_ONE_CALLBACK=1` the render is made in the
  output's callback (`dw_audio_before_render`, every backend), so a block is made when it is needed rather than a period
  ahead. Through the game on made-up devices at 128 frames: 15.7 ms to 13.0, and with the lean input queue 13.0 to 10.3,
  a render about 0.1 ms of the 2.67 ms period ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). `latency_test.py
  --cable` names its input as the cable, for a profile on the cable. Through the interface on Pro Audio it took nothing
  off (22.7 ms either way), which was put down to the game's input and output being two streams that PipeWire runs side
  by side; the entry below has the cause, PipeWire's fill of the interface's output, and a period off with a rule. Then
  measured inside the game (`RS_AUDIO_EDGE_TRACE`): what the engine reads had come 0.1 ms before, and the game's share,
  8 to 14 ms, is Wwise's blocks of 256 frames and about one block more of its own, which one refill a voice does not
  change. One PipeWire node for the output and the inputs (`pw_filter`) was tried and taken out: 22.7 ms as before, and
  the desktop's volume for the game lost. What is left at 128 frames is PipeWire's and the interface's
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). The Mac and Learn & Play have the same thread, and have it as open
  work in their plans.
- **2026-12-08, steady latency for USB audio** (new in 1.23.0). The render in the output's callback came out 20.1 ms
  through the Blender in some starts and 22.7 in most, and the streams alone 10.1 or 12.8: in a slow start PipeWire
  keeps a period more queued for the interface's output (the kernel's `delay` for it, 384 to 496 frames against 288 to
  352), which on Pro Audio, where PipeWire drives a card by its interrupts, stays where the start put it. Measured
  inside the game first (a capture of what the engine read and wrote, not kept): the engine holds 366 frames from its
  read of the input to its write of the output in every start, a block of 256 and 110 more, so the variation is not the
  game's. A rule for WirePlumber 0.5 that drives USB nodes by PipeWire's timer with USB's batch handling off
  (`api.alsa.disable-tsched = false`, `api.alsa.disable-batch = true`) put every start at the fast figure: the streams
  alone 10.1 ms in 7 of 7, the game with the render in the callback 20.1 in 5 of 5, on the engine's thread 22.7. The
  timer alone gave 11.5 ms; the card's periods, the callbacks' order and the streams' buffers changed nothing; 64
  frames gave the game 18.7 to 20.1 ms with errors and dropped clicks. The installer's Settings and switches has the
  rule as **Steady latency for USB audio** (`RS_AUDIO_USB_STEADY`, off by default): saved on, it writes the rule to
  `~/.config/wireplumber/wireplumber.conf.d/51-rs-rearmed-usb-audio.conf` and restarts WirePlumber, saved off it takes
  it away, and an older WirePlumber, or none, is said rather than written for (`install/rs_settings.py`,
  `apply_usb_rule`). With the rule in place a start renders in the output's callback, unless `RS_AUDIO_ONE_CALLBACK` is
  set. `latency_test.py --hears PART` has the game hear another input than the interface's channel, such as the Real
  Tone Cable fed from one of the interface's outputs. Through the cable with the rule, put on and taken off by the
  installer's code: 21.0 ms in the callback (2 starts) and 23.0 on the thread, against 23.0 and 23.7 without it; in
  the callback the lean queue held two slots of the cable's sound, the cable being a clock of its own
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). Not tried: the Steam Deck, other interfaces, a played session. The
  Mac and Learn & Play have no PipeWire; nothing to carry over.
- **2026-12-08, the Steam Deck with steady latency** (new in 1.23.0). The Blender and its loop on the Deck, with the
  container's AppImage of 7d6746e run from a copy (`latency_test.py --program`, a home of copies and links: the Deck's
  ext4 has no clones), the lean queue: as SteamOS ships 38.5 ms on the engine's thread and 34.1 in the callback; at a
  minimum quantum of 128, 29.5 and 23.8 to 26.8; with the installer's rule as well, 23.8 and 21.1 to 22.1; with the rule
  at SteamOS's 256, 25.5. Through the Real Tone Cable (`--hears`): 37.9 and 32.5 as SteamOS ships, 24.5 in the callback
  with the rule at 256, 25.5 and 22.2 to 23.2 with it at 128, where the cable's input ran empty for the engine 1 to 8
  times a run in the callback. No dropout, and PipeWire counted no errors on the USB nodes or their loopbacks. The
  Deck's profiles drive the mixer by PipeWire's timer already, so there the rule's part is USB's batch handling, which
  it turns off. The rule was put on and taken off by the installer's code, and the Deck left at SteamOS's minimum
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). The AppImage's build had stopped at RS_AUDIO_EDGE_TRACE's newer
  PipeWire calls, which Ubuntu 22.04 lacks (7d6746e); the checks every change runs use the system's PipeWire, so the
  container's build is the only one to catch that.
- **2026-12-08, the render API on OpenGL** (new in 1.23.0). rearmed-mods' note and highway colours need the render API
  (`shims/include/rs_render.h`), which was the Metal core's alone. It is on the OpenGL path now: `gl/render_gl.c`, in
  `libRSSystemGL.so`, keeps the rules, finds a texture's rule at its upload by the hash of the same bytes the Metal
  core hashes (with the same function, now shared: `shims/opengl/src/rs_hash.h`), and at a draw with that texture bound
  skips the draw or binds a texture of its own with the mod's pixels to that unit, then puts the game's binding back
  ([DESIGN.md](DESIGN.md#renderer)). libRSOpenGL's `rs_render_*` take these on its OpenGL backend, and the program
  offers them to the mods, as the renderer's library is loaded to itself. `check-gl` runs the offscreen test's render
  API cases on OpenGL (82 checks), with what the API must leave as it was: the binding, the active unit, the
  pixel-store state and the unpack buffer, which Mesa's `glPopClientAttrib` does not put back. In the game
  ([TESTING.md](TESTING.md#unattended-runs)) all five of rearmed-mods' palettes were found by their Mac hashes, and
  the pictures show the test mod's turning notes and rearmed-mods' note and highway colours. The first run had the
  test mod's colours on the full-screen background as well: the Cg library's OpenGL calls went to the system's
  `libOpenGL` (the program has it for the overlay, and the program's libraries are searched before a library's own),
  passing the renderer by, so its record of what was bound to each unit was stale and the swap put the wrong texture
  back. The Cg library is now loaded with its own libraries first (`RTLD_DEEPBIND`, `src/imports.c`), and its calls
  reach the renderer as on the Mac; the renderer's record of the program in use and `RS_GL_CHECK`'s checks had missed
  them too. Not checked: the gutters' colour, which no draw of the run used, and Mesa's `glthread`. The Mac's OpenGL
  renderer still has no render API; the same rules would go in front of Apple's OpenGL ([its plan](../mac/PLAN.md)).
- **2026-12-08, the render asked of the engine's thread** (new in 1.23.0). Played on the Steam Deck with the render in
  the output's callback, the sound broke up for a few seconds at a song's start: a render there took 31 ms, and in the
  callback it held PipeWire's cycle that long, the input and every stream with it. The callback now asks the engine's
  thread (`ak_lengine_thread`) for the render and waits three quarters of its period at most, and does not ask while a
  render is still going: a slow render costs the output the periods it lasts, not PipeWire's cycle. Wwise's ring keeps
  its one writer. `RS_AUDIO_TEST_STALL=MS[,SECONDS]` holds a render to try it ([TESTING.md](TESTING.md#measured-runs)).
  On made-up devices with the lean queue: 10.3 ms as before, and with a render held 30 ms every five seconds the output
  went on without it each time, 13.0 ms against the engine's thread's 15.7 held the same way
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). Then played on the Deck, about 15 minutes of songs through the
  Blender: the slowest render 2.2 ms, the output without 2 blocks in all, no dropout. Early in the session the lean
  queue ran empty a few times and kept its spare slot for the rest of it (the guitar's sound 3.6 ms old when read,
  against 1.5 before): about 2 ms that a played start can still lose. The Mac and Learn & Play render on
  the engine's thread, as the game does; their plans' entries for the render in the callback say to ask it of the thread.
- **2026-12-08, PipeWire's minimum buffer lowered while playing** (new in 1.23.0). SteamOS keeps PipeWire's minimum
  quantum at 256 frames, so the game's 128 runs at 256 and the Deck measured 25.5 ms against 21.1 at 128; lowering it
  took `pw-metadata` in a terminal before each session. **Lower PipeWire's minimum buffer while playing**
  (`RS_AUDIO_MIN_QUANTUM`, off by default) in Settings and switches does it: a start where the minimum is above the
  game's buffer (`RS_AUDIO_FRAMES`, at most 128 a step of `LatencyBuffer`, as `dw_audio.c` works it out) sets it to the
  game's through PipeWire's settings metadata, and a helper started before the game's program waits on its process and
  puts the minimum back when it ends, unless it was set again meanwhile (`install/rs_install.py`, `lower_quantum`,
  `restore_quantum`). The log says both. Played on the Deck in the session above: lowered from 256 to 128 at the
  start, 256 again after. The first start from Game Mode left it at 128: the helper loaded `rs_settings` only once the
  game had ended, and the AppImage Steam started had taken its mount (the helper's folder) away by then. It loads it
  before it waits now, and a test runs it from a copy that is deleted while it waits. INSTALL.md has the settings of that session under "On a Steam Deck". The Mac and Learn &
  Play have no PipeWire; nothing to carry over.
- **2026-12-08, a start from Steam as a non-Steam game** (new in 1.23.0). Added to Steam and started in the Steam
  Deck's Game Mode, the game asked for a new profile: Steam gives such a program the shortcut's number as
  `SteamAppId` (3688439090 there), and the offline Steam layer took it for the game's, so the saves, the stats and the
  appmanifest were looked for under `steam/<account>/3688439090/`, empty. A shortcut's number has the top bit set,
  which no Steam app's has; the layer now passes it over and keeps 221680 (`shims/steam/src/shim.cpp`, `load_config`),
  and its tests run once more as a shortcut starts them (`make check-steam`, the Mac's `make test`): with the layer as
  it was, four checks fail. Shared: the Mac edition and Learn & Play have the same layer, and a player who added
  either app to Steam as a non-Steam game had the same; their tests (the Mac's `make test`, `win-x86`'s) were not run
  here. The rest of Game Mode is being tried: Steam's overlay in `LD_PRELOAD` (its 32-bit library is refused by the
  64-bit program, six harmless lines in the log), the window through gamescope's X11, the controls.
- **2026-12-08, sound in Game Mode** (new in 1.23.0). Played in the Deck's Game Mode with the settings of "On a Steam
  Deck", the sound dropped out, more than on the desktop; Steam's overlay, the game's logs, a fixed GPU clock, tearing
  and a fixed memory clock made no difference. A thread at the game's audio priority (round-robin 20 from rtkit),
  woken every 2.67 ms (`systemd-run --user`: rtkit refuses an SSH session), woke 1 to 4 ms late 2 to 8 times a minute
  in Game Mode and never on the desktop. A kernel trace (`trace-cmd`, scheduler and workqueue events) found each late
  wake-up inside the Wi-Fi driver's work (`rtw88_8822ce`: `rtw_tx_work`, `rtw_c2h_work`), which keeps a processor
  for 1.4 to 3.7 ms without preemption; Wi-Fi power management is on in SteamOS (`wifi.powersave=3`), and Steam's
  library keeps the network busy in Game Mode. With power management off (`iw dev wlan0 set power_save off`), 3
  minutes in Game Mode woke no later than 0.35 ms. Steam's developer switch Enable Wi-Fi Power Management, off, has
  steamos-manager write `wifi.powersave=2` into NetworkManager's settings
  (`/etc/NetworkManager/conf.d/99-valve-wifi-backend.conf`), which last. With it off, the song that had dropped out
  played in Game Mode without a glitch.
  INSTALL.md says so under "On a Steam Deck", with the performance overlay: gamescope gives MangoHud a configuration
  that hides it (`no_display`), so `RS_METAL_HUD` shows nothing there and Steam's overlay is the one to use. Also
  found, on the desktop: with rearmed-mods 7860095's highway colours (Custom Highway Colors, Rainbow Notes and
  Strings) and Prevent Buggy Tones on, the sound dropped out; with them off it played clean. Prevent Buggy Tones
  never acted in that run, so the colours are the likelier; not narrowed down further, and rearmed-mods' to look at.
  Nothing to carry over: the Mac and Learn & Play have neither this driver nor gamescope.
- **2026-12-08, Wi-Fi power saving off while playing** (new in 1.23.0). A switch in Settings and switches
  (`RS_WIFI_POWER_SAVE_OFF`, off by default) for a player who keeps power saving on otherwise: a start where
  steamos-manager has it on switches it off through steamos-manager's service on the session's bus, as Steam's
  developer setting does, without root, and a helper switches it on again when the game ends, unless it was switched
  on meanwhile (`rs_install.py`: `wifi_awake`, `restore_wifi`; the wait is the PipeWire helper's, `wait_for_game`).
  Without steamos-manager, or with power saving off already, the log says so and nothing changes. It applies on the
  desktop as in Game Mode: the cause is the driver's, and Game Mode only made it busier. Tried on the Deck with its
  steamos-manager, from a stand-in for the game: off at the start, on again at its end. Then played in Game Mode from
  the AppImage of e0f31fc, with Steam's setting on: off through the songs, which played clean, and on again (and
  PipeWire's minimum back to 256) once the game had ended.
  The installer's tests run the helper with a stand-in for `busctl`, from a copy deleted while it waits as the
  PipeWire helper's do. The Mac and Learn & Play have no steamos-manager; nothing to carry over.
- **2026-12-08, the Performance overlay on NVIDIA** (new in 1.23.0). On the Arch desktop (an RTX 2080 Ti, NVIDIA's open
  kernel module 595.71.05, X11) the main menu hitched about once a second. Not the mods (`RS_LOAD_MODS=0`), the frame
  pacing (`RS_FPS=144`) or NVIDIA's queue of frames (`__GL_MaxFramesAllowed=1`); gone with the overlay off
  (`RS_METAL_HUD=0`), and with it on without MangoHud's GPU readings (`MANGOHUD_CONFIG=gpu_stats=0`): MangoHud reads an
  NVIDIA GPU's load, clocks and temperature through NVML at each of its samples, and the game's frame waited for it.
  With NVIDIA's driver loaded (`/proc/driver/nvidia/version`) the launcher now starts MangoHud with
  `MANGOHUD_CONFIG=read_cfg,gpu_stats=0` (the player's own MangoHud.conf, without the GPU's readings; MangoHud's
  `read_cfg` reads the file first and the variable's options over it), unless `MANGOHUD_CONFIG` is set, which the log
  then says (`rs_install.py`, `hud_settings`). Then played there with the launcher's setting and the
  overlay on, without the hitch. The Mac edition and Learn & Play show Metal's overlay; nothing to carry over.
- **2026-12-08, the Arch desktop's delay** (new in 1.23.0). Measured for the first time, as the player plays there: the
  Blender in exclusive mode at 128 frames, the card list from ALSA (`RS_AUDIO_BACKEND=alsa`, the PulseAudio daemon's
  own path not being used), Lower guitar latency and the render in the output's callback on. 24.0 ms from the
  interface's input to its output (23.8 to 24.0 over twelve clicks), against 28.0 to 29.7 ms on the Bazzite PC in
  exclusive mode at 128 before the render moved into the callback; at 64 frames 20.0 ms (19.9 to 20.1), as low as
  PipeWire's Pro Audio path with both of the installer's latency switches on the Bazzite PC, with the input running
  over once (its eight periods' room, 10.7 ms, gone) a second after the clicks. Then played there at 64: songs
  without a dropout, and no output run dry or input run over in the log. At 32 frames, the launcher's least, 18.0 ms
  (18.0 over twelve clicks): each halving took three periods off, so the three figures are 16 ms and three periods,
  and below 32 little is left to gain from the period. Not played at 32.
- **2026-12-08, exclusive mode's own choice of card** (new in 1.23.0). With no audio interface plugged in and
  `RS_AUDIO_EXCLUSIVE_OUTPUT` empty, exclusive mode plays on the first card that plays and is no display's. On the Arch
  desktop that was card 0, ALSA's loopback card (snd-aloop), whose sound comes back on its own capture side and reaches
  no speaker. That card and the dummy card are passed over now, by the names their drivers give their PCM
  ("Loopback PCM", "Dummy PCM"; `audio_exclusive.c`, `first_playing_card`). Built and `make check` on the Bazzite PC,
  which has no loopback card: not run with one. Run from the installed AppImage, unpacked, on a
  home of copies and links (the game's archives linked), with `latency_test.py --interface Blender --exclusive`, which
  now names the game's input by the interface's part of the name, so that ALSA's list has it.
- **2026-12-08, the settings page tidied** (new in 1.23.0). The page had grown paragraphs under Linux's own options
  and those in Linux's words, up to 600 characters each, and a few switches took half the window. Each option now has
  one line of at most 100 characters, what it is for and whether to use it (`rs_settings.LINUX_BRIEF`), and an ⓘ
  after it with the whole description: on hover as a tooltip, and at a click or a touch in a bubble with the option's
  key and file (`rs_gui.py`, `info`). The ⓘ is drawn by the style sheet, the themes' information icons being
  different things (one a light bulb). The switches tried for less delay or a lighter picture are shown in their
  groups, not under Advanced (`LINUX_NOT_ADVANCED`: ALSA output, Calibration boost, Lower guitar latency, Drop stale
  guitar input, Real-time audio thread; Render scale, Texture filtering, Low-latency presentation, Multithreaded GL
  engine), and a group has an order of its own (`LINUX_ORDER`: the sound system and its buffers, the guitar's input,
  then what steadies the sound). The Mac's lists, which a test holds to the Swift source, are as they were.
  Multithreaded GL engine's description says that NVIDIA's driver, not being Mesa, ignores it. The names' column is
  measured again when Advanced opens, where a long name could be cut. Drawn in the rs-dev container under `xvfb-run`
  (`--page settings`, `advanced`, and the new `info`); not yet opened on a desktop or the Deck. The Mac's and Learn &
  Play's sheet: [Next work](PLAN.md#next-work).
- **2026-12-09, against the Windows game under Proton.** On the Bazzite PC, the route outside sources give Linux
  players for the Windows game, on PipeWire with no JACK: GE-Proton 11 with `PROTON_USE_WOW64=1` (Valve's Proton 11
  ignores the variable), RS_ASIO 0.7.5 beside the game (its output and first input on PipeASIO's first channel, the
  other inputs and the microphone off) and PipeASIO 1.10.0 built from source with its 32-bit half for WoW64 and
  registered in the game's prefix through umu-run, at a fixed buffer, linked to the mixer's Pro Audio ports; the game's
  `LatencyBuffer` from 4 to 1, `ExclusiveMode` and `Win32UltraLowLatencyMode` already on. It found PipeASIO and took the
  guitar from it at once. This edition as it is played there: PipeWire, the lean input queue, the render in the
  output's callback, `LatencyBuffer=1`. Plucks for 45 s with each, from the string to the game's sound: 21.4 ms
  against 27.1 ms at 128 frames, 17.9 ms against 20.5 ms at 64 ([PERFORMANCE.md](details/PERFORMANCE.md#against-rosetta)),
  the Windows game's stream at 64 counting 15 errors. A first take of this edition's at 128 gave 21.1 ms. On the way,
  `loop_test.py` took an effects unit's output on channel 9, the guitar 3.2 ms late, for the game's sound, and could
  not read the cable's channel at about 240 at its loudest: the figures are its reading of copies with that channel
  eight times louder, but for the Windows game at 128, which it read as recorded ([Next work](PLAN.md#next-work)).
- **2026-12-09, Song Stems on Linux** (rearmed-mods' fork, `port/linux-stems`; not released). The mod's helper,
  `rs-stems`, was a Mac program (Core ML on the Neural Engine, AAC for its cache); it builds for Linux now from the
  same sources, with Demucs exported to ONNX and run by ONNX Runtime on the CPU, an Opus cache, the lowest priority,
  and a network filter of its own, as a program the mod starts is outside this program's guard. The Re-ARMed Mods
  AppImage carries it and installs it into the home's `stems/`. A song of 5:50 separates in about three minutes on
  the Bazzite PC (four threads), its first 30 s in about 20 s; the Steam Deck (two threads) gives the same output to
  the byte, which is Demucs' own to 59 dB. Its peak is about 3 GB while it separates. Not yet played with in a game.
- **2026-12-09, Song Stems played, and on an NVIDIA GPU** (rearmed-mods' fork, `port/linux-stems`; not released).
  On the Bazzite PC the part's level worked once a song was separated, but while it separated the whole sound
  dropped out every few seconds and the frame times were uneven. The helper's threads, at the idle priority, still
  shared cores with the game's real-time threads: about 50 dropouts of the game's stream in 6 minutes, and the
  game's CPU time a third higher. While it separates, the helper now keeps to one cache group of the CPU and moves
  the game's real-time threads (its parent's) to the other, and gives them their CPUs back after: one dropout in 7
  minutes. The part goes out only once the separation is 20 s ahead, rather than in and out while it is barely
  ahead. Alone, the 6-core APU separates 1.7 to 1.9 times faster than the song whatever the threads (3, 4 or 6);
  while the game plays, about as fast as the song, so a first play there mostly keeps its part. On an NVIDIA GPU
  the helper separates a song of 6:04 in 9.6 s, its first 30 s in 2.5 s (the Arch desktop's RTX 2080 Ti, CUDA 13,
  2.9 GB of its memory, 16 s of CPU time; that PC's CPU took 120 s), 81 dB from the CPU's output. It takes ONNX
  Runtime's GPU package from the helper's `gpu/`, which `gpu.sh` fills from Microsoft's release, and the system's CUDA
  and cuDNN (Arch's `cuda` and `cudnn`: 13.5 and 9.29), or with `--download` NVIDIA's own copies of the CUDA runtime,
  cuBLAS, cuRAND and cuDNN from its packages on PyPI, in `gpu/nvidia/`, so the system needs only the driver. A PyTorch
  install's CUDA 12.6 won't do: ONNX Runtime 1.32's CUDA 12 build calls functions of CUDA 12.8. The settings app
  runs `gpu.sh` from Song Stems' settings (Set Up GPU where `nvidia-smi` finds a card, Download NVIDIA's Copies when
  the system's CUDA won't do, Remove), with what it says in a box under them. Not yet played in a game on the GPU.
- **2026-12-09, Ctrl reaches the game** (new in 1.23.0). At the main menu Ctrl opens Path/Input, and on Linux it did
  nothing, since the shell's first keys: its table had no modifier keys. The Mac's shell passes a modifier on from
  `flagsChanged:`, only while Control is down, as a key-down of the key's code with no character
  (`rsp_flags_changed_forwards`); the Linux shell now does the same with the Mac's rule, Super as Command and Alt as
  Option, and a held modifier doesn't repeat. A run on the Bazzite PC with the script's new `ctrl`
  (`--keys 1300:return,1700:return,2300:ctrl`) went from the main menu to PATH/INPUT. The Mac's key table in its
  INSTALL now lists CTRL too, which has always worked there.
- **2026-12-09, the shared code on the Mac.** Before the branch goes to `main`, the review's musts: upstream/main
  merged (no Known issues in the notes, `publish.sh` as the owner), `next.md` and the Mac and Learn & Play plans given
  the changes that reach them, and the Mac app built from the merged branch in a worktree of its own, with warnings as
  errors. `check.py --since upstream/main`: 24 suites passed. In the game on the Mac, from the installer's new Lower
  guitar latency row: the queue as in [For the maintainer](details/PLAN.md#for-the-maintainer); rearmed-mods 0.19.0 loaded, with its
  highway colours and Rainbow Notes on (the render API's rules by `rs_hash`), the profile found, the network guard
  blocking; and a start on the OpenGL renderer.
- **2026-12-10, two of the review's shoulds in the sound** (new in 1.23.0). The audio graph's buffers for the game's
  callbacks (256 KB) were thread-local, so every thread of the process had a copy taken out of its stack; they are now
  the graph's, made as it starts. The program's thread-local storage went from 0x40210 bytes to 0x210. They were what
  the 1 MB minimum stack was for: the game asks for 64 KB to 512 KB, and without the minimum the earlier build had a
  128 KB stack refused and crashed at the start, where this one started every thread at the game's size and ran the
  latency test's route. The minimum stays, as how deep the host's libraries go on those stacks is not measured. And
  the lean queue's wait for a late slot ends by the clock (`audio_in.c`, shared with the Mac): it counted 40 µs naps,
  each about 90 µs on a thread that is not real-time, and its 0.8 ms at 128 frames took 2.0. On the Bazzite PC, made-up
  devices, the lean queue at 128 frames, over SSH (where RTKit refused, so the Wwise thread was an ordinary one with
  50 µs of timer slack): 13.0 ms through the game on the engine's thread, 10.3 ms with the render asked by the output's
  callback, as on 2026-12-08; the queue at 1.5 to 2.0 slots with its trims crossfaded, and each wait that ended with
  nothing 0.81 to 0.83 ms (four in about 25 s of one start, none in another start of the earlier build, whose waits
  that found their slot ran to 1.6 ms). The Bazzite PC's profile seems to be on Direct Connect now: `latency_test.py`
  answered no click with `--cable`, and twelve without.
- **2026-12-10, the videos by the game's own Bink library** (new in 1.23.0). The review's should: the AppImage carried
  an FFmpeg with an unmerged Bink 2 patch, and a release FFmpeg's source beside it, to play what the game's own library
  plays. Now `linux/src/loader.c` loads RAD's `libBink2Macx64.dylib` from beside the image before the image's binds:
  one Mach-O reader for both, the library mapped where there is room and rebased by dyld's rebase opcodes, its exports
  from its symbol table, its segments read-only or read-execute as the file asks. Its 49 imports are answered from the
  same table (`linux/bink-imports.tsv` has the ten the image lacks: `lseek`, `pthread_cond_timedwait_relative_np` and
  `thread_policy_set`, new in the layer, and AudioQueue's seven, left unanswered: RAD's own sound output, which the
  game doesn't use). `import_census.py --library` checks the library against both tables; RAD's library is stripped,
  so a lazy bind is what makes an import a call there. A new class, `game`, has the 16 Bink rows. On the Bazzite PC,
  a copy of its home with rearmed-mods: the start copied the library from the Mac game's folder, `the Bink library's
  imports: 49 (48 called), 39 of them the image's too`, and Attaching Your Strap's video played whole, 960 frames, its
  sound in the null sink's recording (-35 dB against the menu's -70). The intro's logos turned out not to be Bink: the
  same pictures with the library and without, and no Bink call. Without the library the game's calls of it answer 0
  and it goes on without its videos, until it opens one: it then ends (seen 2026-12-21). `make check`, the loader's
  tests (with a made-up library: a rebase, an export, its own import, a fault placed in it), the census's and the
  setup's passed there.
- **2026-12-10, the calls that change a folder find names in any case** (new in 1.23.0). `mkdir`, `rename`, `unlink`,
  `remove` and `chdir` were `same` rows, the C library's own, while `open`, `fopen`, `stat` and `opendir` went through
  the layer's case lookup: a path the game wrote in another case than the one on disk would have made a second folder
  beside the first, or failed to rename or delete (the pre-merge review; not seen in a game). They are the layer's now
  (`darwin/dw_file.c`, `adapt` rows), through `dw_path`: each part that is there found whatever its case, a new name
  kept as written in the folder found for it, and a new name there in another case taken as that one, as the Mac's
  file system does (`mkdir` says it exists, `rename` replaces it). The game imports no `rmdir`. The layer's test makes,
  renames, removes and changes into folders by names in other cases.
- **2026-12-10, Wi-Fi power saving left off by a run that ended badly** (new in 1.23.0). steamos-manager keeps Wi-Fi
  power saving in NetworkManager's settings, so a run whose helper never switched it on again (the battery ran out,
  the session was killed) left it off for good, which costs a Deck's battery (the pre-merge review). A start that
  switches it off now leaves a mark in the home (`logs/wifi-power-save-off`) that the helper takes away once power
  saving is on again; a later start that finds the mark, with no game running, switches it on again if it is still
  off and says it was "left off by an earlier run", or, where the switch is still on, keeps it off for its own run and
  starts its own helper (`install/rs_install.py`: `wifi_awake`, `restore_wifi`). The option's description says so. The
  tests stand in for steamos-manager, as the others do; the machines' own setting was not touched.
- **2026-12-10, a release's scope knows Linux** (new in 1.23.0). `tools/release/scope.py` had no Linux edition: a
  change to the shared code the program compiles (the input queue, the runtime's files, mods and mid points, the Steam
  layer, the renderer, the guard) called for no Linux build and no Linux game run, only the `linux` suite, whose
  Python tests build nothing off Linux (the pre-merge review). Now Linux is the third edition: `linux/` reaches it
  alone (the setup a run, the C tests a build), and each file of the other editions that `linux/Makefile` compiles or
  reads as it is reaches it beside the Mac edition, with "Linux's build" (the AppImage's `make check`: `linux.sh`, the
  Release workflow's Linux job) and "Linux's run" (an unattended run). `check.py`, which can't make either on a Mac,
  lists them as owed, and `checks.json` carries them into the release commit's Checked paragraph (`bump.py`). The
  release tools' test reads `linux/Makefile` and fails on a file of the other editions it names without such a rule.
  On this branch, since `upstream/main`: all three editions, their builds and their runs.
- **2026-12-10, the project's own pages name Linux as an edition** (new in 1.23.0). `AGENTS.md` and `README.md` said
  Linux was a branch, so an agent's rules for "the other edition" and a player's comparison left it out (the
  pre-merge review). `AGENTS.md` now has three editions: Linux's column in its table, what Linux shares (the
  recompiler's runtime, the renderer's OpenGL path, the guitar input, the Steam layer, every built-in fix, the
  game-file copy, the Mac target) and its guard, the rules for every change written for all three, and under the
  projects that build on this one what a mod meets on Linux (the home, `.so` mods, the process `rs-rearmed`, `rc_slide`
  0, no `game-dir` or `libnetguard.dylib`, `rs_picture_grade`), with rearmed-mods' fork to check; its Building and
  Testing have `make -C linux all`, `check`, `check-gl` and the Python tests. `README.md` has the edition in its
  opening, a Linux column in "Mac, Windows and Linux compared" (each row from this plan, INSTALL.md and TESTING.md:
  what was played marked as tested, the rest as present or not there), a Known issue, and Linux's links beside the
  others; `docs/release/README.md`, the `/release` skill and `bump.py`'s help say every edition where they said both.
- **2026-12-10, a mid point's hook after the start is refused** (new in 1.23.0). A mid point is written into the
  game's code once the mods have loaded, and only where it has a hook by then (`rsl_install_mids`), so a hook added
  later was taken and never run, with nothing said. `rsl_install_mids` now tells the runtime the points are written
  (`rc_mids_fix`, `rc_mid.c`), and from then `rc_mid_add_name` refuses a hook with a log line (`too late, the mid
  points are written`). The Mac and Learn & Play never call it: a translated point reads its hooks each time, and
  takes a late one as before (the hooks test, `tools/ws7/recomp/test/hooks`, checks both). `rc_mid.h` now says, for
  every edition, that a mod adds a mid point's hook in its constructor, a comment only. Every `rc_mid_add_name` of
  rearmed-mods (the Mac's and the Linux fork's) and of the built-in fixes is in a constructor: nothing refused.
- **2026-12-10, the network guard's system-call filter** (new in 1.23.0). The guard's forms of the C library's calls,
  as the Mac's, can't see a raw system call, the resolver's own code, or a program the game or a mod starts. `main.c`
  now sets a seccomp filter (`rs_netguard_filter`, `netguard_linux.c`; the families in `netguard_rules.h`) before the
  image and any mod load, on every thread, and every program started from the game keeps it: no socket but unix and
  netlink (loopback IP refused too), `io_uring_setup` answering `ENOSYS`, another ABI's call refused; nothing is
  killed. It sets `no_new_privs`. The netguard test checks it in a child process. On the Bazzite PC, a copy of the
  player's home with rearmed-mods 0.21.0 (Seven-String Guitar, Plain Packages, Non-Stop Play's timer, Song Stems and
  Discord on), MangoHud, the sound to a null sink: from the main menu into a song, played to frame 4,800. The game's
  process had the filter (`Seccomp: 2`, `NoNewPrivs: 1` in its `status`) and 8 sockets, none of IP; the Song Stems
  helper the mod started had the game's filter and its own (`Seccomp_filters: 2`) and connected; PipeWire took the
  sound and gave the input; `netguard.log` had the two start lines and no refusal. `rs_install.py`'s helpers are
  started before the filter and haven't got it. Not run: `RS_NETGUARD=log`, Steam's overlay in a game (its library
  makes unix sockets only), a sound server or display over TCP.
- **2026-12-10, the game's code read and run only** (new in 1.23.0). The loader mapped every segment writable as well
  as what the file asks, for the whole run (rearmed-mods on Linux, 2026-11-28), so the game's code was writable and
  executable throughout. Nothing writes an instruction once the game runs: what writes into `__TEXT` then is
  rearmed-mods' Non-Stop Play timer, its limit in `__const`; Seven-String's bass table goes there from its
  constructor, and the program's own writes (overrides, hook points, edits, mid points) are all at the start. Now
  `rsl_protect_code`, after the mid points: the pages of the sections of instructions are read-execute (5,095), every
  other page of a segment the file runs read-write and not run (the header, `__const`, `__cstring`, the unwind
  tables, `__LINKEDIT`), the patches' stubs read-execute, and the patch engine refuses a write after. In the run
  above: the image's code alone `r-xp` in its `maps`, the rest `rw-p`, the stubs `r-xp`; `Non-Stop Play timer:
  10.00 s` (its limit at image +0x13ed448, written as the game ran); Seven-String's 619 edits and 178 mid points
  written before, the song played, no fault. `make -C linux check` and `test_loader.py` (the test mod reads the
  protections and writes a constant of `__const`) passed. The Mac and Learn & Play translate the code: their image is
  data, and stays writable.
- **2026-12-10, the ALSA output chosen from a list, a monitor's too** (new in 1.23.0). On the Arch desktop, exclusive
  mode to the monitor's speakers had no sound whatever the ALSA output said: the game opened a card's device 0 alone
  (`plughw:N,0`), and a graphics card's sound has none, its outputs being devices 3, 7, 8 and on, one for each HDMI or
  DisplayPort connector. `RS_AUDIO_EXCLUSIVE_OUTPUT` now takes an output after the card (`NVidia,3`, or ALSA's
  `hw:1,3`), a card by its id first (`Generic` is card 0, not card 1's `Generic_1`), and a card with no device 0 named
  alone plays on the output whose jack control says a monitor is connected (`HDMI/DP,pcm=N Jack`), else its first, with
  a line in the log either way. The installer's ALSA output is a list of the outputs this computer has, from
  `/proc/asound` (not the loopback and dummy cards) by short names: a monitor's with the monitor's name from its ELD
  ("DELL U2720Q (HDMI 1)"), a USB device's by its name, one with nothing connected marked "(disconnected)" and last; a
  value it doesn't find stays in the list. On the Bazzite PC (an HDMI card with nothing connected, devices 3, 7 and 8,
  and an analog card): `Generic` played on device 3 with the log's line, `Generic,7`, `hw:0,8` and `Generic_1` opened
  what they name, `NVidia` went through PipeWire with "no card"; the page listed the four outputs. On the Arch desktop,
  whose monitor has speakers on the graphics card's HDMI, the list showed its outputs and exclusive mode played through
  the monitor. The Mac and Learn & Play have no ALSA: their output is the system's.
- **2026-12-10, the pre-merge review's nits** (new in 1.23.0). A processor without SSSE3, which the game's code uses
  (with SSE3, and nothing newer), is told so by the setup, each start and the program, where it had a SIGILL report: an
  AMD Phenom or Athlon II, an Intel Pentium 4. The home's folders are made with their parents, and a line says when they
  can't be. Of two names in one folder that differ in case alone, the lookup finds the first in byte order, not
  whichever the folder lists first. The output's copy to a terminal never waits for one that has stopped reading, so no
  thread of the game, the sound's included, waits on it: the review's case was PipeWire's callbacks writing to the log;
  the shared input queue's lines and the edge trace come from the sound's threads too, and all of them write to a pipe
  whose reader no longer waits. `make check` runs the setup's, the import table's and the first run's Python tests, so
  the AppImage's build runs them under Ubuntu 22.04's Python 3.10 (105, 16 and 7 passed there and on Fedora's 3.14). The
  build's base image is pinned by its digest. A literal address's lookup stays refused, the shared rule's comment says
  why, and `dw_audio.c`'s header says the backends play the sound. Output device buffer says at least 32 frames, as
  every edition takes, and the settings' Linux descriptions are shorter and plainer. On the Bazzite PC: `make check` and
  the container's build passed; a home under a missing folder was made, one that can't be was said.
- **2026-12-10, Linux in what a release says** (new in 1.23.0). The release's texts named the Mac and Learn & Play
  alone: the notes' What's new had no entry for the edition, their Install section said the release held only the
  installer, and the issue template asked a Linux player for the macOS version and the Mac model. Now `next.md` has
  the edition's entry for players (the Mac game on x86-64 Linux, an AppImage for glibc 2.35 and up set up from the
  player's Steam, with the Mac edition's fixes, switches and folders; Mac song archives alone; no Learn & Play and
  nothing of Metal's; mods as Linux builds released on their own) and one for mods' authors (what a mod finds
  different), and the shared entries name the editions they reach. `install.md` has the AppImage's steps
  (`RS_Re-ARMed-{version}-x86_64.AppImage`, the name `linux.sh` gives it, made executable and opened) and its update
  beside the installer's. The template asks for the edition, and on Linux for the distribution, the desktop and
  Wayland or X11, the graphics card and driver, the sound system and Exclusive mode, and how the game was started,
  with the logs in `~/.local/share/rs-rearmed/logs/`. README.md's and INSTALL.md's Known issues say that the PC
  archives (`*_p.psarc`) are not read, and README.md's that ToneHost has no Linux helper. The `/release` skill no
  longer lists FFmpeg's source among the Linux files. `bump.py --notes` gave the notes as a player reads them (the
  AppImage's name and the Linux guide's link at the version's tag), `bump.py --dry-run` found the template's example
  version, and the release tools' tests passed. What the release itself still changes is in [Next work](PLAN.md#next-work).
- **2026-12-10, the blank second and the cabinet, looked at again** (new in 1.23.0). Offscreen on the Bazzite PC, a
  run from a cold disk cache (the home's files dropped from it with `posix_fadvise`) and one from a warm one show the
  same frames: Loading profile, then for some 50 frames the room's bare wall, bright, then the amps dropping in and the
  camera turning to the menu. So the room's textures are not late from the disk. A colour texture the game makes with
  no data, filled with zeros or with large values before the game draws into it, changed nothing; the game's render
  targets are made with data. The cabinet: the main menu shows the amp of the profile's tone, and the Deck's profile
  shows a two-cabinet stack whose stands look open from the front; given that profile, the Bazzite PC draws them the
  same, so it is not the driver (the Deck's Van Gogh, the PC's Renoir). The same with culling off, with the Cg layer's
  GLSL translation (`RS_CG_BACKEND=glsl`, the Mac's path) in place of Mesa's ARB programs, and the game is given the
  same list of extensions as on the Mac (none dropped by Mesa), so it loads its textures the same way. Neither is
  compared with the Mac edition yet: the Mac game with that amp shows whether the stands are open there too, and its
  first second after Loading profile whether the bare wall is the game's own.
- **2026-12-10, a seven-string chart played** (new in 1.23.0). On the Arch desktop (NVIDIA's driver), with
  rearmed-mods' Linux build and Seven-String Guitar and Plain Packages on: a seven-string chart from RS Extended
  Range, which comes as a PC archive (`_rsxr_p.psarc`, its own `PSXR` format, not encrypted), converted to the Mac's
  (`_rsxr_m.psarc`) by RS Convert, is listed in Learn a Song and plays. RS Convert renames the archive's PC paths to
  the Mac's (`songs/bin/generic` to `macos`, `audio/windows` to `mac`) and leaves the charts and the sound as they
  were; the PC archive only renamed does not play. So the Linux edition takes 7-string charts as the Mac edition does,
  in a Mac archive, and the comparison in README.md says so.
- **2026-12-10, two issues that are not the port's** (new in 1.23.0). The main menu's open stands under a two-cabinet
  stack are the game's own model: the Mac edition, with the same amp, shows the same open rack. The TC-Helicon
  Blender's silence until it is sent its sampling rate is the device's and Linux's USB audio driver's, as the issue
  said: it is nothing the game or the port does, so it is no longer one of the [Open issues](PLAN.md#open-issues) or of
  INSTALL.md's Known issues.
- **2026-12-10, the blank second, found and fixed** (new in 1.23.0). On the Steam Deck's own screen in Game Mode,
  recorded ([TESTING.md](TESTING.md#by-hand-and-with-computer-use)), about one start in three showed it, with Mesa's
  multithreaded OpenGL on or off (2 of 6 off): as the main menu's room fades in, while the game enumerates its
  downloadable content, the room is flat white or flat black for about two seconds, the smoke and the menu drawn over
  it as usual. libRSOpenGL's frame tracer on those frames (an experiment: the shell doesn't end the tracer's frames)
  showed the programs that light the room given parameters that fade in from a starting value, `s·(1 − t) + t` as the
  fade `t` goes from 0 to 1, and `s` was 3.4e17 frame after frame (or below zero, for black). The game never writes
  it. macOS's allocator hands back a block of up to 32 KiB zeroed (it zeroes a tiny or small block when it is freed;
  measured on macOS 26, a larger one keeps what it held), so on the Mac the fade starts from 0; glibc hands back what
  the block last held, at any size. The Darwin layer now zeroes `malloc`, what `realloc` grows a block by, and
  `operator new` and `new[]` up to 32 KiB ([DESIGN.md](DESIGN.md#platform)). Eight starts on the Deck's screen with
  it showed none. Offscreen runs had not shown it (2026-12-08), presumably as the block held another value there. Not
  checked: whether the bright bare wall that offscreen runs show after Loading profile (the blank second looked at
  again, above) was the same.
- **2026-12-10, the archives mounted at 16 ms a frame** (new in 1.23.0). The DLC mounting's budget, 50 ms a frame as
  on the Mac, held the main menu's room to 15 frames a second on the Steam Deck while 1,987 archives mounted (8.0 s);
  at 16 ms it ran at 33 (9.0 s), at 8 ms at 48 (10.1 s) ([PERFORMANCE.md](PERFORMANCE.md#start-up-and-first-play)).
  Linux's default is 16 ms now (`mods_shared.h`, `RS_MODS_BUDGET_DEFAULT_S`); `RS_MODS_BUDGET_MS` sets another, and
  the Mac edition and Learn & Play keep 50. Measured with the recording of the Deck's screen and the mods' log line
  `DLC: N archives mounted in F frames`. Open: whether worker threads could take a step's reading, decrypting and
  inflating off the game's thread (a profile of the game's thread during a mounting says what a step spends its time
  on), and a first start with the archives not in the page cache.
- **2026-12-10, the DLC downloads without a window for each** (new in 1.23.0). On Ubuntu 24.04, each DLC's
  `download_depot`, handed to Steam on its program's command line, brought up Steam's "Starting Steam..." window,
  which took the focus, one DLC after another (the tester's install). Steam's program does nothing more, when
  Steam runs, than write its command line into Steam's pipe: Steam's log has it as `ExecCommandLine:
  "'.../steam' '+download_depot' '221680' '1122662'"`. The setup now writes that line itself
  (`install/rs_install.py`: `steam_pipe`, `pipe_command`), into the pipe of the Steam whose folder it uses (its
  home's `.steam/steam.pipe`), and runs the program only where no Steam reads it (or where `RS_STEAM_EXE` gives one).
  On the Bazzite PC, a console command sent so ran in Steam, with no program started; the tests read the line from a
  pipe of their own. Not yet seen: a whole DLC download this way, on Ubuntu.
- **2026-12-10, Song Stems on an AMD or Intel GPU, through Vulkan** (rearmed-mods' fork, `port/linux-stems-vulkan`;
  not released). ONNX Runtime has no ROCm provider since 1.23; its WebGPU plugin (PyPI's `onnxruntime-ep-webgpu`
  0.6.0, 7 MB) runs the helper's network through Dawn on the system's Vulkan. On the Bazzite PC's Ryzen 5 PRO 4650GE
  graphics, a song of 3:30 separated in 181 s against 207 s on its CPU, with 37 s of CPU time against 692 s and 1.25 GB
  of memory against 3.2 GB, 84 dB from the CPU's output. But not on the GPU the game draws with: the network's work
  reaches the GPU in pieces of tens of milliseconds, and the main menu went from 60 frames a second to 4.6 while a song
  separated there (17 with the work handed over a piece at a time), against 58.6 with the song on the CPU. So the
  helper reads the game's open device files in `/proc` and takes a GPU the game doesn't draw with (a second card, or
  the processor's own where the game draws on a card), never a software one; else the CPU, as it did in a game on that
  PC. Dawn takes a GPU by its place in its own list, and after the first segment the kernel's count of the helper's
  work says it went there (amdgpu, i915 and xe), else the CPU. `gpu.sh` sets it up where no NVIDIA driver answers (or
  with `--vulkan`) and, with two GPUs, loads the model with the game on each in turn; the settings app offers Set Up
  GPU where the system has two. Not yet run: two real GPUs with the game on one.
- **2026-12-10, Song Stems shares a graphics card with the game** (rearmed-mods' fork, `port/linux-stems-vulkan`; not
  released). What slowed the game was a GPU built into the processor: a card does each piece of the network many times
  faster, and with the game on an RTX 2080 Ti, songs separated there through CUDA with no slowdown seen in play. The
  helper now takes a card the game doesn't draw with, then the card it draws with, then a GPU built into the processor
  that the game doesn't draw with; a built-in GPU the game draws with is still left alone (`RS_STEMS_GPU=shared` takes
  it). `gpu.sh` checks with one GPU too, and where only that built-in GPU took the model, says so and removes its setup
  again; the settings app offers Set Up GPU wherever there is an AMD or Intel GPU. On the Bazzite PC's 4650GE: with the
  game on it, not set up; with a stand-in second GPU for the game, the built-in one taken. Not yet run: a card shared
  with the game through Vulkan (an R9 390, on the maintainer's PC).
- **2026-12-10, an Ubuntu 24.04 PC.** An Intel Core i7-4790S with its HD Graphics 4600, the first machine of the
  edition's with Intel's: the setup took the game and its DLC from the tester's Steam there (each DLC's download
  brought up Steam's window then, above), and the game has run to its menus, by hand (Learn a Song's list among them)
  and in unattended runs (offscreen and silent, in homes of their own). No song is recorded as played there. The
  plan's Checked on lists it.
- **2026-12-10, a crash mid-song, and the frame Seven-String's WC1 edit grows given back** (new in 1.23.0). On the
  Arch desktop, with rearmed-mods' Linux build and Seven-String Guitar on, songs stopped mid-way with a segmentation
  fault on the game's note detection thread ("ND"), the CPU sent to an address in the heap. The fault report said
  little more than that address, so it now names the thread and gives the registers, the caller and the return
  addresses up the frame pointers (8adefbf), then the words around the stack pointer and the return addresses among
  those above it (fe44b96): `rbp` held no frame pointer, and the address returned to was a heap pointer, so the stack
  had been read out of step before a return. The cause was in the Mac target's tables: Seven-String's WC1 edit turns
  `0x100110f60`'s `sub rsp, 0x30` into `sub rsp, 0x50`, for the int32[8] the other WC edits put at `[rbp-0x70]`, and
  its one epilogue, `add rsp, 0x30` at `0x1001111b7`, gave back 0x30, so the pops after it ran 0x20 low and the
  return took the caller's saved r12. WC1b (fc28db4, `tools/targets/mac-x64/edits.map`) gives back 0x50 there, as
  NGPb does for NGP; every other frame edit of the Mac table has its release. On the Arch desktop the same song no
  longer crashes. The Mac edition has had the same edit, translated, since 1.13.0, and gets the fix with its next
  build ([its plan](../mac/PLAN.md)); Learn & Play's four frame edits are still to be read against their functions'
  ends ([its plan](../windows/PLAN.md#open-issues)). Wayland had no part in it: the game ran on SDL's default there,
  Wayland, in a KDE Plasma Wayland session, which plays; forced to X11 in that session (`SDL_VIDEO_DRIVER=x11`), it
  ran at about 2 frames a second on NVIDIA's driver.
- **2026-12-10, Lower guitar latency at 32 frames on the Mac** (new in 1.23.0). The shared input queue
  (`overrides/src/audio_in.c`) at the least frames the launcher takes, in a build of this branch (38884d0, with the
  wait for a late slot by the clock) on a MacBook Air, two sessions of songs with Lower guitar latency on and
  `RS_AUDIO_LOG=1`: 2.0 slots waited when the engine read, with 6 trims and 6 empty reads in the first session and 2
  trims and none in the second. Nothing amiss was heard ([For the maintainer](details/PLAN.md#for-the-maintainer)).
- **2026-12-10, Song Stems left for later** (rearmed-mods' fork). Song Stems is not in the first Linux release: it is
  the Mac's for now, as the Mac's Neural Engine separates a song as it plays, and the Mac edition keeps something of
  its own for a while ([Decisions](PLAN.md#decisions)). rearmed-mods' Linux build for rearmed-mods itself has all its
  mods but Tone Host and Song Stems; the helper and its NVIDIA and Vulkan routes stay on the fork's
  `port/linux-stems` and `port/linux-stems-vulkan`. As the plan's Status had it until then: "Song Stems' helper
  separates songs on the CPU, or on an NVIDIA GPU that its `gpu.sh` has set up, from the settings app's Set Up GPU or
  a terminal (the fork's `port/linux-stems` branch), or through Vulkan on an AMD or Intel GPU: a card, or the
  processor's own where the game draws with another (`port/linux-stems-vulkan`)." And what its Next work had for
  them, Song Stems on the GPU in a game: "the frame times while it separates (about 10 s a song on an RTX 2080 Ti);
  the 2.9 GB of the GPU's memory the helper keeps while the game runs, which it could let go of when it has been idle
  a while. The Vulkan route (the fork's `port/linux-stems-vulkan`) on a card, which no run has had yet: an AMD card
  (an R9 390, older than ROCm's, has Vulkan with the amdgpu driver) beside another GPU, and the frame times with the
  game on the same card. After the first release, a BS-RoFormer model on the GPU, and the other parts' levels in the
  game (a stem mixer)."
- **2026-12-10, the start takes only the four Steam keys of `steam.env`** (new in 1.23.0). A start passed the game
  every key of `game/.rearmed/steam.env` that the environment had not set, so a line such as `RS_NETGUARD=log` or
  `RS_STEAM_KEEP_CREDENTIALS=1` there would have taken effect in the game. The start (`install/rs_install.py`'s
  `steam_facts`) now takes `RS_STEAM_DLC`, `RS_STEAM_OWNED`, `RS_STEAM_LANGUAGE` and `RS_STEAM_ID` and nothing else, as
  the Mac launcher's `steam_facts` (`launch.sh`) and Learn & Play's `lp_steam_env_apply` do, rule for rule: each
  unless it is set already, an empty value counting as not set (as it now does for `settings.env` and `options.env`
  too, as in the Mac launcher, for the two the start sets of itself, `RS_AUDIO_ONE_CALLBACK` with Steady latency for
  USB audio and `MANGOHUD_CONFIG` on NVIDIA's driver, and for `RS_STEAM_DATA_DIR`, which an empty value had sent to the
  Steam layer's Mac default; the program's own defaults, `RS_STEAM_MODE=stub` among them, read an empty value the same
  way), except `RS_STEAM_OWNED`, whose AppIDs set by hand are added to the copy's; the top of `last-run.log` has
  the Mac's `[steam] first Rocksmith DLC counted as owned` line.
  `test_rs_install.py`'s Start cases are the Mac launcher's (`test_settings.py`), run against the start
  ([DESIGN.md](DESIGN.md#online-services), What the start passes).
- **2026-12-10, a send to an unspecified address judged as the kernel reads it** (new in 1.23.0). The guard's rules
  took `AF_UNSPEC` for local on Linux, so that `connect` with it, a datagram socket's disconnect, would pass; but the
  guard's `sendto`, `sendmsg` and `sendmmsg` judged with the same rule, and Linux's IPv4 datagram and raw sends read
  such an address of an IPv4 one's size as `AF_INET` (`udp_sendmsg`, `raw_sendmsg`): a mod could have sent to any IPv4
  address past the guard's C-library layer by leaving the family 0. With the system-call filter on, no IP socket can
  be made, so it was a hole in that layer, not a way out of the process. Only `connect` lets `AF_UNSPEC` through now,
  as the kernel takes it there for a disconnect whatever follows the family; a send is judged as each address the
  kernel can read it as, IPv4 from 16 bytes and IPv6 too from 24 (`rawv6_sendmsg`), and passes only when each is local
  (`tools/ws8/netguard/netguard_linux.c`, `netguard_rules.h`; the Mac's guard refuses `AF_UNSPEC` as before). The
  guard's test (`netguard_test.c`, its Linux part) has a send to 192.0.2.1 with the family left 0 refused, one that is
  loopback as IPv4 but 2001:db8::1 as IPv6 refused, one to a loopback port let through, and `connect`'s disconnect:
  `netguard_host`'s refusals went from 14 to 16, and on the Bazzite PC the guard from before fails it (14 refusals,
  the two sends let through).
- **2026-12-10, a mod chooses the screen the game starts on** (new in 1.23.0). rearmed-mods' Start On Secondary
  Monitor, tried on an Arch desktop with two screens, left the game on the main one. The fork's mod sent full screen to
  the chosen screen once the game's first menu was up (`SDL_SetWindowFullscreenMode` with that screen's mode), but the
  window was full screen by then, and KWin keeps a full-screen window on its output. In KWin's virtual session with two
  screens (KWin 6.8.3, SDL 3.4.20): a screen asked for once the window is full screen leaves it where it is; one asked
  for before goes to it, and so does a position set just before full screen, even one Wayland refuses. Leaving full
  screen and going back moved it too, but the game would have been told it had left. So the program does it:
  `rs_window_screen(x, y)`, which a mod calls from its constructor, before the window is made (`src/shell.c`). On X11
  the window goes to that screen when it is made; on Wayland its position is set to the screen's corner just before it
  first goes full screen (SDL keeps a position Wayland refuses only until the window is shown, and picks full screen's
  screen by the window's centre unless the position is a screen's corner). The game in the same session
  with the fork's mod: full screen on the chosen screen on Wayland and X11, a window on it on X11, a window where KWin
  put it on Wayland ([TESTING.md](TESTING.md#by-hand-and-with-computer-use)). The fork's mod and settings app take the
  point in the desktop's own coordinates, not from the main screen as on the Mac: GTK can't tell the main screen on
  Wayland, and its first screen need not be SDL's. On X11 they are pixels: GTK gives a scaled desktop's screens in
  its own units, which the settings app multiplies back. A review then found two cases, and the game showed both
  once the nested KWin had a configuration of its own (it keeps its screens' layout, and earlier runs at 1280x720
  had left them overlapping): on X11 a point well within a screen but near its right edge took full screen to the
  next screen, by the window's centre; and with the first screen at 200% and SDL through Xwayland (as SDL 3 goes on
  a compositor without `wp_fifo_v1`), the settings app's corner of the second screen, in Wayland's logical pixels
  (960, 0), fell in the first, as KWin's Xwayland has it at twice that (1920, 0), with Xft.dpi at 192 and SDL's
  content scale at 2. Now the X11 window is moved in to lie on its screen, a screen's corner is looked for before a
  point within one, and through Xwayland in a Wayland session the point is looked for in SDL's bounds over the
  content scale first: both cases went to the chosen screen.
- **2026-12-10, no filter, no mods** (new in 1.23.0). The program went on loading mods where the guard's system-call
  filter could not be set (a kernel without seccomp filters, a sandbox that allows none, a processor the filter isn't
  written for), and the guard's forms in the C library see neither a mod's raw system calls nor the programs it
  starts. `rsl_load_mods` (`src/patch.c`) now takes whether the filter is in force: without it, and with mods to load,
  none is loaded and `[rc] mods not loaded: the network guard's system-call filter could not be set` follows, in
  Learn & Play's words, and the program's line for the filter adds "and no mod is loaded". No switch loads them anyway;
  with `RS_NETGUARD=log` the filter is set in its logging form and mods load ([Decisions](PLAN.md#decisions)).
  `test/patch_test.c` checks it in three cases: none loaded without the filter, with the line; nothing said when there
  are none; loaded with it.
- **2026-12-11, Insert, Num Lock and F13 to F20 reach the game** (new in 1.23.0). A review of rearmed-mods' Linux
  branch found its settings app's key recorder taking Insert, Num Lock and F13 to F20, which the mods know (their key
  table has the Mac's codes for them), while the shell's table (`src/shell.c`, `mac_keycode`) had none of them, so a
  mod's key bound to one did nothing. They now go as a Mac has them: Insert as the Help key (0x72), Num Lock as the
  keypad's Clear (0x47), F13 to F20 as the Mac's, with the characters Cocoa gives them.
- **2026-12-11, the game on another screen, on real screens** (new in 1.23.0). Start On Secondary Monitor, with
  rearmed-mods' Linux branch and `rs_window_screen`, put the game on the chosen screen of a desktop with two real
  screens (the maintainer's). A second review of that branch found it lacked nothing of the program but a word in
  [AGENTS.md](../../AGENTS.md#projects-that-build-on-this-one): besides `rs_picture_grade` and `rs_window_screen`, it
  finds the Darwin layer's Core Audio calls and SDL's `SDL_GetModState` by their names, which the record now lists, as
  [DESIGN.md](DESIGN.md#built-in-fixes-and-mods) does; and that F11, like Alt+Enter, is the shell's full-screen key,
  never the game's, so its settings app no longer offers it for a mod's key on Linux. The plan's entry for the
  fork's line for a missing render API is gone: its `port/linux` has it.
- **2026-12-11, `realloc` under `_FORTIFY_SOURCE=3`** (new in 1.23.0). The Tests workflow's Linux suite, run as
  GitHub's Ubuntu 24.04 runner has it (gcc 13, which builds with `_FORTIFY_SOURCE=3` unasked), stopped in
  `test_loader.py`'s layer test with `*** buffer overflow detected ***`: `dw_realloc` (`darwin/dw_libc.c`, the blank
  second's fix above) zeroes what a block grows by up to its usable end, and at that level the compiler takes
  `realloc`'s block to be the bytes asked for, so the `memset` past them is refused. A program built by hand with that
  compiler would have stopped at the game's first such `realloc`; the AppImage (Ubuntu 22.04's gcc, level 2) and
  Fedora's gcc (no level unasked) were not touched. An empty `asm` now hides where the block came from. In a container
  of Ubuntu 24.04: the layer test, `make check` and `test_loader.py` pass; and the Tests workflow's Linux job, run on
  the Bazzite PC with podman, and again as Docker runs it (as the caller, the tree the caller's), passed.
- **2026-12-11, `operator new`'s nothrow form zeroed too** (new in 1.23.0). A review of the blank second's fix found
  the game's third way to ask for C++ memory, `operator new(size_t, const std::nothrow_t &)`, still the host's own,
  so a block from it kept what glibc left in it, where a Mac's is zero. The layer now zeroes it up to 32 KiB as it
  does the other two (`darwin/dw_libc.c`; `darwin-imports.tsv` has it as adapted), and the layer test checks it on a
  block the host dirtied and freed. Not seen to change anything in a run: no fault of the game's was traced to it.
- **2026-12-11, a crash report that cannot hang** (new in 1.23.0). The fault handler (`src/loader.c`) says where a
  fault was before the process ends, and that could wait for ever. Its lines went out through `dprintf`, which in
  glibc 2.35 (Ubuntu 22.04's, measured in the build's container) takes its buffer from `malloc`, once a call, where
  2.44 (Fedora's) takes none: a fault in `malloc` itself, as a heap written over gives, would leave its lock held and
  the report waiting on it in the same thread. The report is now made on the stack (`vsnprintf`) and written with
  `write`, and the signal's name comes from `sigdescr_np`, not `strsignal`, which may look for a translation. What may
  still wait: `dladdr` takes the loader's lock, which another thread may hold while it waits on the one that faulted
  (the same thread taking it again is no wait, as glibc's is recursive), and standard error may be a pipe that no
  longer drains. So, once the handler knows the process ends, it unblocks SIGALRM, leaves it to its default and sets
  an alarm of five seconds: a report that waits that long ends by the signal, in place of exit status 3 or 4.
  `test_loader.py` checks it: a fault whose report meets a full pipe ends by SIGALRM after 5.1 s, where it would
  have waited for ever. `make check` and the AppImage's build pass in the Ubuntu 22.04 container.
- **2026-12-11, a song played on the Ubuntu 24.04 PC.** With its Steam as Canonical's snap (its folder
  `~/snap/steam/common/.local/share/Steam`, its home `~/snap/steam/common`, its pipe there in `.steam`, the depot in
  `steamrt64/steamapps/content`), a setup of a56b1a7 and a song played by the tester, at 50 frames a second or more
  on the HD Graphics 4600, with the sound's buffer at 128 frames and no delay noticed. The last run's log is clean,
  both mods loaded, the network guard's filter in force with nothing refused. The DLC came on 2026-12-10, before the
  pipe: Steam's log has 308 `ExecCommandLine` lines for them, each in the form of Steam's own program's forward
  (`'~/.steam/root/ubuntu12_32/steam' '-no-cef-sandbox' '+download_depot' …`), none written by the setup; the later
  setups had no DLC left to fetch. So a command written into the snap's pipe by the setup is still to be seen.
- **2026-12-11, which Steam** (new in 1.23.0). Steam for Linux comes as Valve's or the distribution's package, Flathub's
  Flatpak or Canonical's snap, each with its own folder, pipe and program. The setup took the first folder in a fixed
  order that had a library, so a folder left by one Steam hid the Steam in use, and it started any `steam` on the
  `PATH`, whichever Steam that was; a Steam not yet started had no folder to find, and the setup kept the wrong one
  until it was stopped; the game's Steam layer had a list of its own without the snap's folder; and a refresh and a
  start took no `--steam`. Now one rule picks the Steam for the setup, a refresh and each start (`steam_choice`,
  [DESIGN.md](DESIGN.md#installer-and-build)): the folder given; the Steam that runs (its pipe is read); the one the
  copy was made with, while it is installed; else the installed one used last. Which Steam a folder is goes by its path
  as written, so a link (Flathub's tip for its tray icon, a Flatpak folder on another drive) does not make it another's.
  It is started by its own program, the window's Open Steam included; a setup that has the game to download and no Steam
  running waits for one to be up and signed in, choosing again each round; a refresh records a change of Steam; each
  start hands the folder to the Steam layer (`RS_STEAM_DIR`, which `shim.cpp` reads first and whose list now has
  `~/.steam/root` and the snap's folder); the gate does not open Steam again while one is there or on its way, nor does
  Open Steam while the Flatpak's restarts itself; and the DLC's fetch waits 120 s at a setup, as the Mac installer's
  does. The log and `status` say which Steam was taken and why. Unit tests on made-up homes for each kind
  (`linux/install/test_rs_install.py`), and the Steam layer's test reads the name from the folder `RS_STEAM_DIR` names
  (`make check-steam`). A review that tried to break the rule found a copy's Steam taken after its package was removed,
  Open Steam opening another Steam than the setup's, and links that made a folder another Steam's, all fixed before this
  was committed. Not yet run with a real Flatpak or Debian's package: [the plan](PLAN.md#next-work).
- **2026-12-11, no `libOpenGL.so.0` needed** (new in 1.23.0). The program needed libglvnd's `libOpenGL.so.0`, for the
  overlay's own OpenGL calls, and so did the renderer's library where its linker keeps every library it is given
  (Ubuntu's drops the unused, so the AppImage's did not). Ubuntu 26.04's desktop doesn't install it (26.04.1's desktop
  manifest has `libgl1`, `libegl1` and `libglx0`, and no `libopengl0`, which 24.04's has), so the program would not have
  loaded there after a whole setup. Both link `libGL.so.1` now, which exports every function `libOpenGL.so.0` does
  (3,470 functions against its 1,044 on the Bazzite PC) and which every desktop with OpenGL has; SDL loads it too. The
  renderer's own look-up (`gl/system_gl.c`) still tries `libOpenGL.so.0` first, then `libGL.so.1`.
- **2026-12-12, the trims of the guitar input** (new in 1.23.0). Linux's sessions had shown 300 and more trims each, the
  Mac's a few. Counted with no one to play: the game between made-up devices on the Bazzite PC, sitting in Edit Tone
  with `RS_AUDIO_LOG=1` ([TESTING.md](TESTING.md#measured-runs)). At 128 frames, PipeWire's buffer there, no start
  trimmed once in Edit Tone. Held at a Steam Deck's 256 frames (`PIPEWIRE_QUANTUM=256/48000`), two starts of five
  trimmed 46 and 77 times a minute, with 23 and 55 empty reads a minute, and three none: PipeWire's backend handed each
  quantum over as two slots back to back and never said so (`rs_audio_input_burst_frames`, which only PulseAudio's
  backend set), so a read that came just after a pair took one slot of it for stale, and the read after found nothing.
  Which way a start goes is set by its timing. PipeWire's backend now says the largest piece it hands over, and the
  queue keeps room for the rest of a piece beside its spare slot (the two together a whole piece): eight starts at 256,
  none trimmed after the first minute. With Lower guitar latency seven starts of eight did not trim, before or now, as
  the lean queue's wait takes a piece that comes just after the read (the eighth's timing missed, and the lean queue
  took its spare back, as it does), and room for the piece kept there held a third slot in three starts of four for
  nothing: so the lean queue keeps none for PipeWire's pieces of two slots (`rs_audio_input_burst_in_step`), as it keeps
  no spare slot, and a start whose timing keeps missing gets the room back with its spare. PulseAudio's pieces keep
  their room, and so does a larger piece: through PipeWire's PulseAudio service, with Lower guitar latency, two starts
  each, the lean queue without that room had no trims either and 2.0 slots against 3.0 and 2.0, but 5 and 3 empty reads
  in the first minute against none. On the Mac, where nothing sets the size, the limit is as it was
  (`overrides/src/audio_in.c`, shared). The figures are in [PERFORMANCE.md](PERFORMANCE.md#audio-latency). Not yet
  played on a Steam Deck ([the plan](PLAN.md#open-issues)).
- **2026-12-12, a newer release, told** (new in 1.23.0). The Linux installer asked nothing, so a player heard of a
  release only from its page. Its window now asks GitHub's API for the newest release when it opens (`latest_release`
  in `install/rs_install.py`, as the Mac installer's `latestRelease`), in a thread of its own, and when that release is
  newer than the build it shows **Version … is available** in the title row, a link to the release's page. It replaces
  nothing, and the game asks nothing. Unit tests with a test's answers (`RS_UPDATE_URL`, a file) and GitHub's stood in
  for: a newer release, this one or an older one, answers that make no sense, one too large, a page not the project's.
  Against GitHub's own answer: nothing for 1.22.0, and 1.22.0 with its page for a build said to be 1.0.0. The window
  drawn on the Bazzite PC (`--screenshot`, under `xvfb-run`) with a test's answer and without: the link on the version's
  line, and nothing else in the window moves when it appears.
- **2026-12-12, a song played on the Ubuntu 26.04.1 PC.** A fresh Ubuntu 26.04.1 desktop (an Intel Core i7-7700 with its
  HD Graphics 630, Mesa 26.0.8, the game's window through Wayland), with Steam as Canonical's snap, running when the
  setup of e026a19 began. The setup took the snap (its pipe read) and wrote Steam's console commands into that pipe,
  `~/snap/steam/common/.steam/steam.pipe`, from outside the snap, and never needed Steam's own program: the game's depot
  (under `steamrt64/steamapps/content`, as on the Ubuntu 24.04 PC) and the DLC came that way, the first time a write of
  the setup into the snap's pipe has been seen. The program linked with `libGL.so.1` (875b094) starts on a desktop that
  has no `libOpenGL.so.0`. The tester played songs without mods, and with rearmed-mods' Linux build, at the sound's
  default buffer, with no delay noticed and nothing tuned.
- **2026-12-12, PulseAudio's gaps** (new in 1.23.0). On a Linux Mint 21.3 PC (an Intel Core i7-4790S with its HD Graphics
  4600; PulseAudio 15.99.1, the PC's own output, the Real Tone cable) the tester heard the sound crackle on PulseAudio
  from the first start, through the speakers and through headphones, and in exclusive mode too, where they had turned
  Real-time audio thread off (`RS_AUDIO_RT=0`; it is on again there). Runs of about two minutes at the main menu and the
  song list, started from the desktop's session ([TESTING.md](TESTING.md#unattended-runs): one started over SSH gets no
  real-time thread), with `RS_AUDIO_LOG=1` and counts added for the runs alone (PulseAudio's requests and their spacing,
  the game's output calls that came back silent, the input's pieces), and a client of PulseAudio's that plays silence,
  found three things. With a step of the game's buffer and two of them as the latency, as the stream asked, PulseAudio
  asked the client for 128 and 144 frames by turns: a request more than a buffer beyond what was left from the last has
  the game asked for two buffers in a row, and at LatencyBuffer 1 the second can find the game's ring of 256 frames
  empty, a gap in all its sound. With steps of 128 frames and four of them as the latency PulseAudio mostly asks for 128
  frames each time (in some starts 128 to 256 from the first second; the client: none such, or 5, in 30 s, where it
  counted 542 before). Then in some starts PulseAudio, its output once run dry, asked for more to the end of the start,
  in one about 384 frames every 8 ms, three of the game's buffers in a row: one call in three found the ring empty and
  the guitar's queue trimmed 12,200 times or more. The engine now renders when the output asks, on PulseAudio by default
  (`render_when_asked` in its backend; `RS_AUDIO_ONE_CALLBACK=0`, or Off in the settings window, which now offers
  Automatic, On and Off, turns it off), which left no call without sound but a few with 384 frames asked for at a time
  on purpose. And PulseAudio times the input and the output apart, so the queue can trim and run empty by turns: in one
  start 5,400 and 5,000 times or more with the requests even, and about 60 times a second in one whose requests grew.
  Its backend now has the queue keep a slot more. Nine starts with all three: seven with 2 to 53 trims and 1 to 31 empty
  reads, and two whose queue trimmed about 12 and 43 times a second and ran empty about 9 and 26 once their output had
  run dry; the guitar's sound 3.2 to 6.1 ms old on average, where it was 2.2 to 3.9 without the slot. The stream's
  latency is two of the game's buffers where that is more than four steps, so that a render's wait (three quarters of a
  buffer) is covered by what the stream holds. Left open ([the plan](PLAN.md#open-issues)): PulseAudio asking for more
  at a time, up to 448 to 688 frames in three starts of a version before, the queue then empty 5,214 times and at least
  1,800 and 2,600; and stalls of 0.4 to 0.5 s in most starts on that PC, an audio thread of the game (PulseAudio's, or
  the engine's when it renders on request) waiting outside the render, with either thread rendering and with the output
  written straight to the log. Exclusive mode, with real-time threads, had 72 and 269 trims and 14 and 107 empty reads
  in two starts ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). The tester heard it mostly better, with a few crackles
  now and then.
- **2026-12-12, the guitar's input handed over as the output asks** (new in 1.23.0). On that PC PulseAudio's source gave
  the cable's input in lumps of up to six slots (a level meter of the desktop's recorded from it too, and the source ran
  at 44.1 kHz), and with its requests timed apart from them the input queue could not stay even: a start of the version
  above found nothing to read 542 times. PipeWire's graph runs the input and the output in one cycle, so it never had
  this; PulseAudio, and ALSA with its card read on a thread of its own (exclusive mode too), do. Now for those the layer
  (`linux/darwin/dw_audio.c`) keeps each input's sound in a ring of its own and, on the output's thread before each
  render, hands the game a block's worth of it per block the output has asked for, after two are kept at a start, with a
  fade-in. A buffer that isn't there yet is made up from the last, played back and forth, up to eight in a row; an input
  that has stopped for 25 ms fades out and starts again. A level that stays a buffer or more above need for two windows
  of 2 s with nothing made up gives up what was over all along, crossfaded, and the windows double up to 32 when that
  brings a shortfall within 10 s; more than twelve kept skips to the newest two. Each buffer is stamped with when it
  reached the layer, for the queue's log. The shared input queue (`audio_in.c`, which the Mac and iPhone builds compile
  but never hand so) keeps what a block reads and no more (a slot more for an output buffer that is no whole number of
  blocks), trims at two blocks' first reads in a row, and makes no lean wait. A stop or a device gone ends the hand-over
  under the inputs' lock and waits for a hand-over under way to end before the capture stops.
  `RS_AUDIO_INPUT_HAND_OVER=0` turns it off. Reviewed for the threads' races, the signal (an odd buffer, a late render
  in exclusive mode, a drop pending past a skip) and the docs, and each found fixed. Through PulseAudio four starts
  trimmed 1 to 7 times and found nothing to read 0 to 3 times; the layer kept 6 to 7 ms on average until PulseAudio's
  output ran dry, after which its requests swung by up to about 22 ms and it kept 10 to 15. Exclusive mode, through the
  PC's HDMI: 16 and 3 trims, 5 and 1 empty reads, 4.4 ms kept, and a stall of 0.39 s of the output's own thread in one
  start ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). rearmed-mods' Pitch Shifter, in its Linux fork, hooks `si_io`,
  which now runs on the output's thread with these backends; not run with the mods. Not listened to yet.
- **2026-12-12, the stalls of about 0.4 s: the Wi-Fi card's scans.** The Linux Mint PC's stalls, a real-time audio
  thread stopped for 392 to 399 ms once or twice in most starts, were read again across the day's 46 starts. All 21 fall
  on one wall-clock grid of 120.99 s, whatever the build, the sound system or the screen, as do 35 of the 39 times
  PulseAudio's output ran dry and the starts whose PulseAudio requests grew. On that grid wpa_supplicant, the Wi-Fi's
  service, spends 380 to 390 ms in the kernel on one CPU: the PC is on a cable, and its Wi-Fi card (a Realtek
  RTL8192CE), on but not connected, is set to look for networks by NetworkManager every two minutes, and its driver,
  which powers the card down between scans, powers it up for each with busy waits (up to 350 ms, its source says).
  Ubuntu 22.04's kernel (5.15, voluntary preemption) lets no other thread have that CPU meanwhile, and a real-time
  thread woken there stays there till it ends, as the scheduler moves a woken real-time thread off its CPU only for
  another real-time thread; ordinary threads are woken on a free CPU, so the picture kept its 60 frames a second. So the
  thread that stops is whichever real-time thread was woken there: the engine's, PulseAudio's client thread,
  PulseAudio's own output thread, exclusive mode's. With no game running, a thread on each CPU sleeping 5 ms at a time
  overslept 393 to 399 ms at three scans in a row, at the times the grid gave, on the scan's CPU alone, and at most 27
  ms on the others. Not the game's, then, and nothing in it changes; the Install page's Troubleshooting has the symptom
  and the remedy (turn the Wi-Fi off, or connect it). With the Wi-Fi switched off in the desktop's network menu, the
  sleeping threads overslept 29 ms at most across three of the scans' times, wpa_supplicant's kernel time stayed as it
  was, and seven starts of the game had no stall, where 19 of 46 had had one or two. Those starts also showed that the
  hand-over's larger levels through PulseAudio were not the scans' doing alone: three of its five kept 9 to 11 ms from
  their first seconds with no dry spell, two 5 to 6, while the version before found nothing to read 1,600 times in its
  start ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)).
- **2026-12-12, Ubuntu's own Steam, and the AppImage on its oldest base.** The Linux Mint 21.3 PC of the stalls above
  (Ubuntu 22.04's base, glibc 2.35: the oldest the AppImage runs on) has Steam as Ubuntu's own package (`steam`, the
  system's, `~/.steam/debian-installation`, started by `/usr/games/steam`). The setup found it running, its pipe read,
  and the Flatpak and the snap absent, took the Mac game's depot through it and copied 272 files, 7.4 GB; the tester
  played there through PulseAudio and in exclusive mode. So Ubuntu's own package has been tried, and the AppImage on a
  desktop as old as its base, with its display and graphics driver; the Flatpak and Debian's `steam-installer` have not.
- **2026-12-12, three songs through PulseAudio with the hand-over.** On the Linux Mint PC, with its Wi-Fi off and the
  Sound settings window closed, at LatencyBuffer 1 with the trim on, the tester played three songs (18 minutes) and
  heard the guitar right, its delay feeling good. The log: 3 trims, 2 empty reads, PulseAudio's output dry twice, the
  engine rendering at every call; the layer kept 6.3 ms (4.6 to 8.6) for ten minutes, then at a dry spell made up 3
  buffers, gave up 6 in the windows after it, and kept 4.5 ms (2.6 to 6.6) to the end, the queue 2 slots at every read
  and the sound read 2.7 ms old. Its level held to a tenth of a millisecond for minutes at a time, so the cable's clock
  and the output's barely drift apart there.
- **2026-12-12, the cable pulled out and put back** (new in 1.23.0). On the Linux Mint PC the tester pulled the cable out
  during a song and put it back, in the same USB port and in others, through PulseAudio and in exclusive mode: the
  guitar never came back, and the game logged "SoundInput::InputOn -- OpenStream failed on deviceID 0" at each change of
  its list. The layer (`linux/darwin/dw_audio.c`) answered the game's `AudioDeviceStop` and `AudioDeviceDestroyIOProcID`
  on a device gone with `'!obj'`, where Core Audio answers `'!dev'`, the one failure the game's close counts as done:
  the game had freed the input's place in its list first, its input stayed open there, and the cable put back was given
  that place and refused before any call reached the layer. And each read of a device's UID made a new string, where the
  game's device scan tells devices apart by the string's pointer: at each change of the list it opened the PC's own
  input again in another place (exclusive mode's "deviceID 1"). Both date from the layer's first inputs, not from the
  hand-over. Now the calls on an input gone answer `'!dev'` once its capture has stopped; each input has one UID string
  while it is listed or the game has it open (`RS_AUDIO_STABLE_UIDS`, the Mac's switch, on; one put back after the game
  closed it gets a new one, so a device that failed to open is tried again); and a UID that can't be read is an empty
  one, as on the Mac. A review of that found three more ways to lose the guitar, each also older than the fix, and the
  layer now keeps the inputs the game has started running, from its watch: a cable put back before the game had looked
  at its list again (it looks once a second at most) would have been opened a second time, the first unheard, and now
  has its capture started again where it was; the game's start of an input no longer fails while the input is listed (a
  failed start leaves the game's input half open in a free place of its list for the rest of the run), its capture tried
  again every 2 s; and a capture that ends on its own (PulseAudio's or PipeWire's stream, or exclusive mode's card read,
  failing) is started again. In exclusive mode a card whose input stops on its own leaves the list until its reader has
  stopped, so the game finds it gone and its name is given back to the server (over a sound server, a card the game held
  stayed listed as it was), and a card's reader is shared by the entries of that device alone. The log says each input
  gone and back. The layer's test plays the game's part: out and back twice beside another input, the second time with
  the capture failing at first, and once out and back before the game looks; it fails 38 checks on the layer before and
  14 on the first fix. A second review found the retries too eager: an input that can't be had was tried every 2 s for
  the whole run, each try holding the game's own starts and stops up to a second in ALSA, and a stream refused once
  connected was started again at each of the watch's looks; in exclusive mode a laptop's second microphone opened its
  card's first device again (busy, then the server, which has none of a card the game holds); and a change told while
  the game looks at its list is lost (the game clears its mark after the look). Now a failed start, or a capture that
  ends within 2 s of its start, is tried again after 2 s and then twice as long each time up to 30 s, with the other
  entries of its device; one put back is tried at once; the game is told of each change once more 1.5 s on; exclusive
  mode reads each input from its own device of its card and never sends one of a card it holds through the server; and
  PipeWire's capture asks not to be linked to another device (`node.dont-fallback`). The test now also ends the cable's
  capture on its own, once after it has run and then at each start, and checks the second tell; on the layer before
  these it fails 5 checks. A third review found the gone mark in exclusive mode still kept per card while readers are
  per device (a DMIC failing would have taken the headset input with it), now per device; the entries of one device
  sharing a reader now all stop before any starts again, so the one put back first doesn't find the old reader still
  held; and a device whose reader stops within 2 s of its opening, which leaves the list and comes back rather than
  ending a capture, is now opened again after 2 s and then less often. It also found exclusive mode averaging the
  inputs of interfaces whose default profile splits a device's channels into one input each (older; recorded in the
  plan). Then by hand on the Mint PC, one run in exclusive mode and one through PulseAudio, the cable pulled out
  during a song and put back in its port, in another and at once: it came back each time, four times in each run,
  with no failed open in the game's log. Through PulseAudio the one put back at once was not seen gone by the layer:
  its stream ended, the start straight after found the cable not yet back ("could not be started: tried again"), and
  the list's change that came next had the game close it and open it again. Through PipeWire not yet tried.
- **2026-12-12, the Arch desktop's mixer with the hand-over** (new in 1.23.0). The tester played the build of the
  hand-over on the Arch desktop with the 12-channel mixer, Steady latency and the render in the callback on, the lean
  queue on: through PipeWire at 128 frames for 20 minutes, the input queue 1.9 slots when the engine read, 1 trim and no
  empty read, the sound read 0.0 to 0.5 ms old, as before the shared queue's changes; at 64 frames not well, as before
  on that desktop; in exclusive mode at 64 frames (the input's buffer 128) for 42 minutes, heard right: 3 trims, 4 empty
  reads, the hand-over keeping 2.6 to 5.3 ms of each channel, none made up, the sound read 3.2 ms old. Then 50 minutes
  the same with rearmed-mods' drop pedal (its Linux fork's Pitch Shifter, whose hook on `si_io` runs on the output's
  thread with the hand-over), which worked: 2 trims, 2 empty reads, the sound read 3.5 ms old; four of the ten channels
  had 11 to 16 buffers made up and as many given up across the session, the rest none.
- **2026-12-12, the cable's level after it is put back** (new in 1.23.0). The iOS app's fix for a cable put back had a
  review whose findings were read against the layer. One holds here: the cable's level is its ALSA capture control, and
  nothing put the game's back there. A cable put back has the level its sound server keeps for the card (in exclusive
  mode the server never saw the game's writes, as the card was the game's), and the game sets no level when it opens
  the cable again, nor when the layer starts its capture again without it. So after a replug the guitar could be heard
  louder than calibrated, up to 11 dB with the control at its top (the input's level, 2026-11-28), until calibrated
  again. Now the layer keeps the level the game last set for each input, and puts it back on the cable's control at
  each start of its capture. The layer's test puts the control at its top when the cable comes back, as a server
  would; on the layer before it fails 8 checks. Through PulseAudio, which follows the control and restores it, the Mint
  PC's runs would not have shown it. Read in the code too, and recorded in the plan: in exclusive mode over PipeWire, a
  card the game takes moves to the end of the list while the game's scan opens inputs by their place in it, and with
  ALSA alone a card that isn't USB is listed as two channels once the game holds it.
- **2026-12-13, the review of the pull request** (new in 1.23.0). The maintainer's review found nothing to stop a
  release; what it found was read against the code, and these are fixed. The installer window's **Play** started the
  game with the window's own copy of the AppImage's files, which the AppImage's runtime takes away when the last process
  holding its pipe ends: closing the window after Play would have left the game without its program's files (on the
  Bazzite PC a child started as Play started it, its pipe closed, found the mount gone 2 s after the window's process
  ended, where one that kept it found it there). Play now starts the AppImage the window was opened from, with a mount
  of its own, as the applications menu does. JACK's `stop` now waits for a render under way before the graph is freed,
  and a server gone takes the client's ports and captures with it, so a next client's process callback uses none of
  them. The input queue's crossfade after a trim, and the hand-over's trim's state, are each queue's own (with two
  guitars, one input's fade went on in the other's reads, and the second queue read in a block was never trimmed).
  `sng_verify`'s moved start is a site of `patch-sites.tsv`, and the build stops where the table says a jump can't be
  written at a hook point or that start, as nothing else can be written there. The machine report hides the account's
  name in a removable drive's folder (`/run/media/NAME`), the menu entry that can't be written no longer stops the
  window from opening, the two settings files name this edition's page for their switches, and the texts on the
  system-call filter say what it doesn't cover: a service outside it, asked over a local socket, can still go online.
  The points left for later are in [Next work](PLAN.md#next-work).
- **2026-12-14, Learn & Play on Linux: stage 1** (new in 1.24.0). On a branch of its own, Learn & Play's parts that need
  no window, no sound and no game were made to build on x86-64 Linux. That was on the Bazzite PC, in a container with
  gcc 16 and clang 23. Three pieces were each reviewed and tested alone, then together:
  - **The Win32 layer.** The names of macOS it uses were added to `linux/compat`. A guest thread's ID is the kernel's, a
    file's times come from `st_mtim`, and the CRT's fences are C11's off arm64.
  - **The recompiler**: `build.ninja`'s compiler and archiver, the differential test's runners, a guest's `ldmxcsr` on
    an x86-64 host, the translation's scripts, the mod loader on ELF libraries, and the hook tests.
  - **The Direct3D 9 layer**: its test's texture formats, `LP_THREAD_CPU` from `/proc`, a line when a second thread
    calls the device, and the target `check-d3d9`.

  With each compiler, these pass: `check-d3d9`'s 1,818 checks, the seam's, the Steam face's, the online layer's and the
  hook tests, the 696 hand cases and the inner cases. So do `make check` and `check-gl`, as before. The differential
  test took Wine's 32-bit DLLs from Proton for inputs, as no Microsoft DLL was at hand. `kernelbase.dll` (1,500
  functions sampled) and `msvcrt.dll` match. `ucrtbase.dll` has 9 mismatches in 7 functions, the same on the Mac and
  before this work, each a case where Unicorn isn't the hardware
  ([TESTING.md](TESTING.md#learn--plays-recompiler-tests)). `win-x86/install`'s tests fail 11 of their cabinet cases on
  Linux, where `tar` is GNU tar, as they did before. The Mac's objects were compared byte for byte. What changed there
  is meant ([For the maintainer](details/PLAN.md#for-the-maintainer)).

  Designs for stage 2, the sound and the window with the program's start, were written and judged. Nothing of them is
  built. Next: stage 2 ([Next work](details/PLAN.md#next-work)).
- **2026-12-18, Learn & Play on Linux: stage 2** (new in 1.24.0). Its window and start, and its sound, were written on
  branches of their own from the two designs. Each was reviewed and fixed, then they were joined.
  - The window is SDL 3's, presented from whichever thread presents. The one EGL context is handed between threads, and
    let go of when a thread ends.
  - The start puts the home, the network guard and its filter first, then the sound.
  - The sound is Learn & Play's audio layer, with a host of its own on this edition's (`linux/lp/lp_audio.c`). The Mac's
    Core Audio units moved as they were to `wa_coreaudio.c`.
  - `lp-host.o`, everything but the game, links both, and the AppImage carries it.

  On the Bazzite PC `make check` (with `check-lp-audio`), `check-gl`, `check-d3d9` and `lp-check` pass, and the AppImage
  builds in its Ubuntu 22.04 container with them. On the Mac, the seam's, the audio layer's, the Steam face's, the
  online layer's and the D3D9 layer's tests pass as before. Nothing of it has run with the game, which nobody working on
  it owns. Next: what needs the game, and stage 3 ([Next work](details/PLAN.md#next-work)).
- **2026-12-18, a new profile's first sign-in ended the game** (new in 1.24.0). On an Arch PC and a Steam Deck, signing
  in to a profile just made, after another had been signed in, ended the game after a short freeze: the shell said
  `Killed`, the log had nothing, and there was no core dump. The kernel, with `kernel.print-fatal-signals=1`, said why:
  `RT Watchdog Timeout (hard)` for the Wwise thread, a real-time thread that had run past the 200 ms RTKit has the
  program set (`RLIMIT_RTTIME`) without a pause, for which the kernel sends SIGKILL. A new profile's first sign-in keeps
  that thread busy for longer than that on those PCs; with **Real-time audio thread** off the freeze passed and the game
  went on, and on the Bazzite PC, faster, it never ran that long. The Mac has no such limit. Now the limit's soft half
  is a warning: at 150 ms the threads made real-time are ordinary for five seconds, with a line naming the one that ran
  on, then real-time again. `linux/test/rt_test.c` runs a real-time thread 400 ms without a pause: the old code was
  ended (`Killed`, 137), this one goes on. On the Arch PC, with the thread real-time again, a new profile's first
  sign-in had the freeze and then the game's questions for a new player.
- **2026-12-19, Learn & Play on Linux: set up and played** (new in 1.24.0). The setup and the build driver ran together
  with the game:
  - the Windows game, from Steam's download of its depot or from a folder
  - the exe unpacked with the seed the AppImage carries
  - Microsoft's DLLs downloaded
  - the game translated, compiled and linked
  - the install in `learn-play/` with its menu entry

  It was built on the Arch desktop with clang and on the Bazzite PC with gcc (about 40 minutes). It was played with the
  player's own profile (`RS_STEAM_ID`, the SteamID64) and rearmed-mods loaded. The installer's window has Game: Learn &
  Play and a settings page for it. Adv Display Settings lists this edition's rows but ANTI-ALIASING (the ten rows first
  seen in a run under `xvfb-run`).

  Found: every run ends with signal 11 at quit. Steam's window comes to the front for each DLC's download command, which
  `-silent` doesn't stop. The game plays as the account whose license has it. What is left:
  [Next work](details/PLAN.md#next-work).
- **2026-12-20, Play Song did nothing on glibc 2.35 without AVX2** (new in 1.24.0). The game takes each `/./` out of a
  path with `strncpy(p, p + 2, strlen(p + 2) + 1)`, over the same buffer, and the import was glibc's own. macOS's
  `strncpy` copies the bytes and then pads. glibc's x86-64 one copies in blocks, and can write over source it has yet to
  read. It was found on arm64 first, whose `strncpy` cut each animated model's path short.
  - With glibc 2.35 (Ubuntu 22.04, Linux Mint 21) and AVX2 masked off (`GLIBC_TUNABLES=glibc.cpu.hwcaps=-AVX2`), the
    game's call garbles the tuner's `target_icon.nif` path at 52 of 64 alignments, and the loft's main model's at 48.
    With AVX2, at none.
  - 1.23.0 run that way, in an Ubuntu 22.04 container on the Bazzite PC, garbled 91 paths (`/tart_icon.nifif` for
    `/target_icon.nif`). Those models never loaded, and the boot never finished. The game kept the boot's 30 ms frame
    time (about 34 frames a second), and Play Song did nothing however often it was pressed.
  - Masking the processor's fast unaligned loads and copies as well gave the same. A single garbled path was enough.

  Now the Darwin layer answers `strncpy` as macOS's does, and the same runs give 60 frames a second and the tuner. Not
  tried on a processor that lacks AVX2.
- **2026-12-21, Learn & Play's crash at quit** (new in 1.24.0). The crash was the display's end, not the game's. The runs
  that had ended with signal 11 were ones under `xvfb-run`, whose X server goes when the run is stopped.
  - Xlib then calls `exit(1)` on the main thread. The DLLs' detach that runs at exit (`rc32_images_fini`) took the C
    runtime's locks from under the game's thread: `critical section 0x780b1598 used before InitializeCriticalSection`,
    then a read through null. A desktop session that ends on X11 while the game runs would do the same.
  - Now the program takes that error itself and asks the game to quit, as the close button does, so it ends with
    `ExitProcess(0)`. On Wayland SDL sends its quit event. `make -C linux lp-check` ends an X server under the window's
    test.
  - Thirteen quits on the Linux Mint PC: the window closed four times (9 to 75 s in), SIGTERM three times, EXIT GAME
    three times and the X server ended three times. Each had `w32: ExitProcess(0)` in the log and exit status 0.
- **2026-12-22, the Mac game on arm64: set up on an M1, and its videos** (new in 1.24.0). The arm64 AppImage's setup ran
  twice on an M1 MacBook Air (8 GB, Fedora Asahi Remix, gcc 16) from a copy of the game's folder. Each took 33 minutes
  at one job, with 0.7 GB of memory at the most, the second time with the game's video library.
  - On that program 34 of 34 videos decode as on x86-64. A lesson was played, and its video looked at in the run's
    pictures.
  - Its player has played the game there with the Real Tone Cable, and it runs smoothly.
  - With the two gcc jobs the setup gives that Mac since, it took 19 and a half minutes and 1.2 GB.

  The arm64 AppImage has both games from now on, as a beta. Not tried: Steam's own download of the Mac game there, a
  Raspberry Pi, and the videos' sound ([ARM64.md](ARM64.md#the-setup-on-arm64)).
- **2026-12-22, Learn & Play's menus open in a quarter of the time** (new in 1.24.0). The menus' pauses were mostly
  translated code: the game's JSON, its allocator, its zlib, and the sixteen registers each call stored and loaded. The
  first three are native now, and a call stores only the registers that changed
  ([Windows design](../windows/DESIGN.md#libraries), [recompiler](../recompiler/README.md#decode-and-memory)). On an
  i7-7700 with Ubuntu 26.04 and about 2,000 songs, medians of three runs, in ms:

  | | Before | After | A second set of three, before | After |
  |---|---|---|---|---|
  | Learn a Song | 490 | 123 | 494 | 122 |
  | A profile's save | 280 | 57 | 285 | 57 |
  | Lessons | 494 | 74 | 471 | 76 |

  - A song for four players keeps its 60 frames a second, and takes 68% of a core for the game's thread instead of 75%.
    The setup's build is about two minutes shorter with clang.
  - The registers in `rc_ctx` were compared with the old translation's (`test/x86/spillcases.py`), and with the real
    instructions' on random programs (Unicorn). What each call stores was checked over the whole game's C. There is no
    difference that is the translator's.
  - Learn & Play has to be built again. Not run on arm64 hardware or a Mac.
- **2026-12-22, the second input of a name** (new in 1.24.0). The players' INPUT and the profile keep an input by its
  name. Here two inputs often have one name, as an input is called after its card. So a laptop's two microphones, and
  the inputs some interfaces are split into, were one to the game.
  - A later one is now "NAME 2", by the rule the Mac and Learn & Play have there (`input_numbers` in `dw_audio.c`), and
    never a cable.
  - Run in both games on x86-64 with two made-up PipeWire sources of one name: a player on "Mic: Twin Mic 2" is on it
    again in the next run.
  - Which of the two keeps the plain name goes by the server's own name for them. So someone who used one of them may
    have to choose it again.
- **2026-12-22, an input's name cut at its first accent** (new in 1.24.0). The Mac game asks for its inputs' names in the
  system's encoding, Mac Roman, of which the layer has the ASCII half. It stopped at any other character. So "Café Mic"
  was "Caf", a name wholly in another script was no input at all, and two names could become one.
  - The layer now writes a Latin letter without its accent and "?" for the rest (`plain` in `dw_cf.c`), as the game
    takes the bytes for UTF-8 on its menus.
  - Learn & Play reads the names whole and shows a blank for the letter, as its game does.
  - An input chosen under its cut name has to be chosen again.
- **2026-12-22, players 3 and 4's profiles were not written in the Mac game** (new in 1.24.0). The code that writes them
  looks the Steam layer up by its name in the whole process, as on the Mac. Here the layer was loaded to itself. So the
  log said `player 3 profile: "NAME" not written (the saves are not the app's own)`, and what the two changed was gone
  at the next start.

  The layer's names are now the process's (`g_shims` in `imports.c`). The run after has the line
  `written (the game saved its players)`, and the copy kept beside the file. Learn & Play had its own way and wrote
  them.
- **2026-12-24, Learn & Play's SSE on x86-64 is the processor's own** (not released). The recompiler's vector code was
  for arm64 alone. On x86-64 each SSE instruction of the game's ran as four operations in C, with a NaN check each. Its
  helpers are now the instructions they are named for ([the recompiler's SSE](../recompiler/README.md#sse)).
  - **Each helper against the instruction**: every pair of special values in every lane, 100 million random operands and
    every state of MXCSR, with gcc and clang, on an AMD processor and an Intel one. gcc 11 to 16, and clang 14 to 21 and
    23, passed a shorter run, with and without AVX. arm64's forms give what the C gives, under qemu-user, and its
    compilers see no change in the headers.
  - **Where the C had not been the processor's**, and now is. None of it showed in the song:
    - the sign of a NaN from `hsubps`, `addsubps` and their doubles;
    - min and max of a denormal with denormals as zero, which nothing in the game sets;
    - with clang and flush to zero on, `a - 0` and `a * 1` kept a denormal, as clang dropped the operation.
  - **The recompiler's differential test.** The change gives 700 of the 19,418 functions of the game's seven DLLs other
    machine code. The test judges each of them as it did before, in 24 cases, with gcc and with clang.
  - **On made-up data**, 855 of the 875 functions of the game and its DLLs that have such an instruction, with
    stand-ins for what they call: the same as before in all but 2 of 36,783 cases, which have the NaN of an `addsubps`.
  - **In the game**, on an i7-7700 with Ubuntu 26.04: one of its own songs with a made-up guitar, its frames in step
    with its sound, by test code that isn't in this repository.
    - Each function with SSE in it ran twice on the same data, with the helpers as they were and as they are: 28.6
      million calls of 117 functions in the song. Every register and all they wrote were the same. 94 functions can't
      run twice, as they call the system or through a pointer. Those have about a tenth of the song's SSE.
    - The game's sound is never the same twice. Where the guitar came in at the same sample, two runs of the old build
      differed by -31 to -118 dB in pieces of five seconds, beside a sound of -18 dB. An old run and a new one differed
      by the same in the same pieces, within 3 dB. Elsewhere any two runs differ by as much as the sound, of one build
      too.
    - Of the song's 27 notes, 19 had the same answer in nine runs: four of each build, and the one that ran each
      function twice. The other 8 were close calls, which two runs of one build answer differently as well. With the
      guitar a tenth of a second earlier, all but the first note had the same answer in four runs, two of each build.
  - **What it saves**: the whole game took 65% of a core in the song, and 100% before
    ([Performance](details/PERFORMANCE.md#learn--plays-route)).
  - **An update** from 1.24.0, by the setup's own steps on that PC: 56 of the 345 files compiled, and the objects those
    of a build from nothing. It took 22 minutes at three jobs, most of it the translation, and less than a quarter of a
    whole build's processor time.
- **2026-12-24, Learn & Play's D3DX is native** (new, not released). Of the five DLLs that the build translated, two are
  gone: Microsoft's d3dx9_42 and D3DCompiler_42, the largest.
  - **What the game does with D3DX** was logged first, call by call, in runs through the menus, a song, a lesson with its
    video, the tuner, the Guitarcade's menus and the Tone Designer: matrices, constant tables and 23 compiled effects.
    What else could reach it was read from the game's code and from its 2,964 models.
  - **The HLSL compiler is never called.** With the game's shader caches left out, so that every material was missing, it
    still wasn't: the shipped game has no way left from a material to the compiler. So there is no compiler here either.
    vkd3d-shader (LGPL) could stand in if one were needed: built to try, it compiled six of the seven HLSL files left in
    the game's archive as they are, and the seventh wants a define.
  - **The code** is 1,400 lines of this project's own (`win32_d3dx.c`, `win32_d3dx_effect.c`), over a library for its
    size: MojoShader and Wine have the effect framework, each with much more around it, and the game's memory layout
    would have been ours to write all the same.
  - **Checked** against the DLL with the player's own files, bit by bit
    ([Windows design](../windows/DESIGN.md#d3dx)), and by the pictures of the same routes with each, a Guitarcade game
    among them ([Windows testing](../windows/TESTING.md#d3dx)).
  - A multiplication of two matrices takes 24 ns instead of 200. A song makes about 20,000 a second.
- **2026-12-24, Learn & Play's videos are native** (new, not released). The build no longer translates `bink2w32.dll`:
  the Mac edition's library plays the videos, over FFmpeg's decoder ([design](../windows/DESIGN.md#video-bink)).
  - **FFmpeg's Bink 2 patch was not close enough.** Its pictures were about 41 dB from the DLL's, and drifted as a video
    went on. A second patch, ours, has what was missing, found by comparing what the two decoders make. Now each of the
    301,688 frames of the game's 394 videos is the DLL's, bit for bit.
  - **Found on the way**: two videos, the credits among them, end the game where the DLL is translated, in 1.24.0 too.
    The translation of a jump table lacks three of its cases
    ([the Windows plan](../windows/details/PLAN.md#open-issues)).
  - **Played**: the credits, and two lessons' videos: one to its end, one paused, resumed and left.
  - **With all three DLLs out**, D3DX's two and this one, the whole setup ran from the AppImage in a copy of a home
    ([how long](details/PERFORMANCE.md#learn--plays-route)). On an install of 1.24.0 the new AppImage started, then with
    the DLLs switched on again, then 1.24.0 once more: each linked its own program in 2 seconds.
- **2026-12-24, more of Learn & Play's C runtime is native** (not released). 84 more of msvcr100's functions are this
  project's code: strings, numbers from text, the calendar, sorting, paths, and `sprintf`'s `_s` forms. With those of
  1.24.0 that is 117 of the 220 the game imports ([design](../windows/DESIGN.md#libraries)).
  - msvcr100 is still translated, for the heap, files, exceptions and the start. The setup is not shorter.
  - Each was compared with the translated one: 3 million made-up calls of each on x86-64, and 100,000 on arm64 under
    qemu-user. (The `sprintf` forms had a million together, and those that answer with the present time one.) None
    differs. In 22 game runs with `LP_NATIVE_CRT=check`, 55 of them were called, 109 million times. None differed.
    Those runs were the menus, a song with its venue, one with a guitar's signal, a video lesson, the tuner, the Tone
    Designer, a Guitarcade game, Session Mode's band, the shop's place, two players' options and a new profile.
  - Not played: a two-player song, and anything on an arm64 PC or a Mac.
- **2026-12-24, both games on the same open libraries** (not released). Learn & Play's inflate and encryption are native
  now, and so are both games' 7-Zip archives: zlib-ng 2.3.3, the crypto of `shims/game` on the processor's AES
  instructions (arm64's are new), and the decoder of the LZMA SDK 26.06, on x86-64 and arm64.
  - Each was held to the game's own code on the same calls (`linux/test/crypto_test.c`,
    `win-x86/test/natives_compare.c`): made-up inputs, damaged ones, the games' archives and 2,242 custom songs. No
    difference on x86-64, nor on arm64 under qemu-user, where the Mac game's 7-Zip and all of Learn & Play's were run.
  - Both games ran from the start into a song on x86-64 with every call made both ways (`LP_NATIVE_CRYPTO=check`,
    `LP_NATIVE_ZLIB=check`, `RS_NATIVE_7Z=check`): no difference.
  - A start's 7-Zip archives take 0.75 s of CPU time in the place of 1.28 in the Mac game, and 0.80 in the place of 1.43
    in Learn & Play. On an i7-7700 with Ubuntu 26.04, Learn & Play's title takes keys after 2.27 s instead of 2.49
    ([PERFORMANCE.md](details/PERFORMANCE.md#zlib-aes-and-7-zip)).
  - Not measured on a real arm64 PC. The Mac, iPhone and iPad keep the game's own until somebody has run the native ones
    there ([Mac plan](../mac/details/PLAN.md#next-work), [Windows plan](../windows/details/PLAN.md#next-work)).
- **2026-12-24, the code the games can't reach is left out** (not released). Learn & Play and, on arm64, the Mac game are
  translated on the player's PC, and with them went whole libraries that nothing calls any more: the old online
  services. Learn & Play's translation also had the rest of thousands of functions twice
  ([Windows design](../windows/DESIGN.md#what-the-build-leaves-out),
  [Mac design](../mac/DESIGN.md#what-the-build-leaves-out)).
  - Learn & Play: 49,642 functions in place of 61,770, and its build a fifth shorter
    ([figures](details/PERFORMANCE.md#learn--plays-build)). The Mac game on arm64: 56,518 in place of 63,110.
  - Both were played through, screen by screen, with a trap in each function left out: the Mac game on x86-64 for 38
    minutes ([the route](TESTING.md#every-screen-with-traps-in-the-dead-code)), and Learn & Play for 33 on the build
    itself ([its route](TESTING.md#every-screen-of-learn--play-with-a-made-up-cable)). Neither reached one.
  - The first run of Learn & Play's did, in the DLLs: Direct3D's helper library keeps tables of functions right behind
    its jump tables, and leaving out what nothing refers to lost 77 of its functions. The run ended with the line that
    names the address, as it should. The translator now follows those tables.
  - The arm64 build of the Mac game has run under emulation alone, to a lesson's video. Neither game's has run on an
    arm64 PC or a Mac.
- **2026-12-24, both games on the same libpng and libjpeg-turbo, and the Mac game's own native Lua** (not released),
  on x86-64 and arm64. The aim is one current version of each open library in both games.
  - Each was held to the game's own code on the same inputs: the Mac game's on x86-64 (`linux/test/libraries_test.c`),
    arm64's to those answers under qemu-user, Learn & Play's, translated, on both
    (`win-x86/test/pictures_compare.c`). [Where the pictures may differ](DESIGN.md#libraries).
  - The test of Lua's interface from C found two of its 106 functions under the wrong names in the Mac app's list.
    0x100e0fc90 is `lua_setlevel`, not `lua_atpanic`, and 0x100e142d0 is `luaL_addlstring`, not `luaL_addstring`. So the
    Mac app's Lua adds a text to its end mark, not to its length. The table is right now; a build and a run on the Mac
    are owed ([Mac plan](../mac/details/PLAN.md#open-issues)).
  - In the game, on x86-64, offscreen: the menus, over a minute of a song and back, Guitarcade's list, and a clean
    end, with 14 of its Lua scripts loaded. A Guitarcade game itself was not reached, as it wants a cable. All 473
    scripts are the same in the test ([TESTING.md](TESTING.md#tests-in-the-repository)).
  - On arm64 the Mac game has all the native modules the Mac app has. That was not run on an arm64 PC yet.
  - Learn & Play's translation had no code for the start of its own JPEG decoder, on every edition. No JPEG ever came by
    to show it. Linux's has it since the build leaves out the dead code
    ([Windows plan](../windows/details/PLAN.md#open-issues)).
- **2026-12-24, a crash as a menu opens or closes** (not released). A test build crashed on the sound thread under load,
  16 seconds after a song's end. The fault is the original game's, in both games: the menus change a list of sound
  parameters on the game thread while the sound thread reads it, and nothing keeps the two apart.
  - The crash comes when the list becomes empty in the middle of a read. With a test mod that filled and emptied it all
    the time, each game crashed within two minutes, the Mac game in its own code, untranslated.
  - A lock is now between the two, in the fixes every edition shares ([Mac
    design](../mac/DESIGN.md#a-lock-on-the-menus-sound-parameters)). The sound thread only tries it. With it, neither
    game crashed ([TESTING.md](TESTING.md#unattended-runs)).
  - Four new hook points, so Learn & Play, and the Mac game on arm64, have to be built again. Not run on a Mac or on arm64
    hardware.
- **2026-12-24, a Raspberry Pi 5's graphics** (not released). Recorded frames of both games were drawn there without a
  window. Shading is the limit, not memory. The largest single thing was a setting of ours, 16x texture filtering.
  - The default filtering is now the game's own on that chip, which the driver calls V3D. Adv Display Settings and the
    installer's page show it.
  - `linux/gl/tile_gl.c` leaves out loading and storing that nobody needs: a depth about to be cleared, and a target
    about to be covered whole. That a draw covers its target is measured on the chip, not guessed.
  - Mesa's v3d has a trap: a depth given up in the middle of a pass and then cleared there is cleared ahead of the pass's
    earlier draws. So a depth is given up only as another picture's pass begins. A draw or a clear that comes to
    nothing (one that a mod hides, one with its writes off) begins none. A PC doesn't show that mistake: the recordings,
    and 800 made-up scenes, went through a model of the driver's passes, which found none.
  - The depth of the stage and of the highway can't be left out: in a few frames at the start both games read what the
    pass before left in it.
  - The figures: [Performance](details/PERFORMANCE.md#a-raspberry-pi-5). Not timed in play yet.
- **2026-12-24, all of it together** (not released). The day's changes above were made and checked each on its own. They
  are in one tree now, with the frame's hand-over on GNOME 48.
  - **What the entries above say of an update holds for each change alone.** Together they have six new hook points and
    leave out code by a list, so Learn & Play is built again, whole, and the Mac game on arm64 too: linking what 1.24.0
    built is refused, with the window that says so.
  - **Crypto++ is left out as well.** Its three calls are native, and its other 2,033 functions were dead. The first list
    of them was made from the old translation. Today's finds nine small functions more that led back to 23 of them. The
    game has 47,609 functions now, and 61,770 in 1.24.0 ([Windows
    design](../windows/DESIGN.md#what-the-build-leaves-out)).
  - **The setup's build** of Learn & Play took 21 minutes on the i7-7700, twice, where 1.24.0's took 32 and 33
    ([figures](details/PERFORMANCE.md#learn--plays-build)).
  - **In a song** on an i7-4790S, four runs each: Learn & Play takes 117% of a core, 159 in 1.24.0. The Mac game takes 79,
    and 78 in 1.24.0, which is the same within the runs' spread ([figures](details/PERFORMANCE.md#learn--plays-route)).
  - **The rules for a tile-based chip** work around the game's drawing calls. Seven recordings of both games' OpenGL
    calls, 6,500 pictures, are the same byte for byte as before any of it.
  - The Mac game's program for arm64 was translated too, not compiled: 55,309 functions with code of their own, and none
    of them calls one that was left out.
  - A test nobody had run found that the Mac game's video library no longer compiled for x86-64 after the change of the
    SSE. It does again.
  - **Played** on the Bazzite PC, offscreen and silent, with the pictures looked at: the title, the main menu, a minute of
    a song, a lesson's video and the credits in each game, in two runs. The second had rearmed-mods 0.23.0 loaded. One
    run ended by EXIT GAME and one by the window's button, all with exit status 0. Each game's song was played once
    more with the rules for a tile-based chip, Learn & Play's with the mods' displays over it.
  - **Compared as they played**: a song in each game, with every part that has a `check` switched to it. In Learn & Play
    that was 65,536 calls of the encryption, 8,192 of the inflate, 8 million of the C runtime, 15.7 million of the
    allocator, 31,821 of the song records and 4,096 of the 7-Zip archives; in the Mac game 8,192 of the archives. None
    differed. Then a song in each with the parts switched off, and the settings from their files.
  - The five tests against the games' own code passed on this tree too: `crypto_test` and `libraries_test`,
    `natives_compare` (5.8 million checks), `pictures_compare` (838,458) and `d3dx_compare` (267 million).
  - Not run: either game on an arm64 PC, and anything on a Mac.
- **2026-12-24, both games' videos by one decoder** (not released). The Mac game's 16 imports of its Bink library are
  bound to `libRSBink.so`, which plays Learn & Play's videos too: FFmpeg's decoder, as on the Mac. Two weeks before,
  they had gone to RAD's library, the game's own, as FFmpeg's pictures were not quite RAD's then. They are now.
  - What still differed, found by decoding made-up videos with both: in KB2g, RAD's 64-bit library moves a vector that
    points outside the picture inside, where `bink2w32.dll` repeats the edge. KB2j, which two of the Mac game's videos
    are in, has a rule of its own, and a flag that leaves the residue's edges unsmoothed.
  - 394 of 394 videos, 301,688 frames, are RAD's to the bit. The library decodes twice as fast as before.
  - On arm64 the setup no longer translates RAD's library. `RS_NATIVE_BINK=0` plays with it, on arm64 in a home set up
    with `RS_BUILD_BINK=1`.
- **2026-12-24, both games' songs by one Vorbis decoder** (not released). Wwise's decoder is Xiph's Tremor, its
  low-memory branch, changed by Audiokinetic to floating point and to a packing of its own. `shims/game/src/ak_vorbis.c`
  is that source changed the same way, behind the three functions the engine calls
  (`tools/targets/names/overrides/vorbis.list`, `win32.list`).
  - It was held to the Mac game's own code, called where it is in the image, and to Learn & Play's, translated: no
    sample differs ([TESTING.md](TESTING.md#vorbis)).
  - Learn & Play's translated decoder takes 2.8 times as long, and took six times as long before the recompiler's new SSE.
    The Mac game's own is x86-64 code, and took a third more.
  - Wwise's Kiss FFT went the same way, by its project's release 131.2.0 (`kissfft.list`). PortAudio, TLSF and TinyXML
    were looked at and left: PortAudio is Learn & Play's alone; TLSF shares out memory in place, with 32-bit words
    there; the engine uses TinyXML's objects directly, by 64 and 109 functions.
- **2026-12-24, Learn & Play's memory, and a C runtime from Wine** (not released). Learn & Play's setup downloads
  Microsoft's C runtime, and translates it with the game. Two steps toward doing without it:
  - **The heap.** Every thread of the game's waited for one lock to get memory, the sound's too. Now each keeps the blocks
    it frees, and `malloc` and `new` no longer go through the translated runtime
    ([Windows design](../windows/DESIGN.md#libraries)). `LP_NATIVE_HEAP=0` and `LP_HEAP=old` bring back what was.
  - **Wine's runtime.** `win-x86/crt/wine` makes `msvcr100` and `msvcp100` from Wine's source, translated. No build uses
    them yet ([its page](../../win-x86/crt/wine/README.md)). A test compares their answers with Microsoft's. It says the
    same on x86-64 and, under qemu-user, on arm64.
  - Played on two x86-64 PCs, unseen and silent. With Microsoft's runtime: the menus and a song. With Wine's: the menus,
    the same song and a video lesson. Not played on arm64, with real sound, or for long.
- **2026-12-24, Learn & Play sets up with nothing of Microsoft's** (not released). The AppImage carries Wine's C runtime,
  translated and compiled (`lp-crt.o`), and the setup links it in the place of Microsoft's two DLLs
  ([Windows design](../windows/DESIGN.md#libraries)). `LP_MSCRT=1` brings Microsoft's back, to compare.
  - **The setup from nothing**, with the game's folder given and the network cut but for PyPI: 33 minutes on the Bazzite
    PC, with three jobs and other work beside it. It asked PyPI for its three packages, and nobody for anything else.
    Microsoft's two DLLs, built after it to compare, took another 3.6 minutes.
  - **An install of 1.24.0** was started with the new AppImage, with `LP_MSCRT=1`, with `LP_MSCRT=0`, with 1.24.0 again
    and with the new one again. Each linked its own program, in one or two seconds. 1.24.0 can't link an install that the
    new AppImage set up. It says so, and starts the program that is there.
  - **Played**, unseen and silent: a song into its second minute, a video lesson, the Tone Designer, a Guitarcade
    game to its tuner, Session Mode's band, two players as far as a song's tuner, a new profile and the credits. The song
    also with rearmed-mods 0.23.0 loaded. All ended with exit 0, and no log has a fault.
  - **Half an hour in one go**, on a second PC: Nonstop Play, the same short song nine times to its end. The game's heap
    had 180 MB after five minutes and 182 at the end. With Microsoft's it had 194 after five of those songs, where Wine's
    had 181. The count of open handles rises by two a song with either.
  - **The saves** go both ways. A profile made or saved with one C runtime was read, and saved again, with the other.
  - **Songs with names outside ASCII** were missing with Wine's runtime at first. It read their names in Windows' code
    page 1252, and the disk has UTF-8. Now three of them, one with a name that isn't UTF-8, were in the list beside a
    plain one. The one with a Japanese name was played.
  - **Its speed** is the same with either runtime ([Performance](details/PERFORMANCE.md#learn--plays-route)).
  - **What is left of Microsoft's** in the program was looked for, function by function. All are the game's, this
    project's or Wine's. The game's own exe has about 4 KB that Visual C++ put into every program: the start-up code and
    the compiler's helpers. Its copy protection has a whole C runtime of Microsoft's, in the exe's section `.UBX0`. None
    of that is translated, so it isn't in the program.
  - **arm64**: the AppImage builds, and `lp-crt.o` answers as on x86-64, under qemu-user. No game was run with it there.
- **2026-12-25, both games on the same libraries, all of it together** (not released). The videos, the Vorbis decoder, Kiss
  FFT and Wine's C runtime went on top of the changes above.
  - **Held to the games' own code again**, in the day's translation: Learn & Play's encryption, zlib and 7-Zip (5,771,603
    checks), and its PNG and JPEG (838,458). None differs. zlib, PNG and JPEG were done with either C runtime, as a
    damaged picture leaves libpng by the runtime's `longjmp`.
  - **The same route played twice in each game**, with everything native and with every switch back to the game's own: the
    title, a large profile, a minute of a song, out of it, the menus. In the Mac game a lesson's video too. All on the
    Bazzite PC, offscreen and silent. The screens are the same. So are the saves, but for the times in them and the
    venue, which the game draws by lot.
  - **Every check on**, in Learn & Play and the same song: Vorbis 131,072 calls, encryption 65,536, inflate 8,192, 7-Zip
    4,096, the allocator 12.6 million, and none differs. `LP_NATIVE_CRT=check` counts `_strnicmp`, for which Wine's runtime
    has another number of the same sign.
  - **A recorded guitar** through a made-up cable reached Kiss FFT, which no run had before: 32,768 transforms, none
    different.
  - **Some gains are smaller together.** The Vorbis decoder and Kiss FFT were measured before the recompiler's new SSE.
    With it Learn & Play's own Vorbis takes 2.8 times as long as the shared one, not five times, and its own Kiss FFT is
    as fast ([figures](details/PERFORMANCE.md#vorbis)).
  - **Both games start sooner**: Learn & Play's title takes keys after 2.25 s on an i7-7700 and the Mac game's after 2.11,
    where 1.24.0 needs 2.52 and 2.46 ([figures](details/PERFORMANCE.md#zlib-aes-and-7-zip)).
  - **The setup's build** of Learn & Play took 16 min 42 s and 16 min 40 s on that PC, where 1.24.0's took 32 and 33
    minutes ([figures](details/PERFORMANCE.md#learn--plays-build)). The Mac game was set up by the AppImage from its files
    alone, with no network, and started into a new profile.
  - **Two old faults of the translator** went with it, as Learn & Play is translated again anyway: a switch in its video
    DLL, which ended the game at the credits, and one in its JPEG reader. The C of the Mac game, and of Learn & Play as
    Linux builds it, is the same as without.
  - **arm64**, under qemu-user alone: every check in the release's container, and the Mac game, translated and linked with
    all its native modules, through the menus to the end of a lesson.
  - Not run: a real arm64 PC, a Mac, and a guitar's tone heard by anybody.
- **2026-12-24, Learn & Play's own thread takes a tenth less, and both games' memory is on huge pages** (not released).
  - **The recompiler's C for the 32-bit game** has four new forms ([the recompiler](../recompiler/README.md)): a register
    plus an offset as one addressing mode, x87 values in locals over a whole function, the busiest calls through a
    pointer compared with what they mostly reach (`tools/targets/win-x86/likely.map`), and two switches of the
    compiler's.
  - **Its results are the same**:
    - the recompiler's suites, with gcc and clang, and for arm64 under qemu-user. A new one, `x87cases`, makes up x87
      functions and holds them to Unicorn and to the form with every instruction on `rc_ctx`;
    - the differential test of the game's seven DLLs: 9 mismatched cases in 19,418 functions, each of which the
      translator before gave too;
    - in the game, on an i7-7700: each function that doesn't call the system ran twice from the same state, as it was
      translated before and as it is now. That was 10 million calls of 3,219 functions, in the menus and a song, and
      1.07 billion writes. 93 calls differed, by one or two in a count that other threads change too;
    - a whole build by the setup's own steps, with clang 21, played a song with rearmed-mods 0.23.0 loaded, and went
      through the menus.
  - **What it saves** is in [Performance](details/PERFORMANCE.md#learn--plays-route), and huge pages
    [beside it](details/PERFORMANCE.md#huge-pages).
  - **For the player** all of it is one translation, the same one that the SSE form above needs.
- **2026-12-24, Learn & Play's drawing** (not released). In a song the game's thread spent two fifths of its time in the
  engine's drawing of its meshes and the Direct3D layer below it. The functions that take most of it are native now, and
  the way into the layer is shorter ([Windows design](../windows/DESIGN.md#native-drawing)). Measured on an Intel Core
  i7-4790S held at 3.2 GHz, with its HD Graphics 4600 and Ubuntu 24.04, at 800x600 and 60 frames a second, in the venue
  of one song:

  | | The game's thread, % of a core | Its instructions a frame | All threads |
  |---|---|---|---|
  | Before (with the SSE change above) | 73.4 (71.9 to 75.6) | 36.2 million | 117.2 |
  | After | 61.7 (59.4 to 62.8) | 28.4 million | 104.0 |
  | And only the vertices that the draws read copied | **55.6** (54.3 to 58.1) | 27.1 million | 97.4 |

  Four runs of 45 s each, in turn. The last row was measured later, in turn with the program of the row above it, which
  came out at 60.9 then (58.8 to 63.2). The parts, switched on one after another within three runs of 140 s, every half
  second another one, so that all see the same song:

  | | Points of a core |
  |---|---|
  | a call straight to the layer's method | -1.7 |
  | no mutex beside the context | -1.2 |
  | the shader program in use no longer tracked | -1.1 |
  | the engine's drawing native | -3.9 |
  | the vertices copied once | -2.6 |
  | only those that the draws read | -3.7 |

  - Each figure is good to about half a point. The same code measured against itself in those runs came out 0.6 higher,
    0.7 lower and 0.7 higher, 0.2 in the mean.
  - Two parts have no switch. One is how the layer finds its objects. The other is that it looks for the vertices a draw
    reads only when there is something to upload: for 27 of 293 indexed draws a frame, not for all of them. To keep what
    it found, and to look with vectors, saved too little to see here.
  - Most vertices that the game sends are of no use: 23.9 GB from the start through those 45 s of the song, of which the
    draws read 1.5. Of the 3.7 points, 2.6 are for the streams that are written for every draw, and 1.1 for six large
    static buffers.
  - The longest frame of the 45 s: 20.1 to 22.9 ms before (six runs), 25.0 to 30.3 with the drawing native (ten), and
    19.9 to 20.3 as in the last row (four). In between, a mesh with a stream that had no buffer yet had what its other
    streams were filled with read back from the GPU.
  - The layer alone, with the recorded calls of that song, four runs each, in turn: 3.30 ms a frame of the thread before
    and 2.24 ms after. The search for the vertices is 0.6 ms of that, the largest step.
  - The pictures of the recorded start, menus and song are the same to the byte before and after, on that PC and on the
    Bazzite PC. In the game, 8.4 million calls of the drawing were compared (`LP_NATIVE_DRAW=check`), with no
    difference, and as many again with rearmed-mods 0.23.0 loaded. Half a million times what a draw reads was held to
    what its buffers had been sent (`LP_D3D9_FILL=check`): nothing was missing.
  - Not run on arm64 hardware. Its tests pass under qemu.
- **2026-12-24, Learn & Play's busiest functions are native** (not released): the engine's walks through its scene, four
  long loops, the note detection's spectra, two of the sound engine's effects, and at the start a JSON object's new
  member put in its place and how a file is looked for in the mounted archives ([Learn & Play
  design](../windows/DESIGN.md#libraries)).
  - **Against the game's own code, translated, in one process** (`win-x86/test/engine_compare.sh`), on made-up inputs:
    16 million checks of the walks and their sums, 376,000 of the loops, 150,000 of the spectra, 52,000 of the effects,
    240,000 of the JSON objects, 1.4 million of the look-ups and 88,000 questions to file systems on x86-64, and 4
    million, 95,000, 32,000, 10,000, 20,000, 260,000 and 22,000 on arm64 under qemu-user. No difference, and for the
    spectra none beyond their margins. 59 wrong forms of the native code were made on purpose, and the comparisons
    noticed each.
  - **In the game**, on an Intel Core i7-7700, one of its own songs from the title to the list after it, with every call
    made both ways: 67 million of the walks' and 16 million of the loops', no difference. On an Intel Core i7-4790S the
    same of another song with sound: 65,000 of the spectra's, no difference. And a sign-in with 1,949 songs mounted:
    243,000 of the JSON objects' and 2 million of the look-ups, no difference. In the tuner and a song with a recorded
    guitar, on the Bazzite PC: 262,000 of the spectra's and 1.3 million of the effects', none. That run was with every
    other part compared too, in a program made of the whole translation.
  - **The spectra** aren't the same to the last bit. On 40 blocks recorded in a song, a spectrum is apart by less than
    3e-7 of its highest place, and the pitches by 1e-6 of theirs. Each block's highest pitch is at the same place.
    - Two of the game's own detectors, one on each, gave the same note in 73,000 blocks and the same 773,000 answers of
      the game's judge of a song's notes (`detection_compare`; made-up guitars and four recordings). In the lists of
      weaker notes 39 places had another one. Samples a float's last digit apart change as many.
    - With digital silences cut into the recordings, 82 notes of 259,000 blocks and 21 of 2.1 million answers were
      others. Samples a last digit apart change 48 and 24.
  - **What it saves**: 6 points of a core on the game's thread, and 3.6 on the note detection's. Two of the sound
    engine's effects save 0.7 points on its thread. The second the game stood still after the sign-in is gone, and a
    large library is ready in half of the time ([Performance](details/PERFORMANCE.md#learn--plays-route)).
- **2026-12-24, the Mac game reads its JSON natively** (not released). Learn a Song stood still for 262 ms as it opened
  with 1,949 songs, and for 182 ms as it closed; Lessons for 253 ms as it opened. Now it is 127, 54 and 28
  ([the figures](details/PERFORMANCE.md#the-menus-pauses)).
  - It is what Learn & Play has since 1.24.0, by the same rules, in one source for both games (`json_values.h`).
  - A new member of an object goes to its place in one move, where the game moved the others one by one with their
    counts. Mounting 1,949 archives takes 5.9 s, 6.5 before.
  - Lessons looks through the songs once, not once for each of its 51 lessons. Learn & Play does so too.
  - The profile's save is compressed at zlib's level 5, as Learn & Play's is.
  - The song list asked for the local time several times for each song, and glibc looked at `/etc/localtime` each time.
    The program names that file in `TZ`, and it is read once.
  - A letter past ASCII in a profile was left out of the save, and of what was read: glibc's C locale has none. The
    Darwin layer's `mbtowc` and `wctomb` now answer as the Mac's do.
  - Checked: `json_test` on x86-64 and, under emulation, arm64. In the game on x86-64 with `RS_NATIVE_JSON=check`, with
    185 and with 1,988 archives, through Learn a Song, a save, Lessons and a song's page, and with Seven-String Guitar:
    29 million answers compared, none different.
  - Not run in the game on arm64 hardware, nor by a player.
- **2026-12-24, Learn & Play's build in 10 to 12 minutes** (not released), from 25 with gcc and 18 with clang on a
  4-core PC, with all five DLLs still in it ([figures](details/PERFORMANCE.md#learn--plays-build),
  [design](DESIGN.md#installer-and-build)).
  - The translator spent more than half its time in Capstone's Python module, which copies an instruction's parts again
    at every look. It now reads each instruction once. The C is the same, file by file.
  - The game's files, and those of the DLLs where some are built too, are compiled side by side, by the memory that is
    free.
  - The functions that take no time in the game are compiled at `-O1`. The first list was of all the functions that ran,
    22,000 of 50,000. Then the whole game was measured at `-O1`, and it was as fast. So the list is now of the 4,200
    that take the time, and it is there to be safe.
  - Played after it, unseen: the start, a song, its pause menu and the way out, with gcc's build and clang's. On an
    arm64 PC nobody has built with it yet.
- **2026-12-25, the three together: Learn & Play takes half of the processor it did, about as much as the Mac game**
  (not released). The recompiler's faster C, the native drawing and the native functions of the engine, each measured by
  itself above, in one program.
  - **What it takes** in a song on an Intel Core i7-4790S: 81% of a core, 166 in 1.24.0; its own thread 46, 83 before,
    and the Mac game's 47. Four runs each of five programs, in turns
    ([Performance](details/PERFORMANCE.md#measured-runs)).
  - **Native against translated**, on the joined translation: 12 million checks of the walks through the scene, 282,000
    of the loops, 66,776 of the spectra, 30,000 of the JSON objects, 226,697 of the look-ups in archives, 6,000 calls of
    the sound effects and 60,000 made-up draws on x86-64. The same on arm64 under qemu-user, with 20,000 draws. No
    difference, once two things on arm64 were put right:
    - the program's own files had let the compiler make one instruction of a product and a sum, which rounds once. The
      native expander of the sound engine differed from the game's in most calls for that. They are built as the game's
      code is now;
    - the check of the spectra's window had taken one NaN in place of another for a difference.
  - **In the game**, with a recorded guitar in a made-up cable, on the Bazzite PC: the menus, a song in its venue with
    the pause menu and the Riff Repeater, a lesson and its video, a Guitarcade game played by that guitar, and the Tone
    Designer. Once as the setup built it, with rearmed-mods 0.23.0 loaded; once with every native part compared with the
    game's own: 67 million calls of the scene's, 17 million of the drawing's, 8 million of the loops', 131,000 spectra,
    524,000 of the sound effects' and 65,000 look-ups, none different. And a song for four players.
  - **The pictures and the saves** are as 1.24.0's on the same routes. The save after a whole song with nothing plugged
    in differs in its times and in the venue, which the game draws by lot. With the recorded guitar the two differ in
    single notes too, hit or missed, as two runs of one program do.
  - **The setup's build** with this alone took 27 min 12 s and 27 min 56 s on an i7-7700 with gcc 15, and 31 min 43 s
    and 33 min 21 s with 1.24.0 ([Performance](details/PERFORMANCE.md#learn--plays-build)).
- **2026-12-25, all of these days' work in one build** (not released). The open libraries of both games, the core's
  changes, the folders' names kept, the Mac game's JSON, the picture's age and the shorter build were each made on a tree
  of their own. They are one tree now.
  - **What it gives**, both games in one song on an i7-4790S: Learn & Play 75% of a core, 165 in 1.24.0; the Mac game 79,
    83 in 1.24.0 ([Performance](details/PERFORMANCE.md#measured-runs)). 1,949 songs are mounted in 1.7 s in Learn &
    Play, 11.1 in 1.24.0, and in 1.2 s in the Mac game, 6.3 to 7.5 in 1.24.0
    ([Performance](details/PERFORMANCE.md#start-up-and-first-play)). The setup builds Learn & Play in 7 min 15 s
    on an i7-7700 with gcc, where 1.24.0's took 32 and 33 minutes
    ([Performance](details/PERFORMANCE.md#learn--plays-build)).
  - **What didn't fit together**, and is settled:
    - The Mac game's program for arm64 no longer linked: how long a string is was native twice, once in `efd` and once in
      the new `text`. The second stays, the faster one.
    - Wine's C runtime was translated before the translator changed. It is translated again, and its sum is another.
    - There is no DLL to build any more. So the progress of the setup counts the game's part alone.
    - The time a frame may take for the songs' mounting is 16 ms in both games, as in 1.24.0. It had gone to 8 in the Mac
      game for a while, before its JSON was native.
  - **Held to the games' own code** on x86-64, on the translation made here: 12 million checks of the walks through the
    scene, 282,000 of the loops, 66,776 of the spectra, 226,697 of the look-ups in archives, 30,040 of the JSON's
    members, 6,000 calls of the sound effects, 20,000 made-up draws, 5.7 million of zlib and the encryption, and 838,458
    of the pictures. None different. The Linux edition's suites pass on x86-64, and under emulation on arm64.
  - **Played**, unseen and with the pictures looked at, on the Bazzite PC:
    - each game's title, menus, a song and out again, a lesson's video and the Tone Designer; Learn & Play's credits;
    - Learn & Play with every native part compared with the game's own, and a recorded guitar in a made-up cable: a song
      in its venue, the pause menu, the Riff Repeater, a lesson and a Guitarcade game played by that guitar. 67 million
      calls of the scene's, 17 million of the drawing's, 524,000 of the sound effects', 262,000 of the Vorbis decoder's,
      none different. And once with every native part off;
    - the Mac game with its JSON compared, 12 million answers, and its 7-Zip archives; none different;
    - each game with rearmed-mods 0.23.0;
    - the Mac game's arm64 program through a song, under emulation.

    The saves are the same but for their times and the venue, which the games draw by lot.
  - Nobody has played it on a screen yet, nor on arm64.
- **2026-12-26, Learn & Play's C runtime is this project's own, and nine more of the engine's functions are native**
  (not released).
  - **The C runtime.** The native functions had all but 22 of the 268 names that the game takes from `msvcr100` and
    `msvcp100`; Wine's code, translated, had those, and the state that the others share. Now native code has all of
    them ([DESIGN.md](../windows/DESIGN.md#libraries)). It was written from Microsoft's documentation and from what
    the functions answer. So the AppImage carries no code under the LGPL for this, and the question of whether it may is
    gone. Wine's can still be built in, for comparing (`LP_CRT=FILE`), and Microsoft's asked for (`LP_MSCRT=1`).
  - **Held to Microsoft's**: 927 lines of answers, and 153,815 calls of the names that were left,
    each made both ways, in five time zones: the results, `errno` and all of the memory. None different, but for what
    [the design](../windows/DESIGN.md#libraries) names.
  - **The engine's functions**: an emitter's particles as pictures, the sprites' steps, an effect's tracks, the textures
    of the second kind of shader, a step over a map of names, the beams of light, a line through heights and the search
    by an object. They take from under a third to four fifths of the time that the game's own took, and answer the same
    to the last bit on made-up data: 57,000 checks of the particles and sprites, 279,000 around the highway, 252,000 of
    the searches and 60,000 draws. The tests noticed each of 41 mistakes put in on purpose.
  - **What that gives** is small, as it had to be. Learn & Play in one song on an i7-4790S takes 67.4% of a core,
    68.8 before, and its own thread 37.6, 38.5 before: six runs each of the two programs, in turns, in two venues. By
    the profiles, the thread spends 2.8% of its time on these functions in a song, 4.1 before; 2.4% in the menu, 3.6
    before; and 2.2% in the song list, 3.1 before.
  - **What is left translated and why.** Scaleform's drawing takes 2% of the game's thread in a song, 7 in the menu and
    11 in the song list, spread over about 200 functions, none of which has more than 0.6%. So no single one is worth
    it, and all of them would be the library over again. Of the engine, no function that is left has more than about
    0.7% in a song; the first few mostly call others.
  - **Two builds are the same again.** Whether a function returns was decided by each of the translator's workers for
    itself, and on a cycle of calls the answer depended on which one was asked about first. So the program could differ
    from build to build. It is decided once now, for all of them, as the Mac's front end does. The game's
    C is the same from three workers and from seven.
  - **Held to the game's own code**, on a fresh translation: 24 million checks of the walks through the scene, 564,000
    of the loops, 450,000 of the note detection, 451,000 of the look-ups in archives, 5.8 million of zlib, the
    encryption and 7-Zip, 838,000 of the pictures, and what the engine's functions above have. No difference but one, in
    133,006 checks of the spectra: a value 1 part in 100,000 of the loudest off, at the edge of what that test lets
    pass, and the tree before these changes has the same one. The Linux edition's suites pass on x86-64.
  - **Played**, unseen, on the Bazzite PC: the menus, a song and out again, by default, with every native part compared
    with the game's own (67 million calls of the scene's, 17 million of the drawing's, 8 million of the particles', 4
    million around the highway, none different), with rearmed-mods 0.23.0, and with the engine's native functions off.
    And the Mac game, once. Nobody has played it on a screen yet.
  - **On arm64**, in emulation alone (qemu-user), as no PC of that kind was at hand: the C runtime's 927 lines and
    153,815 calls, 28,500 checks of the particles and sprites, 70,000 around the highway, 126,000 of the searches and
    10,000 draws, none different. And the game, translated for arm64, with pages of 16 KB: the menus, a song and out
    again, unseen, and with nothing drawn.
  - **The translator's own tests**: its cases of dropped code, exceptions and x87, and three other Windows DLLs
    against Unicorn, 4,141 functions, none different.
- **2026-12-27, the mod interface of 1.25.0 in the Mac game** (not released). Run on x86-64 (Fedora-based, Mesa, OpenGL),
  offscreen, silent and without a guitar, into Learn a Song.
  - With a build of rearmed-mods that uses the shared file edits, the `note_names` and `trail` samples and a small mod
    with two settings: the mods loaded, the names were on the notes, and the settings page opened over a song, changed
    both and closed. The feed gave a client `selected`, `start`, `time` and `pause`.
  - With rearmed-mods 0.23.1 as released: it loads, and makes its tunings and default tones as before.
  - It showed that Escape, held on the settings page, went on to pause the song. A held key is now whose its first press
    was, until it is let go (`mod_keys.c`, every edition). Shown by `test_mod_api`; not run in a game since.
  - Not tried: a real Control+O, the page's row in the game's menu, three or four players, a guitar, Learn & Play.
- **2026-12-28, the DLC downloads with Steam's window in front far less often** (not released). Steam brings its window
  to the front for each command line it is handed, started with `-silent` or not, and the setup handed it one or two for
  each DLC: 310 for the 219 of one account.
  - **Looked at on a hidden screen** (Xvfb with openbox) with a signed-in Steam on the Bazzite PC: the window is in
    front 0.1 seconds after the line. A line with four `+download_depot` brings it up once, and Steam runs all four at
    the same time. A failure's line has no depot's number.
  - **So the DLC go 20 to a line** (`gamefiles.DlcFetch`, `rs_install.steam_commands`). The installer's own code asked
    that Steam for eight depots: two lines, six downloaded and two without a depot, in four seconds. The account had no
    DLC of the game there, so those were free ones (Steam's own runtimes). A whole setup with an account's DLC is owed.
- **2026-12-29, the Mac game on a Raspberry Pi 5** (not released). Cross-built, with Mesa 24.2.8, offscreen and silent.
  - It ended in the driver as Walk This Way started, every time: `rebind_sampler_views` of Mesa's v3d, called from a
    whole upload of a one-level texture, goes through a gap in the last draw's textures. An older build of ours did it
    too, and `RS_GL_TILES=0` made no difference.
  - With uploads in halves after such a draw (`linux/gl/halves_gl.c`) the song played, at 45 to 50 frames a second at
    800x600. `halves_gl_test` ends in the driver there with `RS_GL_HALVES=0`, and passes without.
  - Learn & Play played a song on the same Raspberry Pi at 58 frames a second at 640x360.
  - Not tried: a screen, a guitar, a Raspberry Pi 4.
- **2026-12-29, Learn & Play has the nine functions that only the Mac game had as native code** (not released): a string
  added to and let go, a map of names looked over for what nothing holds, the thing of an entity's id, the modifiers of
  a mesh begun and ended, two filters that take a constant level out of the sound, and four filters in a row.
  - **Held to the game's own code** on a fresh translation, x86-64, three seeds: 450,192 checks of the strings, 49,500
    of the reverbs, 58,697 of the other effects, 207,000 of the searches, 110,013 around the highway and 3.7 million of
    the scene, none different. The tests noticed each of 17 mistakes put in on purpose.
  - **The string test had a hole, now closed.** The thread it ran on had no lists of free blocks, as the game's threads
    have, so every block went the game's own way and three of the mistakes passed. It makes the lists now and fails if
    no block comes from them.
  - **What that gives**, game's own to native: a string in a block 244 to 149 ns, in the string itself 62 to 43; a map
    of names 25 to 33 to 16 ns a name; an id's thing 61 to 49 ns. The filters and the modifiers gain nothing that can be
    measured. They are here so that both games run the same way. No whole song was timed.
  - **Played**, unseen and silent, on x86-64: the menus, a song and out again, by default and with the native parts
    compared with the game's own (33 million calls of the scene's, 12 million of the allocator's, 8 million of the
    searches', 4 million around the highway, 2 million of the reverbs', none different).
  - **On arm64**, cross-built and in emulation alone (qemu-user): 40,064 checks of the strings, 4,400 of the reverbs,
    18,400 of the searches, 9,994 around the highway and 122,294 of the scene, none different, and none of the four
    filters. No game run was made on arm64.
  - **The limiter on arm64.** Its test found a difference in about 1 round of 100 there, before these changes too. It was
    the test's: the compiler for arm64 leaves out the translated game's way of a float through the x87 and back, which on
    x86-64 makes a signalling NaN a quiet one and a number next to nothing 0. The native limiter does both on either
    processor. Without such numbers 195,000 comparisons of the sound's test, 10 seeds, had none different. Nobody can
    hear the difference: it is below 10^-37.
  - Not tried: a screen, a guitar, the mods of other projects.
- **2026-12-29, both games on an M1 with Asahi, and Vulkan's slow menus there** (not released): Mesa 26.3.2, KDE Plasma
  on Wayland at 60 Hz, cross-built from this branch.
  - **Played**, silent and with the keys from a script: menus and a song in both games, with OpenGL and with Vulkan,
    with rearmed-mods. Unseen, the Mac game reached or passed 60 frames a second at 1280x720 and Learn & Play 58 to 60.
    Learn & Play played the song again with its native parts compared with the game's own, the nine new ones in: 33
    million calls of the scene's, 11 million of the allocator's, 8 million of the searches', none different.
  - **On the MacBook's own screen Vulkan came to 41 to 55 frames a second in the Mac game's menus, OpenGL to 57 to 60.**
    The drawing wasn't the cause: unseen, Vulkan was the quicker of the two. The game's part was 8 to 10 ms, and many a
    frame was on the screen after three refreshes, not two. A third frame under way brought up to 60 when it was tried.
    `rsl_third_frame` turned it down each time, as each was 4 to 12 ms later, for a quarter of a refresh allowed.
  - **Now** that rule takes a twentieth more frames, each up to a refresh later, on a screen of less than 80 Hz. The same
    menus have 56 to 60 with Vulkan, averaged over ten seconds, each picture about 46 ms after its beginning, for 34.
    Learn & Play has 50 to 53 with two there, and 55 to 60 with three, in its song too. The Mac game's song had 60
    with the rule out of play: the window had no vertical sync from the song's load on. How late OpenGL's
    pictures are there wasn't measured.
  - **A look at two frames that fell into a load** had then turned the third down for half a minute, at 45 frames a
    second. The next try on such a screen comes after five seconds now, then ten, twenty and forty. Two runs of the
    menus with that, 90 seconds each, had no such stretch.
  - The test has both desktops (`vk_picture_test third`), and its rows no longer depend on one another's random numbers.
  - A virtual screen of KWin's on the same MacBook didn't show it: 60 frames a second with two under way.
  - Not tried: a guitar with it, other desktops at 60 Hz.
- **2026-12-29, the Android beta on top of the Vulkan renderer and the new settings page** (not released): the same app
  as before ([its status](../../android/README.md#status)), whose button is now in a section of its own on the page.
  - **Not obeyed on a phone**: HDR, Multithreaded GL Engine and Resolution, which a PC's settings may have and which go
    along with the first copy. The game's own menu shows the first two as `NOT ON A PHONE`.
  - **The newer trials for less guitar delay** are in the app's settings, under Advanced. The Mac game's app reads its
    settings after its libraries are loaded, so the ring of the smaller sound block is set up by the app's start.
  - **Checked** on x86-64 Linux: the suites of [TESTING.md](TESTING.md), `check-gles` and `android/check.sh`. An
    AppImage made with the app's parts built both games' apps on a PC with no SDK in its path, in 7 and 12 minutes. A
    song in each game on Linux, unseen and silent, with rearmed-mods, Learn & Play with OpenGL and with Vulkan.
  - **On the Android 16 emulator** each app, as a build for tests, played a song to its end, with ten trips to the home
    screen on the way and no fault. A 64-frame sound block was in force in both, and Resolution, HDR and Multithreaded
    GL Engine had no effect. The Mac game had 14 frames a second in the main menu before the song and 8 after it, there
    alone: a build of 26 December had 8 after a song too, and the phone 59 to 60 in its last minutes. Why wasn't looked
    into.
  - Not tried: this build on a phone, a guitar with the smaller blocks there, and a Mac's or an iPhone's build of the
    shared code.
- **2026-12-29, the controller buttons for mods in the Mac game** (not released). Run twice on x86-64, unattended, with
  no keyboard: a build of rearmed-mods that reads a controller, and a script in the controller's place.
  - The edit of `ui_inputactions` went in. These worked: select and back, Path/Input, Tools, filter, reverse sort, next
    group, favourite, search, playing a song, tone switch, pause and resume, next section, and Riff Repeater.
  - The sample `remote.c` showed that a listener couldn't tell a held button from a new press: Start held for 1.5 s
    paused the song and went on with it. The event now says so (`repeat`), and the sample asks. Shown by `test_mod_api`
    for the event; the sample has not been run in a game since.
  - Not tried: a real controller, Learn & Play, the settings page by a button, the window losing the focus, Multiplayer,
    Session Mode, the Tone Designer, the Guitarcade.
- **2026-12-30, what a review found in the low-delay trials, and Learn & Play on a Mac again** (not released).
  - **The game could stop with nothing playing.** With **Render sound when it is needed** on, the Mac game's engine
    rendered only for a callback of the output. The game's silent output has none, so its ring stayed empty. After 100 ms
    without a callback the thread now goes by the engine's own signals (`audio_ask.c`; `test_audio_ask`).
  - **The guitar dropped out with a smaller block and the output's buffer as it was.** Five blocks of 64 don't hold an
    output of 256 frames and what two clocks drift apart. A made-up run of ten minutes at 50 parts in a million lost 55
    blocks. The buffer now follows the block, in both games and every edition, and the queue is trimmed before it is full
    when it is set larger: none lost at 64, 128 and 256 frames a call (`test_audio_in`).
  - At 64 and 32 the guitar's input compared the device's smallest buffer with 128. It compares it with the block now
    (`edits.map`).
  - Learn & Play's sources for a Mac, an iPhone and an iPad missed two headers and a folder of them, and seven of the
    Mac's test suites failed on things that only Linux has. Corrected without a Mac here: GitHub's compiles and runs them.
- **2026-12-31, the Vulkan renderer behind a covered window** (not released). Found in review: on Wayland without
  `wp_fifo_v1` a present could hold the game until its window was seen again. Tried on x86-64 with AMD's driver (Mesa
  26.3.1) in a headless KWin, with that protocol hidden and no frame said to be shown for 20 s from the first on.
  - Before, the Mac game stood still for those 20 s (120 frames in the first 24.6 s). Now it goes on (1,080 frames in
    21.2 s), and Learn & Play does. Seen again, both come back to the rate they had.
  - The window's own test has one frame of 4.7 s before, and none over 0.14 s now. With a driver that doesn't tell when
    a frame is there, the newest frame is shown, and no present waits.
  - Not tried: a real desktop without the protocol, and NVIDIA's driver there.
