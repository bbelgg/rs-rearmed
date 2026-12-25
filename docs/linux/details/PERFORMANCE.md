# Performance of the Linux port, in full

The short version, with charts: [PERFORMANCE.md](../PERFORMANCE.md).

Measurements of the Linux build, where the Mac game's own x86-64 code runs untranslated. The machines:

- **The Bazzite PC**, for most of them: an AMD Ryzen 5 PRO 4650GE with its Radeon graphics; Bazzite 45, glibc 2.44,
  Mesa 26.3.1, PipeWire 1.6.11. The sound went through a 12-channel USB mixer (a TC-Helicon Blender), with a cable from
  one of its outputs back to one of its inputs.
- **A Steam Deck**: SteamOS 3.9, PipeWire 1.6.8.
- **An Arch desktop** with a PulseAudio daemon (an Intel Core i7-6850K), in exclusive mode through the same mixer.
- **The Linux Mint PC**, for PulseAudio itself: an Intel Core i7-4790S with its HD Graphics 4600, the Real Tone cable
  ([PulseAudio itself](#pulseaudio-itself)).
- **An Intel Core i7-7700** with its HD Graphics 630 and Ubuntu 26.04, and **an Intel Core i7-4790S** with its HD
  Graphics 4600 and Ubuntu 24.04, for the processor time of both games in a song
  ([Learn & Play's route](#learn--plays-route)).

The measured figures are the log's ([LOG.md](../LOG.md): the steps X0 to X5, and the Log), each with the conditions
it gives there. Figures from outside the project are marked as such. The other editions:
[Mac performance](../../mac/PERFORMANCE.md), [Windows performance](../../windows/PERFORMANCE.md).

## Summary

The Mac edition's [measured runs](../../mac/details/PERFORMANCE.md#measured-runs) give CPU by thread, frame times and
memory. On Linux both games have such figures for one song on one PC ([Measured runs](#measured-runs)), and Learn &
Play's CPU has been measured on another ([its route](#learn--plays-route)). What else has been measured:

- the guitar's delay through the game: through PipeWire, PipeWire's PulseAudio service and exclusive mode, on two
  machines;
- the GPU's load at the picture's options.

| | Linux | |
|---|---|---|
| Interface input to output | 22.7 ms | From the interface's input to its output through the game: its Pro Audio profile, the lean input queue, PipeWire at 128 frames ([Audio latency](#audio-latency)). |
| The game alone | 15.6 ms | Between made-up PipeWire devices, at 128 frames and at 64. |
| Frame rate | 60 a second, 99% of the frames within 18 ms | In a song at `RS_FPS=60`, both games, on an Intel Core i7-4790S ([Measured runs](#measured-runs)). Without it, one frame per refresh of the display. |
| CPU | Learn & Play 75% of a core, the Mac game 79% | The same runs; 165 and 83% in 1.24.0. Not released. |
| Memory | Learn & Play 661 MB, the Mac game 767 MB | The same runs; 677 and 668 MB in 1.24.0. |
| GPU | 36% busy | The Tone Designer at 1920x1080 and 60 fps. 72% at a 150% render scale, 99% at 200% ([Renderer](#renderer)). |

- **Against the Mac edition**: 23.3 ms on Linux on the Pro Audio profile, and 22.9 ms on the Mac, within a
  millisecond. This is from the string to the game's sound, through the same mixer and cable
  ([Against the Mac edition](#against-the-mac-edition)). CPU, frames and memory have not been compared on one PC.
- **Against the Windows game under Proton**, on the Bazzite PC, from the string to the game's sound: 21.4 ms to its
  27.1 ms at 128 frames, and 17.9 ms to 20.5 ms at 64. The Windows game had RS_ASIO and PipeASIO on the same PipeWire
  graph ([Against the Windows game under Proton](#against-the-windows-game-under-proton)).
- **The other sound paths**: PipeWire's PulseAudio service took 31.6 ms where PipeWire's own took 15.6, between
  made-up devices. Exclusive mode took 22.0 to 25.3 ms at 64 frames through the mixer. JACK is not measured
  ([JACK](#jack)).
- **A Steam Deck**: 37.5 ms as SteamOS ships, and 26.5 ms with PipeWire's minimum quantum at 64. In exclusive mode,
  24.5 ms at 64 frames and 27.9 ms at 128. With the installer's Steady latency for USB audio and the render in the
  output's callback: 21.1 ms at a minimum quantum of 128, and 25.5 ms with SteamOS's minimum left as it is
  ([A Steam Deck](#a-steam-deck)).
- **The Arch desktop**: in exclusive mode with the render in the output's callback, 24.0 ms at 128 frames, 20.0 ms
  at 64, and 18.0 ms at 32, the launcher's least ([Exclusive mode](#exclusive-mode)).
- **The start**: the title is up in 5 s with the built-in fixes' skip of the intro screens, and in 17 s without
  ([Start-up and first play](#start-up-and-first-play)).
- **Patches**: every hook point is a jump to a stub on each call. Five mid points of Seven-String Guitar are a
  breakpoint. None has been timed ([Hook points](#hook-points)).
- **Build options**: none for the game, whose code is not compiled ([Build options](#build-options)).

## Method

- **Measured runs**: none yet ([Measured runs](#measured-runs), [TESTING.md](../TESTING.md#measured-runs)).
  `tools/perf`, the script both other editions are measured with, reads macOS's process tables
  (`tools/perf/proc.py`: `libproc`). It doesn't run on Linux.
- **Audio latency**: a recording of a sound at the game's input beside the game's sound at its output, on one clock.
  `linux/latency_test.py` or `tools/latency/loop_test.py` makes it ([How it is measured](#how-it-is-measured)).
- **The GPU's load**: the Log's figures at each render scale and with sharpening. The Log doesn't say what read them.
- **On the screen**: `RS_METAL_HUD=1`, the installer's Performance overlay, starts the game under MangoHud where it is
  installed (`mangohud --dlsym`, from `linux/install/rs_install.py`). It shows the frame rate, frame times, and the
  processor's and the GPU's load. With NVIDIA's driver it leaves the GPU's load out
  (`MANGOHUD_CONFIG=read_cfg,gpu_stats=0`). There, MangoHud's reading of it held a frame up about once a second, which
  its own frame-time graph showed as a spike.
- **Noise**: runs of one program were up to 6 points of a core apart in a song, as the stage's lights and cameras are
  others each time. Take turns, and four runs of each. In the latency figures, starts of the game on the interface's
  default profile spread over 3 ms (27.1 to 30.2). On its Pro Audio profile they agree. Measure several starts.

## Measured runs

**Both games in the same song** (2026-12-25), 1.24.0 and what comes after it (not released). In the song's venue, the
mean of four runs, with the least and the most in brackets:

| | The Mac game, 1.24.0 | now | Learn & Play, 1.24.0 | now |
|---|---|---|---|---|
| Its own thread | 50.5 (49.9 to 51.7) | 47.5 (45.7 to 48.6) | 81.2 (79.7 to 82.8) | **43.4** (42.4 to 44.2) |
| The sound engine (Wwise) | 6.7 | 6.4 | 39.4 | 10.5 (10.4 to 10.8) |
| The note detection | 2.8 | 2.7 | 24.3 | 4.1 (4.0 to 4.2) |
| The driver's thread, and others | 22.9 | 22.4 | 20.1 | 16.9 |
| **The whole game** | 82.9 (81.8 to 85.3) | 79.0 (76.7 to 80.7) | 165.1 (162.3 to 166.6) | **74.9** (73.5 to 75.6) |
| 99% of the frames within | 17.9 ms | 17.8 ms | 18.3 ms | 17.5 ms |
| The longest frame of the four runs | 22.0 ms | 23.1 ms | 26.9 ms | 20.2 ms |
| The processor's power | 23.7 W | 23.7 W | 28.8 W | 23.1 W |
| Memory | 668 MB | 767 MB | 677 MB | 661 MB |
| The first picture after the start | 0.23 s | 0.23 s | 0.42 s | 0.36 s |
| The longest standstill of the start | 0.30 s | 0.26 s | 0.25 s | 0.19 s |

- The first five rows are in percent of one core of an Intel Core i7-4790S held at 3.2 GHz, a PC of 2014, with its own
  graphics (HD 4600) and Ubuntu 24.04. gcc 13.
- One of the game's songs with a made-up guitar, at 800x600 and 60 frames a second (`RS_FPS=60`), from 45 to 85 s into
  the song. The programs took turns, in one order twice and twice in the reverse. The graphics chip was 78 to 79% busy
  in all.
- **Learn & Play takes less than half of what it did**, and a little less than the Mac game, whose code runs as it is.
  What is behind it: [its route](#learn--plays-route). Its SSE alone, in a series of the same day, brought it from 166
  to 123.
- The largest difference left between the two games is the sound engine: 10.5% of a core against 6.4.
- In the stretch before, the room and the way into the venue, Learn & Play took 68 to 72% now, and 151 to 158 in 1.24.0;
  the Mac game 69 to 76, and 72 to 79.

No run of the Mac's bench has been made on Linux: a song at pinned settings, three runs of each edition, CPU by thread,
frame intervals, memory and the GPU ([Mac](../../mac/details/PERFORMANCE.md#measured-runs)). It needs `tools/perf` to
read a Linux process, and it needs frame times. The program has no log of its own for them: the runs above had a small
addition that isn't in the repository. The Mac's `RS_GL_FRAMETIMES` is written by the Mac shell and the Mac's OpenGL
hooks (`shims/platform/src/rsp_shell.m`, `shims/opengl/src/nsgl_hook.m`), which the Linux build doesn't compile.

**Frame pacing**, as the shell does it (`linux/src/shell.c`):

- One frame per refresh, the swap waiting for it.
- Where the swap doesn't wait, the loop keeps to the display's own rate itself. That is with no display, a compositor
  that doesn't hold the swap, or vertical sync off in the game. Until 2026-11-28 it kept to 60 there, which held a
  144 Hz screen to 60.
- `RS_FPS=N` starts frames on a clock of the shell's.
- Checked without a display: 600 frames took 20 s at `RS_FPS=30` and 10 s at the default ([LOG.md](../LOG.md),
  2026-11-28).

## Where the CPU goes

**Learn & Play's own thread in a song**, by a profile of 15 s in the venue with the program of the [last
column](#measured-runs), in points of a core. Beside it, one of the program with its SSE alone:

| | With the SSE alone | Now |
|---|---|---|
| The game's own code and Microsoft's, translated | 49 | 21 |
| of that, loads and compares with memory: most of it is waiting for the game's data | 23 | 9 |
| of that, x87 | 9 | 2 |
| What is native of its engine: the drawing of its meshes 4.1, the walks through its scene 2.8, the rest 0.6 | none | 7.5 |
| The Direct3D layer, the way into it, its lock, and copies | 16 | 5 |
| Mesa's driver, and the renderer's library | 9 | 8 |
| The kernel, imports and the rest | 5 | 4 |

- **The largest cost is still the wait for the game's data**, now spread over hundreds of functions. None of those that
  are translated takes more than 0.8% of the thread, and the largest native one takes 2.8%.
- **The next is the driver**, 16% of the thread. Fewer or cheaper calls of OpenGL's would lessen that, not faster code.

The Mac game's own thread has no such table here. Not all that runs here is what runs on the Mac edition, and a profile
of it would show it:

- **The game's code is the original's**, as built for the Mac. Nothing is translated, and there are no memory-order
  fences. The Mac edition's translated code fences its accesses, except in the functions it relaxes
  ([Mac](../../mac/details/PERFORMANCE.md#build-options)). In Learn & Play the fences cost about 1 ms a frame
  ([Windows](../../windows/details/PERFORMANCE.md#memory-order)).
- **Two of the Mac edition's native builds of the game's libraries are used**, for speed: its `zlib` override module,
  over zlib-ng, and the AES of `crypto`, on AES-NI ([below](#zlib-aes-and-7-zip)). `png`, `jpeg` and `lua` are used
  too (not released), and gain no time. A PNG or a JPEG never comes by. Lua's own work isn't in the profiles
  of a song. The game's 473 scripts are Guitarcade's, the lessons' and the menus'. Over all of them, each driven by
  `libraries_test`, the native one takes what the game's own does, 1.4 to 1.9 s either way. Over a made-up loop it takes
  8% longer (the best of seven runs). The others are not used on x86-64: `efd`, `dsp`, the DSA check
  ([Mac](../../mac/DESIGN.md#libraries)). The game's own code for them runs. What the Linux build replaces
  (`linux/src/patch.c`: `rsl_install_overrides`): the `online` module's functions, two of the `audio` module's three,
  zlib's eight, four of AES, libpng's 26, libjpeg's 10, Lua's 106, the Vorbis decoder's three,
  Kiss FFT's three, twelve of the game's JSON ([below](#the-menus-pauses)), two that count its strings and three that look
  for a file (not released), and the built-in fixes'.
- **An import is a call**, with no thunk between. It goes to the host's own function for the C library, libm, libgcc
  and GNU libstdc++ (the `same` rows of `linux/darwin-imports.tsv`). Else it goes to the Darwin layer or one of the
  project's libraries (the renderer's, Cg's, Steam's).
- **The videos** are decoded by FFmpeg's Bink 2 decoder, in C, as the Mac edition's are (not released).
  - It takes 3.8 ms a frame over the 394 videos, on the Bazzite PC while it was busy with other work (2026-12-24). A
    video wants a frame each 40 or 42 ms.
  - RAD's own library, the game's in 1.24.0, takes 1.6 ms there, with its own vector instructions.
  - Our patch has the decoder's busiest loops in a form that compilers vectorize: one lesson's video decodes at 346
    frames a second, 155 before.
- **vDSP's FFT** (`vDSP_fft_zop`), which the game calls, is PFFFT's here (`linux/darwin/dw_accelerate.c` over
  `linux/third_party/pffft`). The Mac edition's calls go to Apple's Accelerate. PFFFT replaced a plain radix-2
  transform in C on 2026-12-08. A call with its copies in and out, measured alone (a benchmark outside the tree, the
  two on the same data, forward):

  | Points | Bazzite PC, radix 2 | PFFFT | Steam Deck, radix 2 | PFFFT |
  |---|---|---|---|---|
  | 1,024 | 13.7 us | 2.4 us | 23.4 us | 4.1 us |
  | 2,048 | 29.5 us | 5.1 us | 51.1 us | 9.4 us |
  | 4,096 | 63.0 us | 10.6 us | 109.3 us | 20.7 us |
  | 8,192 | 136.9 us | 22.6 us | 238.2 us | 42.0 us |

  - The results differ by a float's rounding (3e-5 on values of about 100).
  - The game's call is 4,096 points, at the tuner (the log's `[darwin] vDSP_fft_zop: 4096 points, by PFFFT`).
  - Not measured: how often it calls, and what the change takes off the note detection thread as a whole.
  - The game's own FFT (`dsp_fft`) runs as it is. It is the Mac edition's largest cost on the note detection thread.
- **vForce's `vcosf` and `vpowf`** are called far more.
  - At the tuner (2026-12-08, `--count`, 6,000 frames): 13.9 million and 3.6 million calls, 140,000 and 36,000 a
    second.
  - They are glibc's vector functions (libmvec), in SSE's four lanes. Before, each was four calls of `cosf` and
    `powf`.
  - A call takes 4.3 and 15.5 ns on the Bazzite PC (21.9 and 24.9 before), and 8.6 and 31.5 ns on the Steam Deck
    (34.8 and 46.1 before). At those rates that is about 2.3 ms of a second on the Deck, against 6.5 before.
  - Accuracy: within 2 units in the last place (cos) and 0.6 (pow) of double precision. The scalar functions are within
    0.6. vForce's bound is 4.
- **The audio threads**: the game's audio engine thread asks for real-time scheduling as it starts, round robin as
  PipeWire's own threads have it. It gets it from the scheduler, the desktop's portal or RTKit
  (`linux/src/audio_glue.c`, `linux/src/audio_common.c`). `RS_AUDIO_RT=0` leaves it an ordinary thread. On PipeWire
  each input the game opens is a stream with a loop and a real-time thread of its own
  (`linux/src/audio_pipewire.c`): ten with the mixer's channels.
- **Hook points** go through a stub on every call ([Hook points](#hook-points)).

## Results

### Against Rosetta

Not applicable: Rosetta is the Mac's. On Linux the Mac game's x86-64 code runs on an x86-64 CPU as it is, so there is
no translation to weigh against the original. The comparisons in its place follow.

#### Against the Mac edition

CPU, frames and memory are not measured. The guitar's delay from the string to the
game's sound was measured through the same 12-channel mixer and the same cable. The game was in its Tone Designer at
audio engine setting 1 (plucks, `tools/latency/loop_test.py`; [LOG.md](../LOG.md), 2026-11-28):

| | from the string to the game's sound |
|---|---|
| The Mac edition (Apple silicon, macOS) | 22.9 ms (22.0 to 24.1 of ten plucks); 38 ms at setting 4 |
| Linux (the Bazzite PC, PipeWire at 128 frames, the interface's default profile) | 23.8 ms (23.1 to 26.0 of eleven) |
| Linux, the interface's Pro Audio profile | 23.3 ms (21.9 to 25.0 of nine) |

The two are within a millisecond. On the default profile a start can come out several milliseconds worse
([Audio latency](#audio-latency)). The 23.8 ms was a good start.

#### Against the Windows game under Proton

Measured on the Bazzite PC ([LOG.md](../LOG.md), 2026-12-09):

- The two games ran one after the other on the same PipeWire graph. The 12-channel mixer was on its Pro Audio
  profile, with the guitar on its first input and the game's sound back on another through a cable. Plucks for 45 s
  (`tools/latency/loop_test.py`).
- Both games were at audio engine setting 1 (`LatencyBuffer=1`).
- This edition had the lean input queue and the render in the output's callback.
- The Windows game ran under GE-Proton 11 (`PROTON_USE_WOW64=1`). RS_ASIO 0.7.5 gave it PipeASIO 1.10.0, a PipeWire
  ASIO driver, at a fixed buffer. It had its own `ExclusiveMode=1` and `Win32UltraLowLatencyMode=1`.

| from the string to the game's sound | 128 frames | 64 frames |
|---|---|---|
| This edition | 21.4 ms (20.5 to 22.6 of 27 plucks) | 17.9 ms (16.6 to 19.5 of 21) |
| The Windows game under Proton | 27.1 ms (24.7 to 27.6 of 25) | 20.5 ms (19.2 to 21.2 of 20) |

- This edition is 5.7 ms ahead at 128 frames and 2.6 ms at 64.
- Halving the buffer took 6.6 ms off the Windows game and 3.5 ms off this edition.
- At 64 frames neither was quite clean. The player heard a pop from the Windows game, and something short of clean
  from this edition. PipeWire counted 15 errors on the Windows game's stream and 2 on this edition's output.
- The loop channel came in quiet: its loudest sample was under 400, where `loop_test.py` looks for a sound. So for
  three of the four figures `loop_test.py` read a copy with that channel eight times louder. The Windows game at
  128 frames it read as recorded.
- Frames, CPU and memory: not compared.
- What outside sources say of the route is under [JACK](#jack).

**Against Windows**: 21.5 ms through the game at 128 frames with ASIO. This figure is from outside the project
(RSModsPlus issue 81), not measured here.

### Renderer

OpenGL, in every release so far. The renderer's library runs its OpenGL path through EGL, on Mesa or NVIDIA's own driver
(`libRSSystemGL.so`; the program sets `RS_GL_BACKEND=gl`). There is no Metal on Linux to set beside it
([Mac](../../mac/PERFORMANCE.md#renderer) has the two side by side). The Vulkan renderer that is being built is
[below](#the-vulkan-renderer).

The picture's options cost GPU time. On the Bazzite PC's Radeon at 1920x1080, the Tone Designer at 60 frames a second
([LOG.md](../LOG.md), 2026-11-29):

| Render scale (`RS_METAL_SCALE`) | The GPU busy |
|---|---|
| 100% | 36% |
| 150% (2880x1620, scaled down to the window) | 72% |
| 200% (3840x2160) | 99% |

Sharpening at 100% (`RS_METAL_SHARPEN=100`) took 6 points more of the GPU's time at 1080p. The Log has no figure for
a render scale below 100%, MSAA, anisotropic filtering, low-latency presentation or Mesa's multithreaded OpenGL. The
switches are in [INSTALL.md](INSTALL.md#settings-and-switches).

- **MSAA** (`RS_METAL_MSAA`) is off by default on Linux, where the Mac's default is 4x. A GPU in a PC's processor pays
  for it, and Apple's doesn't (`linux/gl/picture_gl.c`). In Learn & Play at 1280x720 on the Linux Mint
  PC (HD Graphics 4600), 4x takes a four-player song from about 53 frames a second to 36.
- **Anisotropic filtering** (`RS_METAL_ANISO`) is 16x by default, as on the Mac. It is the least a texture gets that
  the game filters between mipmaps (`linux/gl/picture_gl.c`). On a Raspberry Pi's graphics the default is the game's own
  ([below](#a-raspberry-pi-5), not released).
- **Mesa's multithreaded OpenGL** (`RS_GL_MTENGINE=1`) is off by default, as on the Mac. It carries out the game's
  drawing calls on a thread of the driver's (`mesa_glthread`). NVIDIA's driver doesn't take the switch.
- **Low-latency presentation** (`RS_METAL_DRAWABLES=2`): with vertical sync, after each swap the shell waits for the
  GPU to finish that frame before it starts the next (`linux/src/upscale.c`), and no finished picture waits for the
  screen ([below](#the-picture-and-the-music)).

### The Vulkan renderer

Being built, not released ([how it works](../DESIGN.md#the-vulkan-renderer)). Measured beside OpenGL on 2026-12-25: both
games live, silent and without mods, a song played by the keyboard alone (DISCONNECTED). Milliseconds from one frame's
beginning to the next. The last column is what the game's thread, and all threads together, compute for a frame.

**The Ubuntu 26.04.1 PC** (Intel Core i7-7700, HD Graphics 630, Mesa 26.2.4, Wayland), 1920x1080 on its 120 Hz screen,
nothing else running, the first two minutes of a second play:

| | Frames a second | Median | 95% | 99% | 99.9% | Longest | Game's thread, all |
|---|---|---|---|---|---|---|---|
| The Mac game, Vulkan | 58.7 | 16.7 | 19.9 | 25.2 | 25.4 | 34.5 | 5.8, 9.1 |
| OpenGL | 62.2 | 15.7 | 17.5 | 17.9 | 22.2 | 30.8 | 8.5, 11.5 |
| Learn & Play, Vulkan | 75.5 | 12.7 | 16.6 | 20.4 | 22.0 | 27.7 | 6.3, 9.9 |
| OpenGL | 78.2 | 12.8 | 14.3 | 15.2 | 16.9 | 31.5 | 8.4, 11.5 |

- **Vulkan is slower there**: 6% fewer frames a second in the Mac game, 3% in Learn & Play, and its longer frames come more
  often. With Vulkan one finished picture waits for the screen. With two the Mac game had 61.5 frames a second, but each
  came on the screen 13 ms later, so one it is. The graphics chip also takes longer for the Mac game's frame: 14.8 ms
  against 13.7. One full-screen pass more is a part of that. How much was not measured. For Learn & Play's frame it takes
  the same.
- **The processor has less to do**: about a third less on the game's thread in the Mac game, a quarter less in Learn &
  Play.
- Graphics memory: 365 MB against 314 in the Mac game, 433 against 428 in Learn & Play.

**The Bazzite PC** (Ryzen 5 PRO 4650GE and its Radeon, Mesa 26.2.7), 1280x720 at 60 Hz on a desktop without a screen, beside
other work. The least disturbed of two or three runs each, two minutes of the song (Learn & Play's are first plays):

| | Frames a second | Median | 95% | 99% | 99.9% | Longest | Game's thread, all |
|---|---|---|---|---|---|---|---|
| The Mac game, Vulkan | 60.0 | 16.7 | 16.8 | 17.3 | 17.5 | 19.1 | 4.0, 6.6 |
| OpenGL | 60.0 | 16.7 | 17.0 | 17.2 | 17.6 | 19.3 | 6.4, 9.5 |
| Learn & Play, Vulkan | 59.8 | 16.7 | 16.8 | 18.2 | 41.5 | 50.7 | 6.7, 11.3 |
| OpenGL | 59.9 | 16.7 | 17.2 | 17.4 | 32.8 | 60.7 | 12.3, 19.7 |

**A first play**, a whole song from empty shader caches:

| | Made ready before play | Made in play | The song's longest frames, Vulkan | OpenGL |
|---|---|---|---|---|
| Ubuntu PC, the Mac game | 157 pipelines, 0.7 s | 16 | 173 (as the song ends), 34 | 172 (as it ends), 84, 40 |
| Ubuntu PC, Learn & Play | 221, 1.0 s | 4 | 59 (as it ends), 33 | 105, 52 (as it ends), 38 |
| Bazzite PC, Learn & Play | 221, 0.7 s | 4 | 60 (as it ends), 57 | 61, 45, two minutes of it |

In a second play none is made in play.

### The picture and the music

How old a picture is when it comes on the screen, and how the notes on it lie against the music (not released;
[DESIGN.md](../DESIGN.md#screen-and-window)). Measured on the Ubuntu 24.04 PC (Intel Core i7-4790S with its HD Graphics
4600 and Mesa 25.2.8; GNOME 46, where SDL 3 goes through Xwayland), 2026-12-24. Both games played the same 45 s of a
song in a window of 800x600 at 60 Hz, with vertical sync, made-up PipeWire devices, and the settings each game comes
with. Two runs each.

| | The Mac game: before | now | Learn & Play: before | now |
|---|---|---|---|---|
| From the song's clock being read to its picture on the screen | 48.9, 48.9 ms | 31.9, 32.0 | 64.5, 64.5 ms | 31.3, 31.3 ms |
| From a key in the main menu to its picture on the screen (the middle of 50) | 29.3, 41.1 ms | 40.6, 41.8 | 70.9, 72.5 ms | 40.1, 41.4 |
| Refreshes with no new picture, of the 2,700 in 45 s | 4 to 9 | 4 to 13 | 2 to 7 | 1 to 8 |
| Steps of the highway on the screen more than 10 ms off, in a minute | 24, 19 | 19, 16 | 19, 13 | 3, 7 |
| Processor time, of one core | 83, 84% | 83, 82% | 151, 149% | 150, 149% |

- "Before" is the same program with `RS_WAIT_FIRST=0`, `RS_MODS_NOTE_SYNC=0` and `RS_AUDIO_WAKE=0`. The keys' "before"
  is the program as it was.
- "On the screen" is when Xwayland's answer for the picture comes. The desktop's own time after it is the same for both
  games.
- The Mac game's keys took 29 or 41 ms before, by how many finished pictures happened to wait.
- The refreshes with no new picture are pictures the desktop shows late, though the game was done in time. They vary
  from run to run, so all runs are in that row. The Mac game has a few more now, 8.5 on average in ten runs, where it
  was 6.3 in seven: one picture less waits, to bridge a late one. Learn & Play has fewer: 3.3 in eleven runs, 4.6 in
  five before.

**The graphics driver's version** decides what there is to gain on X11. Mesa up to 25 lets two finished pictures wait,
and Mesa from 26 on one. Tried with a small window in Learn & Play's order (the clock read, 9.5 ms of work, then the
drawing into the window) at 60 Hz, not with the games. From the clock to the screen, two runs each:

| Mesa | On | Before | Now |
|---|---|---|---|
| 23.2, 25.2.8, 25.3.6 | AMD, gamescope | 66 ms | 33 ms |
| 26.0.3, 26.2.4, 26.3.1 | AMD, gamescope | 33 ms | 33 ms |
| 26.2.4 | Intel, GNOME 50 through Xwayland | 33 ms | 33 ms |

**The notes on the screen against the music**, Learn & Play's compared with the Mac game's (the sound of both runs laid
on the song's clock, and each run's own time from that clock to the screen):

| Learn & Play's sound | Before | Now |
|---|---|---|
| Exclusive mode through ALSA, as the game comes (the PC's own sound card) | 31, 29 ms later | 0.7, 0.8 ms sooner |
| `ExclusiveMode=1` through PipeWire (`RS_AUDIO_EXCLUSIVE=0`) | 24.0, 24.0 ms later | 0.4, 0.4 ms sooner |
| The same, on the PC's own sound card | not measured | 0.3, 0.3 ms sooner |
| `ExclusiveMode=0` | 15.0, 15.0 ms later | 0.4, 0.4 ms sooner |

**The notes against the song's own sound as it leaves the program**, with the game's Display Lag Correction at 0: 10 ms
late in both games now. It was 27 ms in the Mac game and 51 ms in Learn & Play (`ExclusiveMode=1` through PipeWire).
The screen's own time and the sound card's come on top. So with a new profile's 50 the notes are about 40 ms before the
sound, and 10 is the better number to begin with ([INSTALL.md](INSTALL.md#the-notes-and-the-music)).

**In a song slowed down** the notes keep their place. With Note timing at 100 they moved by 100 ms of the clock's in
the Mac game, with Riff Repeater's slider at 100, at 88 (0.74 of the song's speed; two runs), at the steps between, and
at 68 (0.51; one run). It was the same in a song at 1.2 of its speed, with rearmed-mods 0.23.0. In Learn & Play it was
108 ms: the 100, and the 8 that line its notes up with the Mac game's.

With `ExclusiveMode=0`, the song's clock was 1.5 ms or more off from one frame to the next in 15.8 and 16.0% of frames
before, and in 0.1 and 0.2% now. The Mac game has 0.1 to 0.3%.

**Gaps in the sound** in exclusive mode, in two minutes of Learn & Play after its start: 25 and 60 of 2.7 ms before, none
in four runs now ([DESIGN.md](../DESIGN.md#audio)). The song's clock fell behind the PC's by 55 and 98 ms in 45 s with
them. It keeps to it now.

**The guitar's delay** hasn't grown (from the game's input to its output, as `linux/latency_test.py` measures it): 37.0 ms
in the Mac game and 26.0 ms in Learn & Play, as before, and 31 to 34 ms with `ExclusiveMode=0` (34 to 37 before). In
ALSA's exclusive mode it wasn't measured. The game writes no further ahead of the card there than before (5.6 to 6.9 ms;
5.5 to 8.3 before).

**At the PC's limit** the pictures on the screen in a second, two runs each:

| | Before | Now |
|---|---|---|
| Learn & Play, its own work on a frame about as long as a refresh | 58.9, 56.9 | 59.1, 58.6 |
| The Mac game at 1280x720, the graphics card 98% busy | 57.0, 56.4 | 58.0, 55.8 |
| Learn & Play at 1280x720, the graphics card 99% busy | 55.1, 55.8 | 57.9, 55.7 |
| The Mac game full screen at 1080p, drawn at half that size | 59.3, 57.6 | 57.9, 58.3 |
| Learn & Play full screen at 1080p, the same way | 29.2, 29.6 | 30.3, 29.8 |

**On Wayland itself**, on the Ubuntu 26.04.1 PC (GNOME 50, HD Graphics 630, a 120 Hz screen), a small window with
made-up work, from the beginning of a frame to the screen (`wp_presentation`):

| | As it is | Low-latency presentation |
|---|---|---|
| 60 Hz | 37.4, 37.4 ms | 20.9, 20.8 ms |
| 120 Hz | 32.5, 32.5 ms | 24.6, 24.6 ms |

GNOME keeps one frame more itself where the graphics card runs slowly. It is 66 ms at 60 Hz then.

**On an X server of its own**, with no desktop in between, on the same Ubuntu 24.04 PC: from the song's clock being read
to its picture on the screen, full screen at 800x600. Every refresh had a new picture, but for the Mac game's with
low-latency presentation (six in 45 s had none).

| | Before | Now | Low-latency presentation |
|---|---|---|---|
| The Mac game | 32.9 ms | 32.7, 32.7 ms | 15.2 ms |
| Learn & Play | 48.2 ms | 31.9, 31.9 ms | 31.9 ms |

- In a window on a 1080p screen it is 32.6 ms in the Mac game and 31.8 ms in Learn & Play.
- Learn & Play's own work on a frame and the graphics card's don't fit in one refresh together on this PC. So with
  low-latency presentation it went back to one waiting picture.

**With a fixed rate** of 60 frames a second (`RS_FPS=60`), which waits for its own clock and not for the screen, a picture
is there 15.0 and 15.8 ms after the song's clock was read in the Mac game, and 13.8 and 16.2 ms in Learn & Play. Some
refreshes have no new picture then, as the two clocks drift past each other: 10 in 45 s in the Mac game, 17 and 38 in
Learn & Play.

### HDR

HDR (`RS_HDR`, not released) costs graphics work: the back buffer has 64 bits a pixel, and the frame two more passes.
The Mac game's main menu on the Bazzite PC's Radeon, 1920x1080 with no display and `RS_FPS=1000`, on 2026-12-24. Each is
the mean of runs of 9,000 frames, the first 2,000 left out:

| HDR | Frames a second |
|---|---|
| before HDR was there (three runs) | 104 |
| off (three runs) | 115 |
| Auto HDR (one run) | 75 |
| Real glow (one run) | 60 |

- Other programs used the processor and the graphics meanwhile, so the first two rows differ by that alone. A second
  run of each level came at three times the load and isn't here.
- With HDR off, no pass, target or shader is another than before. The shell's passes gave the same bytes as the version
  before at each render scale, sharpening and anti-aliasing tried. So did recordings of both games' OpenGL calls, frame
  for frame, and the title screens gave the same pictures once they had faded in.
- Vivid colours costs nothing: the frame is the ordinary one.
- A song wasn't measured, nor a graphics card of its own.

### A Raspberry Pi 5

Measured on 2026-12-24 (64-bit Raspberry Pi OS 12, V3D 7.1, Mesa 24.2.8), with no game running. One recorded frame was
drawn over and over through the arm64 `libRSSystemGL.so`, without a window. The recordings are 1280x720. For the other
sizes the pictures as large as the window, and their halves, were scaled. So these are the graphics chip's times alone.
They leave out the game's own work, the desktop and vertical sync.

| Milliseconds a frame | 1920x1080: 1.24.0 | now (not released) | 1280x720: 1.24.0 | now |
|---|---|---|---|---|
| Learn & Play, a song's highway | 60.5 | 47.5 | 33.0 | 23.8 |
| The Mac game, a song's highway | 63.0 | 50.1 | 34.3 | 25.5 |
| Learn & Play, a busier one\* | 70.0 | 52.5 | 37.6 | 26.5 |
| Learn & Play, the song list\* | 62.5 | 54.0 | 31.4 | 26.6 |

\* Now: with every texture at 1x, as these recordings don't have the game's own filtering. In the first row, where it
is known, it took 1.6 ms more than 1x at 1920x1080.

- **Shading is the limit.** Moving pictures between the chip and memory, and all vertices, are at most 10.5 of a frame's
  70 ms at 1920x1080. 720p takes a little over half of 1080p's time.
- **Texture filtering at 16x** took 10 to 15 ms of a song's frame at 1920x1080. So the default there is the game's own
  (`RS_METAL_ANISO=1`): 1x for most textures, and 2x or 4x for one in eight in Learn & Play, one in four in the Mac
  game.
- **What nobody reads** is neither loaded nor stored (`RS_GL_TILES`, [DESIGN.md](../DESIGN.md#renderer)). It takes 3 ms off
  Learn & Play's frame at 1920x1080 and 1.5 ms off the Mac game's.
  - By the chip's counters no picture is read back into it any more. Pictures loaded and stored went from 115 to 80 MB a
    frame in Learn & Play's song, 143 to 95 in its song list, and 80 to 61 in the Mac game.
  - The picture is the same byte for byte on the Pi, in every frame measured. On the Bazzite PC, with what is given up
    filled with magenta, 6,500 pictures from seven recordings of both games are the same too. Both games were run there
    to a song's highway that way, with no magenta in their pictures.
  - A frame costs 120,000 to 170,000 more processor instructions, 3 to 7% of what the drawing calls take. So it is off on
    a PC, where it wins nothing.
- **The game's depth of field** blurs the stage behind the highway. Off, both games leave out five passes a frame
  (Learn & Play 17 instead of 22, the Mac game 16 instead of 21, run on the Bazzite PC). The stage stays sharp, and the
  highway, notes and texts look the same. Without those passes Learn & Play's frame took 10.5 ms less of 55 at
  1920x1080.
  - `EnableDepthOfField=0` in `Rocksmith.ini` counts only with `VisualQuality=3` (custom). The Low quality has it off
    too, with smaller textures.
- **Left**, at 1920x1080:
  - Learn & Play's last two full-screen steps as one: 2.1 ms.
  - The depth of the stage and of the highway, written for nothing: 0.7 ms each. The games never say that they are done
    with them, and in a few frames at the start both do read them.

### zlib, AES and 7-Zip

The game's zlib, AES and LZMA decoder against the Linux build's (zlib-ng; AES-NI; the LZMA SDK's of today). Measured in
`linux/test/crypto_test.c` on the Bazzite PC, 2026-12-08, and the archives of 7-Zip on 2026-12-24. Each side had the
same inputs and gave the same results.

| | The game's | The Linux build's |
|---|---|---|
| Inflating 68,014 blocks, 3.7 GB (49 of the game's archives and made-up streams) | 7.91 s | 4.12 s |
| AES-CTR, 4 MB (the songs' files) | 19.9 ms | 4.0 ms |
| AES-CFB, 4 MB (the archives' tables) | 18.1 ms | 2.5 ms |
| Unpacking the 1,396 files of the game's ten 7-Zip archives, 109 MB (not released) | 1.49 s | 0.79 s |

zlib and AES change little in a run, as little of the mounting is either. Mounting the PC's library of 1,987 archives
took 3.30 and 3.58 s, against 4.16 and 3.48 s before. That is two runs each, offscreen, with `RS_MODS_LOG=1`, and
within what runs differ by. A song's start inflates and decrypts more (its sound banks, its arrangements). It hasn't
been timed.

The 7-Zip archives are the start's: most of their files are unpacked in its first seconds, by the game's loading
threads. In the game, medians of three starts of each, the checksums with them, in CPU time:

| | Files | PC | By the game's own decoder | By the native one |
|---|---|---|---|---|
| The Mac game | 1,219, 67 MB | the Bazzite PC | 1.28 s | 0.75 s |
| Learn & Play | 1,428, 73 MB | the Bazzite PC | 1.43 s | 0.80 s |
| Learn & Play | 1,428, 73 MB | an i7-7700 with Ubuntu 26.04 | 1.28 s | 0.62 s |

**The start of both games**, 1.24.0's and with all that isn't released yet, on that second PC with nothing else running
(2026-12-25). Four runs of each, taking turns, offscreen and silent, the files in the page cache; medians:

| | Learn & Play, 1.24.0 | now | The Mac game, 1.24.0 | now |
|---|---|---|---|---|
| The title takes keys after | 2.52 s | 2.25 s | 2.46 s | 2.11 s |
| CPU time in the first five seconds | 5.8 s | 4.4 s | 3.6 s | 3.2 s |
| CPU time of the whole route | 55.2 s | 46.5 s | 23.2 s | 22.6 s |

- The route: the title, a small profile, Learn a Song and back twice, the main menu. It takes 130 s in Learn & Play and
  100 s in the Mac game.
- In the menus no frame took more than 60 ms, in either game and with either version.
- With a profile of 1.2 MB and 208 archives of songs, Learn & Play has a few longer ones, and as many as before. On the
  Bazzite PC, while it did other work too: into Learn a Song 66 and 58 ms in 1.24.0, and 69, 74 and 151 now; at a song's
  start 266 and 153 ms, and 88, 189 and 65.
- The libraries are a part of it: 7-Zip alone is about half of what Learn & Play saves in the first five seconds.

On arm64 the same AES runs on that processor's instructions, where it has them (a Raspberry Pi 5 does, a Pi 4
doesn't; not released). `make -C linux check` holds it to the reference code and to the published answers
(`aes_test`). It was run under qemu-user alone, so its speed on a real arm64 PC isn't measured.

### Vorbis

The sound engine's Vorbis decoder, one for both games (not released), against each game's own. CPU time for one second
of a song's sound (48,000 frames, stereo), measured on the Bazzite PC on 2026-12-24 while it was busy with other work,
busier for the first row:

| | The game's own | The one both share |
|---|---|---|
| The Mac game, on x86-64 | 2.7 ms | 2.0 ms |
| Learn & Play, translated | 3.9 ms | 1.4 ms |

A song plays one such stream, and a menu a few, so neither game's player notices it. Learn & Play's own took 9.5 ms
before its SSE instructions were the processor's ([the recompiler's SSE](../../recompiler/README.md#sse)). On arm64 it
isn't measured: there the Mac game's own decoder was translated too.

Kiss FFT, the sound engine's FFT (not released), gains no time. A transform of 4,096 numbers takes 37 us in the release
both games have now. Learn & Play's own, translated, took 27 to 30. In the Mac game on x86-64 the game's own copy, built
with its own shortcuts, is twice as fast. All of them are too little to notice: 0.2% of a core at most.

### The busiest functions

112 of the Mac game's own functions are native on x86-64 too (not released;
[Design](../DESIGN.md#libraries)), so that both games run the same parts as code that can be read. They stand in for
machine code that is as fast. Measured on 2026-12-28 on the i7-4790S with Ubuntu 24.04, its clock held at 3.2 GHz: a
whole song by scripted keys, 205 s at 60 frames a second, 800x600, offscreen and silent, taking turns. CPU time of the
whole game:

| | CPU time | Of a core |
|---|---|---|
| The game's own (their switches at 0) | 74.2, 74.3, 74.4, 74.5 and 74.5 s | 36.3% |
| Native, as they were first | 77.0, 77.2, 77.6 and 77.7 s | 37.7% |
| Native now | 74.9, 75.4 and 76.0 s | 36.8% |

- What was won back: a stub that saves only the registers such a function is given (1.2 s), then an object's memory
  asked for while the one before it is worked on, and the reverb's lines read in runs (0.7 s).
- Half a point of a core is left. The processor's counters lay it to the code's size and place: 10% more misses of the
  instruction cache, and 75% more of the instructions' addresses, as the game's code is on huge pages and the
  program's isn't.
- On arm64, where they stand in for translated code, they are not measured.

### The menus' pauses

How long the game stands still as a page of the menus opens. Most of it was the game reading its JSON, which the app
now does itself ([Design](../DESIGN.md#libraries)). Measured on 2026-12-24 on an i7-4790S with HD Graphics 4600 and
Ubuntu 24.04, at 800x600 and 60 frames a second, with a player's profile of 1.6 MB of text. The page was opened and
left four to six times a run, by scripted keys. The figure is the longest frame after the key, the middle one of a run.
Two runs or more each way agree within 7 ms:

| | Before | Now |
|---|---|---|
| Learn a Song opens, 1,949 song archives | 262 ms | 127 ms |
| Learn a Song closes, which saves the profile | 182 ms | 54 ms |
| Learn a Song opens, 185 archives | 55 ms | 36 ms |
| It closes | 178 ms | 52 ms |
| Lessons opens, 1,949 archives | 253 ms | 28 ms |

- Not all of it is JSON. The save is compressed at zlib's level 5, not 9, and is as small. The time zone's file is read
  once, not for every song. With these alone (`RS_NATIVE_JSON=0`) Learn a Song closes in 150 ms.
- What is left as Learn a Song opens has no one cause: a row is made for every song.
- With Seven-String Guitar on, a tuning's name is the game's own code: about 35 ms more with 1,949 archives, by a
  profile.
- On arm64 the same functions are native, and were not measured in the game.

### Shader preparation

Not applicable: there is no shader corpus and no warm-up at install.

- On OpenGL the Cg library hands the game's ARB assembly programs to the driver, as NVIDIA's runtime does. That is its
  `arb` backend, the default off Metal (`shims/cg/src/cg_shim.cpp`). Mesa compiles them.
- The Cg library's pair cache serves its GLSL backend. It is off here (`RS_CG_PAIR_CACHE=0`, set by
  `linux/src/main.c`).
- Stalls at a first play are under [The Vulkan renderer](#the-vulkan-renderer), for both renderers. Mesa's own shader
  cache keeps the programs, so a second play has none of them.

### Against the Windows port

Not measured: Learn & Play on Linux hasn't been compared with this edition yet
([Learn & Play's route](#learn--plays-route)). The Windows game under Proton is under
[Against the Windows game under Proton](#against-the-windows-game-under-proton).

## Audio latency

The delay a player hears: from a sound at the guitar's input to the game's sound at the output, with the game hearing
the input through a tone.

- All at 48,000 Hz, in the Tone Designer, from the Log ([LOG.md](../LOG.md)).
- The runs of 2026-11-28 were at the game's audio engine setting 1 (`LatencyBuffer=1`: the output 128 frames a call,
  its ring 256). The later entries don't give the setting.
- A figure is the middle of a run's clicks or plucks, as the tools print it. A range is the spread the Log gives, of
  plucks in one run or of starts.
- What a player sets for it: [INSTALL.md](INSTALL.md#audio-latency). How the audio layer works:
  [DESIGN.md](../DESIGN.md#audio). How it is measured: [How it is measured](#how-it-is-measured).

### Through an interface and a cable

The Bazzite PC, 2026-11-28, `latency_test.py --interface`. The mixer's cable goes from one of its stereo outputs to a
stereo input. The game hears the loop's left channel and plays on the right alone. A click is played on the left, and
the interface records both through one converter. Each figure is a separate start of the game:

| Linux, audio engine setting 1, PipeWire at 128 frames | from the interface's input to its output |
|---|---|
| the interface's default profile | 27.1, 28.2, 29.0, 29.0, 30.2 ms |
| the default profile, `RS_AUDIO_INPUT_LEAN=1` | 26.1 ms, three starts of three |
| the Pro Audio profile | 25.4 ms, five starts of five |
| the Pro Audio profile, `RS_AUDIO_INPUT_LEAN=1` | 22.7 ms, eight starts of eight |

- **The profile.** On the default profile PipeWire drives the interface's input and output as two devices, each on its
  own timer. Where the two fall against each other is set again at each start. On Pro Audio they share one clock, and
  every start is the same.
- **The lean input queue** (`RS_AUDIO_INPUT_LEAN=1`, the installer's Lower guitar latency) keeps no spare slot of
  guitar input (2.7 ms at 128 frames).
  - A read that finds the next slot not there yet waits for it, by the clock, up to three tenths of an output buffer
    (0.8 ms) (`tools/ws7/recomp/overrides/src/audio_in.c`).
  - Until 2026-12-10 it counted its 40 µs naps instead, and a nap lasts longer than it asks. On a thread that is not
    real-time (`RS_AUDIO_RT=0`, or where RTKit refuses), Linux adds 50 µs of timer slack to each. So the 0.8 ms took
    2.0 on the Bazzite PC, most of a 2.7 ms period. By the clock it takes 0.9.
  - Without the wait, it read the queue empty hundreds of times a start.
  - A player played three quarters of an hour of songs on Pro Audio with it. The queue's log had no empty reads, and
    nothing was heard.
  - Eight waits that end with nothing take the spare slot back. It is given up again once half a minute has passed
    with it full at every block's read, never needed. Before that rule, a Steam Deck's session kept the spare from a
    start's first seconds to the end. The queue stood a slot higher for most of it: the sound read 3.6 ms old, where it
    had been 1.5.
- **Clicks against plucks.** Clicks read about 2 ms more than plucks. A click's edge is sharp; a pluck's is not.
- **A smaller buffer** (`RS_AUDIO_FRAMES=64`) took nothing more off on Pro Audio. What is left is mostly the game's own
  blocks: its 128-frame input slots, its 256-frame engine block and its output ring.

### From the string

Plucks, with `tools/latency/loop_test.py`. The tables are under [Against the Mac edition](#against-the-mac-edition) and
[Against the Windows game under Proton](#against-the-windows-game-under-proton).

The first Linux run of it said 35.7 ms. The 12 ms more were the USB audio driver's. A switch was still set from
finding out why this mixer was silent: `quirk_flags`, PLAYBACK_FIRST, which has the driver send its whole queue of
output packets ahead of the sound. A click sent round the cable through a bare PipeWire link, with no game, showed it:
22.9 ms a trip at 128 frames with the switch, 13.9 ms without. A restart cleared it. Worth knowing for anyone who
tries that switch on a device with implicit feedback.

### The game alone

`latency_test.py` without `--interface`. A second, windowless copy of the game runs between two made-up PipeWire
devices: a loopback pair as its input and a null sink as its output.

- 15.6 ms from its input to its output at PipeWire's 128 frames, the same for every click (15.6 to 15.8 of twelve,
  three runs; 2026-11-28).
- The same with the program built in the Ubuntu 22.04 container.
- 15.6 ms at 64 frames (2026-11-29).

No layer stands between the game and the sound system there: the game's Core Audio calls are PipeWire streams.
PipeWire's own figures for the interface (a buffer and 64 frames each way) add 8 ms, for 23.6 ms, with the converters
and USB besides. The plucks then gave 23.3 and 23.8 ms.

### The render in the output's callback

`RS_AUDIO_ONE_CALLBACK=1`, a trial ([DESIGN.md](../DESIGN.md#audio)). Measured on the Bazzite PC, with made-up
devices, PipeWire at 128 frames and `LatencyBuffer=1` (2026-12-08, `latency_test.py --cable`).

The game's sound engine renders a block when the output asks for it, with the input that has come by then. Its own
thread renders a block as soon as the ring has room, a period ahead of its playing. So the callback is one period
less, in either input queue:

| through the game, twelve clicks | the engine's thread | the output's callback |
|---|---|---|
| the input queue as it is | 15.7 ms (15.7 to 15.8) | 13.0 ms (13.0 to 13.1) |
| `RS_AUDIO_INPUT_LEAN=1` | 13.0 ms (13.0 to 13.1) | 10.3 ms (10.3 to 10.5) |

- A render took 0.09 to 0.14 ms on average and 0.8 ms at the worst, on either thread. The output's period is 2.67 ms.
  None took half of it, and nothing ran dry.
- With the lean queue, the callback's runs had 3 empty reads of the input queue in about a minute. The thread's had
  none.

A render can take longer than a period. On a Steam Deck one took 31 ms at a song's start. While the render was in the
callback, it held PipeWire's cycle as long. So the input and every stream with it ran late, and the sound broke up
for a few seconds while the input queue settled.

So the callback now asks the engine's thread for the render, and waits three quarters of its period at most. Tested
with a render held 30 ms every five seconds (`RS_AUDIO_TEST_STALL=30`, [TESTING.md](../TESTING.md#measured-runs);
made-up devices, the lean queue, 2026-12-08):

- The output went on without the held render, for the 11 or 12 periods it lasted, each time.
- Through the game it measured 13.0 ms (10.5 to 13.0). The engine's thread, held the same way, measured 15.7
  (13.1 to 15.7).
- Without the test's holds: 10.3 ms, as when the render was in the callback.

Through the interface on Pro Audio (`latency_test.py --interface`, `RS_AUDIO_INPUT_LEAN=1`, the same day), the callback
took nothing off. Either way it was 22.7 ms in nearly every start, over eighteen starts. A start now and then gave
20.1 or 25.4, either way, as PipeWire placed the game's streams in its cycle. With the made-up devices PipeWire's own
path is another, and the period showed there alone. For the fix, see [Where the period is](#where-the-period-is).

### Where the game's share goes

`RS_AUDIO_EDGE_TRACE=1` ([TESTING.md](../TESTING.md#measured-runs)) times a click's edge from the game's input
procedure to its first loud sample in the output's callback.

- 9.7 to 14.3 ms with the engine's thread, and 7.8 to 11.6 with the render in the callback, by where the click falls
  in the blocks.
- What the engine reads of the input had come 0.1 ms before (the queue's own log).
- The rest of the 22.7 ms, about 10 to 12, is PipeWire's and the interface's at 128 frames. A click round the cable
  through PipeWire alone took 10.3.
- The game's part is Wwise's. It works in blocks of 256 frames, compiled in, and holds about one block more (its
  voices, or the tone's effects). The engine at one refill per voice (`RS_AUDIO_RING_SPLIT=0`) held the same.

Tried and taken out on 2026-12-08, as neither took anything off through the interface:

- One PipeWire node for the game's output and inputs: a `pw_filter`, as a JACK client is one, so that a cycle's input
  is handed in before its output is asked for. It gave 22.7 ms, and the desktop's volume for the game was lost with
  the stream.
- The lean queue waiting for a slot due within the wait. The engine's read already had the newest.

### The render's own time

The mixer, lean queue, 128 frames, 2026-12-08.

- 0.09 to 0.13 ms a render on average in either mode. The worst was 0.5 to 0.8 ms, against the output's 2.67 ms. None
  took over half.
- Timed with what the slowest waited for:
  - no lock of the layer's held it (0.007 ms in five seconds at most);
  - page faults came only in the first seconds (20 in the worst then, none from disk);
  - it was not put off the processor for another thread.
- Its worst are the lean queue's own waits for the guitar's next slot. Those were in 40 µs naps, up to 0.3 of the
  output's buffer (0.8 ms at 128 frames).
- Rendering faster takes nothing off. The time goes to Wwise's blocks, not to the work in them.
- A start of 20.1 ms instead of 22.7 came only with the render in the callback: 8 of 28 starts, against none of 13 on
  the engine's thread. It is not the interface waking. With the mixer held open by other streams the starts still
  varied: one of six at 20.1 in the callback, one of six at 25.4 on the thread.

### Inside the engine, and outside it

The mixer, lean queue, render in the callback, 2026-12-08. A capture outside the tree recorded every frame the
engine read and every frame the output played, with the render each belonged to.

- **Inside the engine**: from the engine's read of a click to that click in its output took 366 frames (7.6 ms). That
  is one block of 256 and 110 more. It was the same in every click of every start: the starts of 20.1 ms and of 22.7,
  with `RS_AUDIO_RING_SPLIT=0`, and with the test tone's rack and loop pedal taken out (367 to 368). The Tone Designer
  keeps an amp and a cabinet, so whether the 110 are theirs is not known.
- **Outside the engine**: with the engine passed by (the output's callback playing the newest input, the game's own
  streams), PipeWire and the interface took 10.1 ms in 7 starts of 20, and 12.8 in 13. With the mixer held open too:
  1 of 6 at 10.1. PipeWire's graph was alike in both: the interface's input driving, its output and the game's two
  streams following.

So the period a start gains or loses is PipeWire's and the interface's, decided as the streams join. It is not the
engine's: 20.1 is 10.1 and 10.0, and 22.7 is 12.8 and 9.9. The game can't see which it got, as PipeWire's delays read
the same, and can't move it.

### Where the period is

The same PC and mixer, 2026-12-08. This found the period, and a setting that takes it off.

- The kernel's figures for the interface's output (`/proc/asound/cardN/pcm0p/sub0/status`, `delay`) held 288 to 352
  frames in the starts of 10.1 ms, and 384 to 496 in those of 12.8. The input's were alike in both. So in a slow start
  PipeWire keeps one more period queued for the interface's output.
- On Pro Audio, PipeWire drives a card by its interrupts (`api.alsa.disable-tsched`). The output's fill stays where the
  start put it.
- Neither the game's streams (no buffer left waiting in either, no async link) nor the card's periods (2 in place of 3)
  made a difference.

The fix: drive the card by PipeWire's timer, with USB's batch handling off. A WirePlumber rule for the interface's two
nodes:

    monitor.alsa.rules = [ { matches = [ { node.name = "~alsa_.*Blender.*" } ]
                             actions = { update-props = { api.alsa.disable-tsched = false
                                                          api.alsa.disable-batch = true } } } ]

| The mixer on Pro Audio, `RS_AUDIO_INPUT_LEAN=1`, 128 frames | as PipeWire has it | with the rule |
|---|---|---|
| the game's streams alone (the engine passed by) | 10.1 ms in 7 starts of 20, 12.8 in 13 | 10.1 ms, 7 starts of 7 |
| the game, the render in the output's callback | 20.1 ms in some starts, 22.7 in most | 20.1 ms, 5 starts of 5 (\*) |
| the game, the engine's thread | 22.7 ms in most starts | 22.7 ms, 2 starts of 2 (\*) |

(\*) With `api.alsa.headroom = 0` in the rule as well. The streams alone gave 10.1 ms with it and without it.

- PipeWire's error count for the interface grew by 3 or 4 a start, as without the rule. It didn't grow at all in two
  minutes of the game's sound.
- The timer alone (batch handling on) put every start at 11.5 ms, between the two. With its headroom 0 as well, there
  were hundreds of errors a start.
- So with the rule, the render in the output's callback is a period sooner than the engine's thread through the
  interface too.
- 64 frames on the rule: the streams alone 8.7 ms, the game 18.7 to 20.1, with dozens of errors and dropped clicks a
  start. There is little to gain, as the game's 128-frame input slots and 256-frame blocks stay.
- On a Steam Deck the rule takes off more ([A Steam Deck](#a-steam-deck)).

The installer has the rule as **Steady latency for USB audio** (`RS_AUDIO_USB_STEADY`,
[INSTALL.md](INSTALL.md#audio-latency)). It covers every USB audio device's nodes (`alsa_input.usb-…`,
`alsa_output.usb-…`). With it in place, a start renders in the output's callback unless `RS_AUDIO_ONE_CALLBACK` is
set.

### Through the Real Tone cable

`latency_test.py --hears Rocksmith`: one of the mixer's outputs into the cable, the game on the cable and the
profile in cable mode, the rest as above. The rule was on the cable's node as well.

| The cable into the game, the mixer out | as PipeWire has it | with the rule |
|---|---|---|
| the game, the render in the output's callback | 23.0 ms, 1 start | 21.0 ms, 2 starts of 2 |
| the game, the engine's thread | 23.7 ms, 1 start | 23.0 ms, 2 starts of 2 |

The cable is a second clock beside the interface's. In the output's callback the lean queue held two slots of the
cable's sound when the engine read (5.3 ms), with the rule or without. On the engine's thread it held one to two (1.0
to 1.4 on average). Not tried: other interfaces, and a played session of songs.

### PulseAudio

The Bazzite PC, made-up devices at 64 frames, 2026-11-29: 31.6 ms through PipeWire's PulseAudio service, where
PipeWire's own API takes 15.6. The input queue kept room for PulseAudio's 256-frame fragments then, and had no empty
reads.

PipeWire's PulseAudio service on the Bazzite PC asks in its graph's quantum (256 frames there), with two of the game's
buffers as the latency, or four steps. The delay is about the same either way: 18 to 26 ms by the client's latency,
from start to start.

On a PulseAudio daemon (the Arch desktop) the player plays in exclusive mode, measured under
[Exclusive mode](#exclusive-mode).

### PulseAudio itself

The Linux Mint PC (Linux Mint 21.3, PulseAudio 15.99.1, the PC's own output, the Real Tone cable), 2026-12-12. The
delay from the string has not been measured there. These are figures from the game's log:

- Starts of about two minutes at the main menu and Learn a Song's song list, at 128 frames (LatencyBuffer 1), the
  threads real-time, with `RS_AUDIO_LOG=1`.
- The counts are the guitar input queue's trims and empty reads. "At least" means the log's last count was a
  hundred's.

**One step of the game's buffer, two as the latency**, as the stream first asked:

- A PulseAudio client that plays silence and asks the same way was asked for 128 and 144 frames by turns (6.5 ms by
  its latency).
- When a request goes more than a buffer beyond what the last one left, the game is asked for two buffers in a row.
  At a ring of 256 frames the second can find it empty. The client counted 542 such in 30 s.
- Two starts so trimmed at least 5,000 and 600 times. The second had the render in the output's callback.

**Steps of 128 frames, four as the latency** (8.0 ms in PulseAudio's buffer by the game's log, 8.5 ms by the
client's):

- PulseAudio mostly asked for 128 frames each time. In some starts it asked for 128 to 256 from the first second. The
  client counted none or 5 in 30 s.
- Of seven starts so, four trimmed 12 to 188 times.
- Two trimmed at least 4,000 and 12,200 times. In the one whose requests were counted, PulseAudio's output ran dry
  soon after the song list opened. From then to the end it asked for about 384 frames every 8 ms on average. About one
  in three of the game's calls found the ring empty (about 630 of 1,876 in five seconds).
- In one, the requests stayed at 128 frames, and the queue trimmed and ran empty by turns, at least 5,400 and 5,000
  times. The input's pieces and the output's requests, which PulseAudio times apart, fell together.

**With the render in the output's callback** (`RS_AUDIO_ONE_CALLBACK=1`), and 384 frames asked for at a time on
purpose: the calls finding the ring empty went from 625 of 1,875 in five seconds to none. A few remained at the main
menu and at a stall ([Stalls of 0.4 to 0.5 s](#stalls-of-04-to-05-s)). With it, a start whose requests grew after its
output ran dry trimmed and ran empty about 60 times a second from then on.

PulseAudio's backend now has both: steps of 128 frames with four as the latency, and the render in the output's
callback.

**With a slot more in the queue as well**, as it had before the guitar's input was handed over as the output asks
([The hand-over](#the-hand-over)). Nine starts, two of them a test build's with the same switches:

- Seven trimmed 2 to 53 times and found nothing to read 1 to 31 times.
- In two, after the output had run dry, the queue trimmed about 12 and 43 times a second from then on, and ran empty
  about 9 and 26.
- The sound read was 3.2 to 6.1 ms old on average in the nine. In six starts without the slot and without the queue's
  turns it had been 2.2 to 3.9.

**The game's buffer at 384 frames** (LatencyBuffer 3 and `RS_AUDIO_FRAMES=384`). The stream's latency is two of
them, 16 ms, with 10.7 of it in PulseAudio's buffer. In the first second the requests were 128 frames, but for 3 of up
to 256. The output never ran dry. The queue was empty 814 times and never trimmed.

**Room in the queue for PulseAudio's whole request**, in a version that kept it. PulseAudio went on to ask for up to
448, 640 and (at LatencyBuffer 2) 688 frames at a time. The queue ran empty 5,214 times, and at least 1,800 and 2,600
times.

### The hand-over

The same PC, 2026-12-12. The layer keeps the guitar's input and hands the game a block's worth before each render. The
queue keeps what a block reads ([DESIGN.md](../DESIGN.md#audio)).

The starts were as above, at LatencyBuffer 1 with the trim on. A level meter of the desktop's recorded from the cable
too. PulseAudio's source, at 44.1 kHz, gave the input in lumps of up to six slots.

- **The version before**: a start trimmed none and found nothing to read 542 times. The sound read was 7.3 to 11.6 ms
  old.
- **With the hand-over**: four starts (two of them earlier test builds) trimmed 1 to 7 times and found nothing 0 to 3
  times, at the start and at a stall alone.
- **What the layer kept** when the output asked follows PulseAudio's timing:
  - while PulseAudio's output had not run dry: 6.0 to 7.0 ms on average (2.6 to 13.3), the sound read 4.9 to 8.8 ms
    old;
  - once it had (at the Wi-Fi card's scans, [below](#stalls-of-04-to-05-s)), PulseAudio's requests swung by up to
    about 22 ms. The layer kept 10.1 to 15.0 ms (up to 26) to cover them, to the end of the start. The sound read was
    11.9 to 21.0 ms old.
- **Buffers made up** for an input that came late: 2 to 15 in a start, most of them at a dry spell.
- **With the trim off**, as that PC had it, a slot left over stood for the whole start: none trimmed, one empty read,
  7.5 ms old. Hence the trim's two-block rule.
- **At LatencyBuffer 2 with a buffer of 192 frames**, which is no whole number of blocks and keeps a slot more: 2 trims,
  1 empty read, 11.6 ms kept.

**With the PC's Wi-Fi off**, seven starts:

- Five with the hand-over trimmed once or twice and found nothing to read once at most. PulseAudio's output ran dry
  once in all five.
- Two of those kept 5.3 and 6.3 ms (the sound read 3.4 and 4.4 ms old).
- Three kept 9.0 to 10.7 ms from their first seconds, the least 3.8 to 4.8 and the most 15 to 17. The sound read was
  11.5 to 12.9 ms old, with no dry spell to start it.
- The version before found nothing to read 1,600 times in a start, the sound read 8.9 ms old.
- Exclusive mode trimmed and found nothing once each, with 4.4 ms kept and the sound read 4.6 ms old.

**The Sound settings window.** In all those starts the desktop's Sound settings window was open, its level meter
recording from the cable. PulseAudio ran the cable at 44.1 kHz for it, resampled for the game. With the window closed,
PulseAudio ran the cable at 48 kHz:

- Four starts trimmed once or twice and found nothing to read once or twice. They kept 5.5 to 7.1 ms (the least 2.3
  to 4.6, the most 7.0 to 14.3). The sound read was 3.0 to 6.6 ms old. PulseAudio's output ran dry in two.
- A session of three songs (18 minutes), which the tester heard right: 3 trims, 2 empty reads and 2 dry spells. The
  layer kept 6.3 ms (4.6 to 8.6) for the first ten minutes. Then came a dry spell, 3 buffers made up and 6 given up,
  and 4.5 ms (2.6 to 6.6) to the end. The sound read was 4.5, then 2.7 ms old. The engine rendered at every call.

**Exclusive mode on that PC**:

- Two starts: 72 and 269 trims, 14 and 107 empty reads, the output dry in the first five seconds alone.
- With Real-time audio thread off, as the tester had it: 600 trims and 262 empty reads in about half a minute.
- With the hand-over (the PC's HDMI output, two starts): 16 and 3 trims, 5 and 1 empty reads. All came in the first
  15 s, but for those at the one stall ([below](#stalls-of-04-to-05-s)). After it the layer skipped to the newest input,
  and was back where it had been within ten seconds. It kept 4.4 ms when the output asked (2.6 to 5.3), and the sound
  read was 3.1 to 3.8 ms old.

### Stalls of 0.4 to 0.5 s

On the Linux Mint PC, in most starts, once or twice, a real-time audio thread of the game waited about 0.4 to 0.5 s
outside the render (392 to 399 ms where a test build timed it). The render's own worst was under 4 ms. It could happen
at any point from the title screen to the end of the run, up to about 100 s after the song list opened.

**Which thread.** Either PulseAudio's thread, with its requests and the input stopping and the output running dry. Or,
with the render in the output's callback, the engine's thread, with the output going on without it for 148 to 172
calls.

- Five of the seven starts of the final version at LatencyBuffer 1 had one: four the engine's thread, one PulseAudio's.
- Seven more starts had the engine's own thread, in a build whose log counts PulseAudio's requests. Two of them had
  one, both on PulseAudio's thread.
- With the game's output going straight to its log, as a start from the desktop's menu has it, rather than through
  the launcher's copy of it: two of three starts had one.
- In exclusive mode the output's own thread stalled for 0.39 s once, 78 s into a start with the hand-over.

**The cause** is the PC's Wi-Fi card (a Realtek RTL8192CE), switched on but not connected, as the PC is on a cable.

- NetworkManager has the card look for networks every two minutes while it isn't connected.
- Its driver powers the card down between scans, and up for each. That is about 390 ms of busy waiting in the kernel,
  on one CPU, in wpa_supplicant's call. The driver's source says up to 350 ms.
- Ubuntu 22.04's kernel, which Mint 21.3 has (5.15, with voluntary preemption), lets no other thread have that CPU
  meanwhile.
- A real-time thread woken there stays there until it ends. The scheduler moves a woken real-time thread off its CPU
  only when another real-time thread is running on it. Ordinary threads are woken on a free CPU, so the picture kept its
  60 frames a second.
- Hence one thread at a time: whichever real-time thread was woken there. That could be the engine's, PulseAudio's
  client thread in the game, PulseAudio's own output thread, or exclusive mode's.

**The evidence.**

- All 21 stalls in 46 starts that day fall on one wall-clock grid of 120.99 s. So do 35 of the 39 times PulseAudio's
  output ran dry, and wpa_supplicant's bursts of kernel time (380 to 390 ms each; about 0.4 s a scan on average since
  the PC started).
- With no game running, a thread on each CPU sleeping 5 ms at a time overslept 393 to 399 ms at three scans in a row.
  It happened at the times the grid gave, on the CPU of wpa_supplicant's burst alone. On the others it overslept at
  most 27 ms.
- No sign of one in 36 runs on the Bazzite PC (a preemptible kernel, and no such card).
- With the Wi-Fi off (switched off in the desktop's network menu, which blocks the radio), the sleeping threads
  overslept 29 ms at most in 5.5 minutes, across three of the scans' times. wpa_supplicant's kernel time did not move.
  Seven starts of the game had no stall, where 19 of 46 had had one or two.

### A Steam Deck

2026-11-30 and 2026-12-01: SteamOS 3.9 with PipeWire 1.6.8, a minimum quantum of 256 frames, a loopback in front of
every input, and no Pro Audio profile for the mixer. The same 12-channel mixer and a loop cable, through
`latency_test.py`. Found there: the test's copy of the game needs its profile on Direct Connect (`InputMode` 3,
`DirectConnectDefaultInput` the device's name), as the test's devices are no cable.

| A Steam Deck | from the interface's input to its output |
|---|---|
| As SteamOS ships | 37.5 ms |
| Without the loopback | 33.9 to 36.2 ms |
| PipeWire's minimum quantum at 128 | 29.2 ms |
| PipeWire's minimum quantum at 64 | 26.5 ms |
| Exclusive mode, 128 frames | 30.2 ms; 27.9 ms with the output's room of 2026-12-01, no dropout in the test |
| Exclusive mode, 64 frames | 24.5 ms, the output running dry now and then |

The Log doesn't say whether the two rows of the minimum quantum kept the loopback out.

On 2026-12-08, with that day's build: the lean input queue, the loopbacks in place, and the game's profile on Direct
Connect on the mixer's channel 3. Both the engine's thread and the output's callback were measured, with and without
the installer's rule for USB audio ([Where the period is](#where-the-period-is)). The Deck's profiles are not Pro
Audio, so PipeWire drives the mixer by its timer already. The rule changes only USB's batch handling, which it turns
off.

| A Steam Deck, 2026-12-08, the lean queue | the engine's thread | the render in the output's callback |
|---|---|---|
| As SteamOS ships (a minimum quantum of 256) | 38.5 ms (the clicks 26.8 to 38.5) | 34.1 ms (25.9 to 34.1) |
| A minimum quantum of 128 | 29.5 ms | 26.8, 26.8 and 23.8 ms |
| The rule, a minimum quantum of 128 | 23.8 ms | 21.1, 21.1 and 22.1 ms |
| The rule, SteamOS's minimum of 256 | | 25.5 ms |

- No dropout in the game's log in any of them. PipeWire's error count (`pw-top`, every ten seconds of a run) stayed at
  0 for the mixer's nodes, the cable's and their loopbacks, in a run with the rule and one without.
- With the rule and a minimum of 128, the Deck is within a millisecond or two of the Bazzite PC on Pro Audio
  (20.1 ms).
- With the rule alone, SteamOS's minimum as it is: 25.5 ms, against 34.1 to 38.5.
- What is left on the Deck is that minimum, which the player sets. The installer's **Lower PipeWire's minimum buffer
  while playing** (`RS_AUDIO_MIN_QUANTUM`) lowers it to the game's buffer for each start and puts it back after. By
  hand it is `pw-metadata -n settings 0 clock.min-quantum 128`.

Through the Real Tone cable on the Deck (`--hears Rocksmith`): one of the mixer's outputs into the cable, the game's
profile in cable mode. The game heard SteamOS's loopback of the cable, as a player's game does.

| The cable into the game on a Steam Deck, the mixer out | the engine's thread | the render in the output's callback |
|---|---|---|
| As SteamOS ships (a minimum quantum of 256) | 37.9 ms | 32.5 ms |
| A minimum quantum of 128 | | 27.2 ms |
| The rule, SteamOS's minimum of 256 | | 24.5 ms |
| The rule, a minimum quantum of 128 | 25.5 ms | 22.2 and 23.2 ms |

- No dropout in any.
- In the output's callback at 128, the cable's input ran empty for the engine now and then: 1 to 8 reads a run, with
  the rule and without. At 256 with the rule it did not. The cable is a clock of its own beside the mixer's.
- With the cable, the rule alone at SteamOS's minimum comes within 2 ms of the rule at 128.

### The input queue at 256 frames

The Bazzite PC, 2026-12-12 ([TESTING.md](../TESTING.md#measured-runs)). The game ran between made-up devices on the
system's clock, sitting in Edit Tone. PipeWire was held at a Steam Deck's 256 frames (`PIPEWIRE_QUANTUM=256/48000`).
The counts are trims and empty reads a minute once there, over two to five minutes a start.

| At 256 frames | Starts | Trims a minute | Empty reads a minute | Slots waiting |
|---|---|---|---|---|
| Before: PipeWire's pieces of two slots not told to the queue | 5 | 0, 0, 0, 46, 77 | 0, 0, 0, 23, 55 | 2.1 to 3.0 |
| Now: room for a whole piece (the spare slot and the piece's other slot) | 8 | 0 | 0 | 2.0 to 4.0 |
| Lower guitar latency, before and now (no spare, no room for the piece) | 8 | 0, one start 0.4 | 0, one start 0.9 | 0.1 to 2.1 |
| Lower guitar latency with room for the piece (tried, left out) | 4 | 0 | 0 | 2.0 to 3.0 |

A start's timing decides.

- **Before**, two starts of five trimmed all along. Each trim dropped and crossfaded a slot of the guitar's sound. The
  engine found nothing to read 23 and 55 times a minute: 300 trims in under seven minutes.
- **Room for a whole piece** stops it, at up to a slot (2.7 ms) more in some starts.
- **With Lower guitar latency**, seven starts of eight never trimmed: the lean queue's wait takes a piece that comes
  just after the read. The eighth's timing missed. The lean queue took its spare back, as it does. Each time it tried
  to give it up again, a slot was trimmed or a read found nothing: 1 and 2 in 2.3 minutes.
- **Room for the piece with the lean queue** added a slot in three starts of four. So the lean queue keeps none for
  PipeWire's pieces of two slots.
- **A larger piece keeps its room.** So did PulseAudio's, before its input was handed over as the output asks
  ([The hand-over](#the-hand-over)). Through PipeWire's PulseAudio service at 128 frames, whose pieces are 256 frames,
  with Lower guitar latency (two starts each), the lean queue without that room against with it:
  - trims: 0 a minute, as with the room;
  - slots kept: 2.0, against 3.0 and 2.0;
  - empty reads in the first minute: 5 and 3, against none.

  With the room, a start of that build had none, at 3.0 slots.
- **At 128 frames through PipeWire** nothing changed: no trims once in Edit Tone.
- **The Bazzite PC's own input** (its onboard card, a clock of its own) against the made-up output: 0.4 trims and 0.4
  empty reads a minute.

### Exclusive mode

`RS_AUDIO_EXCLUSIVE=1`, or `ExclusiveMode=1` in Rocksmith.ini. The game has its cards through ALSA, for it alone.
Measured on the Bazzite PC (2026-11-29) through the mixer and its cable loop, with
`latency_test.py --interface NAME --exclusive`. The game's own backend played the clicks and recorded.

| Exclusive mode, the Bazzite PC | from the interface's input to its output |
|---|---|
| 64 frames (`RS_AUDIO_FRAMES=64`) | 22.0 to 25.3 ms over four starts |
| 128 frames | 28.0 to 29.7 ms |
| 128 frames, the render in the output's callback (`RS_AUDIO_ONE_CALLBACK=1`), the Arch desktop (2026-12-08) | 24.0 ms (23.8 to 24.0 over twelve clicks; one start) |
| 64 frames, the render in the output's callback, the Arch desktop (2026-12-08) | 20.0 ms (19.9 to 20.1; one start; the input ran over once, after the clicks); then played without a dropout |
| 32 frames, the render in the output's callback, the Arch desktop (2026-12-08) | 18.0 ms (18.0 over twelve clicks; one start); not played |

- On the Arch desktop each halving of the period took three periods off: 4 ms from 128 to 64, and 2 ms from 64 to 32.
  The three figures are 16 ms plus three periods. So below 32 there is little left to gain from the period. The 16 ms
  are the rest of the way, which the period doesn't change.
- At 64 frames that is the same as through PipeWire on the Pro Audio profile. At 128 the card holds two whole periods,
  where PipeWire keeps about one.
- So on Linux exclusive mode is the Windows game's feature, not a quicker path than Pro Audio. It may be one where the
  system puts more in the way: SteamOS's loopbacks, a default profile's separate clocks, or a sound server with no Pro
  Audio profile for the interface (PulseAudio has none).
- After a dropout past its first five seconds, the output keeps a third period queued for the rest of the run. That is
  a period more of delay. It says so in the log (`linux/src/audio_exclusive.c`).
- Tried and left out: periods of half the game's buffer (the output ran dry all along); and the card's input read on
  the output's thread, as JACK does (the delay then varied from click to click).

### Less guitar delay inside the engine: the trials

Four numbers of the games' sound settings ([Mac design](../../mac/DESIGN.md#the-guitars-delay-in-the-sound-engine)) and
the Mac game's smaller blocks ([DESIGN.md](../DESIGN.md#audio)), each by itself and together. All are off by default and
not released. Measured on the Bazzite PC on 2026-12-25 in the Tone Designer, silent, between made-up devices, from the
game's input to its output. An interface's own delay comes on top. 128 frames asked for unless said, the render in the
output's callback and the lean queue in the Mac game; in Learn & Play the game's exclusive mode on PipeWire with
`LatencyBuffer=2`.

| | The Mac game, clicks | Learn & Play, clicks | Strings, both games |
|---|---|---|---|
| As the game has it | 10.3 ms (two starts) | 20.6 and 17.9 ms (two starts) | |
| `RS_AUDIO_GUITAR_START=1` | 8.3 | 18.6 | 2.0 ms sooner |
| `RS_AUDIO_GUITAR_LIMITERS=1` | 8.4 | 18.6 | 2.0 ms sooner |
| `RS_AUDIO_GUITAR_GATE=1` | 8.1 | 18.7 | no sooner |
| `RS_AUDIO_LAST_LIMITER=1` | 9.4 | 19.6 | 1.0 ms sooner |
| All four | 3.1 | 13.8 | 4.9 ms sooner |
| `RS_WWISE_BLOCK=128` | 7.7 | | 2.7 ms sooner |
| All four and `RS_WWISE_BLOCK=128` | 0.5 | | 7.6 ms sooner |
| 64 frames asked for | 14.3 | | |
| 64 frames, `RS_WWISE_BLOCK=64` | 6.3 | | 5.3 ms sooner than the line above |
| 64 frames, `RS_WWISE_BLOCK=64`, all four | 1.8 | | 8.9 ms sooner than at 64 as the game has it |

- **A click comes after a silence, a string mostly after another.** So the clicks have the gate's 2 ms and the strings
  haven't. The strings are made up, 15 seconds of them, the same in each run: hard muted ones, single notes, soft ones,
  a chord and a long note. Each part was lined up by the sample.
- **A start can have one buffer more or less** of guitar input waiting (2.7 ms at 128 frames, 1.3 at 64), with the
  switches or without: Learn & Play's two starts, and the two rows of 64 frames with small blocks. So compare the
  strings' column.
- **What changes in the strings' sound.** Levels and the loudest peaks are within 0.1 dB everywhere. What is left of a
  recording after taking the unchanged one from it is 40 dB below the guitar or less for the start, the last limiter
  and the blocks, 35 for the guitar's limiters, and about 20 for the gate, which opens in another shape. The clicks'
  peaks were up to 4% higher in an earlier run.
- **The render** took 0.2 ms of the 2.7 ms with everything on at 128 frames, 0.07 of the 1.3 at 64. In each
  run of a minute and a half the output went on without a render once at 128 frames and twice at 64, with the switches
  and without.
- **Not shown**: a real guitar or interface, a whole song, how it sounds to a player.

### Learn & Play: the same switches

`RS_AUDIO_ONE_CALLBACK=1`, `RS_AUDIO_INPUT_LEAN=1` and `RS_WWISE_BLOCK` in Learn & Play ([DESIGN.md](../DESIGN.md#audio)),
trials, off, not released. Measured like the trials above, on the Bazzite PC, the first two in the night to 2026-12-26
and the blocks on 2026-12-28: the Tone Designer, silent, PipeWire, made-up devices, `LatencyBuffer=2`, from the game's
input to its output. An interface's own delay comes on top. "Both" is `RS_AUDIO_ONE_CALLBACK=1` and
`RS_AUDIO_INPUT_LEAN=1`, "the four" are the trials above.

| Learn & Play | Clicks | Strings |
|---|---|---|
| As the game has it, 128 frames asked for | 20.6 and 17.9 ms (two starts) | |
| Both | 9.9 (three starts) | 8.0 to 10.7 ms sooner |
| Both, 64 frames asked for, blocks of 128 | 12.6 | |
| Both, 64 frames and `RS_WWISE_BLOCK=64` | 8.6 | 2.7 ms sooner than both alone |
| Both, 32 frames and `RS_WWISE_BLOCK=32` | 7.0 | 3.3 ms sooner than both alone |
| The four | 13.8 | |
| The four and both | 3.1 | |
| The four and both, 64 frames and `RS_WWISE_BLOCK=64` | 1.8 | |
| The four and both, 32 frames and `RS_WWISE_BLOCK=32` | 3.8 (2.5 to 3.8), with a block kept ready | |

- **The sound is the same.** The made-up strings had the same level to 0.01 dB in each run without the four. Where the
  recordings can be laid over each other, what is left after taking one from the other is 38 dB below the guitar or
  less.
- **The game's own latency buffer** (`LatencyBuffer`) makes no difference with it: 9.9 ms at 4, the game's own, which
  is 25.9 without the switches.
- **A smaller buffer without a smaller block doesn't help.** The engine still makes 128 frames at a time, and the output
  has to ask for them earlier.
- **A computer that is late for it keeps one block ready**, which costs a block's length for half a minute or more
  ([DESIGN.md](../DESIGN.md#audio)). The last line of the table was measured in such a time. So were some of the runs
  that are left out here, in which 64 frames with the four took 4.5 ms.
- **How long a piece takes**: at 128 frames, in a run of four minutes through the menus and two minutes of a song with a
  recorded guitar, 99.97% of 97,260 pieces were there within 0.75 ms of being asked for, of the 2 ms they have. Three
  came too late, all while the game was starting. The guitar's input was never short. In runs of the same kind with
  smaller blocks and other work on the PC, 97.98% were there within 0.5 ms at 64 frames, of the 1 ms they have, and
  99.43% within 0.25 ms at 32, of 0.5.
- **Gaps**: those two runs had 15 late pieces at 64 frames and 35 at 32. In the 163 seconds of the song that were
  recorded, that was 6 gaps of 1.3 to 2.7 ms at 64, and 28 of mostly 0.7 ms at 32. With builds beside the game, runs of
  two to three minutes at 128 frames had from 7 to 238 late pieces, most of them in moments in which the whole PC stood
  still for 20 ms and more. The game's threads had no real-time priority in any of these runs, as nobody was signed in
  at the PC.
- **Not shown**: a real guitar or interface, ALSA and exclusive mode on a card, a player's desktop, where the threads are
  real-time.

### How it is measured

- **`linux/latency_test.py`** runs a second, windowless copy of the game on a copy of RS Re-ARMed's folder (cloned
  where the file system can). It takes the game into the Tone Designer with scripted keys. It plays twelve clicks
  0.75 s apart into the game's input, and records what the game hears beside what it plays, on one clock.
  - It needs the game not to be running, PipeWire's tools (`pw-loopback`, `pw-record`, `pw-play`, `pw-link`,
    `pactl`), and a set-up game with a profile. Nothing of the player's own folder is changed.
  - `--interface NAME` measures through a real interface and a cable. `--loop` names the two channels the cable comes
    back on (3,4 by default).
  - `--exclusive` measures in exclusive mode. `--plucks` has a player plucking for twenty seconds.
  - The copy runs without mods unless `--mods`.
  - For its devices the game is given `RS_AUDIO_ONLY_INPUT` (the one input listed) and `RS_AUDIO_OUTPUT_NODE` (the
    output's node).
- **`tools/latency/loop_test.py`** measures the whole delay from the string, the same way on a Mac and on Linux. A
  cable goes from an output of the interface that carries the game's sound to a spare input. A muted string is
  plucked about once a second while the game runs where the guitar is heard. The interface records the guitar and the
  game's sound side by side (`pw-record` on Linux).
- **`RS_AUDIO_LOG=1`** puts the input queue's level in the game's log about every five seconds when it changes, and
  once a minute. It gives the slots waiting when the engine reads, how long that sound had waited, and the trims and
  empty reads so far.

### JACK

This edition's JACK backend (`libRSAudioJack.so`, from `linux/src/audio_jack.c`) has not been measured.

- It ran the game with sound and inputs through PipeWire's JACK library on the Bazzite PC (2026-11-29).
- A JACK server of its own (jackd) has not been run.
- `latency_test.py` can't measure it as it is. It finds the game's stream by the node name `rs-rearmed`, and the JACK
  client is `Rocksmith 2014`.

From its source:

- It is one client.
- The server must run at 48,000 Hz, or JACK is passed over for the next sound system.
- The cards JACK doesn't have (the Real Tone cable, mostly, as JACK holds one card) are read through ALSA beside it,
  on their own clock. So input and output are on two clocks, as on PipeWire's default profile.
- The size of the pieces it hands the input over in is not told to the input queue, as PipeWire's and PulseAudio's
  backends tell it. JACK runs the captures before the render in each callback, so the pieces don't swap places with the
  reads as PipeWire's did at 256 frames ([The input queue at 256 frames](#the-input-queue-at-256-frames)). A server
  period above 128 frames has not been run ([PLAN.md](PLAN.md#open-issues)).

What research of 2026-12-08 found in outside sources, not measured here (some sources could not be read):

- **The Windows game under Proton.** The low-latency route Linux players take for it runs JACK, WineASIO and RS_ASIO.
  This is from the linux-rocksmith guide, on Codeberg, which says the route has less delay and sounds better than the
  plain ALSA route.
  - What it gains comes from skipping Wine's WASAPI emulation, not from JACK. Wine's PulseAudio driver refuses
    exclusive mode, and keeps three periods of ten times the server's least request queued (`winepulse.drv/pulse.c` in
    Wine's source). Its ALSA driver defaults to 10 ms periods (`winealsa.drv/alsa.c`).
  - The same guide now lists PipeASIO first: a fork of WineASIO that talks to PipeWire with no JACK. It notes that
    WineASIO doesn't build on Wine 10.2 and later.
  - Its setups use 256-frame buffers.
  - No measured figure for the route from input to output was found. The project has since measured PipeASIO's route
    on the Bazzite PC ([Against the Windows game under Proton](#against-the-windows-game-under-proton)).
- **PipeWire's JACK library** runs JACK programs on PipeWire's own graph and quantum. So this edition's JACK backend on
  it is expected to give what its PipeWire backend gives.
  - PipeWire's wiki measured PipeWire and a JACK server alike, with `jack_iodelay` and a loopback cable on a USB
    interface at 48 kHz. Round trips were 19.64 ms on PipeWire 0.3.81 against 19.39 ms on JACK 1.9.22 at 128 frames,
    and 6.51 against 6.64 at 32
    ([its Performance page](https://gitlab.freedesktop.org/pipewire/pipewire/-/wikis/Performance#latency)).
  - Since 0.3.81, PipeWire's Pro Audio profile schedules a device of one capture and one playback PCM as JACK does.
    Its FAQ says that gives the same latency.
- **A JACK server of its own** at its usual settings can keep more. Its default asynchronous mode adds a period
  (`jack_iodelay`'s manual). Three periods are the recommendation for a USB device (`jackd`'s manual).

So JACK is not expected to lower this edition's delay. The game's Core Audio calls are PipeWire streams already, run
on PipeWire's real-time thread (`PW_STREAM_FLAG_RT_PROCESS`, `linux/src/audio_pipewire.c`), with no Wine between. A
measurement of the JACK backend would settle whether it matches the PipeWire backend.

## Start-up and first play

Not measured as the Mac's is: the title up, the archives mounted, a first play's stalls, quitting. What LOG.md's steps
have:

| Start | Linux |
|---|---|
| The image mapped and bound | 18 ms (`--init-only`, the Bazzite PC; LOG.md's X1) |
| The game's 3,487 initializers | a millisecond (the same run) |
| The title up | 5 s with the built-in fixes' skip of the intro screens, 17 s without (LOG.md's X5) |
| Mounting 1,987 archives | 9.0 s at the default budget of 16 ms a frame, the room at 33 frames a second meanwhile (below) |
| A first play, quitting | not measured |

- Each start writes two of these times to `logs/last-run.log`: `image: ... loaded in` and `... initializers ran in`.
  The second counts from the end of the load. So it holds the patches and the mods' loading as well, which X1's run
  had not.
- Some starts showed a blank second before the main menu's room. That was the picture, not a stall, and is fixed
  ([LOG.md](../LOG.md), 2026-12-10).
- There are no shaders to prepare ([Shader preparation](#shader-preparation)).

The archives are mounted on the game's thread, a frame at a time, as the Mac edition does. Each frame runs mounting
steps for the budget (`RS_MODS_BUDGET_MS`), then draws. The main menu's room fades in meanwhile. So the budget is a
choice between a smooth room and the songs in sooner. On the Steam Deck (its own screen, the Bazzite PC's library of
1,987 archives, one start each, the files in the page cache):

| Budget | Frames | Mounted in | Frames a second meanwhile |
|---|---|---|---|
| 50 ms (the Mac edition's default) | 117 | 8.0 s | 15 |
| 16 ms (Linux's default) | 300 | 9.0 s | 33 |
| 8 ms | 487 | 10.1 s | 48 |

- A step can't be split. So a frame goes over its budget by the last step's time, and then it is drawn. On the Deck a
  frame took 13 to 18 ms more than its budget.
- Linux's default keeps the room above 30 frames a second, for a second more in all. The Mac edition's default stays
  50 (not measured there this way).
- Not measured: a first start after the system's, with the archives not in the page cache.

**What makes a large library ready sooner** (not released). On an Ubuntu 24.04 PC (Intel Core i7-4790S, its clock held
at 3.2 GHz, ext4), the runs in turns:

| 1,949 archives mounted in | The Mac game | Learn & Play |
|---|---|---|
| Before | 6.36, 6.30, 6.29 s | 9.13, 8.84, 10.55, 8.84 s |
| A folder's names kept | 3.68, 3.65, 3.72, 4.92, 3.59 s | 6.89, 6.64, 6.60, 6.60 s |
| And strings counted natively | 3.30, 3.17 s | 6.08, 6.19, 5.93, 6.30 s |
| And a file looked for in all archives natively | 2.27, 2.26, 2.62, 2.35 s | |
| The Mac game with all three switched off | 6.30 s | |
| **All that isn't released together**, with the JSON of both games | **1.18, 1.19 s** | **1.71, 1.63, 1.68, 1.70 s** |
| 1.24.0, in turns with that | 7.47, 6.25 s | 11.12, 11.14 s |

- Learn & Play's runs in the first rows had one more change in them, a trial of a faster sort of its JSON.
- **A folder's names kept** ([Design](../DESIGN.md#platform)). Both games ask for songs in small letters, and for files
  that aren't there. Each of these questions read the whole folder. The song folder was read 4,400 times in either game,
  and smaller folders 12,000 times in the Mac game and 41,000 times in Learn & Play.
- **Strings counted natively** ([Design](../DESIGN.md#libraries)). The hash of a name asked for the name's length and for
  one character at every character, and the game counts from the first one each time.
- **A file looked for in all archives natively** ([Design](../DESIGN.md#libraries)). For each file the Mac game opened, it
  copied and sorted the set of all archives, and each archive made the MD5 of the same path.
- **The room meanwhile**, with all of it: 47 frames a second in the Mac game (39 in 1.24.0) and 44 in Learn &
  Play (25). A budget of 11 or 8 ms had the songs in later (1.5 and 1.8 s, 2.1 and 2.8 s), and the longest frames were no
  shorter. So 16 ms stays.

## A long run

Not measured for half an hour yet. `tools/perf/soak.py`, the other editions' thirty-minute run
([Mac](../../mac/details/PERFORMANCE.md#a-long-run)), reads macOS's process tables. What there is:

- **Memory over 14 songs in 17 minutes**, each game once, offscreen at 1280 x 720 (2026-12-25): Learn & Play stayed at 667
  to 679 MB, and the Mac game levelled off at about 650 MB. The open files grew by about one a song in both, as in
  1.24.0.
- **Sound**: a player's three quarters of an hour of songs on the Pro Audio profile with the lean input queue. The
  queue's log had no empty reads, and nothing was heard ([LOG.md](../LOG.md), 2026-11-28).
- **The FFT setups**, read from the code, not measured. The built-in fix that keeps one FFT setup of each size
  (`tools/ws7/recomp/overrides/mods/fftsetup.c`) is asked by the Mac's import thunks. The Linux layer's
  `vDSP_create_fftsetup` (`linux/darwin/dw_accelerate.c`) doesn't ask it. So each setup the game makes stays for the
  run, as in the original. A setup here is the sines and cosines of half its points, 4 bytes a point. Apple's on the
  Mac are about 0.6 MB each.

## Learn & Play's route

Learn & Play on Linux plays, translated and built on the player's PC ([PLAN.md](PLAN.md#status)).

- **Its first build** took about 40 minutes with gcc on the Bazzite PC in 1.24.0. It takes a quarter of that now (not
  released): 7 minutes in place of 32 to 33 on an i7-7700 ([below](#learn--plays-build)).
  - What each part took there in 1.24.0: D3DCompiler_42 6 minutes, d3dx9_42 3 and bink2w32 1. Native code is in their
    place now. msvcr100 and msvcp100 took 3.6 more on 2026-12-24, with three jobs. In their place is native code too.
- Its guitar delay in a game is not measured. Its frames, memory and CPU beside the Mac game's are under [Measured
  runs](#measured-runs), with everything below together.
- **The instructions that do it.** On x86-64 each of the game's SSE instructions ran as four operations in C. Now each
  is the processor's own ([the recompiler's SSE](../../recompiler/README.md#sse)). This change alone, on another PC
  (2026-12-24):

  | | 1.24.0 | Now |
  |---|---|---|
  | The whole game | 100.1, 99.7 | 64.7, 64.5 |
  | Its own thread | 42.2, 41.8 | 40.9, 41.0 |
  | The sound engine (Wwise) | 30.9, 30.8 | 10.8, 10.8 |
  | The note detection | 19.1, 19.1 | 5.0, 5.0 |

  - An Intel Core i7-7700 held at 3.6 GHz, with its own graphics and Ubuntu 26.04; gcc 15. One of the game's own songs
    with a made-up guitar, 640x360 with no window, the sound to a file. Two runs of each, taking turns: 70 s of the
    song.
  - What the instructions compute is the same, but for three corner cases that none of the song's calls met
    ([the Log](../LOG.md#log), 2026-12-24).
- **Its own thread, since then** (2026-12-24, not released). The recompiler writes other C for the same results
  ([decode and memory](../../recompiler/README.md#decode-and-memory), [x87](../../recompiler/README.md#x87-and-mmx)). In
  points of one core on the i7-4790S at 3.2 GHz, against the form above, where the thread takes 75:

  | | Points less |
  |---|---|
  | A register plus an offset is one addressing mode | 2.2 |
  | x87 values stay in locals over a whole function | 3.8 |
  | Calls through a pointer: compared with what they mostly reach, and no look-up at the rare ones | 1.3 |
  | gcc's vectorizer (SLP) and the marks for branch tracking off | 1.0 |
  | **All of it** | **8.9** |
  | The same, compiled by clang 20 | 9.9 |

  - One program had each build's 90 busiest files of the game's 254, and went on to the next build every 30 frames. So all
    of them ran in the same song, the thread's own time counted for each. The figures are of six runs of 45 s in the
    venue, the middle ones of eight in an earlier series. The standard error is 0.2 to 0.4.
  - gcc 13 where nothing else is said. The new C also compiles in about a fifth less of the processor's time (57 s instead
    of 69 for three large files), and its translation takes a twelfth more. With this
    alone a whole build by the setup's own steps took 27 min 12 s and 27 min 56 s on an Intel Core i7-7700 with gcc 15,
    where 1.24.0's took 31 min 43 s and 33 min 21 s. What made it a quarter of that is [below](#learn--plays-build).
  - Tried, and left out, as nothing showed: three registers passed to a function in the processor's own (0.4 points
    more), functions of up to 32 instructions in place instead of 16 (0.0), and the functions that run often put
    together by the compiler (0.3).
  - x87 in single precision, as Windows does it on this thread: 0.9 points more, with other last digits. Not taken.
- **Its drawing** (2026-12-24, not released), measured after that on the second PC: the game's thread took 73% of a core
  in a song, 61% with the engine's drawing native and a shorter way into the Direct3D layer, and 56% once only the
  vertices that the draws read were copied. The whole game took 117%, 103% and 97%
  ([the Log](../LOG.md#log), 2026-12-24).
- **Its busiest functions, native** (2026-12-24, not released): the engine's walks through its scene, four long loops
  and the note detection's spectra ([Learn & Play design](../../windows/DESIGN.md#libraries)). In percent of one core,
  at 60 frames a second, with the SSE above in both:

  | | Before | With them |
  |---|---|---|
  | The whole game | 119 (117 to 122) | 109 (107 to 112) |
  | Its own thread | 75.9 (73.7 to 78.3) | 69.8 (67.7 to 72.2) |
  | The note detection | 8.8 (8.7 to 8.9) | 5.2 (5.1 to 5.3) |

  - An Intel Core i7-4790S held at 3.2 GHz, with its own graphics and Ubuntu 24.04; gcc 13. A minute of a song in its
    venue, at 800x600, with a made-up guitar. Four runs of each, taking turns: the mean, then the least and the most.
  - About half of what the game's thread saves is what the walks fetch ahead: 3.2, 2.1 and 2.9 points in three runs in
    which that alone was switched on and off every half second. 8 places ahead do as much as 32.
  - One of the loops grows with the square of the song packs in the account. With 1,600 packs the game's own takes 2.8
    ms of every frame on the Bazzite PC, and the native one 0.006.
  - Fetching ahead was tried at a hundred places of the translated code too, those where a profile had the thread
    waiting. It cost 10 and 11 points in two such runs, and was left out.
  - Not timed on arm64.
- **Two of its sound engine's effects, native** (2026-12-24, not released; [Learn & Play
  design](../../windows/DESIGN.md#libraries)). The same PC and song, four runs of each, taking turns: the sound engine
  takes 14.0 (13.3 to 14.3) percent of a core, and 14.7 (14.3 to 15.2) with `LP_NATIVE_EFFECTS=0`. By a profile the two
  effects take 0.65 in the place of 1.9.
- **Its start** (2026-12-24, not released). Two more things are native: a JSON object's new member put in its place, and
  how a file is looked for in the mounted archives ([Learn & Play design](../../windows/DESIGN.md#libraries)). The same
  PC, with 1,949 songs in the library:

  | | Before | The JSON alone | And the look-ups | And only the archives asked that have the file |
  |---|---|---|---|---|
  | The longest frame after the sign-in | 1.06 to 1.07 s | 0.12 to 0.14 s | 0.13 s | 0.12 to 0.14 s |
  | The next longest | 0.31 to 0.32 s | 0.10 s | 0.09 to 0.10 s | 0.10 s |
  | The archives mounted | 11.5 to 13.2 s | 9.3 to 9.5 s | 7.8 to 8.1 s | 6.2 to 6.5 s |

  With everything else that isn't released it is 1.7 s ([above](#start-up-and-first-play)). Learn a Song then opens in
  130 ms, 319 in 1.24.0, and closes in 60, 148 in 1.24.0 (the longest frame).

  - Three runs of each of the first three, taking turns, then four of the third (7.6 to 8.0 s) and of the last. The 13.2
    s was the very first run.
  - The longest frame came with any number of songs, as it was the profile being read. The rest comes with a large
    library.
- **Its C runtime makes no difference to its speed** (not released). That was measured before its functions were native
  (it is this project's own now, with no translated code). The same song was measured with Wine's and with
  Microsoft's in turns, three times each: a PC with an Intel Core i7-4790S and its HD Graphics 4600, Ubuntu 24.04,
  800x600, the clock held at 3.2 GHz, 45 seconds in the venue.
  - Both kept 60 pictures a second. 99 of 100 took less than 18.5 ms with Wine's, and 18.2 with Microsoft's.
  - Of one core the program took 158.5% with Wine's and 158.8% with Microsoft's. The runs of one program are as far
    apart: 157.8 to 160.6.
  - 1,949 songs were in the lists after 11.0 and 11.2 seconds with Wine's, and after 11.0 twice with Microsoft's.
- **Its videos** (not released) are decoded natively, by the library the Mac game's have
  ([Where the CPU goes](#where-the-cpu-goes)).
- Its audio layer's own delay, between made-up PipeWire devices, is in
  [TESTING.md](../TESTING.md#tests-in-the-repository).

## Huge pages

Both games' memory is on pages of 2 MB where the system gives them ([DESIGN.md](../DESIGN.md#huge-pages); 2026-12-24, not
released).

| In a song, on the i7-4790S at 3.2 GHz | The Mac game | Learn & Play |
|---|---|---|
| Its own thread on ordinary pages | 47.3% of a core | 67.8% |
| On huge pages | **3.7 points less** (±0.4) | **1.3 points less** (±0.6) |
| Memory in all | 767 MB, 663 before | 43 MB more |
| The first picture after the start | 0.23 s, 0.24 before | 0.41 s, as before |

- The first two rows: three runs of each game, its memory moved between the two kinds of pages every 4 seconds.
- **The Mac game as its start makes it**, in four runs of each, taking turns: 42.8 to 44.0% of a core for its own thread
  instead of 45.6 to 47.6, and 74.3 for the whole game instead of 77.8.
- **On a PC with 4 GB** the cost is small. In a virtual machine of that size, 434 MB were touched for the first time, as
  Learn & Play does over its start and its loading:
  - with the memory full of files, in 253 to 448 ms on huge pages, and 279 to 401 on ordinary ones;
  - with the memory in pieces as well, in 509 to 871 ms against 371 to 547. The longest single wait was 42 to 121 ms,
    and 21 to 72 on ordinary pages. The system then found huge pages for a quarter of it at most.

## Hook points

Not the Mac's. There, the hook table is built into the translated code, and a function without hooks is called as before
([Mac](../../mac/details/PERFORMANCE.md#hook-points)). Here, the game's code is patched once it is loaded, before its
initializers run (`linux/src/patch.c`; [DESIGN.md](../DESIGN.md#built-in-fixes-and-mods)). Each patch is a 5-byte jump
at the place, to a stub just past the image, or a breakpoint where no jump can be written. What each costs on a call:

| Patch | On each call | Where |
|---|---|---|
| An override | the jump, a far jump, the registers saved into an `rc_ctx` (400 bytes), the native function, a return to the game's caller | the `online` module's functions, two of the `audio` module's, zlib's, four of AES, the Vorbis decoder's, Kiss FFT's, the JSON's, those that count strings and look for a file, the built-in fixes' |
| A hook point | the same, then `rc_hook_call` with the hooks before and after, and the function from the context: the argument registers loaded, eight words of stack arguments copied, the moved first instructions, a jump to the rest | all 224 (28 for mods, 31 for what a song does, 154 for a third and a fourth player, 4 for the lock on the menus' sound parameters, 1 for a tone's sound banks, 4 for the guitar's delay, 2 for the 7-Zip archives), with a hook on them or not |
| A mid point | the jump, a stub that steps over the 128 bytes below the stack pointer, the flags and every register saved, `rc_mid_call`, then the moved instruction or a continuation | only a point with a hook |
| A mid point where no jump fits | a breakpoint: a `SIGTRAP` and its handler, then the same stub | 5 of the tables' 542 sites, all Seven-String Guitar's (`linux/patch-sites.tsv`) |
| An edit in place | nothing: the game's bytes are other bytes | when a mod switches its group on |
| An edit longer than its range | a jump to the new instructions in a stub, and a jump back | 153 (`linux/patch-edits.tsv`), all with a jump |

- None of these has been timed per call, and no run has been compared without them.
- LOG.md's X5 counts the five breakpoints together at 125 times in the game's first hundred frames. Should one prove
  hot in play, there are faster forms: a two-byte jump to five free bytes nearby, or the instructions before the point
  moved as well.
- `rc_hook.c` and `rc_mid.c`, which every hook point and hooked mid point pass through, are compiled at `-O0`
  ([Build options](#build-options)).
- How often a song calls two of the hook points is measured in Learn & Play
  ([Windows](../../windows/details/PERFORMANCE.md#hook-points)).

## The build: memory and time

Nothing of the Mac game is compiled or translated on x86-64. So the Mac's build of the game and its shader warm-up have
no counterpart there. [Learn & Play](#learn--plays-build) is built on the player's PC, and so is the Mac game on arm64
([its figures](../ARM64.md#the-setup-on-arm64)).

- `make -C linux all` compiles the program (the loader, the Darwin layer, the program's native code, and the shell
  where SDL 3's headers are), the Steam library and the sound modules.
- `make -C linux gl` compiles the renderer's and Cg's libraries.
- The videos' library (`libRSBink.so`, not released) is part of `make -C linux all`: FFmpeg's few files for Bink, under
  a minute.
- The AppImage to hand out is built in a container of Ubuntu 22.04 (`linux/install/container-build.sh`). The first
  AppImage was 3.2 MB (LOG.md's X4).
- The build's time and memory: not measured.

On a player's machine the setup takes the place of the Mac's build. Its steps on the Bazzite PC (LOG.md's X4):

| Step | Time |
|---|---|
| The Mac depot from Steam, 6.4 GB | not recorded |
| The account's DLC, 187 depots | about eight minutes |
| RS Re-ARMed's copy of the game, 312 files and 7.7 GB, cloned on btrfs | eight seconds |
| The image decrypted | not recorded |
| The title logo (`tools/loadscreen/logo.py`) | four seconds |
| Preparing shaders | none |

On a file system without clones the copy is a real one of 7.7 GB. Its time is not measured. Memory: not measured.

### Learn & Play's build

The setup's own driver, from nothing (2026-12-24 and 25), 1.24.0's and what comes after it (not released):

| The whole build | 1.24.0 | Now |
|---|---|---|
| An i7-7700 (4 cores, 8 threads) with Ubuntu 26.04 and 16 GB of memory, gcc 15.2 | 31 min 43 s, 33 min 21 s | **7 min 15 s** |
| The same PC, clang 21.1 | not measured | **6 min 40 s** |
| An i7-4790S (4 cores, 8 threads) held at 3.2 GHz, Ubuntu 24.04, gcc 13.3 | not measured | **8 min 34 s** |

**What made it shorter**, step by step, on the i7-7700 with gcc: [what the game can't
reach](../../windows/DESIGN.md#what-the-build-leaves-out) is left out; then Crypto++ too, and there is no DLL to
translate, as native code is in the place of all five (at the time of these figures the AppImage brought the C runtime's
two, translated and compiled); and last, [the short ways](../DESIGN.md#installer-and-build) with that:

| | 1.24.0 | Without the dead code | And without the DLLs | With the short ways: now |
|---|---|---|---|---|
| Functions translated: the game | 61,770 | 49,642 | 47,609 | 47,609 |
| Functions translated: the DLLs | 16,040, five | 14,865, five | none | none |
| The generated C | 1,131 MB | 863 MB | 630 MB | 630 MB |
| Translating | 12 min 1 s, 13 min 14 s | 10 min 5 s, 10 min 6 s | 5 min 57 s, 5 min 57 s | 2 min 11 s |
| Compiling | 19 min 42 s, 20 min 6 s | 15 min 12 s | 10 min 45 s, 10 min 43 s | 5 min 3 s |
| **The whole build** | **31 min 43 s, 33 min 21 s** | **25 min 18 s** | **16 min 42 s, 16 min 40 s** | **7 min 15 s** |
| CPU time | 1 h 46 min, 1 h 49 min | 1 h 21 min | 58 min, 58 min | 41 min |
| The largest process | 1.5 GB | 1.6 GB | 1.5 GB | 0.7 GB |
| Memory taken at the most | not measured | 2.9 GB | not measured | 3.0 GB |
| The program | 128.8 MB | 102.7 MB | 81.2 MB | 65.2 MB |
| The build folder at the end | 1.4 GB | 1.1 GB | 0.90 GB, 0.21 GB of it kept | 0.85 GB |

- The first three took four to five jobs at a time, by the free memory, and now it is as many as fit.
- **Which compiler**: where a PC has both, the setup takes clang, as before. It is half a minute
  sooner and takes 1.9 GB of memory at the most, 3.0 with gcc, and the game runs as fast.
- **On PCs with less memory**, measured with the DLLs still in the build, so it takes less now:
  - 8 GB: 10 min 59 s with gcc, on the same PC, the build being told that 5 GB of memory are free, as on such a PC with
    its desktop, where the whole of its memory gave 10 min 43 s. It took 2.7 GB at the most.
  - 4 GB: 20 min 42 s with gcc 14, in a virtual PC on the same machine with four of its eight threads, no swap, 2.6 GB of
    memory free and other work beside it. 0.9 GB stayed free at the least, and the system ended nothing.
- **Before the build** the setup copies the game, 25 s (5.6 GB, an SSD), and makes the code image, 1 min 40 s on the
  Bazzite PC. Of that, the unpacking in front takes 79 s, as before, and the image 21 s of processor time, 255 before.
- **Memory for a compile**: about 100 MB, and 120 bytes for each byte of C with gcc, 80 with clang. Most files have 3 to
  4 MB of C.
- **On arm64** the setup takes the same ways. Its compile hasn't been timed there. Three of the game's C files took gcc
  11.4 for arm64 0.54 of `-O2`'s time at `-O1`.
- `RS_BUILD_ONLINE=1` builds the game's dead code in, `LP_BUILD_D3DX=1` and `LP_BUILD_BINK=1` the three DLLs, and
  `LP_MSCRT=1` Microsoft's C runtime.
- **The memory of the running game**, at Learn a Song's list, on the Bazzite PC, two runs of each of the first two:
  600 and 605 MB in 1.24.0, 551 and 573 MB without the dead code. The program's own pages are 4 to 10 MB of that. The
  rest is the game's data, where two runs of the same program also differed by 24 MB, so not all of it need come from
  this.

What `-O1` costs the game, on the Ubuntu 24.04 PC (i7-4790S at a fixed 3.2 GHz, gcc 13.3), with *all* of the game and its
DLLs at `-O1`, not only what takes no time (two runs each, in turn):

| | All at `-O2` | All at `-O1` |
|---|---|---|
| In a song: the game thread, of one core | 71.5, 72.5% | 72.5, 72.4% |
| In a song: all threads | 114.7, 114.5% | 115.2, 115.1% |
| CPU time of the sign-in, with 1,949 songs mounted | 40.7, 40.8 s | 40.9, 41.5 s |
| The songs mounted in | 11.7, 11.9 s | 12.0, 12.2 s |
| CPU time of the start | 8.1, 8.2 s | 8.3, 8.2 s |

So a function that ought to be on the list and isn't costs next to nothing. The list keeps the busy ones at `-O2`
anyway: they are an eighth of the C, and nobody has measured `-O1` with clang or on arm64.

## Build options

Not applicable to the game: its code is not compiled. So the Mac's `RC_LTO`, `RC_PGO`, `RC_OPT` and `RC_RELAXED`
([Mac](../../mac/details/PERFORMANCE.md#build-options)) have nothing to work on, and there are no fences to relax. What
`linux/Makefile` compiles:

- **`CFLAGS`** (default `-O2 -g`) for the program and the sound modules. The renderer's, Cg's and Steam's libraries
  take `-O2 -g` of their own. The AppImage's copies have their debug information stripped.
- **`rc_hook.c` and `rc_mid.c` at `-O0`.** Each has weak, constant defaults for tables another file gives it. gcc,
  optimising, reads a default's value where it is used, so the hook points would number none.
- **No LTO or PGO**: not tried. The optimised build in the plan is arm64's (its step 5, [PLAN.md](../PLAN.md)).

Switches at run time that change the work: `RS_GL_MTENGINE=1` (Mesa's multithreaded OpenGL, its calls made on a thread
of the driver's), `RS_AUDIO_RT=0` (an ordinary audio engine thread, as the original's), `RS_FPS`, and the picture's
`RS_METAL_*` switches ([Renderer](#renderer)).

## Opportunities, by expected payoff

The order rests on the latency figures and the code. Both games' CPU in a song came later ([Measured
runs](#measured-runs)).

1. **Measured runs on Linux.** `tools/perf` able to read a Linux process, and frame times from the shell or MangoHud.
   Then CPU, frames and memory can be set beside the Mac edition's. What the CPU's opportunities are waits for it.
2. **The Steam Deck's sound.** The installer's Lower PipeWire's minimum buffer while playing takes off what is left:
   SteamOS's minimum ([A Steam Deck](#a-steam-deck)). Its window could suggest it where the minimum is above the game's
   buffer, as it suggests the rule for USB audio.
3. **JACK's latency and its input pieces.** Measure it first through PipeWire's JACK library, then a jackd server,
   with `latency_test.py` taught the client's name. Tell the input queue the backend's input pieces, as PipeWire's and
   PulseAudio's backends do ([JACK](#jack), [PLAN.md](PLAN.md#next-work)).
4. **One PipeWire loop for the inputs.** The game's ten inputs on the mixer are ten PipeWire loops, each with a
   real-time thread of its own, of the 25 RTKit gives a user ([PLAN.md](PLAN.md#next-work)).
5. **The breakpoints**, should one prove hot: a two-byte jump to five free bytes nearby, or the instructions before the
   point moved as well ([Hook points](#hook-points)).
6. **`rc_hook.c` and `rc_mid.c` optimised**, with another way to keep gcc from reading their weak defaults. Every hook
   point and hooked mid point passes through one of them. What `-O0` costs is not measured.
7. **The FFT setups** through the built-in fix that keeps one of each size ([A long run](#a-long-run)). Memory only,
   and little.

8. **The program's own code on huge pages**, as the game's image is ([The busiest functions](#the-busiest-functions)).
   Perhaps one percent of the CPU time, by the misses counted. Not tried.
9. **Learn & Play's walk through the scene** asking for the next object early, as the Mac game's does. Not tried.

Tried, with no gain:

- FFmpeg's x86 assembly in the Bink library, when the videos were FFmpeg's (2026-12-08). Two of the game's videos
  decoded in the same time with it and without, built by one compiler: 8.96 and 6.16 s against 8.97 and 6.21. The
  Bink 2 decoder is the patch's own C, and decodes 1024x576 at 291 frames a second, where a video wants 24.
- A 64-frame output buffer on the Pro Audio profile.
- In exclusive mode: periods of half the game's buffer, and the input read on the output's thread
  ([Exclusive mode](#exclusive-mode)).

## Reproducing

```sh
python3 linux/latency_test.py                                  # the game alone, between made-up PipeWire devices
python3 linux/latency_test.py --interface NAME [--loop 3,4]    # through an interface and a cable back into it
python3 linux/latency_test.py --interface NAME --exclusive     # the same, the game in exclusive mode
python3 linux/latency_test.py --interface NAME --plucks        # the same, a player plucking for twenty seconds
python3 tools/latency/loop_test.py --device NAME               # with the game being played: from the string to its sound
```

- NAME is a part of the interface's name.
- `latency_test.py` runs the program at `build/linux/rs-rearmed` (`--program` names another). It runs on a copy of the
  installed home: `RS_NATIVE_HOME`, else `rs-rearmed` under `$XDG_DATA_HOME` or `~/.local/share` (`--home` names
  another). `--keep` keeps the copy and the recording.
- Measure several starts: on an interface's default profile they differ.
- Before a figure through an interface, check that the USB audio driver has no `quirk_flags` left set
  ([From the string](#from-the-string)).
- The input queue's log: `RS_AUDIO_LOG=1`.
- On the screen: `RS_METAL_HUD=1`, with MangoHud installed, for a start through the launcher
  (`linux/install/rs_install.py`).
- The start's two times are in `logs/last-run.log`.
- No command here measures CPU, frames or memory yet.
