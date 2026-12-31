# How the Linux port works

The Linux port runs the x86-64 Steam build of Rocksmith 2014 for macOS on an x86-64 Linux PC. The Mac edition
translates that code to C for arm64. Here the CPU is the one the code was built for, so the code runs as it is,
untranslated, under RS Re-ARMed's own loader and Darwin layer (`linux/`). The parts of the game that tie it to
macOS, Steam, Ubisoft's services and the Mac's system libraries get the answers the Mac app gives, mostly from the Mac
app's own sources.

On an arm64 Linux machine the game is translated as the Mac edition does it, in the same program, with
`src/translated.c` in the loader's place (a beta, new in 1.24.0). [ARM64.md](ARM64.md) has that analysis, and where it
stands.

- For players: [INSTALL.md](INSTALL.md)
- Status: [PLAN.md](PLAN.md)
- Builder's notes: [linux/README.md](../../linux/README.md)

## Overview

The x86-64 code of the Mac game already suits an x86-64 PC, so none of it is translated. A loader maps the game's
program as it is, and answers the 681 things it imports, from macOS and from the libraries that come with the game
(Cg, Steam, RAD's Bink). Linux pieces stand in for all of them but the 98 that nothing calls and Bink's 16, which the
Mac edition's Bink library answers, built for Linux (not released; in 1.24.0 RAD's own does).

In the drawings:

- black is the game's own code, run as it is
- red is RS Re-ARMed's
- grey is the system's, and the player's Steam
- dashed is a mod, if the player adds one
- dotted is never called
- a thick arrow is where native code is reached through a patch

From the download to a running game:

```mermaid
---
config:
  look: classic
  flowchart:
    wrappingWidth: 320
---
flowchart TB
  appimage["The AppImage<br>built on Ubuntu 22.04, for glibc 2.35<br>and up: the program, its libraries,<br>SDL 3 and the setup, nothing of the game"]
  client["The player's own Steam<br>downloads the Mac game's depot, 221682,<br>and the account's DLC (download_depot),<br>though it installs the Windows game"]
  setup["The setup: rs_install.py setup<br>decrypt.py takes SteamStub off the<br>game's program, into image/, with<br>RAD's Bink library beside it,<br>then gamefiles.py copies the game<br>into ~/.local/share/rs-rearmed/game"]
  start["The start: rs_install.py<br>the settings, steam.env, Steam's saves<br>copied once, an offline Rocksmith.ini,<br>then rs-rearmed --image … --run …"]
  appimage --> client --> setup --> start
  classDef rs fill:#fff,stroke:#e4002b,stroke-width:2px,color:#111
  classDef sys fill:#e6e6e6,stroke:#b3b3b3,color:#111
  class appimage,setup,start rs
  class client sys
```

Then `rs-rearmed` is one Linux process. Each of the image's imports is drawn once, in the box that answers it:
241 + 180 + 105 + 29 + 12 + 16 + 98 = 681 (by class: [Per-game tables](#per-game-tables)).

```mermaid
---
config:
  look: classic
  flowchart:
    wrappingWidth: 240
---
flowchart LR
  subgraph process["rs-rearmed: one process"]
    shell["The shell: shell.c<br>the window, the frame loop<br>and input, on SDL 3<br>(X11 or Wayland)"]
    subgraph loader["The loader: linux/src"]
      image["Rocksmith2014<br>the Mac game's x86-64 code,<br>the player's copy, mapped<br>at 0x100000000, its own<br>address, never translated"]
      stubs["Patch stubs, past the image<br>316 overrides, 224 hook points,<br>and those in use of<br>191 mid points and<br>161 longer edits"]
    end
    bink["The videos: libRSBink.so,<br>over FFmpeg's decoder<br>16 imports"]
    same["The Linux C and C++<br>libraries: glibc, libm,<br>libgcc, GNU libstdc++<br>241 imports"]
    darwin["The Darwin layer: linux/darwin<br>macOS's numbers, layouts<br>and services, CoreAudio's<br>devices and graph among them<br>180 imports"]
    gl["The renderer: libRSOpenGL.so<br>over libRSSystemGL.so<br>105 imports"]
    cg["The Cg shim: libCg.so<br>29 imports"]
    steam["Offline Steam:<br>libsteam_api.so<br>12 imports"]
    stub["Never called<br>98 imports"]
    sound["Sound backends:<br>linux/src/audio_*.c, on<br>PipeWire, JACK, PulseAudio<br>or ALSA"]
    egl["EGL: Mesa or<br>NVIDIA's driver"]
    mods["Mods: mods/*.so<br>hooks by the Mac's names"]
  end
  shell --> image
  image ==> stubs
  stubs ==> mods
  image --> bink & same & darwin & gl & cg & steam
  image -.-> stub
  darwin --> sound
  gl --> egl
  classDef game fill:#111,stroke:#888,color:#fff
  classDef rs fill:#fff,stroke:#e4002b,stroke-width:2px,color:#111
  classDef sys fill:#e6e6e6,stroke:#b3b3b3,color:#111
  classDef mod fill:#fff,stroke:#111,stroke-width:2px,stroke-dasharray:6 4,color:#111
  classDef none fill:#fff,stroke:#888,stroke-dasharray:2 3,color:#666
  class image game
  class stubs,darwin,gl,cg,steam,bink,sound,shell rs
  class same,egl sys
  class mods mod
  class stub none
  style process fill:none,stroke:#888
  style loader fill:none,stroke:#e4002b,stroke-width:2px
```

The game leaves its own code at its imports and at its patches. Native code calls into it to start it, for each frame
and its input, and through the callbacks it hands over: its threads, and the audio graph's render callback. Between
those, its own code runs. It makes no system call. It uses no SSE4 or AVX: SSE3 and SSSE3 at most, which the start
checks for. macOS and Linux share the CPU's calling convention, so an import binds straight to a function.

The process's edge is the network guard, linked into the program. It allows no connection, datagram or name lookup
that isn't local, for the game or any mod. Its seccomp filter allows no socket but unix and netlink, even by a raw
system call or in a program a mod starts. With the offline Steam layer, the online stub and the refused network
imports, five layers keep the game offline ([Online services](#online-services)).

The boxes:

- **The loader** ([Runtime](#runtime)) does dyld's work. It maps the image at its own address. It binds the image's
  imports, writes the patches, makes the code read-execute, and runs the game's 3,487 static initializers.
- **The videos' library** plays the lessons' and the menus' videos, in the place of the game's own, RAD's
  ([Video](#video-bink)).
- **The Darwin layer** ([Platform](#platform)) stands in for macOS's own numbers, layouts and services:
  - Darwin's errno numbers, open flags and `struct stat`
  - paths in any letter case
  - small allocations zeroed, as macOS's are
  - pthreads, and the Mach clock and semaphores
  - `sysctl`, as an Intel Mac answers it
  - CoreFoundation, and the display modes
  - vDSP's FFT by PFFFT (the note detection and the tuner run on it), and vForce by libmvec
  - 15 network calls refused
  - the file calls, through `rc_file`, so a mod can serve a file the game opens
- **The renderer** ([Renderer](#renderer)). The game draws OpenGL 2.1 with Cg and GLSL 1.20. libRSOpenGL, the Mac's
  renderer, runs on its OpenGL backend (Metal on the Mac). Under it is libRSSystemGL: the system's OpenGL as Apple's
  would be, with CGL over EGL. MSAA, texture filtering and the mods' render API are there too, with the Mac's texture
  hashes. The Cg shim gives the game's ARB programs to the driver.
- **Offline Steam** ([Steam](#steam)), from the Mac app's sources: no client, Steam Cloud as a local folder, and the
  account's DLC as owned.
- **Sound** ([Audio](#audio)). 25 of the Darwin layer's imports (CoreAudio, AudioToolbox, AudioUnit) are CoreAudio's
  devices and graph (`dw_audio.c`): one stereo output and the inputs, at 48,000 Hz. Behind them is the program's
  backend (`linux/src/audio_*.c`, chosen by `audio_select.c`). It is a module per sound server
  (`libRSAudioPipeWire.so`, `libRSAudioJack.so`, `libRSAudioPulse.so`), or ALSA's, in the program. The first that
  answers is taken, or the player's choice. The guitar inputs are listed by the Mac's own policy, the Real Tone Cable
  first. Exclusive mode opens the cards through ALSA.
- **The shell** ([Platform](#platform)): the Mac shell's C half, on SDL 3 in place of Cocoa. One thread makes the
  context, starts the game and runs its frames. Keys become macOS key codes, with Cocoa's characters. The game draws
  at the render scale, 50 to 200% of the window. The shell scales its frame to the window, sharpens it, and draws the
  mods' overlay over it.
- **Mods** ([Built-in fixes and mods](#built-in-fixes-and-mods)): the Mac's mod interface, as Linux libraries. They
  load before the game's initializers, and only with the system-call filter in force. They get hook points, mid points
  and edits by the Mac's names, `rc_target()` saying `mac-x64`, the overlay and render APIs, and two of Linux's own: a
  colour grade and the window's screen.
- **Never called**: by the table's reading, nothing that runs calls these 98. Their callers are:
  - the game's own `main` and its Cocoa shell, which the program replaces
  - the Objective-C (ARC) support code linked into it, which nothing starts
  - a few calls past an IOKit service that is never found

  Some have no caller at all. Each gets an address with no access: a call stops the run and names the import.

**The start, in order** (`linux/src/main.c`). The guard comes first, and the game's code is locked before any of it
runs:

1. **Guard.** Once the processor is found to have SSSE3, the network guard's log opens and the seccomp filter is set.
   This is before any library of the game's is loaded.
2. **Map.** The image goes to 0x100000000, its own address ([Runtime](#runtime)).
3. **Bind.** Each import is bound by name. It takes the Darwin layer's function where there is one. Else, by its row's
   class, it takes the host's, or a library's beside the program. Else it gets an address with no access, which
   stops the run if called. The image's unwind tables are registered with the host's unwinder. So a C++ exception the
   game throws (through the host's libstdc++) can unwind the game's own frames.
4. **Patch.** The overrides and the 224 hook points are written: 5-byte jumps to stubs just past the image. Then come
   the edit groups the built-in fixes have switched on, if any (`archive_numbers`,
   and `four_players` unless **Players** is 2).
5. **Mods.** Every `.so` in the mods folder loads, in name order, but only with the seccomp filter in force
   ([No filter, no mods](#online-services)). Their constructors ask for hooks and switch edit groups on, which are
   written then.
6. **Mid points.** Those that now have a hook are written: the built-in fixes' (42 points are theirs, asked for as the
   program starts) and the mods'.
   - Of the 39, the song's chart has one, asked for only when a mod or the companion feed wants notes. The frame
     rate's eight are asked for only while its switch is on, as it is by default. The twelve of a third and a fourth
     player are asked for unless **Players** is 2.
   - At the five where a branch of the function lands inside the bytes a jump would cover, a breakpoint takes its place.
   - A mid point's hook asked for later is refused. A hook point takes one at any time.
7. **Lock.** The game's code and the stubs become read-execute. The rest of its executable segments (constants,
   strings, tables) become read-write, and are never run. Nothing more is written into the game's code or the stubs for
   the rest of the run.
8. **Initialize.** The game's 3,487 static initializers run.
9. **Play.** The sound system is chosen, the SDL 3 window opens, and the frames begin.

**Native code inside code that runs as it is** ([Runtime](#runtime), `linux/src/patch.c`). The Mac edition makes its
hooks while translating. Here the code is already there, so five bytes of it become a jump to a stub. In some places
the game's own instructions still run after the native code: at a hook point, at a mid point, and in the fixes'
`sng_verify`. There, the instructions the jump covers move behind the stub, with their distances corrected. A mid
point:

```mermaid
---
config:
  look: classic
  flowchart:
    wrappingWidth: 260
---
flowchart TB
  before["the game's code"] --> jump["a 5-byte jump"]
  jump --> entry
  subgraph stub["the stub, past the image"]
    entry["a call to the program's<br>mid point entry"]
    moved["the instructions the jump<br>covered, moved, their<br>distances corrected"]
    back["a jump back"]
  end
  entry --> saved["rsl_mid_entry, in the program:<br>every register and the flags<br>saved, and given back after"]
  saved --> hooks["the hooks: the built-in<br>fixes' or a mod's"]
  hooks --> moved
  moved --> back
  back --> rest["the rest of the game's<br>code, as it is"]
  hooks -.->|or where a hook says| rest
  classDef game fill:#111,stroke:#888,color:#fff
  classDef rs fill:#fff,stroke:#e4002b,stroke-width:2px,color:#111
  class before,rest game
  class jump,entry,moved,back,saved,hooks rs
  style stub fill:none,stroke:#e4002b,stroke-width:2px
```

| Kind | How many | What runs |
|---|---|---|
| Override | online 9, audio 3, zlib 8, AES 4, Vorbis 3, Kiss FFT 3, JSON 14, the strings 2, the archives 3, libpng 26, libjpeg 10, Lua 106, the busiest functions 112, the built-in fixes 13 | the native function, in the game function's place; it returns straight to the game's caller |
| Hook point | 224 | the hooks before it, until one answers the call; unless one did, the game's function from its moved first instructions, then the hooks after it |
| Edit | 161 by a jump; the rest in place | new instructions, when a mod or a built-in fix switches the group on, checked against the game's bytes |
| Mid point | 191, written where hooked, 42 of them the built-in fixes'; 5 need a breakpoint | every register and the flags saved, the hooks run, then on, or to where a hook says |

**Beside the Mac edition.** The Mac edition starts from the same image and translates it to C for arm64. Linux leaves
that step out. A loader, a Darwin layer and a patcher of its own take its place, and most of the rest is one source
with the Mac.

| | Mac edition | Linux edition |
|---|---|---|
| CPU | arm64 (Apple silicon) | x86-64 |
| The game's code | translated to C at build time ([recompiler](../recompiler/README.md)) | the original x86-64 code, mapped and run |
| The game's imports | thunks to native replacements | bound by name: the host's own, the Darwin layer's, or one of RS Re-ARMed's libraries |
| Native code at game functions | made while translating | patches written into the loaded code (`linux/src/patch.c`) |
| Renderer | `libRSOpenGL` on Metal by default, or Apple's OpenGL | `libRSOpenGL` on the system's OpenGL through EGL |
| Shell | `shims/platform` (Cocoa) | the Mac shell's C half and `linux/src/shell.c` (SDL 3) |
| Audio | CoreAudio | the Darwin layer's CoreAudio device model, on PipeWire, JACK, PulseAudio or ALSA |
| Videos | a Bink shim over FFmpeg | the same (not released) |
| Network guard | `libnetguard.dylib`, inserted at launch | linked into the program, with a system-call filter (seccomp) for raw calls and the programs it starts |
| Mods | `.dylib` files, arm64 | `.so` files, x86-64 |
| Package | an app built on the player's Mac | an AppImage, built once, with no game code in it |
| Home | `~/Library/Application Support/RS Re-ARMed/` | `~/.local/share/rs-rearmed/` |

One source serves both editions for:

- the built-in fixes and the online stub
- the zlib and AES override modules
- the audio module's input queue reader and sink ring. Its third function, the sound engine's thread, is Linux's own
  (`linux/src/audio_glue.c`).
- the hook point, mid point and edit names of the `mac-x64` target
- the mod interface
- libRSOpenGL and the Cg shim
- the offline Steam layer
- `rc_file`, and `rc_asset` with its archive readers
- the Mac shell's C half
- the guitar input policy
- the network guard's rules
- the setup's game-file copy, decryption and menu overlay
- the title logo's tag (`tools/loadscreen/tag.png`). The Mac's install and the Linux setup each put it on the logo with
  a tool of their own.

Learn & Play (new in 1.24.0) is a second program, `rs2014_lp`. It is the Windows game, translated as on the Mac and
built on the player's PC, in an SDL 3 window ([Screen and window](#screen-and-window)). Its sound is on this edition's
([Audio](#audio)), and its setup is beside this one's ([Installer and build](#installer-and-build)). When Steam says the
signed-in account can't download the Mac game, the setup names `setup --learn-play`. Where it stands:
[the plan](details/PLAN.md#status). On arm64: [ARM64.md](ARM64.md#learn--play).

## Getting the game image

As on the Mac, this happens on the Linux machine itself. Steam for Linux installs the Windows game. But it downloads
the Mac game's depot when its console is asked to: `download_depot`, with the app, depot and manifest of
`tools/targets/mac-x64/target.toml`.

1. `rs_install.py setup` has Steam do that (`gamefiles.py`'s `mac_game`). It writes the line into Steam's pipe, in the
   place of the Mac's command line.
2. It runs `tools/steamless/decrypt.py` on the game's program. That undoes SteamStub's XOR with the key it finds in
   the player's own binary, and checks the result against the pin.
3. The image goes to `<home>/image/Rocksmith2014_x64_decrypted`, which every start loads.

Decrypted on Linux, it is the same image as the Mac's ([LOG.md](LOG.md), 2026-11-28). The setup decrypts when it runs,
not at each start. No capture is needed: [CAPTURE.md](CAPTURE.md). See
[tools/steamless/README.md](../../tools/steamless/README.md).

## Translation

Not applicable on x86-64: the game's code runs as it is. It can, because what the recompiler changes on the way to
arm64 is the CPU, and here the CPU is the game's:

- **The same calling convention.** macOS on x86-64 and Linux both use System V AMD64. An import is bound to the
  function itself. The game's callbacks are called straight back. Native code calls a game function with a plain call
  (`rsl_call_with` in `linux/src/direct.c`).
- **Nothing in the image asks for the kernel.** Its code makes no system call, touches no segment register, and uses
  no AVX. Its segments are aligned to 4 KB, and it has DWARF unwind tables (read from the image, [LOG.md](LOG.md),
  2026-11-26). The game reaches the system only through its 681 imports.
- **The C library is the difference**, as it is for arm64: Darwin's layouts and numbers at the imports. The Darwin
  layer answers those ([Platform](#platform)).

What the recompiler gives besides translation doesn't come with it. So this edition has its own form of each:

| The recompiler and its runtime, on the Mac | Here |
|---|---|
| The game's functions translated to C | the original's code, at 0x100000000 (`linux/src/loader.c`) |
| Import thunks between the conventions | none: an import's address is the function's |
| The file imports bound to `rc_file_*` | the Darwin layer's file functions call `rc_file_*` ([Built-in fixes and mods](#built-in-fixes-and-mods)) |
| The audio import thunks (devices, I/O procedures, the graph) | the Darwin layer's CoreAudio (`linux/darwin/dw_audio.c`) |
| An override: a function left out of the translation and defined natively | a 5-byte jump at the function's entry ([Runtime](#runtime)) |
| Hook points, mid points and edits, made while translating | patches written into the loaded code ([Runtime](#runtime)) |
| `setjmp` across translated frames (`rc_setjmp`) | glibc's `_setjmp`, which writes 68 bytes of the 148 the game has for Darwin's `jmp_buf`, and its `longjmp` |
| Calls between native and translated code (`rc_call_guest`, trampolines) | calls (`linux/src/direct.c`) |
| The native rewrites of the game's libraries | not applied: the original's run ([Libraries](#libraries)) |

The game could be translated on x86-64 too. The generated C of a 1.20.0 build passed a compile check for x86-64 Linux
with no diagnostic (243 parts, [LOG.md](LOG.md), 2026-11-26). The original's code was chosen instead, behind the same
`rc_*` interface. That keeps the overrides, the fixes and the mods one source. And a fault can only be the layer's or
the shell's, not a translation's ([PLAN.md](PLAN.md#decisions)). On arm64 Linux the game is translated as on the
Mac (new in 1.24.0): [ARM64.md](ARM64.md#translation).

### What the build leaves out

Not applicable to the Mac game on x86-64, whose code is all there and runs as it is. The two games that are
translated on Linux leave out what they can't reach, the old online services above all (not released):

- Learn & Play, a quarter of its code ([Windows design](../windows/DESIGN.md#what-the-build-leaves-out));
- the Mac game on arm64, a tenth ([ARM64.md](ARM64.md#translation)).

If the game gets to a function left out, the run ends with its address in the log, with exit status 5 on arm64. The
setting **Build the old online code too** (`RS_BUILD_ONLINE=1`) is for developers. It builds all of it in at the next
setup.

## Per-game tables

The Mac target's tables are used as they are. `tools/targets/targets.py gen --target mac-x64` makes the game's
addresses by name (`rc_target_names.h`, `RC_ADDR_<name>`) and `rc_target.c`. The native code uses names only
([tools/targets/README.md](../../tools/targets/README.md)). This edition has three tables of its own, in `linux/`:

| Table | What | Made and checked by |
|---|---|---|
| `darwin-imports.tsv` | each of the image's 681 imports (597 called, 84 data): library, symbol, kind, class, and what a Linux build does about it | `import_census.py --check` against the image; `gen_import_table.py` makes the loader's table from it and the next |
| `bink-imports.tsv` | for `RS_NATIVE_BINK=0`, the 10 imports of RAD's Bink library (the game's `libBink2Macx64.dylib`, 49 imports) that the image lacks: RAD's own sound output (AudioQueue, 7, which the game doesn't use), `lseek`, `pthread_cond_timedwait_relative_np`, `thread_policy_set`; its other 39 are rows of the table above | `import_census.py --library LIB --check` |
| `patch-sites.tsv` | each hook point and mid point of the Mac tables, and the moved starts of `sng_verify`, the JSON's and the busiest functions (542: 224 hook points, 127 moved starts, 191 mid points), the bytes a 5-byte jump there covers, and whether one can be written | `check_patch_sites.py` |
| `patch-edits.tsv` | each edit of `edits.map` whose new instructions are longer than its range (161): what a jump there covers, how many instructions hold a distance to correct, and whether one can be written | `check_patch_sites.py` |

The classes of `darwin-imports.tsv`:

| Class | Imports | What answers | From |
|---|---|---|---|
| `same` | 241 | the host's function or object of that name: glibc, libm, libgcc, GNU libstdc++ | libSystem 151, libstdc++ 90 |
| `shim` | 146 | one of RS Re-ARMed's libraries, built for Linux (Steam, OpenGL, Cg) | OpenGL 105, Cg 29, libsteam_api 12 |
| `game` | 16 | the videos' library, `libRSBink.so`; with `RS_NATIVE_BINK=0` the game's own, RAD's, loaded beside the image ([Video](#video-bink)) | libBink2Macx64 16 |
| `stub` | 98 | nothing: by the table's reading only code the app replaces calls it (the game's `main`, its Cocoa shell, its Objective-C); a call stops the run | libobjc 42, AppKit 14, CoreFoundation 8, ApplicationServices 7, CoreVideo 7, Foundation 6, libSystem 5, IOKit 4, Carbon 2, OpenGL 2, CoreServices 1 |
| `emulate` | 77 | a Darwin-only facility written anew (Mach, `sysctl`, CoreFoundation, vDSP, ...) | libSystem 38, CoreFoundation 29, Accelerate 5, IOKit 5 |
| `adapt` | 46 | a function of the layer's with Darwin's prototype over the host's | libSystem 43, libstdc++ 3 |
| `layer` | 31 | the layer's stand-in for a macOS service: the displays, the audio devices and graph | AudioToolbox 11, CoreAudio 10, ApplicationServices 6, AudioUnit 4 |
| `refuse` | 15 | the network, answered as with no network at all | libSystem 15 |
| `runtime` | 11 | the recompiler runtime's on the Mac: here the nine file functions go to `rc_file_*` through the layer, and `setjmp` and `longjmp` are glibc's | libSystem 11 |

`check_patch_sites.py` reads each site's whole function as the recompiler does. It uses the recompiler's discovery,
which follows a switch's table, with the target's edits and mid points in. That is needed because the bytes at a site
can't tell whether a branch lands inside the covered bytes.

Of the 542 sites a jump can't be written at five, all of the Seven-String mod's (`seven_s3`, `seven_pubwu`,
`seven_pubgb`, `seven_tu_ret`, `seven_al1`). They are mid points, and get a breakpoint. A hook point or a moved start
marked so would stop the build (`gen_mids.py`), as the program has no other way to write one. And a jump can be
written at all 161 longer edits.

If an edit's new instructions branch to the end of its range or past it, the branch goes to the game's own code at that
address. The translator does the same. That is [the targets' rule](../../tools/targets/README.md#edits-and-mid-points),
which `test_targets.py` checks. The tables hold addresses and counts, and none of the game's bytes. The build makes the
program's mid point and edit tables from them and the Mac tables (`gen_mids.py`, `gen_edits.py`).

## Runtime

`linux/src` is written against the recompiler's own headers, which compile on Linux as they are: the runtime's `rc.h`,
`rc_abi.h`, `rc_rt.h`, `rc_hook.h` and `rc_mid.h`, the overrides' `rc_ov.h`, and `rc_mod.h`, which a mod includes.

- **The loader** (`loader.c`, after `shims/game/harness/rsimage.c`).
  - The image is mapped at its own address, 0x100000000, with `MAP_FIXED_NOREPLACE`. Nothing is rebased: the image is
    there, or the run stops (exit status 1).
  - Each segment gets the protection the file asks for. It is writable as well for the start, when the program writes
    its patches into the game's code and the mods write their edits.
  - Once those are done (after the mid points), the game's code is read and run only for the rest of the run, as on the
    Mac (`rsl_protect_image`). The pages of a section of instructions (`__TEXT`'s `__text`, `__stubs` and
    `__stub_helper`) are read-execute. Every other page of a segment the file runs is read-write and not run. Those
    pages hold constants and strings mixed in with the code. A mod may write them while the game runs, as it can on the
    Mac, where the translated image is plain data. rearmed-mods' Non-Stop Play timer does this. They also hold the
    header, the unwind tables, and `__LINKEDIT`, which the decrypted file maps executable. No page of the image is both
    written and run. `__DATA` is as before.
  - dyld's bind opcodes are run. The image's `__eh_frame` is registered with the unwinder that the host's libstdc++
    throws through (libgcc's `__register_frame`, looked up at run time).
  - With `RS_NATIVE_BINK=0`, the game's own Bink library is loaded the same way before the image's binds, when it is
    beside the image. As a library, it needs three more steps: it is mapped where there is room (its file puts it at 0),
    its pointers are rebased (dyld's rebase opcodes), and its exports are read from its symbol table. Its segments get
    exactly the file's protections, as nothing writes into it ([Video](#video-bink)).
- **The imports** (`imports.c`). An import takes, in this order:
  1. the Darwin layer's, where it has one
  2. for a `same` row, the host's own. It is looked up across the process, with `libm.so.6`, `libstdc++.so.6` and
     `libgcc_s.so.1` loaded first.
  3. for a `shim` row, the library of its name beside the program: `libsteam_api.so`, `libRSOpenGL.so` for OpenGL,
     `libCg.so`
  4. for a `game` row, `libRSBink.so`'s function, or the one that RAD's Bink library exports

  RAD's library's own imports are answered from the same table, in the same way. The report counts its imports apart
  from the image's. Every other import gets an address of its own in a region with no access. Its first call, or read
  for an object, stops the run (exit status 3). The report names it, with its class, where it was called from, and in
  which initializer. A name the table lacks is never bound by accident.
- **The runtime where nothing is translated** (`direct.c`).
  - `rc_slide` is 0 for the whole run, so an image address is the address.
  - `rc_call_guest` and its forms are calls with the argument registers loaded: six integer, eight SSE, the rest on
    the stack.
  - `ov_vcall_n` is a call through the object's vtable.
  - The adapters between game functions and native ones (`ov_native_vtable`, `ov_fn`, `ov_alias_add`) do nothing, as
    the game can call a native function already.
  - `__Znwm` and `__ZdlPv`, the C++ allocator as Mach-O names it in the fixes' sources, forward to the host's.
- **Patches** (`patch.c`). The first five bytes of a function become a jump to a stub, in a region just past the image,
  within reach of a 32-bit displacement both ways.
  - An **override** (`rc_ov.h`) takes the function's place. The stub puts the CPU's registers into an `rc_ctx`, whose
    layout a static assertion holds to the stub's offsets. It calls the native function, and returns `rax`, `rdx`,
    `xmm0` and `xmm1` to the game's caller. None of the function's instructions run. For the busiest functions the
    stub saves only the registers they are given.
  - A **hook point** (`rc_hook.h`) makes the same context, and calls the runtime's own `rc_hook_call`. Its `orig` runs
    the function from the context: the argument registers loaded, eight words of stack arguments copied, the
    instructions the jump covered moved behind the stubs, then a jump to the rest.
  - A **mid point** (`rc_mid.h`) steps over the 128 bytes below the stack pointer that a function may use. It saves the
    flags and every register (`xmm0` to `xmm15` included), and calls the runtime's own `rc_mid_call`. Then it takes them
    back, and goes on to the moved instruction or to the continuation a hook chose. A continuation that lands among
    covered instructions goes to their moved copy.

    Only a point that has a hook when the mods have loaded is written. So a hook is added in a mod's constructor, and
    `rc_mid.h` says so for every edition. One asked for later is refused, with a log line: `rsl_install_mids` tells
    the runtime's `rc_mid_add_name` that the points are written (`rc_mids_fix`). A translated point reads its hooks each
    time, so it would take a late one.
  - An **edit group** (`rc_edit_enable`, wrapping the runtime's own check) is written when a mod switches it on, from
    the highest address down. Bytes change in place, or new instructions that fit the range are padded with no-ops.
    Longer ones go to a stub, corrected for where they are, and the range becomes a jump to them. When the range is
    under five bytes, the jump covers the instructions after it too. The game's bytes are checked against the edit's
    check. The program's own reading of what a jump covers is checked against `patch-edits.tsv`. If one edit of a group
    can't be written, those written are taken back and the group is refused, as on a game that hasn't got it.

    The built-in fixes are part of the program, and their constructors run before the image is mapped. So a group they
    ask for is taken as on, and written with the hook points (`rsl_install_edits`). If that fails, the group is off
    again, with a line in the log, and the fix finds it so (`rc_edit_is_on`).
  - **Moving instructions** is the risk. The mover reads the kinds a function starts with or a point sits at: pushes,
    moves, arithmetic, compares, calls, branches, and some SSE. It corrects a displacement from the instruction pointer
    and a branch's or call's distance, and gives a short branch its long form. It refuses anything else, with a line
    naming the site.

    Where `patch-sites.tsv` or `patch-edits.tsv` says no jump can be written, the site gets a breakpoint (`int3`). That
    is five mid points, no hook point and no edit ([Per-game tables](#per-game-tables)). The breakpoint's signal handler
    goes on at the stub, with every register as it was. It costs a signal each time it is reached.
  - **Once the start's writes are done** (`rsl_protect_code`, which `main.c` calls after the mid points), the stubs are
    read and run only, as the game's code is. Nothing more is written into either. A write asked for after is refused,
    with a log line. None is asked: an edit group and a mid point's hook come from a mod's constructor, and the hook
    points and overrides are written before.
- **Runtime files compiled as they are**: `rc_hook.c`, `rc_mid.c`, `rc_mods.c`, `rc_file.c`, `rc_asset.c` with its
  `rc_7z.c` and `rc_psarc.c`, and the target's `rc_target.c`. `rc_hook.c` and `rc_mid.c` are compiled at `-O0`: gcc reads a weak constant's default where it is used,
  and the tables would be empty.
- **Faults.** A fault in the game's code is reported with its address. One outside it is reported with its library and
  function (exit status 4). Either way, the report goes on with:
  - the thread's name, and the registers
  - when the fault's address is in no library (usually a bad function pointer), the return address that the call
    left
  - the return addresses up the chain of frame pointers, which the game's code keeps in every function
  - the words around the stack pointer
  - every return address on the stack after a call, for when the frame pointers are lost: a stack written over, or a
    library that uses rbp for something else

  The report is made on the stack and written as it is, with nothing taken from `malloc`, as a fault in `malloc` may
  leave its lock held. A report can wait all the same: on the loader's lock that another thread holds, or on a full
  pipe. Then SIGALRM cuts it short after five seconds, and ends the process.
- **Switches.**
  - `--count` puts a counter in front of every called import, and lists the calls.
  - `--survey` (with `--boot`) notes a function with no answer, returns 0 and goes on, to list what a stage asks for.
  - `--no-overrides` leaves every game function as it is.

  Only an image of the game's size is patched, so the tests' made-up images run plain. The switches and exit statuses
  are listed at the top of `linux/src/main.c`.

### Huge pages

Both games go from object to object all over their memory. The processor has to look up the address of each page it
hasn't used lately, some 20,000 times a frame. So the games' memory is asked for in pages of 2 MB instead of 4 KB, where
the system gives them to a program that asks (`madvise`; `rs_huge_page` in `linux/compat/compat.c`). Most do.

- **The Mac game**: its image (`loader.c`, and `rc_image.c` on arm64) and its heap. The heap is glibc's, which takes
  the wish from the environment before the program runs. So the start sets `glibc.malloc.hugetlb=1` in `GLIBC_TUNABLES`
  (`huge_heap` in `rs_install.py`).
- **Learn & Play**: the guest's window (`rc32_mem.c`), whose arena is handed out in whole huge pages. The threads'
  stacks, of which little is ever touched, lie together on ordinary ones.
- **What it saves and costs** is in [PERFORMANCE](details/PERFORMANCE.md#huge-pages).
- **With pages of 16 or 64 KB**, as on some arm64 systems, nothing is asked for. A huge page is 32 MB or more there, and
  each ordinary one covers as much as four or sixteen here.
- `RS_HUGE_PAGES=0` in the environment turns it off, for both games.

## Platform

`linux/darwin` is the Darwin layer. It holds the functions and objects that answer the game's `adapt`, `emulate`,
`layer` and `refuse` imports, and its eleven `runtime` ones (the nine file functions, `setjmp` and `longjmp`, in
`dw_file.c`). Each is registered under its import's name where it is defined (`DW_FUNCTION`, `DW_DATA`), and the linker
gathers them. `[darwin]` lines on standard error say what it refused or didn't know. `RS_DARWIN_LOG=0` silences them.

- **The C library's differences** (`dw.c`, `dw_errno.c`, `dw_rune.c`, `dw_file.c`, `dw_libc.c`):
  - the stack guard, the three standard streams, and the task port
  - Darwin's `errno`, kept per thread. The host's is moved into it, and its numbers translated, at each look.
  - the rune table and the C locale
  - `open`'s flags, Darwin's `struct stat` and `struct dirent`, `fcntl`, `poll`, `select`, `sem_open`
  - `__bzero`, `memset_pattern16`, `__exp10`
  - `strncpy`, which copies before it pads, as macOS's does. The game copies a path over itself with it. glibc's, in
    2.35 on a processor without AVX2 (and on arm64), garbled the path. A model then never loaded, and the game's boot
    never finished.
  - `memcpy` and `__memcpy_chk` as `memmove`, as macOS's are. The game moves a wide string forward over itself, which
    glibc's arm64 `memcpy` ends 4 bytes wrong. x86-64's gave it whole in every version tried.
- **Memory as macOS hands it out** (`dw_libc.c`). `malloc`, what `realloc` grows a block by, `operator new` (its
  nothrow form too) and `new[]` come back zeroed up to 32 KiB. That is how macOS's allocator gives a block back: it
  zeroes a small block when it is freed. `calloc`, `free` and the larger blocks are the host's. The game reads memory
  it never wrote, which on the Mac is zero. With glibc's leftovers in it, the main menu's room faded in from white or
  black ([LOG.md](LOG.md), 2026-12-10).
- **Names in any letter case.** The game lower-cases the paths it builds, which macOS's file system forgives. The
  layer's `dw_path` finds a path that isn't there as written, by looking for each missing part under another case.
  - Every import that takes a path goes through it: `open`, `fopen`, `stat` and `opendir`, and the calls that change a
    folder, `mkdir`, `rename`, `unlink`, `remove` (and `chdir`).
  - A part that is there in no case stays as written. So a new folder, or a file's new name, keeps its own case in the
    folder found for it.
  - A new name that is there in another case is that one, as on the Mac: `mkdir` says it exists, and `rename` replaces
    it. It is never a second name beside it.
  - Of two names in one folder that differ only in case, the first in byte order is found (`Song_p.psarc` before
    `song_p.psarc`), whatever order the folder lists them in.
  - The names of the last 16 folders asked about are kept (`rc_folder.c` in the recompiler's runtime). Learn & Play's
    Win32 seam asks the same source on Linux. An answer from it is the one that reading the folder again would give:
    - Each question first asks for the folder's times. A file added, renamed or deleted, by the game, a mod or anyone
      else, changes them, and the folder is read again.
    - A folder that changed in the last 3 seconds is read for each question, as a file system's times can be 2 seconds
      apart (FAT).
    - When the game itself makes, renames or deletes a file, or lists a folder, no names from before that count any more.
    - Nothing is kept for more than 2 seconds. Over a network (SMB), a folder's times can come a second late, and some
      file systems don't change them. So a file added there by another program is found 2 seconds later at the latest.
- **Threads** (`dw_pthread.c`), as on macOS:
  - Darwin's static initializers, made on first use
  - Darwin's error numbers
  - scheduling accepted, and not applied
  - a stack size taken as Darwin takes it (8 KB and up; glibc's arm64 refuses one below 128 KB), and a stack of 1 MB at
    the least
  - joining or detaching a handle of 0 answered `ESRCH`
- **Mach and the machine** (`dw_mach.c`, `dw_sysctl.c`): `mach_absolute_time` in nanoseconds with a timebase of 1/1,
  semaphores, the port type, and the `OSAtomic` calls. `sysctl` answers the fourteen names and the one numbered
  question the game asks, as an Intel Mac does, since the game's code was written against one.
- **CoreFoundation and the displays** (`dw_cf.c`, `dw_display.c`): strings (the image's own constant strings among
  them), arrays, UUIDs and the locale. One display, whose modes the shell gives. IOKit's registry answers that there is
  no Ethernet interface.
- **Accelerate and simd** (`dw_accelerate.c`, `dw_simd.c`):
  - vDSP's `vDSP_fft_zop`, with vDSP's scaling, which the note detection and the tuner run. PFFFT does it
    (`linux/third_party/pffft`, unchanged): SSE, one setup a size for the run, and the split-complex data copied in
    and out through a buffer of the thread's. Below PFFFT's 16 points, a radix-2 transform of the layer's own does it.
  - `vcosf` and `vpowf`, by glibc's vector functions (libmvec)
  - simd's 4 x 4 identity and inverse (`__invert_f4`)

  The same files build for arm64 (new in 1.24.0). PFFFT has a NEON form. `vcosf` and `vpowf` are four calls of `cosf` and
  `powf` there, as arm64's glibc has libmvec's from 2.38 alone.
- **The network** (`dw_net.c`): the game's fifteen socket and name imports, refused as on a machine with no network,
  without calling the host's ([Online services](#online-services)).
- **The audio devices and graph** (`dw_audio.c`): see [Audio](#audio).

`linux/compat` has three parts:

- headers with the macOS names the shared sources include: CoreAudio, OpenGL and CGL, Mach's clock, `mach-o/dyld.h`,
  `os/lock.h`, `os/workgroup.h`, `sys/sysctl.h`, `copyfile.h`, `removefile.h`, `xlocale.h`
- `compat.c`, with the macOS functions they call: `copyfile`, `removefile`, `_NSGetExecutablePath`, `sysctl` for the
  boot time, and `sysctlbyname` for the open-file limit
- `rs_linux.h`, included first in every shared file built here (`-include`). It sends a `dlopen` of
  `OpenGL.framework` to `libRSSystemGL.so` beside the library that asks. It has a `dlsym` of the whole process ask
  `libRSOpenGL.so` too, as on Linux a library's names aren't every library's. And it gives Darwin's nanosecond clock
  call ([Renderer](#renderer)).

`_NSGetExecutablePath` answers the game's own program in the game's folder:
`<game>/Rocksmith2014.app/Contents/MacOS/Rocksmith2014`, which `main.c` sets as `RS_MAC_EXECUTABLE`. So a library that
finds the game by the program's place finds it.

The shell stands on the Mac shell's C half and the app's seam, compiled as they are, with `linux/src/shell.c` in the
place of the Cocoa half. The C half is `shims/platform/src`: `rsp_engine.c`, `rsp_logic.c`, `rsp_paths.c`,
`rsp_config.c` and `rsp_overlay.c`. The seam is `tools/ws7/recomp/app/seam_platform.c`. The engine sits behind the
same function-pointer hooks as on the Mac, and the seam's calls into `GameBootstrap` and `GameFrame` are plain calls.
The game's folder is the copy in `<home>/game`, given with `--run`.

The engine's own Objective-C has no native replacement in this build. That is the clipboard's text, the alert
`MessageBox`, and a folder's listing for Gamebryo's shader libraries
([ARM64.md](ARM64.md#objective-c-libobjc-foundation-appkit-62)). The Objective-C imports are `stub` rows, so a call
would stop the run, naming the import. Which of the three play reaches isn't checked.

The start is `rs_install.py`'s `prepare` and `run`: the Mac launcher's work, in Python. It:

1. holds one game at a time: it takes a lock on `logs/running.lock`, which the game's process keeps
2. checks the copy is complete
3. links `static.psarc` to the title logo or the original
4. keeps the game's `Rocksmith.ini` offline ([Online services](#online-services))
5. reads `settings.env` and `options.env`. A value in the environment wins.
6. passes the copy's `steam.env`
7. seeds the offline Steam saves once, and removes any stored credentials (`crd`) from them
8. remakes the menu overlay when its tool or the number of players has changed
9. writes the game's output to `logs/last-run.log`, keeping the run before's as `previous-run.log`
10. replaces itself with `rs-rearmed --image <home>/image/Rocksmith2014_x64_decrypted --run <home>/game`

With `RS_METAL_HUD=1`, it starts the game under MangoHud (`mangohud --dlsym`), where MangoHud is installed. With
NVIDIA's driver (`/proc/driver/nvidia/version`), it sets `MANGOHUD_CONFIG=read_cfg,gpu_stats=0`, without the GPU's
readings, unless `MANGOHUD_CONFIG` is set. MangoHud's reading of an NVIDIA GPU (NVML) at each of its samples made the
picture hitch once a second.

### Screen and window

`linux/src/shell.c`, on SDL 3:

- **The window and context.** SDL is made to use EGL on X11 and Wayland alike (`SDL_HINT_VIDEO_FORCE_EGL`), with the
  application id `rs-rearmed`.
  - The context is a compatibility one, as the game's stream has the alpha test and fixed-function calls. It is RGBA 8
    bits, depth 24, stencil 8.
  - The window is "Rocksmith 2014 (RS Re-ARMed)", 1280 x 720 unless `--size` says otherwise, resizable, and at least
    800 x 600. A smaller size asked for is made that one.
  - A line in the log names the graphics card, the driver, its OpenGL version and the window system.
  - The display's modes, each size once from 800 x 600, are the renderer's list of resolutions
    (`dw_display_set_modes`).
- **One thread** makes the context, starts the game and runs its frames. The Mac has a render thread of its own.
- **Full screen.** The window follows the engine's own setting, which it reads from `Rocksmith.ini`. F11 and Alt+Enter
  turn it over, and aren't passed to the game. The desktop's own way into and out of full screen is told to the engine.
  `RS_FULLSCREEN=0` or `1` forces a window or full screen at the start. A scripted run (`--frames` or `--size`) starts
  as a window.
- **The window's shape.** The window can take any shape, and the game follows it, as on the Mac. `RS_WINDOW_ANY_SHAPE=0`
  keeps it at 16:9.
- **The frame rate.** A frame ends with the wait for the display (below). There is none when the game's vertical sync
  is off, or when `RS_FPS` fixes a rate on a clock of the shell's own (`rsp_fps_wait`, the shared `rsp_fps.h`). Where
  nothing waits, the loop keeps to the display's refresh rate itself, or 60 where the display doesn't say. That is the
  case with no display, with a compositor that doesn't hold a frame, or with the game's vertical sync off. A few quick
  frames in a row aren't held: they follow a late one, and then the loop is with the display again. The display's rate
  is read again as the window goes to another screen, and as its screen gets another rate (not released; not on an X
  server without a Wayland desktop, [open](details/PLAN.md#open-issues)).
- **The wait for the display** (`linux/src/frame_wait.c`, both games'; not released) comes right after the swap. So the
  next frame reads its keys and its song's clock after the wait, not before it. While the game makes a frame, one
  finished picture waits for the screen and no more. That is what the Mac app's three drawables come to. So every frame
  has the same way to the screen, two refreshes and the desktop's own time, and the notes keep their place against the
  music.
  - **On X11**, Mesa up to 25 waits for a free picture, where the next frame first draws into the window. By then two
    finished pictures wait, or one, or none, as earlier frames have left it. The program waits until the picture
    before the one just handed over is on the screen (`EGL_CHROMIUM_sync_control`, Mesa's count of them). Mesa from 26 on
    lets one picture wait itself, so there it changes nothing. A driver without that count keeps its own queue.
  - **On Wayland**, SDL has it so already. It waits for the desktop's answer to the last frame (`wl_surface.frame`),
    then hands over this one.
  - **Where frames come late**, two finished pictures may wait on X11, as in the driver's own queue. The game then
    begins a frame while the graphics card is still at the one before the last, and the card has no gap in its work. The
    rule (`rsl_more_waits`; its test is `linux/test/wait_test.c`): more than three frames late in each of two seconds,
    for ten seconds and then longer each time. A frame that takes 60 ms and three refreshes too many is a load, not a
    late one. The log says when.
  - `RS_WAIT_FIRST=0` leaves the wait and the queue to the driver and SDL. The figures:
    [PERFORMANCE.md](details/PERFORMANCE.md#the-picture-and-the-music).
- **Full resolution.** `RS_METAL_RETINA=1` asks SDL for every pixel of a scaled desktop's screen
  (`SDL_WINDOW_HIGH_PIXEL_DENSITY`). The engine is told the window's size in pixels, and the pointer's points are
  turned into them. Off, the desktop enlarges the game's points.
- **The render scale** (`RS_METAL_SCALE`, 50 to 200; the shared `rsp_scale.h`; `linux/src/upscale.c`).
  - Below 100, the game draws into the bottom left of the back buffer. The shell scales that up to the window with a
    Catmull-Rom filter in nine bilinear taps. `RS_METAL_UPSCALE=0` makes it bilinear.
  - Above 100, the game's framebuffer 0 is a texture of that size (libRSSystemGL's `rs_system_gl_screen`). The shell
    scales it down in linear light, with the Mac's filter (`rsm_downscale_fs`).
  - On the Bazzite PC's Radeon at 1920 x 1080, in the Tone Designer at 60 frames a second, the GPU was busy 36% of the
    time at 100%, 72% at 150%, and 99% at 200% ([LOG.md](LOG.md), 2026-11-29).
- **The resolution** (`RS_RESOLUTION`, the Mac game's; not released) is the size a window starts with. In full screen
  the shell makes a render scale of it: the largest at which the picture fits in that size (`set_mode` in `shell.c`,
  `rsl_render_fit`). It is worked out again whenever the window's size or mode changes, so F11 changes it too. The
  game's own `ScreenWidth` and `RenderingWidth` have no effect here, as the shell tells it the window's size.
  - Learn & Play's is `ScreenWidth`, `ScreenHeight` and `Fullscreen` of its Rocksmith.ini. The installer's page reads
    and writes them there (`rs_in_effect.resolution`, `set_resolution`).
- **Sharpening** (`RS_METAL_SHARPEN`, 0 to 100), after any scaling, with the Mac's filter (`rsm_sharpen_fs`).
- **Low-latency presentation** (`RS_METAL_DRAWABLES=2`, with vertical sync). After each swap, the shell waits for the
  GPU to finish that frame. And no finished picture waits for the screen (not released), as with the Mac app's two
  drawables: a frame is there a refresh sooner, if its work leaves time. On Wayland the program then waits for the
  answer to the frame it has just handed over, on a queue of its own, and SDL for none.
  - The processor's and the graphics card's work on a frame have one refresh together then. Where more than three frames
    in a second come late, one picture waits again, by the same rule: for ten seconds first, for up to ten minutes later
    on. Until then the program doesn't wait for the GPU.
  - Through Xwayland it always comes to that, and the setting gains nothing. A picture goes to the desktop at one
    refresh there, and is on the screen at the next.
  - A window that no one sees gets no answers on Wayland. The program then waits 50 ms a frame, as SDL does.
- **Multithreaded GL Engine** (`RS_GL_MTENGINE=1`): Mesa's own thread for the OpenGL calls (`mesa_glthread`).
- **A frame**, in order:
  1. a black clear of colour, depth and stencil, through the game's OpenGL, as the Mac's `drawView` starts each frame
  2. the game's frame
  3. the render scale's pass, and sharpening
  4. the mods' overlay, and a mod's colour grade
  5. a test's picture (`--picture`)
  6. on Wayland with vertical sync, the frame handed to the GPU (`glFlush`, `rsl_before_swap` in `upscale.c`)
  7. the swap, the low-latency wait for the GPU, and the wait for the display

  Step 6 is there because SDL's swap on Wayland waits for the desktop's frame callback before it calls
  `eglSwapBuffers`, and until then Mesa can hold the frame's commands back. The GPU then started each frame a refresh
  late, and stayed half idle at its lowest clock. On GNOME 48 (Debian 13) both games ran at 30 frames a second at
  60 Hz, and at 60 with the step (an Intel HD 630, 2026-12-24).

  Sharpening, low latency, MSAA and texture filtering change at once from Adv Display Settings (`rsp_live_switch` in
  `direct.c`). The others are read as the program starts.
- **The pointer** hides when it rests, and comes back when it moves, as on the Mac (`rsp_cursor_policy`).
- **The screen saver.** The shell sets nothing for it, and leaves it to SDL. Whether the screen saver and display sleep
  stay off while the game is open isn't checked.

- **HDR** (`RS_HDR`) has a window and a frame of its own: [HDR](#hdr).

**Learn & Play's window** (new in 1.24.0) is SDL 3's too (`linux/lp/lp_window.c`). It is the counterpart of the Mac's
`lp_window.m`, with its switches, modes and log lines.

- **Drawing.** The game's own thread draws and presents. The Direct3D 9 layer draws into a framebuffer whose colour is a
  texture (`rs_gfx_create_current`, over the window's context). Present fits it to the window, letterboxed
  (`lp_letterbox`), through this program's passes: the render scale's filters, sharpening and a mod's colour grade.
- **The wait for the display** is the shell's own (above), at the end of Present (not released). Before, the wait came
  in the next Present. So the game had read its keys and its clock before it, and the finished frame lay while it
  lasted.
- **One context, several threads.** EGL lets a context be current on one thread at a time, so the layer hands the
  window's one context over (`linux/lp/d3d9_ctx_egl.c`). The presenting thread keeps it. Another thread that calls the
  device takes it for the call. A thread lets it go before a Win32 wait, when it ends, and at the end of a call once
  another thread asks. So having the context is the device's lock: the presenting thread's calls take no mutex and make
  no context current. `LP_GL_LOG=1` logs the hand-overs.
- **Dynamic buffers.** A dynamic buffer's upload at a draw is written without waiting for the GPU, where the game's
  locks allow it and Mesa runs no thread of its own for OpenGL
  ([Learn & Play's design](../windows/DESIGN.md#direct3d-9)). `LP_D3D9_UNSYNC=0` and `=1` decide it.
- **Keys and sizes.** Alt+Enter is the Mac's Control-Command-F. F11 is the game's own. A resize that holds for 300 ms
  becomes the game's resolution, in any shape. An Exclusive Fullscreen resolution that isn't a display mode at the
  render scale becomes the desktop's, as on the Mac
  ([Learn & Play design](../windows/DESIGN.md#screen-and-window)).
- **Test pictures.** `RS_GL_SNAPSHOT_DIR`'s are PPM.
- **Its start** (`lp_main.c`, with `linux/lp/lp_host.c`) has this program's order: the home (`learn-play/`), the network
  guard and its system-call filter, the sound ([Audio](#audio)), and mods only with the filter in force. `rs_lp.py`
  keeps its output in `learn-play/logs/last-run.log`, as the Mac game's start does, on a terminal as well. On the Mac
  the app keeps its own log, and only where it has no terminal.
- **Its build.** `linux/lp/lp.mk` builds all of it but the game into one object, `lp-host.o`. The AppImage carries that
  for the setup to link with the translated game (`lp-link.sh`, with ALSA's library). The sound servers' modules are
  found beside the program, as this program's are. This program's zlib-ng, encryption, LZMA decoder, libpng,
  libjpeg-turbo, Vorbis decoder, Kiss FFT and PFFFT (for its note detection) are in it too (all but zlib-ng's
  `compress2` not released), and so is the game's C runtime (not released; [Learn & Play
  design](../windows/DESIGN.md#libraries)).

### HDR

New, off by default, for both games ([what a player sees](details/INSTALL.md#hdr)). With `RS_HDR` not set, none of what
follows runs, and the window, its frames and the calls to the driver are as they were.

Where each part is:

| Part | Where |
|---|---|
| The curves, PQ and the shaders | `shims/platform/include/rsp_hdr.h`, shared: C and GLSL from one text, so that the Mac and iOS can take them later |
| The window, and what the desktop is told of it | `linux/src/hdr_window.c` |
| The frame's way into the window | `linux/src/hdr.c` |
| What happens inside the game's frame | `linux/gl/hdr_gl.c`, and `picture_gl.c` that finds its places; with the Vulkan renderer `shims/opengl/src/vk/vk_hdr.c` |
| The test picture | `linux/src/hdr_picture.c` (`rs-rearmed --hdr-test`) |

**The window.**

- Neither Mesa's EGL nor NVIDIA's has an HDR colour space for a Wayland window, and SDL describes no OpenGL window. So
  the window's surface is described here, over Wayland's color-management-v1, on SDL's connection and an event queue of
  our own. Only one colour-management object may exist for a surface. SDL 3.4.20 makes none, nor do the drivers' EGL.
- The messages are declared by hand and `libwayland-client` is the one SDL has loaded. So the build needs nothing of
  Wayland, and a system without it starts the game as before.
- The format is the first the driver has: 10 bits, half floats, 8 bits. `RS_HDR_BITS` picks one, for a test. There is no
  depth or stencil, as the game's framebuffer 0 is a texture of ours. EGL is held loaded meanwhile: SDL ends it when a
  format isn't to be had, and MangoHud 0.8.4 crashes in that end.
- 10 bits and half floats are BT.2020 with PQ. 8 bits are gamma 2.2 whose end is the peak, as its steps at white are
  1.6% where 8-bit PQ's are 3.8%. sway takes no such range and Hyprland takes no notice of it, so both get 8-bit PQ.
- The brightest value is always stated, as the mastering luminance where a desktop takes one and as MaxCLL. Without it
  KWin takes PQ's 10,000 nits for the picture's, and darkens white to make room. Hyprland reads it from the luminances
  alone, where the protocol has the others ignore it with PQ. No luminances end below the desktop's white, for which
  Mutter ends the program.
- The screen is asked about once the window is shown. KWin tells a hidden one, as Learn & Play's is at first, of an
  ordinary screen.
- The description goes out on the presenting thread, just before the swap, whose commit it belongs to. Nothing here
  commits the surface.
- The desktop's word on the screen (`preferred_changed`) is followed. Where the peak is under 1.1 times white, the
  description is taken away and the picture is the ordinary one. On Hyprland, which turns HDR on only for a full-screen
  window that says it is HDR, such a window says so first, with nothing in it above white.

**The Vulkan renderer's window** (`shims/opengl/src/vk/vk_present.c`, told of HDR by `rs_gfx.h`'s `rs_gfx_window`) has
two ways, as a driver that offers HDR10 describes the window itself, and a surface can have one such object only:

- *The driver's*: a swapchain of 10 bits in `HDR10_ST2084`, with the peak as `vkSetHdrMetadataEXT`'s. It comes first.
  Here the screen is only asked about. While that shows no more than white, the swapchain is the ordinary one, so a
  screen turned HDR or back costs a new swapchain.
- *Ours*: where the driver has no HDR10 for the desktop, and for Vivid colours. The swapchain's colours pass through as
  they are, and `hdr_window.c` describes the surface as it does OpenGL's. Each change goes with the frame it belongs to.
  Not where the driver offers other colour spaces but none that passes through: it may describe such a window too, and a
  second description ends the program. The picture is the ordinary one then, and the log says so.

The rules inside the frame are OpenGL's. Vulkan has nothing like `glClampColor`, so each fragment shader has the cut at
its end, and a constant of its pipeline says which: none, white, or Real glow's. The pipelines made before play are made
for half floats too, which only a run with HDR does.

**White and the peak.** PQ's signal has 203 nits for white, and a desktop shows that as its own white, R. So a white of
N nits is N x 203 / R in the signal, and the peak likewise. The peak is never more than the desktop says the screen can
show. A desktop's peak of 5,000 nits or more (Mutter gives PQ's 10,000) counts as not told.

KWin's own white is 200 nits and up, and a projector may show no more at its brightest. So a lower white of the player's
makes the room there, but only where the desktop has the screen in HDR (it is described with PQ, or in BT.2020): a white
saved for the projector would darken an ordinary screen.

**The frame.** Both games make their picture in the same steps: the stage in textures of the render size, its post
effects, one opaque draw of it into the back buffer, and over that the highway, the notes, the lyrics and the menus.

1. The back buffer has half floats: the Mac game's framebuffer 0 (supersampling's, at any render scale), and Learn &
   Play's Direct3D back buffer (`rs_gfx_back_texture`).
2. The first opaque draw into it that samples a texture of its size ends the stage. What it drew is lifted there, before
   anything is drawn over it, so text and menus never are. A stage with a lesson's video on it isn't lifted, nor does it
   go above white in Real glow: the video is a picture, whose hands and guitars would shine. `render_gl.c` knows its
   textures by their size (1024 x 576 in both games) and by how they are given: whole pictures in Learn & Play, three
   planes in the Mac game, which it draws into one. The lift is back half a second after the video.
3. The frame is scaled to the window, sharpened, and gets the mods' overlay and colour grade, in half floats. The
   grade's cube ends at white, so a colour above it is looked up at white and keeps how far above it is.
4. The last pass encodes it for the window, and dithers it.

A frame without such a draw isn't lifted (`hdr_gl_test` has the case). Learn & Play makes that draw with the game's post
effects off too: in a run so, the stage was lifted as ever.

**The curves** are this project's own. Light is value^2.2, and a colour's three channels are always scaled together, by
the largest, so that its hue stays.

- *The lift* raises light from a value of 0.6 on, to 1 + 1.4 (room - 1) times at white, 2.5 at most, room being the
  peak over white. With the end below, a lamp gets three quarters of a small room, and 2.2 times white where the peak is
  four times it. (With half the room for the lift, a lamp on a projector with white at 100 nits and a peak of 150 came
  to 120, hardly brighter than white.)
- A wall and a lamp are both white in an ordinary picture. So the lift is held back where the picture is bright all
  around: from a mean of 0.35 to 0.7 over about a sixth of the height. A smaller area left the middle of a large lamp
  darker than its rim. Nothing tells a lamp from paint whose largest channel is as high: an orange amplifier's edge is
  lifted too.
- *The end* leaves everything up to white as it is. Above it, 1 + (room - 1)(1 - e^(-(m - 1) / (room - 1))), which nears
  the peak and never passes it.
- The stage of Auto HDR has 8 bits, and the lift makes a step in it up to 2.2 times as large. Half a step of noise goes
  in before it.

**Real glow** keeps what the game's own targets cut off at white.

- A colour texture gets half floats when it is first attached to a framebuffer, if it has the frame's shape and at least
  an eighth of its width. The lyrics, the tuner's scope and shadow maps have other shapes and stay as they are.
- What is drawn over the finished stage is cut off at white draw by draw, as in Auto HDR, and only what the draws add up
  to goes above it. A target of half the frame's width stays at 8 bits. The glow of the tuner's lit peg needs both: a
  yellow peg was orange without, the colour of another string, and five times as bright.
- 8 bits also cut what the game's shaders count on having cut: alphas up to 24, and colours below 0. So every fragment
  program, ARB or GLSL, gets an end of ours, which keeps its colour from 0 to 64 and its alpha from 0 to 1. (Auto HDR
  needs none: `glClampColor` cuts there as 8 bits do.)
- The menus' colour correction adds both halves of its overlay blend for a value of exactly 0.5, which 8 bits never
  have. Half floats do, in coloured specks. That draw gets a copy of the scene in 8 bits, so what it cuts off stays cut
  off: half of the main menu's wall is above white. Without depth of field it is the draw that ends the stage too.
- In songs, up to 3% of the picture is above white, in either level: stage lamps, the highway's edges and lit strings.
  Where the stage has lamps, Real glow has them up to 1.4 times as bright as Auto HDR, in the median of a frame.

**MangoHud** draws in the swap, after all of this, into the window as it is. Its white would be PQ's 10,000 nits. So
where it is around the game, its colours are put into `MANGOHUD_CONFIG` as the window's values, before it reads that at
the first frame. It reads them once. So with a screen that isn't in HDR yet it gets an HDR window's too, which are grey
in an ordinary one: its own would be blinding once HDR comes on. A player's own `MANGOHUD_CONFIG` is left alone, with a
line in the log. With the Vulkan renderer MangoHud is a layer of its own, which should know an HDR10 swapchain by
itself. Nothing is given to it there, and how it looks hasn't been seen.

**Vivid colours** is the ordinary window, 8 bits, described as gamma 2.2 with the screen's own primaries as the desktop
tells them.

## Renderer

The game draws OpenGL 2.1 with Cg programs (Gamebryo) and GLSL 1.20 (Scaleform). Everything goes through
`libRSOpenGL` (`shims/opengl`, built as `libRSOpenGL.so`) on its OpenGL backend. `main.c` sets `RS_GL_BACKEND=gl`, as
Metal is the Mac's alone, or `vulkan` where that is chosen ([below](#the-vulkan-renderer), not released). The layers,
and what the game needs from GL, are in [METAL.md](../mac/METAL.md#layers).

- **`libRSSystemGL.so`** (`linux/gl/system_gl.c`) is the system's OpenGL, in the shape that backend expects Apple's
  framework to have. `rs_linux.h` sends `libRSOpenGL`'s `dlopen` of `OpenGL.framework` to it.
  - It answers CGL over EGL. An offscreen context is an EGL context on Mesa's surfaceless display. The current context
    is whatever EGL context is current, the shell's included.
  - It reports Apple's legacy identity: version 2.1, GLSL 1.20, and the extension list the Metal core answers, with the
    ARB assembly programs where the driver has them. It also gives Apple's names for vertex array objects.
  - Its forwarder for each name of `libRSOpenGL`'s table finds the function once: in `libOpenGL.so.0`, else
    `libGL.so.1`, then by `eglGetProcAddress`, then by the name without an ARB or EXT ending. That is needed because
    libglvnd doesn't export every older alias.
  - The table is made by the Mac build's generator (`shims/opengl/tools/gen-gl-api.py`) from Khronos's headers, as
    Mesa installs them. `linux/gl/khronos_headers.py` puts them in the form it reads. `linux/gl/gen_system_gl.py`
    writes the forwarders.
  - Played on Mesa, with AMD's graphics (the Bazzite PC and the Steam Deck) and Intel's (the Ubuntu PC's HD Graphics
    4600). Played on NVIDIA's own driver (the Arch desktop).
- **The picture's options** that are the Metal renderer's on the Mac (`linux/gl/picture_gl.c`, in the same library):
  - anisotropic filtering of the textures the game filters between mipmaps (`RS_METAL_ANISO`, 1 to 16, default 16). On a
    Raspberry Pi's graphics, which Mesa calls V3D, the default is 1, the game's own (not released): 16x is slow there
    ([Performance](details/PERFORMANCE.md#a-raspberry-pi-5)). The log says which was taken and why. Adv Display Settings
    asks the renderer for the default (`rs_gfx_switch_default`), and the installer's page asks the kernel whose graphics
    these are
  - MSAA on the game's 3D picture (`RS_METAL_MSAA`: 2, 4 or 8). It works through a multisampled twin of each
    framebuffer, resolved into the game's own textures. The default here is 1, off, where the Mac's is 4, for the cost
    on a GPU in the processor.
  - supersampling's framebuffer 0, which HDR uses too, in half floats ([HDR](#hdr))

  These are Learn & Play's too (new in 1.24.0). Its Direct3D 9 layer has one framebuffer, whose attachments it changes
  for each target, and a depth that is a renderbuffer. So a pass there begins at `glCheckFramebufferStatus`, once they
  are in place, and the render size is its back buffer's (`rs_system_gl_back_buffer`).

  A twin that is out of date waits for a clear that covers its target whole, and until then the target is drawn to
  without MSAA. Learn & Play's back buffer, into which it draws the note highway, the menus and all text, is cleared so
  only as the game starts. So its twin takes what the back buffer holds instead (`fill_twin`, not released): after MSAA
  is changed in Adv Display Settings, and in a back buffer of another size.

  `RS_GL_FBO_LOG=1` logs the framebuffers the game makes.
- **What a tile-based graphics chip need not move** (`linux/gl/tile_gl.c`, not released). Such a chip draws a pass in
  memory of its own. It reads every picture attached into that memory first and writes it back after, wanted or not.
  Two rules tell it what nobody wants, only where that is certain, so the picture stays the same to the byte:
  - A depth and stencil that a clear is about to cover whole are given up first (`glInvalidateFramebuffer`), when the
    pass before used them with another picture.
  - A target whose first draw covers all of it is cleared first, so that its old contents aren't read. That the draw
    covers it is measured on the graphics chip, once, and holds while its program, numbers, vertices and size stay the
    same.

  They are on by default on a Raspberry Pi's V3D alone. What they add, about 1,000 calls to the driver a frame, nearly
  all of them questions about OpenGL's state, would be for nothing on a PC. `RS_GL_TILES=1` turns them on for any chip
  and `0` turns them off. `poison` fills what is given up with magenta first, so that a mistake shows on any chip. Only
  one doesn't: a depth given up in the middle of a pass, which V3D alone draws wrong.
- **Uploads in halves on a Raspberry Pi** (`linux/gl/halves_gl.c`, not released), around a fault of Mesa's v3d. The Mac
  game ended in the driver there as a song started.
  - A one-level texture given whole gets new memory, and v3d goes through the textures of the last draw to point them at
    it. A fragment program that samples units 0 and 2 leaves a gap at 1, which v3d reads through. Mesa's main branch
    still had it on 2026-12-29.
  - So after a draw with such a gap, an upload is given as two halves, which never get there. A single block of 4 by 4
    is given room for smaller levels first. A texture of one pixel is left as it is.
  - Only on V3D, as half an upload has to wait for the draws that still read the texture. `RS_GL_HALVES=1` does it to
    every upload on any chip, and `0` to none.
- **Draws that sample the texture they draw into** have a texture barrier before them, where the Metal core samples a
  copy. The tuner blurs its peg's glow in place that way, twice a frame.
  - OpenGL leaves such a draw undefined. A driver that keeps a pass in tile memory (Mesa's asahi on an Apple M1) gives
    it the texture as the pass before left it.
  - What counts is the bound framebuffer's colour texture, attached whole, on the `GL_TEXTURE_2D` of a unit the draw
    samples. The Metal core too counts only the units its program samples. Those units are a GLSL program's samplers, an
    ARB fragment program's `texture[N]`, or fixed function's units with `GL_TEXTURE_2D` on. Where that isn't known, it
    is every unit.
  - A target merely left bound on another unit, as Learn & Play leaves one, is no such draw. A barrier before each of
    those took its menus on a Raspberry Pi 5 from about 31 frames a second to 5.
- **The Cg shim** (`shims/cg`, built as `libCg.so`) runs on its `arb` backend, the default on OpenGL. The game's ARB
  programs go to the driver's own. `RS_CG_BACKEND=glsl` translates them to GLSL instead.
  - `main.c` turns the Cg library's pair cache off (`RS_CG_PAIR_CACHE=0`), as its default place is in the Mac's
    `~/Library`.
  - The program loads it with its own libraries first (`RTLD_DEEPBIND`, `linux/src/imports.c`). So its OpenGL calls
    reach `libRSOpenGL`, as the Mac's two-level names bind them. They don't reach the system's `libGL`, which the
    program has for the overlay. Otherwise a Cg bind would go straight to `libGL`, and libRSOpenGL's record of what is
    bound would go out of date.
- **The render API for mods** (`shims/include/rs_render.h`,
  [METAL.md](../mac/METAL.md#render-api-shimsincluders_renderh); `linux/gl/render_gl.c`, in the same library). It is the
  Metal core's rules on OpenGL, so rearmed-mods' note and highway colours run here.
  - An upload of level 0 of a 2D texture finds its rule by size, and by the hash of the same bytes with the same
    function (`shims/opengl/src/rs_hash.h`). The uploads are `glTexImage2D`, `glCompressedTexImage2D`, and a
    `glTexSubImage2D` of the whole level. So the hashes a mod lists for the Mac edition are this edition's
    (`rc_target()` is `mac-x64`).
  - A draw with a rule's texture bound to a unit is skipped when the rule hides it. The draws are `glDrawArrays`,
    `glDrawElements`, and the instanced forms the game calls.
  - With the mod's pixels, a texture of the library's own that holds them is bound to that unit for the draw. It is
    sampled with the filter and wrap the game gave its texture, on one level. The game's binding and active unit are
    put back after.
  - Pixels a mod gives from any thread are made into that texture at the next such draw. The client's pixel-store
    state and the unpack buffer's binding are kept.
  - A draw with no rule's texture bound costs one test, as does an upload with no rule made.
  - Unlike the Metal core, which knows the units a draw's program samples, every unit counts here. A hidden texture
    left bound to a unit the program doesn't sample hides the draw too.
  - libRSOpenGL's `rs_render_*` take these (`rs_system_gl_render_*`) on its OpenGL backend. The program offers them to
    the mods (`linux/src/imports.c`). A mod finds them with `dlsym(RTLD_DEFAULT, …)`, and libRSOpenGL is loaded with
    `RTLD_LOCAL`, so that lookup wouldn't reach it.
  - The texture log is the Metal core's (`RS_GL_TEX_LOG`, `RS_GL_TEX_DUMP`, `RS_GL_TEX_MARK`). Its lines have the
    seconds since the start where the Mac's have the frame, and it has none of the Mac's kinds of draw
    (`<file>.draws`).
- Not here: Metal's shader preparation.

### Shader corpus

The corpus and its warm-up are for Metal ([METAL.md](../mac/METAL.md#shader-translation)). On OpenGL, the driver
compiles the game's programs as it loads them. The Vulkan renderer (not released) takes the shaders from the game's
files at the first start with it ([below](#the-vulkan-renderer)).

### The Vulkan renderer

A trial, not released yet: the games draw with OpenGL unless Vulkan is chosen.

- **A library of its own, `libRSVulkan.so`** (`shims/opengl/src/vk`, `make -C linux vulkan`), in the place the Metal
  core has on the Mac. `libRSOpenGL` opens it when `RS_GL_BACKEND=vulkan` asks for it and at no other time. It hands
  over one table with its function for each OpenGL call (`rsvk.h`), and everything above that table stays as it is.
- **The graphics card is checked first** (`vk_host.c`). It needs Vulkan 1.1, dynamic rendering, synchronization2 and
  timeline semaphores. Each is asked for by name, never by the driver's version. A software driver is never taken by
  itself.
- **Without a card, a driver or the library, the backend is OpenGL**, and the log says why:

  ```
  [rs-gl] renderer: OpenGL (Vulkan was chosen, but there is no libvulkan.so.1 on this system)
  ```

  A program that knows OpenGL's window alone ends there too, with that line.
- **Which renderer a start draws with** (`linux/src/renderer.c`, for both games): `RS_GL_BACKEND=gl` or `vulkan` in the
  environment, else the home's file `renderer` (`opengl` or `vulkan`), else OpenGL.
  - Where anything of Vulkan is missing, OpenGL's window opens in the same start, with that one line in the log.
  - A start with Vulkan leaves a mark in the home, `vulkan-session`, before anything of Vulkan is opened, as a broken
    driver may crash there, and until the game ends as it should. After two in a row that didn't, the file says `opengl`
    again. The log says so, and `renderer-fallback.txt` says when. The Mac app does the same with Metal.
- **A program can choose again** after it has read its settings, before it makes its first context (`rs_gfx_select`).
- **What draws through it stays as it is.** The Cg library gives it GLSL, as on the Mac. Learn & Play's Direct3D 9 layer
  sees that the renderer isn't OpenGL and sends its uploads the plain way: a draw takes what it reads as it is issued,
  so nothing ever waits for the graphics card to be done with a buffer.
- **The core is written after the Metal core**, with the same function names where the logic is the same. Three of the
  Metal core's files are compiled as they are, as C. Recordings of both games, drawn again by it, look as OpenGL's do,
  from the title to the note highway.
- **A draw that samples the picture it draws into** (the tuner's glow) samples a copy of it, as on the Mac.
- **Anti-aliasing** (`RS_METAL_MSAA`, off by default as on OpenGL) has the Metal core's rules: a pass of the 3D scene
  draws into twins of its targets with 2, 4 or 8 samples, which become the game's own pictures as the pass ends. It and
  `RS_METAL_ANISO` can change while the game runs. Learn & Play's back buffer has it too, for the highway, the menus and
  the texts: the game clears it only while it starts, and a first draw over all of it counts as a clear (`vk_pass.c`).
- **A call of the game's records no Vulkan command.** It adds to a list of the frame (`vk_pass.c`): passes with their
  draws, and copies. When the frame is shown, flushed or read back, the list goes to a thread of the renderer's own
  (`vk_record.c`), which makes commands of it and gives them to the graphics card. The game's thread goes on with the
  next frame, at most two ahead of the card.
  - Uploads go in front of everything, unless the frame has already used what they replace. All barriers go in one call
    before a pass.
  - A chip that draws in tiles (the Raspberry Pi's, Apple's, a phone's) brings each picture from memory into its tiles
    as a pass begins and writes it back as it ends, unless it is told not to. The whole list knows what is needed
    (`vk_rules.c`): nothing is stored that is replaced before anybody looks at it, nothing is loaded that is cleared or
    drawn over whole, and depth that no draw of a pass uses is left alone. A highway frame of Learn & Play moves 65 MB
    of pictures at 1080p that way instead of 165, and one of the Mac game 49 instead of 132.
  - Whether a draw covers its whole target is worked out from its vertices and the text of its vertex shader
    (`vk_cover.c`).
  - One rule guesses about the next frame: depth is dropped at a frame's end once 60 frames in a row have begun by
    clearing it. If a later one needs it after all, the log says so, that one picture is wrong, and that depth is kept
    from then on.
- **Memory** (`vk_mem.cpp`, the Vulkan Memory Allocator) is asked of the driver in pieces of 64 MB at most. The
  recordings of both games need 270 to 530 MB of it. When it runs out, what has been deleted is waited for and given
  back. Then the game goes on without what there is no room for: a texture is black, or anti-aliasing is off.
- **When the graphics card is lost**, or stops answering for 10 seconds, the pictures are gone and the game ends
  (`vk_stop.c`). After either trouble the next start draws with OpenGL, and the log says why:

  ```
  [rs-gl] renderer: OpenGL (Vulkan was chosen, but the last game drawn with it had to stop: the graphics card was lost)
  ```

  The start after that is Vulkan's again. What carries the word is a file in the game's part of the home,
  `vulkan-stopped`, removed as it is read.
- **The CPU never reads the GPU's memory.** Every buffer has a copy of its own on the CPU's side. One that is written
  once gets a copy in the GPU's memory too. Of one that changes, the part a draw reads goes into the frame's own memory
  (`vk_ring.c`), once however many draws read it. Vertices that don't sit on 4 bytes are spread out on the way.
  - Learn & Play's Direct3D layer keeps every buffer's contents itself, as the game writes into them. The renderer reads
    them there (`rs_gfx_buffer_memory`) and has no copy of its own.
- **Depth** that is no texture (Learn & Play's scene has it so) is made for drawing alone, as AMD's driver compresses it
  better then. Neither game reads it back. If somebody does, it becomes one that can be read.
- **Textures** keep the format the game gives them. S3TC is asked for format by format, as the Raspberry Pi 5 samples it
  and yet says no to the feature. A card that can't sample it gets the textures unpacked, 4 to 8 times as large, and the
  log says so.
- **Shaders**: a pass over the words (`vk_glsl.c`) makes GLSL for Vulkan of the games' GLSL 1.20, and Khronos's glslang
  makes SPIR-V of that. Each shader is converted once, alone: its varyings have fixed places by their names, and the
  pass writes down the place of every uniform.
  - Linking a program takes the pass alone. The SPIR-V, some 5 ms a shader, comes from up to 8 helper threads
    (`vk_cache.c`), and the first draw with the program waits for it. That is nearly always at once: both games link a
    program in the frame they draw it in. So the helpers have the same priority as other threads, and glslang, whose
    first use takes 300 ms, is made ready ahead by a helper with nothing to do.
  - Each shader's SPIR-V is kept in a file, in `cache/vulkan` of the home, or of its `learn-play` for Learn & Play
    (`RS_METAL_CACHE_DIR` moves it, `RS_METAL_CACHE=0` keeps nothing), so it is made once. A file that is cut off,
    damaged or another version's isn't used: that shader is made again. What nobody has used for 90 days goes.
- **Pipelines** (a pair of shaders with the state they are drawn with) take 3 to 6 ms each to make, 30 at worst. So the
  ones a run will need are made as it starts, by the same helpers (`vk_ready.c`), and the first draw finds them.
  Culling, depth and stencil are no part of one where the card has extended dynamic state 1.
  - `known_pipelines.tsv`, built in, lists the pipelines both games were seen to draw with: the hashes of two shaders
    and the state, nothing of a game's. `linux/record_pipelines.py` adds what new runs drew with.
  - The shaders themselves come from the player's own files. The first start with Vulkan chosen takes them out, in three
    seconds or less (`linux/install/rs_shaders.py`, with the Mac's tools for its Metal corpus), into `shaders.glsl` in
    the renderer's cache folder. A start does so again when the game's files or this version have changed.
  - What a run draws with that the list hasn't got is noted in `pipelines.txt` there, and is ready in the next run.
  - A pipeline that is still missing at a draw is made there and then. `RS_METAL_CACHE_STATS=1` has the log name it.
- **The window** (`vk_present.c`, `rs_gfx_create_window`). The program makes the window, with SDL. The renderer asks it
  for a surface and its size, and shows the frames in it by itself.
  - A frame's end: its list goes to the graphics card first, so that the card is at work before anything waits for the
    desktop. Then the lists' thread fetches the window's next image, draws the picture into it in one last pass, and
    presents it.
  - That pass turns the picture upright, fits it into the window, sharpens it and puts a mod's colour grade over it
    (`vk_present_pass.c`), with the filters of the OpenGL shell. The two pictures are at most 2 of 255 apart, and 5 with
    all of it at once.
  - The game's picture can be scaled and sharpened before that, for the mods' overlay to be drawn over it at the
    window's size (`rs_gfx_scene_end`), as the Mac game's shell has it.
  - A caller that has its picture in a texture can have that shown, with no copy (`rs_gfx_present_texture`). Learn &
    Play's Direct3D layer does, with its back buffer, while no mod draws over it.
  - The wait for the screen is a call of its own (`rs_gfx_wait`): until the frame just presented is on the screen, or
    the one before it. Where the driver tells when a frame is there (`VK_KHR_present_wait`, or its second version), it
    goes by that. Else it goes by the graphics card, and by the next free image of the window. (Mesa before 26.2.6 calls
    such a wait in an X11 window a lost graphics card when its time is up. It is taken for what it is.)
  - Without vertical sync the newest frame is shown (`MAILBOX`), or each at once where the desktop hasn't that.
  - A frame goes to the desktop as soon as it is made, with one before it at most still waiting for the screen. On
    Wayland without its fifo protocol (`wp_fifo_v1`) a present itself waits for the one before it, behind a window no
    one sees for good. The program looks for that protocol as it opens the window (`rsl_wayland_holds`), and tells the
    renderer where it is missing (`rs_gfx_window::holds`). There the last frame has to be on the screen before the next
    is handed over, from the first one on. Where the driver doesn't tell when a frame is there, no present may wait: the
    newest frame is shown, and the game keeps the screen's rate itself.
  - SDL goes through Xwayland on such a desktop by itself, where no present was seen to wait. The games ask it for
    Wayland where HDR is on, and `SDL_VIDEODRIVER=wayland` does too.
  - Where the program knows of nothing, a present made while the last frame is still on its way shows whether it waits.
    The renderer looks at the first 30 of them, and then keeps to the same rule. With low-latency presentation the last
    is there before the next is made, and nothing shows it. So a frame that didn't come in time has to come before
    another is handed over.
  - A window no one can see gets no frames. Where the program isn't told, the wait has a limit, and frames are left out
    until the desktop takes one again. Every two seconds the renderer makes the swapchain again meanwhile, in case it is
    only the word that doesn't come.
  - A swapchain that no longer fits, a lost surface, or a present that fails cost a few frames and not the run: the
    renderer makes the swapchain again, or asks for a new surface.
- **The games in it** (`linux/src/vk_window.c`, for both):
  - SDL makes the window, with no OpenGL. So the mods' overlay draws with the renderer's OpenGL calls in place of the
    system's (`overlay_gl.c`), and Learn & Play has no context to hand from thread to thread.
  - The wait for the screen comes after a frame is presented and before the game begins the next one. So the game reads
    its keys and its song's clock as late as it can. One finished picture waits for the screen while the game makes the
    next, and no more: a frame is on the screen two refreshes after the game began it.
  - With low-latency presentation (`RS_METAL_DRAWABLES=2`) none waits, and a frame is there a refresh sooner. The
    processor and the graphics card have one refresh together then.
  - Where more than three frames of a second come late, one more waits, for ten seconds and then longer each time
    (`rsl_more_waits`): one again with low-latency presentation, and two without it, but for Wayland. The log says when.
  - Some desktops need three refreshes of a fast screen to show a frame: KDE Plasma on Wayland at 120 Hz took 25 ms from
    a frame's beginning. A frame that takes the processor and the card nearly two refreshes together needs three as well
    (Learn & Play's song on an integrated card at 120 Hz). With two frames under way that is 80 to 90 a second, and the
    card is idle meanwhile. So a third may be under way there (`rsl_third_frame`). Each begins so that its commands
    reach the card just before that is done with the last one's, so none waits there (`rsl_card_start`). It is tried
    after two such seconds, and stays only where it makes frames a tenth more, each on the screen no later than before
    by more than a quarter of a refresh. On a 60 Hz screen a twentieth more frames will do, each up to a refresh later:
    KDE Plasma on an M1 with Asahi came to 41 to 55 frames a second in the menus with two, and to 60 with three, their
    pictures about 12 ms later. One that was turned down there gets its next try after five seconds, then ten, up to
    forty. Two are seen once more before it is kept, as a load may have ended meanwhile,
    and now and then after that, first two seconds later, as the load may still have been ending. One that was turned
    down gets its next try ten seconds later where the scene has become slower, and twice as long after that each time.
    The log says when three are on their way.
  - On a screen faster than 150 Hz a fourth and a fifth are asked for in the same way, once the one before is kept
    (`rsl_frames_more`): KDE at 240 Hz with HDR and NVIDIA's card was four to five refreshes behind. There the rule
    looks each half second, and allows three quarters of a refresh more: a desktop's own time differs by more than a
    quarter of 4 ms from one second to the next. One that was turned down is tried again after five to ten seconds.
  - Low-latency presentation has them all as well, from when one picture waits. Without them KDE Plasma at 240 Hz came
    to 160 frames a second there: two frames in three refreshes.
  - Where a frame takes the graphics card longer than a refresh, frames would begin in pairs, 25 ms and 8 ms after one
    another on a 120 Hz screen, and the notes would jerk by that. So a frame begins no sooner after the last one than
    nine tenths of what frames have taken lately (`rsl_even_start`). The card isn't free before that, so no picture is
    later.
  - Learn & Play's wait is at the end of Present, outside the device's lock. With `RS_FPS`, the clock's wait comes
    before the keys too.
  - Frames that come faster than the screen's rate, as with no display, aren't held by it: the program keeps the rate
    itself, as with OpenGL.
- **The render API for mods** (note and highway colours) is the Metal core's, with the same rules and hashes
  (`vk_render.c`). A mod makes its rules as it loads. Learn & Play reads the Renderer setting after that, and OpenGL can
  still take over as the window opens. So the rule a mod holds is `rs_gfx.c`'s, and goes along to the renderer that
  draws.
- **Known limits** at 120 Hz, on KDE Plasma and an integrated Intel card:
  - The Mac game's menus fall below 100 frames a second for some seconds at times on Kubuntu 26.04, where OpenGL keeps
    120: 92 to 114 on average over eight runs. Why isn't known. It is so with and without the last changes to
    `rsl_third_frame`, and Manjaro with KDE keeps 120.
  - After a load, a third frame may stay under way for up to about 15 seconds though two would do: notes are then 8 ms
    later (25 ms after a frame's beginning, for 17). The look after two seconds often falls into the same load. Seen in
    the Mac game, in four of six runs.
- **HDR** has two ways into its window: [HDR](#hdr).

Its switches: `RS_GRAPHICS_CARD`, the player's choice of a card ([below](#the-graphics-card)); `RS_VK_DEVICE=<part of a
card's name>`, which goes before it; `RS_VK_FRAME_LOG=1`, a line a second in the log with the frames and how long after
its beginning each is on the screen, and another with what the rules above go by (without it, that second line is there
every ten seconds); for tests `RS_VK_VALIDATE=1` (Vulkan's validation layer), `RS_VK_LESS=1` (as a card with the least
it needs), `RS_VK_ONE_THREAD=1` (all of it on the game's thread) and `RS_VK_POISON=1` (whatever a pass is told to drop
is painted) and `RS_VK_READY_FIRST=1` (no draw before all known pipelines are made). `RS_METAL_PASS_TIMES=FILE` lists a
frame's passes, as on the Mac: the graphics card's time for each, and the megabytes it loads and stores.

### The graphics card

`RS_GRAPHICS_CARD` names a card by its PCI numbers, which it keeps in another slot and under another driver. A start
(`linux/install/rs_cards.py`, for both games) looks for it among the render nodes in `/sys/class/drm`.

- **Vulkan**: the renderer takes the card with those numbers (`vk_host.c`), of two alike the one at the place given
  (`VK_EXT_pci_bus_info`). Where Vulkan can't use it, OpenGL draws.
- **OpenGL**: the choice is the driver's, by the environment. NVIDIA's own takes `__NV_PRIME_RENDER_OFFLOAD=1`, and the
  card's node in `__NV_PRIME_RENDER_OFFLOAD_PROVIDER`. Mesa takes `DRI_PRIME=pci-…`. Where another maker's EGL driver
  is installed too, that one is asked first, so EGL gets Mesa's alone (`__EGL_VENDOR_LIBRARY_FILENAMES`). What a
  desktop's own hint has set of these for the menu's entry gives way to the player's choice.
- **OpenGL is tried first**, in a process of its own: the session's display and a compatibility context, with no window.
  A driver that can't hand its pictures to this desktop would otherwise leave the game without a window. Where the try
  fails, the environment stays as it was.
- **A card that isn't there**: the start sets `RS_GRAPHICS_CARD=auto`, so Learn & Play's program doesn't take the choice
  from its `options.env` either.

## Libraries

Both games have the open libraries they use inside them, in versions of 2012 and before. On Linux they have one version
of each instead, from one source, on x86-64 and on arm64:

| Library | In the games | On Linux, both games | Gains |
|---|---|---|---|
| zlib, unpacking | 1.2.3 (the Mac game), 1.2.7 (Learn & Play) | zlib-ng 2.3.3 | time |
| Encryption | Crypto++, the Rijndael reference code | `shims/game`'s, on the processor's AES instructions | time |
| 7-Zip | LZMA SDK 9.20 | LZMA SDK 26.06 | time |
| Vorbis | Tremor, changed by Audiokinetic | Tremor, changed the same way | one version, a little time |
| Kiss FFT | an old copy | 131.2.0 | one version |
| libpng | 1.5.13 | 1.6.59 | the fixes since 2012 |
| libjpeg | 8d | libjpeg-turbo 3.2.2 | the fixes since 2012 |
| Bink 2 | RAD's own library | FFmpeg 7.1.2 ([Video](#video-bink)) | time in the setup |
| Lua | 5.1.4 with LNUM | the same, in the Mac game alone | one version |

Released in 1.24.0 are the Mac game's zlib and its AES, and Learn & Play's packing of the profile. The rest is not
released. Learn & Play keeps its own Lua, translated ([why](../windows/DESIGN.md#libraries)). Both games keep their own
TLSF, TinyXML and Scaleform, whose insides their other code uses directly, and Learn & Play its PortAudio.

On x86-64 the Mac game's own copies could run as they are, as nothing is translated there. One by one, for that game:

- **zlib.** The Mac app's `zlib` override module answers all eight functions, over zlib-ng
  (`linux/zlib/build-zlib-ng.sh`). zlib-ng is 2.3.3, downloaded and checked, static, with its SIMD chosen as it runs.
  Its names are `rs_z_*`, and aren't offered to the libraries in the process. So the system's libz, which Mesa and SDL
  load, is never met.
- **AES.** The AES of the game's crypto is four functions of the `crypto` module: a block either way, and Crypto++'s
  CTR and CFB decryption, which the songs' files and the archives' tables use. They run on the processor's AES
  instructions, x86-64's or arm64's (`shims/game/src/crypto_aes.c`; arm64's are not released), or the reference
  algorithm where there are none.
- **7-Zip** (not released). A start unpacks the ten or so 7-Zip archives in `cache.psarc` and the menu overlay. Both
  games do that with the LZMA SDK of 2010 inside them. Its two busy functions, a folder unpacked and the CRC-32, are
  hook points now, `sz_folder_decode` and `sz_crc_update`. The hooks (`overrides/mods/sevenzip.c`, one source for both
  games on either CPU) answer them with today's SDK, 26.06 (`shims/game/third_party/lzma-26.06`), and zlib-ng.
  - The game's own code still reads an archive's lists and its stream. It also unpacks a folder the hooks don't know (a
    file stored as it is, or packed with a filter), which the games' archives don't have.
  - What makes the difference is the SDK's own loop in assembly. The SDK has arm64's in GNU syntax, and x86-64's for
    MASM alone: `x86_64.py` beside it made the GNU form once, and held the two to be the same instructions.
  - `RS_NATIVE_7Z=0` is the game's own decoder. `check` runs both, and logs any difference.
- **PNG and JPEG** (not released). libpng 1.6.59 and libjpeg-turbo 3.2.2 (`linux/pictures/build-pictures.sh`: downloaded,
  checked, static, their names hidden) take the place of the game's libpng 1.5.13 and libjpeg 8d. They answer every
  function the game calls of either, as the Mac app's `png` and `jpeg` modules do.
  - The gain is the fixes since 2012, not speed. Neither game has a PNG or a JPEG among its files, and none of 2,242
    custom songs has one. Only Scaleform's loaders would read one. So neither library is built with its vector code:
    one plain C gives the same pixels on every processor.
  - libpng 1.6 gives the pixels 1.5 gives, in all of the 25,271 PNGs found on a PC. Where a made-up picture of 16 bits a
    colour is cut to 8 with a gamma, a value may be 1 apart. A damaged file is refused in 1.6's words.
  - libjpeg-turbo is built for libjpeg 8's interface, as the game has the library's structs in its own memory. Every
    field of them has libjpeg 8's place, and the sizes are checked as it is compiled. The numbers in a picture and its
    brightness come out the same. Its colours do too where they are stored in full. Where they are stored at half the
    size, as in most photographs, libjpeg-turbo draws them out as libjpeg 6 did, and libjpeg 8 in a way of its own. Of
    2,036 JPEGs found on a PC 1,606 came out the same. The other 430 are 39 dB apart in the median, 27 at worst. A
    picture made with libjpeg 8's own extension of JPEG (blocks of another size) isn't read, as in most programs.
  - IJG's own libjpeg 10 would be closer in those colours. It has no published checksum or signature, and its structs
    are not the game's.
- **Lua** (not released). The Mac app's Lua: 5.1.4 with the LNUM patch, which the game's scripts are compiled for
  (`shims/game/third_party/lua-5.1.4-lnum`). It is the language and its interface, the 106 functions the game calls.
  `string`, `table` and the other standard libraries stay the game's own, on top of it.
- **Vorbis** (not released). Every song and most of the game's sounds are Vorbis, decoded inside Wwise by Audiokinetic's
  changed copy of Xiph's Tremor. Both games now have one decoder, on x86-64 and arm64: the same Tremor, changed in the
  same way (`shims/game/src/ak_vorbis.c`).
  - It stands behind the three functions the sound engine calls: a sound's setup, its end, and packets decoded. The
    Mac game has them from the `vorbis` override module, Learn & Play from `win-x86/shims/win32_vorbis.c`.
  - The tables and the codebooks are read from the player's own game.
  - Its samples are the game's to the bit, in both games and on both processors ([TESTING.md](TESTING.md#vorbis)).
  - It never reads or writes outside a buffer, whatever a custom song's file says. A setup it can't read is refused, and
    that sound doesn't play. The game's own decoder doesn't check.
  - `RS_NATIVE_VORBIS=0` plays with the game's own on x86-64. On arm64 that isn't built.
- **Kiss FFT** (not released). Wwise's convolution reverb and phase vocoder have a renamed copy of it. Both games now
  have Kiss FFT 131.2.0, as its project released it (`shims/game/third_party/kissfft-131.2.0`), behind the three
  functions they call: the `kissfft` override module, and `win-x86/shims/win32_kissfft.c`.
  - The transform there is the game's to the bit. The one back is too, except at sizes of 4 to a power, where the game
    adds in another order: at most 3e-7 of the largest number apart.
  - `RS_NATIVE_KISSFFT=0` leaves the game's own, as for Vorbis.

On x86-64 the two sides have one calling convention, so each of the game's functions becomes a jump to the library's
(`linux/src/libraries.c`). `RS_NATIVE_PNG=0`, `RS_NATIVE_JPEG=0` and `RS_NATIVE_LUA=0` each leave the game's own copy
running. On arm64 the Mac app's adapters stand between them. The game's own copies aren't in the translation there, so
these switches, Vorbis's and Kiss FFT's do nothing but say so ([ARM64.md](ARM64.md#libraries)).
`linux/test/crypto_test.c`, `libraries_test.c`, `vorbis_test.c` and `kissfft_test.c` hold them all against the game's own
([TESTING.md](TESTING.md)).

Learn & Play has the same zlib, libpng and libjpeg-turbo, but not the same Lua
([its design](../windows/DESIGN.md#libraries)).

The check of a song's signature (`crypto`'s DSA) is the Mac app's rewrite too (on x86-64 not released). The key
unpacker there is the game's own, and so are the functions of the Mac app's `efd` and `dsp`. On arm64 all of them are
native, in the place of translated code. `RS_NATIVE_CRYPTO=0` leaves the game's own AES and signature check running on
x86-64, and `=check` compares the signature's.

**The game's strings counted** (not released; the `text` override module, `utf8_text.h`). The game keeps its strings in
UTF-8, and counts through the whole of one each time it asks for its length, or for one of its characters. When it takes
the hash of a name, it asks for both at each character. That was three quarters of what a song's archive cost the
game's thread while it was mounted.

- The length and the character with a number are native now, on x86-64 and arm64. They pass over eight bytes at once
  where each is a character by itself, and take a longer character as the game does.
- Learn & Play's two functions are the same ones, from the same source (`win-x86/shims/win32_text.c`), on Linux alone
  so far.
- `RS_NATIVE_TEXT=0` runs the game's own functions, or on arm64 counts a character at a time as they do.
  `LP_NATIVE_TEXT=0` runs Learn & Play's own.

**The game's JSON** (`tools/ws7/recomp/overrides/src/json_glue.c`, not released). The songs' manifests, the profile and
the menus' data are JSON values in the game's memory. Most of the pause as Learn a Song opens or closes was the code
that reads them. These of the game's functions now read the same values in place, as Learn & Play's do:

| Function | What it did for each call |
|---|---|
| a member by name | made an interned key (an allocation, a lock, a hash table), searched with it and freed it |
| a member put in its place | moved every member between the object's end and that place by one, each with the counts of its key and its value up and down |
| a song by a lesson's key | listed all the songs, with a reference to each, and copied each one's key |
| a text by name, and a text among a list's | made the same key; compared the list's values one by one, each through a copy |
| a tuning's name | listed the tuning definitions and formatted "string0", "string1" and so on, for every song |
| a player's record of a song | built the song's id as text and looked up three names |
| the profile as text | copied the whole tree, printed the copy token by token and destroyed it |
| the interned keys, a printf into a string | the same in many more steps |

- Lessons asks for the song of each lesson in one go. The places of the keys passed on the way are kept that long, so
  the songs are looked through once.
- How a value is read is one source for both games (`overrides/mods/json_values.h`), for 32 and 64 bits.
- A native one that meets something it doesn't know (a path, a name twice in an object, another kind of value) hands
  the untouched call to the game's own function. So does the tuning's name while a mod has a hook on a mid point
  inside it (Seven-String Guitar's two). A hook point the original called (`profile_of_player`) is still called.
- The game's own function stays: on x86-64 its code as it is, entered past the jump written at its start
  (`rsl_install_json` in `linux/src/patch.c`). On arm64 its translation, kept beside the native one
  ([recompiler](../recompiler/README.md#the-64-bit-front-end-mac)).
- `RS_NATIVE_JSON=0` turns them off. `RS_NATIVE_JSON=check` runs both and logs any difference.

**The Mac game's busiest functions** (not released; `tools/ws7/recomp/overrides/src/busy.h` and the modules named
below). 112 functions are native, each written from the game's own instructions: those that take much of the time in
the profiles from an x86-64 PC, and the counterpart of each that is native in Learn & Play. On arm64 they stand in for
translated code, where nearly every read and write has a fence, for x86's order of memory. On x86-64 they stand in for
the game's own machine code: not to be faster there, but so that both games, on both kinds of processor, run the same
parts as code that can be read and changed.

- They give the game's bits: the same sums in single precision, in its order, each rounded by itself. Where a sum is no
  number, it is made again by x86's rule for which NaN is kept. (The particles', the detection's and the skins' sums may
  give another NaN.)
- A fence stands at each function's edges and around each call of the game's code. To another thread each stretch
  between two fences is one step. That is enough for code that waits for no other thread and tells none anything by
  plain memory. Each function was read for that. No test shows it.
- The game's own function stays beside each: on arm64 its translation, on x86-64 its code, entered past the jump
  written at its start (`rsl_install_busy` in `linux/src/patch.c`). A switch for each group runs it (`=0`), and on
  x86-64 then no jump is written. `=check` runs both and logs any difference. The switches are `RS_NATIVE_SCENE`,
  `_DRAWING`, `_EFFECTS`, `_LOOPS`, `_ALLOC`, `_HIGHWAY`, `_GLUE`, `_THINGS` and `_DETECT`
  ([Testing](TESTING.md#diagnostics)).
- Each module has a test that holds it to the game's own machine code on x86-64, and to the answers of that under
  qemu-user ([Testing](TESTING.md)). On x86-64 a song was played with all of them at `check`, with no difference in more
  than 52 million calls. On arm64 no program with them has run a game yet, and no time
  is measured.
- What the Mac's compiler put into its callers has no function to stand in for. Of what is native in Learn & Play, a
  particle's fading, a bone's matrix, the count of a mesh's triangles and the search for a spectrum's peak are native
  here in their callers. The string made and assigned and the ring of the guitar's sound stay the game's own.
- Learn & Play's counterparts are other code, for another compiler's game ([Windows
  design](../windows/DESIGN.md#libraries)).

*The walks through the scene* (`scene_glue.c`), 14 functions: what animates an object, its place, the spheres around
things, the update of nodes and meshes, a mesh's modifiers, and the list of what is there to draw.

- Methods are called in the game's order. One that does nothing, or only answers its class or a number, is read from
  its code once and not called.
- A node that turns to the camera, and a list with no room left, go to the game's own function.

*The sound engine's effects* (`effects_glue.c`), 18 functions: the expander, the equalizer's filter, the room reverb's
delay network, reflections and all-pass, two limiters, a network of sixteen delay lines, the flanger, a mix with a
ramp, a curve on the level, small filters and delays, and the convolution reverb's sum of products. On the x86-64 PC
they were about 61% of the sound engine's thread. The translation asks after every sum whether it is a NaN. A native
one asks a step's last results, on either processor.

*The note detection's spectra and the longest loops* (`loops_glue.c`), 10 functions:

| Function | What it does |
|---|---|
| `dsp_fft`, `dsp_spectrum` | the note detection's transform, two fifths of its thread, and the spectrum around it |
| `note_repeats`, `note_levels` | how many of the last second's blocks are marked; how loud each of the 128 notes is |
| `crowd_sort` | the order of the crowd's 2,048 sprites, each frame |
| `mesh_stream_of` | a mesh's stream by its meaning |
| `numbered_find`, `numbered_or_made`, `sphere_followed` | three look-ups in trees |
| `steam_request_of` | whether the answer for one of the shop's packs has come |

- The transform is the game's own, radix 2 in its order, four numbers at a time, with its factors made once. PFFFT,
  which Learn & Play's has, would give other bits. On the x86-64 PC it takes a quarter of the time of the game's own
  code (4,096 points: 20 us and 79 us).
- An answer that has come, a thing not made yet and a sphere that has changed go to the game's own function.
- The copy of the ring of samples (0x100233db0) stays the game's own. Its places are what one thread tells another, and
  fences at a function's edges are not shown to be enough there.

*The drawing* (`drawing_glue.c`), nine functions. For each mesh of each frame the engine goes through them between its
calls of OpenGL:

| Function | What it does for each mesh |
|---|---|
| a mesh's states | blending, the alpha test, the stencil, lines or areas and the depth test, told to GL and kept with what they were |
| the stages' textures (two) | finds the texture of each stage of the shader, and its clamp mode and filters |
| a texture to GL | gives Cg the texture, and GL its sampler states |
| the vertex streams | a buffer, a place and a stride for each of the shader's inputs |
| a shader's constants, and one constant | asks each one's function for its value; gives Cg a value |
| a list of meshes | the loop over a shader's meshes, passes and parts, down to the draw call |
| is anything shown | asks for each thing of two lists, until one is |

- GL and Cg are called with the same arguments in the same order, through the image's import slots. So a mod or another
  renderer that stands there sees the same calls. The driver's part of the time stays what it was.
- What is rare goes to the game's own function, kept beside: a constant that isn't looked up yet, a
  light's or an effect's texture, a texture that isn't GL's yet.
- The references to a stage and to a mesh's streams are counted by atomic steps, as in the game.
- `RS_NATIVE_DRAWING=check` compares the stages' textures and states alone, which can be found twice. The rest would
  draw twice, and is native there.

*The small blocks of memory* (`alloc_glue.c`), eight functions: the engine's allocator for blocks of 8 to 512 bytes,
and its small string added to and let go. Every string, JSON value and list node of the game is such a block. The
native ones work on the game's own lists, with its own lock, so a block made by either is freed by the other. A larger
block, an empty list to fill and a full one to hand back are the game's own functions'.

*Around the note highway* (`highway_glue.c`), nine functions: the six planes of the picture, what a highway has to
draw, what is out of the picture, the order from far to near, the beams of light, a line, and the look-ups by key and
by name on the way.

*The particles* (`particles_glue.c`), ten functions: how many particles an emitter gives off in a frame, each one's
colour, size, turn and picture at its age, its four corners in the vertex buffer, and a group of steps handed on. An
animation that ends goes to the game's own function, before anything is written.

*The searches for the scene's things* (`things_glue.c`), 11 functions: a property of an entity by the hash of its name,
read and set, a thing by its number or its id, an entry by its name, who asked for an event, and a box grown to hold a
point. A search ends where the key is. The game's goes on to the end of the branch.

*The note detection's own sums* (`detect_glue.c`), six functions: what the detection makes of a block of the guitar's
sound and its spectra, how strong each half tone is, and its pitch. They decide whether a note counts, so every number
is the game's to the last bit, and is left where the game leaves it.

*The rest of the scene* (`nodes_glue.c`; its switch is `RS_NATIVE_SCENE`), 11 functions: what a node hands on to what
is below it, the objects of a class, an object's extra data by name, the state an object is drawn with, a skin's bones,
a mesh mixed from several shapes, and which of a scene's entries are new. Learn & Play's list has more names: five of
them are functions of the walks above.

*The rest of the drawing* (`passes_glue.c`; its switch is `RS_NATIVE_DRAWING`), six functions: a mesh's place given to
the renderer, a pass's states, textures and constants, and a mesh drawn on its own.

**A file looked for in all archives** (not released; the `archive` override module, the Mac game's). The game asks every
archive in turn for each file it opens, and there is one for each song. While songs are mounted it opens several files
for each, so this work grows with the square of their number. Three functions of it are native now:

- For each question, an archive copied the path, folded its case, took its MD5 from a table under a lock, and looked for
  the MD5 in its table of contents. All archives are asked for the same path. So the MD5 is made once, by the game's own
  functions, and an archive only looks into its table.
- Before it asked the first archive, the game copied the set of all of them and sorted the copy by priority. Now the set
  is read in place, under the same lock, and the highest priority is asked first.
- The answer is the game's. Where two archives of one priority have the file, the game takes the last of its sorted
  list. Then the game's own sort is run.
- `RS_NATIVE_ARCHIVES=0` runs the game's own functions. On arm64, where those aren't in the program, it makes the MD5
  for each archive and sorts each list, as they do.
- Learn & Play's look-ups gain the same way, in that game's own two functions ([its design](../windows/DESIGN.md#libraries)).

The game's C++ library is the system's GNU libstdc++: 91 of the 93 imports of `libstdc++.6.dylib` are `same` rows. The
Mac app takes Apple's copy of it in the same way. Two shims aren't used here: `shims/libstdcxx`, the Mac's link stub,
and `shims/libstdcxx/gnu`, the GNU names libc++ lacks, which the iPhone and iPad app links. Here the system's GNU
libstdc++ is that library. The differential harness (`shims/game/harness`) is the Mac's
([TESTING.md](../mac/TESTING.md)).

## Audio

The game's Wwise engine and its guitar input talk to CoreAudio. Here `linux/darwin/dw_audio.c` is CoreAudio's device
model and the audio graph, over a sound system. The parts of the Mac's `audio` override module that aren't the Mac's
alone are compiled as they are.

- **Output.** One output device, stereo at 48,000 Hz. The game's graph is kept as it made it. Its callbacks are called
  on the backend's thread for each buffer, and their sound is summed and played. The buffer is the game's, 256 frames
  (`RS_AUDIO_FRAMES`, 32 to 4096, at most half the game's ring: 128 at `LatencyBuffer=1`). Without a backend
  (`RS_AUDIO=silent`, or a build without ALSA), a silent clock calls the graph and drops the sound.
- **The sound system** (`linux/src/audio_select.c`). `RS_AUDIO_BACKEND` chooses it: `pipewire`, `jack`, `pulse`,
  `alsa` or `auto`. Else it is the first that answers of PipeWire, JACK and PulseAudio, else ALSA itself.
  - Each server's backend is a module beside the program (`libRSAudioPipeWire.so`, `libRSAudioJack.so`,
    `libRSAudioPulse.so`), linked to that server's library alone. So a system without the library still starts the
    game.
  - On PipeWire, the output stream asks for the game's buffer as its latency, and each input is a capture stream of
    its own.
  - JACK's client runs at 48,000 Hz, or is passed over. It reads the sound cards JACK hasn't got through ALSA, beside
    it.
  - PulseAudio has a playback stream, and a record stream per input. RS Re-ARMed asks the server to request 128 frames
    at a time from the playback stream, or the game's buffer where that is smaller. Its latency is four of those, or two
    of the game's buffers where that is more, so that the server asks evenly. PulseAudio can still ask for several of
    the game's buffers at once. So with PulseAudio, the engine renders, and the inputs are handed over, only when the
    output asks (below).
- **Exclusive mode** (`RS_AUDIO_EXCLUSIVE=1`, or `ExclusiveMode=1` in `Rocksmith.ini`; `linux/src/audio_exclusive.c`).
  The game's sound cards are opened through ALSA for it alone, over whichever server answered. They are taken from the
  desktop by D-Bus device reservation, and given back when the game ends.
  - The output card is `RS_AUDIO_EXCLUSIVE_OUTPUT`: a card, and one of its outputs after a comma. Else it is the
    interface the game has as an input, else the first card that isn't a display's.
  - Its device is 0 unless named. Some cards have no device 0: a graphics card's sound, with an output per HDMI or
    DisplayPort connector. Such a card plays on the output its jack control says a monitor is connected to
    (`HDMI/DP,pcm=N Jack`).
  - The installer lists the outputs from `/proc/asound`, with each monitor's name from its ELD
    (`rs_settings.alsa_outputs`).
- **Real-time threads** (`linux/src/audio_common.c`, `audio_glue.c`). These threads ask for round-robin scheduling: the
  Wwise engine's thread (`ak_lengine_thread`, as it starts; `RS_AUDIO_RT=0` leaves it ordinary), the ALSA backend's
  threads, and PulseAudio's stream thread. They get it from the scheduler where the user may ask for it, else from the
  desktop's portal, else from RTKit, as PipeWire does.

  RTKit asks for a limit on how long a real-time thread runs without a pause: 200 ms (`RLIMIT_RTTIME`). Past it, the
  kernel ends the whole program with SIGKILL, and nothing in the log. So its soft half, 150 ms, is a warning (SIGXCPU).
  On it:
  - each thread made real-time, and the one that ran on, becomes an ordinary thread at once
  - the log names that thread (`rs-wwise`, `rs-alsa-output`, `rs-alsa-input`)
  - five seconds later, they are real-time again
  - after five warnings in a run, they stay ordinary

  A new profile's first sign-in keeps the Wwise thread busy that long on a slower PC.
- **Input buffers.** The Mac's `audio_in.c` and `audio_ring.c`, compiled as they are:
  - Stale guitar audio is dropped (`RS_AUDIO_INPUT_TRIM`), with a fade after a trim.
  - The lean queue (`RS_AUDIO_INPUT_LEAN=1`, off by default) keeps no spare slot. It takes the slot back after eight
    reads that wait for nothing. It gives it up again once half a minute has passed with it full at every block's
    read. A miss in the ten seconds after takes it back, and doubles the wait.
  - The input may come in pieces larger than a slot, as PipeWire's do at a quantum above 128 frames
    (`rs_audio_input_burst_frames`). Then the queue has room for the rest of such a piece, beside the spare slot. The
    lean queue keeps none for PipeWire's pieces of two slots (`rs_audio_input_burst_in_step`).
  - Where the input is handed over as the output asks (below, `rs_audio_input_handed`), the queue keeps what a block
    reads and no more, and the lean queue has nothing to do.

  Two overrides put them in the game: `input_queue_read` and `ak_sink_ring_init`.
- **The hand-over** (`linux/darwin/dw_audio.c`). Some backends' inputs come apart from their output, on a thread or a
  clock of their own. PulseAudio's do, as its server times the input's pieces and the output's requests apart. ALSA's
  and exclusive mode's do, with a thread for each card. For these, the layer keeps what an input captures, as the game
  is to hear it, in a ring of its own (0.68 s). It hands it to the game on the output's thread, before the engine
  renders: a buffer of the input's for each buffer's worth the output asks for.

  The engine then finds in the queue what a block reads each time. Before, through PulseAudio on a Linux Mint PC, it
  had found a slot missing or one over, by turns. It trimmed and ran empty from a few times to thousands of times in
  two minutes, depending on the start.
  - The hand-over starts from two buffers kept, fading in.
  - A buffer short is made of the last one, played back and forth. A second in a row fades to silence, and starts
    again.
  - Buffers that go unneeded through two windows of two seconds (the input's clock faster than the output's) are given
    up with a crossfade. A buffer short soon after doubles that wait.
  - More than twelve kept skips to the newest two.

  The game's I/O function, and a mod's hook on `si_io`, are then called on the output's thread. PipeWire's graph and
  JACK's cycle run the input and the output together. Their inputs are handed over as captured. So is the cable that
  JACK's backend reads through ALSA beside it, for now ([PLAN.md](PLAN.md#next-work)).
- **The engine's thread** (`ak_lengine_thread`). This is the module's third function, Linux's own, in
  `linux/src/audio_glue.c`. The Mac's runs it in the output device's workgroup. As the game has it, it renders what the
  output's ring has room for, and waits for the output to take some.

  With `RS_AUDIO_ONE_CALLBACK=1`, the output's own callback asks the thread for the render instead, whatever the
  backend. It asks just before the game's sink reads the ring (`dw_audio_before_render`, `linux/darwin/dw_audio.c`). A
  block is made when it is needed, with the input that has come by then, not a period ahead. The switch is off by
  default. It is on with the installer's Steady latency for USB audio, and with PulseAudio, whose backend sets
  `render_when_asked`, as its server can ask for more of the game's buffers at once than the ring holds.

  The callback waits for the render three quarters of its period at most, and doesn't ask while a render is still going.
  With no callback for 100 ms, as with the game's silent output, the thread goes by the engine's own signals. So a slow
  render (31 ms at a song's start on a Steam Deck) costs the output a period or a few of the game's sound. It doesn't
  cost the sound server's cycle, with every other stream and the input in it. The ask and the answer go through two
  counters, and a futex each way. The render stays on the one thread, as Wwise's ring has one writer. This is the Mac's
  code too (`overrides/src/audio_ask.c`; [Mac design](../mac/DESIGN.md)). `audio_glue.c` has the part that is Linux's:
  when it is on by default, and where the output's callback comes from. With `RS_AUDIO_LOG=1`, the log has each five
  seconds' renders and their time, and how many the output went on without
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)).
- **Smaller blocks of the sound engine** (`RS_WWISE_BLOCK=128`, 64 or 32; a trial, off by default). Wwise
  renders 256 frames at a time, 5.3 ms, whatever the output's buffer is. The size is a constant all through its code.
  The edit groups `wwise_block_128`, `_64` and `_32` (`tools/targets/mac-x64/edits.map`) make it that size wherever
  it stands: the ring, the voices, the modulators and envelopes, the look-ahead, the effects. Below 128 the guitar's
  input gets that size too, where the game asks for 128. `RS_AUDIO_ONE_CALLBACK` is on with it by default. The
  output's buffer is the block's size too, unless `RS_AUDIO_FRAMES` says another: a block smaller than the buffer saves
  nothing, as several are then rendered at once, and the guitar's queue could run over
  ([Mac design](../mac/DESIGN.md#the-sound-engines-block-and-its-render-when-it-is-needed)). So there is no block below
  32, the least the output takes. With the output at 64 frames in a made-up PipeWire (`latency_test.py`),
  input to output is 13.0 ms with the game's block, 10.3 with 128 and 7.7 with 64; with 32 for both, 5.7 to 6.3.

  The cabinets need more than an edit. Their responses are stored as spectra of 256 frames, and the convolution plugin
  refuses another block, so the guitar would play without its cabinet. `overrides/src/audio_conv.c` does the same
  convolution for a smaller block, with no delay of its own, for 256 / N times the work. The translated Mac
  game (Linux on arm64, macOS) has the edits for all three sizes, each with its switch. Learn & Play has its own way to
  smaller blocks (below).
- **The list of inputs, the channel and the gain.** `shims/coreaudio/rs_audio_input.c`, the Mac app's policy, is
  compiled as it is.
  - The Real Tone Cable comes first. Then each channel of an interface (a device that plays and records), as an input
    of its own. Then the rest, ten at most.
  - `guitar-input.ini` in the home folder, or `RS_AUDIO_INPUT_CHANNEL`, picks one channel.
  - `RS_AUDIO_INPUT=0` lists the devices as they are.

  The layer hands the game's input the entry's one channel, with the gain applied, kept within -1 and 1. So the game's
  I/O function (the hook point `si_io`) and a mod's hook on it get that buffer, as on the Mac
  ([Mac design](../mac/DESIGN.md#audio)).

  The device list of Microphone and Direct Connect has no Real Tone Cable, by the Mac's built-in fix on the hook point
  `input_list`. In Learn & Play too (not released).
- **An input's level.**
  - The cable's level is its ALSA capture control. The game's level is the control's place in its range
    (`linux/src/audio_alsa.c`).
  - When the cable is plugged back in, it has the level its sound server keeps for the card. In exclusive mode the
    server never saw the game's level, and the game sets none when it opens the cable again. So the program sets the
    game's last level again at each start of the cable's capture.
  - Any other input's level is a gain of the layer's. 0.375, where the game starts a device, is unity, and 1 is
    +24 dB. A level saved before counts once calibration has run (`input-level-calibrated` in the home folder).
  - `RS_AUDIO_INPUT_LEVEL=0` applies none.
- **Devices that come and go.**
  - The backend counts its changes. A watcher looks a few times a second, and calls the game's listeners when the list
    differs from the one it last told. It runs one listing at a time.
  - An input gone has its capture stopped there. The game's calls on it are answered as Core Audio answers for a device
    that isn't there (`'!dev'`). That is the one failure the game's close of an input counts as done.
  - Each input's UID is one string while it is listed or the game has it open, as the game's device scan tells devices
    apart by the string's pointer (`RS_AUDIO_STABLE_UIDS`). The Mac keeps one string for each UID for the whole run.
    Here, one plugged back in after the game closed it gets a new string, so a device that failed to open is tried
    again.
  - The watcher keeps the inputs the game has started running, as a Mac's devices run on their own. One plugged back in
    before the game looked at its list again (once a second at most) has its capture started again. So does one whose
    capture ended on its own (the backend's `capture_ended`).
  - The game's start of an input never fails while it is listed. A failed start would leave the game's input half
    open for the rest of the run.
  - A capture that can't be started, or that ends within 2 s of its start (a stream refused once connected), is tried
    again after 2 s. Then the wait doubles each time, up to 30 s. The other entries of its device are tried with it. One
    plugged back in is tried at once.
  - The game is told of each change once more, 1.5 s on. It clears its mark of a change only once it has looked at its
    list, so a change told while it looks would be lost.
  - In exclusive mode, a card's device whose input stops on its own leaves the list until its reader has stopped, and
    the card goes back to the server. One that stops within 2 s of its opening is opened again after 2 s, then less
    often. An input is read from its own device of its card (a laptop's two microphones are two devices), with one
    reader for all the entries of that device. An input of a card the game holds never goes through the server, which
    has none of it.
  - Some interfaces' default profile splits their channels into one input each. In exclusive mode, inputs the server
    makes of a part of one device's channels in this way aren't told apart yet ([PLAN.md](PLAN.md)).
  - PipeWire's capture streams ask not to be linked to another device when theirs isn't there (`node.dont-fallback`).
    WirePlumber 0.5 otherwise links them.
- **Inputs of one name** are listed as on the Mac. The first by its uid keeps the name, and a later one is "NAME 2",
  never a cable (`input_numbers` in `dw_audio.c`; the rule, `rs_audio_name_number`, is the shared one). They are common
  here, as an input has its card's name: a laptop's two microphones, and the inputs that a splitting profile makes of
  one interface.
- **Not here**: the Mac's test input (`RS_AUDIO_FAKE_INPUT`) and its test cables (`RS_AUDIO_FAKE_CABLES`).

`RS_AUDIO_LOG=1` logs the setup, and every question the game asks, once. Measured on the Bazzite PC at audio engine
setting 1, with PipeWire at 128 frames ([LOG.md](LOG.md), 2026-11-28):

- 15.6 ms from the game's input to its output, between made-up devices
- 22.7 ms from an interface's input to its output through the game, on the interface's Pro Audio profile, with the
  lean queue

The rest is in [PERFORMANCE.md](PERFORMANCE.md).

**Learn & Play's sound** (new in 1.24.0). Its audio layer (`win-x86/shims/audio`: WASAPI's and winmm's faces on a shared
core) is the Mac's, as it is. Its host is on this edition's sound, in place of the Mac's Core Audio units
(`linux/lp/lp_audio.c`, behind the seam `wa_host.h`). The Darwin layer's Core Audio is the hardware: its entries are the
game's inputs, and its output the one render endpoint, with whichever backend the edition chose behind them. So the
backends, switches, levels, the hand-over and the watch of devices are the Mac game's on Linux.

- **Output**: one graph for the process. Each render stream is a bus of it, rendered on the output's thread at 48 kHz,
  at most half the stream's ring a call. Another rate is refused, as nothing converts it. The output may ask for more
  than the ring has (PulseAudio's three buffers at once, a forced quantum). Each piece is then waited for, three
  quarters of the request's time at most (`RS_AUDIO_ONE_CALLBACK`; Automatic: on with PulseAudio, and with ALSA and its
  exclusive mode, not released).
  - A sound card can say too late that it has played a period, and then takes two at once. An Intel HD Audio chip did so
    once or twice a second with periods of 128 frames. The game had one piece ready then, and a gap of 2.7 ms went out.
    The output's own thread asks a period before the card needs the piece, so the wait costs nothing.
- **The sound thread in shared mode** (`ExclusiveMode=0`; not released). The game fills a shared stream from a thread
  that sleeps a millisecond and looks for room. Its sleeps end in step with the output here
  ([Learn & Play's design](../windows/DESIGN.md#audio)). It looks once a piece, every 2.7 ms. `RS_AUDIO_WAKE=0` is the
  original.
- **The notes against the music** (`lp_audio_notes_early`; not released). The highway goes by the piece the engine is
  mixing ([Mac design](../mac/DESIGN.md#the-notes-against-the-music)). In Learn & Play a piece leaves sooner after that
  than in the Mac game, so its notes come later against the music. At the settings the games come with, 640 frames are
  before a piece here as it is mixed, and 1,024 there (13.3 and 21.3 ms). The original on Windows has a difference of
  the kind too, from the same buffers.
  - Once a frame, the difference is worked out from the stream's own numbers: how far ahead of the output the game
    writes (`wa_render_ahead`, measured at each write), the pieces its engine keeps ready, what the sound system asks
    for at a time, and what it keeps queued itself as far as that goes with the game's buffer (`buffer_delay`). That is
    a cycle on PipeWire, two or three buffers through ALSA, and nothing on PulseAudio and JACK. A guitar's input on the
    output's clock sets PipeWire's cycle for both games alike.
  - The other side is the Mac game's on the same sound system and settings: a ring of the same setting's pieces of 256,
    and the output's buffer it asks for.
  - The notes and the lyrics are drawn as much sooner (`note_timing.c`). When a note counts as hit stays as it is.
    `RS_MODS_NOTE_SYNC=0` is the original, and `RS_MODS_LOG=1` logs the difference.
- **Mixing at the last moment** (`RS_AUDIO_ONE_CALLBACK=1`; a trial, off, not released). It is what the switch does in
  the Mac game, for this game's own way of making sound. Here the guitar waits behind sound that is already finished.
  - The game's own sink has 16 places. Its engine's thread keeps as many of them filled as the game's `LatencyBuffer`.
    PortAudio's callback takes the next one, copies it into the stream's buffer and wakes the engine, which mixes one
    more. The stream's buffer has a piece or two as well. So a piece is played three or four pieces after it was mixed,
    with a guitar that old in it.
  - On: the output's thread asks for each piece as it needs it (`wa_ask_piece` in `win-x86/shims/audio/wa_ask.c`, which
    the Mac's host calls too), and a chain of threads makes it. The stream's event wakes the callback, the callback finds
    its place empty and wakes the engine, and the engine reads the guitar's newest sound and mixes one piece. The output
    waits three quarters of the request's time at most. A piece that comes later than that is played at the next request,
    and a gap goes out in its place.
  - The game's side is four of its functions with a native one in front (`win-x86/shims/win32_lastmoment.c`; `wrap` in
    `tools/targets/names/overrides/win32.list`): the sink's callback, its count of pieces to mix, the engine's render of
    a piece, and the guitar's read. The game's own code does the work in each of them, so the sound is the game's.
  - With no callback for 100 ms, or while the engine sleeps, the game's own rule holds again. After one wait in vain the
    output waits no more until a piece has come.
  - The guitar's sound of the same moment is given to the game first. Where the backend hands inputs over on the
    output's thread, the request waits half a millisecond at most for the game to take it (`inputs_taken`).
  - `RS_AUDIO_INPUT_LEAN=1` is the guitar's half of it, as in the Mac game. The game keeps the guitar's sound in a
    buffer that it trims only above 14 pieces. So what a slow moment left there was heard late for the rest of the run.
    On, one piece is kept, and what more waited at every read of the last 85 ms is dropped, with a crossfade over 5 ms
    at most. After a read that finds too little, a piece more is kept, until it has gone unneeded for 22 seconds, and
    twice as long each time.
  - A computer can be too busy for it. After three late pieces in ten seconds the output asks for the next piece as soon
    as it has played one, so that one is ready and has a whole period to come: 2.7 ms more delay at 128 frames. That
    lasts half a minute, and twice as long each time soon after.
  - `RS_AUDIO_LOG=1` says how long the pieces took, how many were late, and what was given up of the guitar's buffer.
  - It works on every backend. With `RS_AUDIO_ONE_CALLBACK` not set, the output waits for sound as above on PulseAudio
    and ALSA, and nothing is mixed later than the game does it. `RS_AUDIO_LAST_MOMENT=1`, from the trial's first builds,
    is this switch and the lean one together.
- **Smaller blocks of the sound engine** (`RS_WWISE_BLOCK=64` or 32; a trial, off, not released). This game's Wwise
  renders 128 frames at a time, half of the Mac game's 256, so 128 is the original here.
  - This version of the engine has the size in a variable, which the game sets just before it starts the engine (128, or
    256 with `Win32UltraLowLatencyMode=0`), and nearly everything goes by it: the voices, the effects, the sink and
    PortAudio's stream. A native function in front of the engine's start (`win-x86/shims/win32_block.c`) writes the
    smaller one there.
  - A fade's length is divided by the whole milliseconds of a block, in five places. 128 frames have two, 64 have one, and
    32 have none, which stopped the game. So with 32 the engine keeps the two of 128, and five edits (`wwise_block_32` in
    `tools/targets/win-x86/edits.map`) count four blocks for each. A fade then lasts as long as at 128.
  - The game closes its sound output while its window hasn't the keyboard, and a silent output stands in until it is
    back. That one takes blocks by the clock, divided by the same whole milliseconds, so at 32 the game crashed as soon
    as another window was chosen. A native function in front of it (`ak_idle_needed`) counts it as the fades are. The Mac
    game keeps its output open then, and its silent one sleeps for a block's time instead.
  - The cabinets refuse any block but 128 and 256, as in the Mac game. Their plug-in is told the block it was made for,
    and its convolution of a piece is a native one, with the Mac game's own mathematics (`shims/coreaudio/rs_audio_block.h`
    has it for both) and the game's own FFT and its multiplication of spectra. The memory for the pieces of its response's
    past comes from the engine, as before. `RS_MODS_LOG=1` says how many pieces a cabinet has, and the log names a cabinet
    that is left out.
  - The guitar's input has its stream opened with 128 frames of its own, from a second variable. A native function in
    front of its opening writes the smaller block there too, or the input would be handed over two or four blocks at a
    time, and most of it be heard later than it need be.
  - A sound system can still give the input in larger pieces than such a block. The game drops all of its input buffer
    once more than 14 blocks wait, which at 32 frames is less than one piece of some inputs. So its limit is kept in
    frames.
  - The note detection reads the same 128 frames as before, from a buffer of its own.
  - `RS_AUDIO_ONE_CALLBACK` is on with it by default, and the output's buffer is the block's size unless
    `RS_AUDIO_FRAMES` says another, both as in the Mac game.
- **Inputs**: each capture stream hangs off its entry's I/O procedure. The entry's channel, the settings' gain and the
  level are already in what the layer hands over, so the core applies none of them again. Capture keeps room for a
  backend's large pieces, and its trim of stale input leaves a whole piece and a period. On a backend that hands inputs
  over, the graph runs while a capture does, with no render stream.
- **Levels**: an input's level is the Darwin layer's (`volm`): the cable's own control, or the shared level rule as its
  gain. The mute stays the layer's.
- **Not here**:
  - the Mac's test input
  - WASAPI's notice of a new default output. The backends follow the desktop's default themselves.

### Your own plug-in

Not yet. rearmed-mods' ToneHost add-on hosts its Audio Unit in a Mac program of its own, which has no Linux build. The
game's side would be as on the Mac: the hook point `ak_set_rtpc_name` is written here, like every hook point.

## Video (Bink)

The games play their videos with Bink 2: the lessons' videos, the calibration's, the credits, and the menus' help. The
intro's logos aren't Bink.

**Both games' videos are native** (not released), on x86-64 and arm64. `libRSBink.so` plays them. It is the Mac
edition's Bink library ([Mac design](../mac/DESIGN.md#video-bink)) built for Linux: FFmpeg's Bink 2 decoder with two
patches.

- **The Mac game's** 16 imports of its Bink library are bound to it. On arm64 the library calls the game's own file
  reader through the recompiler's runtime (`bink_set_io` in `src/translated.c`).
- **Learn & Play's** 14 imports of `bink2w32.dll` reach it through `win32_bink.c`
  ([Windows design](../windows/DESIGN.md#video-bink)).
- **The pictures are each game's own**, bit for bit: every frame of the 394 videos of each game is the one its RAD
  library makes. The sound has as many samples in each frame, and one in 2,700 is one off (of 32,768).
- **The two RAD libraries differ** where a vector points outside the picture. The Mac's moves it inside, and the DLL
  repeats the picture's edge. The library does as the Mac's, or as the DLL's when Learn & Play asks for it
  (`RSBinkAsDll`).
- **It is a library of its own** because FFmpeg is LGPL: a player can replace it
  ([THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md)). The AppImage carries it. The setup puts it beside a program
  built on the PC: in `learn-play/image`, and on arm64 in `image`.

**The Mac game's own library**, RAD's `libBink2Macx64.dylib`, plays its videos in 1.24.0. It still does with
`RS_NATIVE_BINK=0`, a developer's switch to compare the two. The setup copies the file beside the image
(`<home>/image/`). The loader loads it before the image's binds ([Runtime](#runtime)), and its exported functions answer
the 16 imports. On arm64 it has to be translated: `RS_BUILD_BINK=1`, set for the setup
([ARM64.md](ARM64.md#video-bink)).

What RAD's library asks of macOS is the image's own imports, but for ten (`linux/bink-imports.tsv`):

- `lseek`: the runtime's, as the files' reads are
- `pthread_cond_timedwait_relative_np` and `thread_policy_set`: the Darwin layer's
- AudioQueue's seven, RAD's own sound output, which have no answer. The game takes the videos' sound itself
  (`BinkSetSoundTrack`, `BinkOpenTrack`, `BinkGetTrackData`) into its own mixer. It reads the files through its own
  I/O (`BinkSetIO`).

The report at the start then has a line of its own for them:
`the Bink library's imports: 49 (48 called), 39 of them the image's too`. With neither library the game's calls answer
0. The game then runs as far as its first video, a lesson's say. There its alert says that it "cannot run without a
video texture", and it ends.

`rs-rearmed --video FILE` (`src/video.c`) decodes one video through either library, on either CPU, and prints a hash of
each frame. `linux/video_test.py` compares them ([TESTING.md](TESTING.md#the-games-videos)).

## Steam

`shims/steam`, the Mac app's sources, is built as `libsteam_api.so` beside the program, with `linux/compat` for its
macOS calls. It runs in stub mode, which `main.c` sets unless the environment says otherwise. As on the Mac
([Mac design](../mac/DESIGN.md#steam)), that means:

- no Steam client
- Steam Cloud as a local folder (`<home>/steam/<account>/221680/remote`, `RS_STEAM_DATA_DIR`), seeded once from Steam's
  saves without `crd`
- the identity from `loginusers.vdf`
- the DLC as owned

A `__linux__` branch in `shim.cpp` says where Steam for Linux keeps its files. It is `RS_STEAM_DIR`, which each start
sets to the folder of the Steam it chose ([Which Steam](#installer-and-build)). Else it is the first of these that has
a `steamapps` folder:

- `~/.steam/root`
- `~/.steam/steam`
- `~/.local/share/Steam`
- the Flatpak's `~/.var/app/com.valvesoftware.Steam/.local/share/Steam`
- the snap's `~/snap/steam/common/.local/share/Steam`

The game's folder is found from `_NSGetExecutablePath` ([Platform](#platform)).

`gamefiles.py` writes the copy's `steam.env`, as on the Mac. On the Mac, the DLC the account owns come from its
ownership ticket. Steam for Linux keeps no ticket, so they come from Steam's caches, by the Mac's code: the apps of the
licenses in `packageinfo.vdf` that `appinfo.vdf` gives the game as their parent. On a newer Steam, that is the files of
`appcache/appinfo/` (`cached_dlc` in `gamefiles.py`; [the Mac's DLC step](../mac/DESIGN.md#installer-and-build)).

## Online services

The game never reaches the network. Five layers see to it:

- the offline Steam layer ([Steam](#steam))
- the online stub
- the Darwin layer's refused network imports
- the network guard
- the guard's system-call filter

**The online stub.** This is the Mac app's `online` override module, compiled as it is
(`tools/ws7/recomp/overrides/src/online_glue.c`, its generated `online.c`, `shims/game/src/online_stub.cpp`). It is
written as jumps at the entries of its nine functions. No login is started, and Enter on the title screen goes to the
profiles. Requests get the answers the game gives when Ubisoft's servers are unreachable. `crd` is never read.

**The refused imports.** The game's fifteen network imports (`socket`, `connect`, `send`, `gethostbyname`, `getifaddrs`
and the rest) are the Darwin layer's (`dw_net.c`). No socket is made, as on a machine with no network. Nothing in that
file calls the host's socket functions.

**The network guard** (`tools/ws8/netguard/netguard_linux.c`) is linked into the program. Its rules are the Mac's, from
the header both builds share (`netguard_rules.h`):

- Every connection and datagram that isn't local is refused: `connect`, `sendto`, `sendmsg` and `sendmmsg` answer -1
  with `ENETUNREACH`.
  - Local is `AF_UNIX` and loopback, and on Linux also netlink.
  - A send with no address, on a socket whose `connect` was checked, passes.
  - On Linux, `connect` to `AF_UNSPEC`, a disconnect, passes. A send to `AF_UNSPEC` is judged as each address the kernel
    reads it as: IPv4, and from 24 bytes IPv6.
- Every name lookup is refused but `localhost`'s and a literal loopback address. `gethostbyname`, `gethostbyname2` and
  their `_r` forms answer no host. `getaddrinfo` answers `EAI_NONAME`.
- The reverse lookups for an address that isn't this machine's are refused: `gethostbyaddr` and its `_r` form, and
  `getnameinfo`, which answers with the number.
- `system` and `popen` of a command that opens a web page are refused: a URL, a `www.` address, `open`, and on Linux
  `xdg-open` and `kde-open`.

The program exports its functions (`-rdynamic`). So every library loaded into the process, a mod above all, finds the
guard's forms first, and each calls the C library's own after the check. It replaces two things of the Mac's:
`libnetguard.dylib`, inserted at launch, and the Mac app's restart to insert it (`netguard_start` in `rc_main.c`). The
guard is in the process from the start, on every start.

`main.c` starts the guard's log at `<home>/logs/netguard.log` (`RS_NETGUARD_LOG` names another), and says so in the
game's log. Each refusal is a line with the call and its caller. `RS_NETGUARD_BT=1` adds each refused call's
backtrace.

As on the Mac, these forms don't cover a raw system call, the resolver's own library, or a program the game or a mod
starts. The filter below does. Its test (`linux/test/netguard_host.c`) loads the Mac's own self-test as a mod is
loaded, and finds 16 refusals in the log. On iPhone and iPad, the Mac edition's guard is narrower, with its decisions
bound to the game image's imports, and no mods ([the Mac's](../mac/DESIGN.md#online-services)).

**The system-call filter** (`rs_netguard_filter`, in `netguard_linux.c`) has no counterpart on the Mac. It is a seccomp
filter that `main.c` sets before the image is loaded, and so before any library or mod of the game's. It is set on
every thread there is (`SECCOMP_FILTER_FLAG_TSYNC`), and every thread and every program started from then on keeps it.

- It lets `socket()` make only the families that stay on this machine (`netguard_rules.h`):
  - `AF_UNIX`, which PipeWire, PulseAudio, JACK, D-Bus, X11, Wayland, Discord and Steam's overlay use
  - netlink, which the C library's interface list and udev use

  Any other family is refused when the socket is made, with `EACCES`: IP (loopback included), packet, vsock and the
  rest.
- `io_uring_setup` answers `ENOSYS`, as on a kernel without it, since a ring can make a socket of its own.
- A call of another ABI (i386's `int 0x80`, x32's numbers) is refused whole.
- Nothing is ever killed.

So a socket is never an IP one, whether it is made by a raw system call, by the C library's own code, or by a program a
mod starts (`curl`, a script, a helper). A child has the C library's own functions, and no guard. `socket()` through
the C library is refused first by the guard's form of it, so that a mod's or a library's call is a `B socket` line in
the log. The kernel's refusals aren't logged.

The filter needs `no_new_privs`, which every program started from the game keeps. So a setuid program, or one with file
capabilities, runs with the user's own rights. Nothing that the game, its backends or rearmed-mods start needs them.
`rs_install.py`'s helpers restore PipeWire's minimum and Wi-Fi power saving with `busctl --user`. They are started
before the game's program, and aren't under the filter.

It doesn't cover:

- a socket another program makes and hands over
- a program outside the filter that the game, a mod, or what they start asks over a local socket to go online for
  them. That includes a name lookup through systemd-resolved's or nscd's socket: where the system looks names up that
  way, as Fedora's do, it reaches DNS. It also includes D-Bus, `systemd-run --user`, and a running browser handed a
  link.

It keeps the game's process, and what it starts, from making a network connection of their own. It is no sandbox.

What it refuses that the guard's rules allow is a loopback IP connection. So a sound server or a display reached over
TCP doesn't work in the game (`PULSE_SERVER=tcp:…`, or `DISPLAY=localhost:10.0` from `ssh -X`). Their local sockets
do.

Its test is in the same program: each family refused, through the C library and by a raw call; io_uring; unix and
netlink sockets and a socket pair made; `localhost` looked up; and a program started from the filtered one refused too.

**No filter, no mods.** A mod is native code. The guard's forms in the C library see neither its raw system calls nor
the programs it starts. So where the filter can't be set, the game runs, behind the refused imports and the guard's
forms, but loads no mod. That is the case on a kernel without seccomp filters, in a sandbox that allows none, or on a
processor the filter isn't written for. The program's `network guard: the system-call filter could not be set …` line
says so. With mods to load, `[rc] mods not loaded: the network guard's system-call filter could not be set` follows
(`rsl_load_mods` in `patch.c`). It is Learn & Play's rule, which loads mods only with its guard in the process
([Windows design](../windows/DESIGN.md#online-services)). The installed Mac app doesn't run without its guard at all.
No switch loads the mods anyway.

**What the start passes.** The start gives the game four keys of `game/.rearmed/steam.env`, and no others:
`RS_STEAM_DLC`, `RS_STEAM_OWNED`, `RS_STEAM_LANGUAGE` and `RS_STEAM_ID`. The Mac launcher's `steam_facts` does the same
(`launch.sh`; here `steam_facts` in `rs_install.py`). So the file never chooses the Steam layer's mode, folder or
library, or the guard's mode, and never keeps the stored credentials.

- Each key is passed unless it is set already (`options.env`, the environment).
- The exception is `RS_STEAM_OWNED`: the AppIDs set by hand are added to the file's. The log says how many of the first
  Rocksmith's DLC count, with the line the Mac launcher writes.

The game's `Rocksmith.ini` is the one it saved itself, or the first time, the copy of the install's. At every start,
`[Net] AutoLogin=0` and `[Renderer.MacOS] DisableBrowser=1` are forced, also in a file that lacks the key or its
section. `[Audio] LatencyBuffer` comes from `RS_LATENCY_BUFFER` (1 to 16) when it is set.

## Input

The shell hands key, pointer and focus events to the engine through the Mac shell's C half (`rsp_post_input`,
`rsp_set_focus`). That reaches the game's own input function and `SetAppFocus`, as on the Mac (the hook points
`input_sink` and `set_app_focus`).

- **Keys.** SDL's scancodes, the key's place, become macOS virtual key codes, which the game's key table is indexed by.
  Each comes with the character Cocoa would report:
  - what was typed
  - Cocoa's own code points for the arrows, Home, End, Page Up, Page Down, Delete and the function keys
  - the control characters Cocoa gives Return, keypad Enter, Backspace, Tab and Escape

  The Super key counts as Command. Insert is the Mac's Help key, and Num Lock the keypad's Clear, as a Mac has a PC
  keyboard's. F13 to F20 are the Mac's: keys a mod can be bound to, which rearmed-mods' settings app offers. The keys
  the game's own table lacks come from the built-in fixes, as on the Mac
  ([INSTALL.md](details/INSTALL.md#keys)).

  A modifier key (Control, Shift, Alt as Option, Super as Command, Caps Lock) is a change of the modifiers, as the
  Mac's `flagsChanged:`. The shell passes it on only while Control is down, as a key-down of the key's code with no
  character (`rsp_flags_changed_forwards`). So Control's own press reaches the game (Path/Input at the main menu). Its
  release, and the other modifiers alone, don't. A held modifier doesn't repeat.
- **The pointer.** Its position from the bottom left, times the window's pixel density, in the engine's coordinates
  (`rsp_mouse_engine_coord`). The left and right buttons. The wheel (`rsp_scroll_event`).
- **Focus**, gained and lost.
- **Keys from a script.** `--keys 600:return,900:down` types each key at its frame: down, then up four frames later.
  The keys are `return`, `enter`, `escape`, the arrows, `space`, `tab`, `backspace`, `delete`, `ctrl` (Control, held
  while it is down), `a` to `z` and `1` to `9`.

**Quitting.** Closing the window, or the desktop's quit, asks the engine to quit (`rsp_request_quit`), as EXIT GAME
does. The frames go on while the services shut down. When the engine says it is done, the loop ends and the program
exits. The game's shutdown (`game_shutdown`, which the Mac's frame thread runs) isn't run on Linux. So its last check,
of the game's JSON tables, is never reached here.

## Built-in fixes and mods

The fixes are the Mac app's, one source. Every file of `tools/ws7/recomp/overrides/mods` is compiled as it is, and
[Mac design](../mac/DESIGN.md#built-in-fixes-and-mods) has what each does. They start from `mods.c`'s constructor
(`rs_mods_start`). The switches are the Mac's ([INSTALL.md](details/INSTALL.md#settings-and-switches)).
`RS_MODS_LOG=1` logs what they apply.

How they get into the game:

- The thirteen functions of `tools/targets/names/overrides/mods.list` are overrides, jumps at their entries. One is
  special: the `.sng` signature check's replacement makes the check itself for every caller but the song loader, by the
  native verifier, as on the Mac. `RS_NATIVE_CRYPTO=0` or `check` runs the game's own through the function's moved first
  instructions (`rs_crypto_dsa_verify` in `patch.c`).
- The rest are hooks on the 224 hook points of `tools/targets/names/hooks.list`, and on the mid points of the Mac's
  `mids.map`, written as [Runtime](#runtime) has it.

What differs from the Mac:

- **The FFT setups.** The fix (`fftsetup.c`) is compiled, but nothing asks it. The game's `vDSP_create_fftsetup` is
  the Darwin layer's, which makes each setup anew, as the original game does.
- **A clean quit while the gear loads.** The two replacements (`num_table_free`, `json_key_table_free`) are written,
  but the shutdown that calls them isn't run ([Input](#input)).
- **Adv Display Settings** has twelve of RS Re-ARMed's options, not the Mac's thirteen (`menu_options_common.c` under
  `#ifdef __linux__`, and `cache_overlay.py`'s `LINUX_MENU_OPTIONS`). They are: frame rate, any window shape, the
  multithreaded GL engine, low latency, sharper upscaling, full resolution, render scale, sharpening, anti-aliasing
  (off by default here), texture filtering, HDR (`rsHdr`, not released), and the performance overlay. Left out are the
  renderer's choice and COLOR. HDR is Linux's own row in COLOR's place, as COLOR's Vivid is one of its levels
  (`LINUX_HDR` in `cache_overlay.py`). The window's format is chosen as it opens, so
  a change waits for the next start. The multithreaded GL engine's row is locked while Vulkan draws, as the Mac's is
  with Metal. Learn & Play's (new in 1.24.0) is the same list in the same words
  (`LP_LINUX_MENU_OPTIONS`). `make -C linux check-lp-menu` (in `check` and `lp-check`) holds both games' native
  rows to the overlay's.
- **The menu overlay** is made at setup and refresh. The start, Learn & Play's too (new in 1.24.0), remakes it:
  - when `cache_overlay.py` or `bank_players.py` has changed (`.rearmed/overlay-tool` records the ones that made it)
  - when a third and a fourth player were switched on or off since (`.rearmed/overlay-players`, which the Mac's launcher
    goes by too)

  A program built on the PC that couldn't be linked for this version keeps the overlay of its own, less players 3 and 4
  when they are switched off.
- **The title logo** is made at setup and refresh by `tools/loadscreen/logo.py`, with Python's standard library and
  `openssl` alone. It puts the tag (`tools/loadscreen/tag.png`) on the logo textures of `static.psarc.rearmed`.
- **A lock on the menus' sound parameters** (`RS_MODS_SOUND_LOCK`, not released) is the Mac's hooks, in both games
  ([Mac design](../mac/DESIGN.md#a-lock-on-the-menus-sound-parameters)). On x86-64 each game crashed without it, with
  the list changed all the time, and ran on with it ([TESTING.md](TESTING.md#unattended-runs)).
- **A tone's sound banks, told on the game's thread** (`RS_MODS_TONE_BANKS`, not released) is the Mac's hooks too
  ([Mac design](../mac/DESIGN.md#a-tones-sound-banks-told-on-the-games-thread)). On x86-64 the Mac game, kept to one
  processor, stuck on the way back from Multiplayer without it ([TESTING.md](TESTING.md#unattended-runs)).
- **The archives of a long sitting** (`RS_MODS_LONG_PLAY`, not released) is the Mac's edit, in both games
  ([Mac design](../mac/DESIGN.md#the-archives-of-a-long-sitting)). Without it both games crashed on the 36th visit to
  Multiplayer of one sitting ([TESTING.md](TESTING.md#unattended-runs)).
- **A third and a fourth player** (`players*.c`, `RS_MODS_PLAYERS`; new in 1.24.0; a beta, on by default). This is the
  Mac's code, hook points, mid points and edits ([Mac design](../mac/DESIGN.md#built-in-fixes-and-mods)), over this
  edition's inputs, with the Mac's overlay. Built, checked and played on x86-64 Linux
  ([PLAN.md](details/PLAN.md#next-work)).
  - A start whose copy has no files of theirs (`game/Update/game_split.psarc`) is for two (`prepare` in `rs_install.py`,
    as the Mac's launcher).
  - Where an edit of the group `four_players` can't be written, the group is off again. The game sets two profiles up,
    and the players' code leaves the tone system alone (`rc_edit_is_on`).
  - INPUT lists what this edition's audio layer does, for all four players. Each input is there as Direct Connect, and
    again as a microphone, "Mic: NAME". It passes over one another player has. The longer row needs its overlay made
    again, which the first start of a new AppImage does for both games (`menu_overlay` in `rs_install.py`).
  - Learn & Play (new in 1.24.0) has them too. Every `players*.c` is in `lp-host.o`. Its start (`rs_lp.py`) makes the
    overlay for the number of players set. Its program starts for two where the copy has no files of theirs
    (`lp_main.c`).

**Mods** (`tools/ws7/recomp/runtime/rc_mods.c`, the Mac app's loader).

- Every `.so` in `<home>/mods/` is loaded at startup with `dlopen`, in name order. `RS_MODS_PATH` names another folder
  or one library. `RS_LOAD_MODS=0` loads none.
- Each is logged as `[rc] mod loaded: NAME`. `RS_MODS_OFF=NAME,NAME` leaves those files out.
- One that is too old for this version is left out, by the Mac's rule and list ([Mac design](../mac/DESIGN.md#mods)). The
  start asks before the game's program runs (`told_too_old` in `install/rs_mods.py`), for either game: **Update or
  Remove…** opens the installer's window. From a terminal, or without GTK, it says so and the game starts.
- The guide for authors: [Writing a mod](../MODS.md).
- They load only with the network guard's system-call filter in force
  ([No filter, no mods](#online-services)).
- They load after the hook points are written, and before the image's initializers run. While they load, the game's
  folder is the working folder, which is where a mod looks for its settings. The mid points with a hook are written
  after them.
- The program exports the runtime (`-rdynamic`), and `rc_mod.h` is what a mod includes. `rc_target()`
  returns `mac-x64`.

What a mod has:

- **Hook points, edits and mid points** by name, the Mac target's.
- **Files** (`rc_file_provide`, `rc_file.h`). The Darwin layer's `open`, `close`, `read`, `fstat`, `stat`, `fopen`,
  `opendir`, `readdir` and `closedir` call `rc_file_*`, which ask a mod's provider first. `rc_file.c` uses glibc's
  `fopencookie` where macOS has `funopen`. `RS_FILE_LOG=1` logs each served open.
- **Edits of the game's files** (`rc_asset_edit`, `rc_asset.h`), the Mac's code. The file with every mod's edits is
  written to `mod-edits/` in the game's folder. In Learn & Play it is `Update/mod-edits-<name>`, as on the Mac
  ([how it works](../recompiler/README.md#edits-of-the-games-files)). The archives are read with zlib-ng and
  `shims/game/src/crypto_aes.c`, where the Mac uses the system's zlib and AES.
- **The game's state, keys, settings and the companion feed** (new in 1.25.0), the Mac's code
  ([Mac design](../mac/DESIGN.md#what-the-game-is-doing)). The feed is a unix socket, which the system-call filter allows.
  Run with the Mac game on x86-64 ([log](LOG.md)), not with Learn & Play yet.
- **Controller buttons** (`rc_button.h`, new in 1.25.0), the Mac's code too. Run with the Mac game on x86-64
  ([log](LOG.md)), not with Learn & Play yet.
- **Pausing, starting and leaving a song** (`rc_game.h`, new in 1.25.0), the Mac's code. SDL 3 brings the window to the
  front (`rs_window_raise` in `linux/src/sdl_screen.c`). On Wayland the desktop may only mark it. Run with
  both games on x86-64, not on arm64 yet. Raising the window was tried with the Mac game
  alone, on KWin (Wayland), and worked. GNOME and X11 have not been tried.
- **Control of the highway, the notes and the charts** (new in 1.25.0), the Mac's code
  ([Mac design](../mac/DESIGN.md#control-of-the-highway)). Two of the samples, `note_names` and `trail`, have run in
  the Mac game on x86-64. Changing a song's notes, judging or speed has not been run on Linux.
- **Drawing.** The overlay API (`shims/include/rs_overlay.h`, the Mac shell's `rsp_overlay.c`) draws over each frame
  with the system's OpenGL, in the window's context. Its text is drawn by FreeType, with a font fontconfig finds
  (`linux/src/overlay_text.c`). The render API (`rs_render.h`) is libRSSystemGL's
  ([Renderer](#renderer)), offered by the program, with the Mac edition's hashes.
- **A colour grade** (`linux/src/picture_grade.c`), the Linux program's own export:
  `int rs_picture_grade(const float *cube, int size);`
  - It takes a colour cube of `size` cubed RGBA floats, from any thread. `size` is 2 to 64. Red runs fastest, in the
    layout of Core Image's colour cube, in sRGB values.
  - Every pixel of the frame is looked up in it, after the overlay. NULL takes it away.
  - It is what a Core Image filter on the window's layer does on the Mac (rearmed-mods' Sunlight).
- **The window's screen** (`linux/src/shell.c`), another of the program's own exports:
  `int rs_window_screen(int x, int y);`
  - Called from a mod's constructor, it starts the game's window on the screen that holds the point (x, y). The point
    is in the desktop's own coordinates: pixels on X11, logical pixels on Wayland. A screen's corner is looked for
    first, as the settings app's screen list writes corners.
  - It returns 1, or 0 once the window is made.
  - On X11, the window goes there when it is made, its top left corner at the point, moved in so that all of it is on
    that screen. SDL takes full screen's screen from the window's centre, so full screen goes there too.
  - On Wayland, the desktop places a window, and full screen goes to that screen. The program sets the window's
    position to the screen's corner just before it first goes full screen, unless the desktop made it full screen
    first.
  - SDL may go through Xwayland in a Wayland session, as SDL 3 does on a compositor without `wp_fifo_v1`. Then the
    point is looked for in Wayland's logical pixels first: SDL's bounds over each display's content scale. That is
    Xwayland's scale when X11 programs scale themselves, as KWin has them.
  - A mod can't do it later: KWin keeps a full-screen window on its output ([the Log](LOG.md#log), 2026-12-10).
  - It stands for moving the `NSWindow` on the Mac (rearmed-mods' Start On Secondary Monitor).

**What a mod finds different on Linux.** The headers, the names and the `rc_ctx` layout are the Mac's. The rest:

| | Mac edition | Linux edition |
|---|---|---|
| The home | `~/Library/Application Support/RS Re-ARMed/` | `~/.local/share/rs-rearmed/` (`$XDG_DATA_HOME/rs-rearmed`; `RS_NATIVE_HOME` wins), with `mods/` and `game/` in it |
| A mod's file | `.dylib`, arm64 | `.so`, x86-64 |
| The process | `Rocksmith2014` | `rs-rearmed` |
| `rc_slide` | the offset of the mapped image from the original's addresses (`rc.h`) | 0 for the whole run: the image is at its own addresses (`direct.c`) |
| `game-dir` | written by the install | not there |
| The network guard | `libnetguard.dylib` in the home | linked into the program; no library. No mod loads without its system-call filter |
| A socket | the guard's refusals (`connect`, `sendto`, the name lookups) | the same, and no socket but unix and netlink at all, by a raw call or in a program a mod starts too (the system-call filter) |
| `rs_picture_grade`, `rs_window_screen` | not there | the Linux program's exports (`linux/src/rsl.h`) |
| Core Audio's device calls | the system's | the Darwin layer's, found by name: `dw_AudioObjectGetPropertyData`, `…GetPropertyDataSize`, `…SetPropertyData`, `…HasProperty`, `dw_CFStringGetCString`, `dw_CFRelease` (the program links with `-rdynamic`); rearmed-mods' Override Input Volume uses them |
| The thread of `si_io` (an input's buffer) | the input device's I/O thread | the input's capture thread with PipeWire and JACK; with PulseAudio and ALSA (exclusive mode too) the output's, as the layer hands the input over as the output asks ([Audio](#audio)) |
| The modifier keys | AppKit's | SDL 3's `SDL_GetModState`, in the process (rearmed-mods' Control and Shift keys) |
| The game's code | data: the image is writable, and the code that runs is the app's, translated | read and run only once the mods have loaded; the constants among it (`__TEXT`'s `__const`) writable, not run |

**What a mod finds in Learn & Play** (new in 1.24.0) is what it finds in the Mac's Learn & Play, with this edition's
home, `.so` files and network guard (the table above).

- **Loading.** Its program, `rs2014_lp`, loads every `.so` in `<home>/learn-play/mods/` (`RS_MODS_PATH` and
  `RS_LOAD_MODS` as above). It does so only with the system-call filter in force, once the images are mapped and before
  the game starts.
- **The working folder** is the game's folder, where a mod keeps its settings: the one `learn-play/game-dir` names
  (`LP_GAME_DIR` wins), else `learn-play/game/`.
- **The target.** `rc_target()` is `win-x86`, and `rc_slide` the base of the 4 GB guest window (`rc32_mem.c`), as on the
  Mac.
- **Exports.** The program exports the 32-bit runtime, the overlay API, `rs_picture_grade`, `rs_window_screen` and the
  six `dw_` calls (`-rdynamic`, `lp-link.sh`). It links SDL 3 and `libRSOpenGL.so`. Its Direct3D 9 layer draws through
  that library's render API, with Learn & Play's hashes (the bytes the layer uploads), as on the Mac.
- **The check.** `make -C linux check` holds it to `linux/lp/test/lp_mod_names.list`, as it holds the Mac game's program
  to `linux/test/mod_names.list`.

A mod that looks for the Mac's folders, the Mac's process name or the guard's library has to know Linux's.
rearmed-mods has a Linux build from its 0.22.0. RS Companion has no Linux build ([PLAN.md](PLAN.md)).
`linux/test/mods/test_mod.c` is the tests' own mod.

## Installer and build

```
make -C linux all gl check appimage, in install/container-build.sh's container (Ubuntu 22.04)
   v
RS_Re-ARMed-<version>-x86_64.AppImage: rs-rearmed and its libraries, the setup and the Mac's tools; no game code
   v  opened: rs_install.py (the installer's window; without GTK, zenity's progress or a terminal)
setup → the Mac game (the folder given, else Steam's download) → decrypt, and RAD's Bink library beside the image →
the DLC → the copy → title logo → overlay
   v
start → settings, steam.env, saves, Rocksmith.ini → rs-rearmed --image <home>/image/… --run <home>/game
```

- **The build** (`linux/Makefile`, here for x86-64 Linux; [linux/README.md](../../linux/README.md) has how to run it).
  - `make -C linux` builds `build/linux/rs-rearmed` and `libsteam_api.so`, with C and C++ compilers, make and Python.
  - The shell goes in where SDL 3 is there to build with. The audio goes in where ALSA's headers are, with the shell.
    Each sound server's module goes in where its headers are.
  - `gl` builds `libRSSystemGL.so`, `libRSOpenGL.so` and `libCg.so`.
  - `check`, `check-steam` and `check-gl` run the tests ([TESTING.md](TESTING.md)).
  - `bink`, a part of the first, builds `libRSBink.so`, for both games' videos ([Video](#video-bink)): FFmpeg's
    source, downloaded once and checked against its SHA-256, with two patches. It takes under a minute.
  - The program is linked with `-rdynamic`, and finds its libraries beside it (`$ORIGIN`).
- **The AppImage.** `make -C linux appdir` lays it out:
  - the program and its libraries in `usr/lib/rs-rearmed`, with the build system's SDL 3, the one library a system may
    lack
  - the setup in `usr/share/rs-rearmed`: `rs_install.py`, `rs_settings.py`, `rs_gui.py`, `rs_dropdown.py`,
    `rs_cards.py`, `rs_mods.py` with the Mac installer's `mods.json`, the version, the commit built, the licences, and
    the Mac tools it uses (`gamefiles.py`, `cache_overlay.py`, `bank_players.py`, `psarc_key.py`, `decrypt.py`,
    `psarc_extract.py`, `psarc_pack.py`, `logo.py` with `tag.png`, `targets.py` with `mac-x64/target.toml`)
  - `usr/bin/rs-rearmed` as the command: `install/launch.sh`. It runs the setup with the system's Python 3, and says
    so in a window when there is none.

  `make -C linux appimage` packs it with appimagetool 1.9.1 and the type 2 runtime of 2025-11-08. Each is downloaded
  once, and checked against its SHA-256. The AppImage carries nothing of the game's. It carries FFmpeg in
  `libRSBink.so`, whose source and patches are left beside it for a release to offer. The system's C library, libstdc++,
  OpenGL and sound servers are used, not carried.
- **Third-party mods…** (`install/rs_mods.py`, and `ModsPage` in `install/rs_gui.py`): the Mac installer's page, with
  its rules and its list ([Mac design](../mac/DESIGN.md#installer-and-build)). What differs here:
  - The signature is checked with the `openssl` program. That needs OpenSSL 3; an older one gets a message, and no
    install.
  - The mod's app is an AppImage, for the PC's processor. Once its size and SHA-256 are right, it is run from a
    temporary folder with `--install --home <home>`, then `--menu`. That keeps a copy of it in the data folder
    (`app_linux` in the list) and puts it in the applications menu. When the first fails, the menu's copy is as it was.
  - The kept copy's version is the `X-AppImage-Version` of its desktop entry. The AppImage's own runtime takes that out
    (`--appimage-extract`), and nothing of the app starts.
  - For those two, the app unpacks itself instead of being mounted, so they need no FUSE. It does so in the download's
    own folder (`TMPDIR`), never in `/tmp`: the folder it would make there has a name anyone can work out, and it runs
    the files it finds in it. So another user of the PC could have put theirs there first.
  - **Open** mounts it where there is FUSE (`/dev/fuse` and `fusermount`), else unpacks it in a folder of its own. It is
    told this home (`RS_NATIVE_HOME`). The mod's own menu entry opens the usual home.
  - The mod's app may be open during an update: its file is replaced by a rename, and the open one goes on.
  - `needs` is compared with this AppImage's version: both games start with it.
  - An update is offered in the window's box, not in a dialog, once the box says nothing else.
  - A mod the game starts without is asked about in a dialog, at the window's start and after an install.
  - **Remove** puts the library in the desktop's trash (`gio trash`). Where there is none, it stays beside itself as
    `NAME.so.removed`, which the game doesn't load.
  - `rs_install.py mods`, `mods --install NAME` and `mods --remove NAME` do the same from a terminal.
- **The container build** (`install/container-build.sh`, podman or docker). It uses Ubuntu 22.04, with SDL 3 built
  from its source (checked against its SHA-256), and the headers of ALSA, PipeWire, PulseAudio, JACK, OpenGL and EGL.
  So the AppImage runs on glibc 2.35 and newer. It writes `build/linux-release/RS_Re-ARMed-<version>-x86_64.AppImage`,
  and says which C library the result asks for.
- **The setup** (`rs_install.py setup`). The Mac's tools run as they are, with Linux's answers set from outside
  (`the_tools`):
  - Steam's folder, and its downloads under `*/steamapps/content`
  - a command for the running Steam, written into its pipe (`steam.pipe` in its home's `.steam`), so no "Starting
    Steam..." window opens. Else the command goes on Steam's own program's command line. When Steam doesn't take it,
    Steam's console opens (`steam://open/console`), with the command on the clipboard.
  - clones by `FICLONE`, tried on a real file
  - the process name `rs-rearmed`

  Then the setup makes, in order:
  1. the Mac game, and its image decrypted
  2. the account's DLC, 20 depots to a command line (`gamefiles.DlcFetch`; `RS_DLC_BATCH` sets how many).
     `RS_DLC_FETCH=0` skips them.
     - Steam brings its window to the front once for each line, however many commands it has. It runs them all at once.
     - Its line about a failure doesn't say which DLC it means. So a batch counts only where every command is answered,
       and what failed has no depot. All else is asked for again, one DLC at a time.
     - A batch is given up once Steam says nothing and writes nothing for 30 seconds, or for ten minutes while more
       downloads have begun than failed. What is left then goes one at a time too.
  3. the copy in `<home>/game`, with its manifest (`gamefiles.py`, [Mac design](../mac/DESIGN.md#installer-and-build))
  4. the archives' key, from the image
  5. the title logo and the menu overlay

  Its other commands:
  - `refresh` fetches new DLC and checks the copy.
  - `status` says what is set up.
  - `machine` runs the machine report (`first_run.py --machine`). The package carries it in `linux/`, with the census
    and its tables.

  Every command but `status` and `machine` stops at once when run as root.
- **Which Steam** (`steam_choice` in `rs_install.py`). Steam for Linux comes in three forms. Each has its folder, its
  pipe in that home's `.steam`, and its own program:

  | Steam | Folder | Program |
  |---|---|---|
  | the system's: Valve's own package or the distribution's | `~/.local/share/Steam`, or Debian's `~/.steam/debian-installation`, with `~/.steam/root` and `~/.steam/steam` linking to the one it runs from | `steam` on the `PATH` or in `/usr/games`, that is neither of the others' |
  | Flathub's Flatpak | in a home of its own, `~/.var/app/com.valvesoftware.Steam` | `flatpak run com.valvesoftware.Steam` |
  | Canonical's snap | in a home of its own, `~/snap/steam/common` | the snap's `steam`, in `/snap/bin` or `/var/lib/snapd/snap/bin` |

  One rule picks the Steam for the setup, a refresh and each start. The first that applies wins:
  1. the folder given (`--steam`), else `RS_STEAM_DIR`
  2. the Steam that runs: its pipe opens for writing, so a reader is there
  3. the one the copy was made with (`source.json`), while it is installed, or while none is
  4. of the installed ones (all three where none is): the one used last (its `logs/connection_log.txt`), then one with
     a library, then one not started yet
  5. where the system's would be

  So a Steam left behind, its package removed, isn't taken for the one in use, even where the copy was made with it.

  Which of the three a folder is goes by its path as written. In the Flatpak's or the snap's home, it is theirs, even
  where their folder links to another drive. In one of the system's places, it is the system's. That holds even where
  `~/.local/share/Steam` links to the Flatpak's folder (Flathub's tip for its tray icon), as the system's Steam, when
  started, runs there.

  That Steam is opened by its own program, and handed a command that way where its pipe isn't read. The window's Open
  Steam opens the same one. The setup and the refresh write into the log which one they took and why, and what each of
  the three is. `status` says the same.

  Where Steam is to download the Mac game and none runs, the setup first waits for one to be up and signed in. It
  chooses again each round: Debian's folder is made by its first start, and another Steam may be the one that starts.
  A refresh that finds another Steam in use than the copy's records it in `source.json`. Each start hands the folder to
  the Steam layer (`RS_STEAM_DIR`).

  While it waits, the setup opens Steam once (`SteamGate` in `gamefiles.py`). It doesn't open it again while a Steam is
  there or on its way: seen running in the last minute, a pipe read, or the Flatpak's sandbox there (`flatpak ps`). A
  Steam that restarts itself (an update, the Flatpak's first start) has no process named `steam` for a while. A second
  `flatpak run` then would be a second Steam, in a sandbox of its own. Open Steam waits out that restart too. The DLC's
  fetch gives Steam 120 s to start and sign in at a setup, and 30 s at a refresh, as the Mac installer does.
- **The window** (`install/rs_gui.py`, GTK 3 through PyGObject) follows the Mac installer's. It has Install, Refresh
  Game Files, and Settings and switches.
  - **The renderer's row** (not released) is where the Mac's is, and on the settings page too: one setting. The graphics
    card's is on that page, where there is more than one or one was chosen (`rs_settings.offered`). Play needs no
    Install before it here, so a choice is written as it is made. The window reads both files again when it gets the
    focus, as a game may have gone back to OpenGL meanwhile.
  - The settings come from the Mac installer's lists (`install/rs_settings.py`, which a test holds to the Swift source).
    Each option is marked with whether the Linux build has it.
  - The page's layout is Linux's own, over the Mac's lists. Under each option is a line of at most 60 characters
    (`LINUX_BRIEF`, and `MOD_BRIEF` for the built-in mods; 100 before, not released). Its whole description is behind an
    information button: a popover, with the description as its tooltip too. The switches tried for less delay or a
    lighter picture are shown in their groups (`LINUX_NOT_ADVANCED`). Each group has an order of its own
    (`LINUX_ORDER`).
  - Each row has its switch, list or field at the right end, as rearmed-mods' settings app has its switches (not
    released; before, checkboxes at the left).
  - What an option left alone comes to is worked out in `rs_in_effect.py` (not released): from the Rocksmith.ini the
    next start reads, the copy's `steam.env`, Steam's `loginusers.vdf`, and this edition's defaults. The page has it as
    the empty fields' placeholders, and to know whether exclusive mode is on. An option another one decides is greyed
    (`SettingsPage.hold`), and what it was set to is what the page saves.
  - Every heading of the page folds, as the Mac's Advanced does (not released). How the player left them is in
    `settings-page` in the home, for both games' pages. An option that is only for another one (`rs_settings.UNDER`)
    waits behind that one's arrow until it is on. A value that isn't valid is brought in sight, wherever it is.
  - Three of Linux's own options reach outside the game's folders. The first two are on by default on a Steam Deck
    (`rs_settings.DECK_ON`, not released), which is known by its firmware's names, in both games:
    - **Lower PipeWire's minimum buffer while playing** (`RS_AUDIO_MIN_QUANTUM`). At a start where PipeWire's
      `clock.min-quantum` is larger than the game's buffer, it sets it to the game's buffer, through PipeWire's
      settings metadata. A helper puts it back when the game ends, unless it was set again meanwhile. The helper
      (`rs_install.py --restore-quantum`) is started before the game's program, and waits on the game's process. It
      loads all it needs first, as an AppImage's mount goes when its game ends. Nothing is written to a file.
    - **Wi-Fi power saving off while playing** (`RS_WIFI_POWER_SAVE_OFF`). At a start where power saving is on, it
      switches it off. It goes through steamos-manager's service on the session's bus: its
      `WifiPowerManagementState`, Steam's developer setting Enable Wi-Fi Power Management, with no root. A helper
      (`--restore-wifi`) switches it on again in the same way when the game ends, unless it is on already.

      steamos-manager keeps the state in NetworkManager's settings. So a machine that stops while the game runs (power
      lost, the session killed) would keep it off. The start leaves a mark, `logs/wifi-power-save-off` in the home,
      which the helper takes away. A later start that finds it, with no game running, switches power saving on again
      if it is still off ("left off by an earlier run"). Or, where the switch is still on, it keeps power saving off
      for its own run.
    - **Steady latency for USB audio** (`RS_AUDIO_USB_STEADY`). When saved, it puts a rule for WirePlumber 0.5 in
      `~/.config/wireplumber/wireplumber.conf.d/`. The rule runs USB sound devices on PipeWire's timer rather than the
      card's interrupts. Switched off, the rule is taken away. Either way, WirePlumber is restarted
      ([INSTALL.md](details/INSTALL.md#audio-latency)).

      The window's box suggests it when the window opens, and at an install's end, with Turn On and No Thanks. It does
      so while a USB audio device is plugged in (`/proc/asound/cards`), WirePlumber 0.5 is there, the rule isn't, and
      the options file has no answer. Either answer goes in the options file as the switch's value, so it is asked
      once (`rs_settings.usb_rule_suggested`).
  - The work is `rs_install.py`'s commands, run as a child that writes progress lines.
  - Without a terminal or GTK, the setup's progress and Steam's steps are in zenity's window. Opened from the desktop
    with neither GTK nor zenity, the setup says what it needs, and doesn't start.
  - The setup's and the refresh's output goes to `logs/installer.log`, with the one before kept as
    `previous-installer.log`. Each log starts with the version, and the commit where the package's `BUILD` names it.
- **The applications menu** (`rs_install.py menu`). It puts a desktop entry (`rs-rearmed.desktop`) and the icon in XDG's
  data folder. The entry has an action that opens the installer's window. On a laptop with two GPUs, it asks for the
  dedicated one (`PrefersNonDefaultGPU`). Started from an AppImage, it keeps a copy at
  `<home>/app/RS_Re-ARMed.AppImage`, which the entry starts. An AppImage opened as downloaded, with a game set up,
  opens the installer's window and becomes that copy, where there is one or an entry starts it (`renew_menu`). It adds
  nothing after an install with the menu's box off.
  - **The window's own entry.** With no `rs-rearmed.desktop` yet (before the Mac game's setup, or with Learn & Play's
    alone), the installer's window writes a hidden one (`NoDisplay`) and the icon as it opens (`window_entry`). KDE
    Plasma takes a Wayland window's title-bar icon from the entry named after its app id, and from nothing else. An
    entry that is there is left as it is, unless it is the window's own (marked `X-RS-Rearmed-Window-Icon`), which is
    rewritten when it differs. The setup's own replaces the hidden one.
  - **The icon** is named in each entry by its file's path (`entry_icon`), not by its name in the icon theme. Plasma's
    taskbar remembers a name it looked up and didn't find for the rest of the login. It does so for a window of an
    AppImage opened before the icon was installed, and then shows no icon for the entry's windows.
- **A release** builds the AppImage on x86-64 Linux (`tools/release/linux.sh`, the Release workflow's Linux job), and
  publishes it beside the Mac installer, from 1.23.0.
- **A newer release, offered** (`latest_release`, as the Mac installer's `latestRelease`).
  - The installer's window asks GitHub's API for the newest release when it opens, in a thread of its own, with 10 s
    and 4 MB at most.
  - When the release is newer than the build (version numbers compared one by one), the window offers it once
    (new, not released): what is new in it, **Update Now**, **Open Download Page** and **Later**. The offer
    waits while a setup runs or another page is open. The title row then has **Version … is available: get it**, which
    opens it again.
  - The page is the release's own, on the project's, else the project's list of releases.
  - A build between releases (`git describe`'s number after the version) counts as the release it came after.
  - **Update Now** (`install_update`; new, not released) replaces the AppImage, as the Mac installer replaces itself:
    - The release has a signature beside each AppImage, made with the key that signs the Mac installer's zip
      ([The update signature](../release/README.md#the-update-signature)).
    - The new AppImage is downloaded beside the old one. The signature is checked with the `openssl` program (3.0 and
      up) against `UPDATE_KEY`, before anything of the download runs. No variable changes that key.
    - The signature says whose the file is, not which. So the version is then read from the AppImage itself, and has to
      be the release's: an old one with a good signature is refused.
    - Then it takes the old one's place in one step and keeps the file's name, as a menu, Steam or a script may start it
      by that. After any failure the old one is as it was.
    - The new one opens and says so. If it isn't the applications menu's copy, that copy becomes the new version too.
  - Without a signature in the release, from a checkout, in a folder that can't be written to or without `openssl`, the
    window offers the page alone.
  - The game asks nothing, and its network guard isn't involved.
  - `RS_UPDATE_URL` names a test's answer, a `file:` address too.
- **Learn & Play** (new in 1.24.0; [the plan](details/PLAN.md#status)). It is `setup --learn-play`, or Learn & Play
  chosen in the window. The window offers it when the AppImage has its program's part and the seed, or it is set up.
  - **The setup** takes the Mac's steps with its tools (`linux/install/rs_lp.py` over `win-x86/install/lp_install.py`,
    [Windows design](../windows/DESIGN.md#installer-and-build)), in this order:
    1. the seed, checked first
    2. Steam's console download of depot 221683, and the DLC
    3. the copy in `learn-play/game`
    4. a venv of the system's Python with pinned wheels, from PyPI: all that the setup downloads besides the game
    5. the code image, unpacked with the seed (`RS_LP_SEED` at the AppImage's build, never in git)
    6. the build driver (`linux/install/lp_build_linux.py`, behind `lp_driver.py`)
  - **The DLLs that something else stands in for** (`NATIVE` in `win-x86/install/lp_build.py`; new, not released) are
    not downloaded or translated: native code is in their place. They are Microsoft's C and C++ libraries ([Windows
    design](../windows/DESIGN.md#libraries)), D3DX's two ([Windows design](../windows/DESIGN.md#d3dx)) and
    `bink2w32.dll` ([Video](#video-bink)). `LP_MSCRT=1`, `LP_BUILD_D3DX=1` and `LP_BUILD_BINK=1`, set
    for the setup, put them in, to compare the two. The setup then has a step more, **Microsoft libraries**: from
    Steam's Common Redistributables, else from Microsoft, their cabinets read by `cab.py`.
    - Where a build has Microsoft's C runtime, a start with `LP_MSCRT=1` links it in again, and one with `LP_MSCRT=0`
      leaves it out.
    - A developer's AppImage can carry Wine's, compiled (`lp-crt.o`, [its page](../../win-x86/crt/wine/README.md)). Its
      setup links that in.
    - The build's key says which are left out (`abi_key`). An earlier version, whose program has no native code for
      them, then asks for a build of its own.
  - **The driver** compiles with `$LP_CC`, else the system's clang, else gcc. Else it downloads clang 23.1.8 into
    `learn-play/tools`, with the sysroot an `LP_SYSROOT=1` AppImage carries. It links with the AppImage's `lp-host.o`.
  - **A build after an update** keeps what the update doesn't reach, for the Mac game on arm64 too.
    - The runtime's headers are compared as the PC's compiler has them (`kit_headers`, and `headers_changed` in
      `win-x86/install/lp_build.py`). When it has the same of both, the last build stands, and the start links it. A
      change for the other processor alone is one of those.
    - Else the game is translated again, as its C isn't kept. Of Learn & Play, only the files that name something that
      changed are compiled. The others' objects are taken out of the last build's library.
  - **What keeps the build short** (not released; [figures](details/PERFORMANCE.md#learn--plays-build)).
    `RS_BUILD_FAST=0` builds as before: everything at `-O2`, as many jobs as fit in half the free memory at a
    flat figure each. The Mac game's build on arm64 has the first two of these ways.
    - *A command for each processor thread* (`lp_build.Crew`), the largest file first. Where some of the DLLs are built
      too, they are translated and compiled beside the game, most of them while the translator finds the game's
      functions, which one processor does.
    - *By memory.* Each compile counts what its file's size says it takes. All together stay within three quarters of
      the memory that was free at the start, and the next one waits when the PC has less free than it needs. When
      more gets free, as when Steam is closed after its downloads, more run. The build runs at a lower priority than
      the desktop (`nice`).
    - *Less care for code that takes no time.* `tools/targets/win-x86/hot.map` lists the 4,200 functions that take the
      time while the game runs, an eighth of the C. The translator puts the others into C files of their own, and those
      are compiled at `-O1`. A function that isn't listed runs the same. The list goes by the image's SHA-256: another
      image has all of it at `-O2`.
  - **The install** is `learn-play/image`, with a menu entry of its own. It holds `rs2014_lp`, `lp_game.exe`, the DLLs
    if there are any, and the AppImage's libraries and sound modules beside them.
  - **The start.** `run --learn-play` takes `learn-play/logs/running.lock`, as the Mac game's start takes its own. Then
    it relinks the program, the link alone, when the AppImage's `lp-host.o` changed. If it can't, the
    program linked before starts with the menus it had. When only the AppImage's libraries changed (`.linked` has each
    one's SHA-256), it puts them beside the program.
  - **A build folder** given with `RS_BUILD_DIR` is recorded in `learn-play/build-dir`, for the starts and setups after
    it.
  - **Where things go** (`rs_places.py`; not released), for both games:
    - **The build folder** chosen in the window gets a folder of the installer's own name in it, `rs-rearmed-build`, as
      on the Mac. In that, a folder the setup makes itself is marked with a file, `.rs-rearmed-build`, that names the
      home it is for.
    - **Deleting the build's files** (`--delete-build`) takes the names a setup makes, in the home's `build/` or in a
      folder with that mark. Without the mark nothing is deleted, and the log says so. Links and anything else in the
      folder stay. `build-deleted` in the game's home then tells a relink that the game is to be built again, not that a
      disk is missing.
    - **The game's copy** (`--game-files`, `RS_GAME_COPY_DIR`) can be in a folder on any drive, with `game/` a link to
      it. The moves are the Mac's (`gamefiles.py`): the new copy is made whole beside its place, then swapped in, and
      the old one goes last. Linux's part is that any folder can be chosen, and that a drive without clones takes a
      real copy. A name that is taken in the folder is left alone (`game 2`).
  - The start and the build folder are one code with the Mac game's on arm64 (`rs_lp.py`, `rs_mac.py`).
- **Learn & Play's Settings and switches page** (`SettingsPage` with `lp`; new in 1.24.0) writes
  `learn-play/settings.env` and `options.env`. It has the built-in mods, and the options its program reads on Linux
  (`rs_settings.LP_OFFERED`, each with the source that reads it, which a test checks).
  - **Six are Linux's sound options**, which `lp_settings.c` takes from `options.env` on Linux alone
    (`lp_linux_options_keys`). Exclusive mode among them is a choice (`LP_CHOICES`), whose default is `ExclusiveMode` in
    Learn & Play's `Rocksmith.ini` (`lp_audio.c`).
  - **Three are the start's** (`rs_lp.run`), as for the Mac game: the latency buffer, written into the game's own
    `Rocksmith.ini` (`latency_ini`), and PipeWire's minimum buffer and Wi-Fi's power saving for the run
    (`lower_quantum`, `wifi_awake`). The mark of Wi-Fi left off is the home's, one for both games.
  - **Left out**: Steady latency for USB audio. Its WirePlumber rule is every program's, and the Mac game's page owns
    it.
  - **The Performance overlay** is MangoHud around the program, as for the Mac game (`rs_install.with_hud`).
