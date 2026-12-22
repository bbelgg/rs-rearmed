# How the Windows port works

The Windows port takes the 32-bit Windows build of Rocksmith 2014 that the Learn & Play edition grants (Steam depot
221683) and makes a native arm64 Mac app of it, RS Re-ARMed Learn & Play. The game's code and the Microsoft DLLs it
loads are translated to C at build time by the shared recompiler's 32-bit front end
([recompiler](../recompiler/README.md#the-32-bit-front-end-windows)); a Win32 seam on macOS stands in for Windows
underneath. It reuses the Mac edition's renderer, Steam layer and audio policy. User side: [INSTALL.md](INSTALL.md).
Status: [PLAN.md](PLAN.md).

## Overview

```
game image (win-x86/image/lp_image.py, seed or capture)     msvcr100, msvcp100, d3dx9_42, D3DCompiler_42 (Steam's
   |  gen_image_pe.py --wrappers                              Common Redistributables), bink2w32 (game folder)
   v                                                             |  gen_image_pe.py --module NAME
libgame_rc.a                                                     v
   \__________________________  modules/NAME/libgame_rc.a ______/
                              v  link (win-x86/build/build.sh)
   app/lp_main.c + win-x86/shims (Win32 seam, D3D9 on libRSOpenGL, audio, offline Steam) + rc32 runtime
                              v
   rs2014_lp in ~/Applications/RS Re-ARMed Learn & Play.app (with libRSOpenGL, the game and DLL images)
```

| | Mac edition | Learn & Play |
|---|---|---|
| Game binary | x86-64 Mach-O, SysV | 32-bit x86 PE, MSVC conventions |
| Protection | Steam DRM, a repeating XOR | VMProtect, decrypts in memory only |
| Game image | `tools/steamless`, on the Mac | `win-x86/unpack` with the release's seed, on the Mac; else a one-time capture on a Windows PC (`win-x86/harvest`) |
| Renderer | OpenGL 2.1 + Cg on `libRSOpenGL` | Direct3D 9 on `libRSOpenGL` |
| Audio | Wwise CoreAudio sink | Wwise on PortAudio's WASAPI, and winmm, on CoreAudio |
| Shell | `shims/platform` (Cocoa) | `win-x86/app/lp_window.m` under a Win32 seam |
| Libraries | native replacements (overrides) | Microsoft's DLLs, translated |

Gameplay is the same C++ source compiled twice, so once translated it behaves the same. Learn & Play looks like the PC
game, drawn through the same Metal renderer.

## Getting the game image

The exe on disk (pinned by size and SHA-256 in `tools/targets/win-x86/target.toml`) is VMProtect-packed: the
real `.text`, `.rdata` and `.data` exist only in memory while the game runs.

The released installer carries a seed, a small piece of VMProtect's state with no game code in it. With it
`win-x86/unpack/lp_unpack.py` runs the exe's own decompression in Unicorn on the Mac, and `lp_image.py` makes the
game image from the result, with nothing from the user ([win-x86/unpack](../../win-x86/unpack/README.md)).
`lp_install.py build` stops on an image other than the pinned one, as an image with pages missing has the right
`.text`, builds and crashes at the start; `learn-play.sh` and the installer make such an image again from the
seed.

Without a seed a build starts from a capture (`--unpinned` lets its image, which can differ, through). The user
runs the game once on a Windows PC where they own it, with the harvester
([win-x86/harvest](../../win-x86/harvest/README.md)): it reads the game's memory with `ReadProcessMemory` (no
debugger, no injection, so the anti-debugging does not trigger) and records the game's pages and each loaded
module's exports.

`win-x86/image/lp_image.py` builds a PE of the game alone, at the base it ran at (0xf80000): the true section
table, `.data` as at load, an import directory over the real IAT, a rebuilt relocation table (the game's own is
inside VMProtect's packed data; the recompiler needs it to find functions reached only through pointers), the
entry point `WinMainCRTStartup`, and the VMProtect sections without the execute flag. Words that only look like
pointers are kept as they were: moving them corrupts the SNG signature key, and no song loads.

**Imports.** VMProtect encrypted 506 of the 585 import slots and replaced the call sites with single-use stubs.
`win-x86/imports` names the plain slots from a capture's exports (`lp_slots.py`) and runs each stub site as a
black box until it reaches an export (`lp_wrappers_run.py`, `lp_wrappers.py`). The result, `wrappers.tsv` (3,841
rows) and `slots.tsv`, is committed (addresses and names only) and passed to the translator with `--wrappers`.
No game function is virtualised: a sweep of `.text` finds no transfer into VMProtect code other than the import
stubs.

RS Re-ARMed ships no game code: the seed holds none, and a capture is the user's own game's data and stays on their
machines.

## Translation

`win-x86/install/lp_build.py` (run by `lp_install.py build`) translates six images with
`gen_image_pe.py`: the game (about 62,000 functions) and five DLLs as modules, msvcr100, msvcp100 and d3dx9_42
at their preferred bases, D3DCompiler_42 rebased to `0x11000000` and bink2w32 to `0x12000000`. It compiles each
tree with a small ninja-subset runner of its own and links with `win-x86/build/build.sh`, so CMake and Ninja
are not needed. `win-x86/build/` also has the scripts to do each step by hand
([win-x86/README.md](../../win-x86/README.md)). The front end, its memory-order fences, relaxed functions and
the stack check: [recompiler](../recompiler/README.md#the-32-bit-front-end-windows).

## Per-game tables

`tools/targets/win-x86` has the Learn & Play image's names (`symbols.map`: 1,064 of the 1,265 symbols read, an
`unsupported` line with the reason for the rest: inlined, folded or specialised by LTCG, or no counterpart),
`offsets.map`, `edits.map`, `mids.map` and `relaxed.map`, and in its `target.toml` the pins (the depot, manifest, exe
and DLL hashes, build figures). The build uses them for the hook points, what a mod asks for by name, and the built-in
fixes, which name every function, global and field of the game they touch, as the Mac edition's overrides do
([tools/targets/README.md](../../tools/targets/README.md)). The other addresses the build needs are in
`win-x86/imports/*.tsv` (import sites) and `win-x86/online/names.tsv` (the vtables the online layer patches, with their
Mac counterparts). The Mac edition's overrides are not built here.

## Runtime

The 32-bit runtime (`tools/ws7/recomp/runtime/rc32_*`,
[recompiler](../recompiler/README.md#pe-images-several-per-process)):

- **The 4 GB guest window.** arm64 macOS keeps the low 4 GB unmapped, so the runtime reserves one 4 GB
  region and every guest access is `rc_mem + (uint32_t)addr`. Images, guest heaps, stacks, TEBs and every
  object the guest holds a pointer to (Steam interfaces, D3D9 objects, COM vtables) live inside it. A thread
  that ends gives its stack, TEB and TLS blocks to the next (`rc32_thread_end`), so short threads don't use the
  window up.
- **The image registry** maps each image at its base, binds imports between images (data exports
  included; `msvcrt.dll` is an alias of msvcr100), runs `DllMain` in dependency order and answers
  `GetModuleHandle`, `GetProcAddress` and `LoadLibrary` for translated modules (D3DCompiler_42 is
  deferred: d3dx9 loads it with `LoadLibraryA`).
- **SEH** for the game's `__try` blocks, C++ exceptions, `setjmp`/`longjmp` and the anti-debugging checks
  ([recompiler](../recompiler/README.md#seh-and-c-exceptions)). A fault in guest code is not an exception
  here: it ends the process, with the fault logged.
- **Memory order.** Translated code is compiled for x86's order, as on the Mac: the game relies on it
  between its threads. The exceptions are the relaxed functions of `tools/targets/win-x86/relaxed.map`
  ([recompiler](../recompiler/README.md#memory-ordering)).
- `win-x86/app/lp_main.c` registers the native overrides, binds the images, installs the online layer and
  calls `WinMainCRTStartup` on a thread with a large host stack. An import no image exports goes to the
  Win32 seam by name (`win-x86/shims/win32_dispatch.c`): its first call is logged, and from the second on its thunk
  calls the host's function itself (`rc32_import_direct`).

## Platform

`win-x86/shims` is Windows, as much as the game and the DLLs use, on POSIX and Cocoa:

- **kernel32** (`win32_kernel32.c`, `win32_kfile.c`, `win32_ksync.c`): files (the game folder is
  `C:\Rocksmith2014`, read-only, its writes redirected to the user folder; `C:x` paths relative to the
  drive's current directory; a path that starts with a slash is a host path only inside the game folder, the
  user folder or a folder the seam handed out), threads, events, mutexes, semaphores, waits (each wait sleeps on
  its own condition and is woken only by its objects; `LP_WAKE_ALL=1` broadcasts instead), TLS and FLS,
  time, heaps, `GetVersion` (6.x, so the game takes its Vista paths).
- **user32** (`win32_user32.c`): window classes, the message queue, `SetWindowLong`, `MoveWindow`, system
  metrics from the real screen. The host window is `win-x86/app/lp_window.m`.
- **The rest** (`win32_misc.c`): advapi32 (no registry), ole32 (one apartment; the audio classes), shell32
  (`ShellExecuteA` opens nothing), setupapi (no devices), rpcrt4, dinput8, xinput1_3 (no controller),
  gdi32, avrt.dll (all six MMCSS functions, which PortAudio's WASAPI start-up needs).
- `win32_guestobj.h`: COM objects as guest vtables of stdcall host cells, the way every COM face here
  (audio, D3D9, Steam) is built.

### Screen and window

The game sees the host's main screen as its desktop (`GetSystemMetrics`, `EnumDisplaySettings`, the D3D9
display mode): in points, or in backing pixels with `RS_METAL_RETINA=1`, at `RS_METAL_SCALE`'s percentage (the Mac
edition's `shims/platform/include/rsp_scale.h`; `RS_D3D9_DISPLAY=WxH` overrides). With fewer game pixels than the
screen's (points on a Retina screen, or a scale below 100), `lp_window.m` asks libRSOpenGL for an output of the screen's
pixels for the back buffer, no larger than the screen (`rs_gfx_set_output_size`), so each frame is scaled up with MetalFX
before the layer fits it to the window, as on the Mac ([Mac METAL.md](../mac/METAL.md#metal-core-shimsopenglsrcmetal)).
With more (a scale above 100 on a screen that isn't Retina or with `RS_METAL_RETINA=1`, or a back buffer larger than
the screen) the output is the screen's pixels too, and each frame is scaled down to them (supersampling); before, the
layer fitted a back buffer larger than the screen itself.
A window the user resizes becomes the game's resolution at the same scale.
`[Renderer.Win32] Fullscreen` in `Rocksmith.ini` (in the game: Options > Visual Settings > Windowed Mode):

| `Fullscreen` | Device | Window |
|---|---|---|
| `1` Non-Exclusive Fullscreen (the default the game writes) | windowed, the desktop's size | borderless over the screen |
| `2` Exclusive Fullscreen | full screen, `ScreenWidth` x `ScreenHeight` (0: 1280x720) when that is a display mode here, else the size the game picks (the desktop's), which its settings then take | borderless over the screen, the back buffer letterboxed; the display mode never changes |
| `0` Windowed | windowed, `ScreenWidth` x `ScreenHeight` | a titled, resizable window of that size in points, shrunk to fit the screen |

Changing it in the game resets the device and restyles the window at once (`lp_window_style` from
`SetWindowLong`, `d3d9_platform_resize` from `IDirect3DDevice9::Reset`). `RS_FULLSCREEN=1|0` pins the mode.
The Metal layer's drawable is always the back buffer, shown aspect-fit in the window; the pointer goes back
through the same fit. The rules are plain C in `win-x86/app/lp_screen.c`.

**Any shape.** The game draws at its back buffer's shape, as the Mac game does (`RS_WINDOW_ANY_SHAPE`, on unless `0`,
the Mac edition's switch). The original draws 16:9 whatever its resolution: its camera setup and its
`GRDisplayRatioAdjuster`, which squeezes the picture into a 16:9 band with bars, both go by one 16/9 constant. Nothing
else reads it, so `lp_game_shape` (`win-x86/shims/win32_overrides.c`) sets it to the back buffer's width / height at
each `CreateDevice` and `Reset`, on the game's thread before its next frame.

**A resolution that isn't a display mode.** The display modes the game is offered are the standard ones no larger
than the desktop, and the desktop's own (`d3d9_main.c`); with the desktop at `RS_METAL_SCALE`'s percentage, a resolution
chosen at one scale, on one screen or with `RS_D3D9_DISPLAY` may not be listed at the next start (1920x1080 isn't at
50% on a 1920x1080 screen). With Exclusive Fullscreen the game then makes its device at a listed size, the desktop's,
but keeps the saved resolution in its settings, and a few frames later it reads through null and ends (`signal 11:
guest address 0x14`). The original presumably does the same on Windows with a saved mode the adapter doesn't list,
such as after a move to a smaller monitor: that is inferred, not run on Windows, from its own code crashing the same
way here at 100% (2560x1440 saved on a 1920x1080 screen). So the frame after each `CreateDevice` or `Reset` of a
full-screen device at the desktop's size (`d3d9_game_device`), the size the game falls back to in every case seen, the
game's thread gives its settings the device's size with the game's own settings calls, as a pick in Visual Settings
does, and logs `lp: Exclusive Fullscreen at WxH is not a display mode here`
(`win-x86/shims/win32_overrides.c`); a full-screen device at another size is a listed mode, and the game isn't
called. The game renders at the scaled desktop's size, as the scale means it to, and saves that size with its
settings.

**Resizing.** A window the user resizes, or takes in or out of macOS full screen, becomes the game's resolution,
as on the Mac. The game has no path for that (its window procedure takes no `WM_SIZE`), so `lp_window.m` asks
(`lp_request_resolution`) and the game's thread applies the size at its next `PeekMessage` (`w32_pump`) with the
game's own settings calls, as its F11 does. Only in the game's Windowed mode: in its full-screen modes the
device keeps its size, and a window showing them (`RS_FULLSCREEN=0`, or Control-Command-F from the borderless
full screen) has the layer fit that back buffer.

The screen saver and display sleep stay off while the game is open: `lp_window.m` holds a display-sleep
assertion from the window's making to the process' end, as the Mac game's view does (not in an offscreen run,
`LP_OFFSCREEN=1`). A hidden window (covered, minimised) has no layer pacing its presents, so `lp_window.m`
gives the D3D9 layer the display's period, and Present keeps to it (`d3d9_present_wait`).

The frames follow the display's refresh rate: the layer holds each present for a refresh. `RS_FPS=N` fixes a
rate, as in the Mac edition, and with the Mac's rule and clock (`shims/platform/include/rsp_fps.h`):
`lp_window.m` takes the layer's vsync off and gives the D3D9 layer a period of 1/N s, which Present keeps to
whether the window shows or not. The Mac's render thread waits before a frame; here the game's own thread makes
the frames, so the wait is at the end of Present. Present also turns an autorelease pool of the thread's own each
frame: the game's thread has no run loop to empty one, and what the Metal backend autoreleases on it during a frame
(render encoders, a buffer's old storage) would otherwise stay for the whole run.

On x86-64 Linux (not released) the window is SDL 3's, `linux/lp/lp_window.c`, with this one's switches, modes and log
lines. The game's thread presents there too, through OpenGL rather than a Metal layer, and the one EGL context passes
between the threads that call the device ([Linux design](../linux/DESIGN.md#screen-and-window)).

## Renderer

### Direct3D 9

The game renders with Gamebryo's `NiDX9Renderer` and Scaleform's D3D9 HAL. `win-x86/shims/d3d9` implements the
`IDirect3DDevice9` subset they use on the same `gl*` entry points the Mac game calls, so the Metal core and its caches
are shared with the Mac edition ([Mac renderer](../mac/METAL.md)). Only Metal presents to the window:
`rs_gfx_create_layer` has no OpenGL path, so `RS_GL_BACKEND=gl` runs offscreen (the D3D9 tests use it on both backends).

- **States and draws**: vertex declarations and FVFs, render and sampler states, state blocks,
  `DrawPrimitive`/`DrawIndexedPrimitive` (and the `UP` forms), `Lock`/`Unlock`, render targets, `Clear`,
  `StretchRect`, `ColorFill`, `Reset`; with the D3D9-to-GL conventions (half-pixel offset, depth range,
  row-major constants, BGRA vertex colours). X8R8G8B8 textures sample with alpha 1 (Bink writes 0 there).
- **A draw that reads its own render target**: the tuner blurs the glow of the peg to turn in place, with two draws
  that sample the texture they are drawing into, as the Mac game's does, and about a hundred draws of the first
  frames after the start read a screen-sized target the same way. Direct3D 9 leaves that undefined; the graphics
  cards the game was made for give the draw what was drawn before it. The layer passes the draws on as they are,
  and the Metal core gives each a copy of its target
  ([Mac renderer](../mac/METAL.md#metal-core-shimsopenglsrcmetal)). Before that the glow was missing, and with a
  back buffer of 1102x717 or 1104x718 the tuner turned purple from its right edge.
- **Dynamic buffers**: an `Unlock` of a dynamic buffer only marks the range; a draw uploads the part it
  reads (`LP_D3D9_EAGER=1` uploads at `Unlock`). The game locks its 1 MB dynamic vertex buffer whole about
  2,900 times a second. On Linux (not released) that upload is written without waiting for the GPU (a map
  unsynchronized) while every lock since the buffer's last `DISCARD` had `NOOVERWRITE`, the game's promise that it
  writes nothing a draw already made reads; after any other lock it is `glBufferSubData`. On a Raspberry Pi 5,
  Mesa's `glBufferSubData` into a buffer the frame draws from waited for the GPU, 6-9 ms a draw. Where Mesa runs
  its own thread for OpenGL (glthread: AMD's driver and zink do by default), a map waits for that thread and the
  driver copies a `glBufferSubData` rather than wait, so the uploads stay `glBufferSubData` there.
  `LP_D3D9_UNSYNC=0` keeps them `glBufferSubData` everywhere, `=1` maps with glthread too. With those maps an event
  query is answered once the GPU has reached it (a GL fence), as a game may wait for one before it writes over what
  earlier draws read; elsewhere it is answered at once, as GL keeps a `glBufferSubData` after those draws.
- **Shaders**: SM2/SM3 bytecode is translated to GLSL 1.20 (`d3d9_shader.c`), the dialect the GLSL to MSL
  path takes; all 1,226 shaders in the game's files translate. The corpus and the warm-up compile the programs
  ahead ([Shader corpus](#shader-corpus)).
- **Fixed function** (`d3d9_ffp.c`): Gamebryo sets fixed-function state every frame and keeps a
  fixed-function shader for meshes without one. A draw with no vertex shader, no pixel shader or neither
  gets a generated program, cached by the state it depends on (positions, transforms, per-vertex lighting,
  texture coordinates, fog, up to 8 texture stages). Logged once and not implemented: vertex blending, sphere
  maps, bump mapping, `PREMODULATE`, user clip planes, point sprites.

### Shader corpus

As on the Mac ([METAL.md](../mac/METAL.md#shader-translation)): MSL made at build time from the user's game files, in the
app (`Contents/Resources/rsmsl-corpus.bin`), found by `rsmsl_translate` and compiled by the install's warm-up. What differs is
where the shaders come from and how they pair.

**Where a program comes from**: every shader the game creates is bytecode in its files: in the image (Scaleform's), in the
Gamebryo caches `shaders/generated/*.cache` (the standard material's), in `shaders/dx9/*.vso`, `*.pso` and in the effects
`*.fxo` of `static.psarc`. The game can use `D3DXCompileShader`, but none has come from it in the modes we could reach.

**Pairs**: a vertex shader's GLSL depends on the pixel shader it is linked with, so a program is a pair. By their semantics
103,012 pairs could happen, far too many to make; the game has used 119. Every effect program seen is the vertex and pixel
shader of one `.fxo`, or a `.vso` and `.pso` of one name, so those pairs are all made (208). For Scaleform's and the standard
material's shaders nothing in the files says which, so those pairs come from runs: `win-x86/shaders/programs.tsv` lists each
program seen as `pair VS PS`, hashes of the bytecode, or `ffp VS PS KEY` with the fixed-function state key (no shader text or
bytecode, so it can be in the repository), and `record_programs.py` adds a run's `LP_SHADER_LOG` to it. The Guitarcade's
games need a guitar to get past calibration, so only their effects are in.

**The build**: `tools/metal/make-corpus.sh --learn-play` takes the shaders of `static.psarc`, and `win-x86/shaders/lp_shaders.c` looks
through them and the image for bytecode and writes the GLSL of each listed program, by the layer's own
`d3d9_sm_glsl` and `d3d9_ffp_sources` (`d3d9_ffp_gen.c`, which depends on the state key alone), plus the layer's blit. Then the Mac's
steps: `build-msl-corpus.sh --pairs`, `msl_verify --translate-only`, `merge_corpus.py`. A failed corpus doesn't fail the build.

**The warm-up**: `--warm-shaders` in `lp_main.c`, before anything of the game is loaded, calls `rs_gfx_warm_only`, the loop the Mac
app runs ([METAL.md](../mac/METAL.md#safe-load)). There is no safe load: its reason on the Mac is the loading screen's race with a
fast-load `cache.psarc` and a busy CPU (the [loading-screen fix](#built-in-fixes-and-mods) covers the race itself), and after the warm-up nothing here keeps the CPU busy while the game loads
([PERFORMANCE.md](PERFORMANCE.md#shader-preparation)). A program the list doesn't have is compiled when the game first draws with
it, kept in the disk cache and warmed from the manifest at the next start.

### D3DX

The game imports 22 functions of `d3dx9_42.dll`: matrices, the HLSL compiler and assembler, constant
tables, the effect framework, texture and image loading. They run as Microsoft wrote them: d3dx9_42 and
D3DCompiler_42 (which d3dx9 loads at run time for compiling) are translated, and their `msvcrt.dll`
imports are served by the translated msvcr100. Device calls go through the vtable to the D3D9 layer. 3DNow!
paths in d3dx9's math stay unused (the reported CPU is GenuineIntel without 3DNow!, and
`IsProcessorFeaturePresent` says no to it); its SSE2 table is what runs.

## Libraries

The game and D3DX need msvcr100 and msvcp100 (VC++ 2010 SP1 x86) and d3dx9_42 and D3DCompiler_42 (DirectX
June 2010). They are translated, not rewritten: the guest runs Microsoft's own heap, stdio, locale, C++
exceptions, RTTI, iostreams and `std::string`, with exactly the layouts the game's code expects, and the
seam is the kernel32 the game needs anyway. None of these DLLs, nor anything generated from them, is
shipped: the installer takes the user's copies ([INSTALL.md](INSTALL.md#install-from-a-clone)). So the Mac
edition's native GNU C++ runtime (`shims/libstdcxx/gnu`) is not needed here, on the Mac or on iOS.

**Native math overrides** (`win-x86/shims/win32_crtmath.c`, `rc32_override_add`): the note detection calls `_CIpow` four times
per spectrum element, so every math export the five images import runs on the host's libm, with the CRT's error rules and
calling convention (within 4 ulp of the translated code, 2-6 times faster), and `div` and `ldiv` with them, which the
menus call for each item of a list. `LP_NATIVE_MATH=0` turns them off. `memcpy`, `memmove`, `memset`, `memcpy_s` and
`strchr` are native the same way (`LP_NATIVE_MEM=0`), fenced once around the call.

**Native formatting** (`win-x86/shims/win32_crtfmt.c`): the game writes its profile as JSON one token at a time,
about 270,000 calls of `vsprintf` and `_vsnprintf` each time it saves, and builds the text of its song lists through
`_vscprintf` and `vsprintf`. Translated, those calls made about a third of the pause on the way back to the main menu
and a quarter of the one into Learn a Song. `_vsnprintf`, `_snprintf`, `vsprintf`, `sprintf`, `_vscprintf` and
`_scprintf` now run on the host for what the game asks of them (narrow strings and characters, integers, `%f`), with
msvcr100's rules, not C's: `%f` rounds as the CRT does, from 17 digits, half up (made in whole numbers for everyday
sizes, `test_digits`). Anything else, and every call once the game sets a locale other than "C", goes to the translated
export. `crt_probe` checks them against it. `LP_NATIVE_FMT=0` turns them off.

**Native zlib** (`win-x86/shims/win32_zlib.c`, not released): the profile save compresses the JSON with the game's own
`compress2`, at level 9: deflate's match search was about 40% of that pause, translated. A built-in fix gives it to
the host's zlib (zlib-ng on Linux, the system's on the Mac), at level 5. On Linux that makes a profile the same size as
level 9 does, in half the time. Another zlib may make it somewhat larger: the classic one did with made-up text (3 to
23%), in a quarter of level 9's time or less. The Mac's isn't measured. The game's inflate reads them all.
`LP_NATIVE_ZLIB=0` turns it off.

**Native JSON** (`win-x86/shims/win32_json.c`, not released): the songs' manifests, the profile and the menus' data are
JSON values in the game's memory, and most of what was left of the menus' pauses was the translated code that reads them.
These of the game's functions now read the same values in place:

| Function | What it did for each call |
|---|---|
| a member by name | made an interned key (an allocation, a lock, a hash table), searched with it and freed it |
| a song by a lesson's key | listed all the songs, with a reference to each, and copied each one's key |
| a tuning's name | listed the tuning definitions and formatted "string0", "string1" and so on, for every song |
| a player's record of a song | built the song's id as text and looked up three names |
| the profile as text | copied the whole tree, printed the copy token by token and destroyed it |
| the interned keys, a text by name, a text in a list, a printf into a string | the same in many more steps |

A native one that meets something it doesn't know (a path, another kind of value) hands the untouched call to the game's
own function. So does the tuning's name while a mod has a hook on a mid point inside it (Seven-String Guitar has two). A
hook point the original called (`profile_of_player`) is still called. `LP_NATIVE_JSON=0` turns them off;
`LP_NATIVE_JSON=check` runs both and logs any difference.

**Native allocator** (`win-x86/shims/win32_efd.c`, not released): blocks of up to 512 bytes come from the game's own pools,
through the game's own lists for each thread and under its own locks, so a block made by either side can be freed by the
other; larger ones, and a list to refill or hand back, stay the game's. Making and assigning the game's small string is
native with it. `LP_NATIVE_ALLOC=0` turns them off, `=check` compares.

## Audio

The game reaches its audio devices through PortAudio (linked into the exe) on WASAPI, and winmm. Wwise's
sink is a PortAudio output stream on the default render device (48 kHz, stereo or 5.1, 256 frames, 128 in
the game's low-latency mode; exclusive with `[Audio] ExclusiveMode=1`). The guitar input is a PortAudio
input stream per device (48 kHz mono float, always exclusive), or waveIn on the fallback paths.

`win-x86/shims/audio` gives it CoreAudio underneath: the COM objects PortAudio calls (`IMMDeviceEnumerator`,
`IMMDevice`, `IPropertyStore`, `IAudioClient`, the render and capture clients, `IAudioEndpointVolume`) in
`wa_com.c`, winmm's waveIn and mixer in `wa_winmm.c`, and one CoreAudio HAL unit per stream with a ring
between it and the guest: the ring and the endpoints in `wa_engine.c`, the unit in `wa_coreaudio.c`, behind the
seam `wa_host.h` (open, attach, start, stop, close, and what the host does itself). Every CoreAudio device is a
render and/or capture endpoint, inputs first, with stable ids. In exclusive event mode the ring holds two periods
and the device's I/O thread signals the guest's event; it takes any format the HAL unit can convert. A unit is told
the most frames it is given at a time (8192): left alone it takes that from its device's buffer as it was before the
stream set its own, so a stream after one with a smaller buffer on the same device (waveIn's 32 frames, then the guitar
input's 128) was refused every buffer and ran with no sound. On Linux (not released) the same core has a host of its own
on that edition's sound (`linux/lp/lp_audio.c`, [Linux design](../linux/DESIGN.md#audio)).

The policy is the Mac edition's, from the same code (`shims/coreaudio/rs_audio_host.c`, `rs_audio_input.c`; the
[Mac design](../mac/DESIGN.md#audio) says why):

- **Output.** The device's I/O buffer is `RS_AUDIO_FRAMES` (default 256), at most 128 on a device with inputs;
  `GetDevicePeriod` reports 256 frames as the default and 128 as the minimum; the feeding guest thread joins the
  device's audio workgroup as a real-time thread (`RS_AUDIO_RT`); devices are set to 48 kHz when they can be
  (`RS_AUDIO_SET_RATE`). A change of the system's default output reaches the game's `IMMNotificationClient`s
  (`wa_com.c`), and Wwise makes a new sink on the new default, which the Mac edition's override does by hand.
- **Input buffers.** Stale input is trimmed (`RS_AUDIO_INPUT_TRIM`). The capture stream takes any buffer size
  (`input_cb`), so it needs no collection like the Mac edition's `audio_chan.c`.
- **The guitar input's channel and gain**: the capture stream reads the device's channels and gives the game the
  one `guitar-input.ini` sets, with the gain and a clip at full scale ([INSTALL.md](INSTALL.md#guitar-input)).
  The stream is ours, so the settings need no hook point.
- **A mod on the guitar input** (new in 1.18.0). The Mac game's input function is the hook point `si_io`; here the
  capture stream runs a mod's hooks on that name (`wa_engine.h`). In each I/O cycle the device's frames become the
  game's channels with the settings above, the hooks see them as one buffer of floats at the device's rate, on the
  device's I/O thread, and what they leave is resampled if need be and goes into the ring: the game's note detection
  and tones get what a hook wrote. With no mod the hooks cost one test.
- **The list of inputs.** `wa_engine.c` lists an interface's channels as mono endpoints, in the priority order
  the game's limit of 10 needs. Two inputs of one name are told apart as on the Mac ("NAME 2" for the later one by
  its UID, never a cable; `rs_audio_dev_number`, asked where an endpoint is filled in, so the default endpoint and
  the list without channels have the number too). The device list of Microphone and Direct Connect still offers a
  Real Tone Cable here, as the game does: the Mac's fix (the hook point `input_list`) has no address in this game yet
  ([PLAN.md](PLAN.md)).
- **The test input** (`RS_AUDIO_FAKE_INPUT`): the Mac edition's device, from the same code
  (`shims/coreaudio/rs_audio_fake.c`), which the endpoints, rates and buffer sizes here reach through the same
  `rs_audio_hal_*` calls. A capture stream on it has no HAL unit: the device calls the stream's I/O function, which
  does what the input callback does with a unit's buffer (`fake_input_cb`).
- **An input's level.** The game sets the level through `IAudioEndpointVolume` and the winmm mixer, which share
  one value per endpoint (`wa_com.c`). For any input but the cable that value is the shared level, applied in
  the capture callback.
- **Device identifiers and cable detection.** On the PortAudio path the game accepts an input whose USB IDs are
  in its table (12BA/00FF is the Real Tone cable), read from the endpoint's device instance id; on the waveIn
  path it takes the first device named "Rocksmith". The layer gives each USB device an instance id from its
  CoreAudio model UID, and a device named "Rocksmith USB Guitar Adapter" (the cable's name on both systems, also
  a virtual device of that name) is 12BA/00FF. Any other device's "Rocksmith" is renamed "RS", so a virtual
  device does not raise the game's cable warning or win the waveIn scan (`RS_AUDIO_RS_NAMES=0` keeps the names).
  A player's input mode picks the slot: a Real Tone slot only in Real Tone mode, a microphone slot only in
  Microphone mode, any other input in Microphone or Other Cable mode.

### Your own plug-in

rearmed-mods' ToneHost add-on plays the guitar through an Audio Unit in place of the game's tones, with a host of its own beside
the game ([Mac design](../mac/DESIGN.md#your-own-plug-in)). Its mod is the game's side, with the same `ak_set_rtpc_name` hook
point on this game. Nothing here changes for it ([Audio](#audio)).

## Video (Bink)

The game plays Bink 2 videos (`video.psarc`: first-run tutorials and credits; `etudes.psarc`: the lesson videos).
`bink2w32.dll` from the game folder is rebased to `0x12000000` and translated as a fifth module, where the Mac edition
replaces Bink with FFmpeg. The game reads the files through its own file system (`BINKIOPROCESSOR`) and copies each
frame into a D3D9 texture it locks. The sound track is decoded by `BinkGetTrackData` into the player's buffer and fed to
Wwise as an audio-input source, so it reaches the speakers through the game's own output, with nothing Bink-specific in
the audio layer.

## Steam

`win-x86/shims/steam` is an offline `steam_api.dll` face: the flat API of the 2019 SDK, interfaces as guest objects with
MSVC `thiscall` vtables (slot and argument sizes generated from the game's DLL, `steam32_slots.h`), and the behaviour of
the Mac edition's stub from the same code (`shims/steam/src/interfaces.cpp`; [Mac design](../mac/DESIGN.md#steam)). Its
Steam Cloud folder is seeded on the first start from the real Steam folder for app 221680, which the Mac and Windows
games share, without `crd`. It never loads Valve's library. The game does not use Uplay's loader;
`steam32_dll_blocked()` names the Ubisoft and Valve libraries a `LoadLibrary` must refuse. See
[win-x86/shims/steam/README.md](../../win-x86/shims/steam/README.md).

Custom songs show whatever AppID they carry, and the songs of `rs1compatibilitydlc` show for the first Rocksmith's DLC
that count as owned, by the Mac edition's means and from the same code ([Mac design](../mac/DESIGN.md#steam): the Steam
client, the account's ownership tickets, Steam's package cache and an installed first Rocksmith): the install's `gamefiles.py` writes `RS_STEAM_DLC` and `RS_STEAM_OWNED` to
`game/.rearmed/steam.env` at each copy and refresh, and the face answers from them (`GetDLCCount`, `BGetDLCDataByIndex`
and `BIsDlcInstalled` for the first, `BIsSubscribedApp` alone for the second). This game also keeps a song out of its
list when it doesn't know the song's key, which a built-in fix answers
([Built-in fixes and mods](#built-in-fixes-and-mods)).

## Online services

The game never reaches the network, by the Mac edition's three layers in the form this game needs
([Mac design](../mac/DESIGN.md#online-services)): the offline Steam layer ([Steam](#steam)), the online stub, and a
Win32 seam that refuses the game's network calls where the Mac edition has its network guard.

**The online stub.** `win-x86/online` gives this game the Mac edition's offline behaviour: no login, Enter on the title
screen straight to the profile list, the answers of unreachable servers for anything that asks the RSConnect extension
for a session. `crd` is never read. Every function it changes is a virtual method the game only calls through its
vtable, so `on32_install` (called by `lp_main.c` once the images are bound) writes a host thunk cell into each slot it
replaces; the wrapped originals stay callable. Before writing, it checks that every slot still holds the function it
expects, else it leaves that group alone with a message (another build of the game). Replaced: `RSConnectExtension_RDV`
(Init, Login, Tick, the session, leaderboard and Uplay queries), `RSConnectGameInterface_Impl::GetConfigBool`
(`RendezVous.SkipLogin` defaults to true) and `RSProfileService_Win32::StartSignIn` (skips the "Already have a Uplay
account?" dialog). The addresses and their Mac counterparts are in `win-x86/online/names.tsv`. The DLC preview's
download jobs fail at once on the calling thread, as on the Mac: the manager's queue functions and its flush are native
(`win32_overrides.c`).

**The Win32 seam and the network guard.** ws2_32, iphlpapi and wininet refuse every connection and datagram, and every
name lookup but a literal loopback address (`win-x86/shims/win32_net.c`; `select` with no timeout waits 100 ms and finds
nothing ready, as with one), and `ShellExecuteA` opens nothing. No host socket call is linked into the binary (`nm -u`
shows no `socket`, `connect` or `getaddrinfo`), so without mods the Mac edition's network guard is not loaded, and has
nothing to guard. A mod is native code and could make a socket, so at its start, once `settings.env` and `options.env` are read, the app
looks whether it has mods to load and, if so, starts itself again with `libnetguard.dylib` inserted (`mods_guard` in
`lp_main.c`; from its own `Contents/MacOS`, as dyld inserts only at a start): the same library with the same rules as
the Mac edition always runs with. Without the guard no mods load.

On iPhone and iPad the seam is the same and the app loads no mods, so nothing there needs the guard; native code linked
into the app (FFmpeg, the app's own) is checked at build time for an import of the guard's names (`ios/check.sh`). The
Mac edition's game on iOS has a narrower guard of its own ([Mac design](../mac/DESIGN.md#online-services)).

**What the app passes.** `lp_main.c` takes four keys of `game/.rearmed/steam.env` as `RS_STEAM_*` defaults and no others
(`RS_STEAM_DLC`, `RS_STEAM_OWNED`, `RS_STEAM_LANGUAGE`, `RS_STEAM_ID`), as the Mac launcher does
(`lp_steam_env_apply` in `lp_settings.c`): each unless it is set already, except `RS_STEAM_OWNED`, where the AppIDs set
by hand are added to the file's. It logs how many of the first Rocksmith's DLC count at each start, in the Mac
launcher's words.

## Input

The game reads the keyboard and mouse through DirectInput (it quits without a keyboard), and also the
virtual-key state and window messages. `win-x86/shims/win32_input.c` feeds all three from the host window:
each macOS key code maps to a DirectInput scan code and a Windows virtual key, so a Mac key arrives as the
Windows key in the same place (plain Delete is Backspace; fn + Delete is Windows' Delete). Mouse positions
go through the window's aspect fit into the back buffer. XInput reports no controller. `LP_INPUT_SCRIPT`
plays key presses for unattended runs ([TESTING.md](TESTING.md#game-runs)).

Losing the keyboard (`windowDidResignKey:`) lets go of every key and button, since a key's release would go
to the application in front, and posts `WM_ACTIVATEAPP`, as Windows sends it and as the Mac edition calls
`rsp_set_focus`; the game's window procedure then releases Wwise's sink until it comes back.
Modifier keys follow each event's flags, so Command-Tab, whose release goes elsewhere, leaves none inverted.

**Quitting.** Command-Q and the close button post `WM_CLOSE`, as the Mac edition's `rsp_request_quit` asks the
engine: `DefWindowProc` destroys the window, the game's `WM_DESTROY` posts `WM_QUIT`, and its loop
tells its service to quit. A game that does not answer in 8 s goes anyway. Every end of the process runs
`w32_host_exit` (the shader cache saved, the streams flushed, `_exit`), since the game's threads still run there,
and DLLs get `DLL_PROCESS_DETACH` with `lpReserved` set, the process-exit form, which leaves the CRT's locks and
TLS to those threads. On Linux a stop (SIGTERM, SIGINT) and the end of the display ask the game to quit in the same
way, and `exit()` called by a library ends the process there and then, with no detach on that library's thread
(`watch_display`, `linux/lp/lp_window.c`). The game's teardown of its JSON tables frees them whatever documents still hold entries, so a
quit while the profile's gear is loading ends cleanly here; the Mac game's checks the tables first and needs a fix
([Mac design](../mac/DESIGN.md#built-in-fixes-and-mods)).

## Built-in fixes and mods

Learn & Play has the Mac edition's built-in fixes and mods, with the same switches and the same `[rs-mods] ` log lines.
The [Mac design](../mac/DESIGN.md#built-in-fixes-and-mods) says what each is for and which are one source for both
editions; this section says what differs here, and why.

How a fix gets into this app:

- **The shared ones** (`tools/ws7/recomp/overrides/mods`: `mods_shared.c`, `framerate.c`, and the `players*.c` files of
  a third and a fourth player, below) are built into it as a mod is built. `lp_mods_init()` starts them from `lp_main.c`, once `settings.env` and `options.env` are in the environment, where the Mac edition
  starts them from a constructor.
- **This edition's own** are in `win-x86/shims/win32_overrides.c`, written against the 32-bit runtime. A function named
  in `tools/targets/names/overrides/win32.list` is left out of the translation and defined there; one marked `wrap`
  stays translated beside the native one, which calls it for the original. The build makes the translator's skip file of
  that list and `tools/targets/win-x86`'s addresses. One that is also a hook point stays one: a mod's hooks run around
  the native function.

What differs, fix by fix:

- **Built-in fixes** (`RS_MODS_FIXES`, `RS_MODS_BYPASS`):
  - Batched DLC mounting: the loop is this edition's, and what it calls around its steps is the Mac's source.
    - This game's loop has to wait for each mount. An install step starts mounting one archive and leaves its file
      open; the update's head, which the game calls once a frame, finishes the mount and closes the file, and a step
      taken before that drops the next archive. So the loop calls the head until the file is closed (the seam counts
      the open song archives of `dlc/`, `win32_kfile.c`) before the next step; an archive still open a second after
      its step is taken to be one the game keeps open, and the steps go on, with a line in the log. The Mac edition's
      loop waits the same way, on what the game itself has left to load (`dlc_package`, `dlc_package_queue`, not
      matched here), for 5 s.
    - The rest is one source (`mods_shared.c`; the [Mac design](../mac/DESIGN.md#built-in-fixes-and-mods) says what
      each is for): while archives are mounted the asset loader thread's pause between passes is 0.2 ms, not the
      game's 10 ms; the flag that "Enumerating downloadable content..." follows is held until every song manifest
      asked for is in; and a step asks only the archive it mounted for the shader cache's ten hash files, with the
      Mac's safeguards (the archive's `appid.appid`, the check at the mounting's end). This game has the same
      functions for all of it. The loader thread's loop is replaced here too (`asset_loader_thread`, its `Sleep(10)`),
      and the four mid points are in the same functions as the Mac's. One sits differently: `fs_exists` is before the
      path is pushed for the game's question, not at the call, so that an answer given in its place leaves the stack
      as the call would; the path and the answer are in the same register there.

    With 2,250 archives (150 of this game's and 2,100 of the Mac edition's, which a mod serves) the text stayed for
    42 s and a song list opened right after it had 1,494 of its 1,977 matches for `a`; now the text and the last
    song end together after 20 s. What is left of that is in [PLAN.md](PLAN.md#open-issues).
  - The song path cache wraps the path intern itself, as this build has the Mac game's wrapper around it inlined.
  - The number-table hash is a function of its own here, where the Mac edition replaces the three functions it is
    inlined into. This table masks the hash rather than taking a prime modulus, so the bits are mixed down first.
  - The signature skip: the song loader's check is a function of its own here, and it answers true. As in the Mac
    edition only the song loader's check is skipped, not the DSA verifier itself.
  - The song-key table skip (this game only): the Learn a Song list keeps a song only when the CRC-32 of its `SongKey`
    is in a table of known keys in the image, so a custom song is left out even with its archive mounted. With the fix
    every key counts as known (`RS_MODS_BYPASS=0`: the table again). The Mac image has no such table.
  - Not needed here: the keyboard fixes fill the Mac game's table of Cocoa keys, and this game reads DirectInput
    ([Input](#input)); the thread priority fix works around macOS refusing the Mac game's values, which `LP_QOS` covers;
    and the FFT setups the Mac game leaves behind are Accelerate's, where this game has an FFT of its own.
- **No intro screens**: the shared hook. This game's tick is a stdcall function with the same states, and its fields are
  in `tools/targets/win-x86/offsets.map`.
- **Auto Save warning skipped**: the handler runs as it is and only the dialog's call is left out, where the Mac
  edition's hook does the handler's branch itself. This game's branch has a release the Mac's lacks, so the rest stays
  the game's own: the navigate call (`ui_navigate`) answers that one caller with a token and every other caller gets the
  original, and the native function around the handler (`autosave_warning`) clears the timer once it has returned.
- **Two players on any input**: the check of Player 2's input mode is inlined here into one function,
  `input_p2_force_cable`, which sets Player 2 to Real Tone; a native function in front of it leaves a profile on Direct
  Connect or the microphone as it is, and with a third and a fourth player one on Disconnected too, by the rule of the
  Mac's hook (`rs_players_keeps_mode`). Player 2's saved input is the shared hook; its refusal of a
  Real Tone Cable saved for Direct Connect or the microphone needs `input_cable_slot`, unsupported here, so a cable
  is still taken.
- **A third and a fourth player** (not released; a beta, `RS_MODS_PLAYERS`: 4 by default, 3, and at 2 or any other
  value nothing of it is read or run; [PLAN.md](PLAN.md#next-work) has what is there and what is left): the Mac's code
  ([Mac design](../mac/DESIGN.md#built-in-fixes-and-mods) says how each part works), every `players*.c` file written
  for both games. What differs between them is in `players_game.h`: a pointer's width, the order of a result's place, a
  string passed by value, a call that takes its arguments in registers (`rc_call_name` with a `custom` prototype).
  What differs here, part by part:
  - *Names of this game's own shape.* Where this game's function takes an entity's 64-bit id by value where the Mac's
    takes its address (`scene_add_id`, `scene_remove_id`, `song_camera_id`), has the Mac's inlined into a method of a
    player's game (`split_game_ready_one`), takes strings by value (`notification_show_by_value`,
    `notification_queue_by_value`), a value last on the stack (`tone_knob_moved`, `song_stat_store`), or divides the work
    otherwise than the Mac's functions (`guitar_inlays_load`, `tone_knobs`, `profile_save_now_one`,
    `manifest_tuning_set`, `tuning_needed`), it is a hook point of its own, so a name keeps one meaning and one prototype in both games; the
    Mac's table has those 13 `unsupported`, and this one has the Mac's 39 that are inlined or in another shape here, each
    saying which name, edit or mid point does its work. The players' code hooks the one its game has.
  - *The guitars.* The Mac game has a function for each thing its keeper of guitars is asked, so players 3 and 4 get a
    keeper each behind those. This game has most of them in place, all over its code, so the keeper itself has four
    places (the edits `GK1` to `GK16` of `four_players`), and a player's own number goes through all of it; players 1
    and 2's guitars are kept at the game's old place as well, for what asks for those alone and for a mod that reads
    them. What a player's instrument is comes from a table of two with other data right after it, so the answer for the
    others is given at the function.
  - *The options' rows.* The game's handler of a row that changed marks the row's player in a byte for each of its two
    (page+0x2ce), and on the next page the rows are players 3 and 4's, so it marked past them, where this game keeps
    the first meter (+0x2d0; the Mac game has padding there). The mid point `players_row_marked`, in both games, leaves
    out the mark for a player past two; their profiles are written by the players' code, not by the marks.
  - *Swap Cable Assignment.* The Mac asks one function whether the cables can be swapped (`cables_can_swap`: the two
    players in one mode). This game compares the two modes in place, at four: the footers of the Multiplayer menu and
    of its options, the options' button, and the swap itself. The mid points `cables_swap_main`, `_footer`, `_button`
    and `cables_swap` have Player 1's mode there, and make it "not set", which is no, unless players 1 and 2 are both on
    a Real Tone Cable and two are connected, the Mac's rule.
  - *The edits.* The group `four_players` has 228 edits here, where the Mac's has 73: what the Mac asks of a function
    (a part's player and group, an input's player, the guitar keeper's places) this game has inlined at each place.
  - *The strings' colours.* Where the Mac game asks `string_colour_at`, this game works a string's colour out in place,
    in 16 functions, each checking the player against its two before it reads that player's set (a player past them
    keeps the caller's default, white). `players_colours.c` hooks `string_colour` as on the Mac and, for the rest, the
    mid points `colours_player1` to `19`, one where each function has the player before its first check (four in
    0xfe1540, which loads it again before each read): a player of ours is given the game's player with the same set.
    With neither of the two on it there is no table to read at those places, as the Mac's hook does, and that player is
    given Player 1, with a line in the log.
  - *The sound's data and the overlay.* The players' banks are made from this game's own, `audio/windows/init.bnk` and
    `core.bnk` (the Mac's are in `audio/mac`), which `bank_players.py` reads unchanged; `lp_build.py` copies it into
    Learn & Play's home with `cache_overlay.py`. The Mac's launcher makes the overlay again when the setting changes;
    here the start does (`players_overlay` in `lp_main.c`, not on iPhone and iPad): it compares the setting with
    `game/.rearmed/overlay-players` and, when they differ, runs `/usr/bin/python3 -I cache_overlay.py players GAME
    learn-play` from the home and logs its lines as `[menus] …`, as the Mac's launcher does. This edition's
    FrontEnd_OpenFile (`frontend_open_file` in `win32_overrides.c`) asks `rs_mods_players_name` first, as the Mac's
    hook does, so the overlay's `patchupdate/players/` files come before the game's.
  - *What players 3 and 4 choose* is kept in `players.txt` in this edition's home (`LP_HOME`; the Mac's is
    `RS_NATIVE_HOME`), and their profiles are written back by the game's save code as on the Mac; the files kept
    beside themselves before a run's first write (`.before-players`) are read and written through this edition's Steam
    layer's own file functions, always in the app's copy of the saves.
- **The same at any frame rate**: the shared source, with this game's eight mid points in
  `tools/targets/win-x86/mids.map`. The Windows code has the same counts and the same buffers, and its frame time is
  whole milliseconds too, from `QueryPerformanceCounter`. It keeps the tuner's count of misses in memory, which is why
  the hook reads the count and picks where the function goes on instead of changing it.
- **Skip Tuner in the Guitarcade**: the shared hook, with this game's mid point. The game makes the same test and
  keeps its answer in a local, where the Mac's is in a register.
- **Loading-screen fix**: the shared fix, with this game's points. The game has the same race: its request to the
  asset locator takes the movie in `eax` and the id as two words on the stack (the Mac's takes a pointer to the id), so
  the replay sets `eax` in the thread's context and calls the request by its address
  (`menu_movie_request_reg`; a call by name does not do a `custom` function). The safe load of the Mac's Metal is not
  here ([Shader corpus](#shader-corpus)): after the warm-up nothing keeps the CPU busy while the game loads, but the
  index can be late for other reasons too (a fast-load `cache.psarc`, a busy machine), which the fix covers.
- **Learn a Song with more than five arrangements**: the shared fix, with this game's mid point `las_alt_slot`: the
  slots filled so far are a local at `[esp+0x6c]` here, where the Mac's is `[rbp-0x348]`; the scroll of the other
  arrangements is shared too ([Mac design](../mac/DESIGN.md)), with this game's sites for its points (the page
  builder 0x11bf440, the page update 0x11beb70, the menu class's focus steps 0x115b1a0 / 0x115b280) and the forms of
  the game's functions it calls: the member lookup by name takes the name in `eax` (`json_find_ecx`, set in the
  thread's context before the call), the key maker takes its text in `ecx`, and the others are `thiscall` / `stdcall`.
  The co-op list's points are the co-op page's builder 0x11c6d40 (the entry's `SortOrder`, an x87 value here, the
  Mac's `xmm0`) and its select handler 0x11c8260.
- **Direct Connect choice**: the same overlay, made by the same `tools/play-native/cache_overlay.py`. The archives' key
  comes from the unpacked code image, which the build step hands to the copy (`gamefiles.key_from_image`).
  `frontend_open_file` is a native function here: the original's lower-casing of the path is behind a packer stub. For a
  `cacheN.7z` it opens `PatchUpdate/<name>` first, then does what the original does.
- **Exit Game.** The same entry and the same edit as the Mac edition's: the game has the action.
- **Enumerate.** The same entry and the same code as the Mac edition's: the overlay's two edits, and
  `shims/steam/src/enumerate.h`, compiled in through `interfaces.cpp`. `steam32.c` answers `IsOverlayEnabled` and posts
  the `DlcInstalled_t`, and the game folder is `LP_GAME_DIR`.
- **Song list scroll bar**: the same edit in the same overlay. This game's song list is byte for byte the Mac
  game's, with the same bug. The other lists of `static.psarc`, with a bar for those that had none, come through
  this edition's hook on FrontEnd_OpenFile by the Mac's rule (`rs_mods_overlay_name`), from this game's own
  `static.psarc`.
- **RS Re-ARMed's options in ADV DISPLAY SETTINGS**: the Mac edition's, with eleven of its thirteen switches (no
  RENDERER or MULTITHREADED GL ENGINE: Metal only). The overlay's edits are the same, the menu's definition and text
  rows for this edition's list (`LP_MENU_OPTIONS`) and the same movie edit, since this game's `displaysettings.gfx` is
  byte for byte the Mac game's. The options themselves, their switches and files and why a row is locked, are one source
  (`overrides/mods/menu_options_common.c`). A change takes effect at once where the renderer can take it, as on the Mac:
  SHARPENING, ANTI-ALIASING, TEXTURE FILTERING and COLOR go to libRSOpenGL's `rs_gfx_set_switch` (looked up at run time,
  as the Mac's shell does); LOW LATENCY and PERFORMANCE OVERLAY are the window's layer's, set as the game starts, so the
  next start. The native half is `win-x86/shims/win32_menu_options.c`: the same five methods as the Mac's, matched in
  this game (`tools/targets/win-x86`), but as `wrap` lines of the win32 override module rather than vtable slots, so
  each runs in front of the translated method whoever calls it. The game's helpers it calls differ in their calls, as
  the tables say: several take register arguments, a JSON key is one word, the game's string is 24 bytes, and
  `json_get_number`, `json_get_bool`, `menu_screens` and `get_resolution` are inlined here, so they are made from the
  same pieces the game's own code uses. A change is written to `options.env` in `LP_HOME`. On Linux (not released)
  the list is the Linux edition's, in its words (`LP_LINUX_MENU_OPTIONS`,
  [Linux design](../linux/DESIGN.md#built-in-fixes-and-mods)), and PERFORMANCE OVERLAY is MangoHud, which the start
  puts the game in.
- **Song ownership during a mount**: the shared hook, which this edition's mounting loop tells when its steps run.
  `RS_MODS_BYPASS=0` also brings back the song-key table, which hides custom songs here whatever their AppID.
- **A clean quit while the gear loads**: not needed. This game's teardown of the JSON number table (`0x13fff00`) frees
  it with no check of what is left, so the quit that crashes the Mac game is a clean one here (`num_table_free` and
  `json_key_table_free` are `unsupported` in its table).
- **Title logo.** The same `tools/loadscreen` and layout as the Mac edition's. `lp_install.py build` makes
  `static.psarc.rearmed` in the copy, and `title_logo()` in `lp_main.c` links `static.psarc` at each start as
  `launch.sh` does (`RS_REARMED=0` for the original).
- **Mods** (`tools/ws7/recomp/runtime/rc_mods.c`, shared, called from `win-x86/app/lp_main.c`): every `.dylib` in
  `<home>/mods/` is loaded at startup, before the game runs, with the Mac edition's switches and log lines and the same
  `rc_mod.h`; `rc_target()` returns `win-x86`. A library without `rc_mod_abi` is left out, with a log line: built for
  the Mac edition alone, it would misread this game's memory. The network guard is in the process whenever mods load
  ([Online services](#online-services)). With mods the installed app goes to `LP_GAME_DIR`, the Mac edition's working
  directory, before it loads them, so a mod finds its settings there. What a mod has:
  - **Hook points.** `rc_hook_add_name` as on the Mac; the hooks run on a view of the call, the Mac's SysV one, made
    from `tools/targets/win-x86` ([recompiler](../recompiler/README.md#overrides-and-hook-points)). Of the 28 hook
    points there for mods (`tools/targets/names/hooks.list`) 23 work here; of the 164 others in the list, for a third
    and a fourth player (not released), 125 have an address here (what the others are is under A third and a fourth player, above). Twenty of the 28
    are functions of this game, some of them in this game's own shape, adapted in `symbols.map`. Three have no function here, and the platform layer runs them instead.
    `input_sink` and `set_app_focus` (the game has window messages and an inlined tick) are `win32_input.c`'s, with the
    Mac's values: macOS key codes, the character, the pointer from the bottom left. `si_io` (the game reads its input
    through PortAudio) is the capture stream's ([Audio](#audio); new in 1.18.0): the Mac's arguments, a buffer a hook
    may change in place, on the device's I/O thread. Five are `unsupported`, and a hook on one gives -1 and a log
    line: `input_mode_is_cable` is inlined into its caller, which the built-in fix replaces, and four that came with
    the Mac's work on inputs and players are in place in this game or not found (`cables_can_swap`, `input_list`,
    `play_detect_input`, `detect_for_input`).

    What differs with the call the same:
    - `game_frame` is the ServiceManager tick of the Run loop, so it runs more often than frames are presented.
    - A hook point that is also a fix of this edition's own (`autosave_warning`, `frontend_open_file`) runs a mod's
      hooks around the fix, where the Mac edition's fix is a pre hook that can answer first. The shared fixes
      (`boot_intro_update`, `steam_dlc_owned`, `input_bind`) are pre hooks in both, so a mod's hook on those comes after
      the fix in both.
    - While a mod hooks `input_sink` or `set_app_focus`, events wait for the game thread (at the start of each Present)
      and reach the game a frame later. `input_sink`'s arguments, changed by a pre hook, are not taken
      (`set_app_focus`'s is). A modifier key is a down and an up here, where the Mac sends a down for both.
    - `si_io`'s first argument is not the game's input object but the audio layer's name for the input: the same each
      time an input is opened, another for each input open at a time, and nothing to read through. Its second is the
      CoreAudio device; on the Mac a mod's hook has the game's own id there for a channel of the input list. The buffer
      is in the game's format already (mono for the game's guitar input, its channel and gain applied), in whatever
      size the device's I/O cycle has, so a hook sees every buffer where the Mac edition collects small ones into slots
      of 128 first.
    - An argument this game's code has folded away is not taken (`input_bind`'s `force`, `ui_event`'s last two): a hook
      reads its one value, and a change to it goes nowhere.
  - **Edits and mid points** (`tools/targets/win-x86/edits.map` and `mids.map`): the Mac edition's groups,
    `seven_string` (731 edits: the game's arrays for six strings grown to eight), `seven_line` (7 edits: the section
    string mask's bits of strings 6 and 7) and `plain_packages` (2 edits and a mid point on the song file's decrypt),
    146 mid points of the Seven-String Guitar, and two groups the Mac has not: `seven_glow` (3 edits) and
    `seven_barre` (1), the fret range glow's and the barre markers' `Entity_SetScale` calls, which this game's edits
    inject with the scale a mid point at the same address put in `ecx` (`seven_frg*_scale`, `seven_pubbc_scale`), so the
    mod switches them on only with those points taken (the Mac calls it from the C of the points `*_setscale`, `none`
    here). The built-in fixes' twenty-five mid points are the Mac's: the eight `fps_*`, `tuner_skip_offer`,
    `manifest_request`, `manifest_response`, `fs_mount`, `fs_exists`, and the twelve of the stock-game fixes. The 35
    points only the Mac needs are `none` here. The checks of the two tables are the Mac's
    ([Mac design](../mac/DESIGN.md)).
  - **Files** (`rc_file_provide`, `rc_file.h`): the same interface as the Mac edition's. The Win32 seam's opens for
    reading, reads, seeks, sizes, attributes, finds and mapped views (`win32_kfile.c`, `win32_ksync.c`) go through the
    runtime's `rc_file_*`, which ask the mod's provider first. The provider sees host paths, after the seam's mapping of
    `C:\Rocksmith2014` and its lookup without case.
  - **Drawing.** The render API (`rs_render.h`, [METAL.md](../mac/METAL.md#render-api-shimsincluders_renderh)) is in
    libRSOpenGL, under the D3D9 layer. The overlay API is the Mac edition's `rsp_overlay.c`, run in `d3d9_dev_present`
    on the back buffer before it is shown.

  The rearmed-mods library (`rearmed-mods.dylib`, from 0.3.0) runs here as the same file as on the Mac. What it
  needs of the game is in the tables ("the mods library" in `tools/targets/names`).

## Installer and build

`win-x86/install/lp_install.py` does the steps (standard-library Python, only tools macOS ships).
`tools/play-native/learn-play.sh` runs all of them in a terminal, and `RS Re-ARMed Installer.app` runs the same commands
with its own steps ([Mac design](../mac/DESIGN.md#installer-and-build), which has the installer app, the flow of both
editions and the parts both share). Neither touches the Mac game install or its saves.

1. **The game** (`game-locate`, `game-space`, `game-redirect`, `game-download`): Steam's download of depot 221683, got
   as the Mac edition gets a Mac game that is not installed
   ([the game from Steam's console](../mac/DESIGN.md#installer-and-build)), with the same `guide` lines. `lp_install.py`
   has this game's figures and words, and counts the room its build needs with the download's. The exe's SHA-256 is
   checked against `target.toml`.
2. **The DLC** (`gamefiles.py dlc-fetch`): from the DLC depots, as for a downloaded Mac game. Steam can't start this game on
   a Mac, so the account's list comes from Steam's caches more often than from a ticket.
3. **The game files** (`game-copy`, `game-refresh`; `tools/play-native/gamefiles.py`, shared with the Mac install): the
   app's own copy in `LP_HOME/game`, as Steam may clear its depot folder. It is the depot folder plus the PC archives
   `*_p.psarc` of its `dlc/` and the Mac game's `dlc/`. `lp_main.c` refuses to start without the copy's
   `.rearmed/manifest.json`.
4. **The Microsoft DLLs** (`redist`): from Steam's Common Redistributables on the Mac
   (`Steamworks Shared/_CommonRedist`), else Microsoft's two redistributables downloaded with `/usr/bin/curl` (on
   Linux, by Python; SHA-256 pinned; the only network access besides Steam), or a folder given with `--from`. `/usr/bin/tar`
   unpacks the cabinets; every DLL's SHA-256 is checked. D3DCompiler_42 is written rebased.
5. **The code image**: from a capture folder when one is given (`lp_image.py`); else the pinned image an earlier run
   made; else the copy's exe unpacked with the seed (`game-image`; the seed is `LP_SEED`, `win-x86/unpack/seed.bin`, or
   in the installer app's Resources). Without any, `harvest-export` writes the harvester folder to take to the PC and
   the run stops ([Getting the game image](#getting-the-game-image)).
6. **The build** (`build`, `lp_build.py`): each translation is keyed by the SHA-256 of its input, its options,
   the translator's sources, the Python and Capstone versions, and the compiler and runtime headers. A step
   whose key matches is skipped, a stopped run continues, and after an update only what changed is redone. A key
   is deleted before the step it vouches for is redone, so a stopped run never leaves stale output. About 25
   minutes the first time on an M2, with a peak of about 2 GB in the build folder.
7. **The install** (`app-install`): one ad-hoc signed bundle, `~/Applications/RS Re-ARMed Learn & Play.app`:
   `Contents/MacOS` has `rs2014_lp`, `libRSOpenGL.dylib` and `libnetguard.dylib`, `Contents/Resources` the game image
   (`lp_game.exe`), the DLL images, the shader corpus and the game's icon. It sets no environment; `lp_main.c` takes its
   folders from `~/Library/Application Support/RS Re-ARMed/learn-play/` (`LP_HOME`), and the built-in mods switched off
   and the other switches set from `settings.env` and `options.env` there (`lp_settings.c`, the Mac launcher's rules:
   only their nine and 39 keys, and a value in the environment wins), read before `mods_guard`, so the start again with
   the network guard keeps them.
8. **Clean** (`build-clean`): the intermediates go; the translated libraries (about 140 MB) stay as the
   cache that makes the next run skip to the link.
9. **The shaders** (`tools/play-native/warm-shaders.sh`, the Mac edition's): the installed app's `--warm-shaders`
   ([Shader corpus](#shader-corpus)).

The installer's Refresh Game Files button runs the installed `gamefiles.py refresh`, and its Settings and switches…
sheet, with Learn & Play chosen, writes `learn-play/settings.env` and `learn-play/options.env`, as it writes the Mac
edition's ([Mac design](../mac/DESIGN.md#installer-and-build)).

On x86-64 Linux (not released) the Linux edition's setup takes the same steps with the same tools
([Linux design](../linux/DESIGN.md#installer-and-build)), with `cab.py` reading the cabinets (GNU tar can't) and
`linux/install/lp_build_linux.py` in the place of step 6: `lp_build.py`'s units and keys, compiled by the player's
clang or gcc and linked with the AppImage's `lp-host.o`. Its Settings and switches page writes `learn-play/settings.env`
and `options.env` as the Mac sheet does; on Linux `lp_settings.c` also takes four of that edition's sound switches
from them (`lp_linux_options_keys`).
