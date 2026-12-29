# Testing the Linux port

This page covers what this repository can test of the Linux edition, and how to run it. It also covers running the
game unattended and by hand. The edition's status is in [PLAN.md](PLAN.md#status). The Mac edition's tests are in
[Mac testing](../mac/TESTING.md), and Learn & Play's in [Windows testing](../windows/TESTING.md).

The usual commands, from the repository's root:

| To | Run | Where |
|---|---|---|
| build the program and run its tests | `make -C linux all check` | x86-64 Linux |
| build and test the renderer and Cg | `make -C linux gl check-gl` | x86-64 Linux |
| build and test Learn & Play's D3D9 layer (new in 1.24.0) | `make -C linux check-d3d9` | x86-64 Linux |
| build and test the Vulkan renderer (a trial, not released) | `make -C linux check-vulkan` | x86-64 Linux |
| build Learn & Play's program without the game, and test its window and its start, with its sound (new in 1.24.0) | `make -C linux lp-check` | x86-64 Linux, with `xvfb-run` for the pictures |
| measure Learn & Play's audio layer's delay (new in 1.24.0) | `python3 linux/lp_audio_test.py` | x86-64 Linux with PipeWire |
| run the installer's tests | `python3 -m unittest discover -s linux/install` | anywhere |
| run the Linux Python tests from the Mac's build | `ctest --test-dir build -R '^linux\.'` | a Mac |
| build the AppImage as a release does | `linux/install/container-build.sh` | x86-64 Linux, podman or docker |
| build an AppImage that sets Learn & Play up (new in 1.24.0; the seed is never in git) | `RS_LP_SEED=FILE linux/install/container-build.sh` (`LP_SYSROOT=1` adds the sysroot for a downloaded clang) | x86-64 Linux, podman or docker |
| build the arm64 AppImage, a beta with both games (new in 1.24.0) | `linux/install/container-build.sh aarch64` (`MAC_GAME=0` leaves the Mac game out) | arm64 Linux, or x86-64 Linux with qemu-user in binfmt_misc ([ARM64.md](ARM64.md#the-setup-on-arm64)) |
| build the Mac game's program for arm64, and run its initializers (new in 1.24.0) | `linux/install/mac_build_linux.py build`, then `make -C linux mac-init-check MAC_BUILD=WORK` | arm64 Linux, or x86-64 Linux with a cross compiler and qemu-user ([The recompiler](#the-recompiler)) |
| compare the game's videos with RAD's own (on arm64 new in 1.24.0) | `python3 linux/video_test.py`, or `make -C linux mac-video-check` | x86-64 or arm64 Linux, with the game ([The game's videos](#the-games-videos)) |
| play the game unattended | `rs-rearmed` with `--frames`, `--keys` and `--picture` | x86-64 Linux ([Unattended runs](#unattended-runs)) |
| measure the guitar's delay | `python3 linux/latency_test.py` | x86-64 Linux with PipeWire ([PERFORMANCE.md](PERFORMANCE.md#reproducing)) |

## Tests in the repository

The x86-64 build is `linux/Makefile`, not the root CMake build. It builds on x86-64 Linux. On arm64 Linux it builds
Learn & Play's part and the Mac game's program without the game. Anywhere else, `make -C linux` stops with a line that
says so. Its own tests are targets of that `Makefile`. Build output goes to `build/linux`, or to another folder with
`OUT=DIR`.

`EMULATED=1` tells the tests they run under qemu-user. They then leave out what it can't do, the system-call filter's
test among them, and say so. `container-build.sh` sets it for another machine's architecture, an x86-64 build on an
Apple silicon Mac too.

The Python tests run with `python3` on any machine. The root CMake build on a Mac registers them as CTest tests
(`ctest --test-dir build -R '^linux\.'`), and there what needs x86-64 Linux skips.

```sh
make -C linux check            # the Darwin layer, calls into the game, the patches, the network guard, Steam, the initializers,
                               # and the Python tests of the setup, the import table and the first run
make -C linux check-gl         # the renderer and Cg, where OpenGL's and EGL's headers are
make -C linux check-hdr        # HDR's mathematics and OpenGL, with no HDR screen (also in check-gl)
python3 linux/test/test_hdr.py # HDR's window, on a Wayland compositor of its own (after `all` and check-hdr)
make -C linux check-d3d9       # Learn & Play's D3D9 layer on the renderer's OpenGL backend (new in 1.24.0)
make -C linux check-gles       # the last two on OpenGL ES 3 too, for the Android port (android/README.md)
make -C linux lp-check         # Learn & Play's program with no game: its window, start, sound and names (new in 1.24.0)
make -C linux check-lp-audio   # Learn & Play's audio layer on the edition's sound (new in 1.24.0; also in check)
make -C linux check-lp-d3dx    # Learn & Play's native D3DX on a made-up effect (not released; also in check)
make -C linux check-bink check-lp-bink   # the videos' library, as each game uses it (not released; also in check)
make -C linux check-lp-menu    # Adv Display Settings' rows against the overlay's (also in check and lp-check)
make -C linux check-lp-resize  # Learn & Play's window size as its resolution, at the start (also in check and lp-check)
make -C linux check-lp-program # Learn & Play's program linked with no game: its start and names (also in check and lp-check)
make -C linux check-lp-crt     # Learn & Play's C runtime, its answers beside Microsoft's (also in check; not released)
python3 linux/test_loader.py   # the loader's test; the other Python tests below are run the same way
```

`check` and `check-steam` need a C and a C++ compiler. `check-gl` also needs OpenGL's and EGL's headers. The program
gets its shell where `pkg-config` finds SDL 3. On the Bazzite PC, the host had `gcc`, `make` and the C library's
headers. That was enough for the loader and the layer. What needed more was built in a distrobox.

None of these tests needs the game. More of them run with the decrypted image and the game's folder:

- the image: `RC_IMAGE`, else `build/steamless/Rocksmith2014_x64_decrypted`. A set-up home has it as
  `image/Rocksmith2014_x64_decrypted`.
- the game's folder: `RS_GAME_DIR`

Without them, those parts skip or say they weren't run. Nothing derived from the game is in the repository: the patch
tables hold addresses and counts, and none of the game's bytes.

What each test checks:

- **Darwin layer**: `make -C linux check` (`linux/test/layer_test.c`). It calls each of the layer's functions as the
  game calls it, with Darwin's layouts and numbers:
  - `errno`, pthreads and Darwin's static initializers, a condition's timed waits with the PC's clock set back during
    them (not released), threads, the rune table, Mach, `sysctl`, libc and the files
  - the network refused
  - CoreFoundation's strings and the display's modes
  - the audio devices and graph, silent, and with a made-up backend. It covers the cable's level control, a made-up
    interface's channels, and an interface pulled out while its input runs. It covers inputs of one name, and an input
    handed over as the output asks: its start from two buffers, a buffer made up and one faded out, a skip, the ring run
    full, and a stop.
- **The layer's vector maths**: `make -C linux check` (`linux/test/vector_test.c`), on x86-64 and on arm64, there under
  qemu-user too. x86-64's are SSE's and libmvec's, arm64's NEON's and the C library's. Both are held to the same
  references:
  - simd's 4x4 identity and inverse: exact for a scale with a translation, the identity times a full one, and none for a
    matrix that has none
  - vDSP's FFT, against a DFT in doubles: PFFFT's at the game's 1,024, 4,096 and 8,192 points and its smallest, 16, and
    the radix-2 one at 8. Forward and inverse, with a stride of 2 and the output over the input.
  - vForce's `vcosf` and `vpowf`, within 4 units in the last place of double precision, each lane its own
- **The 64-bit runtime** (arm64, new in 1.24.0): `make -C linux check` on arm64 (`linux/test/rt64_test.c`), under
  qemu-user too. This is the recompiler's runtime that the Mac game's translation runs on, with no game:
  - calls each way between native code and functions of the test's own
  - a guest longjmp over native frames, and a native one over a guest call
  - a new thread's FPCR, id and stack, and the main thread on the big stack
  - a guest's `printf` and `sscanf` into glibc's (a `long double` too), and native code calling a guest variadic
    function

  Given the image, it binds it as `rc_image.c` does on Linux: 681 imports (597 called), 3,487 initializers, slide 0, the
  lazy pointers holding their answers.
- **The Mac game's program** (arm64, new in 1.24.0): `make -C linux check` on arm64 (`linux/mac/mac.mk`). Without the
  image or a build, each part says what it did not run.
  - `mac-check` links the program with a stand-in for the game (`mac/test/nogame.py`). It checks what the program asks
    of the translation and of the libraries, one function for each the override modules stand in for, and the names a
    mod looks up. Given the image, `--bind-only`'s import report must be exactly x86-64's (`mac/test/imports.expected`).
  - `mac-init-check MAC_BUILD=WORK` checks the program `mac_build_linux.py` made in WORK: its names, and `--init-only`
    on the image, with the same report and every initializer run.
  - `mac-libraries-check MAC_BUILD=WORK ANSWERS=FILE` (not released): its libpng, libjpeg-turbo and Lua against the
    game's own, below.
- **The videos on arm64** (new in 1.24.0): `make -C linux check` there.
  - `mac-library-check` (`tools/ws7/recomp/library/test_library.py`, also on x86-64 by itself): a made-up library
    translated beside a made-up image and run ([the recompiler's tests](../recompiler/README.md#tests)).
  - `mac-video-check` (`linux/video_test.py`): [the game's videos](#the-games-videos).
- **The translated games' SSE**: `make -C linux check` (`make -C linux check-sse` alone;
  `tools/ws7/recomp/test/x86/ssecases.py`). Each SSE helper of the recompiler's runtime has to give what the per-lane C
  gives, and on x86-64 what the processor's instruction gives
  ([the recompiler's tests](../recompiler/README.md#tests)).
- **Calls into the game**: `make -C linux check` (`linux/test/call_test.c`). It checks the calls native code makes
  into the game's code (`linux/src/direct.c`), on functions of the test's own: integer arguments in the six registers
  and on the stack, SSE ones, the four results, a 16-byte aligned stack at the callee, and a virtual call.
- **Patches**: `make -C linux check` (`linux/test/patch_test.c`). It checks what `linux/src/patch.c` writes into
  code, on code of the test's own:
  - an edit group's four forms: bytes changed inside a range; new instructions that fit; longer ones behind a jump,
    with the instructions after the range moved; and behind a breakpoint
  - a group that can't be written whole, taken back
  - a mid point by a jump, by a breakpoint, and at an instruction an edit moved
  - once the start's writes are done, the stubs read and run only, and a write refused
  - the mods (`rsl_load_mods`) loaded only with the network guard's system-call filter in force. Without it, none
    load, and a line says so.
- **Names a mod looks up**: `make -C linux check` (`linux/test/mod_names.list`). Every name rearmed-mods' Linux build
  finds in the program at run time must be among the program's dynamic symbols. They are the runtime's files, edits,
  mid points and call by name; the overlay's and the render API's; the program's own `rs_picture_grade` and
  `rs_window_screen`; and the Darwin layer's Core Audio calls. SDL 3 must be one of its libraries, for
  `SDL_GetModState`. A name renamed or made static would break that mod with nothing else failing.
- **Network guard**: `make -C linux check` (`linux/test/netguard_host.c`, `tools/ws8/netguard/netguard_test.c`). The
  guard is linked into a program as it is into `rs-rearmed`. The Mac's self-test is built as a library and loaded as
  a mod is. It checks:
  - every refusal in the log, 16 of them. These are the 12 the self-test also tries on the Mac, less `getipnodebyname`,
    which glibc lacks. The Mac's five calls of its `rs_netguard_` functions aren't made. Linux adds `sendmmsg`,
    `gethostbyname_r`, `xdg-open`, and two sends to an unspecified family, `AF_UNSPEC`, judged as the kernel reads it.
  - let through: a send to loopback with that family, and `connect` to `AF_UNSPEC`, which is a disconnect
  - the log's start line in block mode
  - then, in a child process, the system-call filter. An IP, IPv6, packet and vsock socket are refused with
    `EACCES`: through the C library, logged, and by a raw system call. `io_uring_setup` answers `ENOSYS`. Unix and
    netlink sockets, a socket pair and `localhost`'s lookup still work. A program started from it is refused too
    ([Offline checks](#offline-checks)).
- **Steam library**: `make -C linux check-steam`, also in `check`. It builds `shims/steam`'s own three tests for
  Linux, as its `Makefile` runs them on the Mac: the interfaces' vtable slots, the DLC folder's listing, and the
  library's behaviour in stub mode with a home and a data folder of their own. Then, on Linux alone, that behaviour
  again with `RS_STEAM_DIR` naming a Steam folder of the test's own. The account's name is read from that folder's
  `config/loginusers.vdf` (`RS_TEST_PERSONA`).
- **Names in any letter case**: `make -C linux check` (`linux/test/folder_test.c`), for both games. The names of a
  folder are kept from one question to the next (`rc_folder.c`), and every answer has to be the one that reading the
  folder again gives:
  - after a file is added, renamed or deleted, on file systems whose times are 1 ms, 10 ms, 1 s and 2 s apart, and on
    one that sets none
  - at once when the game itself changed the folder or listed it, whatever its file system says
  - on four threads at once, and while another folder takes its time to be read

  It counts the folders read, and runs once more with `RS_FOLDER_CACHE=0`. The clocks are the test's own.
- **Real-time threads**: `make -C linux check` (`linux/test/rt_test.c`). A thread is made real-time as the game's
  audio threads are (`linux/src/audio_common.c`). It runs 400 ms without a pause, twice the limit, twice. Each time,
  the warning makes it ordinary, and five seconds later it is real-time again, with the warning back before the limit.
  The program goes on. Without the warning, the kernel would end it with SIGKILL at 200 ms. Where no thread can be
  made real-time, the test says so and passes. That is the case in a container, or in a program started over SSH,
  which RTKit turns away. Through the user's service manager (`systemd-run --user --wait`), it gets one.
- **Exclusive mode's device list** (not released): `make -C linux check` (`linux/test/listing_test.c`). Four threads
  ask for the inputs at once, over a sound server made up in the test, which must never be asked by two of them at the
  same time. It needs no sound server and no sound card.
- **The wait for the display** (not released): `make -C linux check` (`linux/test/wait_test.c`), against a desktop and a
  graphics card made up in the test, with no window.
  - The rule that lets one more picture wait where frames come late (`rsl_more_waits`). The games are light ones, a busy
    processor, a busy graphics card, heavy and light parts in turn, hitches and loads, with low latency and without, at
    60 to 240 Hz.
  - The wait itself (`rsl_show_frame`), in real time, with SDL's calls and the driver's made up. The next frame begins
    soon after the driver knows of the picture it waits for, also where that is 4 ms after the refresh.
- **The game's initializers**: `make -C linux check`, with the image. It runs `rs-rearmed --init-only` in a home of its
  own (`build/linux/check-home`) with no mods (`RS_LOAD_MODS=0`). The image is mapped and bound, the game's functions
  replaced, and every initializer run. Without the image, its line says they weren't run.
- **AES with no game**: `make -C linux check`, on either CPU (`shims/game/test/aes_test.c`; not released). The published
  answers of FIPS-197 and NIST SP 800-38A, and the processor's instructions held to the reference code: 20,000 keys of
  the three sizes, with odd lengths, counters that carry, and CFB in place.
- **LZMA with no game**: `make -C linux check`, on either CPU (`shims/game/test/lzma_test.c` and `.py`; not released).
  400 streams that Python packs, LZMA and LZMA2 with every setting, go through the LZMA SDK's loop in assembly and its
  loop in C: whole, in pieces, and 2,394 damaged copies. Each buffer lies against a page nothing may touch. A Python
  with no `lzma` skips it.
- **The games' strings counted**: `make -C linux check` (`linux/test/text_test.c`), on x86-64 and arm64. The native
  counting of both games (`utf8_text.h`) against the game's way, a character at a time by its table, on 60,000 made-up
  texts: in ASCII, with longer characters, and of any bytes. With the image, `crypto_test` holds it to the Mac game's own
  two functions as well. In a run of Learn & Play, `LP_NATIVE_TEXT=check` compares every call.
- **A file looked for in all archives** (the Mac game): `make -C linux check`, with the image. `crypto_test` asks made-up
  archives for 600 paths, by the game's own functions and by the native ones. It asks 60 archives one by one, and 24
  trees of up to 300 archives and other file systems, of one priority or several. The answer, and the archive a file
  comes from, have to be the same. It runs once more as with `RS_NATIVE_ARCHIVES=0`.
- **zlib, AES and 7-Zip**: `make -C linux check`, with the image. `RS_GAME_DIR=` the game's folder adds its archives and
  songs. `linux/test/crypto_test.c` loads the image as the program does, with nothing replaced. It runs what the
  program puts in place of the game's zlib (zlib-ng), AES (AES-NI) and LZMA decoder (the LZMA SDK's) against the
  game's own, on the same inputs:
  - The shared crypto cases that reach the AES (`shims/game/test/crypto_cases.h`) run on the game's functions and on
    the Linux build's mix, and the transcripts are compared: rijndael, ctr, cfb and preview. With the game's folder,
    every archive's table and the songs' files are added.
  - Both inflate every compressed block of the game's own archives and of one DLC archive in fifty, and made-up
    streams. An error must be the same error. `crc32` is checked too.
  - With the game's folder, the game's own 7-Zip reader opens the archives a start unpacks (not released). Every file is
    unpacked with the game's decoder, with the Linux build's, and with both compared at each call: as the game reads
    them, 7 bytes at a time, and from damaged copies.
  - The time each side took.

  On the Bazzite PC: 148,989 checks, 1,980 archives, 349 songs' files, 1,396 files in 7-Zip archives and 65 damaged
  archives.
- **libpng, libjpeg and Lua** (not released): `make -C linux check`, with the image. `linux/test/libraries_test.c` asks
  the game's own code first, then puts the libraries in its place as the program does, and asks the same at the same
  addresses. It ends with what differed and by how much.
  - 1,500 made-up PNGs and 600 JPEGs, one in five damaged, through the library's functions and through the game's own
    Scaleform loaders. [The design](DESIGN.md#libraries) says where the two may differ.
  - Any `.png` or `.jpg` file named after the image, in the game's own loaders. 25,271 PNGs and 2,036 JPEGs found on a PC
    were tried so.
  - 3,321 Lua scripts: what they return, their error or their compiled form has to be the same.
  - Any `.lua` file named after the image, as it is and driven (`shims/game/test/lua_drive.h`): each function it leaves
    behind is called, with stand-ins that answer for the engine, and what it did has to be the same to the last letter.
    All 473 scripts of the game were tried so, 4,131 functions, on x86-64 and on arm64 under qemu-user. They are the
    `.lua` files among the entries of the game's archives, most of them in entries that are `.7z` archives themselves.
  - Each of Lua's 106 interface functions, called from C, with everything it answers.

  On the Bazzite PC: 14,675 checks. arm64's program has no copy of the game's own to ask. So x86-64's test keeps the
  answers in a file (`--write FILE`), and arm64's is held to them (`make -C linux mac-libraries-check
  MAC_BUILD=WORK ANSWERS=FILE`, with the build of the game): 14,674 checks, under qemu-user.
- **The game's JSON**: `make -C linux check`, with the image. `linux/test/json_test.c` has the game's own parser make
  values of made-up texts: every kind, numbers of every size, names twice. The game's functions answer first, then the
  native ones: a save's text, members by name, printed texts, and keys taken and let go by four threads. The answers
  and the counts have to be the same. It runs again with `RS_NATIVE_JSON=check`. `JSON_PROFILE=` a profile's file (a copy
  of a save, `<id>_PRFLDB`) adds that. It prints the time of each side.
- **The Mac game's busiest functions, native**: `make -C linux busy-check IMAGE=… BUSY_ANSWERS=FOLDER`, part of
  `make -C linux check`. On x86-64 the game's own machine code and the native functions get the same made-up cases, NaNs
  and infinities among them, and have to give the same bits. The folder keeps the game's answers. On arm64, with that
  folder, the native functions are held to them, so far under qemu-user. What the native ones leave to the game's own
  function wants the translation, and is left out there. Neither says anything of the order of memory between threads.
  `BUSY_TIME=1` prints each function's time on x86-64, native and the game's own, with no odd numbers among its cases.

  | Test (`linux/test`) | What it makes up | Checks on x86-64 | for arm64 |
  |---|---|---|---|
  | `scene_test.c` | scenes with methods of their own, and sums | 153,900 | 137,389 |
  | `drawing_test.c` | meshes, shaders and stages; GL, Cg and the methods are the test's, and each call counts | 66,009 | 55,073 |
  | `effects_test.c` | the state and the sound of 18 effects' functions | 52,000 | 52,000 |
  | `loops_test.c` | sounds, detected notes, crowds and trees | 43,648 | 41,750 |
  | `alloc_test.c` | blocks of every size taken and let go, by four threads too, and strings added to | 1,392,640 | 661,632 |
  | `highway_test.c` | pictures, meshes, beams, lines and the maps they are looked up in | 400,007 | 292,002 |
  | `particles_test.c` | emitters, particles of every age and what is written of them for the picture | 2,929,704 | 2,403,898 |
  | `things_test.c` | an entity, its properties and values, and who listens to an event | 443,455 | 243,714 |
  | `detect_test.c` | spectra, whole blocks of sound, half tones and shared texts | 972,000 | 940,000 |
  | `nodes_test.c` | nodes with what is below them, states, skins and shapes | 540,008 | 357,062 |
  | `passes_test.c` | passes with their states, textures and programs, and meshes drawn one by one | 540,000 | 336,128 |

  Each passes on x86-64 with its switch at `0` and `check` too (`RS_NATIVE_SCENE=check build/linux/scene_test IMAGE`).
  The last seven were spoilt line by line as well, to see that the test notices.
- **Renderer**: `make -C linux check-gl`. It runs `shims/opengl`'s offscreen test with every call checked for an
  OpenGL error (`RS_GL_CHECK=1`), and `shims/cg`'s render test on its `arb` and `glsl` backends. Both are built for
  Linux over `libRSSystemGL.so`. They draw, on a GPU or Mesa's software renderer, with no display. The offscreen
  test's render API cases run here on OpenGL (`linux/gl/render_gl.c`). A texture is replaced, hidden and given back:
  on another unit, from a mipmapped texture, and a compressed one. The game's binding, active unit and pixel-store
  state (an unpack buffer bound) must be found as they were.

  Off the Mac, a draw that samples the texture it draws into must have its texture barrier, which is counted. The case
  is the tuner's pattern, in a core profile and the legacy one. Draws that leave that texture bound to a unit they don't
  sample must have none (a GLSL program's, an ARB fragment program's, fixed function's).

  `linux/test/tile_gl_test.c` checks what is left out for a tile-based chip (not released), three times:
  `RS_GL_TILES=1`, `poison` and `0`. It draws quads that cover their target, and ones that don't by one thing each: a
  number, a vertex, a viewport, a test, a discard. It counts what was given up and compares every pixel. The count alone
  shows a depth given up in the middle of a pass, which only a Raspberry Pi's V3D draws wrong.

  `linux/test/halves_gl_test.c` checks the uploads given in halves around a fault of V3D's driver (not released), with
  `RS_GL_HALVES=1` and as it is by default. After a draw that samples units 0 and 2 it gives textures of every shape,
  reads them back and compares every pixel. On a Raspberry Pi, `RS_GL_HALVES=0` shows the fault: it ends in the driver.
- **HDR**: `make -C linux check-hdr`, also in `check-gl`, then `python3 linux/test/test_hdr.py`. No HDR screen is
  needed, as each reads the window's values back and turns them into nits.
  - `shims/platform/test/rsp_hdr_test.c` (the Mac's `platform.hdr`) holds the mathematics to PQ's own values. The curves
    leave everything up to white alone, always rise, never pass the peak, and keep a colour's hue.
  - `linux/test/hdr_gl_test.c` holds the shaders to the same formulas in C. It then draws a frame as the games make
    theirs, through each game's way into the window: lamps and a colour below white on a stage, lights added up on a
    highway, a lit peg's glow, text whose alpha is past 1, a lesson's video, the menus' colour correction with and
    without depth of field, a mod's overlay and grade. Each must come out at its nits. It runs with and without
    anti-aliasing, at render scales of 50% and 150%, and in a window of 8 bits. With `RS_HDR` not set, a target of the
    game's must cut off at white.
  - `linux/test/test_hdr.py` opens the real window on `hdr_compositor.py`, a Wayland compositor with no screen, on
    Mesa's software renderer. That checks what the window says of itself, as the protocol wants it, and keeps its last
    frame. The desktops are KWin's kind, Mutter's, sway's and Hyprland's, one without colour management, one whose white
    is as bright as the screen gets, and a screen turned HDR and back. Learn & Play's window starts hidden: it is
    `lp-check`'s `lp_window_test`, where that is built. Without `RS_HDR`, nothing may be said of the window.

    The Vulkan renderer's window is opened there too, on Mesa's software Vulkan. In one of those runs the desktop has
    no `wp_fifo_v1`, and never says that a frame was shown, as behind another window. The program's frames have to go
    on (`--no-fifo`, `--covered`).
  - `make -C linux check-vulkan` draws `hdr_gl_test.c`'s frames with the Vulkan renderer (`HDR_TEST_VULKAN=1`).

  Half floats are beyond that compositor: those were run on a headless KWin.
- **Learn & Play's window** (new in 1.24.0): `make -C linux lp-check` (`linux/lp/test/lp_window_test.c`). It runs
  `lp_window.c` with no game: the keys, the window's modes, the pictures under `xvfb-run`, and the context handed
  between threads. It also has an X server of its own (`Xvfb`), which the test ends while the window is drawn. The game
  must be asked to quit, once, and Xlib must not end the program. And the screen gets another refresh rate under the
  window, which the frames then keep to (not released).
- **The Vulkan renderer** (a trial, not released): `make -C linux check-vulkan` (`linux/test/check_vulkan.sh`).
  - Each way back to OpenGL. `vk_poor.c` and `vk_poor_card.c` stand before the system's `libvulkan.so.1` for that. They
    hide what a poorer card lacks, give it the smallest limits and little memory, and lose it or let it hang
    (`vk_trouble_test.c`). `vk_select_test.c` makes a mod's texture rules before the renderer is chosen: what is drawn
    after that has the mod's pixels.
  - The shaders kept on disk, with files that are cut off, damaged, old or in the wrong place, and a disk that is full.
  - The pipelines made before they are drawn with: none is made in play in a second run, and what happens with a damaged
    list, damaged shaders or no helper threads. `test_rs_shaders.py` of the [installer tests](#installer-tests) has the
    shaders taken from the game's files, and checks the list built in.
  - The Metal core's 45 test cases (`metal_core_test.c`), and six of Linux's own: a texture's LOD bias, a shader that is
    no GLSL, depth read back, two about what a pass needn't load or store, and anti-aliasing on a target that is drawn
    over whole and not cleared. They are drawn on OpenGL and on Vulkan and the pictures compared. `fbo_mipmap` runs on
    Vulkan alone, as Mesa's OpenGL fails it.
  - What draws through the renderer: an offscreen context's test, with the render API for mods in it, the Cg library's
    and Learn & Play's Direct3D 9 layer's, with anti-aliasing and without.
  - Its window has `vk_window_test.c`, on SDL's offscreen driver, and on X11 under `xvfb-run` where that is installed.
    It draws, presents and reads back what was shown: upright, fitted, scaled, sharpened and graded, at sizes that
    change, hidden and seen again. Those pictures are drawn a second time to be read. So on X11 the test also asks the X
    server what is in the window (`seen`), and the two have to be the same. `vk_poor.c` makes the errors a window's
    calls can come back with (`RS_POOR_WINDOW=present@60:lost,...`), and a card that is lost, or hangs, under the
    window. It also has a made-up screen that no frame comes on for four seconds (`RS_POOR_SCREEN=1-5`), as with a
    window that something covers and SDL says nothing of (`covered`). The program's frames have to go on meanwhile.
    With `RS_POOR_HOLDS=1` that screen's presents wait for the last frame too, as on a Wayland desktop without
    `wp_fifo_v1`, and `HOLDS=1` tells the renderer of it.
  - The picture's way into the window has `linux/test/vk_picture_test.c`. It draws one picture with the shell's passes
    of each renderer (the render scale, sharpening, a mod's grade, Learn & Play's back buffer in a window of another
    shape), and the test compares the two. Its `pace` holds the rule for frames that begin evenly, against a desktop and
    graphics cards made up in it. In its `rate` a made-up screen gets another refresh rate, and gives the pace again
    once the program knows of it.
  - By hand, on a desktop: `RS_GL_BACKEND=vulkan build/linux/gl/vk_window_test pace full follow`. `pace` says how many
    frames a second there are, and how long after its beginning each is on the screen. `full` goes into full screen and
    back, and minimises the window. `follow` draws for `FOLLOW` seconds (20) while you move the window, cover it, or
    give it another screen, scale or workspace, and checks every tenth frame.
  - It runs on Mesa's software driver, with Vulkan's validation layer, whose every message is a failure. Both have to be
    installed (on Fedora `mesa-vulkan-drivers` and `vulkan-validation-layers`). To build it needs Vulkan's headers, the
    Vulkan Memory Allocator's and glslang's libraries (`vulkan-headers`, `VulkanMemoryAllocator-devel`,
    `glslang-devel`).
  - A PC's graphics card shows a right picture even where a pass was told to drop something that is needed. So the cases
    also run with `RS_VK_POISON=1`, which paints whatever is dropped: magenta, and a depth of 0.5.
  - `RS_VK_CARD=1` runs it on the graphics card too. A fault there can stop the desktop, so only what is clean on the
    software driver goes there.
  - `make -C linux glreplay` builds a program that draws a recording of a game's OpenGL calls again
    (`linux/gl/test/glreplay.c`). `RS_GL_BACKEND` chooses the renderer, so both draw the same frames and their pictures
    can be compared pixel by pixel. The recorder is on the Android port's branch. A recording holds the game's textures
    and shaders, so it stays on the PC it was made on.

    ```sh
    RS_GL_BACKEND=gl REPLAY_SEAMLESS=1 build/linux/gl/glreplay build/linux/libRSOpenGL.so FILE --out gl/f --every 500
    RS_GL_BACKEND=vulkan radv_disable_aniso_single_level=true \
      build/linux/gl/glreplay build/linux/libRSOpenGL.so FILE --out vulkan/f --every 500
    ```

    Each has a switch for what the two do differently by themselves:
    - `REPLAY_SEAMLESS=1`: Vulkan filters across the edges of a cube map (the frets' reflections), which desktop OpenGL
      does only when asked.
    - `radv_disable_aniso_single_level=true`, on AMD's cards: Mesa's OpenGL filters a texture with one level without
      anisotropy there, whatever the game asks for. Its Vulkan does as it is asked. Without the switch, 0.5 to 0.8% of
      the pixels of the Mac game's note highway differ by more than 2 of 255, and with it at most 0.03%.

    `--win N` draws only the last N frames before each picture, and `--draw-from N` nothing before frame N, for a slow
    driver. `--from A --to B --finish` times those frames. Time OpenGL as the games run it: with Mesa's own thread for
    the calls, which AMD's driver has unless `mesa_glthread=false` turns it off. `--memory` gives each buffer's data
    from the program's own memory, as Learn & Play has it, and leaves the writing into it out of the times.

    `--times FILE` writes down every frame's times. With `--fps 60 --finish` that shows the hitches: `--fps` keeps the
    frames as far apart as in play, so the renderer's helper threads have the time they have there. Name two empty
    folders in `MESA_SHADER_CACHE_DIR` and `RS_METAL_CACHE_DIR` for a first play, and run it again for a second.
- **Learn & Play's D3D9 layer** (new in 1.24.0): `make -C linux check-d3d9`. It is the layer's host test
  (`win-x86/test/d3d9_test.c`), as `lp.d3d9` runs it on the Mac
  ([Windows testing](../windows/TESTING.md#tests-in-the-repository)), built with the pieces of the Win32 layer and the
  runtime it links. It runs on the renderer's OpenGL backend with every call checked for an OpenGL error, and again with
  anti-aliasing on (`RS_METAL_MSAA=4`): the same exact pixels, and an edge that is smooth only then. It runs twice more
  with the rules for a tile-based chip (`RS_GL_TILES=1` and `poison`, not released), and once with the vertices copied
  as on a Raspberry Pi 5, without waiting for the GPU (`LP_D3D9_UNSYNC=1`, not released). In each run anti-aliasing is
  also changed in play, before and after a Reset to another size, while the back buffer is never cleared whole (not
  released). It draws as `check-gl` does, on a GPU or Mesa's software renderer (`LIBGL_ALWAYS_SOFTWARE=1`), with no
  display.
- **Vorbis** (not released): `make -C linux check-vorbis`, also in `check`. It decodes sounds made up on the spot, whose
  sum is the same on both processors. With the image and `RS_GAME_DIR=` the game's folder, it also compares some of the
  game's own sounds with its own decoder ([Vorbis](#vorbis)).
- **Kiss FFT** (not released): `make -C linux check-kissfft`, also in `check`: there and back, and with the image
  against the Mac game's own copy, at each size from 64 to 16,384.
- **The videos' library** (not released): `make -C linux check-bink check-lp-bink`, also in `check`. They decode videos
  made up on the spot, one of them cut short, and compare every picture's hash with the one RAD's library gave: 14 by
  the Mac game's functions, with vectors that point outside the picture, alpha and the newer form KB2j among them, and
  nine by Learn & Play's ([Windows testing](../windows/TESTING.md#tests-in-the-repository)).
- **Learn & Play's C runtime** (not released): `make -C linux check-lp-crt`, also in `check`. It asks it for what the
  game asks, and compares each answer with the one Microsoft's gave ([Windows
  testing](../windows/TESTING.md#tests-in-the-repository)). With `LP_CRT=FILE` it asks Wine's too, which
  `win-x86/crt/wine/make.sh` makes. The AppImage's own container has no clang on x86-64, so the C++ half of the test is
  left out there. Run it where there is one.
- **Learn & Play's native drawing**: `win-x86/test/draw_compare.sh BUILD LINUX OUT`, by hand, as it takes an install's
  build of the game ([Windows testing](../windows/TESTING.md#tests-in-the-repository)). It draws nothing and needs no
  graphics card, so the arm64 one runs under qemu-user too.
- **Learn & Play's audio layer** (new in 1.24.0): `make -C linux check-lp-audio`, also in `check`. It is the layer's test
  (`win-x86/shims/audio/tests/test_audio.c`) on its Linux host (`linux/lp/lp_audio.c`).
  - It runs first with no sound system: the output on the layer's clock, and a 44.1 kHz render refused.
  - Then it runs four times on a made-up one (`linux/lp/test/made_up_backend.c`: the cable, a four-channel interface, a
    microphone and a virtual input): with the inputs as they come, and handed over on the output's thread, each without
    and with `RS_AUDIO_ONE_CALLBACK=1` (not released).
  - The shared test covers the endpoints, render, capture, waveIn and `si_io`.
  - Then come the list's order and game names, the tone through each input, the settings' gain once, the cable's control
    and another input's level with calibration's mark, 1024-frame input pieces with none dropped, the output's frames a
    call, and starts and stops.
  - A shared stream is filled as PortAudio fills the game's, from a thread that sleeps and looks for room. With
    `RS_AUDIO_WAKE` its pieces come evenly, one look a piece (not released).
  - How much sooner the sound leaves after its mixing than the Mac game's (`lp_audio_notes_early`; not released): for
    pieces of 128 and 256 frames, and with the audio engine setting at 1. And how far ahead of the output a stream says
    it is, once the output has taken sound without playing it, as one does that ran dry.
  - With `RS_AUDIO_ONE_CALLBACK=1` a stream gets its event once a request, has the room of one piece then and none
    otherwise, and what it writes goes out with that request. A game that is late again and again has a piece ready from
    then on.
  - 3 x 256 and 1024 frames are asked at once with no underrun (and many with `RS_AUDIO_ONE_CALLBACK=0`). The graph runs
    for an input alone. The cable is pulled out and put back while its stream runs.

  `test_audio --system` runs the shared test on the desktop's sound system. It plays a tone; `--system --list` lists the
  devices alone.
- **Learn & Play's window size as its resolution** (not released): `make -C linux check-lp-resize`, also in `check` and
  `lp-check` (`linux/lp/test/lp_resize_test.c`). It has no game: the test stands in for the calls into it. A size asked
  for while the engine doesn't find its shader caches waits, and is applied once they are there
  ([Windows design](../windows/DESIGN.md#screen-and-window)).
- **Adv Display Settings' rows**: `make -C linux check-lp-menu`, also in `check` and `lp-check`. It takes the native
  half's list of RS Re-ARMed's rows on Linux (`menu_options_common.c`, as the built-in fix is compiled for
  Learn & Play's program; `linux/lp/test/lp_menu_list.c`), for Learn & Play (new in 1.24.0) and the Mac game. Each must
  be the same rows in the same order as the overlay's (`cache_overlay.py`: `LP_LINUX_MENU_OPTIONS`,
  `LINUX_MENU_OPTIONS`).
- **Import table**: `python3 linux/test_import_census.py` (ctest `linux.imports`). It checks:
  - the census, on a made-up Mach-O, and the table's form
  - with the image, that `linux/darwin-imports.tsv` names exactly its imports.
    `python3 linux/import_census.py --check` does that part by itself.
  - that what [DESIGN.md](DESIGN.md) and `linux/README.md` say matches the tables. DESIGN.md's parts are its Overview,
    with its drawing of the process, and its Per-game tables. The facts checked are the imports by class and library;
    the hook points, mid points, breakpoints and edits of `patch-sites.tsv` and `patch-edits.tsv`; the overrides the
    Makefile takes from `tools/targets/names`; and the built-in fixes' mid points. It doesn't check the image's 3,487
    initializers, or the 49 imports of RAD's Bink library.
- **First run**: `python3 linux/test_first_run.py` (ctest `linux.first_run`). The game's code runs untranslated in the
  Python process: a made-up image's initializer and its counted import, and an unanswered import named. With the
  image, its 3,487 initializers. On arm64, only its tables.
- **Loader**: `python3 linux/test_loader.py` (ctest `linux.loader`).
  - On any machine: the C table made from the import table; the mid points' and the edits' tables as the build takes
    them; `latency_test.py`'s reading of a recording; and that the layer answers only what the table gives it.
  - On x86-64 Linux with `make` and a C compiler: the build into a folder of its own, with no warning; `check`'s
    layer, call and patch tests and the Steam library's; and a made-up image (an initializer's import counted,
    `--bind-only`, an unanswered import named, a file that is no image refused). With the image, its initializers and
    their counts. With `RS_GAME_DIR`, the game's start (`--boot`).
  - Where `pkg-config` finds SDL 3, EGL and OpenGL: `check-gl`. With `RS_GAME_DIR`, the game runs with no display:
    - its first screens
    - a fixed frame rate, with the window's switches
    - a mod from the mods folder: its hook, its edit group, and its drawing read back through the overlay API. A mid
      point's hook asked for after its constructor is refused. The game's code is read and run only, and a constant
      among it is written as the game runs.
    - every edit and mid point of the tables put in
    - Enter on the title screen leading to the profiles, past the sign-in, with the intro skip
- **Downloads**: `python3 linux/test_downloads.py` (ctest `linux.downloads`). What the build scripts fetch: the sources
  of zlib-ng, libpng, libjpeg-turbo and FFmpeg, and of Wine for the one to compare with. A file that isn't the one
  expected is refused with its address and asked for again at the next run, and a right one isn't fetched twice. A
  stand-in for curl answers, with no network.
- **Setup**: `python3 linux/install/test_rs_install.py` (ctest `linux.install`). See
  [Installer tests](#installer-tests).
- **Installer's settings**: `python3 linux/install/test_rs_settings.py` (ctest `linux.settings`). See
  [Installer tests](#installer-tests).
- **Third-party mods in the installer**: `python3 linux/install/test_rs_mods.py` (ctest `linux.mods`). See
  [Installer tests](#installer-tests).
- **Learn & Play's build driver** (new in 1.24.0): `python3 linux/install/test_lp_build_linux.py` (ctest
  `linux.lp_build`). See [Installer tests](#installer-tests).
- **The Mac game's arm64 build driver** (new in 1.24.0): `python3 linux/install/test_mac_build_linux.py` (ctest
  `linux.mac_build`). See [Installer tests](#installer-tests).
- **Title logo**: `python3 tools/loadscreen/test_logo.py` (ctest `loadscreen.logo`). It puts the tag on a made-up
  texture with the standard library alone, as the Linux setup does. Where Pillow, numpy and the Mac's font are, it
  checks `tag.png` against what `rearmed.py` draws.
- **The cable's delay measure**: `python3 tools/latency/test_loop_test.py`. It checks `tools/latency/loop_test.py`'s
  reading of made-up recordings ([Measured runs](#measured-runs)).

The network guard's test is in `make -C linux check` alone.

`make -C linux check` also runs the setup's tests, the import table's and the first run's, with the build system's
Python. In the AppImage's build that is Ubuntu 22.04's 3.10, the oldest Python the setup has to start with on a player's
system. `check` leaves out `test_loader.py`, which builds and runs `check`'s programs itself.

Two of the shared tests in the Mac's CTest run have Linux cases:

- `play-native.cache_overlay` has the Linux menu's list of options: no renderer's choice, and only those of Metal's
  rows that the Linux build has.
- `play-native.gamefiles` has the account Steam last signed in, as Steam for Linux keeps no ticket.

**Learn & Play's other tests** that need no game build pass on x86-64 Linux too (new in 1.24.0), with `CC=gcc` or
`CC=clang` (and `CXX=` for the Steam face). They are the Win32 layer's kernel32 and input tests, the Steam face's and
the online layer's ([Windows testing](../windows/TESTING.md#tests-in-the-repository) says what each checks), and the
recompiler's ([below](#learn--plays-recompiler-tests)):

```sh
make -C win-x86/shims/tests test OUT=DIR CC=gcc     # kernel32's waits and files, the input (test_close under ASan)
make -C win-x86/shims/steam test OUT=DIR CC=gcc CXX=g++
make -C win-x86/online test OUT=DIR CC=gcc
```

Learn & Play's installer tests (`python3 -m unittest discover -s win-x86/install -p 'test_*.py'`) pass on Linux. There
`lp_install.py` reads the redistributables' cabinets with `win-x86/install/cab.py`, as GNU tar can't (the Mac's `bsdtar`
can).

`python3 linux/lp_audio_test.py` (`--backend`, `--cable`, `--keep`) measures the audio layer's own delay between two
made-up PipeWire devices. The input is played straight to the output (`test_audio --system loop`), with nothing aloud.
On the Bazzite PC (2026-12-18): 8.0 ms with PipeWire (5.3 ms with `--cable`), 21.3 ms with PulseAudio.

### The recompiler

Not applicable on x86-64 to the Mac game: nothing of it is translated, and its own code runs. The recompiler's tests are
in [its README](../recompiler/README.md#tests).

On arm64 Linux the Mac game is translated as the Mac does it
(new in 1.24.0, [ARM64.md](ARM64.md#where-the-mac-game-stands)). The arm64 AppImage's build runs the checks that need no
game, and so does the Tests workflow's job `Linux (arm64)` ([On GitHub](#on-github)). Those with the game are run by
hand, in one of two places:

- on an arm64 PC
- on an x86-64 one with `EMULATED=1`, a cross compiler (clang `--target=aarch64-linux-gnu` with an Ubuntu 22.04 arm64
  sysroot, the sysroot's SDL 3) and qemu-user in binfmt_misc (`QEMU_LD_PREFIX=` the sysroot)

```sh
make -C linux all gl mac check IMAGE=IMG   # the runtime (rt64_test), the program with no game (mac-check), and more
"$PY" -I linux/install/mac_build_linux.py build --image IMG --bink LIB --host build/linux/mac-game --work WORK --py "$PY"
make -C linux mac-init-check MAC_BUILD=WORK IMAGE=IMG   # the game's program: its imports and initializers
```

- **LIB** is the game's `libBink2Macx64.dylib`. A home's `image/` has it, beside IMG. `--bink` is for comparing with it
  ([The game's videos](#the-games-videos)), and can be left out.
- **IMG and WORK** are absolute paths. `make -C linux` reads a relative one from `linux/`, the driver from where it
  runs.
- **`$CC`** is the compiler for arm64 (`-fsigned-char` is added), **`$NM`** an `nm` for its objects, and **`$PY`** a
  Python with capstone. The thunks' prototypes need a clang.
- **WORK** holds the generated C and all made from it, the player's own game: keep it out of the tree.
- **The build** took 636 s at `-j8` on the x86-64 PC ([ARM64.md](ARM64.md#where-the-mac-game-stands)). `--from thunks`
  and `--from link` redo only the end.
- **Under qemu-user** the system-call filter can't be set, so no mod is loaded.

Two things to know about a sysroot unpacked from a container image:

- It may have an empty `/etc/hosts`, which qemu-user reads in the system's place. Give it `127.0.0.1 localhost`, or the
  network guard's test fails its two lookups of loopback.
- Its links may be absolute (`libm.so` to `/lib/...`), which the linker can't follow from outside it. It then takes the
  static `libm.a`, and a library linked with `-lm` carries its own copy. The program exports its names (`-rdynamic`), so
  it gives its copy to every library in the process in the system's place. Make the links relative (`libm.so` to
  `libm.so.6`, beside it). `mac-check` and `mac-init-check` fail a program that doesn't load `libm.so.6` or has libm's
  functions of its own, and `mac-check` the project's libraries with them.

Built on an x86-64 PC, the checks run on an arm64 one when copied there:

- `WORK/out` (the program with its libraries beside it, SDL 3's too) and the image
- the test programs `make check` built in `OUT` (`layer_test`, `vector_test`, `rt64_test`, `netguard_test` with
  `test/netguard_test.so`)
- mac-check's program (`OUT/mac/check`, with SDL 3's library from `WORK/out`)

Each runs as the Makefile runs it, the programs in a home of their own (`RS_NATIVE_HOME=DIR RS_LOAD_MODS=0`). The
report's lines are compared with `linux/mac/test/imports.expected`. So they ran on an Apple M1 with Fedora Asahi Remix,
with the filter set ([ARM64.md](ARM64.md#where-the-mac-game-stands)).

#### Vorbis

`linux/vorbis_test.py` takes sounds out of the game's archives, its sound banks and, with `--songs FOLDER`, custom
songs. `linux/test/vorbis_test.c` decodes each with the decoder both games share. On x86-64 it also calls the game's own
code where it is in the image, with places in the sound moved to at random. Every sample and every answer has to be the
same:

```sh
python3 linux/vorbis_test.py --image IMAGE --game GAME --test build/linux/vorbis_test [--songs FOLDER] [--every N]
```

- On arm64, `--other` names x86-64's `vorbis_test`, and the two programs' sums are compared.
- `vorbis_test damage N` decodes N damaged sounds, for a build with the sanitizers: `gcc -fsanitize=address,undefined
  -ffp-contract=off -Ishims/game/include -Ibuild/linux/target linux/test/vorbis_test.c shims/game/src/ak_vorbis.c -lm`.

What it gave on x86-64 (2026-12-24): not a sample differs, in 31,300 of the game's own sounds (3.7 billion frames), and in
the 4,490 sounds of 2,242 songs' archives (31 billion). On arm64, under qemu-user, 128 of the game's sounds have x86-64's
sums. Learn & Play's own decoder, translated, was called the same way for 117 sounds of 60 songs: the same samples too.
28,000 damaged sounds gave the sanitizers nothing.

#### The game's videos

`rs-rearmed --video FILE` decodes one of the game's Bink videos and prints a hash of each frame and of its sound. It
uses the library that plays them, `libRSBink.so`; with `RS_NATIVE_BINK=0`, the game's own, RAD's. `linux/video_test.py`
runs both and compares every frame's picture and every sample of the sound:

```sh
python3 linux/video_test.py --image IMG --game GAME --program build/linux/rs-rearmed --rad build/linux/rs-rearmed
```

- GAME is the player's game folder or its copy: `video.psarc` and `etudes.psarc` have 394 videos. Each is extracted to a
  temporary folder and deleted after. RAD's library (`libBink2Macx64.dylib`, from the Mac game's
  `Rocksmith2014.app/Contents/MacOS/`) has to be beside IMG. Without one of these, it says which is missing and skips.
- It decodes all of them, each read whole first. `--every N` takes each Nth, `--match TEXT` those with TEXT in their
  names, `--jobs N` runs N at a time. `--stream` plays them as the game plays most, at the video's pace.
- The pictures have to be the same. A sample of the sound may be 1 off, and how many are is said.
- **arm64**: `--program` is the arm64 one, on such a PC or through qemu-user. An arm64 PC can't run RAD's code. So run
  `--rad` once on the x86-64 PC with `--lines DIR` and no `--program`, copy DIR (it has numbers only), and give
  `--lines DIR` in its place there. `--native-too` compares with `libRSBink.so` on x86-64 instead, the sound to the bit.
- `--translated` tests RAD's library translated for arm64, in a program built with it (`RS_BUILD_BINK=1`).
- `make -C linux mac-video-check MAC_BUILD=WORK IMAGE=IMG RS_GAME_DIR=GAME RAD=PROGRAM` runs it on every 80th
  (`VIDEO_EVERY`, `VIDEO_MATCH`; `VIDEO_LINES=DIR` in the place of `RAD`).

What it gave: [ARM64.md](ARM64.md#video-bink), and on x86-64 394 of 394 (2026-12-24).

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

The game runs on arm64 as an [unattended run](#unattended-runs) does, with a copy of the game folder and saves in the
home. Give `--picture` a whole path: a relative one isn't saved.

**To the tuner, on the M1** (2026-12-20, a profile in the saves, no mods). These are the keys of
[the tuner's route](#unattended-runs): `--keys 1300:return,1800:return,2700:return,3300:return,3900:return`. They reach
the main menu by frame 2100, LEARN A SONG's list (Walk This Way first), its page, and the tuner by 4200, as on x86-64
with the same saves.

With those saves the tuner says the cable is unplugged, there and on x86-64. It does so with the made-up cable below and
a tone played into it too. So `4500:delete,4800:delete` don't pass it. The profile's input is DIRECT CONNECT, with no
input (Path/Input's "CURRENT INPUT: None"). [Into a song](#into-a-song-on-the-m1) sets it to the cable.

**A song without any input** (2026-12-24, x86-64, the same saves): at the main menu Ctrl, Up four times, Down (INPUT),
Left to DISCONNECTED, Esc. Return on the notice "Disconnected Mode". Then Learn a Song, its first song and Play Song,
Return each, and Return at "Tune up!". The song plays, with no notes judged. The pause menu's Exit is five Downs away,
the greyed rows included. Lessons and Guitarcade aren't offered in that mode.

**With rearmed-mods** in the home's `mods/` (`RS_LOAD_MODS=1`, `RS_MODS_LOG=1` for its lines) and the saves'
`RSMods.ini`. Its Autoload Last Used Profile presses Enter through the profiles itself. The keys
`--keys 1300:return,2398:5,2700:return,3300:return,3900:return` reach, there and on x86-64:

- LEARN A SONG's list by 1400
- Control Game Volume's text at 2400 (the 5 key)
- the song's page and the tuner

`LIBGL_ALWAYS_SOFTWARE=1` draws with Mesa's llvmpipe there, to tell the GPU's doing from the game's.

**For sound without touching the desktop's**, use a PipeWire of the run's own:

1. Run `pipewire` and `wireplumber` under `dbus-run-session`, with `XDG_RUNTIME_DIR`, `XDG_CONFIG_HOME`,
   `XDG_STATE_HOME` and `XDG_DATA_HOME` in a folder of their own.
2. Disable WirePlumber's `monitor.alsa`, `monitor.alsa-midi`, `monitor.bluez`, `monitor.bluez-midi`, `monitor.v4l2` and
   `monitor.libcamera`.
3. Make a null sink and the made-up cable of [Unattended runs](#unattended-runs) in it.
4. Start the game with that `XDG_RUNTIME_DIR`, `RS_AUDIO_BACKEND=pipewire`, `RS_AUDIO_OUTPUT_NODE` and
   `RS_AUDIO_ONLY_INPUT`.

#### Into a song on the M1

Run on 2026-12-20, on the M1 and on x86-64 with the same saves and keys: no mods, offscreen, 1280x720
(`RS_FULLSCREEN=0`), `RS_AUDIO_LOG=1`. The sound is the private PipeWire above, with its null sink as the output and the
made-up cable as the one input.

The tones go into the cable's sink through this command. A script writes them. It reads the run's latest picture
(`--picture-every 25`) and chooses what to play:

```sh
pw-cat --playback --raw --format s16 --rate 48000 --channels 1 --target FEED -
```

The keys, from saves whose profile has never been given an input:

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

- **The next runs.** The saves then keep the cable and the calibration. From them,
  `--keys 1300:return,1800:return,2400:return,3000:return,3600:return` reach the tuner by 3700, and the song by about
  7100 on x86-64 and 8400 on the M1 (from 3900 tuned as above). The whole route was run through calibration to the tuner
  on both. The songs were reached by these shorter runs, from the saves it left.
- **The tone.** A pure sine reads 16 cents sharp at 82.41 Hz and is never taken. A tone with harmonics is.
- **Reading the pictures.** The script told calibration's heading apart by the count of bright pixels in rows 222 to 262
  right of x=640 (MUTE THE STRINGS! from x=686). It told the lit peg by the commonest saturated hue around the
  headstock. Both move with the picture's size.
- **The pipe's size.** With this feed the tuner and calibration took longer on the M1: calibration 700 frames more, the
  tuning 1,100, and the song 1,300 frames later from the calibrated saves. A pipe holds 16 pages: 256 KB on the M1's
  16 KB pages, against 64 KB on 4 KB pages. So each tone change reached the game about 2.5 s later. To make the feed
  equal, give the pipe into `pw-cat` the same size on both, 65,536 bytes (`fcntl(fd, F_SETPIPE_SZ, 65536)`; a smaller
  size is rounded up to a page).
- **Over SSH**, RTKit refuses the run its real-time thread (`[audio] org.freedesktop.RealtimeKit1 ... AccessDenied`,
  `Wwise thread: not made real-time`).

What the runs gave: [ARM64.md](ARM64.md#where-the-mac-game-stands).

#### Learn & Play's recompiler tests

Learn & Play on Linux (new in 1.24.0) is translated. The recompiler's tests that need no game pass on x86-64 Linux with
gcc or clang (`CC`) and a Python with Capstone and Unicorn (`$PY`), as on the Mac
([Windows testing](../windows/TESTING.md#the-recompiler)). The Mac game's tables, which the recompiler reads with no
`objdump` off the Mac, have their own test, with any Python (`RC_IMAGE` for its part on the image):

```sh
python3 tools/ws7/vtables/test_macho.py
make -C tools/ws7/recomp/test/hooks test OUT=DIR CC=gcc   # hook points and mods, both runtimes; the mods are .so files
cd tools/ws7/recomp
CC=gcc UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.handcases --out DIR
CC=gcc UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.innercases --out DIR
CC=gcc UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.spillcases --out DIR
CC=gcc UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.x87cases --out DIR
CC=gcc python3 -m test.x86.ssecases --out DIR              # the SSE helpers against the processor's instructions
CC=gcc "$PY" -m test.x86.dropcases --out DIR     # what the translation leaves out, and test.x64.dropcases the Mac game's
CC=gcc UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.difftest IMAGE.dll --out DIR --cases 6 --jobs 4
```

- The hook tests leave out `test_fftsetup` (Accelerate's).
- With gcc, the hook tests and the runners compile the runtime's `rc_hook.c` and `rc_mid.c` at `-O0`, as
  `linux/Makefile` does. Optimizing, gcc takes the value of their weak one-element tables, which a test's own table
  replaces.
- The differential test ran on Wine's 32-bit DLLs (Proton's `i386-windows`). `kernelbase.dll` (`--sample 1500`) and
  `msvcrt.dll` show no mismatch.
- `ucrtbase.dll` shows 9 in 7 functions, with either compiler and on the Mac too. Each is Unicorn, not the translation,
  and not yet counted as `reference_limit`:
  - seven are a 64-bit `fisttp` of a value out of range. The hardware stores 0x8000000000000000, Unicorn
    0x7fffffffffffffff.
  - one is a `divsd` of two NaNs of opposite signs. SSE gives the first, Unicorn the positive one.
  - one is a piece entered between functions with a frame it doesn't own, whose `ret` the translation refuses.

#### The patch tables

The x86-64 build takes the recompiler's reading of the game. `linux/check_patch_sites.py` reads the function of each
hook point, mid point and longer edit with the recompiler's disassembler and discovery. The target's edits and mid
points go in, so an edit's branches and a mid point's continuations count. It then checks `linux/patch-sites.tsv` and
`linux/patch-edits.tsv`: where a 5-byte jump can be written, and where a breakpoint has to be. The build makes its
tables from them (`linux/gen_mids.py`, `linux/gen_edits.py`).

It needs the decrypted image and a Python with capstone (`$PY` below). That is the build's venv
(`build/venv/bin/python`, made as in
[step 2 of the Mac's manual build](../mac/details/INSTALL.md#2-python-environment)), or any Python with
`capstone>=5,<6`.

```sh
"$PY" linux/check_patch_sites.py            # the tables against the image
"$PY" linux/check_patch_sites.py --write    # written again from the image; read the difference
```

**When `tools/targets/mac-x64` changes** (hook points, mid points or edits new or moved):

1. Check the tables, and write them again.
2. Run `make -C linux check`.
3. Run `test_loader.py` with `RS_GAME_DIR`. It puts every edit and every mid point of the tables into the game.

A site the tool marks `no` gets a breakpoint. That works, but costs a signal each time it is reached. 1.21.0's merge
made the tables again: 186 sites, five by a breakpoint, 153 longer edits. 1.22.0's brought 13 new hook and mid points
([LOG.md](LOG.md)).

When Steam updates the Mac game, `python3 linux/import_census.py --check` says whether its imports changed.

### On GitHub

The **Tests** workflow (`.github/workflows/tests.yml`) runs on every push to a branch and every pull request. Its job
`Linux` runs on GitHub's Ubuntu 24.04, where the commit has `linux/Makefile`. It:

- runs `linux/install/container-build.sh` with Docker. That builds the image of `linux/install/Containerfile`, and runs
  `make all gl check appimage` in a container of Ubuntu 22.04 ([Release checks](#release-checks)). This builds the
  program, the renderer's and Cg's libraries and the AppImage, and runs `check`'s C tests and its Python tests on that
  system's Python 3.10.
- runs the `linux` suite of `tools/release/check.py` on the runner's own system, with its Python and C compiler and no
  SDL 3. The installer's window (`test_rs_gui.py`) runs with its GTK 3 under `xvfb-run`. `test_loader.py` builds the
  program into a folder of its own with no warning, and runs `check`'s programs. There they are built with
  `_FORTIFY_SOURCE=3`, which Ubuntu 24.04's gcc sets unasked. That is glibc's checks of buffer sizes, which the
  container's gcc makes at a lower level.
- checks that the AppImage's program and libraries ask for no newer C library than Ubuntu 22.04's, glibc 2.35.
- keeps the AppImage for a week as the artifact `linux-appimage`, for trying the change.

The job `Linux (arm64)` does the same for the arm64 AppImage (`container-build.sh aarch64`, the artifact
`linux-appimage-aarch64`) on GitHub's arm64 Ubuntu 24.04, without the `linux` suite. arm64's `make check` has Learn &
Play's checks and, of the Mac game's, those that need no game ([The recompiler](#the-recompiler)).

That is Linux's build of [Release checks](#release-checks) for the commit, which `check.py` on a Mac names as owed.
Where the commit has no Linux edition, the job says so and passes. Its job `Mac` runs `check.py --all` on GitHub's
Mac, this edition's `linux` suite among them, and there what needs x86-64 Linux skips
([Mac testing](../mac/TESTING.md#on-github)). When GitHub had no Mac for that job, the **Restart Mac** workflow restarts
it, as that page says.

What it leaves out:

- the game. No image and no game folder are there. So `check` says the game's initializers and the zlib and AES
  against the game's weren't run, and `test_loader.py`'s cases with the image or the game skip.
- `check_patch_sites.py`, which no suite runs
- `check-gl`, which draws
- the AppImage's start
- Linux's run of a release, an [unattended run](#unattended-runs) on a Linux PC
- on arm64, a build of the game and the checks of it too

To require the checks before a merge, the repository's owner adds a ruleset (or branch protection) on `main` that
requires the status checks `Mac` and `Linux`. More on them
in [Mac testing](../mac/TESTING.md#on-github).

## Installer tests

The setup and the start (`linux/install/rs_install.py`) have unit tests, and so do the settings page's lists and files
(`linux/install/rs_settings.py`). They run on made-up Steam folders and a made-up game. Nothing in them asks the real
Steam for anything, and they run on any machine. From `linux/install`:

```sh
cd linux/install && python3 -m unittest test_rs_install test_rs_settings test_rs_mods test_lp_build_linux \
    test_rs_lp test_mac_build_linux test_rs_mac test_rs_shaders test_rs_cards
GDK_BACKEND=x11 xvfb-run -a python3 test_rs_gui.py   # the installer's window: needs GTK 3 for Python
```

- **`test_rs_install.py`** (ctest `linux.install`) checks:
  - where Steam's downloads are
  - the Mac's install tools with Linux's answers, and no step worded for the Mac app
  - the DLC list from Steam's caches, and the ticket's precedence
  - a setup from a folder, and from Steam's download with the DLC depots' archives
  - the offline keys in `Rocksmith.ini`
  - the saves seeded without the stored sign-in
  - one game at a time
  - the progress window's lines
  - the newest release asked for: a test's answer through `RS_UPDATE_URL`, GitHub's stood in for, a page that isn't
    the project's, an answer too large or not 200, and versions compared number by number
  - the AppImage replaced with a newer one, with a key made for the test: a good signature; another key's, a garbled or
    an empty one, and a changed file, none of which is ever run; another version than the release says; a download cut
    off; a folder that can't be written to; and the public key the Mac installer's

  It takes `DISPLAY`, `WAYLAND_DISPLAY`, `XDG_DATA_HOME` and every `RS_` and `LP_` variable out of its environment. So
  when it is started without a terminal (by `systemd-run`, or from an editor), it opens no zenity dialog and no
  installer window. The tests that want a window have a stand-in for zenity.
- **`test_rs_lp.py`** (ctest `linux.lp-setup`) runs Learn & Play's setup and start (new in 1.24.0) on a made-up Windows
  game, and made-up Microsoft packages for the setups that want any. The seed's unpacking and the build driver are stood
  in for (`lp_driver.py`). It checks:
  - the install in `learn-play/`, and the menu entry
  - the console command when nothing may be downloaded
  - another build of the game, no seed, no room, and a failed build
  - a refresh, the start's environment and saves, and a relink, also for another C runtime
  - the build's Python, from pinned wheels

  `win-x86/install/test_cab.py` (ctest `win-x86.cab`) checks the cabinet reader on LZX streams of its own making.
- **`test_rs_settings.py`** (ctest `linux.settings`) checks:
  - the page's built-in mods and options against the Mac installer's lists in
    `tools/installer/RSReARMedInstaller.swift`: keys, titles, order and defaults. This is skipped where that source
    isn't there, as in a packaged build.
  - the values an option takes
  - `settings.env` and `options.env`, read and written as the launchers have them
- **`test_lp_build_linux.py`** (ctest `linux.lp_build`; new in 1.24.0) checks Learn & Play's build driver, with no game
  and no compile:
  - the copy of the build's tools, and which runtime headers it has after an update
  - the compiler's choice: `$LP_CC`, clang, gcc, the recorded one, and the pinned clang with the sysroot. Without a
    sysroot there is no download.
  - the pinned clang's download, from a small archive the test makes: a partial one finished, another file refused
  - the link's command, and a part gcc fails on compiled again at -O1
  - the places for the build's commands by the free memory, more of them once more is free, and `RS_BUILD_FAST=0`
  - the cleaning that keeps what a relink takes, and the relink as the link alone, with its exits 3 and 4
  - a stopped build stopping what it started

  On x86-64 Linux the system's compiler is tried on the probe.
- **`test_mac_build_linux.py`** (ctest `linux.mac_build`; new in 1.24.0) checks the Mac game's arm64 build driver, with
  stand-ins for its tools:
  - the skip list, in the override modules' order
  - the dropped functions still called, read by their ELF names until none is. A list that never settles stops the
    build.
  - `-fsigned-char` and the AST's target given to the compiler, and a compiler for another machine refused
  - a failed step named with its log, and `--from link`
  - an x86-64 `mac-host.o` and a build folder with a space, both refused
  - the build's options in the relink's key
  - no compiler, said with what to install, and the command line
  - the game's own video library, when it is asked for: its stages and keys, a home without it that gets it with the
    game's archive kept, one that loses it again, a missing or refused library, and the relink with it
- **`test_rs_mac.py`** (new in 1.24.0) runs the Mac game's setup and start on arm64, on a made-up game with the build
  driver stood in for (`mac_driver.py`). It checks:
  - the program and its libraries installed beside the image, and what the setup says
  - no compiler, or a build folder with a space, said before Steam is asked
  - no room, and a failed or stopped build
  - a build folder given once and kept, its files deleted after the install, and the copy in a folder elsewhere
    (`rs_places.py`; Learn & Play's in `test_rs_lp.py`, with what is the player's own left alone)
  - the relink after an update and its log, only the libraries copied when they alone changed, and a relink that fails
    or calls for a build
  - an AppImage without the program's part, and which game the commands and the start take
- **`test_rs_mods.py`** (ctest `linux.mods`) checks the third-party mods on made-up releases, with keys of its own and
  shell scripts for the mods' AppImages: installs, updates, what stays, and what is refused (a wrong signature, a changed
  download, a running game, a game too old). Also a mod the game starts without, what the start says of it, and Remove. It needs OpenSSL 3, and skips without it. The Mac's is
  `tools/installer/test_mods.sh`.
- **`test_rs_shaders.py`** (ctest `linux.shaders`; the Vulkan renderer's, not released) checks when a start takes the
  games' shaders out of the game's files, the file it makes of them, and that a start never fails by it. The steps that
  read a game are made up. It also checks the list of pipelines built into the renderer, and
  `linux/record_pipelines.py`.
- **`test_rs_cards.py`** (ctest `linux.cards`) checks the graphics cards' list and names, and what a start sets up for
  the chosen one, with made-up cards: NVIDIA's driver and Mesa's, two alike, a card that was taken out, and an OpenGL
  that doesn't start. `python3 linux/install/rs_cards.py` lists this PC's.
- **`test_rs_gui.py`** (not in ctest) builds the installer's window for real in a made-up home. It checks the page of
  each game, what it writes and where, the renderer's and the graphics card's rows, the
  setup's steps as its output comes, the drop-down lists, and the third-party
  mods' page and offer. It skips without GTK 3 for Python or a display with a
  screen.

By hand, run the commands a player's setup runs, with a test home. These stand-ins keep the real Steam and the
player's folder out of it:

| Stand-in | What it does |
|---|---|
| `--home DIR` (or `RS_NATIVE_HOME`) | RS Re-ARMed's folder: everything the setup makes and a start writes goes there |
| `--steam DIR` (or `RS_STEAM_DIR`) | Steam's folder, and so which Steam (the system's, the Flatpak's or the snap's, by its place): it is started by its own program |
| `RS_STEAM_EXE=PROGRAM` | how Steam is started and handed a command (`+download_depot ...` on its command line, not through Steam's pipe), for every Steam; a script can stand in for it |
| `LP_STEAM_PROCESS=NAME` | the process that counts as Steam running |
| `RS_GAME_PROCESS=NAME` | the process that counts as the game running: a setup refuses while one runs, in any home |
| `RS_DLC_FETCH=0` | the account's DLC not asked of Steam |
| `RS_DLC_BATCH=1` | the DLC asked for one after another, as before, not 20 to a line |
| `setup --game DIR`, `--no-download`, `--no-dlc` | a game folder from elsewhere; nothing asked of Steam; the game without its DLC |
| `RS_NATIVE_SEED=0` | a start copies nothing of Steam's saves into `steam/`, for a prepared one |

Run on the Bazzite PC ([LOG.md](LOG.md), 2026-11-28): a full setup into a test folder. The game was found in Steam's
download, and 187 DLC were fetched through the running Steam in about eight minutes. The copy was cloned and the image
decrypted. Then the game was started from that folder to its profile screen.

Which Steam the setup took, and why, is in `installer.log`'s first lines and in `status`. They list each of the three
Steams: its folder, a library, when it was last used, whether it runs (its pipe is read), and its program.

Not tried:

- Steam installed as a Flatpak, or as Debian's own package. Ubuntu's own package set the game up on a Linux Mint 21.3
  PC.
- a copy of the game on a real second drive, and one unplugged while the game runs. A copy moved to another folder was
  started (2026-12-28), and the tests take one from place to place, with clones and without (`test_rs_lp.py`)

### The installer app

The Linux installer is a window of its own (`linux/install/rs_gui.py`, GTK 3 through PyGObject), modelled on the Mac
installer. The Mac app's screens, launch options and stand-ins
([Windows testing](../windows/TESTING.md#the-installer-app)) don't apply to this window. Its
automated test is `test_rs_gui.py` ([Installer tests](#installer-tests)). It also draws itself for a test with no person
at hand:

```sh
python3 linux/install/rs_install.py installer --home DIR                                    # the window
python3 linux/install/rs_install.py installer --home DIR --screenshot window.png            # drawn, saved as a PNG, closed
python3 linux/install/rs_install.py installer --home DIR --page settings --screenshot s.png # Settings and switches
python3 linux/install/rs_install.py installer --home DIR --run install --screenshot end.png # Install at once, the picture at its end
```

- `--page advanced` is the settings page with Advanced open.
- `--page info` is the settings page with the first option's information bubble open.
- `--page mods` is the third-party mods page. A picture of it asks nothing of the network.
- `--run refresh` is Refresh Game Files.
- The **Game** row is there with `LP_HOST_DIR` naming a folder with a `lp-host.o` in it, and `LP_SEED` any file. The
  window only looks whether they exist.

The window asks GitHub for the newest release when it opens. A picture (`--screenshot`) asks only `RS_UPDATE_URL`'s
answer. A test's answer is `RS_UPDATE_URL=file:///…/latest.json`: a release's JSON as GitHub's API gives it. With a
newer `tag_name`, its `html_url` and its `body`, the window offers it, and the title row shows **Version … is
available: get it**. With the AppImage and its `.sig` among its `assets` (`name`, `browser_download_url`), an AppImage
offers **Update Now**.

Tried on 2026-12-28 with two AppImages packed again with a test's public key and numbered 1.24.0 and 1.25.0: Update Now
replaced the first with the second, which opened. Signed with another key, it was refused, and the first stayed as it
was.

The window needs a display and GTK 3 for Python. Without them, `installer` says so, and says that `setup`, `refresh`
and `run` do the same from a terminal. Its work is `rs_install.py`'s own commands, run as a child with
`--progress-lines`.

**Third-party mods, with the real releases.** In a home of its own, with an empty `game/` for each game wanted:

```sh
export XDG_DATA_HOME=DIR    # the home is DIR/rs-rearmed, and the mods' apps and menu entries go under DIR too
mkdir -p DIR/rs-rearmed/game DIR/rs-rearmed/learn-play/game
python3 linux/install/rs_install.py mods --install rearmed-mods
python3 linux/install/rs_install.py mods --install rearmed-songbridge
python3 linux/install/rs_install.py mods        # each: "installed, the latest version"
```

Run on 2026-12-23 with rearmed-mods 0.23.1 and songbridge 0.5.1, in a container of Ubuntu 22.04 on arm64, with FUSE and
without, and through the page with its buttons. An x86-64 AppImage doesn't start in an emulated container (`Exec format
error`: see `linux/install/appimage.sh`), so x86-64 needs a PC.

Run on the Bazzite PC, under a display of its own ([LOG.md](LOG.md), 2026-11-28): an install into a test folder, to
"RS Re-ARMed is installed", and the settings page with the Mac's switches.

The box that suggests Steady latency for USB audio was checked on 2026-12-08. A script of the window's own calls ran
in the rs-dev container under `xvfb-run`. It had stand-ins for three things:

- the USB audio devices plugged in
- WirePlumber's version. The container has no `wireplumber`, and a script there that asks for it finds none.
- the rule

It checked: the box when the window opens, and at an install's end before the install's own box; Turn On; No Thanks;
no box once answered; and the settings page keeping No Thanks.

## Game runs

The game is tested in a home of its own, never the player's: `--home DIR` for `rs_install.py`, or `RS_NATIVE_HOME`
for the program started directly. A copy of a set-up home keeps its game files as clones on btrfs and XFS:
`cp -a --reflink=auto ~/.local/share/rs-rearmed DIR`, as `latency_test.py` makes its copy. Keep a copy of the test
home's `steam/`: a run that goes astray can change or delete the profile.

Before reporting a game bug, check whether the Mac game does the same, in the Mac edition or the original under
Rosetta. Some differences, such as glibc's locale or `printf` edge cases, don't show in a function's prototype.
Running the same session on both editions finds them.

```sh
# as a player's start does it: settings.env and options.env, the copy's steam.env, the offline keys in Rocksmith.ini,
# the saves seeded, the menu overlay, the title logo's link, the output in logs/last-run.log; the arguments after --
# go to rs-rearmed
RS_REARMED_BIN=$PWD/build/linux/rs-rearmed python3 linux/install/rs_install.py --home DIR run -- --frames 1500

# the program alone, on a set-up home's game and image: none of the above
RS_NATIVE_HOME=DIR build/linux/rs-rearmed --image DIR/image/Rocksmith2014_x64_decrypted --run DIR/game
```

- **`RS_REARMED_BIN`** sets which `rs-rearmed` the setup starts. It works for the tree's `rs_install.py` and for the
  AppImage's (`./RS_Re-ARMed-<version>-x86_64.AppImage run -- ARGS`). Without it, the tree's takes
  `build/linux/rs-rearmed`, and a packaged one takes its own. So the switch is for a build in another folder
  (`OUT=DIR`, `build/linux-release`), or for the AppImage's setup starting a build of the tree.

  The program finds its libraries beside it: `make -C linux all gl` builds what a run needs.
- **One game at a time.** `run` holds `logs/running.lock` of its home (Learn & Play's: of `learn-play/`) from its first
  step until the game ends. A second start in that home is refused ("… is already running, or still starting.").
  A setup and a refresh hold `logs/setup.lock` there, so a second one is refused too, and leaves the first one's
  `installer.log` as it is (not released).

### Unattended runs

The program plays its own script, with no input device, or takes its keys one at a time. What a run has:

- **No display**: `SDL_VIDEODRIVER=offscreen`, SDL's driver without a screen. The OpenGL context still comes through
  EGL. Nothing is shown, so pictures are the way to see the run.
  - With no display, the loop keeps 60 frames a second, so a frame number is a sixtieth of a second. `RS_FPS=N` sets
    another rate.
  - At full screen (`RS_FULLSCREEN=1`, which a home's `options.env` may have), the window takes the driver's display,
    1024x768. But its OpenGL surface keeps the window's first size, 1280x720. So the pictures are 1024x768, and their
    top 48 rows lie outside the surface: black, or whatever the memory held. The top 48 rows of the game's own picture
    are lost. A real display's surface follows its window.
  - For pictures to look at, use a window: `RS_FULLSCREEN=0`.
- **`--frames N`**: the run ends after N frames, with `[rs-rearmed] N frames` on stderr and exit status 0. A scripted
  run (`--frames` or `--size`) is a window of `--size WxH`, or 1280x720 without it, unless `RS_FULLSCREEN` forces a
  mode. Through `rs_install.py run`, the home's `options.env` can set that. A size below the window's least, 800x600, is
  made that, with a line in the log. Offscreen, a smaller window would be enlarged with its surface left as it was, and
  the game drawn into the pictures' bottom left corner.
- **`--keys FRAME:KEY,...`**: each key goes down at its frame and up four frames later.
  - The names: `return` (or `enter`), `escape`, `up`, `down`, `left`, `right`, `space`, `tab`, `backspace`, `delete`,
    `ctrl`, a letter `a` to `z`, and a digit `1` to `9`.
  - `ctrl` is Control, held while it is down: Path/Input at the main menu.
  - `delete` is the Mac's forward delete (keyfifo's `fwddelete`). It is Skip Tuner at a tuner, and on the profile list
    it deletes the profile. `backspace` is the Mac's Delete.
  - A name it doesn't know is skipped, with `[rs-rearmed] --keys: no key called NAME`. An entry without `FRAME:` ends
    the list. The list holds 256 at most.
  - The other keys carry no modifier. There is no `/` or `0`, so the song search (`/`) can't be reached from a script
    yet.
- **Keys one at a time** (not released), in either game, with a display or without: `tools/ws8/keyfifo` is the way to
  find a route, looking at the pictures in between. `tools/ws8/keyfifo/build.sh OUTDIR` builds `keyfifo.so` here, a mod.
  - Start the game with `RS_KEY_FIFO=FILE` and `RS_MODS_PATH=OUTDIR/keyfifo.so`. Then `echo "key return" > FILE`. The
    commands and the keys' names are [the Mac's](../mac/TESTING.md#unattended-runs): `fwddelete` is Skip Tuner, `esc`
    Escape, and `text` types a search. Shift and Control are `shift` and `ctrl` in both games, and `down` and `up`
    hold a key over others.
  - Keys sent while a screen moves in are lost, as with a keyboard. Send them a second apart.
- **`--picture FILE`**: with `--picture-every N`, every Nth frame is saved as `FILE.NNNNNN.ppm`, with the frame number
  in six digits. With `--picture-frame N`, frame N is saved as `FILE`; without either, frame 1. A picture is the window
  as shown, as a PPM: after the render scale's scaling, the sharpening, and the mods' overlay and colour grade. Each
  comes with a line `[rs-rearmed] frame saved: PATH (W x H)`.
- **An HDR run**: `RS_HDR=glow RS_HDR_TEST=200,800` needs no HDR screen. Its pictures, and Learn & Play's of
  `RS_GL_SNAPSHOT_DIR`, then have the window's own values in 16 bits, and a comment saying how they are encoded.
  `python3 linux/test/hdr_look.py FRAME.ppm --view v.png --map m.png` gives their nits, an ordinary picture of them,
  and a map of what is above white.
- **Into a song of the Mac game** without a guitar, at 60 frames a second, with one profile saved: `--keys
  1300:return,1800:return,2300:ctrl,2600:down,2700:left,3100:escape,3400:return,4000:return,4600:return,5000:return,5400:return,5800:return,6200:return,6600:return,7000:return`.
  It chooses Disconnected Mode under Path/Input, then the first song of Learn a Song, which plays from about frame
  5700.
- **Into a lesson of the Mac game**, the same way: `--keys
  1300:return,1800:return,2300:down,2360:down,2420:down,2480:down,2600:return,3000:down,3200:return,3600:return`. The
  video of Attaching Your Strap plays from about frame 3750.
- **No sound**: `RS_AUDIO=silent` asks no sound system. The game's sound is asked for and dropped, on the layer's own
  clock.
- **Real sound, not on the speakers**: a null sink, as `latency_test.py` makes its output, through PipeWire's
  PulseAudio service.
  1. `pactl load-module module-null-sink sink_name=NAME channel_map=stereo rate=48000`. It prints the module's number.
  2. Start the game with `RS_AUDIO_OUTPUT_NODE=NAME`.
  3. `pactl unload-module NUMBER` after.

  `RS_AUDIO_OUTPUT_NODE` names the output's node (PipeWire), its sink (PulseAudio), or a part of its ports' names
  (JACK). PipeWire's own `PIPEWIRE_NODE` is not the way: it sends the inputs' streams there too, and the game hears
  itself. `RS_AUDIO_ONLY_INPUT=PART` lists one input, by a part of its node's name.
- **Real-time threads**: RTKit gives them only to a program of a local session. On Ubuntu and Mint, polkit says no to
  any other for `org.freedesktop.RealtimeKit1.acquire-real-time`. So a run started over SSH logs
  `Wwise thread: not made real-time`, and isn't a player's start. Start it from the desktop's session instead. On
  Cinnamon:

  ```sh
  gdbus call --session --dest org.Cinnamon --object-path /org/Cinnamon --method org.Cinnamon.Eval \
    'imports.gi.GLib.spawn_command_line_async("SCRIPT")'
  ```

  The script sets `DISPLAY`, `XAUTHORITY` and `DBUS_SESSION_BUS_ADDRESS`, and starts the AppImage's `run` with
  `--frames`.

  On the Linux Mint PC (2026-12-12; a profile, rearmed-mods, the real screen and sound), rearmed-mods' Autoload Last
  Used Profile reached the main menu before frame 900, and `--keys 1300:return` opened Learn a Song's song list.

  Where the script's output goes matters. Sent to a file, the launcher's copy of it (`--copy-output`) sits between the
  game and its log. Sent to `/dev/null`, the game writes straight to `last-run.log`, as a start from the desktop's
  menu does.
- **Mods**: `make -C linux ../build/linux/test/mods/test_mod.so` builds the loader test's mod. In `<home>/mods/` it
  logs `[rc] mod loaded: test_mod.so`, and `[test-mod]` lines for:
  - its hook on the game's frame
  - the edit groups `RS_TEST_MOD_EDITS` names, or `plain_packages` when it isn't set
  - the mid points `RS_TEST_MOD_MIDS` names
  - its drawing over the frame, with `RS_TEST_MOD_OVERLAY=1`
  - at its hundredth frame, a mid point's hook asked for too late, and refused

  `RS_LOAD_MODS=0` loads none. `RS_MODS_PATH` names another folder, or one library.

  Mods of the other projects: rearmed-mods has a Linux build from its 0.22.0, and RS Companion has no Linux build
  ([For the maintainer](details/PLAN.md#for-the-maintainer)). With `rearmed-mods.so` in `mods/`, the log must have
  `[rc] mod loaded: rearmed-mods.so`, and no `[rc] mod not loaded` or `[rc] dlopen` line.

**The screens by frame.** These come from runs on 2026-12-08 on the Bazzite PC: a home with an existing profile,
`SDL_VIDEODRIVER=offscreen`, no `--size`, and the player's render scale of 75%. Their pictures were 1024x768, not the
1280x720 of a scripted run's window, so they were at full screen (see **No display** above). The numbers move from run
to run by tens of frames. Send a key well after its screen is up, and look at the pictures before counting on a
route.

| Screen | Frame, about | Keys |
|---|---|---|
| the intro's logo | the first 60 or so | |
| black | to 120 | |
| the profile list (Select a profile) | to 340 | |
| Loading profile | 360 | |
| the main menu's room, fading in | 390 | |
| the main menu | by 460 | `1300:return` opens Learn a Song |
| the song list (LearnASong_Songs) | from 1300, the Return | `1800:down` moves the highlight: the menu's `menu_focus_step_down` mid point, its `page` the list |

By frame 500, 1,987 archives were mounted, in 56 frames (3.6 s). The Steam Deck's took 102 frames (7 s).

A home without a profile goes another way, which isn't recorded screen by screen yet. `test_loader.py` checks this of
one, in a home of its own with the program started directly: the title screen is up by frame 600 with the intro skip,
and Enter at 1300 leads to the profiles' menu by frame 1800.

To look for a short flash, take a picture every fifth frame (`--picture-every 5`) from the start to the room.
Offscreen runs never showed the blank second before the main menu's room, which a real screen did
([By hand](#by-hand-and-with-computer-use)). Why is not known: the offscreen run's memory may have held another value
there ([LOG.md](LOG.md), 2026-12-10).

**To the tuner, with a tone on a made-up cable** (2026-12-08, the Bazzite PC, a copy of its home made by
`latency_test.py --keep`, `RS_LOAD_MODS=0`, offscreen).

Without rearmed-mods (its `ForceProfileLoad`), the start waits at the profile list. So the keys are:

| Key | Screen |
|---|---|
| `1300:return` | the title |
| `1800:return` | the profile |
| `2700:return` | LEARN A SONG |
| `3300:return` | the first song, its page |
| `3900:return` | Play Song |

The tuner is up by 4200, asking for its song's first string (low E).

The tuner wants the cable. On an input of another name, it shows "It sounds like your cable is unplugged". A PipeWire
source described as the cable is taken for it (`dw_audio.c`'s test of the name):

1. Make the source:

   ```sh
   pw-loopback --capture-props 'media.class=Audio/Sink node.name=rs-latency-feed audio.position=[MONO]' \
     --playback-props 'media.class=Audio/Source node.name=rs-latency-in node.description="Rocksmith USB Guitar Adapter" audio.position=[MONO]'
   ```
2. Start the game with `RS_AUDIO_ONLY_INPUT=rs-latency-in`.
3. Play a tone into it with `pw-play --target rs-latency-feed FILE.wav`.

A 110 Hz sine there reads "Loosen the String!" at +507 cents: the A string's pitch on the E string. "Volume Too High.
Please Calibrate." shows in front of it, even at a quarter of full scale. The log has
`[darwin] vDSP_fft_zop: 4096 points, by PFFFT` when the detection's FFT first runs. Skip Tuner (`delete`) isn't
reached while that notice is up (not tried further).

With a copy of another home (2026-12-10, the Bazzite PC), the result differed. That home had rearmed-mods in its
`mods/`, and was run again with a mod alone in `RS_MODS_PATH`. The game's sound went to a null sink by
`RS_AUDIO_OUTPUT_NODE`. The same made-up cable was found (`Found Rocksmith Cable` in the log). With rearmed-mods, the
keys `1300:return,1800:return,2400:return` brought the tuner up by 2700. But it showed "It sounds like your cable is
unplugged", and kept it up: with nothing played into the cable, and with white noise at -60 and -40 dB. The noise does
come out of the cable. Skip Tuner (`delete`) does nothing behind it. This wasn't looked into further. One difference
from the runs above is the home's calibration (`input-level-calibrated`, `RS_AUDIO_INPUT_LEVEL=0` in its
`options.env`).

**The render API in a game** (2026-12-08, the Bazzite PC, the same copy and made-up cable, nothing played into it).

- `shims/opengl/test/render_mod.c`, built for Linux, sits alone in a folder named by `RS_MODS_PATH`. It turns the
  hues of the notes' two ramps once a second. The build:

  ```sh
  cc -shared -fPIC -O2 shims/opengl/test/render_mod.c -o render_mod.so -lm -pthread
  ```
- `RS_GL_TEX_MARK=4ae52dfb26944aa1,8e9db6ea2385c04a,a2d05469a96005e4` draws the highway's lanes, gutters and fret
  numbers magenta.
- The keys are the tuner's above, then `4500:delete,4800:delete` (Skip Tuner) into the song. A picture is taken every
  300 frames, to 7,200.

The log has `[render_mod] on mac-x64, API 1`, and five `[rs-gl] render: a rule found its texture` lines with the Mac
edition's hashes. From frame 6,000, the notes change colour from picture to picture. The lanes and the fret numbers are
magenta, and nothing else is changed.

Then with rearmed-mods' library in the folder instead. The copy's `RSMods.ini` had:

- `ForceProfileLoad = off`, to keep the profile step of the keys
- `SeparateNoteColors = on`, `SeparateNoteColorsMode = 2`, and `note0_N` to `note5_N` in a `[String Colors]` section
- `CustomHighwayColors = on`, with its colours

The log had `[rsmods] colors: custom note colors`, and the notes, lanes and fret numbers were in those colours. No draw
of the song's first minute used the gutters' palette: neither the mark's colour nor the mod's showed.

**To a lesson's video** (2026-12-10, the Bazzite PC). A copy of its home had rearmed-mods in its `mods/`, so the
profile loads by itself and ENUMERATE is second on the main menu. It ran through `rs_install.py run`, so the start
copies the game's Bink library beside the image.

| Keys | Result |
|---|---|
| `1000:down,1060:down,1120:down,1180:down,1300:return` | LESSONS' list, with Welcome To Rocksmith! highlighted, by 1500 |
| `1700:down` | the first lesson, Attaching Your Strap |
| `1900:return` | its page |
| `2300:return` | plays its video, from about 2500 to 3600, with its subtitles |

Without mods, from saves whose input is DISCONNECTED (2026-12-24, an Ubuntu 26.04 PC, offscreen and silent). That mode
greys LESSONS out, so the keys choose MICROPHONE first:

`--keys 1300:return,1800:return,2200:ctrl,2400:down,2500:left,2700:escape,3000:return,3300:down,3360:down,3420:down,3480:down,3700:return,4200:down,4400:return,4800:return`

- Escape at 2700 brings a notice that there is no microphone, and Return at 3000 takes it away. The first `down` at 3300
  has to come after that.
- The video plays from about 4900. With `5300:escape,5700:return,6100:escape,6400:down,6500:return` more, it is paused,
  goes on where it was, is paused again and left by EXIT LESSON.
- `RS_BINK_DEBUG=1` logs its frames, and how many were played as it closes.

With `--count`, the report has `_BinkOpen` once, and `_BinkDoFrame`, `_BinkNextFrame` and `_BinkGetTrackData` once a
frame of it (960 to frame 4800). The intro's logos aren't Bink: a start without the library has the same pictures, and
no Bink call. Return on Welcome To Rocksmith! starts the new player's questions instead (Have you played Rocksmith
before?). Its sound went to a null sink, recorded with `parec -d NAME.monitor --file-format=wav`: about -70 dB in the
menu, and -35 while the video talks.

**Without a cable, or any input** (2026-12-24, the Bazzite PC, `RS_AUDIO=silent`, a profile on DIRECT CONNECT). The
tuner, a song, Session Mode and the Guitarcade's games come up all the same. The notice "It sounds like your cable is
unplugged" covers each after a few seconds.

- **At the tuner**: Escape closes the notice, and forward delete within a second is Skip Tuner. The song starts at once.
- **In a song**, the notice pauses it. Escape closes it and leaves the pause menu: EXIT is Down five times, and the menu
  keeps its cursor for the next time. In Nonstop Play it is Down six times, as SKIP is on top. In Session Mode the second
  entry is EXIT SESSION, and in Score Attack EXIT SONG.
- **For a song that plays on**, set DISCONNECTED first: Control, Down, Left from DIRECT CONNECT, Escape, then Return on
  each of the notice's two pages. "TUNE UP!" takes a Return. It greys out Session Mode, Lessons, the Guitarcade and the
  Tone Designer, so visit those before.

**The lock on the menus' sound parameters** (`RS_MODS_SOUND_LOCK`, not released; 2026-12-24, the Bazzite PC, offscreen,
`RS_AUDIO=silent`). The check is [the Mac's](../mac/TESTING.md#unattended-runs): `sound_list_mod.so` alone in
`RS_MODS_PATH`, at the title.

| Game, x86-64 | Lock | The list changed | Result |
|---|---|---|---|
| the Mac game | off | 3 to 13 million times | crashed in four of four runs, after 14 to 114 s: `Segmentation fault: address 0x18, at 0x101328177 (the game's code)`, on the thread `rs-wwise` |
| | on | 35 million times in 310 s, and 124 million in 315 s | no fault, a clean quit both times |
| Learn & Play | off | 1 to 12 million times | crashed in three of three runs, after 43 to 49 s: `lp: signal 11: guest address 0xc`, in `W_17cf690` |
| | on | 75 million times in 200 s, and 116 million in 320 s | no fault, a clean quit both times |

- One of the Mac game's four crashes was the program as it was before the lock.
- Three of those four, and the Mac game's first run with the lock, changed the list for 2 ms of a frame
  (`SOUND_LIST_US=2000`), the others for the mod's 8 ms. An early form of the mod, a tenth as fast, didn't crash the Mac
  game in two minutes.
- Under 8 ms of changes a frame, 9% of the walks were left out, in either game.
- **The list has to become empty for the crash**, as it does when a page closes. A second mod, not in the repository,
  changed the list in a random order, and looked the whole of it over after every frame.
  - While it always left some entries in, neither game crashed without the lock, in two minutes and more than 110
    million changes.
  - With the list emptied now and then, the program as it was before the lock crashed within 40 s of its start: in four
    of four runs of the Mac game, three of them on the Ubuntu 26.04 PC, and in two of two of Learn & Play. Learn & Play
    with `RS_MODS_SOUND_LOCK=0` crashed too, after two minutes.
  - With the lock, the Mac game ran three times (two on that PC) for two and a half to four minutes, and Learn & Play
    twice for four. Each run had 110 to 260 million changes. None crashed, and the list was whole every time.
- **What the lock costs the sound thread**: a build that timed it, with twelve busy loops beside the game, one for each
  of the PC's processors.
  - Taking the lock, or being refused it, took the sound thread 1.2 µs on average in the Mac game and 0.3 in Learn &
    Play. Giving it back took half of one. The longest of these took 53. In longer runs on a busy PC a few took up to
    6 ms: the sound thread, which had no real-time priority in these runs, lost its own processor there.
  - Meanwhile the game thread lost its processor with the lock in hand, for up to 26 ms. 15% of the walks were left out.
- **The game's own changes** (`SOUND_LIST_US=0`):
  - In both games, seven on a route from the title to the main menu, into a song, out of it and back.
  - In the Mac game, 109 with Session Mode in and out four times, a song to its end, the song again and out of it. In
    Learn & Play, 63 with Session Mode in and out three times. Both had a made-up Real Tone Cable, in a PipeWire of its
    own, and notes played into that moved Session Mode's meters. A change waited a microsecond or so at most for the
    lock, and no walk was left out.
  - Every change and every read of the list was on the game's main thread, and the walks alone on the sound engine's, in
    Session Mode too: in the Mac game by a debugger, in Learn & Play by a build that logged them.
  - rearmed-mods 0.23.0 was loaded beside both games, with all its hook points. Both quit cleanly.
- **On arm64** the Mac game's translation was run under qemu-user alone. No mod loads there, as the system-call filter
  can't be set. So the mod was linked into a test program, which ran with no network. Without the lock it crashed after
  30 s, in the walk (`W_1013280b0`, address 0x18). With it, it ran six minutes through 4 million changes, and quit
  cleanly.

**A tone's sound banks** (`RS_MODS_TONE_BANKS`, not released; 2026-12-28, the Bazzite PC, offscreen, sound to an empty
sink of its own). A player on an arm64 laptop had reported that the main menu stayed an empty room after Multiplayer,
where a new profile had just been made.

- **What it needs**: a Player 2 whose tone has effects Player 1's hasn't. Player 1's PATH was set to Bass for that.
  Player 2 signs in at PROFILE, with Right, and stays signed in. Their tone is loaded again at each visit.
- **A visit** is Return on MULTIPLAYER, 5.5 s, Escape, 3 s. A script sent these keys, and compared a picture of the
  menu's words after each visit with the one before the first.
- **Every bank early.** A bank that comes before the game has noted that it asked for it is rare by itself: with the
  Mac game kept to one processor (`taskset -acp`), the first visit of one run left the empty room, but 12 of another
  were fine. So something that isn't in the repository held the game thread for 30 ms after each bank it asked for: in
  the Mac game a build with two more names and a mod, in Learn & Play a library in `LD_PRELOAD`.

| Game | `RS_MODS_TONE_BANKS` | Visits with every bank early |
|---|---|---|
| Mac | off | the first one left the empty room |
| | on | 12, and the menu came back every time |
| Learn & Play | off | the first one left the empty room, as in a build without the fix |
| | on | 12, and the menu came back every time |

- **A song** in the Mac game, with the fix on: played, paused, left, played again, and left for another. Nothing was
  out of place, and the game quit cleanly.
- **Not run on arm64**, where it was reported.

**The archives of a long sitting** (`RS_MODS_LONG_PLAY`, not released; 2026-12-28, the same PC, the same visits to
Multiplayer). In the Mac game a mod that isn't in the repository logged the numbers in use, and the free places for
archives.

| Game | `RS_MODS_LONG_PLAY` | Visits |
|---|---|---|
| Mac | off | crashed on the 36th in two of two runs, of a build without the fix: `Segmentation fault: address 0x20, at 0x100377f72 (the game's code)`. The free places fell from 13 to none once all 100 numbers were taken |
| | on | 45, and a clean quit. 146 numbers were in use by then, and 11 to 13 places free all the time |
| Learn & Play | off | crashed on the 36th: `lp: signal 11: guest address 0x6f687024` |
| | on | 45, and a clean quit |

- rearmed-mods 0.22.0 loaded beside both fixes in both games, and named no missing hook point.
- **Not run**: 110 songs in one sitting, nor any of this on arm64.

#### Every screen, with traps in the dead code

A list of functions the game can't reach (`tools/targets/mac-x64/drops.map`,
[what it is for](../mac/DESIGN.md#what-the-build-leaves-out)) can be tried on x86-64 with no build without them.
`linux/test/mods/trap_mod.c` puts a trap at each, in the game's own code. One that is reached is written down with what
called it, and the game goes on:

```sh
make -C linux ../build/linux/test/mods/trap_mod.so
echo "$ADDRESS true" > dsa.skip      # ADDRESS: targets.py addr rsg_cryptopp_dsa_sha1_verify
RS_TRAPS=build/linux/target/skip/online_code.skip,build/linux/target/skip/crypto_code.skip,dsa.skip \
  RS_TRAPS_LOG=traps.log RS_MODS_PATH=DIR ...     # DIR has links to trap_mod.so and keyfifo.so
```

- `dsa.skip` stands in for the one call of Crypto++ that x86-64 leaves to the game: arm64 has it native.
- An empty `traps.log` is the result to look for. The log of the run says `[trap-mod] N functions trapped`.

The run of 2026-12-24 took 38 minutes and 112,455 frames, with its keys sent one at a time, and reached none of the
6,592. Its screens, in an order that works without an input:

1. The title, the profile, the main menu with 1,987 archives mounted.
2. LEARN A SONG: a song's page, the tuner, the note highway, the pause menu's CHORDS, EXIT.
3. SESSION MODE: the band's page, an instrument's list, a session (Space).
4. NONSTOP PLAY: a song, EXIT, the SONG LIST EDITOR.
5. LESSONS: Attaching Your Strap, its video.
6. GUITARCADE: TECHNIQUE GAMES (String Skip Saloon), LEADERBOARD CHALLENGES, SCORE ATTACK (a song, the mixer, EXIT SONG).
   `l` on Score Attack's Song Options opens the leaderboards, which answer "The Ubisoft servers are not available":
   Return.
7. MULTIPLAYER's page. TONE DESIGNER: EDIT TONE, the gear on a slot, LOAD TONE.
8. ENUMERATE. Tools (Space): SHOP (the same as Enumerate), STATS with each of its seven pages, TECHNIQUE GUIDE, CHORD
   BOOK, and OPTIONS with every page and the CREDITS.
9. Path/Input (Control): INPUT to DISCONNECTED, MY REWARDS. Then a song in Disconnected Mode, with Riff Repeater (Space).
10. EXIT GAME (Down to the last entry), and Return on "Yes, quit": exit status 0.

A second run, of nine minutes, with keys from [keyfifo](#unattended-runs), had `RS_MODS_OVERLAY=0` and
[a made-up cable](#every-screen-of-learn--play-with-a-made-up-cable) with notes in it. It reached none either. It has the
game's own SHOP ("You must enable Steam Community In-Game to access the Shop.") and UPLAY ("The Ubisoft servers are not
available."). Then Gone Wailin' to its end, its leaderboards ("Sign in to access online features of this title."), a
mission completed, and out by Escape, "Yes, quit", the title, Escape and EXIT GAME.

#### Where the time goes

`tools/targets/win-x86/hot.map` lists the functions of Learn & Play that take the time while it runs. The setup
compiles by it ([the tables](../../tools/targets/README.md#the-functions-that-take-the-time)). To make it, record a run
with `perf` and give `hot.py` the samples:

```sh
perf record -e cycles -F 1999 -m 512 -o whole.perf -- ~/.local/share/rs-rearmed/learn-play/image/rs2014_lp
perf script -i whole.perf -F ip,sym -G > whole.txt
B=~/.local/share/rs-rearmed/learn-play/build
python3 tools/targets/hot.py make --target win-x86 --image game=$B/image/Rocksmith2014.exe \
  $(for m in msvcr100 msvcp100 d3dx9_42 d3dcompiler_42 bink2w32; do echo --image $m=$B/lp/modules/in/$m.dll; done) *.txt
```

Several recordings go together. The committed list (2026-12-24) is of one run from the start into a song, with 1,949
songs to sign in with, and of two in the song alone.

**The song list against the Mac's.** With the same game files, the Mac and Linux list the same songs. The exception is
custom songs that share an arrangement ID ([INSTALL.md](INSTALL.md#known-issues)).

To check, a small mod hooked on `menu_focus_step_down` can write out the list's songs when Down is pressed on it. The
list's layout isn't in this repository. On the Mac, the same mod or the search's `N Matches` (`/` on the list) gives
the other side. Compare the keys, not the counts alone. Use copies of the same profile: one of the game's own songs
showed with one copy and not with another ([LOG.md](LOG.md), 2026-12-08).

**Learn & Play's runs (new in 1.24.0).** Its program plays `LP_INPUT_SCRIPT` and takes pictures with `RS_GL_SNAPSHOT_DIR`
(PPM here, every `RS_GL_SNAPSHOT_SECS`), as on the Mac ([Windows testing](../windows/TESTING.md#unattended-runs)).

- **How it was run**: in a container of Ubuntu 22.04 (`linux/install/Containerfile`) under `xvfb-run` (Mesa's llvmpipe:
  about seven frames a second), as `rs_install.py --home COPY run --learn-play`. That links the program again from this
  tree's `lp-host.o`. `SDL_VIDEODRIVER=x11`, `RS_AUDIO=silent` and `LP_WINDOW_SCRIPT=20:1280x720` were set, for pictures
  of 1280x720.
- **On a copy of a home**, first point the copy's `learn-play/game-dir` at its own `learn-play/game`. It names the game
  folder by its whole path, and the program would read the first home's copy.
- **A profile**: `RS_STEAM_ID` is the account whose saves have one. Without it, the game asks "Enter new profile name".
- **Unlocks**: after a profile is loaded the game may show what it unlocked (GEAR, INLAY, SKIN or VENUE UNLOCKED!) over
  the main menu, one Return each, and saves them. A run after that has none.

**To Learn & Play's ADV DISPLAY SETTINGS** (2026-12-19), with `RS_STEAM_LOG=1 RS_MODS_LOG=1`:
`@callback 1101,40:24,50:24,@DLC:,25:31,30:7d,33:7d,36:7d,40:24,48:7d,51:7d,54:7d,58:24`, then Down, 3 s apart, through
the game's rows to RS Re-ARMed's. The menu's first opening logs how many those are. In that run it was
`menu options: 10 in Adv Display Settings`. It is 12 since MOD SETTINGS and HDR were added.

**To a song's note highway in Learn & Play with no cable** (2026-12-20). On the Bazzite PC's GPU, with
`SDL_VIDEODRIVER=offscreen`, `RS_FULLSCREEN=0`, `RS_AUDIO=silent`, `RS_MODS_LOG=1`, `LP_INPUT_WAIT=300` and no mods.

1. **The program** links as the setup links it, into an `image/` of a home of its own: `lp-link.sh` with this tree's
   `lp-host.o` and the home's `build/lp/game/obj/libgame_rc.a`. A home whose build has DLLs in `modules/` can take their
   archives too, with `-Wl,-u,NAME_rc32_mod` for each of them, Microsoft's msvcr100 and msvcp100 together. `LP_LIBS` is
   the folder with this tree's libraries.
2. **The input.** The saves were a copy of a Mac game profile, whose input is the cable. The run then stayed at the
   tuner, as Skip Tuner and Return didn't pass it. On the main menu, Control is Path/Input. Down goes to the Input row,
   and Left from DIRECT CONNECT to DISCONNECTED. Esc leaves it, and the saves keep it:
   `@callback 1101,40:24,46:24,@DLC:,10:3b,14:7d,17:7b,21:35,27:24,39:24,51:24,55:24,59:24,63:24,95:24,105:24`. After
   Esc come LEARN A SONG, the first song, four Returns on its page (the first ones may come before it takes keys), and
   two on the notices of Disconnected Mode.
3. **The song.** From those saves, this reaches the highway about 100 s after the `DLC:` line:
   `@callback 1101,40:24,46:24,@DLC:,10:24,22:24,34:24,38:24,42:24,46:24,80:24,90:24`.

The profile's first load, with its unlocks, took about 95 s, and the DLC's mounting up to 135 s. Offscreen, the pictures
are not of the whole window: the lower left 640x360 of a 1024x768 picture shows the upper left of the game's frame. That
is enough to tell the screens apart.

#### Every screen of Learn & Play, with a made-up cable

[Its list of screens](../windows/TESTING.md#a-build-without-the-dead-code) can be gone through on Linux with no guitar, no
screen and no sound (2026-12-24, the Bazzite PC and an i7-7700 with Ubuntu 26.04).

1. **A sound server of the run's own**, as for the M1 ([above](#the-game-itself)): a PipeWire with no devices, a null
   sink, and a `pw-loopback` source described as "Rocksmith USB Guitar Adapter". Keep the path of its `XDG_RUNTIME_DIR`
   short: a socket's can't be longer than 107 characters.
2. **The game** with that `XDG_RUNTIME_DIR`, `RS_AUDIO_BACKEND=pipewire`, `RS_AUDIO_OUTPUT_NODE` and
   `RS_AUDIO_ONLY_INPUT`. `SDL_VIDEODRIVER=offscreen`, `RS_FULLSCREEN=0`, `LP_WINDOW_SCRIPT=3:640x360` and
   `RS_GL_SNAPSHOT_SECS=2` give whole pictures of 640x360. The keys come from [keyfifo](#unattended-runs).
3. **Notes**: a WAV of decaying notes, 0.75 s each, from E2 up over the strings, at about -10 dB, played over and over
   with `pw-play --target` the loopback's sink. Songs, Session Mode and the arcade games hear them.

What was learned on the way:

- **Calibration** (the first arcade game asks for it) wants silence at MUTE THE STRINGS, then the notes at MAKE SOME
  NOISE, twice over. Stop `pw-play` for ten seconds each time. Gone Wailin' then starts by itself.
- **The pause menus keep their cursor.** The second time, EXIT or EXIT LESSON is where the cursor already is. Look at a
  picture before Return.
- **EXIT LESSON leads to the lesson's page**, not the list, and a Return there plays it again: Escape first.
- **A letter in the song list** jumps to the artists with that letter, once SORT BY (Tab) is ARTIST. A new profile's is
  RECOMMENDED, where it does nothing. The search needs Shift first.
- **A new profile needs a name** (`text NAME`). With none the game says "Unable to create profile." and goes to the
  title. Its tuning has no Skip Tuner. Escape goes back to the calibration, a second one to the question of the input,
  and DISCONNECTED there leads to the main menu.
- **An archive's AppID decides whether Enumerate's song is listed.** A custom song (248750) is. One with an AppID the
  copy hasn't, or the game's own (221680), is mounted and not listed.
- **OPTIONS' CREDITS end the game** in 1.24.0 (`rc_fail: jump table at 0x12028b3e`). They play now.

**The games on the Vulkan renderer** (2026-12-24, not released). `RS_GL_BACKEND=vulkan` before either game's unattended
run, with `libRSVulkan.so` beside the program (`make -C linux vulkan`). The keys are OpenGL's, so the pictures of the
two can be laid side by side.

- **First on the software driver**, with the validation layer: `RS_VK_VALIDATE=1 RS_VK_DEVICE=llvmpipe` and
  `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json`. At 800x600 it draws 4 to 9 frames a second. The log
  must have `[rs-gl] renderer: Vulkan`, and no line with `[rs-vk] validation error` or `warning`. Then on the graphics
  card.
- **The Mac game**, with a profile in its saves: `1300:return,1800:return,2700:return` goes from the title through the
  profile and the main menu to the song list. Its pictures are of the window as shown.
- **Learn & Play**: `@callback 1101,40:24,46:24,@DLC:,10:24,22:24`, through the same to the first song's page.
- **A headless desktop** shows the window's own part: `kwin_wayland --virtual --socket NAME` under `dbus-run-session`,
  with an `XDG_RUNTIME_DIR` and an `XDG_CONFIG_HOME` of its own. The game then runs with that `XDG_RUNTIME_DIR`,
  `WAYLAND_DISPLAY=NAME` and `SDL_VIDEODRIVER=wayland`.
- **A whole song and out again, in either game** (2026-12-25), by the menus' names and not by frames or seconds, as
  those move with the load. A mod of the run's own hooked `game_frame`, logged the current menu's name (as rearmed-mods'
  `rsm_menu` finds it), and pushed key events to SDL as a script asked for them (1280x720 and 1920x1080, silent):

  | Menu | Key |
  |---|---|
  | `TitleScreen`, 12 s after it came | Return, until `ProfileSelect` |
  | `ProfileSelect` | Return, until `MainMenu` (notices of unlocks come between) |
  | `MainMenu`, 10 s after it came; Learn & Play: after its `DLC:` line | Return: `LearnASong_Songs` |
  | `LearnASong_Songs`, `LearnASong_SongOptions` | Return each |
  | `SelectionListDialog`, TUNE UP! | Return: `LearnASong_Game` |
  | the song's end | `LearnASong_SongOptions` by itself; Esc twice to `MainMenu` |

  - That is with a profile on DISCONNECTED. To get it there from DIRECT CONNECT: Control on the main menu, Down, Left,
    Esc, then a Return for each page of the notice (`ImageDialog`), until `MainMenu`.
  - On DIRECT CONNECT with no input, "It sounds like your cable is unplugged" comes over the tuner. Esc closes it, and
    Delete then goes past the tuner, into the song or the Guitarcade's game. The notice is back there.
  - Lessons, a video, the Guitarcade, the Tools and the Tone Designer are reached that way as well. DISCONNECTED greys
    them out.
  - `RS_METAL_CACHE_STATS=1` has each pipeline made in play in the log: none in a second run.

**Learn & Play's menus' pauses.** `LP_FRAME_LOG=100` logs each frame over 100 ms with the game thread's CPU.
`perf record -k CLOCK_MONOTONIC` says what ran in it, by the log's `ends at` times. The route through Learn a Song, the
profile save and Lessons' technique list is in [Windows testing](../windows/TESTING.md#unattended-runs).
`LP_FRAME_CALLS=1` adds the slowest calls of each frame, and makes the busiest frames about 40% longer.

### Measured runs

`tools/perf/run.py` isn't for Linux yet: it sends its keys through keyfifo, and measures with macOS's tools. On Linux,
what is measured is the guitar's delay, with two tools. Results are in [PERFORMANCE.md](PERFORMANCE.md) (Audio
latency) and in [LOG.md](LOG.md).

**`linux/latency_test.py`** measures the delay from the game's input to its output, with no one to play.

1. It copies the home (`--home`, default the installed one) into `~/.cache/rs-latency-*`.
2. It makes two PipeWire devices of its own. One is made with `pw-loopback`: a sink whose sound comes out of a
   source, which is the game's one input. The other is a null sink, which is its output.
3. It starts a windowless copy of the game on the copy: offscreen, at `RS_FPS=60` (`--fps`), with `RS_AUDIO_LOG=1`
   and no mods.
4. Its keys take the game into the Tone Designer's Edit Tone, where the guitar is heard through a tone.
5. It plays twelve clicks into the input, 0.75 s apart, and records the input and what the game plays, on one clock.
6. It prints the middle of the clicks' delays, and that delay with PipeWire's figures for the desktop's default
   devices added.

```sh
python3 linux/latency_test.py                          # the made-up devices
python3 linux/latency_test.py --interface PART         # a real interface, with a cable from an output to an input (--loop 3,4)
python3 linux/latency_test.py --interface PART --exclusive   # the game with the card to itself (exclusive mode)
```

- **What it needs**: the game not running (`pgrep -x rs-rearmed`), PipeWire's tools (`pw-loopback`, `pw-record`,
  `pw-play`, `pw-link`, `pactl`), and a set-up home with a profile. Nothing of the player's folder is changed.

  The copy's profile has to be on one of two inputs:
  - Direct Connect (`InputMode` 3, `DirectConnectDefaultInput` the device's name), as the made-up devices are no
    cable. This was found on a Steam Deck ([LOG.md](LOG.md), 2026-11-30).
  - the cable (`InputMode` 0), with `--cable`. That names the made-up input as the Real Tone Cable, so the game takes
    it for one.

  If a run answers no click, try it again with or without `--cable`: the copy's profile can be on either input. On
  the Bazzite PC on 2026-12-08, the profile was on the cable, and a run without `--cable` heard the clicks and answered
  none. On 2026-12-10, only a run without `--cable` answered: the profile had gone to Direct Connect.
- **Its keys** (`--keys`; the default is its `TONE_DESIGNER`), at 60 frames a second: Enter at 1300 on the title,
  Enter at 1700 on the first profile, seven Downs from 2050 to 2230 to TONE DESIGNER, Enter at 2330, and Enter at 2600
  on EDIT TONE. They are for a start that waits at the title screen and the profile list. A home whose start reaches
  the main menu with no key, as the runs above did, needs a route of its own. Whether the test's copy, which loads no
  mods, starts that way isn't checked. `--pictures` (with `--keep`) saves a picture every five seconds, to show where
  the keys took it.
- **With an interface** (`--interface`): the game hears the loop's first channel, and plays on the right side alone.
  A click on the left comes back on the loop's first channel as it reaches the interface. The game's sound comes back
  on the second as it leaves it. Both go through one converter.

  The game's stream is set to the right side alone through the desktop's volume. WirePlumber keeps that for the
  program, the player's game included, a second after a change. So the test puts both sides back, and waits until
  WirePlumber has written them (`~/.local/state/wireplumber/stream-properties`). It says so if WirePlumber hasn't. A
  restart of WirePlumber in that second, as switching Steady latency for USB audio does, once left a Steam Deck's game
  on the right side alone (2026-12-08).
- **`--exclusive`**: the game's own backend plays the clicks and records the loop (`RS_AUDIO_EXCLUSIVE_TEST`,
  `RS_AUDIO_EXCLUSIVE_TEST_LOOP`, `RS_AUDIO_EXCLUSIVE_TEST_AFTER`). The game's input is the one with the interface's
  part of the name (`RS_AUDIO_ONLY_INPUT`), which every sound system's list has. With PulseAudio and
  `RS_AUDIO_BACKEND=alsa` in the environment, the list is ALSA's, as a player's can be. PipeWire's tools aren't needed
  there, but `pactl` is, to find the interface.
- **`--hears PART`**: the game hears another input, such as a Real Tone Cable, which the click has to reach as well.
  Either route the same mix to a second output of the interface and connect the cable there (the cable's plug in a
  stereo adapter takes the left side), or put a splitter on the loop's first channel. The recording is the interface's,
  as before. So the delay is the cable's input, the game and the interface's output. The copy's profile has to be on
  that input (the cable: `InputMode` 0). With the profile on the cable, a run without `--hears` hears its clicks on the
  interface's channel and answers none.
- **`--plucks`**: no clicks. A player plucks for twenty seconds.
- **`--window`, `--mods` and `--launcher`** make the copy more like a played game. `--launcher` starts it through
  `rs_install.py run`, with the home's own settings.
- **Separate starts**: on an interface's default profile, PipeWire runs its input and output on two timers. Where they
  fall is set again at each start, so measure several starts. On the Pro Audio profile, nearly every start measures
  the same: eighteen starts on 2026-12-08 gave 22.7 ms, with one now and then a period less or more.
- **The game's own share**: set `RS_AUDIO_EDGE_TRACE=1` in the environment the test passes on. For each click, the log
  has the time from its edge reaching the layer to its first loud sample in the output's callback (`[audio] edge: …`).
  The edge is handed to the game's input procedure then, or kept for the hand-over with PulseAudio and ALSA. Once a
  second, the log has where the output's callback falls against the input's, and PipeWire's delay to the device
  (`[audio] cycle: …`). Use it with the test's clicks alone: a guitar would set it off at every note.
- **A slow render**: set `RS_AUDIO_TEST_STALL=MS[,SECONDS[,COUNT]]` in the environment the test passes on. One render
  of the sound engine is held MS milliseconds every SECONDS (default 5), COUNT times (default: throughout), as a song's
  start can hold one. It shows what the output does then, and the input queue after. A few early ones make the lean
  queue take its spare slot, and the calm after them shows it given up again (`lean again` in the log). With
  `RS_AUDIO_LOG=1`, the log's renders say how many the output went on without (`RS_AUDIO_ONE_CALLBACK=1`). It is for a
  test only: the sound drops out each time.

**`tools/latency/loop_test.py`** measures the whole delay from the string to the game's sound, the same way on a Mac
and on Linux.

1. Run a cable from an output of the interface that carries the game's sound to a spare input.
2. Start the game, and go where the guitar is heard: the Tone Designer, a song, or the tuner.
3. Run `python3 tools/latency/loop_test.py --device PART --seconds 20`, and pluck a muted string once a second.

The time from each pluck on the guitar's channel to its sound on the cable's is the delay a player hears. Both
editions were measured this way through the same 12-channel USB mixer, within a millisecond of each other. The first
Linux run read 12 ms more. The USB audio driver still had a `quirk_flags` switch set (PLAYBACK_FIRST) from earlier work
on that mixer, and a restart cleared it. A reading far above the last one is worth that look ([LOG.md](LOG.md),
2026-11-28).

**The input queue's trims**, with no one to play. Make an [unattended run](#unattended-runs) on a copy of a home:

- between made-up devices, as `latency_test.py` makes them: a `pw-loopback` source as the one input and a null sink as
  the output, with `RS_AUDIO_ONLY_INPUT` and `RS_AUDIO_OUTPUT_NODE`
- with `RS_AUDIO_LOG=1` and `RS_LOAD_MODS=0`
- with `latency_test.py`'s keys to Edit Tone, and `--frames` for the minutes wanted

`PIPEWIRE_QUANTUM=256/48000` in the game's environment holds PipeWire at a Steam Deck's 256 frames for that run. The
log's `PipeWire gives the input 256 frames at a time` says it took. `RS_AUDIO_BACKEND=pulse` goes through PipeWire's
PulseAudio service.

Read the queue's running total, `N trims, M empty reads so far`, from a minute after Edit Tone is reached to the end.
The `dropped` lines are printed only for the first ten trims and every hundredth. Each start sets the input's timing
against the output's anew, so a condition takes several starts. At 256 frames, two starts of five trimmed and three
didn't ([PERFORMANCE.md](PERFORMANCE.md#audio-latency), 2026-12-12).

### Long runs

Not yet: `tools/perf/soak.py` samples with macOS's tools, and no long run has been sampled on Linux. The longest runs
recorded ([LOG.md](LOG.md)):

- a player's three quarters of an hour of songs, on PipeWire's Pro Audio profile with the lean input queue, with no
  empty reads in the queue's log
- a scripted run of 9,900 frames, without a fault

### Shaders of a run

Not applicable: there is no Metal and no shader corpus here. The game's Cg programs go to Mesa as ARB
programs. The Cg library takes its `arb` backend when libRSOpenGL runs on OpenGL, which the program sets
(`RS_GL_BACKEND=gl`). `RS_CG_LOG=1` logs each program made, compiled and linked, with its time. The stalls of a first
play haven't been measured on Linux.

### By hand and with computer use

- **By hand**: menus, a song, Session Mode, lessons, Guitarcade, full screen and back (F11, Alt+Enter), and quitting.
  The keys are in [INSTALL.md](INSTALL.md#playing). Played on the Bazzite PC, a Steam Deck, and an Arch desktop with a
  PulseAudio daemon. `RS_METAL_HUD=1`, in a start through `rs_install.py run`, shows MangoHud over the game where it
  is installed, to check the frame rate and the load by eye.
- **The window's modes** ([LOG.md](LOG.md), 2026-11-28 and 29). Checked on a virtual X display with a window manager:
  1600x900 full screen, and a 1280x720 window. Full resolution (`RS_METAL_RETINA=1`) was checked on a virtual KWin
  screen at 200%: a 1280x720 window drew at 1280x674 with it off and 2560x1348 with it on. Not yet checked: the
  pointer on a real scaled desktop.
- **An interface's channel and gain**: `RS_AUDIO_LOG=1`, with `guitar-input.ini` in the home (`RS_AUDIO_INPUT_FILE`
  for a test one). Each channel of an interface is an input of its own, `NAME channel N`. A 12-channel USB mixer
  listed ten, and opened them at 128 frames each.
- **Inputs that come and go**:
  - A virtual input was made to appear in PipeWire while the game ran, and the game was told.
  - The cable was pulled out during a song and put back, in its port and in another. This was on the Linux Mint PC,
    through PulseAudio (`RS_AUDIO_EXCLUSIVE=0`) and in exclusive mode, with `RS_AUDIO_LOG=1`. On 2026-12-12 it never
    came back. Fixed since: it came back each time, put back in its port, in another, and at once, four times in each
    run.
  - The log has `input "…" (device 0x…): gone` and `back`. The game's stop and close of it answered
    `no such device`, then `an I/O procedure on device 0x…`, and the input started again. Put back at once, there was
    no close, and the layer started the input again. There was no `OpenStream failed` or `StartStream failed`.
  - These lines are the layer keeping an input running: `could not be started: tried again`,
    `its capture ended on its own: started again`, `ended as soon as it had started: tried again` and
    `started (tried again)`. In exclusive mode, also `stopped as soon as it had started: opened again after 2 s`. Each
    is said once in a row.
  - The layer's test plays the game's device scan:
    - the cable out and back twice, beside another input, its capture failing at first the second time
    - once out and back before the game looks
    - the game told once more 1.5 s on
    - the cable's capture ending on its own: once after it has run (started again at once), and then at each start
      (tried again after 2 s, not at each of the watch's looks)
- **A second screen** (2026-12-10):
  - `kwin_wayland --virtual --output-count 2 --width 1920 --height 1080 --socket NAME` is a desktop of two screens,
    with nothing on the real one. Run it in a `dbus-run-session` of its own, with an `XDG_CONFIG_HOME` of its own. KWin
    keeps the layout and scale of its screens in `kwinoutputconfig.json`, and a nested one would keep its virtual
    ones in the desktop's. `--xwayland` adds X11, on the display that appears in `/tmp/.X11-unix`.
  - The screens are side by side. This scales the first, and moves the second beside it:

    ```sh
    WAYLAND_DISPLAY=NAME kscreen-doctor output.Virtual-0.scale.2 output.Virtual-1.position.960,0
    ```

    Its Xwayland then has twice Wayland's coordinates, and Xft.dpi 192.
  - The game runs in it with `WAYLAND_DISPLAY=NAME SDL_VIDEODRIVER=wayland`, or with
    `DISPLAY=:N SDL_VIDEODRIVER=x11`. With X11, set `WAYLAND_DISPLAY` too, as a Wayland session has it.
  - KWin tells where a window is. Load a KWin script that prints each window's `frameGeometry`, `fullScreen` and
    `output.name`, and run it over D-Bus: `org.kde.kwin.Scripting.loadScript`, then `org.kde.kwin.Script.run` on the
    script it returns. Set `QT_LOGGING_RULES=js=true QT_FORCE_STDERR_LOGGING=1` on KWin for its output.
  - With rearmed-mods' Start On Secondary Monitor at the second screen: full screen was on it on Wayland and X11, and a
    window was on it on X11. On Wayland, a window was where KWin put it. The game also went to the right screen for a
    point near the first screen's right edge (1700, 800), which is on the first. So it did through Xwayland, with the
    first screen at 200%, for the settings app's corner of the second (960, 0).
  - Screens of 1280x720 are too small: a 1280x720 window with its title bar fits neither, and KWin keeps it on the
    first.
- **Two players**, **the output device changed during a song**, and **full screen on a second display**, by hand: no
  run is recorded on Linux.
- **Three and four players** (new in 1.24.0; a beta, on by default): built, checked and played on x86-64 Linux, with Real
  Tone Cables too ([PLAN.md](details/PLAN.md#next-work)). No log of a run is kept here. `make -C linux check` passes,
  `--init-only` with four players writes the edits, and the AppImage builds.

  What a recorded run goes through is below. The steps and the log lines are the Mac's
  ([Mac testing](../mac/TESTING.md#by-hand-and-with-computer-use)), with `RS_MODS_LOG=1`:
  1. **Two players.** Set Players to 2 (off) in Settings and switches, and start. The log has
     `[options] RS_MODS_PLAYERS=2` and `[menus] the menu overlay made again without players 3 and 4`. There is no
     `[rs-rearmed] edits four_players`, and no `game/Update/game_split.psarc`. A song for two is as before.
  2. **Four players.** Set Players at its default, and start. The log has:
     - `[menus] the menu overlay made again with players 3 and 4`
     - `[rc] edits four_players: on (N)` and, once the image is there,
       `[rs-rearmed] edits four_players: N written into the game's code`, with the same N
     - `[rs-mods] players: 4` and `[rs-mods] players: 4 profiles`

     It has no `(a name or hook point is missing)` or `no jump` line. The next start has no `[menus]` line.
  3. **Songs.** With four inputs: an interface's channels, or made-up devices of the sound server. (This edition has no
     test input: `RS_AUDIO_FAKE_INPUT` and `RS_AUDIO_FAKE_CABLES` are the Mac's.) On the Multiplayer options' second
     page, choose a profile and an input for each. Play a song with four highways and with three, to its end and out of
     it. On Are You Dead Yet? check the jumps in both rows as in the Mac run, with level strings and both positions
     visible at the change.
  4. **Each player's INPUT from one end to the other**, as in the Mac's run of it (**The players' INPUT, end to end**).
     Every input shows as Direct Connect, then each again as a microphone, with `player 2 input: Microphone, NAME` in
     the log. None shows that another player has. The saved profile is on that microphone.
     - Run 2026-12-22 on the Bazzite PC in both games on x86-64, offscreen, with three made-up PipeWire sources, two of
       one name. In the Mac game: every choice of players 1 and 2, as above. In both games: players 1 to 3 each on a
       microphone, back on it in the next run.
     - The Mac game's keys: `1300:return,1800:return`, six Downs from 2400 (every 40 frames), `2800:return,3000:return`.
       Then from 3250, Up 14 times to Player 1's INPUT (30 frames apart; SWAP CABLE ASSIGNMENT counts as one, lit or
       not), or 8 times to Player 2's PROFILE.
     - Not run: notes played to a microphone, and Real Tone Cables all taken.
  5. **By hand**: two channels or more of an interface, and a Real Tone Cable each. The frame rate and the audio's late
     buffers with four, on a Steam Deck too.
- **The Steam Deck's own screen, recorded** (Game Mode, 2026-12-10):
  - gamescope shows only a window Steam has marked as a game's. So a start over SSH (`DISPLAY=:0`) draws nothing on
    the screen until its X window has Steam's property `STEAM_GAME`. It is a 32-bit cardinal, and 769, Steam's own app
    id, does: `xprop -id WINDOW -f STEAM_GAME 32c -set STEAM_GAME 769`. SteamOS has no `xprop`, so use a few lines of
    Python on libX11.
  - gamescope's output is a PipeWire stream named `gamescope`. This records it:

    ```sh
    gst-launch-1.0 -e pipewiresrc target-object=gamescope do-timestamp=true ! videoconvert ! videoscale ! \
      video/x-raw,width=640,height=400 ! jpegenc ! matroskamux ! filesink location=cap.mkv
    ```
  - ffmpeg's `signalstats` filter (each frame's mean luma, `YAVG`) finds a white or a black stretch without looking at
    every frame.
  - These are the screen's frames. `--picture` saves what the program drew.
- **Computer use**: no run with screen-control tools is recorded on Linux. Scripted keys and pictures are the way so
  far.

#### Mods on the highway

Not run on Linux yet. Do it as on the Mac ([Mac testing](../mac/TESTING.md#mods-on-the-highway)), in the Mac game and in
Learn & Play. `rs_render.h`'s drawing in the scene has its own path here, for OpenGL, so look at that first.

### iPhone and iPad

Not applicable. The iPhone and iPad app is the Mac and Learn & Play editions' build. `ios/check.sh` (`ios.compile`)
checks it on a Mac with Xcode's iOS SDKs, and nothing of it builds or runs on Linux. See
[the Mac edition's notes](../mac/TESTING.md#iphone-and-ipad).

### Android

`android/check.sh` (`android.compile`) checks the Android app on x86-64 Linux without a game, and
`android/test/smoke.sh` plays a song in it on an emulator or a phone
([android/README.md](../../android/README.md#check)).

### The capture VM

Not applicable: the Mac game isn't packed, and the setup decrypts it on the Linux machine ([CAPTURE.md](CAPTURE.md)).
See [Learn & Play's notes](../windows/TESTING.md#the-capture-vm).

## Diagnostics

Logs are in `<home>/logs/`: `~/.local/share/rs-rearmed/logs`, or under `$XDG_DATA_HOME/rs-rearmed`, `RS_NATIVE_HOME`
or `--home` for another home.

| Log | What it holds |
|---|---|
| `last-run.log`, `previous-run.log` | the game's output, which also goes to a terminal when there is one |
| `installer.log`, `previous-installer.log` | the setup's and the refresh's |
| `netguard.log` | the network guard's |
| `seed.log` | the saves seeded |

A start's `last-run.log` begins with:

1. the version (with the commit, in a packaged build) and the time
2. a line for each key of `settings.env` and `options.env`, used or not used (`[settings] RS_MODS_INTRO=0`, or
   `not used: the environment has ...`)
3. what the program says: the network guard, the image's load, the functions replaced, the hook and mid points, the
   graphics card and driver (`[rs-rearmed] graphics: ...`), and the sound system (`[audio] sound through ...`)

A switch for the game goes in one of two places:

- the environment of `rs_install.py run`, or of the AppImage. This wins over the files.
- `options.env`, through the installer's Settings and switches
  ([INSTALL.md](details/INSTALL.md#settings-and-switches)). The four logs are under Startup and logging there.

The files take only the page's keys, so the other switches below come from the environment alone. All are off unless
set, except the `[darwin]` lines, which are on unless `RS_DARWIN_LOG=0`.

| Switch | What |
|---|---|
| `RS_MODS_LOG=1` | what the built-in fixes apply, and the DLC mounting's end, in lines that start `[rs-mods] `, as on the Mac |
| `RS_AUDIO_LOG=1` | the audio layer's answers to the game (the devices' properties it asks for, the graph, each input's level, start and stop: `[audio] `); the guitar input's policy (`[rs-audio] `); why each sound system before the one used was passed over; the real-time thread's request |
| `RS_STEAM_LOG=1` | the offline Steam library's calls (`[steam-shim]`) |
| `RS_FILE_LOG=1` | each open a mod's file provider served, and each folder listing it added names to (`[rc] file:`). Here also each path found under another letter case, and each `fopen`, `mkdir`, `rename`, `unlink`, `remove` or `chdir` that failed (`[file]`) |
| `RS_FOLDER_CACHE=0` | a folder read for each name that isn't there as the game writes it, as before the folders' names were kept ([Design](DESIGN.md#platform)). Learn & Play's too |
| `RS_NATIVE_ARCHIVES=0` | the Mac game's own look-up of a file in all archives ([Design](DESIGN.md#libraries)). On arm64 the same steps, natively |
| `RS_NATIVE_TEXT=0` | the Mac game's strings counted by its own functions ([Design](DESIGN.md#libraries)), or on arm64 a character at a time as they do. Learn & Play's switch is `LP_NATIVE_TEXT` |
| `RC_HOOK_TRACE=NAME,NAME` | the raw calls of those hook points, the first 8 of each, refused ones too |
| `RS_MODS_TIME=1` | how long each mod's hooks took, in lines that start `[rc] mod time:` |
| `RS_NETGUARD_BT=1` | the backtrace of each call the network guard refuses, in `netguard.log` |
| `RS_DARWIN_LOG=0` | none of the `[darwin]` lines, which say what the Darwin layer refused or didn't know (on unless `0`) |
| `RS_NATIVE_JSON=0`, `=check` | the game's JSON read by its own code, or by both and compared: what differs is logged and counted (`native JSON: ... different`), with counts after each save of the profile. In `check` the pauses are longer than either way's. Learn & Play's is `LP_NATIVE_JSON` |
| `RS_NATIVE_CRYPTO=0`, `=check` | on x86-64, the Mac game's AES and its check of a song's signature by its own code; `check` makes the signature's check twice and logs whether the answers agree |
| `RS_NATIVE_SCENE=0`, `=check` | the Mac game's walks through its scene, its nodes and skins by its own code (on arm64 its translation), or by both and compared: what differs is logged and counted (`... calls compared, ... different`; [Design](DESIGN.md#libraries)) |
| `RS_NATIVE_DRAWING=0`, `=check` | the same for its drawing; `check` compares the stages' textures and states alone |
| `RS_NATIVE_EFFECTS=0`, `=check` | the same for the sound engine's effects |
| `RS_NATIVE_LOOPS=0`, `=check` | the same for the note detection's spectra and the longest loops |
| `RS_NATIVE_ALLOC=0`, `=check` | the same for its blocks of memory of 8 to 512 bytes and its small string |
| `RS_NATIVE_HIGHWAY=0`, `=check` | the same for what it does around the note highway |
| `RS_NATIVE_GLUE=0`, `=check` | the same for its particles. Learn & Play's is `LP_NATIVE_GLUE` |
| `RS_NATIVE_THINGS=0`, `=check` | the same for its searches for the scene's things. Learn & Play's is `LP_NATIVE_THINGS` |
| `RS_NATIVE_DETECT=0`, `=check` | the same for the note detection's own sums. Learn & Play's is `LP_NATIVE_DETECT` |
| `RS_HDR_TEST=WHITE,PEAK` | with `RS_HDR=auto` or `glow`, a screen of that white and peak in nits, in place of the desktop's word. HDR then runs with no HDR screen, and offscreen too. |
| `RS_HDR_BITS=10`, `16` or `8` | with HDR, a window of that format alone, 16 being half floats |
| `RS_GL_FBO_LOG=1` | the framebuffers the game makes, and what is attached to them (`linux/gl/picture_gl.c`) |
| `RS_GL_TILES=1`, `0` or `poison` | what a tile-based graphics chip need not load or store, given up on any chip, or on none (`linux/gl/tile_gl.c`, not released; by default on a Raspberry Pi's alone). `poison` fills it with magenta, and a depth with 0.5, first: magenta in the picture, or anything drawn otherwise than with `0`, is a mistake |
| `RS_GL_HALVES=1` or `0` | a texture's first level uploaded in two halves: every one on any chip, or none (`linux/gl/halves_gl.c`, not released; by default on a Raspberry Pi's alone, after a draw that would end in its driver) |
| `RS_GL_TEX_LOG=FILE`, `RS_GL_TEX_DUMP=DIR`, `RS_GL_TEX_MARK=HASH,HASH` | the texture log, as on the Mac (`linux/gl/render_gl.c`): each new texture content with its hash, RSMods' checksum, size and format. The lines have the seconds since the start where the Mac's have the frame, and there is no `FILE.draws`. Each content is saved to DIR. Textures of those hashes are drawn solid magenta. |
| `RS_GL_LOG=FILE`, `RS_GL_CHECK=1`, `RS_GL_STATS=1`, `RS_GL_VERBOSE=1`, `RS_GL_DUMP_SHADERS=DIR` | libRSOpenGL's own, compiled into its Linux build: a report of its calls every 2 s and at exit; an OpenGL error check after every call (`check-gl` runs with it); counts; the load and every first error; the sources handed to `glShaderSource` |
| `RS_GL_TRACE_DIR=DIR` and the rest of the Mac's frame tracer | compiled into libRSOpenGL, but nothing ends its frames here. An experiment that called its `rs_tr_frame_end` before each swap (`linux/src/shell.c`) traced the blank second ([LOG.md](LOG.md), 2026-12-10). |
| `RS_CG_LOG=1` | the Cg library's own log |
| `RS_AUDIO_OUTPUT_NODE=NAME`, `RS_AUDIO_ONLY_INPUT=PART` | a test's devices ([Unattended runs](#unattended-runs)) |
| `RS_AUDIO=silent` | no sound system: the game's sound is asked for and dropped |
| `RS_NATIVE_7Z=0`, `=check` | either game's 7-Zip archives by its own decoder; `check`: by both, with the count of calls and differences in the log (`[rs-mods] 7-Zip: ... compared`; not released) |
| `RS_MODS_…=0`, `RS_MODS_BUDGET_MS=N`, the picture and audio options | [INSTALL.md](details/INSTALL.md#settings-and-switches) |
| `--count` | each import's calls counted, and listed at the end |
| `--survey` | with `--boot` or `--run`: a function with no answer is noted and returns 0, and the run goes on, to list what a stage asks for. What follows such a call proves nothing. |
| `RS_NATIVE_BINK=0` | the videos by the game's own Bink library, RAD's, not `libRSBink.so` (not released; [The game's videos](#the-games-videos)) |
| `RS_BINK_DEBUG=1` | `libRSBink.so`'s own log |
| `RS_NATIVE_VORBIS=0` | the songs' and sounds' Vorbis by the game's own decoder, not the one both games share (x86-64, not released; [Vorbis](#vorbis)) |
| `RS_NATIVE_KISSFFT=0` | the sound engine's Kiss FFT by the game's own copy (x86-64, not released) |
| `--video FILE` | one of the game's videos (a `.bk2` file) decoded, with a hash of each frame and its sound; `--video-preload` reads it whole first, `--video-sound FILE` writes the sound's samples ([The game's videos](#the-games-videos)) |
| `--bind-only`, `--init-only`, `--boot DIR` | who answers each of the image's imports, then stop; that and the initializers run; that and the game's `GameBootstrap`, with `--frames N` calls of its frame |
| `--no-overrides` | every game function left as it is, the online services too, and no hook point, mid point or mod. Enter on the title then opens the Uplay sign-in dialog. The network imports are refused all the same. |
| `--picture`, `--picture-every`, `--picture-frame`, `--keys`, `--frames`, `--size` | [Unattended runs](#unattended-runs) |

The program's exit status:

| Status | Meaning |
|---|---|
| 0 | the run ended well |
| 1 | an image that can't be loaded; or, with `--run`, no display, no OpenGL window, or a game that didn't start |
| 2 | something not written yet, or arguments it doesn't take |
| 3 | the game reached an import with no answer. The report names it, with its class, where it was called from, and in which initializer. |
| 4 | a fault |
| 5 | on arm64: the game reached a function that its build left out. The line before says which ([DESIGN.md](DESIGN.md#what-the-build-leaves-out)). |
| the signal SIGALRM | the report of a 3 or a 4 waited five seconds |

For a report from a new machine, run `python3 linux/first_run.py --machine`. The AppImage carries it as its `machine`
command. It says what the machine has of what the port needs: the image's address free, the host's libraries for the
`same` imports, the OpenGL context EGL gives and the game's extensions, PipeWire and its clock, Steam's folders, FUSE
for an AppImage, and what there is to build with. `rs_install.py status` says what is set up, and where.

## Offline checks

The game must never call home.

- **The game's own network imports** are the Darwin layer's (`linux/darwin/dw_net.c`): fifteen functions that make no
  socket and reach nothing. `make -C linux check`'s layer test calls `socket` and `gethostbyname`, and checks both are
  refused.
- **The network guard** covers what is loaded into the program, such as a mod. The Mac's rules (`netguard_rules.h`)
  are linked into `rs-rearmed` (`tools/ws8/netguard/netguard_linux.c`), on every start. `make -C linux check` runs its
  test ([Network guard](#tests-in-the-repository)). Those forms don't cover a raw system call
  or the resolver's own library, as the Mac's don't. The filter does.
- **The system-call filter** (`rs_netguard_filter`) is a seccomp filter that `main.c` sets before the image loads. It
  allows no socket but unix and netlink, and no io_uring, in the game's process and every program it starts, whatever
  makes the call. No mod loads without it (`patch_test`). `make -C linux check`'s netguard test checks it, in a child
  process. A refusal through the C library is a `B socket inet` line in `logs/netguard.log`. The kernel's own refusals
  aren't logged.
- **In a game run**, the program's output says `network guard: on; refusals logged in PATH` and
  `network guard: the system-call filter is on: …`. Each start adds two lines to `logs/netguard.log`, after their
  counts of milliseconds: `I netguard pid=N mode=block` and
  `I netguard filter pid=N mode=block: no socket but unix and netlink, …`. The file is added to, not started anew.
  After a run from the title to a song, that run's part of the file should be those two lines alone. A `B` line is a
  refusal.
- **Never `RS_NETGUARD=log`** unless the maintainer asks. It lets everything through. The program says
  `log only (RS_NETGUARD=log), nothing refused`, and the start lines say `mode=log-only`. The filter then has the
  kernel log what it would refuse, in the audit log. `settings.env` and `options.env` take no `RS_NETGUARD` line: only
  the environment can set it.
- **The Steam library** runs in stub mode, as the Mac's launcher has it. The program sets `RS_STEAM_MODE=stub` before
  any library loads, where the environment has no mode or an empty one. `crd` is never in `steam/`: the saves are
  seeded without it, and `rs_install.py` deletes any before each start.
- **The online services** are replaced by the offline ones: the `online` override module's nine functions. Enter on
  the title screen leads to the profiles, not to a sign-in dialog (`test_loader.py`).

## Release checks

A release's `tools/release/linux.sh` builds the AppImage in the build container. That runs `make check`: the C tests,
and the game's initializers only where it has the image.

`tools/release/scope.py` knows Linux as an edition. Three kinds of change call for Linux's build and a Linux game run,
listed under "Linux's build" and "Linux's run":

- a change under `linux/`
- a change to Learn & Play's code there: its Win32, D3D9, audio and Steam layers, its online layer and its app, the
  32-bit runtime, and the translator, which the player's PC runs
- a change to a file of the other editions that `linux/Makefile` compiles or reads as it is. Those are the runtime's
  hook points, mid points, files and mods; the built-in fixes; the input queue; the shell's C half and the seam; the
  renderer's OpenGL backend; Cg; the Steam layer and its tests; the guard's rules; the game libraries' AES and online
  stub; and the Mac target's tables.

The setup (`linux/install/`) and the machine report (`linux/first_run.py`) are Python the AppImage carries. They call
for a run alone. The C tests (`linux/test/`) call for the build alone. A run is of each game the change reaches.

The `linux` suite is the Python tests: `test_import_census.py`, `test_first_run.py`, `test_loader.py`,
`test_downloads.py`, and in `linux/install` `test_rs_install.py`, `test_rs_settings.py`, `test_rs_mods.py`,
`test_lp_build_linux.py`, `test_rs_lp.py`, `test_rs_gui.py`, `test_mac_build_linux.py`, `test_rs_mac.py`,
`test_rs_shaders.py`, `test_rs_cards.py` and `test_rs_android.py`.
`tools/release/check.py` runs them on the machine at hand. On a Mac, their x86-64 builds and game runs skip. So
`check.py` lists Linux's build and run as owed, not passed,
and `checks.json` keeps them for the release commit.

- The build is `make -C linux check` here, the release's Linux job, or the Tests workflow's for a pushed commit
  ([On GitHub](#on-github)). It links both games' programs.
- `check-gl`, `check-d3d9` and `lp-check` draw, so they are run by hand, on a PC with a graphics driver.
- The run is an [unattended run](#unattended-runs) in a copy of a set-up home.

**The arm64 AppImage** is made of the same files. So what calls for Linux's build and run calls for arm64's too, under
"arm64 Linux build" and "arm64 Linux run", all but the x86-64 loader and its patches.

- What arm64 alone builds calls for arm64's alone. That is the Mac game's program there and the 64-bit runtime it links:
  `linux/mac/`, `src/translated.c`, `mac_build_linux.py`, `rt64_test.c` and `tools/ws7/recomp/library/`.
- That build is the arm64 AppImage's `make check`, which the release's arm64 job and the Tests workflow's make. By hand,
  it is a build of the game and its run ([The recompiler](#the-recompiler)).

The release tools' test holds the rules to `linux/Makefile`, `lp.mk` and `mac.mk`, and to the lists of what the AppImage
carries for the games' builds.

The AppImage to hand out is built in a container of an old system, so it runs there and on everything newer:

```sh
linux/install/container-build.sh    # podman or docker (CONTAINER_ENGINE for another); the network the first time
```

- **The build and its tests**: it builds the image of `linux/install/Containerfile`: Ubuntu 22.04, glibc 2.35, and SDL
  3.4.20 from its source, checked against its SHA-256. It runs `make all gl check appimage` there, into
  `build/linux-release`. `check` runs the game's initializers only where the tree has the image at `build/steamless`.
  Otherwise, `check`'s last line says they weren't run. The setup's tests passed on that system's Python 3.10
  ([LOG.md](LOG.md), 2026-11-28). To run them there again, run `python3 linux/install/test_rs_install.py` in the same
  image (`rs-rearmed-linux-build`).
- **The C library**: the line `the packaged build asks for GLIBC_2.NN at most; this system has 2.35`, near the end,
  must name 2.35 or lower.
- **What the AppImage carries**, in `usr/share/rs-rearmed/` beside the setup:
  - `BUILD`: the commit, from `git describe --always --dirty`. One that ends in `-dirty` was built from uncommitted
    changes.
  - `LICENSE`, `THIRD_PARTY_NOTICES.md` and `VERSION`
  - `COPYING.LGPLv2.1`: FFmpeg's licence, for the FFmpeg in `usr/lib/rs-rearmed/libRSBink.so`

  It carries nothing of the game. FFmpeg's source and its two patches are beside the AppImage, not in it.
- **It starts**: on a host with FUSE, run `./RS_Re-ARMed-<version>-x86_64.AppImage status`. Without FUSE, as in a
  container, `./RS_Re-ARMed-<version>-x86_64.AppImage --appimage-extract` unpacks it into `squashfs-root/`. Then
  `squashfs-root/AppRun status` must run, and `ls squashfs-root/usr/share/rs-rearmed` shows the files above.

  On the Bazzite PC, the AppImage's `status` ran. The program of that build went through the menus into the Tone
  Designer, with the same 15.6 ms from input to output as before ([LOG.md](LOG.md), 2026-11-28). On a desktop as old
  as the build's system, Linux Mint 21.3 (Ubuntu 22.04's base), with its display and graphics driver, the setup took
  the game from Steam and it was played ([LOG.md](LOG.md), 2026-12-12).

`make -C linux appimage` builds one on the system at hand, for that system and newer. `make -C linux appdir` makes the
same folder unpacked (`build/linux/AppDir`, started as `AppDir/AppRun`). The builder's notes are in
[linux/README.md](../../linux/README.md).
