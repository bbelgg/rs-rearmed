# Testing the Windows port

What this repository can test, how to run it, and how the game is run unattended and by hand. The Mac
edition's tests: [Mac testing](../mac/TESTING.md).

## Tests in the repository

None of these needs the game. The probes need Microsoft's or the game's DLLs as inputs; they are read from
where you point them and never copied into the repository. `OUT=DIR` is a build folder outside the tree. The
ctest names are tests of the root CMake build ([Mac testing](../mac/TESTING.md#tests-in-the-repository)).

| Area | Tests | What they check |
|---|---|---|
| Installer | `python3 -m unittest discover -s win-x86/install -p 'test_*.py'` (also ctest `win-x86.install`) | the install steps with stand-ins made by the test: cabinets and self-extracting exes for the redistributables, a Steam folder and its logs, `file://` downloads, the build with a fake translator and compiler, the app's copy of the game files (`game-copy`, `game-refresh`), the app bundle, cleaning; the committed harvester against its SHA-256. `LP_REDIST_REAL=1` also extracts the real DLLs from this Mac's Steam, `LP_GAME_REAL=<depot folder>` checks a real download |
| Offline unpack | `python3 -m unittest discover -s win-x86/unpack -p 'test_*.py'` | the seed container and the QEMU capture against a fake GDB stub. With `RS_UNPACK_EXE`, `RS_UNPACK_SEED` (and `RS_UNPACK_SHA256`) also a whole unpack; skipped without them. The release suite `lp.unpack`; not a CTest test |
| Shader corpus sources | `python3 -m unittest discover -s win-x86/shaders -p 'test_*.py'` (also ctest `win-x86.shaders`) | `lp_shaders` on hand-assembled bytecode at odd offsets: a pair is made for its pixel shader, a shader that isn't there is only counted; `record_programs.py` drops the run's shader numbers and merges. The warm-up itself is `platform.warm.metal` of the [Mac tests](../mac/TESTING.md#tests-in-the-repository) |
| Game files | `python3 tools/play-native/test_gamefiles.py` (also ctest `play-native.gamefiles`) | shared with the Mac edition: the app's own copy of the game files, for both editions, on made-up game folders; the first Rocksmith's DLC found as owned |
| Menu overlay | `python3 tools/play-native/test_cache_overlay.py` (also ctest `play-native.cache_overlay`) | shared with the Mac edition: the menu edits, the psarc and 7z readers and writers, the overlay made from a cache and left out when the cache has the entries; with a real `cache.psarc` (`RS_TEST_CACHE=<depot folder>/cache.psarc`, or the installs' copies) also the real files |
| Players 3 and 4 in the sound banks | `python3 tools/play-native/test_bank_players.py` (also ctest `play-native.bank_players`) | shared with the Mac edition (not released): what is one player's own in made-up banks, and the copies made of it; `bank_players.py` reads this game's banks (`audio/windows` of its `audio.psarc`) unchanged, and `RS_TEST_BANKS` takes a folder of them as it takes the Mac's. `play-native.cache_overlay` has this edition's overlay made with the players' banks from `audio/windows` |
| Built-in mod settings | `python3 tools/play-native/test_settings.py` (also ctest `play-native.settings`) | shared with the Mac edition: `settings.env`, `options.env` and the copy's `steam.env`. This app's reader (`win-x86/app/lp_settings.c`, compiled by the test) and the Mac launchers' readers read the same made-up files and must set and log the same; the same keys in both and in the installer |
| Measuring tools | `python3 tools/perf/test_perf.py` (also ctest `perf.tools`) | shared with the Mac edition: frame-time statistics, the settings file's pins, the report ([Measured runs](#measured-runs)) |
| Installer update | `tools/installer/test_update.sh` (also ctest `installer.update`) | shared with the Mac edition: the installer app replacing itself with a signed newer release, and what it refuses ([Mac testing](../mac/TESTING.md#tests-in-the-repository)) |
| Release tools | `python3 tools/release/test_release.py` (also ctest `release.tools`) | shared with the Mac edition: what a change calls for, and a release's edits and notes |
| Per-game tables | `python3 tools/targets/check.py` (ctest `targets.check` runs `test_targets.py`) | shared with the Mac edition: every name in `mac-x64` and `win-x86`, and every hook point's prototype against the Mac's; the names this edition's own code uses (`win32_overrides.c`) are in `win-x86`, none `unsupported` there; the edits and mid points held to what rearmed-mods' one source for both games needs (`InnerRules`, as on the Mac), among them this edition's injected `Entity_SetScale` calls in groups of their own (`seven_glow`, `seven_barre`) |
| Hook points and mods | `make -C tools/ws7/recomp/test/hooks test OUT=DIR` (also ctest `recomp.hooks`) | shared with the Mac edition, whose page lists the cases ([Mac testing](../mac/TESTING.md#tests-in-the-repository)): `test_hooks32` and `test_shared32` are this edition's runtime, `test_hooks64` and `test_shared64` the Mac's; it also builds `probe_mod.dylib` and `files_mod.dylib` for the game runs |
| Guitar input | ctest `audio.input` (`shims/coreaudio/test`) | shared with the Mac edition: `guitar-input.ini` and the switches, on made-up buffers |
| Test input | ctest `audio.fake`, `audio.fake.off`, `audio.fake.live`, `audio.fake.cables`, `audio.level`, `audio.ios.pick` (`shims/coreaudio/test`) | shared with the Mac edition: `RS_AUDIO_FAKE_INPUT`, `RS_AUDIO_FAKE_CABLES`, the tone, WAV files, a capture's live channels, the device, and when the iOS app asks for a USB input ([Mac testing](../mac/TESTING.md#tests-in-the-repository)) |
| Kernel32 and input | `make -C win-x86/shims/tests test OUT=DIR` | waits (`test_ksync`, run again with `LP_WAKE_ALL=1`): events, mutexes, semaphores, wait-any and wait-all, timeouts, `PulseEvent`, an idle waiter not woken by other objects, a wait keeping objects whose handles are closed; `CloseHandle` against the other handle calls (`test_close`, under the address sanitizer); files (`test_kfile`: paths per thread, finds, the overlay folder, moves, a file a mod's provider serves); the open-file limit from 256 (`test_nofile`, `rc_nofile.h`, shared with the Mac edition); `input_sink` and `set_app_focus` (`test_input`: events held for the game thread, the Mac's values, a pre hook keeping one from the game; `si_io` handed on to the audio layer); the digits of `%f` made two ways (`test_digits`) |
| Audio layer | `make -C win-x86/shims/audio test OUT=DIR` (`test_audio --list` prints the endpoints the game would see) | the WASAPI and winmm faces on CoreAudio: endpoints and names, formats, rings, exclusive event mode, trimming; the hook point `si_io` on the default input (every frame a hook writes reaches the reader in order from the stream's first, and interpolated on a stream at another rate than its device; a buffer changed in place and one of the hook's own, a hook keeping buffers back, an input's `self` over a reopening; its stream comes after waveIn's on the same device, whose buffer is smaller, which a stream once got no sound after); then `test_audio --fake` with `RS_AUDIO_FAKE_INPUT=tone:57,silence`: the test input as an endpoint a channel, capture only, found again by its id, and a guitar input's stream on each channel in real time, the tone (its peak, its zero crossings) and the silence |
| Steam face | `make -C win-x86/shims/steam test OUT=DIR` | the guest ABI end to end (`test_steam32`): exports, interface vtables, `thiscall`, callbacks and call results |
| Online layer | `make -C win-x86/online test OUT=DIR` | the three vtables in guest memory with fake game functions: every replaced slot, the posted events, a layout that does not match left alone |
| D3D9 layer | `win-x86/test/d3d9_test.sh <cmake build dir> [out dir]` (needs `cmake --build <dir> --target opengl`) | the layer's host test on both libRSOpenGL backends: fixed-function draws checked pixel by pixel, every stage operation, lights, fog, generated texture coordinates, the draw-time upload of dynamic buffers, the wait in Present while the window is hidden |
| Window rules | `cc -I win-x86/app win-x86/test/lp_screen_test.c win-x86/app/lp_screen.c -o lp_screen_test && ./lp_screen_test` | the window mode a style or back buffer means, `RS_FULLSCREEN`, sizes on a small screen and with Retina pixels, the pointer in a letterboxed back buffer, `RS_WINDOW_ANY_SHAPE` and the resolution a resized window asks for |
| iOS build | `ios/check.sh` (needs Xcode's iOS SDKs; skipped without them) | what of the iPhone and iPad build needs no game, for the device and the simulator: `ios/build_lp.sh`'s `gl`, `shims` and `runtime` steps, the app's source, a link of all of it in which only the game's own symbols are missing, and `ios/RSReARMed.xcodeproj` against `ios/project.yml` (with XcodeGen). The translation, the app's bundle and a run on a device need the game ([ios/README.md](../../ios/README.md)) |
| CRT | `win-x86/crt/tests/build.sh <msvcr100.dll> [<msvcp100.dll>] OUT`, then `OUT/crt_probe <msvcr100.dll> [<msvcp100.dll>] [-v] [-bench] [-eh OUT/eh.dll]` | the translated CRT without the game: start-up, heap, strings, `printf`/`sscanf`, iostreams, `DllMain` attach and detach; `math_probe` (linked in): every native math override against the translated export (result bits, errno, x87 depth, return address); `fmt_probe` (linked in): the native formatting overrides against the translated exports, byte for byte, with each count around the output's length; `-bench` times them; it builds on the Mac and on x86-64 Linux (with clang); `-eh`: C++ throw and catch, unwinding through inner frames, `__except`, `setjmp` and `longjmp` on that CRT (`test/x86/ehcases.py`, needs clang's i386 PE target) |
| D3DX | `win-x86/d3dx/tests/build.sh <dir with the DLLs> OUT [<cmake dir>]`, then `OUT/d3dx_probe OUT [-v] [step ...]` | the translated d3dx9_42 and D3DCompiler_42: matrices, buffers, the assembler, the HLSL compiler and constant tables, image info, an effect against the D3D9 layer |
| Bink | `win-x86/bink/tests/build.sh <bink2w32.dll> OUT <cmake dir>`, then `OUT/bink_probe OUT/in/bink2w32.dll <file.bk2> [-n frames] [-png out.png] [-wait]` | the translated Bink on the game's Win32 seam: header, every frame a picture, the PCM; `.bk2` files come from the game's `video.psarc` and `etudes.psarc` (`tools/psarc_extract.py <psarc> <dir> --match .bk2`). The audio check wants a peak over 64 in the frames it decodes, so a video that opens quietly fails it with `-n 60`: use another video or more frames |

On x86-64 Linux, for Learn & Play on Linux (not released), the kernel32 and input tests, the Steam face's, the online
layer's and the hook tests (but `test_fftsetup`, the Mac's alone) build with gcc or clang (`CC=`, `CXX=`) and the
names of macOS from `linux/compat`, and pass. There the D3D9 layer's host test is `make -C linux check-d3d9`, on the
OpenGL backend; `make -C linux lp-check` checks the program without the game (its window, with the pictures under
`xvfb-run` and the context handed between threads; its start, the guard and its filter first; the names a mod and
the sound servers' modules look up); and the audio layer's test runs on the Linux edition's sound,
`make -C linux check-lp-audio` ([Linux testing](../linux/TESTING.md#tests-in-the-repository)). The installer's tests
pass there too, with `cab.py` reading the cabinets (`test_cab.py`), and the Linux setup and its build driver have
their own ([Linux testing](../linux/TESTING.md#installer-tests)). The iOS build and the CRT, D3DX and Bink probes
have not been tried on Linux.

### The recompiler

The 32-bit front end's differential test runs each translated function and the original bytes under
Unicorn and compares the end state ([recompiler](../recompiler/README.md#tests)). It needs a Python with
Capstone and Unicorn (`$PY` below): a Learn & Play build's venv has both (`win-x86/install/requirements.txt`),
the root `requirements.txt` has no Unicorn.

```sh
cd tools/ws7/recomp
UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.handcases --out DIR                    # no DLL needed (release suite hand32)
UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.innercases --out DIR                   # edits and mid points, no DLL (inner32)
UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.spillcases [IMAGE.dll] --out DIR      # what rc_ctx holds at calls (spill32)
"$PY" -m test.x64.innercases --out DIR                                        # the same for the Mac's front end (ctest recomp.inner64)
UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.difftest IMAGE.dll --out DIR --cases 6 --jobs 8
```

`difftest` takes the DLLs from the command line or `RC32_TEST_DLLS` and skips without one. The usual inputs are
the plain DLLs in the game folder (`bink2w32.dll`, `steam_api.dll`, `systemdetection.dll`) and `msvcr100.dll`
from the redistributables. None of the four shows a mismatch, so any mismatch is new and worth reading. A case
where the reference is known not to be hardware counts as `reference_limit`, not as a match: 32 of
`msvcr100.dll`'s, 5 of `steam_api.dll`'s. `msvcr100.dll` leaves out its import slots: what Unicorn runs there is
the value bound to the slot, what was translated is the file's bytes. Every math export an image imports is a
native override (`win32_crtmath.c`), so the translated ones do not run in the game either way.

On x86-64 Linux (not released) the same commands pass with `CC=gcc` or `CC=clang`. Run on Wine's 32-bit DLLs,
`ucrtbase.dll` shows 9 mismatches that are Unicorn's, the same on the Mac
([Linux testing](../linux/TESTING.md#the-recompiler) lists them).

The app build's checks, the seam unit test and the translation's determinism are the Mac edition's:
[Mac testing](../mac/TESTING.md#the-recompiler).

### On GitHub

The **Tests** workflow (`.github/workflows/tests.yml`) runs on every push to a branch and every pull request, on
GitHub's Mac: `tools/release/check.py --all`, which has this page's suites (`lp.*`, `hand32`, `inner32`, `spill32`) beside
the Mac edition's and the shared ones, with a venv that has Unicorn and pefile, so none of them skips for want of
them ([Mac testing](../mac/TESTING.md#on-github) says how it runs, and how its checks are made required).

What it leaves out: whatever needs the game or Microsoft's DLLs. Learn & Play's translation and build
(`tools/play-native/learn-play.sh`), the 32-bit `difftest`, the CRT, D3DX and Bink probes, a whole unpack
(`RS_UNPACK_EXE`), `LP_REDIST_REAL` and `LP_GAME_REAL`, and the game runs. And as GitHub's Mac has no OpenGL, the
D3D9 layer's run on the GL backend: `lp.d3d9` runs on Metal alone there (`RS_VIRTUAL_MAC`). A virtual Mac keeps no
real time under load, so there `lp.d3d9` leaves out its checks that `Present` waits no longer than it should, and
`lp.audio` its checks that a stream did at least so much in its time.

## Installer tests

Besides the unit tests above, the install is checked by running `tools/play-native/learn-play.sh` with a
test build folder (`RS_BUILD_DIR`) and a test app path (`LP_NATIVE_APP`); the app then still uses
`~/Library/Application Support/RS Re-ARMed/learn-play` unless it is started with `LP_HOME`. The installer
app's window has no automated test; its preferences go to the real user's defaults even with a test `HOME`, and
what is the same for both games (the previews of a run's end, the installer replacing itself, the check of the
download, a test home on another disk) is in [Mac testing](../mac/TESTING.md#installer-tests).

### The installer app

One app installs both games; this is how each screen is driven, with the computer-use `app_*` tools (bundle
id `io.github.bbelgg.rs-rearmed.installer`), in the standalone form a user gets. The app is copied out of the
repository, so that it downloads its source, and started from a shell, so that it takes these:

```bash
env HOME=<test home> CFFIXED_USER_HOME=<test home> TMPDIR=<folder> \
    RS_STEAM_DIR="<real home>/Library/Application Support/Steam" RS_SOURCE_URL=file://<source.tar.gz> \
    "<copy>/RS Re-ARMed Installer.app/Contents/MacOS/RS Re-ARMed Installer" -BuildFolder <folder> -Game learnplay
```

- `RS_SOURCE_URL`: a `git archive --prefix=rs-rearmed/` of the commit under test, for the tag that isn't
  published yet. Delete `.installer-version` in the source folder to make it unpack a new one. It has to be the
  commit the app was built at: the app checks the download against the digest `build.sh` built in.
- `RS_INSTALLER_PREVIEW=installed|failed|update|updated`: the window as such a run leaves it, with nothing run
  ([Mac testing](../mac/TESTING.md#installer-tests), which also says how to look at it as a build with an older SDK).
- `RS_UPDATE_URL`: the answer to "which release is the newest", for a test of the installer replacing itself
  ([Mac testing](../mac/TESTING.md#installer-tests)).
- `-BuildFolder`: typing into the field does not work from the background (`app_click` then `app_type` is
  refused), so the folder comes as a launch argument. Starting a run writes it to the real defaults: note
  `defaults read io.github.bbelgg.rs-rearmed.installer` first and put `BuildFolder` back afterwards.
- `-Game learnplay` or `-Game mac`: the game, without touching the real defaults.
- `RS_STEAM_DIR`: a fake `HOME` must not lose Steam. `steam_command` runs Steam's launcher with the home Steam's
  folder is in, so the running Steam gets the command; with the fake home it would start a second, new Steam.
- **Screens**: Build & Install is `app_click` by element index; the box above the log is plain AX buttons (the
  first button, then Stop); alerts are a window of their own (`app_list_windows`, then `app_screenshot` with its
  `window_id`). The app's Quit menu item reads as disabled from the background; the window's close button works.
  Steam's windows are not listed by `app_list_windows`, and it has no menu bar for `app_menu`: read its logs.
- **Settings and switches…**: the button on the Renderer row, or the app menu's item through `app_menu`. The
  checkboxes, popups, fields and the sheet's buttons are plain AX elements; Save writes `settings.env` and
  `options.env` in the test home's `RS Re-ARMed/` or `RS Re-ARMed/learn-play/`, and Reset to Defaults with Save
  removes them. Advanced starts collapsed behind Show advanced options, unless one of its switches is set.
- **Skip on Preparing shaders**: the step is 16 s on Learn & Play, so put a `sleep` at the top of the build
  folder's copy of `warm-shaders.sh`; Build Again takes under a minute and leaves it there. The box says the
  shaders are not prepared. A finished run, then Build Again and Skip, is the case to try.

Every message of the box can be seen without touching Steam, with stand-ins:

| Stand-in | What it does |
|---|---|
| `RS_STEAM_DIR=<folder>` | Steam's folder, with `logs/connection_log.txt`, `logs/console_log.txt` and `config/loginusers.vdf` written by hand: a `[Logged On, 4, 7] [U:1:43] ...` line signs in, a new account number is another account |
| `LP_STEAM_EXE=<script>` | Steam's launcher. The script writes to `console_log.txt` what Steam would (`Downloading depot 221683 (103 files, 5363 MB) ...`, `Depot download failed : missing license for depot (No subscription) `, `Depot download complete : "..." (manifest 1) `) and clones the clean depot into `steamapps/content/app_221680/`. When the path doesn't exist, Steam isn't installed |
| `LP_STEAM_PROCESS=<name>` | the process that counts as Steam: a small compiled program under that name (a copy of `/bin/sleep` is killed by macOS). Have it running before Build & Install: with it not running, the DLC step opens the real Steam by its bundle identifier, which `LP_STEAM_EXE` doesn't stand in for |
| `RS_GAME_PROCESS=<name>` | the process that counts as the game running, so a copy or refresh in a test isn't refused because the real game runs |
| `RS_XCODE_SELECT=<script>` | fails `-p` until a file is there: Apple's tools missing and arriving |
| `RS_XCODEBUILD=<script>` | with `RS_XCODE_SELECT` printing a path in a `.app`: Xcode not set up. Exit 69 until a file is there. Stop before the run goes on: with the real Steam the next step would fetch DLC |
| `RS_MAC_TARGET=<target.toml>` | the Mac edition's figures for its download ([Mac testing](../mac/TESTING.md#installer-tests)): a made-up program's `exe_size` and `exe_sha256`, or a huge `depot_disk_bytes` for no room |
| `LP_CONFIG=<target.toml with a huge depot_disk_bytes>` | no room. Change the file with an atomic `mv` while the alert is up (a `cp` can be read half written), then Check Again |

With the real Steam:

- **A fresh download**: `content` in `Steam.AppBundle/Steam/Contents/MacOS/steamapps` is a link: point it at an
  empty folder, and back as soon as the Copying step is over (on the test home's disk the copy is clones and
  stays). Don't send a second `+download_depot` while one runs: every chunk is fetched twice and Steam's log
  fills with assertions.
- **Fetching DLC** writes to Steam's content folder like the game: point the link at a test folder first, always.
  A first run on a depot folder of its own is also the way to see `Downloading your DLC… 16 of 73`, Stop in the
  middle, and Build & Install going on from there (`dlc-fetched.json` in `LP_HOME`).
- **Never test "no link" on a Mac whose startup disk has room for the depot**: the check passes, as it should,
  and Steam really does download to the internal disk. Stopping that needs Steam force-quit (`steam_osx
  -shutdown` and `steam://ExitSteam` wait for the download to end).
- A run that reaches the build needs the gate: `startup-space` says no on a Mac short of free space, so a test
  there goes through **Go On Anyway**.

**A whole first install** with a stand-in Steam folder (the account that owns the game not signed in):
`RS_STEAM_DIR` at a folder with `logs/console_log.txt`, a `[Logged On, 4, 7]` line in `logs/connection_log.txt`
and `steamapps/content` a link to a real download of the depot and DLC, so `game-locate` finds them and Steam
isn't asked. No `_CommonRedist` there, so the redistributables come from Microsoft, and no account, so
`steam.env` has no `RS_STEAM_ID` and the copied saves aren't seen ("New profile" only): add the line by hand, as
a real install writes it. A new build is a new app to macOS: with the game files on another disk its first start
stands still, in `open`, until someone answers the removable volume question. The Mac edition's new builds also
stand still at their audio start until someone answers the microphone question; not yet seen here.

**Cases**, through the window: Install Steam, Steam is starting, Sign in to Steam, the wrong account and then
the right one, One step in Steam, Try Again, Stop and Build & Install after it, no room with Choose Folder…,
Cancel and Check Again, Apple's tools missing and arriving, Steam's failure retried and then the failure alert,
closing the window during a run; with the real Steam, the account that doesn't own Learn & Play, a whole
first-time run with the owning account, the DLC step with its Stop and resume, and a Steam told to quit during
the download. Not tried: a really small disk (`hdiutil attach` is refused in an agent's sandbox).

## Game runs

Use a copy of the build and a user folder of its own, so a rebuild or a run does not touch the installed
game or your progress. A build's `out/rs2014_lp` runs directly:

```sh
LP_GAME_DIR=<game folder> LP_USER_DIR=<test user folder> RS_STEAM_DATA_DIR=<test steam folder> \
  <build>/out/rs2014_lp 2> log.txt
```

- **The installed app** takes a folder of its own with `open -n --env LP_HOME=<folder> <app>`: give it a copy of
  the game files (`lp_install.py game-copy GAME --dest <folder>/game`, clones on the same volume) or pass
  `--env LP_GAME_DIR=<game folder>`, which reads that folder as it is (no copy check); `--env` passes any other
  variable. A binary outside the app reads no `LP_HOME`: without `LP_GAME_DIR` it looks for `out/game`, and
  shows a grey screen.
- **A profile**: an empty user folder stops at "Enter new profile name". Copy a test folder's `<account>/221680`
  into `RS_STEAM_DATA_DIR` and set `RS_STEAM_ID` to that account's ID. With `HOME` and `CFFIXED_USER_HOME` at a
  test home and no `RS_STEAM_ID` the Steam folder is `steam/1`, so a profile under another ID is not seen. With
  the real `HOME`, `RS_STEAM_DATA_DIR` alone is not a test folder: the Steam layer takes the account from
  Steam's `loginusers.vdf` and copies that account's saves into an empty folder (without `crd`). Keep a copy of
  `steam/`: a run that goes astray can change or delete the profile.
- **A changed game file**: run with a game folder of its own (`cp -Rc` clones it; set `LP_GAME_DIR`) rather than
  changing the installed copy. With the game files on another APFS drive, `game-copy --dest` makes `game/` a
  link to that drive; `RS_GAME_COPY_DIR=home` makes a real copy at DEST, or moves the one on the drive there.
- **Another volume and `open`**: a bundle without the permission stops in `open()` at its first look at that
  volume, with no window, until macOS's question is answered. It is not a hang; start the executable directly,
  or keep the app, its home and the game copy on the internal disk.
- A test copy of the app has the installed app's bundle id, so the computer-use tools find no window of it:
  snapshots are the way to see it.
- Before reporting a game bug, check whether the original game does the same on Windows. On a loaded machine a
  song may end by itself a few seconds in ([PLAN.md](PLAN.md#open-issues)): look at `uptime` first.

### Unattended runs

`LP_INPUT_SCRIPT` plays key presses (`win-x86/shims/win32_input.c`), comma-separated steps:

- `seconds:mac-keycode` presses a key for 100 ms, that many seconds after the window appeared or the last
  wait ended (not after the step before). Key codes are hex: Return `24`, Esc `35`, forward delete `75`, Shift
  `38`, Ctrl `3b`, Down `7d`, Up `7e`, Right `7c`; letters as on a Mac keyboard (`02,00,2d,08` is `danc`,
  `00,2e,1f,0f` `amor`).
- `@text` waits until `text` appears in the log, from the press of the last key on (at most `LP_INPUT_WAIT` seconds,
  default 120). `@callback 1101` (the Steam stats callback, logged with `RS_STEAM_LOG=1`) means the title screen takes
  keys; `@DLC:` (with `RS_MODS_LOG=1`, the `[rs-mods] DLC: N archives mounted in F frames, T s` line) is the end of the DLC mounting,
  after the profile has loaded: every archive is mounted and every song is in the lists by then. Another `DLC:`
  line can come first when something went wrong (a wait given up, archives not mounted, a file question answered
  wrong): `@archives mounted in` waits for the end's own line.

The script's log lines carry the seconds since it started and the wall time, to match them with snapshots. The
verified script, from the title to the note highway (title, profile, Learn a Song, the song, Play Song, Skip
Tuner, "Yes, continue without tuning"), which `tools/release/smoke.sh --lp` runs:

```
RS_STEAM_LOG=1 LP_INPUT_SCRIPT='@callback 1101,3:24,10:24,20:24,32:24,44:24,62:75,68:24'
```

A Return has been lost as late as 35 s after the title came up, so longer scripts keep a margin and wait for
the DLC (add `RS_MODS_LOG=1`):

| Route | Script |
|---|---|
| Search `danc`, the first match, to the highway | `@callback 1101,40:24,46:24,@DLC:,10:24,20:38,24:02,26:00,28:2d,30:08,34:24,46:24,64:75,70:24` |
| The same, the fourth row of the matches | `...,30:08,33:7d,35:7d,37:7d,40:24,52:24,70:75,76:24` |
| Path/Input, INPUT to its last value | `@callback 1101,40:24,46:24,@DLC:,10:3b,15:7d,19:7c,23:7c,27:7c` |
| Enumerate, then search `amor` and play | `@callback 1101,40:24,46:24,@DLC:,10:7d,14:24,22:24,27:7e,31:24,41:38,45:00,47:2e,49:1f,51:0f,55:24,67:24,85:75,91:24` |
| A game folder with no `dlc` songs (a clean depot), the first song | `@callback 1101,40:24,46:24,75:24,90:24,102:24,122:75,128:24` |
| No profile: New profile, a letter, Return | `@callback 1101,25:24,32:24,38:00,41:24,@DLC:` |
| The menus' pauses: into Learn a Song and back (a profile save) twice, then into Lessons' technique list and back | `@callback 1101,40:24,46:24,@archives mounted in,10:24,25:35,40:24,55:35,65:7d,66:7d,67:7d,68:7d,70:24,85:35` |
| Leaving the stage over and over (rounds of 74 s) | `...,@DLC:,10:24,22:24,34:24,52:75,58:24,86:35,89:7d,90:7d,91:7d,92:7d,94:24,108:24,126:75,132:24,160:35,...` |

Beside it:

- **`LP_WINDOW_SCRIPT=20:900x700,30:toggle`** resizes the window and toggles full screen at those seconds (a
  resize is the end of a user's drag: the log has `asked for as the game's resolution`, `d3d9: Reset 900x700`
  and `the game draws 900x700 at its own shape`); `quit`, `unfocus` and `focus` are the same steps as Command-Q
  and the window losing and regaining the keyboard, `audio` as the system's default output changing.
- **The test input** (`RS_AUDIO_FAKE_INPUT`): the Mac edition's device, entries, log lines and findings
  ([Mac testing](../mac/TESTING.md#unattended-runs)); here the log also has a `WASAPI capture: "RS Re-ARMed Test
  Input channel 1" 48000 Hz x 1 float32, ...` line for each channel the game opens. From the title to the tuner and
  Calibrate, on a test profile whose input is channel 1 (`RS_MODS_LOG=1`):
  `@callback 1101,40:24,46:24,@DLC:,10:31,13:7d,15:7d,17:24,25:24,35:24` (Space, Down twice to TUNER, Return,
  Return on E STANDARD, then Return on the tuner); with `RS_AUDIO_FAKE_INPUT=calibrate` the calibration ends by
  itself and the tuner comes back, with a tone it waits at "LOUDER!" and Esc (`35`) cancels it. A run's own copy of
  the profile (`RS_STEAM_DATA_DIR`, `LP_USER_DIR`) keeps a shared test folder's input as it was.
- **Test cables** (`RS_AUDIO_FAKE_CABLES`): the Mac edition's Real Tone Cables that aren't there, a device each
  ([Mac testing](../mac/TESTING.md#unattended-runs)), opened as the test input is, with no HAL unit; not yet run with
  this game.
- **`LP_OFFSCREEN=1`** runs without a window and starts neither script, so the game stays on the title screen
  and a `quit` step never comes. Use `RS_FULLSCREEN=0` for a scripted run.
- **`tools/ws8/keyfifo`** takes keys one at a time while the game runs, to find a route rather than repeat one.
  Its commands and how to start it are in [Mac testing](../mac/TESTING.md#unattended-runs): `rs2014_lp` with
  `RS_KEY_FIFO=FILE` and `DYLD_INSERT_LIBRARIES=<dir>/libkeyfifo.dylib` exported, then `echo "key return" >
  FILE`. In this edition Shift and Ctrl are `lpshift` and `lpctrl`. Send `front` before keys, or the game takes
  none. If the log says `lp: the window is hidden` at the title, keys don't arrive, `front` and
  `RS_KEY_DIRECT=1` included: click the window and press Return by hand, then go on.
- **Seeing a run**: snapshots, frame times and rearmed-mods' `menu:` lines, as on the Mac
  (`RS_GL_SNAPSHOT_DIR=DIR RS_GL_SNAPSHOT_SECS=3`, `RS_GL_FRAMETIMES=FILE`; `rearmed-mods.dylib` in
  `<LP_HOME>/mods/`, `RSMods.ini` in the game folder, `RS_MODS_LOG=1`). For anything measured keep the game's
  window in front (keyfifo's `front`, and nothing else activated during the run): the full-screen window hides
  when another app is active, and frame rate and CPU then are not a player's.
- **Display sleep**: during a run with a window, `pmset -g assertions` lists `rs2014_lp` with
  `NoDisplaySleepAssertion`, gone after the quit. Waiting out a real screen saver timeout has not been tried.

**The screens by key**, from the start to the note highway (the `menu:` name in brackets). The times are what
test runs showed: wait for the `menu:` line, or look at a snapshot, rather than count on them.

| Screen | Keys | Notes |
|---|---|---|
| Title (TitleScreen) | Return | up about 9 s after the start with the intro skip, "ENTER Begin" at about 15 s; about 30 s with the intro. 10 s after `menu: TitleScreen` or the `callback 1101` line is safe |
| Profile list (ProfileSelect) | Return | `fwddelete` here deletes the profile. With no profile, Return starts a new one (below). With rearmed-mods' `ForceProfileLoad` the game goes to the main menu by itself |
| Main menu (MainMenu) | Return on LEARN A SONG | up about 20 s after the profile; wait for `[rs-mods] DLC:` and 10 s more. The list is the Mac's ([Mac testing](../mac/TESTING.md#unattended-runs)). Now and then "The Ubisoft servers are not available" comes up over it and takes a Return: run again |
| Technique list (GE_TechniqueList) | from the main menu, Down four times from LEARN A SONG to LESSONS, Return; Esc goes back | the main menu keeps LEARN A SONG highlighted when Learn a Song is left with Esc |
| Mission notices (MissionMenu) | Return on each | Mission Complete, New Mission, on a profile that has them |
| Song list (LearnASong_Songs) | Shift, the letters, Down, Return | Shift opens the search (`/` on the Mac). The default sort is DATE ADDED, so search rather than count rows. Letters 1.5-2 s apart, the second of two equal letters a second later; a letter is dropped now and then, so read the search text in a snapshot. Esc clears the search (with no match it closes it), and Esc with it closed leaves the list. A new account owns no DLC: Down to the first song with no DLC tag |
| Song page (LearnASong_SongOptions) | Return on Play Song | a song with only an Alternate Lead shows an X instead of a percentage on the Lead path; it still plays |
| Tuner (LearnASong_PreSongTuner) | `fwddelete`, then Return | up about 30 s after Play Song on a warm cache. `fwddelete` (`75` in a script) is Skip Tuner, Return answers "Yes, continue without tuning". Return on the tuner itself starts Calibration, which waits for a guitar (Esc cancels) |
| "TUNE UP!" (SelectionListDialog) | Return | instead of the tuner on a profile with no input (DISCONNECTED) |
| Note highway (LearnASong_Game) | | 15-30 s after the tuner |

- **A new profile**: Return on New profile, a letter, Return. "Have you played Rocksmith before?": Down, Return
  on YES. "Would you like to brush up": Down, Return on NO. Return on LEAD GUITAR, RIGHT-HANDED and 3+3. Input
  selection: DIRECT CONNECT lists the inputs and goes on to Calibration, which needs a guitar (Esc comes back),
  so without one take DISCONNECTED (Down twice from REAL TONE CABLE, Return), Return on its two pages and on its
  notice over the main menu. Return on the Welcome notice and on New Mission.
- **Path/Input** (Ctrl on the main menu): Down to INPUT, Right steps REAL TONE CABLE, MICROPHONE, DISCONNECTED,
  DIRECT CONNECT; on DIRECT CONNECT, Down and Return list the inputs (10 rows and no more, with no scrolling)
  and Return takes one, shown as CURRENT INPUT. Esc asks "Calibrate now?" for a new input: Down, Return on "Not
  now" saves the profile; a second Esc cancels the question and stays on Path/Input. The choice reaches the
  profile only when the game saves it: a kill loses it.
- **In a song**: Esc opens the pause menu (LearnASong_Pause): RESUME, RESTART, TUNER, MIXER, CHORDS, EXIT (TUNER
  and MIXER greyed without an input, and four Downs reach EXIT: look at a snapshot before Return). EXIT leaves
  for the song's page in about 8 s, with no dialog; Esc there is the list, Esc again clears its search. Space in
  the pause menu is Riff Repeater (LearnASong_RiffRepeater, with a notice the first time): Down twice to SPEED,
  Left moves it, `key fwddelete` resumes. A finished song shows notices that each take Return, and a Return too
  many starts the next song; a DISCONNECTED song ends on the song's page, with no score screen.
- **The other modes**: SESSION MODE: a first visit shows two notices; Space starts it, then the tuner; Esc, Down,
  Return ends it. NONSTOP PLAY: Return on START, the tuner, the song; Esc pauses with SKIP on top. LESSONS: Down
  to a lesson, Return twice; Esc, Down, Return leaves. A lesson with practice (Bass 101, the third Down from the
  first video one): Return twice, Skip Tuner, Return; Esc there gives RESUME LESSON, EXIT LESSON, RESTART
  LESSON, TUNER, TECHNIQUE GUIDE, MIXER. GUITARCADE: as the Mac edition's route, to the game's tuner, Skip Tuner
  (forward delete) and Return on its warning; the game's "MAKE SOME NOISE!" then waits for a guitar (Esc goes
  back). A Return on the tuner is Calibrate. SCORE ATTACK works without a guitar: Return on the song, Return on
  EASY, Skip Tuner, Return; three strikes end it about 30 s in, and Return goes back to the list. MULTIPLAYER:
  Return on the notice MULTIPLAYER INPUT SUPPORT, on the second profile, on CONTINUE, on the mode and the first
  song, on Play Song, Skip Tuner, Return: a split-screen song; Player 2's profile needs an input, or it stops at
  "It sounds like Player 2's cable is unplugged". TONE DESIGNER: Return on EDIT TONE.
- **The lists**: as the Mac edition's ([Mac testing](../mac/TESTING.md#unattended-runs)), screen for screen and
  with the same `menu:` names: the profile list, Nonstop Play's SONG LIST EDITOR, and the Tone Designer's
  categories and gear behind EDIT TONE, a slot and CHANGE. The same care with keys in a screen's first seconds,
  and the key's name is `esc` here too.
- **ADV DISPLAY SETTINGS** (RS Re-ARMed's options): Space on the main menu, Down three times to OPTIONS, Return, Down
  three times to ADV DISPLAY SETTINGS, Return. RS Re-ARMed's rows come after the game's own six (FRAME RATE is Down six
  times); Return on one opens it, Left and Right move a slider, Return ticks a checkbox, and Esc goes back to the list.
  Each change is a `[rs-mods] menu options:` line in the log, with the switch and its value (and `, at once` for
  SHARPENING, ANTI-ALIASING, TEXTURE FILTERING and COLOR, which change the picture as soon as Edit Setting closes, with
  an `[rs-mtl]` line from the renderer); the menu's first opening logs `menu options: 11 in Adv Display Settings` (11
  on Linux too, [its own list](../linux/DESIGN.md#built-in-fixes-and-mods), whose ANTI-ALIASING is Down fourteen times).
  A build started without the app writes `options.env` to `LP_HOME` only when it is set. With the mouse, as in the Mac
  edition ([its page](../mac/TESTING.md)): the scroll bar at x 686, a row at x 250 (a press opens it), and Esc while the
  button is held leaves no drag behind.
- **Tools** (Space on the main menu): OPTIONS (Down 3), VISUAL SETTINGS (Down 2), VENUE MODE (Down 7), Return,
  Return on On: from then on a song opens a portal to a venue about 30 s in, with or without a guitar. Esc four
  times to the menu. The rooms of Session Mode are reverbs, not venues.
- **Quitting**: Esc on the main menu, Return on "Yes, quit" goes to the title, not out of the game; Esc there
  and Return on EXIT GAME is the game's own Exit, which saves the profile. keyfifo's `quit` ends the run.

**Checks that have a route.** What is the same in both editions is said once, in
[Mac testing](../mac/TESTING.md#unattended-runs), log lines included; this is what differs here.

- **No intro screens** (`RS_MODS_INTRO`): snapshots every 3 s show what the log line doesn't. With
  `RS_MODS_INTRO=0` the Ubisoft logo is up at about 6 s and the title at about 30 s. The failure to look for is
  an empty screen after the loading screen.
- **Auto Save warning** (`RS_MODS_AUTOSAVE`): with `RS_MODS_AUTOSAVE=0` "WARNING! This game uses an auto save
  feature" comes after "Loading profile…" and clears itself about 4 s later, so take snapshots every 2 s.
  `RC_HOOK_TRACE=autosave_warning` shows the handler either way. Not checked: a Real Tone cable or Microphone
  profile, and the tuner with the switch off.
- **Frame rate fixes** (`RS_MODS_FRAME_RATE`): the log has `[rs-mods] frame rate: on, 8 of 8 points`, and
  `[rs-mods] frame rate: off` with `RS_MODS_FRAME_RATE=0`. `RS_FPS=120` makes the frames short enough for the
  hooks to act on a 60 Hz screen: the log then has `lp: RS_FPS=120: a frame every 8.33 ms, vsync off`, and with
  `LP_FRAME_LOG=100` the rate every 10 s (one run, on a 75 Hz display: 119-120 fps in the menus, and 90-107 in
  the song's first seconds, which had first-use stalls in them). A route to the highway goes through the tuner
  with them. What they do takes a guitar, by hand, as in the [Mac edition](../mac/TESTING.md#unattended-runs).
  Not done yet.
- **A mod's hook on the guitar input** (`si_io`): no guitar is needed to see that the game hears what a hook writes.
  A test mod that fills each buffer with a quiet sine of 110 Hz (the open A string, MIDI note 45; a peak of 0.05 is
  enough) and rearmed-mods with Show Current Note on: its `[rsmods] game note: 45` lines come from the main menu on
  and through the song, with `RS_MODS_LOG=1`. With rearmed-mods' Drop Pedal at -2 after it they say 43. One run each
  on the route to the highway, the Mac's microphone as the input: 375 buffers a second of 128 mono frames for each
  input the game has open, on a thread that is not the game's. Not done yet: a guitar, a cable, two players, a
  device that does not run at 48 kHz (the audio layer's test has the hooks on a stream at another rate than its
  device, without the game).
- **Skip Tuner in the Guitarcade** (`RS_MODS_GUITARCADE_SKIP`): the Mac edition's check and its keys; the log's
  screens were the same here, to `menu: Guitarcade_Game`. Not run: the switch off, leaving the game, and a game
  played after a skip.
- **The white loading screen** (`RS_MODS_MENU_RETRY`) and **Learn a Song with more than five arrangements**
  (`RS_MODS_ARRANGEMENTS`): the Mac edition's checks ([Mac testing](../mac/TESTING.md#unattended-runs)) with this game's
  files; the same log lines, and the scroll of the page's other arrangements (arrow Down on the last of four, Up on
  the first; the mouse wheel). The retry's replay is the one place the games differ (the movie goes in `eax` here), so a
  `menu load: ... accepted after 2 requests` line here is the check that the call works; the scroll's `eax` call is the
  member lookup by name, `Learn a Song: Down, window 0 -> 1 of 7 alternates` and a redrawn page the check of that. The
  co-op page's list scrolls too (the Mac edition's check). Not run in the game.
- **Batched DLC mounting** (`RS_MODS_BUDGET_MS`): the Mac edition's lines and checks
  ([Mac testing](../mac/TESTING.md#unattended-runs)): `[rs-mods] DLC: N archives mounted in F frames, T s`, with
  `, their songs in the lists S s later` when the song manifests came after the last archive, and `DLC: A of the
  steps' Q file questions asked of the step's archive alone` (1,490 of 1,500 with 150 archives, 22,490 of 22,500
  with 2,250: all but the first step's). Here alone: `[rs-mods] DLC: an archive was still open 1 s after its step`
  says the loop gave up waiting for a mount, and `[rs-mods] DLC: N archives were not mounted` comes before
  them when a step dropped its archive (the seam counts each open of a song archive).
  - A large library: the test home's `dlc/` with a link to the Mac edition's `dlc/` folder in it, and a mod that
    serves those archives (150 of this game's and 2,100 of the Mac's: 2,250). No song comes later: at the line, go
    to Learn a Song, search for `a` and note the matches; leave to the main menu, come back and search again.
    1,977 both times, the list opened 1.0 s after the line (two runs); before the three fixes 1,494 in a list
    opened 0.5 s after its line, and 1,977 on coming back.
  - The time: 2,250 archives in 19.2 and 19.4 s, their songs 0.6 and 0.7 s later (223 frames both times), where the
    line came after 42.0 and 42.1 s before (567 and 568 frames). 150 archives: `mounted in 8 frames, 0.44 s, their
    songs in the lists 0.18 s later` (one run).
  - The runs were a script on `tools/perf/run.py`'s `Game` class, as the Mac's: to the main menu by the route,
    then the log read ten times a second for the line, Return for the list, Shift and `a` for the search, with a
    snapshot a second (`RS_GL_SNAPSHOT_SECS=1`) for the `N Matches` beside the search box. From the main menu one
    Return opens the song list; further ones go on to the song's options, its tuner and the calibration.
  - Not run: what [PLAN.md](PLAN.md#open-issues) lists.
- **Title logo** (`RS_REARMED`): as on the Mac; here the app makes the link, at each start.
- **Direct Connect overlay**: the INPUT slider has four dots and its last value is DIRECT CONNECT, after which
  Available Inputs is enabled and shows the current input device. With `RS_MODS_OVERLAY=0` it has three (NORMAL,
  MICROPHONE, DISCONNECTED), and on the main menu the seventh Down reaches SHOP, whose Return shows "You must
  enable Steam Community In-Game to access the Shop." with nothing scanned: the game as it was.
- **Enumerate**: only `dlc_from` in `.rearmed/source.json` needs a folder of your own; copy the song there once
  `[rs-mods] DLC:` is logged, then the Enumerate script of the table. The log also has a second `[rs-mods] DLC:`
  line with one archive more. `song folder not there` for the depot's own `dlc` is normal: a depot has none.
- **Song ownership**: put the re-packed archive in the `dlc/` of a game folder of its own and make the copy with
  `gamefiles.Copier` (`steam.env` then lists the new AppID; `RS_PSARC_KEY_IMAGE` is the unpacked code image
  here). A search finds the song; with `RS_STEAM_DLC` set to the list without that AppID it finds nothing.
- **Custom songs** (the song-key table skip): search for a custom song in the copy's `dlc/` and play it;
  `[rs-mods] CDLC: song file signature check skipped` is logged as it loads. With `RS_MODS_BYPASS=0` the search
  gives "No Matching Songs": the song-key table is back and hides every custom song, so that switch is no check
  of ownership here.
- **All the song overrides in one build**: make the test copy with the install code,
  `gamefiles.Copier("learn-play", SRC, DEST, dlc_from=[]).run()`, from a clone of the game folder without its
  `.rearmed/`, so `steam.env` and `Update/patcharchives.psarc` come from the real code path; then one run per
  check, each from the title.
- **Rocksmith 1 songs** (`RS_STEAM_OWNED`): as on the Mac, the same config and route: the search finds The Final
  Countdown and the run reaches its note highway, and without the AppID the run stops at the search, which doesn't
  list the song. The face's answers are covered by `test_steam32`, and how a copy finds the owned ones by the Mac
  edition's tests, which are this edition's code too.
- **Files a mod serves**: as on the Mac, with the same dylib.
- **Mods**: `DIR/probe_mod.dylib` in `<LP_HOME>/mods/` and a script to the note highway, with
  `RC_HOOK_TRACE=game_frame,camera_set_frustum,too_many_inputs,si_open`. The log has `[rc] mod loaded:
  probe_mod.dylib` and `[probe]` lines (the overlay, `OV_VCALL`, `si_open`, each key and focus change, `[probe]
  file sha256`), snapshots have its magenta square at the top left, and `logs/netguard.log` its `mode=block`
  line. **No mod without the guard**: a copy of the app without `Contents/MacOS/libnetguard.dylib` logs `[rc]
  mods not loaded: no libnetguard.dylib beside the app`, and `LP_MODS_GUARD=1` (a restart that lost the guard)
  `the network guard did not load`; neither has a `[probe]` line.
- **The rearmed-mods library**: hotkeys must stay quiet in the song search and in a text entry dialog (a new
  profile's name), and fire again after Esc: `lpshift`, then `i`, `l`, `5`, `f`; `lpshift`, `qq`, Return (no
  match: the box stays open), `i`; a click, `i`. `song timer`, `volume:`, `lyrics` and `enumeration:` lines are
  what firing looks like.
- **7-string charts**: the log starts with `[rc] edits seven_string: on (N)` and `seven-string: on, N mid
  points`; a chart logs its RS7X block, its tuning's name (`names: ... -> "B STANDARD 7STR"`), the guitar
  rebuilt with 7 strings and the headstock bound, and `chords: SNG ... freed` on leaving. The snapshots show the
  seventh string, grey, above the low E.
- **Decoded song audio**: as on the Mac; a song's `.wem` is in `audio/windows/` of `dlc/<song>_p.psarc`.
- **Sharper picture and screen shape**: with `ScreenWidth` and `ScreenHeight` the main screen's size and
  `Fullscreen=0`, the game opens full screen at that shape: the log has `the game draws WxH at its own shape`,
  and the mods' `loft: camera` lines show each frustum keeping its 16:9 height. A window's resize: a size that
  isn't the screen's and `LP_WINDOW_SCRIPT=45:1200x600`; with `Fullscreen=1` and `RS_FULLSCREEN=0` the log says
  `the game is in full screen (Windowed Mode is not Windowed): its resolution stays`.
- **The render API in a game**: as on the Mac, with the same dylib, which logs `[render_mod] on win-x86, API 1`.
- **Riff Repeater's speed and the focus** (`rr_speed_ratio` and `ui_event` with a mod): the slider calls the
  point on each step, and ACCELERATE on goes on calling it in the song. Focus loss: another app in front during
  a song (`open -a Finder`); keyfifo's `front` comes back.
- **Leaving the stage over and over**, the check for a hang on the stage or between songs: the last script of
  the table. Esc on the highway, four Downs and Return exit to the song's page; Return is Play Song, forward
  delete and Return pass the tuner; the first Esc is at `58 + 28`, and each round adds 74 s. `RC32_LOG_RAISE`
  shows any `longjmp` or C++ exception on the way.
- **Finding which check drops a song**: a name for the function in `tools/targets` (`names/refs.list`, both
  `symbols.map`), a `NAME wrap` line in `names/overrides/win32.list` and an `RC_FN(NAME)` in `win32_overrides.c`
  that calls `RC_WFN(NAME)` and logs its arguments or result (filtered by the return address, `[esp]` on entry)
  show what the game does for one song without changing it; one re-translation per set of probes.

### Measured runs

`tools/perf/run.py` measures this edition and the Mac edition the same way: the same settings file, profile,
mods, song and window, and one report with a column for each. It is described once, in
[Mac testing](../mac/TESTING.md#measured-runs). What differs here:

- The edition's entry in `CONFIG` names a build's `out/rs2014_lp`, and `LP_GAME_DIR` and `LP_USER_DIR` in its
  `env`; its `Rocksmith.ini` is `userdata/game/Rocksmith.ini`, where full screen is `Fullscreen=1`.
- The keys are keyfifo's, not `LP_INPUT_SCRIPT`'s, so that both editions get the same route from the same
  script; Ctrl and Shift go as `lpctrl` and `lpshift`.
- The network guard comes with the mods ([Unattended runs](#unattended-runs)): a run stops if the log says the
  mods were not loaded.
- The frame times have no game-frame events here, so that row of the report is empty; the threads have their
  names (`w32 game`, `w32 thread <start address>`).
- Cherub Rock needs no DLC of the test account in this edition.
- `"RS_FPS"` in the edition's `env` fixes its frame rate as it does the Mac's. A route ran with it; the free
  frame rate has not been measured in this edition.

A build's first play of the song on a screen has a stall or two in the window: the warm-up run is there for it.
Results are in [PERFORMANCE.md](PERFORMANCE.md).

### Long runs

`tools/perf/soak.py CONFIG OUT lp MINUTES guitar|bass`, as in the Mac edition, whose page has the way through
Nonstop Play and what is sampled ([Mac testing](../mac/TESTING.md#long-runs)); results are in
[PERFORMANCE.md](PERFORMANCE.md#a-long-run). Here Path/Input is `lpctrl`, and the library of the run was the Mac
edition's through songbridge (a link to its `dlc` in the test home's `dlc/`, removed after), 2,250 archives. The
host's heap is what `leaks`, `heap` and `malloc_history` see: the game's own heap is in the guest window, which
vmmap shows as `Untagged`.

### Shaders of a run

`LP_SHADER_LOG=DIR` tells what a run made. `python3 win-x86/shaders/record_programs.py DIR/log.tsv` adds its
programs to `win-x86/shaders/programs.tsv`; a line in the list holds hashes and state keys only, but the rest of
`DIR` is the game's, so it stays on this Mac. To see what the corpus missed, `RS_MSL_LOG=1` logs each program
translated at run time, and with `RS_METAL_CACHE_STATS=1` the exit line's `lib_ms` is the time spent compiling.

A first play with no shader cache, without touching the user's: give the test app a bundle identifier of its own
(`CFBundleIdentifier` in `Info.plist`, then `codesign --force --sign -`), and before each run delete
`$(getconf DARWIN_USER_CACHE_DIR)<that identifier>` and the test home's `Library/Caches/rs-rearmed`. Start the
executable directly, with `HOME` and `CFFIXED_USER_HOME` at the test home, or keep the app, its home and the
game copy on the internal disk (`RS_GAME_COPY_DIR=home`) for a run by `open`
([Game runs](#game-runs)). Metal's cache is the same either way ([METAL.md](../mac/METAL.md#safe-load)).

### By hand and with computer use

The keys and the way from the title to a song are in [INSTALL.md](INSTALL.md#playing). Keys reach the game
only while its window is in front, so screen-control tools need full-screen control (keyfifo's `front` brings
it there). They find applications by bundle: the installed app is one; launch it with `open` and grant it. For
a build that is not installed, wrap the binary in a small `.app` (an `Info.plist` with a bundle identifier,
`CFBundleExecutable` the binary, `LSEnvironment` for `LP_GAME_DIR`, `LP_USER_DIR` and other variables, the
runtime library next to it).

- **The full-screen keys** are pressed as on the Mac ([Mac testing](../mac/TESTING.md#by-hand-and-with-computer-use)),
  with the process `rs2014_lp`: at the title each of Control-Command-F and Shift-Command-F goes from the game's
  full screen to a window of the screen's shape and back, with `lp: window macOS:` lines in the log.
- **An interface's channel and gain**, as on the Mac, with `RS_AUDIO_LOG=1` and `RS_AUDIO_INPUT_FILE`. The log
  has `guitar input "<device>": channel N, gain G dB` when the capture stream opens, `input level:` for each
  level set, and a peak for each open input every five seconds, the microphones among them.
- **Two players**: load the second profile on its own, `lpctrl`, Down to INPUT, DIRECT CONNECT, Down and Return
  lists the inputs, Return takes `HX Stomp channel 6`, say; leave by the menus, or it isn't saved. Load the
  first profile the same way on another channel, then MULTIPLAYER: a song with each player on their channel.
  With `RS_MODS_LOG=1` the log has `[rs-mods] player 2 on "NAME"` when the fix gives Player 2's saved input its
  slot, and `RC_HOOK_TRACE=input_bind` shows the game's searches for a slot (the input is in `eax`, which the
  trace doesn't print; `esi` points at it in the caller's list of four). A single player's way to the note
  highway makes no such call, so only two players check that fix in the game. Not played since that fix became
  one source with the Mac edition ([PLAN.md](PLAN.md#open-issues)).
- **Three and four players in a song** (not released): the Mac's run ([its page](../mac/TESTING.md#by-hand-and-with-computer-use),
  the Multiplayer options' keys, the song, the tuner and Calibrate, the results, a second run) with this game's app,
  `rs2014_lp`. The overlay is made at the first start after Players changed: with it at its default, 4, and
  `RS_MODS_LOG=1` the log has `[menus] menu overlay: made again with players 3 and 4` (and after it is set back,
  `made again without players 3 and 4`; the next start has no `[menus]` line), then `[rs-mods] players: 4`,
  `[rc] edits four_players: on (N)` (N the group's edits, 228 now) and `[rs-mods] players: 4 profiles`. As the game
  opens its banks and the tone manager's settings, `[rs-mods] players: PATH from Update/patcharchives.psarc` for each
  (`no PATH in Update/patcharchives.psarc (made without RS_MODS_PLAYERS)` when the overlay was made without the
  setting). Any line with `(a name is missing)`, `(a hook point is missing)` or `(a name or hook point is
  missing)` is a part that didn't start. Then the Mac's steps: the second page of the options, a profile and an input
  for each (`RS_AUDIO_FAKE_INPUT=tone:40,tone:45,tone:50,tone:55`, or an interface's channels), Play a Song with four
  and with three, the tuner twice and Calibrate for players 3 and 4, the song to its end and the results twice,
  Nonstop Play, and a second run with what was chosen, from `players.txt` in Learn & Play's home.
  `test_shared32` of the hooks suite holds that the switch is taken here.

  Run on 2026-12-19 with four and with three on the test input (two more saved profiles for players 3 and 4, on
  channels 3 and 4), Play a Song to its pause menu: the log lines above; the second page of the options
  (`MP_Options34`) with `player 3 meter: listening` and `player 4 meter: listening`; the tuner twice (`players: the
  tuner is for players 3 and 4`, with three `for player 3`); `players: a song for 4, 2 of 2 parts made` (with three
  `a song for 3, 1 of 1 parts made`), each one's arrangement, view and tone; the pause menu's small tuners for players 3
  and 4 and `players: the pause menu names the 4 players by their highways`; and as the game saved, `player 3 profile:
  "NAME" written (the game saved its players)` and the same for Player 4, each profile kept first as
  `NAME_PRFLDB.before-players`. Four highways in quarters, with three Player 3's across the bottom. Player 4's strings
  were white before the mid points `colours_player1` to `19` and coloured after, as players 1 to 3's. The three mods loaded (`[rc] mod loaded:` for each).

  Run again with four to the song's end: the results twice (`LearnASong_SongReview`, then
  `LearnASong_SongReview34`), with `player 3 results: mastery …` and `player 4 results: …` in the log, and the two
  profiles written. With players 1 to 3 on Lead and the same test note, Player 2 had 55% accuracy and player 3 52%, so
  player 3's notes are scored as Player 2's are (in a run where player 3 was left on Rhythm, all chords, it had 0%). Player
  1 had 0% in each: its INPUT was the audio interface, silent, not the test input. Not reached: a second run from
  `players.txt`.

  Calibrate, with players 3 and 4 on `RS_AUDIO_FAKE_INPUT`'s `calibrate`: in the tuner's second turn Return opened
  `CalibrationMeter_MP` with their names (`players: the calibration is for players 3 and 4`), the levels of channels 3
  and 4 were set, "KEEP GOING!" then "MUTE THE STRINGS", and the page closed by itself in under 30 s (`the calibration
  of players 3 and 4 has ended`, `back from the calibration …, to their turn`), their profiles written. In a home with
  no `input-level-calibrated` it first never ended, the two inputs' steps in turn never making a run of one input's,
  until the audio layer watched each input on its own. Then Skip Tuner and Return in their turn, and the song.

  Nonstop Play with four: MULTIPLAYER's main page, Nonstop Play, its tuner in two turns (Skip Tuner, Return), three
  songs, each left by the pause menu's SKIP, the last by EXIT, back on `MP_Main`; players 3 and 4's profiles written
  after each. Player 4 on Bass first had Player 2's guitar arrangement on a bass's neck, its fifth and sixth strings'
  notes long green and purple lines above it; since, each song logs `players: Nonstop Play's song, N arrangements;
  player 3's …, player 4's …` with an arrangement of each one's path, and player 4 plays a bass's (the Mac the same).

  The view of highways side by side, on 2026-12-20 with four, on the song the Mac's run takes (`bodom` in the song
  list's search, Are You Dead Yet?), pictures every three seconds: the optimized view framed each quarter as on the
  Mac, filled from under the phrases' bar to the frets' numbers, by the nut a chord's name whole at its left, up the
  neck the frets to the 24th, none blank, off its quarter or slanting, with `[rs-mods] player N view: optimized, about
  fret …` for each player; with `RS_MODS_PLAYERS_VIEW=normal` the game's own view, smaller and the upper part of each
  quarter empty, and at the start `players: highways side by side have the game's own view`. The three mods loaded in
  both. Run again since the lower two have a closer piece: their highways up to under the lyrics, `8.3 frets by the
  nut across` in the lines of players 3 and 4, as on the Mac. Repeat after the change to how the shared camera
  follows jumps, checking both ends of a jump and the shape of the notes as in the Mac run.

  With Players at its default (nothing set), on 2026-12-21, on the test input: a song for two (players 3 and 4 at "-"
  on the second page), a song for four on Are You Dead Yet? (the three mods loaded, `a song for 4, 2 of 2 parts made`,
  both profiles written; pictures every three seconds with the strings level in all four and both positions of a jump in
  view), and a stock song alone in Learn a Song. With `RS_MODS_PLAYERS=2` a song for two by the game's own way: SELECT A
  PROFILE, then the options without INPUT. The app as it is installed, from its bundle: the first start logs `[menus]
  menu overlay: made again with players 3 and 4`, the next one no such line; with `RS_MODS_PLAYERS=2` in `options.env`
  `made again without players 3 and 4`, and with the line gone made again with them; with `Update/game_split.psarc`
  missing `[menus] no files of players 3 and 4 in the copy: the game is for two players`, and no `players: 4`.

  Swap Cable Assignment, the same day, with `RS_AUDIO_FAKE_CABLES=tone:40,tone:52` and Players at its default: the row is
  grey, passed over by Up from CONTINUE, and the footer has no Swap Cables, with players 1 and 2 on Direct Connect, with
  Player 1 alone on Real Tone Cable, and again once Player 2 went from it to Microphone; lit, on both pages, with both on
  Real Tone Cable. With one test cable (`tone:40`) and both on Real Tone Cable it stays grey. The swap itself was not
  pressed.

  The keys: the main menu here has nine entries (TONE DESIGNER and EXIT GAME after MULTIPLAYER) and goes round
  from the top to the bottom, and in its first seconds it drops keys, so nine Ups don't always reach LEARN A SONG
  and the Mac's six Downs then end on EXIT GAME (whose question a Return answers Yes). Wait two seconds on the
  main menu and leave a third of a second between the Ups. The song's page goes round as well (Play, players 1 to 4, Play), its keys
  land unevenly and Play takes the focus again after each choice, so a scripted run sets a player's arrangement on
  the options' second page instead: from CONTINUE, Up to the top (player 3's PROFILE), two Downs to its PATH, and
  Lefts to Lead, the first.
- **Full screen on a second display**: not run on Learn & Play. The Mac edition's way of moving the window,
  sending the keys and reading the frame applies; here the game's own full screen comes from its Windowed Mode
  setting.
- **The output device**: as on the Mac; `LP_WINDOW_SCRIPT`'s `audio` step stands in for the change.
- **Ubisoft's screens**: a build without the online layer (or a log without `lp: online: offline RSConnect layer
  +extension +SkipLogin +sign-in`) shows them: Esc on the Uplay login and on "Sign in to access online
  features", Return on "The Ubisoft servers are not available". Never sign in.

### iPhone and iPad

Experimental, not released. `ios/check.sh` (`ios.compile`) builds both editions' apps for both SDKs and checks the
native code for network imports without game files; everything below needs a device or the simulator and the game's
files. The Mac edition's counterpart, which has been run on an iPad Air: [its notes](../mac/TESTING.md#iphone-and-ipad).

- **In the simulator**: compiled by `ios/check.sh` here, not run (no Learn & Play game files here):
  `ios/build_lp.sh simulator`, `ios/deploy_lp.sh simulator install files launch`.
- **On a device**: `ios/deploy_lp.sh device install files`, then `ios/deploy_lp.sh device launch`, as the Mac
  edition's ([ios/README.md](../../ios/README.md)); `LP_IOS_DEVICE` names the device when more than one is paired
  (the Mac edition's `RS_IOS_DEVICE`).
- **By touch**: the Mac edition's way through the screens
  ([Mac testing](../mac/TESTING.md#iphone-and-ipad)), with SHIFT on the key bar for the song search; the
  bar hides on the `_Game` screens (`lp_current_menu`). Tried on an iPhone 15 Plus by the iOS branch's author, from
  the title through a song and its pause menu; not run here since the app became shared with the Mac edition.
- **Songs**: the Mac edition's way of putting them on the device and checking them
  ([Mac testing](../mac/TESTING.md#iphone-and-ipad)), with the PC version of a song (`*_p.psarc`). This game's seam
  looks up a path's components without case already (`win32_kfile.c`), which the Mac game needed on iOS.
- **Not yet tried** with this app since it became shared with the Mac edition: any device run, the simulator run, the
  deploy's saves copy and `pull`, songs added on the device, the 16:9 bars, and the sound and the guitar input after
  an interruption.

### The capture VM

The seed capture ([win-x86/unpack/README.md](../../win-x86/unpack/README.md)) drives a Windows guest in QEMU,
over VNC or from the monitor socket (`sendkey`, `screendump`):

- The guest's keyboard follows the layout chosen at install, and clipboard paste does not reach it. Look at the
  screen before pressing Enter: a wrong layout turns `\` and `"` into other keys, and keys sent faster than
  about three a second get dropped.
- Keys sent right after logging in are lost: wait for the tray icons. The Run box keeps its last command,
  selected, so Enter on an unchanged box runs it again.
- `Rocksmith2014.exe` needs its DLLs beside it. A disc image built with `hdiutil makehybrid` and put in with
  the monitor's `change ide1-cd0` brings files in without a reboot; the shared folder is read only at boot.
- The game's window covers the desktop while its Steam error is open. `powershell -noexit` from the Run box
  opens on top of it. PowerShell takes about two minutes to start in the guest.
- The evaluation image says its license is expired, whatever the guest's clock is set to. A capture takes
  minutes.

## Diagnostics

The app logs to `<LP_HOME>/logs/last-run.log` (the run before in `previous-run.log`), and with mods to
`logs/netguard.log`. Pass switches to the installed app with `open --env` or `launchctl setenv`
([INSTALL.md](INSTALL.md#settings-and-switches)). All off unless set. The first rows are those of the Mac
edition's table, in its order ([Mac testing](../mac/TESTING.md#diagnostics)).

| Switch | What |
|---|---|
| `RS_MODS_LOG=1` | what the built-in fixes apply and the DLC mounting's end (archives, frames, time), in lines that start `[rs-mods] `; here also the path cache's and number hash's counts, each song-file signature skip and each DLC preview job that fails offline |
| `RS_AUDIO_LOG=1` | device buffers, stream setups, the real-time threads, dropped input, each level set, each input's channel and its peak and clips every few seconds |
| `RS_STEAM_LOG=1` | the Steam face's calls (`[steam-shim]`) |
| `RS_FILE_LOG=1` | each open a mod's file provider served, and each folder listing it added names to (`[rc] file:`) |
| `RC_HOOK_TRACE=NAME,NAME` | the raw calls of those hook points, the first 8 of each, refused ones too: return address, `ecx edx esi edi`, four stack words, then `eax` and `st0`. The way to check a table's address and prototype in a run |
| `RS_NETGUARD_BT=1` | with mods: the backtrace of each call the network guard refuses, in `netguard.log` |
| `RS_GL_TEX_LOG=FILE`, `RS_GL_TEX_DUMP=DIR`, `RS_GL_TEX_MARK=HASH,HASH` | the texture log, as on the Mac |
| `RS_GL_SNAPSHOT_DIR=DIR`, `RS_GL_SNAPSHOT_SECS=N` | a PNG of the frame every N seconds |
| `RS_GL_FRAMETIMES=FILE` | frame times, an event a line, as on the Mac: `F` for each Present, and no game frame (`G`) |
| `RS_METAL_PASS_TIMES=FILE` | the GPU's time in each render pass of a frame, as on the Mac |
| `RS_METAL_MSAA=1\|2\|4\|8`, `RS_METAL_ANISO=1-16` | MSAA on the game's screen-sized targets with depth (1 off), the least anisotropy of mipmapped textures (1: the game's) |
| `RS_METAL_UPSCALE=0`, `RS_METAL_COLORS=vivid` | no MetalFX upscaling on a Retina screen (the log has `upscaling WxH to WxH with MetalFX` when it runs); the layer left untagged (not sRGB) |
| `RS_MODS_…=0`, `RS_MODS_BUDGET_MS=N` | one of the built-in fixes off, and the DLC mounting's time per frame (0: one archive a frame): [INSTALL.md](INSTALL.md#settings-and-switches) |
| `LP_LOG=1\|2\|3` | imports: the first call of each / every call / and every call into the seam's COM objects (D3D9, audio, Steam) with its result; also every `LoadLibrary` and `GetProcAddress` |
| `LP_LOG_FILES=1\|2` | files the game opens, including the missing ones it probes for |
| `LP_LOG_DLC_CLOSE=1` | for the first closes of a song archive the game read from, the code addresses on the caller's stack |
| `LP_LOG_TO=FILE` | append the log there |
| `LP_FRAME_LOG=MS` | every frame longer than MS ms, with the time it ended (seconds of the monotonic clock, as `perf record -k CLOCK_MONOTONIC` stamps its samples on Linux), the game thread's CPU, context switches and what ran in it (links, file reads, first import calls, exceptions); the frame rate every 10 s |
| `LP_FRAME_CALLS=1` | with `LP_FRAME_LOG`, the slowest COM methods and imports of each frame too. Each call is timed, which slows the frames: a menu's busiest make millions of calls, and the pause into Learn a Song showed about 40% longer than it was. Where a clock read is slow (a PC whose clock source is HPET: about a microsecond a read, against tens of nanoseconds with the TSC) the calls are not timed and the log says so |
| `LP_THREAD_CPU=S` | each thread's CPU over the last S seconds, by name (`w32 game`, `w32 thread <start address>`), and a line of what has gone of the guest's memory: the arena, `VirtualAlloc` and `VirtualFree`, threads made, handles open, GL programs |
| `LP_PROF_IMPORTS=S` | import calls and indirect-call targets per interval |
| `LP_PROF_NEW=N` | indirect-call targets seen for the first time from profile round N on |
| `LP_DUMP_WAITS=S` | each guest thread's pending wait, its handles and their state, every S seconds |
| `RC32_LOG_RAISE=N` | the first N guest exceptions: code, C++ type, guest and host stack |
| `LP_SHADER_LOG=DIR` | a line in `DIR/log.tsv` per shader created and program linked, the bytecode in `DIR/sm`, the GLSL in `DIR/glsl` ([Shaders of a run](#shaders-of-a-run)) |
| `RS_D3D9_DISPLAY=WxH` | the desktop size the game sees |
| `RS_FULLSCREEN=1\|0` | full screen or a window, whatever the game's setting |
| `RS_WINDOW_ANY_SHAPE=0` | 16:9 with the game's bars, and a resized window keeps the resolution ([DESIGN.md](DESIGN.md#screen-and-window)) |
| `RS_METAL_RETINA=1` | render in backing pixels |
| `RS_METAL_SCALE=N` | the desktop and a resized window at N% (50-200), scaled up or down to the screen's pixels; the window's log line has `desktop WxH at N%`, and libRSOpenGL's `downscaling WxH to WxH at present` above them |
| `RS_FPS=N` | a fixed frame rate, with vsync off, as in the Mac edition; the log says `lp: RS_FPS=N: a frame every M ms, vsync off` |
| `RS_AUDIO_RS_NAMES=0` | keep CoreAudio's device names |
| `RS_AUDIO_FRAMES`, `RS_AUDIO_RT`, `RS_AUDIO_INPUT_TRIM`, `RS_AUDIO_SET_RATE` | the audio policy ([INSTALL.md](INSTALL.md#settings-and-switches)) |
| `RS_REARMED=0` | the game's own title logo ([INSTALL.md](INSTALL.md#the-title-logo)) |
| `LP_NATIVE_MATH=0` | the CRT's math translated instead of libm, and its `div` and `ldiv` |
| `LP_NATIVE_MEM=0` | the CRT's `memcpy`, `memmove`, `memset`, `memcpy_s` and `strchr` translated instead of the host's |
| `LP_NATIVE_FMT=0` | the CRT's `_vsnprintf`, `_snprintf`, `vsprintf`, `sprintf`, `_vscprintf` and `_scprintf` translated instead of the host's |
| `LP_NATIVE_ZLIB=0` | the game's `compress2`, which the profile save calls, translated instead of the host's zlib |
| `LP_NATIVE_JSON=0`, `=check` | the game's JSON translated instead of read natively; `check`: both, compared, with counts in the log (`lp: native JSON: ... different`) |
| `LP_NATIVE_ALLOC=0`, `=check` | the game's allocator and small string the same way; `check` compares the allocator |
| `LP_QOS=0` | the default QoS for the game's threads |
| `LP_WAKE_ALL=1` | every wait woken on every change |
| `LP_D3D9_EAGER=1` | dynamic buffers uploaded at `Unlock` instead of at the draw |
| `LP_D3D9_UNSYNC=0\|1` | on Linux (not released), those uploads at the draw: always with `glBufferSubData`, which can wait for the GPU / written without waiting where Mesa runs its own thread too ([DESIGN.md](DESIGN.md#direct3d-9)); the device's release logs how many went each way, and how many event queries waited for the GPU |
| `LP_INPUT_SCRIPT`, `LP_INPUT_WAIT`, `LP_WINDOW_SCRIPT`, `LP_OFFSCREEN=1` | [Unattended runs](#unattended-runs) |
| `LP_GAME_DIR`, `LP_USER_DIR`, `LP_HOME`, `LP_IMAGE`, `LP_DLL_DIR`, `LP_ARGS`, `RS_STEAM_DATA_DIR` | folders, images and the command line (`win-x86/app/lp_main.c`) |

The Steam face also reads the Mac layer's `RS_STEAM_DLC`, `RS_STEAM_OWNED`, `RS_STEAM_ID`, `RS_STEAM_PERSONA`,
`RS_STEAM_LANGUAGE` and `RS_STEAM_KEEP_CREDENTIALS` ([shims/steam/README.md](../../shims/steam/README.md));
libRSOpenGL's other `RS_GL_*`, `RS_MTL_*` and `RS_METAL_*` switches apply as on the Mac. The game's own audio
log: `[Audio] DumpAudioLog=1` in `Rocksmith.ini` writes `audiodump.txt` beside it, listing each input with its
USB IDs.

## Offline checks

The game must never call home.

- The Win32 seam's ws2_32, iphlpapi and wininet refuse every connection and `ShellExecuteA` opens nothing
  (`win-x86/shims/win32_net.c`, `win32_misc.c`); with `LP_LOG=1` the log shows each attempt.
- The Steam face never loads Valve's library and refuses the Ubisoft and Valve DLLs by name.
- The online layer never reads `crd`; with `LP_LOG_FILES=1`, no `open "crd"` should appear in a run.
- Without mods the Mac edition's network guard is not loaded; these checks are the seam's own. With a mod in
  `mods/` the app restarts with `libnetguard.dylib` inserted, and no mod runs without it
  ([Mods](#unattended-runs)); `logs/netguard.log` then starts with `mode=block` and lists every refused
  attempt. The guard's own test is the Mac's (`tools/ws8/netguard/build.sh --test`,
  [Mac testing](../mac/TESTING.md#offline-checks)): the same library is the one beside this app.

## Release checks

As on the Mac ([Mac testing](../mac/TESTING.md#release-checks), [Making a release](../release/README.md)):
`tools/release/scope.py` says which of the suites in [Tests in the repository](#tests-in-the-repository) and
which game runs a release's changes call for, and `tools/release/check.py` runs the suites. The CRT, D3DX and
Bink probes and the 32-bit difftest on real DLLs are not among them: run them by hand for a change to what they
cover.

Learn & Play's run for a release is `tools/release/smoke.sh --lp`: the first input script of
[Unattended runs](#unattended-runs) on a test build (`RS_SMOKE_LP_EXE`, with `LP_GAME_DIR`, `LP_USER_DIR` and
`RS_STEAM_DATA_DIR` as in [Game runs](#game-runs); `RS_SMOKE_LP_SCRIPT` for another script, `RS_SMOKE_HOLD` for
the seconds on the highway), a wait once the last key is sent, and a check that the game is still up; the last
snapshot shows the highway. `smoke.sh --lp` itself has not been run yet; its input script is the verified one.
