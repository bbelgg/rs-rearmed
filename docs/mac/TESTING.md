# Testing the Mac port

What this repository can test, how to run it, and how the game is run unattended and by hand. Learn & Play's
tests: [Windows testing](../windows/TESTING.md).

## Tests in the repository

Most tests are CTest tests of the root CMake build (step 4 of the [manual build](INSTALL.md#build-by-hand),
with the venv's `cmake`, `ninja` and `ctest` first on `PATH` as in its step 2):

```bash
cmake -S . -B build -G Ninja && cmake --build build
ctest --test-dir build --output-on-failure            # or -R <name> for some of them
```

Tests that need a game file skip or are left out when it is not there: the decrypted image
(`cmake -DRS_GAME_PLAIN=<the image>`, no default: its differential tests need Rosetta), the installed game
(`RS_GAME_APP`, `RS_GAME_DIR`), or extracted videos and shader dumps under `analysis/`. Nothing derived from the
game is in the repository.

| Area | Tests | What they check |
|---|---|---|
| Decryption | `steamless.decrypt` (`tools/steamless/test_decrypt.py`) | the key found in a made-up Mach-O, and what is refused; with `RS_DEPOT_GAME` set to a clean Mac depot folder, the real output against the pin |
| Game files | `play-native.gamefiles` (`tools/play-native/test_gamefiles.py`) | shared with Learn & Play: the installs' own copy of the game files (`gamefiles.py`) on made-up game folders: what each edition copies, clones and real copies, the space check, resuming, refreshes, the earlier mirror's links, the completeness check; the Mac game's folder (chosen, installed in Steam, Steam's download), the download of the Mac depot with a Steam the test plays, the copy and the refresh of a downloaded game; the first Rocksmith's DLC found as owned, from each place a copy looks and with a stand-in for Valve's library (needs a C compiler), and what the copy says about them |
| Menu overlay | `play-native.cache_overlay` (`tools/play-native/test_cache_overlay.py`) | shared with Learn & Play: the menu edits (DIRECT CONNECT, the INPUT slider's fourth value, ENUMERATE, the notice, the lists' scroll bars in cache.psarc and static.psarc, and the bar of a list that had none, run in a small ActionScript interpreter), the psarc and 7z readers and writers on made-up archives, the overlay made, and left out for a cache that has the entries. With the game's `cache.psarc` (`RS_TEST_CACHE`, or the installs' copies) also the real files; skipped without one |
| Players 3 and 4 in the sound banks | `play-native.bank_players` (`tools/play-native/test_bank_players.py`) | shared with Learn & Play (not released: the overlay runs `bank_players.py` only when made with `RS_MODS_PLAYERS`, and `play-native.cache_overlay` has that: the players' files under `players/`, none without the switch, Learn & Play's from its banks in `audio/windows`, and left out alone when they can't be made): made-up banks with two players' buses, effects, parameters, input sounds and events: what is one player's own, the copies' numbers (the name's hash where the game names it), every reference inside a copy changed and nothing else, parents before children, a second run changing nothing, the tone manager's two new entries; with `RS_TEST_BANKS=<folder with init.bnk and core.bnk>` (from the Mac game's `audio.psarc`, `audio/mac`, or Learn & Play's, `audio/windows`) also the real banks |
| Built-in mod settings | `play-native.settings` (`tools/play-native/test_settings.py`) | shared with Learn & Play: `settings.env`, `options.env` and the copy's `steam.env`. The launchers' readers (macOS's `/bin/bash`) and Learn & Play's (`win-x86/app/lp_settings.c`, compiled by the test) read the same made-up files and must set and log the same; the launcher's `--env` pairs; the same keys in both and in the installer |
| Measuring tools | `perf.tools` (`tools/perf/test_perf.py`) | shared with Learn & Play: the frame-time statistics, the settings file's pins and the report of [measured runs](#measured-runs), on made-up data |
| Installer update | `installer.update` (`tools/installer/test_update.sh`) | shared with Learn & Play: the installer built with a key made for the test and updated, without its window, from made-up releases (`RS_UPDATE_URL`, `file://`): a signed newer release replaces the app and the new one verifies; a zip changed after signing, another key's or an empty signature, a release without one, a signed installer of another version than the release names, and an app in a folder that can't be written to are refused with the app as it was; the same or an older version is no update. Needs `swiftc`, no game and no network |
| Release tools | `release.tools` (`tools/release/test_release.py`) | shared with Learn & Play: the rules that say what a change calls for (every file of the repository has one), and a release's edits and notes on a made-up tree ([Release checks](#release-checks)) |
| Per-game tables | `targets.check` (`tools/targets/test_targets.py`); also `python3 tools/targets/check.py` | shared with Learn & Play: every name resolves in every target or is `unsupported`; no stale entries; native code uses only listed names, Learn & Play's own only names `win-x86` has; the mid points, values, continuations and edit groups the built-in fixes name are in each target's table; and (`InnerRules`) what rearmed-mods' Seven-String Guitar, one source for both games, needs of the edits and mid points: every point of its section placed or `none` in each game (none `unsupported`) and no point `none` in both, the same values by name and kind and the same continuations in both (but the four it reads by game), Learn & Play's injected `Entity_SetScale` calls in groups of their own with the Mac's `*_setscale` points in their place, `seven_e8` with no Seven-String edit stopping at seven strings (the peg pool's PSQ1 aside), and no `=HEX` replacement reading a register a call in it may have changed or branching past its range to an instruction of its own, which is the game's code there (both with capstone, in the build's venv) |
| Hook points and mods | `recomp.hooks` (`make -C tools/ws7/recomp/test/hooks test OUT=DIR`) | shared with Learn & Play: one mod dylib in the 64-bit and the 32-bit runtime, for each convention (`test_hooks64`, `test_hooks32`): what a hook reads, changes, sets and calls; adapted calls, refusals, names by run-time lookup, the mods folder; the cost of a point without hooks. `test_files`: the files a mod serves (`rc_file.h`) as descriptors, as a `FILE` and in a folder's listing. `test_framerate`: the arithmetic of the frame rate fixes (`overrides/mods/framerate.h`), with the game's whole-millisecond frame times from 30 to 360 Hz. `test_fftsetup`: this edition's FFT setups (`overrides/mods/fftsetup.c`): one of each size made and handed out again, also to eight threads at once, a kept one known as such, and the game's own call with the fixes off. `test_quit_tables`: the quit's teardown of the game's JSON tables (`overrides/mods/quit_tables.c`) on tables of the game's layout: an empty one freed as the game frees it (every node, the buckets, the table, its mutex), one a cut-short load left entries in kept whole with a working mutex, and no table at all. `test_shared64`, `test_shared32` (`test_mods_shared.c`): the built-in fixes that are one source for both editions (`overrides/mods/mods_shared.c`), as one object beside each runtime: the switches, the log lines and the start, each fix's hook against a game of the test's own, called by that runtime's convention, and the batched DLC mounting's shared part: the manifests' counts, hold and log lines, a manifest that never comes, the file questions step by step with each safeguard, the check at the mounting's end, and a mounting that does not go by the book (an enumeration during the hold, a flag cleared elsewhere, a step a frame); the white loading screen's table (a refused request asked again when its file is indexed, by each game's form of the request, a movie that is gone, the 5 s fallback, the switch) the arrangement slots' continuation, the scroll of Learn a Song's alternates and the co-op list against a page of the test's own, and their window arithmetic at its edges (no alternates, exactly four and five, the selection first, last or no record, the co-op list at eight and nine records, every list of up to twenty scrolled to its end and back). The frame rate fixes' hooks are not in it. `test_players_saved` (what players 3 and 4 chose and a song's statistics by profile and arrangement, written and read back, files that aren't whole, and a version 1 file) `test_players_mixer` (their volumes' rows) and `test_players_tuner` (the tuner's turn of players 3 and 4, Calibrate in it and its page made theirs, with four playing) and `test_players_song` (their arrangements in Nonstop Play, picked again for another path, and whose guitar is made) are players 3 and 4's, and `test_mods_shared` has the rest of theirs with a stand-in for the game: the options' rows, who plays, the profiles read and written and when one is not (another player's, one read over another's in the run), and the warning of two cables answered by the game with two playing. `test_audio_in`: two players' input queues with the lean queue on (`overrides/src/audio_in.c`), where one that stops or needs its spare slot leaves the other's alone. It also builds `probe_mod.dylib` and `files_mod.dylib` for the game runs |
| Edits and mid points | `recomp.inner64` (`tools/ws7/recomp/test/x64/innercases.py`) | [The recompiler](#the-recompiler) |
| A library beside the image | `recomp.library` (`tools/ws7/recomp/library/test_library.py`) | arm64 Linux's alone ([the recompiler's tests](../recompiler/README.md#tests)): here the translation, and what it refuses |
| Guitar input | `audio.input` (`shims/coreaudio/test`) | shared with Learn & Play: `guitar-input.ini` and the switches, the default file, a number in any locale, a channel across streams, the gain, the clip, the peak and clip counts, on made-up buffers |
| Test input | `audio.fake`, `audio.fake.off`, `audio.fake.live`, `audio.level`, `audio.ios.pick` (`shims/coreaudio/test`) | shared with Learn & Play: `RS_AUDIO_FAKE_INPUT`'s entries and what it doesn't take; the tone in tune within a cent from B0 to E6 at both rates, its peak, decay and loop; `calibrate`'s plucks and silence; WAV files (16-bit, 24-bit, float, extensible, stereo mixed to one channel, at the other rate, a data size never filled in, what is refused); the device first in the system's list and an entry a channel in the list of inputs, its properties as the games read and set them, and its I/O function in real time at 48 and 44.1 kHz (about a second); `--off`: without the switch nothing of it is there; `--live`: `live` channels fed by a made-up capture running 0.1% fast, every frame right and none missing once the ring is primed (on a virtual Mac, none missing but just after the capture or the clock was held up, each hold-up counted), beside a tone, and the device gone from the list and back as another input; `audio.fake.cables`: two test cables beside the test input, each its own device after it, a cable to `rs_audio_is_cable`, its own UID found again, 48 kHz alone, an entry each at the head of the list of inputs, run at once with each its own note and stopped one at a time; `audio.level`: the levels the Mac game sets its inputs (`audio_devs.c`), none of which another input in the same device's place keeps; `audio.ios.pick`: when the iOS app asks for a USB input (`ios/compat/rs_usb_pick.h`) |
| Platform shell | `platform.core.*`, `platform.shell.*`, `platform.overlay.*`, `platform.present.*`, `platform.warm.metal`, `platform.difftest.x86_64` (`shims/platform/test`) | the shell's logic, paths and `Rocksmith.ini`, the renderer decision and fallback (`rsp_renderer_decide`), the render scale's sizes and `RS_METAL_SCALE`, the overlay API on both backends, Metal presentation, the shader warm-up; the difftest compares rewritten shell functions with the original image's |
| Renderer | `opengl.*` (`shims/opengl/test`) | the GL entry-point table and its clients (`opengl.table.clients`), offscreen contexts on both backends, 44 GL sequences run on GL and Metal with their pixels compared (`opengl.metal.*`; `own_target`, a draw that samples the texture it draws into, checks its pixels on Metal only, GL leaving them undefined), every game import with `RS_GL_CHECK=1` (`opengl.metal.coverage`), the Metal disk cache (`opengl.metal.cache`) |
| Shader translator | `msl.unit`, `msl.verify.builtin`, `msl.verify.corpus` | GLSL to MSL; `msl_verify` runs programs on offscreen GL and Metal with the same inputs and compares pixels, depth and vertex outputs (the corpus test needs shader dumps) |
| Cg | `cg.*` (`shims/cg/tests`) | exports, ARB, GLSL and Metal rendering, the shader corpus (load, parameters, GLSL dump, render diff against the ARB path), a stress test in the game's call order |
| Bink | `bink.exports`, `bink.decode.*`, `bink.realtime` (`shims/bink/test`) | the exports against the game's imports; decoding and real-time playback of game videos (need extracted videos) |
| Game libraries | `game.offline.no_network`, `game.difftest.x86_64`, `game.native.arm64` (`shims/game/test`) | the online stub and crypto import nothing that talks to a network; the rewritten crypto, efd, hash and Lua functions against the original x86-64 code (under Rosetta, which writes a golden file), then the arm64 build against that file |
| libstdc++ | `libstdcxx.*` | the system library provides the GNU ABI the game needs. `libstdcxx.gnu.*` (not in a build configured with `-DRS_GNU_STDCXX=OFF`, the installer's): `shims/libstdcxx/gnu`, the same names natively (for iOS, and a Mac app built with `RC_GNU_STDCXX`), against the system library: `abi_test.cpp` linked with it (`.abi`), every word of the stream vtables and VTTs (`.vtables`), random tree and string edits against models and a transcript of the stream members' output, input and seeks (`.stress`), each diffed with the system library's; the 93 imports bound as the runtime binds them, 55 to the app's own (`.imports`) |
| Shims | `shim.<name>.macho` | each built shim has the expected architectures and install name (`tools/check-shim.sh`) |
| Linux port | `linux.imports` (`linux/test_import_census.py`), `linux.first_run` (`linux/test_first_run.py`), `linux.loader` (`linux/test_loader.py`), `linux.install` (`linux/install/test_rs_install.py`) | the table of what this game imports from macOS and what a Linux build does about each ([docs/linux](../linux/TESTING.md)): the census on a made-up Mach-O, the table's form, and with the decrypted image at `RC_IMAGE` or `build/steamless` that the table names exactly its imports; and that what the Linux design and `linux/README.md` say of the imports, the patch sites, the edits and the overrides is the tables'. The first run: the game's code run untranslated in an x86-64 process (`arch -x86_64 /usr/bin/python3 linux/test_first_run.py` on a Mac), a made-up image's initializer and its counted import, an unanswered import named, and the decrypted image's 3,487 initializers; on arm64 only its tables. The loader: on any machine the C table made from the import table and that the Darwin layer answers only imports the table gives it; on x86-64 Linux the build (`make -C linux`) without a warning, the layer's own test, a made-up image, an unanswered import named, the decrypted image's initializers with the same counts, the Steam library's own three tests built for Linux, and with `RS_GAME_DIR` the game's start; where SDL 3's, EGL's and OpenGL's headers are, the renderer's offscreen test and the Cg library's render test built for Linux, and with `RS_GAME_DIR` the game's first screens drawn with no display, Enter on the title screen leading to the profiles past the sign-in, and the built-in fixes' intro skip through a hook point, with all of their mid points in; a mod loaded from the mods folder with its hook run, its edit group written and its drawing over the frame through the overlay API read back, every edit and every mid point of the tables put in (a breakpoint where no jump can be written), and what the program writes into code on code of the test's own (`linux/test/patch_test.c`); and on any machine the mid points' and the edits' tables as the build takes them. `linux/check_patch_sites.py` checks `linux/patch-sites.tsv` and `linux/patch-edits.tsv` against the decrypted image where capstone is (the build's venv). The setup: on made-up Steam folders and a made-up game, on any machine: where Steam's downloads are, the Mac's install tools with Linux's answers (no step worded for the Mac app), the DLC list from Steam's caches and the ticket's precedence, a setup from a folder and from Steam's download with the DLC depots' archives, the offline keys in `Rocksmith.ini`, the saves seeded without the stored sign-in, one game at a time, and the progress window's lines. The title logo for it (`loadscreen.logo`, `tools/loadscreen/test_logo.py`): the tag put on a made-up texture with the standard library alone, only the blocks under it changed, and `tag.png` against what `rearmed.py` draws where Pillow, numpy and the font are. The installer's settings (`linux.settings`, `linux/install/test_rs_settings.py`): the Linux page's mods and options against the Mac installer's lists in `RSReARMedInstaller.swift`, the values an option takes, and `settings.env` and `options.env` read and written as the launchers have them. |

`win-x86.install` and `win-x86.shaders` are in the same CTest run:
[Windows testing](../windows/TESTING.md#tests-in-the-repository).

Outside CTest:

- **Steam layer**: `make -C shims/steam check` (exports against the game's imports, both slices) and
  `make -C shims/steam test` (vtable slots, the ABI tests and Enumerate's copying, `tests/test_enumerate.cpp`;
  arm64 and x86_64, the x86_64 runs need Rosetta).
- **Network guard**: `tools/ws8/netguard/build.sh --test` builds `netguard_test` and runs it on both
  architectures ([Offline checks](#offline-checks)).

### The recompiler

The recompiler's own tests are in [its README](../recompiler/README.md#tests); the 32-bit front end's
differential test is in [Windows testing](../windows/TESTING.md#the-recompiler). For this edition:

- **Edits and mid points** (`recomp.inner64`, or `python -m test.x64.innercases --out DIR` in `tools/ws7/recomp`):
  the 64-bit front end's edits and mid points (`xlat/inner.py`, `rc_mid.h`) on a made-up x86-64 Mach-O: edited
  code against Unicorn with the switches off and on, mid point hooks against answers, bad tables refused. It
  skips without Capstone and Unicorn. Learn & Play's counterpart is `test/x86/innercases.py`.
- **The Mach-O's tables** (`python3 tools/ws7/vtables/test_macho.py`, with `RC_IMAGE` set to the decrypted image
  for its part on the game): the reader the translator uses off the Mac, held line for line to Xcode's `objdump
  --macho` and `nm -U` ([the recompiler's tests](../recompiler/README.md#tests)). Until it has passed here with the
  image, the Mac's build keeps asking Xcode's tools.
- **App build**: `tools/ws7/recomp/app/build-m4.sh` starts the new app once with `--init-only` (maps the image,
  binds the shims, then exits) and fails if that does not print its `init-only:` line.
  `tools/ws7/recomp/build/build.sh` links a smoke test of the translated image and checks zlib's
  `adler32`/`crc32` against the system's (`RC_SMOKE=0` skips it; the default with `RC_LTO`).
- **Thunk prototypes** (`python3 -I tools/ws7/recomp/thunks/test_sigs.py`): what `sigs.py` reads of clang's AST
  for the import thunks, as Apple's clang prints it and as a newer clang does for arm64 Linux (`__size_t`, a
  record's linkage, a typedef of an unnamed struct, the `struct __va_list`), and the Darwin layer's 4-float vector
  as a vector in and out. Its cases that run clang skip without one.
- **Thunks for each host** (`python3 -I tools/ws7/recomp/thunks/test_gen_thunks.py`): the Mac's thunks and arm64
  Linux's (`gen_thunks.py --host linux`): the file functions, the decorated names, the printf family, NSLog and the
  struct-returning send, and a callback's trampoline, on each; the Darwin layer's prototypes read from its sources
  (with clang). With `RC_IMAGE`, capstone and `RC_SIGS_FLAGS` for arm64 Linux, the game's thunks are made and
  compiled, and what their object needs from outside is checked; otherwise those cases skip.
- **Seam unit test**: `tools/ws7/recomp/app/test/build.sh OUTDIR` (or `RC_UNIT_TEST=1` for `app/build.sh`): the
  engine seam without the game.
- **Translation**: the generated C of the whole image is the same across runs and scheduling (`--jobs`,
  `--batch`); compare two `gen/` directories with `diff -r`.

### On GitHub

The **Tests** workflow (`.github/workflows/tests.yml`) runs on every push to a branch and every pull request. Its
job `Mac`, on GitHub's Mac with the Xcode the releases are built with, makes the build's venv of
[Build by hand](INSTALL.md#build-by-hand) (step 2, with `win-x86/install/requirements.txt` too, whose Unicorn and
pefile the recompiler's cases and Learn & Play's installer tests need), configures the root CMake build (step 4,
with `-DRS_WERROR=ON`) and runs `tools/release/check.py --all`, which builds it and runs every suite of
[Release checks](#release-checks). The run's summary has a line for each suite, and its artifact `mac-checks`
has check.py's logs and `checks.json`. Its job `Linux` builds and tests the Linux edition where the commit has
one, and passes with nothing to do where it has not.

What it leaves out: the game. No game file is there, so the tests that need one skip or are left out as on a
Mac without the game (the decrypted image, the installed game, `cache.psarc`, extracted videos, shader dumps);
the game is not translated or built (step 5), the installer's window is not looked at, and no game runs. The
audio tests' cases on a real device run only where the runner has one. A release's game runs are still made
where the games are.

GitHub's Mac is a virtual one: Metal, through a virtual device, and no OpenGL. The workflow sets `RS_VIRTUAL_MAC=1`,
and `check.py` leaves out the CTest tests labelled `needs-opengl` (the GL backend's own tests, its comparisons with
Metal, the translator's check against GL's compiler, Cg's GL tests and the overlay on GL), each suite's note saying
how many; `lp.d3d9` runs on Metal alone, and `opengl.metal.cache` leaves out its counts of archive misses, as that
device builds some pipelines that no archive holds, `MTLPipelineOptionFailOnBinaryArchiveMiss` or not, and compacts
its archives up to three times there where a compacted one was refused for lacking most of its pipelines (that device
has written one the next run found nothing in, which its own lookups may not see; on a Mac, once). Its threads keep no
real time under load either, so `lp.d3d9` leaves out its checks that `Present` waits no longer than it should,
`lp.audio` its checks that a stream did at least so much in its time, and `platform.present.metal` its bounds on how
long a present and the warm-up take (each prints a `SKIP` line); what they did still counts, and each present still
has to get its drawable. `audio.fake.live` lets its ring run dry there only within a second after its capture or its
clock was held up more than 2 ms. The Metal halves run there; a Mac runs the rest. A new test that draws with OpenGL
gets the label, and a new check that something keeps pace with real time is left out there the same way.

Which checks a pull request has to pass before it can be merged is a setting of the repository, which its owner
turns on: a ruleset (or branch protection) on `main` that requires the status checks `Mac` and `Linux`. GitHub
offers a check there once the workflow has run in the repository. A first pull request from a fork runs once a
maintainer approves it, and a merge queue, if one is turned on, runs the workflow too (its `merge_group` trigger).

## Installer tests

The installer app's window has no automated test; `steamless.decrypt`, `play-native.gamefiles`,
`play-native.settings` and `play-native.cache_overlay` cover what it runs, and `installer.update` the app
replacing itself. The app is checked by hand, end to end, with a test home:

```bash
HOME=/path/to/test-home "tools/installer/RS Re-ARMed Installer.app/Contents/MacOS/RS Re-ARMed Installer"
```

Its build folder, logs, the launcher and `~/Library/Application Support/RS Re-ARMed` then go under the test
home. Its preferences do not: the installer keeps its choices (game, build folder, renderer) in the real user's
defaults (`UserDefaults`), so a test run changes what the next real run starts with.

- **Cases**: a fresh build and install, Skip during Preparing shaders, an update after a simulated renderer
  fallback (the popup shows OpenGL), quitting mid-build, the download of a release's source, and the Settings
  and switches sheet (the switches a `settings.env` and `options.env` have shown set, Save writing the files
  into the test home, Reset to Defaults and Save removing them, Advanced collapsed at first unless one of its
  switches is set, and the orange line for a game installed before the page's files were read).
- **A whole first install**, for a home of its own: link `<home>/Library/Application Support/Steam/steamapps/
  common/Rocksmith2014` to the clean depot, start the app with `-Game mac` from outside the repository (it takes
  the current folder's repository if there is one), and click Build & Install: the only click until the run
  ends, about 20 minutes, with `Rocksmith2014_x64_decrypted` matching the pin.
- **The game without a Steam install** (`gamefiles.py mac-game`, and `install.sh` with a downloaded game) runs
  without touching Steam, on the stand-ins of [Windows testing](../windows/TESTING.md#the-installer-app)
  (`RS_STEAM_DIR`, `LP_STEAM_EXE`, `LP_STEAM_PROCESS`). For this game the made-up Steam folder signs in account
  42 (`[Logged On, 4, 7] [U:1:42]`) and has its ticket in `userdata/42/config/localconfig.vdf`, for the DLC step;
  the script takes `+download_depot APP DEPOT [MANIFEST]` and fills `steamapps/content/app_APP/depot_DEPOT`; and
  `RS_MAC_TARGET` is a `target.toml` with the made-up program's `exe_size` and `exe_sha256` and
  `depot_disk_bytes = 0`, so the real depot is not needed. `mac-game --locate` then fails, `mac-game` sends one
  command and prints `game-from download` and the folder, and `RS_NATIVE_HOME=… RS_NATIVE_LAUNCHER=…
  tools/play-native/install.sh <a built app>` with `RS_GAME_DIR` at that folder fetches each DLC of the ticket
  and copies only the `_m` archives. A clean download of the Mac depot made earlier is found by
  `mac-game --locate` with nothing sent, and `gamefiles.py sync <that folder> <test home>/game --edition mac`
  shows what an install from it copies. With the real Steam, the rules of the Windows page hold. Not yet run:
  the download itself from the real Steam through this code, the installer's window on this route (Finding the
  Mac game, Downloading your DLC), and a game started from such a copy.
- **The window as a run leaves it**, with nothing run: `RS_INSTALLER_PREVIEW=installed`, `failed`, `update` or
  `updated` in the app's environment shows the box of a finished install (Start the Game, Show in Finder), of a
  failed step (Try Again, Show Log File), the title row's button for a newer release (which has no installer to
  take, so its offer is the page), or the box of an installer that has just replaced an older one. Close (Escape) is at the bottom
  right once a run has ended, stopped ones too, with Build Again (Build & Install after a run that did not
  finish) beside it. Looked at in the three previews, not yet after a real run. AppKit draws and lays out an app by
  the SDK it was built with, and GitHub's runner may have an older one than this Mac (1.18.0's installer, built with
  macOS 15's, had the box's texts over the line above it). To look at a build as that SDK's, change the version its
  program names and sign it again: `vtool -set-build-version macos 12.0 15.5 -replace -output OUT PROGRAM`.
- **The installer replacing itself, in its window**: `RS_TEST_KEEP=1 tools/installer/test_update.sh` keeps its
  scratch folder, with the installer built with the test's key (`tree/tools/installer`) and a release in each
  `r-*` folder. Those releases are the same program with another version written on it, so for the window build
  a second copy of `tree` with another `VERSION`, zip it (`ditto -c -k --norsrc --noextattr --keepParent`), sign
  the zip with `test.key` (`swift tools/release/sign.swift sign`) and write a `feed.json` like the `r-*` ones.
  Then, with a copy of the first app outside any checkout:
  `open --env RS_UPDATE_URL=file://<folder>/feed.json "<copy>/RS Re-ARMed Installer.app"`. The offer names both
  versions and shows the release's text; Update Now puts the new app in the copy's place and opens it, and its
  box above the log says "This installer is now v…" with what it replaced. The buttons answer to System Events
  (`click button "Update Now" of window 1`), and the box's texts are in `groups of window 1`. Run this way on
  2026-11-17. Not yet run: a copy macOS itself approved at its first start (downloaded with a browser, opened
  through Privacy & Security), where macOS may run it from a read-only place (the offer then says to move it)
  or guard the app against being replaced (the update then stops with macOS's reason and the installer as it
  was); and the download from GitHub itself, which needs a release that has a signature.
- **The standalone installer's check of its download**: `tools/installer/build.sh` prints `source digest:` and
  builds it in, and the app logs `The source is the one this installer was made from` before it runs anything.
  An archive of another commit in `RS_SOURCE_URL` must stop it at Downloading source. Not yet tried through the
  app.
- **A test home on another disk**: its `logs` folder has to be a link to the startup disk (the launcher's
  `open --stdout` there fails with -10810), and each new build asks for the removable volume once per app, the
  launcher and the game. Someone has to click Allow; until then the process stands still in `open`, with no
  window. A new build asks for the microphone too, wherever its home is: until someone answers, the game stands
  still in its audio start (a CoreAudio call that waits on the system), after the `[rs-mtl]` lines and before the
  title, at no CPU and with one snapshot.
- **`tools/play-native/install.sh`** takes `RS_NATIVE_HOME` and `RS_NATIVE_LAUNCHER` for a test install that
  leaves the real one alone; the launcher's `RS_NATIVE_SEED=0` skips copying the Steam saves (for a prepared
  `steam/` folder). The test install gets its own copy of the game files from `RS_GAME_DIR` (clones when the
  test folder is on the game's volume; a real copy of the whole game and its DLC otherwise, so check the free
  space first). To prove a run reads no Steam folder, start the game with `HOME` set to a folder without one:
  the copy, `.rearmed/steam.env` and the `steam/` saves are all it needs.

### The installer app

One app installs both games. How each of its screens is driven, its launch options, and the stand-ins for Steam
and Apple's tools that show every message of the box above the log:
[Windows testing](../windows/TESTING.md#the-installer-app).

## Game runs

The game is tested in a **separate test install** (`RS_NATIVE_HOME`, `RS_NATIVE_LAUNCHER`), never the user's,
with a test profile, and on both renderers (`RS_GL_BACKEND=gl` for OpenGL). Keep a copy of the test home's
`steam/`: a run that goes astray can change or delete the profile. Before reporting a game bug, check whether it
also happens in the original game under Rosetta.

Use the original `cache.psarc` in a test copy: with a fast-load one a start can stay on the loading screen for
minutes without the loading-screen fix (`RS_MODS_MENU_RETRY=0`; [PLAN.md](PLAN.md#open-issues)), its short intro hides intro problems, and the overlay changes nothing
in a cache that has the entries.

### Unattended runs

An unattended run has no one to play, but it can have a guitar input: the test input below plays the game a
recording or a tone. What it has:

- **The test input** (`RS_AUDIO_FAKE_INPUT`, both editions): an input device that isn't there, "RS Re-ARMed Test
  Input", listed with the real ones, with as many channels as the switch names, comma-separated, each one of:
  - a WAV file's path, played over and over: 44.1 or 48 kHz, mono or stereo (mixed to one channel), 16-bit, 24-bit
    or 32-bit float;
  - `tone:MIDI[:SECONDS]`, a plucked string's note, decaying, again every SECONDS (default 2); a fraction is cents,
    `tone:40.1` is E2 10 cents sharp;
  - `calibrate[:MIDI]`, what the game's calibration needs: 12 s of loud plucks of MIDI (default 40, E2), one every
    half second at about -1 dBFS, then 15 s of silence for "MUTE THE STRINGS", over and over;
  - `silence`;
  - `live[:CHANNEL]`, channel CHANNEL (default 1) of a capture the host feeds it (`rs_audio_fake_live_source`,
    `rs_audio_fake_live_write`): on iOS the guitar input, from RemoteIO ([ios/README.md](../../ios/README.md#the-mac-game));
    with nothing fed, silence. Its ring holds the I/O buffer, half the capture's burst and `RS_AUDIO_FAKE_LIVE_MARGIN`
    frames (default 64), and the device's clock follows the capture's instead of the output's; with `RS_AUDIO_LOG=1`
    `test input: live ring L/M/H frames (least/mean/most) for TARGET, clock +N ppm; ran dry N, skipped N, dropped
    N frames` every 10 s: a ring that runs dry or is skipped back is heard as a click.

  `RS_AUDIO_FAKE_INPUT=tone:40,tone:45` is a low E on channel 1 and an A on channel 2. A tone peaks at -6 dBFS;
  `RS_AUDIO_FAKE_GAIN_DB=N` raises or lowers every channel. To the game it is an interface: each channel an entry of
  DIRECT CONNECT's list ("RS Re-ARMed Test Input channel 1", ..., after the cable and before the other interfaces),
  with the input level of any input but the cable. It runs in real time at the rate and I/O buffer the game sets,
  on a thread of its own, whatever real devices there are; its clock keeps the default output's pace while that
  runs. A profile takes it as any input (Path/Input, DIRECT CONNECT, the entry) and then keeps its name, so give it
  a test profile. The log has `[audio] fake input: 2 channels: tone:40 (E2, 82.4 Hz, every 2 s), tone:45 (A2,
  110.0 Hz, every 2 s)`, and a line for an entry it can't use, which is silence; with `RS_AUDIO_LOG=1`
  `[rs-audio] test input:` lines say what the game does with the device (its rate, buffer, I/O functions started
  and stopped), `input device 4194048 "RS Re-ARMed Test Input" (list entry 0) opened, 2 channel(s)` an entry the
  game opened, and the game's input has its peak every 5 s (`guitar input "RS Re-ARMed Test Input": peak -6.0
  dBFS, 0 clipped`). rearmed-mods' Show Current Note (`ShowCurrentNoteOnScreen = on` in `RSMods.ini`) logs the note
  the game's pitch detection hears, `[rsmods] game note: 40`, with `RS_MODS_LOG=1`. Unset, empty or `0`: no test
  input, and none of its code runs.
- **Test cables** (`RS_AUDIO_FAKE_CABLES`, both editions): Real Tone Cables that aren't there, a device each, for
  runs that need more than one cable (several players). The entries are the test input's (`live` is silence: a
  cable has no capture), one a cable: `RS_AUDIO_FAKE_CABLES=tone:40,tone:52` is two cables, an E2 on the first and an
  E3 on the second. Each is named "Rocksmith USB Guitar Adapter", with the cable's vendor and product in its model
  UID, so the game and the shim take it for a cable; mono, 48 kHz alone, its own id (4194064, 4194066, ...) and UID
  (`rs-rearmed-test-cable-1`, ...), listed after the test input and before the real devices, which it can be used
  with or without. Its clock is the host's. The log has `[audio] fake input: 2 cables, "Rocksmith USB Guitar
  Adapter": 1: tone:40 (...), 2: tone:52 (...)`; with `RS_AUDIO_LOG=1`, `[rs-audio] test cable N:` lines say what
  the game does with each.

  What runs showed, the same in both editions (`tone:40,tone:45`, a test profile whose input was the first entry):
  the game opens both channels at the title, and from the main menu on the log has `game note: 40` with each pluck
  (and `-1` between). The tuner (Space on the main menu, Down twice to TUNER, Return, Return on E STANDARD)
  takes the E: it reads the tone 12-14 cents sharp, as it did a pure 82.41 Hz sine from a WAV file, with the
  device's frames counted at 48,000 a second (a tone of `tone:39.88` is in tune to it and the tuner goes on to the
  A string; whether the game reads a real guitar so too is not known). Return on the tuner is Calibrate: with a
  tone it raises the level a few steps and stops at "LOUDER!" (a pluck every 2 s is too little), with `calibrate`
  (or a WAV of the same) it goes "KEEP GOING!", "MUTE THE STRINGS", saves the profile and comes back to the tuner,
  the level set (`input level: ... to 0.1389, gain -9.1 dB`); Esc cancels it. A test needs none of it: the game
  calibrates only when asked (Return on a tuner, Calibrate on "Calibrate now?" after a new input, where "Not now"
  skips it), and Skip Tuner (`fwddelete`) passes the tuner too; until a calibration has run in the edition's folder
  (`input-level-calibrated`) the input is at unity, the test input's -6 dBFS. Not run yet: two players (player 2
  on channel 2), a song, a WAV of a real guitar. Keys from keyfifo here: Return on the title and the profile, then
  `space`, `down`, `down`, `return`, `return` to the tuner ([Learn & Play's script](../windows/TESTING.md#unattended-runs)).
- **`tools/ws8/keyfifo`**: keys for a running game from a FIFO, in either edition. Build it with
  `tools/ws8/keyfifo/build.sh OUTDIR`, start the game's executable with `RS_KEY_FIFO=FILE` and
  `DYLD_INSERT_LIBRARIES=<home>/libnetguard.dylib:OUTDIR/libkeyfifo.dylib`, then write a command a line to
  `FILE`: `key NAME [MS]` (`return esc delete fwddelete tab space up down left right shift ctrl alt cmd`, a
  letter or digit, or a hex key code), `text STRING [MS]` (1.5 s between letters by default, which the song
  search needs), `click X Y`, `front` (the game's app and window in front) and `quit` (the app menu's Quit, which
  ends the game in under a second, from inside a song too). Keys go into the game's own event queue, so nothing
  else on the Mac gets them.
- **Starting it**: export the variables and start the executable itself, with the launcher's environment
  (`tools/play-native/launch.sh`: `RS_STEAM_MODE=stub`, `RS_STEAM_DATA_DIR`, `RS_NATIVE_HOME`). Through `env`
  or `nohup` macOS drops every `DYLD_` variable, so neither the guard nor keyfifo loads (a command then leaves
  no `keyfifo:` line in the log, and no key arrives). In zsh a job started with `&` also runs at nice 5. Check
  that `netguard.log` says `mode=block` before going on. A launcher in a test home on an external drive stops at
  macOS's prompt for that drive; the executable started directly does not.
- **The focus**: a key reaches the window only while the game has the focus, and any other app coming forward
  loses it quietly: send `front` before keys. With `RS_KEY_DIRECT=1` keys arrive in front or not. Started from a
  shell the game never has the focus until `front`. Started by a test copy of the launcher with `RS_KEY_DIRECT=1`,
  the title took no Return until a `front`, and the menus lost keys whenever another app had come forward in
  between: on a Mac in use, send `front` a second before each key, and `front` every 30 s during a song, which
  pauses when the game loses the focus.
- **`tools/perf/run.py CONFIG OUT --route-only`** ([Measured runs](#measured-runs)): the whole route to the note
  highway and out, each key waiting for its screen.
- **Seeing a run**: snapshots (`RS_GL_SNAPSHOT_DIR=DIR`, `RS_GL_SNAPSHOT_SECS=N`; each is a readback of about
  70 ms, so judge smoothness without them; one a second can fall behind the game on a busy machine, by 20 s after
  ten minutes and by more under load, so take one every 3 s to see the screen a key led to), frame times
  (`RS_GL_FRAMETIMES=FILE`; keep the window in front for anything measured) and the logs of
  [Diagnostics](#diagnostics). The rearmed-mods library
  (`rearmed-mods.dylib` in `<home>/mods/`, `RSMods.ini` in the game folder, `RS_MODS_LOG=1`) logs a `menu:` line
  for each screen, which is what a script should wait for.
- **The installed app by `open`**: the launcher hands the game only what it lists, so a test copy of its
  `Contents/Resources/launch.sh` adds keyfifo, `HOME`, `CFFIXED_USER_HOME` and any other variable to `open`'s
  `--env`s; without `HOME` the game writes to the real `~/Library/Caches`.

**The screens by key**, from the start to the note highway (the `menu:` name in brackets). The times are what
test runs showed: wait for the `menu:` line, or look at a snapshot, rather than count on them.

| Screen | Keys | Notes |
|---|---|---|
| Title (TitleScreen) | Return | up about 8 s after the start with the intro skip, about 31 s without. Give it 6-8 s after it appears: a Return in the fade-in is lost, and Esc there opens EXIT GAME |
| Profile list (ProfileSelect) | Return | `fwddelete` here deletes the profile. With no profile, Return starts the first-time screens (Down to New profile, Return, a name, Return, then "Have you played Rocksmith before?"). With rearmed-mods' `ForceProfileLoad` the game goes to the main menu by itself |
| Main menu (MainMenu) | Return on LEARN A SONG | up about 25 s after the profile with a few DLC archives; a large library's mounting takes 5 to 8 s (2,326 archives; the time to the menu has not been taken since the mounting got faster), and a Return during it can be lost: wait for the `[rs-mods] DLC:` line. The list: LEARN A SONG, ENUMERATE, SESSION MODE, NONSTOP PLAY, LESSONS, GUITARCADE, MULTIPLAYER, TONE DESIGNER, EXIT GAME. ENUMERATE and EXIT GAME are the overlay's: without it (`RS_MODS_OVERLAY=0`) there is no ENUMERATE, and SHOP and UPLAY follow TONE DESIGNER |
| Song list (LearnASong_Songs) | `/`, the letters, Down, Return | `/` opens the search (Shift in Learn & Play), Tab opens SORT BY. The open box says how many songs match: with nothing typed, how many the list has (`263 Matches`). Letters 1.5 s apart; a key down and up in one frame is lost for text. Return with no match leaves the box open |
| Song page (LearnASong_SongOptions) | Return on Play Song | |
| Tuner (LearnASong_PreSongTuner) | `fwddelete`, then Return | up 15-30 s after Play Song. `fwddelete` is Skip Tuner, Return answers "Yes, continue without tuning" about 5 s later. Return on the tuner itself starts Calibration, which waits for a guitar (Esc cancels) |
| "TUNE UP!" (SelectionListDialog) | Return | instead of the tuner on a profile with no input (DISCONNECTED) |
| Note highway (LearnASong_Game) | | 20-40 s after the tuner, after the venue's intro |

- **Path/Input** (Ctrl on the main menu or the song list): Down to INPUT, Right and Left step through REAL TONE
  CABLE, MICROPHONE, DISCONNECTED and DIRECT CONNECT; on DIRECT CONNECT, Down and Return list the inputs and
  Return takes one, shown as CURRENT INPUT. Right twice on PATH moves Lead Guitar to Bass (Left twice back, or
  the profile stays on Bass). Esc goes back. A change reaches the profile only when the game saves it: leave by
  the menus, as a kill loses it.
- **Without a guitar**: on REAL TONE CABLE or DIRECT CONNECT with nothing connected the tuner stops at "It
  sounds like your cable is unplugged", so set DISCONNECTED first (from REAL TONE CABLE: Ctrl, Down, Right twice,
  Esc; a kill loses it, so each such run sets it). DISCONNECTED plays songs but greys out Session Mode, Lessons,
  Guitarcade, Multiplayer and the Tone Designer. Exactly one device named "Rocksmith USB Guitar Adapter" (a
  Loopback device of that name works) gives REAL TONE CABLE; two give "Two Rocksmith Real Tone Cables have been
  detected" at the tuner.
- **In a song**: Esc pauses (LearnASong_Pause): RESUME, RESTART, TUNER, MIXER, CHORDS, EXIT; Bass has no
  CHORDS. The menu keeps its cursor, so press Up six times before counting Down, keys 0.6 s apart, and look
  before Return: a key is lost now and then. CHORDS lists only the named chords met so far; Esc goes back to the
  pause menu and a second Esc resumes. Space in the pause menu is Riff Repeater: Down twice to SPEED, Left once a
  second, `key delete` resumes. EXIT goes to the song's page; Esc from there is the song list with the search
  still in it (`/`, Delete ten times, then the new letters).
- **The other modes**: LESSONS: Down to a lesson, Return, Return to start it; Esc gives RESUME, EXIT LESSON.
  SESSION MODE: Space on the band screen starts it, after the tuner. NONSTOP PLAY: Return on START NONSTOP PLAY,
  the tuner, Delete, Return. GUITARCADE (the sixth entry: Down five times), Return on TECHNIQUE GAMES, Down to the
  second game (the first, Gone Wailin', has no tuner), Return: the game's tuner (Guitarcade_Tuner). `fwddelete` is
  Skip Tuner there too, Return answers its warning, and the game is up about 10 s later (Guitarcade_Game) on
  "MAKE SOME NOISE!", which waits for a guitar; Esc goes back to the list. A Return on the tuner is Calibrate, which
  comes back to the tuner. MULTIPLAYER:
  [By hand](#by-hand-and-with-computer-use).
- **The lists**: the profile list is one of the game's scrolling lists, and so are these. NONSTOP PLAY's songs:
  Down and Return on its page is SONG LIST EDITOR (`NonStopPlay_SongList`); Return there ticks a song, Esc goes
  back. A tuner of Nonstop Play that is cancelled (Esc) shows the set list, which brings the tuner again by
  itself: a second Esc within two seconds leaves to the page. TONE DESIGNER (the eighth entry: Down seven
  times): Return on EDIT TONE (`ToneDesigner_EditTone`: PRE, AMP, LOOP, CABINET, RACK), Return on a slot with
  gear in it (`ToneDesigner_EditGear`: its knobs, then CHANGE, MOVE, REMOVE, FINISH; Return on a knob gives it
  Left and Right until the next Return), Return on CHANGE for the categories (`ToneDesigner_CategoryList`) and
  Return on one for its gear (`ToneDesigner_PedalList`, `ToneDesigner_RackList`). Esc goes back a screen at a
  time; from the Tone Designer's own menu it asks SAVE TONE?, where Down and Return is No. Keys sent while
  a screen moves in are lost, and the main menu loses them for longer (of seven Downs sent 20 s after it came
  up, on a busy machine, three arrived): wait, send them a second apart, and look at a snapshot before a Return
  that depends on the cursor. The key's name is `esc`: a name keyfifo doesn't know is skipped (`keyfifo: no key` in
  the log).
- **Tools** (Space on the main menu): DIFFICULTY SETTINGS, TONE DESIGNER, TUNER, OPTIONS (Down three times),
  SHOP, CHORD BOOK, TECHNIQUE GUIDE, STATS. Return on OPTIONS, then on MIXER, is the mixer's page;
  [Measured runs](#measured-runs) has the way to Venue Mode.
- **ADV DISPLAY SETTINGS** (RS Re-ARMed's options): Return on OPTIONS (`OptionsMenu`), Down three times and Return
  (`AdvancedDisplaySettings`). RS Re-ARMed's rows come after the game's own; Return on one opens it (`EditSetting`),
  Left and Right change it, and Backspace goes back to the list. Each change is a `menu options:` line in the log,
  with the switch and its value. A switch set with `launchctl setenv` to another value than `options.env`'s (for the
  renderer, `RS_GL_BACKEND`) greys its row, which says the value and SET FOR THIS SESSION, with a `menu options:`
  line at the start. With the mouse (a 1280x720 window, engine pixels as the movie's): the list's scroll bar is at x 686
  from y 40 to 680, a press there and a move drag the focus along it, and a press on a row (x 250) opens it; Esc
  while the button is held, then the release and Return on ADV DISPLAY SETTINGS, gives a list that doesn't follow
  the pointer.
- **Quitting**: Esc on the main menu, Return on "Are you sure you want to quit?" goes to the title; Esc there
  and Return on EXIT GAME? is a normal quit, which saves the profile.

**Checks that have a route.** Learn & Play's counterparts are in
[Windows testing](../windows/TESTING.md#unattended-runs). The `[rs-mods] ` lines are the built-in fixes', logged
with `RS_MODS_LOG=1`.

- **No intro screens** (`RS_MODS_INTRO`): boot to the title several times, with the original `cache.psarc`.
  Snapshots show white, about three seconds of black, then the title, and the log has `[rs-mods] intro:
  skipped`; with `RS_MODS_INTRO=0` the Ubisoft logo and the legal screens must still show. The failure to look
  for is the loft fading in with no title on it. Switched off through `settings.env`, the log starts with
  `[settings] RS_MODS_INTRO=0` and the fixes' `[rs-mods] fixes on, …` line says `intro skip off`; an
  `RS_NETGUARD=log` line in that file is logged as ignored.
- **Auto Save warning** (`RS_MODS_AUTOSAVE`): the main menu comes up after the profile with no dialog, and the
  log has `[rs-mods] auto save warning skipped`; with `RS_MODS_AUTOSAVE=0` the RS2AutosaveWarning dialog comes
  back. The skip must keep the game's input mode step: a DIRECT CONNECT profile with an interface connected must
  reach the tuner, not "It sounds like your cable is unplugged". Not checked: a Real Tone cable or Microphone
  profile, and a cached mode to restore.
- **Frame rate fixes** (`RS_MODS_FRAME_RATE`): the log has `[rs-mods] frame rate: on, 8 of 8 points`, and
  `[rs-mods] frame rate: off` with `RS_MODS_FRAME_RATE=0`; `--init-only` is enough to see it. `RS_FPS=120` makes
  the frames short enough for the hooks to act on a 60 Hz screen, and a route to the highway then goes through
  the tuner with them. What they do takes a guitar, by hand: at `RS_FPS=120` or `240`, Return on a tuner opens
  calibration, which should settle as at 60 Hz, and a Guitarcade game's tuner should complete. Not done yet.
- **Skip Tuner in the Guitarcade** (`RS_MODS_GUITARCADE_SKIP`): the log has `[rs-mods] Guitarcade Skip Tuner: on`
  (`--init-only` is enough to see it), a Guitarcade game's tuner shows DELETE Skip Tuner beside Cancel and
  Calibrate, and the route above ends in the game: `menu: Guitarcade_Tuner`, `SelectionListDialog`,
  `Guitarcade_Tuner`, `Guitarcade_Game`. With `tools/perf/run.py`: `--profile-keys "space esc:4 down down down down
  down return:8 return:8 down return:15 fwddelete:6 return:25"` (the first key has to change the screen, hence
  Space and Esc). Not run: the switch off, and a game played after a skip.
- **The white loading screen** (`RS_MODS_MENU_RETRY`): the log has `[rs-mods] menu movie request again: on` (`--init-only`
  is enough). The bug needs the file index to be late: start the game with a community fast-load `cache.psarc` in the
  copy and the CPU kept busy (`yes > /dev/null` a few times, as many as the machine has cores), with
  `RS_MODS_MENU_RETRY=0` for a start that stays white and then without it. When a menu's request is refused the log
  has `menu load: 'NAME' was rejected (not indexed yet); waiting for the indexer`, then `is indexed now; asking again
  (request 2)` and `accepted after 2 requests`; a `WARNING ... fallback N of 6` line means the index's file was not
  seen being published and the fix is going by its 5 s timer, which is worth a report. A start with no refused request
  has none of these lines. Not run in the game: the Mac's sites are matched by their code only.
- **Learn a Song with more than five arrangements** (`RS_MODS_ARRANGEMENTS`): the log has `[rs-mods] Learn a Song
  alternate arrangements: on`. The crash needs a song with six arrangements or more (a custom song with, say, Lead,
  Lead 2, Rhythm, Rhythm 2, Bass and Bass 2): Learn a Song, search for it, Return. Without the fix the page crashes in
  the renderer; with it the page shows four of the other arrangements and `Learn a Song: a song with more than five
  arrangements shows four alternates at a time; ...` is in the log once (`...: on, scrolling` at the start; plain `on`
  means the game lacks a point of the scroll and the page shows its first four alternates, as `Learn a Song: ... shows
  the first four alternates` says). Scrolling: on the last of the four, arrow Down (or the wheel) moves the window
  one arrangement, the last entry's label says how many are below (`(+2)`), the first one's how many are above
  (`(-1)`), the focus stays on the entry it was on, and arrow Up on the first goes back; the log has `Learn a Song:
  Down, window 0 -> 1 of 7 alternates`. Enter on a shown entry plays that arrangement (check an entry after a scroll,
  not only before); the header (title, artist) is still there after a scroll and the recommendation buttons still take
  the focus. Leave the page and open it again (or another song): it starts at the top. A song with five or fewer
  arrangements shows what it did. Report what the log says if a scroll shows nothing or the renderer stops.
  The co-op page (Multiplayer, two players, Learn a Song) lists a song's arrangements in one column; with more than
  eight (the test song above), it shows eight, the one selected among them, and arrow Down on the last scrolls (`Learn a
  Song: co-op list scrolled to 1 of 8`); Up from the first goes back; the focus moves one arrangement at a time, and
  Enter on an arrangement starts that one (`co-op select ... -> record N` is in the log when the game's own choice was
  another). The start line says `co-op arrangement list: on`. Not run in the game.
- **Batched DLC mounting** (`RS_MODS_BUDGET_MS`): the log has `[rs-mods] DLC: N archives mounted in F frames,
  T s` once the profile has loaded, which is the end of the mounting: every archive's package is loaded and every
  song manifest asked for is in by then, and the menu's "Enumerating downloadable content..." goes with it. When
  the manifests came later than the last archive the line ends `, their songs in the lists S s later`, F and T
  being the frames and the time to the last archive. A second line, `DLC: A of the steps' Q file questions asked
  of the step's archive alone`, says how many of the steps' questions about the shader cache did not go to every
  mounted archive: all but those of the first step (1,460 of 1,470 with 147 archives), and of any step that mounted
  nothing or something the fix cannot answer for (with 2,326 the line read 23,210 of 23,240);
  a line `DLC: PATH is there, and a step was told it was not` would say that an answer was wrong. Three checks of
  the end:
  - Nothing is left open: count the archives the game has open a few times a second from the start,
    `lsof -p PID | grep -c '/dlc/.*\.psarc'`, which is 0 by the time the line is in the log (147 archives:
    `mounted in 6 frames, 0.32 s, their songs in the lists 0.15 s later`, none open; 1.16.0 had 138 open at its
    line, after 0.40 s, and the last closed 2.7 s later).
  - No song comes later: wait for the line, go to Learn a Song, search for `a` and note the matches; then leave
    to the main menu, come back and search again. A search keeps its matches until it is cleared, so the first
    count is of the moment the list was opened. With 2,326 archives: 2,037 both times, the list opened 1.5 s after
    the line (two runs). 1.16.0: 1,227 in a list opened 3 s after its line, and 2,037 on coming back.
  - The time: 2,326 archives in 5.4 to 7.7 s (five runs; the longer ones with the song list opened meanwhile),
    where 1.16.0's line came after 23.9 s with 1,946 archives still open, the last of them for 33 s more.

  A step that took an archive and mounted nothing would lose its songs, so compare the song list of a start with
  the budget with one at `RS_MODS_BUDGET_MS=0`, a step a frame as in the original, its file questions the game's
  own too. The two counts were the same with 147 archives in `dlc/`, in 1.16.0; not compared since, nor with a
  large library.
- **Title logo** (`RS_REARMED`): a copy with `static.psarc.rearmed` shows the red "Re-ARMed 2026" tag across
  REMASTERED on the title, and with `RS_REARMED=0` the game's own logo. `ls -l` of `static.psarc` in the copy
  shows which one the launcher linked.
- **Direct Connect overlay**: with `game/Update/patcharchives.psarc` made by `cache_overlay.py`, INPUT offers
  DIRECT CONNECT as a fourth value, and the log has `[rs-mods] cache overlay: cache7.7z from
  Update/patcharchives.psarc`. Without screen control, change the title's `pressstart` label in the overlay's
  copy of `ui_menu_pillar_startup` and look at a snapshot.
- **Enumerate**: take a custom song out of the test install's copy, point `source` and `dlc_from` in its
  `.rearmed/source.json` at folders of your own, and put the song in one of them once the main menu is up. Down
  to ENUMERATE, Return: the notice "Looking for new songs…"; Return closes it, Up, Return on LEARN A SONG, then
  search for the song and play it, with no restart. With `RS_STEAM_LOG=1` the log has `enumerate: pressed` once,
  `1 new archive(s) in the copy` and `dispatch callback 1005`. Use a song with an AppID the game's list lacks.
- **Song ownership** (songs listed whatever AppID they carry): re-pack an official archive with another
  `appid.appid` (`tools/play-native/cache_overlay.py`'s `Psarc` and `write_psarc`; they find the game's key in a
  game folder or a copy, else set `RS_PSARC_KEY_IMAGE` to the game's program), put it in the `dlc/` of the test
  install's game source and refresh the copy: `steam.env`'s `RS_STEAM_DLC` gains the AppID and a search finds
  the song; with the list without it, the search does not.
- **Rocksmith 1 songs** (`RS_STEAM_OWNED`): one `tools/perf/run.py CONFIG OUT --route-only` run whose config has
  `"song": "FinalCountdown"`, `"search": "countd"` and `"env": {"RS_STEAM_OWNED": "206166"}`: the search finds The
  Final Countdown and the run reaches its note highway (`song: FinalCountdown` in `game.log`); without the AppID
  the run stops at the search, which doesn't list the song. How a copy finds the owned ones is `Rs1Owned` in
  `test_gamefiles.py`, and `AskSteam` there runs the asking against a stand-in for Valve's library. Against the
  real Steam, signed in to the edition's account, with an archive key at hand (`psarc_key.have_key(COPY)`):
  `gamefiles.rs1_owned(STEAM, DEST, ACCOUNT, print)` into a scratch `DEST` whose `dlc` is a link to the copy's
  prints what a refresh would, and `gamefiles.ask_steam(STEAM, {221680, 258341, 205190, 206166})`, `rs1_tickets`
  and `rs1_packages` with the same set answer for apps the account does own. Run that way for an account that owns
  none of the DLC: 0 of 141, and yes for the game, the import pack and the first Rocksmith. The launchers' adding of
  the AppIDs set by hand, and their `[steam]` line, are in `test_settings.py`.
- **Files a mod serves**: `DIR/files_mod.dylib` of `tools/ws7/recomp/test/hooks` in the mods folder serves every
  `.psarc` the game opens through the file provider (`rc_file.h`) and logs `files_mod: serving NAME` for each.
  One `tools/perf/run.py CONFIG OUT --route-only` run with it (the config's `mods` a folder with it beside
  rearmed-mods) reads the song list, the song and its audio that way: a served file is a descriptor on
  `/dev/null`, so a read past the provider would get nothing.
- **Mods**: `DIR/probe_mod.dylib` of the same folder in `<home>/mods/`: `[probe]` lines in the log, `[probe] file
  sha256` the file that ran. Its numbers are the ones to compare with Learn & Play's.
- **The rearmed-mods library**: hotkeys must stay quiet in the song search and fire again after Esc: `/`, then
  `i`, `l`, `5`, `f`; `/`, `qq`, Return, `i`; a click, `i`. The same dylib runs the same route in Learn & Play:
  compare the two logs.
- **7-string charts** (rearmed-mods' Seven-String Guitar; `SevenString = on` and `PlainPackages = on` in
  `RSMods.ini`, the chart as a Mac archive in `dlc/`): the log starts with `[rc] edits seven_string: on (N)`,
  `[rc] edits plain_packages: on (N)` and `seven-string: on, N mid points`; with a table `unsupported` it says
  which part is missing and that the guitar keeps six strings. A chart logs its RS7X block (`chords: SNG ...:
  RS7X v1 block`), the guitar rebuilt with 7 strings and the seven-peg headstock, and leaving it the song file
  freed, 6 strings and `back to the stock headstock`. The pause menu's TUNER shows seven pegs and B STANDARD
  7STR. Play 100 s to see the chords on the low B, then a six-string song and a bass arrangement.
- **A mod's hook on the guitar input** (`si_io`): Learn & Play's check
  ([Windows testing](../windows/TESTING.md#unattended-runs)) fits here as it is: a test mod that fills each buffer
  with a quiet sine of 110 Hz, and rearmed-mods' Show Current Note for the note the game hears, 45. Here the point is
  the game's own function, and a mod's hook comes after `audio_chan.c`'s: the buffer is that hook's mono one, small
  ones collected into slots of 128 frames, or the device's own where that hook has nothing to do (no channel, gain
  or level to apply, or `RS_AUDIO_INPUT=0`). Not run here.
- **Decoded song audio** (`ak_src_submit`): a mod on the hook point that writes each stereo block with its file
  ID and position; 30 s of a song, then rearmed-mods' rewind (`z`, `AllowRewind = on`). The blocks should match
  vgmstream's decode of the song's `.wem` to about -90 dB.
- **Sharper picture and screen shape**: the log has `MSAA 4x on the game's screen-sized targets`. Drag an edge
  of the window and start a song: the picture and menus stay undistorted, and rearmed-mods logs the new
  frustum. Not run: a 16:10 or ultrawide screen in full screen.
- **The render API in a game**: `shims/opengl/test/render_mod.c` turns the hues of the notes' two ramps once a
  second. In a folder with `rearmed-mods.dylib` and `RS_MODS_PATH` set to it, snapshots of the highway show the
  notes change color and nothing else. The log has `[render_mod] on mac-x64, API 1` and two `[rs-gl] render: a
  rule found its texture` lines.
- **The game's GNU C++ runtime natively** (`RC_GNU_STDCXX`: `shims/libstdcxx/gnu` linked into the app, as on iOS):
  the same objects linked twice, `tools/ws7/recomp/app/build.sh` with and without the switch, each installed into
  the same test home with the profile copy put back before each run. The log of the one with it has `[rc] libstdc++:
  the app's own GNU runtime (shims/libstdcxx/gnu)` as its third line, and `DYLD_PRINT_LIBRARIES=1 ... --init-only`
  lists no `/usr/lib/libstdc++.6.dylib` (the other app's lists it); `RC_LOG_UNRESOLVED=1 ... --init-only` gives the
  same three names in both. Without rearmed-mods there are no `menu:` lines, so each screen was a snapshot taken every
  3 s: `front` and Return on the title, Return on the profile list (the first profile), Return on LEARN A SONG,
  Return on the list's first song (sorted by LAST PLAYED: the same in both runs from the same profile), Return on
  Play Song, `fwddelete` and Return on the tuner (the profile's input was DIRECT CONNECT on a device that is there,
  so no DISCONNECTED was needed), the song to its end with no keys (`front` every 30 s), the results, which went
  back to the song's page by themselves, then Esc twice to the main menu, Esc and Return on "Are you sure you want
  to quit?", Esc and Return on EXIT GAME?. Run on 2026-12-09, You Sexy Thing (4:08): both runs the same screens, a
  normal quit, `netguard.log` `mode=block` with nothing refused, and the two logs (keyfifo's lines aside) the same
  line for line but for that `[rc]` line. The other projects' mods were not in the test home.
- **Riff Repeater's speed and the focus** (`rr_speed_ratio` and `ui_event` with a mod): each Left on SPEED is 1
  off the 100, and the game calls the point once (Learn & Play calls it on every step). For `ui_event` the game
  must have had the focus: `front`, then another app in front (`open -a Finder`).

### Measured runs

`tools/perf/run.py` runs either edition the same way every time and measures the same part of the same song, so
that two builds, or the two editions, can be compared. The keys go through `tools/ws8/keyfifo`, and each waits
for the screen it belongs to, by the `menu:` and `song:` lines that
[rearmed-mods](https://github.com/glebb/rearmed-mods) logs with `RS_MODS_LOG=1`. A screen it doesn't know stops
the run.

```bash
tools/perf/run.py CONFIG OUT                         # a warm-up and three measured runs of each edition, in turn
tools/perf/run.py CONFIG OUT --editions mac --rounds 1 --no-warmup
tools/perf/run.py CONFIG OUT --route-only            # to the note highway and out, with snapshots
tools/perf/run.py CONFIG OUT --profile-keys bench    # once: the profile's settings (below)
tools/perf/run.py CONFIG OUT --trace 30              # a Time Profiler trace instead of numbers
tools/perf/report.py OUT [--against OTHER_OUT]       # the table, and the change from another set of runs
tools/perf/profile.py OUT/<edition>-trace/game.trace [--under NAME]
```

`CONFIG` is a JSON file of your own test installs (`tools/perf/example.json`): for each edition the executable,
its folder, its `Rocksmith.ini`, its mods and its network guard, and for both the profile folder, the mods'
`RSMods.ini`, a `guitar-input.ini`, switches and the helper processes to count. Test installs only: a run writes
`Rocksmith.ini`, and refuses the installed game's folder.

What is the same in every run, in both editions:

- **The Mac**: on mains power, Low Power Mode off, no heat limit, a load under 3, no other game and no build, the
  built-in screen as the main display. A run refuses otherwise (`--force` runs and says so in its result), and
  waits between runs until the load is down. Leave the Mac alone during a run: the game pauses when another app
  takes the focus (`menu: LearnASong_Pause`), and such a run is left out of the report, as is one during which
  other processes took more than three cores' worth of load.
- **The settings file**: full screen at the screen's size in points, `VisualQuality=2` (High) with post effects,
  shadows, the high-res scope, depth of field and per-pixel lighting on, `MsaaSamples=4`, `LatencyBuffer=1`,
  `EnableMicrophone=0`. Full screen is `Fullscreen=2` in this edition's file and `1` in Learn & Play's.
- **The switches**: a clean environment with `RS_METAL_MSAA=4`, `RS_METAL_ANISO=16`, `RS_METAL_UPSCALE=1`,
  `RS_MODS_LOG=1` and what `CONFIG` adds. `RS_NETGUARD` and `RS_STEAM_KEEP_CREDENTIALS` are refused, and no key
  is sent before the guard's log says `mode=block`.
- **The profile**: a copy of one folder for every run, so each starts from the same progress. Its settings are
  made once, with `--profile-keys`: the keys from the main menu, then out to the title, which saves it;
  `OUT/<edition>-profile/steam` is then the next `"profile"`. `bench` is INPUT to DIRECT CONNECT (Ctrl, Down,
  Right four times) and Venue Mode on (Space for Tools, Down three times to OPTIONS, Return, Down three times to
  ADV DISPLAY SETTINGS, Return, Down three times to VENUE MODE, Return opens it, Return ticks it). Such a
  setting is a tick box that Return turns over, so start from a profile where it is off and look at the run's
  snapshots; a menu keeps its cursor, so visit each once. The other two that count: Tools, DIFFICULTY SETTINGS,
  OVERRIDE TO MAX, and OPTIONS, PLAY SETTINGS, MASTER MODE.
- **The mods**: the same libraries and the same `RSMods.ini` for both; the report lists what differed.
- **The song**: Cherub Rock by the search (`/` here, Shift in Learn & Play, then `cher` and Down until the log
  says `song: CherubRock`), Play Song, Skip Tuner and its "continue". The window is 150 s from 45 s after
  `menu: LearnASong_Game`. Cherub Rock is DLC in this edition: its archive has to be in the test home's `dlc/`.
  With a few thousand archives there the mounting takes 5 to 8 s after the main menu comes up, and a key during
  it can be lost, so a key there is pressed again until the screen changes.

What is measured over the window, into `OUT/<edition>-<n>/result.json` with what the run was (the commit, the
executable's and the mods' hashes, the settings, the display): when frames went on the screen
(`RS_GL_FRAMETIMES`' `P` events, from Metal: intervals, late frames, refreshes without a new one), when the game
handed them over (`F`: rate, median, p95, p99, worst; this moves with the game's work and is not what is seen),
this edition's game frame, a command buffer's time on the GPU (`U`), the CPU of the game, of each thread
(`libproc`, no sampler) and of the helpers, the memory footprint and its growth, and the GPU's utilisation
(`ioreg`, the whole system's).

At a fixed frame rate the GPU's utilisation and start-to-end time are not its work: it slows its clock to fill
the refresh. For what it can do, run with `"RS_FPS": "300"` in `CONFIG`'s `env` (measured in the Mac edition so
far; Learn & Play reads the switch too), one run at a time on a cool Mac. A `--trace` run records a Time Profiler
trace (`xcrun xctrace`) from the settle on, which `profile.py` adds up by thread and function; it gives no
numbers, as the sampler slows the game.

Results are in [PERFORMANCE.md](PERFORMANCE.md). Not looked at yet: that the venue shows with no guitar played,
and a run on an external display.

### Long runs

`tools/perf/soak.py CONFIG OUT mac|lp MINUTES guitar|bass` plays Nonstop Play for that long and samples the game,
for leaks and for what changes over time; `tools/perf/soak_report.py OUT/EDITION` says what the run shows
([PERFORMANCE.md](PERFORMANCE.md#a-long-run)). `CONFIG` is a measured run's, and so are the checks before it and the
rule about the screen: the game pauses when another app takes the focus.

- **The way in**, from the main menu: Down three times and Return (NONSTOP PLAY, the fourth entry; the mods log
  `menu: NonStopPlay_Main`). The page's rows, by Down: START NONSTOP PLAY, SONG LIST EDITOR, PLAY TIME (60 MINUTES),
  SONG LIST (ALL SONGS), TUNING (E STANDARD), PLAY ORDER (SHUFFLE), ARRANGEMENTS (LEAD + RHYTHM); Left and Right
  change a row, and the set list is built again after each change ("Building Set List...", a few seconds: 178
  songs and 303 arrangements become 233 and 479 at ANY TUNING with 147 archives). TUNING's first value, one Left
  from E STANDARD, is ANY TUNING. ARRANGEMENTS on a guitar path: LEAD, RHYTHM, LEAD + RHYTHM, LEAD + ALT LEAD,
  RHYTHM + ALT RHYTHM, LEAD + RHYTHM + ALT; on the bass path BASS and BASS + ALT BASS. The path is Path/Input's
  first row (Ctrl on the main menu, `menu: MissionMenu`): Right to its last value is BASS GUITAR, Esc goes back.
- **Playing**: Return on START shows the set list (`NonStopPlay_Hub`, which goes on by itself) and the first
  song's tuner (`NonStopPlay_PreSongTuner`: `fwddelete`, Return, as a song's), then `NonStopPlay_Game`. Every song
  after it brings the set list and its tuner again. A mission that completes shows MISSION COMPLETE!
  (`MissionInformationDialog`) between two songs and waits for Return. A new profile has the page at its
  defaults each time.
- **What is sampled**: every 5 s the CPU, footprint, RSS, GPU, threads and screen; every minute the open files
  (the song archives by name); at 1 minute, every 10 and at the end `vmmap --summary` and `footprint`, and at 1
  minute and the end `leaks`. Those tools stop the game for a second or two (`leaks` for five): the report tells
  such frames from a screen change's and from ones inside a song. `SOAK_ENV="MallocStackLogging=1"
  SOAK_TOOLS=heap,mh` adds the allocations' stacks: `leaks` then names each leak's, `heap-*.txt` has the blocks
  by class and `mh-*.txt` the live blocks by stack, to compare between the first minute and the end.
- **Run**: thirty minutes of each edition on a copy of a 2,326-archive library (`dlc` of the test home replaced
  for the run), and after their fixes ten minutes of Learn & Play and nine of this edition (with the stacks, on
  the test home's own 147 archives).

### Shaders of a run

`RS_GL_DUMP_SHADERS=DIR` writes the GLSL a run links, `RS_MSL_LOG=1` logs each program translated at run time
because the corpus doesn't have it, and `RS_METAL_CACHE_STATS=1` prints the compile times at exit. With Metal,
pipelines are built the first time they are used, so the first play of a song, venue or mode after an install has
a few 0.3-0.8 s stalls: measure frame times on a second play. For a first play with no shader cache that leaves
the user's alone, see [Learn & Play's notes](../windows/TESTING.md#shaders-of-a-run).

### By hand and with computer use

- **By hand**: menus, a song, Session Mode, lessons, Guitarcade, full screen and back, quitting; on both
  renderers. The keys are in [INSTALL.md](INSTALL.md#playing).
- **The full-screen keys**, without a person: System Events brings the game to the front and types the key,
  and the window's frame says what happened (`osascript -e 'tell application "System Events" to keystroke "f"
  using {control down, command down}'`, then `get {position, size} of window 1` of the process `Rocksmith2014`).
  At the title each of Control-Command-F and Shift-Command-F goes from the screen's size to a 1280x720 window
  and back.
- **An interface's channel and gain**: `RS_AUDIO_LOG=1` with a `guitar-input.ini` (`RS_AUDIO_INPUT_FILE` for a
  test one). INPUT to DIRECT CONNECT, the interface from the list, the calibration, then play: the log has
  `listening to channel N of M` for each entry taken, `input level:` for each level set, and a peak every five
  seconds while the game listens. If only a device's first channel is heard, its I/O isn't started
  ([DESIGN.md](DESIGN.md#built-in-fixes-and-mods)). An aggregate device (Audio MIDI Setup) makes a device of
  many channels from what is connected; the choice must come back after the game's own Exit and a new start.
- **Two players**: load the second profile on its own, take a channel for it on Path/Input (`HX Stomp channel
  6`, say), and leave by the menus so it is saved; the first profile the same way on another channel.
  MULTIPLAYER, Return on any notice, Return on the second profile, Return on CONTINUE, a mode and song, Play
  Song: a split-screen song with each player on their channel. SWAP CABLE ASSIGNMENT is lit with both on Direct
  Connect, and swaps the channels. A second player with no input stops the song at "It sounds like Player 2's
  cable is unplugged". By keys: from LEARN A SONG on the main menu Down six times and Return is MULTIPLAYER, Return
  (with `RS_MODS_PLAYERS=2`) takes the second profile on SELECT A PROFILE, and the options come up with the focus on
  CONTINUE (Up goes through SWAP CABLE ASSIGNMENT and Player 2's rows). For a screenshot by window number the game's
  window is at layer 25, not 0. With Players at its default, 4, and `RS_MODS_LOG=1` the log has
  `[rc] edits four_players: on (N)` (N the group's edits, 73 now) and
  `[rs-mods] players: 4 profiles` at the start, and with `RS_MODS_PLAYER3_PROFILE=NAME` (a profile's name)
  `[rs-mods] player 3 profile: "NAME" (read)` half a second into the run. The overlay has to be made for
  that setting: the launcher does it at the first start after the setting changed, and without the launcher
  `python3 tools/play-native/cache_overlay.py make GAME`. MULTIPLAYER then comes to the options without
  SELECT A PROFILE (with a saved profile free for Player 2 and at most 16 saved; else that screen comes first). From the top, INPUT of Player 1, Down six times is Player 2's PROFILE, seven its INPUT, eight its PATH,
  each row in the order it is drawn; Right on PROFILE takes the next name, and after a rest of a second or two the log has
  `[rs-mods] player 2 profile: NAME, signing in` and then `[rs-mods] player 2 profile: NAME`, until which CONTINUE does
  nothing. Return on CONTINUE of the Multiplayer options (a change of an input is in the log as `[rs-mods] player 2 input: Direct Connect, NAME`, or `Microphone, NAME` for the places after those, and is saved with the profile: a
  run that changes a test profile's input has to put it back) shows PLAYER 3 and PLAYER 4 (the focus on CONTINUE again; Up twice is PLAYER 4's
  OVERRIDE TO MAX, six times its PATH, seven its INPUT, eight its PROFILE and nine Player 3's OVERRIDE TO MAX;
  Left and Right change a row, Right on INPUT takes the next input no other player has (a player's seven rows are seven presses apart), with
  `[rs-mods] player 4 on "NAME" (slot N, input 8)` in the log (`RS_AUDIO_FAKE_INPUT=tone:40,tone:45,tone:50,tone:55`
  gives four channels to choose from), and Right on PROFILE
  takes the next saved profile, with `[rs-mods] player 4 profile: "NAME" (read)` and
  `[rs-mods] players: 4 playing` in the log; Left to "-" takes the player out, and Player 4 with Player 3), and their input is
  free for the others: with four on the test input's channels 1 to 4, Left on Player 4's PROFILE (once, as the names the others
  have are passed over) until the log has `player 4 profile: none` and `players: 3 playing`; Right on Player 3's INPUT gives
  `player 3 on "… channel 4" (slot 3, input 6)`; Right on Player 4's PROFILE brings them back with
  `player 4 has no input: "… channel 4" is another player's (input 6)`, and Left on their INPUT takes channel 3. With a
  chord on channels 1 and 4 alone, the song's notes are then hit by players 1 and 3 (run 2026-12-21). What is chosen
  there is back in the next run: who plays on which input from `players.txt` in the home, the rows from the profile,
  which is written at CONTINUE (`[rs-mods] player 4 profile: "NAME" written (the game saved its players)`, with
  `[rs-mods] players: ID_PRFLDB kept as ID_PRFLDB.before-players before it is written` before the first of a run, the
  saves' copies `ID_PRFLDB` and `ID_PRFLDB.before-players` under the home's `steam/<account>/221680/remote`); a run that
  changes a test profile's rows has to put the file back from the `.before-players` copy; delete the file for a run with nothing chosen, and
  `RS_MODS_PLAYER3_PROFILE` and the like win over it. Then Return on its CONTINUE goes on to the Multiplayer menu. A scripted run's screenshots, taken every
  two seconds with a capture in between, fall behind by about a second in ten. Keys sent before the title takes them
  run ahead: Return and six Downs meant for the main menu then land on the profile list's New profile, which answers
  "Unable to create profile" (Return, and the title is back); look at the screen after the title's Return. CONTINUE saves both players' profiles, Player 2's last, and the
  profile lists show the last saved first: after a Multiplayer run the first profile of the list is Player 2's,
  which a run that takes the first one then plays with. To put a profile first again enter it and go through
  Path/Input (Control on the main menu, then Escape), which saves it; entering it alone does not. With `RS_MODS_LOG=1` the log has `[rs-mods] player 2 on "NAME"` when the fix gives Player
  2's saved input its slot. Not played since that fix became one source with Learn & Play
  ([PLAN.md](PLAN.md#open-issues)).
- **The players' INPUT, end to end** (not released): `RS_AUDIO_FAKE_INPUT` with four entries, players 1 to 4 on channels 1
  to 4. On each player's INPUT, Left until the log has nothing new, then Right the same way: the log names every choice in
  order (`player 2 input: …`, `player 3 on "…"`), each input as Direct Connect and then each again as a microphone, and
  none that another player has. With Player 1 on Direct Connect and the others on a microphone, CONTINUE on both pages
  writes `InputMode` and `MicrophoneDefaultInput` to the profiles of players 2 to 4. Then Player 4's PROFILE to "-", Escape,
  and Player 2's PROFILE to the one Player 4 had: Player 2's INPUT is that profile's microphone at once. Run 2026-12-22,
  with the Mac's own microphone for Player 4 (its sound on the meter) and a song with the four in between. Not run: Real
  Tone Cables all taken, a saved input that is another player's or isn't there (the hook tests have them), and notes
  played to a microphone.
- **Three and four players in a song** (not released): the overlay made with the switch (it writes
  `Update/game_split.psarc` too; without that file the log has `songs are for two`), the Multiplayer options as
  above with a profile and an input for each, then Play a Song: the song's page has OTHER ARRANGEMENTS for each player, with the one each will get in its words (for players 3 and 4 its
  list opens on that one; a choice is in the log as `[rs-mods] player 3 arrangement chosen: N of the song's`), the tuner comes
  twice (Skip Tuner, forward delete, in each; at its right each turn has its own pair's tunings, which a song whose
  arrangements differ shows, as Now's Lead and Rhythm in Drop D and Bass in D standard (players 3 and 4 on Rhythm and Bass), and with three the
  second turn has one), and the song starts with a highway for each. With Player 2's INPUT on Disconnected (Right on
  the row until the log has `player 2 input: mode 2 (Disconnected)`) and a third player with no input, the song's page
  has no Disconnected Mode text, the tuner comes once with Player 1's half alone (`[rs-mods] player 2: Disconnected,
  no tuner`; Skip Tuner and Return as ever), and in the song Esc brings the pause menu (`LearnASong_Pause`): a run
  for that presses Esc in the song, as no key was taken there before the tuner's stage was let onto the screen. The log has `[rs-mods] players: a song
  for 4, 2 of 2 parts made` (for 3, 1 of 1), `[rs-mods] player 3 tone: on` at the start and at each change of tone
  that is in their arrangement, and when the song is left or over `[rs-mods] player N notes: X hit, Y missed` for
  every player. For the notes, a file an input in `RS_AUDIO_FAKE_INPUT` with a chord the song has all through (an E5 for
  a lead or rhythm path tuned to E) and silence for one of the others: only the players with the chord have
  hits. For the tones, files that take turns, each with a note of its own, and the pause menu, where the song
  is silent: at the output is the one note whose turn it is. For the look, several fresh starts, as it goes by
  what has loaded first: the dots on each fretboard have their colors, and the arrows at a wrong fret are yellow
  (gray is the engine's stand-in for a missing shader). The pause menu, its way out and a quit work as with two.
  Look in the log for `[rsp] renderer: metal` before judging a picture or a cost: two runs that ended badly leave the
  next ones on OpenGL. The optimized view of highways side by side logs `[rs-mods] player N view: optimized, about fret …` once a song, and
  with `RS_MODS_PLAYERS_VIEW=normal` the start logs that they have the game's own view. For a song that goes along
  the whole neck, type `bodom` in the song list's search (Are You Dead Yet?): its lead goes from the first frets to
  the 23rd and back within its first two minutes. Pictures of it every few seconds with four show, in the optimized
  view, each quarter filled from under the phrases' bar (the lower two from under the lyrics) to the frets' numbers,
  by the nut a chord's name whole at its left, up the neck the frets to the 24th, and no highway slanting across its
  quarter; the log has `8.3 frets by the nut across` for players 3 and 4, 9.5 for 1 and 2. To make Player 3 or 4
  left-handed without the options page, put `LeftHandGuitar=1` under the profile's `[NAME]` in `players.txt` before
  the start: the log then has `player 4 options, as last time: LeftHandGuitar 1`, and the line goes from the file
  once the profile is written.
  For the camera check on Metal, leave Players at its default and use the four-player overlay in the test copy.
  From CONTINUE, Up eight times to Player 2's PROFILE, Right, wait for sign-in, Down eight times, Return.
  Use Bass, Lead, Rhythm and Bass in that order, all at maximum difficulty. With the last two Disconnected,
  Return on their CONTINUE, Return on PLAY A SONG, `/`, type `bodom`, Down, Return, wait for the arrangements,
  Return, then forward delete and Return at the one tuner. Check the log for `a song for 4` and four optimized
  views. Compare pictures a second apart in the opening minute, especially Player 3's jumps between the first
  few frets and 21–24. The strings should stay level, the view open for both positions, and the fret numbers keep
  their proportions as the view closes again. The hook tests play jumps both ways at 30, 60 and 120 fps.
  A second check with the same four paths uses Ghost's Marks of the Evil One (`marks` in the search). Check the
  first-fret E♭5 chord label on Lead and Rhythm and the quick trip to fret 12 and back in the first minute.
  To switch songs, Esc and Down to EXIT (four times from RESUME with Bass first, five with Lead first),
  Return, then Esc on the song's page. In these runs the search was clear, so `/` and the next search term
  were enough. With the first two paths swapped, check the third player's E♭5 and B♭5 names at fret 3
  on the repeated slide in the opening minute of Are You Dead Yet?
  Played to its end, the song comes to the results of players 1 and 2 (`LearnASong_SongReview`), which go on by
  themselves after some 20 seconds or at Return, then to those of 3 and 4 (`LearnASong_SongReview34`), with
  `[rs-mods] player 3 results: mastery …` in the log. `players.txt` then has a line for the arrangement under each of
  their profiles (`<32 letters and digits>=` and six numbers: the best, the best before, the last, the last before, one
  the game never set in these runs, the times played), and the next run's log has `[rs-mods] player 3 mastery, as last
  time: best …` as the song begins and that best as `before` in the results' line. A scripted run that deletes
  `players.txt` first starts from the profiles'.
  Learn a Song's pause menu has RESUME, RESTART, TUNER, MIXER, CHORDS and EXIT (its tuner is `LearnASong_PauseTunerMP`;
  with three or four both pairs' headstocks are whole there, and with three the second turn's lower half is empty; the
  case `ptune` of the rig shows both pairs, `all3` the three).
  Calibrate for players 3 and 4: in the tuner's second turn (before a song, or the pause menu's: TUNER, Return), Return
  is Calibrate and opens `CalibrationMeter_MP` with their names; the log has `[rs-mods] players: the calibration is for
  players 3 and 4` (with three, `player 3`, and the lower meter has no name). Esc leaves it, at times only after a few
  seconds; the tuner comes back for players 1 and 2 and goes on at once to players 3 and 4 (`players: back from the
  calibration of players 3 and 4, to their turn`), where Skip Tuner and Return go on as before. On the test input the
  meters move with its tones; the calibration itself waits for strings that are muted and then played, which its
  `calibrate` signal does (`RS_AUDIO_FAKE_INPUT=…,…,calibrate,calibrate`): channels 3 and 4's levels are set together
  (`[rs-audio] input level: …`), "MUTE THE STRINGS", and the page closes by itself in under 30 s (`players: the
  calibration of players 3 and 4 has ended`), back to their turn; then the song (run with four, 2026-12-20).
  At its bottom left is a small tuner for each player, Player 1's at the top, and the log has `[rs-mods] player 3: a
  small tuner in the pause menu` each time the menu is made (and Player 4's). To see that each listens to its own input,
  `RS_AUDIO_FAKE_INPUT=tone:40,tone:45,tone:50,tone:55`: they read E, A, D and G.
  Over the highways the pause menu names each player at the top right of their own part of the screen, with the icon of
  their path and input, and the log has `[rs-mods] players: the pause menu names the 4 players by their highways` (or
  3); its TUNER (Up eight times, Down twice, Return) has the pair's two names where the game puts them, and Esc back
  to the menu names all of them again (the case `pnames4`, with `PL=3` `pnames3`, snapshots `pmenu`, `ptuner` and
  `pmenu2`).
  Nonstop Play is the Multiplayer menu's second entry: START is at the top of `NonStopPlay_Main`, `NonStopPlay_Hub`
  counts 7 seconds down, `NonStopPlay_PreSongTunerMP` takes Skip Tuner and Return on its warning, then
  `NonStopPlay_Game`; Escape there has SKIP, RESUME, RESTART, TUNER, MIXER, CHORDS and EXIT, which returns to `MP_Main`.
  Escape from `MP_Main` is the second options page again (`MP_Options34`). For a path changed between two sessions:
  PLAY ORDER, five Down from START, one Right from SHUFFLE is TITLE, an order that starts with the same song each time and
  is kept for the next session; the log has `players: Nonstop Play's song, N arrangements; player 3's …, player 4's …`
  as each song is chosen, and with Player 3 from Lead to Bass between the two, the second session's first song has
  another arrangement for them and the same one for Player 4 (run 2026-12-21).
  After a song, also a skipped one, `NonStopPlay_Hub` has the played song at the left with the players' numbers in
  turn, some two seconds each with four: a picture a second shows them all, and the log has
  `[rs-mods] player N between songs: mastery …` for each.
- **Fallback**: two forced kills (`kill -9`) of Metal starts in a row; the next start must use OpenGL and write
  `opengl` into `renderer` and `renderer-fallback.txt`; a clean quit removes `metal-session`. To take a test
  install back, write `metal` into its `renderer` and delete `renderer-fallback.txt`.
- **Full screen on a second display**: the title is enough. Move the window with System Events (`set position of
  window 1` of the process with the game's pid), bring the game in front (`set frontmost`), then `keystroke "f"
  using {command down, shift down}`: computer use's background drag and keys don't reach the game. Read the
  window's frame from `CGWindowListCopyWindowInfo` and the render size from a snapshot. Full screen is the
  display's frame at window level 25 and a snapshot of the display's size; with another app in front the window
  hides and keeps that frame; Shift-Command-F again gives a 1280x720 window on the same display.
- **The output device**: change the default output in Sound settings during a song: the sound moves, and the log
  has `audio: the default output is now ...`. Unplugging the output device moves the output to another;
  replugging reopens the input only.

### iPhone and iPad

Experimental, not released. `ios/check.sh` (`ios.compile`) builds both editions' apps for both SDKs and checks the
native code for network imports without game files; everything below needs a device or the simulator and the game's
files. Learn & Play's counterpart: [its notes](../windows/TESTING.md#iphone-and-ipad).

- **In the simulator** ([ios/README.md](../../ios/README.md#the-mac-game)): the environment goes in as
  `SIMCTL_CHILD_` variables (`SIMCTL_CHILD_RS_AUDIO_FAKE_INPUT=calibrate SIMCTL_CHILD_RS_AUDIO_LOG=1 xcrun simctl
  launch --console-pty --terminate-running-process booted <bundle id>`, the log on the console). Only the Mac's
  hardware keys reach the game: taps on the key bar don't land (the simulator stays upright while the app draws
  across it), and a space typed as text arrives as a paste the game doesn't take. Return on the title, the profile,
  LEARN A SONG, a song and Play Song comes to the song's tuner; Return there is Calibrate. With `tone:40` the tuner
  takes the E and goes on to the A string; with `calibrate` the level is set down a few steps (`input level:
  0x3fff00 to 0.3272, gain -1.8 dB`) and it comes back to the tuner. In the simulator the input queue drops a stale
  slot at nearly every read (`input queue: dropped 1 stale slot(s) of 4 (limit 3)`), which a Mac run never logs; the
  tuner and the calibration work with it. An iPad Air logs it once or twice in a song: the simulator's.
- **On a device**: `ios/deploy_mac.sh device install files` (the game's own songs; `RS_IOS_DLC=1` adds `dlc/`), then
  `ios/deploy_mac.sh device launch`, whose console is the log (`logs/last-run.log` is written only without one); it
  stops following the app when the app goes to the background. A switch for the next start (`RS_LATENCY_BUFFER=N`,
  `RS_AUDIO_LOG=1`) goes in `options.env` of `RS_NATIVE_HOME` and to the device by `files` again (seconds once the
  game files are there). `netguard.log`: `xcrun devicectl device copy from --device NAME --domain-type
  appDataContainer --domain-identifier <bundle id> --source Documents/logs/netguard.log --destination .`. With more
  than one device paired, name it (`RS_IOS_DEVICE=<identifier>` from `xcrun devicectl list devices`): the first one
  listed is the default, and a locked one refuses the install ("the device has not been unlocked recently"). Siri
  mid-song (the side button held) and the home gesture are the interruptions to try.
- **By touch** (an iPad Air, a person at the device, the console's `rs: menu:` line for each screen): tap the
  title or ENTER (TitleScreen); the profile (ProfileSelect), then ENTER on the notice (SelectionListDialog); LEARN A
  SONG (MainMenu); a song (LearnASong_Songs: the key bar's `/` opens the search and KEYBOARD types into it, two fingers
  up or down scroll); Play Song (LearnASong_SongOptions); DELETE on the key bar to skip the tuner
  (LearnASong_PreSongTuner), then ENTER on "Yes, continue without tuning" (SelectionListDialog). The song
  (LearnASong_Game) logs `(the key bar hides)` and the bar is gone; a two-finger tap is the pause menu
  (LearnASong_Pause, the bar back), EXIT on it the song's page, and ESC or a two-finger tap goes back to the song list
  and the main menu. CTRL on the key bar is Path/Input. The picture is 16:9 with bars above and below; the title's logo
  is the Mac's shape.
- **Songs** (the iPad Air, the deploy without `dlc/`): the game starts with its own songs, and the log's `[rs-mods]
  DLC: N archives mounted` (with `RS_MODS_LOG=1`) counts what `game/dlc` gave it. A switch for one launch, without
  `options.env`: `DEVICECTL_CHILD_RS_MODS_LOG=1 xcrun devicectl device process launch --device ID --terminate-existing
  --console <bundle id>`. The Finder's view of the device (its Files tab) takes a file only at the app's top level:
  drop the song there, then in the Files app on the device, long-press it > Move > game > dlc. Start the game again
  or press ENUMERATE in the main menu: the song is in LEARN A SONG's list and plays. The song folder: AirDrop a song
  to the device and save it to Files (not "open with" the app) in a folder of its own, then the key bar's MORE >
  Choose Song Folder…, that folder (`rs: song folder NAME: 1 songs, 1 copied`), ENUMERATE: listed from
  `dlc/ios-import` and played. `xcrun devicectl device info files … --subdirectory Documents/game/dlc` lists the
  device's songs before and after a `files` deploy: the same. Before the case lookup of the runtime (iOS only,
  `rc_file.c`) the game found neither `dlc/` nor the menu overlay: the Mac game lowercases its paths.
- **The cable while the game runs** (the iPad Air, the Real Tone Cable, `RS_AUDIO_LOG=1`): start without it (the log's
  `the guitar input is "iPad Microphone"`), plug it in at the main menu: `input "Rocksmith USB Guitar Adapter" asked
  for`, then `Found Rocksmith Cable` 2 to 3 seconds after the plug, and the guitar is heard. Pulled in a song the game
  pauses with its own message; plugged in again, the song goes on with its notes detected. Then the same with the app
  in the background: plugged in there, and pulled and plugged in again there (iOS says nothing of the second; the log
  has `nothing from the guitar input since the background: started again`). That the cable doesn't keep the microphone's
  level: with a calibration run before (`input-level-calibrated`), `RS_AUDIO_INPUT_GAIN_DB=1` at the launch (with nothing
  set the cable has no level of ours), start without the cable, load a profile (`input level: ... gain 12.1 dB`), plug the
  cable in and strum: its `peak` lines were 11 to 12 dB below those of a build that kept the level.
- **Not yet tried**: a USB interface plugged in while the game runs, an iPhone, an iPad mini, an iPad's trackpad or
  mouse, a FaceTime call mid-song (Siri stood in), Session Mode's and the Guitarcade's playing screens (their menu names
  are not logged yet), a game controller.

### The capture VM

Not applicable: the Mac edition's game is not packed. See
[Learn & Play's notes](../windows/TESTING.md#the-capture-vm).

## Diagnostics

Logs are in `<home>/logs/`: `last-run.log`, `previous-run.log`, `netguard.log`, `seed.log`. Set switches for
the launcher with `launchctl setenv` ([INSTALL.md](INSTALL.md#settings-and-switches)); the four logs
(`RS_MODS_LOG`, `RS_AUDIO_LOG`, `RS_STEAM_LOG`, `RS_FILE_LOG`) are also in the installer's Settings and
switches…, under Advanced. All off unless set.

| Switch | What |
|---|---|
| `RS_MODS_LOG=1` | what the built-in fixes apply and the DLC mounting's end (archives, frames, time), in lines that start `[rs-mods] ` |
| `RS_AUDIO_LOG=1` | device buffers, the real-time thread, dropped input, each level set, each input's channel and its peak and clips every few seconds |
| `RS_STEAM_LOG=1` | the offline Steam layer's calls (`[steam-shim]`) |
| `RS_FILE_LOG=1` | each open a mod's file provider served, and each folder listing it added names to (`[rc] file:`) |
| `RC_HOOK_TRACE=NAME,NAME` | the raw calls of those hook points, the first 8 of each, refused ones too |
| `RS_NETGUARD_BT=1` | the backtrace of each call the network guard refuses, in `netguard.log` |
| `RS_GL_LOG`, `RS_GL_CHECK`, `RS_GL_STATS`, `RS_GL_VERBOSE=1` | GL calls, errors after each call, counts, the load and every first error |
| `RS_METAL_PKEY_CHECK=1` | every draw that keeps its pipeline key builds it too: `pipeline key check: the kept key is stale` when they differ (and the built one is used), a count every 100,000 draws |
| `RS_GL_TRACE_DIR=DIR`, `RS_GL_TRACE_START=S`, `RS_GL_TRACE_KEY=1\|PATH`, `RS_GL_TRACE_FRAMES=N` | a trace of N frames (default 30), from the second frame, S seconds after the first, or when `DIR/go` or PATH appears |
| `RS_MSL_LOG=1`, `RS_MTL_DUMP_MSL`, `RS_METAL_CACHE_STATS=1` | shaders translated at run time, the MSL of slow compiles, the compile times at exit |
| `RS_GL_DUMP_SHADERS=DIR` | the GLSL the game compiles |
| `RS_CG_LOG=1`, `RS_BINK_DEBUG=1` | the Cg shim's and the Bink shim's own logs |
| `RS_GL_TEX_LOG=FILE`, `RS_GL_TEX_DUMP=DIR`, `RS_GL_TEX_MARK=HASH,HASH` | Metal: each new texture content with its hash, RSMods' checksum, size and format, and in `FILE.draws` each kind of draw (program, mode, count, vertex stride, the textures of units 0-3); each content saved to DIR; textures of those hashes drawn as solid magenta, to see what uses them |
| `RS_GL_SNAPSHOT_DIR=DIR`, `RS_GL_SNAPSHOT_SECS=N` | a PNG of the frame every N seconds |
| `RS_GL_FRAMETIMES=FILE` | frame times, an event a line, among them a frame handed over (`F`), the game's frame (`G`), and on Metal a frame on the screen (`P`) and a command buffer on the GPU (`U`) |
| `RS_METAL_PASS_TIMES=FILE` | Metal: the GPU's time in each render pass of a frame, by its place in the frame, from every eighth frame; with the present, and "between" for the upscaler or the downscale. The file is rewritten about every 8 s. Read the shares: at a fixed frame rate the GPU's clock follows the load |
| `RS_METAL_MSAA=1\|2\|4\|8`, `RS_METAL_ANISO=1-16` | MSAA on the game's screen-sized targets with depth (1 off), the least anisotropy of mipmapped textures (1: the game's) |
| `RS_METAL_UPSCALE=0`, `RS_METAL_COLORS=vivid` | no MetalFX upscaling on a Retina screen (the log has `upscaling WxH to WxH with MetalFX` when it runs); the layer left untagged (not sRGB) |
| `RS_METAL_SCALE=N` | the game at N% of its size (50-200), scaled up or down: the log has `Metal drawable WxH (points at N%)` and `render scale` with the engine's size, and above the screen's pixels `downscaling WxH to WxH at present` |
| `RS_MODS_…=0`, `RS_MODS_BUDGET_MS=N` | one of the built-in fixes off, and the DLC mounting's time per frame (0: one archive a frame): [INSTALL.md](INSTALL.md#settings-and-switches) |
| `--renderer-check` | the renderer a start would use, without starting the game |
| `RS_RENDERER_TEST_NO_METAL=1` | act as if Metal could not start |
| `RS_METAL_SAFE_LOAD=0\|1`, `RS_METAL_CORPUS_WARM=0\|1`, `RS_METAL_CORPUS_LIMIT=N` | force safe load, the corpus warm, or warm only part of the corpus |
| `RS_METAL_CACHE=0`, `RS_MTL_COMPILE_THREADS=N` | no disk cache, the compile pool's size |
| `RS_FPS=N`, `RS_NO_VSYNC=1\|0`, `RS_NO_VSYNC_AFTER=S`, `RS_RENDER_THREAD=0` | a fixed frame rate; swap interval 0 or not, from S seconds on (default 30); the original's frame in the display link's callback |
| `RS_LUA_TRACE=1` | Lua chunk loads, failed calls and errors |
| `RC_LOG_UNRESOLVED=1`, `RC_TRACE_INITS=1` | every unresolved bind, each initializer before it runs |

## Offline checks

The game must never call home.

- `game.offline.no_network` (CTest): the online stub and the crypto import no network function.
- `tools/ws8/netguard/build.sh --test`: the guard refuses non-local connections (a cut address too), host-name
  lookups (`gethostbyname`, `getaddrinfo`, `getipnodebyname`), reverse lookups of an address that is not this
  machine's, and URL opens (any scheme, the `open` command); loopback, `localhost` and a plain command pass.
- In a game run, `logs/netguard.log` starts with `mode=block` and lists every refused attempt; a run from the
  title to a song should add nothing unexpected. The launcher refuses to start without `libnetguard.dylib`, and
  the game's app started directly starts again with the install's guard inserted (not run in the game yet: check
  `netguard.log` after opening `game/Rocksmith2014.app` from the Finder).
- The Steam layer runs in stub mode (`RS_STEAM_MODE=stub` in the launcher): it never loads Valve's library.
  `crd` is never copied into `steam/` and is deleted from a copy before each launch.

## Release checks

A release runs the suites and the game runs its changes call for, not all of them: `tools/release/scope.py` maps
the files changed since the last release to editions, suites and runs, and `tools/release/check.py` runs those
suites, several at a time, with a line each ([Making a release](../release/README.md)). The suites are the ones
in [Tests in the repository](#tests-in-the-repository), Learn & Play's and Linux's; a new suite gets a line in
`scope.py`'s table and a rule for the paths it covers. A change to a Mac source the Linux program compiles as it is
calls for Linux's build and run too, which `check.py` lists as owed ([Linux testing](../linux/TESTING.md#release-checks)). The tools' own test is `release.tools`
(`tools/release/test_release.py`).

The Mac edition's run for a release is `tools/release/smoke.sh --mac`, which takes its route from
`RS_SMOKE_MAC_CMD`: a command that plays to the note highway and exits 0 (it gets `RS_SMOKE_OUT`, the folder for
its log and snapshots), such as `tools/perf/run.py CONFIG "$RS_SMOKE_OUT" --editions mac --route-only`
([Measured runs](#measured-runs)), which fails when the game has ended or left the highway twelve seconds after
it got there. Without one, play it by hand to the highway and say so in the release commit.
