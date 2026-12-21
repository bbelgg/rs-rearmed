# Linux: the Mac game on x86-64 Linux

Runs the Steam macOS build of Rocksmith 2014 Remastered on x86-64 Linux without translating it: the Mac game's own
x86-64 code, loaded at its own address by a loader of the project's, its macOS imports answered by a Darwin layer,
the C library and the project's shims built for Linux, in an SDL 3 window drawn with OpenGL through EGL. The packaged
form is an AppImage that sets the game up from the player's own Steam copy. On arm64 Linux the Mac game is translated
and reaches its main menu under emulation and a song's note highway on an Apple M1, and Learn & Play's program builds
(not released: [ARM64.md](../docs/linux/ARM64.md#where-the-mac-game-stands)). The
docs are in [docs/linux](../docs/linux/README.md): install and play ([INSTALL.md](../docs/linux/INSTALL.md)), how it
works ([DESIGN.md](../docs/linux/DESIGN.md)), status and open work ([PLAN.md](../docs/linux/PLAN.md)), tests and
diagnostics ([TESTING.md](../docs/linux/TESTING.md)), measurements ([PERFORMANCE.md](../docs/linux/PERFORMANCE.md)),
and arm64 ([ARM64.md](../docs/linux/ARM64.md)).

## Architecture

```
the Mac game's image, decrypted                          darwin-imports.tsv
(tools/steamless/decrypt.py, from the user's Steam)              |  gen_import_table.py
        |  src/loader.c: mapped at 0x100000000, its own address  v
        v                                                  src/imports.c
   rs-rearmed (src/main.c) <---- each of the 681 imports: the C library, darwin/ (the Darwin layer),
        |                        the project's libraries, or an address that stops the run and names it
        |  src/patch.c: native code written into the game (overrides, hook points, mid points, edits)
        v
   the initializers, then src/shell.c (SDL 3 over EGL)
        |                         |                              |
   libRSOpenGL.so            darwin/dw_audio.c             libsteam_api.so (offline), libCg.so,
   on libRSSystemGL.so       over src/audio_select.c's     the game's own Bink library (RAD's);
   (gl/, OpenGL through EGL) PipeWire, JACK or PulseAudio  mods (.so), behind the network guard
                             module, or ALSA               linked into the program
```

At run time `rs-rearmed` sets up its home folder (`RS_NATIVE_HOME`, else `rs-rearmed` under XDG's data folder) and
starts the network guard (`tools/ws8/netguard/netguard_linux.c`), then maps the image and binds its imports by the
class `darwin-imports.tsv` gives each. On an image of the game's size it writes the overrides and hook points, loads
the mods and writes the mid points. It runs the game's 3,487 static initializers, and with `--run` chooses the sound
system and runs the shell's frame loop. An import nothing answers is an address with no access: the first call or
read stops the run and names it (exit status 3). `install/rs_install.py` does the setup and the start around it,
and the AppImage's `AppRun` is `install/launch.sh`, which runs it.

## Components

- `Makefile` — the build, for x86-64 Linux: `all` (`rs-rearmed`, `libsteam_api.so`, the audio modules), `gl`
  (`libRSSystemGL.so`, `libRSOpenGL.so`, `libCg.so`), `check`, `check-steam`, `check-gl`, `appdir`, `appimage`,
  `clean`; nothing for the videos, which the game's own Bink library plays. For arm64 (the compiler's architecture: a
  cross compiler's too) Learn & Play's part and the Mac game's program without the game (`mac`), and `check` what of
  them is arm64's
- `src/` — the program: `main.c` (its flags, the home folder, the order of the start), `loader.c` (the image mapped,
  bound and its initializers run), `imports.c` (who answers each import), `patch.c` (native code at game functions),
  `direct.c` (the recompiler runtime's functions where nothing is translated, and calls into the game), `shell.c`
  (the window, its OpenGL context, the frame loop and input), `upscale.c` (the render scale, sharpening and
  low-latency presentation) with `gl_pass.c` (what those passes share), `picture_grade.c` (a colour grade for
  mods), `audio_select.c` (which sound system), `audio_pipewire.c`, `audio_jack.c`, `audio_pulse.c` (each a module
  beside the program), `audio_exclusive.c` and `audio_alsa.c` (ALSA, and exclusive mode), `audio_common.c`,
  `audio_glue.c` (the game's side for the `audio` override module), `translated.c` (on arm64, in the place of
  `loader.c`, `patch.c` and `direct.c`: the game's translation loaded and bound by the recompiler's runtime),
  `video.c` (`--video`: one of the game's videos decoded, with a hash of each frame);
  `rsl.h`, `rsl_audio.h`, `macho.h`
- `darwin/` — the Darwin layer: `dw_libc.c`, `dw_file.c`, `dw_errno.c`, `dw_pthread.c` (Darwin's names, numbers and
  layouts over glibc's), `dw_mach.c` (Mach and libkern's atomics), `dw_cf.c` (a small CoreFoundation),
  `dw_accelerate.c` and `dw_simd.c` (what the game uses of vDSP and simd), `dw_rune.c` (the C locale's table),
  `dw_sysctl.c`, `dw_display.c` (the display's modes), `dw_audio.c` (CoreAudio's devices and the audio graph, over a
  backend), `dw_net.c` (the game's network calls, refused); `dw.c`, `dw.h`, `dw_cf.h`
- `gl/` — `system_gl.c` (`libRSSystemGL.so`: Mesa as the renderer's OpenGL backend expects Apple's OpenGL, CGL over
  EGL), `picture_gl.c` (MSAA, anisotropic filtering, the supersampled screen), `gen_system_gl.py` and
  `khronos_headers.py` (the build runs them: libRSSystemGL's forwarders, and OpenGL's headers from Khronos's as Mesa
  installs them)
- `compat/` — the few macOS functions and header names the shared code uses, so that `shims/` builds from its own
  sources (CommonCrypto's SHA-1 among them); `rs_linux.h` is included first (`-include`) in most of the shared code built for Linux
- `third_party/pffft/` — PFFFT (`pffft.c`, `pffft.h`, unchanged; FFTPACK's licence), the FFT under
  `darwin/dw_accelerate.c`'s vDSP
- `zlib/build-zlib-ng.sh` — the zlib-ng under the game's zlib (the `zlib` override module), with its release's checksum
- `install/` — `rs_install.py` (the setup and the start, over the Mac's tools: `tools/play-native/gamefiles.py`,
  `tools/steamless/decrypt.py`), `rs_gui.py` (the installer's window, GTK 3), `rs_dropdown.py` (its drop-down lists),
  `rs_settings.py` (Settings and switches, held to the Mac installer's lists by `test_rs_settings.py`), `launch.sh`,
  `rs-rearmed.desktop`, `rs-rearmed.svg`, `appimage.sh`, `container-build.sh` and `Containerfile` (the AppImage built on
  Ubuntu 22.04), `build-from-git.sh`; `test_rs_install.py`
- `lp/` — Learn & Play's program (not released), built without the game as one object (`lp-host.o`) that the
  setup links with the translated game (`lp-link.sh`): `lp.mk` (`make lp`, `lp-check`), `lp_host.c` (its home and
  start), `lp_window.c` (its SDL 3 window), `lp_audio.c` (the audio layer on this edition's sound; `lp_nosound.c`
  without ALSA), `d3d9_ctx_egl.c` (the D3D9 layer's OpenGL context between threads), `lp-sysroot.sh` (the sysroot of
  an `LP_SYSROOT=1` build); its tests in `lp/test/`. The setup is `install/rs_lp.py`, with `install/lp_build_linux.py`
  (the build driver: the translation, compile and link) and `install/lp_driver.py` (what
  the two agree on)
- `mac/` — the Mac game's program on arm64 (not released), built without the game as one object (`mac-host.o`) that
  `install/mac_build_linux.py` links with the game translated on the PC that has it (`mac-link.sh`): `mac.mk` (`make
  mac`, `mac-check`, `mac-library-check`, `mac-init-check`, `mac-video-check`); the stand-in for the game and the
  expected import reports in `mac/test/`
- `test/` — `layer_test.c` (the Darwin layer), `call_test.c` (calls into the game), `patch_test.c` (edits and mid
  points), `netguard_host.c` (the network guard, with the Mac's self-test loaded as a mod is), `crypto_test.c` (the
  zlib and AES put in the game's place, against the game's own), `rt64_test.c` (the recompiler's 64-bit runtime on
  arm64, with no game), `mods/test_mod.c` (a small mod, with its build line)
- `first_run.py` — the game's initializers in a Python process, with nothing built: the first thing to run on an
  x86-64 Linux machine (and, under Rosetta, on a Mac for reference)
- `import_census.py`, `darwin-imports.tsv` — every import of the image, with what the Linux build does about it;
  `bink-imports.tsv`, those of the game's Bink library that the image lacks; `gen_import_table.py` makes the loader's
  table of them
- `check_patch_sites.py`, `patch-sites.tsv`, `patch-edits.tsv` — where a jump can be written for each hook point,
  mid point and long edit; `gen_mids.py` and `gen_edits.py` make the build's tables from them
- `latency_test.py` — the delay from the guitar input to the output, through a windowless copy of the game
  ([`tools/latency/loop_test.py`](../tools/latency/loop_test.py) measures a player's, through a cable loop)
- `video_test.py` — the game's videos decoded by RAD's code on x86-64 and by its translation, frame by frame
- `test_first_run.py`, `test_import_census.py`, `test_loader.py` — the Python tests

From the shared tree the build compiles, as they are: the runtime's `rc_hook.c`, `rc_mid.c`, `rc_mods.c`, `rc_file.c`
and the Mac target's tables (`tools/targets/mac-x64`), the built-in fixes (`tools/ws7/recomp/overrides/mods`), the
`online` override module, the `zlib` module and the AES of `crypto` (with `shims/game`'s crypto), and the `audio`
module's input queue and ring, the guitar input's policy
(`shims/coreaudio/rs_audio_input.c`), the Mac shell's C half (`shims/platform`, `tools/ws7/recomp/app`), and
`shims/steam`, `shims/opengl` and `shims/cg`. Not `shims/bink`: the Mac edition's FFmpeg in the place of RAD's
library, which Linux runs as the game's own code is run, and arm64 Linux translates with it.

## Build and run

The AppImage, for players: `install/build-from-git.sh`, or `install/container-build.sh` from a clone
([INSTALL.md](../docs/linux/details/INSTALL.md#build-by-hand)). By hand, from the repository root, on x86-64 Linux:

```sh
make -C linux all gl                      # build/linux: rs-rearmed (the shell where SDL 3's headers are), its libraries
make -C linux check check-gl               # the layer, calls, patches, network guard and Steam tests, --init-only and
                                           # the zlib and AES against the game's on the image when it is there
                                           # (RS_GAME_DIR: with the game's folder); the renderer's offscreen and Cg tests
make -C linux appimage                     # build/linux/RS_Re-ARMed-<version>-x86_64.AppImage (appdir: the folder)
build/linux/rs-rearmed --bind-only         # who answers each of the image's 681 imports
build/linux/rs-rearmed --init-only --count # the initializers run, and the imports they called
build/linux/rs-rearmed --boot GAME --frames 3 --survey   # the game's start without a window, and what it asks for
build/linux/rs-rearmed --run GAME          # the game in a window, GAME being the game's folder
SDL_VIDEODRIVER=offscreen build/linux/rs-rearmed --run GAME --frames 600 --picture f --picture-every 60
                                           # with no display: 600 frames, every 60th saved as f.<frame>.ppm
#   --size WxH  --picture-frame N  --keys 600:return,900:down  --no-overrides
python3 linux/install/rs_install.py setup  # the game from Steam into ~/.local/share/rs-rearmed, then:
python3 linux/install/rs_install.py        # the game (status, refresh, run, installer, menu: INSTALL.md)
```

`make -C linux` alone builds no program: name the targets. The image is `--image FILE`, else `RC_IMAGE`, else
`build/steamless/Rocksmith2014_x64_decrypted`. Exit status: 0; 1 for an image that can't be loaded; 2 for what isn't
written yet (or a build without the shell asked for `--run`); 3 for an import with no answer; 4 for a fault; the
signal SIGALRM if the report of either waits five seconds. The ctest names are `linux.imports`, `linux.first_run`,
`linux.loader`, `linux.install` and `linux.settings` ([TESTING.md](../docs/linux/TESTING.md)).

## The census

```sh
python3 linux/import_census.py            # the imports by library and by class, from your own decrypted image
python3 linux/import_census.py --check    # fails when the table and the image name different imports
python3 linux/import_census.py --list     # every import with its class
python3 linux/test_import_census.py       # its test (ctest: linux.imports)
```

It reads the Mach-O itself, with no Apple tool, so it runs on Linux and on a Mac. The image is the one
`tools/steamless/decrypt.py` makes (`build/steamless/Rocksmith2014_x64_decrypted`, or `RC_IMAGE`); without one it
counts the table alone. Of the 681 imports, from 19 libraries: 243 are the system's own (glibc, libm, libgcc, GNU
libstdc++), 146 the project's libraries' (OpenGL, Cg, Steam), 16 RAD's Bink library's, 11 the runtime's, 46 adapted
(Darwin's prototype over the system's function), 75 emulated (a Darwin-only facility written anew), 31 part of a
stand-in for a macOS service, 15 refused (the network) and 98 stubs, for what nothing the program runs calls.
