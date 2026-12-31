# Performance of the Windows port (Learn & Play), in full

The short version: [PERFORMANCE.md](../PERFORMANCE.md).

Machine: an Apple M2 MacBook Air (4 performance and 4 efficiency cores, 16 GB, macOS 27, Apple clang 21). It was used
on its own 60 Hz Retina screen or on a 75 Hz 2560x1440 external display. The Mac port's figures:
[Mac performance](../../mac/PERFORMANCE.md).

## Summary

The current figures are the [measured runs](#measured-runs) of 2026-11-25, on the code after 1.19.0. Each is a song,
full screen on the Mac's own screen, with MetalFX upscaling, 4x MSAA and 16x anisotropic filtering, the game's High
quality, and mods loaded.

| Song | Learn & Play | |
|---|---|---|
| Frame rate | 59.9-60.0 fps | the display's rate; 74.9 fps on a 75 Hz display ([Start-up and first play](#start-up-and-first-play)). `RS_FPS=N` fixes a rate |
| CPU | 51.7-53.5% of a core, 8.61-8.91 ms a frame | game thread 34.4-35.4, Wwise 7.3-7.4, note detection 4.4-4.5 |
| Memory footprint | 1.38-1.39 GB | 1.28-1.36 GB on a 1x display without MSAA, upscaling and mods |

- **Against the Mac edition**: 7-8 points of a core more, 1.2 ms a frame, and 0.11 GB more
  ([Toward the Mac edition](#toward-the-mac-edition)).
- **Against 1.13.0's runs** (2026-11-10: 52.0-53.6%, 1.51-1.52 GB): the note detection is 1.5 points lower, since its
  spectrum loop was relaxed. Memory is 0.13 GB less, since the per-frame leak was fixed. The Mac reads about two points
  higher than it did that day ([Mac](../../mac/details/PERFORMANCE.md#measured-runs)).
- **Against the original Mac game under Rosetta** (2026-11-10): about the same CPU (the original takes 51.0% of a
  core), with a better picture and half the audio buffer ([Mac](../../mac/details/PERFORMANCE.md#against-rosetta)).
- The memory order (a fence with each guest access) costs about 1 ms a frame ([Memory order](#memory-order)).
- **The start**: the title is up in about 7 s. The shaders are prepared at install in 16.5 s
  ([Shader preparation](#shader-preparation)).

## Method

- **Measured runs**: `tools/perf/run.py` ([Reproducing](#reproducing), [TESTING.md](../TESTING.md#measured-runs)), as
  for the [Mac edition](../../mac/details/PERFORMANCE.md#method). One script measures both editions, with the
  settings, profile, mods and song pinned.
- **Figures from before that script** were taken by hand, each on the setup its text gives. `out/rs2014_lp` was
  started directly in a test home, with the input script of [TESTING.md](../TESTING.md#unattended-runs). The sources:
  - frame times from `RS_GL_FRAMETIMES` (one event per Present);
  - CPU from `ps`, and per thread from `LP_THREAD_CPU=10` (the guest's threads named by their start address);
  - memory from `footprint`;
  - GPU from `ioreg`.

  These figures compare within their section, not with the measured runs.
- **Hot spots**: a Time Profiler trace (`tools/perf/run.py --trace`, `tools/perf/profile.py`). Not `sample`: it stops
  the threads for about 6 ms a sample, so the frame rate falls to about 47 fps, and it shows the audio threads idle.
- **Noise**: about ±1 point of a core between runs of one build. Differences under 2 points are not results.

## Measured runs

The setup, and the table of both editions, are in the
[Mac edition's page](../../mac/details/PERFORMANCE.md#measured-runs). This edition's figures are in the
[Summary](#summary).

This edition's frames are the steadier. Its p99 is 17.6-17.7 ms, against the Mac edition's 17.7-19.6. It has fewer
frames over 20 ms: 7 to 9 in a run, against the Mac edition's 16 to 47. No frame went on the screen late in either. In
`LP_THREAD_CPU`'s log, the game thread is `w32 game`, the Wwise thread `w32 thread 1a823c0`, and the note detection
`w32 thread 149ab10`.

One more run had the renderer's own times in the log. All 9,001 frames went on the screen one refresh apart. The GPU's
90% is its clock slowed to fill the refresh, not its limit. The free frame rate and the GPU's time by pass were run in
the Mac edition only, as was the render scale (`RS_METAL_SCALE`). Learn & Play draws through the same renderer.

## Where the CPU goes

One trace was made of each edition. The table, and the Mac edition's side, are in
[its page](../../mac/details/PERFORMANCE.md#where-the-cpu-goes). This edition's:

- **Note detection**: 6.0 points of a core, against the Mac edition's 2.6. The spectrum loop `0x13f3690` was 34% of the
  thread, 2.0 points. The FFT (`0x13f23e0`, `0x13f2d50`, relaxed) took 0.9, and `pow` through the translated CRT 0.7.
- **Wwise**: `expander_gain` (`0x1a08300`, fenced here) took 22% of the thread, and Vorbis' Huffman decode 8%.
- **The game thread**: 33.9 points, flat, 76% of it in translated code. The frame's vertex data is copied twice: by the
  game through `memcpy_s` (2.8% of the thread, about a point of a core), and by `glBufferSubData` (1.2%). See the
  zero-copy buffers in [Opportunities](#opportunities-by-expected-payoff).
- Seven of Metal's own threads that submit the frame's command buffer take about 3.3 points between them, in both
  editions.

**Changed since that trace**:

- **The spectrum loop is relaxed.** It copies its input with the CRT's `memcpy` and calls its `_CIpow`. A relaxed
  function could not make calls in this front end. Now an entry of `relaxed.map` marked `+calls` may: the function's
  exit fence goes before each such call, and its entry fence after it
  ([the recompiler](../../recompiler/README.md)). In one measured run on the same setup, the thread took 4.4 points,
  where four runs before took 5.8 to 6.3. The game took 50.4% of a core, where they took 52.0 to 53.9. Played with a
  guitar since: four songs in Learn a Song.
- **The stack check is done in place.** MSVC's `/GS` ends a function that has a buffer with a call of
  `__security_check_cookie`. That was a full call, which spilled and filled every register. The translator now emits
  the compare where the call was, and makes the call only when the cookie is wrong. In the profile the function was
  0.46 points of a core on the game thread, and is gone. The measured runs don't show a difference that small.

**Tried, no gain**: eight more functions relaxed, then taken out again. On the Wwise thread: `expander_gain`,
`peak_limiter_follower`, `0x1a35ba0`, `0x1a1ff00` and `0x1aab890`. On the game thread, small matrix functions:
`0xff80f0`, `0x1560ac0` and `0x1666110`. In two runs both threads stayed where they were. A fence costs about half a
nanosecond. So it counts in a loop of little else over thousands of samples, as the spectrum loop was, but not beside
x87 arithmetic for each sample.

**Not to be relaxed**, though nothing in the instructions says so:

- `0x106b590` and `0x106b6d0`, the write and read of the ring that carries the guitar's samples from the audio thread
  to the note detection;
- `0x105f420`, the note detection's main routine (0.7 points, the largest fenced function left there), which writes
  the flags and results the game thread reads.

## Results

### Against Rosetta

The original Mac game under Rosetta is the Mac edition's comparison
([Mac](../../mac/details/PERFORMANCE.md#against-rosetta)). This edition takes about the CPU the original takes there
(51.0% of a core), with a better picture and half the audio buffer. This game's own original runs on Windows, and was
not measured.

### Renderer

Metal only. The D3D9 layer draws through libRSOpenGL's Metal backend, and there is no OpenGL build of this edition to
compare. The [Mac page](../../mac/details/PERFORMANCE.md#renderer) has the two renderers side by side.

### The picture and the music

Not measured on a Mac yet. The Linux edition's figures, for both games, are in
[its measurements](../../linux/details/PERFORMANCE.md#the-picture-and-the-music). What this edition has still to take
over from it: [PLAN.md](PLAN.md#open-issues).

### Shader preparation

The install compiles the game's Metal shaders, as the Mac's does ([DESIGN.md](../DESIGN.md#shader-corpus) has how). The
build makes a corpus of 298 programs from the user's game files. The app's `--warm-shaders` compiles it into the
system's Metal cache: 16.5 s on the M2 with that cache cold (with 281 then), and a second when it is warm. The Mac's
corpus of 3880 takes 270-390 s. It has every pair its shaders could form, where Learn & Play's has the pairs the game
was seen using.

libRSOpenGL's Metal disk cache also warms, at the next start, what earlier runs used
([the Mac edition's notes](../../mac/METAL.md)). The installed app keeps it in
`~/Library/Caches/rs-rearmed/learn-play/metal` (`RS_METAL_CACHE_DIR` overrides it). The Mac edition's is
`~/Library/Caches/rs-rearmed/metal`. With one shared cache, each edition compiled the other's shaders at every start.
A build run from `out/` has no disk cache, as a Mac build outside an app has none.

The first play after an install, with and without the warm-up, against the second play. The setup is that of
[Start-up and first play](#start-up-and-first-play), one run of each. The app was started directly, with a bundle
identifier of its own ([TESTING.md](../TESTING.md#shaders-of-a-run)). Frames over 33 ms, and the time they took:

| | First, no warm-up | First, after the warm-up | Second |
|---|---|---|---|
| Start to the main menu | 54, 15.9 s, worst 3.1 s | 56, 4.9 s, worst 1.4 s | 55, 4.2 s, worst 1.4 s |
| Song list | 6, 2.0 s, worst 0.7 s | 5, 0.3 s | 3, 0.2 s |
| Play Song to the highway | 15, 8.7 s, worst 3.5 s | 10, 0.6 s, worst 0.15 s | 3, 0.2 s |
| 150 s of the song | 4, 1.2 s, each about 0.3 s | none | none |
| First frame | 4.4 s | 0.5 s | 0.4 s |
| Title up | 16.5 s | 7.8 s | 6.9, 7.3 s |
| Title takes keys | by 20.5 s | by 10.9 s | by 10.0-10.4 s |
| `lib_ms`: compiling libraries | 25,480 ms | 7.8 ms | 1.4 ms |
| `pipe_ms`: building pipelines | 1,040 ms | 1,064 ms | 0 |

So, up to the highway, the first play after an install has about 1.2 s more of frames over 33 ms than the second.
Without the warm-up it has about 22 s more. What is left is pipelines. The corpus has libraries, and the pipelines need
draw state it doesn't have, as on the Mac. The disk cache has them from the second play on. The worst frame, 1.4 s at
3 s after the start, is in every run and has nothing to do with shaders. It was not looked into further.

A program the corpus doesn't have costs a stall of about 0.25 s the first time. After a macOS update, the system's
cache and the disk cache are both new, and so is the first play: the warm-up has to be run again
([INSTALL.md](INSTALL.md#known-issues)).

## Memory order

Everything translated is compiled with `-DRC_MO_TSO`: a fence with each guest access that is not on the stack or a
constant. Without it, a thread would hang for good at any of the spins on memory that clang had turned into `b .`. And
stores the game publishes to other threads could reach them out of order. Of the guest loads the translator emits,
834,000 are fenced, 563,000 are on the stack and 23,000 read constants (`RC_LDC`).

What it costs at the display's rate was measured once: the game's generated C compiled without `RC_MO_TSO`, the DLLs as
they were, on the route of [Toward the Mac edition](#toward-the-mac-edition), 60 s of the song. It took 46.5% of a core
and 6.21 ms a frame, against 53.8% and 7.19 ms: about 1 ms a frame. The game thread took 29.7 against 31.8, the Wwise
thread 6.7 against 8.1, and the note detection 3.6 against 6.0. The frames were the same. That build is only a
measurement.

Tried, no gain:

- `ldapr` and `stlr` instead of the fences: 0.53 ns an access against 0.48 on a microbenchmark, and they fault on an
  access across 16 bytes.
- Native `memcpy`, `memmove` and `memset`, fenced once a call, while `memcpy_s` stayed translated. With `memcpy_s`
  native too they are kept ([Toward the Mac edition](#toward-the-mac-edition)).

## What the seam cost

The first build took 69% of a core in a song at 60 fps. It took 48% after two fixes in the Win32 / D3D9 seam, both
found by profile:

- **Wake only the threads waiting for an object**: every `SetEvent` woke every waiting guest thread, a fifth of a core
  of system time.
- **Dynamic vertex buffers upload at the draw**: the game's whole-buffer locks were each uploaded whole, 2.7 GB/s of
  copying.

## Audio latency

Not measured. Learn & Play's delay from the guitar's input to the game's sound has not been measured, by a cable loop
or otherwise. Nor has it been set beside the Mac edition's
([Mac](../../mac/details/PERFORMANCE.md#audio-latency)). What a player sets for it:
[INSTALL.md](INSTALL.md#audio-latency). How its audio reaches CoreAudio: [DESIGN.md](../DESIGN.md#audio).

## Start-up and first play

These are the apps the installer built from 1.4.0's code, on the 75 Hz display at 2560x1440. The setup, and the table
of both editions' starts, are in the [Mac edition's page](../../mac/details/PERFORMANCE.md#start-up-and-first-play).
The [measured runs](#measured-runs) have replaced its song figures, except the frame rate on that display: 74.9 fps,
median 13.35-13.39 ms, p99 17.5-17.7 ms, worst 24.2 ms.

This edition's start: the title is up in 6.9 and 7.3 s, and responds to keys after 10.0-10.4 s. 75 archives are mounted
in 0.32 s. Quitting takes 0.3-0.5 s. After 1.16.0, 150 archives are mounted in 0.44 s, with their songs in the lists
0.18 s later. A library of 2,250, most of it the Mac edition's through a mod, takes 19 to 20 s, where it took 42
([TESTING.md](../TESTING.md#unattended-runs)).

In the 1280x720 window (`RS_FULLSCREEN=0`, one run) the CPU was what it was full screen: 63.4% of a core, against
62.6-63.2. The GPU was at 35%, against 56-57. The CPU does not follow the size of the picture.

The first play without shaders prepared is in [Shader preparation](#shader-preparation).

## A long run

Thirty minutes of Nonstop Play, unattended, as the Mac edition's
([Mac](../../mac/details/PERFORMANCE.md#a-long-run) has the two side by side). Bass arrangements here, from a library
of 2,250 archives, of which 2,100 are the Mac edition's through a mod. Eight songs, one run.

The run found a leak this edition had had since its first release. The footprint rose 4.4 to 5.8 MB a minute for as
long as a song played: 1.37 GB to 1.60 GB in half an hour. The game's thread, which presents the frames, had no
autorelease pool that was ever emptied, and the Metal backend autoreleases on it all through a frame. What piled up:

- two render encoders a frame, from the pass a change of render target begins with a clear pending: 37,000 more of
  them alive after five minutes;
- every buffer's old storage, which kept GPU memory too (+60 MB).

Present now turns a pool of the thread's own each frame (`d3d9_dev_present`). With it, ten minutes of the same run:
the heap grew 0.4 MB and 223 blocks in nine minutes, where it had gained 39,000 blocks in five. Five or six encoders
were alive, GPU memory stayed level, and the footprint went from 1.42 to 1.45 GB. A thirty-minute run with the fix has
not been made.

The rest was level: CPU at 46 to 53% of a core, 58.7 to 59.5 frames a second, 41 to 43 threads, no swap. Each song
played leaves its archive open (19 song archives at the start, 36 at the end), as in the Mac edition. Four frames
inside a song were over 50 ms (657, 145, 72 and 51 ms). A song's start stops the picture for 2.2 s, where the Mac
edition's takes 0.8 s ([PLAN.md](PLAN.md#open-issues)).

## Toward the Mac edition

On the same song, screen and settings, this edition takes 51.7-53.5% of a core, where the Mac edition takes
44.4-45.9%. It takes 1.38-1.39 GB, where the Mac edition takes 1.26-1.28 GB
([measured runs](../../mac/details/PERFORMANCE.md#measured-runs)). That is 7-8 points of a core, 1.2 ms a frame, and
0.11 GB. By thread: the game thread takes about 5.5 points more, the note detection 2, the Wwise thread 1.5, and the
others about the same.

Where it is, by what the profiles show (the shares are from the earlier route, below):

- The Wwise and note detection threads. Fences take a good part: these two threads took 0.5 ms a frame less without
  them. The note detection is x87 here, and SSE on the Mac.
- The D3D9 layer: 23% of the game thread. About half of that is the Metal work the Mac does too. The rest is the state
  and object lookups, and the device lock.
- The memory order itself is the same in both editions, so it isn't part of the gap. But it is the largest single cost
  left in this one.

How it came down, on an earlier route (2026-11-06, the 75 Hz display, before the renderer's MSAA and upscaling). One
run each: `out/rs2014_lp` started directly in a test home, `RS_FULLSCREEN=0`, a warm Metal cache, no mods, and the
window in front. The route of [TESTING.md](../TESTING.md#unattended-runs): Cherub Rock, Lead, a DIRECT CONNECT profile
on a UR22mkII, no guitar, measured from 45 s after the tuner's skip, at nice 5. The frames were the same in every
column: 74.9 fps, median 13.3 ms, p99 14.4-14.6 ms, none over 20 ms.

| | Before | Batch 1 | Batch 2 | Final | Without fences |
|---|---|---|---|---|---|
| CPU (% of a core) | 70.2 | 57.7 | 55.6 | 53.8 | 46.5 |
| CPU per frame | 9.38 ms | 7.70 ms | 7.42 ms | 7.19 ms | 6.21 ms |
| game thread | 44.8 | 32.7 | 32.0 | 31.8 | 29.7 |
| Wwise thread | 10.2 | 9.7 | 9.0 | 8.1 | 6.7 |
| note detection | 7.9 | 7.2 | 6.3 | 6.0 | 3.6 |
| Footprint | 1.30 GB | 1.33 GB | 1.33 GB | 1.33 GB | 1.33 GB |

- **Batch 1**: x87 runs in C locals, `-mno-outline`, the shared lookup cache, and native `memcpy`, `memmove`, `memset`
  and `memcpy_s`. Nearly all of the gain was on the game thread: a quarter of it. The outlined fragments, which were
  15% of that thread, are gone.
- **Batch 2**: an indirect call's lookup at its site, the reference counts as one atomic, and 11 DSP functions
  relaxed. `rc32_icall` went from 3.7% of the game thread to 1.3%, and the dispatcher's `run` from 2.8% to 0.9%. The
  relaxed functions dropped by a factor of five in the profile, but the Wwise thread by only 0.7 points. Most of what
  they took now sits in the functions they are inlined into, or wasn't fences.
- **Final**: 6 more relaxed.
- **Without fences**: only a measurement ([Memory order](#memory-order)).
- **Since, not measured on this route**: the Mac's relaxed kernels are relaxed here by name (`symbols.map`), with the
  helpers they call where the Mac has them inline. Among them: the Vorbis decoder's Huffman and bit reader, the stereo
  mixer, the FFT, the room reverb's second network, FutzBox's filters and the note detection's analysis window. That
  is 34 functions in all, with the spectrum loop.

The binary is 122 MB, from 107: the inline lookups and `-mno-outline`. The Mac edition on this route took 6.1 ms a
frame, where the final column has 7.2 ([Learn & Play's route](../../mac/details/PERFORMANCE.md#learn--plays-route)).

## Hook points

The hook table costs the game thread nothing that shows with no mod loaded. Three runs were made in turn, of the build
and of the same sources translated without `--target`, where the nine hook points that were not built-in fixes are
plain functions. Over 120 s of frames from the tuner into the song, both had a mean frame of 13.36 ms, and the game
thread at 38.1% of a core against 38.0%. One run with a probe mod on every point has the same figures. In the unit
test, a point without hooks costs 0.01 ns a call more than the function, and a mod's pre and post hook 36 ns. A song
calls `ak_set_rtpc_name` 9 times a frame, and `camera_set_frustum` 6.4 times.

These figures are from the table of that time. The hook points added since are not measured, with or without a mod
(three for mods, and the 130 of a third and a fourth player's that have an address here). Neither is
what three and four players cost in a song here. The Mac edition's figures:
[its plan](../../mac/details/PLAN.md#next-work).

## The build: memory and time

On the M2 (16 GB), with 8 jobs and nothing else building. Through the app, with the seed and nothing placed first: 25
minutes in all, of which the build is 24 and the game 19. The installer's build run by itself: 19.5 minutes (68
minutes of CPU), of which the game is 15.

| Step | What runs | Memory |
|---|---|---|
| Finding the game's functions | one process, under 3 minutes (about 8 when the times above were taken) | 1.4 GB |
| Translating | a worker per job | 0.37 GB each (flat after the first functions; 3 GB with 8) |
| Compiling the generated C | a compiler per job | at most 0.8 GB each, 2.9 GB with 8 |

`lp_build.py` runs one job per core, as many as fit in half the memory at 600 MB a job (`default_jobs`). That is 6 on
an 8 GB Mac, and every core from 10 GB up. `--jobs N` overrides it. So an 8 GB Mac should peak at about 3 GB. That is
worked out from the numbers above, not run on one.

## Build options

- **`-O2 -mno-outline`** is what the installer compiles the generated C with (`win-x86/build/translate.sh`). The
  machine outliner's fragments were 15% of the game thread. `-O3` gives nothing measurable. ThinLTO and PGO weren't
  tried: as on the [Mac](../../mac/details/PERFORMANCE.md#build-options), the compiler is not where the time is.
- **`RC_MO_TSO`**: the [memory order](#memory-order). It is a compiler flag: the translator does the same work with or
  without it. It adds about 10% to the binary.
- **`RC_RELAXED`** (on by default): the functions of `tools/targets/win-x86/relaxed.map` fence at entry and exit
  instead of at each access. So do those named in `tools/targets/names/relaxed.list` that `symbols.map` has here.
  `RC_RELAXED=0` at the build fences them too.
- **`RC_SPILLS`, `RC_INLINE_INSNS`** (at the build, for comparisons): a call stores only the registers that `rc_ctx`
  hasn't already, and a call of a function of 16 instructions or fewer runs in place
  ([recompiler](../../recompiler/README.md#decode-and-memory)). `RC_SPILLS=whole` turns both off, and
  `RC_INLINE_INSNS=0` the second. Alone, they made the menus' pauses 13 to 21% shorter, and the game's compiled code
  89 MB instead of 157. Not measured on a Mac yet. A build doesn't notice that these two or `RC_RELAXED` have changed:
  they count only for a game that is translated again.
- **`RS_BUILD_ONLINE=0`** (at the build; not released): the code the game can't reach is left out
  ([design](../DESIGN.md#what-the-build-leaves-out)). On Linux, where that is the default, the build takes a fifth less
  time and the program is a fifth smaller ([figures](../../linux/details/PERFORMANCE.md#learn--plays-build)). Not
  measured on a Mac.
- **`LP_NATIVE_MATH=0`** (at run time): the CRT's math runs translated, `div` and `ldiv` too. Native math saves 30% of
  the note detection thread.
- **`LP_NATIVE_MEM=0`** (at run time): the CRT's `memcpy`, `memmove`, `memset`, `memcpy_s` and `strchr` run translated.
- **`LP_NATIVE_FMT=0`** (at run time): the CRT's string formatting (`_vsnprintf`, `sprintf` and the like) runs
  translated. Native formatting takes about a third off the pause of a profile save.
- **`LP_NATIVE_BINK=0`** (at run time, on Linux, in a program that has the DLL): the videos by the translated
  `bink2w32.dll` ([DESIGN.md](../DESIGN.md#video-bink)).
- **`LP_NATIVE_CRT=0`** (at run time, not released): the CRT's strings, numbers from text, calendar, sorting and paths
  run translated. Native, they make no difference a player could see. In a run of four minutes on x86-64 Linux, through
  Learn a Song twice and into a song, their 6 million calls took 0.17 s of a 3.3 GHz core instead of 0.72. Three
  quarters of what is saved is `_splitpath_s`, called 100,000 times, mostly at the start: 14,000 cycles a call before
  and 480 now.
- **`LP_NATIVE_ZLIB=0`** (at run time): the game's `compress2` runs translated, and on Linux its inflate (not released).
  Native, the blocks of 25 archives (1,495 MB) take 1.1 s in the place of 2.9 (`natives_compare`, on the Bazzite PC).
- **`LP_NATIVE_CRYPTO=0`** (at run time, not released): the game's Crypto++ and Rijndael code runs translated. Native, on
  Linux, 2,242 archives' tables take 12 ms in the place of 148, and a song's file is decrypted ten times as fast.
- **`RS_NATIVE_7Z=0`** (at run time, on Linux, not released): the game's own decoder unpacks the 7-Zip archives. Native, a
  start's 1,428 files take 0.80 s of CPU time in the place of 1.43
  ([Linux](../../linux/details/PERFORMANCE.md#zlib-aes-and-7-zip)).
- **`LP_NATIVE_VORBIS=0`** (at run time, on Linux, not released): the game's own decoder of songs and sounds. A second of
  a song then takes 3.9 ms of CPU time in the place of 1.4 ([Linux](../../linux/details/PERFORMANCE.md#vorbis)).
- **`LP_NATIVE_PNG=0`**, **`LP_NATIVE_JPEG=0`**, **`LP_NATIVE_KISSFFT=0`** (at run time, on Linux, not released): no
  difference. The game reads no such picture, and its own FFT is as fast.
- **`LP_NATIVE_JSON=0`**, **`LP_NATIVE_ALLOC=0`** (at run time): the first runs the game's JSON translated, the second
  its allocator and small string. The menus' pauses are then three to five times as long
  ([DESIGN.md](../DESIGN.md#libraries)).
- **`LP_NATIVE_SCENE=0`**, **`LP_NATIVE_LOOPS=0`**, **`LP_NATIVE_SPECTRUM=0`** (at run time, not released): the engine's
  walks through its scene, four long loops and the note detection's spectra run translated
  ([DESIGN.md](../DESIGN.md#libraries)). They aren't timed on a Mac, where the game's own is the default. On Linux: [its
  measurements](../../linux/details/PERFORMANCE.md#learn--plays-route).
- **`LP_QOS=0`** (at run time): the default QoS for the game's threads. User-interactive QoS on the game thread keeps
  the frames on a loaded machine. With eight busy loops it took 45% of a core with no frame over 33 ms, against 72% and
  5 such frames without it.

## Opportunities, by expected payoff

1. **The note detection and the Wwise thread**: 5 points of a core over the Mac's in the measured runs, about 3.5 since
   the spectrum loop was relaxed. Relaxing more functions gave nothing
   ([Where the CPU goes](#where-the-cpu-goes)). What is left there, in a trace after those changes: the FFT pass and
   bit reversal, 1.7 points of a core together and relaxed already; and `pow`, which reaches the system's through the
   CRT's error rules, at 0.5.
2. **The D3D9 layer's bookkeeping**: `d3d9_obj_get`, `d3d9_dev_lock` and the buffer sync, about a tenth of the game
   thread besides Metal's own work. The layer has one lock and a table lookup per call, on a device only the game
   thread uses.
3. **Zero-copy dynamic buffers**: back each dynamic D3D9 buffer's guest memory with the Metal buffer itself:
   `newBufferWithBytesNoCopy` on page-aligned guest memory, a ring of a few such regions per buffer for DISCARD, and
   Lock handing out the next one. This removes the rest of the upload (about a point of a core) and the guest-side
   duplicate of big dynamic buffers. Medium-large; it needs a libRSOpenGL entry point for client-memory buffers.
4. **Index-range scan** (D3D9 layer): the draw-time upload reads every index of an indexed draw from a dynamic buffer to
   find its vertex range: 0.7% of the game thread. Trusting `MinVertexIndex` / `NumVertices` (D3D9's contract; some
   games lie), or caching the range until the next lock, would save part of it.
5. **Memory**: 0.3 to 0.5 GB over the Mac build. Every D3D9 buffer keeps its guest copy for its whole life
   (`w32_galloc`). Dropping it for write-only static buffers after the upload would return some of that. Medium;
   measure the split first (`footprint -v`, the guest window against the Metal heaps).

Done, in [Toward the Mac edition](#toward-the-mac-edition): the x87 stack in locals, `-mno-outline`, relaxed audio
kernels, the indirect-call lookup, and a native `memcpy`. Not worth pursuing: `-O3`, QoS changes (every busy thread
already runs on the performance cores), `ldapr`/`stlr`, and relaxing more of the audio functions.

## Reproducing

The commands are the [Mac edition's](../../mac/details/PERFORMANCE.md#reproducing), with `OUT/lp-trace/game.trace` for
the profile. What differs in a measured run here is in [TESTING.md](../TESTING.md#measured-runs). By hand, a run of the
scripted song with frame times and the per-thread CPU log:

```sh
LP_GAME_DIR=<game folder> LP_USER_DIR=<test user folder> RS_STEAM_DATA_DIR=<test steam folder> \
RS_STEAM_LOG=1 RS_GL_FRAMETIMES=ft.txt LP_THREAD_CPU=10 \
LP_INPUT_SCRIPT='@callback 1101,3:24,10:24,20:24,32:24,44:24,62:75,68:24' \
  <build>/out/rs2014_lp 2> log.txt
```

- `ft.txt` has lines `F <t0 ns> <duration ns> ...`, one per Present. The frame interval is the difference of
  consecutive `t0`.
- `log.txt` has `lp: thread cpu (10 s): [name %] ... total %` every 10 seconds.

Compare one variable at a time, alternate the builds, and repeat each at least twice. A long run:
`tools/perf/soak.py CONFIG OUT lp 30 bass`, then `tools/perf/soak_report.py OUT/lp`.
