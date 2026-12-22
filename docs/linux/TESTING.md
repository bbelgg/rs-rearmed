# Testing the Linux port

What this repository can test of the Linux edition, how to run it, and how the game is run unattended and by hand.
Its status: [PLAN.md](PLAN.md#status). The Mac edition's tests: [Mac testing](../mac/TESTING.md);
Learn & Play's: [Windows testing](../windows/TESTING.md).

The usual commands, from the repository's root:

| To | Run | Where |
|---|---|---|
| build the program and run its tests | `make -C linux all check` | x86-64 Linux |
| build and test the renderer and Cg | `make -C linux gl check-gl` | x86-64 Linux |
| build and test Learn & Play's D3D9 layer (not released) | `make -C linux check-d3d9` | x86-64 Linux |
| build Learn & Play's program without the game, and test its window and its start, with its sound (not released) | `make -C linux lp-check` | x86-64 Linux, with `xvfb-run` for the pictures |
| measure Learn & Play's audio layer's delay (not released) | `python3 linux/lp_audio_test.py` | x86-64 Linux with PipeWire |
| run the installer's tests | `python3 -m unittest discover -s linux/install` | anywhere |
| run the Linux Python tests from the Mac's build | `ctest --test-dir build -R '^linux\.'` | a Mac |
| build the AppImage as a release does | `linux/install/container-build.sh` | x86-64 Linux, podman or docker |
| build an AppImage that sets Learn & Play up (not released; the seed is never in git) | `RS_LP_SEED=FILE linux/install/container-build.sh` (`LP_SYSROOT=1` adds the sysroot for a downloaded clang) | x86-64 Linux, podman or docker |
| build the arm64 AppImage, a beta with both games (not released) | `linux/install/container-build.sh aarch64` (`MAC_GAME=0` leaves the Mac game out) | arm64 Linux, or x86-64 Linux with qemu-user in binfmt_misc ([ARM64.md](ARM64.md#the-setup-on-arm64)) |
| build the Mac game's program for arm64, and run its initializers (not released) | `linux/install/mac_build_linux.py build`, then `make -C linux mac-init-check MAC_BUILD=WORK` | arm64 Linux, or x86-64 Linux with a cross compiler and qemu-user ([The recompiler](#the-recompiler)) |
| compare the game's videos on arm64 with x86-64's (not released) | `make -C linux mac-video-check`, or `python3 linux/video_test.py` | the same, with the game ([The game's videos on arm64](#the-games-videos-on-arm64)) |
| play the game unattended | `rs-rearmed` with `--frames`, `--keys` and `--picture` | x86-64 Linux ([Unattended runs](#unattended-runs)) |
| measure the guitar's delay | `python3 linux/latency_test.py` | x86-64 Linux with PipeWire ([PERFORMANCE.md](PERFORMANCE.md#reproducing)) |

## Tests in the repository

The x86-64 build is `linux/Makefile`, not the root CMake build, and it builds on x86-64 Linux alone (on arm64 Linux,
Learn & Play's part and the Mac game's program without the game): anywhere else `make -C linux` stops with a line
that says so. `EMULATED=1` (set by `container-build.sh` for another machine's architecture, an x86-64 build on an
Apple silicon Mac too) tells the tests they run under qemu-user, and they leave out what it can't do, the system-call
filter's test among them, saying so. Its own tests are targets of that `Makefile`. The Python tests run with `python3`
on any machine, and the root CMake build on a Mac registers them as CTest tests (`ctest --test-dir build -R
'^linux\.'`), where what needs x86-64 Linux skips. Build output goes to `build/linux` (`OUT=DIR` for another folder).

```sh
make -C linux check            # the Darwin layer, calls into the game, the patches, the network guard, Steam, the initializers,
                               # and the Python tests of the setup, the import table and the first run
make -C linux check-gl         # the renderer and Cg, where OpenGL's and EGL's headers are
make -C linux check-d3d9       # Learn & Play's D3D9 layer on the renderer's OpenGL backend (not released)
make -C linux lp-check         # Learn & Play's program with no game: its window, start, sound and names (not released)
make -C linux check-lp-audio   # Learn & Play's audio layer on the edition's sound (not released; also in check)
make -C linux check-lp-menu    # Adv Display Settings' rows against the overlay's (also in check and lp-check)
make -C linux check-lp-program # Learn & Play's program linked with no game: its start and names (also in check and lp-check)
python3 linux/test_loader.py   # the loader's test; the other Python tests below are run the same way
```

`check` and `check-steam` need a C and a C++ compiler; `check-gl` needs OpenGL's and EGL's headers too, and the
program gets its shell where `pkg-config` finds SDL 3. On the Bazzite PC the host had `gcc`, `make` and the C library's
headers, enough for the loader and the layer, and what needs more built in a distrobox.

None of these needs the game. With the decrypted image (`RC_IMAGE`, else `build/steamless/Rocksmith2014_x64_decrypted`;
a set-up home has it as `image/Rocksmith2014_x64_decrypted`) and the game's folder (`RS_GAME_DIR`), more of them run;
without, those parts skip or say they were not run. Nothing derived from the game is in the repository: the patch
tables hold addresses and counts, none of the game's bytes.

| Area | Tests | What they check |
|---|---|---|
| Darwin layer | `make -C linux check` (`linux/test/layer_test.c`) | each of the layer's functions called as the game calls it, with Darwin's layouts and numbers: `errno`, pthreads and Darwin's static initializers, threads, the rune table, Mach, `sysctl`, libc, the files, the network refused, CoreFoundation's strings, the display's modes, the audio devices and graph (silent, with a made-up backend, the cable's level control, a made-up interface's channels and one pulled out while its input runs, inputs of one name, and an input handed over as the output asks: its start from two buffers, a buffer made up and one faded out, a skip, the ring run full and a stop) |
| The layer's vector maths | `make -C linux check` (`linux/test/vector_test.c`), on x86-64 and on arm64 (there under qemu-user too) | simd's 4x4 identity and inverse (exact for a scale with a translation, the identity times a full one, none for a matrix that has none); vDSP's FFT (PFFFT's at the game's 1,024, 4,096 and 8,192 points and its smallest, 16, and the radix-2 one at 8, against a DFT in doubles, forward and inverse, with a stride of 2 and the output over the input); vForce's `vcosf` and `vpowf` within 4 units in the last place of double precision, each lane its own. x86-64's are SSE's and libmvec's, arm64's NEON's and the C library's, held to the same references |
| The 64-bit runtime (arm64, not released) | `make -C linux check` on arm64 (`linux/test/rt64_test.c`), under qemu-user too | the recompiler's runtime that the Mac game's translation runs on, with no game: calls each way between native code and functions of the test's own, a guest longjmp over native frames and a native one over a guest call, a new thread's FPCR, id and stack, the main thread on the big stack, a guest's `printf` and `sscanf` into glibc's (a `long double` too), and native code calling a guest variadic function. Given the image, it binds it as `rc_image.c` does on Linux: 681 imports (597 called), 3,487 initializers, slide 0, the lazy pointers holding their answers |
| The Mac game's program (arm64, not released) | `make -C linux check` on arm64: `mac-check`, and `mac-init-check MAC_BUILD=WORK` (`linux/mac/mac.mk`) | `mac-check`: the program linked with a stand-in for the game (`mac/test/nogame.py`): what it asks of the translation and of the libraries, one function for each the override modules stand in for, the names a mod looks up; given the image, `--bind-only`'s import report exactly x86-64's (`mac/test/imports.expected`). `mac-init-check`: the program `mac_build_linux.py` made in WORK, its names, and `--init-only` on the image: the same report, and every initializer run. Without the image or a build, each says what it did not run |
| The videos' library (arm64, not released) | `make -C linux check` on arm64: `mac-library-check` (`tools/ws7/recomp/library/test_library.py`, also on x86-64 by itself), and `mac-video-check` (`linux/video_test.py`) | `mac-library-check`: a made-up library translated beside a made-up image and run ([the recompiler's tests](../recompiler/README.md#tests)). `mac-video-check`: [the game's videos](#the-games-videos-on-arm64) |
| Calls into the game | `make -C linux check` (`linux/test/call_test.c`) | the calls native code makes into the game's code (`linux/src/direct.c`): integer arguments in the six registers and on the stack, SSE ones, the four results, a 16-byte aligned stack at the callee, a virtual call; on functions of the test's own |
| Patches | `make -C linux check` (`linux/test/patch_test.c`) | what `linux/src/patch.c` writes into code, on code of the test's own: an edit group's four forms (bytes changed inside a range, new instructions that fit, longer ones behind a jump with the instructions after the range moved, and behind a breakpoint), a group that cannot be written whole taken back, a mid point by a jump, by a breakpoint and at an instruction an edit moved, and once the start's writes are done the stubs read and run only and a write refused; and the mods (`rsl_load_mods`) loaded only with the network guard's system-call filter in force, none without it and a line that says so |
| Names a mod looks up | `make -C linux check` (`linux/test/mod_names.list`) | every name rearmed-mods' Linux build finds in the program at run time, among its dynamic symbols: the runtime's files, edits, mid points and call by name, the overlay's and the render API's, the program's own `rs_picture_grade` and `rs_window_screen`, and the Darwin layer's Core Audio calls; and SDL 3 one of its libraries, for `SDL_GetModState`. A name renamed or made static would break that mod with nothing else failing |
| Network guard | `make -C linux check` (`linux/test/netguard_host.c`, `tools/ws8/netguard/netguard_test.c`) | the guard linked into a program as it is into `rs-rearmed`, and the Mac's self-test built as a library and loaded as a mod is: every refusal in the log, 16 of them (the 12 both forms try, less `getipnodebyname`, which glibc has not got, and Linux's `sendmmsg`, `gethostbyname_r`, `xdg-open` and two sends to an unspecified family, `AF_UNSPEC`, judged as the kernel reads it), a send to loopback with that family and `connect` to `AF_UNSPEC`, the disconnect it is, let through, and the log's start line in block mode; then, in a child process, the system-call filter: an IP, IPv6, packet and vsock socket refused with `EACCES` (through the C library, logged, and by a raw system call), `io_uring_setup` answering `ENOSYS`, unix and netlink sockets, a socket pair and `localhost`'s lookup still working, and a program started from it refused too ([Offline checks](#offline-checks)) |
| Steam library | `make -C linux check-steam` (also in `check`) | `shims/steam`'s own three tests built for Linux, as its `Makefile` runs them on the Mac: the interfaces' vtable slots, the DLC folder's listing, and the library's behaviour in stub mode with a home and a data folder of their own; then, Linux's alone, that behaviour again with `RS_STEAM_DIR` naming a Steam folder of the test's own, whose `config/loginusers.vdf` the account's name is read from (`RS_TEST_PERSONA`) |
| Real-time threads | `make -C linux check` (`linux/test/rt_test.c`) | a thread made real-time as the game's audio threads are (`linux/src/audio_common.c`) runs 400 ms without a pause, twice the limit, twice: each time the warning makes it ordinary, five seconds later it is real-time again with the warning back before the limit, and the program goes on, where without the warning the kernel ends it with SIGKILL at 200 ms. Where no thread can be made real-time (a container, or a program started over SSH, which RTKit turns away) it says so and passes; through the user's service manager (`systemd-run --user --wait`) it gets one |
| The game's initializers | `make -C linux check`, with the image | `rs-rearmed --init-only` in a home of its own (`build/linux/check-home`) with no mods (`RS_LOAD_MODS=0`): the image mapped and bound, the game's functions replaced, every initializer run. Without the image its line says they were not run |
| zlib and AES | `make -C linux check`, with the image; `RS_GAME_DIR=` the game's folder adds its archives and songs | `linux/test/crypto_test.c`: the image loaded as the program loads it, nothing replaced, and what the program puts in the place of the game's zlib (zlib-ng) and AES (AES-NI) run against the game's own on the same inputs. The shared crypto cases (`shims/game/test/crypto_cases.h`) that reach the AES, each run on the game's functions and on the Linux build's mix and the transcripts compared: rijndael, ctr, cfb and preview, and with the game's folder every archive's table and the songs' files; every compressed block of the game's own archives and of one DLC archive in fifty, and made-up streams, inflated by both (an error the same error), with `crc32`; and the time each side took. On the Bazzite PC: 140,848 checks, 1,980 archives, 349 songs' files |
| Renderer | `make -C linux check-gl` | `shims/opengl`'s offscreen test with every call checked for an OpenGL error (`RS_GL_CHECK=1`), and `shims/cg`'s render test on its `arb` and `glsl` backends, built for Linux over `libRSSystemGL.so`. They draw: a GPU or Mesa's software renderer, and no display. The offscreen test's render API cases run here on OpenGL (`linux/gl/render_gl.c`): a texture replaced, hidden and given back, on another unit, from a mipmapped texture, and a compressed one, with the game's binding, active unit and pixel-store state (an unpack buffer bound) found as they were. Off the Mac, a draw that samples the texture it draws into (the tuner's pattern, in a core profile and the legacy one) has its texture barrier, counted, and draws that leave that texture bound to a unit they don't sample (a GLSL program's, an ARB fragment program's, fixed function's) have none |
| Learn & Play's window (not released) | `make -C linux lp-check` (`linux/lp/test/lp_window_test.c`) | `lp_window.c` with no game: the keys, the window's modes, the pictures under `xvfb-run`, the context handed between threads; and with an X server of its own (`Xvfb`), which the test ends while the window is drawn: the game is asked to quit, once, and Xlib doesn't end the program |
| Learn & Play's D3D9 layer (not released) | `make -C linux check-d3d9` | the layer's host test (`win-x86/test/d3d9_test.c`), as `lp.d3d9` runs it on the Mac ([Windows testing](../windows/TESTING.md#tests-in-the-repository)), built with the pieces of the Win32 layer and the runtime it links, on the renderer's OpenGL backend with every call checked for an OpenGL error, and again with anti-aliasing on (`RS_METAL_MSAA=4`): the same exact pixels, and an edge that is smooth only then. It draws as `check-gl` does, on a GPU or Mesa's software renderer (`LIBGL_ALWAYS_SOFTWARE=1`), with no display |
| Learn & Play's audio layer (not released) | `make -C linux check-lp-audio` (also in `check`) | the layer's test (`win-x86/shims/audio/tests/test_audio.c`) on its Linux host (`linux/lp/lp_audio.c`): with no sound system (the output on the layer's clock, a 44.1 kHz render refused), then twice on a made-up one (`linux/lp/test/made_up_backend.c`: the cable, a four-channel interface, a microphone and a virtual input), its inputs as they come and handed over on the output's thread: the shared test's endpoints, render, capture, waveIn and `si_io`, then the list's order and game names, the tone through each input, the settings' gain once, the cable's control and another input's level with calibration's mark, 1024-frame input pieces with none dropped, the output's frames a call, starts and stops, 3 x 256 and 1024 frames asked at once with no underrun (and many with `RS_AUDIO_ONE_CALLBACK=0`), the graph running for an input alone, and the cable pulled out and put back while its stream runs. `test_audio --system` runs the shared test on the desktop's sound system (it plays a tone; `--system --list` lists the devices alone) |
| Adv Display Settings' rows | `make -C linux check-lp-menu` (also in `check` and `lp-check`) | the native half's list of RS Re-ARMed's rows on Linux (`menu_options_common.c`, as the built-in fix is compiled for Learn & Play's program; `linux/lp/test/lp_menu_list.c`), Learn & Play's (not released) and the Mac game's, each the same rows in the same order as the overlay's (`cache_overlay.py`: `LP_LINUX_MENU_OPTIONS`, `LINUX_MENU_OPTIONS`) |
| Import table | `python3 linux/test_import_census.py` (ctest `linux.imports`) | the census on a made-up Mach-O, the table's form, and with the image that `linux/darwin-imports.tsv` names exactly its imports (`python3 linux/import_census.py --check` does that last part by itself); and that what [DESIGN.md](DESIGN.md)'s Overview (its drawing of the process included) and Per-game tables, and `linux/README.md`, say of the imports, the patch sites, the edits and the overrides is the tables' own: the imports by class and library, the hook points, mid points, breakpoints and edits of `patch-sites.tsv` and `patch-edits.tsv`, the overrides the Makefile takes from `tools/targets/names`, and the built-in fixes' mid points (not the image's 3,487 initializers, nor the 49 imports of RAD's Bink library) |
| First run | `python3 linux/test_first_run.py` (ctest `linux.first_run`) | the game's code run untranslated in the Python process: a made-up image's initializer and its counted import, an unanswered import named, and with the image its 3,487 initializers; on arm64 only its tables |
| Loader | `python3 linux/test_loader.py` (ctest `linux.loader`) | on any machine: the C table made from the import table, the mid points' and the edits' tables as the build takes them, `latency_test.py`'s reading of a recording, and that the layer answers only what the table gives it. On x86-64 Linux with `make` and a C compiler: the build into a folder of its own with no warning, `check`'s layer, call and patch tests and the Steam library's, a made-up image (an initializer's import counted, `--bind-only`, an unanswered import named, a file that is no image refused), with the image its initializers and their counts, and with `RS_GAME_DIR` the game's start (`--boot`). Where `pkg-config` finds SDL 3, EGL and OpenGL: `check-gl`, and with `RS_GAME_DIR` the game run with no display: its first screens, a fixed frame rate with the window's switches, a mod from the mods folder (its hook, its edit group, its drawing read back through the overlay API, a mid point's hook asked for after its constructor refused, the game's code read and run only and a constant among it written as the game runs), every edit and mid point of the tables put in, and Enter on the title screen leading to the profiles past the sign-in, with the intro skip |
| Setup | `python3 linux/install/test_rs_install.py` (ctest `linux.install`) | [Installer tests](#installer-tests) |
| Installer's settings | `python3 linux/install/test_rs_settings.py` (ctest `linux.settings`) | [Installer tests](#installer-tests) |
| Learn & Play's build driver (not released) | `python3 linux/install/test_lp_build_linux.py` (ctest `linux.lp_build`) | [Installer tests](#installer-tests) |
| The Mac game's arm64 build driver (not released) | `python3 linux/install/test_mac_build_linux.py` (ctest `linux.mac_build`) | [Installer tests](#installer-tests) |
| Title logo | `python3 tools/loadscreen/test_logo.py` (ctest `loadscreen.logo`) | the tag put on a made-up texture with the standard library alone, as the Linux setup does it, and `tag.png` against what `rearmed.py` draws where Pillow, numpy and the Mac's font are |
| The cable's delay measure | `python3 tools/latency/test_loop_test.py` | `tools/latency/loop_test.py`'s reading of made-up recordings ([Measured runs](#measured-runs)) |

The network guard's test is in `make -C linux check` alone; `test_loader.py` builds and runs the other test programs.
`make -C linux check` runs the setup's tests, the import table's and the first run's too, with the build system's
Python: in the AppImage's build, Ubuntu 22.04's 3.10, the oldest a player's system has to start the setup with. It
leaves out `test_loader.py`, which builds and runs `check`'s programs itself.
Of the shared tests in the Mac's CTest run, `play-native.cache_overlay` has the Linux menu's list of options (no
renderer's choice, and of Metal's rows only those the Linux build has), and `play-native.gamefiles` the account Steam
last signed in, where Steam for Linux keeps no ticket.

Learn & Play's other tests that need no game build and pass on x86-64 Linux too (not released), with `CC=gcc` or
`CC=clang` (and `CXX=` for the Steam face): the Win32 layer's kernel32 and input tests, the Steam face's and the
online layer's ([Windows testing](../windows/TESTING.md#tests-in-the-repository) says what each checks), and the
recompiler's ([below](#the-recompiler)):

```sh
make -C win-x86/shims/tests test OUT=DIR CC=gcc     # kernel32's waits and files, the input (test_close under ASan)
make -C win-x86/shims/steam test OUT=DIR CC=gcc CXX=g++
make -C win-x86/online test OUT=DIR CC=gcc
```

Learn & Play's installer tests (`python3 -m unittest discover -s win-x86/install -p 'test_*.py'`) pass on Linux, where
`lp_install.py` reads the redistributables' cabinets with `win-x86/install/cab.py` (GNU tar can't; the Mac's `bsdtar`
can). `python3 linux/lp_audio_test.py` (`--backend`, `--cable`, `--keep`) measures the audio layer's own delay between
two made-up PipeWire devices, the input played straight to the output (`test_audio --system loop`), nothing aloud. On
the Bazzite PC (2026-12-18): 8.0 ms with PipeWire (5.3 ms with `--cable`), 21.3 ms with PulseAudio.

### The recompiler

Not applicable on x86-64 to the Mac game: nothing of it is translated, its own code runs. The recompiler's tests are in
[its README](../recompiler/README.md#tests). On arm64 Linux the Mac game is translated as the Mac does it (not
released, [ARM64.md](ARM64.md#where-the-mac-game-stands)). The arm64 AppImage's build runs the checks that need no game,
and so does the Tests workflow's job `Linux (arm64)` ([On GitHub](#on-github)); those with the game are run by hand. On
an arm64 PC, or on an x86-64 one with a cross compiler (clang
`--target=aarch64-linux-gnu` with an Ubuntu 22.04 arm64 sysroot, the sysroot's SDL 3) and qemu-user in binfmt_misc
(`QEMU_LD_PREFIX=` the sysroot), with `EMULATED=1` there:

```sh
make -C linux all gl mac check IMAGE=IMG   # the runtime (rt64_test), the program with no game (mac-check), and more
"$PY" -I linux/install/mac_build_linux.py build --image IMG --bink LIB --host build/linux/mac-game --work WORK --py "$PY"
make -C linux mac-init-check MAC_BUILD=WORK IMAGE=IMG   # the game's program: its imports and initializers
```

LIB is the game's `libBink2Macx64.dylib` (a home's `image/` has it, beside IMG); without `--bink` the program has no
videos. IMG and WORK are absolute paths: `make -C linux` reads a relative one from `linux/`, the driver from where it runs.
`$CC` is the compiler for arm64 (`-fsigned-char` is added), `$NM` an `nm` for its objects, and `$PY` a Python with
capstone; the thunks' prototypes need a clang. WORK holds the generated C and all made from it, the player's own game:
keep it out of the tree. The build took 636 s at `-j8` on the x86-64 PC
([ARM64.md](ARM64.md#where-the-mac-game-stands)); `--from thunks` and `--from link` redo only the end. Under qemu-user
the system-call filter can't be set, so no mod is loaded. A sysroot unpacked from a container image may have an empty
`/etc/hosts`, which qemu-user reads in the system's place: give it `127.0.0.1 localhost`, or the network guard's test
fails its two lookups of loopback. Its links may be absolute (`libm.so` to `/lib/...`), which the linker can't follow
from outside it: it then takes the static `libm.a`, a library linked with `-lm` carries its own copy, and the program,
which exports its names (`-rdynamic`), gives its copy to every library in the process in the system's place. Make them
relative (`libm.so` to `libm.so.6`, beside it). `mac-check` and `mac-init-check` fail a program that does not load
`libm.so.6` or has libm's functions of its own, and `mac-check` the project's libraries with them.

Built on an x86-64 PC, the checks run on an arm64 one when copied there: `WORK/out` (the program with its libraries
beside it, SDL 3's too) and the image; the test programs `make check` built in `OUT` (`layer_test`, `vector_test`,
`rt64_test`, `netguard_test` with `test/netguard_test.so`) and mac-check's program (`OUT/mac/check`, with SDL 3's
library from `WORK/out`). Each runs as the Makefile runs it, the programs in a home of their own
(`RS_NATIVE_HOME=DIR RS_LOAD_MODS=0`), and the report's lines are compared with `linux/mac/test/imports.expected`. So
they ran on an Apple M1 with Fedora Asahi Remix, with the filter set ([ARM64.md](ARM64.md#where-the-mac-game-stands)).

#### The game's videos on arm64

`rs-rearmed --video FILE` decodes one of the game's Bink videos and prints a hash of each frame and of its sound. On
x86-64 that is RAD's own code, on arm64 its translation. `linux/video_test.py` runs both and compares every line:

```sh
python3 linux/video_test.py --image IMG --game GAME --native build/linux/rs-rearmed --translated WORK/out/rs-rearmed
```

- GAME is the player's game folder or its copy: `video.psarc` and `etudes.psarc` have 394 videos. Each is extracted to a
  temporary folder and deleted after. Without the game, the image, the library or a program, it says which is missing
  and skips.
- It decodes all of them, each read whole first. `--every N` takes each Nth, `--match TEXT` those with TEXT in their
  names, `--jobs N` runs N at a time.
- `--stream` plays them as the game plays most: a thread of the library's reads ahead, and the frames come at the
  video's pace. RAD's own code then loses a frame's data now and then on a loaded PC, so a video that differs is run
  once more on both sides, and the output says so.
- An arm64 PC can't run RAD's code. Run it once on the x86-64 PC with `--lines DIR` and no `--translated`. Copy DIR,
  and give `--lines DIR` in the place of `--native` there. DIR has numbers only.
- `make -C linux mac-video-check MAC_BUILD=WORK IMAGE=IMG RS_GAME_DIR=GAME NATIVE=PROGRAM` runs it on every 80th
  (`VIDEO_EVERY`, `VIDEO_MATCH`; `VIDEO_LINES=DIR` in the place of `NATIVE`).

**A lesson's video in the game itself, under qemu-user** (2026-12-21). It checks the game's own reader and its upload of
the frames. The two programs' texture logs are compared, not pictures:

- `RS_GL_TEX_LOG=FILE` writes a line with a hash for each new texture. The video's are 1024x576 and 512x288, format
  0x1903.
- `GALLIUM_NOOP=1` (Mesa's) leaves out the drawing, so the game runs at 30 frames a second or more under qemu-user. The
  uploads are still made; the pictures are black. Drawn with llvmpipe it took 2 to 6 seconds a frame.
- On an 8-thread Haswell PC, Ubuntu 24.04's qemu 8.2 stood still for minutes in llvmpipe. qemu 11.1 with
  `-cpu cortex-a76` was used instead.
- No mods, a profile in the saves, `--size 800x600`. x86-64's keys: `--keys
  1300:return,1800:return,2200:down,2260:down,2320:down,2380:down,2500:return,2900:down,3100:return,3500:return` (the
  title, the profile, LESSONS, Attaching Your Strap, its page, the video from about 3700).
- arm64's, as its loading takes longer: `--keys
  1500:return,2100:return,2700:down,2760:down,2820:down,2880:down,3000:return,3500:down,3700:return,4100:return`.
- The hashes of the two sizes, in order, are the same in both logs, as far as the shorter run went.

What it gave: [ARM64.md](ARM64.md#video-bink).

#### The game itself

The game runs there as an [unattended run](#unattended-runs) does, with a copy of the game folder and saves in the home,
and `--picture` given a whole path (a relative one is not saved). On the M1 (2026-12-20, a profile in the saves, no
mods) the keys of [the tuner's route](#unattended-runs),
`--keys 1300:return,1800:return,2700:return,3300:return,3900:return`, reach the main menu by frame 2100, LEARN A SONG's
list (Walk This Way first), its page and the tuner by 4200, as on x86-64 with the same saves. With those saves the tuner
says the cable is unplugged, with the made-up cable below and a tone played into it too, there and on x86-64, so
`4500:delete,4800:delete` don't pass it: the profile's input is DIRECT CONNECT, with no input (Path/Input's "CURRENT
INPUT: None"). [Into a song](#into-a-song-on-the-m1) sets it to the cable. With rearmed-mods in the home's `mods/`
(`RS_LOAD_MODS=1`, `RS_MODS_LOG=1` for its lines) and the saves' `RSMods.ini`, whose Autoload Last Used Profile presses
Enter through the profiles itself,
`--keys 1300:return,2398:5,2700:return,3300:return,3900:return` reach LEARN A SONG's list by 1400, Control Game Volume's
text at 2400 (the 5 key), and the song's page and the tuner, there and on x86-64. `LIBGL_ALWAYS_SOFTWARE=1` draws with
Mesa's llvmpipe there, to tell the GPU's doing from the game's. For sound without touching the desktop's, a PipeWire of
the run's own: `pipewire` and `wireplumber` under `dbus-run-session`, with `XDG_RUNTIME_DIR`, `XDG_CONFIG_HOME`,
`XDG_STATE_HOME` and `XDG_DATA_HOME` in a folder of their own and WirePlumber's `monitor.alsa`, `monitor.alsa-midi`,
`monitor.bluez`, `monitor.bluez-midi`, `monitor.v4l2` and `monitor.libcamera` disabled, a null sink and the made-up
cable of [Unattended runs](#unattended-runs) in it, and the game started with that `XDG_RUNTIME_DIR`,
`RS_AUDIO_BACKEND=pipewire`, `RS_AUDIO_OUTPUT_NODE` and `RS_AUDIO_ONLY_INPUT`.

#### Into a song on the M1

2026-12-20, on the M1 and on x86-64 with the same saves and keys, no mods, offscreen, 1280x720 (`RS_FULLSCREEN=0`),
`RS_AUDIO_LOG=1`, the private PipeWire above with its null sink as the output and the made-up cable as the one input.
The tones go into the cable's sink through `pw-cat --playback --raw --format s16 --rate 48000 --channels 1 --target
FEED -`, written by a script that reads the run's latest picture (`--picture-every 25`) and chooses what to play. The
keys, from saves whose profile has never been given an input:

`--keys 1300:return,1800:return,2300:ctrl,2600:down,2700:left,2800:left,2900:left,3100:escape,3400:return,4000:return,4600:return,5400:return`

| Frame, about | Screen | Keys, and what is played |
|---|---|---|
| 1300, 1800 | the title, then the profile | `return`, `return` |
| 2000 | the main menu | `ctrl` at 2300: Path/Input |
| 2400 | Path/Input: INPUT, DIRECT CONNECT | `down` to the Input row, `left` three times: DISCONNECTED, MICROPHONE, REAL TONE CABLE ("CURRENT INPUT: Real Tone Cable"); `escape` at 3100 |
| 3300 | the main menu | `return`: LEARN A SONG |
| 3500 | its list, Walk This Way first | `return`: the song's page by 4100 |
| 4100 | the song's page, Play Song | `return` at 4600: the tuner by 4700, E STANDARD, low E's peg lit |
| 4800 | the tuner | an 82.41 Hz sine at 0.1 of full scale for 400 frames: "Volume Too High. Please Calibrate.", Calibrate Now lit by 5300 |
| 5400 | that notice | `return`: calibration |
| 5500 | MUTE THE STRINGS! | silence |
| 5600 | MAKE SOME NOISE!, then KEEP GOING! | plucks: the six open strings in turn, one each 0.5 s, the fundamental and its octave, 0.7 of full scale, decaying in 0.6 s (the game ramps the input's level up, then settles it) |
| 6200 | MUTE THE STRINGS (no "!") | silence |
| 6400 | MAKE SOME NOISE! | plucks |
| 6900 | MUTE THE STRINGS | silence; the tuner is back by 7300 on x86-64, 8000 on the M1 |
| 7500 | the tuner | for the string whose peg is lit (E red, A yellow, D blue, G orange, B green, e purple), a tone at its pitch (harmonics 1 to 8 at 1/n, about 0.3 of full scale, struck again every 2 s), stepped a cent either side each 2 s while the same peg stays lit. Each string is taken in 100 to 400 frames, the six twice: about 3,300 frames on x86-64, 4,400 on the M1 |
| then | "Your guitar is in tune", then the song | its note highway, the notes from 600 to 800 frames later |

The saves then keep the cable and the calibration, and the next runs take
`--keys 1300:return,1800:return,2400:return,3000:return,3600:return` to the tuner by 3700 (the song by about 7100 on
x86-64, 8400 on the M1, from 3900 tuned as above). The whole route was run through calibration to the tuner on both; the
songs were reached by these shorter runs, from the saves it left. A pure sine reads 16 cents sharp at 82.41 Hz and is
never taken; a tone with harmonics is. Calibration's heading was told apart by the count of bright pixels in rows 222 to
262 right of x=640 (MUTE THE STRINGS! from x=686), the lit peg by the commonest saturated hue around the headstock: a
script's detail, which moves with the picture's size. With this feed the tuner and calibration took longer on the M1
(calibration 700 frames more, the tuning 1,100, the song 1,300 frames later from the calibrated saves): a pipe holds 16
pages, 256 KB on the M1's 16 KB pages against 64 KB on 4 KB pages, so each tone change reached the game about 2.5 s
later. To make the feed equal, give the pipe into `pw-cat` the same size on both, 65,536 bytes
(`fcntl(fd, F_SETPIPE_SZ, 65536)`; a smaller size is rounded up to a page). RTKit refuses a run started over SSH its
real-time thread (`[audio] org.freedesktop.RealtimeKit1 ... AccessDenied`, `Wwise thread: not made real-time`). What
the runs gave: [ARM64.md](ARM64.md#where-the-mac-game-stands).

Learn & Play on Linux (not released) is translated, and the recompiler's tests that need no game pass on x86-64 Linux
with gcc or clang (`CC`) and a Python with Capstone and Unicorn (`$PY`), as on the Mac
([Windows testing](../windows/TESTING.md#the-recompiler)). The Mac game's tables, which the recompiler reads with no
`objdump` off the Mac, have their own test, with any Python (`RC_IMAGE` for its part on the image):

```sh
python3 tools/ws7/vtables/test_macho.py
make -C tools/ws7/recomp/test/hooks test OUT=DIR CC=gcc   # hook points and mods, both runtimes; the mods are .so files
cd tools/ws7/recomp
CC=gcc UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.handcases --out DIR
CC=gcc UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.innercases --out DIR
CC=gcc UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.spillcases --out DIR
CC=gcc UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.difftest IMAGE.dll --out DIR --cases 6 --jobs 4
```

The hook tests leave out `test_fftsetup` (Accelerate's). With gcc the hook tests and the runners compile the
runtime's `rc_hook.c` and `rc_mid.c` at `-O0`, as `linux/Makefile` does: optimizing, gcc takes the value of their weak
one-element tables, which a test's own table replaces. The differential test ran on Wine's 32-bit DLLs (Proton's
`i386-windows`): `kernelbase.dll` (`--sample 1500`) and `msvcrt.dll` show no mismatch; `ucrtbase.dll` shows 9 in 7
functions, with either compiler and on the Mac too. Each is Unicorn, not the translation, and not yet counted as
`reference_limit`: seven a 64-bit `fisttp` of a value out of range (the hardware stores 0x8000000000000000, Unicorn
0x7fffffffffffffff), one a `divsd` of two NaNs of opposite signs (SSE gives the first, Unicorn the positive one), and
one a piece entered between functions with a frame it doesn't own, whose `ret` the translation refuses.

What the x86-64 build takes from the recompiler is its reading of the game. `linux/check_patch_sites.py` reads the
function of each hook point, mid point and longer edit with the recompiler's disassembler and discovery (the target's
edits and mid points in, so that an edit's branches and a mid point's continuations count), and checks
`linux/patch-sites.tsv` and `linux/patch-edits.tsv`, from which the build makes its tables (`linux/gen_mids.py`,
`linux/gen_edits.py`): where a 5-byte jump can be written, and where a breakpoint has to be. It needs the decrypted
image and a Python with capstone (`$PY` below): the build's venv (`build/venv/bin/python`, made as in
[step 2 of the Mac's manual build](../mac/INSTALL.md#2-python-environment)), or any with `capstone>=5,<6`.

```sh
"$PY" linux/check_patch_sites.py            # the tables against the image
"$PY" linux/check_patch_sites.py --write    # written again from the image; read the difference
```

**When `tools/targets/mac-x64` changes**, its hook points, mid points or edits new or moved:
the tables checked and written again, then `make -C linux check`, and `test_loader.py` with `RS_GAME_DIR`, which puts
every edit and every mid point of the tables into the game. A site the tool marks `no` gets a breakpoint, which works
and costs a signal each time it is reached. 1.21.0's merge made the tables again (186 sites, five by a breakpoint, 153
longer edits), and 1.22.0's brought 13 new hook and mid points ([LOG.md](LOG.md)). When Steam updates the
Mac game, `python3 linux/import_census.py --check` says whether its imports changed.

### On GitHub

The **Tests** workflow (`.github/workflows/tests.yml`) runs on every push to a branch and every pull request. Its
job `Linux`, on GitHub's Ubuntu 24.04, where the commit has `linux/Makefile`:

- runs `linux/install/container-build.sh` with Docker, which builds the image of `linux/install/Containerfile` and,
  in a container of Ubuntu 22.04, runs `make all gl check appimage` ([Release checks](#release-checks)): the program,
  the renderer's and Cg's libraries, `check`'s C tests and its Python tests on that system's Python 3.10, and the
  AppImage;
- runs the `linux` suite of `tools/release/check.py` on the runner's own system, its Python and C compiler with no
  SDL 3 and, for the installer's window (`test_rs_gui.py`), its GTK 3 under `xvfb-run`: `test_loader.py` builds the program into a folder of its own with no warning and runs `check`'s programs,
  built there with `_FORTIFY_SOURCE=3`, which Ubuntu 24.04's gcc sets unasked (glibc's checks of buffer sizes, which
  the container's gcc makes at a lower level);
- checks that the AppImage's program and libraries ask for no newer C library than Ubuntu 22.04's, glibc 2.35;
- keeps the AppImage for a week as the artifact `linux-appimage`, for trying the change.

The job `Linux (arm64)` does the same for the arm64 AppImage (`container-build.sh aarch64`, the artifact
`linux-appimage-aarch64`) on GitHub's arm64 Ubuntu 24.04, without the `linux` suite. arm64's `make check` has
Learn & Play's checks and, of the Mac game's, those that need no game ([The recompiler](#the-recompiler)).

That is Linux's build of [Release checks](#release-checks) for the commit, which `check.py` on a Mac names as owed.
Where the commit has no Linux edition, the job says so and passes. Its job `Mac` runs `check.py --all` on GitHub's
Mac, this edition's `linux` suite among them, where what needs x86-64 Linux skips
([Mac testing](../mac/TESTING.md#on-github)).

What it leaves out: the game. No image and no game folder are there, so `check` says the game's initializers and the
zlib and AES against the game's were not run, and `test_loader.py`'s cases with the image or the game skip. Nor are
`check_patch_sites.py` (no suite runs it), `check-gl`, which draws, the AppImage's start, or Linux's run of a release,
an [unattended run](#unattended-runs) on a Linux PC. On arm64 the same goes for a build of the game and the checks of
it.

Which checks a pull request has to pass before it can be merged is a setting of the repository, which its owner
turns on: a ruleset (or branch protection) on `main` that requires the status checks `Mac` and `Linux`
([Mac testing](../mac/TESTING.md#on-github) has more on them).

## Installer tests

The setup and the start (`linux/install/rs_install.py`) and the settings page's lists and files
(`linux/install/rs_settings.py`) have unit tests, on made-up Steam folders and a made-up game. Nothing in them asks the
real Steam for anything, and they run on any machine. From `linux/install`:

```sh
cd linux/install && python3 -m unittest test_rs_install test_rs_settings test_lp_build_linux test_rs_lp test_mac_build_linux \
    test_rs_mac
GDK_BACKEND=x11 xvfb-run -a python3 test_rs_gui.py   # the installer's window: needs GTK 3 for Python
```

- **`test_rs_install.py`** (ctest `linux.install`): where Steam's downloads are, the Mac's install tools with Linux's
  answers (no step worded for the Mac app), the DLC list from Steam's caches and the ticket's precedence, a setup from a
  folder and from Steam's download with the DLC depots' archives, the offline keys in `Rocksmith.ini`, the saves seeded
  without the stored sign-in, one game at a time, the progress window's lines, and the newest release asked for (a
  test's answer through `RS_UPDATE_URL`, GitHub's stood in for, a page that isn't the project's, an answer too large or
  not 200, versions compared number by number). It takes `DISPLAY`, `WAYLAND_DISPLAY`, `XDG_DATA_HOME` and every `RS_`
  and `LP_` variable out of its environment, so started without a terminal (by `systemd-run`, from an editor) it opens
  no zenity dialog and no installer window; the tests that want a window have a stand-in for zenity.
- **`test_rs_lp.py`** (ctest `linux.lp-setup`): Learn & Play's setup and start (not released) on a made-up Windows
  game and made-up Microsoft packages, with the seed's unpacking and the build driver stood in for (`lp_driver.py`):
  the install in `learn-play/`, the menu entry, the console command when nothing may be downloaded, another build of
  the game, no seed, no room, a failed build, a refresh, the start's environment and saves, a relink, and the build's
  Python from pinned wheels. `win-x86/install/test_cab.py` (ctest `win-x86.cab`) checks the cabinet reader on LZX
  streams of its own making.
- **`test_rs_settings.py`** (ctest `linux.settings`): the page's built-in mods and options against the Mac installer's
  lists in `tools/installer/RSReARMedInstaller.swift` (keys, titles, order, defaults; skipped where that source is not
  there, as in a packaged build), the values an option takes, and `settings.env` and `options.env` read and written as
  the launchers have them.
- **`test_lp_build_linux.py`** (ctest `linux.lp_build`; not released): Learn & Play's build driver with no game and
  no compile: the copy of the build's tools, the compiler's choice (`$LP_CC`, clang, gcc, the recorded one, the pinned
  clang with the sysroot, no download without one), the pinned clang's download (from a small archive the test makes:
  a partial one finished, another file refused), the link's command, a part gcc fails on compiled again at -O1, the
  jobs by the free memory, the cleaning that keeps what a relink takes, the relink as the link alone with its exits 3
  and 4, and a stopped build stopping what it started. On x86-64 Linux the system's compiler is tried on the probe.
- **`test_mac_build_linux.py`** (ctest `linux.mac_build`; not released): the Mac game's arm64 build driver, with
  stand-ins for its tools: the skip list in the override modules' order, the dropped functions still called read by
  their ELF names until none is (and a list that never settles stopping the build), `-fsigned-char` and the AST's
  target given to the compiler, a compiler for another machine refused, a failed step named with its log, `--from
  link`, an x86-64 `mac-host.o` and a build folder with a space refused, the build's options in the relink's key, no
  compiler said with what to install, and the command line. And the videos' library: its stages and keys, a home
  without videos that gets them with the game's archive kept, a missing or refused library, and the relink with it.
- **`test_rs_mac.py`** (not released): the Mac game's setup and start on arm64, on a made-up game with the build
  driver stood in for (`mac_driver.py`): the program and its libraries installed beside the image, what the setup
  says, no compiler or a build folder with a space said before Steam is asked, no room, a failed or stopped build, a
  build folder given once and kept, the relink after an update and its log, only the libraries copied when they
  alone changed, a relink that fails or calls for a build, an AppImage without the program's part, and which game
  the commands and the start take.

By hand, the commands a player's setup runs, with a test home and stand-ins that keep the real Steam and the player's
folder out of it:

| Stand-in | What it does |
|---|---|
| `--home DIR` (or `RS_NATIVE_HOME`) | RS Re-ARMed's folder: everything the setup makes and a start writes goes there |
| `--steam DIR` (or `RS_STEAM_DIR`) | Steam's folder, and so which Steam (the system's, the Flatpak's or the snap's, by its place): it is started by its own program |
| `RS_STEAM_EXE=PROGRAM` | how Steam is started and handed a command (`+download_depot ...` on its command line, not through Steam's pipe), for every Steam; a script can stand in for it |
| `LP_STEAM_PROCESS=NAME` | the process that counts as Steam running |
| `RS_GAME_PROCESS=NAME` | the process that counts as the game running: a setup refuses while one runs, in any home |
| `RS_DLC_FETCH=0` | the account's DLC not asked of Steam |
| `setup --game DIR`, `--no-download`, `--no-dlc` | a game folder from elsewhere; nothing asked of Steam; the game without its DLC |
| `RS_NATIVE_SEED=0` | a start copies nothing of Steam's saves into `steam/`, for a prepared one |

Run on the Bazzite PC: a full setup into a test folder, with the game found in Steam's download, 187 DLC fetched through
the running Steam in about eight minutes, the copy cloned and the image decrypted, then the game started from that
folder to its profile screen ([LOG.md](LOG.md), 2026-11-28). Which Steam the setup took, and why, is in
`installer.log`'s first lines and in `status`, with what each of the three is: its folder, a library, when it was last
used, whether it runs (its pipe is read) and its program. Not tried: Steam installed as a Flatpak, or as Debian's own
package (Ubuntu's own set the game up on a Linux Mint 21.3 PC); and a copy of the game on another drive than the home
folder.

### The installer app

The Linux installer is a window of its own (`linux/install/rs_gui.py`, GTK 3 through PyGObject), after the Mac
installer's; the Mac app's screens, launch options and stand-ins
([Windows testing](../windows/TESTING.md#the-installer-app)) are not this window's. It has no automated test, but it
draws itself for a test with no person at hand:

```sh
python3 linux/install/rs_install.py installer --home DIR                                    # the window
python3 linux/install/rs_install.py installer --home DIR --screenshot window.png            # drawn, saved as a PNG, closed
python3 linux/install/rs_install.py installer --home DIR --page settings --screenshot s.png # Settings and switches
python3 linux/install/rs_install.py installer --home DIR --run install --screenshot end.png # Install at once, the picture at its end
```

`--page advanced` is the settings page with Advanced open, `--page info` with the first option's information bubble
open, and `--run refresh` is Refresh Game Files. The **Game** row is there with `LP_HOST_DIR` naming a folder with a
`lp-host.o` in it and `LP_SEED` any file: the window only looks whether they exist. The window asks GitHub for the newest release when it opens; a
picture (`--screenshot`) asks only `RS_UPDATE_URL`'s answer, a test's (`RS_UPDATE_URL=file:///…/latest.json`, a
release's JSON as GitHub's API gives it, with a newer `tag_name` and its `html_url`, shows the title row's
**Version … is available**). The window needs
a display and GTK 3 for Python; without them `installer` says so, and that `setup`, `refresh` and `run` do the same
from a terminal. Its work is `rs_install.py`'s own commands, run as a child with `--progress-lines`. Run on the Bazzite PC
under a display of its own: an install into a test folder to "RS Re-ARMed is installed", and the settings page with the
Mac's switches ([LOG.md](LOG.md), 2026-11-28). The box that suggests Steady latency for USB audio was
checked by a script of the window's own calls in the rs-dev container under `xvfb-run` (2026-12-08), with stand-ins
for the USB audio devices plugged in, for WirePlumber's version (the container has no `wireplumber`; a script there
that asks for it finds none) and for the rule: the box when the window opens and at an install's end before the
install's own, Turn On, No Thanks, no box once answered, and the settings page keeping No Thanks.

## Game runs

The game is tested in a home of its own, never the player's: `--home DIR` for `rs_install.py`, `RS_NATIVE_HOME` for
the program started directly. A copy of a set-up home keeps its game files as clones on btrfs and XFS:
`cp -a --reflink=auto ~/.local/share/rs-rearmed DIR`, as `latency_test.py` makes its copy. Keep a copy of the test
home's `steam/`: a run that goes astray can change or delete the profile. Before reporting a game bug, check whether
the Mac game does the same (the Mac edition, or the original under Rosetta): the same session on both is the check for
what no prototype shows, such as glibc's locale or `printf` corners.

```sh
# as a player's start does it: settings.env and options.env, the copy's steam.env, the offline keys in Rocksmith.ini,
# the saves seeded, the menu overlay, the title logo's link, the output in logs/last-run.log; the arguments after --
# go to rs-rearmed
RS_REARMED_BIN=$PWD/build/linux/rs-rearmed python3 linux/install/rs_install.py --home DIR run -- --frames 1500

# the program alone, on a set-up home's game and image: none of the above
RS_NATIVE_HOME=DIR build/linux/rs-rearmed --image DIR/image/Rocksmith2014_x64_decrypted --run DIR/game
```

- **`RS_REARMED_BIN`** names the program `rs_install.py` starts, whichever `rs_install.py` it is: the tree's, or the
  AppImage's (`./RS_Re-ARMed-<version>-x86_64.AppImage run -- ARGS`). Without it, the tree's takes
  `build/linux/rs-rearmed` and a packaged one its own, so the switch is for a build in another folder (`OUT=DIR`,
  `build/linux-release`) or for the AppImage's setup starting a build of the tree. The program finds its libraries
  beside it: `make -C linux all gl` builds what a run needs. The videos' library is the game's own, beside the image
  (the setup's, or a start's, copy; for the program alone, copy `libBink2Macx64.dylib` from the Mac game's
  `Rocksmith2014.app/Contents/MacOS/` into the image's folder).
- **One game at a time**: `run` holds `logs/running.lock` of its home (Learn & Play's: of `learn-play/`) from its first
  step until the game ends, and a second start in that home is refused ("… is already running, or still starting.").

### Unattended runs

The program plays its own script: no keyfifo and no input device. What a run has:

- **No display**: `SDL_VIDEODRIVER=offscreen`, SDL's driver without a screen; the OpenGL context still comes through
  EGL. Nothing is shown, so pictures are the way to see the run. With no display the loop keeps 60 frames a second, so a
  frame number is a sixtieth of a second; `RS_FPS=N` sets another rate. At full screen (`RS_FULLSCREEN=1`, which a
  home's `options.env` may have) the window takes the driver's display, 1024x768, but its OpenGL surface keeps the
  window's first size, 1280x720: the pictures are 1024x768, their top 48 rows lie outside the surface (black, or
  whatever the memory held), and the top 48 rows of the game's own picture are lost. A real display's surface follows
  its window. For pictures to look at, a window: `RS_FULLSCREEN=0`.
- **`--frames N`**: the run ends after N frames, with `[rs-rearmed] N frames` on stderr and exit status 0. A scripted
  run (`--frames` or `--size`) is a window of `--size WxH` (1280x720 without it), unless `RS_FULLSCREEN` forces a mode;
  through `rs_install.py run` the home's `options.env` can set that. A size below the window's least, 800x600, is
  made that, with a line in the log: offscreen, a smaller window would be enlarged with its surface left as it was,
  and the game drawn into the pictures' bottom left corner.
- **`--keys FRAME:KEY,...`**: each key goes down at its frame and up four frames later. The names: `return` (or
  `enter`), `escape`, `up`, `down`, `left`, `right`, `space`, `tab`, `backspace`, `delete`, `ctrl` (Control, held
  while it is down: Path/Input at the main menu), a letter `a` to `z`, a digit `1` to `9`. `delete` is the Mac's
  forward delete (keyfifo's `fwddelete`: Skip Tuner at a tuner, and on the profile list it deletes the profile);
  `backspace` is the Mac's Delete. A name it doesn't know is skipped with `[rs-rearmed] --keys: no key called NAME`,
  an entry without `FRAME:` ends the list, and the list holds 256 at most. The other keys carry no modifier, and there
  is no `/` or `0`: the song search (`/`) can't be reached from a script yet.
- **`--picture FILE`**: with `--picture-every N`, every Nth frame as `FILE.NNNNNN.ppm` (the frame number in six
  digits); with `--picture-frame N`, frame N as `FILE` (frame 1 without either). A picture is the window as shown, after the render scale's
  scaling, the sharpening, the mods' overlay and colour grade, as a PPM, each with a line
  `[rs-rearmed] frame saved: PATH (W x H)`.
- **No sound**: `RS_AUDIO=silent` asks no sound system; the game's sound is asked for and dropped on the layer's own
  clock.
- **Real sound, not on the speakers**: a null sink, as `latency_test.py` makes its output, through PipeWire's
  PulseAudio service: `pactl load-module module-null-sink sink_name=NAME channel_map=stereo rate=48000` (it prints the
  module's number), the game started with `RS_AUDIO_OUTPUT_NODE=NAME`, and `pactl unload-module NUMBER` after.
  `RS_AUDIO_OUTPUT_NODE` names the output's node (PipeWire), its sink (PulseAudio), or a part of its ports' names
  (JACK); PipeWire's own
  `PIPEWIRE_NODE` is not the way, as it sends the inputs' streams there too and the game hears itself.
  `RS_AUDIO_ONLY_INPUT=PART` lists one input, by a part of its node's name.
- **Real-time threads**: RTKit gives them to a program of a local session alone (on Ubuntu and Mint polkit says no to
  any other for `org.freedesktop.RealtimeKit1.acquire-real-time`), so a run started over SSH logs `Wwise thread: not
  made real-time` and is not a player's start. Start it from the desktop's session: on Cinnamon, `gdbus call --session
  --dest org.Cinnamon --object-path /org/Cinnamon --method org.Cinnamon.Eval
  'imports.gi.GLib.spawn_command_line_async("SCRIPT")'`, the script setting `DISPLAY`, `XAUTHORITY` and
  `DBUS_SESSION_BUS_ADDRESS` and starting the AppImage's `run` with `--frames`. On the Linux Mint PC (2026-12-12; a
  profile, rearmed-mods, the real screen and sound) rearmed-mods' Autoload Last Used Profile reached the main menu
  before frame 900, and `--keys 1300:return` opened Learn a Song's song list. The script's output sent to a file has the
  launcher's copy of it (`--copy-output`) between the game and its log; sent to `/dev/null`, the game writes straight to
  `last-run.log`, as a start from the desktop's menu does.
- **Mods**: `make -C linux ../build/linux/test/mods/test_mod.so` builds the loader test's mod; in `<home>/mods/` it logs
  `[rc] mod loaded: test_mod.so` and `[test-mod]` lines (its hook on the game's frame, the edit groups
  `RS_TEST_MOD_EDITS` names, `plain_packages` when it is not set, the mid points `RS_TEST_MOD_MIDS` names, its drawing
  over the frame with `RS_TEST_MOD_OVERLAY=1`, and at its hundredth frame a mid point's hook asked for too late,
  refused). `RS_LOAD_MODS=0` loads none and `RS_MODS_PATH` names another folder or one library. A mod of the other
  projects: rearmed-mods has a Linux build from its 0.22.0, and RS Companion has no Linux build
  ([PLAN.md](PLAN.md), For the maintainer). With `rearmed-mods.so` in `mods/` the log must have
  `[rc] mod loaded: rearmed-mods.so` and no `[rc] mod not loaded` or `[rc] dlopen` line.

**The screens by frame**, from runs on 2026-12-08 on the Bazzite PC: a home with an existing profile,
`SDL_VIDEODRIVER=offscreen`, no `--size`, the player's render scale of 75%. Their pictures were 1024x768, not the
1280x720 of a scripted run's window, so they were at full screen (above, **No display**). The numbers move
from run to run by tens of frames: send a key well after its screen is up, and look at the pictures before counting on
a route.

| Screen | Frame, about | Keys |
|---|---|---|
| the intro's logo | the first 60 or so | |
| black | to 120 | |
| the profile list (Select a profile) | to 340 | |
| Loading profile | 360 | |
| the main menu's room, fading in | 390 | |
| the main menu | by 460 | `1300:return` opens Learn a Song |
| the song list (LearnASong_Songs) | from 1300, the Return; 1,987 archives were mounted by 500 (in 56 frames, 3.6 s; the Steam Deck's took 102 frames, 7 s) | `1800:down` moves the highlight: the menu's `menu_focus_step_down` mid point, its `page` the list |

A home without a profile goes another way, which is not recorded screen by screen yet. What `test_loader.py` checks of
one (a home of its own, the program started directly): the title screen is up by frame 600 with the intro skip, and
Enter at 1300 leads to the profiles' menu by frame 1800. To look for a short flash, take a picture every fifth frame
(`--picture-every 5`) from the start to the room. Offscreen runs never showed the blank second before the main menu's
room, which a real screen did ([By hand](#by-hand-and-with-computer-use)), presumably as the game's memory held
another value there ([LOG.md](LOG.md), 2026-12-10).

**To the tuner, with a tone on a made-up cable** (2026-12-08, the Bazzite PC, a copy of its home made by
`latency_test.py --keep`, `RS_LOAD_MODS=0`, offscreen). Without rearmed-mods (its `ForceProfileLoad`) the start
waits at the profile list, so the keys are `1300:return` (the title), `1800:return` (the profile), `2700:return`
(LEARN A SONG), `3300:return` (the first song, its page), `3900:return` (Play Song); the tuner is up by 4200, its
song's first string (low E) asked for. The tuner wants the cable: on an input of another name it shows "It sounds
like your cable is unplugged". A PipeWire source described as the cable is taken for it (`dw_audio.c`'s test of the
name): `pw-loopback --capture-props 'media.class=Audio/Sink node.name=rs-latency-feed audio.position=[MONO]'
--playback-props 'media.class=Audio/Source node.name=rs-latency-in node.description="Rocksmith USB Guitar Adapter"
audio.position=[MONO]'`, the game started with `RS_AUDIO_ONLY_INPUT=rs-latency-in`, and a tone played into it with
`pw-play --target rs-latency-feed FILE.wav`. A 110 Hz sine there reads "Loosen the String!" at +507 cents (the A
string's pitch on the E string), behind "Volume Too High. Please Calibrate." even at a quarter of full scale; the
log has `[darwin] vDSP_fft_zop: 4096 points, by PFFFT` when the detection's FFT first runs. Skip Tuner
(`delete`) is not reached while that notice is up (not tried further).

With a copy of another home (2026-12-10, the Bazzite PC: rearmed-mods in its `mods/`, and again with a mod alone in
`RS_MODS_PATH`; the game's sound to a null sink by `RS_AUDIO_OUTPUT_NODE`), the same made-up cable is found (`Found
Rocksmith Cable` in the log), but the tuner (with rearmed-mods `1300:return,1800:return,2400:return`, up by 2700) shows
"It sounds like your cable is unplugged" and keeps it up: with nothing played into the cable, and with white noise at
-60 and -40 dB (the noise does come out of the cable). Skip Tuner (`delete`) does nothing behind it. Not looked into
further; the home's calibration (`input-level-calibrated`, `RS_AUDIO_INPUT_LEVEL=0` in its `options.env`) is one
difference from the runs above.

**The render API in a game** (2026-12-08, the Bazzite PC, the same copy and made-up cable, nothing played into it).
`shims/opengl/test/render_mod.c` built for Linux (`cc -shared -fPIC -O2 shims/opengl/test/render_mod.c -o
render_mod.so -lm -pthread`), alone in a folder named by `RS_MODS_PATH`, turns the hues of the notes' two ramps once a
second, and `RS_GL_TEX_MARK=4ae52dfb26944aa1,8e9db6ea2385c04a,a2d05469a96005e4` draws the highway's lanes, gutters
and fret numbers magenta. The keys are the tuner's above, then `4500:delete,4800:delete` (Skip Tuner) into the song,
with a picture every 300 frames to 7,200. The log has `[render_mod] on mac-x64, API 1` and five `[rs-gl] render: a
rule found its texture` lines, with the Mac edition's hashes; from frame 6,000 the notes change colour from picture to
picture, the lanes and the fret numbers are magenta, and nothing else is changed. With rearmed-mods' library in the
folder instead, and in the copy's `RSMods.ini` `ForceProfileLoad = off` (to keep the profile step of the keys),
`SeparateNoteColors = on`, `SeparateNoteColorsMode = 2`, `note0_N` to `note5_N` in a `[String Colors]` section, and
`CustomHighwayColors = on` with its colours: `[rsmods] colors: custom note colors`, and the notes, lanes and fret
numbers in those colours. No draw of the song's first minute used the gutters' palette (neither the mark's colour nor
the mod's showed).

**To a lesson's video** (2026-12-10, the Bazzite PC, a copy of its home, rearmed-mods in its `mods/`, so the profile
loads by itself and the main menu has ENUMERATE second; through `rs_install.py run`, so the start copies the game's
Bink library beside the image). The keys `1000:down,1060:down,1120:down,1180:down,1300:return` reach LESSONS' list
(Welcome To Rocksmith! highlighted, by 1500), `1700:down` the first lesson, Attaching Your Strap, `1900:return` its
page, and `2300:return` plays its video, from about 2500 to 3600 with its subtitles. With `--count` the report has
`_BinkOpen` once and `_BinkDoFrame`, `_BinkNextFrame` and `_BinkGetTrackData` once a frame of it (960 to frame 4800).
The intro's logos are not Bink: a start without the library has the same pictures, and no Bink call. Return on Welcome
To Rocksmith! instead starts the new player's questions (Have you played Rocksmith before?). Its sound, to a null sink
recorded with `parec -d NAME.monitor --file-format=wav`: about -70 dB in the menu, -35 while the video talks.

**The song list against the Mac's.** With the same game files the Mac and Linux list the same songs, but for custom
songs that share an arrangement ID ([INSTALL.md](INSTALL.md#known-issues)). To check, a small mod hooked on
`menu_focus_step_down` can write out the list's songs when Down is pressed on it (the list's layout is not in this
repository); on the Mac the same mod, or the search's `N Matches` (`/` on the list), gives the other side. Compare the
keys, not the counts alone, and use copies of the same profile: one of the game's own songs showed with one copy and
not with another ([LOG.md](LOG.md), 2026-12-08).

**Learn & Play's (not released).** Its program plays `LP_INPUT_SCRIPT` and takes pictures with `RS_GL_SNAPSHOT_DIR`
(PPM here, every `RS_GL_SNAPSHOT_SECS`), as on the Mac ([Windows testing](../windows/TESTING.md#unattended-runs)).
Run in a container of Ubuntu 22.04 (`linux/install/Containerfile`) under `xvfb-run` (Mesa's llvmpipe: about seven frames a second), with
`SDL_VIDEODRIVER=x11`, `RS_AUDIO=silent` and `LP_WINDOW_SCRIPT=20:1280x720` for pictures of 1280x720, as
`rs_install.py --home COPY run --learn-play`, which links the program again from this tree's `lp-host.o`. On a copy of
a home, first point the copy's `learn-play/game-dir` at its own `learn-play/game`: it names the game folder by its
whole path, and the program would read the first home's copy. A profile: `RS_STEAM_ID` the account whose saves have
one; without, "Enter new profile name". After a profile is loaded the game may show what it unlocked (GEAR, INLAY, SKIN
or VENUE UNLOCKED!) over the main menu, one Return each, and saves them: a run after that has none. To ADV DISPLAY
SETTINGS (2026-12-19), with `RS_STEAM_LOG=1 RS_MODS_LOG=1`:
`@callback 1101,40:24,50:24,@DLC:,25:31,30:7d,33:7d,36:7d,40:24,48:7d,51:7d,54:7d,58:24`, then Down, 3 s apart, through
the game's rows to RS Re-ARMed's ten; the menu's first opening logs `menu options: 10 in Adv Display Settings`.

To a song's note highway with no cable (2026-12-20, the Bazzite PC's GPU, `SDL_VIDEODRIVER=offscreen`,
`RS_FULLSCREEN=0`, `RS_AUDIO=silent`, no mods, `RS_MODS_LOG=1`, `LP_INPUT_WAIT=300`). The program links as the setup
links it: `lp-link.sh` with this tree's `lp-host.o`, the home's `build/lp` archives (`game/obj/libgame_rc.a` and each
DLL's in `modules/`, `-Wl,-u,d3dcompiler_42_rc32_mod -Wl,-u,bink2w32_rc32_mod`), `LP_LIBS` the folder with this
tree's libraries, into an `image/` of a home of its own. The saves were a copy of a Mac game profile, whose input is
the cable: the run then stayed at the tuner, as Skip Tuner and Return didn't pass it. On the main menu Control is
Path/Input, Down goes to the Input row and Left from DIRECT CONNECT to DISCONNECTED; Esc leaves it, and the saves keep
it: `@callback 1101,40:24,46:24,@DLC:,10:3b,14:7d,17:7b,21:35,27:24,39:24,51:24,55:24,59:24,63:24,95:24,105:24`
(LEARN A SONG, the first song, four Returns on its page, where the first ones may come before it takes keys, then two
on the notices of Disconnected Mode). From those saves this reaches the highway about 100 s after the `DLC:` line:
`@callback 1101,40:24,46:24,@DLC:,10:24,22:24,34:24,38:24,42:24,46:24,80:24,90:24`. The profile's first load, with its
unlocks, took about 95 s, and the DLC's mounting up to 135 s. Offscreen, the pictures are not of the whole window
(the lower left 640x360 of a 1024x768 picture shows the upper left of the game's frame): enough to tell the screens
apart.

Its menus' pauses: `LP_FRAME_LOG=100` logs each frame over 100 ms with the game thread's CPU, and `perf record -k
CLOCK_MONOTONIC` what ran in it, by the log's `ends at` times. The route through Learn a Song, the profile save and
Lessons' technique list is in [Windows testing](../windows/TESTING.md#unattended-runs). `LP_FRAME_CALLS=1` adds the
slowest calls of each frame, and makes the busiest frames about 40% longer.

### Measured runs

`tools/perf/run.py` is not for Linux yet: it sends its keys through keyfifo and measures with macOS's tools. What is
measured on Linux is the guitar's delay, with two tools. Results are in [PERFORMANCE.md](PERFORMANCE.md) (Audio
latency) and in the Log, [LOG.md](LOG.md).

**`linux/latency_test.py`**: the delay from the game's input to its output, with no one to play. It copies the home
(`--home`, default the installed one) into `~/.cache/rs-latency-*`, makes two PipeWire devices of its own (with
`pw-loopback`, a sink whose sound comes out of a source, which is the game's one input; a null sink, which is its
output), and starts a windowless copy of the game on the copy: offscreen, at `RS_FPS=60` (`--fps`), with
`RS_AUDIO_LOG=1` and no mods. Its keys take the game into the Tone Designer's Edit Tone, where the guitar is heard through a tone; then
it plays twelve clicks into the input, 0.75 s apart, and records the input and what the game plays on one clock. It
prints the middle of the clicks' delays, and the delay with PipeWire's figures for the desktop's default devices added.

```sh
python3 linux/latency_test.py                          # the made-up devices
python3 linux/latency_test.py --interface PART         # a real interface, with a cable from an output to an input (--loop 3,4)
python3 linux/latency_test.py --interface PART --exclusive   # the game with the card to itself (exclusive mode)
```

- **What it needs**: the game not running (`pgrep -x rs-rearmed`), PipeWire's tools (`pw-loopback`, `pw-record`,
  `pw-play`, `pw-link`, `pactl`), and a set-up home with a profile. The copy's profile has to be on Direct
  Connect (`InputMode` 3, `DirectConnectDefaultInput` the device's name), as the made-up devices are no cable (found on
  a Steam Deck, [LOG.md](LOG.md), 2026-11-30), or on the cable (`InputMode` 0) with `--cable`, which names the made-up
  input as the Real Tone Cable, so that the game takes it for one (on the Bazzite PC, 2026-12-08: its profile was on the
  cable, and without `--cable` the game heard the clicks and answered none; on 2026-12-10 only a run without `--cable`
  answered, so the profile had gone to Direct Connect). A run that answers no click is worth trying the other way.
  Nothing of the player's folder is changed.
- **Its keys** (`--keys`; its default is its `TONE_DESIGNER`): Enter at 1300 on the title, Enter at 1700 on the first
  profile, seven Downs from 2050 to 2230 to TONE DESIGNER, Enter at 2330, Enter at 2600 on EDIT TONE, at 60 frames a
  second. They are for a start that waits at the title screen and the profile list; for a home whose start reaches the
  main menu with no key, as the runs above did, pass a route of its own (whether the test's copy, which loads no mods,
  starts that way is not checked). `--pictures` (with `--keep`) saves a picture
  every five seconds to show where the keys took it.
- **With an interface** (`--interface`): the game hears the loop's first channel and plays on the right side alone; a
  click on the left comes back on the loop's first channel as it reaches the interface, the game's sound on the second
  as it leaves it, through one converter. The game's stream is set to the right side alone through the desktop's volume,
  which WirePlumber keeps for the program (the player's game included) a second after a change: the test puts both sides
  back and waits until WirePlumber has written them (`~/.local/state/wireplumber/stream-properties`), and says so if it
  has not. A restart of WirePlumber in that second, as switching Steady latency for USB audio does, once left a Steam
  Deck's game on the right side alone (2026-12-08). `--exclusive`: the game's own backend plays the clicks and records
  the loop (`RS_AUDIO_EXCLUSIVE_TEST`, `RS_AUDIO_EXCLUSIVE_TEST_LOOP`, `RS_AUDIO_EXCLUSIVE_TEST_AFTER`), and the game's
  input is the one with the interface's part of the name (`RS_AUDIO_ONLY_INPUT`), which every sound system's list has:
  with PulseAudio and `RS_AUDIO_BACKEND=alsa` in the environment, the list is ALSA's, as a player's can be (PipeWire's
  tools are not needed there; `pactl` is, to find the interface). `--hears PART`:
  the game hears another input (a Real Tone Cable), which the click reaches as well: from another of the interface's
  outputs given the same mix (the cable's plug in a stereo adapter takes the left side), or by a splitter on the loop's
  first channel; the recording is the interface's as before, so the delay is the cable's input, the game and the
  interface's output, and the copy's profile has to be on that input (the cable: `InputMode` 0). With the profile on the
  cable, a run without `--hears` hears its clicks on the interface's channel and answers none. `--plucks`: no clicks, a
  player plucks for twenty seconds. `--window`, `--mods` and `--launcher` (started through `rs_install.py run`, with the
  home's own settings) make the copy more like a played game.
- **Separate starts**: on an interface's default profile PipeWire runs its input and output on two timers, and where
  they fall is set again at each start, so measure several starts; on the Pro Audio profile nearly every start measures
  the same (eighteen starts of 2026-12-08: 22.7 ms, with one now and then a period less or more).
- **The game's own share** (`RS_AUDIO_EDGE_TRACE=1` in the environment the test passes on): the log has, for each click,
  the time from its edge reaching the layer (handed to the game's input procedure then, or kept for the hand-over with
  PulseAudio and ALSA) to its first loud sample in the output's callback (`[audio] edge: …`), and once a second where
  the output's callback falls against the input's and PipeWire's delay to the device (`[audio] cycle: …`). With the
  clicks of the test alone: a guitar would set it off at every note.
- **A slow render** (`RS_AUDIO_TEST_STALL=MS[,SECONDS[,COUNT]]` in the environment the test passes on): one render of
  the sound engine's held MS milliseconds every SECONDS (default 5), COUNT times (default: throughout), as a song's
  start can take one, to see what the output does then, and the input queue after: a few early ones make the lean
  queue take its spare slot, and the calm after them shows it given up again (`lean again` in the log). With `RS_AUDIO_LOG=1` the log's renders say how many the output went on without (`RS_AUDIO_ONE_CALLBACK=1`).
  For a test only: the sound drops out each time.

**`tools/latency/loop_test.py`**: the whole delay from the string to the game's sound, the same way on a Mac and on
Linux. A cable goes from an output of the interface that carries the game's sound to a spare input; start the game, go
where the guitar is heard (the Tone Designer, a song, the tuner), then run
`python3 tools/latency/loop_test.py --device PART --seconds 20` and pluck a muted string once a second. The time from
each pluck on the guitar's channel to its sound on the cable's is the delay a player hears. Both editions were measured
so through the same 12-channel USB mixer, within a millisecond of each other. The first Linux run read 12 ms more:
the USB audio driver still had a `quirk_flags` switch set (PLAYBACK_FIRST) from earlier work on that mixer, and a
restart cleared it. A reading far above the last one is worth that look ([LOG.md](LOG.md), 2026-11-28).

**The input queue's trims**, with no one to play: an [unattended run](#unattended-runs) on a copy of a home, between
made-up devices as `latency_test.py` makes them (a `pw-loopback` source as the one input, a null sink as the output,
`RS_AUDIO_ONLY_INPUT`, `RS_AUDIO_OUTPUT_NODE`), with `RS_AUDIO_LOG=1`, `RS_LOAD_MODS=0`, `latency_test.py`'s keys to
Edit Tone and `--frames` for the minutes wanted. `PIPEWIRE_QUANTUM=256/48000` in the game's environment holds PipeWire
at a Steam Deck's 256 frames for that run (the log's `PipeWire gives the input 256 frames at a time` says it took);
`RS_AUDIO_BACKEND=pulse` goes through PipeWire's PulseAudio service. Read the queue's running total,
`N trims, M empty reads so far`, from a minute after Edit Tone is reached to the end: the `dropped` lines are printed
for the first ten trims and every hundredth only. Each start sets the input's timing against the output's anew, so a
condition takes several starts: at 256 frames two starts of five trimmed and three did not
([PERFORMANCE.md](PERFORMANCE.md#audio-latency), 2026-12-12).

### Long runs

Not yet: `tools/perf/soak.py` samples with macOS's tools, and no long run has been sampled on Linux. The longest
recorded are a player's three quarters of an hour of songs on PipeWire's Pro Audio profile with the lean input queue,
with no empty reads in the queue's log, and a scripted run of 9,900 frames without a fault ([LOG.md](LOG.md)).

### Shaders of a run

Not applicable as on the Mac: there is no Metal and no shader corpus here. The game's Cg programs go to Mesa as ARB
programs: the Cg library takes its `arb` backend when libRSOpenGL runs on OpenGL, which the program sets
(`RS_GL_BACKEND=gl`). `RS_CG_LOG=1` logs each program made, compiled and linked, with its time. The stalls of a first
play have not been measured on Linux.

### By hand and with computer use

- **By hand**: menus, a song, Session Mode, lessons, Guitarcade, full screen and back (F11, Alt+Enter), quitting. The
  keys are in [INSTALL.md](INSTALL.md#playing). Played on the Bazzite PC, a Steam Deck and an Arch desktop with a
  PulseAudio daemon. `RS_METAL_HUD=1`, in a start through `rs_install.py run`, shows MangoHud over the game where it is
  installed, for the frame rate and the loads by eye.
- **The window's modes**: checked on a virtual X display with a window manager (1600x900 full screen, a 1280x720
  window), and Full resolution (`RS_METAL_RETINA=1`) on a virtual KWin screen at 200%: a 1280x720 window drew at
  1280x674 off and 2560x1348 on ([LOG.md](LOG.md), 2026-11-28 and 29). Not yet checked: the pointer on a
  real scaled desktop.
- **An interface's channel and gain**: `RS_AUDIO_LOG=1`, with `guitar-input.ini` in the home (`RS_AUDIO_INPUT_FILE`
  for a test one). Each channel of an interface is an input of its own, `NAME channel N`; a 12-channel USB mixer listed
  ten and opened them at 128 frames each.
- **Inputs that come and go**: a virtual input made to appear in PipeWire while the game ran, and the game was told. The
  cable pulled out during a song and put back, in its port and in another, on the Linux Mint PC through PulseAudio and
  in exclusive mode, with `RS_AUDIO_LOG=1`: it never came back (2026-12-12); fixed since, it came back each time, put
  back in its port, in another and at once, four times in each run (`RS_AUDIO_EXCLUSIVE=0` for PulseAudio). The
  log has `input "…" (device 0x…): gone` and `back`; the game's stop and close of it answered `no such device`, then `an
  I/O procedure on device 0x…` and the input started again; or, put back at once, no close and the input started again
  by the layer; and no `OpenStream failed` or `StartStream failed`. `could not be started: tried again`, `its capture
  ended on its own: started again`, `ended as soon as it had started: tried again` and `started (tried again)` are the
  layer keeping an input running, and in exclusive mode `stopped as soon as it had started: opened again after 2 s`;
  each is said once in a row. The layer's test plays the game's device scan: the cable
  out and back twice beside another input, its capture failing at first the second time; once out and back before the
  game looks; the game told once more 1.5 s on; and the cable's capture ending on its own, once after it has run
  (started again at once) and then at each start (tried again after 2 s, not at each of the watch's looks).
- **A second screen** (2026-12-10): `kwin_wayland --virtual --output-count 2 --width 1920 --height 1080 --socket
  NAME`, in a `dbus-run-session` of its own and with an `XDG_CONFIG_HOME` of its own, is a desktop of two screens with
  nothing on the real one (KWin keeps the layout and scale of its screens in `kwinoutputconfig.json`, and a nested
  one would keep its virtual ones in the desktop's); `--xwayland` adds X11, on the display that appears in
  `/tmp/.X11-unix`. The screens are side by side; `WAYLAND_DISPLAY=NAME kscreen-doctor output.Virtual-0.scale.2
  output.Virtual-1.position.960,0` scales the first and moves the second beside it (its Xwayland then has twice
  Wayland's coordinates, and Xft.dpi 192).
  The game runs in it with `WAYLAND_DISPLAY=NAME SDL_VIDEODRIVER=wayland`, or `DISPLAY=:N SDL_VIDEODRIVER=x11` (with
  `WAYLAND_DISPLAY` set too, as a Wayland session has it). KWin tells where a window is: a KWin script that prints
  each window's `frameGeometry`, `fullScreen` and `output.name`, loaded and run over D-Bus
  (`org.kde.kwin.Scripting.loadScript`, then `org.kde.kwin.Script.run` on the script it returns), with
  `QT_LOGGING_RULES=js=true QT_FORCE_STDERR_LOGGING=1` on KWin for its output. With rearmed-mods' Start On Secondary
  Monitor at the second screen, full screen was on it on Wayland and X11, a window on it on X11, and a window where KWin
  put it on Wayland; so it was at a point near the first screen's right edge (1700, 800) on the first, and through
  Xwayland with the first screen at 200% at the settings app's corner of the second (960, 0). Screens of 1280x720 are
  too small: a 1280x720 window with its title bar fits neither, and KWin keeps it on the first.
- **Two players**, **the output device changed during a song**, **full screen on a second display** by hand: no run
  is recorded on Linux.
- **Three and four players** (not released; a beta, on by default): built, checked and played on x86-64 Linux, with Real
  Tone Cables too ([PLAN.md](details/PLAN.md#next-work)); no log of a run is kept here. `make -C linux check` passes,
  `--init-only` with four players writes the edits, and the AppImage builds. What a recorded run goes through; the steps and
  the log lines are the Mac's ([Mac testing](../mac/TESTING.md#by-hand-and-with-computer-use)), with `RS_MODS_LOG=1`:
  1. Players at 2 (off) in Settings and switches, and a start: `[options] RS_MODS_PLAYERS=2`, `[menus] the menu overlay made
     again without players 3 and 4`, no `[rs-rearmed] edits four_players`, no `game/Update/game_split.psarc`, and a song for
     two as before.
  2. Players at its default, and a start: `[menus] the menu overlay made again with players 3 and 4`,
     `[rc] edits four_players: on (N)` and, once the image is there, `[rs-rearmed] edits
     four_players: N written into the game's code` with the same N, `[rs-mods] players: 4` and `[rs-mods] players: 4
     profiles`; no `(a name or hook point is missing)` or `no jump` line. The next start has no `[menus]` line.
  3. With four inputs, an interface's channels or made-up devices of the sound server (this edition has no test
     input: `RS_AUDIO_FAKE_INPUT` and `RS_AUDIO_FAKE_CABLES` are the Mac's): the Multiplayer options' second page, a
     profile and an input for each, and a song with four highways and with three, to its end and out of it.
     On Are You Dead Yet? check the jumps in both rows as in the Mac run, with level strings and both positions
     visible at the change.
  4. Each player's INPUT from one end to the other, as in the Mac's run of it (**The players' INPUT, end to end**): every
     input as Direct Connect, then each again as a microphone, `player 2 input: Microphone, NAME` in the log, none that
     another player has, and the saved profile on that microphone. Run 2026-12-22 on the Bazzite PC in both games on
     x86-64, offscreen, with three made-up PipeWire sources, two of one name: every choice of players 1 and 2 as above in the
     Mac game, and in both games players 1 to 3 each on a microphone, back on it in the next run. The Mac game's keys: `1300:return,1800:return`, six Downs
     from 2400 (every 40 frames), `2800:return,3000:return`, then from 3250 Up 14 times to Player 1's INPUT (30 frames
     apart; SWAP CABLE ASSIGNMENT counts as one, lit or not) or 8 times to Player 2's PROFILE. Not run: notes played to a
     microphone, and Real Tone Cables all taken.
  5. By hand: two channels or more of an interface, and a Real Tone Cable each; the frame rate and the audio's late buffers
     with four, on a Steam Deck too.
- **The Steam Deck's own screen, recorded** (Game Mode, 2026-12-10): gamescope shows only a window Steam has marked as
  a game's, so a start over SSH (`DISPLAY=:0`) draws nothing on the screen until its X window is given Steam's
  property `STEAM_GAME` (a 32-bit cardinal; 769, Steam's own app id, does): `xprop -id WINDOW -f STEAM_GAME 32c -set
  STEAM_GAME 769`, or, as SteamOS has no `xprop`, a few lines of Python on libX11. gamescope's output is a PipeWire
  stream named `gamescope`: `gst-launch-1.0 -e pipewiresrc target-object=gamescope do-timestamp=true ! videoconvert !
  videoscale ! video/x-raw,width=640,height=400 ! jpegenc ! matroskamux ! filesink location=cap.mkv` records it, and
  ffmpeg's `signalstats` filter (each frame's mean luma, `YAVG`) finds a white or a black stretch without looking at
  every frame. These are the screen's frames; `--picture` saves what the program drew.
- **Computer use**: no run with screen-control tools is recorded on Linux; scripted keys and pictures are the way so
  far.

### iPhone and iPad

Not applicable: the iPhone and iPad app is the Mac and Learn & Play editions' build, which `ios/check.sh`
(`ios.compile`) checks on a Mac with Xcode's iOS SDKs; nothing of it builds or runs on Linux. See
[the Mac edition's notes](../mac/TESTING.md#iphone-and-ipad).

### The capture VM

Not applicable: the Mac game is not packed, and the setup decrypts it on the Linux machine ([CAPTURE.md](CAPTURE.md)).
See [Learn & Play's notes](../windows/TESTING.md#the-capture-vm).

## Diagnostics

Logs are in `<home>/logs/` (`~/.local/share/rs-rearmed/logs`; `$XDG_DATA_HOME/rs-rearmed`, `RS_NATIVE_HOME` or
`--home` for another home): `last-run.log` and `previous-run.log` (the game's output, on a terminal as well when it has
one), `installer.log` and `previous-installer.log` (the setup's and the refresh's), `netguard.log`, `seed.log`. A
start's `last-run.log` begins with the version (with the commit, in a packaged build) and the time, a line for each key
of `settings.env` and `options.env` it used or did not use (`[settings] RS_MODS_INTRO=0`, or `not used: the environment
has ...`), then what the program says: the network guard, the image's load, the functions replaced and the hook and mid
points, the graphics card and driver (`[rs-rearmed] graphics: ...`), the sound system (`[audio] sound through ...`).

A switch for the game goes in the environment of `rs_install.py run` (or of the AppImage), which wins over the files,
or in `options.env` through the installer's Settings and switches ([INSTALL.md](details/INSTALL.md#settings-and-switches));
the four logs are under Advanced there. The files take only the page's keys, so the other switches below come from the
environment alone. All off unless set.

| Switch | What |
|---|---|
| `RS_MODS_LOG=1` | what the built-in fixes apply and the DLC mounting's end, in lines that start `[rs-mods] `, as on the Mac |
| `RS_AUDIO_LOG=1` | the audio layer's answers to the game (the devices' properties it asks for, the graph, each input's level, start and stop: `[audio] `), the guitar input's policy (`[rs-audio] `), why each sound system before the one used was passed over, the real-time thread's request |
| `RS_STEAM_LOG=1` | the offline Steam library's calls (`[steam-shim]`) |
| `RS_FILE_LOG=1` | each open a mod's file provider served and each folder listing it added names to (`[rc] file:`); here also each path found under another letter case and each `fopen`, `mkdir`, `rename`, `unlink`, `remove` or `chdir` that failed (`[file]`) |
| `RS_NETGUARD_BT=1` | the backtrace of each call the network guard refuses, in `netguard.log` |
| `RS_DARWIN_LOG=0` | none of the `[darwin]` lines, which say what the Darwin layer refused or did not know (on unless `0`) |
| `RS_GL_FBO_LOG=1` | the framebuffers the game makes and what is attached to them (`linux/gl/picture_gl.c`) |
| `RS_GL_TEX_LOG=FILE`, `RS_GL_TEX_DUMP=DIR`, `RS_GL_TEX_MARK=HASH,HASH` | the texture log, as on the Mac (`linux/gl/render_gl.c`): each new texture content with its hash, RSMods' checksum, size and format, with the seconds since the start where the Mac's lines have the frame, and no `FILE.draws`; each content saved to DIR; textures of those hashes drawn as solid magenta |
| `RS_GL_LOG=FILE`, `RS_GL_CHECK=1`, `RS_GL_STATS=1`, `RS_GL_VERBOSE=1`, `RS_GL_DUMP_SHADERS=DIR` | libRSOpenGL's own, compiled into its Linux build: a report of its calls every 2 s and at exit, an OpenGL error check after every call (`check-gl` runs with it), counts, the load and every first error, the sources handed to `glShaderSource` |
| `RS_GL_TRACE_DIR=DIR` and the rest of the Mac's frame tracer | compiled into libRSOpenGL, but nothing ends its frames here: an experiment that called its `rs_tr_frame_end` before each swap (`linux/src/shell.c`) traced the blank second ([LOG.md](LOG.md), 2026-12-10) |
| `RS_CG_LOG=1` | the Cg library's own log |
| `RS_AUDIO_OUTPUT_NODE=NAME`, `RS_AUDIO_ONLY_INPUT=PART` | a test's devices ([Unattended runs](#unattended-runs)) |
| `RS_AUDIO=silent` | no sound system: the game's sound asked for and dropped |
| `RS_MODS_…=0`, `RS_MODS_BUDGET_MS=N`, the picture and audio options | [INSTALL.md](details/INSTALL.md#settings-and-switches) |
| `--count` | each import's calls counted, and listed at the end |
| `--survey` | with `--boot` or `--run`: a function with no answer is noted and returns 0, and the run goes on, to list what a stage asks for; what follows such a call proves nothing |
| `--video FILE` | one of the game's videos (a `.bk2` file) decoded through its Bink library, with a hash of each frame and its sound; `--video-preload` reads it whole first ([The game's videos on arm64](#the-games-videos-on-arm64)) |
| `--bind-only`, `--init-only`, `--boot DIR` | who answers each of the image's imports, then stop; and the initializers run; and the game's `GameBootstrap` with `--frames N` calls of its frame |
| `--no-overrides` | every game function left as it is, the online services too, and no hook point, mid point or mod (Enter on the title then opens the Uplay sign-in dialog; the network imports are refused all the same) |
| `--picture`, `--picture-every`, `--picture-frame`, `--keys`, `--frames`, `--size` | [Unattended runs](#unattended-runs) |

The program's exit status: 0; 1 for an image that cannot be loaded, or with `--run` no display, no OpenGL window or a
game that did not start; 2 for what is not written yet, or arguments it doesn't take; 3 when the game reached an import
with no answer (named, with its class, where it was called from and in which initializer); 4 for a fault; and, if
either report waits five seconds, the signal SIGALRM. For a report from a new machine,
`python3 linux/first_run.py --machine` (the AppImage's `machine` command, which carries it) says what the machine has
of what the port needs (the image's address free, the host's libraries for the `same` imports, the OpenGL context EGL
gives and the game's extensions, PipeWire and its clock, Steam's folders, FUSE for an AppImage, what there is to build
with), and `rs_install.py status` what is set up and where.

## Offline checks

The game must never call home.

- **The game's own network imports** are the Darwin layer's (`linux/darwin/dw_net.c`): fifteen functions that make no
  socket and reach nothing. `make -C linux check`'s layer test calls `socket` and `gethostbyname` and checks both
  refused.
- **The network guard**, for what is loaded into the program (a mod): the Mac's rules (`netguard_rules.h`) linked into
  `rs-rearmed` (`tools/ws8/netguard/netguard_linux.c`), on every start. `make -C linux check` runs its test: a mod-like
  library tries what the Mac's test tries (but its calls of the `rs_netguard_` functions, the Mac's), and the log must
  have 16 refusals and the start line in block mode. Those forms do not cover a raw system call or the resolver's own
  library, as the Mac's do not; the filter does.
- **The system-call filter** (`rs_netguard_filter`, a seccomp filter `main.c` sets before the image loads): no socket
  but unix and netlink, and no io_uring, in the game's process and every program it starts, whatever makes the call,
  and no mod loads without it (`patch_test`). `make -C linux check`'s netguard test checks it in a child process (each
  family refused, also by a raw system call and in a program started from it; the local ones made). A refusal through
  the C library is a `B socket inet` line in `logs/netguard.log`; the kernel's own are not logged.
- **In a game run**, the program's output says `network guard: on; refusals logged in PATH` and `network guard: the
  system-call filter is on: …`, and each start adds two lines, after their counts of milliseconds, to
  `logs/netguard.log` (the file is added to, not started anew): `I netguard pid=N mode=block` and `I netguard filter
  pid=N mode=block: no socket but unix and netlink, …`. After a run from the title to a song, that run's part of the
  file should be those two lines alone; a `B` line is a refusal.
- **Never `RS_NETGUARD=log`** unless the maintainer asks: it lets everything through, the program says `log only
  (RS_NETGUARD=log), nothing refused` and the start lines say `mode=log-only` (the filter then has the kernel log what
  it would refuse, in the audit log). `settings.env` and `options.env` take
  no `RS_NETGUARD` line; only the environment can set it.
- **The Steam library** runs in stub mode, as the Mac's launcher has it: the program sets `RS_STEAM_MODE=stub` before
  any library loads, where the environment has no mode or an empty one. `crd` is never in `steam/`: the saves are
  seeded without it, and `rs_install.py` deletes any before each start.
- **The online services** are replaced by the offline ones (the `online` override module's nine functions): Enter on
  the title screen leads to the profiles, not to a sign-in dialog (`test_loader.py`).

## Release checks

A release's `tools/release/linux.sh` builds the AppImage in the build container,
which runs `make check` (the C tests; the game's initializers only where it has the image). `tools/release/scope.py`
knows Linux as an edition: a change under `linux/`, or to a file of the other editions that `linux/Makefile` compiles or
reads as it is (the runtime's hook points, mid points, files and mods, the built-in fixes, the input queue, the shell's
C half and the seam, the renderer's OpenGL backend, Cg, the Steam layer and its tests, the guard's rules, the game
libraries' AES and online stub, the Mac target's tables), calls for Linux's build and a Linux game run, under "Linux's
build" and "Linux's run". So does Learn & Play's code there: its Win32, D3D9, audio and Steam layers, its online layer
and its app, the 32-bit runtime, and the translator, which the player's PC runs. The setup (`linux/install/`) and
the machine report (`linux/first_run.py`), Python the AppImage carries, call for a run alone, the C tests
(`linux/test/`) for the build alone. A run is of each game the change reaches. The `linux` suite is the Python tests (`test_import_census.py`,
`test_first_run.py`, `test_loader.py`, `test_rs_install.py` and `test_rs_settings.py`), which `tools/release/check.py`
runs on the machine at hand; on a Mac their x86-64 builds and game runs skip, so `check.py` lists
Linux's build and run as owed, not passed, and `checks.json` keeps them for the release commit. The
build is `make -C linux check` here, the release's Linux job, or the Tests workflow's for a pushed commit
([On GitHub](#on-github)); it links both games' programs. `check-gl`, `check-d3d9` and `lp-check` draw, so they are
by hand, on a PC with a graphics driver. The run is an [unattended run](#unattended-runs) in a copy of a set-up home.

The arm64 AppImage is made of the same files, so what calls for Linux's build and run calls for arm64's too, under
"arm64 Linux build" and "arm64 Linux run"; all but the x86-64 loader and its patches. What arm64 alone builds (the Mac
game's program there and the 64-bit runtime it links: `linux/mac/`, `src/translated.c`, `mac_build_linux.py`,
`rt64_test.c`, `tools/ws7/recomp/library/`) calls for arm64's alone. That build is the arm64 AppImage's `make check`,
which the release's arm64 job and the Tests workflow's make, and by hand a build of the game and its run
([The recompiler](#the-recompiler)). The release tools' test holds the rules to `linux/Makefile`, `lp.mk` and
`mac.mk`, and to the lists of what the AppImage carries for the games' builds.

The AppImage to hand out is built in a container of an old system, so that it runs there and on everything newer:

```sh
linux/install/container-build.sh    # podman or docker (CONTAINER_ENGINE for another); the network the first time
```

- **The build and its tests**: it builds the image of `linux/install/Containerfile` (Ubuntu 22.04, glibc 2.35, SDL
  3.4.20 from its source, checked against its SHA-256) and runs `make all gl check appimage` there into
  `build/linux-release`. `check` runs the game's initializers only where the tree has the image at `build/steamless`;
  otherwise `check`'s last line says they were not run. The setup's tests passed on that system's Python 3.10
  ([LOG.md](LOG.md), 2026-11-28); to run them there again, run `python3 linux/install/test_rs_install.py` in
  the same image (`rs-rearmed-linux-build`).
- **The C library**: the line `the packaged build asks for GLIBC_2.NN at most; this system has 2.35`, near the end,
  must name 2.35 or lower.
- **What the AppImage carries**, in `usr/share/rs-rearmed/` beside the setup: `BUILD` (the commit, from `git describe
  --always --dirty`: one that ends in `-dirty` was built from uncommitted changes), `LICENSE`,
  `THIRD_PARTY_NOTICES.md` and `VERSION`. Nothing of the game, and no FFmpeg: the videos are the game's own library's.
- **It starts**: on a host with FUSE, `./RS_Re-ARMed-<version>-x86_64.AppImage status`; without FUSE (a container),
  `./RS_Re-ARMed-<version>-x86_64.AppImage --appimage-extract` unpacks it into `squashfs-root/`, and
  `squashfs-root/AppRun status` must run (`ls squashfs-root/usr/share/rs-rearmed` shows the files above). On the
  Bazzite host the AppImage's `status` ran, and the program of that build went through the menus into the Tone Designer
  with the same 15.6 ms from input to output as before ([LOG.md](LOG.md), 2026-11-28). On a desktop as old as the
  build's system, Linux Mint 21.3 (Ubuntu 22.04's base), with its display and graphics driver, the setup took the game
  from Steam and it was played ([LOG.md](LOG.md), 2026-12-12).

`make -C linux appimage` builds one on the system at hand, for that system and newer; `make -C linux appdir` makes the
same folder unpacked (`build/linux/AppDir`, started as `AppDir/AppRun`). The builder's notes are in
[linux/README.md](../../linux/README.md).
