# Win-x86: Learn & Play static recompiler

This folder translates the 32-bit Windows "Learn & Play" build of Rocksmith 2014 into an arm64 macOS binary. It
uses the 32-bit front end of the ws7 recompiler (`tools/ws7/recomp`, PE mode). The docs are in
[docs/windows](../docs/windows/README.md):

- install and play: [INSTALL.md](../docs/windows/INSTALL.md)
- how it works: [DESIGN.md](../docs/windows/DESIGN.md)
- status and open work: [PLAN.md](../docs/windows/PLAN.md)
- tests and diagnostics: [TESTING.md](../docs/windows/TESTING.md)

## Architecture

```
game image (image/lp_image.py, unpack/ or a harvest)    msvcr100 / msvcp100; on the Mac d3dx9_42 / D3DCompiler_42 / bink2w32
        |  gen_image_pe.py (--wrappers, --target, --skip)    |  gen_image_pe.py --module NAME
        v                                                    v
   game/obj/libgame_rc.a                           modules/NAME/obj/libgame_rc.a
        \_______________________  ________________________/
                                v  link
   app/lp_main.c + shims/ (Win32 seam, D3D9 on libRSOpenGL, offline Steam) + rc32 runtime
                                v
                            rs2014_lp
```

At run time `rs2014_lp`:

1. maps every image at its preferred base in the 4 GB guest window;
2. binds the imports between the images (`msvcrt.dll` is an alias of `msvcr100`);
3. starts the DLLs (DllMain);
4. calls the game's entry point on a thread with a large host stack.

An import that no image exports goes to the Win32 seam by name (`shims/win32_dispatch.c`). On Linux those are D3DX's and
Bink's too: d3dx9_42, D3DCompiler_42 and bink2w32 are not in the build (`LP_BUILD_D3DX=1` and `LP_BUILD_BINK=1` put them
in). Its msvcr100 and msvcp100 are this project's own (`shims/win32_crtown.c`): images with no translated code, whose
exports are native functions (`LP_MSCRT=1` puts Microsoft's in).

## Components

- `unpack/`: unpacks the exe on the Mac with the release's seed (`lp_unpack.py`), and says how a seed is made.
- `harvest/`: the one-time capture tool for a Windows PC, for a build without the seed. It is prebuilt and comes
  with its source.
- `image/`: makes the game image from the unpacked exe or a harvest (`lp_image.py`). `lp_p1.py` counts what is
  in it to translate.
- `imports/`: the import tables (IAT slots and VMProtect wrapper sites) at link addresses.
- `install/`: the install steps (`lp_install.py`): the game from Steam, the code image and the Microsoft DLLs.
  Their pins are in `tools/targets/win-x86/target.toml`. `lp_build.py` does the build, the app bundle and the clean-up,
  through `lp_install.py build`, `app-install` and `build-clean`.
- `build/`: the build by hand.
  - `translate.sh`: the game (15-25 minutes).
  - `build_modules.sh`: the DLLs.
  - `build_shims.sh`: the shims.
  - `build_gl.sh`: libRSOpenGL without CMake.
  - `build.sh`: all of them, then the link.
- `shims/`: the Win32 seam.
  - `win32_dispatch.c`: imports by name.
  - `win32_kernel32.c`, `win32_kfile.c`, `win32_ksync.c`: kernel32. `win32_ntdll.c`: ntdll.
  - `win32_heap.c`: the guest's heap. `win32_heap_old.c` is 1.24.0's, kept for one release.
  - `win32_user32.c`: user32.
  - `win32_input.c`: keyboard and mouse from the host window.
  - `win32_net.c`: ws2_32, iphlpapi and wininet, all offline.
  - `win32_misc.c`: advapi32, ole32, shell32, winmm, setupapi, rpcrt4, dinput8, xinput1_3 and gdi32.
  - `win32_bink.c`: bink2w32, the videos, over the Mac edition's Bink library (`shims/bink`). Linux's, where the DLL is
    not translated.
  - `win32_d3d9.c` and `d3d9/`: Direct3D 9 on libRSOpenGL.
  - `win32_d3dx.c` and `win32_d3dx_effect.c`: D3DX, native.
  - `win32_overrides.c`: native replacements of game functions. These are the built-in fixes only this edition
    has. The fixes both editions share are in `tools/ws7/recomp/overrides/mods/`: `mods_shared.c`, `framerate.c`, and
    the `players*.c` files of a third and a fourth player.
  - `win32_crtmath.c`: msvcr100's math and `memcpy`, native.
  - `win32_crtfmt.c`: its `sprintf` and the like.
  - `win32_crt.c`, `win32_crtstr.c`, `win32_crtnum.c`, `win32_crttime.c`, `win32_crtmisc.c`: its strings, numbers from
    text, calendar, sorting and paths, and the check beside the translated ones.
  - `win32_crtheap.c`: its `malloc`, `new` and their like, native.
  - `win32_crteh.c`: its exceptions, `setjmp`, `std::exception` and `dynamic_cast`, native.
  - `win32_crtstart.c`: its start-up, native: initializers, the environment, the "C" locale, locks, threads.
  - `win32_crtfile.c`: its files (`fopen` to `printf`, `_stat64`, `rename`), native.
  - `win32_crtstream.c`: msvcp100's streams, native.
  - `win32_crtown.c`, `win32_crtcpp.c`: the two DLLs themselves, for a program without translated ones: their images,
    and the few functions and the data that the files above leave to them.
  - `win32_frame.c`: the frame log.
  - `steam/`: the offline steam_api.
  - `audio/`: WASAPI and winmm on CoreAudio.
- `shaders/`: the sources of the Metal shader corpus.
  - `programs.tsv`: the list of programs the game links, as hashes only.
  - `lp_shaders.c`: makes their GLSL from the user's game files.
  - `record_programs.py`: adds a run's programs to the list.
- `online/`: the offline online layer. `online32.c` patches RSConnect's vtables at start-up.
- `app/`: `lp_main.c` loads, binds, starts and runs the game. `lp_window.m` and `lp_screen.c` make the window
  and its rules. `lp_settings.c` reads `settings.env`, `options.env` and the copy's `steam.env`.
- `crt/`, `d3dx/`, `bink/`: the CRT, D3DX and Bink probes, which run the DLLs without the game.
- `crt/wine/`: makes a C runtime from Wine's source, translated, to compare the native one with
  ([its page](crt/wine/README.md)). No release has it.
- `test/`: the host tests of the D3D9 layer and the window rules. The seam's tests are in `shims/tests`,
  `shims/audio/tests`, `shims/steam/tests` and `online/tests`.

The names the code gives the game's functions, globals, fields, hook points and edits are in the per-game tables,
`tools/targets/win-x86` ([tools/targets](../tools/targets/README.md)). The functions the built-in fixes replace are
listed there too, in `names/overrides/win32.list`. The translation's skip file is generated from that list.

## Build and run

The installer does all of it. `tools/play-native/learn-play.sh` ([INSTALL.md](../docs/windows/INSTALL.md)) builds
into `$RS_BUILD_DIR/win-x86/lp` with `lp_install.py build`. It installs `~/Applications/RS Re-ARMed Learn &
Play.app`. The user's own files stay in `~/Library/Application Support/RS Re-ARMed/learn-play`
([where things are](../docs/windows/details/INSTALL.md#where-things-are)).

By hand, every input path is an environment variable. Nothing made from Microsoft's or the game's binaries is
committed.

```sh
export LP_BUILD=<build root> LP_PY=<python with capstone>
export LP_GAME_DIR=<the Windows game folder>       # the build reads bink2w32.dll from it (or LP_BINK2W32)
export LP_IMAGE=<lp_game.exe from image/lp_image.py>
export LP_MSVCR100=<msvcr100.dll> LP_MSVCP100=<msvcp100.dll> LP_D3DX9=<d3dx9_42.dll> LP_D3DCOMPILER=<D3DCompiler_42.dll>
export LP_CMAKE_DIR=<cmake build dir with libRSOpenGL (cmake --build DIR --target opengl)>
#   or, without CMake: OUT_DIR=<dir> win-x86/build/build_gl.sh; export LP_GL_DIR=<dir>
LP_TRANSLATE=1 LP_MODULES_BUILD=1 win-x86/build/build.sh
```

`build.sh` runs these steps in order:

1. `translate.sh`, with `LP_TRANSLATE=1`. It writes the game's tables and skip file with
   `tools/targets/targets.py gen --target win-x86`, then translates the image.
2. `build_modules.sh`, with `LP_MODULES_BUILD=1`.
3. It writes the tables for the rest of the build (`targets.py gen --target win-x86`).
4. `build_shims.sh`, the runtime, the app and the link.

Without the two switches it uses the translations already there. The result is `$LP_BUILD/out/rs2014_lp`, with the
images and libraries it loads beside it. To run it, see [Game runs](../docs/windows/TESTING.md#game-runs).

The run-time and diagnostics variables are listed in [docs/windows/TESTING.md](../docs/windows/TESTING.md#diagnostics).
All of them are read with `getenv` in `app/`, `shims/` and the runtime.
