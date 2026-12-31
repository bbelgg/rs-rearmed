# Linux: the Mac game on x86-64 Linux

This folder runs the Steam macOS build of Rocksmith 2014 Remastered on x86-64 Linux. Nothing is translated. The Mac
game's own x86-64 code runs at its own address, mapped by RS Re-ARMed's own loader. Its macOS imports are answered by a
Darwin layer, by Linux's own C library, and by the project's shims, built for Linux. The game draws in an SDL 3 window,
with OpenGL through EGL. Players get an AppImage that sets the game up from their own Steam copy.

On arm64 Linux the Mac game is translated on the player's PC, as Learn & Play is (a beta, new in 1.24.0:
[ARM64.md](../docs/linux/ARM64.md#where-the-mac-game-stands)).

The docs are in [docs/linux](../docs/linux/README.md):

- install and play: [INSTALL.md](../docs/linux/INSTALL.md)
- how it works: [DESIGN.md](../docs/linux/DESIGN.md)
- status and open work: [PLAN.md](../docs/linux/PLAN.md)
- tests and diagnostics: [TESTING.md](../docs/linux/TESTING.md)
- measurements: [PERFORMANCE.md](../docs/linux/PERFORMANCE.md)
- arm64: [ARM64.md](../docs/linux/ARM64.md)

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
   on libRSSystemGL.so       over src/audio_select.c's     libRSBink.so (the videos);
   (gl/, OpenGL through EGL) PipeWire, JACK or PulseAudio  mods (.so), behind the network guard
                             module, or ALSA               linked into the program
```

At run time, `rs-rearmed` does this, in order:

1. It sets up its home folder: `RS_NATIVE_HOME`, else `rs-rearmed` under XDG's data folder.
2. It starts the network guard (`tools/ws8/netguard/netguard_linux.c`).
3. It maps the image and binds each import by the class `darwin-imports.tsv` gives it.
4. On an image of the game's size, it writes the overrides and hook points, loads the mods and writes the mid points.
5. It runs the game's 3,487 static initializers.
6. With `--run`, it chooses the sound system and runs the shell's frame loop.

An import that nothing answers is bound to an address with no access. The first call or read stops the run and names
the import (exit status 3). `install/rs_install.py` does the setup and starts the program. The AppImage's `AppRun` is
`install/launch.sh`, which runs `rs_install.py`.

## Components

- `Makefile`: the build, for x86-64 Linux. Its targets:
  - `all`: `rs-rearmed`, `libsteam_api.so` and the audio modules
  - `gl`: `libRSSystemGL.so`, `libRSOpenGL.so` and `libCg.so`
  - `check`, `check-steam`, `check-gl`: the tests
  - `bink`, a part of `all`: `libRSBink.so`, which plays both games' videos (`shims/bink`, over an FFmpeg it
    downloads and builds once)
  - `appdir`, `appimage`, `clean`

  For arm64 it builds Learn & Play's part and the Mac game's program without the game (`mac`). `check` then runs what of
  the tests is arm64's. The compiler's architecture decides, a cross compiler's too.
- `src/`: the program.
  - `main.c`: its flags, the home folder and the order of the start
  - `loader.c`: maps and binds the image, and runs its initializers
  - `imports.c`: who answers each import
  - `patch.c`: native code written at game functions
  - `libraries.c`: the game's libpng, libjpeg and Lua, which become jumps to the native ones
  - `direct.c`: the recompiler runtime's functions, where nothing is translated, and calls into the game
  - `shell.c`: the window, its OpenGL context, the frame loop and input
  - `upscale.c`: the render scale, sharpening and low-latency presentation. `gl_pass.c` holds what those passes share.
  - `picture_grade.c`: a colour grade for mods
  - `hdr_window.c`, `hdr.c`, `hdr.h`: HDR's window and its frames ([DESIGN.md](../docs/linux/DESIGN.md#hdr)).
    `hdr_picture.c` is its test picture (`--hdr-test`).
  - `audio_select.c`: picks the sound system
  - `audio_pipewire.c`, `audio_jack.c`, `audio_pulse.c`: each built as a module beside the program
  - `audio_exclusive.c`, `audio_alsa.c`: ALSA, and exclusive mode
  - `audio_common.c`: what every audio backend shares: real-time threads, sound cards in `/proc/asound`, input names
  - `audio_glue.c`: the game's side of the `audio` override module
  - `translated.c`: on arm64, in the place of `loader.c`, `patch.c` and `direct.c`. The recompiler's runtime loads and
    binds the game's translation.
  - `video.c`: `--video`, one of the game's videos decoded, with a hash of each frame
  - `rsl.h`, `rsl_audio.h`, `macho.h`: the headers of the loader, of the sound backends, and of the Mach-O format
- `darwin/`: the Darwin layer.
  - `dw_libc.c`, `dw_file.c`, `dw_errno.c`, `dw_pthread.c`: Darwin's names, numbers and layouts over glibc's
  - `dw_mach.c`: Mach, and libkern's atomics
  - `dw_cf.c`: a small CoreFoundation
  - `dw_accelerate.c`, `dw_simd.c`: what the game uses of vDSP and simd
  - `dw_rune.c`: the C locale's table
  - `dw_sysctl.c`: `sysctl`, answered as an Intel Mac answers it on x86-64, and as an Apple silicon Mac on arm64
  - `dw_display.c`: the display's modes
  - `dw_audio.c`: CoreAudio's devices and the audio graph, over a backend
  - `dw_net.c`: the game's network calls, refused
  - `dw.c`, `dw.h`, `dw_cf.h`: the layer's tables and headers
- `gl/`:
  - `system_gl.c`: `libRSSystemGL.so`. It gives the renderer's OpenGL backend Mesa in the shape of Apple's OpenGL,
    with CGL over EGL.
  - `picture_gl.c`: MSAA, anisotropic filtering and the supersampled screen
  - `tile_gl.c`: what a tile-based graphics chip, as a Raspberry Pi's, need not load or store
  - `halves_gl.c`: uploads in two halves on a Raspberry Pi, around a fault of its driver
  - `hdr_gl.c`: what of HDR happens inside the game's frame
  - `gles.c`, `gles_shader.c`, `gles_tex.c`: an OpenGL ES 3 layer for the Android port
    ([android/README.md](../android/README.md)). `glrec.c` records the OpenGL calls, and `test/glreplay.c` draws a
    recording again. None of them is in the Linux edition: only a build with `GLES=1` has them, which `check-gles`
    makes.
  - `gen_system_gl.py`, `khronos_headers.py`: the build runs them. The first makes libRSSystemGL's forwarders. The
    second makes OpenGL's headers from Khronos's, as Mesa installs them.
- `compat/`: the few macOS functions and header names the shared code uses, so `shims/` builds from its own sources.
  CommonCrypto's SHA-1 is among them. Most of the shared code built for Linux includes `rs_linux.h` first
  (`-include`).
- `third_party/pffft/`: PFFFT (`pffft.c`, `pffft.h`, unchanged; FFTPACK's licence). It is the FFT under
  `darwin/dw_accelerate.c`'s vDSP, and of Learn & Play's note detection (`win-x86/shims/win32_spectrum.c`).
- `zlib/build-zlib-ng.sh`: builds the zlib-ng that takes the place of the game's zlib (the `zlib` override module).
  It holds the release's checksum.
- `pictures/build-pictures.sh`: builds the libpng and the libjpeg-turbo that take the place of both games' (the `png`
  and `jpeg` override modules, `win-x86/shims/win32_png.c` and `win32_jpeg.c`). It holds the releases' checksums.
- `install/`:
  - `rs_install.py`: the setup and the start. It uses the Mac's tools, `tools/play-native/gamefiles.py` and
    `tools/steamless/decrypt.py`.
  - `rs_gui.py`: the installer's window, in GTK 3
  - `rs_dropdown.py`: that window's drop-down lists
  - `rs_mods.py`: the third-party mods it can install (`tools/installer/mods.json`)
  - `rs_settings.py`: Settings and switches. `test_rs_settings.py` holds it to the Mac installer's lists.
  - `launch.sh`, `rs-rearmed.desktop`, `rs-rearmed.svg`: the packaged command, its menu entry and its icon
  - `appimage.sh`: packs the AppImage
  - `container-build.sh`, `Containerfile`: build the AppImage on Ubuntu 22.04
  - `build-from-git.sh`: gets the source with git and builds the AppImage in a container
  - `test_rs_install.py`: the setup's tests
- `lp/`: Learn & Play's program (new in 1.24.0). It is built without the game, as one object (`lp-host.o`). The setup
  links that with the translated game (`lp-link.sh`).
  - `lp.mk`: `make lp` and `lp-check`
  - `lp_host.c`: its home and start
  - `lp_window.c`: its SDL 3 window
  - `lp_audio.c`: the audio layer on this edition's sound. `lp_nosound.c` is for a build without ALSA.
  - `d3d9_ctx_egl.c`: the D3D9 layer's OpenGL context between threads
  - `lp-sysroot.sh`: the sysroot of an `LP_SYSROOT=1` build
  - `test/`: its tests

  The setup is `install/rs_lp.py`. `install/lp_build_linux.py` is the build driver: the translation, compile and link.
  `install/lp_driver.py` holds what the two agree on.
- `mac/`: the Mac game's program on arm64 (new in 1.24.0). It is built without the game, as one object (`mac-host.o`).
  `install/mac_build_linux.py` links that with the game, translated on the PC that has it (`mac-link.sh`).
  - `mac.mk`: `make mac`, `mac-check`, `mac-library-check`, `mac-init-check`, `mac-video-check` and
    `mac-libraries-check`
  - `test/`: the stand-in for the game, and the expected import reports
- `test/`:
  - `layer_test.c`: the Darwin layer
  - `call_test.c`: calls into the game
  - `patch_test.c`: edits and mid points
  - `netguard_host.c`: the network guard, with the Mac's self-test loaded as a mod is
  - `folder_test.c`: names in any letter case, with the folders' names kept
  - `text_test.c`: the games' strings counted
  - `crypto_test.c`: the zlib, AES and 7-Zip decoder that take the game's place, checked against the game's own, with
    the strings counted and the look-up in archives
  - `libraries_test.c`: the libpng, libjpeg-turbo and Lua that do, the same way
  - `json_test.c`: the game's JSON run natively, checked against the game's own functions
  - `scene_test.c`, `drawing_test.c`, `effects_test.c`, `loops_test.c` (with `busy_test.h`): the Mac game's busiest
    functions, native on arm64, checked against the game's own
  - `vorbis_test.c`, `kissfft_test.c`: the Vorbis decoder and the Kiss FFT both games share, by themselves and against
    the Mac game's own (`game_image.h`: its image in a test's memory)
  - `rt64_test.c`: the recompiler's 64-bit runtime on arm64, with no game
  - `mods/test_mod.c`: a small mod, with its build line
  - `mods/trap_mod.c`: a mod that traps a list of the game's functions, to see which a run reaches (x86-64)
  - `hdr_gl_test.c`: HDR's shaders and a frame made as the games make theirs, in nits
  - `test_hdr.py`, `hdr_compositor.py`: HDR's window, on a Wayland compositor of the test's own
  - `hdr_look.py`: an HDR frame looked at without an HDR screen
- `first_run.py`: runs the game's initializers in a Python process, with nothing built. It is the first thing to run
  on a new x86-64 Linux machine. Under Rosetta it also runs on a Mac, for reference.
- `import_census.py`, `darwin-imports.tsv`: every import of the image, with what the Linux build does about it.
  `bink-imports.tsv` lists the imports of the game's own Bink library that the image lacks: `RS_NATIVE_BINK=0` plays the
  videos with it. `gen_import_table.py` makes the loader's table from them.
- `check_patch_sites.py`, `patch-sites.tsv`, `patch-edits.tsv`: where a jump can be written for each hook point, mid
  point and long edit. `gen_mids.py` and `gen_edits.py` make the build's tables from them.
- `latency_test.py`: the delay from the guitar input to the output, through a windowless copy of the game.
  [`tools/latency/loop_test.py`](../tools/latency/loop_test.py) measures a player's delay, through a cable loop.
- `vorbis_test.py`: the game's own sounds, and songs, through `test/vorbis_test.c`
- `video_test.py`: the game's videos decoded by `libRSBink.so` and by RAD's own code, frame by frame
- `test_first_run.py`, `test_import_census.py`, `test_loader.py`: the Python tests

The build compiles these from the shared tree, unchanged:

- the runtime's `rc_hook.c`, `rc_mid.c`, `rc_mods.c`, `rc_file.c`, `rc_asset.c`, `rc_7z.c` and `rc_psarc.c`, and the
  Mac target's tables (`tools/targets/mac-x64`)
- the built-in fixes (`tools/ws7/recomp/overrides/mods`)
- the `online` override module, the `zlib`, `vorbis` and `kissfft` modules, and the AES of `crypto`, with `shims/game`'s
  crypto, Vorbis decoder and Kiss FFT
- the `text` and `archive` override modules, which are this edition's alone so far
- the LZMA SDK's decoder (`shims/game/third_party/lzma-26.06`), for one of the built-in fixes' files, `sevenzip.c`
- the `audio` module's input queue and ring, and the guitar input's policy (`shims/coreaudio/rs_audio_input.c`)
- the Mac shell's C half (`shims/platform`, `tools/ws7/recomp/app`)
- `shims/steam`, `shims/opengl` and `shims/cg`
- `shims/bink`, over FFmpeg, for both games' videos (`libRSBink.so`)

## Build and run

For the players' AppImage, run `install/build-from-git.sh`, or `install/container-build.sh` from a clone
([INSTALL.md](../docs/linux/details/INSTALL.md#build-by-hand)). By hand, from the repository root, on x86-64 Linux:

```sh
make -C linux all gl                      # build/linux: rs-rearmed (the shell where SDL 3's headers are), its libraries
make -C linux check check-gl               # the tests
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

`check` runs the tests of the layer, the calls, the patches, the network guard and Steam. Where the image is there,
it also runs `--init-only`, and checks the zlib, the AES and the 7-Zip decoder against the game's (with the game's
folder in `RS_GAME_DIR`). `check-gl` runs the renderer's offscreen tests and Cg's.

`make -C linux` alone builds no program: name the targets.

The image is `--image FILE`, else `RC_IMAGE`, else `build/steamless/Rocksmith2014_x64_decrypted`.

| Exit status | Meaning |
|---|---|
| 0 | the run ended well |
| 1 | the image can't be loaded |
| 2 | something not written yet, or `--run` asked of a build without the shell |
| 3 | an import with no answer |
| 4 | a fault |
| the signal SIGALRM | the report of a 3 or a 4 waited five seconds |

The ctest names are `linux.imports`, `linux.first_run`, `linux.loader`, `linux.downloads`, `linux.install` and
`linux.settings` ([TESTING.md](../docs/linux/TESTING.md)).

## The census

```sh
python3 linux/import_census.py            # the imports by library and by class, from your own decrypted image
python3 linux/import_census.py --check    # fails when the table and the image name different imports
python3 linux/import_census.py --list     # every import with its class
python3 linux/test_import_census.py       # its test (ctest: linux.imports)
```

The census reads the Mach-O itself, with no Apple tool, so it runs on Linux and on a Mac. It reads the image that
`tools/steamless/decrypt.py` makes (`build/steamless/Rocksmith2014_x64_decrypted`, or `RC_IMAGE`). Without an image,
it counts the table alone.

Of the 681 imports, from 19 libraries: 241 are the system's own (glibc, libm, libgcc, GNU libstdc++), 146 the
project's libraries' (OpenGL, Cg, Steam), 16 the videos' library's, 11 the runtime's, 46 adapted (Darwin's prototype
over the system's function), 77 emulated (a Darwin-only facility written anew), 31 part of a stand-in for a macOS
service, 15 refused (the network) and 98 stubs, for what nothing the program runs calls.
