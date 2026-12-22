# How the Linux port works

The Linux port runs the x86-64 Steam build of Rocksmith 2014 for macOS on an x86-64 Linux PC. The Mac edition translates
that code to C for arm64; here the CPU is the one the code was built for, so it runs as it is, untranslated, under a
loader and a Darwin layer of the project's (`linux/`). The parts of the game that tie it to macOS, Steam, Ubisoft's
services and the Mac's system libraries are answered as the Mac app answers them, mostly from the Mac app's own sources.
On an arm64 Linux machine the game is translated as the Mac edition does it, in the same program with `src/translated.c`
in the loader's place (a beta, not released); [ARM64.md](ARM64.md) has that analysis and where it stands. User side:
[INSTALL.md](INSTALL.md). Status: [PLAN.md](PLAN.md). Builder's notes: [linux/README.md](../../linux/README.md).

## Overview

The x86-64 code of the Mac game already suits an x86-64 PC, so none of it is translated: a loader maps the game's
program as it is and answers the 681 things it imports, from macOS and from the libraries that come with the game (Cg,
Steam, RAD's Bink). Linux pieces stand in for all of them but the 98 that nothing calls and Bink's 16, which RAD's own
library answers. In the drawings, black is the game's own code, run as it is; red, RS Re-ARMed's; grey, the system's
and the player's Steam; dashed, a mod, if the player adds one; dotted, never called. A thick arrow is where native code
is reached through a patch.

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
243 + 178 + 105 + 29 + 12 + 16 + 98 = 681 (by class: [Per-game tables](#per-game-tables)).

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
      stubs["Patch stubs, past the image<br>37 overrides, 179 hook points,<br>and those in use of<br>191 mid points and<br>153 longer edits"]
      bink["RAD's Bink 2 library,<br>the game's own<br>16 imports"]
    end
    same["The Linux C and C++<br>libraries: glibc, libm,<br>libgcc, GNU libstdc++<br>243 imports"]
    darwin["The Darwin layer: linux/darwin<br>macOS's numbers, layouts<br>and services, CoreAudio's<br>devices and graph among them<br>178 imports"]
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
  class image,bink game
  class stubs,darwin,gl,cg,steam,sound,shell rs
  class same,egl sys
  class mods mod
  class stub none
  style process fill:none,stroke:#888
  style loader fill:none,stroke:#e4002b,stroke-width:2px
```

The game leaves its own code at its imports and at its patches. Native code calls into it to start it, for each frame
and its input, and through the callbacks it hands over (its threads, the audio graph's render callback). Between those,
its own code runs. It makes no system call and uses no SSE4 or AVX (SSE3 and SSSE3 at most, which the start checks
for), and macOS and Linux share the CPU's calling convention, so an import binds straight to a function.

The process's edge is the network guard, linked into the program: no connection, datagram or name lookup that isn't
local, for the game or any mod, and a seccomp filter that allows no socket but unix and netlink, even by a raw system
call or in a program a mod starts. With the offline Steam layer, the online stub and the refused network imports, five
layers keep the game offline ([Online services](#online-services)). The boxes:

- **The loader** ([Runtime](#runtime)) does dyld's work: it maps the image at its own address (nothing is rebased: the
  image is there or the run stops), binds its imports, writes the patches, makes the code read-execute and runs the
  game's 3,487 static initializers. RAD's Bink library, the game's own, read from beside the image file, is mapped
  wherever there is room, rebased, and bound through the same table; it plays the lessons' and the menus' videos
  ([Video](#video-bink)).
- **The Darwin layer** ([Platform](#platform)) stands in for macOS's own numbers, layouts and services: Darwin's errno
  numbers, open flags and `struct stat`, paths in any letter case, small allocations zeroed as macOS's are, pthreads,
  the Mach clock and semaphores, `sysctl` as an Intel Mac answers it, CoreFoundation, the display modes, vDSP's FFT by
  PFFFT (the note detection and the tuner run on it) and vForce by libmvec, 15 network calls refused, and the file
  calls through `rc_file`, so a mod can serve a file the game opens.
- **The renderer** ([Renderer](#renderer)): the game draws OpenGL 2.1 with Cg and GLSL 1.20. libRSOpenGL, the Mac's
  renderer, runs on its OpenGL backend (Metal on the Mac) over libRSSystemGL, the system's OpenGL as Apple's would be
  (CGL over EGL); MSAA, texture filtering and the mods' render API are there too, with the Mac's texture hashes. The
  Cg shim gives the game's ARB programs to the driver.
- **Offline Steam** ([Steam](#steam)), from the Mac app's sources: no client, Steam Cloud as a local folder, the
  account's DLC as owned.
- **Sound** ([Audio](#audio)): 25 of the Darwin layer's imports (CoreAudio, AudioToolbox, AudioUnit) are CoreAudio's
  devices and graph (`dw_audio.c`): one stereo output and the inputs, at 48,000 Hz. Behind them is the program's
  backend (`linux/src/audio_*.c`, chosen by `audio_select.c`): a module per sound server (`libRSAudioPipeWire.so`,
  `libRSAudioJack.so`, `libRSAudioPulse.so`) or ALSA's, in the program; the first that answers, or the player's
  choice. The guitar inputs are listed by the Mac's own policy, the Real Tone Cable first; exclusive mode opens the
  cards through ALSA.
- **The shell** ([Platform](#platform)): the Mac shell's C half, on SDL 3 in place of Cocoa. One thread makes the
  context, starts the game and runs its frames; keys become macOS key codes with Cocoa's characters. The game draws
  at the render scale (50 to 200% of the window), and the shell scales its frame to the window, sharpens it and draws
  the mods' overlay over it.
- **Mods** ([Built-in fixes and mods](#built-in-fixes-and-mods)): the Mac's mod interface, as Linux libraries, loaded
  before the game's initializers and only with the system-call filter in force: hook points, mid points and edits by
  the Mac's names, `rc_target()` saying `mac-x64`, the overlay and render APIs, and two of Linux's own, a colour grade
  and the window's screen.
- **Never called**: by the table's reading, nothing that runs calls these 98. Their callers are the game's own `main`
  and its Cocoa shell, which the program replaces; the Objective-C (ARC) support code linked into it, which nothing
  starts; and a few calls past an IOKit service that is never found. Some have no caller at all. Each gets an address
  with no access: a call stops the run and names the import.

**The start, in order** (`linux/src/main.c`). The guard comes first, and the game's code is locked before any of it
runs:

1. **Guard.** Once the processor is found to have SSSE3, the network guard's log opens and the seccomp filter is set,
   before any library of the game's is loaded.
2. **Map.** The image goes to 0x100000000, its own address, or the run stops: nothing is rebased. RAD's Bink library
   is mapped where there is room, and rebased.
3. **Bind.** Each import by name: the Darwin layer's where it has one; else, by its row's class, the host's, a library
   beside the program, or Bink's; else an address with no access, which stops the run if called. The image's unwind
   tables are registered with the host's unwinder, so a C++ exception the game throws (through the host's libstdc++)
   can unwind the game's own frames.
4. **Patch.** The overrides and the 179 hook points are written: 5-byte jumps to stubs just past the image. Then the
   edit groups the built-in fixes have switched on, if any (`four_players`, unless **Players** is 2).
5. **Mods.** Every `.so` in the mods folder loads, in name order, but only with the seccomp filter in force. Their
   constructors ask for hooks and switch edit groups on, which are written then.
6. **Mid points.** Those that now have a hook are written: the built-in fixes' (38 points are theirs, asked for as the
   program starts; the frame rate's eight only while its switch is on, as it is by default, and the twelve of a
   third and a fourth player unless **Players** is 2) and the mods'. At the five where a branch of the function lands
   inside the bytes a jump would cover, a breakpoint takes its place. A mid point's hook asked for later is refused (a
   hook point takes one at any time).
7. **Lock.** The game's code and the stubs become read-execute, and the rest of its executable segments (constants,
   strings, tables) read-write, never run. Nothing more is written into the game's code or the stubs for the rest of
   the run.
8. **Initialize.** The game's 3,487 static initializers run.
9. **Play.** The sound system is chosen, the SDL 3 window opens, and the frames begin.

**Native code inside code that runs as it is** ([Runtime](#runtime), `linux/src/patch.c`). The Mac edition makes its
hooks while translating. Here the code is already there, so five bytes of it become a jump to a stub. Where the game's
own instructions still run after the native code (at a hook point, a mid point, and in the fixes' `sng_verify`), those
the jump covers move behind the stub, their distances corrected. A mid point:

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
| Override | online 9, audio 3, zlib 8, AES 4, the built-in fixes 13 | the native function, in the game function's place; it returns straight to the game's caller |
| Hook point | 179 | the hooks before it, until one answers the call; unless one did, the game's function from its moved first instructions, then the hooks after it |
| Mid point | 191, written where hooked, 38 of them the built-in fixes'; 5 need a breakpoint | every register and the flags saved, the hooks run, then on, or to where a hook says |
| Edit | 153 by a jump; the rest in place | new instructions, when a mod or a built-in fix switches the group on, checked against the game's bytes |

**Beside the Mac edition.** The Mac edition starts from the same image and translates it to C for arm64. Linux leaves
that step out: a loader, a Darwin layer and a patcher of its own take its place, and most of the rest is one source
with the Mac.

| | Mac edition | Linux edition |
|---|---|---|
| CPU | arm64 (Apple silicon) | x86-64 |
| The game's code | translated to C at build time ([recompiler](../recompiler/README.md)) | the original x86-64 code, mapped and run |
| The game's imports | thunks to native replacements | bound by name: the host's own, the Darwin layer's, one of the project's libraries, or RAD's Bink library |
| Native code at game functions | made while translating | patches written into the loaded code (`linux/src/patch.c`) |
| Renderer | `libRSOpenGL` on Metal by default, or Apple's OpenGL | `libRSOpenGL` on the system's OpenGL through EGL |
| Shell | `shims/platform` (Cocoa) | the Mac shell's C half and `linux/src/shell.c` (SDL 3) |
| Audio | CoreAudio | the Darwin layer's CoreAudio device model, on PipeWire, JACK, PulseAudio or ALSA |
| Videos | a Bink shim over FFmpeg | RAD's own Bink library, the game's |
| Network guard | `libnetguard.dylib`, inserted at launch | linked into the program, with a system-call filter (seccomp) for raw calls and the programs it starts |
| Mods | `.dylib` files, arm64 | `.so` files, x86-64 |
| Package | an app built on the player's Mac | an AppImage, built once, with no game code in it |
| Home | `~/Library/Application Support/RS Re-ARMed/` | `~/.local/share/rs-rearmed/` |

One source for both: the built-in fixes and the online stub; the zlib and AES override modules, and the audio module's
input queue reader and sink ring (its third function, the sound engine's thread, is Linux's own:
`linux/src/audio_glue.c`); the hook point, mid point and edit names of the `mac-x64` target; the mod interface;
libRSOpenGL and the Cg shim; the offline Steam layer; `rc_file`; the Mac shell's C half; the guitar input policy; the
network guard's rules; the setup's game-file copy, decryption and menu overlay; and the title logo's tag
(`tools/loadscreen/tag.png`), which the Mac's install and the Linux setup each put on the logo with a tool of their
own.

Learn & Play (not released) is a second program, `rs2014_lp`: the Windows game translated as on the Mac and built on
the player's PC, in an SDL 3 window ([Screen and window](#screen-and-window)), with its sound on this edition's
([Audio](#audio)) and its setup beside this one's ([Installer and build](#installer-and-build)). When Steam says the
signed-in account can't download the Mac game, the setup names `setup --learn-play`. Where it stands:
[the plan](details/PLAN.md#status); on arm64, [ARM64.md](ARM64.md#learn--play).

## Getting the game image

As on the Mac, on the Linux machine itself. Steam for Linux installs the Windows game, but downloads the Mac game's
depot when its console is asked to (`download_depot` with the app, depot and manifest of
`tools/targets/mac-x64/target.toml`). `rs_install.py setup` has Steam do that (`gamefiles.py`'s `mac_game`, with
the line written into Steam's pipe in the place of the Mac's command line), then runs `tools/steamless/decrypt.py`
on the game's program, which undoes SteamStub's XOR with the key it finds in the player's own binary and checks the
result against the pin. The image goes to `<home>/image/Rocksmith2014_x64_decrypted`, which every start loads.
Decrypted on Linux it is the same image as the Mac's ([LOG.md](LOG.md), 2026-11-28). The setup decrypts when it runs,
not at each start. No capture is needed: [CAPTURE.md](CAPTURE.md). See
[tools/steamless/README.md](../../tools/steamless/README.md).

## Translation

Not applicable on x86-64: the game's code runs as it is. It can, because what the recompiler changes on the way to
arm64 is the CPU, and here the CPU is the game's:

- **The same calling convention.** macOS on x86-64 and Linux both use System V AMD64. An import is bound to the
  function itself, the game's callbacks are called straight back, and native code calls a game function with a plain
  call (`rsl_call_with` in `linux/src/direct.c`).
- **Nothing in the image asks for the kernel.** Its code makes no system call, touches no segment register and uses
  no AVX; its segments are aligned to 4 KB; it has DWARF unwind tables (read from the image, [LOG.md](LOG.md),
  2026-11-26). The game reaches the system only through its 681 imports.
- **The C library is the difference**, as it is for arm64: Darwin's layouts and numbers at the imports. The Darwin
  layer answers those ([Platform](#platform)).

What the recompiler gives besides translation does not come with it, so this edition has its own form of each:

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

The game could be translated on x86-64 too: the generated C of a 1.20.0 build passed a compile check for x86-64 Linux
with no diagnostic (243 parts, [LOG.md](LOG.md), 2026-11-26). The original's code was chosen instead, behind the same
`rc_*` interface, so the overrides, the fixes and the mods stay one source, and a fault can only be the layer's or the
shell's, not a translation's ([PLAN.md](PLAN.md#decisions)). On arm64 Linux the game is translated as on the Mac (not
released): [ARM64.md](ARM64.md#translation).

## Per-game tables

The Mac target's tables are used as they are: `tools/targets/targets.py gen --target mac-x64` makes the game's
addresses by name (`rc_target_names.h`, `RC_ADDR_<name>`) and `rc_target.c`, and the native code uses names only
([tools/targets/README.md](../../tools/targets/README.md)). Three tables of this edition's own, in `linux/`:

| Table | What | Made and checked by |
|---|---|---|
| `darwin-imports.tsv` | each of the image's 681 imports (597 called, 84 data): library, symbol, kind, class, and what a Linux build does about it | `import_census.py --check` against the image; `gen_import_table.py` makes the loader's table from it and the next |
| `bink-imports.tsv` | the 10 imports of RAD's Bink library (the game's `libBink2Macx64.dylib`, 49 imports) that the image lacks: RAD's own sound output (AudioQueue, 7, which the game doesn't use), `lseek`, `pthread_cond_timedwait_relative_np`, `thread_policy_set`; its other 39 are rows of the table above | `import_census.py --library LIB --check` |
| `patch-sites.tsv` | each hook point and mid point of the Mac tables and `sng_verify`'s moved start (371: 179 hook points, 1 moved start, 191 mid points), the bytes a 5-byte jump there covers, and whether one can be written | `check_patch_sites.py` |
| `patch-edits.tsv` | each edit of `edits.map` whose new instructions are longer than its range (153): what a jump there covers, how many instructions hold a distance to correct, and whether one can be written | `check_patch_sites.py` |

The classes of `darwin-imports.tsv`:

| Class | Imports | What answers | From |
|---|---|---|---|
| `same` | 243 | the host's function or object of that name: glibc, libm, libgcc, GNU libstdc++ | libSystem 153, libstdc++ 90 |
| `shim` | 146 | one of the project's libraries, built for Linux (Steam, OpenGL, Cg) | OpenGL 105, Cg 29, libsteam_api 12 |
| `game` | 16 | the game's own Bink library, RAD's, loaded beside the image ([Video](#video-bink)) | libBink2Macx64 16 |
| `stub` | 98 | nothing: by the table's reading only code the app replaces calls it (the game's `main`, its Cocoa shell, its Objective-C); a call stops the run | libobjc 42, AppKit 14, CoreFoundation 8, ApplicationServices 7, CoreVideo 7, Foundation 6, libSystem 5, IOKit 4, Carbon 2, OpenGL 2, CoreServices 1 |
| `emulate` | 75 | a Darwin-only facility written anew (Mach, `sysctl`, CoreFoundation, vDSP, ...) | libSystem 36, CoreFoundation 29, Accelerate 5, IOKit 5 |
| `adapt` | 46 | a function of the layer's with Darwin's prototype over the host's | libSystem 43, libstdc++ 3 |
| `layer` | 31 | the layer's stand-in for a macOS service: the displays, the audio devices and graph | AudioToolbox 11, CoreAudio 10, ApplicationServices 6, AudioUnit 4 |
| `refuse` | 15 | the network, answered as with no network at all | libSystem 15 |
| `runtime` | 11 | the recompiler runtime's on the Mac: here the nine file functions go to `rc_file_*` through the layer, and `setjmp` and `longjmp` are glibc's | libSystem 11 |

`check_patch_sites.py` reads each site's whole function as the recompiler does (its discovery, which follows a switch's
table, with the target's edits and mid points in), because whether a branch lands inside the covered bytes can't be told
from the bytes at the site. Of the 371 sites a jump can't be written at five, all of the Seven-String mod's (`seven_s3`,
`seven_pubwu`, `seven_pubgb`, `seven_tu_ret`, `seven_al1`), mid points, which get a breakpoint; a hook point or the
moved start marked so would stop the build (`gen_mids.py`), as the program has no other way to write one; a jump can be
written at all 153 longer edits. A branch of an edit's new instructions from its range's end on goes to the game's code
there, as the translator takes it ([the targets' rule](../../tools/targets/README.md#edits-and-mid-points), which
`test_targets.py` checks). The tables hold addresses and counts, none of the game's bytes. The build makes the mid
points' and the edits' tables of the program from them and the Mac tables (`gen_mids.py`, `gen_edits.py`).

## Runtime

`linux/src`, against the recompiler's own headers (the runtime's `rc.h`, `rc_abi.h`, `rc_rt.h`, `rc_hook.h` and
`rc_mid.h`, the overrides' `rc_ov.h`, and `rc_mod.h`, which a mod includes), which compile on Linux as they are:

- **The loader** (`loader.c`, after `shims/game/harness/rsimage.c`): the image mapped at its own address,
  0x100000000, with `MAP_FIXED_NOREPLACE`. Nothing is rebased: the image is there or the run stops (exit status 1).
  Each segment gets the protection the file asks, and is writable as well for the start, when the program writes its
  patches into the game's code and the mods their edits. Once those are done (after the mid points), the game's code
  is read and run only for the rest of the run, as on the Mac (`rsl_protect_image`): the pages of a section of
  instructions (`__TEXT`'s `__text`, `__stubs` and `__stub_helper`) are read-execute, and every other page of a
  segment the file runs is read-write and not run: the constants and strings among the code's, which a mod may write
  as the game runs as it may where the image is translated data (rearmed-mods' Non-Stop Play timer does), the header,
  the unwind tables and `__LINKEDIT`, which the decrypted file maps executable. No page of the image is both written
  and run; `__DATA` is as before. dyld's bind opcodes are run, and the image's `__eh_frame` is registered with the
  unwinder the host's libstdc++ throws through (libgcc's `__register_frame`, looked up at run time). Before the
  image's binds, the game's own Bink library, when it is beside the image, is loaded the same way with what a library
  needs more: mapped where there is room (its file puts it at 0), its pointers rebased (dyld's rebase opcodes), its
  exports read from its symbol table, and its segments given exactly the file's protections, as nothing writes into it
  ([Video](#video-bink)).
- **The imports** (`imports.c`): an import is the Darwin layer's where it has one; else, for a `same` row, the host's
  own (looked up across the process, with `libm.so.6`, `libstdc++.so.6` and `libgcc_s.so.1` loaded first); else, for a
  `shim` row, the library of its name beside the program (`libsteam_api.so`; `libRSOpenGL.so` for OpenGL; `libCg.so`);
  else, for a `game` row, the function RAD's Bink library exports. RAD's library's own imports are answered from the
  same table in the same way, and the report counts its imports apart from the image's. Every other import gets an
  address of its own in a region with no access: its first call, or read for an object, stops the run with its name,
  its class, where it was called from and in which initializer (exit status 3). A name the table lacks is never bound
  by accident.
- **The runtime where nothing is translated** (`direct.c`): `rc_slide` is 0 for the whole run, so an image address is
  the address; `rc_call_guest` and its forms are calls with the argument registers loaded (six integer, eight SSE, the
  rest on the stack); `ov_vcall_n` is a call through the object's vtable; the adapters between game functions and
  native ones (`ov_native_vtable`, `ov_fn`, `ov_alias_add`) do nothing, as the game can call a native function already.
  `__Znwm` and `__ZdlPv`, the C++ allocator as Mach-O names it in the fixes' sources, forward to the host's.
- **Patches** (`patch.c`). The first five bytes of a function become a jump to a stub in a region just past the image,
  within reach of a 32-bit displacement both ways:
  - An **override** (`rc_ov.h`) takes the function's place: the stub puts the CPU's registers into an `rc_ctx` (whose
    layout a static assertion holds to the stub's offsets), calls the native function and returns `rax`, `rdx`, `xmm0`
    and `xmm1` to the game's caller. None of the function's instructions run.
  - A **hook point** (`rc_hook.h`) makes the same context and calls the runtime's own `rc_hook_call`, whose `orig`
    runs the function from the context: the argument registers loaded, eight words of stack arguments copied, the
    instructions the jump covered moved behind the stubs, then a jump to the rest.
  - A **mid point** (`rc_mid.h`) steps over the 128 bytes below the stack pointer a function may use, saves the flags
    and every register (`xmm0` to `xmm15` included), calls the runtime's own `rc_mid_call`, takes them back, and goes
    on to the moved instruction or to the continuation a hook chose. A continuation that lands among covered
    instructions goes to their moved copy. Only a point that has a hook when the mods have loaded is written, so a
    hook is added in a mod's constructor (`rc_mid.h` says so for every edition): one asked for later is refused with
    a log line (`rsl_install_mids` tells the runtime's `rc_mid_add_name` the points are written, `rc_mids_fix`), where
    a translated point, which reads its hooks each time, would take it.
  - An **edit group** (`rc_edit_enable`, wrapping the runtime's own check) is written when a mod switches it on, from the
    highest address down: bytes in place, or new instructions that fit the range padded with no-ops; longer ones go to
    a stub, corrected for where they are, and the range becomes a jump to them, covering the instructions after it too
    when the range is under five bytes. The game's bytes are checked against the edit's check, and the program's own
    reading of what a jump covers against `patch-edits.tsv`; if one edit of a group can't be written, those written
    are taken back and the group is refused, as on a game that hasn't got it. The built-in fixes are part of the
    program, and their constructors run before the image is mapped: a group they ask for is taken as on and written
    with the hook points (`rsl_install_edits`). If that fails the group is off again, with a line, and the fix finds it
    so (`rc_edit_is_on`).
  - **Moving instructions** is the risk. The mover reads the kinds a function starts with or a point sits at (pushes,
    moves, arithmetic, compares, calls, branches, some SSE), corrects a displacement from the instruction pointer and a
    branch's or call's distance, gives a short branch its long form, and refuses anything else with a line naming the
    site. Where `patch-sites.tsv` or `patch-edits.tsv` says no jump can be written (five mid points, no hook point and
    no edit, [Per-game tables](#per-game-tables)), the site gets a breakpoint (`int3`), whose signal handler goes on at
    the stub with every register as it was; it costs a signal each time it is reached.
  - **Once the start's writes are done** (`rsl_protect_code`, which `main.c` calls after the mid points) the stubs are
    read and run only, as the game's code is, and nothing more is written into either: a write asked for after is
    refused with a log line. None is asked: an edit group and a mid point's hook are a mod's constructor's, and the
    hook points and overrides are written before.
- **Runtime files compiled as they are**: `rc_hook.c` and `rc_mid.c` (at `-O0`: gcc reads a weak constant default
  where it is used, and the tables would be empty), `rc_mods.c`, `rc_file.c` and the target's `rc_target.c`.
- **Faults and switches.** A fault in the game's code is reported with its address; one outside it with its library
  and function (exit status 4). Either way the report goes on with the thread's name, the registers, the return
  address a call to where no code is left behind (a function pointer gone bad: the fault's address is then in no
  library), the return addresses up the chain of frame pointers, which the game's code keeps in every function, the
  words around the stack pointer, and every return address on the stack after a call, for when the frame pointers
  are lost (a stack written over, or a library that uses rbp for something else). The report is made on the stack
  and written as it is, with nothing taken from `malloc`, whose lock a fault in it may leave held; one that waits all
  the same (on the loader's lock that another thread holds, or on a full pipe) is cut short after five seconds by
  SIGALRM, which ends the process.
  `--count` puts a counter in front of every called import and lists the calls;
  `--survey` (with `--boot`) notes a function with no answer, returns 0 and goes on, to list what a stage asks for;
  `--no-overrides` leaves every game function as it is. Only an image of the game's size is patched, so the tests'
  made-up images run plain. The switches and exit statuses are listed at the top of `linux/src/main.c`.

## Platform

`linux/darwin` is the Darwin layer: the functions and objects that answer the game's `adapt`, `emulate`, `layer` and
`refuse` imports and its eleven `runtime` ones (the nine file functions, `setjmp` and `longjmp`, in `dw_file.c`), each
registered under its import's name where it is defined (`DW_FUNCTION`, `DW_DATA`), gathered by the linker. `[darwin]`
lines on standard error say what it refused or didn't know (`RS_DARWIN_LOG=0` silences them).

- **The C library's differences** (`dw.c`, `dw_errno.c`, `dw_rune.c`, `dw_file.c`, `dw_libc.c`): the stack guard,
  the three standard streams, the task port; Darwin's `errno`, kept per thread, the host's moved into it and its
  numbers translated at each look; the rune table and the C locale; `open`'s flags, Darwin's `struct stat` and
  `struct dirent`, `fcntl`, `poll`, `select`, `sem_open`; `__bzero`, `memset_pattern16`, `__exp10`; `strncpy`, which
  copies before it pads, as macOS's: the game copies a path over itself with it, and glibc's, in 2.35 on a processor
  without AVX2 (and on arm64), garbled the path, so a model never loaded and the game's boot never finished;
  `memcpy` and `__memcpy_chk` as `memmove`, as macOS's are: the game moves a wide string forward over itself, which
  glibc's arm64 `memcpy` ends 4 bytes wrong (x86-64's gave it whole in every version tried).
- **Memory as macOS hands it out** (`dw_libc.c`): `malloc`, what `realloc` grows a block by, `operator new` (its
  nothrow form too) and `new[]` come back zeroed up to 32 KiB, as macOS's allocator gives a block back (it zeroes a
  small block when it is freed); `calloc`, `free` and the larger blocks are the host's. The game reads memory it never
  wrote, which on the Mac is zero: with glibc's leftovers in it, the main menu's room faded in from white or black
  ([LOG.md](LOG.md), 2026-12-10).
- **Names in any letter case.** The game lower-cases the paths it builds, which macOS's file system forgives. The
  layer's `dw_path` finds a path that is not there as written by looking for each missing part under another case.
  Every import that takes a path goes through it: `open`, `fopen`, `stat` and `opendir`, and the calls that change
  a folder, `mkdir`, `rename`, `unlink`, `remove` (and `chdir`). A part that is there in no case stays as written, so
  a new folder or a file's new name keeps its own case in the folder found for it; a new name that is there in
  another case is that one, as on the Mac (`mkdir` says it exists, `rename` replaces it), never a second name beside
  it. Of two names in one folder that differ only in case, the first in byte order is found (`Song_p.psarc` before
  `song_p.psarc`), whatever order the folder lists them in.
- **Threads** (`dw_pthread.c`): Darwin's static initializers made on first use, Darwin's error numbers, scheduling
  accepted and not applied, a stack size taken as Darwin takes it (8 KB and up, which glibc's arm64 refuses below
  128 KB) and a stack of 1 MB at the least, and joining or detaching a handle of 0 answered `ESRCH`, as
  on macOS.
- **Mach and the machine** (`dw_mach.c`, `dw_sysctl.c`): `mach_absolute_time` in nanoseconds with a timebase of 1/1,
  semaphores, the port type, the `OSAtomic` calls; `sysctl` for the fourteen names and the one numbered question the
  game asks, answered as an Intel Mac, which is what the game's code was written against.
- **CoreFoundation and the displays** (`dw_cf.c`, `dw_display.c`): strings (the image's own constant strings among
  them), arrays, UUIDs, the locale; one display whose modes the shell gives; IOKit's registry, answering that there is
  no Ethernet interface.
- **Accelerate and simd** (`dw_accelerate.c`, `dw_simd.c`): vDSP's `vDSP_fft_zop` with vDSP's scaling, which the
  note detection and the tuner run, done by PFFFT (`linux/third_party/pffft`, unchanged: SSE, one setup a size for
  the run, the split-complex data copied in and out through a buffer of the thread's; a radix-2 transform of the
  layer's own below PFFFT's 16 points); `vcosf` and `vpowf`, by glibc's vector functions (libmvec); and simd's 4 x 4
  identity and inverse (`__invert_f4`). The same files build for arm64 (not released): PFFFT's NEON form, and
  `vcosf` and `vpowf` four calls of `cosf` and `powf`, as arm64's glibc has libmvec's from 2.38 alone.
- **The network** (`dw_net.c`): the game's fifteen socket and name imports, refused as on a machine with no network,
  without calling the host's ([Online services](#online-services)).
- **The audio devices and graph** (`dw_audio.c`): [Audio](#audio).

`linux/compat` has headers with the macOS names the shared sources include (CoreAudio, OpenGL and CGL, Mach's clock,
`mach-o/dyld.h`, `os/lock.h`, `os/workgroup.h`, `sys/sysctl.h`, `copyfile.h`, `removefile.h`, `xlocale.h`), `compat.c`
with the macOS functions they call (`copyfile`, `removefile`, `_NSGetExecutablePath`, `sysctl` for the boot time,
`sysctlbyname` for the open-file limit), and `rs_linux.h`, included first in every shared file built here (`-include`):
it sends a `dlopen` of `OpenGL.framework` to `libRSSystemGL.so` beside the library that asks, has a `dlsym` of the whole
process ask `libRSOpenGL.so` too (on Linux a library's names are not every library's), and gives Darwin's nanosecond
clock call ([Renderer](#renderer)). `_NSGetExecutablePath` answers the game's own program in the game's folder
(`<game>/Rocksmith2014.app/Contents/MacOS/Rocksmith2014`, which `main.c` sets as `RS_MAC_EXECUTABLE`), so a library that
finds the game by the program's place finds it.

The shell stands on the Mac shell's C half (`shims/platform/src`: `rsp_engine.c`, `rsp_logic.c`, `rsp_paths.c`,
`rsp_config.c`, `rsp_overlay.c`) and the app's seam (`tools/ws7/recomp/app/seam_platform.c`), compiled as they are, with
`linux/src/shell.c` in the place of the Cocoa half. The engine sits behind the same function-pointer hooks as on the
Mac, and the seam's calls into `GameBootstrap` and `GameFrame` are plain calls. The game's folder is the copy in
`<home>/game`, given with `--run`.

The engine's own Objective-C (the clipboard's text, the alert `MessageBox`, a folder's listing for Gamebryo's shader
libraries; [ARM64.md](ARM64.md#objective-c-libobjc-foundation-appkit-62)) has no native replacement in this build: the
Objective-C imports are `stub` rows, so a call would stop the run naming the import. Which of the three play reaches:
not checked.

The start (`rs_install.py`'s `prepare` and `run`, the Mac launcher's work in Python) checks the copy is complete, links
`static.psarc` to the title logo or the original, keeps the game's `Rocksmith.ini` offline
([Online services](#online-services)), reads `settings.env` and `options.env` (a value in the environment wins), passes
the copy's `steam.env`, seeds the offline Steam saves once, removes any stored credentials (`crd`) from them, remakes
the menu overlay when its tool or the number of players has changed, holds one game at a time (a lock on `logs/running.lock`, taken before all this, which the game's process
keeps), writes the game's output to `logs/last-run.log` (the run before's kept as `previous-run.log`), and then
replaces itself with `rs-rearmed --image <home>/image/Rocksmith2014_x64_decrypted --run <home>/game`. With
`RS_METAL_HUD=1` it starts the game under MangoHud (`mangohud --dlsym`) where MangoHud is installed; with NVIDIA's
driver (`/proc/driver/nvidia/version`) without the GPU's readings, `MANGOHUD_CONFIG=read_cfg,gpu_stats=0`, unless
`MANGOHUD_CONFIG` is set: MangoHud's reading of an NVIDIA GPU (NVML) at each of its samples made the picture hitch
once a second.

### Screen and window

`linux/src/shell.c`, on SDL 3:

- **The window and context.** SDL is made to use EGL on X11 and Wayland alike (`SDL_HINT_VIDEO_FORCE_EGL`), with the
  application id `rs-rearmed`. The context is a compatibility one (the game's stream has the alpha test and fixed
  function calls), RGBA 8 bits, depth 24, stencil 8. The window is "Rocksmith 2014 (RS Re-ARMed)", 1280 x 720 unless
  `--size` says otherwise, resizable, and at least 800 x 600, a smaller size asked for made that one. A line in the log
  names the graphics card, the driver, its OpenGL version and the window system. The display's modes (each size once,
  from 800 x 600) are the renderer's list of resolutions (`dw_display_set_modes`).
- **One thread** makes the context, starts the game and runs its frames; the Mac has a render thread of its own.
- **Full screen.** The window follows the engine's own setting, which it reads from `Rocksmith.ini`; F11 and
  Alt+Enter turn it over and are not passed to the game; the desktop's own way into and out of full screen is told to
  the engine. `RS_FULLSCREEN=0` or `1` forces a window or full screen at the start. A scripted run (`--frames` or
  `--size`) starts as a window.
- **The window's shape.** Any shape, the game following it, as on the Mac; `RS_WINDOW_ANY_SHAPE=0` keeps it at 16:9.
- **The frame rate.** The swap waits for the display (interval 1) unless the game's vertical sync is off or `RS_FPS`
  fixes a rate on a clock of the shell's own (`rsp_fps_wait`, the shared `rsp_fps.h`). Where a swap doesn't wait (no
  display, a compositor that doesn't hold it, the game's vertical sync off), the loop keeps to the display's refresh
  rate itself, 60 where the display doesn't say.
- **Full resolution.** `RS_METAL_RETINA=1` asks SDL for every pixel of a scaled desktop's screen
  (`SDL_WINDOW_HIGH_PIXEL_DENSITY`): the engine is told the window's size in pixels and the pointer's points are turned
  into them. Off, the desktop enlarges the game's points.
- **The render scale** (`RS_METAL_SCALE`, 50 to 200, the shared `rsp_scale.h`; `linux/src/upscale.c`). Below 100 the game
  draws into the bottom left of the back buffer and the shell scales that up to the window with a Catmull-Rom filter
  in nine bilinear taps (`RS_METAL_UPSCALE=0`: bilinear). Above 100 the game's framebuffer 0 is a texture of that size
  (libRSSystemGL's `rs_system_gl_screen`), which the shell scales down in linear light with the Mac's filter
  (`rsm_downscale_fs`). On the Bazzite PC's Radeon at 1920 x 1080, in the Tone Designer at 60 frames a second, the GPU
  was busy 36% of the time at 100%, 72% at 150% and 99% at 200% ([LOG.md](LOG.md), 2026-11-29).
- **Sharpening** (`RS_METAL_SHARPEN`, 0 to 100), after any scaling, with the Mac's filter (`rsm_sharpen_fs`).
- **Low-latency presentation** (`RS_METAL_DRAWABLES=2`, with vertical sync): after each swap the shell waits for the
  GPU to finish that frame, so none is queued behind the one on its way to the screen.
- **Multithreaded GL Engine** (`RS_GL_MTENGINE=1`): Mesa's own thread for the OpenGL calls (`mesa_glthread`).
- **A frame**: a black clear (colour, depth and stencil, through the game's OpenGL, as the Mac's `drawView` starts each
  frame), the game's frame, the render scale's pass, sharpening, the mods' overlay, a mod's colour grade, a test's
  picture (`--picture`), the swap, the low-latency wait. Sharpening, low latency, MSAA and texture filtering change at
  once from Adv Display Settings (`rsp_live_switch` in `direct.c`); the others are read as the program starts.
- **The pointer** hides when it rests and comes back when it moves, as on the Mac (`rsp_cursor_policy`).
- **The screen saver**: the shell sets nothing for it and leaves it to SDL. Whether the screen saver and display
  sleep stay off while the game is open: not checked.

**Learn & Play's window** (not released) is SDL 3's too (`linux/lp/lp_window.c`), the counterpart of the Mac's
`lp_window.m`, with its switches, modes and log lines. The game's own thread draws and presents. The Direct3D 9 layer
draws into a framebuffer whose colour is a texture (`rs_gfx_create_current`, over the window's context), and Present
fits it to the window, letterboxed (`lp_letterbox`), through this program's passes: the render scale's filters,
sharpening and a mod's colour grade. EGL lets a context be current on one thread at a time, so the layer hands the
window's one context over (`linux/lp/d3d9_ctx_egl.c`): the presenting thread keeps it, another thread that calls the
device takes it for the call, and a thread lets it go before a Win32 wait (`LP_GL_LOG=1` logs the hand-overs).
A dynamic buffer's upload at a draw is written without waiting for the GPU where the game's locks allow it and Mesa
runs no thread of its own for OpenGL ([Learn & Play's design](../windows/DESIGN.md#direct3d-9); `LP_D3D9_UNSYNC=0` and
`=1` decide it).
Alt+Enter is the Mac's Control-Command-F; F11 is the game's own. A resize that holds for 300 ms becomes the game's
resolution, any shape. An Exclusive Fullscreen resolution that isn't a display mode at the render scale becomes the
desktop's, as on the Mac ([Learn & Play design](../windows/DESIGN.md#screen-and-window)). `RS_GL_SNAPSHOT_DIR`'s
pictures are PPM.

Its start (`lp_main.c`, with `linux/lp/lp_host.c`) has this program's order: the home (`learn-play/`), the network
guard and its system-call filter, the sound ([Audio](#audio)), and mods only with the filter in force. `rs_lp.py`
keeps its output in `learn-play/logs/last-run.log` as the Mac game's start does, on a terminal as well; on the Mac
the app keeps its own, and only where it has no terminal.
`linux/lp/lp.mk` builds all of it but the game into one object, `lp-host.o`, which the AppImage carries for the setup
to link with the translated game (`lp-link.sh`, with ALSA's library; the sound servers' modules are found beside the
program, as this program's are). zlib-ng is in it too, for the game's `compress2` ([Learn & Play
design](../windows/DESIGN.md#libraries)).

## Renderer

The game draws OpenGL 2.1 with Cg programs (Gamebryo) and GLSL 1.20 (Scaleform). Everything goes through `libRSOpenGL`
(`shims/opengl`, built as `libRSOpenGL.so`) on its OpenGL backend: `main.c` sets `RS_GL_BACKEND=gl`, as Metal is the
Mac's alone. The layers and what the game needs from GL are [METAL.md](../mac/METAL.md#layers)'s.

- **`libRSSystemGL.so`** (`linux/gl/system_gl.c`) is the system's OpenGL as that backend expects Apple's framework to
  be; `rs_linux.h` sends `libRSOpenGL`'s `dlopen` of `OpenGL.framework` to it. It answers CGL over EGL (an offscreen
  context is an EGL context on Mesa's surfaceless display; the current context is whatever EGL context is current, the
  shell's included), reports Apple's legacy identity (version 2.1, GLSL 1.20, the extension list the Metal core
  answers, with the ARB assembly programs where the driver has them) and Apple's names for vertex array objects. Its
  forwarder for each name of `libRSOpenGL`'s table finds the function once (`libOpenGL.so.0`, else `libGL.so.1`, then
  `eglGetProcAddress`, then the name without an ARB or EXT ending), since libglvnd does not export every older alias.
  The table is made by the Mac build's generator (`shims/opengl/tools/gen-gl-api.py`) from Khronos's headers as Mesa
  installs them, put in the form it reads by `linux/gl/khronos_headers.py`; `linux/gl/gen_system_gl.py` writes the
  forwarders. Played on Mesa (AMD's graphics: the Bazzite PC and the Steam Deck; Intel's: the Ubuntu PC's HD Graphics
  4600) and on NVIDIA's own driver (the Arch desktop).
- **The picture's options** that are the Metal renderer's on the Mac (`linux/gl/picture_gl.c`, in the same library):
  anisotropic filtering of the textures the game filters between mipmaps (`RS_METAL_ANISO`, 1 to 16, default 16), and
  MSAA on the game's 3D picture (`RS_METAL_MSAA`: 2, 4 or 8 through a multisampled twin of each framebuffer, resolved
  into the game's own textures; 1, off, is the default here, where the Mac's is 4, for the cost on a GPU in the
  processor). Learn & Play's too (not released): its Direct3D 9 layer has one framebuffer, whose attachments it changes
  for each target, and a depth that is a renderbuffer, so a pass there begins at `glCheckFramebufferStatus`, once they
  are in place, and the render size is its back buffer's (`rs_system_gl_back_buffer`). Supersampling's framebuffer 0 is here too. `RS_GL_FBO_LOG=1` logs the framebuffers the game makes.
  A draw that samples the texture it draws into (the tuner blurs its peg's glow in place that way, twice a frame)
  has a texture barrier before it, where the Metal core samples a copy: OpenGL leaves such a draw undefined, and a
  driver that keeps a pass in tile memory (Mesa's asahi on an Apple M1) gives it the texture as the pass before left
  it. The bound framebuffer's colour texture counts, attached whole, on the `GL_TEXTURE_2D` of a unit the draw
  samples, as the Metal core counts only the units its program samples: a GLSL program's samplers, an ARB fragment
  program's `texture[N]`, or fixed function's units with `GL_TEXTURE_2D` on (every unit, where that isn't known). A
  target merely left bound on another unit, as Learn & Play leaves one, is no such draw: a barrier before each of
  those took its menus on a Raspberry Pi 5 from about 31 frames a second to 5.
- **The Cg shim** (`shims/cg`, built as `libCg.so`) runs on its `arb` backend, the default on OpenGL: the game's ARB
  programs go to the driver's own (`RS_CG_BACKEND=glsl` translates them to GLSL instead). `main.c` turns the Cg
  library's pair cache off (`RS_CG_PAIR_CACHE=0`), as its default is in the Mac's `~/Library`. The program loads it
  with its own libraries first (`RTLD_DEEPBIND`, `linux/src/imports.c`), so its OpenGL calls reach `libRSOpenGL`, as
  the Mac's two-level names bind them, and not the system's `libGL`, which the program has for the overlay: a bind
  of the Cg library's that passed the renderer by left its record of what is bound behind.
- **The render API for mods** (`shims/include/rs_render.h`, [METAL.md](../mac/METAL.md#render-api-shimsincluders_renderh);
  `linux/gl/render_gl.c`, in the same library): the Metal core's rules on OpenGL, so rearmed-mods' note and highway
  colours run here. An upload of level 0 of a 2D texture (`glTexImage2D`, `glCompressedTexImage2D`, a
  `glTexSubImage2D` of the whole level) finds its rule by size and by the hash of the same bytes, with the same
  function (`shims/opengl/src/rs_hash.h`), so the hashes a mod lists for the Mac edition are this edition's
  (`rc_target()` is `mac-x64`). A draw (`glDrawArrays`, `glDrawElements` and the instanced forms the game calls) with
  a rule's texture bound to a unit is skipped when the rule hides it; with the mod's pixels, a texture of the
  library's own that holds them is bound to that unit for the draw, sampled with the filter and wrap the game gave
  its texture on one level, and the game's binding and active unit are put back after. Pixels a mod gives from any
  thread are made into that texture at the next such draw, with the client's pixel-store state and the unpack
  buffer's binding kept. A draw with no rule's texture bound costs one test, as does an upload with no rule made.
  Unlike the Metal core, which knows the units a draw's program samples, every unit counts here: a hidden texture
  left bound to a unit the program doesn't sample hides the draw too. libRSOpenGL's `rs_render_*` take these
  (`rs_system_gl_render_*`) on its OpenGL backend, and the program offers them to the mods, as the renderer's
  library is loaded to itself here (`linux/src/imports.c`). The texture log is the Metal core's
  (`RS_GL_TEX_LOG`, `RS_GL_TEX_DUMP`, `RS_GL_TEX_MARK`), with the seconds since the start in its lines where the Mac's
  have the frame, and without its kinds of draw (`<file>.draws`).
- Not here: Metal's shader preparation.

### Shader corpus

Not applicable: the corpus and its warm-up are for Metal ([METAL.md](../mac/METAL.md#shader-translation)). On OpenGL the
driver compiles the game's programs as it loads them.

## Libraries

The game's statically linked libraries (zlib, libpng, libjpeg, Lua, its crypto, `efd`, the DSP code) run as the
original's, as nothing is translated, but for two, taken for speed. Its zlib is answered by the Mac app's `zlib`
override module, all eight functions, over zlib-ng (`linux/zlib/build-zlib-ng.sh`: 2.3.3, downloaded and checked,
static, its SIMD chosen as it runs; its names are `rs_z_*` and are not offered to the libraries in the process, so the
system's libz, which Mesa and SDL load, is never met). The AES of its crypto is four functions of the `crypto` module (a
block either way, and Crypto++'s CTR and CFB decryption: the songs' files and the archives' tables) on the processor's
AES instructions (`shims/game/src/crypto_aes.c`, the reference algorithm where there are none). The game's own zlib 1.2
and Crypto++ are x86-64 code already, but with no SIMD and no AES-NI. The other rewrites (`png`, `jpeg`, `lua`, `efd`,
`dsp`, the DSA check and the key unpacker of `crypto`) would put native code in the place of native code, and are not
applied. `linux/test/crypto_test.c` holds the two against the game's own ([TESTING.md](TESTING.md)). The game's C++
library is the system's GNU libstdc++ (91 of the 93 imports of `libstdc++.6.dylib` are `same` rows), as the Mac app
takes Apple's copy of it; `shims/libstdcxx`, the Mac's link stub, is not used, nor is `shims/libstdcxx/gnu`, the GNU
names libc++ lacks, which the iPhone and iPad app links: here the system's GNU libstdc++ is that library. The
differential harness (`shims/game/harness`) is the Mac's ([TESTING.md](../mac/TESTING.md)).

## Audio

The game's Wwise engine and its guitar input talk to CoreAudio. Here `linux/darwin/dw_audio.c` is CoreAudio's device
model and the audio graph, over a sound system, and the parts of the Mac's `audio` override module that are not the
Mac's alone are compiled as they are:

- **Output.** One output device, stereo at 48,000 Hz. The game's graph is kept as it made it, and its callbacks are
  called on the backend's thread for each buffer, their sound summed and played. The buffer is the game's, 256 frames
  (`RS_AUDIO_FRAMES`, 32 to 4096, at most half the game's ring: 128 at `LatencyBuffer=1`). Without a backend
  (`RS_AUDIO=silent`, or a build without ALSA) a silent clock calls the graph and drops the sound.
- **The sound system** (`linux/src/audio_select.c`): `RS_AUDIO_BACKEND` (`pipewire`, `jack`, `pulse`, `alsa`, `auto`),
  else the first that answers of PipeWire, JACK and PulseAudio, else ALSA itself. Each server's backend is a module
  beside the program (`libRSAudioPipeWire.so`, `libRSAudioJack.so`, `libRSAudioPulse.so`), linked to that server's
  library alone, so a system without the library still starts the game. On PipeWire the output stream asks for the
  game's buffer as its latency and each input is a capture stream of its own; JACK's client runs at 48,000 Hz or is
  passed over, and reads the sound cards JACK hasn't got through ALSA beside it; PulseAudio has a playback stream that
  the server is to ask for 128 frames at a time (the game's buffer where that is smaller), with four of those as its
  latency (two of the game's buffers where that is more), so that it asks evenly, and a record stream per input.
  PulseAudio can still ask for several of the game's buffers at once, so with it the engine renders when the output asks
  (below), and its inputs are handed over as the output asks (below).
- **Exclusive mode** (`RS_AUDIO_EXCLUSIVE=1`, or `ExclusiveMode=1` in `Rocksmith.ini`; `linux/src/audio_exclusive.c`): the
  game's sound cards opened through ALSA for it alone, over whichever server answered, taken from the desktop by
  D-Bus device reservation and given back when the game ends. The output card is `RS_AUDIO_EXCLUSIVE_OUTPUT` (a card,
  and one of its outputs after a comma), else the interface the game has as an input, else the first that isn't a
  display's. Its device is 0 unless named; a card without one (a graphics card's sound, an output per HDMI or
  DisplayPort connector) plays on the one its jack control says a monitor is connected to (`HDMI/DP,pcm=N Jack`). The
  installer lists the outputs from `/proc/asound`, with each monitor's name from its ELD (`rs_settings.alsa_outputs`).
- **Real-time threads** (`linux/src/audio_common.c`, `audio_glue.c`). The Wwise engine's thread (`ak_lengine_thread`,
  as it starts; `RS_AUDIO_RT=0` leaves it ordinary), the ALSA backend's threads and PulseAudio's stream thread ask for
  round-robin scheduling: from the scheduler where the user may ask it, else from the desktop's portal, else from
  RTKit, as PipeWire does. RTKit asks for a limit on how long a real-time thread runs without a pause, 200 ms
  (`RLIMIT_RTTIME`), past which the kernel ends the whole program with SIGKILL and nothing in the log. So its soft half,
  150 ms, is a warning (SIGXCPU): on it each thread made real-time, and the one that ran on, is an ordinary thread at
  once, the log names that thread (`rs-wwise`, `rs-alsa-output`, `rs-alsa-input`), and five seconds later they are
  real-time again; after five warnings in a run they stay ordinary. A new profile's first sign-in keeps the Wwise thread
  busy that long on a slower PC.
- **Input buffers.** The Mac's `audio_in.c` and `audio_ring.c`, compiled as they are: stale guitar audio dropped
  (`RS_AUDIO_INPUT_TRIM`), with a fade after a trim; the lean queue (`RS_AUDIO_INPUT_LEAN=1`, off by default), which
  keeps no spare slot, takes it back after eight reads that wait for nothing, and gives it up again once half a minute
  has passed with it full at every block's read (a miss in the ten seconds after takes it back, and doubles the wait);
  and where the input comes in pieces larger than a slot, as PipeWire's do at a quantum above 128 frames
  (`rs_audio_input_burst_frames`), room for the rest of such a piece beside the spare slot (the lean queue keeps none
  for PipeWire's pieces of two slots, `rs_audio_input_burst_in_step`). Where the input is handed over as the output asks
  (below, `rs_audio_input_handed`) the queue keeps what a block reads and no more, and the lean queue has nothing to
  do. Two overrides put them in the game: `input_queue_read` and `ak_sink_ring_init`.
- **The hand-over** (`linux/darwin/dw_audio.c`). Where a backend's inputs come apart from its output, on a thread or a
  clock of their own (PulseAudio's, whose server times the input's pieces and the output's requests apart; ALSA's and
  exclusive mode's, a thread for each card), the layer keeps what an input captures, as the game is to hear it, in a
  ring of its own (0.68 s), and hands it to the game on the output's thread before the engine renders: a buffer of
  the input's for each buffer's worth the output asks for. The engine then finds in the queue what a block reads each
  time, where through PulseAudio on a Linux Mint PC it had found a slot missing or one over by turns, and trimmed and
  ran empty from a few times to thousands of times in two minutes, by the start. The hand-over starts from two
  buffers kept, fading in; a buffer short is made of the last one, played back and forth, and a second in a row fades
  to silence and starts again; buffers that go unneeded through two windows of two seconds (the input's clock faster
  than the output's) are given up with a crossfade, and a buffer short soon after doubles that wait; more than twelve
  kept skips to the newest two. The game's I/O function, and a mod's hook on `si_io`, are then called on the output's
  thread. PipeWire's graph and JACK's cycle run the input and the output together, and their inputs are handed over
  as captured, JACK's cable read through ALSA beside it too for now ([PLAN.md](PLAN.md#next-work)).
- **The engine's thread** (`ak_lengine_thread`, the module's third function, Linux's own in `linux/src/audio_glue.c`:
  the Mac's runs it in the output device's workgroup). As the game has it, it renders what the output's ring has room
  for and waits for the output to take some. With `RS_AUDIO_ONE_CALLBACK=1` (off by default, on with the installer's
  Steady latency for USB audio, and with PulseAudio, whose backend sets `render_when_asked`, as its server can ask for
  more of the game's buffers at once than the ring holds) the output's own callback asks the thread for the render
  instead, whatever the backend, just before the game's sink reads the ring (`dw_audio_before_render`,
  `linux/darwin/dw_audio.c`): a block is made when it is needed, with the input that has come by then, not a period
  ahead. The callback waits for it three quarters of its period at most, and does not ask while a render is still
  going, so a slow render (31 ms at a song's start on a Steam Deck) costs the output a period or a few of the game's
  sound and not the sound server's cycle, with every other stream and the input in it. Asked and answered through two
  counters and a futex each way; the render stays on the one thread, as Wwise's ring has one writer. With
  `RS_AUDIO_LOG=1` the log has each five seconds' renders and their time, and how many the output went on without
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)).
- **The list of inputs, the channel and the gain.** `shims/coreaudio/rs_audio_input.c`, the Mac app's policy, compiled as
  it is: the Real Tone Cable first, each channel of an interface (a device that plays and records) an input of its
  own, then the rest, ten at most; `guitar-input.ini` in the home folder or `RS_AUDIO_INPUT_CHANNEL` for one channel;
  `RS_AUDIO_INPUT=0` lists the devices as they are. The layer hands the game's input the entry's one channel with the
  gain applied, kept within -1 and 1, so the game's I/O function (the hook point `si_io`) and a mod's hook on it get
  that buffer, as on the Mac ([Mac design](../mac/DESIGN.md#audio)). The device list of Microphone and Direct
  Connect has no Real Tone Cable, by the Mac's built-in fix on the hook point `input_list`.
- **An input's level.** The cable's level is its ALSA capture control, the game's level being the control's place in
  its range (`linux/src/audio_alsa.c`). The level the game last set is put back there at each start of the cable's
  capture: a cable put back has the level its sound server keeps for the card (which, in exclusive mode, never saw the
  game's), and the game sets none when it opens the cable again. Any other input's is a gain of the layer's: 0.375, where the game starts a
  device, is unity, and 1 is +24 dB; a level saved before counts once calibration has run (`input-level-calibrated` in
  the home folder). `RS_AUDIO_INPUT_LEVEL=0` applies none.
- **Devices that come and go.** The backend counts its changes; a watcher looks a few times a second and calls the
  game's listeners when the list differs from the one it last told. One listing at a time. An input gone has its capture
  stopped there, and the game's calls on it are answered as Core Audio answers for a device that isn't there (`'!dev'`),
  the one failure the game's close of an input counts as done. Each input's UID is one string while it is listed or the
  game has it open, as the game's device scan tells devices apart by the string's pointer (`RS_AUDIO_STABLE_UIDS`, as on
  the Mac, which keeps one for each UID for the whole run); one put back after the game closed it gets a new one, so a
  device that failed to open is tried again. The watcher keeps the inputs the game has started running, as a Mac's
  devices run on their own: one put back before the game looked at its list again (once a second at most) has its
  capture started again, as does one whose capture ended on its own (the backend's `capture_ended`); and the game's
  start of an input never fails while it is listed, as a failed start would leave the game's input half open for the
  rest of the run. A capture that can't be started, or that ends within 2 s of its start (a stream refused once
  connected), is tried again after 2 s, then twice as long each time up to 30 s, with the other entries of its device;
  one put back is tried at once. The game is told of each change once more 1.5 s on: it clears its mark of a change
  only once it has looked at its list, so a change told while it looks would be lost. In exclusive mode a card's device
  whose input stops on its own leaves the list until its reader has stopped, and the card goes back to the server (one
  that stops within 2 s of its opening is opened again after 2 s, then less often); an input is read from its own
  device of its card (a laptop's two microphones are two devices), one reader for all the entries of that device, and
  one of a card the game holds never goes through the server, which has none of it. In exclusive mode, inputs the
  server makes of a part of one device's channels (some interfaces' default profile splits theirs into one input each)
  are not told apart yet ([PLAN.md](PLAN.md)). Inputs of one name are listed as on the Mac: the first by its uid keeps
  the name, a later one is "NAME 2", never a cable (`input_numbers` in `dw_audio.c`; the rule, `rs_audio_name_number`,
  is the shared one). They are common here, as an input has its card's name: a laptop's two microphones, and the inputs
  that profile makes of one interface. PipeWire's capture streams ask not to be linked to another device when theirs
  isn't there (`node.dont-fallback`, which WirePlumber 0.5 otherwise does).
- **Not here**: the Mac's test input (`RS_AUDIO_FAKE_INPUT`) and its test cables (`RS_AUDIO_FAKE_CABLES`).

`RS_AUDIO_LOG=1` logs the setup and every question the game asks once. Measured on the Bazzite PC at audio engine
setting 1 with PipeWire at 128 frames: 15.6 ms from the game's input to its output between made-up devices, and 22.7 ms
from an interface's input to its output through the game on the interface's Pro Audio profile with the lean queue
([LOG.md](LOG.md), 2026-11-28). The rest: [PERFORMANCE.md](PERFORMANCE.md).

**Learn & Play's sound** (not released). Its audio layer (`win-x86/shims/audio`: WASAPI's and winmm's faces on a
shared core) is the Mac's, as it is, with its host on this edition's sound in place of the Mac's Core Audio units
(`linux/lp/lp_audio.c`, behind the seam `wa_host.h`). The Darwin layer's Core Audio is the hardware: its entries are
the game's inputs, its output the one render endpoint, with whichever backend the edition chose behind them, so the
backends, switches, levels, the hand-over and the watch of devices are the Mac game's on Linux.

- **Output**: one graph for the process; each render stream is a bus of it, rendered on the output's thread at 48 kHz
  (another rate is refused, as nothing converts it), at most half the stream's ring a call. When the output asks for
  more than the ring has (PulseAudio's three buffers at once, a forced quantum), each piece is waited for, three
  quarters of the request's time at most (`RS_AUDIO_ONE_CALLBACK`; Automatic: on with PulseAudio).
- **Inputs**: each capture stream hangs off its entry's I/O procedure; the entry's channel, settings' gain and level
  are already in what the layer hands over, so the core applies none of them again. Capture keeps room for a
  backend's large pieces, and its trim of stale input leaves a whole piece and a period. On a backend that hands
  inputs over, the graph runs while a capture does, with no render stream.
- **Levels**: an input's level is the Darwin layer's (`volm`): the cable's own control, or the shared level rule as
  its gain; the mute stays the layer's.
- **Not here**: the Mac's test input, WASAPI's notice of a new default output (the backends follow the desktop's
  default themselves), and Lower guitar latency (the guitar's queue is the Mac game's; Learn & Play's input is its
  own stream's ring).

### Your own plug-in

Not yet: rearmed-mods' ToneHost add-on hosts its Audio Unit in a Mac program of its own, which has no Linux build. The
game's side would be as on the Mac: the hook point `ak_set_rtpc_name` is written here like every hook point.

## Video (Bink)

The game plays its videos with Bink 2: the lessons' videos, the calibration's, the menus' help (the intro's logos are
not Bink). On Linux it plays them with its own library, RAD's `libBink2Macx64.dylib` from its folder, x86-64 code like
the game's, as Learn & Play plays them with its own `bink2w32.dll`; the Mac edition, on arm64, has `shims/bink` over
FFmpeg instead. The setup copies the library beside the image (`<home>/image/`), and a start copies it there from the
Mac game's folder when an older setup left none. The loader loads it before the image's binds ([Runtime](#runtime)),
and its exported functions answer the game's 16 imports of it (class `game`).

What RAD's library asks of macOS is the image's own imports but for ten (`linux/bink-imports.tsv`): `lseek` (the
runtime's, as the files' reads are), `pthread_cond_timedwait_relative_np` and `thread_policy_set` (the Darwin layer's),
and AudioQueue's seven, RAD's own sound output, which have no answer: the game takes the videos' sound itself
(`BinkSetSoundTrack`, `BinkOpenTrack`, `BinkGetTrackData`) into its own mixer, and reads the files through its own
I/O (`BinkSetIO`). The report at the start has a line of its own for them: `the Bink library's imports: 49 (48
called), 39 of them the image's too`. Without the library (a home whose game folder has gone) the game's calls of it
answer 0. It runs as far as its first video, a lesson's say: there its alert is that it "cannot run without a video
texture", and it ends. The setup and the start say so beforehand.

On arm64 (not released) the library is translated with the game and loaded from the same file, by the recompiler's
runtime instead of `loader.c`: [ARM64.md](ARM64.md#video-bink). `rs-rearmed --video FILE` (`src/video.c`) decodes one
video through the library on either CPU and prints a hash of each frame, to compare the two
([TESTING.md](TESTING.md#the-games-videos-on-arm64)).

## Steam

`shims/steam`, the Mac app's sources, built as `libsteam_api.so` beside the program, with `linux/compat` for its macOS
calls. It runs in stub mode, which `main.c` sets unless the environment says otherwise: no Steam client, Steam Cloud as
a local folder (`<home>/steam/<account>/221680/remote`, `RS_STEAM_DATA_DIR`, seeded once from Steam's saves without
`crd`), the identity from `loginusers.vdf`, the DLC as owned as on the Mac ([Mac design](../mac/DESIGN.md#steam)). A
`__linux__` branch in `shim.cpp` says where Steam for Linux keeps its files: `RS_STEAM_DIR`, which each start sets to
the folder of the Steam it chose ([Which Steam](#installer-and-build)); else the first of `~/.steam/root`,
`~/.steam/steam`, `~/.local/share/Steam`, the Flatpak's `~/.var/app/com.valvesoftware.Steam/.local/share/Steam` and the
snap's `~/snap/steam/common/.local/share/Steam` that has a `steamapps` folder. The game's folder is found from
`_NSGetExecutablePath` ([Platform](#platform)).

`gamefiles.py` writes the copy's `steam.env` as on the Mac. The DLC the account owns come from its ownership ticket as
on the Mac, and as Steam for Linux has none, from Steam's caches, by the Mac's code: the apps of the licenses in
`packageinfo.vdf` that `appinfo.vdf` (on a newer Steam, the files of `appcache/appinfo/`) gives the game as their
parent (`cached_dlc` in `gamefiles.py`; [the Mac's DLC step](../mac/DESIGN.md#installer-and-build)).

## Online services

The game never reaches the network. Five layers see to it: the offline Steam layer ([Steam](#steam)), the online stub,
the Darwin layer's refused network imports, the network guard, and its system-call filter.

**The online stub.** The Mac app's `online` override module, compiled as it is (`tools/ws7/recomp/overrides/src/online_glue.c`,
its generated `online.c`, `shims/game/src/online_stub.cpp`), as jumps at the entries of its nine functions: no login is
started, Enter on the title screen goes to the profiles, and requests get the answers the game gives when Ubisoft's
servers are unreachable. `crd` is never read.

**The refused imports.** The game's fifteen network imports (`socket`, `connect`, `send`, `gethostbyname`,
`getifaddrs` and the rest) are the Darwin layer's (`dw_net.c`): no socket is made, as on a machine with no network, and
nothing in that file calls the host's socket functions.

**The network guard** (`tools/ws8/netguard/netguard_linux.c`), linked into the program. Its rules are the Mac's, from
the header both builds share (`netguard_rules.h`): every connection and datagram that isn't local refused (`connect`,
`sendto`, `sendmsg`, `sendmmsg`: -1 with `ENETUNREACH`; local is `AF_UNIX` and loopback, on Linux also netlink; a send
with no address, on a socket whose `connect` was checked, passes; on Linux `connect` to `AF_UNSPEC`, a disconnect,
passes, and a send to `AF_UNSPEC` is judged as each address the kernel reads it as, IPv4 and from 24 bytes IPv6), every
name lookup but `localhost`'s and a literal loopback address (`gethostbyname`, `gethostbyname2` and their `_r` forms: no
host; `getaddrinfo`: `EAI_NONAME`), the reverse lookups for an address that isn't this machine's (`gethostbyaddr` and
its `_r` form, `getnameinfo`, which answers with the number), and `system` and `popen` of a command that opens a web
page (a URL, a `www.` address, `open`, and on Linux `xdg-open` and `kde-open`). The program exports its functions
(`-rdynamic`), so every library loaded into the process, a mod above all, finds the guard's forms first, and each calls
the C library's own after the check. It replaces the Mac's `libnetguard.dylib`, inserted at launch, and the Mac app's
restart to insert it (`netguard_start` in `rc_main.c`): the guard is in the process from the start, on every start.
`main.c` starts its log at `<home>/logs/netguard.log` (`RS_NETGUARD_LOG` names another) and says so in the game's log;
each refusal is a line with the call and its caller, and `RS_NETGUARD_BT=1` adds each refused call's backtrace. As on
the Mac, these forms don't cover a raw system call, the resolver's own library, or a program the game or a mod starts;
the filter below does. Its test (`linux/test/netguard_host.c`) loads the Mac's own self-test as a mod is loaded and
finds 16 refusals in the log. On iPhone and iPad the Mac edition's guard is narrower, with its decisions bound to the
game image's imports and no mods ([the Mac's](../mac/DESIGN.md#online-services)).

**The system-call filter** (`rs_netguard_filter`, in `netguard_linux.c`), which the Mac has no counterpart of: a seccomp
filter that `main.c` sets before the image is loaded and any library or mod of the game's with it, on every thread there
is (`SECCOMP_FILTER_FLAG_TSYNC`), and which every thread and every program started from then on keeps. It lets
`socket()` make only the families that stay on this machine (`netguard_rules.h`: `AF_UNIX`, which PipeWire, PulseAudio,
JACK, D-Bus, X11, Wayland, Discord and Steam's overlay use, and netlink, the C library's interface list's and udev's);
any other, IP (loopback included), packet, vsock and the rest, is refused when the socket is made, with `EACCES`.
`io_uring_setup` answers `ENOSYS`, as on a kernel without it, since a ring can make a socket of its own; a call of
another ABI (i386's `int 0x80`, x32's numbers) is refused whole. Nothing is ever killed. So a socket made by a raw
system call, by the C library's own code, or by a program a mod starts (`curl`, a script, a helper: a child has the C
library's own functions and no guard) is never an IP one. `socket()` through the C library is refused first by the
guard's form of it, so that a mod's or a library's call is a `B socket` line in the log; the kernel's refusals are not
logged. The filter needs `no_new_privs`, which every program started from the game keeps: a setuid program, or one with
file capabilities, runs with the user's own rights (nothing the game, its backends or rearmed-mods start needs them:
`rs_install.py`'s helpers, which restore PipeWire's minimum and Wi-Fi power saving with `busctl --user`, are started
before the game's program and are not under it). It doesn't cover a socket another program makes and hands over, nor a
program outside the filter that the game, a mod or what they start asks over a local socket to go online for them: a
name lookup through systemd-resolved's or nscd's socket (where the system looks names up that way, as Fedora's do, it
reaches DNS), D-Bus, `systemd-run --user`, a running browser handed a link. It keeps the game's process and what it
starts from making a network connection of their own; it is no sandbox. What it refuses that the guard's rules allow: a
loopback IP connection, so a sound server or a display reached over TCP (`PULSE_SERVER=tcp:…`, `DISPLAY=localhost:10.0`
from `ssh -X`) doesn't work in the game; their local sockets do. Its test, in the same program: each family refused
through the C library and by a raw call, io_uring, unix and netlink sockets and a socket pair made, `localhost` looked
up, and a program started from the filtered one refused too.

**No filter, no mods.** A mod is native code, and the guard's forms in the C library see neither its raw system calls
nor the programs it starts. So where the filter can't be set (a kernel without seccomp filters, a sandbox that allows
none, a processor it isn't written for), the game runs, behind the refused imports and the guard's forms, but loads no
mod: the program's `network guard: the system-call filter could not be set …` line says so, and with mods to load
`[rc] mods not loaded: the network guard's system-call filter could not be set` follows (`rsl_load_mods` in
`patch.c`). It is Learn & Play's rule, which loads mods only with its guard in the process
([Windows design](../windows/DESIGN.md#online-services)); the installed Mac app doesn't run without its guard at all.
No switch loads them anyway.

**What the start passes.** The start gives the game four keys of `game/.rearmed/steam.env` and no others
(`RS_STEAM_DLC`, `RS_STEAM_OWNED`, `RS_STEAM_LANGUAGE`, `RS_STEAM_ID`), as the Mac launcher's `steam_facts` does
(`launch.sh`; here `steam_facts` in `rs_install.py`): the file never chooses the Steam layer's mode, folder or library,
or the guard's mode, or keeps the stored credentials. Each is passed unless it is set already (`options.env`, the
environment), except `RS_STEAM_OWNED`, where the AppIDs set by hand are added to the file's, and the log says how many
of the first Rocksmith's DLC count in the Mac launcher's words. The game's `Rocksmith.ini` is the one it saved itself
(the first time, the copy of the install's), with `[Net] AutoLogin=0` and `[Renderer.MacOS] DisableBrowser=1` forced at
every start, also in a file that lacks the key or its section, and `[Audio] LatencyBuffer` from `RS_LATENCY_BUFFER`
(1 to 16) when it is set.

## Input

The shell hands key, pointer and focus events to the engine through the Mac shell's C half (`rsp_post_input`,
`rsp_set_focus`), which reaches the game's own input function and `SetAppFocus` as on the Mac (the hook points
`input_sink` and `set_app_focus`):

- **Keys.** SDL's scancodes, the key's place, become macOS virtual key codes, which the game's key table is indexed by,
  with the character Cocoa would report: what was typed; Cocoa's own code points for the arrows, Home, End, Page Up,
  Page Down, Delete and the function keys; and the control characters Cocoa gives Return, keypad Enter, Backspace, Tab
  and Escape. The Super key counts as Command; Insert is the Mac's Help key and Num Lock the keypad's Clear, as a Mac
  has a PC keyboard's, and F13 to F20 are the Mac's (keys a mod can be bound to: rearmed-mods' settings app offers
  them). The keys the game's own table lacks come from the built-in fixes, as on
  the Mac ([INSTALL.md](details/INSTALL.md#keys)). A modifier key (Control, Shift, Alt as Option, Super as Command, Caps Lock)
  is a change of the modifiers, as the Mac's `flagsChanged:`, which the shell passes on only while Control is down, as
  a key-down of the key's code with no character (`rsp_flags_changed_forwards`): Control's own press reaches the game
  (Path/Input at the main menu), its release and the other modifiers alone don't, and a held modifier doesn't
  repeat.
- **The pointer.** Its position from the bottom left, times the window's pixel density, in the engine's coordinates
  (`rsp_mouse_engine_coord`); the left and right buttons; the wheel (`rsp_scroll_event`).
- **Focus** gained and lost.
- **Keys from a script**: `--keys 600:return,900:down` types each key at its frame (down, then up four frames later):
  `return`, `enter`, `escape`, the arrows, `space`, `tab`, `backspace`, `delete`, `a` to `z` and `1` to `9`.

**Quitting.** Closing the window, or the desktop's quit, asks the engine to quit (`rsp_request_quit`), as EXIT GAME does.
The frames go on while the services shut down; when the engine says it is done the loop ends and the program exits.
The game's shutdown (`game_shutdown`, which the Mac's frame thread runs) is not run on Linux, so its last check, of the
game's JSON tables, is never reached here.

## Built-in fixes and mods

The fixes are the Mac app's, one source: every file of `tools/ws7/recomp/overrides/mods` is compiled as it is
([Mac design](../mac/DESIGN.md#built-in-fixes-and-mods) has what each does), and they start from `mods.c`'s constructor
(`rs_mods_start`), as on the Mac. The switches are the Mac's ([INSTALL.md](details/INSTALL.md#settings-and-switches));
`RS_MODS_LOG=1` logs what they apply. How they get into the game:

- The thirteen functions of `tools/targets/names/overrides/mods.list` are overrides, jumps at their entries. One is
  special: the `.sng` signature check's replacement runs the game's own check for every caller but the song loader,
  through the function's moved first instructions (`rs_crypto_dsa_verify` in `direct.c`, where the Mac calls its native
  verifier).
- The rest are hooks on the 179 hook points of `tools/targets/names/hooks.list` and on the mid points of the Mac's
  `mids.map`, written as [Runtime](#runtime) has it.

What differs from the Mac:

- **The FFT setups**: the fix (`fftsetup.c`) is compiled, but nothing asks it. The game's `vDSP_create_fftsetup` is the
  Darwin layer's, which makes each setup anew, as the original game does.
- **A clean quit while the gear loads**: the two replacements (`num_table_free`, `json_key_table_free`) are written,
  but the shutdown that calls them isn't run ([Input](#input)).
- **Adv Display Settings** has eleven of RS Re-ARMed's options, not the Mac's thirteen (`menu_options_common.c` under
  `#ifdef __linux__`, `cache_overlay.py`'s `LINUX_MENU_OPTIONS`): frame rate, any window shape, the multithreaded GL
  engine, low latency, sharper upscaling, full resolution, render scale, sharpening, anti-aliasing (off by default
  here), texture filtering and the performance overlay. The renderer's choice and the Metal renderer's options that
  have no OpenGL form (COLOR) are left out. Learn & Play's (not released) is the same list in the same words
  (`LP_LINUX_MENU_OPTIONS`). `make -C linux check-lp-menu` (in `check` and `lp-check`) holds both games' native rows to
  the overlay's.
- **The menu overlay and the title logo** are made at setup and refresh, as on the Mac, and the start remakes the
  overlay when `cache_overlay.py` or `bank_players.py` has changed (`.rearmed/overlay-tool` records the ones that made
  it), or when a third and a fourth player were switched on or off since (`.rearmed/overlay-players`, which the Mac's
  launcher goes by too), Learn & Play's start too (not released). A program built on the PC that couldn't be linked for
  this version keeps the overlay of its own, less players 3 and 4 when they are switched off. The title logo is `tools/loadscreen/logo.py`, with
  Python's standard library and `openssl` alone, putting the tag (`tools/loadscreen/tag.png`) on the logo textures of
  `static.psarc.rearmed`.

- **A third and a fourth player** (`players*.c`, `RS_MODS_PLAYERS`; not released; a beta, on by default): the Mac's
  code, hook points, mid points and edits ([Mac design](../mac/DESIGN.md#built-in-fixes-and-mods)), over this edition's
  inputs, with the Mac's overlay. A start whose copy has no files of theirs (`game/Update/game_split.psarc`) is for two
  (`prepare` in `rs_install.py`, as the Mac's launcher). Built, checked and played on x86-64 Linux
  ([PLAN.md](details/PLAN.md#next-work)). Where an edit of the group `four_players` can't be written the group is off
  again, the game sets two profiles up, and the players' code leaves the tone system alone (`rc_edit_is_on`). INPUT
  lists what this edition's audio layer does, for all four players, each input as Direct Connect and again as a
  microphone, "Mic: NAME", and passes over one another player has. The longer row needs its overlay made again, which
  the first start of a new AppImage does for both games (`menu_overlay` in `rs_install.py`). Learn & Play (not
  released) has them too: every `players*.c` is in `lp-host.o`, its start (`rs_lp.py`) makes the overlay for the
  number of players set, and its program starts for two where the copy has no files of theirs (`lp_main.c`).

**Mods** (`tools/ws7/recomp/runtime/rc_mods.c`, the Mac app's loader): every `.so` in `<home>/mods/`, in name order, is
loaded at startup with `dlopen` (`RS_MODS_PATH` names another folder or one library, `RS_LOAD_MODS=0` loads none), each
logged as `[rc] mod loaded: NAME`, and only with the network guard's system-call filter in force
([No filter, no mods](#online-services)). They load after the hook points are written and before the image's
initializers run, from the game's folder, where a mod looks for its settings; the mid points with a hook are written
after them. The program exports the runtime (`-rdynamic`), and `rc_mod.h` is what a mod includes, as on the Mac;
`rc_target()` returns `mac-x64`. What a mod has:

- **Hook points, edits and mid points** by name, the Mac target's.
- **Files** (`rc_file_provide`, `rc_file.h`): the Darwin layer's `open`, `close`, `read`, `fstat`, `stat`, `fopen`,
  `opendir`, `readdir` and `closedir` call `rc_file_*`, which ask a mod's provider first. `rc_file.c` uses glibc's
  `fopencookie` where macOS has `funopen`. `RS_FILE_LOG=1` logs each served open.
- **Drawing.** The overlay API (`shims/include/rs_overlay.h`, the Mac shell's `rsp_overlay.c`) draws over each frame
  with the system's OpenGL in the window's context. The render API (`rs_render.h`) is libRSSystemGL's
  ([Renderer](#renderer)), offered by the program, with the Mac edition's hashes.
- **A colour grade** (`linux/src/picture_grade.c`), the Linux program's own export:
  `int rs_picture_grade(const float *cube, int size);` takes a colour cube of `size` cubed RGBA floats (2 to 64, red
  fastest, in the layout of Core Image's colour cube, in sRGB values), from any thread, and every pixel of the frame is
  looked up in it after the overlay; NULL takes it away. It is what a Core Image filter on the window's layer does on
  the Mac (rearmed-mods' Sunlight).
- **The window's screen** (`linux/src/shell.c`), another of the program's own exports: `int rs_window_screen(int x,
  int y);`, called from a mod's constructor, starts the game's window on the screen that holds the point (x, y), in
  the desktop's own coordinates: pixels on X11, logical pixels on Wayland. A screen's corner is looked for first, as
  the settings app's screen list writes corners. It returns 1, or 0 once the window is made. On X11 the window goes
  there when it is made, its top left corner at the point, moved in so that all of it is on that screen; SDL takes
  full screen's screen from the window's centre, so full screen goes there too. On Wayland the desktop places a
  window, and full screen goes to that screen: the program sets the window's position to the screen's corner just
  before it first goes full screen, unless the desktop made it full screen first. Where SDL goes through Xwayland in
  a Wayland session (SDL 3 does on a compositor without `wp_fifo_v1`), the point is looked for in Wayland's logical
  pixels first, SDL's bounds over each display's content scale: Xwayland's scale when X11 programs scale themselves,
  as KWin has them. A mod can't do it later: KWin keeps a full-screen window on its output ([the Log](LOG.md#log),
  2026-12-10). It stands for moving the `NSWindow` on the Mac (rearmed-mods' Start On Secondary Monitor).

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

**What a mod finds in Learn & Play** (not released) is what it finds in the Mac's Learn & Play, with this edition's
home, `.so` files and network guard (the table above). Its program, `rs2014_lp`, loads every `.so` in
`<home>/learn-play/mods/` (`RS_MODS_PATH`, `RS_LOAD_MODS` as above) only with the system-call filter in force, once
the images are mapped and before the game starts. It runs in the game's folder, the one `learn-play/game-dir` names
(`LP_GAME_DIR` wins; else `learn-play/game/`), where a mod keeps its settings. `rc_target()` is `win-x86` and
`rc_slide` the base of the 4 GB guest window (`rc32_mem.c`), as on the Mac. The program exports the 32-bit runtime,
the overlay API, `rs_picture_grade`, `rs_window_screen` and the six `dw_` calls (`-rdynamic`, `lp-link.sh`), and
links SDL 3 and `libRSOpenGL.so`, whose render API its Direct3D 9 layer draws through, with Learn & Play's hashes
(the bytes the layer uploads), as on the Mac. `make -C linux check` holds it to `linux/lp/test/lp_mod_names.list`,
as `make check` holds the Mac game's program to `linux/test/mod_names.list`.

A mod that looks for the Mac's folders, the Mac's process name or the guard's library has to know Linux's. rearmed-mods
has a Linux build from its 0.22.0; RS Companion has no Linux build
([PLAN.md](PLAN.md)). `linux/test/mods/test_mod.c` is the tests' own mod.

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

- **The build** (`linux/Makefile`, x86-64 Linux alone; [linux/README.md](../../linux/README.md) has how to run it):
  `make -C linux` builds `build/linux/rs-rearmed` and `libsteam_api.so` with C and C++ compilers, make and Python; the
  shell goes in where SDL 3 is there to build with, the audio where ALSA's headers are (with the shell), and each sound
  server's module where its headers are. `gl` builds `libRSSystemGL.so`, `libRSOpenGL.so` and `libCg.so`; `check`,
  `check-steam` and `check-gl` run the tests ([TESTING.md](TESTING.md)). Nothing is built for the videos. The program
  is linked with `-rdynamic` and finds its libraries beside it (`$ORIGIN`).
- **The AppImage.** `make -C linux appdir` lays out the program and its libraries in `usr/lib/rs-rearmed` (with the
  build system's SDL 3, the one library a system may lack), the setup in `usr/share/rs-rearmed` (`rs_install.py`,
  `rs_settings.py`, `rs_gui.py`, `rs_dropdown.py`, the version, the commit built, the licences, and the Mac tools it uses:
  `gamefiles.py`, `cache_overlay.py`, `bank_players.py`, `psarc_key.py`, `decrypt.py`, `psarc_extract.py`, `psarc_pack.py`, `logo.py`
  with `tag.png`, `targets.py` with `mac-x64/target.toml`), and `usr/bin/rs-rearmed` as the command
  (`install/launch.sh`, which runs the setup with the system's Python 3, and says so in a window when there is none).
  `make -C linux appimage` packs it with appimagetool 1.9.1 and the type 2 runtime of 2025-11-08, each downloaded once
  and checked against its SHA-256. It carries no FFmpeg and nothing of the game's: the videos' library comes from the
  player's copy. The system's C library, libstdc++, OpenGL and sound servers are used, not carried.
- **The container build** (`install/container-build.sh`, podman or docker): Ubuntu 22.04 with SDL 3 built from its
  source (checked against its SHA-256) and the headers of ALSA, PipeWire, PulseAudio, JACK, OpenGL and EGL, so the
  AppImage runs on glibc 2.35 and newer. It writes `build/linux-release/RS_Re-ARMed-<version>-x86_64.AppImage` and
  says which C library the result asks for.
- **The setup** (`rs_install.py setup`). The Mac's tools run as they are, with Linux's answers set from outside
  (`the_tools`): Steam's folder, its downloads under `*/steamapps/content`, a command for the running Steam written
  into its pipe (`steam.pipe` in its home's `.steam`, so no "Starting Steam..." window opens), else on its own
  program's command line (`steam://open/console` with the command on the clipboard when it is not taken), clones by
  `FICLONE` tried on a real file, and the process name `rs-rearmed`. Then: the Mac game, its image decrypted, the
  account's DLC fetched one depot at a time (`RS_DLC_FETCH=0` skips them), the copy in `<home>/game` with its manifest
  (`gamefiles.py`, [Mac design](../mac/DESIGN.md#installer-and-build)), the archives' key from the image, the title logo
  and the menu overlay. `refresh` fetches new DLC and checks the copy; `status` says what is set up; `machine` runs
  the machine report (`first_run.py --machine`, which the package carries in `linux/` with the census and its tables).
  Every command but `status` and `machine` stops at once when run as root.
- **Which Steam** (`steam_choice` in `rs_install.py`). Steam for Linux is the system's (Valve's own package or the
  distribution's: `~/.local/share/Steam`, or Debian's `~/.steam/debian-installation`, with `~/.steam/root` and
  `~/.steam/steam` linking to the one it runs from), Flathub's Flatpak or Canonical's snap, the last two in homes of
  their own (`~/.var/app/com.valvesoftware.Steam`, `~/snap/steam/common`), each with its folder, its pipe in that home's
  `.steam` and its own program (`steam` on the `PATH` or in `/usr/games` that is neither of the others', `flatpak run
  com.valvesoftware.Steam`, the snap's `steam` in `/snap/bin` or `/var/lib/snapd/snap/bin`). One rule picks the Steam
  for the setup, a refresh and each start: the folder given (`--steam`), else `RS_STEAM_DIR`; else the Steam that runs
  (its pipe opens for writing: a reader is there); else the one the copy was made with (`source.json`), while it is
  installed (or none is); else, of the installed ones (all three where none is), the one used last (its
  `logs/connection_log.txt`), one with a library, one not started yet; else where the system's would be. So a Steam left
  behind, its package removed, is not taken for the one in use, even where the copy was made with it. Which of the three
  a folder is goes by its path as written: in the Flatpak's or the snap's home, theirs, even where their folder links to
  another drive; one of the system's places, the system's, even where `~/.local/share/Steam` links to the Flatpak's
  folder (Flathub's tip for its tray icon), as the system's Steam started runs there. That Steam is opened, and handed a
  command where its pipe isn't read, by its own program; the window's Open Steam opens the same one; the setup and the
  refresh write which one they took and why, and what each of the three is, into the log, and `status` says the same.
  Where Steam is to download the Mac game and none runs, the setup waits for one to be up and signed in first, choosing
  again each round: Debian's folder is made by its first start, and another Steam may be the one that starts. A refresh
  that finds another Steam in use than the copy's records it in `source.json`; each start hands the folder to the Steam
  layer (`RS_STEAM_DIR`). The gate opens Steam once, and not again while a Steam is there or on its way: seen running in
  the last minute, a pipe read, or the Flatpak's sandbox there (`flatpak ps`), as a Steam that restarts itself (an
  update, the Flatpak's first start) has no process named `steam` for a while, and a second `flatpak run` then would be
  a second Steam in a sandbox of its own; Open Steam waits out that restart too. The DLC's fetch gives Steam 120 s to
  start and sign in at a setup and 30 s at a refresh, as the Mac installer does.
- **The window** (`install/rs_gui.py`, GTK 3 through PyGObject) follows the Mac installer's: Install, Refresh Game
  Files, and Settings and switches, from the Mac installer's lists (`install/rs_settings.py`, which a test holds to the
  Swift source), each option marked with whether the Linux build has it. The page's layout is Linux's own, over the
  Mac's lists: a line of at most 100 characters under each option (`LINUX_BRIEF`), its whole description behind an
  information button (a popover, with the description as its tooltip too), the switches tried for less delay or a
  lighter picture shown in their groups (`LINUX_NOT_ADVANCED`), and an order of its own within a group
  (`LINUX_ORDER`). Three of Linux's own reach outside the game's folders. Lower PipeWire's minimum buffer while
  playing (`RS_AUDIO_MIN_QUANTUM`) sets PipeWire's `clock.min-quantum`
  to the game's buffer at a start where it is larger, through PipeWire's settings metadata, and a helper started before
  the game's program (`rs_install.py --restore-quantum`, which waits on the game's process, having loaded all it needs
  first: an AppImage's mount goes when its game ends) puts it back when the game ends, unless it was set again
  meanwhile; nothing is written to a file. Wi-Fi power saving off while playing (`RS_WIFI_POWER_SAVE_OFF`) switches
  power saving off at a start where it is on, through steamos-manager's service on the session's bus (its
  `WifiPowerManagementState`, Steam's developer setting Enable Wi-Fi Power Management; no root), and a helper the same
  way (`--restore-wifi`) switches it on again when the game ends, unless it is on already. steamos-manager keeps the
  state in NetworkManager's settings, so a machine that stops while the game runs (power lost, the session killed)
  would keep it off: the start leaves a mark, `logs/wifi-power-save-off` in the home, which the helper takes away, and
  a later start that finds it, with no game running, switches power saving on again if it is still off ("left off by
  an earlier run"), or keeps it off for its own run where the switch is still on. Steady latency for
  USB audio (`RS_AUDIO_USB_STEADY`), when saved, puts a rule for WirePlumber 0.5 in
  `~/.config/wireplumber/wireplumber.conf.d/` that runs USB sound devices on PipeWire's timer rather than the card's
  interrupts, takes it away when switched off, and restarts WirePlumber either way
  ([INSTALL.md](details/INSTALL.md#audio-latency)). While a USB audio device is plugged in (`/proc/asound/cards`), WirePlumber
  0.5 is there, the rule is not, and the options file has no answer, the window's box suggests it when the window opens
  and at an install's end, with Turn On and No Thanks; either answer goes in the options file as the switch's value, so
  it is asked once (`rs_settings.usb_rule_suggested`). The work is `rs_install.py`'s commands, run as a child that
  writes progress lines. Without a terminal or GTK the setup's progress and Steam's steps are in zenity's window, and
  opened from the desktop with neither GTK nor zenity the setup says what it needs and doesn't start. The
  setup's and refresh's output goes to `logs/installer.log` (the one before kept as `previous-installer.log`); each log
  starts with the version, and the commit where the package's `BUILD` names it.
- **The applications menu** (`rs_install.py menu`): a desktop entry (`rs-rearmed.desktop`) and the icon in XDG's data
  folder, with an action that opens the installer's window, and on a laptop with two GPUs the dedicated one asked for
  (`PrefersNonDefaultGPU`). Started from an AppImage it keeps a copy at `<home>/app/RS_Re-ARMed.AppImage`, which the
  entry starts; an AppImage opened as downloaded, with a game set up, opens the installer's window and becomes that
  copy, where there is one or an entry starts it (`renew_menu`: it adds nothing after an install with the menu's box off). With no `rs-rearmed.desktop` yet (before the Mac game's setup, or with Learn & Play's alone), the installer's
  window writes a hidden one (`NoDisplay`) and the icon as it opens (`window_entry`): KDE Plasma takes a Wayland
  window's title-bar icon from the entry named after its app id and from nothing else. An entry that is there is left
  as it is unless it is the window's own (marked `X-RS-Rearmed-Window-Icon`), rewritten when it differs, and the
  setup's own replaces the hidden one. Each entry
  names the icon by its file's path (`entry_icon`), not by its name in the icon theme: Plasma's taskbar remembers a
  name it looked up and didn't find for the rest of the login, as it does for a window of an AppImage opened before
  the icon was installed, and then shows no icon for the entry's windows.
- A release builds the AppImage on x86-64 Linux (`tools/release/linux.sh`, the Release workflow's Linux job) and
  publishes it beside the Mac installer, from 1.23.0.
- **A newer release, told** (`latest_release`, as the Mac installer's `latestRelease`): the installer's window asks
  GitHub's API for the newest release when it opens, in a thread of its own, with 10 s and 4 MB at most. When the
  release is newer than the build (version numbers compared one by one), **Version … is available** shows in the title
  row, a link to the release's page (the project's own, else its list of releases). Nothing is downloaded or
  replaced: the Mac installer's self-update replaces a signed app, which has no Linux form. The game asks nothing,
  and its network guard is not involved. `RS_UPDATE_URL` names a test's answer, a `file:` address too.
- **Learn & Play** (not released; [the plan](details/PLAN.md#status)): `setup --learn-play`, or Learn & Play chosen
  in the window (offered when the AppImage has its program's part and the seed, or it is set up), takes the Mac's
  steps with its tools (`linux/install/rs_lp.py` over `win-x86/install/lp_install.py`, [Windows
  design](../windows/DESIGN.md#installer-and-build)): the seed checked first; Steam's console download of depot 221683
  and the DLC; the copy in `learn-play/game`; Microsoft's DLLs (their cabinets read by `cab.py`); a venv of the
  system's Python with pinned wheels; the code image unpacked with the seed (`RS_LP_SEED` at the AppImage's build,
  never in git); then the build driver (`linux/install/lp_build_linux.py`, behind `lp_driver.py`). The driver
  compiles with `$LP_CC`, else the system's clang, else gcc (jobs by the free memory), else clang 23.1.8 downloaded
  into `learn-play/tools` with the sysroot an `LP_SYSROOT=1` AppImage carries, and links with the AppImage's
  `lp-host.o`. The install is `learn-play/image` (`rs2014_lp`, `lp_game.exe`, the DLLs, and the AppImage's libraries
  and sound modules beside them) with a menu entry of its own. `run --learn-play` takes `learn-play/logs/running.lock`, as
  the Mac game's start does its own, then relinks the program, the link alone,
  when the AppImage's `lp-host.o` changed; if it can't, the program linked before starts with the menus it had. When only the AppImage's
  libraries changed (`.linked` has each one's SHA-256), it puts them beside the program. A build folder given with
  `RS_BUILD_DIR` is recorded in `learn-play/build-dir` for the starts and setups after it. Both are one code with the
  Mac game's on arm64 (`rs_lp.py`, `rs_mac.py`).
  Its Settings and switches page (`SettingsPage` with `lp`) writes `learn-play/settings.env` and `options.env`: the
  built-in mods and the options its program reads on Linux (`rs_settings.LP_OFFERED`, each with the source that reads
  it, which a test checks). Six are Linux's sound options, which `lp_settings.c` takes from `options.env` on Linux
  alone (`lp_linux_options_keys`); exclusive mode among them is a choice (`LP_CHOICES`) whose default is `ExclusiveMode`
  in Learn & Play's `Rocksmith.ini` (`lp_audio.c`). Three are the start's (`rs_lp.run`), as for the Mac game: the latency
  buffer, written into the game's own `Rocksmith.ini` (`latency_ini`), and PipeWire's minimum buffer and Wi-Fi's power
  saving for the run (`lower_quantum`, `wifi_awake`; the mark of Wi-Fi left off is the home's, one for both games). Left
  out: Steady latency for USB audio (its WirePlumber rule is every program's, and the Mac game's page owns it). The
  Performance overlay is MangoHud around the program, as for the Mac game (`rs_install.with_hud`).
