# Testing the Linux port

This page covers what this repository can test of the Linux edition, and how to run it. It also covers running the
game unattended and by hand. The edition's status is in [PLAN.md](PLAN.md#status). The Mac edition's tests are in
[Mac testing](../mac/TESTING.md), and Learn & Play's in [Windows testing](../windows/TESTING.md).

The usual commands, from the repository's root:

| To | Run | Where |
|---|---|---|
| build the program and run its tests | `make -C linux all check` | x86-64 Linux |
| build and test the renderer and Cg | `make -C linux gl check-gl` | x86-64 Linux |
| run the installer's tests | `python3 -m unittest discover -s linux/install` | anywhere |
| run the Linux Python tests from the Mac's build | `ctest --test-dir build -R '^linux\.'` | a Mac |
| build the AppImage as a release does | `linux/install/container-build.sh` | x86-64 Linux, podman or docker |
| play the game unattended | `rs-rearmed` with `--frames`, `--keys` and `--picture` | x86-64 Linux ([Unattended runs](#unattended-runs)) |
| measure the guitar's delay | `python3 linux/latency_test.py` | x86-64 Linux with PipeWire ([PERFORMANCE.md](PERFORMANCE.md#reproducing)) |

## Tests in the repository

The x86-64 build is `linux/Makefile`, not the root CMake build. It builds on x86-64 Linux alone: anywhere else,
`make -C linux` stops with a line that says so. Its own tests are targets of that `Makefile`. The Python tests run
with `python3` on any machine. The root CMake build on a Mac registers them as CTest tests,
and there what needs x86-64 Linux skips. Build output goes to `build/linux`,
or to another folder with `OUT=DIR`.

```sh
make -C linux check            # the Darwin layer, calls into the game, the patches, the network guard, Steam, the initializers,
                               # and the Python tests of the setup, the import table and the first run
make -C linux check-gl         # the renderer and Cg, where OpenGL's and EGL's headers are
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
  - `errno`, pthreads and Darwin's static initializers, threads, the rune table, Mach, `sysctl`, libc and the files
  - the network refused
  - CoreFoundation's strings, the display's modes and the 4x4 inverse
  - the audio devices and graph, silent, with a made-up backend. It covers the cable's level control, and a made-up
    interface's channels, one of them pulled out while its input runs. It covers an input handed over as the output
    asks: its start from two buffers, a buffer made up and one faded out, a skip, the ring run full, and a stop.
  - vDSP's FFT: PFFFT's at 8,192 points and the radix-2 one at 8, against a DFT in doubles. Forward and inverse, with
    the output over the input.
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
- **Real-time threads**: `make -C linux check` (`linux/test/rt_test.c`). A thread is made real-time as the game's
  audio threads are (`linux/src/audio_common.c`). It runs 400 ms without a pause, twice the limit, twice. Each time,
  the warning makes it ordinary, and five seconds later it is real-time again, with the warning back before the limit.
  The program goes on. Without the warning, the kernel would end it with SIGKILL at 200 ms. Where no thread can be
  made real-time, the test says so and passes. That is the case in a container, or in a program started over SSH,
  which RTKit turns away. Through the user's service manager (`systemd-run --user --wait`), it gets one.
- **The game's initializers**: `make -C linux check`, with the image. It runs `rs-rearmed --init-only` in a home of its
  own (`build/linux/check-home`) with no mods (`RS_LOAD_MODS=0`). The image is mapped and bound, the game's functions
  replaced, and every initializer run. Without the image, its line says they weren't run.
- **zlib and AES**: `make -C linux check`, with the image. `RS_GAME_DIR=` the game's folder adds its archives and
  songs. `linux/test/crypto_test.c` loads the image as the program does, with nothing replaced. It runs what the
  program puts in place of the game's zlib (zlib-ng) and AES (AES-NI) against the game's own, on the same inputs:
  - The shared crypto cases that reach the AES (`shims/game/test/crypto_cases.h`) run on the game's functions and on
    the Linux build's mix, and the transcripts are compared: rijndael, ctr, cfb and preview. With the game's folder,
    every archive's table and the songs' files are added.
  - Both inflate every compressed block of the game's own archives and of one DLC archive in fifty, and made-up
    streams. An error must be the same error. `crc32` is checked too.
  - The time each side took.

  On the Bazzite PC: 140,848 checks, 1,980 archives, 349 songs' files.
- **Renderer**: `make -C linux check-gl`. It runs `shims/opengl`'s offscreen test with every call checked for an
  OpenGL error (`RS_GL_CHECK=1`), and `shims/cg`'s render test on its `arb` and `glsl` backends. Both are built for
  Linux over `libRSSystemGL.so`. They draw, on a GPU or Mesa's software renderer, with no display. The offscreen
  test's render API cases run here on OpenGL (`linux/gl/render_gl.c`). A texture is replaced, hidden and given back:
  on another unit, from a mipmapped texture, and a compressed one. The game's binding, active unit and pixel-store
  state (an unpack buffer bound) must be found as they were.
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
- **Setup**: `python3 linux/install/test_rs_install.py` (ctest `linux.install`). See
  [Installer tests](#installer-tests).
- **Installer's settings**: `python3 linux/install/test_rs_settings.py` (ctest `linux.settings`). See
  [Installer tests](#installer-tests).
- **Title logo**: `python3 tools/loadscreen/test_logo.py` (ctest `loadscreen.logo`). It puts the tag on a made-up
  texture with the standard library alone, as the Linux setup does. Where Pillow, numpy and the Mac's font are, it
  checks `tag.png` against what `rearmed.py` draws.
- **The cable's delay measure**: `python3 tools/latency/test_loop_test.py`. It checks `tools/latency/loop_test.py`'s
  reading of made-up recordings ([Measured runs](#measured-runs)).

The network guard's test is in `make -C linux check` alone.

`make -C linux check` also runs the setup's tests, the import table's and the first run's, with the build system's
Python. In the AppImage's build that is Ubuntu 22.04's 3.10, the oldest a player's system needs to start the setup.
`check` leaves out `test_loader.py`, which builds and runs `check`'s programs itself.

Two of the shared tests in the Mac's CTest run have Linux cases:

- `play-native.cache_overlay` has the Linux menu's list of options: no renderer's choice, and only those of Metal's
  rows that the Linux build has.
- `play-native.gamefiles` has the account Steam last signed in, as Steam for Linux keeps no ticket.

### The recompiler

Not applicable on x86-64: nothing is translated, and the game's own code runs. The recompiler's tests are in
[its README](../recompiler/README.md#tests). An arm64 Linux port would translate the game as the Mac does
([ARM64.md](ARM64.md#tests)).

The x86-64 build takes the recompiler's reading of the game. `linux/check_patch_sites.py` reads the function of each
hook point, mid point and longer edit with the recompiler's disassembler and discovery. The target's edits and mid
points go in, so an edit's branches and a mid point's continuations count. It then checks `linux/patch-sites.tsv` and
`linux/patch-edits.tsv`: where a 5-byte jump can be written, and where a breakpoint has to be. The build makes its
tables from them (`linux/gen_mids.py`, `linux/gen_edits.py`).

It needs the decrypted image, `objdump`, and a Python with capstone (`$PY` below). That is the build's venv
(`build/venv/bin/python`, made as in [step 2 of the Mac's manual build](../mac/details/INSTALL.md#2-python-environment)), or
any Python with `capstone>=5,<6`.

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
  SDL 3. `test_loader.py` builds the program into a folder of its own with no warning, and runs `check`'s programs.
  There they are built with `_FORTIFY_SOURCE=3`, which Ubuntu 24.04's gcc sets unasked. That is glibc's checks of
  buffer sizes, which the container's gcc makes at a lower level.
- checks that the AppImage's program and libraries ask for no newer C library than Ubuntu 22.04's, glibc 2.35.
- keeps the AppImage for a week as the artifact `linux-appimage`, for trying the change.

That is Linux's build of [Release checks](#release-checks) for the commit, which `check.py` on a Mac names as owed.
Where the commit has no Linux edition, the job says so and passes. Its job `Mac` runs `check.py --all` on GitHub's
Mac, this edition's `linux` suite among them, and there what needs x86-64 Linux skips
([Mac testing](../mac/TESTING.md#on-github)).

What it leaves out:

- the game. No image and no game folder are there. So `check` says the game's initializers and the zlib and AES
  against the game's weren't run, and `test_loader.py`'s cases with the image or the game skip.
- `check_patch_sites.py`, which no suite runs
- `check-gl`, which draws
- the AppImage's start
- Linux's run of a release, an [unattended run](#unattended-runs) on a Linux PC

To require the checks before a merge, the repository's owner adds a ruleset (or branch protection) on `main` that
requires the status checks `Mac` and `Linux`. More on them
in [Mac testing](../mac/TESTING.md#on-github).

## Installer tests

The setup and the start (`linux/install/rs_install.py`) have unit tests, and so do the settings page's lists and files
(`linux/install/rs_settings.py`). They run on made-up Steam folders and a made-up game. Nothing in them asks the real
Steam for anything, and they run on any machine. From `linux/install`:

```sh
cd linux/install && python3 -m unittest test_rs_install test_rs_settings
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

  It takes `DISPLAY`, `WAYLAND_DISPLAY`, `XDG_DATA_HOME` and every `RS_` and `LP_` variable out of its environment. So
  when it is started without a terminal (by `systemd-run`, or from an editor), it opens no zenity dialog and no
  installer window. The tests that want a window have a stand-in for zenity.
- **`test_rs_settings.py`** (ctest `linux.settings`) checks:
  - the page's built-in mods and options against the Mac installer's lists in
    `tools/installer/RSReARMedInstaller.swift`: keys, titles, order and defaults. This is skipped where that source
    isn't there, as in a packaged build.
  - the values an option takes
  - `settings.env` and `options.env`, read and written as the launchers have them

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
- a copy of the game on another drive than the home folder

### The installer app

The Linux installer is a window of its own (`linux/install/rs_gui.py`, GTK 3 through PyGObject), modelled on the Mac
installer. The Mac app's screens, launch options and stand-ins
([Windows testing](../windows/TESTING.md#the-installer-app)) don't apply to this window. It has no automated test,
but it draws itself for a test with no person at hand:

```sh
python3 linux/install/rs_install.py installer --home DIR                                    # the window
python3 linux/install/rs_install.py installer --home DIR --screenshot window.png            # drawn, saved as a PNG, closed
python3 linux/install/rs_install.py installer --home DIR --page settings --screenshot s.png # Settings and switches
python3 linux/install/rs_install.py installer --home DIR --run install --screenshot end.png # Install at once, the picture at its end
```

- `--page advanced` is the settings page with Advanced open.
- `--page info` is the settings page with the first option's information bubble open.
- `--run refresh` is Refresh Game Files.

The window asks GitHub for the newest release when it opens. A picture (`--screenshot`) asks only `RS_UPDATE_URL`'s
answer. A test's answer is `RS_UPDATE_URL=file:///…/latest.json`: a release's JSON as GitHub's API gives it. With a
newer `tag_name` and its `html_url`, the title row shows **Version … is available**.

The window needs a display and GTK 3 for Python. Without them, `installer` says so, and says that `setup`, `refresh`
and `run` do the same from a terminal. Its work is `rs_install.py`'s own commands, run as a child with
`--progress-lines`.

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

  The program finds its libraries beside it: `make -C linux all gl` builds what a run needs. The videos' library is
  the game's own, beside the image. The setup or a start copies it there. For the program alone, copy
  `libBink2Macx64.dylib` from the Mac game's `Rocksmith2014.app/Contents/MacOS/` into the image's folder.
- **One game at a time.** `run` holds `logs/running.lock` of its home while the game runs. A second start in that home
  is refused ("RS Re-ARMed is already running.").

### Unattended runs

The program plays its own script, with no keyfifo and no input device. What a run has:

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
  mode. Through `rs_install.py run`, the home's `options.env` can set that.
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
- **`--picture FILE`**: with `--picture-every N`, every Nth frame is saved as `FILE.NNNNNN.ppm`, with the frame number
  in six digits. With `--picture-frame N`, frame N is saved as `FILE`; without either, frame 1. A picture is the window
  as shown, as a PPM: after the render scale's scaling, the sharpening, and the mods' overlay and colour grade. Each
  comes with a line `[rs-rearmed] frame saved: PATH (W x H)`.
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
  ([PLAN.md](PLAN.md), For the maintainer). With `rearmed-mods.so` in `mods/`, the log must have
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

With `--count`, the report has `_BinkOpen` once, and `_BinkDoFrame`, `_BinkNextFrame` and `_BinkGetTrackData` once a
frame of it (960 to frame 4800). The intro's logos aren't Bink: a start without the library has the same pictures, and
no Bink call. Return on Welcome To Rocksmith! starts the new player's questions instead (Have you played Rocksmith
before?). Its sound went to a null sink, recorded with `parec -d NAME.monitor --file-format=wav`: about -70 dB in the
menu, and -35 while the video talks.

**The song list against the Mac's.** With the same game files, the Mac and Linux list the same songs. The exception is
custom songs that share an arrangement ID ([INSTALL.md](INSTALL.md#known-issues)).

To check, a small mod hooked on `menu_focus_step_down` can write out the list's songs when Down is pressed on it. The
list's layout isn't in this repository. On the Mac, the same mod or the search's `N Matches` (`/` on the list) gives
the other side. Compare the keys, not the counts alone. Use copies of the same profile: one of the game's own songs
showed with one copy and not with another ([LOG.md](LOG.md), 2026-12-08).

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
  - With rearmed-mods' Start On Secondary Monitor at the second screen: full screen was on it on Wayland and X11, and
    a window was on it on X11. On Wayland, a window was where KWin put it. So it was at a point near the first
    screen's right edge (1700, 800) on the first screen. Through Xwayland, with the first screen at 200%, it was at the
    settings app's corner of the second (960, 0).
  - Screens of 1280x720 are too small: a 1280x720 window with its title bar fits neither, and KWin keeps it on the
    first.
- **Two players**, **the output device changed during a song**, and **full screen on a second display**, by hand: no
  run is recorded on Linux.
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

### iPhone and iPad

Not applicable. The iPhone and iPad app is the Mac and Learn & Play editions' build. `ios/check.sh` (`ios.compile`)
checks it on a Mac with Xcode's iOS SDKs, and nothing of it builds or runs on Linux. See
[the Mac edition's notes](../mac/TESTING.md#iphone-and-ipad).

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
  ([INSTALL.md](details/INSTALL.md#settings-and-switches)). The four logs are under Advanced there.

The files take only the page's keys, so the other switches below come from the environment alone. All are off unless
set, except the `[darwin]` lines, which are on unless `RS_DARWIN_LOG=0`.

| Switch | What |
|---|---|
| `RS_MODS_LOG=1` | what the built-in fixes apply, and the DLC mounting's end, in lines that start `[rs-mods] `, as on the Mac |
| `RS_AUDIO_LOG=1` | the audio layer's answers to the game (the devices' properties it asks for, the graph, each input's level, start and stop: `[audio] `); the guitar input's policy (`[rs-audio] `); why each sound system before the one used was passed over; the real-time thread's request |
| `RS_STEAM_LOG=1` | the offline Steam library's calls (`[steam-shim]`) |
| `RS_FILE_LOG=1` | each open a mod's file provider served, and each folder listing it added names to (`[rc] file:`). Here also each path found under another letter case, and each `fopen`, `mkdir`, `rename`, `unlink`, `remove` or `chdir` that failed (`[file]`) |
| `RS_NETGUARD_BT=1` | the backtrace of each call the network guard refuses, in `netguard.log` |
| `RS_DARWIN_LOG=0` | none of the `[darwin]` lines, which say what the Darwin layer refused or didn't know (on unless `0`) |
| `RS_GL_FBO_LOG=1` | the framebuffers the game makes, and what is attached to them (`linux/gl/picture_gl.c`) |
| `RS_GL_TEX_LOG=FILE`, `RS_GL_TEX_DUMP=DIR`, `RS_GL_TEX_MARK=HASH,HASH` | the texture log, as on the Mac (`linux/gl/render_gl.c`): each new texture content with its hash, RSMods' checksum, size and format. The lines have the seconds since the start where the Mac's have the frame, and there is no `FILE.draws`. Each content is saved to DIR. Textures of those hashes are drawn solid magenta. |
| `RS_GL_LOG=FILE`, `RS_GL_CHECK=1`, `RS_GL_STATS=1`, `RS_GL_VERBOSE=1`, `RS_GL_DUMP_SHADERS=DIR` | libRSOpenGL's own, compiled into its Linux build: a report of its calls every 2 s and at exit; an OpenGL error check after every call (`check-gl` runs with it); counts; the load and every first error; the sources handed to `glShaderSource` |
| `RS_GL_TRACE_DIR=DIR` and the rest of the Mac's frame tracer | compiled into libRSOpenGL, but nothing ends its frames here. An experiment that called its `rs_tr_frame_end` before each swap (`linux/src/shell.c`) traced the blank second ([LOG.md](LOG.md), 2026-12-10). |
| `RS_CG_LOG=1` | the Cg library's own log |
| `RS_AUDIO_OUTPUT_NODE=NAME`, `RS_AUDIO_ONLY_INPUT=PART` | a test's devices ([Unattended runs](#unattended-runs)) |
| `RS_AUDIO=silent` | no sound system: the game's sound is asked for and dropped |
| `RS_MODS_…=0`, `RS_MODS_BUDGET_MS=N`, the picture and audio options | [INSTALL.md](details/INSTALL.md#settings-and-switches) |
| `--count` | each import's calls counted, and listed at the end |
| `--survey` | with `--boot` or `--run`: a function with no answer is noted and returns 0, and the run goes on, to list what a stage asks for. What follows such a call proves nothing. |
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

`tools/release/scope.py` knows Linux as an edition. Two kinds of change call for Linux's build and a Linux game run,
listed under "Linux's build" and "Linux's run":

- a change under `linux/`
- a change to a file of the other editions that `linux/Makefile` compiles or reads as it is. Those are the runtime's
  hook points, mid points, files and mods; the built-in fixes; the input queue; the shell's C half and the seam; the
  renderer's OpenGL backend; Cg; the Steam layer and its tests; the guard's rules; the game libraries' AES and online
  stub; and the Mac target's tables.

The setup (`linux/install/`) and the machine report (`linux/first_run.py`) are Python the AppImage carries. They call
for a run alone. The C tests (`linux/test/`) call for the build alone.

The `linux` suite is the Python tests: `test_import_census.py`, `test_first_run.py`, `test_loader.py`,
`test_rs_install.py` and `test_rs_settings.py`. `tools/release/check.py` runs them on the machine at hand. On a Mac,
their x86-64 builds and game runs skip. So `check.py` lists Linux's build and run as owed, not passed, and
`checks.json` keeps them for the release commit.

- The build is `make -C linux check` and `check-gl` here, the release's Linux job, or the Tests workflow's for a pushed
  commit ([On GitHub](#on-github)).
- The run is an [unattended run](#unattended-runs) in a copy of a set-up home.

The release tools' test holds the rules to `linux/Makefile`.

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

  It carries nothing of the game, and no FFmpeg: the videos are the game's own library's.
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
