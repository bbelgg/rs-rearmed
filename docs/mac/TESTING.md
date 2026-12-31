# Testing the Mac port

This page covers what the repository can test, how to run it, and how to run the game unattended and by hand.
Learn & Play's tests: [Windows testing](../windows/TESTING.md).

## Tests in the repository

Most tests are CTest tests of the root CMake build. That is step 4 of the [manual build](INSTALL.md#build-by-hand),
with the venv's `cmake`, `ninja` and `ctest` first on `PATH`, as in its step 2:

```bash
cmake -S . -B build -G Ninja && cmake --build build
ctest --test-dir build --output-on-failure            # or -R <name> for some of them
```

A test that needs a game file skips, or is left out, when the file isn't there. The files are:

- the decrypted image (`cmake -DRS_GAME_PLAIN=<the image>`, with no default). Its differential tests need Rosetta;
- the installed game (`RS_GAME_APP`, `RS_GAME_DIR`);
- extracted videos and shader dumps under `analysis/`.

Nothing derived from the game is in the repository.

The tests by area. "Shared" means Learn & Play uses the same test.

- **Decryption**: `steamless.decrypt` (`tools/steamless/test_decrypt.py`).
  - The key found in a made-up Mach-O, and what is refused.
  - With `RS_DEPOT_GAME` set to a clean Mac depot folder: the real output against the SHA-256 pinned in
    `tools/targets/mac-x64/target.toml`.
- **Game files**: `play-native.gamefiles` (`tools/play-native/test_gamefiles.py`). Shared. It tests the installs' own
  copy of the game files (`gamefiles.py`), on made-up game folders:
  - what each edition copies; clones and real copies; the space check; resuming; refreshes; the earlier mirror's
    links; the completeness check;
  - the Mac game's folder: chosen, installed in Steam, or Steam's download;
  - the download of the Mac depot, with a Steam the test plays; the copy and the refresh of a downloaded game;
  - the first Rocksmith's DLC found as owned, from each place a copy looks, and with a stand-in for Valve's library
    (this needs a C compiler); and what the copy says about them.
- **Menu overlay**: `play-native.cache_overlay` (`tools/play-native/test_cache_overlay.py`). Shared.
  - The menu edits: DIRECT CONNECT, the INPUT slider's fourth value, ENUMERATE, the notice, and the lists' scroll bars
    in cache.psarc and static.psarc. The bar of a list that had none is run in a small ActionScript interpreter.
  - The psarc and 7z readers and writers, on made-up archives.
  - The overlay made, and left out for a cache that has the entries.
  - With the game's `cache.psarc` (`RS_TEST_CACHE`, or the installs' copies), the real files too. Without one, this
    part skips.
- **Players 3 and 4 in the sound banks**: `play-native.bank_players` (`tools/play-native/test_bank_players.py`). Shared
  (new in 1.24.0). It uses made-up banks with two players' buses, effects, parameters, input sounds and events.
  - What is one player's own. The copies' numbers (the name's hash where the game names it). Every reference inside a
    copy is changed and nothing else, and parents come before children.
  - A second run changes nothing. The tone manager's two new entries.
  - With `RS_TEST_BANKS=<folder with init.bnk and core.bnk>`, the real banks too. They are from the Mac game's
    `audio.psarc` (`audio/mac`), or Learn & Play's (`audio/windows`).
  - The overlay runs `bank_players.py` only when made with `RS_MODS_PLAYERS`. `play-native.cache_overlay` has that part:
    the players' files under `players/`, none without the switch, Learn & Play's from its banks in `audio/windows`, and
    the files left out alone when they can't be made.
- **Built-in mod settings**: `play-native.settings` (`tools/play-native/test_settings.py`). Shared. It tests
  `settings.env`, `options.env` and the copy's `steam.env`.
  - The launchers' readers (macOS's `/bin/bash`) and Learn & Play's (`win-x86/app/lp_settings.c`, compiled by the
    test) read the same made-up files. They must set and log the same.
  - The launcher's `--env` pairs.
  - The same keys in both launchers and in the installer.
- **Measuring tools**: `perf.tools` (`tools/perf/test_perf.py`). Shared. On made-up data: the frame-time statistics,
  the settings file's pins, and the report of [measured runs](#measured-runs).
- **Installer update**: `installer.update` (`tools/installer/test_update.sh`). Shared. The installer is built with a
  key made for the test. It is updated without its window, from made-up releases (`RS_UPDATE_URL`, `file://`).
  - A signed newer release replaces the app, and the new one verifies.
  - These are refused, and the app stays as it was:
    - a zip changed after signing;
    - another key's signature, or an empty one;
    - a release without a signature;
    - a signed installer of another version than the release names;
    - an app in a folder that can't be written to.
  - The same version or an older one is no update.
  - It needs `swiftc`. It needs no game and no network.
- **Third-party mods in the installer**: `installer.mods` (`tools/installer/test_mods.sh`). Shared. The installer is
  built with a `mods.json` of made-up mods, whose pages are `file://` folders. It is run without its window
  (`--mods-status`, `--mods-updates`, `--mods-broken`, `--mods-install ID`, `--mods-remove ID`), in homes made for each
  case.
  - Installed: into both games; an update, over the app in `/Applications` too; into the one game that lacks it.
  - Left alone: the latest version, a newer library or app, and an old release put in the newest one's place.
  - Refused, with the mod and its app as they were: the game running or too old, a later macOS, another key's
    signature, a changed `mod.json` or download, another mod's `mod.json`, no network, and the mod's app saying no.
  - A mod that a list says is too old: what the page and the start say of it, its update, and one with no version that
    works. Remove, from both games.
  - The `mods.json` that ships has its fields, GitHub pages and keys. `installer.mods_known`
    (`tools/installer/test_mods_known.py`) holds the programs' copy of the list to it.
  - It needs `swiftc`. It needs no game and no network.
- **Release tools**: `release.tools` (`tools/release/test_release.py`). Shared. The rules that say what a change calls
  for (every file of the repository has one), and a release's edits and notes, on a made-up tree
  ([Release checks](#release-checks)).
- **Per-game tables**: `targets.check` (`tools/targets/test_targets.py`); also `python3 tools/targets/check.py`.
  Shared.
  - Every name resolves in every target, or is `unsupported`. There are no stale entries.
  - Native code uses only listed names. Learn & Play's own code uses only names `win-x86` has.
  - The mid points, values, continuations and edit groups the built-in fixes name are in each target's table.
  - `InnerRules`: what rearmed-mods' Seven-String Guitar needs of the edits and mid points. It is one source for both
    games.
    - Every point of its section is placed or `none` in each game. None is `unsupported`, and no point is `none` in
      both.
    - Values are the same by name and kind in both, and so are the continuations, except the four it reads by game.
    - Learn & Play's injected `Entity_SetScale` calls are in groups of their own, with the Mac's `*_setscale` points
      in their place.
    - `seven_e8`: no Seven-String edit stops at seven strings, the peg pool's PSQ1 aside.
    - No `=HEX` replacement reads a register that a call in it may have changed. None branches past its range to an
      instruction of its own, which is the game's code there. These two need capstone, in the build's venv.
- **Hook points and mods**: `recomp.hooks` (`make -C tools/ws7/recomp/test/hooks test OUT=DIR`). Shared.
  - `test_hooks64`, `test_hooks32`: one mod dylib in the 64-bit and the 32-bit runtime, for each convention. What a
    hook reads, changes, sets and calls; adapted calls; refusals; names by run-time lookup; the mods folder, and the
    libraries left out of it as too old (`mods_known_test.inc`); the cost of a point without hooks.
  - `test_files`: the files a mod serves (`rc_file.h`), as descriptors, as a `FILE` and in a folder's listing,
    and that a listing gives a link as what it leads to.
  - `test_assets64`, `test_assets32`: the edits mods make of files in the game's archives (`rc_asset.h`), as this edition
    and as Learn & Play have them, on archives the test makes. Two mods' edits of one file; edits that fail; a movie;
    which archive the file comes from; threads; a file that can't be written; archives cut short, and with each byte
    changed. `test_assets32` takes the AES of the Linux programs.
  - `test_7z`: the reader and writer of those archives (`rc_7z.c`), on data made by liblzma.
  - `test_framerate`: the arithmetic of the frame rate fixes (`overrides/mods/framerate.h`), with the game's
    whole-millisecond frame times from 30 to 360 Hz.
  - `test_note_timing64`, `test_note_timing32`: the notes against the music (`overrides/mods/note_timing.c`), for each
    game's pointers. The setting's values, the slow change while a song runs, the method put in the vtable of a song's
    class, and what it adds to the highway's time and to the lyrics'.
  - `test_guitar_delay64`, `test_guitar_delay32`: the numbers of the guitar's delay
    (`overrides/mods/guitar_delay.c`), for each game's pointers. Which switch asks for which hook point, whose limiter or gate it is, and that nothing else of
    the settings changes.
  - `test_fftsetup`: this edition's FFT setups (`overrides/mods/fftsetup.c`). One of each size is made and handed out
    again, also to eight threads at once. A kept one is known as such. The game's own call runs with the fixes off.
  - `test_quit_tables`: the quit's teardown of the game's JSON tables (`overrides/mods/quit_tables.c`), on tables of
    the game's layout. An empty one is freed as the game frees it: every node, the buckets, the table and its mutex.
    One that a cut-short load left entries in is kept whole, with a working mutex. It also tests no table at all.
  - `test_shared64`, `test_shared32` (`test_mods_shared.c`): the built-in fixes that are one source for both editions
    (`overrides/mods/mods_shared.c`), as one object beside each runtime. The frame rate fixes' hooks aren't in it.
    - the switches, the log lines and the start;
    - each fix's hook, against a game of the test's own, called by that runtime's convention;
    - the batched DLC mounting's shared part:
      - the manifests' counts, hold and log lines;
      - a manifest that never comes;
      - the file questions step by step, with each safeguard;
      - the check at the mounting's end;
      - a mounting that doesn't go by the book: an enumeration during the hold, a flag cleared elsewhere, a step a
        frame;
    - the lock on the menus' sound parameters, with a sound thread of its own: a walk in the middle of a change is left
      out at once, a change waits for a walk's end, the lock is always given back, and none of it with the switch off;
    - the white loading screen's table: a refused request asked again when its file is indexed, by each game's form
      of the request; a movie that is gone; the 5 s fallback; the switch;
    - the arrangement slots' continuation; the scroll of Learn a Song's alternates and the co-op list, against a page
      of the test's own;
    - their window arithmetic at its edges:
      - no alternates, exactly four, and five;
      - the selection first, last or no record;
      - the co-op list at eight and nine records;
      - every list of up to twenty scrolled to its end and back;
    - players 3 and 4, with a stand-in for the game:
      - the options' rows, and who plays;
      - the profiles read and written, and when one is not: another player's, or one read over another's in the run;
      - the warning of two cables, answered by the game with two playing.
  - `test_players_saved`: what players 3 and 4 chose, and a song's statistics by profile and arrangement, written and
    read back. Also files that aren't whole, and a version 1 file.
  - `test_players_mixer`: the rows of their volumes.
  - `test_players_tuner`: the tuner's turn of players 3 and 4, with Calibrate in it and its page made theirs, with four
    playing. Also where the necks of all four are as the turn begins and ends.
  - `test_players_song`: their arrangements in Nonstop Play, picked again for another path, and whose guitar is made.
  - `test_players_camera`: the order of what is see-through in the optimized view.
  - `test_highway`: the highway, its notes, judging, levels, saving, camera and colours for mods, over made-up song games.
  - `test_chart`: charts made there, read, changed and written, and thousands of broken ones; the edits as a song loads.
  - `test_choice64`, `test_choice32`: inputs, profiles, arrangements and variants, with either game's layout.
  - `test_scene64`, `test_scene32`: a mod's own drawing in the scene, from the game's pipeline to the renderer.
  - `test_players_view`: Player 4's guitar gets the camera of their part of the song, and nobody else's does. The glow
    of the strings of players 3 and 4 is made again after a tuner, and at theirs it is in the tuner's half.
  - `test_audio_in`: two players' input queues with the lean queue on (`overrides/src/audio_in.c`). One that stops or
    needs its spare slot leaves the other's alone. With blocks of 64 and an input 50 parts in a million fast, ten
    minutes at 64, 128 and 256 frames a call lose no sound but the trim's.
  - `test_audio_ask`: the render the output asks for (`overrides/src/audio_ask.c`), and what the engine's thread does
    with no output: once for each of the engine's own signals, until a callback asks again.
  - It also builds `probe_mod.dylib`, `files_mod.dylib` and `sound_list_mod.dylib` for the game runs, and the sample
    mods.
- **Edits and mid points**: `recomp.inner64` (`tools/ws7/recomp/test/x64/innercases.py`).
  See [The recompiler](#the-recompiler).
- **What the translation leaves out**: `recomp.drop64` (`tools/ws7/recomp/test/x64/dropcases.py`), the same way.
- **A library beside the image**: `recomp.library` (`tools/ws7/recomp/library/test_library.py`). It is arm64 Linux's
  alone ([the recompiler's tests](../recompiler/README.md#tests)). Here it tests the translation, and what it refuses.
- **Guitar input**: `audio.input` (`shims/coreaudio/test`). Shared. On made-up buffers: `guitar-input.ini` and the
  switches, the default file, a number in any locale, a channel across streams, the gain, the clip, and the peak and
  clip counts.
- **Test input**: `audio.fake`, `audio.fake.off`, `audio.fake.live`, `audio.fake.cables`, `audio.level`,
  `audio.ios.pick` (`shims/coreaudio/test`). Shared.
  - `audio.fake`:
    - `RS_AUDIO_FAKE_INPUT`'s entries, and what it doesn't take;
    - the tone in tune within a cent from B0 to E6 at both rates, and its peak, decay and loop;
    - `calibrate`'s plucks and silence;
    - WAV files: 16-bit, 24-bit, float, extensible, stereo mixed to one channel, at the other rate, a data size never
      filled in, and what is refused;
    - the device first in the system's list, and an entry per channel in the list of inputs;
    - its properties as the games read and set them;
    - its I/O function in real time at 48 and 44.1 kHz (about a second).
  - `--off`: without the switch, nothing of it is there.
  - `--live`: `live` channels fed by a made-up capture running 0.1% fast. Once the ring is primed, every frame is
    right and none is missing. On a virtual Mac, none is missing but just after the capture or the clock was held up,
    and each hold-up is counted. It runs beside a tone. The device leaves the list and comes back as another input.
  - `audio.fake.cables`: two test cables beside the test input.
    - Each is its own device after it, a cable to `rs_audio_is_cable`, its own UID found again, at 48 kHz alone.
    - Each has an entry at the head of the list of inputs.
    - They run at once, each with its own note, and are stopped one at a time.
  - `audio.level`: the levels the Mac game sets its inputs to (`audio_devs.c`). Another input in the same device's
    place keeps none of them.
  - `audio.ios.pick`: when the iOS app asks for a USB input (`ios/compat/rs_usb_pick.h`).
- **The sound engine's render when it is needed**: `audio.ask` (`shims/coreaudio/test`). Shared.
  - A made-up engine thread and output callback, with the edition's own code between them: each call gets a render of its
    own, a slow render is left after three quarters of the period and not asked for twice, and the thread stops when told.
  - The counters' wait and wake (`rs_audio_bell.h`), between two threads. On a Mac it is the Mach semaphore's test.
- **The guitar's sound in smaller blocks**: `audio.slot` (`shims/coreaudio/test`). `audio_chan.c` on made-up buffers of 32
  to 512 frames, with the game taking 128, 64 and 32 at a time: every frame gets there once, in order.
- **Platform shell**: `platform.core.*`, `platform.hdr.*`, `platform.shell.*`, `platform.overlay.*`,
  `platform.present.*`, `platform.warm.metal`, `platform.difftest.x86_64` (`shims/platform/test`).
  - The shell's logic, paths and `Rocksmith.ini`.
  - The renderer decision and fallback (`rsp_renderer_decide`).
  - The render scale's sizes and `RS_METAL_SCALE`.
  - The mathematics of an HDR picture (`rsp_hdr.h`), which Linux uses so far.
  - The overlay API on both backends, Metal presentation, and the shader warm-up.
  - The difftest compares rewritten shell functions with the original image's.
- **Renderer**: `opengl.*` (`shims/opengl/test`).
  - The GL entry-point table and its clients (`opengl.table.clients`).
  - Offscreen contexts on both backends.
  - 44 GL sequences run on GL and Metal, with their pixels compared (`opengl.metal.*`). `own_target`, a draw that
    samples the texture it draws into, checks its pixels on Metal only, as GL leaves them undefined.
  - Every game import with `RS_GL_CHECK=1` (`opengl.metal.coverage`).
  - The Metal disk cache (`opengl.metal.cache`).
- **Shader translator**: `msl.unit`, `msl.verify.builtin`, `msl.verify.corpus`. GLSL to MSL. `msl_verify` runs
  programs on offscreen GL and Metal with the same inputs, and compares pixels, depth and vertex outputs. The corpus
  test needs shader dumps.
- **Cg**: `cg.*` (`shims/cg/tests`). The exports; ARB, GLSL and Metal rendering; the shader corpus (load, parameters,
  GLSL dump, and a render diff against the ARB path); a stress test in the game's call order.
- **Bink**: `bink.exports`, `bink.made_up`, `bink.decode.*`, `bink.realtime` (`shims/bink/test`). The exports against
  the game's imports; the pictures of 14 videos made up on the spot, one of them cut short, against RAD's decoders'
  (not released); decoding and real-time playback of game videos, which need extracted videos.
- **Game libraries**: `game.offline.no_network`, `game.aes`, `game.difftest.x86_64`, `game.native.arm64`
  (`shims/game/test`).
  - The online stub and crypto import nothing that talks to a network.
  - The AES against its published answers, with no game file, and its form on Apple silicon's own instructions, which
    the app doesn't use yet, against the reference code (`game.aes`, not released).
  - The rewritten crypto, efd, hash and Lua functions, against the original x86-64 code. This runs under Rosetta,
    which writes a golden file. Then the arm64 build is checked against that file.
- **libstdc++**: `libstdcxx.*`. The system library provides the GNU ABI the game needs.
  - `libstdcxx.gnu.*` tests `shims/libstdcxx/gnu`, the same names implemented natively, against the system library.
    They are for iOS, and for a Mac app built with `RC_GNU_STDCXX`. These tests aren't in a build configured with
    `-DRS_GNU_STDCXX=OFF`, as the installer's is.
  - `.abi`: `abi_test.cpp` linked with it.
  - `.vtables`: every word of the stream vtables and VTTs.
  - `.stress`: random tree and string edits against models, and a transcript of the stream members' output, input
    and seeks.
  - Each of those is diffed with the system library's.
  - `.imports`: the 93 imports bound as the runtime binds them, 55 to the app's own.
- **Shims**: `shim.<name>.macho`. Each built shim has the expected architectures and install name
  (`tools/check-shim.sh`).
- **Linux edition**: `linux.imports` (`linux/test_import_census.py`), `linux.first_run` (`linux/test_first_run.py`),
  `linux.loader` (`linux/test_loader.py`), `linux.downloads` (`linux/test_downloads.py`, FFmpeg's source for both
  editions among them), `linux.install` (`linux/install/test_rs_install.py`), `linux.settings`
  (`linux/install/test_rs_settings.py`), `linux.mods` (`linux/install/test_rs_mods.py`) and
  `loadscreen.logo` (`tools/loadscreen/test_logo.py`), in this CTest run.
  `linux.imports` tests the table of what this game imports from macOS, and what a Linux build does about each. What
  each checks: [Linux testing](../linux/TESTING.md#tests-in-the-repository).
  - The import census checks the table against the decrypted image when there is one, at `RC_IMAGE` or in
    `build/steamless`.
  - On a Mac, the loader's test checks only its tables. Its build and runs need x86-64 Linux.
  - The first run's test runs the game's code untranslated in an x86-64 process. On a Mac, run it with
    `arch -x86_64 /usr/bin/python3 linux/test_first_run.py`. On arm64 it checks only its tables.
  - `linux/check_patch_sites.py` checks `linux/patch-sites.tsv` and `linux/patch-edits.tsv` against the decrypted
    image, where capstone is (the build's venv): [Linux testing](../linux/TESTING.md#the-recompiler).
  - The title logo's test puts the tag on a made-up texture, and checks that only the blocks under it change.

`win-x86.install` and `win-x86.shaders` are in the same CTest run:
[Windows testing](../windows/TESTING.md#tests-in-the-repository).

Outside CTest:

- **Steam layer**:
  - `make -C shims/steam check`: the exports against the game's imports, in both slices.
  - `make -C shims/steam test`: the vtable slots, the ABI tests, and Enumerate's copying
    (`tests/test_enumerate.cpp`). It runs on arm64 and x86_64; the x86_64 runs need Rosetta.
- **Network guard**: `tools/ws8/netguard/build.sh --test` builds `netguard_test` and runs it on both architectures
  ([Offline checks](#offline-checks)).

### The recompiler

The recompiler's own tests are in [its README](../recompiler/README.md#tests). The 32-bit front end's differential
test is in [Windows testing](../windows/TESTING.md#the-recompiler). For this edition:

- **Edits and mid points** (`recomp.inner64`, or `python -m test.x64.innercases --out DIR` in `tools/ws7/recomp`).
  They test the 64-bit front end's edits and mid points (`xlat/inner.py`, `rc_mid.h`) on a made-up x86-64 Mach-O.
  Edited code runs against Unicorn with the switches off and on. Mid point hooks are checked against answers. Bad
  tables are refused. It skips without Capstone and Unicorn. Learn & Play's counterpart is `test/x86/innercases.py`.
- **What the translation leaves out** (`recomp.drop64`, or `python -m test.x64.dropcases --out DIR`): a function that is
  dropped, one that is empty, and what a call of the dropped one says, on a made-up Mach-O
  ([the recompiler's tests](../recompiler/README.md#tests)). Learn & Play's counterpart is `test/x86/dropcases.py`.
- **The Mach-O's tables**: `python3 tools/ws7/vtables/test_macho.py`, with `RC_IMAGE` set to the decrypted image for its
  part on the game. It holds the reader the translator uses off the Mac line for line to Xcode's `objdump --macho` and
  `nm -U` ([the recompiler's tests](../recompiler/README.md#tests)). Until it has passed here with the image, the Mac's
  build keeps asking Xcode's tools.
- **App build**: `tools/ws7/recomp/app/build-m4.sh` starts the new app once with `--init-only`. That maps the image,
  binds the shims and exits. The build fails if the app doesn't print its `init-only:` line.
  `tools/ws7/recomp/build/build.sh` links a smoke test of the translated image. It checks zlib's `adler32` and `crc32`
  against the system's. `RC_SMOKE=0` skips it, and that is the default with `RC_LTO`.
- **Seam unit test**: `tools/ws7/recomp/app/test/build.sh OUTDIR`, or `RC_UNIT_TEST=1` for `app/build.sh`. It tests
  the engine seam without the game.
- **Thunk prototypes**: `python3 -I tools/ws7/recomp/thunks/test_sigs.py`. Its cases that run clang skip without one.
  - What `sigs.py` reads of clang's AST for the import thunks, as Apple's clang prints it and as a newer clang does for
    arm64 Linux: `__size_t`, a record's linkage, a typedef of an unnamed struct, the `struct __va_list`.
  - The Darwin layer's 4-float vector, as a vector in and out.
- **Thunks for each host**: `python3 -I tools/ws7/recomp/thunks/test_gen_thunks.py`. It tests the Mac's thunks and arm64
  Linux's (`gen_thunks.py --host linux`).
  - On each: the file functions, the decorated names, the printf family, NSLog and the struct-returning send, and a
    callback's trampoline.
  - The Darwin layer's prototypes, read from its sources (with clang).
  - With `RC_IMAGE`, Capstone and `RC_SIGS_FLAGS` for arm64 Linux: the game's thunks are made and compiled, and what
    their object needs from outside is checked. Otherwise those cases skip.
- **Translation**: the generated C of the whole image is the same across runs and scheduling (`--jobs`, `--batch`).
  Compare two `gen/` directories with `diff -r`.

### On GitHub

The **Tests** workflow (`.github/workflows/tests.yml`) runs on every push to a branch and every pull request.

Its job `Mac` runs on GitHub's Mac, with the Xcode the releases are built with:

1. It makes the build's venv of [Build by hand](INSTALL.md#build-by-hand) (step 2). It adds
   `win-x86/install/requirements.txt`, whose Unicorn and pefile the recompiler's cases and Learn & Play's installer
   tests need.
2. It configures the root CMake build (step 4, with `-DRS_WERROR=ON`).
3. It runs `tools/release/check.py --all`, which builds it and runs every suite of [Release checks](#release-checks).

The run's summary has a line for each suite. Its artifact `mac-checks` has check.py's logs and `checks.json`.

Its job `Linux` builds and tests the Linux edition where the commit has one. Where it hasn't, the job passes with
nothing to do.

What it leaves out is the game. No game file is there, so the tests that need one skip or are left out, as on a Mac
without the game: the decrypted image, the installed game, `cache.psarc`, extracted videos and shader dumps. The game
isn't translated or built (step 5). No one looks at the installer's window, and no game runs. The audio tests' cases
on a real device run only where the runner has one. A release's game runs are still made where the games are.

GitHub's Mac is a virtual one. It has Metal, through a virtual device, and no OpenGL. The workflow sets
`RS_VIRTUAL_MAC=1`, and then:

- `check.py` leaves out the CTest tests labelled `needs-opengl`. They are the GL backend's own tests, its comparisons
  with Metal, the translator's check against GL's compiler, Cg's GL tests and the overlay on GL. Each suite's note says
  how many.
- `lp.d3d9` runs on Metal alone.
- `opengl.metal.cache` leaves out its counts of archive misses. That device builds some pipelines that no archive
  holds, with or without `MTLPipelineOptionFailOnBinaryArchiveMiss`.
  - It also compacts its archives up to three times there, where a compacted one was refused for lacking most of its
    pipelines. That device has written one the next run found nothing in, which its own lookups may not see. On a Mac it
    compacts once.
- Its threads keep no real time under load. So some checks are left out, each with a `SKIP` line. What the tests did
  still counts.
  - `lp.d3d9`: that `Present` waits no longer than it should.
  - `lp.audio`: that a stream did at least so much in its time.
  - `platform.present.metal`: the bounds on how long a present and the warm-up take. Each present still has to get its
    drawable.
- `audio.fake.live` lets its ring run dry there only within a second after its capture or its clock was held up more
  than 2 ms.

The Metal halves run there, and a Mac runs the rest. A new test that draws with OpenGL gets the label. A new check
that something keeps pace with real time is left out there the same way.

When GitHub has no Mac to spare, it cancels the job `Mac` after 15 minutes, before its first step, and the run counts as
failed. The **Restart Mac** workflow (`.github/workflows/restart-mac.yml`) then restarts that job alone, up to five
times, after 5, 15, 30, 60 and 90 minutes. It leaves a job that ran and failed, a run someone cancelled, and a run whose
branch has a newer one. Its own run's summary says what it did. After the fifth, restart the job by hand.

Which checks a pull request has to pass before it can be merged is a repository setting, which its owner turns on.
It is a ruleset (or branch protection) on `main` that requires the status checks `Mac` and `Linux`. GitHub offers a
check there once the workflow has run in the repository. A first pull request from a fork runs once a maintainer
approves it. A merge queue, if one is turned on, runs the workflow too (its `merge_group` trigger).

## Installer tests

The installer app's window has no automated test. `steamless.decrypt`, `play-native.gamefiles`,
`play-native.settings` and `play-native.cache_overlay` cover what it runs. `installer.update` covers the app replacing
itself. The app is checked by hand, end to end, with a test home:

```bash
HOME=/path/to/test-home "tools/installer/RS Re-ARMed Installer.app/Contents/MacOS/RS Re-ARMed Installer"
```

Its build folder, logs, the launcher and `~/Library/Application Support/RS Re-ARMed` then go under the test home. Its
preferences don't. The installer keeps its choices (game, build folder, renderer) in the real user's defaults
(`UserDefaults`). So a test run changes what the next real run starts with.

- **Cases**:
  - a fresh build and install;
  - Skip during Preparing shaders;
  - an update after a simulated renderer fallback (the popup shows OpenGL);
  - quitting mid-build;
  - the download of a release's source;
  - the Settings and switches sheet:
    - the switches a `settings.env` and `options.env` have are shown set;
    - Save writes the files into the test home;
    - Reset to Defaults and Save removes them;
    - Advanced is collapsed at first, unless one of its switches is set;
    - the orange line shows for a game installed before the page's files were read.
- **A whole first install**, for a home of its own:
  1. Link `<home>/Library/Application Support/Steam/steamapps/common/Rocksmith2014` to the clean depot.
  2. Start the app with `-Game mac` from outside the repository. Inside one, it takes the current folder's repository.
  3. Click Build & Install. That is the only click until the run ends, about 20 minutes later.

  `Rocksmith2014_x64_decrypted` must match the SHA-256 pinned in
  `tools/targets/mac-x64/target.toml`.
- **The game without a Steam install** (`gamefiles.py mac-game`, and `install.sh` with a downloaded game). This runs
  without touching Steam, on the stand-ins of [Windows testing](../windows/TESTING.md#the-installer-app)
  (`RS_STEAM_DIR`, `LP_STEAM_EXE`, `LP_STEAM_PROCESS`). For this game:
  - The made-up Steam folder signs in account 42 (`[Logged On, 4, 7] [U:1:42]`). It has its ticket in
    `userdata/42/config/localconfig.vdf`, for the DLC step.
  - The script takes `+download_depot APP DEPOT [MANIFEST]` and fills `steamapps/content/app_APP/depot_DEPOT`.
  - `RS_MAC_TARGET` is a `target.toml` with the made-up program's `exe_size` and `exe_sha256`, and
    `depot_disk_bytes = 0`. So the real depot isn't needed.

  What then happens:
  - `mac-game --locate` fails.
  - `mac-game` sends one command, and prints `game-from download` and the folder.
  - `RS_NATIVE_HOME=… RS_NATIVE_LAUNCHER=… tools/play-native/install.sh <a built app>`, with `RS_GAME_DIR` at that
    folder, fetches each DLC of the ticket and copies only the `_m` archives.
  - `mac-game --locate` finds a clean download of the Mac depot made earlier, with nothing sent.
  - `gamefiles.py sync <that folder> <test home>/game --edition mac` shows what an install from it copies.

  With the real Steam, the rules of the Windows page hold. Not yet run: the download itself from the real Steam
  through this code; the installer's window on this route (Finding the Mac game, Downloading your DLC); and a game
  started from such a copy.
- **The window as a run leaves it**, with nothing run. Set `RS_INSTALLER_PREVIEW` in the app's environment:
  - `installed`: the box of a finished install (Start the Game, Show in Finder);
  - `failed`: the box of a failed step (Try Again, Show Log File);
  - `update`: the title row's button for a newer release. It has no installer to take, so its offer is the page;
  - `updated`: the box of an installer that has just replaced an older one;
  - `mods`: the Third-party mods page, with this home's mods against a made-up version 99.0.0.

  After any run ends, a stopped one included, Close (Escape) is at the bottom right. Build Again is beside it, or Build
  & Install after a run that didn't finish. This was looked at in the three previews, not yet after a real run.

  AppKit draws and lays out an app by the SDK it was built with. GitHub's runner may have an older SDK than this Mac.
  1.18.0's installer, built with macOS 15's, had the box's texts over the line above it. To look at a build as that
  SDK's, change the version its program names and sign it again:
  `vtool -set-build-version macos 12.0 15.5 -replace -output OUT PROGRAM`.
- **The installer replacing itself, in its window.** `RS_TEST_KEEP=1 tools/installer/test_update.sh` keeps its scratch
  folder. It holds the installer built with the test's key (`tree/tools/installer`), and a release in each `r-*`
  folder. Those releases are the same program with another version written on it. So for the window:
  1. Build a second copy of `tree` with another `VERSION`.
  2. Zip it (`ditto -c -k --norsrc --noextattr --keepParent`).
  3. Sign the zip with `test.key` (`swift tools/release/sign.swift sign`).
  4. Write a `feed.json` like the `r-*` ones.
  5. With a copy of the first app outside any checkout, run
     `open --env RS_UPDATE_URL=file://<folder>/feed.json "<copy>/RS Re-ARMed Installer.app"`.

  The offer names both versions and shows the release's text. Update Now puts the new app in the copy's place and
  opens it. Its box above the log says "This installer is now v…", with what it replaced. The buttons answer to System
  Events (`click button "Update Now" of window 1`). The box's texts are in `groups of window 1`. Run this way on
  2026-11-17.

  Not yet run:
  - A copy macOS itself approved at its first start: downloaded with a browser, and opened through Privacy &
    Security. macOS may run it from a read-only place; the offer then says to move it. Or macOS may guard the app
    against being replaced; the update then stops with macOS's reason, and the installer stays as it was.
  - The download from GitHub itself, which needs a release that has a signature.
- **Third-party mods, with the real releases.** In a home of its own (`CFFIXED_USER_HOME`), with an empty
  `Library/Application Support/RS Re-ARMed/game` and `learn-play/game` in it:
  1. Run the app's program with `--mods-status`, then `--mods-install rearmed-mods` and
     `--mods-install rearmed-songbridge`. Check `/Applications` first: a mod's app there would be the one updated.
  2. For the window, put a file with `songbridge-version:0.4.0` and a zero byte in `mods/songbridge.dylib`, and start
     the app. It offers the update (`click button "Update" of window 1` in System Events). The page is `sheet 1 of
     window 1`.

  Run this way on 2026-12-23, with rearmed-mods 0.23.1 and songbridge 0.5.1. Not yet run: the game with mods
  installed from this page.
- **The standalone installer's check of its download.** `tools/installer/build.sh` prints `source digest:` and builds
  it in. The app logs `The source is the one this installer was made from` before it runs anything. An archive of
  another commit in `RS_SOURCE_URL` must stop it at Downloading source. Not yet tried through the app.
- **A test home on another disk.**
  - Its `logs` folder has to be a link to the startup disk. The launcher's `open --stdout` there fails with -10810.
  - Each new build asks for the removable volume once per app: the launcher and the game. Someone has to click Allow.
    Until then the process stands still in `open`, with no window.
  - A new build asks for the microphone too, wherever its home is. Until someone answers, the game stands still in its
    audio start, a CoreAudio call that waits on the system. That is after the `[rs-mtl]` lines and before the title,
    at no CPU and with one snapshot.
- **`tools/play-native/install.sh`** takes `RS_NATIVE_HOME` and `RS_NATIVE_LAUNCHER`, for a test install that leaves
  the real one alone.
  - The launcher's `RS_NATIVE_SEED=0` skips copying the Steam saves, for a prepared `steam/` folder.
  - The test install gets its own copy of the game files from `RS_GAME_DIR`. When the test folder is on the game's
    volume, the copy is clones. Otherwise it is a real copy of the whole game and its DLC, so check the free space
    first.
  - To prove a run reads no Steam folder, start the game with `HOME` set to a folder without one. The copy,
    `.rearmed/steam.env` and the `steam/` saves are all it needs.

### The installer app

One app installs both games. [Windows testing](../windows/TESTING.md#the-installer-app) covers how each of its
screens is driven, its launch options, and the stand-ins for Steam and Apple's tools that show every message of the
box above the log.

## Game runs

Test the game in a **separate test install** (`RS_NATIVE_HOME`, `RS_NATIVE_LAUNCHER`), never the user's.

- Use a test profile, and test on both renderers (`RS_GL_BACKEND=gl` for OpenGL).
- Keep a copy of the test home's `steam/`. A run that goes astray can change or delete the profile.
- Before reporting a game bug, check whether it also happens in the original game under Rosetta.
- Use the original `cache.psarc` in a test copy. With a fast-load one:
  - without the loading-screen fix (`RS_MODS_MENU_RETRY=0`), a start can stay on the loading screen for minutes
    ([PLAN.md](PLAN.md#open-issues));
  - its short intro hides intro problems;
  - the overlay changes nothing in a cache that has the entries.

### Unattended runs

An unattended run has no one to play. It can still have a guitar input: the test input below plays the game a
recording or a tone. What a run has:

- **The test input** (`RS_AUDIO_FAKE_INPUT`, both editions): an input device that isn't there, "RS Re-ARMed Test
  Input", listed with the real ones. It has as many channels as the switch names, comma-separated. Each is one of:
  - a WAV file's path, played over and over: 44.1 or 48 kHz, mono or stereo (mixed to one channel), 16-bit, 24-bit
    or 32-bit float;
  - `tone:MIDI[:SECONDS]`: a plucked string's note, decaying, again every SECONDS (default 2). A fraction is cents:
    `tone:40.1` is E2, 10 cents sharp;
  - `calibrate[:MIDI]`: what the game's calibration needs. That is 12 s of loud plucks of MIDI (default 40, E2), one
    every half second at about -1 dBFS, then 15 s of silence for "MUTE THE STRINGS", over and over;
  - `silence`;
  - `live[:CHANNEL]`: channel CHANNEL (default 1) of a capture the host feeds it (`rs_audio_fake_live_source`,
    `rs_audio_fake_live_write`). On iOS that is the guitar input, from RemoteIO
    ([ios/README.md](../../ios/README.md#the-mac-game)). With nothing fed, it is silence.
    - Its ring holds the I/O buffer, half the capture's burst and `RS_AUDIO_FAKE_LIVE_MARGIN` frames (default 64).
    - The device's clock follows the capture's, instead of the output's.
    - With `RS_AUDIO_LOG=1` it logs every 10 s: `test input: live ring L/M/H frames (least/mean/most) for TARGET,
      clock +N ppm; ran dry N, skipped N, dropped N frames`. A ring that runs dry or is skipped back is heard as a
      click.

  How it behaves:
  - `RS_AUDIO_FAKE_INPUT=tone:40,tone:45` is a low E on channel 1 and an A on channel 2.
  - A tone peaks at -6 dBFS. `RS_AUDIO_FAKE_GAIN_DB=N` raises or lowers every channel.
  - To the game it is an interface. Each channel is an entry of DIRECT CONNECT's list ("RS Re-ARMed Test Input
    channel 1", ...), after the cable and before the other interfaces. It has the input level of any input but the
    cable.
  - It runs in real time, at the rate and I/O buffer the game sets, on a thread of its own, whatever real devices
    there are. Its clock keeps the default output's pace while that runs.
  - A profile takes it as any input (Path/Input, DIRECT CONNECT, the entry), and then keeps its name. So give it a
    test profile.
  - Unset, empty or `0`: no test input, and none of its code runs.

  What the log has:
  - `[audio] fake input: 2 channels: tone:40 (E2, 82.4 Hz, every 2 s), tone:45 (A2, 110.0 Hz, every 2 s)`;
  - a line for an entry it can't use, which is then silence;
  - with `RS_AUDIO_LOG=1`, `[rs-audio] test input:` lines saying what the game does with the device: its rate,
    buffer, and the I/O functions started and stopped;
  - `input device 4194048 "RS Re-ARMed Test Input" (list entry 0) opened, 2 channel(s)` for an entry the game opened;
  - the game's input's peak every 5 s (`guitar input "RS Re-ARMed Test Input": peak -6.0 dBFS, 0 clipped`);
  - with `RS_MODS_LOG=1` and rearmed-mods' Show Current Note (`ShowCurrentNoteOnScreen = on` in `RSMods.ini`), the
    note the game's pitch detection hears: `[rsmods] game note: 40`.

  What runs showed, the same in both editions, with `tone:40,tone:45` and a test profile whose input was the first
  entry:
  - The game opens both channels at the title. From the main menu on, the log has `game note: 40` with each pluck,
    and `-1` between.
  - The tuner takes the E (the keys are below). It reads the tone 12-14 cents sharp, as it did a pure 82.41 Hz sine
    from a WAV file, with the device's frames counted at 48,000 a second. A tone of `tone:39.88` is in tune to it, and
    the tuner goes on to the A string. Whether the game reads a real guitar the same way isn't known.
  - Return on the tuner is Calibrate. With a tone, it raises the level a few steps and stops at "LOUDER!": a pluck
    every 2 s is too little. With `calibrate`, or a WAV of the same, it goes "KEEP GOING!", "MUTE THE STRINGS", saves
    the profile and comes back to the tuner, with the level set (`input level: ... to 0.1389, gain -9.1 dB`). Esc
    cancels it.
  - A test doesn't need to calibrate. The game calibrates only when asked: Return on a tuner, or Calibrate on "Calibrate
    now?" after a new input, where "Not now" skips it. Skip Tuner (`fwddelete`) passes the tuner too.
  - Until a calibration has run in the edition's folder (`input-level-calibrated`), the input is at unity: the test
    input's -6 dBFS.
  - Not run yet: a WAV of a real guitar. No run of two players alone (player 2 on channel 2) is recorded either.
  - The keys from keyfifo: Return on the title and the profile. Then `space` on the main menu, `down` twice to
    TUNER, `return`, and `return` on E STANDARD ([Learn & Play's script](../windows/TESTING.md#unattended-runs)).
- **Test cables** (`RS_AUDIO_FAKE_CABLES`, both editions): Real Tone Cables that aren't there, a device each. They are
  for runs that need more than one cable (several players).
  - The entries are the test input's, one a cable: `RS_AUDIO_FAKE_CABLES=tone:40,tone:52` is two cables, an E2 on the
    first and an E3 on the second. `live` is silence, as a cable has no capture.
  - Each is named "Rocksmith USB Guitar Adapter", with the cable's vendor and product in its model UID. So the game and
    the shim take it for a cable.
  - Each is mono, at 48 kHz alone, with its own id (4194064, 4194066, ...) and UID (`rs-rearmed-test-cable-1`, ...). Its
    clock is the host's.
  - They are listed after the test input and before the real devices, and can be used with or without it.
  - The log has `[audio] fake input: 2 cables, "Rocksmith USB Guitar Adapter": 1: tone:40 (...), 2: tone:52 (...)`. With
    `RS_AUDIO_LOG=1`, `[rs-audio] test cable N:` lines say what the game does with each.
- **`tools/ws8/keyfifo`** sends keys to a running game from a FIFO, in either edition. On Linux it is a mod
  ([Linux testing](../linux/TESTING.md#unattended-runs)).
  1. Build it with `tools/ws8/keyfifo/build.sh OUTDIR`.
  2. Start the game's executable with `RS_KEY_FIFO=FILE` and
     `DYLD_INSERT_LIBRARIES=<home>/libnetguard.dylib:OUTDIR/libkeyfifo.dylib`.
  3. Write one command a line to `FILE`:
     - `key NAME [MS]`: `return esc delete fwddelete tab space up down left right shift ctrl alt cmd`, a letter or
       digit, or a hex key code;
     - `text STRING [MS]`: 1.5 s between letters by default, which the song search needs;
     - `click X Y`;
     - `front`: the game's app and window in front;
     - `quit`: the app menu's Quit. It ends the game in under a second, from inside a song too.

  Keys go into the game's own event queue, so nothing else on the Mac gets them.
- **Starting the game for a run**: export the variables and start the executable itself, with the launcher's environment
  (`tools/play-native/launch.sh`: `RS_STEAM_MODE=stub`, `RS_STEAM_DATA_DIR`, `RS_NATIVE_HOME`).
  - Through `env` or `nohup`, macOS drops every `DYLD_` variable. Then neither the guard nor keyfifo loads: a command
    leaves no `keyfifo:` line in the log, and no key arrives.
  - In zsh, a job started with `&` also runs at nice 5.
  - Check that `netguard.log` says `mode=block` before going on.
  - A launcher in a test home on an external drive stops at macOS's prompt for that drive. The executable started
    directly doesn't.
- **The focus**: a key reaches the window only while the game has the focus. Any other app coming forward takes it,
  quietly. So send `front` before keys.
  - With `RS_KEY_DIRECT=1`, keys arrive whether the game is in front or not.
  - Started from a shell, the game never has the focus until `front`.
  - Started by a test copy of the launcher with `RS_KEY_DIRECT=1`, the title took no Return until a `front`. The
    menus lost keys whenever another app had come forward in between.
  - So on a Mac in use, send `front` a second before each key, and every 30 s during a song. The song pauses when the
    game loses the focus.
- **`tools/perf/run.py CONFIG OUT --route-only`** ([Measured runs](#measured-runs)): the whole route to the note
  highway and out, each key waiting for its screen.
- **Seeing a run**:
  - Snapshots: `RS_GL_SNAPSHOT_DIR=DIR`, `RS_GL_SNAPSHOT_SECS=N`. Each is a readback of about 70 ms, so judge
    smoothness without them. One a second can fall behind the game on a busy machine: by 20 s after ten minutes, and
    by more under load. Take one every 3 s to see the screen a key led to.
  - Frame times: `RS_GL_FRAMETIMES=FILE`. Keep the window in front for anything measured.
  - The logs of [Diagnostics](#diagnostics).
  - The rearmed-mods library (`rearmed-mods.dylib` in `<home>/mods/`, `RSMods.ini` in the game folder,
    `RS_MODS_LOG=1`) logs a `menu:` line for each screen. A script should wait for that.
- **The installed app by `open`**: the launcher hands the game only what it lists. So a test copy of its
  `Contents/Resources/launch.sh` adds keyfifo, `HOME`, `CFFIXED_USER_HOME` and any other variable to `open`'s `--env`s.
  Without `HOME`, the game writes to the real `~/Library/Caches`.

**The screens by key**, from the start to the note highway. The `menu:` name is in brackets. The times are what test
runs showed. Wait for the `menu:` line, or look at a snapshot, rather than count on them.

| Screen | Keys | Notes |
|---|---|---|
| Title (TitleScreen) | Return | Up about 8 s after the start with the intro skip, about 31 s without. Give it 6-8 s after it appears. A Return in the fade-in is lost, and Esc there opens EXIT GAME. |
| Profile list (ProfileSelect) | Return | `fwddelete` here deletes the profile. With no profile, Return starts the first-time screens: Down to New profile, Return, a name, Return, then "Have you played Rocksmith before?". With rearmed-mods' `ForceProfileLoad`, the game goes to the main menu by itself. |
| Main menu (MainMenu) | Return on LEARN A SONG | Up about 25 s after the profile with a few DLC archives. A Return during the mounting can be lost: wait for the `[rs-mods] DLC:` line. Its entries are below the table. |
| Song list (LearnASong_Songs) | `/`, the letters, Down, Return | `/` opens the search (Shift in Learn & Play). Tab opens SORT BY. The open box says how many songs match. With nothing typed, that is how many the list has (`263 Matches`). Send letters 1.5 s apart: a key down and up in one frame is lost for text. Return with no match leaves the box open. |
| Song page (LearnASong_SongOptions) | Return on Play Song | |
| Tuner (LearnASong_PreSongTuner) | `fwddelete`, then Return | Up 15-30 s after Play Song. `fwddelete` is Skip Tuner. Return answers "Yes, continue without tuning" about 5 s later. Return on the tuner itself starts Calibration, which waits for a guitar (Esc cancels). |
| "TUNE UP!" (SelectionListDialog) | Return | Shown instead of the tuner on a profile with no input (DISCONNECTED). |
| Note highway (LearnASong_Game) | | 20-40 s after the tuner, after the venue's intro. |

- **The main menu's entries**: LEARN A SONG, ENUMERATE, SESSION MODE, NONSTOP PLAY, LESSONS, GUITARCADE, MULTIPLAYER,
  TONE DESIGNER, EXIT GAME.
  - ENUMERATE and EXIT GAME are the overlay's. Without it (`RS_MODS_OVERLAY=0`) there is no ENUMERATE, and SHOP and
    UPLAY follow TONE DESIGNER.
  - A large library's mounting takes 5 to 8 s (2,326 archives). The time to the menu hasn't been taken since the
    mounting got faster.

- **Path/Input** (Ctrl on the main menu or the song list):
  - Down to INPUT. Right and Left step through REAL TONE CABLE, MICROPHONE, DISCONNECTED and DIRECT CONNECT.
  - On DIRECT CONNECT, Down and Return list the inputs. Return takes one, shown as CURRENT INPUT.
  - Right twice on PATH moves Lead Guitar to Bass. Left twice goes back; otherwise the profile stays on Bass.
  - Esc goes back.
  - A change reaches the profile only when the game saves it. Leave by the menus, as a kill loses it.
- **Without a guitar**:
  - On REAL TONE CABLE or DIRECT CONNECT with nothing connected, the tuner stops at "It sounds like your cable is
    unplugged". So set DISCONNECTED first: from REAL TONE CABLE, Ctrl, Down, Right twice, Esc. A kill loses it, so
    each such run sets it.
  - DISCONNECTED plays songs, but greys out Session Mode, Lessons, Guitarcade, Multiplayer and the Tone Designer.
  - Exactly one device named "Rocksmith USB Guitar Adapter" gives REAL TONE CABLE. A Loopback device of that name
    works. Two give "Two Rocksmith Real Tone Cables have been detected" at the tuner.
- **In a song**: Esc pauses (LearnASong_Pause): RESUME, RESTART, TUNER, MIXER, CHORDS, EXIT. Bass has no CHORDS.
  - The menu keeps its cursor. So press Up six times before counting Down, with keys 0.6 s apart, and look before
    Return: a key is lost now and then.
  - CHORDS lists only the named chords met so far. Esc goes back to the pause menu, and a second Esc resumes.
  - Space in the pause menu is Riff Repeater: Down twice to SPEED, Left once a second, then `key delete` resumes.
  - EXIT goes to the song's page. Esc from there is the song list, with the search still in it (`/`, Delete ten
    times, then the new letters).
- **The other modes**:
  - LESSONS: Down to a lesson, Return, and Return to start it. Esc gives RESUME, EXIT LESSON.
  - SESSION MODE: Space on the band screen starts it, after the tuner. Esc, Down, Return (EXIT SESSION) goes back to
    the main menu. That menu keeps its cursor too, so the next time Esc and Return are enough.
  - NONSTOP PLAY: Return on START NONSTOP PLAY, then the tuner, Delete, Return.
  - GUITARCADE is the sixth entry (Down five times). Return on TECHNIQUE GAMES, Down to the second game, Return. The
    first game, Gone Wailin', has no tuner. That gives the game's tuner (Guitarcade_Tuner). `fwddelete` is Skip
    Tuner there too, and Return answers its warning. The game is up about 10 s later (Guitarcade_Game), on "MAKE SOME
    NOISE!", which waits for a guitar. Esc goes back to the list. A Return on the tuner is Calibrate, which comes back
    to the tuner.
  - MULTIPLAYER: [By hand](#by-hand-and-with-computer-use).
- **The lists**: the profile list is one of the game's scrolling lists, and so are these.
  - NONSTOP PLAY's songs: Down and Return on its page is SONG LIST EDITOR (`NonStopPlay_SongList`). Return there ticks
    a song, and Esc goes back.
  - A tuner of Nonstop Play that is cancelled (Esc) shows the set list, which brings the tuner again by itself. A
    second Esc within two seconds leaves to the page.
  - TONE DESIGNER is the eighth entry (Down seven times).
    - Return on EDIT TONE (`ToneDesigner_EditTone`: PRE, AMP, LOOP, CABINET, RACK).
    - Return on a slot with gear in it (`ToneDesigner_EditGear`: its knobs, then CHANGE, MOVE, REMOVE, FINISH).
      Return on a knob gives it Left and Right until the next Return.
    - Return on CHANGE for the categories (`ToneDesigner_CategoryList`), and Return on one for its gear
      (`ToneDesigner_PedalList`, `ToneDesigner_RackList`).
    - Esc goes back a screen at a time. From the Tone Designer's own menu it asks SAVE TONE? when the tone has changed.
      Down and Return is No.
    - To save and assign: Return on SAVE TONE?, type a name, Return, and Return on ASSIGN THIS TONE. On the assignment
      page (`ToneDesigner_AssignedToneList`), `key 2`, `3` or `4` picks the slot, and Return answers its question. That
      ends on the main menu, so another Esc opens the quit question.
    - TONE ASSIGNMENT (Down four times from EDIT TONE, Return) opens the same page, and assigning there ends on the Tone
      Designer's menu. `key 1` does nothing on the page: AUTO takes no tone.
    - LOAD TONE (Down once, Return): Return on AUTHENTIC TONE for the songs and then a song's tones
      (`ToneDesigner_SongToneList`), or Down and Return on CUSTOM TONE for the saved ones
      (`ToneDesigner_CustomToneList`).
    - Keys 2, 3 and 4 play the assigned tones and 1 is AUTO, in the menus and in a song. A song shows TONE SWITCH and
      the tone's name. The game starts on AUTO, and goes to it as a song starts and after it.
    - The profile's `AuthenticToneSlot` is the tone in use when the game last saved (0 to 2 for keys 2 to 4, 3 for AUTO,
      4 for the one being edited). `key 2`, then opening and leaving OPTIONS, makes it 0. The game doesn't use it: with 0
      saved it still starts on AUTO, in both editions (2026-12-29).
    - The profile has the tone as soon as it is saved. Give the test input a signal first: a tone saved from silence had
      the volume -36, and one saved with a signal -19.
    - A first visit shows a WELCOME notice (Return).
  - The quit question keeps its cursor. After a No it opens on No, so press Up before Return.
  - Keys sent while a screen moves in are lost. The main menu loses them for longer: of seven Downs sent 20 s after it
    came up, on a busy machine, three arrived. So wait, send keys a second apart, and look at a snapshot before a
    Return that depends on the cursor.
  - The key's name is `esc`. keyfifo skips a name it doesn't know (`keyfifo: no key` in the log).
- **Tools** (Space on the main menu): DIFFICULTY SETTINGS, TONE DESIGNER, TUNER, OPTIONS (Down three times), SHOP,
  CHORD BOOK, TECHNIQUE GUIDE, STATS. Return on OPTIONS, then on MIXER, is the mixer's page.
  [Measured runs](#measured-runs) has the way to Venue Mode.
- **ADV DISPLAY SETTINGS** (RS Re-ARMed's options): Return on OPTIONS (`OptionsMenu`), Down three times and Return
  (`AdvancedDisplaySettings`).
  - RS Re-ARMed's rows come after the game's own. Return on one opens it (`EditSetting`). Left and Right change it,
    and Backspace goes back to the list.
  - Each change is a `menu options:` line in the log, with the switch and its value.
  - A switch set with `launchctl setenv` to another value than `options.env`'s greys its row (for the renderer,
    `RS_GL_BACKEND`). The row shows the value and SET FOR THIS SESSION, with a `menu options:` line at the start.
  - MOD SETTINGS is the last row, and Up at the top doesn't wrap, so press Down 26 times. Return opens the mods' page
    over the list: arrows choose and change, Escape closes the page alone. It lists a mod only when that mod has
    settings, as `tools/mod-template` has.
  - With the mouse, in a 1280x720 window (engine pixels, as the movie's): the list's scroll bar is at x 686, from y 40
    to 680. A press there and a move drag the focus along it. A press on a row (x 250) opens it.
  - Esc while the button is held, then the release, then Return on ADV DISPLAY SETTINGS: the reopened list doesn't
    follow the pointer. That is the expected result, as the drag ends when the list is made again.
- **Quitting**: Esc on the main menu, then Return on "Are you sure you want to quit?", goes to the title. Esc there
  and Return on EXIT GAME? is a normal quit, which saves the profile.

**Checks that have a route.** Learn & Play's counterparts are in
[Windows testing](../windows/TESTING.md#unattended-runs). The `[rs-mods] ` lines are the built-in fixes'. They are
logged with `RS_MODS_LOG=1`.

- **No intro screens** (`RS_MODS_INTRO`): boot to the title several times, with the original `cache.psarc`.
  - Snapshots show white, about three seconds of black, then the title. The log has `[rs-mods] intro: skipped`.
  - With `RS_MODS_INTRO=0`, the Ubisoft logo and the legal screens must still show.
  - The failure to look for is the loft fading in with no title on it.
  - Switched off through `settings.env`, the log starts with `[settings] RS_MODS_INTRO=0`. The fixes'
    `[rs-mods] fixes on, …` line says `intro skip off`. An `RS_NETGUARD=log` line in that file is logged as ignored.
- **Auto Save warning** (`RS_MODS_AUTOSAVE`): the main menu comes up after the profile with no dialog. The log has
  `[rs-mods] auto save warning skipped`.
  - With `RS_MODS_AUTOSAVE=0`, the RS2AutosaveWarning dialog comes back.
  - The skip must keep the game's input mode step. A DIRECT CONNECT profile with an interface connected must reach
    the tuner, not "It sounds like your cable is unplugged".
  - Not checked: a Real Tone cable or Microphone profile, and a cached mode to restore.
- **Frame rate fixes** (`RS_MODS_FRAME_RATE`): the log has `[rs-mods] frame rate: on, 8 of 8 points`, or
  `[rs-mods] frame rate: off` with `RS_MODS_FRAME_RATE=0`. `--init-only` is enough to see it.
  - `RS_FPS=120` makes the frames short enough for the hooks to act on a 60 Hz screen. A route to the highway then
    goes through the tuner with them.
  - What they do takes a guitar, by hand. At `RS_FPS=120` or `240`, Return on a tuner opens calibration, which should
    settle as at 60 Hz. A Guitarcade game's tuner should complete. Not done yet.
- **Skip Tuner in the Guitarcade** (`RS_MODS_GUITARCADE_SKIP`): the log has `[rs-mods] Guitarcade Skip Tuner: on`
  (`--init-only` is enough to see it).
  - A Guitarcade game's tuner shows DELETE Skip Tuner beside Cancel and Calibrate.
  - The route above ends in the game: `menu: Guitarcade_Tuner`, `SelectionListDialog`, `Guitarcade_Tuner`,
    `Guitarcade_Game`.
  - With `tools/perf/run.py`: `--profile-keys "space esc:4 down down down down down return:8 return:8 down return:15
    fwddelete:6 return:25"`. The first key has to change the screen, hence Space and Esc.
  - Not run: the switch off, and a game played after a skip.
- **The white loading screen** (`RS_MODS_MENU_RETRY`): the log has `[rs-mods] menu movie request again: on`
  (`--init-only` is enough).
  - The bug needs the file index to be late. Start the game with a community fast-load `cache.psarc` in the copy, and
    the CPU kept busy: `yes > /dev/null` a few times, as many as the machine has cores. Start once with
    `RS_MODS_MENU_RETRY=0`, for a start that stays white, and then without it.
  - When a menu's request is refused, the log has `menu load: 'NAME' was rejected (not indexed yet); waiting for the
    indexer`, then `is indexed now; asking again (request 2)` and `accepted after 2 requests`.
  - A `WARNING ... fallback N of 6` line means the fix didn't see the index's file being published, and is going by
    its 5 s timer. That is worth a report.
  - A start with no refused request has none of these lines.
  - Not run in the game: the Mac's sites are matched by their code only.
- **The lock on the menus' sound parameters** (`RS_MODS_SOUND_LOCK`): the log has `[rs-mods] lock on the menus' sound
  parameters: on` (`--init-only` is enough).
  - The crash takes luck, so a mod provokes it: `DIR/sound_list_mod.dylib` of `tools/ws7/recomp/test/hooks`, alone in
    the mods folder. For half of every frame it adds parameters to the game's list and takes them out again. The title
    screen is enough.
  - With `RS_MODS_SOUND_LOCK=0` the game crashes within a minute or two, on the sound engine's thread. The fault is in
    the walk (`rtpc_cache_update`, 0x1013280b0) and reads the address 0x18. With the lock it runs on and quits cleanly:
    give it five minutes.
  - The log has a `[sound-list]` line every five seconds: the changes, the walks, and how long one of each took.
  - `SOUND_LIST_US=0` only watches. The lines then count the game's own changes on a route through the menus, and say
    so if a thread other than the game's makes one.
  - Run on Linux, with both games ([Linux testing](../linux/TESTING.md#unattended-runs)), and with this game on an M1
    (macOS 26, 2026-12-28): a crash after 6 seconds without the lock, none in 5 minutes with it.
- **A tone's sound banks** (`RS_MODS_TONE_BANKS`): the log has `[rs-mods] tones' sound banks told on the game's thread:
  on`.
  - The fault needs a second player whose tone isn't Player 1's: a new profile, or Player 1 with PATH set to Bass on
    Multiplayer's options page. Each visit to Multiplayer signs Player 2 in. Escape from the options page goes back to
    the main menu, whose words have to come.
  - It also needs the game thread to lose its processor just after it asked for a bank, which is rare. On Linux a small
    mod held it there for 30 ms each time ([Linux testing](../linux/TESTING.md#unattended-runs)).
  - With `RS_MODS_TONE_BANKS=0` the main menu then stays an empty room. The game still draws, and quits.
  - Run on Linux, with both games. On a Mac this game was played with the fix on, in and out of Multiplayer. The fault
    itself has not been tried there.
- **The archives of a long sitting** (`RS_MODS_LONG_PLAY`): the log has `[rs-mods] archives in one sitting: 900`.
  - The same visits to Multiplayer, 40 of them. With `RS_MODS_LONG_PLAY=0` the game crashes on the 36th.
  - Run on Linux, with both games ([Linux testing](../linux/TESTING.md#unattended-runs)). On a Mac this game was played
    with the edit on, not for that long.
- **Learn a Song with more than five arrangements** (`RS_MODS_ARRANGEMENTS`): the log has `[rs-mods] Learn a Song
  alternate arrangements: on`.
  - The crash needs a song with six arrangements or more: a custom song with, say, Lead, Lead 2, Rhythm, Rhythm 2,
    Bass and Bass 2. Go to Learn a Song, search for it, and press Return.
  - Without the fix, the page crashes in the renderer. With it, the page shows four of the other arrangements, and
    the log has `Learn a Song: a song with more than five arrangements shows four alternates at a time; ...` once.
  - At the start the line is `...: on, scrolling`. A plain `on` means the game lacks a point of the scroll. The page
    then shows its first four alternates, as `Learn a Song: ... shows the first four alternates` says.
  - Scrolling: on the last of the four, arrow Down (or the wheel) moves the window one arrangement. The last entry's
    label says how many are below (`(+2)`), and the first one's how many are above (`(-1)`). The focus stays on the
    entry it was on. Arrow Up on the first goes back. The log has `Learn a Song: Down, window 0 -> 1 of 7 alternates`.
  - Enter on a shown entry plays that arrangement. Check an entry after a scroll, not only before.
  - The header (title, artist) is still there after a scroll, and the recommendation buttons still take the focus.
  - Leave the page and open it again, or open another song: it starts at the top.
  - A song with five or fewer arrangements shows what it did.
  - If a scroll shows nothing or the renderer stops, report what the log says.
  - The co-op page (Multiplayer, two players, Learn a Song) lists a song's arrangements in one column. With more than
    eight (the test song above), it shows eight, the selected one among them.
    - Arrow Down on the last scrolls (`Learn a Song: co-op list scrolled to 1 of 8`). Up from the first goes back.
    - The focus moves one arrangement at a time.
    - Enter on an arrangement starts that one. When the game's own choice was another, the log has
      `co-op select ... -> record N`.
    - The start line says `co-op arrangement list: on`.
    - Not run in the game.
- **Batched DLC mounting** (`RS_MODS_BUDGET_MS`): once the profile has loaded, the log has `[rs-mods] DLC: N archives
  mounted in F frames, T s`. That line is the end of the mounting. By then every archive's package is loaded and every
  song manifest asked for is in. The menu's "Enumerating downloadable content..." goes away with it.
  - When the manifests came later than the last archive, the line ends `, their songs in the lists S s later`. F and T
    are then the frames and the time to the last archive.
  - A second line, `DLC: A of the steps' Q file questions asked of the step's archive alone`, counts the steps'
    questions about the shader cache that didn't go to every mounted archive. That is all but those of the first
    step, and of any step that mounted nothing or something the fix can't answer for. With 147 archives it read
    1,460 of 1,470; with 2,326, 23,210 of 23,240.
  - A line `DLC: PATH is there, and a step was told it was not` would say that an answer was wrong.

  Three checks of the end:
  - **Nothing is left open.** From the start, count the archives the game has open, a few times a second:
    `lsof -p PID | grep -c '/dlc/.*\.psarc'`. It is 0 by the time the line is in the log. With 147 archives:
    `mounted in 6 frames, 0.32 s, their songs in the lists 0.15 s later`, none open. 1.16.0 had 138 open at its line,
    after 0.40 s, and the last closed 2.7 s later.
  - **No song comes later.** Wait for the line, go to Learn a Song, search for `a` and note the matches. Then leave
    to the main menu, come back and search again. A search keeps its matches until it is cleared, so the first count
    is of the moment the list was opened. With 2,326 archives: 2,037 both times, with the list opened 1.5 s after the
    line (two runs). 1.16.0: 1,227 in a list opened 3 s after its line, and 2,037 on coming back.
  - **The time.** 2,326 archives in 5.4 to 7.7 s (five runs; the longer ones had the song list opened meanwhile).
    1.16.0's line came after 23.9 s, with 1,946 archives still open, the last of them for 33 s more.

  A step that took an archive and mounted nothing would lose its songs. So compare the song list of a start with the
  budget with one at `RS_MODS_BUDGET_MS=0`: a step a frame, as in the original, with the game's own file questions
  too. The two counts were the same with 147 archives in `dlc/`, in 1.16.0. They haven't been compared since, nor with
  a large library.
- **Title logo** (`RS_REARMED`): a copy with `static.psarc.rearmed` shows the red "Re-ARMed 2026" tag across
  REMASTERED on the title. With `RS_REARMED=0` it shows the game's own logo. `ls -l` of `static.psarc` in the copy
  shows which one the launcher linked.
- **Direct Connect overlay**: with `game/Update/patcharchives.psarc` made by `cache_overlay.py`, INPUT offers DIRECT
  CONNECT as a fourth value. The log has `[rs-mods] cache overlay: cache7.7z from Update/patcharchives.psarc`.
  Without screen control, change the title's `pressstart` label in the overlay's copy of `ui_menu_pillar_startup`, and
  look at a snapshot.
- **Enumerate**:
  1. Take a custom song out of the test install's copy. Use a song with an AppID the game's list lacks.
  2. Point `source` and `dlc_from` in its `.rearmed/source.json` at folders of your own.
  3. Once the main menu is up, put the song in one of them.
  4. Down to ENUMERATE, then Return: the notice "Looking for new songs…". Return closes it.
  5. Up, Return on LEARN A SONG, then search for the song and play it, with no restart.

  With `RS_STEAM_LOG=1`, the log has `enumerate: pressed` once, `1 new archive(s) in the copy` and
  `dispatch callback 1005`.
- **Song ownership** (songs listed whatever AppID they carry):
  1. Re-pack an official archive with another `appid.appid`. Use `tools/play-native/cache_overlay.py`'s `Psarc` and
     `write_psarc`. They find the game's key in a game folder or a copy. Otherwise set `RS_PSARC_KEY_IMAGE` to the
     game's program.
  2. Put it in the `dlc/` of the test install's game source, and refresh the copy.

  `steam.env`'s `RS_STEAM_DLC` gains the AppID, and a search finds the song. Without that AppID in the list, the
  search doesn't find the song.
- **Rocksmith 1 songs** (`RS_STEAM_OWNED`): one `tools/perf/run.py CONFIG OUT --route-only` run, whose config has
  `"song": "FinalCountdown"`, `"search": "countd"` and `"env": {"RS_STEAM_OWNED": "206166"}`.
  - The search finds The Final Countdown, and the run reaches its note highway (`song: FinalCountdown` in
    `game.log`).
  - Without the AppID, the run stops at the search, which doesn't list the song.
  - How a copy finds the owned ones is tested by `Rs1Owned` in `test_gamefiles.py`. `AskSteam` there runs the asking
    against a stand-in for Valve's library.
  - Against the real Steam, signed in to the edition's account, with an archive key at hand
    (`psarc_key.have_key(COPY)`):
    - `gamefiles.rs1_owned(STEAM, DEST, ACCOUNT, print)`, into a scratch `DEST` whose `dlc` is a link to the copy's,
      prints what a refresh would.
    - `gamefiles.ask_steam(STEAM, {221680, 258341, 205190, 206166})`, `rs1_tickets` and `rs1_packages`, with the same
      set, answer for apps the account does own.
    - Run that way for an account that owns none of the DLC: 0 of 141, and yes for the game, the import pack and the
      first Rocksmith.
  - The launchers' adding of the AppIDs set by hand, and their `[steam]` line, are in `test_settings.py`.
- **Files a mod serves**: put `DIR/files_mod.dylib` of `tools/ws7/recomp/test/hooks` in the mods folder. It serves
  every `.psarc` the game opens through the file provider (`rc_file.h`), and logs `files_mod: serving NAME` for each.
  One `tools/perf/run.py CONFIG OUT --route-only` run with it reads the song list, the song and its audio that way.
  The config's `mods` is a folder with it beside rearmed-mods. A served file is a descriptor on `/dev/null`, so a read
  past the provider would get nothing.
- **Mods**: put `DIR/probe_mod.dylib` of the same folder in `<home>/mods/`. The log gets `[probe]` lines;
  `[probe] file sha256` is the file that ran. Compare its numbers with Learn & Play's.
- **The rearmed-mods library**: hotkeys must stay quiet in the song search, and fire again after Esc. Try `/`, then
  `i`, `l`, `5`, `f`; then `/`, `qq`, Return, `i`; then a click, `i`. The same dylib runs the same route in Learn &
  Play: compare the two logs.
- **7-string charts** (rearmed-mods' Seven-String Guitar; `SevenString = on` and `PlainPackages = on` in
  `RSMods.ini`, and the chart as a Mac archive in `dlc/`).
  - The log starts with `[rc] edits seven_string: on (N)`, `[rc] edits plain_packages: on (N)` and
    `seven-string: on, N mid points`.
  - With a table `unsupported`, it says which part is missing, and that the guitar keeps six strings.
  - A chart logs its RS7X block (`chords: SNG ...: RS7X v1 block`), and the guitar rebuilt with 7 strings and the
    seven-peg headstock. Leaving it logs the song file freed, 6 strings and `back to the stock headstock`.
  - The pause menu's TUNER shows seven pegs and B STANDARD 7STR.
  - Play 100 s to see the chords on the low B. Then play a six-string song and a bass arrangement.
- **A mod's hook on the guitar input** (`si_io`): Learn & Play's check fits here as it is
  ([Windows testing](../windows/TESTING.md#unattended-runs)). It uses a test mod that fills each buffer with a quiet
  110 Hz sine, and rearmed-mods' Show Current Note for the note the game hears, 45.
  - Here the point is the game's own function, and a mod's hook comes after `audio_chan.c`'s.
  - So the buffer is that hook's mono one, with small ones collected into slots of 128 frames. Where that hook has
    nothing to do (no channel, gain or level to apply, or `RS_AUDIO_INPUT=0`), it is the device's own.
  - Not run here.
- **Decoded song audio** (`ak_src_submit`): a mod on the hook point writes each stereo block with its file ID and
  position. Play 30 s of a song, then use rearmed-mods' rewind (`z`, `AllowRewind = on`). The blocks should match
  vgmstream's decode of the song's `.wem` to about -90 dB.
- **Sharper picture and screen shape**: the log has `MSAA 4x on the game's screen-sized targets`. Drag an edge of the
  window and start a song. The picture and menus stay undistorted, and rearmed-mods logs the new frustum. Not run: a
  16:10 or ultrawide screen in full screen.
- **The render API in a game**: `shims/opengl/test/render_mod.c` turns the hues of the notes' two ramps once a second.
  Put it in a folder with `rearmed-mods.dylib`, and set `RS_MODS_PATH` to that folder. Snapshots of the highway show
  the notes change colour and nothing else. The log has `[render_mod] on mac-x64, API 1` and two
  `[rs-gl] render: a rule found its texture` lines.
- **The game's GNU C++ runtime natively** (`RC_GNU_STDCXX`: `shims/libstdcxx/gnu` linked into the app, as on iOS).
  - The same objects are linked twice: `tools/ws7/recomp/app/build.sh` with and without the switch. Each is installed
    into the same test home, with the profile copy put back before each run.
  - The log of the one with the switch has `[rc] libstdc++: the app's own GNU runtime (shims/libstdcxx/gnu)` as its
    third line.
  - `DYLD_PRINT_LIBRARIES=1 ... --init-only` lists no `/usr/lib/libstdc++.6.dylib` for it; the other app's lists it.
  - `RC_LOG_UNRESOLVED=1 ... --init-only` gives the same three names in both.
  - Without rearmed-mods there are no `menu:` lines. So each screen was a snapshot taken every 3 s:
    1. `front` and Return on the title.
    2. Return on the profile list (the first profile).
    3. Return on LEARN A SONG.
    4. Return on the list's first song. Sorted by LAST PLAYED, it is the same in both runs from the same profile.
    5. Return on Play Song.
    6. `fwddelete` and Return on the tuner. The profile's input was DIRECT CONNECT on a device that is there, so no
       DISCONNECTED was needed.
    7. The song to its end with no keys (`front` every 30 s).
    8. The results, which went back to the song's page by themselves.
    9. Esc twice to the main menu, then Esc and Return on "Are you sure you want to quit?".
    10. Esc and Return on EXIT GAME?.
  - Run on 2026-12-09, with You Sexy Thing (4:08). Both runs showed the same screens and quit normally.
    `netguard.log` had `mode=block` with nothing refused. The two logs were the same line for line, but for that
    `[rc]` line and keyfifo's lines.
  - The other projects' mods weren't in the test home.
- **Riff Repeater's speed and the focus**, with a mod on the points `rr_speed_ratio` and `ui_event`:
  - Each Left on SPEED takes 1 off the 100, and the game calls `rr_speed_ratio` once. Learn & Play calls it on every
    step.
  - For `ui_event` to be called, the game must have had the focus: `front`, then another app in front
    (`open -a Finder`).

### Measured runs

`tools/perf/run.py` runs either edition the same way every time, and measures the same part of the same song. So two
builds, or the two editions, can be compared. The keys go through `tools/ws8/keyfifo`. Each key waits for the screen
it belongs to, by the `menu:` and `song:` lines that [rearmed-mods](https://github.com/glebb/rearmed-mods) logs with
`RS_MODS_LOG=1`. A screen it doesn't know stops the run.

```bash
tools/perf/run.py CONFIG OUT                         # a warm-up and three measured runs of each edition, in turn
tools/perf/run.py CONFIG OUT --editions mac --rounds 1 --no-warmup
tools/perf/run.py CONFIG OUT --route-only            # to the note highway and out, with snapshots
tools/perf/run.py CONFIG OUT --profile-keys bench    # once: the profile's settings (below)
tools/perf/run.py CONFIG OUT --trace 30              # a Time Profiler trace instead of numbers
tools/perf/report.py OUT [--against OTHER_OUT]       # the table, and the change from another set of runs
tools/perf/profile.py OUT/<edition>-trace/game.trace [--under NAME]
```

`CONFIG` is a JSON file of your own test installs (`tools/perf/example.json`). For each edition it names the
executable, its folder, its `Rocksmith.ini`, its mods and its network guard. For both, it names the profile folder,
the mods' `RSMods.ini`, a `guitar-input.ini`, switches and the helper processes to count. Use test installs only: a
run writes `Rocksmith.ini`, and refuses the installed game's folder.

What is the same in every run, in both editions:

- **The Mac**: on mains power, Low Power Mode off, no heat limit, a load under 3, no other game and no build, and the
  built-in screen as the main display.
  - A run refuses otherwise. `--force` runs anyway, and says so in its result.
  - It waits between runs until the load is down.
  - Leave the Mac alone during a run. The game pauses when another app takes the focus (`menu: LearnASong_Pause`).
    The report leaves such a run out. It also leaves out a run during which other processes took more than three
    cores' worth of load.
- **The settings file**: full screen at the screen's size in points; `VisualQuality=2` (High) with post effects,
  shadows, the high-res scope, depth of field and per-pixel lighting on; `MsaaSamples=4`; `LatencyBuffer=1`;
  `EnableMicrophone=0`. Full screen is `Fullscreen=2` in this edition's file, and `1` in Learn & Play's.
- **The switches**: a clean environment with `RS_METAL_MSAA=4`, `RS_METAL_ANISO=16`, `RS_METAL_UPSCALE=1`,
  `RS_MODS_LOG=1`, and what `CONFIG` adds. `RS_NETGUARD` and `RS_STEAM_KEEP_CREDENTIALS` are refused. No key is sent
  before the guard's log says `mode=block`.
- **The profile**: a copy of one folder for every run, so each starts from the same progress.
  - Its settings are made once, with `--profile-keys`: the keys from the main menu, then out to the title, which saves
    it. `OUT/<edition>-profile/steam` is then the next `"profile"`.
  - `bench` sets INPUT to DIRECT CONNECT (Ctrl, Down, Right four times). It turns Venue Mode on: Space for Tools, Down
    three times to OPTIONS, Return, Down three times to ADV DISPLAY SETTINGS, Return, Down three times to VENUE MODE.
    Return opens it, and Return ticks it.
  - Such a setting is a tick box that Return turns over. So start from a profile where it is off, and look at the
    run's snapshots. A menu keeps its cursor, so visit each once.
  - The other two settings that count: Tools, DIFFICULTY SETTINGS, OVERRIDE TO MAX; and OPTIONS, PLAY SETTINGS,
    MASTER MODE.
- **The mods**: the same libraries and the same `RSMods.ini` for both. The report lists what differed.
- **The song**: Cherub Rock, by the search. That is `/` here (Shift in Learn & Play), then `cher`, and Down until the
  log says `song: CherubRock`. Then Play Song, Skip Tuner and its "continue".
  - The window is 150 s, from 45 s after `menu: LearnASong_Game`.
  - Cherub Rock is DLC in this edition: its archive has to be in the test home's `dlc/`.
  - With a few thousand archives there, the mounting takes 5 to 8 s after the main menu comes up, and a key during it
    can be lost. So a key there is pressed again until the screen changes.

What is measured over the window goes into `OUT/<edition>-<n>/result.json`, with what the run was: the commit, the
executable's and the mods' hashes, the settings and the display. The measures:

- when frames went on the screen: `RS_GL_FRAMETIMES`' `P` events, from Metal. That gives intervals, late frames, and
  refreshes without a new frame;
- when the game handed them over (`F`): rate, median, p95, p99 and worst. This moves with the game's work, and isn't
  what is seen;
- this edition's game frame;
- a command buffer's time on the GPU (`U`);
- the CPU of the game, of each thread (`libproc`, no sampler) and of the helpers;
- the memory footprint and its growth;
- the GPU's utilisation (`ioreg`, the whole system's).

At a fixed frame rate, the GPU's utilisation and start-to-end time aren't its work: it slows its clock to fill the
refresh. To see what it can do, run with `"RS_FPS": "300"` in `CONFIG`'s `env`, one run at a time, on a cool Mac.
This has been measured in the Mac edition so far; Learn & Play reads the switch too.

A `--trace` run records a Time Profiler trace (`xcrun xctrace`) from the settle on. `profile.py` adds it up by thread
and function. It gives no numbers, as the sampler slows the game.

Results are in [PERFORMANCE.md](PERFORMANCE.md). Not looked at yet: that the venue shows with no guitar played, and a
run on an external display.

### Long runs

`tools/perf/soak.py CONFIG OUT mac|lp MINUTES guitar|bass` plays Nonstop Play for that long and samples the game, for
leaks and for what changes over time. `tools/perf/soak_report.py OUT/EDITION` says what the run shows
([PERFORMANCE.md](details/PERFORMANCE.md#a-long-run)). It takes a measured run's `CONFIG`, makes the same checks first,
and has the same rule: leave the Mac alone, as the game pauses when another app takes the focus.

- **The way in**, from the main menu: Down three times and Return. That is NONSTOP PLAY, the fourth entry; the mods
  log `menu: NonStopPlay_Main`.
  - The page's rows, by Down: START NONSTOP PLAY, SONG LIST EDITOR, PLAY TIME (60 MINUTES), SONG LIST (ALL SONGS),
    TUNING (E STANDARD), PLAY ORDER (SHUFFLE), ARRANGEMENTS (LEAD + RHYTHM).
  - Left and Right change a row. The set list is built again after each change ("Building Set List...", a few
    seconds). With 147 archives, 178 songs and 303 arrangements become 233 and 479 at ANY TUNING.
  - TUNING's first value, one Left from E STANDARD, is ANY TUNING.
  - ARRANGEMENTS on a guitar path: LEAD, RHYTHM, LEAD + RHYTHM, LEAD + ALT LEAD, RHYTHM + ALT RHYTHM,
    LEAD + RHYTHM + ALT. On the bass path: BASS and BASS + ALT BASS.
  - The path is Path/Input's first row (Ctrl on the main menu, `menu: MissionMenu`). Right to its last value is BASS
    GUITAR. Esc goes back.
- **Playing**: Return on START shows the set list (`NonStopPlay_Hub`, which goes on by itself). Then comes the first
  song's tuner (`NonStopPlay_PreSongTuner`: `fwddelete`, Return, as for a song), then `NonStopPlay_Game`.
  - Every song after it brings the set list and its tuner again.
  - A mission that completes shows MISSION COMPLETE! (`MissionInformationDialog`) between two songs, and waits for
    Return.
  - A new profile has the page at its defaults each time.
- **What is sampled**:
  - every 5 s: the CPU, footprint, RSS, GPU, threads and screen;
  - every minute: the open files (the song archives by name);
  - at 1 minute, every 10 minutes and at the end: `vmmap --summary` and `footprint`;
  - at 1 minute and at the end: `leaks`.

  Those tools stop the game for a second or two (`leaks` for five). The report tells such frames apart from a screen
  change's and from ones inside a song.

  `SOAK_ENV="MallocStackLogging=1" SOAK_TOOLS=heap,mh` adds the allocations' stacks. `leaks` then names each leak's
  stack. `heap-*.txt` has the blocks by class, and `mh-*.txt` the live blocks by stack, to compare between the first
  minute and the end.
- **Run**: thirty minutes of each edition, on a copy of a 2,326-archive library (the test home's `dlc` replaced for
  the run). After each edition's leak fix (this edition's is the FFT setups,
  [PERFORMANCE.md](details/PERFORMANCE.md#a-long-run)): ten minutes of Learn & Play and nine of this edition, with the
  stacks, on the test home's own 147 archives.

### Shaders of a run

- `RS_GL_DUMP_SHADERS=DIR` writes the GLSL a run links.
- `RS_MSL_LOG=1` logs each program translated at run time because the corpus doesn't have it.
- `RS_METAL_CACHE_STATS=1` prints the compile times at exit.

With Metal, pipelines are built the first time they are used. So the first play of a song, venue or mode after an
install has a few 0.3-0.8 s stalls. Measure frame times on a second play. For a first play with no shader cache that
leaves the user's alone, see [Learn & Play's notes](../windows/TESTING.md#shaders-of-a-run).

### By hand and with computer use

- **By hand**: menus, a song, Session Mode, lessons, Guitarcade, full screen and back, and quitting, on both
  renderers. The keys are in [INSTALL.md](INSTALL.md#playing).
- **The full-screen keys**, without a person: System Events brings the game to the front and types the key. The
  window's frame says what happened. Use `osascript -e 'tell application "System Events" to keystroke "f" using
  {control down, command down}'`, then `get {position, size} of window 1` of the process `Rocksmith2014`. At the
  title, each of Control-Command-F and Shift-Command-F goes from the screen's size to a 1280x720 window and back.
- **An interface's channel and gain**: set `RS_AUDIO_LOG=1`, with a `guitar-input.ini` (`RS_AUDIO_INPUT_FILE` for a
  test one). Set INPUT to DIRECT CONNECT, pick the interface from the list, calibrate, then play.
  - The log has `listening to channel N of M` for each entry taken, and `input level:` for each level set. It has a
    peak every five seconds while the game listens.
  - If only a device's first channel is heard, its I/O isn't started ([DESIGN.md](DESIGN.md#audio)).
  - An aggregate device (Audio MIDI Setup) makes one device of many channels from what is connected.
  - The choice must come back after the game's own Exit and a new start.
- **Two players**, with `RS_MODS_PLAYERS=2`:
  1. Load the second profile on its own. Take a channel for it on Path/Input (`HX Stomp channel 6`, say), and leave
     by the menus so it is saved.
  2. Do the same for the first profile, on another channel.
  3. MULTIPLAYER, Return on any notice, Return on the second profile, Return on CONTINUE, a mode and a song, then Play
     Song. That gives a split-screen song with each player on their channel.

  - By keys: from LEARN A SONG on the main menu, Down six times and Return is MULTIPLAYER. Return takes the second
    profile on SELECT A PROFILE. The options come up with the focus on CONTINUE; Up goes through SWAP CABLE ASSIGNMENT
    and Player 2's rows. With Players at its default, 4: [the options](#three-and-four-players-the-options).
  - For a screenshot by window number, the game's window is at layer 25, not 0.
  - SWAP CABLE ASSIGNMENT is lit with both on Direct Connect, and swaps the channels.
  - A second player with no input stops the song at "It sounds like Player 2's cable is unplugged".
  - With `RS_MODS_LOG=1`, the log has `[rs-mods] player 2 on "NAME"` when the fix gives Player 2's saved input its
    slot.
  - Not played since that fix became one source with Learn & Play ([PLAN.md](PLAN.md#open-issues)).
- **Three and four players**: [the options](#three-and-four-players-the-options),
  [a song](#three-and-four-players-in-a-song) and [the view](#the-view-of-highways-side-by-side), below.
- **Fallback**: make two forced kills (`kill -9`) of Metal starts in a row.
  - The next start must use OpenGL, and write `opengl` into `renderer` and `renderer-fallback.txt`.
  - A clean quit removes `metal-session`.
  - To take a test install back, write `metal` into its `renderer` and delete `renderer-fallback.txt`.
- **Full screen on a second display**: the title is enough.
  1. Move the window with System Events (`set position of window 1` of the process with the game's pid).
  2. Bring the game in front (`set frontmost`).
  3. Send `keystroke "f" using {command down, shift down}`. Computer use's background drag and keys don't reach the
     game.
  4. Read the window's frame from `CGWindowListCopyWindowInfo`, and the render size from a snapshot.

  Full screen is the display's frame at window level 25, and a snapshot of the display's size. With another app in
  front, the window hides and keeps that frame. Shift-Command-F again gives a 1280x720 window on the same display.
- **The output device**: change the default output in Sound settings during a song. The sound moves, and the log has
  `audio: the default output is now ...`. Unplugging the output device moves the output to another. Plugging it back
  in reopens the input only.

#### Three and four players: the options

New in 1.24.0. How it works: [DESIGN.md](DESIGN.md#a-third-and-a-fourth-player). For four channels to choose from:
`RS_AUDIO_FAKE_INPUT=tone:40,tone:45,tone:50,tone:55`.

**The start.** With Players at its default, 4, and `RS_MODS_LOG=1`, the log has:

- at the start, `[rc] edits four_players: on (N)` (N the group's edits, 73 now) and `[rs-mods] players: 4 profiles`.
- half a second into the run, with `RS_MODS_PLAYER3_PROFILE=NAME` (a profile's name),
  `[rs-mods] player 3 profile: "NAME" (read)`.

The overlay has to be made for the setting. The launcher does it at the first start after the setting changed. Without
the launcher: `python3 tools/play-native/cache_overlay.py make GAME`.

**The first page.** MULTIPLAYER comes to the options without SELECT A PROFILE, when a saved profile is free for Player 2
and at most 16 are saved. Otherwise that screen comes first.

- The rows are in the order they are drawn. From the top, INPUT of Player 1, Down six times is Player 2's PROFILE, seven
  its INPUT and eight its PATH.
- Right on PROFILE takes the next name. After a rest of a second or two the log has
  `[rs-mods] player 2 profile: NAME, signing in`, and then `[rs-mods] player 2 profile: NAME`. Until then CONTINUE does
  nothing.
- A change of an input is in the log as `[rs-mods] player 2 input: Direct Connect, NAME`, or `Microphone, NAME` for the
  places after those. It is saved with the profile, so a run that changes a test profile's input has to put it back.

**The second page.** Return on CONTINUE shows PLAYER 3 and PLAYER 4, with the focus on CONTINUE again.

- Up twice is PLAYER 4's OVERRIDE TO MAX, six times its PATH, seven its INPUT, eight its PROFILE, and nine Player 3's
  OVERRIDE TO MAX. A player's seven rows are seven presses apart. Left and Right change a row.
- Right on INPUT takes the next input no other player has, with `[rs-mods] player 4 on "NAME" (slot N, input 8)` in the
  log.
- Right on PROFILE takes the next saved profile, with `[rs-mods] player 4 profile: "NAME" (read)` and
  `[rs-mods] players: 4 playing` in the log.
- Left to "-" takes the player out, and Player 4 with Player 3. Their input is then free for the others.
- Return on its CONTINUE goes on to the Multiplayer menu.

To see an input freed and taken (run 2026-12-21), with four on the test input's channels 1 to 4:

1. Left on Player 4's PROFILE (once, as the names the others have are passed over), until the log has
   `player 4 profile: none` and `players: 3 playing`.
2. Right on Player 3's INPUT gives `player 3 on "… channel 4" (slot 3, input 6)`.
3. Right on Player 4's PROFILE brings them back, with
   `player 4 has no input: "… channel 4" is another player's (input 6)`.
4. Left on their INPUT takes channel 3.
5. With a chord on channels 1 and 4 alone, the song's notes are then hit by players 1 and 3.

**What is kept.** What is chosen there is back in the next run: who plays on which input from `players.txt` in the home,
the rows from the profile.

- The profile is written at CONTINUE: `[rs-mods] player 4 profile: "NAME" written (the game saved its players)`.
  Before the first of a run, `[rs-mods] players: ID_PRFLDB kept as ID_PRFLDB.before-players before it is written`. The
  saves' copies `ID_PRFLDB` and `ID_PRFLDB.before-players` are under the home's `steam/<account>/221680/remote`.
- A run that changes a test profile's rows has to put the file back from the `.before-players` copy.
- For a run with nothing chosen, delete `players.txt`. `RS_MODS_PLAYER3_PROFILE` and the like win over it.

**Scripted runs.**

- A run's screenshots, taken every two seconds with a capture in between, fall behind by about a second in ten.
- Keys sent before the title takes them run ahead. Return and six Downs meant for the main menu then land on the profile
  list's New profile, which answers "Unable to create profile" (Return, and the title is back). Look at the screen after
  the title's Return.
- CONTINUE saves both players' profiles, Player 2's last, and the profile lists show the last saved first. So after a
  Multiplayer run the first profile of the list is Player 2's, and a run that takes the first one then plays with it. To
  put a profile first again, enter it and go through Path/Input (Control on the main menu, then Escape), which saves it.
  Entering it alone does not.

**The players' INPUT, end to end**, with four entries in `RS_AUDIO_FAKE_INPUT` and players 1 to 4 on channels 1 to 4:

1. On each player's INPUT, Left until the log has nothing new, then Right the same way. The log names every choice in
   order (`player 2 input: …`, `player 3 on "…"`): each input as Direct Connect, then each again as a microphone, and
   none that another player has.
2. With Player 1 on Direct Connect and the others on a microphone, CONTINUE on both pages writes `InputMode` and
   `MicrophoneDefaultInput` to the profiles of players 2 to 4.
3. Player 4's PROFILE to "-", Escape, and Player 2's PROFILE to the one Player 4 had. Player 2's INPUT is that profile's
   microphone at once.

Run on 2026-12-22, with the Mac's own microphone for Player 4 (its sound on the meter), and a song with the four in
between. Not run: Real Tone Cables all taken, a saved input that is another player's or isn't there (the hook tests have
them), and notes played to a microphone.

#### Three and four players in a song

New in 1.24.0. It needs:

- the overlay made with the switch. It writes `Update/game_split.psarc` too. Without that file the log has
  `songs are for two`.
- a profile and an input for each player on [the options](#three-and-four-players-the-options).

Then Play a Song:

1. **The song's page** has OTHER ARRANGEMENTS for each player, with the one each will get in its words. For players 3
   and 4 its list opens on that one. A choice is in the log as
   `[rs-mods] player 3 arrangement chosen: N of the song's`.
2. **The tuner** comes twice. Use Skip Tuner (forward delete) in each. At its right, each turn has its own pair's
   tunings, and with three the second turn has one. A song whose arrangements differ shows it, as Now's Lead and
   Rhythm in Drop D and Bass in D standard (players 3 and 4 on Rhythm and Bass).
3. **The song** starts with a highway for each. The pause menu, its way out and a quit work as with two.

The log has:

- `[rs-mods] players: a song for 4, 2 of 2 parts made` (for 3, 1 of 1).
- `[rs-mods] player 3 tone: on` at the start, and at each change of tone that is in their arrangement.
- `[rs-mods] player N notes: X hit, Y missed` for every player, when the song is left or over.

What to run for each part:

- **The notes**: a file an input in `RS_AUDIO_FAKE_INPUT`, with a chord the song has all through (an E5 for a lead or
  rhythm path tuned to E), and silence for one of the others. Only the players with the chord have hits.
- **The tones**: files that take turns, each with a note of its own, and the pause menu, where the song is silent. At
  the output is the one note whose turn it is.
- **The look**: several fresh starts, as it goes by what has loaded first. The dots on each fretboard have their colors,
  and the arrows at a wrong fret are yellow (gray is the engine's stand-in for a missing shader).
- **The renderer**: look in the log for `[rsp] renderer: metal` before judging a picture or a cost. Two runs that ended
  badly leave the next ones on OpenGL.
- **A Disconnected Player 2**: Player 2's INPUT on Disconnected (Right on the row until the log has
  `player 2 input: mode 2 (Disconnected)`), and a third player with no input.
  - The song's page has no Disconnected Mode text.
  - The tuner comes once, with Player 1's half alone (`[rs-mods] player 2: Disconnected, no tuner`; Skip Tuner and
    Return as ever).
  - In the song, Esc brings the pause menu (`LearnASong_Pause`). A run for this presses Esc in the song: no key was
    taken there before the tuner's stage was let onto the screen.

**The results.** Played to its end, the song comes to the results of players 1 and 2 (`LearnASong_SongReview`). They
go on by themselves after some 20 seconds, or at Return. Then come those of 3 and 4 (`LearnASong_SongReview34`), with
`[rs-mods] player 3 results: mastery …` in the log.

- `players.txt` then has a line for the arrangement under each of their profiles: `<32 letters and digits>=` and six
  numbers. They are the best, the best before, the last, the last before, one the game never set in these runs, and the
  times played.
- The next run's log has `[rs-mods] player 3 mastery, as last time: best …` as the song begins, and that best as
  `before` in the results' line.
- A scripted run that deletes `players.txt` first starts from the profiles'.

**The pause menu.** Learn a Song's has RESUME, RESTART, TUNER, MIXER, CHORDS and EXIT.

- **Its tuner** is `LearnASong_PauseTunerMP`. With three or four, both pairs' headstocks are whole there, and with three
  the second turn's lower half is empty.
- **The small tuners** are at its bottom left, one for each player, Player 1's at the top. The log has
  `[rs-mods] player 3: a small tuner in the pause menu` each time the menu is made (and Player 4's). To see that each
  listens to its own input, use `RS_AUDIO_FAKE_INPUT=tone:40,tone:45,tone:50,tone:55`: they read E, A, D and G.
- **The names**: over the highways, each player at the top right of their own part of the screen, with the icon of their
  path and input. The log has `[rs-mods] players: the pause menu names the 4 players by their highways` (or 3).
  - Its TUNER (Up eight times, Down twice, Return) has the pair's two names where the game puts them. Esc back to the
    menu names all of them again.

**Calibrate for players 3 and 4**, run with four on 2026-12-20. In the tuner's second turn (before a song, or the pause
menu's: TUNER, Return), Return is Calibrate. It opens `CalibrationMeter_MP` with their names.

- The log has `[rs-mods] players: the calibration is for players 3 and 4` (with three, `player 3`, and the lower meter
  has no name).
- Esc leaves it, at times only after a few seconds. The tuner comes back for players 1 and 2 and goes on at once to
  players 3 and 4 (`players: back from the calibration of players 3 and 4, to their turn`). There Skip Tuner and
  Return go on as before.
- On the test input, the meters move with its tones. The calibration itself waits for strings that are muted and then
  played, which its `calibrate` signal does (`RS_AUDIO_FAKE_INPUT=…,…,calibrate,calibrate`).
  - Channels 3 and 4's levels are set together (`[rs-audio] input level: …`), then "MUTE THE STRINGS".
  - The page closes by itself in under 30 s (`players: the calibration of players 3 and 4 has ended`), back to their
    turn. Then comes the song.

**Nonstop Play** is the Multiplayer menu's second entry.

1. START is at the top of `NonStopPlay_Main`. `NonStopPlay_Hub` counts 7 seconds down.
2. `NonStopPlay_PreSongTunerMP` takes Skip Tuner, and Return on its warning. Then comes `NonStopPlay_Game`.
3. Escape there has SKIP, RESUME, RESTART, TUNER, MIXER, CHORDS and EXIT, which returns to `MP_Main`. Escape from
   `MP_Main` is the second options page again (`MP_Options34`).
4. After a song, also a skipped one, `NonStopPlay_Hub` has the played song at the left with the players' numbers in
   turn, some two seconds each with four. A picture a second shows them all. The log has
   `[rs-mods] player N between songs: mastery …` for each.

For a path changed between two sessions (run 2026-12-21): PLAY ORDER is five Down from START, and one Right from
SHUFFLE is TITLE. That order starts with the same song each time, and is kept for the next session.

- The log has `players: Nonstop Play's song, N arrangements; player 3's …, player 4's …` as each song is chosen.
- With Player 3 from Lead to Bass between the two, the second session's first song has another arrangement for them, and
  the same one for Player 4.

#### The view of highways side by side

The optimized view logs `[rs-mods] player N view: optimized, about fret …` once a song. With
`RS_MODS_PLAYERS_VIEW=normal`, the start logs that they have the game's own view.

- **A song that goes along the whole neck**: type `bodom` in the song list's search (Are You Dead Yet?). Its lead goes
  from the first frets to the 23rd and back within its first two minutes. Take pictures of it every few seconds with
  four. In the optimized view they show:
  - each quarter filled from under the phrases' bar (the lower two from under the lyrics) to the frets' numbers.
  - by the nut, a chord's name whole at its left. Up the neck, the frets to the 24th.
  - no highway slanting across its quarter.
  - in the log, `8.3 frets by the nut across` for players 3 and 4, and 9.5 for 1 and 2.
- **A left-handed Player 3 or 4** without the options page: put `LeftHandGuitar=1` under the profile's `[NAME]` in
  `players.txt` before the start. The log then has `player 4 options, as last time: LeftHandGuitar 1`. The line goes
  from the file once the profile is written.

**The camera check on Metal.** Leave Players at its default, and use the four-player overlay in the test copy.

1. From CONTINUE, Up eight times to Player 2's PROFILE, Right, wait for the sign-in, Down eight times, Return.
2. Use Bass, Lead, Rhythm and Bass in that order, all at maximum difficulty.
3. With the last two Disconnected, Return on their CONTINUE, Return on PLAY A SONG, `/`, type `bodom`, Down, Return.
   Wait for the arrangements, Return, then forward delete and Return at the one tuner.
4. Check the log for `a song for 4` and four optimized views.
5. Compare pictures a second apart in the opening minute, especially Player 3's jumps between the first few frets and
   21-24. The strings should stay level, the view open for both positions, and the fret numbers keep their proportions
   as the view closes again.

The hook tests play jumps both ways at 30, 60 and 120 fps. Two more checks:

- With the same four paths, Ghost's Marks of the Evil One (`marks` in the search). Check the first-fret E♭5 chord
  label on Lead and Rhythm, and the quick trip to fret 12 and back in the first minute.
- In Are You Dead Yet? with the first two paths swapped, the third player's E♭5 and B♭5 names at fret 3, on the
  repeated slide in the opening minute.

To switch songs: Esc and Down to EXIT (four times from RESUME with Bass first, five with Lead first), Return, then Esc
on the song's page. In these runs the search was clear, so `/` and the next search term were enough.

#### Mods on the highway

How the calls of [docs/MODS.md](../MODS.md) are checked in the game. A stand-in can't show that a name in the tables is
the right one, so a change to one of these names needs such a run.

- Use a throwaway mod that takes one call after another by the song's time, for about seven seconds each, and logs what
  it counted: notes asked for, places, judged, levels. Take a picture about two seconds into each. Notes made before a
  change may still have the old look.
- [The sample mods](../../tools/mods/samples/README.md) each show one of the calls.
- Play one song to its end, or `rc_game_seek` close to it, with a mod that alters it. The song's page has to show the
  mastery it had before. With no mod it changes.
- A highway call that is asked for but never made shows in the log as a count of 0, and nothing else says so.
- An arrangement the game keeps locked can be chosen. At PLAY the game then has a page of its own (Uplay), and Return
  goes back to the song's page.
- For an edit of an archive, change the colours of a song's cover (`gfxassets/album_art/album_*_256.dds`): the song's page
  shows it.

### iPhone and iPad

Experimental, not released. `ios/check.sh` (`ios.compile`) builds both editions' apps for both SDKs, and checks the
native code for network imports, without game files. Everything below needs a device or the simulator, and the
game's files. Learn & Play's counterpart: [its notes](../windows/TESTING.md#iphone-and-ipad).

- **In the simulator** ([ios/README.md](../../ios/README.md#the-mac-game)):
  - The environment goes in as `SIMCTL_CHILD_` variables: `SIMCTL_CHILD_RS_AUDIO_FAKE_INPUT=calibrate
    SIMCTL_CHILD_RS_AUDIO_LOG=1 xcrun simctl launch --console-pty --terminate-running-process booted <bundle id>`. The
    log is on the console.
  - Only the Mac's hardware keys reach the game. Taps on the key bar don't land: the simulator stays upright while the
    app draws across it. A space typed as text arrives as a paste, which the game doesn't take.
  - Return on the title, the profile, LEARN A SONG, a song and Play Song comes to the song's tuner. Return there is
    Calibrate.
  - With `tone:40`, the tuner takes the E and goes on to the A string.
  - With `calibrate`, the level is set down a few steps (`input level: 0x3fff00 to 0.3272, gain -1.8 dB`), and it
    comes back to the tuner.
  - In the simulator, the input queue drops a stale slot at nearly every read
    (`input queue: dropped 1 stale slot(s) of 4 (limit 3)`). A Mac run never logs that. The tuner and the calibration
    work with it. An iPad Air logs it once or twice in a song, so it is the simulator's.
- **On a device**:
  - `ios/deploy_mac.sh device install files` deploys the game's own songs; `RS_IOS_DLC=1` adds `dlc/`.
  - `ios/deploy_mac.sh device launch` starts it. Its console is the log; `logs/last-run.log` is written only without
    one. It stops following the app when the app goes to the background.
  - A switch for the next start (`RS_LATENCY_BUFFER=N`, `RS_AUDIO_LOG=1`) goes in `options.env` of `RS_NATIVE_HOME`.
    It reaches the device by `files` again, in seconds once the game files are there.
  - `netguard.log`: `xcrun devicectl device copy from --device NAME --domain-type appDataContainer
    --domain-identifier <bundle id> --source Documents/logs/netguard.log --destination .`.
  - With more than one device paired, name it (`RS_IOS_DEVICE=<identifier>`, from `xcrun devicectl list devices`).
    The first one listed is the default. A locked one refuses the install ("the device has not been unlocked
    recently").
  - The interruptions to try: Siri mid-song (the side button held) and the home gesture.
- **By touch**, on an iPad Air, with a person at the device. The console's `rs: menu:` line names each screen.
  1. Tap the title or ENTER (TitleScreen).
  2. Tap the profile (ProfileSelect), then ENTER on the notice (SelectionListDialog).
  3. LEARN A SONG (MainMenu).
  4. A song (LearnASong_Songs). The key bar's `/` opens the search, and KEYBOARD types into it. Two fingers up or down
     scroll.
  5. Play Song (LearnASong_SongOptions).
  6. DELETE on the key bar skips the tuner (LearnASong_PreSongTuner). Then ENTER on "Yes, continue without tuning"
     (SelectionListDialog).
  7. The song (LearnASong_Game) logs `(the key bar hides)`, and the bar is gone.

  - A two-finger tap is the pause menu (LearnASong_Pause), and the bar comes back. EXIT on it goes to the song's page.
    ESC, or a two-finger tap, goes back to the song list and the main menu.
  - CTRL on the key bar is Path/Input.
  - The picture is 16:9, with bars above and below. The title's logo is the Mac's shape.
- **Songs** (on the iPad Air, deployed without `dlc/`): the game starts with its own songs. With `RS_MODS_LOG=1`, the
  log's `[rs-mods] DLC: N archives mounted` counts what `game/dlc` gave it.
  - A switch for one launch, without `options.env`: `DEVICECTL_CHILD_RS_MODS_LOG=1 xcrun devicectl device process
    launch --device ID --terminate-existing --console <bundle id>`.
  - The Finder's view of the device (its Files tab) takes a file only at the app's top level. Drop the song there.
    Then in the Files app on the device, long-press it > Move > game > dlc. Start the game again, or press ENUMERATE
    in the main menu. The song is in LEARN A SONG's list and plays.
  - The song folder: AirDrop a song to the device, and save it to Files in a folder of its own (not "open with" the
    app). Then the key bar's MORE > Choose Song Folder…, and that folder (`rs: song folder NAME: 1 songs, 1 copied`).
    Then ENUMERATE. The song is listed from `dlc/ios-import`, and plays.
  - `xcrun devicectl device info files … --subdirectory Documents/game/dlc` lists the device's songs. Before and after
    a `files` deploy, the list was the same.
  - Before the runtime's case lookup (iOS only, `rc_file.c`), the game found neither `dlc/` nor the menu overlay. The
    Mac game lowercases its paths.
- **The cable while the game runs** (the iPad Air, the Real Tone Cable, `RS_AUDIO_LOG=1`):
  - Start without it. The log says `the guitar input is "iPad Microphone"`.
  - Plug it in at the main menu. The log has `input "Rocksmith USB Guitar Adapter" asked for`, then
    `Found Rocksmith Cable` 2 to 3 seconds after the plug, and the guitar is heard.
  - Pulled out in a song, the game pauses with its own message. Plugged in again, the song goes on with its notes
    detected.
  - Then the same with the app in the background: plugged in there, then pulled and plugged in again there. iOS says
    nothing of the second. The log has `nothing from the guitar input since the background: started again`.
  - To check that the cable doesn't keep the microphone's level: with a calibration run before
    (`input-level-calibrated`), set `RS_AUDIO_INPUT_GAIN_DB=1` at the launch. With nothing set, the cable has no level
    of ours. Start without the cable, and load a profile (`input level: ... gain 12.1 dB`). Plug the cable in and strum.
    Its `peak` lines were 11 to 12 dB below those of a build that kept the level.
- **Not yet tried**: a USB interface plugged in while the game runs; an iPhone; an iPad mini; an iPad's trackpad or
  mouse; a FaceTime call mid-song (Siri stood in); Session Mode's and the Guitarcade's playing screens (their menu
  names aren't logged yet); a game controller.

### The capture VM

Not applicable: the Mac edition's game isn't packed. See
[Learn & Play's notes](../windows/TESTING.md#the-capture-vm).

## Diagnostics

Logs are in `<home>/logs/`: `last-run.log`, `previous-run.log`, `netguard.log` and `seed.log`. Set switches for the
launcher with `launchctl setenv` ([INSTALL.md](INSTALL.md#settings-and-switches)). The four logs (`RS_MODS_LOG`,
`RS_AUDIO_LOG`, `RS_STEAM_LOG`, `RS_FILE_LOG`) are also in the installer's Settings and switches…, under Advanced. All
are off unless set.

| Switch | What |
|---|---|
| `RS_MODS_LOG=1` | What the built-in fixes apply, and the DLC mounting's end (archives, frames, time), in lines that start `[rs-mods] ` |
| `RS_AUDIO_LOG=1` | Device buffers, the real-time thread, dropped input, each level set, and each input's channel, with its peak and clips every few seconds |
| `RS_STEAM_LOG=1` | The offline Steam layer's calls (`[steam-shim]`) |
| `RS_FILE_LOG=1` | Each open a mod's file provider served, and each folder listing it added names to (`[rc] file:`) |
| `RS_MODS_TIME=1` | How long each mod's hooks took, in lines that start `[rc] mod time:` |
| `RC_HOOK_TRACE=NAME,NAME` | The raw calls of those hook points, the first 8 of each, refused ones too |
| `RS_NETGUARD_BT=1` | The backtrace of each call the network guard refuses, in `netguard.log` |
| `RS_GL_LOG`, `RS_GL_CHECK`, `RS_GL_STATS`, `RS_GL_VERBOSE=1` | GL calls; errors after each call; counts; the load and every first error |
| `RS_METAL_PKEY_CHECK=1` | Every draw that keeps its pipeline key builds it too. When they differ: `pipeline key check: the kept key is stale`, and the built one is used. A count every 100,000 draws |
| `RS_GL_TRACE_DIR=DIR`, `RS_GL_TRACE_START=S`, `RS_GL_TRACE_KEY=1\|PATH`, `RS_GL_TRACE_FRAMES=N` | A trace of N frames (default 30): from the second frame, S seconds after the first, or when `DIR/go` or PATH appears |
| `RS_MSL_LOG=1`, `RS_MTL_DUMP_MSL`, `RS_METAL_CACHE_STATS=1` | Shaders translated at run time; the MSL of slow compiles; the compile times at exit |
| `RS_GL_DUMP_SHADERS=DIR` | The GLSL the game compiles |
| `RS_CG_LOG=1`, `RS_BINK_DEBUG=1` | The Cg shim's and the Bink shim's own logs |
| `RS_GL_TEX_LOG=FILE` | Metal: each new texture content with its hash, RSMods' checksum, size and format. In `FILE.draws`, each kind of draw: program, mode, count, vertex stride, and the textures of units 0-3 |
| `RS_GL_TEX_DUMP=DIR` | Metal: each new texture content saved to DIR |
| `RS_GL_TEX_MARK=HASH,HASH` | Metal: textures of those hashes drawn as solid magenta, to see what uses them |
| `RS_GL_SNAPSHOT_DIR=DIR`, `RS_GL_SNAPSHOT_SECS=N` | A PNG of the frame every N seconds |
| `RS_GL_FRAMETIMES=FILE` | Frame times, an event a line. Among them: a frame handed over (`F`), the game's frame (`G`), and on Metal a frame on the screen (`P`) and a command buffer on the GPU (`U`) |
| `RS_METAL_PASS_TIMES=FILE` | Metal: the GPU's time in each render pass of a frame, by its place in the frame, from every eighth frame. With the present, and "between" for the upscaler or the downscale. The file is rewritten about every 8 s. Read the shares: at a fixed frame rate, the GPU's clock follows the load |
| `RS_METAL_MSAA=1\|2\|4\|8`, `RS_METAL_ANISO=1-16` | MSAA on the game's screen-sized targets with depth (1 is off); the least anisotropy of mipmapped textures (1: the game's) |
| `RS_METAL_UPSCALE=0`, `RS_METAL_COLORS=vivid` | No MetalFX upscaling on a Retina screen (when it runs, the log has `upscaling WxH to WxH with MetalFX`); the layer left untagged (not sRGB) |
| `RS_METAL_SCALE=N` | The game at N% of its size (50-200), scaled up or down. The log has `Metal drawable WxH (points at N%)`, and `render scale` with the engine's size. Above the screen's pixels: `downscaling WxH to WxH at present` |
| `RS_MODS_…=0`, `RS_MODS_BUDGET_MS=N` | One of the built-in fixes off; the DLC mounting's time per frame (0: one archive a frame). See [INSTALL.md](INSTALL.md#settings-and-switches) |
| `--renderer-check` | The renderer a start would use, without starting the game |
| `RS_RENDERER_TEST_NO_METAL=1` | Act as if Metal couldn't start |
| `RS_METAL_SAFE_LOAD=0\|1`, `RS_METAL_CORPUS_WARM=0\|1`, `RS_METAL_CORPUS_LIMIT=N` | Force safe load or the corpus warm, or warm only part of the corpus |
| `RS_METAL_CACHE=0`, `RS_MTL_COMPILE_THREADS=N` | No disk cache; the compile pool's size |
| `RS_FPS=N`, `RS_NO_VSYNC=1\|0`, `RS_NO_VSYNC_AFTER=S`, `RS_RENDER_THREAD=0` | A fixed frame rate; swap interval 0 or not, from S seconds on (default 30); the original's frame, in the display link's callback |
| `RS_LUA_TRACE=1` | Lua chunk loads, failed calls and errors |
| `RC_LOG_UNRESOLVED=1`, `RC_TRACE_INITS=1` | Every unresolved bind; each initializer, before it runs |

## Offline checks

The game must never call home.

- `game.offline.no_network` (CTest): the online stub and the crypto import no network function.
- `tools/ws8/netguard/build.sh --test` checks that the guard refuses:
  - non-local connections, a cut address too;
  - host-name lookups: `gethostbyname`, `getaddrinfo`, `getipnodebyname`;
  - reverse lookups of an address that isn't this machine's;
  - URL opens: any scheme, and the `open` command.

  Loopback, `localhost` and a plain command pass.
- In a game run, `logs/netguard.log` starts with `mode=block` and lists every refused attempt. A run from the title to
  a song should add nothing unexpected.
- The launcher refuses to start without `libnetguard.dylib`. The game's app, started directly, starts again with the
  install's guard inserted. That hasn't been run in the game yet: check `netguard.log` after opening
  `game/Rocksmith2014.app` from the Finder.
- The Steam layer runs in stub mode (`RS_STEAM_MODE=stub` in the launcher), so it never loads Valve's library. `crd`
  is never copied into `steam/`, and it is deleted from a copy before each launch.

## Release checks

A release runs only the suites and game runs its changes call for ([Making a release](../release/README.md)).

- `tools/release/scope.py` maps the files changed since the last release to editions, suites and runs.
- `tools/release/check.py` runs those suites, several at a time, with a line each.
- The suites are the ones in [Tests in the repository](#tests-in-the-repository), Learn & Play's and Linux's. A new
  suite gets a line in `scope.py`'s table, and a rule for the paths it covers.
- A change to a Mac source that the Linux program compiles as it is calls for Linux's build and run too. `check.py`
  lists them as owed ([Linux testing](../linux/TESTING.md#release-checks)).
- The tools' own test is `release.tools` (`tools/release/test_release.py`).

The Mac edition's run for a release is `tools/release/smoke.sh --mac`. It takes its route from `RS_SMOKE_MAC_CMD`: a
command that plays to the note highway and exits 0. The command gets `RS_SMOKE_OUT`, the folder for its log and
snapshots. An example is `tools/perf/run.py CONFIG "$RS_SMOKE_OUT" --editions mac --route-only`
([Measured runs](#measured-runs)). It fails when the game has ended, or has left the highway twelve seconds after it
got there. Without such a command, play to the highway by hand, and say so in the release commit.
