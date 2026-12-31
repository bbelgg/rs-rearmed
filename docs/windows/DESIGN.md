# How the Windows port works

The Windows port makes a native arm64 Mac app, RS Re-ARMed Learn & Play. It starts from the 32-bit Windows build of
Rocksmith 2014 that comes with Learn & Play (Steam depot 221683). At build time, the shared recompiler's 32-bit front
end translates the game's code and the Microsoft DLLs it loads to C
([recompiler](../recompiler/README.md#the-32-bit-front-end-windows)). Underneath, a Win32 seam on macOS stands in for
Windows. The port reuses the Mac edition's renderer, Steam layer and audio policy.

For players: [INSTALL.md](INSTALL.md). Status: [PLAN.md](PLAN.md).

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
| Libraries | native replacements (overrides) | Microsoft's DLLs, translated; on Linux native (not released) |

The gameplay is the same C++ source compiled twice, so once translated it behaves the same. Learn & Play looks like
the PC game, drawn through the same Metal renderer.

## Getting the game image

The exe on disk is packed with VMProtect: the real `.text`, `.rdata` and `.data` exist only in memory while the game
runs. `tools/targets/win-x86/target.toml` pins the exe by size and SHA-256.

**With the seed.** The released installer carries a seed: a small piece of VMProtect's state, with no game code in it.
With it, `win-x86/unpack/lp_unpack.py` runs the exe's own decompression in Unicorn on the Mac. `lp_image.py` makes the
game image from the result. This needs nothing more from the user ([win-x86/unpack](../../win-x86/unpack/README.md)).

`lp_install.py build` refuses any image but the pinned one. That catches an image with pages missing: its `.text` is
right, so it would build and then crash at the start. `learn-play.sh` and the installer make such an image again from
the seed.

**Without the seed**, a build starts from a capture. The user runs the game once, on a Windows PC where they own it,
with the harvester ([win-x86/harvest](../../win-x86/harvest/README.md)). The harvester reads the game's memory with
`ReadProcessMemory`. It uses no debugger and no injection, so the anti-debugging doesn't trigger. It records the
game's pages and each loaded module's exports. `--unpinned` lets a capture's image through, as it can differ from the
pinned one.

**The image.** `win-x86/image/lp_image.py` builds a PE of the game alone, at the base it ran at (0xf80000). The PE
has:

- the true section table;
- `.data` as at load;
- an import directory over the real IAT;
- a rebuilt relocation table. The game's own is inside VMProtect's packed data, and the recompiler needs one to find
  functions reached only through pointers;
- the entry point `WinMainCRTStartup`;
- the VMProtect sections, without the execute flag.

Words that only look like pointers are kept as they were. Moving them corrupts the SNG signature key, and then no
song loads.

**Imports.** VMProtect encrypted 506 of the 585 import slots, and replaced the call sites with single-use stubs.
`win-x86/imports` names the plain slots from a capture's exports (`lp_slots.py`). It runs each stub site as a black
box until it reaches an export (`lp_wrappers_run.py`, `lp_wrappers.py`). The results, `wrappers.tsv` (3,841 rows)
and `slots.tsv`, hold addresses and names only, so they are committed. They are passed to the translator with
`--wrappers`. No game function is virtualised: a sweep of `.text` finds no transfer into VMProtect code other than
the import stubs.

RS Re-ARMed ships no game code. The seed holds none, and a capture is the user's own game's data, which stays on
their machines.

## Translation

`win-x86/install/lp_build.py`, run by `lp_install.py build`, translates six images with `gen_image_pe.py`:

- the game (about 62,000 functions);
- five DLLs as modules:
  - msvcr100, msvcp100 and d3dx9_42, at their preferred bases;
  - D3DCompiler_42, rebased to `0x11000000`;
  - bink2w32, rebased to `0x12000000`.

On Linux it leaves out the last three, as the program has native code in their place ([D3DX](#d3dx),
[Video](#video-bink)).

It compiles each tree with a small ninja-subset runner of its own, and links with `win-x86/build/build.sh`. So CMake
and Ninja aren't needed. `win-x86/build/` also has the scripts to do each step by hand
([win-x86/README.md](../../win-x86/README.md)).

The front end, its memory-order fences, the relaxed functions and the stack check are described in the
[recompiler](../recompiler/README.md#the-32-bit-front-end-windows).

### What the build leaves out

On Linux the build leaves out what the game can't reach (not released): 14,200 of the 61,800 functions it translated
before, a quarter of the code. The setup takes less time for it, and the program is smaller
([figures](../linux/details/PERFORMANCE.md#the-build-memory-and-time)). The Mac's build still translates everything, until
this has been built and played there ([PLAN.md](details/PLAN.md#open-issues)). There are three parts.

**The old online services**: 6,564 functions, 1.1 MB of the game's code. These are Quazal Rendez-Vous and UbiServices,
the OpenSSL, cURL, zlib and cJSON they bring, and the connection layer's side of them. The online stub answers the
game's calls before they get there ([Online services](#online-services)).

- **The list** is `tools/targets/win-x86/drops.map`, function by function. Other code lies among them: 185 functions of
  Scaleform's, and 19 small ones that the linker shares with the rest of the game.
- **46 start-up functions** of theirs are still called, from the game's list of initializers. An empty function stands
  in for each.
- **How it was made.** From every place where the game is entered: its entry point, its list of initializers, its
  exports, and every function the tables name, for the native code or a mod. From there, by each call, jump and address
  in the code reached, and each pointer in the data reached. The slots that the online stub fills were left out of it.
  What only those slots lead to is on the list, with what nothing leads to in the same libraries.

**Crypto++**: 2,036 functions, about 240 KB. Three of them are the calls the game makes of that library, which are
[native](#libraries) on Linux. The others are what only those led to: the list is in the same file (`crypto_code`), made
the same way.

- `win32.list` marks the three `wrap`, to have the originals beside the native ones for `LP_NATIVE_CRYPTO`. A build that
  leaves the library out has no originals. With the switch at `0` or `check`, the log then says so, and the native ones
  run.
- The profile's Rijndael code isn't Crypto++'s, and keeps its originals.
- The Mac's builds, whose game still runs its own encryption, keep all of it, with `RS_BUILD_ONLINE=0` too.

**What nothing refers to**: 5,570 pieces that the translator took for functions.

- 5,075 came from its last pass, which takes what is left between the functions for more of them. In this game that is
  nearly always the alignment before a loop. The code jumps over a `lea ecx, [ecx]`, and the rest of the function was
  translated a second time from there.
- 495 came from words of the rebuilt relocation table that only look like addresses
  (`tools/targets/win-x86/false_relocs.map`, [the image](#getting-the-game-image)).
- `gen_image_pe.py --no-gaps` leaves out both, and the last pass in the DLLs too
  ([recompiler](../recompiler/README.md#pe-images-several-per-process)).

**If the game gets to one all the same**, the run ends, and the log says where it went: `the game went to 0x…, which
this build leaves out`. Please report that line. A build with everything in it plays on meanwhile.

**`RS_BUILD_ONLINE`** decides when the game is built: `1` builds everything in, `0` leaves it out. Without it, Linux
leaves it out and the Mac builds it in. On Linux it is also a setting under Advanced, **Build the old online code too**.
It is for developers who want the old code at hand. The code goes nowhere: the offline Steam layer, the online stub and
the refused network calls are the same either way.

## Per-game tables

`tools/targets/win-x86` has the Learn & Play image's names:

- `symbols.map`: 1,540 of the 1,824 symbols read. Each of the rest has an `unsupported` line with the reason: inlined,
  folded or specialised by LTCG, or no counterpart.
- `offsets.map`, `edits.map`, `mids.map`, `relaxed.map` and `likely.map`.
- `target.toml`: the pins (the depot, the manifest, the exe and DLL hashes, the build figures).

The build uses the tables for the hook points, for what a mod asks for by name, and for the built-in fixes. As with
the Mac edition's overrides, the fixes name every function, global and field of the game they touch
([tools/targets/README.md](../../tools/targets/README.md)).

The other addresses the build needs are in `win-x86/imports/*.tsv` (the import sites) and `win-x86/online/names.tsv`
(the vtables the online layer patches, with their Mac counterparts). The Mac edition's overrides are not built here.

## Runtime

The 32-bit runtime is `tools/ws7/recomp/runtime/rc32_*`
([recompiler](../recompiler/README.md#pe-images-several-per-process)).

- **The 4 GB guest window.** arm64 macOS keeps the low 4 GB unmapped. So the runtime reserves one 4 GB region, and
  every guest access is `rc_mem + (uint32_t)addr`. Everything the guest holds a pointer to lives inside it: images,
  guest heaps, stacks, TEBs, and objects such as Steam interfaces, D3D9 objects and COM vtables. A thread that ends
  gives its stack, TEB and TLS blocks to the next (`rc32_thread_end`), so short threads don't use the window up.
- **The image registry** maps each image at its base. It binds the imports between images, data exports included
  (`msvcrt.dll` is an alias of msvcr100). It runs `DllMain` in dependency order. It answers `GetModuleHandle`,
  `GetProcAddress` and `LoadLibrary` for translated modules. D3DCompiler_42 is deferred: d3dx9 loads it with
  `LoadLibraryA`.
- **SEH** covers the game's `__try` blocks, C++ exceptions, `setjmp`/`longjmp` and the anti-debugging checks
  ([recompiler](../recompiler/README.md#seh-and-c-exceptions)). A fault in guest code is not an exception here: it
  ends the process, and the fault is logged.
- **Memory order.** As on the Mac, translated code is compiled for x86's order, which the game relies on between its
  threads. The exceptions are the relaxed functions of `tools/targets/win-x86/relaxed.map`
  ([recompiler](../recompiler/README.md#memory-ordering)).
- **The start.** `win-x86/app/lp_main.c` registers the native overrides, binds the images and installs the online
  layer. Then it calls `WinMainCRTStartup` on a thread with a large host stack. An import that no image exports goes
  to the Win32 seam by name (`win-x86/shims/win32_dispatch.c`). The import's first call is logged. From the second on,
  its thunk calls the host's function itself (`rc32_import_direct`).

## Platform

`win-x86/shims` is as much of Windows as the game and the DLLs use, on POSIX and Cocoa.

- **kernel32** (`win32_kernel32.c`, `win32_kfile.c`, `win32_ksync.c`):
  - Files. The game folder is `C:\Rocksmith2014`. It is read-only, and its writes are redirected to the user folder.
    `C:x` paths are relative to the drive's current directory. A path that starts with a slash is a host path only
    inside the game folder, the user folder, or a folder the seam handed out.
  - Threads, events, mutexes and semaphores.
  - Waits. Each wait sleeps on its own condition, and only its objects wake it. `LP_WAKE_ALL=1` broadcasts instead.
  - TLS and FLS, and time.
  - The heap (`win32_heap.c`, not released). One heap stands behind `HeapAlloc`, `GlobalAlloc`, `LocalAlloc`,
    `CoTaskMemAlloc` and `SysAllocString`, so a block from any of them can be freed by any other. A thread keeps the
    blocks it frees and takes from them again without a lock. Blocks over 32 KB are joined with their free neighbours.
    1.24.0's heap had one lock for every thread, the sound's too. It is still there for one release (`LP_HEAP=old`), and
    is what runs on the Mac, iPhone and iPad until somebody has played with the new one there.
  - `GetVersion` answers 6.x, so the game takes its Vista paths.
- **user32** (`win32_user32.c`): window classes, the message queue, `SetWindowLong`, `MoveWindow`, and system metrics
  from the real screen. The host window is `win-x86/app/lp_window.m`.
- **The rest** (`win32_misc.c`):
  - advapi32 (no registry);
  - ole32 (one apartment; the audio classes);
  - shell32 (`ShellExecuteA` opens nothing);
  - setupapi (no devices);
  - rpcrt4, dinput8, gdi32;
  - xinput1_3 (no controller);
  - avrt.dll: all six MMCSS functions, which PortAudio's WASAPI start-up needs.
- `win32_guestobj.h` makes COM objects as guest vtables of stdcall host cells. Every COM face here (audio, D3D9,
  Steam) is built this way.

### Screen and window

**The desktop.** The game sees the host's main screen as its desktop, through `GetSystemMetrics`,
`EnumDisplaySettings` and the D3D9 display mode. The size is in points, or in backing pixels with
`RS_METAL_RETINA=1`. `RS_METAL_SCALE` scales it by a percentage, by the Mac edition's rule
(`shims/platform/include/rsp_scale.h`). `RS_D3D9_DISPLAY=WxH` overrides it.

**Scaling.** When the game's pixels and the screen's differ, `lp_window.m` asks libRSOpenGL to present the back
buffer at the screen's pixel size, never larger than the screen (`rs_gfx_set_output_size`).

- With fewer game pixels than the screen's (points on a Retina screen, or a scale below 100), each frame is scaled up
  with MetalFX, before the layer fits it to the window, as on the Mac
  ([Mac METAL.md](../mac/METAL.md#metal-core-shimsopenglsrcmetal)).
- With more game pixels, each frame is scaled down to the screen's pixels (supersampling). This happens with a scale
  above 100 on a screen that isn't Retina (or with `RS_METAL_RETINA=1`), and with a back buffer larger than the
  screen. Without it, the layer would fit an oversized back buffer itself.

A window the user resizes becomes the game's resolution, at the same scale.

**Window modes.** `[Renderer.Win32] Fullscreen` in `Rocksmith.ini` sets the mode. In the game it is Options > Visual
Settings > Windowed Mode.

| `Fullscreen` | Device | Window |
|---|---|---|
| `1` Non-Exclusive Fullscreen (the default the game writes) | windowed, the desktop's size | borderless over the screen |
| `2` Exclusive Fullscreen | full screen, `ScreenWidth` x `ScreenHeight` (0: 1280x720) when that is a display mode here. Else the size the game picks (the desktop's), which its settings then take | borderless over the screen, the back buffer letterboxed; the display mode never changes |
| `0` Windowed | windowed, `ScreenWidth` x `ScreenHeight` | a titled, resizable window of that size in points, shrunk to fit the screen |

Changing the mode in the game resets the device and restyles the window at once: `SetWindowLong` calls
`lp_window_style`, and `IDirect3DDevice9::Reset` calls `d3d9_platform_resize`. `RS_FULLSCREEN=1|0` pins the mode.

The Metal layer's drawable is always the back buffer, shown aspect-fit in the window. The pointer goes back through
the same fit. The rules are plain C, in `win-x86/app/lp_screen.c`.

**Any shape.** The game draws at its back buffer's shape, as the Mac game does. The switch is the Mac edition's
`RS_WINDOW_ANY_SHAPE`, on unless `0`. The original draws 16:9 at any resolution. Its camera setup and its
`GRDisplayRatioAdjuster`, which squeezes the picture into a 16:9 band with bars, both go by one 16/9 constant.
Nothing else reads that constant. So `lp_game_shape` (`win-x86/shims/win32_overrides.c`) sets it to the back
buffer's width / height at each `CreateDevice` and `Reset`, on the game's thread, before its next frame.

**A resolution that isn't a display mode.** The game is offered the standard display modes no larger than the desktop,
and the desktop's own (`d3d9_main.c`). The desktop is at `RS_METAL_SCALE`'s percentage. So a resolution chosen at one
scale, on one screen or with `RS_D3D9_DISPLAY` may not be listed at the next start. For example, 1920x1080 isn't at 50%
on a 1920x1080 screen.

- **The fault.** With Exclusive Fullscreen the game then makes its device at a listed size, the desktop's, but keeps the
  saved resolution in its settings. A few frames later it reads through null and ends (`signal 11: guest address 0x14`).
- **The original** presumably does the same on Windows with a saved mode the adapter doesn't list, such as after a move
  to a smaller monitor. That is inferred, not run on Windows: its own code crashes the same way here at 100%, with
  2560x1440 saved on a 1920x1080 screen.
- **The fix** (`win-x86/shims/win32_overrides.c`) looks at each `CreateDevice` or `Reset` of a full-screen device at the
  desktop's size (`d3d9_game_device`). That is the size the game falls back to in every case seen. In the frame after
  it, the game's thread gives the settings the device's size. It uses the game's own settings calls, as a pick in Visual
  Settings does, and logs `lp: Exclusive Fullscreen at WxH is not a display mode here`. A full-screen device at another
  size is a listed mode, and the game isn't called.
- **The result**: the game renders at the scaled desktop's size, as the scale means it to, and saves that size with its
  settings.

**Resizing.** As on the Mac, a window the user resizes, or takes in or out of macOS full screen, becomes the game's
resolution. The game has no path for that: its window procedure takes no `WM_SIZE`. So `lp_window.m` asks
(`lp_request_resolution`). The game's thread applies the size at its next `PeekMessage` (`w32_pump`), with the
game's own settings calls, as its F11 does.

This happens only in the game's Windowed mode. In its full-screen modes the device keeps its size. A window that
shows them (`RS_FULLSCREEN=0`, or Control-Command-F from the borderless full screen) has the layer fit that back
buffer.

A size asked for while the game mounts its archives, about two seconds after the start, waits (not released).

- **The fault.** For seven frames of that mounting (0.2 s here) the engine doesn't find its shader caches. A Reset
  makes it load its shaders again from them, and it doesn't try twice. So a Reset in those frames left the whole run
  without most of its shaders: a menu room without its floor and logo, and a grey highway and amps in a song. The game's
  own `Videodump.txt`, in the user folder, then has `No shader found for object`.
- **The original** presumably does the same when F11 is pressed in those frames, which resets the device too. That is
  inferred from its code, not run on Windows. F11 in those frames isn't covered here either.
- **The fix** (`w32_pump`): before it applies a size, the game's thread asks the engine whether it finds a shader cache
  (`engine_file_access`). Until it does, the size waits, for 20 seconds at most, and the log says
  `lp: the window's size waits`.

**Display sleep.** The screen saver and display sleep stay off while the game is open. `lp_window.m` holds a
display-sleep assertion from when the window is made until the process ends, as the Mac game's view does. It holds none
in an offscreen run (`LP_OFFSCREEN=1`).

**Pacing.** The frames follow the display's refresh rate: the layer holds each present for a refresh.

- A hidden window (covered or minimised) has no layer pacing its presents. So `lp_window.m` gives the D3D9 layer the
  display's period, and Present keeps to it (`d3d9_present_wait`).
- `RS_FPS=N` fixes a rate, as in the Mac edition, with the Mac's rule and clock
  (`shims/platform/include/rsp_fps.h`). `lp_window.m` takes the layer's vsync off and gives the D3D9 layer a period
  of 1/N s. Present keeps to it whether the window shows or not.
- The Mac's render thread waits before a frame. Here the game's own thread makes the frames, so the wait is at the
  end of Present.
- Present also turns an autorelease pool of the thread's own each frame. The game's thread has no run loop to empty
  one. Without it, what the Metal backend autoreleases on the thread during a frame (render encoders, a buffer's old
  storage) would stay for the whole run.

**On x86-64 Linux** (new in 1.24.0) the window is SDL 3's, `linux/lp/lp_window.c`, with this one's switches, modes and
log lines. The game's thread presents there too, through OpenGL rather than a Metal layer. The one EGL context passes
between the threads that call the device ([Linux design](../linux/DESIGN.md#screen-and-window)).

## Renderer

### Direct3D 9

The game renders with Gamebryo's `NiDX9Renderer` and Scaleform's D3D9 HAL. `win-x86/shims/d3d9` implements the
subset of `IDirect3DDevice9` they use, on the same `gl*` entry points the Mac game calls. So the Metal core and its
caches are shared with the Mac edition ([Mac renderer](../mac/METAL.md)).

Only Metal presents to the window: `rs_gfx_create_layer` has no OpenGL path. So `RS_GL_BACKEND=gl` runs offscreen.
The D3D9 tests use it, on both backends.

- **States and draws**:
  - vertex declarations and FVFs, render and sampler states, and state blocks;
  - `DrawPrimitive` and `DrawIndexedPrimitive`, and their `UP` forms;
  - `Lock`/`Unlock`, render targets, `Clear`, `StretchRect`, `ColorFill` and `Reset`;
  - the D3D9-to-GL conventions: the half-pixel offset, the depth range, row-major constants and BGRA vertex colours.

  X8R8G8B8 textures sample with alpha 1, as Bink writes 0 there.
- **A draw that reads its own render target.** The tuner blurs the glow of the peg to turn in place, with two draws
  that sample the texture they draw into, as the Mac game's tuner does. About a hundred draws in the first frames
  after the start read a screen-sized target the same way. Direct3D 9 leaves that undefined. The graphics cards the
  game was made for give the draw what was drawn before it. The layer passes the draws on as they are, and the Metal
  core gives each a copy of its target ([Mac renderer](../mac/METAL.md#metal-core-shimsopenglsrcmetal)). Without
  the copy, the glow is missing, and with a back buffer of 1102x717 or 1104x718 the tuner turns purple from its right
  edge.
- **The way in.** The game calls the device's methods through their tables, about 5,300 times a frame in a song, for
  310 draws. The look-up that each such call makes answers with the method itself (`W32_IN`,
  `win-x86/shims/win32_guestobj.h`), as it does for a translated function, so the call goes straight there. Every
  other host function is reached through a cell of its own. `LP_HOST_DIRECT=0` sends all of them that way. So do
  `LP_FRAME_CALLS=1` and `LP_LOG=3`, which time and log each call.
- **Objects.** What the game has of the layer's objects lies in one array of its memory. An address is an index into
  the layer's own table, so nothing of the game's memory is read to find an object.
- **The device's lock.** On the Mac it is a mutex, and the context is made current under it. On Linux, having the
  context is the lock ([Linux design](../linux/DESIGN.md#screen-and-window)).
- **Dynamic buffers.** An `Unlock` of a dynamic buffer only marks the range. A draw uploads the part it reads
  (`LP_D3D9_EAGER=1` uploads at `Unlock`). The game locks its 1 MB dynamic vertex buffer whole about 2,900 times a
  second. The part an indexed draw reads comes from its smallest and largest index. The layer keeps those for the last
  ranges drawn of each index buffer until that buffer is written again, and looks for new ones with SSE2 or NEON
  (`d3d9_minmax.h`).
- **Dynamic buffers on Linux** (new in 1.24.0):
  - The upload is written without waiting for the GPU, through an unsynchronized map, while every lock since the
    buffer's last `DISCARD` had `NOOVERWRITE`. That is the game's promise that it writes nothing a draw already made
    reads. After any other lock the upload is `glBufferSubData`.
  - The reason: on a Raspberry Pi 5, Mesa's `glBufferSubData` into a buffer the frame draws from waited for the GPU,
    6-9 ms a draw.
  - Where Mesa runs its own thread for OpenGL (glthread: AMD's driver and zink do by default), the uploads stay
    `glBufferSubData`. A map waits for that thread, and the driver copies a `glBufferSubData` rather than wait.
  - `LP_D3D9_UNSYNC=0` keeps the uploads `glBufferSubData` everywhere. `=1` maps with glthread too.
  - `LP_D3D9_MAPPED=1`, the Android app's default, goes without the map and unmap too: a dynamic buffer's storage stays
    mapped, and an upload is a copy. The main menu uploads about 120 times a frame and its question before leaving 20,
    and on a phone the menu was the slower by far. A DISCARD, and a lock that is neither DISCARD nor NOOVERWRITE, takes
    another of the buffer's storages, of up to sixteen, that a fence says the GPU is done with.
  - With those maps an event query is answered once the GPU has reached it (a GL fence). A game may wait for one before
    it writes over what earlier draws read. Elsewhere the query is answered at once, as GL keeps a `glBufferSubData`
    after those draws.
- **Shaders.** `d3d9_shader.c` translates SM2 and SM3 bytecode to GLSL 1.20, the dialect the GLSL-to-MSL path takes.
  All 1,226 shaders in the game's files translate. The corpus and the warm-up compile the programs ahead
  ([Shader corpus](#shader-corpus)).
- **Fixed function** (`d3d9_ffp.c`). Gamebryo sets fixed-function state every frame, and keeps a fixed-function
  shader for meshes without one. A draw with no vertex shader, no pixel shader, or neither, gets a generated program.
  The program is cached by the state it depends on: positions, transforms, per-vertex lighting, texture coordinates,
  fog, and up to 8 texture stages. These are logged once and not implemented: vertex blending, sphere maps, bump
  mapping, `PREMODULATE`, user clip planes and point sprites.

### Native drawing

New, on Linux (`win-x86/shims/win32_draw.c`, and `win32_render.c` for what asks nothing of Direct3D). Gamebryo's
renderer hands each mesh's states, textures, constants and vertices to Direct3D. In a song, those functions of the
engine and the layer below them took two fifths of the game thread's time. These are native now, and call the layer's functions where the engine calls the device's methods:

| Function | What it does | What is saved |
|---|---|---|
| `batch_draw` | goes through the meshes and their passes, with eleven methods of the shader's for each | the calls through tables, and most of the methods themselves |
| `properties_set`, `state_group_set` | the states of a mesh's properties, and a shader's or a pass's own | the same |
| `pass_textures_set` | a pass's textures, stage and sampler states | the same, and looking at each of 47 states a stage for the few it has |
| `pass_programs_set`, `constants_set` | the two programs and their constants | the camera's and the mesh's matrices: each product is made once, not for every constant that wants it |
| `vertex_constant_set`, `pixel_constant_set` | one constant of floats, for the engine's functions that still work one out | a copy through Windows' `memcpy_s` |
| `constants_send` | the constants gathered for a draw, to Direct3D | the calls |
| `mesh_drawn` | one mesh, put into a batch of its own: what is seen is drawn so, mesh by mesh | the calls through tables |
| `mesh_textures_find` | which of a mesh's or its lights' textures each stage of a shader samples, looked up for every mesh | two calls of Windows and two locked instructions a stage, by which the engine counted itself in and out of it |
| `mesh_textures_find_plain` | the same for the engine's second kind of shader, which numbers the lights another way | the same |
| `mesh_place_set`, `renderer_place_set` | the matrix of a mesh's place, and two directions turned into the mesh's own | the x87's stack; the sums are the same, in double precision |
| `mesh_streams_set` | the vertices and indices, written to their buffers when they have changed | one of two copies: the bytes go from the mesh to OpenGL, not through the buffer's copy in the game's memory. And the vertices that no draw reads (below) |

- They read and write the engine's own records as the originals do, and ask Direct3D for the same in the same order. A
  matrix product is still D3DX's.
- Of the constants that the engine knows by a number, the matrices of the camera and the mesh are native, and the rows of
  four floats: the material, the camera's place, the fog. A mesh's bones, its lights, the matrices of its textures and the
  times are the original's.
- They ask for the records of several objects at once, before they read them. Waiting for the game's data in memory was
  the largest part of the thread's time.
- A shader class with a method of its own gets that one called. Whatever a native function doesn't know goes to the
  original: a texture that isn't made yet, a light's constant, a buffer that is locked, a texture that a light casts by a
  matrix of its own.
- None of them is a hook point. A mod that puts its own method into the device's table wouldn't see these calls. No mod
  is known to do that.
- **Only the vertices that the draws read are copied.** From the start through 45 s of a song, the game sent 23.9 GB of
  vertices, and its draws read 1.5 GB of them. It keeps room for many more than it has, and sends the room.
  - A stream that the engine writes for every draw: the draw's indices and its number of instances say what it reads
    (`d3d9_buffer_fill`). The rest is not copied, as the stream is written again before the next draw.
  - A large static buffer that is written again (`d3d9_buffer_from`): each draw copies what it reads that isn't copied
    yet, from the stream's own memory. That stays as it is until then: whoever writes into a stream marks it, and it is
    sent again before the next draw. The engine frees a stream's memory early only when it is written once, and those
    are copied whole. These copies don't wait for the GPU either, where a dynamic buffer's don't. After a `Lock` that
    writes they are `glBufferSubData`, until the stream is written again (not released).
- A stream that has no buffer yet gets one from the engine's own function, at its place in the order. To leave the whole
  mesh to the original for one new stream would have it lock the buffer that the mesh's other streams share.
- A `Lock` of a buffer that was filled this way brings its bytes back first, from the stream or from OpenGL, which can
  wait for the GPU. The log says so the first time.
- `LP_NATIVE_DRAW=0` runs the game's own functions. `LP_NATIVE_DRAW=check` runs both: the native one only says what it
  would write and ask for, the original does it, and the two are compared.
- On the Mac the game's own functions run, until somebody has run the native ones there
  ([PLAN.md](details/PLAN.md)).

### Shader corpus

This works as on the Mac ([METAL.md](../mac/METAL.md#shader-translation)). The MSL is made at build time from the
user's game files, and kept in the app (`Contents/Resources/rsmsl-corpus.bin`). `rsmsl_translate` finds it, and the
install's warm-up compiles it. What differs is where the shaders come from, and how they pair.

**Where a program comes from.** Every shader the game creates is bytecode in its files:

- in the image (Scaleform's);
- in the Gamebryo caches `shaders/generated/*.cache` (the standard material's);
- in `shaders/dx9/*.vso` and `*.pso`, and in the effects `*.fxo`, of `static.psarc`.

The game links `D3DXCompileShader` but never calls it ([D3DX](#d3dx)).

**Pairs.** A vertex shader's GLSL depends on the pixel shader it is linked with, so a program is a pair.

- By their semantics, 103,012 pairs could happen: far too many to make. The game has used 143.
- Every effect program seen is the vertex and pixel shader of one `.fxo`, or a `.vso` and `.pso` of one name. So all
  of those pairs are made (208).
- For Scaleform's and the standard material's shaders, nothing in the files says which pairs. Those come from runs.
  `win-x86/shaders/programs.tsv` lists each program seen, as `pair VS PS` (hashes of the bytecode), or as
  `ffp VS PS KEY` with the fixed-function state key. It holds no shader text or bytecode, so it can be in the
  repository. `record_programs.py` adds a run's `LP_SHADER_LOG` to it.
- The Guitarcade's games need a guitar to get past calibration, so only their effects are in.

**The build.** `tools/metal/make-corpus.sh --learn-play` takes the shaders of `static.psarc`.
`win-x86/shaders/lp_shaders.c` looks through them and the image for bytecode. It writes the GLSL of each listed
program with the layer's own `d3d9_sm_glsl` and `d3d9_ffp_sources` (`d3d9_ffp_gen.c`, which depends on the state key
alone), plus the layer's blit. Then come the Mac's steps: `build-msl-corpus.sh --pairs`, `msl_verify
--translate-only` and `merge_corpus.py`. A failed corpus doesn't fail the build.

**The warm-up.** `--warm-shaders` in `lp_main.c` calls `rs_gfx_warm_only`, before anything of the game is loaded.
It is the loop the Mac app runs ([METAL.md](../mac/METAL.md#safe-load)).

There is no safe load. On the Mac its reason is the loading screen's race with a fast-load `cache.psarc` and a busy
CPU. The [loading-screen fix](#built-in-fixes-and-mods) covers the race itself. After the warm-up, nothing here keeps
the CPU busy while the game loads ([PERFORMANCE.md](details/PERFORMANCE.md#shader-preparation)).

A program the list doesn't have is compiled when the game first draws with it. It is kept in the disk cache, and
warmed from the manifest at the next start.

### D3DX

The game imports 22 functions of Microsoft's `d3dx9_42.dll`. The Win32 seam has its own in their place
(`win-x86/shims/win32_d3dx.c`, `win32_d3dx_effect.c`; new, not released). They are the default on Linux, whose setup
neither downloads nor translates d3dx9_42 and D3DCompiler_42. The Mac and iOS builds still run the translated DLLs,
until the native ones have been run there.

What the game calls, and what is native:

| Functions | What the game does with them |
|---|---|
| The matrices and `D3DXVec4Transform` | Millions of calls in a song. |
| `D3DXCreateBuffer`, the constant table, a shader's version and inputs, the two profiles | Gamebryo loads its compiled shaders with them (`.vso`, `.pso`, the `.cache` files). Scaleform asks for the constants of its own shaders, which are in the image. |
| `D3DXCreateEffect` | The 23 compiled effects (`.fxo`) of `static.psarc`, all at the start: the picture's effects after the 3D, the glass, the strings' glow. |
| `D3DXGetImageInfoFromFileInMemory` | 13 textures, whose models ask for them to be read straight into the renderer: a bass amp's and an unused light's. The native one says it doesn't know the file, and the game reads it itself, as it does its other 5,430. |

**Effects.** An effect has parameters, techniques, and for each technique a pass: two shaders and a few render states.
For each draw, Gamebryo sets the parameters and begins the pass. The native `ID3DXEffect` then gives the game's state
manager the pass's states and shaders, its samplers' states and textures, and the constants. Nine of the effects have
a preshader: arithmetic on parameters, which runs before the draw and whose results are constants of the shader.

**What the game never calls**: the HLSL compiler and assembler, the effect compiler, the loaders of textures an effect
names, and Gamebryo's screenshot. A native function for each logs a line and fails, with no object in any of the places
the caller gave. The game looks at the errors' text after a failure, and never clears that place itself.

- Every shader and effect in the game's files is compiled, and no file names a shader's source.
- Gamebryo can write a material's HLSL and compile it when the `.cache` files don't have the shader. In the shipped game
  that step is gone: it notes the shader's key and draws the mesh plain. Seen with the caches left out: 658 shaders
  missing, no call of the compiler, grey meshes. The original does the same.

**Held to the DLL.** `d3dx_compare` gives the native functions and the translated DLL the same calls
([TESTING.md](TESTING.md#d3dx)).

- The same bits: every product and transposed matrix; the constants of all 1,555 shaders of `static.psarc` and the
  image; and for every effect, all it says of itself, everything a pass sets over 9,200 passes with random values, and
  what a call does that doesn't fit its parameter.
- An inverse matrix differs in its last bits: at most 2 units in the last place for a game's matrices. The native one is
  the nearer to the exact inverse.

**The switches.** `LP_BUILD_D3DX=1` at a Linux setup puts Microsoft's two DLLs in the program. In a program that has
them, `LP_NATIVE_D3DX=0` or `1` picks. The log's `lp: D3DX:` line says which runs.

**The translated DLLs**: d3dx9 loads D3DCompiler_42 at run time, for compiling. Their `msvcrt.dll` imports are served by
the translated msvcr100. Device calls go through the vtable to the D3D9 layer. d3dx9's SSE2 math table is what runs: the
reported CPU is GenuineIntel without 3DNow!.

## Libraries

**The open libraries inside the game** are the Mac game's on Linux, one version of each from one source
([the list](../linux/DESIGN.md#libraries)). What each does in this game is below. The log's line `lp: the game's
libraries:` says which run natively, and `[rs-mods] the 7-Zip archives:` that part (both not released).

The game needs msvcr100 and msvcp100 (VC++ 2010 SP1 x86). Where D3DX isn't native it needs d3dx9_42 and D3DCompiler_42
too (DirectX June 2010) ([D3DX](#d3dx)).

**Whose they are.** On the Mac, iPhone and iPad they are Microsoft's: the user's copies, translated with the game. None
of those, nor anything generated from them, is shipped ([INSTALL.md](details/INSTALL.md#install-from-a-clone)). On Linux
they are this project's own code (not released).

Translated, they give the guest a real stdio, locale, C++ exceptions, RTTI, iostreams and `std::string`, with exactly
the layouts the game's code expects, on the kernel32 the game needs anyway. The native ones keep those layouts. So the
Mac edition's native GNU C++ runtime (`shims/libstdcxx/gnu`) isn't needed here, on any system.

**Our own pair** (`win-x86/shims/win32_crtown.c`, and `win32_crtcpp.c` for C++; not released). The game asks the two
DLLs for 268 names. The native functions below answer nearly every call to them, and hand the rest to "the translated
export". On Linux nothing is translated, so that export is a function of this pair.

- **Two images with no code in them.** Each has a PE header, a list of exports, a cell for each function, and data. The
  runtime binds, finds and calls their functions as it does a translated DLL's. So a native function needn't know which
  pair is under it.
- **What is in it**: the exit list, `signal`, the end of the program and its message box, the locks, `errno` (a word of
  the thread's TEB), the new handler, the exceptions that the runtime itself throws and their tables of types, the names
  of types, and the odd cases that each native function leaves: a refused parameter, a buffer that is too small, an
  unusual format, a date before 1970.
- **It answers as Microsoft's does**, by Microsoft's documentation and by asking. `pair.py --own` has it say what
  Microsoft's pair said, and `pair_probe -left` makes 153,815 calls of the odd cases both ways
  ([TESTING.md](TESTING.md#tests-in-the-repository)). No line of it comes from Microsoft's source or from Wine's.
- **What differs**, none of which the game is known to meet:
  - there is no locale but "C": `setlocale` of another answers 0;
  - `fopen` refuses the modes `D` and `ccs=`;
  - `qsort` keeps the order of equal elements, where Microsoft's changes it;
  - the name for people of a type that is local to a function stays as the compiler wrote it;
  - a number that lies exactly half way at its 17th digit, a float likewise in `sscanf`, and a text of 20 digits and
    more that is as good as half way between two doubles, may round the other way.
- **All of it is native then**: the switches below that turn a native function off are for a program with a translated
  pair. In one without, they do nothing, and the log says so.
- **`LP_MSCRT=1`** at a Linux setup builds with Microsoft's translated pair instead, to compare. After such a setup it
  works at a start too, and holds until `LP_MSCRT=0`. `LP_OWN_CRT=1` at a start of such a program takes ours all the
  same. The log's `lp: C runtime:` line says which runs.
- **On the Mac, iPhone and iPad** Microsoft's stays until somebody has played with ours there.

**Wine's C runtime** ([win-x86/crt/wine](../../win-x86/crt/wine/README.md); not released, and in no package). Wine has
the two DLLs as open source, with the same exports and layouts. A script builds them, cut to the names that something
asks for, and translates them. It is a third voice for the tests, and anybody can make it, where Microsoft's needs the
DLLs. `LP_CRT=FILE` at the program's build puts it in.
- **What is left of Microsoft's** in the Linux program is what Visual C++ put into the game's own exe: its start-up code
  and the compiler's helpers, about 4 KB around the entry point, and the C++ templates the game was compiled with. The
  exe's copy protection has a C runtime of Microsoft's of its own, in the section `.UBX0`. It stays in the exe's file:
  none of it is translated, so none of it runs.

**Native math overrides** (`win-x86/shims/win32_crtmath.c`, `rc32_override_add`). The note detection calls `_CIpow`
four times per spectrum element. So every math export the five images import runs on the host's libm, with the CRT's
error rules and calling convention. The results are within 4 ulp of the translated code, and 2-6 times faster.
`div` and `ldiv`, which the menus call for each item of a list, are native with them. `LP_NATIVE_MATH=0` turns them off.

`memcpy`, `memmove`, `memset`, `memcpy_s` and `strchr` are native the same way. Each call has a store fence before it
and a load fence after it, not a fence per access. `strchr`, which only reads, has the load fence alone.
`LP_NATIVE_MEM=0` turns them off.

**Native formatting** (`win-x86/shims/win32_crtfmt.c`). The game writes its profile as JSON, one token at a time: about
270,000 calls of `vsprintf` and `_vsnprintf` at each save. It builds the text of its song lists through `_vscprintf` and
`vsprintf`. Translated, those calls made about a third of the pause on the way back to the main menu, and a quarter of
the one into Learn a Song.

- `_vsnprintf`, `_snprintf`, `vsprintf`, `sprintf`, `_vscprintf` and `_scprintf` now run on the host for what the game
  asks of them: narrow strings and characters, integers, and `%f`.
- They follow msvcr100's rules, not C's. `%f` rounds as the CRT does, from 17 digits, half up. It is made in whole
  numbers for everyday sizes (`test_digits`).
- Anything else goes to the translated export. So does every call once the game sets a locale other than "C".
- `crt_probe` checks them against the translated export. `LP_NATIVE_FMT=0` turns them off.
- `_vsnprintf_s`, `_snprintf_s` and `sprintf_s` are native too, and `_vswprintf` and `_snwprintf` for numbers (not
  released; where the functions below are).

**Native strings, numbers and calendar** (`win-x86/shims/win32_crt*.c`, not released; on by default on Linux). The game
imports 220 names from msvcr100. 198 of them run this project's code over a translated pair too: the 33 above, five more
of the formatting's, the heap's 12, the exceptions' 18, the files' 33 and the start-up's 18 (all below), and these 79,
which work on their arguments alone.

| File | Functions |
|---|---|
| `win32_crtstr.c` | characters (`isalpha`, `tolower`), strings, narrow and wide, with the `_s` and `_mbs` ones |
| `win32_crtnum.c` | `atoi`, `strtol`, `strtod` and their like, `_itoa_s`, `sscanf`, `sscanf_s`, and `swscanf_s` of numbers |
| `win32_crttime.c` | the time and the calendar |
| `win32_crtmisc.c` | `qsort`, `bsearch`, `rand`, `_splitpath`, the x87's precision |
| `win32_crt.c` | how a call reaches one, and the check |

- **They answer as msvcr100 does, not as C says.** For example `strcmp` answers 1 and `_stricmp` a difference, `strtod`
  rounds a tie down, and `sscanf`'s numbers wrap round. The rules were found by asking the translated DLL, and the
  code is this project's own. `errno` is msvcr100's own, for both sides.
- **What one doesn't handle goes to the translated export, untouched**: a call msvcr100 would refuse (its invalid
  parameter handler), a value of `strtod` close to a tie, elements `qsort` finds equal (their order is msvcr100's own
  algorithm's), an unusual format, and every call once the game sets a locale other than "C". It never does.
- **`LP_NATIVE_CRT=0`** turns them off. **`LP_NATIVE_CRT=check`** runs both on each call, and logs any difference in
  the result, `errno` or the memory written. Of `_strnicmp`'s result it compares the sign: Microsoft's answers -1, 0 or
  1, as the native one does, and Wine's a difference. Over our own pair there is nothing to compare with.
- **On the Mac, iPhone and iPad they are off** until somebody has run them there. `LP_NATIVE_CRT=1` turns them on.

The other 22 names share state with the rest of msvcr100. So over a translated pair they stay its own, and only our own
pair has them:

| Names | How many | What they share |
|---|---|---|
| what ends the program or a thread (`exit`, `_exit`, `_cexit`, `_onexit`, `_endthreadex`, `_amsg_exit`, `abort`, `terminate`, `_purecall`, `_invoke_watson`) | 10 | the exit list, the data of each thread, the message boxes and handlers |
| `signal`, `__setusermatherr`, `__set_app_type`, `_configthreadlocale` | 4 | the tables that the exception filter and the math read |
| `tmpnam`, `_getch` | 2 | little, and the game isn't known to call them |
| data (`_acmdln`, `__argc`, `__argv`, `_fmode`, `_commode`, `_HUGE`) | 6 | msvcr100's own code reads the same words |

**The native start-up** (`win-x86/shims/win32_crtstart.c`, not released; on by default on Linux). 18 names:
`_initterm`, `_initterm_e`, `__getmainargs`, `getenv`, `_errno`, `strerror`, `__sys_nerr`, `setlocale`, `localeconv`,
`___mb_cur_max_func`, `_lock`, `_unlock`, `__dllonexit`, `_beginthreadex`, `clock`, `_clearfp` and `system`, and
`swscanf_s` in `win32_crtnum.c`. A translated msvcr100's own code runs beside them, so no state may have two copies that
could come apart:

- **Some work on msvcr100's own.** `_errno` gives the address of its word, asked of it once a thread. `_lock` enters its
  critical sections. `__getmainargs` sets its `__argc` and `__argv`. `__dllonexit` works on its caller's list.
- **Some answer what doesn't change.** The environment is the one the program started with, as the game has no `_putenv`.
  `setlocale` and `localeconv` answer for "C". A call that sets another locale goes to msvcr100, and so does every one after.
- **A thread** of `_beginthreadex` is made as `CreateThread` makes one, with a frame around its function that hands an
  exception to `_XcptFilter`. msvcr100 makes its data of a thread when its code first asks for it, and its own
  `_endthreadex`, which every thread ends with, frees it.
- **`system`** starts nothing, and answers as msvcr100 does where there is no command interpreter: -1, `ENOENT`.
- **Over Wine's pair they answer as Microsoft's does**: the words of `strerror`, `system`'s `errno`, and `swscanf_s` where a
  text ends early. `pair_answers.txt` marks those lines.
- **What stays a translated msvcr100's**, as its own code reads the same state: `_onexit`, `exit`, `_cexit` and `_exit`
  (its exit list, its files and its `DllMain`), `_endthreadex`, `signal`, `__set_app_type` and `_amsg_exit`,
  `__setusermatherr`, `_configthreadlocale`, and the data `_acmdln`, `_fmode`, `_commode` and `_HUGE`.
- `start_probe` checks them against the translated exports. **`LP_NATIVE_START=0`** turns them off, and
  **`LP_NATIVE_START=check`** asks the translated ones beside, where a call can be made twice. On Apple's systems they are
  off until somebody has run them there.

**Native heap functions** (`win-x86/shims/win32_crtheap.c`, not released). The game asks for memory all the time, about
1.2 million times in three minutes. `malloc`, `calloc`, `realloc`, `free`, `_strdup`, `new`, `delete`, `_aligned_malloc`,
`_aligned_realloc` and `_aligned_free` go straight to the seam's heap ([Platform](#platform)).

- msvcr100 has no heap of its own: its `malloc` asks `HeapAlloc`, which is that same heap. So a block made by either side
  can be freed by the other.
- A call with no answer (no memory left, an alignment that is no power of two) goes to the translated export, which sets
  `errno` or throws.
- `heap_probe` checks them against the translated exports, block by block and on several threads.
- `LP_NATIVE_HEAP=0` turns them off. On the Mac, iPhone and iPad they are off until somebody has played with them there.

**Native exceptions and types** (`win-x86/shims/win32_crteh.c`, not released). Throwing, the handler of a frame with a
`try` or a destructor, `__except` and `__finally`, `setjmp` and `longjmp`, `std::exception`'s own functions, `type_info`'s
and `dynamic_cast` are this project's code: 18 of msvcr100's names. The tables they read are the compiler's, in the game's
image. The dispatcher under them, Windows' own part, is the recompiler's (`runtime/rc32_seh.c`).

- **They answer as Microsoft's do, over Wine's pair too.** Wine's differ where a caught exception is thrown again up to an
  `__except` (Wine destroys the object twice), in what `uncaught_exception` says during a structured exception, and in
  `dynamic_cast` (Wine finds a hidden base, and the first of several).
- **Frames of both kinds mix**: msvcp100's handlers call these functions, msvcr100's own few frames still use its own.
  Both keep what a `throw;` needs in the guest's memory.
- **What still goes to the translated export**: a `dynamic_cast` of a reference that fails (it throws `std::bad_cast`), a
  type's name the first time it is asked for, and `_XcptFilter` for what `signal` knows. `terminate`, `abort`,
  `_purecall` and `_invoke_watson`, which end the program, are msvcr100's.
- `pair.py` compares them, by some 200 lines that a test program says and 13 exceptions, most of which end it.
  `LP_NATIVE_EH=0` turns them off, and `=check` runs msvcr100's casts and comparisons of types beside them. On the Mac,
  iPhone and iPad they are off until somebody has played with them there.

**Native streams** (`win-x86/shims/win32_crtstream.c`, not released). The game imports 48 names from msvcp100: the
base classes of the C++ streams of characters, and a few small functions. 45 of them are functions, and all of those
are native. The other three are data and stay the DLL's: `_BADOFF`, a 64-bit -1, and the tables of `basic_ios` and
`basic_ostream`, which hold the address of a destructor each.

- The game has the rest of the stream classes compiled in, its string buffer too. So the objects keep msvcp100's
  layout, lock and locale, and the calls go through the objects' own tables, in the same order. What isn't exported is
  learned from the DLL's own constructors, once: so it doesn't matter whose DLL it is, and either side can go on with
  an object of the other's.
- An exception in the game's own buffer ends in the stream's state, as in Microsoft's. For that the native code has a
  handler of its own on the guest's chain.
- These go to the translated export, before anything was done: a stream with `exceptions()` set, one with a locale or
  with callbacks of its own, hexadecimal floats, doubles of 1e30 and up or with more than 30 digits, and every call
  once the program sets a locale other than "C". The digits of a double are always msvcr100's `_snprintf`'s.
- `stream_probe` (`win-x86/crt/tests`) makes the calls both ways, over a buffer that has room, has none, fails or
  throws. It compares the calls it gets, the results, the registers and the memory. Where a buffer fails, Wine's
  msvcp100 sets no state and catches nothing; the native functions do as Microsoft's does with either.
- `LP_NATIVE_STREAMS=0` turns them off, `=check` makes what can be made twice both ways. In a song the game calls few
  of them: `uncaught_exception`, about a thousand times, and one stream. On the Mac, iPhone and iPad they are off
  until somebody has run them there.

**Native files** (`win-x86/shims/win32_crtfile.c`, not released; on by default on Linux). `fopen` to `printf`, and
`_stat64`, `remove`, `rename`, `_mkdir` and `_getcwd`: 33 of the game's names, and those that msvcp100's file streams use.

- **A stream belongs to who opened it.** A `FILE` of msvcr100's own is an index into its private table, which nothing else can
  read, so the whole of stdio came at once. A stream made here is the host's, on the seam's file, so the files a mod serves
  come through it too. One that msvcr100 made (an encoding, a mode it refuses) is handed to it by every function.
  What waits in a native one is written at the process's end, also after an `_exit`, where msvcr100 would lose it.
- **They answer as Microsoft's**, over Wine's pair too, where that differs ([its list](../../win-x86/crt/wine/README.md)):
  the position `ftell` gives in a text whose lines don't all end in CR LF, the smaller read after a seek, `errno`, and
  32-bit answers past 2 GB from `ftell`, `fseek` from the current place and `_fstat64i32`.
- `file_probe` makes the same random calls on two copies of a file, one by each side, and compares the results and the
  files. 199,000 calls beside Microsoft's functions and 177,000 beside Wine's: none differs, but for what is known of Wine's.
- 4 MB of text by `fgets` takes 16 ms, not 43. `fprintf` of a number and a word takes 180 ns, not 620.
- **`LP_NATIVE_FILES=0`** turns them off. **`LP_NATIVE_FILES=check`** has msvcr100 read each file that is only read as well,
  and logs any difference. On the Mac, iPhone and iPad they are off until somebody has played with them there.

**Native encryption** (`win-x86/shims/win32_crypto.c`, on Linux, not released). The game asks three things of its
Crypto++, and nothing else of the game reaches that library: a song's file decrypted (AES-CTR), an archive's table
(AES-CFB), and a signature checked (DSA). The profile's file goes through a copy of the public Rijndael code instead.
All of it is answered by the source the Mac edition has (`shims/game/src/crypto_*.c`), on the processor's AES
instructions.

- The game's code hands over its own keys, as it does to its own functions. The one value the original has inside its
  code, the tables' IV, is read from the code image. No key is in this repository.
- A song file cut off inside its first 16 bytes is refused. The original read on past its end.
- `LP_NATIVE_CRYPTO=0` runs the game's own code, translated. `check` runs both and logs any difference. The Mac and iOS
  run the game's own until the native one has been tried there ([PLAN.md](details/PLAN.md#next-work)).
- With the three native, the rest of Crypto++ is dead, and Linux's build leaves it out
  ([what the build leaves out](#what-the-build-leaves-out)). `RS_BUILD_ONLINE=1` builds it in, for `LP_NATIVE_CRYPTO=0`
  and `check`.

**Native zlib** (`win-x86/shims/win32_zlib.c`, new in 1.24.0). The profile save compresses the JSON with the game's own
`compress2`, at level 9. Translated, deflate's match search was about 40% of that pause. A built-in fix gives it to the
host's zlib (zlib-ng on Linux, the system's on the Mac), at level 5.

- On Linux that makes a profile the same size as level 9 does, in half the time.
- Another zlib may make it somewhat larger. With made-up text, the classic one did (3 to 23%), in a quarter of level 9's
  time or less. The Mac's isn't measured.
- The game's inflate reads them all. `LP_NATIVE_ZLIB=0` turns the fix off.

On Linux the inflate side is native too, by the same zlib-ng as the Mac game's there (not released): `uncompress`, which
reads the archives' blocks, the songs' files and the profile; `inflateInit_`, `inflate`, `inflateReset` and `inflateEnd`,
which the menus' films and libpng call; and libpng's `crc32`. They are all the ways in.

- What a call answers, and what it leaves in the stream and in the length, is what the game's 1.2.7 does, for damaged
  data too. The stream's state is the host's, and nothing of the game's looks at it.
- `LP_NATIVE_ZLIB=check` runs the game's own beside it and logs any difference. The Mac and iOS run the game's own until
  the native one has been tried there ([PLAN.md](details/PLAN.md#next-work)).
- What is left of the game's zlib is the deflate side, for `compress2` when the native one can't. The PNG writer, which
  used it too, is native as well (below).

**Native 7-Zip** (`tools/ws7/recomp/overrides/mods/sevenzip.c`, on Linux, not released). The archives a start unpacks go
through the LZMA SDK's decoder of today in the place of the game's of 2010, and zlib-ng's CRC-32. It is the Mac game's
source on Linux too, on two hook points ([Linux design](../linux/DESIGN.md#libraries)). `RS_NATIVE_7Z=0` is the game's
own decoder, `check` both. The Mac and iOS apps don't have it yet ([PLAN.md](details/PLAN.md#next-work)).

**Native Vorbis** (`win-x86/shims/win32_vorbis.c`, not released, Linux only). Every song is decoded inside the game's
sound engine. On Linux the decoder is the one the Mac game has there too (`shims/game/src/ak_vorbis.c`, [Linux
design](../linux/DESIGN.md#libraries)), and it gives the game's own samples, bit for bit. The game's own, translated,
takes 2.8 times as long. `LP_NATIVE_VORBIS=0` turns it off; `check` runs both and compares them.

**Native Kiss FFT** (`win-x86/shims/win32_kissfft.c`, not released, Linux only). The sound engine's convolution reverb
and phase vocoder run on Kiss FFT. On Linux that is the release the Mac game has there too. It is there for one version
in both games: the game's own, translated, is as fast. `LP_NATIVE_KISSFFT=0` turns it off; `check` compares the two.

**Native JSON** (`win-x86/shims/win32_json.c`, new in 1.24.0). The songs' manifests, the profile and the menus' data are
JSON values in the game's memory. Most of what was left of the menus' pauses was the translated code that reads them.
How a value is read is one source with the Mac game's on Linux (`overrides/mods/json_values.h`).
These of the game's functions now read the same values in place:

| Function | What it did for each call |
|---|---|
| a member by name | made an interned key (an allocation, a lock, a hash table), searched with it and freed it |
| a song by a lesson's key | listed all the songs, with a reference to each, and copied each one's key |
| a tuning's name | listed the tuning definitions and formatted "string0", "string1" and so on, for every song |
| a player's record of a song | built the song's id as text and looked up three names |
| the profile as text | copied the whole tree, printed the copy token by token and destroyed it |
| the interned keys, a text by name, a text in a list, a printf into a string | the same in many more steps |
| a new member of an object (not released) | swapped it past all the others, one by one, with six counts a swap, most of them under a lock |

- Lessons asks for the song of each lesson in one go. The places of the keys passed on the way are kept that long, so
  the songs are looked through once (not released).
- A native one that meets something it doesn't know (a path, another kind of value) hands the untouched call to the
  game's own function. So does the tuning's name while a mod has a hook on a mid point inside it. Seven-String Guitar
  has two.
- A hook point the original called (`profile_of_player`) is still called.
- The last one is native on Linux alone, until it has been run elsewhere. `LP_NATIVE_JSON=1` turns it on there. What it
  took grew with the square of an object's members: reading the profile after the sign-in stood still for a second.
- `LP_NATIVE_JSON=0` turns them off. `LP_NATIVE_JSON=check` runs both and logs any difference.

**Native allocator** (`win-x86/shims/win32_efd.c`, new in 1.24.0).

- Blocks of up to 512 bytes come from the game's own pools, through the game's own lists for each thread and under its
  own locks. So a block made by either side can be freed by the other.
- Larger blocks, and a list to refill or hand back, stay the game's.
- Making and assigning the game's small string is native with it, and letting it go and adding text to it (not
  released). Text that lies over the room the string still has goes to the game's own function. On the Mac, iPhone and
  iPad these two are off until somebody has run them there. `LP_NATIVE_ALLOC=1` turns them on.
- `LP_NATIVE_ALLOC=0` turns them off. `LP_NATIVE_ALLOC=check` compares.

**Native PNG and JPEG** (`win-x86/shims/win32_png.c`, `win32_jpeg.c`, on Linux, not released). The pictures Scaleform
reads and writes go through the Mac game's libraries on Linux, libpng 1.6.59 and libjpeg-turbo 3.2.2, in the place of
the game's libpng 1.5.13 and libjpeg 8d ([Linux design](../linux/DESIGN.md#libraries), with where the pixels may
differ). It is for the fixes since 2012: the game has no such picture among its files, nor have custom songs.

- libpng's structs are known to the game by their addresses alone. So a small block of the game's memory stands for
  each, and names the host's. libjpeg's are the game's own, in its 32-bit layout. The adapter copies the fields across at
  each call, those the game sets one way and those it reads the other.
- The game's own functions are called back: the file's reader and writer, and the error's. An error leaves as in the
  original. The game's function calls `longjmp`, and the C runtime's goes back to where the game called `_setjmp3`,
  dropping the host's frames between.
- `LP_NATIVE_PNG=0` and `LP_NATIVE_JPEG=0` run the game's own, translated. There is no check of the two as the game
  runs, as a picture's file can be read once only. The test is `pictures_compare` ([TESTING.md](TESTING.md)).
- The game's own JPEG reader stopped the program in 1.24.0: the start of its Huffman decoder is a function the
  translator couldn't read ([PLAN.md](details/PLAN.md#open-issues)). A JPEG can be read now, by either library.

**The game's Lua stays its own**, translated, where the Mac game's is native. It is the same version. Its compiler has
put pieces of the library's interface into 915 of the game's functions, so those work on Lua's state themselves
([PLAN.md](details/PLAN.md#next-work) has what a native one would take). In a song it takes no time worth saving.

**The walks through the scene** (`win-x86/shims/win32_scene.c`, on Linux, not released). Every frame the engine goes
through its whole scene, some thousands of small objects, each a node with children or a mesh. First it updates them: it
runs what animates each object and its properties, and works out where the object stands and the sphere that holds it.
Then, for each picture, it gathers the meshes to draw. In a song that was an eighth of the game thread's time, and most
of it was waiting. Each object, property and list entry is a block of its own in the heap, and the processor learns
where the next one is only from the one before. The native walks differ in three things:

- **The sums** (the product of two transforms, a sphere moved, two spheres in one) are done two at a time. They keep the
  order and the double precision of the translated x87 code, so the results are the same to the last bit.
- **What comes next is fetched ahead** (`win32_trail.h`). A walk goes the same way every frame, but for a few objects.
  So it writes down what it comes to, and fetches what came next in the last frame. It still reads the game's own
  pointers, so a wrong guess costs a fetch and nothing else.
- **What kind of object a class makes** is worked out once for each class, not three times for each object.

The order of the visits is the game's. What animates an object, what collides, and every class with a method of its own
are still the game's functions. None of the replaced functions is a hook point.

The rest of what a song's frames do with the scene is native too (`win-x86/shims/win32_scene2.c`, not released): nodes
drawn, or told of a picture; a mesh's modifiers begun, and ended before it is drawn; a property, a named value or all
objects of a class looked for; the properties an object is drawn with put together; a scene's entries shown to a
visitor; a camera's six planes; a skin's bones; and the mixing of a mesh's shapes. Most of these wait for memory as the
walks do, so they fetch the list's next entries ahead. What a class or a property answers with a fixed number is read
out of its method once. The engine's reference counts are the same locked additions as before, in the same places.

- `LP_NATIVE_SCENE=0` turns all of it off. `LP_NATIVE_SCENE=check` compares the sums of each call, the order in which the
  game's own walk comes to the objects, and what was looked for. What calls other methods can't be run twice, so there
  `check` runs the game's own; `scene_compare` ([TESTING.md](TESTING.md)) compares it on made-up scenes.

**The game's long loops** (`win-x86/shims/win32_loops.c`, on Linux, not released). Four of the game's functions go over
a long list every frame and find next to nothing to do in it. The functions stay the game's. A mid point at the head of
the loop hands it to the native form, which leaves off at the first thing there is to do.

- The crowd's 2,048 sprites, put in the order they are drawn in.
- The strings' stretches of notes, each held against those of every other string.
- The peaks of a sound.
- The shop's answers. The game asks Steam for the text of each song pack the account has. Every frame it looks for each
  answer that hasn't come in the list of all it asked for, and offline none ever comes. That work grew with the square
  of the number of packs.

`LP_NATIVE_LOOPS=0` turns them off, and `=check` compares.

**The note detection's spectra** (`win-x86/shims/win32_spectrum.c`, on Linux, not released). For each block of the
guitar's sound the detection takes a spectrum, and of its cube roots another. The game has a transform of its own for
that, one of complex numbers, which it gives real ones. The native form is PFFFT's transform of real numbers
(`linux/third_party/pffft`, which stands in for Apple's under the Mac game on Linux). It works out half of each
spectrum, as the other half is its mirror image.

- The window is the game's own to the last bit. It is worked out once for each size and kept.
- The spectra aren't: PFFFT adds the same numbers in another order. Each of the two is less than a millionth of the
  highest place away from the exact sums.
- `LP_NATIVE_SPECTRUM=0` turns it off. `=check` runs both, and logs a difference of more than a hundred-thousandth.

**A file looked up in the archives** (`win-x86/shims/win32_archive.c`, on Linux, not released). When the game looks for
a file it asks every mounted archive in turn, and there is one for each song. Each copied the path, folded its case,
took its MD5 from the table of paths and looked that up in its list. But they are all asked for the same path. So a
thread now keeps the MD5 of the path it asked for last, made by the game's own code, and each archive only looks into
its list.

Most of what a question took was not the look-ups. For each one the game copied the set of all that is mounted, added
the copy to a list, sorted the list by priority, and only then asked. Now the list is made and sorted natively, at mid
points in those two functions (`mounts_asked`, `mounts_opened` and those after them), and only the archives that have
the file go into the game's: that is one or none, and all the others would have said is no. Which of two with the same
priority is asked first depends on the whole list, as the game's sort isn't stable. So it is that sort, step by step.

`LP_NATIVE_ARCHIVES=0` turns both off, and `=check` compares.

**Native strings, on Linux** (`win-x86/shims/win32_text.c`, not released). The length of the game's small string, and the
character with a number, counted eight bytes at a time. It is one source with the Mac game's on Linux, whose design says
[why](../linux/DESIGN.md#libraries).

- The Mac and iOS still run the game's own, as the native ones have not been run there. `LP_NATIVE_TEXT=1` tries them.
- `LP_NATIVE_TEXT=0` turns them off. `LP_NATIVE_TEXT=check` runs both and compares.

**Two of the sound engine's effects** (`win-x86/shims/win32_effects.c`, on Linux, not released): the filters that part
the sound into bands, and an expander. In the Windows game both do their sums on the x87, one sample at a time, as each
sample needs the one before it. The native ones do the same sums in the same order and precision, so the results are the
same to the last bit. What they save is what the translation does around the sums. When one of the expander's times has
changed, that call is the game's own. `LP_NATIVE_EFFECTS=0` turns them off, and `=check` compares.

**Five more of the sound engine's effects** (`win-x86/shims/win32_sound.c`, on Linux, not released), with the same sums
in the same order again. `LP_NATIVE_SOUND=0` turns them off, and `=check` compares.

- The peak limiter, with one gain for all channels or one for each. The gain follows the last peak for as long as the
  sound is held back, so the native one goes from peak to peak, and where the gain has come to rest it works out no more.
  More than six channels are left to the game's own.
- A delay whose length is swept: the line is read between two samples.
- The equaliser's filter, which the Windows game does in SSE one channel after the other. The native one takes two
  channels side by side.
- A shaper, whose gain comes from a table by how loud the sound is. The Windows game calls the C runtime's `floor` for
  every sample.
- Four filters that each sample goes through one after the other. What they remember stays in registers from sample to
  sample, where the game reads and writes it each time.

**The sound engine's reverbs** (`win-x86/shims/win32_reverb.c`, on Linux, not released): RoomVerb's feedback networks,
early reflections, all-passes and delays, MatrixReverb's network of sixteen lines, the convolution reverb's product of
two spectra, the filter of two poles (other effects use it too), the two filters that take a constant level out of the
sound, and the mixer's loudness ramp. The game's code
for them is SSE already, and the sums are the same, in the same order. What is saved is around them:

- The places in the delay lines stay in registers as far as the first end of a line, instead of being read, moved on,
  compared and written back at every step.
- An early reflection gives its samples to the whole stretch at once, not four at a time in turn with the others.

`LP_NATIVE_REVERB=0` turns them off, and `=check` compares.

**The note detection's own sums** (`win-x86/shims/win32_detect.c`, on Linux, not released): what the detection makes of
each block of the guitar's sound and its spectra. That is its level, whether a string was struck, how much of the
spectrum is new, how strong each half tone is, the highest peak of a stretch, what is left of each note, and the ring
that brings the samples from the sound's thread. This decides whether a player's notes count, so every number is the
game's to the last bit. The game stores nearly every step as a float. A single product, sum, quotient or root of floats
comes out the same in floats as by way of the x87's doubles, so those are done four at a time. Where the game adds a
second number before it stores, the sum stays in doubles. The powers of two behind the half tones are asked for once,
not twice for each half tone of every block. The look-up of the engine's shared strings is in the same file.
`LP_NATIVE_DETECT=0` turns it all off, and `=check` compares.

**What the game does around the note highway** (`win-x86/shims/win32_highway.c`, on Linux, not released): eleven small
functions that every frame of a song calls, some of them for each mesh or each object.

- **Searches**: the stream of a mesh that has the data of a name, the counted reference a tree has for a key, and what
  is on at a time (in a list of things with a beginning and an end, from the last to the first).
- **The highway's meshes in order**, from far to near. It is the engine's own quicksort, so that meshes as far away as
  each other come out as they did.
- **Two counted references copied**, with the same atomic steps, but not through two imports of the game's.
- **Whether an object is out of the picture.** The game works out the six planes of the picture again for each object.
  Here they are kept until the camera or its lens changes by a bit.
- **What of the highway's scene is in the picture.** The walk from the top of its scene fetches ahead by the trail of the
  walks above. At its end the properties of the meshes it found are fetched, as the game asks for them next: many short
  lists, side by side, each a step behind the one before.
- **A step over a map of names.** To go on from an entry, the game works out the hash of its name each time, to know
  which ring of the map it is in. The native one remembers the ring where its last step ended and looks there first.
- **A map of names looked over** for the entries nothing has any more, which are let go. It nearly always finds none.
- **The beams of light** over the stage: how far one is on its way, its colour, and how thick and how bright the music
  makes it. The sums are the game's, in its order and precision. A beam that begins or ends is the game's own.
- **A line through heights**, drawn as a band: its vertices, sixteen places at a time.

`LP_NATIVE_HIGHWAY=0` turns them off. `=check` compares the search of a stream, the order of the meshes, the objects out
of the picture, the step over a map and the beams; the others call methods or change counts, which can't be done twice,
so with it they are the game's own. `LP_TRAIL=0` leaves out what is fetched ahead.

**The searches for the scene's things** (`win-x86/shims/win32_things.c`, on Linux, not released). Every frame the game
sets and reads hundreds of the entities' properties by the hash of their name. Each time it goes down two sorted trees:
what properties the entity's class has, and the values of the entity's own. The native ones do that in one go: a search
stops where the key is and has no branch for the processor to guess at each step, and while it goes down the first tree
it already fetches its way down the second. The same goes for the shared searches by an id of two words, by a number and
by a name. What a value does when it is set, who is told, a value that isn't there yet and a name nobody has are the
game's own functions, called as the game calls them. Two more functions of the same thread are in that file: the one
that hands an event to everybody who asked for it, with the next handler fetched while the one before it works, and the
one that grows the particles' box to hold a point, which the game does on the x87. The search of a tree by an object's
address is there too: the game counts itself into that object and out of it at every step. So is the search for the
drawn thing of an entity's id, which counts one more that has it. `LP_NATIVE_THINGS=0` turns
all of them off, and `=check` compares the searches and the box.

**The particles, and two small functions** (`win-x86/shims/win32_glue.c`, on Linux, not released): the walk over an
effect's emitters, how many particles each gives off in a frame, each particle's colour, size, turn and picture at its
age, and the four corners of each sprite in the vertex buffer. The game does these sums on the x87. The native ones do
them in the same order and precision, and write in the same order, so the results are the same to the last bit. What
moves a particle, and the functions an emitter may have of its own, are the game's, called as before.

- **Particles drawn as pictures** that lie across an axis: the turn of each, its four corners, their places in the sheet
  and their colours, and the box around all of them. Two kinds that lie another way are the game's own.
- **The sprites' steps** from picture to picture, and from one animation over to another. The native one first makes a
  list of the few sprites of the 2,048 that are shown. Where one of them has more to do than a step, as when its
  animation ends, the game's own does the whole of it.
- **The tracks of an effect**, the walk over what moves its emitters and the effects in it, with the next emitter
  fetched ahead.

The two small ones
compare two stretches of bytes, and take a group's steps in turn. `LP_NATIVE_GLUE=0` turns all of it off. `=check`
compares the sums and the bytes, but not an emitter with functions of its own, a particle that trembles by chance, an
effect's tracks, nor a group: those can't be run twice.

The builds for the Mac, iPhone and iPad run the game's own code for all of this ([PLAN.md](details/PLAN.md#next-work)).

## Audio

The game reaches its audio devices through PortAudio (linked into the exe) on WASAPI, and through winmm.

- **Wwise's sink** is a PortAudio output stream on the default render device: 48 kHz, stereo or 5.1, 256 frames
  (128 in the game's low-latency mode). It is exclusive with `[Audio] ExclusiveMode=1`.
- **The guitar input** is a PortAudio input stream per device (48 kHz mono float, always exclusive), or waveIn on the
  fallback paths.

`win-x86/shims/audio` puts CoreAudio underneath:

- `wa_com.c`: the COM objects PortAudio calls. These are `IMMDeviceEnumerator`, `IMMDevice`, `IPropertyStore`,
  `IAudioClient`, the render and capture clients, and `IAudioEndpointVolume`.
- `wa_winmm.c`: winmm's waveIn and mixer.
- `wa_engine.c`: the endpoints, and a ring per stream between its CoreAudio HAL unit and the guest.
- `wa_coreaudio.c`: the unit of each stream. It is behind the seam `wa_host.h`: open, attach, start, stop, close, and
  what the host does itself.

Every CoreAudio device is a render endpoint, a capture endpoint, or both. Inputs come first, with stable ids. In
exclusive event mode the ring holds two periods, and the device's I/O thread signals the guest's event. The ring
takes any format the HAL unit can convert.

A unit is told the most frames it is given at a time (8192). Left alone, it takes that from its device's buffer as it
was before the stream set its own. So a stream after one with a smaller buffer on the same device was refused every
buffer, and ran with no sound. An example is waveIn's 32 frames, then the guitar input's 128.

On Linux (new in 1.24.0) the same core has a host of its own on that edition's sound (`linux/lp/lp_audio.c`,
[Linux design](../linux/DESIGN.md#audio)).

The policy is the Mac edition's, from the same code (`shims/coreaudio/rs_audio_host.c`, `rs_audio_input.c`). The
[Mac design](../mac/DESIGN.md#audio) says why.

- **Output.**
  - The device's I/O buffer is `RS_AUDIO_FRAMES` (default 256, or a smaller block of the sound engine's), and at most
    128 on a device with inputs.
  - `GetDevicePeriod` reports 256 frames as the default and 128 as the minimum.
  - The guest thread that feeds the device joins the device's audio workgroup as a real-time thread
    (`RS_AUDIO_RT`).
  - Devices are set to 48 kHz when they can be (`RS_AUDIO_SET_RATE`).
  - A change of the system's default output reaches the game's `IMMNotificationClient`s (`wa_com.c`). Wwise then
    makes a new sink on the new default. The Mac edition's override does this by hand.
- **The sound thread in shared mode** (`ExclusiveMode=0`). The game then asks for a stream without events. PortAudio
  fills it from a thread that sleeps a millisecond, looks for room for a piece of 128 frames, and sleeps again. A
  device takes 256 at once. So two pieces are mixed a millisecond apart and the next two four milliseconds later, and
  the song's clock, which goes by the mixing, runs as unevenly. `RS_AUDIO_WAKE=1` ends the thread's sleeps in step with
  the device's playing (`wa_render_look`): one look a piece, 2.7 ms apart. It is on in the Linux edition, and off on
  the Mac until it has been tried there ([PLAN.md](details/PLAN.md#open-issues)).
- **Input buffers.** Stale input is trimmed (`RS_AUDIO_INPUT_TRIM`). The capture stream takes any buffer size
  (`input_cb`), so it needs no collection like the Mac edition's `audio_chan.c`.
- **The guitar input's channel and gain.** The capture stream reads the device's channels. It gives the game the one
  that `guitar-input.ini` sets, with the gain, and a clip at full scale ([INSTALL.md](details/INSTALL.md#guitar-input)).
  The stream is ours, so the settings need no hook point.
- **A mod on the guitar input** (new in 1.18.0). The Mac game's input function is the hook point `si_io`. Here the
  capture stream runs a mod's hooks on that name (`wa_engine.h`). In each I/O cycle:
  1. the device's frames become the game's channels, with the settings above;
  2. the hooks see them as one buffer of floats, at the device's rate, on the device's I/O thread;
  3. what the hooks leave is resampled if need be, and goes into the ring.

  So the game's note detection and tones get what a hook wrote. With no mod, the hooks cost one test.
- **The list of inputs.** `wa_engine.c` lists an interface's channels as mono endpoints. It lists them in the
  priority order that the game's limit of 10 needs.
  - Two inputs of one name are told apart as on the Mac: "NAME 2" for the later one by its UID, never a cable. The
    number (`rs_audio_dev_number`) is asked for where an endpoint is filled in, so the default endpoint and the list
    without channels have it too.
  - The device list of Microphone and Direct Connect has no Real Tone Cable, where the game offers it (not released).
    The Mac's built-in fix does it (`mods_shared.c`, a hook after the hook point `input_list`, here 0x1344300).
- **The test input** (`RS_AUDIO_FAKE_INPUT`) is the Mac edition's device, from the same code
  (`shims/coreaudio/rs_audio_fake.c`). The endpoints, rates and buffer sizes here reach it through the same
  `rs_audio_hal_*` calls. A capture stream on it has no HAL unit. The device calls the stream's I/O function
  (`fake_input_cb`), which does what the input callback does with a unit's buffer.
- **An input's level.** The game sets the level through `IAudioEndpointVolume` and through the winmm mixer. They
  share one value per endpoint (`wa_com.c`). For any input but the cable, that value is the shared level, applied in
  the capture callback.
- **Device identifiers and cable detection.**
  - On the PortAudio path, the game accepts an input whose USB IDs are in its table. 12BA/00FF is the Real Tone
    cable. The IDs are read from the endpoint's device instance id.
  - On the waveIn path, it takes the first device named "Rocksmith".
  - The layer gives each USB device an instance id from its CoreAudio model UID. A device named "Rocksmith USB Guitar
    Adapter" is 12BA/00FF. That is the cable's name on both systems, and a virtual device of that name counts too.
  - Any other device's "Rocksmith" is renamed "RS". So a virtual device doesn't raise the game's cable warning, or
    win the waveIn scan. `RS_AUDIO_RS_NAMES=0` keeps the names.
  - A player's input mode picks the slot. A Real Tone slot works only in Real Tone mode, and a microphone slot only
    in Microphone mode. Any other input works in Microphone or Other Cable mode.

### Your own plug-in

rearmed-mods' ToneHost add-on plays the guitar through an Audio Unit in place of the game's tones. It has a host of
its own beside the game ([Mac design](../mac/DESIGN.md#your-own-plug-in)). Its mod is the game's side, with the same
`ak_set_rtpc_name` hook point on this game. Nothing here changes for it ([Audio](#audio)).

## Video (Bink)

The game plays Bink 2 videos: `video.psarc` has the first-run tutorials and the credits, and `etudes.psarc` the
lesson videos. It has one player class for them, with 14 imports of `bink2w32.dll`. It reads the files through its own
file system (`BINKIOPROCESSOR`), and copies each frame into a D3D9 texture it locks. `BinkGetTrackData` decodes the
sound track into the player's buffer. The game feeds it to Wwise as an audio-input source, so it reaches the speakers
through the game's own output. Nothing in the audio layer is Bink-specific.

**On Linux the videos are native** (not released). `win-x86/shims/win32_bink.c` answers the 14 imports. It has the
32-bit structures and the calls of the game's reader, and hands the rest to `libRSBink.so`, beside the program. That is
the Mac edition's Bink library ([Mac design](../mac/DESIGN.md#video-bink)), built for Linux: FFmpeg's Bink 2 decoder
with two patches. The DLL is neither translated nor loaded.

- **The pictures are the DLL's, bit for bit**: every frame of the 394 videos of the game that the DLL opens, compared
  as the game gets them. The sound is the same too, but for one sample in 2,700, which is one off (of 32,768).
- FFmpeg's patch was not that close. Blocks of a moving picture lost their smoothing, and the difference grew from
  frame to frame. `ffmpeg-bink2-exact.patch` has what was missing, found by comparing what the two decoders make.
- The Mac game's library makes other pictures where a vector points outside the picture. `RSBinkAsDll`, which
  `win32_bink.c` calls once, asks for the DLL's.
- **The file** is read about a megabyte ahead, 64 KB at a time, while the player waits for a frame's time. That is on the
  game's own thread, where the DLL has one for it. So a disk that takes longer than a frame for a piece can hold a frame
  up. The system reads ahead of the player too, and no run has shown it.
- **A file cut short** plays as far as it goes, and the rest is passed over, as with the DLL.
- **Timing** is the DLL's: a video more than four frames late goes on from there, and doesn't race.
- `LP_NATIVE_BINK=0` plays the videos with the translated DLL, in a program that has it: one set up with
  `LP_BUILD_BINK=1`. The log's `lp: videos:` line says which player runs.

**On the Mac, iPhone and iPad** the DLL from the game folder is rebased to `0x12000000` and translated as a fifth
module. The native player is the same source, and hasn't been run there.

**The translated DLL ended the game on two videos** in 1.24.0: lesson 8's `ge_video_8i.bk2` and the credits. They are in
an older form of Bink 2 (`KB2f`), and the translation of one of its jump tables lacked three of eleven cases. It has them
now ([PLAN.md](details/PLAN.md#open-issues)).

## Steam

`win-x86/shims/steam` is an offline `steam_api.dll` face
([win-x86/shims/steam/README.md](../../win-x86/shims/steam/README.md)):

- the flat API of the 2019 SDK;
- interfaces as guest objects with MSVC `thiscall` vtables. Their slot and argument sizes are generated from the
  game's DLL (`steam32_slots.h`);
- the behaviour of the Mac edition's stub, from the same code (`shims/steam/src/interfaces.cpp`;
  [Mac design](../mac/DESIGN.md#steam)).

Its Steam Cloud folder is seeded on the first start from the real Steam folder for app 221680, without `crd`. The
Mac and Windows games share that app. The face never loads Valve's library. The game doesn't use Uplay's loader.
`steam32_dll_blocked()` names the Ubisoft and Valve libraries that a `LoadLibrary` must refuse.

**DLC and custom songs.** Custom songs show whatever AppID they carry. The songs of `rs1compatibilitydlc` show for
the first Rocksmith's DLC that count as owned. Both work by the Mac edition's means, from the same code: the Steam
client, the account's ownership tickets, Steam's package cache, and an installed first Rocksmith
([Mac design](../mac/DESIGN.md#steam)).

- The install's `gamefiles.py` writes `RS_STEAM_DLC` and `RS_STEAM_OWNED` to `game/.rearmed/steam.env`, at each
  copy and refresh.
- The face answers from them. `GetDLCCount`, `BGetDLCDataByIndex` and `BIsDlcInstalled` answer from the first.
  `BIsSubscribedApp` alone answers from the second.

This game also leaves a song out of its list when it doesn't know the song's key. A built-in fix answers that
([Built-in fixes and mods](#built-in-fixes-and-mods)).

## Online services

The game never reaches the network. It has the Mac edition's three layers, in the form this game needs
([Mac design](../mac/DESIGN.md#online-services)):

- the offline Steam layer ([Steam](#steam));
- the online stub;
- a Win32 seam that refuses the game's network calls, where the Mac edition has its network guard.

**The online stub.** `win-x86/online` gives this game the Mac edition's offline behaviour. There is no login, and
Enter on the title screen goes straight to the profile list. Anything that asks the RSConnect extension for a session
gets the answers of unreachable servers. `crd` is never read.

- Every function the stub changes is a virtual method the game calls only through its vtable. So `on32_install`
  writes a host thunk cell into each slot it replaces. `lp_main.c` calls it once the images are bound. The wrapped
  originals stay callable.
- Before writing, it checks that every slot still holds the function it expects. If not (another build of the game),
  it leaves that group alone, with a message.
- Replaced:
  - `RSConnectExtension_RDV`: Init, Login, Tick, and the session, leaderboard and Uplay queries;
  - `RSConnectGameInterface_Impl::GetConfigBool`: `RendezVous.SkipLogin` defaults to true;
  - `RSProfileService_Win32::StartSignIn`: it skips the "Already have a Uplay account?" dialog.
- The addresses and their Mac counterparts are in `win-x86/online/names.tsv`.
- As on the Mac, the DLC preview's download jobs fail at once, on the calling thread. The manager's queue functions
  and its flush are native (`win32_overrides.c`).

**The Win32 seam and the network guard.** `win-x86/shims/win32_net.c` covers ws2_32, iphlpapi and wininet.

- It refuses every connection and datagram, and every name lookup but a literal loopback address.
- `select` with no timeout waits 100 ms and finds nothing ready, as with one.
- `ShellExecuteA` opens nothing.

No host socket call is linked into the binary: `nm -u` shows no `socket`, `connect` or `getaddrinfo`. So without
mods, the Mac edition's network guard isn't loaded, and has nothing to guard.

A mod is native code, and could make a socket. So the app checks at its start, once `settings.env` and `options.env`
are read, whether it has mods to load (`mods_guard` in `lp_main.c`). If it has, it relaunches itself with
`libnetguard.dylib` inserted, from its own `Contents/MacOS`. It has to relaunch, as dyld inserts a library only at a
start.
This is the same library, with the same rules, that the Mac edition always runs with. Without the guard, no mods
load.

**On iPhone and iPad** the seam is the same, and the app loads no mods, so nothing there needs the guard. Native code
linked into the app (FFmpeg, the app's own) is checked at build time for an import of the guard's names
(`ios/check.sh`). The Mac edition's game on iOS has a narrower guard of its own
([Mac design](../mac/DESIGN.md#online-services)).

**What the app passes.** `lp_main.c` takes four keys of `game/.rearmed/steam.env` as `RS_STEAM_*` defaults, and no
others: `RS_STEAM_DLC`, `RS_STEAM_OWNED`, `RS_STEAM_LANGUAGE` and `RS_STEAM_ID`. `lp_steam_env_apply` (`lp_settings.c`)
does this, by the Mac launcher's rules. Each is taken only if it isn't set already. The exception is
`RS_STEAM_OWNED`, where the AppIDs set by hand are added to the file's. At each start it logs how many of the first
Rocksmith's DLC count, in the Mac launcher's words.

## Input

The game reads the keyboard and mouse through DirectInput, and quits without a keyboard. It also reads the
virtual-key state and window messages. `win-x86/shims/win32_input.c` feeds all three from the host window.

- Each macOS key code maps to a DirectInput scan code and a Windows virtual key. So a Mac key arrives as the Windows
  key in the same place. Plain Delete is Backspace, and fn + Delete is Windows' Delete.
- Mouse positions go through the window's aspect fit, into the back buffer.
- XInput reports no controller.
- `LP_INPUT_SCRIPT` plays key presses for unattended runs ([TESTING.md](TESTING.md#game-runs)).

**Losing the keyboard** (`windowDidResignKey:`) lets go of every key and button, since a key's release would go to the
application in front. It also posts `WM_ACTIVATEAPP`, as Windows would. This is the counterpart of the Mac edition's
`rsp_set_focus`. The game's window procedure then releases Wwise's sink until the keyboard comes back. Modifier keys
follow each event's flags, so Command-Tab, whose release goes elsewhere, leaves none inverted.

**Quitting.** Command-Q and the close button post `WM_CLOSE`, as the Mac edition's `rsp_request_quit` asks the
engine. `DefWindowProc` destroys the window, the game's `WM_DESTROY` posts `WM_QUIT`, and its loop tells its service
to quit. A game that doesn't answer in 8 s goes anyway.

- Every end of the process runs `w32_host_exit`: the shader cache is saved, the streams are flushed, and `_exit` is
  called. This is needed as the game's threads are still running at that point.
- DLLs get `DLL_PROCESS_DETACH` with `lpReserved` set. That is the process-exit form, which leaves the CRT's locks and
  TLS to those threads.
- On Linux a stop (SIGTERM, SIGINT) and the end of the display ask the game to quit in the same way. An `exit()` called
  by a library ends the process there and then, with no detach on that library's thread (`watch_display`,
  `linux/lp/lp_window.c`); the log names the thread.
- The game's teardown of its JSON tables frees them whatever documents still hold entries. So a quit while the
  profile's gear is loading ends cleanly here. The Mac game's teardown checks the tables first, and needs a fix
  ([Mac design](../mac/DESIGN.md#built-in-fixes-and-mods)).

## Built-in fixes and mods

Learn & Play has the Mac edition's built-in fixes and mods, with the same switches and the same `[rs-mods] ` log
lines. The [Mac design](../mac/DESIGN.md#built-in-fixes-and-mods) says what each one is for, and which are one source
for both editions. This section says what differs here, and why.

How a fix gets into this app:

- **The shared ones** (`tools/ws7/recomp/overrides/mods`: `mods_shared.c`, `framerate.c`, `note_timing.c`,
  `guitar_delay.c`, and the `players*.c` files of a third and a fourth player) are built into it as a mod is built. `lp_mods_init()` starts them
  from `lp_main.c`, once `settings.env` and `options.env` are in the environment. The Mac edition starts them from a
  constructor.
- **This edition's own** are in `win-x86/shims/win32_overrides.c`, written against the 32-bit runtime.
  - A function named in `tools/targets/names/overrides/win32.list` is left out of the translation, and defined there.
  - One marked `wrap` stays translated beside the native one, which calls it for the original.
  - The build makes the translator's skip file from that list and `tools/targets/win-x86`'s addresses.
  - A function that is also a hook point stays one: a mod's hooks run around the native function.

What differs, fix by fix:

- **Built-in fixes** (`RS_MODS_FIXES`, `RS_MODS_BYPASS`):
  - **Batched DLC mounting.** The loop is this edition's own, and the steps around it are the Mac's source
    ([below](#batched-dlc-mounting-in-this-edition)).
  - **The song path cache** wraps the path intern itself, as this build has the Mac game's wrapper around it inlined.
  - **The number-table hash** is a function of its own here. The Mac edition replaces the three functions it is
    inlined into. This table masks the hash rather than taking a prime modulus, so the bits are mixed down first.
  - **The signature skip.** The song loader's check is a function of its own here, and it answers true. As in the Mac
    edition, only the song loader's check is skipped, not the DSA verifier itself.
  - **The song-key table skip** (this game only). The Learn a Song list keeps a song only when the CRC-32 of its
    `SongKey` is in a table of known keys in the image. So a custom song is left out, even with its archive mounted.
    With the fix every key counts as known. `RS_MODS_BYPASS=0` brings the table back. The Mac image has no such
    table.
  - **Not needed here:**
    - the keyboard fixes, which fill the Mac game's table of Cocoa keys. This game reads DirectInput
      ([Input](#input)).
    - the thread priority fix, which works around macOS refusing the Mac game's values. `LP_QOS` covers it.
    - the FFT setups the Mac game leaves behind, which are Accelerate's. This game has an FFT of its own.
- **No intro screens**: the shared hook. This game's tick is a stdcall function with the same states. Its fields are
  in `tools/targets/win-x86/offsets.map`.
- **Auto Save warning skipped.** The handler runs as it is, and only the dialog's call is left out. The Mac edition's
  hook does the handler's branch itself instead. This game's branch also releases a reference to its third argument,
  which the Mac's doesn't. So the rest stays the game's own:
  - the navigate call (`ui_navigate`) answers that one caller with a token, and every other caller gets the original;
  - the native function around the handler (`autosave_warning`) clears the timer once the handler has returned.
- **Two players on any input.** The check of Player 2's input mode is inlined here into one function,
  `input_p2_force_cable`, which sets Player 2 to Real Tone. A native function in front of it leaves a profile on
  Direct Connect or the microphone as it is. With a third and a fourth player it leaves one on Disconnected too, by the
  rule of the Mac's hook (`rs_players_keeps_mode`).

  Player 2's saved input is the shared hook. As on the Mac, it refuses a Real Tone Cable saved for Direct Connect or the
  microphone (`input_cable_slot`).
- **A third and a fourth player** (new in 1.24.0; a beta): the Mac's code, in this game's shapes
  ([below](#a-third-and-a-fourth-player-in-this-edition)).
- **The same at any frame rate**: the shared source, with this game's eight mid points in
  `tools/targets/win-x86/mids.map`. The Windows code has the same counts and the same buffers. Its frame time is whole
  milliseconds too, from `QueryPerformanceCounter`. It keeps the tuner's count of misses in memory. So the hook
  reads the count and picks which branch the function takes, without changing the count.
- **The notes against the music** (`RS_NOTE_TIMING`): the shared source. The method in front of the game's is one of
  this layer's host functions (`rs_note_timing_method`). This game keeps the same times in the same places, and has the
  same Display Lag Correction. On Linux its notes are also drawn as the Mac game's lie against the music
  (`RS_MODS_NOTE_SYNC`, [Linux design](../linux/DESIGN.md#audio)). On the Mac they aren't yet
  ([PLAN.md](details/PLAN.md#open-issues)).
- **The guitar's delay in the sound engine** (`RS_AUDIO_GUITAR_START`, `_LIMITERS`, `_GATE`, `RS_AUDIO_LAST_LIMITER`; a
  trial, off): the shared source, with this game's three functions. Its sound banks have the same numbers
  ([Mac design](../mac/DESIGN.md#the-guitars-delay-in-the-sound-engine)).
- **Mixing at the last moment** (`RS_AUDIO_ONE_CALLBACK=1`, `RS_AUDIO_INPUT_LEAN=1`; a trial, off, not released). Each
  piece of sound is mixed as the output asks for it, and none is kept ready ([Linux design](../linux/DESIGN.md#audio)).
  The switches are the Mac game's, and the game's side is this game's own (`win32_lastmoment.c`), as the Mac game's sink
  is another one. The audio layer's side is shared (`win-x86/shims/audio/wa_ask.c`).
  - On a Mac, Core Audio's callback (`render_cb` in `wa_coreaudio.c`) asks for each piece, waits for it until three
    quarters of its period are over, and plays it. Without the switch the callback is as it was. Not tried on a Mac.
- **Smaller blocks of the sound engine** (`RS_WWISE_BLOCK=64` or 32; a trial, off, not released): 64 or 32 frames mixed at
  a time in place of 128, the cabinets included (`win32_block.c`, [Linux design](../linux/DESIGN.md#audio)). Not tried on
  a Mac.
- **Skip Tuner in the Guitarcade**: the shared hook, with this game's mid point. The game makes the same test, and
  keeps its answer in a local, where the Mac's is in a register.
- **Loading-screen fix**: the shared fix, with this game's points.
  - The game has the same race. Its request to the asset locator takes the movie in `eax`, and the id as two words on
    the stack. The Mac's takes a pointer to the id.
  - So the replay sets `eax` in the thread's context, and calls the request by its address (`menu_movie_request_reg`).
  - The Mac's Metal safe load isn't here ([Shader corpus](#shader-corpus)). After the warm-up, nothing keeps the CPU
    busy while the game loads. But the index can be late for other reasons too (a fast-load `cache.psarc`, a busy
    machine), and the fix covers those.
- **A lock on the menus' sound parameters**: the shared fix. The game has the same list and the same four functions
  (0x17cf760, 0x17cf7e0, 0x17cf690, 0x17cb520). Two take the parameter's name in `eax`. Wwise makes its sound in the
  device's callback here ([Audio](#audio)), so the walk that must not wait is on that thread.
- **A tone's sound banks, told on the game's thread**: the shared fix. The game has the same gap, between asking for a
  bank (0x1356330) and hearing that it is there (0x1356650). The tone system's work of a frame is 0x1352340, with its
  object in `eax`.
- **The archives of a long sitting**: the shared fix. The game has the same search for a free number (0x1023a80), with
  the same end.
- **Learn a Song with more than five arrangements**: the shared fix, with this game's mid point `las_alt_slot`.
  - The slots filled so far are a local at `[esp+0x6c]` here. The Mac's is `[rbp-0x348]`.
  - The scroll of the other arrangements is shared too ([Mac design](../mac/DESIGN.md)). It uses this game's sites for
    its points: the page builder 0x11bf440, the page update 0x11beb70, and the menu class's focus steps 0x115b1a0 /
    0x115b280.
  - It calls the game's functions in their forms here. The member lookup by name takes the name in `eax`
    (`json_find_ecx`, set in the thread's context before the call). The key maker takes its text in `ecx`. The others
    are `thiscall` or `stdcall`.
  - The co-op list's points are the co-op page's builder 0x11c6d40, and its select handler 0x11c8260. The builder
    reads the entry's `SortOrder`, which is an x87 value here, and in `xmm0` on the Mac.
- **Direct Connect choice**: the same overlay, made by the same `tools/play-native/cache_overlay.py`.
  - The archives' key comes from the unpacked code image. The build step hands it to the copy
    (`gamefiles.key_from_image`).
  - `frontend_open_file` is a native function here, as the original's lower-casing of the path is behind a packer
    stub. For a `cacheN.7z` it opens `PatchUpdate/<name>` first, then does what the original does. The choice of file is
    the Mac's (`rs_mods_open_file` in `mods_shared.c`).
- **Exit Game**: the same entry and the same edit as the Mac edition's. The game has the action.
- **Enumerate**: the same entry and the same code as the Mac edition's. These are the overlay's two edits, and
  `shims/steam/src/enumerate.h`, compiled in through `interfaces.cpp`. `steam32.c` answers `IsOverlayEnabled` and
  posts the `DlcInstalled_t`. The game folder is `LP_GAME_DIR`.
- **Song list scroll bar**: the same edit, in the same overlay. This game's song list is byte for byte the Mac
  game's, with the same bug. The other lists in this game's own `static.psarc` come through this edition's hook on
  FrontEnd_OpenFile, by the Mac's rule (`rs_mods_overlay_name`). Lists that had no bar get one.
- **RS Re-ARMed's options in ADV DISPLAY SETTINGS**: the Mac edition's, with eleven of its thirteen switches. There
  is no RENDERER or MULTITHREADED GL ENGINE, as this edition is Metal only.
  - The overlay's edits are the same. The menu's definition and text rows are for this edition's list
    (`LP_MENU_OPTIONS`). The movie edit is the same, since this game's `displaysettings.gfx` is byte for byte the Mac
    game's.
  - The options themselves, their switches and files, and why a row is locked, are one source
    (`overrides/mods/menu_options_common.c`).
  - As on the Mac, a change takes effect at once where the renderer can take it. SHARPENING, ANTI-ALIASING, TEXTURE
    FILTERING and COLOR go to libRSOpenGL's `rs_gfx_set_switch`, looked up at run time, as the Mac's shell does.
    LOW LATENCY and PERFORMANCE OVERLAY belong to the window's layer, set as the game starts, so they take effect at
    the next start.
  - The native half is `win-x86/shims/win32_menu_options.c`. It has the same five methods as the Mac's, matched in
    this game (`tools/targets/win-x86`). Here they are `wrap` lines of the win32 override module, not vtable slots. So
    each runs in front of the translated method, whoever calls it.
  - The game's helpers it calls differ in their calls, as the tables say. Several take register arguments, a JSON key
    is one word, and the game's string is 24 bytes. `json_get_number`, `json_get_bool`, `menu_screens` and
    `get_resolution` are inlined here, so they are made from the same pieces the game's own code uses.
  - A change is written to `options.env` in `LP_HOME`.
  - On Linux (new in 1.24.0) the list is the Linux edition's, in its words (`LP_LINUX_MENU_OPTIONS`,
    [Linux design](../linux/DESIGN.md#built-in-fixes-and-mods)). PERFORMANCE OVERLAY is MangoHud there, which the start
    puts the game in.
- **Song ownership during a mount**: the shared hook. This edition's mounting loop tells it when its steps run.
  `RS_MODS_BYPASS=0` also brings back the song-key table, which hides custom songs here whatever their AppID.
- **A clean quit while the gear loads**: not needed. This game's teardown of the JSON number table (`0x13fff00`)
  frees it with no check of what is left. So the quit that crashes the Mac game is a clean one here.
  `num_table_free` and `json_key_table_free` are `unsupported` in its table.
- **Title logo**: the same `tools/loadscreen` and layout as the Mac edition's. `lp_install.py build` makes
  `static.psarc.rearmed` in the copy. `title_logo()` in `lp_main.c` links `static.psarc` at each start, as `launch.sh`
  does. `RS_REARMED=0` gives the original.
- **Mods** (`tools/ws7/recomp/runtime/rc_mods.c`, shared, called from `win-x86/app/lp_main.c`).
  - Every `.dylib` in `<home>/mods/` is loaded at startup, before the game runs. Mods have the Mac edition's switches
    and log lines, and the same `rc_mod.h`. `rc_target()` returns `win-x86`.
  - A library without `rc_mod_abi` is left out, with a log line. Built for the Mac edition alone, it would misread
    this game's memory.
  - A mod that a change here breaks is left out, and the player asked to update or remove it, as in the Mac edition
    ([Mac design](../mac/DESIGN.md#mods)).
  - The network guard is in the process whenever mods load ([Online services](#online-services)).
  - With mods, the installed app changes its working directory to `LP_GAME_DIR` before it loads them, as the Mac
    edition runs in its game folder. So a mod finds its settings there.
  - What a mod has is [below](#what-a-mod-has-in-this-edition). The guide for authors: [Writing a mod](../MODS.md).

### Batched DLC mounting in this edition

The loop is this edition's own. What it calls around its steps is the Mac's source.

This game's loop has to wait for each mount. An install step starts mounting one archive and leaves its file open.
The update's head, which the game calls once a frame, finishes the mount and closes the file. A step taken before that
drops the next archive.

So the loop calls the head until the file is closed, before the next step. The seam counts the open song archives of
`dlc/` (`win32_kfile.c`). An archive still open a second after its step is taken to be one the game keeps open. The
steps go on, with a line in the log.

The Mac edition's loop waits the same way, for 5 s, on what the game itself has left to load (`dlc_package`,
`dlc_package_queue`, which aren't matched here).

The rest is one source (`mods_shared.c`). The [Mac design](../mac/DESIGN.md#built-in-fixes-and-mods) says what each
part is for.

- While archives are mounted, the asset loader thread's pause between passes is 0.2 ms, not the game's 10 ms.
- The flag that "Enumerating downloadable content..." follows is held until every song manifest asked for is in.
- A step asks only the archive it mounted for the shader cache's ten hash files. It keeps the Mac's safeguards: the
  archive's `appid.appid`, and the check at the mounting's end.

This game has the same functions for all of it. The loader thread's loop is replaced here too (`asset_loader_thread`,
its `Sleep(10)`). The four mid points are in the same functions as the Mac's.

One mid point sits differently. `fs_exists` is before the path is pushed for the game's question, not at the call. So
an answer given in its place leaves the stack as the call would. The path and the answer are in the same register
there.

Measured with 2,250 archives: 150 of this game's, and 2,100 of the Mac edition's served by a mod. Before these
changes, "Enumerating downloadable content..." stayed for 42 s. A song list opened right after it had 1,494 of its
1,977 matches for `a`. With them, the text and the last song end together after 20 s. What is left is in
[PLAN.md](details/PLAN.md#open-issues).

### A third and a fourth player in this edition

New in 1.24.0; a beta. `RS_MODS_PLAYERS` is 4 by default, or 3. At 2 or any other value, nothing of it is read or run.
[PLAN.md](details/PLAN.md#next-work) has what is there and what is left.

It is the Mac's code, and the [Mac design](../mac/DESIGN.md#a-third-and-a-fourth-player) says how each part works. Every
`players*.c` file is written for both games. What differs between them is in `players_game.h`: a pointer's width, the
order of a result's place, a string passed by value, and a call that takes its arguments in registers (`rc_call_name`
with a `custom` prototype).

What differs here, part by part:

- **Names of this game's own shape.** A function of this game's that isn't shaped as the Mac's is a hook point of its
  own. So a name keeps one meaning and one prototype in both games. These are the ways they differ:
  - it takes an entity's 64-bit id by value, where the Mac's takes its address: `scene_add_id`, `scene_remove_id`,
    `song_camera_id`;
  - the Mac's is inlined into a method of a player's game: `split_game_ready_one`;
  - it takes strings by value: `notification_show_by_value`, `notification_queue_by_value`;
  - it takes a value last on the stack: `tone_knob_moved`, `song_stat_store`;
  - it divides the work otherwise than the Mac's functions: `guitar_inlays_load`, `tone_knobs`, `profile_save_now_one`,
    `manifest_tuning_set`, `tuning_needed`.

  The Mac's table has those 13 `unsupported`. This one has 38 of the Mac's `unsupported`, inlined, in another shape
  or not needed here. Each says which name, edit or mid point does its work, or why none does. The players' code hooks the one its game has.
- **The guitars.** The Mac game has a function for each thing its keeper of guitars is asked. So players 3 and 4 get a
  keeper each behind those.
  - This game has most of them in place, all over its code. So the keeper itself has four places (the edits `GK1` to
    `GK16` of `four_players`), and a player's own number goes through all of it.
  - Players 1 and 2's guitars are kept at the game's old place as well, for what asks for those alone, and for a mod
    that reads them.
  - What a player's instrument is comes from a table of two, with other data right after it. So the answer for the
    others is given at the function.
- **The order of what is see-through** in the optimized view. This game's renderer returns the way the camera looks
  as it was given it (0x174f7b0). So the Mac's hook for that, `renderer_camera`, has nothing to put right here.
- **The options' rows.** The game's handler of a changed row marks the row's player in a byte for each of its two
  (page+0x2ce). On the next page the rows are players 3 and 4's, so it marked past them, where this game keeps the first
  meter (+0x2d0; the Mac game has padding there). The mid point `players_row_marked`, in both games, leaves out the mark
  for a player past two. Their profiles are written by the players' code, not by the marks.
- **Swap Cable Assignment.** The Mac asks one function whether the cables can be swapped (`cables_can_swap`: the two
  players in one mode). This game compares the two modes in place, at four: the footers of the Multiplayer menu and of
  its options, the options' button, and the swap itself.
  - The mid points `cables_swap_main`, `_footer`, `_button` and `cables_swap` have Player 1's mode there.
  - They make it "not set", which is no, unless players 1 and 2 are both on a Real Tone Cable and two are connected.
    That is the Mac's rule.
- **The edits.** The group `four_players` has 264 edits here, where the Mac's has 73. What the Mac asks of a function (a
  part's player and group, an input's player, the guitar keeper's places), this game has inlined at each place.
- **The strings' colours.** Where the Mac game asks `string_colour_at`, this game works a string's colour out in place,
  in 16 functions. Each checks the player against its two before it reads that player's set. A player past them kept
  the caller's default, white.
  - `players_colours.c` hooks `string_colour` as on the Mac. For the rest it uses the mid points `colours_player1` to
    `19`, one where each function has the player before its first check. There are four in 0xfe1540, which loads the
    player again before each read.
  - At each, a player of ours is given the game's player with the same set.
  - When neither of the two is on that set, the Mac's hook answers from the table itself. Here the player is given a
    number that is no player's: the one with which the place reads a word of ours for the set, as it reads the colour
    manager's object plus four times the number, in 32 bits (`rs_players_colours_number`). The checks would refuse it,
    so the edits (`CO1` to `CO36`) have them refuse -1 alone.
- **The sound's data and the overlay.** The players' banks are made from this game's own, `audio/windows/init.bnk` and
  `core.bnk` (the Mac's are in `audio/mac`). `bank_players.py` reads them unchanged, and `lp_build.py` copies it into
  Learn & Play's home with `cache_overlay.py`.
  - The Mac's launcher makes the overlay again when the setting changes. Here the start does (`players_overlay` in
    `lp_main.c`, not on iPhone and iPad). It compares the setting with `game/.rearmed/overlay-players`.
  - When they differ, it runs `/usr/bin/python3 -I cache_overlay.py players GAME learn-play` from the home. It logs the
    lines as `[menus] …`, as the Mac's launcher does.
  - This edition's FrontEnd_OpenFile (`frontend_open_file` in `win32_overrides.c`) asks `rs_mods_players_name` first, as
    the Mac's hook does. So the overlay's `patchupdate/players/` files come before the game's.
- **What players 3 and 4 choose** is kept in `players.txt` in this edition's home (`LP_HOME`; the Mac's is
  `RS_NATIVE_HOME`).
- **Their profiles** are written back by the game's save code, as on the Mac. The files kept beside them before a run's
  first write (`.before-players`) are read and written through this edition's Steam layer's own file functions, always
  in the app's copy of the saves.

### What a mod has in this edition

**Hook points.** `rc_hook_add_name` works as on the Mac. The hooks run on a view of the call, the Mac's SysV one, made
from `tools/targets/win-x86` ([recompiler](../recompiler/README.md#overrides-and-hook-points)). Of the 28 hook points
for mods (`tools/targets/names/hooks.list`), 25 work here:

- Twenty-one are functions of this game, some of them in this game's own shape, adapted in `symbols.map`.
- Four have no function here, and the platform layer runs them instead. `input_mode_is_cable` (new in 1.25.0) is
  inlined into a caller the built-in fix replaces, so the fix's own code runs the hooks. `input_sink` and `set_app_focus` are
  `win32_input.c`'s, as the game has window messages and an inlined tick. They have the Mac's values: macOS key codes,
  the character, and the pointer from the bottom left. `si_io` is the capture stream's, as the game reads its input
  through PortAudio ([Audio](#audio); new in 1.18.0). It has the Mac's arguments: a buffer a hook may change in place,
  on the device's I/O thread.

The other three are `unsupported`. A hook on one gives -1 and a log line. `cables_can_swap`, `play_detect_input` and
`detect_for_input` came with the Mac's work on inputs and players. They are in place in this game.

The list has 168 more, for a third and a fourth player (new in 1.24.0). 130 of them have an address here
([the others](#a-third-and-a-fourth-player-in-this-edition)). The 31 for what a song does and how it is
played (new in 1.25.0) are all here. So are the events, keys, controller buttons, song control,
settings and companion feed made from them ([Mac
design](../mac/DESIGN.md#what-the-game-is-doing)), and the control of the highway ([Mac
design](../mac/DESIGN.md#control-of-the-highway)).

**What differs, with the call the same:**

- `game_frame` is the ServiceManager tick of the Run loop, so it runs more often than frames are presented.
- A hook point that is also a fix of this edition's own (`autosave_warning`, `frontend_open_file`) runs a mod's hooks
  around the fix. The Mac edition's fix is a pre hook that can answer first. The shared fixes (`boot_intro_update`,
  `steam_dlc_owned`, `input_bind`) are pre hooks in both, so a mod's hook on those comes after the fix in both.
- While a mod hooks `input_sink` or `set_app_focus`, events wait for the game thread, at the start of each Present.
  They reach the game a frame later. A pre hook's change to `input_sink`'s arguments isn't taken. A change to
  `set_app_focus`'s is. A modifier key is a down and an up here. The Mac sends a down for both.
- `si_io`'s first argument isn't the game's input object. It is the audio layer's name for the input: the same each
  time an input is opened, different for each input open at a time, and not a pointer to read through.
- `si_io`'s second argument is the CoreAudio device. On the Mac it is the game's own id when the input is a channel of
  the input list. The buffer is in the game's format already: mono for the game's guitar input, with its channel and
  gain applied. It has whatever size the device's I/O cycle has. So a hook sees every buffer, where the Mac edition
  collects small ones into slots of 128 first.
- An argument this game's code has folded away isn't taken (`input_bind`'s `force`, `ui_event`'s last two). A hook
  reads its one value, and a change to it goes nowhere.

**Edits and mid points** (`tools/targets/win-x86/edits.map` and `mids.map`):

- The Mac edition's groups:
  - `seven_string` (731 edits: the game's arrays for six strings grown to eight);
  - `seven_line` (7 edits: the section string mask's bits of strings 6 and 7);
  - `plain_packages` (2 edits, and a mid point on the song file's decrypt).
- 163 mid points of the Seven-String Guitar.
- Two groups the Mac has not: `seven_glow` (3 edits) and `seven_barre` (1). These are the `Entity_SetScale` calls of
  the fret range glow and the barre markers. This game's edits inject them with the scale that a mid point at the
  same address put in `ecx` (`seven_frg*_scale`, `seven_pubbc_scale`). So the mod switches them on only with those
  points taken. The Mac calls it from the C of the points `*_setscale`, which are `none` here.
- The built-in fixes' twenty-five mid points are the Mac's: the eight `fps_*`, `tuner_skip_offer`,
  `manifest_request`, `manifest_response`, `fs_mount`, `fs_exists`, and the twelve of the stock-game fixes.
- The 38 points only the Mac needs are `none` here.
- The checks of the two tables are the Mac's ([Mac design](../mac/DESIGN.md)).

**Files** (`rc_file_provide`, `rc_file.h`) have the same interface as the Mac edition's. The Win32 seam's opens for
reading, reads, seeks, sizes, attributes, finds and mapped views (`win32_kfile.c`, `win32_ksync.c`) go through the
runtime's `rc_file_*`. These ask the mod's provider first. The provider sees host paths, after the seam has mapped
`C:\Rocksmith2014` and looked the path up without case.

**Edits of the game's files** (`rc_asset_edit`, `rc_asset.h`) have the same interface as the Mac edition's. The file with
every mod's edits is written to the game's `Update/` folder, as `mod-edits-<name>`. The native `frontend_open_file` opens
it by its `c:\rocksmith2014\update\` name, before the overlay's and the game's own
([how it works](../recompiler/README.md#edits-of-the-games-files)). A mod's own hook on `frontend_open_file` runs before
that. So if a mod replaces a whole archive there, its file wins over the edits.

**Drawing.** The render API (`rs_render.h`, [METAL.md](../mac/METAL.md#render-api-shimsincluders_renderh)) is in
libRSOpenGL, under the D3D9 layer. The overlay API is the Mac edition's `rsp_overlay.c`. It runs in
`d3d9_dev_present`, on the back buffer, before the frame is shown.

The rearmed-mods library (`rearmed-mods.dylib`, from 0.3.0) runs here as the same file as on the Mac. What it needs of
the game is in the tables ("the mods library" in `tools/targets/names`).

## Installer and build

`win-x86/install/lp_install.py` does the steps, in standard-library Python with only the tools macOS ships.
`tools/play-native/learn-play.sh` runs all of them in a terminal. `RS Re-ARMed Installer.app` runs the same commands,
with its own steps. The [Mac design](../mac/DESIGN.md#installer-and-build) has the installer app, the flow of both
editions and the parts both share. Neither touches the Mac game install or its saves.

1. **The game** (`game-locate`, `game-space`, `game-redirect`, `game-download`): Steam's download of depot 221683.
   It is downloaded the way the Mac edition downloads a Mac game that isn't installed
   ([the game from Steam's console](../mac/DESIGN.md#installer-and-build)), with the same `guide` lines.
   `lp_install.py` has this game's figures and words. Its space check adds the room the build needs to the
   download's. The exe's SHA-256 is checked against `target.toml`.
2. **The DLC** (`gamefiles.py dlc-fetch`): from the DLC depots, as for a downloaded Mac game. Steam can't start this
   game on a Mac, so the account's list comes from Steam's caches more often than from a ticket.
3. **The game files** (`game-copy`, `game-refresh`; `tools/play-native/gamefiles.py`, shared with the Mac install):
   the app's own copy in `LP_HOME/game`, as Steam may clear its depot folder. The copy is the depot folder, plus the
   PC archives `*_p.psarc` of its `dlc/` and of the Mac game's `dlc/`. `lp_main.c` refuses to start without the
   copy's `.rearmed/manifest.json`.
4. **The Microsoft DLLs** (`redist`):
   - from Steam's Common Redistributables on the Mac (`Steamworks Shared/_CommonRedist`), or a folder given with
     `--from`;
   - else from Microsoft's two redistributables, downloaded with `/usr/bin/curl` (on Linux, by Python) and SHA-256
     pinned. This is the only network access besides Steam.

   `/usr/bin/tar` unpacks the cabinets. Every DLL's SHA-256 is checked. D3DCompiler_42 is written rebased.
   Linux's setup takes none of them ([Libraries](#libraries)), and leaves the step out.
5. **The code image**, from the first of:
   - a capture folder, when one is given (`lp_image.py`);
   - the pinned image an earlier run made;
   - the copy's exe, unpacked with the seed (`game-image`). The seed is `LP_SEED`, `win-x86/unpack/seed.bin`, or the
     one in the installer app's Resources.

   Without any of them, `harvest-export` writes the harvester folder to take to the PC, and the run stops
   ([Getting the game image](#getting-the-game-image)).
6. **The build** (`build`, `lp_build.py`). Each translation is keyed by the SHA-256 of its input, its options, the
   translator's sources, the Python and Capstone versions, and the compiler and runtime headers.
   - A step whose key matches is skipped. A stopped run continues. After an update, only what changed is redone.
   - Each library has a record of what it was made from (`libgame_rc.a.made`): the headers, and each file's text and
     command. When the headers or the translation change, only the files the change reaches are compiled. The others'
     objects are taken out of the library. When the compiler has the same of both headers, nothing is redone. So it
     is from the first build that wrote a record: later than 1.24.0.
   - A key is deleted before the step it vouches for is redone, so a stopped run never leaves stale output.
   - The first build takes about 25 minutes on an M2, with a peak of about 2 GB in the build folder.
7. **The install** (`app-install`): one ad-hoc signed bundle, `~/Applications/RS Re-ARMed Learn & Play.app`.
   - `Contents/MacOS` has `rs2014_lp`, `libRSOpenGL.dylib` and `libnetguard.dylib`.
   - `Contents/Resources` has the game image (`lp_game.exe`), the DLL images, the shader corpus and the game's icon.
   - The bundle sets no environment. `lp_main.c` takes its folders from
     `~/Library/Application Support/RS Re-ARMed/learn-play/` (`LP_HOME`).
   - It takes the built-in mods switched off, and the other switches, from `settings.env` and `options.env` there
     (`lp_settings.c`). It follows the Mac launcher's rules. It reads only the 11 keys of `settings.env` and the 42
     of `options.env`, and a value already in the environment wins. It reads them before `mods_guard`, so the
     relaunch with the network guard keeps them.
8. **Clean** (`build-clean`): the intermediates go. The translated libraries (about 140 MB) stay, as the cache that
   makes the next run skip to the link.
9. **The shaders** (`tools/play-native/warm-shaders.sh`, the Mac edition's): the installed app's `--warm-shaders`
   ([Shader corpus](#shader-corpus)).

The installer's Refresh Game Files button runs the installed `gamefiles.py refresh`. With Learn & Play chosen, its
Settings and switches… sheet writes `learn-play/settings.env` and `learn-play/options.env`, as it writes the Mac
edition's ([Mac design](../mac/DESIGN.md#installer-and-build)).

**On x86-64 Linux** (new in 1.24.0) the Linux edition's setup takes the same steps with the same tools
([Linux design](../linux/DESIGN.md#installer-and-build)). What differs:

- It gets no DLLs of Microsoft's (not released). With `LP_MSCRT=1` or `LP_BUILD_D3DX=1`, `cab.py` reads the cabinets, as
  GNU tar can't.
- `linux/install/lp_build_linux.py` is in the place of step 6. It has `lp_build.py`'s units and keys, compiled by the
  player's clang or gcc and linked with the AppImage's `lp-host.o`, which has the C runtime in it.
- The setup's Settings and switches page writes `learn-play/settings.env` and `options.env`, as the Mac sheet does. On
  Linux `lp_settings.c` also takes four of that edition's sound switches from them (`lp_linux_options_keys`). It reads
  two more of that edition's switches only for the log.
