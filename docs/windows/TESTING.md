# Testing the Windows port

This page covers what this repository can test, how to run the tests, and how to run the game unattended and by
hand. The Mac edition's tests: [Mac testing](../mac/TESTING.md).

## Tests in the repository

None of these needs the game. The probes take Microsoft's or the game's DLLs as inputs. They are read from where
you point them, and never copied into the repository. `OUT=DIR` is a build folder outside the tree. The ctest names
are tests of the root CMake build ([Mac testing](../mac/TESTING.md#tests-in-the-repository)).

| Area | Tests | What they check |
|---|---|---|
| Installer | `python3 -m unittest discover -s win-x86/install -p 'test_*.py'` (also ctest `win-x86.install`) | The install steps, run against stand-ins the test makes (below). |
| Offline unpack | `python3 -m unittest discover -s win-x86/unpack -p 'test_*.py'` | The seed container, and the QEMU capture against a fake GDB stub. With `RS_UNPACK_EXE` and `RS_UNPACK_SEED` (and `RS_UNPACK_SHA256`), also a whole unpack, which is skipped without them. It is the release suite `lp.unpack`, not a CTest test. |
| Shader corpus sources | `python3 -m unittest discover -s win-x86/shaders -p 'test_*.py'` (also ctest `win-x86.shaders`) | `lp_shaders` on hand-assembled bytecode at odd offsets: a pair is made for its pixel shader, and a shader that isn't there is only counted. `record_programs.py` drops the run's per-shader numbers and merges the pairs into the list. The warm-up itself is `platform.warm.metal` of the [Mac tests](../mac/TESTING.md#tests-in-the-repository). |
| Game files | `python3 tools/play-native/test_gamefiles.py` (also ctest `play-native.gamefiles`) | Shared with the Mac edition. The app's own copy of the game files, for both editions, on made-up game folders. The first Rocksmith's DLC found as owned. |
| Menu overlay | `python3 tools/play-native/test_cache_overlay.py` (also ctest `play-native.cache_overlay`) | Shared with the Mac edition. The menu edits, the psarc and 7z readers and writers, and the overlay made from a cache, or left out when the cache has the entries. With a real `cache.psarc` (`RS_TEST_CACHE=<depot folder>/cache.psarc`, or the installs' copies), also the real files. |
| Players 3 and 4 in the sound banks | `python3 tools/play-native/test_bank_players.py` (also ctest `play-native.bank_players`) | Shared with the Mac edition (new in 1.24.0). What is one player's own in made-up banks, and the copies made of it. `bank_players.py` reads this game's banks (`audio/windows` of its `audio.psarc`) unchanged, and `RS_TEST_BANKS` takes a folder of them as it takes the Mac's. `play-native.cache_overlay` has this edition's overlay made with the players' banks from `audio/windows`. |
| Built-in mod settings | `python3 tools/play-native/test_settings.py` (also ctest `play-native.settings`) | Shared with the Mac edition: `settings.env`, `options.env` and the copy's `steam.env`. This app's reader (`win-x86/app/lp_settings.c`, compiled by the test) and the Mac launchers' readers read the same made-up files, and must set and log the same. The keys must be the same in both and in the installer. |
| Measuring tools | `python3 tools/perf/test_perf.py` (also ctest `perf.tools`) | Shared with the Mac edition. Frame-time statistics, the settings file's pins, and the report ([Measured runs](#measured-runs)). |
| Installer update | `tools/installer/test_update.sh` (also ctest `installer.update`) | Shared with the Mac edition. The installer app replacing itself with a signed newer release, and what it refuses ([Mac testing](../mac/TESTING.md#tests-in-the-repository)). |
| Third-party mods in the installer | `tools/installer/test_mods.sh` (also ctest `installer.mods`) | Shared with the Mac edition. The Third-party mods page's installs, updates, removals and refusals, on made-up releases ([Mac testing](../mac/TESTING.md#tests-in-the-repository)). |
| Release tools | `python3 tools/release/test_release.py` (also ctest `release.tools`) | Shared with the Mac edition. What a change calls for, and a release's edits and notes. |
| Per-game tables | `python3 tools/targets/check.py` (ctest `targets.check` runs `test_targets.py`) | Shared with the Mac edition. The names and hook points of both targets (below). |
| Hook points and mods | `make -C tools/ws7/recomp/test/hooks test OUT=DIR` (also ctest `recomp.hooks`) | Shared with the Mac edition, whose page lists the cases ([Mac testing](../mac/TESTING.md#tests-in-the-repository)). `test_hooks32`, `test_assets32` and `test_shared32` are this edition's runtime, and `test_hooks64`, `test_assets64` and `test_shared64` the Mac's. It also builds `probe_mod.dylib`, `files_mod.dylib` and `sound_list_mod.dylib` for the game runs. |
| Guitar input | ctest `audio.input` (`shims/coreaudio/test`) | Shared with the Mac edition. `guitar-input.ini` and the switches, on made-up buffers. |
| Test input | ctest `audio.fake`, `audio.fake.off`, `audio.fake.live`, `audio.fake.cables`, `audio.level`, `audio.ios.pick` (`shims/coreaudio/test`) | Shared with the Mac edition. `RS_AUDIO_FAKE_INPUT`, `RS_AUDIO_FAKE_CABLES`, the tone, WAV files, a capture's live channels, the device, and when the iOS app asks for a USB input ([Mac testing](../mac/TESTING.md#tests-in-the-repository)). |
| Kernel32 and input | `make -C win-x86/shims/tests test OUT=DIR` | The seam's waits, handles, files and input (below). |
| Audio layer | `make -C win-x86/shims/audio test OUT=DIR` (`test_audio --list` prints the endpoints the game would see) | The WASAPI and winmm faces on CoreAudio, the hook point `si_io`, and the test input (below). |
| Steam face | `make -C win-x86/shims/steam test OUT=DIR` | The guest ABI end to end (`test_steam32`): exports, interface vtables, `thiscall`, callbacks and call results. |
| Online layer | `make -C win-x86/online test OUT=DIR` | The three vtables in guest memory, with fake game functions: every replaced slot, the posted events, and a layout that doesn't match being left alone. |
| D3D9 layer | `win-x86/test/d3d9_test.sh <cmake build dir> [out dir]` (needs `cmake --build <dir> --target opengl`) | The layer's host test, on both libRSOpenGL backends. Fixed-function draws checked pixel by pixel, every stage operation, lights, fog, generated texture coordinates, the draw-time upload of dynamic buffers, the range of vertices a draw reads (the vector search against the plain one, and the ranges kept), and the wait in Present while the window is hidden. On Linux also buffers filled in one go, in part, and as the draws read them, the device passed between four threads and kept by one that ends, and anti-aliasing on, off and changed in play. |
| Native drawing | `win-x86/test/draw_compare.sh BUILD LINUX OUT [CASES [SEED]]` (on Linux) | The native drawing against the engine's own functions, translated, on made-up meshes (below). It takes an install's build of the game. |
| Window rules | `cc -I win-x86/app win-x86/test/lp_screen_test.c win-x86/app/lp_screen.c -o lp_screen_test && ./lp_screen_test` | The window mode a style or back buffer means, `RS_FULLSCREEN`, sizes on a small screen and with Retina pixels, the pointer in a letterboxed back buffer, `RS_WINDOW_ANY_SHAPE`, and the resolution a resized window asks for. |
| iOS build | `ios/check.sh` (needs Xcode's iOS SDKs; skipped without them) | The part of the iPhone and iPad build that needs no game, for the device and the simulator (below). |
| CRT | `win-x86/crt/tests/build.sh <msvcr100.dll> [<msvcp100.dll>] OUT`, then `OUT/crt_probe <msvcr100.dll> [<msvcp100.dll>] [-v] [-bench] [-times N] [-eh OUT/eh.dll]` | The translated CRT without the game, and every native override against it (below). |
| CRT pair | `win-x86/crt/tests/pair.py --own OUT`, or `pair.py lp-crt.tar.xz OUT` for Wine's; on Linux `make -C linux check-lp-crt` | (not released) Whether Linux's C runtime, this project's own, answers as Microsoft's does (below). |
| CRT maker | `python3 -m unittest discover -s win-x86/crt/wine -p 'test_*.py'` | (not released) What makes that pair, with no Wine and no compiler: the export lists, and what the translator refuses. |
| Native D3DX | `test_d3dx`, in the suite of `win-x86/shims/tests` above | Matrices, constant tables, and a compiled effect made by the test: its descriptions, what a pass sets, a preshader, and the file damaged 62,000 ways, under the address sanitizer. |
| Native D3DX against the DLL | `win-x86/d3dx/tests/compare.sh <modules folder> <build/linux> OUT [-m MATRICES] FILE...`, on Linux | The same calls to both, and every answer compared ([below](#d3dx)). |
| Native libraries | on Linux, `win-x86/test/natives_compare.sh <an install's build/lp> <build/linux> OUT [IMAGE DLLS [GAME_DIR]]` | What stands in the place of the game's own libraries against the game's code, translated, in one process (not released; below). |
| D3DX | `win-x86/d3dx/tests/build.sh <dir with the DLLs> OUT [<cmake dir>]`, then `OUT/d3dx_probe OUT [-v] [step ...]` | The translated d3dx9_42 and D3DCompiler_42: matrices, buffers, the assembler, the HLSL compiler and constant tables, image info, and an effect against the D3D9 layer. |
| Native engine code | on Linux, `win-x86/test/engine_compare.sh <an install's build/lp> <build/linux> OUT [IMAGE DLLS [ROUNDS]]` | The native forms of the engine's busiest functions against the game's own code, translated, on made-up inputs (below). |
| Bink | `win-x86/bink/tests/build.sh <bink2w32.dll> OUT <cmake dir>`, then `OUT/bink_probe OUT/in/bink2w32.dll <file.bk2>... [-n frames] [-png out.png] [-wait]` | The translated Bink on the game's Win32 seam: the header, every frame a picture, and the PCM. On Linux, where the videos are native, the two players side by side (below). |
| Pictures | on Linux, `win-x86/test/library_compare.sh pictures_compare <an install's build/lp> <build/linux> OUT [IMAGE DLLS]` | The native libpng and libjpeg-turbo against the game's own code, translated, in one process (not released; below). |

The rows marked "below" check this:

- **Installer.**
  - The stand-ins are cabinets and self-extracting exes for the redistributables, a Steam folder and its logs, and
    `file://` downloads.
  - The steps checked include the build with a fake translator and compiler, the app's copy of the game files
    (`game-copy`, `game-refresh`), the app bundle, and cleaning.
  - What a change of the runtime's headers compiles again (`TestHeaders`), with the compiler that is there: the
    library is then the one a build from nothing makes, byte for byte.
  - The committed harvester is checked against its SHA-256.
  - `LP_REDIST_REAL=1` also extracts the real DLLs from this Mac's Steam. `LP_GAME_REAL=<depot folder>` checks a real
    download.
- **Per-game tables.**
  - Every name in `mac-x64` and `win-x86`, and every hook point's prototype against the Mac's.
  - The names this edition's own code uses (`win32_overrides.c`) must be in `win-x86`, and none may be
    `unsupported` there.
  - The edits and mid points are held to what rearmed-mods' one source for both games needs (`InnerRules`, as on the
    Mac). This includes this edition's injected `Entity_SetScale` calls, in groups of their own (`seven_glow`,
    `seven_barre`).
- **Native drawing** (`win-x86/test/draw_compare.c`). It makes up meshes, shaders, passes, constants and streams in the
  engine's own layouts, and calls each function three times from the same memory: the engine's own, the native one, and
  both as `LP_NATIVE_DRAW=check` has them.
  - What each asked of Direct3D (every call, with its data), what it wrote anywhere, its answer, the stack and the
    registers have to be the same. The device is the test's own, so no picture is drawn and no graphics card is needed.
  - No draw may read a vertex that the native one left out. The test works out itself what each draw reads.
  - Some streams have no buffer yet. The engine makes it, with the test's allocator and device.
  - The made-up values have NaNs, infinities and denormals. Streams and buffers are shared, meshes come twice in a
    batch, stores are too small, and some shaders have methods of their own.
  - `ONLY=NAME` has one of the functions compared alone, and `TIME=1` says how long each takes instead.
  - It needs a translation that has these functions both ways
    (`tools/targets/names/overrides/win32.list`), so one made by this version.
- **Kernel32 and input.**
  - Waits (`test_ksync`, run again with `LP_WAKE_ALL=1`): events, mutexes, semaphores, wait-any and wait-all,
    timeouts, `PulseEvent`, an idle waiter that other objects don't wake, a wait that keeps objects whose handles are
    closed, and a short wait whose end the audio layer gives (not released). On Linux also the PC's clock set back
    during a wait and a contended critical section, which neither may last longer for (not released).
  - `CloseHandle` against the other handle calls (`test_close`, under the address sanitizer).
  - Files (`test_kfile`): paths per thread, finds, the overlay folder, moves, and a file a mod's provider serves.
  - The open-file limit from 256 (`test_nofile`, `rc_nofile.h`, shared with the Mac edition).
  - `input_sink` and `set_app_focus` (`test_input`): events held for the game thread, the Mac's values, and a pre hook
    keeping one from the game.
  - `si_io` handed on to the audio layer.
  - The digits of `%f` made two ways (`test_digits`).
  - The native strings, numbers and calendar on made-up calls whose answers are msvcr100's (`test_crt`, not released). It
    needs no DLL.
  - The heap (`test_heap`, not released): the edges of each call, every block's contents and bounds against a record, eight
    threads that free each other's blocks, and that freed memory is used again. It runs once more with `LP_HEAP=old`.
  - The host frames that `RC32_LOG_RAISE` and `LP_PROF_IMPORTS` print (`test_frames`).
  - What only a C runtime asks of kernel32 and ntdll (`test_kernel32`): locales by name, the clock, scanf's bit sets.
- **Audio layer.**
  - The faces: endpoints and names, formats, rings, exclusive event mode and trimming.
  - A shared stream filled from a thread that sleeps and looks for room, as PortAudio fills the game's, with
    `RS_AUDIO_WAKE` off and on (not released). On the Mac it prints how even the pieces came, and holds them to nothing.
  - The hook point `si_io` on the default input. Every frame a hook writes reaches the reader in order, from the
    stream's first. It is interpolated on a stream at another rate than its device. Also checked: a buffer changed in
    place, one of the hook's own, a hook keeping buffers back, and an input's `self` over a reopening.
    Its stream comes after waveIn's on the same device, whose buffer is smaller. Once, a stream got no sound after that.
  - Then `test_audio --fake` with `RS_AUDIO_FAKE_INPUT=tone:57,silence`. The test input is an endpoint per channel,
    capture only, and is found again by its id. A guitar input's stream on each channel, in real time, gets the tone
    (its peak, its zero crossings) and the silence.
- **Pictures** (not released). The program's own host part and the player's translated game, without the
  game's start. It needs a translation made with the functions' `wrap` marks (`win32.list`).
  - **`pictures_compare`**: the game's Scaleform loaders and its PNG writer on the same made-up files with the library's
    switch on the one and on the other. 1,500 PNGs and 600 JPEGs a run, one in five damaged, and 200 pictures written.
    The pixels lie against a page nothing may touch. `PICTURES_SEED=N` makes others, and `PICTURES_DAMAGED=N` gives the
    native ones N damaged copies of each. On the Bazzite PC: 15 runs, no difference that the Linux page doesn't name
    ([Linux design](../linux/DESIGN.md#libraries)); and 165,900 damaged copies with the address and undefined behaviour
    sanitizers on, with no report. PNG and JPEG files named after `DLLS` are read in the place of the made-up ones:
    25,271 PNGs and 2,035 JPEGs found on a PC, every pixel the same but in 430 JPEGs that store their colours at a lower
    resolution.
  - The runs above were made with one function of the game's JPEG decoder translated by hand. The translation has no code
    for it where it has everything in it ([PLAN.md](details/PLAN.md#open-issues)): two of three JPEGs are then read by
    the native one alone. Linux's build has the function. With that build both read all 600, and nothing differed.
- **iOS build.**
  - `ios/build_lp.sh`'s `gl`, `shims` and `runtime` steps, the app's source, and a link of all of it in which only
    the game's own symbols are missing.
  - `ios/RSReARMed.xcodeproj` against `ios/project.yml` (with XcodeGen).
  - The translation, the app's bundle and a run on a device need the game ([ios/README.md](../../ios/README.md)).
- **CRT.**
  - `crt_probe`: start-up, heap, strings, `printf`/`sscanf`, iostreams, and `DllMain` attach and detach.
  - `math_probe` (linked in) checks every native math override against the translated export: result bits, errno,
    x87 depth and return address.
  - `fmt_probe` (linked in) checks the native formatting overrides against the translated exports, byte for byte, with
    each count around the output's length.
  - `api_probe` (linked in, not released) does the same for the native strings, numbers, calendar, sorting and paths:
    100,000 made-up calls of each, the edges first, or N times as many with `-times N`. It compares the result, `errno`
    and every byte of memory. `-v` shows how many calls each one left to the CRT. The present time is compared within a
    second.
  - `heap_probe` (linked in, not released) checks the native heap functions with the translated exports: the edges, and
    blocks that one side makes and the other changes and frees, on seven threads at once.
  - `-bench` times them. The probe builds on the Mac, and on x86-64 Linux with clang.
  - The Mac's and a developer's Linux build have a translated pair, and this probe is for those. What our own pair adds
    is `pair.py`'s.
  - `-eh` checks C++ throw and catch, unwinding through inner frames, `__except`, and `setjmp` and `longjmp` on that
    CRT. It uses `test/x86/ehcases.py`, which needs clang's i386 PE target.
- **CRT pair.** `pair_probe` runs `msvcr100` and `msvcp100` on the game's Win32 seam, without the game: our own pair
  (`pair.py --own`), which needs nothing but a C compiler; Wine's (`pair.py lp-crt.tar.xz`); or Microsoft's, from a
  folder put together by hand (`pair.py --pair ms`). With the native functions on top, `file_probe` compares the native
  files with the translated ones over random calls (`FILE_ROUNDS`: how many files each of four threads opens;
  `FILE_ONE`: one file's calls, each; `FILE_BENCH=1`: times).
  - It asks for what the game imports: memory, files, texts and locales, start-up, threads, streams. `pair_cases.cpp` adds
    C++ as the game has it: exceptions, `__try`, `setjmp`, run-time types and streams, also on eight threads at once.
    `pair_cases_eh.h` has the harder part of the exceptions and casts, and 13 exceptions that end a program or nearly
    do. What the native functions make of these is compared with Microsoft's lines over Wine's pair too (not released).
  - Each line it prints is compared with `pair_answers.txt`, which was recorded once from a user's copy of Microsoft's pair.
    A line that starts with `wine:` or `ms:` is a known difference.
  - Its files have names outside ASCII too, UTF-8 and not, found with `FindFirstFileA` as the game finds its songs.
  - It runs twice, the second time with the native functions on top. They mustn't change a line, but for those where they
    answer as Microsoft's and Wine's doesn't: `ms, native:` and `wine alone:`.
  - `start_probe` (linked in, not released) asks the native start-up functions and the translated ones the same: 241,000
    answers beside Microsoft's pair, 179,000 beside Wine's. Locks and exit lists go back and forth between the two, and
    1,600 threads may leave no more than 64 KB in the heap.
  - The seam must have every import that the pair uses, and a runtime error must get its message box.
  - The C++ cases need clang, `lld-link` and capstone. Without them that half is left out, and the test says so.
  - `left_probe` (linked in, not released) is for what the native functions leave to the pair: `OUT/pair_probe CRT -left
    [types.txt]`, over Microsoft's. Our own pair is put beside it, under other names, and each of 153,815 calls is made
    both ways: the result, `errno`, the invalid parameter handler and every byte of the memory. `PAIR_ZONE` is the time
    zone (UTC). It has passed in five: UTC, Berlin, New York, Kolkata and Lord Howe. `LEFT_SAY=1` prints each call
    first.
  - `make -C linux check` runs it on our own pair, and on `lp-crt.o`, Wine's, in a build with `LP_CRT=FILE`.
- **Native libraries** (`natives_compare`, not released). It has the program's own host part and the player's translated
  game, without the game's start. Each native function and the game's own get the same call on the same memory: the
  answers, the memory, the stack and the registers a caller keeps have to be the same. What a call reads or fills lies
  against a page nothing may touch. It needs a translation made with the functions' `wrap` marks (`win32.list`), and with
  Crypto++ in it: a setup with `RS_BUILD_ONLINE=1`.
  - **Encryption**: the Mac's cases (`shims/game/test/crypto_cases.h`), and with the game's folder its archives' tables
    and its songs, one in four with a flipped bit. On the Bazzite PC 4,789 checks over the tables of 2,242 archives.
  - **zlib**: made-up streams, whole and damaged, with every header, into room of every size, in pieces of every size, and
    the blocks of the game folder's archives. The stream's fields after each call are compared too. On the same PC 50
    million calls, in nine sequences (`NATIVES_SEED`), and the 48,000 blocks of 250 archives.
  - **7-Zip**: the archives of the game's `cache.psarc` and of its overlay, as the Mac game's on Linux
    ([Linux testing](../linux/TESTING.md#tests-in-the-repository)). On the same PC 1,699 files of 10 archives, and 65
    damaged ones.
- **Native engine code** (`engine_compare.sh`, not released). Programs with the program's own host part and the player's
  translated game, without the game's start. They need a translation made with the functions' `wrap` marks
  (`win32.list`), and the mid points of `names/mids.list`. `COMPARE_SEED=N` gives other inputs. Each also runs the
  game's own with its check on (`=check`), which has to find nothing.
  - `scene_compare`: the sums, on numbers of every kind (NaN, infinities, denormals, sums that cancel, results that lie
    over their inputs). Then walks through made-up scenes that change on the way: every call of a method in its order,
    and all of the memory afterwards. The rest of the scene's functions (`win32_scene2.c`) run on the same scenes, on
    made-up lists of entries and properties, and on a camera, a skin and shapes of any numbers.
  - `loops_compare`: each function a loop is in, whole, and all of the memory afterwards.
  - `spectra_compare`: the window, to the last bit. The spectra are held to the same sums in double precision. The
    native ones may be no more than twice as far from those as the game's own, or a few millionths of the most there is.
  - `json_compare`: a member of a JSON object put in its place, over deques of every size and shape, with the counts of
    the keys and values.
  - `archive_compare`: made-up archives asked for the same paths, in small letters or not, with slashes of either kind.
    Then file systems the game's own code makes and fills, asked whether a file is there and to open it: the answers,
    who else is asked in which order, and who opens the file.
  - `effects_compare`: the sound effects, on noise, tones, silence and any numbers at all, with all of the memory
    afterwards.
  - `sound_compare`: the peak limiter, the swept delay, the equaliser's filter and the level shaper, the same way, over
    several blocks, and with the numbers next to nothing made 0 or not, as the sound engine's thread has them. On arm64
    the limiter gets none of those and no signalling NaN, which the translated game there keeps as they are.
  - `reverb_compare`: the reverbs, the filter and the mixer's ramp, on objects made up as the game lays them out, with
    delay lines of any length and places near their ends, denormals kept and dropped (the sound thread drops them), and
    all of the memory afterwards. `COMPARE_ONLY` names one.
  - `highway_compare`: what the game does around the note highway, on made-up meshes, scenes, lists, trees and cameras,
    some of which change on the way, and on beams of light and lines: the answers, every call of a method in its order,
    and all of the memory afterwards. Then the time of each. `HIGHWAY_NO_TIMES=1` leaves the times out.
  - `things_compare`: searches in made-up trees of every size and shape, properties read and set on made-up entities,
    events handed out to made-up handlers, and boxes with numbers of every kind: the answers, the registers, every call
    of a method, and all of the memory afterwards.
  - `string_compare`: strings of every length added to and let go, from the game's pools and past them, with texts that
    lie in the string itself: the texts, the room each has, the thread's lists of free blocks, and what the pools have in
    use at the end.
  - `glue_compare`: the particles' sums, on made-up emitters, particles and sprites, some with numbers that are none, or
    written one over another, the sprites' steps and the tracks of made-up effects. The memory afterwards, the generator
    of chance and what the game's functions were given are compared. Then two small functions, the same way.
  - `detect_compare`: the note detection's sums, on numbers of every kind, and on whole blocks with a made-up past, with
    all of the memory afterwards.
  - `detection_compare`: two of the game's own note detectors, one on the native spectra and sums, given the same
    guitar: made-up ones, and the recordings in `RECORDINGS` (WAVs), as they are and with digital silences cut in. First
    both are on the native spectra and one on the native sums: all they say has to be the same to the last bit. Then the
    notes found and the answers of the game's judge of a song's notes are compared, and then those of the game's own on
    samples a last digit apart, for scale.
- **Bink.**
  - The `.bk2` files come from the game's `video.psarc` and `etudes.psarc`
    (`tools/psarc_extract.py <psarc> <dir> --match .bk2`).
  - The audio check wants a peak over 64 in the frames it decodes. So a video that opens quietly fails it with
    `-n 60`: use another video, or more frames.
  - On Linux `build.sh` takes no third argument, and the probe compares the native player with the DLL: every frame's
    pixels, every sample, and the time a frame takes. A frame that differs fails it. The DLL's translation stops at the
    two `KB2f` videos ([Windows design](DESIGN.md#video-bink)).
  - `make -C linux check-lp-bink` plays videos made up on the spot (`shims/bink/test/make_bk2.py`) through the native
    player alone, and needs no game file. It compares their pictures with the hashes the DLL gave
    (`shims/bink/test/made_up.py`). `make -C linux check-bink`, and `bink.made_up` in the Mac's CTest, do the same with
    the Mac game's side of the library. `make -C linux check` runs both.

**On x86-64 Linux**, for Learn & Play on Linux (new in 1.24.0):

- The kernel32 and input tests, the Steam face's, the online layer's and the hook tests build with gcc or clang (`CC=`,
  `CXX=`) and the names of macOS from `linux/compat`, and pass. `test_fftsetup` is the Mac's alone.
- The D3D9 layer's host test is `make -C linux check-d3d9`, on the OpenGL backend.
- `make -C linux lp-check` checks the program without the game: its window, with the pictures under `xvfb-run` and the
  context handed between threads; its start, the guard and its filter first; and the names a mod and the sound servers'
  modules look up.
- The audio layer's test runs on the Linux edition's sound, `make -C linux check-lp-audio`
  ([Linux testing](../linux/TESTING.md#tests-in-the-repository)). The code that asks for each piece of the game's sound
  and waits for it (`wa_ask.c`) is the Mac's too, and is tested there alone.
- The installer's tests pass there too, with `cab.py` reading the cabinets (`test_cab.py`). The Linux setup and its
  build driver have their own ([Linux testing](../linux/TESTING.md#installer-tests)).
- `make -C linux check-lp-d3dx` runs the native D3DX's test (new, not released). `make -C linux check` runs it too.
- The Bink probe builds there, and compares the native videos with the DLL's (above).
- The iOS build and `d3dx_probe` have not been tried on Linux.

### D3DX

`d3dx_compare` holds the native D3DX to the translated DLL (new, not released). It needs a build with Microsoft's D3DX
and C runtime in it (`LP_BUILD_D3DX=1 LP_MSCRT=1`) and the player's own files. FILE is any file with shaders in it: the
`.fxo`, `.vso`, `.pso` and `.cache` files of `static.psarc`, extracted with `tools/psarc_extract.py`, and the code image,
which has Scaleform's.

```sh
make -C linux gl
win-x86/d3dx/tests/compare.sh ~/build/lp/modules build/linux OUT static/shaders/dx9/*.?[sx]o \
  static/shaders/generated/*.cache image/lp_game.exe
```

- **Matrices**: 800,000 calls with made-up numbers. `-m` adds a record of a game's.
- **Shaders**: the version, the inputs, and each constant's description by name.
- **Effects**: every description, annotation and value. Then `-r` rounds (400) of random values, set through the calls
  the game makes. After each, the state manager's states, textures, shaders and constants are compared bit by bit. Last,
  calls that don't fit a parameter: another count, another kind of value.
- On 2026-12-24 it compared 23 effects, 1,555 shaders with 18,881 constants, and 23,000 matrices of a game. Nothing
  differed but the last bits of the inverse matrices ([DESIGN.md](DESIGN.md#d3dx)).

**In the game**, on x86-64 Linux the same day, the same scripted routes ran with each: a song, a lesson with its video,
the Guitarcade's menus, the Tone Designer, and a Guitarcade game to its end.

- Where the camera stands still, the two pictures are the same: on the main menu they differ by 0.01 of 255 levels on
  average, and no pixel by more than 8.
- **The 13 images** the game reads by itself now: a copy of `gears.psarc` whose every model asks for the direct read
  (one byte of each `NiSourceTexture`) took 9 textures through the DLL in the Tone Designer. With the native D3DX the
  game read them, and the pictures were the same but for a caption still fading (0.03 of 255 on average).
- **The Guitarcade game** (String Skip Saloon) wants to hear a guitar first. A private PipeWire had a mono source named
  "Rocksmith USB Guitar Adapter" that played a plucked note over and over. The keys:
  `LP_INPUT_SCRIPT='@archives mounted in,8:7d,9:7d,10:7d,11:7d,12:7d,14:24,24:24,34:7d,36:24,60:75,66:24'`.
  - The profile's input has to be the cable. From DIRECT CONNECT that is Ctrl on the main menu, Down, Left three times
    and Esc: `7:3b,10:7d,11:7b,12.5:7b,14:7b,16.5:35`.
  - On a profile that isn't calibrated, the tuner soon shows "Volume Too High. Please Calibrate." over a loud signal, and
    `fwddelete` does nothing behind it. So press it as soon as the tuner is up, or have silences in the signal.
- Not run: the bass amp with the direct textures itself.

### The recompiler

The 32-bit front end's differential test runs each translated function and the original bytes under Unicorn, and
compares the end state ([recompiler](../recompiler/README.md#tests)). It needs a Python with Capstone and Unicorn
(`$PY` below). A Learn & Play build's venv has both (`win-x86/install/requirements.txt`). The root
`requirements.txt` has no Unicorn.

```sh
cd tools/ws7/recomp
UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.handcases --out DIR                    # no DLL needed (release suite hand32)
UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.innercases --out DIR                   # edits and mid points, no DLL (inner32)
UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.spillcases [IMAGE.dll] --out DIR      # what rc_ctx holds at calls (spill32)
UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.x87cases --out DIR [--seed N]         # x87 code in locals, made-up functions (x87)
python3 -m test.x86.ssecases --out DIR                                        # the SSE helpers, any Python (sse)
"$PY" -m test.x64.innercases --out DIR                                        # the same for the Mac's front end (ctest recomp.inner64)
"$PY" -m test.x86.dropcases --out DIR                                         # what the translation leaves out (drop32)
"$PY" -m test.x64.dropcases --out DIR                                         # the same for the Mac's front end (ctest recomp.drop64)
"$PY" -m test.decodecases                                                     # the decoder against Capstone's own (decode)
UC_IGNORE_REG_BREAK=1 "$PY" -m test.x86.difftest IMAGE.dll --out DIR --cases 6 --jobs 8
```

`difftest` takes the DLLs from the command line or from `RC32_TEST_DLLS`, and skips without one.

- The usual inputs are the plain DLLs in the game folder (`bink2w32.dll`, `steam_api.dll`,
  `systemdetection.dll`), and `msvcr100.dll` from the redistributables.
- None of the four shows a mismatch, so any mismatch is new and worth reading.
- A case where the reference is known not to be hardware counts as `reference_limit`, not as a match: 32 of
  `msvcr100.dll`'s, and 5 of `steam_api.dll`'s.
- For `msvcr100.dll` the difftest leaves out the import slots. Unicorn runs the value bound to the slot, but the
  translation is of the file's bytes.
- Every math export an image imports is a native override (`win32_crtmath.c`), so the translated ones don't run in
  the game either way.

On x86-64 Linux (new in 1.24.0) the same commands pass with `CC=gcc` or `CC=clang`. Run on Wine's 32-bit DLLs,
`ucrtbase.dll` shows 9 mismatches that are Unicorn's, the same on the Mac
([Linux testing](../linux/TESTING.md#the-recompiler) lists them).

The app build's checks, the seam unit test and the translation's determinism are the Mac edition's:
[Mac testing](../mac/TESTING.md#the-recompiler).

### On GitHub

The **Tests** workflow (`.github/workflows/tests.yml`) runs on every push to a branch and every pull request, on
GitHub's Mac. It runs `tools/release/check.py --all`, which has this page's suites (`lp.*`, `hand32`, `inner32`,
`spill32`, `x87`, `sse`, `drop32`) beside the Mac edition's and the shared ones. Its venv has Unicorn and pefile, so
none of the suites skips for want of them. [Mac testing](../mac/TESTING.md#on-github) says how it runs, and how its
checks are made required. When GitHub had no Mac for the job, the **Restart Mac** workflow restarts it, as that page says
too.

It leaves out whatever needs the game or Microsoft's DLLs:

- Learn & Play's translation and build (`tools/play-native/learn-play.sh`);
- the 32-bit `difftest`;
- the CRT, D3DX and Bink probes;
- a whole unpack (`RS_UNPACK_EXE`), `LP_REDIST_REAL` and `LP_GAME_REAL`;
- the game runs.

GitHub's Mac has no OpenGL, so it also leaves out the D3D9 layer's run on the GL backend: `lp.d3d9` runs on Metal
alone there (`RS_VIRTUAL_MAC`). A virtual Mac keeps no real time under load. So there `lp.d3d9` leaves out its
checks that `Present` waits no longer than it should, and `lp.audio` its checks that a stream did at least so much
in its time.

## Installer tests

Besides the unit tests above, the install is checked by running `tools/play-native/learn-play.sh` with a test
build folder (`RS_BUILD_DIR`) and a test app path (`LP_NATIVE_APP`). The app still uses
`~/Library/Application Support/RS Re-ARMed/learn-play`, unless it is started with `LP_HOME`.

The installer app's window has no automated test. Its preferences go to the real user's defaults, even with a test
`HOME`. What is the same for both games is in [Mac testing](../mac/TESTING.md#installer-tests):

- the previews of a run's end;
- the installer replacing itself;
- the check of the download;
- a test home on another disk.

### The installer app

One app installs both games. This is how each screen is driven with the computer-use `app_*` tools (bundle id
`io.github.bbelgg.rs-rearmed.installer`), in the standalone form a user gets. Copy the app out of the repository, so
that it downloads its source. Start it from a shell, so that it takes these:

```bash
env HOME=<test home> CFFIXED_USER_HOME=<test home> TMPDIR=<folder> \
    RS_STEAM_DIR="<real home>/Library/Application Support/Steam" RS_SOURCE_URL=file://<source.tar.gz> \
    "<copy>/RS Re-ARMed Installer.app/Contents/MacOS/RS Re-ARMed Installer" -BuildFolder <folder> -Game learnplay
```

- `RS_SOURCE_URL`: a `git archive --prefix=rs-rearmed/` of the commit under test, for the tag that isn't published
  yet. Delete `.installer-version` in the source folder to make it unpack a new one. It has to be the commit the app
  was built at: the app checks the download against the digest `build.sh` built in.
- `RS_INSTALLER_PREVIEW=installed|failed|update|updated|mods`: the window as such a run leaves it, with nothing run.
  [Mac testing](../mac/TESTING.md#installer-tests) also says how to look at it as a build with an older SDK.
- `RS_UPDATE_URL`: the answer to "which release is the newest", for a test of the installer replacing itself
  ([Mac testing](../mac/TESTING.md#installer-tests)).
- `-BuildFolder`: typing into the field doesn't work from the background (`app_click` then `app_type` is refused),
  so the folder comes as a launch argument. Starting a run writes it to the real defaults. Note
  `defaults read io.github.bbelgg.rs-rearmed.installer` first, and put `BuildFolder` back afterwards.
- `-Game learnplay` or `-Game mac`: the game, without touching the real defaults.
- `RS_STEAM_DIR`: a fake `HOME` must not lose Steam. `steam_command` runs Steam's launcher with the home that Steam's
  folder is in, so the running Steam gets the command. With the fake home it would start a second, new Steam.
- **Screens.**
  - Build & Install is `app_click` by element index.
  - The box above the log is plain AX buttons: the first button, then Stop.
  - Alerts are a window of their own: `app_list_windows`, then `app_screenshot` with its `window_id`.
  - The app's Quit menu item reads as disabled from the background. The window's close button works.
  - `app_list_windows` doesn't list Steam's windows, and Steam has no menu bar for `app_menu`: read its logs.
- **Settings and switches…**: the button on the Renderer row, or the app menu's item through `app_menu`.
  - The checkboxes, popups, fields and the sheet's buttons are plain AX elements.
  - Save writes `settings.env` and `options.env` in the test home's `RS Re-ARMed/` or `RS Re-ARMed/learn-play/`.
    Reset to Defaults, then Save, removes them.
  - Advanced starts collapsed behind Show advanced options, unless one of its switches is set.
- **Skip on Preparing shaders.** The step takes 16 s on Learn & Play, too short to press Skip. To get time, put a
  `sleep` at the top of the build folder's copy of `warm-shaders.sh`. Build Again takes under a minute, and leaves the
  `sleep` there. The box says the shaders aren't prepared. The case to try is a finished run, then Build Again and Skip.

Every message of the box can be seen without touching Steam, with stand-ins:

| Stand-in | What it does |
|---|---|
| `RS_STEAM_DIR=<folder>` | Steam's folder, with `logs/connection_log.txt`, `logs/console_log.txt` and `config/loginusers.vdf` written by hand. A `[Logged On, 4, 7] [U:1:43] ...` line signs in. A new account number is another account. |
| `LP_STEAM_EXE=<script>` | Steam's launcher. The script writes to `console_log.txt` what Steam would (`Downloading depot 221683 (103 files, 5363 MB) ...`, `Depot download failed : missing license for depot (No subscription) `, `Depot download complete : "..." (manifest 1) `). It clones the clean depot into `steamapps/content/app_221680/`. When the path doesn't exist, Steam isn't installed. |
| `LP_STEAM_PROCESS=<name>` | The process that counts as Steam: a small compiled program under that name (macOS kills a copy of `/bin/sleep`). Have it running before Build & Install. If it isn't running, the DLC step opens the real Steam by its bundle identifier, which `LP_STEAM_EXE` doesn't stand in for. |
| `RS_GAME_PROCESS=<name>` | The process that counts as the game running. A copy or refresh in a test then isn't refused because the real game runs. |
| `RS_XCODE_SELECT=<script>` | Fails `-p` until a file is there: Apple's tools missing, then arriving. |
| `RS_XCODEBUILD=<script>` | With `RS_XCODE_SELECT` printing a path in a `.app`: Xcode not set up. Exit 69 until a file is there. Stop before the run goes on, as with the real Steam the next step would fetch DLC. |
| `RS_MAC_TARGET=<target.toml>` | The Mac edition's figures for its download ([Mac testing](../mac/TESTING.md#installer-tests)): a made-up program's `exe_size` and `exe_sha256`, or a huge `depot_disk_bytes` for no room. |
| `LP_CONFIG=<target.toml with a huge depot_disk_bytes>` | No room. Change the file with an atomic `mv` while the alert is up (a `cp` can be read half written), then Check Again. |

With the real Steam:

- **A fresh download.** `content` in `Steam.AppBundle/Steam/Contents/MacOS/steamapps` is a link. Point it at an
  empty folder, and back as soon as the Copying step is over. On the test home's disk the copy is clones, and stays.
  Don't send a second `+download_depot` while one runs: every chunk is fetched twice, and Steam's log fills with
  assertions.
- **Fetching DLC** writes to Steam's content folder, as the game does. Always point the link at a test folder first.
  A first run on a depot folder of its own shows `Downloading your DLC… 16 of 73`. Press Stop in the middle, then
  check that Build & Install goes on from there (`dlc-fetched.json` in `LP_HOME`).
- **Never test "no link" on a Mac whose startup disk has room for the depot.** The check passes, as it should, and
  Steam really does download to the internal disk. Stopping that needs Steam force-quit: `steam_osx -shutdown` and
  `steam://ExitSteam` wait for the download to end.
- A run that reaches the build has passed the startup disk's space check (`startup-space`) at its start. On a Mac
  short of free space it says no, so a test there goes through **Go On Anyway**.

**A whole first install** with a stand-in Steam folder, with the account that owns the game not signed in:

- Set `RS_STEAM_DIR` to a folder with `logs/console_log.txt`, a `[Logged On, 4, 7]` line in
  `logs/connection_log.txt`, and `steamapps/content` a link to a real download of the depot and DLC. `game-locate`
  then finds them, and Steam isn't asked.
- There is no `_CommonRedist` there, so the redistributables come from Microsoft.
- There is no account, so `steam.env` has no `RS_STEAM_ID`, and the copied saves aren't seen ("New profile" only).
  Add the line by hand, as a real install writes it.
- A new build is a new app to macOS. With the game files on another disk, its first start stands still, in `open`,
  until someone answers the removable volume question.
- The Mac edition's new builds also stand still at their audio start, until someone answers the microphone
  question. This hasn't been seen here yet.

**Cases**, through the window:

- Install Steam, Steam is starting, and Sign in to Steam;
- the wrong account, then the right one;
- One step in Steam, Try Again, and Stop, then Build & Install after it;
- no room, with Choose Folder…, Cancel and Check Again;
- Apple's tools missing, then arriving;
- Steam's failure retried, then the failure alert;
- closing the window during a run;
- with the real Steam: the account that doesn't own Learn & Play, a whole first-time run with the owning account,
  the DLC step with its Stop and resume, and a Steam told to quit during the download.

Not tried: a really small disk (`hdiutil attach` is refused in an agent's sandbox).

## Game runs

Use a copy of the build, and a user folder of its own, so a rebuild or a run doesn't touch the installed game or your
progress. A build's `out/rs2014_lp` runs directly:

```sh
LP_GAME_DIR=<game folder> LP_USER_DIR=<test user folder> RS_STEAM_DATA_DIR=<test steam folder> \
  <build>/out/rs2014_lp 2> log.txt
```

- **The installed app** takes a folder of its own with `open -n --env LP_HOME=<folder> <app>`. Give it a copy of the
  game files (`lp_install.py game-copy GAME --dest <folder>/game`, clones on the same volume). Or pass
  `--env LP_GAME_DIR=<game folder>`, which reads that folder as it is, with no copy check. `--env` passes any other
  variable too. A binary outside the app reads no `LP_HOME`. Without `LP_GAME_DIR` it looks for `out/game`, and
  shows a grey screen if that isn't there.
- **A profile.** An empty user folder stops at "Enter new profile name". Copy a test folder's `<account>/221680` into
  `RS_STEAM_DATA_DIR`, and set `RS_STEAM_ID` to that account's ID.
  - With `HOME` and `CFFIXED_USER_HOME` at a test home and no `RS_STEAM_ID`, the Steam folder is `steam/1`. So a
    profile under another ID isn't seen.
  - With the real `HOME`, `RS_STEAM_DATA_DIR` alone isn't a test folder. The Steam layer takes the account from
    Steam's `loginusers.vdf`, and copies that account's saves into an empty folder (without `crd`).
  - Keep a copy of `steam/`: a run that goes astray can change or delete the profile.
- **A changed game file.** Run with a game folder of its own (`cp -Rc` clones it; set `LP_GAME_DIR`), rather than
  changing the installed copy. With the game files on another APFS drive, `game-copy --dest` makes `game/` a link to
  that drive. `RS_GAME_COPY_DIR=home` makes a real copy at DEST, or moves the one on the drive there.
- **Another volume and `open`.** A bundle without the permission stops in `open()` at its first look at that volume,
  with no window, until macOS's question is answered. It isn't a hang. Start the executable directly, or keep the
  app, its home and the game copy on the internal disk.
- A test copy of the app has the installed app's bundle id, so the computer-use tools find no window of it. Use
  snapshots to see it.
- Before reporting a game bug, check whether the original game does the same on Windows. On a loaded machine a song
  may end by itself a few seconds in ([PLAN.md](PLAN.md#open-issues)): look at `uptime` first.

### Unattended runs

`LP_INPUT_SCRIPT` plays key presses (`win-x86/shims/win32_input.c`), in comma-separated steps:

- `seconds:mac-keycode` presses a key for 100 ms. It does so that many seconds after the window appeared or the last
  wait ended, not after the step before. Key codes are hex: Return `24`, Esc `35`, forward delete `75`, Shift `38`,
  Ctrl `3b`, Down `7d`, Up `7e`, Right `7c`. Letters are as on a Mac keyboard: `02,00,2d,08` is `danc`, and
  `00,2e,1f,0f` is `amor`.
- `@text` waits until `text` appears in the log, from the press of the last key on. It waits at most `LP_INPUT_WAIT`
  seconds (default 120).
  - `@callback 1101` means the title screen takes keys. It is the Steam stats callback, logged with
    `RS_STEAM_LOG=1`.
  - `@DLC:` is the end of the DLC mounting, after the profile has loaded. It needs `RS_MODS_LOG=1`, and matches the
    `[rs-mods] DLC: N archives mounted in F frames, T s` line. By then every archive is mounted, and every song is
    in the lists.
  - Another `DLC:` line can come first when something went wrong: a wait given up, archives not mounted, or a file
    question answered wrong. `@archives mounted in` waits for the end's own line.

The script's log lines carry the seconds since it started and the wall time, to match them with snapshots.

This is the verified script from the title to the note highway: title, profile, Learn a Song, the song, Play Song,
Skip Tuner, then "Yes, continue without tuning". `tools/release/smoke.sh --lp` runs it.

```
RS_STEAM_LOG=1 LP_INPUT_SCRIPT='@callback 1101,3:24,10:24,20:24,32:24,44:24,62:75,68:24'
```

A Return has been lost as late as 35 s after the title came up. So longer scripts keep a margin, and wait for the DLC
(add `RS_MODS_LOG=1`):

| Route | Script |
|---|---|
| Search `danc`, the first match, to the highway | `@callback 1101,40:24,46:24,@DLC:,10:24,20:38,24:02,26:00,28:2d,30:08,34:24,46:24,64:75,70:24` |
| The same, the fourth row of the matches | `...,30:08,33:7d,35:7d,37:7d,40:24,52:24,70:75,76:24` |
| Path/Input, INPUT to its last value | `@callback 1101,40:24,46:24,@DLC:,10:3b,15:7d,19:7c,23:7c,27:7c` |
| Enumerate, then search `amor` and play | `@callback 1101,40:24,46:24,@DLC:,10:7d,14:24,22:24,27:7e,31:24,41:38,45:00,47:2e,49:1f,51:0f,55:24,67:24,85:75,91:24` |
| A game folder with no `dlc` songs (a clean depot), the first song | `@callback 1101,40:24,46:24,75:24,90:24,102:24,122:75,128:24` |
| Path/Input, INPUT from DISCONNECTED to REAL TONE CABLE, and Not now to its calibration | `@callback 1101,40:24,46:24,58:3b,64:7d,68:7b,72:7b,80:35,86:7d,90:24,98:35` |
| That profile, two NEW MISSION! notices, then a clean depot's song on the cable | `@callback 1101,40:24,46:24,58:24,68:24,78:24,92:24,104:24,124:75,130:24` |
| No profile: New profile, a letter, Return | `@callback 1101,25:24,32:24,38:00,41:24,@DLC:` |
| The menus' pauses: into Learn a Song and back (a profile save) twice, then into Lessons' technique list and back | `@callback 1101,40:24,46:24,@archives mounted in,10:24,25:35,40:24,55:35,65:7d,66:7d,67:7d,68:7d,70:24,85:35` |
| Leaving the stage over and over (rounds of 74 s) | `...,@DLC:,10:24,22:24,34:24,52:75,58:24,86:35,89:7d,90:7d,91:7d,92:7d,94:24,108:24,126:75,132:24,160:35,...` |

Beside it:

- **`LP_WINDOW_SCRIPT=20:900x700,30:toggle`** resizes the window and toggles full screen at those seconds.
  - A resize is the end of a user's drag. The log has `asked for as the game's resolution`, `d3d9: Reset 900x700`
    and `the game draws 900x700 at its own shape`.
  - `quit` is the same as Command-Q. `unfocus` and `focus` are the window losing and regaining the keyboard. The game
    closes its sound output in between, so they are worth a try with each `RS_WWISE_BLOCK`. `audio` is the system's
    default output changing.
- **The test input** (`RS_AUDIO_FAKE_INPUT`) is the Mac edition's device, with its entries, log lines and findings
  ([Mac testing](../mac/TESTING.md#unattended-runs)).
  - Here the log also has a `WASAPI capture: "RS Re-ARMed Test Input channel 1" 48000 Hz x 1 float32, ...` line for
    each channel the game opens.
  - From the title to the tuner and Calibrate, on a test profile whose input is channel 1 (`RS_MODS_LOG=1`):
    `@callback 1101,40:24,46:24,@DLC:,10:31,13:7d,15:7d,17:24,25:24,35:24`. That is Space, Down twice to TUNER,
    Return, Return on E STANDARD, then Return on the tuner.
  - With `RS_AUDIO_FAKE_INPUT=calibrate`, the calibration ends by itself and the tuner comes back. With a tone it
    waits at "LOUDER!", and Esc (`35`) cancels it.
  - A run's own copy of the profile (`RS_STEAM_DATA_DIR`, `LP_USER_DIR`) keeps a shared test folder's input as it
    was.
- **Test cables** (`RS_AUDIO_FAKE_CABLES`) are the Mac edition's Real Tone Cables that aren't there, a device each
  ([Mac testing](../mac/TESTING.md#unattended-runs)). They are opened as the test input is, with no HAL unit. Run with
  this game for the check of Swap Cable Assignment ([below](#three-and-four-players-in-a-song)), not yet in a song.
- **`LP_OFFSCREEN=1`** runs without a window, and starts neither script. So the game stays on the title screen, and
  a `quit` step never comes. Use `RS_FULLSCREEN=0` for a scripted run.
- **`tools/ws8/keyfifo`** takes keys one at a time while the game runs, to find a route rather than repeat one.
  - Its commands, and how to start it, are in [Mac testing](../mac/TESTING.md#unattended-runs). Export
    `RS_KEY_FIFO=FILE` and `DYLD_INSERT_LIBRARIES=<dir>/libkeyfifo.dylib`, start `rs2014_lp`, then
    `echo "key return" > FILE`.
  - In this edition Shift and Ctrl are `lpshift` and `lpctrl`.
  - Send `front` before keys, or the game takes none.
  - If the log says `lp: the window is hidden` at the title, keys don't arrive, `front` and `RS_KEY_DIRECT=1`
    included. Click the window and press Return by hand, then go on.
- **Seeing a run**: snapshots, frame times and rearmed-mods' `menu:` lines, as on the Mac
  (`RS_GL_SNAPSHOT_DIR=DIR RS_GL_SNAPSHOT_SECS=3`, `RS_GL_FRAMETIMES=FILE`; `rearmed-mods.dylib` in
  `<LP_HOME>/mods/`, `RSMods.ini` in the game folder, `RS_MODS_LOG=1`). For anything measured, keep the game's
  window in front: keyfifo's `front`, and nothing else activated during the run. The full-screen window hides when
  another app is active, and the frame rate and CPU then aren't a player's.
- **Display sleep.** During a run with a window, `pmset -g assertions` lists `rs2014_lp` with
  `NoDisplaySleepAssertion`. It is gone after the quit. Waiting out a real screen saver timeout hasn't been tried.

**The screens by key**, from the start to the note highway, with the `menu:` name in brackets. The times are what
test runs showed. Wait for the `menu:` line, or look at a snapshot, rather than count on them.

| Screen | Keys | Notes |
|---|---|---|
| Title (TitleScreen) | Return | Up about 9 s after the start with the intro skip, and "ENTER Begin" at about 15 s. About 30 s with the intro. 10 s after `menu: TitleScreen` or the `callback 1101` line is safe. |
| Profile list (ProfileSelect) | Return | `fwddelete` here deletes the profile. With no profile, Return starts a new one (below). With rearmed-mods' `ForceProfileLoad`, the game goes to the main menu by itself. |
| Main menu (MainMenu) | Return on LEARN A SONG | Up about 20 s after the profile. Wait for `[rs-mods] DLC:`, and 10 s more. The list is the Mac's ([Mac testing](../mac/TESTING.md#unattended-runs)). Now and then "The Ubisoft servers are not available" comes up over it, and takes a Return: run again. |
| Technique list (GE_TechniqueList) | From the main menu, Down four times from LEARN A SONG to LESSONS, Return. Esc goes back. | The main menu keeps LEARN A SONG highlighted when Learn a Song is left with Esc. |
| Mission notices (MissionMenu) | Return on each | Mission Complete and New Mission, on a profile that has them. |
| Song list (LearnASong_Songs) | Shift, the letters, Down, Return | Shift opens the search (`/` on the Mac). The default sort is DATE ADDED, so search rather than count rows. Send letters 1.5-2 s apart, and the second of two equal letters a second later. A letter is dropped now and then, so read the search text in a snapshot. Esc clears the search, or closes it when there is no match. Esc with the search closed leaves the list. A new account owns no DLC: Down to the first song with no DLC tag. |
| Song page (LearnASong_SongOptions) | Return on Play Song | A song with only an Alternate Lead shows an X instead of a percentage on the Lead path. It still plays. |
| Tuner (LearnASong_PreSongTuner) | `fwddelete`, then Return | Up about 30 s after Play Song, on a warm cache. `fwddelete` (`75` in a script) is Skip Tuner. Return answers "Yes, continue without tuning". Return on the tuner itself starts Calibration, which waits for a guitar (Esc cancels). |
| "TUNE UP!" (SelectionListDialog) | Return | Comes instead of the tuner, on a profile with no input (DISCONNECTED). |
| Note highway (LearnASong_Game) | | 15-30 s after the tuner. |

- **A new profile.** Return on New profile, a letter, then Return.
  - "Have you played Rocksmith before?": Down, then Return on YES.
  - "Would you like to brush up": Down, then Return on NO.
  - Return on LEAD GUITAR, RIGHT-HANDED and 3+3.
  - Input selection: DIRECT CONNECT lists the inputs and goes on to Calibration, which needs a guitar (Esc comes
    back). So without a guitar, take DISCONNECTED (Down twice from REAL TONE CABLE, Return). Then Return on its two
    pages, and on its notice over the main menu.
  - Return on the Welcome notice, and on New Mission.
- **Path/Input** (Ctrl on the main menu).
  - Down to INPUT. Right steps through REAL TONE CABLE, MICROPHONE, DISCONNECTED and DIRECT CONNECT.
  - On DIRECT CONNECT, Down and Return list the inputs: 10 rows and no more, with no scrolling. Return takes one,
    shown as CURRENT INPUT.
  - The list has no Real Tone Cable (not released), and with one plugged in the log has `[rs-mods] input list: N Real
    Tone Cable… left out`. MICROPHONE has the same list. Taking one there shows three pages on microphones, a Return
    each. With two cables, REAL TONE CABLE says that two were found, for some seconds.
  - On Linux an input can be made up on a sound server: `pw-loopback` with `--playback-props "media.class=Audio/Source
    node.name=NAME node.description=\"Its name\" audio.position=[MONO]"`, and for a cable
    `device.vendor.id=0x12ba device.product.id=0x00ff device.bus=usb` in it too. The `--capture-props` say
    `media.class=Audio/Sink`: what is played into that sink is what the input hears.
  - Esc asks "Calibrate now?" for a new input. Down, then Return on "Not now", saves the profile. A second Esc
    cancels the question, and stays on Path/Input.
  - The choice reaches the profile only when the game saves it: a kill loses it.
- **LEARN A SONG's list.** Shift is SEARCH, Tab SORT BY and Alt FILTER BY, whose last row is Edit Song Lists: Left and
  Right go through the lists there, Return ticks the song, and Esc leaves the song list filtered by that list.
- **In a song.** Esc opens the pause menu (LearnASong_Pause): RESUME, RESTART, TUNER, MIXER, CHORDS, EXIT.
  - TUNER and MIXER are greyed without an input, but the Downs still step on them: five reach EXIT. Look at a snapshot
    before Return.
  - EXIT leaves for the song's page in about 8 s, with no dialog. Esc there is the list. Esc again clears its search.
  - Space in the pause menu is Riff Repeater (LearnASong_RiffRepeater, with a notice the first time). Down twice to
    SPEED, Left moves it, and `key fwddelete` resumes.
  - A finished song shows notices that each take Return. A Return too many starts the next song.
  - A DISCONNECTED song ends on the song's page, with no score screen.
- **The other modes.**
  - SESSION MODE: a first visit shows two notices. Space starts it, then the tuner. Esc, Down, Return ends it.
  - NONSTOP PLAY: Return on START, the tuner, then the song. Esc pauses, with SKIP on top.
    - Three Downs reach SONG LIST, and Right steps through ALL SONGS, FAVORITES and the profile's first six lists.
    - **A long run by itself**, on a profile whose input is DISCONNECTED: Down twice to PLAY TIME, Right to its end (60
      minutes), Up twice, and Return. The list counts ten seconds down to each song, and TUNE UP! wants a Return before
      each. A Return every 97 seconds does that, as a song in play takes no notice of it.
  - LESSONS: Down to a lesson, Return twice. Esc, Down, Return leaves. A lesson with practice (Bass 101, the third
    Down from the first video one): Return twice, Skip Tuner, Return. Esc there gives RESUME LESSON, EXIT LESSON,
    RESTART LESSON, TUNER, TECHNIQUE GUIDE and MIXER.
  - GUITARCADE: as the Mac edition's route, to the game's tuner, Skip Tuner (forward delete), and Return on its
    warning. The game's "MAKE SOME NOISE!" then waits for a guitar (Esc goes back). A Return on the tuner is
    Calibrate.
  - SCORE ATTACK works without a guitar: Return on the song, Return on EASY, Skip Tuner, Return. Three strikes end it
    about 30 s in, and Return goes back to the list.
  - MULTIPLAYER, with `RS_MODS_PLAYERS=2`: Return on the notice MULTIPLAYER INPUT SUPPORT, on the second profile, on
    CONTINUE, on the mode and the first song, and on Play Song. Then Skip Tuner and Return: a split-screen song.
    Player 2's profile needs an input, or it stops at "It sounds like Player 2's cable is unplugged".
  - TONE DESIGNER: Return on EDIT TONE. Saving, assigning and loading a tone take the Mac edition's keys
    ([Mac testing](../mac/TESTING.md#unattended-runs), under "The lists"). Run here on 2026-12-29, with a restart.
- **The lists** are as the Mac edition's ([Mac testing](../mac/TESTING.md#unattended-runs)), screen for screen and
  with the same `menu:` names. They are the profile list, Nonstop Play's SONG LIST EDITOR, and the Tone Designer's
  categories and gear behind EDIT TONE, a slot and CHANGE. Take the same care with keys in a screen's first seconds.
  The key's name is `esc` here too.
- **ADV DISPLAY SETTINGS** (RS Re-ARMed's options).
  - Space on the main menu, Down three times to OPTIONS, Return, Down three times to ADV DISPLAY SETTINGS, Return.
  - RS Re-ARMed's rows come after the game's own six (FRAME RATE is Down six times). Return on one opens it. Left and
    Right move a slider, Return ticks a checkbox, and Esc goes back to the list.
  - Each change is a `[rs-mods] menu options:` line in the log, with the switch and its value. SHARPENING,
    ANTI-ALIASING, TEXTURE FILTERING and COLOR change the picture as soon as Edit Setting closes. Their lines add
    `, at once`, and the renderer logs an `[rs-mtl]` line.
  - The menu's first opening logs `menu options: 12 in Adv Display Settings`. It is 12 on Linux, of
    [its own list](../linux/DESIGN.md#built-in-fixes-and-mods), whose ANTI-ALIASING is Down fourteen times.
  - MOD SETTINGS is the last row: Down 26 times, then as in the Mac edition.
  - A build started without the app writes `options.env` to `LP_HOME` only when `LP_HOME` is set.
  - With the mouse, as in the Mac edition ([its page](../mac/TESTING.md)): the scroll bar is at x 686, and a row at
    x 250 (a press opens it). Esc while the button is held leaves no drag behind.
- **The videos**: the credits are on the main menu's Tools (Space), OPTIONS (Down 3), CREDITS (Down 6), Return. A
  lesson's: LESSONS, Down to Attaching Your Strap, Return twice. With `RS_BINK_DEBUG=1` the log has a line for each video
  opened and closed, and the frames played.
- **Tools** (Space on the main menu): OPTIONS (Down 3), VISUAL SETTINGS (Down 2), VENUE MODE (Down 7), Return, then
  Return on On. From then on a song opens a portal to a venue about 30 s in, with or without a guitar. Esc four
  times goes back to the menu. The rooms of Session Mode are reverbs, not venues.
- **Quitting.** Esc on the main menu, then Return on "Yes, quit", goes to the title, not out of the game. Esc there,
  then Return on EXIT GAME, is the game's own Exit, which saves the profile. keyfifo's `quit` ends the run.

**Checks that have a route.** What is the same in both editions is said once, log lines included, in
[Mac testing](../mac/TESTING.md#unattended-runs). This is what differs here.

- **No intro screens** (`RS_MODS_INTRO`). Snapshots every 3 s show what the log line doesn't. With
  `RS_MODS_INTRO=0`, the Ubisoft logo is up at about 6 s, and the title at about 30 s. The failure to look for is an
  empty screen after the loading screen.
- **Auto Save warning** (`RS_MODS_AUTOSAVE`). With `RS_MODS_AUTOSAVE=0`, "WARNING! This game uses an auto save
  feature" comes after "Loading profile…", and clears itself about 4 s later. So take snapshots every 2 s.
  `RC_HOOK_TRACE=autosave_warning` shows the handler either way. Not checked: a Real Tone cable or Microphone
  profile, and the tuner with the switch off.
- **Frame rate fixes** (`RS_MODS_FRAME_RATE`).
  - The log has `[rs-mods] frame rate: on, 8 of 8 points`, or `[rs-mods] frame rate: off` with
    `RS_MODS_FRAME_RATE=0`.
  - `RS_FPS=120` makes the frames short enough for the hooks to act on a 60 Hz screen. The log then has
    `lp: RS_FPS=120: a frame every 8.33 ms, vsync off`.
  - With `LP_FRAME_LOG=100` the log has the rate every 10 s. One run with `RS_FPS=120`, on a 75 Hz display, gave
    119-120 fps in the menus, and 90-107 in the song's first seconds, which had first-use stalls in them.
  - A route to the highway goes through the tuner with them. What they do takes a guitar, by hand, as in the
    [Mac edition](../mac/TESTING.md#unattended-runs). Not done yet.
- **A mod's hook on the guitar input** (`si_io`). No guitar is needed to see that the game hears what a hook writes.
  - Use a test mod that fills each buffer with a quiet sine of 110 Hz (the open A string, MIDI note 45; a peak of
    0.05 is enough), and rearmed-mods with Show Current Note on.
  - With `RS_MODS_LOG=1`, its `[rsmods] game note: 45` lines come from the main menu on, and through the song. With
    rearmed-mods' Drop Pedal at -2 after it, they say 43.
  - One run each, on the route to the highway, with the Mac's microphone as the input: 375 buffers a second of 128
    mono frames for each input the game has open, on a thread that isn't the game's.
  - Not done yet: a guitar, a cable, two players, and a device that doesn't run at 48 kHz. The audio layer's test has
    the hooks on a stream at another rate than its device, without the game.
- **Skip Tuner in the Guitarcade** (`RS_MODS_GUITARCADE_SKIP`): the Mac edition's check and its keys. The log's
  screens were the same here, to `menu: Guitarcade_Game`. Not run: the switch off, leaving the game, and a game
  played after a skip.
- **The lock on the menus' sound parameters** (`RS_MODS_SOUND_LOCK`): the Mac edition's check, with the same mod
  ([Mac testing](../mac/TESTING.md#unattended-runs)). The walk is at 0x17cf690 here, and the crash's line is
  `lp: signal 11: guest address 0xc`. Run on Linux ([Linux testing](../linux/TESTING.md#unattended-runs)), not on a Mac
  yet.
- **A tone's sound banks** (`RS_MODS_TONE_BANKS`) and **the archives of a long sitting** (`RS_MODS_LONG_PLAY`): the Mac
  edition's checks ([Mac testing](../mac/TESTING.md#unattended-runs)). Run on Linux
  ([Linux testing](../linux/TESTING.md#unattended-runs)), not on a Mac yet.
- **The white loading screen** (`RS_MODS_MENU_RETRY`) and **Learn a Song with more than five arrangements**
  (`RS_MODS_ARRANGEMENTS`): the Mac edition's checks ([Mac testing](../mac/TESTING.md#unattended-runs)), with this
  game's files.
  - The log lines are the same. So is the scroll of the page's other arrangements: arrow Down on the last of four, Up
    on the first, and the mouse wheel.
  - The retry's replay is the one place the games differ (the movie goes in `eax` here). So a
    `menu load: ... accepted after 2 requests` line here is the check that the call works.
  - The scroll's `eax` call is the member lookup by name. `Learn a Song: Down, window 0 -> 1 of 7 alternates`, and a
    redrawn page, are the check of that.
  - The co-op page's list scrolls too (the Mac edition's check).
  - None of this has been run in the game.
- **Batched DLC mounting** (`RS_MODS_BUDGET_MS`): the Mac edition's lines and checks
  ([Mac testing](../mac/TESTING.md#unattended-runs)).
  - The lines are `[rs-mods] DLC: N archives mounted in F frames, T s`, with `, their songs in the lists S s later`
    when the song manifests came after the last archive. And `DLC: A of the steps' Q file questions asked of the
    step's archive alone`: 1,490 of 1,500 with 150 archives, and 22,490 of 22,500 with 2,250 (all but the first
    step's).
  - Only here: `[rs-mods] DLC: an archive was still open 1 s after its step` says the loop gave up waiting for a
    mount. `[rs-mods] DLC: N archives were not mounted` comes before them when a step dropped its archive. The seam
    counts each open of a song archive.
  - A large library: the test home's `dlc/` with a link to the Mac edition's `dlc/` folder in it, and a mod that
    serves those archives (150 of this game's and 2,100 of the Mac's: 2,250). Check that no song comes later. At the
    line, go to Learn a Song, search for `a`, and note the matches. Leave to the main menu, come back, and search
    again. It was 1,977 both times, with the list opened 1.0 s after the line (two runs). Without the three fixes
    ([Batched DLC mounting](DESIGN.md#batched-dlc-mounting-in-this-edition)) it was 1,494 in a list opened 0.5 s after
    its line, and 1,977 on coming back.
  - The time: 2,250 archives in 19.2 and 19.4 s, their songs 0.6 and 0.7 s later (223 frames both times). Before,
    the line came after 42.0 and 42.1 s (567 and 568 frames). 150 archives: `mounted in 8 frames, 0.44 s, their
    songs in the lists 0.18 s later` (one run).
  - The runs were a script on `tools/perf/run.py`'s `Game` class, as the Mac's. It went to the main menu by the
    route, then read the log ten times a second for the line. Then Return for the list, and Shift and `a` for the
    search, with a snapshot a second (`RS_GL_SNAPSHOT_SECS=1`) for the `N Matches` beside the search box. From the
    main menu one Return opens the song list. Further ones go on to the song's options, its tuner and the
    calibration.
  - Not run: what [PLAN.md](details/PLAN.md#open-issues) lists.
- **Title logo** (`RS_REARMED`): as on the Mac. Here the app makes the link, at each start.
- **Direct Connect overlay.** The INPUT slider has four dots, and its last value is DIRECT CONNECT. After it,
  Available Inputs is enabled, and shows the current input device. With `RS_MODS_OVERLAY=0` the slider has three
  (NORMAL, MICROPHONE, DISCONNECTED). On the main menu the seventh Down then reaches SHOP, whose Return shows "You
  must enable Steam Community In-Game to access the Shop.", with nothing scanned: the game as it was.
- **Enumerate.** Point `dlc_from` in `.rearmed/source.json` at a folder of your own. Nothing else needs changing.
  Copy the song there once
  `[rs-mods] DLC:` is logged, then run the Enumerate script of the table. The log also has a second
  `[rs-mods] DLC:` line, with one archive more. `song folder not there` for the depot's own `dlc` is normal: a
  depot has none.
- **Song ownership.** Put the re-packed archive in the `dlc/` of a game folder of its own, and make the copy with
  `gamefiles.Copier`. `steam.env` then lists the new AppID. `RS_PSARC_KEY_IMAGE` is the unpacked code image here. A
  search finds the song. With `RS_STEAM_DLC` set to the list without that AppID, it finds nothing.
- **Custom songs** (the song-key table skip). Search for a custom song in the copy's `dlc/`, and play it.
  `[rs-mods] CDLC: song file signature check skipped` is logged as it loads. With `RS_MODS_BYPASS=0` the search
  gives "No Matching Songs": the song-key table is back, and hides every custom song. So that switch is no check of
  ownership here.
- **All the song overrides in one build.** Make the test copy with the install code,
  `gamefiles.Copier("learn-play", SRC, DEST, dlc_from=[]).run()`, from a clone of the game folder without its
  `.rearmed/`. `steam.env` and `Update/patcharchives.psarc` then come from the real code path. Then make one run per
  check, each from the title.
- **Rocksmith 1 songs** (`RS_STEAM_OWNED`): as on the Mac, with the same config and route. The search finds The
  Final Countdown, and the run reaches its note highway. Without the AppID the run stops at the search, which doesn't
  list the song. `test_steam32` covers the face's answers. The Mac edition's tests cover how a copy finds the owned
  ones, and they are this edition's code too.
- **Files a mod serves**: as on the Mac, with the same dylib.
- **Mods.** Put `DIR/probe_mod.dylib` in `<LP_HOME>/mods/`, and run a script to the note highway with
  `RC_HOOK_TRACE=game_frame,camera_set_frustum,too_many_inputs,si_open`.
  - The log has `[rc] mod loaded: probe_mod.dylib`, and `[probe]` lines: the overlay, `OV_VCALL`, `si_open`, each key
    and focus change, and `[probe] file sha256`.
  - Snapshots have its magenta square at the top left.
  - `logs/netguard.log` has its `mode=block` line.
  - **No mod without the guard.** A copy of the app without `Contents/MacOS/libnetguard.dylib` logs
    `[rc] mods not loaded: no libnetguard.dylib beside the app`. With `LP_MODS_GUARD=1` (a restart that lost the
    guard) it logs `the network guard did not load`. Neither has a `[probe]` line.
- **What a mod hears of a song** (both editions). With `tools/mod-template`'s mod and `RS_FEED=1`, connect
  `nc -U <home>/feed.sock` before the song and follow the lines.
  - A song played to its end says `"finished":true`. One left by the pause menu, before or after the first note, says
    false. RESTART gives an `end` and a `start`, also a few seconds into the song.
  - In a song of single notes with nothing to ignore, such as Brannan Street Blues, the `end` line's hits and misses add
    up to its notes (284).
  - The feed needs a home. A Learn & Play build outside an app has none, and says so in the log. Its `rs2014_lp` and
    libraries in `ANY.app/Contents/MacOS`, with `LP_HOME`, `LP_IMAGE` and `LP_DLL_DIR` set, has one.
- **The rearmed-mods library.** Hotkeys must stay quiet in the song search and in a text entry dialog (a new
  profile's name), and fire again after Esc. Try `lpshift`, then `i`, `l`, `5`, `f`. Then `lpshift`, `qq`, Return
  (no match: the box stays open), `i`. Then a click, `i`. Firing shows as `song timer`, `volume:`, `lyrics` and
  `enumeration:` lines.
- **7-string charts.**
  - The log starts with `[rc] edits seven_string: on (N)` and `seven-string: on, N mid points`.
  - A chart logs its RS7X block, and its tuning's name (`names: ... -> "B STANDARD 7STR"`). It logs the guitar
    rebuilt with 7 strings and the headstock bound, and `chords: SNG ... freed` on leaving.
  - The snapshots show the seventh string, grey, above the low E.
- **Decoded song audio**: as on the Mac. A song's `.wem` is in `audio/windows/` of `dlc/<song>_p.psarc`.
- **Sharper picture and screen shape.**
  - With `ScreenWidth` and `ScreenHeight` the main screen's size, and `Fullscreen=0`, the game opens full screen at
    that shape. The log has `the game draws WxH at its own shape`. The mods' `loft: camera` lines show each frustum
    keeping its 16:9 height.
  - A window's resize: a size that isn't the screen's, and `LP_WINDOW_SCRIPT=45:1200x600`.
  - With `Fullscreen=1` and `RS_FULLSCREEN=0`, the log says
    `the game is in full screen (Windowed Mode is not Windowed): its resolution stays`.
- **The render API in a game**: as on the Mac, with the same dylib, which logs `[render_mod] on win-x86, API 1`.
- **Riff Repeater's speed and the focus** (`rr_speed_ratio` and `ui_event` with a mod). The slider calls the point
  on each step, and with ACCELERATE on it goes on calling it in the song. For focus loss, bring another app in front
  during a song (`open -a Finder`). keyfifo's `front` comes back.
- **Leaving the stage over and over**: the check for a hang on the stage or between songs. It is the last script of
  the table.
  - Esc on the highway, four Downs and Return exit to the song's page. Return is Play Song. Forward delete and Return
    pass the tuner.
  - The first Esc is at `58 + 28`, and each round adds 74 s.
  - `RC32_LOG_RAISE` shows any `longjmp` or C++ exception on the way.
- **Finding which check drops a song.** These show what the game does for one song, without changing it:
  - a name for the function in `tools/targets` (`names/refs.list`, and both `symbols.map`);
  - a `NAME wrap` line in `names/overrides/win32.list`;
  - an `RC_FN(NAME)` in `win32_overrides.c` that calls `RC_WFN(NAME)`, and logs its arguments or result. Filter by
    the return address, which is `[esp]` on entry.

  Each set of probes needs one re-translation.

### A build without the dead code

A build that leaves out what the game can't reach ([design](DESIGN.md#what-the-build-leaves-out)) is its own test. Every
function left out is a trap: when the game gets to one, the log has the line, and the run ends as at an exit.

- **The line to look for**, in `last-run.log` or the program's output:
  `rc32: the game went to 0x… (its caller returns to 0x…), which this build leaves out: …`. An address on the list
  (`tools/targets/win-x86/drops.map`) says `a function of a library that is replaced or never used`. Any other says that
  nothing was found to refer to it. The first has to come off the list, with what it calls. The second is a gap in the
  discovery (`xlat/x86_32.py`, `find_functions`).
- **A start-up function too many.** An empty function stands in for each of the start-up functions on the list, and
  nothing is said when one is called. If the rest of the game needs what one of them sets up, a line at the start can
  tell: `w32: critical section 0x… used before InitializeCriticalSection`. The function that makes that lock then has to
  come off the list, with the one it registers for the exit.
- **To see it on purpose**, a mod that calls such an address from a hook on `game_frame` (`rc_call_guest`) ends the run
  with the line and exit status 1. Done with 0x1b252f0.
- **Before a run**, the generator's own line is worth reading (`logs/translate-game.log`): how many functions are left
  out, and that none on the list was translated after all.

**The screens to go through.** Each leads into another part of the game, and some ask the old servers for something.
The run of 2026-12-24 on Linux took 33 minutes with keys from keyfifo, on a profile with some hours of play and 208
archives. It had a made-up Real Tone Cable with notes played into it
([how](../linux/TESTING.md#every-screen-of-learn--play-with-a-made-up-cable)). It reached none.

1. The title, the profile, the main menu. Path/Input (Control): INPUT to REAL TONE CABLE.
2. LEARN A SONG: SORT BY (Tab), a song, the tuner, Skip Tuner. In the song the pause menu's CHORDS and MIXER, Riff
   Repeater (Space) and a practice round, EXIT.
3. SESSION MODE: the band, an instrument, a session with notes played, EXIT SESSION.
4. NONSTOP PLAY: a song, EXIT, the SONG LIST EDITOR.
5. LESSONS: Attaching Your Strap, then Shifting 101, which has the tuner. The pause menu has EXIT LESSON.
6. GUITARCADE: Gone Wailin' to its end, with its calibration, its challenges and the high score. SCORE ATTACK: a song
   to three strikes. `l` there and on an arcade game's page opens the leaderboards, which answer "The Ubisoft servers
   are not available". LEADERBOARD CHALLENGES.
7. MULTIPLAYER: a new profile for Player 2, a song with two highways.
8. TONE DESIGNER: EDIT TONE and a pedal, LOAD TONE from a song, TONE ASSIGNMENT.
9. ENUMERATE with a new archive in the folder that `dlc_from` names.
10. Tools (Space): SHOP, STATS with its seven pages, TECHNIQUE GUIDE, CHORD BOOK, OPTIONS and its pages. This was
    another run's. The CREDITS among them ended it, as they do in 1.24.0 (`rc_fail: jump table at 0x12028b3e`). They
    play now.
11. The missions, which come up by themselves on the way: MISSION COMPLETE, what it unlocks, NEW MISSION.
12. EXIT GAME, Return on "Yes, quit": `w32: ExitProcess(0)` and exit status 0.

A second run, with `RS_MODS_OVERLAY=0`, has what the menu overlay takes away. SHOP says "You must enable Steam Community
In-Game to access the Shop." UPLAY says "The Ubisoft servers are not available." Escape and "Yes, quit" go back to the
title, where New profile asks its questions. The window's close button ends it, with the same two lines.

A third, from empty saves, has the new player's way in: a name, the questions, the calibration with its videos and the
tuning. Then ENUMERATE with a custom song put into `dlc` while the game ran, and that song from the list, played in
Disconnected Mode. A fourth had rearmed-mods 0.23.0 loaded, with a song and EXIT GAME. None of these runs reached one.

### Measured runs

`tools/perf/run.py` measures this edition and the Mac edition the same way. It uses the same settings file, profile,
mods, song and window, and makes one report with a column for each. It is described once, in
[Mac testing](../mac/TESTING.md#measured-runs). What differs here:

- The edition's entry in `CONFIG` names a build's `out/rs2014_lp`, with `LP_GAME_DIR` and `LP_USER_DIR` in its
  `env`. Its `Rocksmith.ini` is `userdata/game/Rocksmith.ini`, where full screen is `Fullscreen=1`.
- The keys are keyfifo's, not `LP_INPUT_SCRIPT`'s, so that both editions get the same route from the same script.
  Ctrl and Shift go as `lpctrl` and `lpshift`.
- The network guard comes with the mods ([Unattended runs](#unattended-runs)). A run stops if the log says the mods
  weren't loaded.
- The frame times have no game-frame events here, so that row of the report is empty. The threads have their names
  (`w32 game`, `w32 thread <start address>`).
- Cherub Rock needs no DLC of the test account in this edition.
- `"RS_FPS"` in the edition's `env` fixes its frame rate, as it does the Mac's. A route ran with it. The free frame
  rate hasn't been measured in this edition.

A build's first play of the song on a screen has a stall or two in the window: the warm-up run is there for it.
Results are in [PERFORMANCE.md](details/PERFORMANCE.md).

### Long runs

`tools/perf/soak.py CONFIG OUT lp MINUTES guitar|bass` works as in the Mac edition. That edition's page has the way
through Nonstop Play, and what is sampled ([Mac testing](../mac/TESTING.md#long-runs)). Results are in
[PERFORMANCE.md](details/PERFORMANCE.md#a-long-run).

- Here Path/Input is `lpctrl`.
- The library of the run was the Mac edition's through songbridge (a link to its `dlc` in the test home's `dlc/`,
  removed after), 2,250 archives.
- The host's heap is what `leaks`, `heap` and `malloc_history` see. The game's own heap is in the guest window,
  which vmmap shows as `Untagged`.

### Shaders of a run

`LP_SHADER_LOG=DIR` tells what a run made. `python3 win-x86/shaders/record_programs.py DIR/log.tsv` adds its programs
to `win-x86/shaders/programs.tsv`. A line in the list holds hashes and state keys only. But the rest of `DIR` is the
game's, so it stays on this Mac.

To see what the corpus missed, `RS_MSL_LOG=1` logs each program translated at run time. With
`RS_METAL_CACHE_STATS=1`, the exit line's `lib_ms` is the time spent compiling.

**A first play with no shader cache**, without touching the user's:

1. Give the test app a bundle identifier of its own (`CFBundleIdentifier` in `Info.plist`, then
   `codesign --force --sign -`).
2. Before each run, delete `$(getconf DARWIN_USER_CACHE_DIR)<that identifier>` and the test home's
   `Library/Caches/rs-rearmed`.
3. Start the executable directly, with `HOME` and `CFFIXED_USER_HOME` at the test home. Or, for a run by `open`, keep
   the app, its home and the game copy on the internal disk (`RS_GAME_COPY_DIR=home`) ([Game runs](#game-runs)).

Metal's cache is the same either way ([METAL.md](../mac/METAL.md#safe-load)).

### By hand and with computer use

The keys, and the way from the title to a song, are in [INSTALL.md](details/INSTALL.md#playing). Keys reach the game
only while its window is in front, so screen-control tools need full-screen control. keyfifo's `front` brings the
window there. The tools find applications by bundle. The installed app is one: launch it with `open`, and grant it.
For a build that isn't installed, wrap the binary in a small `.app`: an `Info.plist` with a bundle identifier,
`CFBundleExecutable` the binary, `LSEnvironment` for `LP_GAME_DIR`, `LP_USER_DIR` and other variables, and the runtime
library next to it.

- **The full-screen keys** are pressed as on the Mac
  ([Mac testing](../mac/TESTING.md#by-hand-and-with-computer-use)), with the process `rs2014_lp`. At the title,
  Control-Command-F and Shift-Command-F each go from the game's full screen to a window of the screen's shape, and
  back. The log has `lp: window macOS:` lines.
- **An interface's channel and gain**: as on the Mac, with `RS_AUDIO_LOG=1` and `RS_AUDIO_INPUT_FILE`. The log has
  `guitar input "<device>": channel N, gain G dB` when the capture stream opens, and `input level:` for each level
  set. Every five seconds it has a peak for each open input, the microphones among them.
- **Two players**, with `RS_MODS_PLAYERS=2`. With Players at its default the profile and the inputs are rows of the
  Multiplayer options ([below](#three-and-four-players-in-a-song)).
  1. Load the second profile on its own. Press `lpctrl`, Down to INPUT, then DIRECT CONNECT. Down and Return list the
     inputs. Return takes one, `HX Stomp channel 6`, say. Leave by the menus, or the choice isn't saved.
  2. Load the first profile the same way, on another channel.
  3. Then MULTIPLAYER: a song with each player on their channel.

  With `RS_MODS_LOG=1` the log has `[rs-mods] player 2 on "NAME"` when the fix gives Player 2's saved input its slot.
  `RC_HOOK_TRACE=input_bind` shows the game's searches for a slot. The input is in `eax`, which the trace doesn't
  print, and `esi` points at it in the caller's list of four. A single player's way to the note highway makes no
  such call, so only two players check that fix in the game. It hasn't been played since that fix became one source
  with the Mac edition ([PLAN.md](details/PLAN.md#open-issues)).
- **Three and four players in a song**: [below](#three-and-four-players-in-a-song).
- **Full screen on a second display**: not run on Learn & Play. The Mac edition's way of moving the window, sending
  the keys and reading the frame applies. Here the game's own full screen comes from its Windowed Mode setting.
- **The output device**: as on the Mac. `LP_WINDOW_SCRIPT`'s `audio` step stands in for the change.
- **Ubisoft's screens.** A build without the online layer shows them, as does a log without
  `lp: online: offline RSConnect layer +extension +SkipLogin +sign-in`. Esc on the Uplay login and on "Sign in to
  access online features". Return on "The Ubisoft servers are not available". Never sign in.

#### Three and four players in a song

New in 1.24.0. It is the Mac's run ([its page](../mac/TESTING.md#by-hand-and-with-computer-use)) with this game's app,
`rs2014_lp`. The Mac's page has the Multiplayer options' keys, the song, the tuner and Calibrate, the results, and a
second run. `test_shared32` of the hooks suite holds that the switch is taken here.

**The log**, with `RS_MODS_LOG=1`:

- The overlay is made at the first start after Players changed. With Players at its default, 4:
  `[menus] menu overlay: made again with players 3 and 4`. After it is set back: `made again without players 3 and 4`.
  The next start has no `[menus]` line.
- Then `[rs-mods] players: 4`, `[rc] edits four_players: on (N)` (N the group's edits, 264 now) and
  `[rs-mods] players: 4 profiles`.
- As the game opens its banks and the tone manager's settings, `[rs-mods] players: PATH from
  Update/patcharchives.psarc` for each. When the overlay was made without the setting, it is
  `no PATH in Update/patcharchives.psarc (made without RS_MODS_PLAYERS)`.
- Any line with `(a name is missing)`, `(a hook point is missing)` or `(a name or hook point is missing)` is a part that
  didn't start.

**The steps**, as on the Mac:

1. The second page of the options, with a profile and an input for each player:
   `RS_AUDIO_FAKE_INPUT=tone:40,tone:45,tone:50,tone:55`, or an interface's channels.
2. Play a Song with four and with three: the tuner twice, Calibrate for players 3 and 4, the song to its end and the
   results twice.
3. Nonstop Play.
4. A second run with what was chosen, from `players.txt` in Learn & Play's home.

**The keys.**

- The main menu here has nine entries (TONE DESIGNER and EXIT GAME after MULTIPLAYER), and goes round from the top to
  the bottom. In its first seconds it drops keys. So nine Ups don't always reach LEARN A SONG, and the Mac's six Downs
  then end on EXIT GAME, whose question a Return answers Yes. Wait two seconds on the main menu, and leave a third of a
  second between the Ups.
- The song's page goes round as well (Play, players 1 to 4, Play). Its keys land unevenly, and Play takes the focus
  again after each choice. So a scripted run sets a player's arrangement on the options' second page instead: from
  CONTINUE, Up to the top (player 3's PROFILE), two Downs to its PATH, and Lefts to Lead, the first.

**Run on 2026-12-19, to the pause menu**, with four and with three on the test input. Players 3 and 4 had two more saved
profiles, on channels 3 and 4. The three mods loaded (`[rc] mod loaded:` for each).

- The log lines above came. The second page of the options (`MP_Options34`) logged `player 3 meter: listening` and
  `player 4 meter: listening`.
- The tuner came twice: `players: the tuner is for players 3 and 4`, with three `for player 3`.
- The song logged `players: a song for 4, 2 of 2 parts made`, with three `a song for 3, 1 of 1 parts made`, and each
  one's arrangement, view and tone.
- The pause menu had the small tuners for players 3 and 4, and logged `players: the pause menu names the 4 players by
  their highways`.
- As the game saved, it logged `player 3 profile: "NAME" written (the game saved its players)`, and the same for
  Player 4. Each profile was kept first as `NAME_PRFLDB.before-players`.
- Four highways were in quarters. With three, Player 3's was across the bottom.
- Player 4's strings were white before the mid points `colours_player1` to `19`, and coloured after, as players 1 to
  3's.

**Run again with four, to the song's end.**

- The results came twice (`LearnASong_SongReview`, then `LearnASong_SongReview34`). The log had
  `player 3 results: mastery …` and `player 4 results: …`, and the two profiles were written.
- With players 1 to 3 on Lead and the same test note, Player 2 had 55% accuracy and Player 3 52%. So Player 3's notes
  are scored as Player 2's are. In a run where Player 3 was left on Rhythm, all chords, it had 0%.
- Player 1 had 0% in each: its INPUT was the audio interface, silent, not the test input.
- Not reached: a second run from `players.txt`.

**Calibrate**, with players 3 and 4 on `RS_AUDIO_FAKE_INPUT`'s `calibrate`.

- In the tuner's second turn, Return opened `CalibrationMeter_MP` with their names (`players: the calibration is for
  players 3 and 4`). The levels of channels 3 and 4 were set, with "KEEP GOING!" then "MUTE THE STRINGS".
- The page closed by itself in under 30 s (`the calibration of players 3 and 4 has ended`, `back from the calibration …,
  to their turn`), with their profiles written. Then came Skip Tuner and Return in their turn, and the song.
- In a home with no `input-level-calibrated` it first never ended. The two inputs' steps came in turn, and never made a
  run of one input's. The audio layer now watches each input on its own.

**Nonstop Play with four**: MULTIPLAYER's main page, Nonstop Play, and its tuner in two turns (Skip Tuner, Return). Then
three songs, each left by the pause menu's SKIP, the last by EXIT, back on `MP_Main`.

- Players 3 and 4's profiles were written after each.
- Player 4 on Bass first had Player 2's guitar arrangement on a bass's neck, with its fifth and sixth strings' notes as
  long green and purple lines above it.
- Since the fix, each song logs `players: Nonstop Play's song, N arrangements; player 3's …, player 4's …`, with an
  arrangement of each one's path. Player 4 plays a bass's. The Mac does the same.

**The view of highways side by side**, on 2026-12-20 with four. The song was the one the Mac's run takes (`bodom` in the
song list's search, Are You Dead Yet?), with pictures every three seconds and the three mods loaded.

- The optimized view framed each quarter as on the Mac, filled from under the phrases' bar to the frets' numbers. By
  the nut a chord's name was whole at its left. Up the neck there were the frets to the 24th. None was blank, off its
  quarter or slanting. The log had `[rs-mods] player N view: optimized, about fret …` for each player.
- `RS_MODS_PLAYERS_VIEW=normal` gave the game's own view, smaller and with the upper part of each quarter empty. The
  start logged `players: highways side by side have the game's own view`.
- It was run again since the lower two have a closer piece. Their highways went up to under the lyrics, with `8.3 frets
  by the nut across` in the lines of players 3 and 4, as on the Mac.
- To repeat after the change to how the shared camera follows jumps: check both ends of a jump and the shape of the
  notes, as in the Mac run.

**With Players at its default** (nothing set), on 2026-12-21, on the test input:

- a song for two, with players 3 and 4 at "-" on the second page;
- a song for four on Are You Dead Yet?, with the three mods loaded: `a song for 4, 2 of 2 parts made`, and both profiles
  written. In pictures every three seconds, the strings were level in all four, and both positions of a jump were in
  view;
- a stock song alone in Learn a Song;
- with `RS_MODS_PLAYERS=2`, a song for two by the game's own way: SELECT A PROFILE, then the options without INPUT.

The app as it is installed, from its bundle:

- The first start logged `[menus] menu overlay: made again with players 3 and 4`, and the next one no such line.
- With `RS_MODS_PLAYERS=2` in `options.env` it logged `made again without players 3 and 4`. With the line gone, the
  overlay was made again with them.
- With `Update/game_split.psarc` missing it logged `[menus] no files of players 3 and 4 in the copy: the game is for two
  players`, and no `players: 4`.

**Swap Cable Assignment**, the same day, with `RS_AUDIO_FAKE_CABLES=tone:40,tone:52` and Players at its default.

- The row was grey, passed over by Up from CONTINUE, with no Swap Cables in the footer, in these cases: players 1 and 2
  on Direct Connect; Player 1 alone on Real Tone Cable; and again once Player 2 went from it to Microphone.
- It was lit, on both pages, with both on Real Tone Cable.
- With one test cable (`tone:40`) and both on Real Tone Cable, it stayed grey.
- The swap itself was not pressed.

#### Mods on the highway

As on the Mac ([Mac testing](../mac/TESTING.md#mods-on-the-highway)). What differs here:

- Brannan Street Blues has no notes before 16 s, so begin there.
- Its Alternate Lead is one the game keeps locked. A mod that takes the first arrangement but one gets it, and PLAY then
  opens UPLAY ARRANGEMENT. Take Rhythm.
- Its cover is `album_noteblue_256.dds`, in `songs.psarc`.

### iPhone and iPad

Experimental, not released. `ios/check.sh` (`ios.compile`) builds both editions' apps for both SDKs, and checks the
native code for network imports, without game files. Everything below needs a device or the simulator, and the
game's files. The Mac edition's counterpart has been run on an iPad Air: [its notes](../mac/TESTING.md#iphone-and-ipad).

- **In the simulator**: `ios/build_lp.sh simulator`, then `ios/deploy_lp.sh simulator install files launch`.
  `ios/check.sh` compiles it here, but it hasn't been run, as there are no Learn & Play game files here.
- **On a device**: `ios/deploy_lp.sh device install files`, then `ios/deploy_lp.sh device launch`, as the Mac
  edition's ([ios/README.md](../../ios/README.md)). `LP_IOS_DEVICE` names the device when more than one is paired
  (the Mac edition's `RS_IOS_DEVICE`).
- **By touch**: the Mac edition's way through the screens ([Mac testing](../mac/TESTING.md#iphone-and-ipad)), with
  SHIFT on the key bar for the song search. The bar hides on the `_Game` screens (`lp_current_menu`). The iOS
  branch's author tried it on an iPhone 15 Plus, from the title through a song and its pause menu. It hasn't been
  run here since the app became shared with the Mac edition.
- **Songs**: the Mac edition's way of putting them on the device and checking them
  ([Mac testing](../mac/TESTING.md#iphone-and-ipad)), with the PC version of a song (`*_p.psarc`). This game's seam
  already looks up a path's components without case (`win32_kfile.c`), which the Mac game needed on iOS.
- **Not yet tried** with this app since it became shared with the Mac edition: any device run, the simulator run, the
  deploy's saves copy and `pull`, songs added on the device, the 16:9 bars, and the sound and the guitar input after
  an interruption.

### The capture VM

The seed capture ([win-x86/unpack/README.md](../../win-x86/unpack/README.md)) drives a Windows guest in QEMU, over
VNC or from the monitor socket (`sendkey`, `screendump`).

- The guest's keyboard follows the layout chosen at install, and clipboard paste doesn't reach it. Look at the screen
  before pressing Enter: a wrong layout turns `\` and `"` into other keys. Keys sent faster than about three a second
  get dropped.
- Keys sent right after logging in are lost: wait for the tray icons. The Run box keeps its last command, selected,
  so Enter on an unchanged box runs it again.
- `Rocksmith2014.exe` needs its DLLs beside it. A disc image built with `hdiutil makehybrid`, and put in with the
  monitor's `change ide1-cd0`, brings files in without a reboot. The shared folder is read only at boot.
- The game's window covers the desktop while its Steam error is open. `powershell -noexit` from the Run box opens on
  top of it. PowerShell takes about two minutes to start in the guest.
- The evaluation image says its license is expired, whatever the guest's clock says. It still runs, and a capture
  takes minutes.

## Diagnostics

The app logs to `<LP_HOME>/logs/last-run.log`, with the run before in `previous-run.log`. With mods it also logs to
`logs/netguard.log`. Pass switches to the installed app with `open --env` or `launchctl setenv`
([INSTALL.md](details/INSTALL.md#settings-and-switches)). All are off unless set. The first rows are those of the Mac
edition's table, in its order ([Mac testing](../mac/TESTING.md#diagnostics)).

| Switch | What |
|---|---|
| `RS_MODS_LOG=1` | What the built-in fixes apply, and the DLC mounting's end (archives, frames, time), in lines that start `[rs-mods] `. Here also the path cache's and number hash's counts, each song-file signature skip, and each DLC preview job that fails offline. |
| `RS_AUDIO_LOG=1` | Device buffers, stream setups, the real-time threads, dropped input, and each level set. Each input's channel, and its peak and clips every few seconds. |
| `RS_STEAM_LOG=1` | The Steam face's calls (`[steam-shim]`). |
| `RS_FILE_LOG=1` | Each open a mod's file provider served, and each folder listing it added names to (`[rc] file:`). |
| `RS_FOLDER_CACHE=0` | On Linux: a folder read for each name that isn't there as the game writes it, as before the folders' names were kept ([Linux design](../linux/DESIGN.md#platform)). |
| `RS_MODS_TIME=1` | How long each mod's hooks took, in lines that start `[rc] mod time:`. |
| `RC_HOOK_TRACE=NAME,NAME` | The raw calls of those hook points, the first 8 of each, refused ones too: return address, `ecx edx esi edi`, four stack words, then `eax` and `st0`. It is the way to check a table's address and prototype in a run. |
| `RS_NETGUARD_BT=1` | With mods: the backtrace of each call the network guard refuses, in `netguard.log`. |
| `RS_GL_TEX_LOG=FILE`, `RS_GL_TEX_DUMP=DIR`, `RS_GL_TEX_MARK=HASH,HASH` | The texture log, as on the Mac. |
| `RS_GL_SNAPSHOT_DIR=DIR`, `RS_GL_SNAPSHOT_SECS=N` | A PNG of the frame every N seconds. |
| `RS_GL_FRAMETIMES=FILE` | Frame times, one event a line, as on the Mac: `F` for each Present. There is no game frame (`G`). |
| `RS_METAL_PASS_TIMES=FILE` | The GPU's time in each render pass of a frame, as on the Mac. |
| `RS_METAL_MSAA=1\|2\|4\|8`, `RS_METAL_ANISO=1-16` | MSAA on the game's screen-sized targets with depth (1 is off). The least anisotropy of mipmapped textures (1 is the game's). |
| `RS_METAL_UPSCALE=0`, `RS_METAL_COLORS=vivid` | No MetalFX upscaling on a Retina screen. When it runs, the log has `upscaling WxH to WxH with MetalFX`. `vivid` leaves the layer untagged (not sRGB). |
| `RS_MODS_…=0`, `RS_MODS_BUDGET_MS=N` | One of the built-in fixes off, and the DLC mounting's time per frame (0: one archive a frame): [INSTALL.md](details/INSTALL.md#settings-and-switches). |
| `LP_LOG=1\|2\|3` | Imports: 1 logs the first call of each, 2 every call, and 3 also every call into the seam's COM objects (D3D9, audio, Steam), with its result. What the native drawing asks of the D3D9 layer isn't such a call: `LP_NATIVE_DRAW=0` has it logged. Also every `LoadLibrary` and `GetProcAddress`. |
| `LP_LOG_FILES=1\|2` | The files the game opens, including the missing ones it probes for. |
| `LP_LOG_DLC_CLOSE=1` | For the first closes of a song archive the game read from, the code addresses on the caller's stack. |
| `LP_LOG_TO=FILE` | Appends the log there. |
| `LP_FRAME_LOG=MS` | Every frame longer than MS ms, with the time it ended, the game thread's CPU, its context switches, and what ran in it: links, file reads, first import calls and exceptions. The time is in seconds of the monotonic clock, as `perf record -k CLOCK_MONOTONIC` stamps its samples on Linux. Also the frame rate every 10 s. |
| `LP_FRAME_CALLS=1` | With `LP_FRAME_LOG`, the slowest COM methods and imports of each frame too (with `LP_NATIVE_DRAW=0`, those of the drawing as well). Each call is timed, which slows the frames: a menu's busiest make millions of calls, and the pause into Learn a Song showed about 40% longer than it was. Where a clock read is slow, the calls are not timed, and the log says so. That is a PC whose clock source is HPET: about a microsecond a read, against tens of nanoseconds with the TSC. |
| `LP_THREAD_CPU=S` | Each thread's CPU over the last S seconds, by name (`w32 game`, `w32 thread <start address>`). Also a line of what has gone of the guest's memory: the arena, what the heap has of it, `VirtualAlloc` and `VirtualFree`, threads made, handles open, and GL programs. |
| `LP_PROF_IMPORTS=S` | Import calls and indirect-call targets per interval. |
| `LP_PROF_NEW=N` | Indirect-call targets seen for the first time, from profile round N on. |
| `LP_PROF_CALLS=FILE` | What each call through a pointer reached, and how often: what `tools/targets/win-x86/likely.map` is made of ([how](../../tools/targets/README.md#likely-calls)). |
| `LP_DUMP_WAITS=S` | Each guest thread's pending wait, its handles and their state, every S seconds. |
| `RC32_LOG_RAISE=N` | The first N guest exceptions: code, C++ type, and guest and host stack. |
| `LP_SHADER_LOG=DIR` | A line in `DIR/log.tsv` per shader created and program linked. The bytecode goes in `DIR/sm`, and the GLSL in `DIR/glsl` ([Shaders of a run](#shaders-of-a-run)). |
| `RS_D3D9_DISPLAY=WxH` | The desktop size the game sees. |
| `RS_FULLSCREEN=1\|0` | Full screen or a window, whatever the game's setting. |
| `RS_WINDOW_ANY_SHAPE=0` | 16:9 with the game's bars. A resized window keeps the resolution ([DESIGN.md](DESIGN.md#screen-and-window)). |
| `RS_METAL_RETINA=1` | Renders in backing pixels. |
| `RS_METAL_SCALE=N` | The desktop and a resized window at N% (50-200), scaled up or down to the screen's pixels. The window's log line has `desktop WxH at N%`. When that is more than the screen's pixels, libRSOpenGL also logs `downscaling WxH to WxH at present`. |
| `RS_FPS=N` | A fixed frame rate, with vsync off, as in the Mac edition. The log says `lp: RS_FPS=N: a frame every M ms, vsync off`. |
| `RS_AUDIO_RS_NAMES=0` | Keeps CoreAudio's device names. |
| `RS_AUDIO_FRAMES`, `RS_AUDIO_RT`, `RS_AUDIO_INPUT_TRIM`, `RS_AUDIO_SET_RATE` | The audio policy ([INSTALL.md](details/INSTALL.md#settings-and-switches)). |
| `RS_REARMED=0` | The game's own title logo ([INSTALL.md](details/INSTALL.md#the-title-logo)). |
| `LP_NATIVE_D3DX=0\|1` | In a program that has Microsoft's D3DX (the Mac's; Linux's, set up with `LP_BUILD_D3DX=1`), which one runs: 0 Microsoft's, translated; 1 the native one ([DESIGN.md](DESIGN.md#d3dx)). New, not released. |
| `LP_NATIVE_BINK=0` | In a program that has both (Linux's, set up with `LP_BUILD_BINK=1`): the videos by the translated `bink2w32.dll`, instead of `libRSBink` ([DESIGN.md](DESIGN.md#video-bink)). New, not released. |
| `LP_MSCRT=1` | Linux's setup and start: Microsoft's C runtime (msvcr100, msvcp100), translated, in the place of this project's own ([DESIGN.md](DESIGN.md#libraries)). A setup with it downloads and translates the two. A start with it links them again, in seconds, where the build has them. Later starts keep them, until `LP_MSCRT=0` or a setup without it. The switches of the native functions below are for such a program: without a translated pair they have nothing to turn to, and nothing to compare with. The log's `lp: C runtime:` line says which runs. New, not released. |
| `LP_OWN_CRT=1` | In a program with a translated pair: this project's own all the same. New, not released. |
| `LP_NATIVE_MATH=0` | The CRT's math translated, instead of libm, and its `div` and `ldiv`. |
| `LP_NATIVE_MEM=0` | The CRT's `memcpy`, `memmove`, `memset`, `memcpy_s` and `strchr` translated, instead of the host's. |
| `LP_NATIVE_FMT=0` | The CRT's `_vsnprintf`, `_snprintf`, `vsprintf`, `sprintf`, `_vscprintf` and `_scprintf` translated, instead of the host's. Its `_s` ones and the two wide ones too (not released; `LP_NATIVE_CRT=0` turns those off as well). |
| `LP_NATIVE_CRT=0`, `=check`, `=1` | Not released. The CRT's strings, numbers from text, calendar, sorting and paths translated, instead of native. `check` runs both on each call and logs what differs, with counts (`lp: LP_NATIVE_CRT=check: N calls, D differ`, then each function's calls, and `[D differ]` after one that differed). `1` turns them on where they are off, on Apple's systems. |
| `LP_NATIVE_HEAP=0` | The CRT's `malloc`, `new`, `_aligned_malloc` and their like translated (not released). `=1` turns the native ones on on the Mac, iPhone and iPad. |
| `LP_NATIVE_EH=0`, `=check` | The CRT's exceptions, `setjmp`, `std::exception` and `dynamic_cast` translated, instead of native (not released). `check` runs its casts and comparisons of types beside the native ones and logs what differs (`lp: LP_NATIVE_EH=check`). `=1` turns the native ones on on the Mac, iPhone and iPad. |
| `LP_NATIVE_START=0`, `=check`, `=1` | Not released. The CRT's start-up translated, instead of native: its initializers, the environment, the "C" locale, `errno`, `strerror`, locks, `_beginthreadex`, `clock`. `check` asks both where a call can be made twice, and logs what differs (`lp: LP_NATIVE_START=check: `). `1` turns them on where they are off, on Apple's systems. |
| `LP_NATIVE_STREAMS=0`, `=check`, `=1` | msvcp100's streams translated, instead of native (not released). `check` runs both where a call can be made twice, and logs what differs. `=1` turns the native ones on on the Mac, iPhone and iPad. |
| `LP_NATIVE_FILES=0`, `=check`, `=1` | Not released. The CRT's files (`fopen` to `printf`, `_stat64`, `rename`) translated, instead of native. `check` has the translated ones read every file that is only read as well, and logs what differs (`lp: LP_NATIVE_FILES=check:`). `1` turns them on where they are off, on Apple's systems. |
| `LP_HEAP=old`, `=new` | 1.24.0's heap under all of the guest's allocations, or the new one (not released). On the Mac, iPhone and iPad `old` is the default. |
| `LP_HEAP_FILL=N` | The heap's blocks that aren't promised to be zeros filled with bytes of N, to find code that counts on zeros (not released). |
| `LP_NATIVE_CRYPTO=0`, `=1`, `=check` | The songs', the archives' and the profile's encryption (not released): the game's own code translated, the native one, or both compared, with counts in the log. Native by default on Linux alone, whose build has the game's own Crypto++ with `RS_BUILD_ONLINE=1` only: without it, the log says that the native one is alone. |
| `LP_NATIVE_VORBIS=0`, `check` | The sound engine's Vorbis decoder, translated, instead of the one both games share (not released, Linux only). `check`: both, each call compared, and the game's own heard. |
| `LP_NATIVE_KISSFFT=0`, `check` | The sound engine's Kiss FFT, translated, instead of the one both games share (not released, Linux only). `check`: the game's own, each transform compared. |
| `LP_NATIVE_ZLIB=0`, `=1`, `=check` | The game's `compress2`, which the profile save calls, translated, instead of the host's zlib. Its inflate the same way (not released), which is native by default on Linux alone. `check` compares the inflate side. |
| `RS_NATIVE_7Z=0`, `=check` | On Linux (not released), the 7-Zip archives of a start by the game's own decoder. `check`: by both, with counts in the log. |
| `LP_NATIVE_PNG=0`, `LP_NATIVE_JPEG=0` | On Linux (not released), the pictures Scaleform reads and writes by the game's own libpng and libjpeg, translated. |
| `LP_NATIVE_JSON=0`, `=check` | The game's JSON translated, instead of read natively. `check` runs both and compares them, with counts in the log (`lp: native JSON: ... different`). |
| `LP_NATIVE_ALLOC=0`, `=check` | The game's allocator and small string, the same way. `check` compares the allocator. |
| `LP_NATIVE_DRAW=0`, `=check` | The engine's drawing of its meshes translated, instead of native ([DESIGN.md](DESIGN.md#native-drawing)). `check` runs both and compares what each asks of Direct3D and writes, with counts in the log (`lp: native drawing: ... compared, ... different`). On the Mac, `=1` runs the native one. |
| `LP_NATIVE_SCENE=0`, `=1`, `=check` | The walks through the scene, and the rest a frame does with it (not released): the game's own code translated, the native one, or both compared, with counts in the log (`lp: native scene: ... different`). Native by default on Linux alone ([DESIGN.md](DESIGN.md#libraries)). |
| `LP_TRAIL=N` | How many places ahead the native walk through the scene fetches (not released; 16). 0: none. |
| `LP_NATIVE_LOOPS=0`, `=1`, `=check` | The game's long loops, the same way (not released). |
| `LP_NATIVE_SPECTRUM=0`, `=1`, `=check` | The note detection's spectra, the same way (not released). |
| `LP_NATIVE_ARCHIVES=0`, `=1`, `=check` | The look-up of a file in a mounted archive, the same way (not released). |
| `LP_NATIVE_EFFECTS=0`, `=1`, `=check` | Two of the sound engine's effects, the same way (not released). |
| `LP_NATIVE_SOUND=0`, `=1`, `=check` | The sound engine's peak limiter, swept delay, equaliser and level shaper, the same way (not released). |
| `LP_NATIVE_REVERB=0`, `=1`, `=check` | The sound engine's reverbs, its filter of two poles and its mixer's loudness ramp, the same way (not released). |
| `LP_NATIVE_DETECT=0`, `=1`, `=check` | The note detection's own sums, the same way (not released). |
| `LP_NATIVE_HIGHWAY=0`, `=1`, `=check` | What the game does around the note highway, the same way (not released). `check` compares the five whose changes can be taken back ([DESIGN.md](DESIGN.md#libraries)). |
| `LP_NATIVE_THINGS=0`, `=1`, `=check` | The searches for the scene's things and its entities' properties, the same way (not released). With `check` a property set or read and an event handed out are the game's own, with the searches in them compared. |
| `LP_NATIVE_GLUE=0`, `=1`, `=check` | The particles' sums, the sprites' steps, the effects' tracks and two small functions, the same way (not released). |
| `LP_NATIVE_TEXT=0`, `=check` | On Linux: the length and the characters of the game's small string counted by the game's own code, translated. `check` runs both and compares them. On the Mac, `=1` runs the native ones. |
| `LP_QOS=0` | The default QoS for the game's threads. |
| `LP_WAKE_ALL=1` | Every wait woken on every change. |
| `LP_HOST_DIRECT=0` | Every call of a host method through its cell, instead of straight to the method. |
| `LP_D3D9_EAGER=1` | Dynamic buffers uploaded at `Unlock`, instead of at the draw. |
| `LP_D3D9_FILL=0`, `=all`, `=check` | On Linux, how the native drawing's vertices are copied ([DESIGN.md](DESIGN.md#native-drawing)). 0: through the buffer's copy in the game's memory, as a `Lock` and an `Unlock` have them. `all`: once, but all of them, not only those that a draw reads. `check`: as without it, and what every draw reads is held to what its buffers were sent, with counts in the log (`d3d9: fills checked: ...`). The device's release logs how many buffers were filled, and how much was left out. |
| `LP_D3D9_UNSYNC=0\|1` | On Linux (new in 1.24.0), how those uploads at the draw are made. 0: always with `glBufferSubData`, which can wait for the GPU. 1: written without waiting where Mesa runs its own thread too ([DESIGN.md](DESIGN.md#direct3d-9)). The device's release logs how many went each way, and how many event queries waited for the GPU. |
| `LP_D3D9_MAPPED=0\|1` | On Linux and in the Android app, which has it on: a dynamic buffer's storage stays mapped (`GL_EXT_buffer_storage`, `GL_ARB_buffer_storage`), so that an upload without waiting is a copy in memory and no call of the driver. 0: mapped for each upload. The device's log says which it is ([DESIGN.md](DESIGN.md#direct3d-9)). |
| `LP_INPUT_SCRIPT`, `LP_INPUT_WAIT`, `LP_WINDOW_SCRIPT`, `LP_OFFSCREEN=1` | [Unattended runs](#unattended-runs). |
| `LP_GAME_DIR`, `LP_USER_DIR`, `LP_HOME`, `LP_IMAGE`, `LP_DLL_DIR`, `LP_ARGS`, `RS_STEAM_DATA_DIR` | Folders, images and the command line (`win-x86/app/lp_main.c`). |

The Steam face also reads the Mac layer's `RS_STEAM_DLC`, `RS_STEAM_OWNED`, `RS_STEAM_ID`, `RS_STEAM_PERSONA`,
`RS_STEAM_LANGUAGE` and `RS_STEAM_KEEP_CREDENTIALS` ([shims/steam/README.md](../../shims/steam/README.md)).
libRSOpenGL's other `RS_GL_*`, `RS_MTL_*` and `RS_METAL_*` switches apply as on the Mac.

The game's own renderer log is `Videodump.txt`, beside `Rocksmith.ini` in the user folder. `No shader found for object`
in it means a run without its shaders: grey or missing shapes for the whole run
([DESIGN.md](DESIGN.md#screen-and-window)). `Trying to Reset Device` gives the time of each Reset, in milliseconds.

The game's own audio log: `[Audio] DumpAudioLog=1` in `Rocksmith.ini` writes `audiodump.txt` beside it. It lists
each input with its USB IDs.

## Offline checks

The game must never call home.

- The Win32 seam's ws2_32, iphlpapi and wininet refuse every connection, and `ShellExecuteA` opens nothing
  (`win-x86/shims/win32_net.c`, `win32_misc.c`). With `LP_LOG=1` the log shows each attempt.
- The Steam face never loads Valve's library, and refuses the Ubisoft and Valve DLLs by name.
- The online layer never reads `crd`. With `LP_LOG_FILES=1`, no `open "crd"` should appear in a run.
- Without mods the Mac edition's network guard isn't loaded, and these checks are the seam's own. With a mod in
  `mods/`, the app restarts with `libnetguard.dylib` inserted, and no mod runs without it
  ([Mods](#unattended-runs)). `logs/netguard.log` then starts with `mode=block`, and lists every refused attempt.
  The guard's own test is the Mac's (`tools/ws8/netguard/build.sh --test`,
  [Mac testing](../mac/TESTING.md#offline-checks)): the same library is the one beside this app.

## Release checks

These work as on the Mac ([Mac testing](../mac/TESTING.md#release-checks), [Making a release](../release/README.md)).
`tools/release/scope.py` says which of the suites in [Tests in the repository](#tests-in-the-repository), and which
game runs, a release's changes call for. `tools/release/check.py` runs the suites. The CRT, D3DX and Bink probes, and
the 32-bit difftest on real DLLs, aren't among them: run them by hand for a change to what they cover.

Learn & Play's run for a release is `tools/release/smoke.sh --lp`:

- It plays the first input script of [Unattended runs](#unattended-runs) on a test build. Set `RS_SMOKE_LP_EXE`, with
  `LP_GAME_DIR`, `LP_USER_DIR` and `RS_STEAM_DATA_DIR` as in [Game runs](#game-runs). `RS_SMOKE_LP_SCRIPT` gives
  another script, and `RS_SMOKE_HOLD` the seconds on the highway.
- It waits once the last key is sent, and checks that the game is still up.
- The last snapshot shows the highway.

`smoke.sh --lp` itself hasn't been run yet. Its input script is the verified one.
