# Linux: status and plan, in full

The short version: [PLAN.md](../PLAN.md).

The other editions' plans: [Mac plan](../../mac/PLAN.md), [Windows plan](../../windows/PLAN.md). How things are checked
is in [TESTING.md](../TESTING.md), the measurements in [PERFORMANCE.md](../PERFORMANCE.md). What the port needs and why
is in [DESIGN.md](../DESIGN.md) for x86-64 and [ARM64.md](../ARM64.md) for arm64; this page is where the edition stands
and what is still to do about it, in what order. What has been done, with what was measured and how, is in
[LOG.md](../LOG.md): the steps that brought the x86-64 edition to a game played (X0 to X5), and [the
Log](../LOG.md#log), dated. A path here that starts with `src/`, `darwin/`, `gl/`, `compat/`, `install/` or `test/` is
under `linux/`; one that starts with `runtime/`, `overrides/` or `thunks/` is the recompiler's, under
`tools/ws7/recomp`.

## Status

What the edition does today. What has not been tested or done is under [Open issues](#open-issues).

- **Released**: from 1.23.0, its first release; an item marked as not released is on `main` only. A release builds the
  AppImage in a container of Ubuntu 22.04 (`tools/release/linux.sh`, the Release workflow's Linux job).
- **Checked on**: the Bazzite PC (an AMD Ryzen 5 PRO 4650GE with its Radeon graphics; Bazzite 45, glibc 2.44, Mesa
  26.3.1, PipeWire 1.6.11), where it is played; a Steam Deck (SteamOS 3.9, PipeWire 1.6.8); an Arch desktop (an NVIDIA
  GeForce RTX 2080 Ti on NVIDIA's own driver) with a PulseAudio daemon, PipeWire since; an Ubuntu 24.04 PC (an Intel Core i7-4790S with
  its HD Graphics 4600, Steam as Canonical's snap), where the setup took the game and its DLC from Steam and a song has
  been played; an Ubuntu 26.04.1 PC (an Intel Core i7-7700 with its HD Graphics 630; Mesa 26.0.8, Wayland, Steam as the
  snap), the same, with mods; and a Linux Mint 21.3 PC (an Intel Core i7-4790S with its HD Graphics
  4600; Ubuntu 22.04's base, whose glibc 2.35 is the AppImage's floor; PulseAudio 15.99.1, Ubuntu's own Steam package),
  where the setup took the game from Steam and it has been played through PulseAudio and in exclusive mode ([the
  Log](../LOG.md#log), 2026-11-28 to 2026-12-12).
- **x86-64: played** (new in 1.23.0), first on the Bazzite PC on 2026-11-28. The Mac game's own code runs as it is, under
  a loader and a Darwin layer of the project's ([X1](../LOG.md#x1-the-games-initializers-run) to
  [X5](../LOG.md#x5-fixes-and-mods)). A player has played songs, official and custom, from a library of about 2,000,
  with the Real Tone Cable and with a 12-channel USB interface: menus, videos, full screen, the tuner and calibration,
  note detection, no crackle.
- **Sound** (new in 1.23.0): the game's Core Audio calls go to PipeWire, JACK or PulseAudio, each a module beside the
  program, else to the sound cards through ALSA itself (`src/audio_select.c`: the installer's Sound system,
  `RS_AUDIO_BACKEND`, else the first that answers); exclusive mode (`RS_AUDIO_EXCLUSIVE=1`, or `ExclusiveMode=1` in
  Rocksmith.ini) opens the game's cards through ALSA for it alone. On PipeWire the game's calls are PipeWire streams,
  each channel of an interface an input of its own, inputs that come and go told to the game, the engine's thread
  real-time. From the interface's input to its output, through the game, by a cable loop: 25.4 ms on the interface's Pro
  Audio profile at 128 frames, 22.7 ms with the lean input queue (`RS_AUDIO_INPUT_LEAN=1`), 20.1 ms with the installer's
  Steady latency for USB audio (`RS_AUDIO_USB_STEADY`, a rule for WirePlumber) and the engine's render in the output's
  callback, which that switch turns on; 64 frames took nothing more off. The Mac on the same interface measured 22.9 ms
  ([the Log](../LOG.md#log), 2026-11-28), and Windows with ASIO measured 21.5 ms through the game at 128 frames
  (RSModsPlus issue 81). What is left is mostly the game's own blocks: its 128-frame input slots, its 256-frame engine
  block and its output ring. The other sound systems, exclusive mode and the Steam Deck are measured in [the
  Log](../LOG.md#log) (2026-11-29 to 2026-12-08). Against the Windows game under Proton on the same PC, with RS_ASIO and
  PipeASIO on the same PipeWire graph, by plucks: 21.4 ms to its 27.1 at 128 frames, 17.9 ms to its 20.5 at 64
  (2026-12-09). On PulseAudio the server is asked for 128 frames at a time and the engine renders when the output asks,
  and with PulseAudio and ALSA (exclusive mode too) the guitar's input is handed to the game as the output asks
  (2026-12-12).
- **Picture** (new in 1.23.0): the renderer's OpenGL path through EGL, on Mesa or NVIDIA's own driver, in a window of SDL
  3's. The render scale (50 to 200%, supersampling above 100), sharpening, full resolution on a scaled desktop, MSAA,
  anisotropic filtering, low-latency presentation and the performance overlay (MangoHud's, where it is installed) are
  done on OpenGL. Adv Display Settings lists eleven of the picture switches, the Mac's thirteen without RENDERER and
  COLOR (`tools/play-native/cache_overlay.py`: `LINUX_MENU_OPTIONS`).
- **Videos** (new in 1.23.0), since 2026-12-10: the game's own Bink library, RAD's `libBink2Macx64.dylib`, loaded beside
  the image as the image is, plays them, as Learn & Play's own `bink2w32.dll` does there; the setup copies it beside the
  image, and a start copies it when an older setup left none. The AppImage carries no FFmpeg, and a release no FFmpeg
  source ([DESIGN.md](../DESIGN.md#video-bink)). Played: a lesson's video with its sound, on the Bazzite PC.
- **Fixes and mods** (new in 1.23.0): the built-in fixes whole (hook points, mid points, edit groups); the overlay
  API, and the render API on OpenGL with the Mac edition's hashes; mods load as `.so` files, behind the network
  guard linked into the program (`tools/ws8/netguard/netguard_linux.c`) and its system-call filter, which holds for
  a raw system call and for the programs a mod starts too. Mods load only once that filter is in force: where it
  can't be set, none is loaded, as Learn & Play loads mods only with its guard in the process
  ([Decisions](#decisions)). `rearmed-mods` builds for Linux from its own sources, with its settings app in GTK (from
  its 0.22.0), and has all its mods but Tone Host, whose helper is a Mac program, and Song Stems, the
  Mac's for now ([Decisions](#decisions)); its note and highway colours run with the render API, and Sunlight's
  picture grade and Start On Secondary Monitor's choice of screen are the Linux shell's own (`rs_picture_grade`,
  `rs_window_screen`). Seven-String Guitar plays a 7-string chart in a Mac
  archive, and a song with it on no longer crashes on the note detection's thread now that WC1b gives back the frame
  its WC1 edit grows ([the Log](../LOG.md#log), 2026-12-10).
- **Install** (new in 1.23.0): `install/rs_install.py` sets the game up from the player's own Steam (the Mac depot,
  the DLC, the first Rocksmith's DLC the account owns), puts it in the applications menu, and starts it; its window
  (`install/rs_gui.py`, GTK) follows the Mac installer's, Settings and switches with every option the Linux build
  has, and tells of a newer release as the Mac's does, with a link to its page, though it doesn't replace itself.
  The packaged edition is an AppImage built on Ubuntu 22.04 (glibc 2.35 and up).
- **Asked for** (2026-11-27, the project's issue 18): a Linux build, by a player on Bazzite with KDE, as an
  AppImage.
- **The machines in mind**: for x86-64 a PC with Bazzite, the image-based Fedora the request came from, and a
  Steam Deck; for arm64 an Apple silicon Mac with Fedora Asahi Remix, not yet at hand.
- **In the tree** (new in 1.23.0): in `docs/linux`, the edition's pages, the arm64 findings ([ARM64.md](../ARM64.md)),
  this plan and its log ([LOG.md](../LOG.md)); in `linux/`, the table of the Mac game's 681 imports with what the Linux
  build does about each (`darwin-imports.tsv`, checked against the image by `import_census.py`), the first run
  (`first_run.py`), the x86-64 build (`Makefile`: the loader and patching in `src`, the Darwin layer in `darwin`, the
  shell, the OpenGL libraries) and its tests, the install (`install/`), and the latency tools (`latency_test.py`, with
  `tools/latency/loop_test.py` beside it).
- **Learn & Play** (not released): not in this edition yet, whose setup says so when Steam won't give the account the
  Mac game. A Linux build of it is being written in three stages: the Windows game translated to C as on the Mac, on
  the same Win32 layer (`win-x86/shims`), drawn by its Direct3D 9 layer through the renderer's OpenGL path, to be
  carried by the AppImage and built by its setup on the player's PC. Stage 1 is done (2026-12-14,
  [the Log](../LOG.md#log)): what of it needs no window, no sound and no game builds on x86-64 Linux, with gcc and
  with clang, and passes its tests ([TESTING.md](../TESTING.md#tests-in-the-repository)):
  - the Win32 layer, the Steam face and the online layer, with the names of macOS they use from `compat/`, and their
    tests: kernel32's waits and files, the input, the Steam face's guest ABI, the online layer's vtables;
  - the 32-bit runtime: a guest thread's ID is the kernel's number for it, and a guest's `ldmxcsr` sets an x86-64
    host's rounding and flushing as it sets arm64's;
  - the recompiler: `build.ninja` with the host's compiler and `ar`, position-independent code, the hook tests (their
    mods `.so` files, which Learn & Play's mod loader finds `rc_mod_abi` in), and the 32-bit hand cases, inner cases
    and differential test;
  - the translation's scripts (`win-x86/build/translate.sh`, `win-x86/install/lp_build.py`): Linux's cores, memory and
    compiler;
  - the Direct3D 9 layer and its host test, on the OpenGL backend (`make -C linux check-d3d9`, 1,818 checks); its
    `LP_THREAD_CPU` reads each thread's time from `/proc`; and the device logs once when a thread other than its own
    calls it, as EGL, unlike the Mac's CGL, lets a context be current on one thread at a time.

  Stage 2's window and start are written (not released). Its window is SDL 3's, presented from the game's thread,
  with the one EGL context handed between the threads that call the device. Its start puts the home, the network
  guard and its filter first. `linux/lp/lp.mk` builds the program's host part without the game, and
  `make -C linux lp-check` checks it: the window under SDL's offscreen driver and under `xvfb-run`, the start with no
  display and no game, and the names a mod looks up ([TESTING.md](../TESTING.md#tests-in-the-repository)).

  Its picture switches are this program's (not released): Adv Display Settings lists ten, the Mac game's eleven on
  Linux in the same words without ANTI-ALIASING (`LP_LINUX_MENU_OPTIONS`; `RS_METAL_MSAA` does nothing on the
  Direct3D 9 layer's targets, whose depth is a renderbuffer), its PERFORMANCE OVERLAY is MangoHud, which its start puts
  it in, and its start makes the menu overlay again after an AppImage with another `cache_overlay.py`
  ([DESIGN.md](../DESIGN.md#built-in-fixes-and-mods)). The ten rows were seen in a game run (2026-12-19, Mesa's
  llvmpipe under `xvfb-run`); MangoHud around the program was not run.

  Its sound is written too (not released): Learn & Play's audio layer (`win-x86/shims/audio`) builds on x86-64 Linux
  with a host of its own on this edition's sound (`linux/lp/lp_audio.c`, behind the seam `wa_host.h`; the Mac's AUHAL
  units moved as they were into `wa_coreaudio.c`), so its backends, switches, levels and hand-over are the Mac game's on
  Linux ([DESIGN.md](../DESIGN.md#audio)). Its test passes with no sound system and on a made-up one (`make -C linux
  check-lp-audio`, in `check`), and `lp_audio_test.py` measures the layer's delay between made-up PipeWire devices
  ([TESTING.md](../TESTING.md#tests-in-the-repository)). Lower guitar latency is not applicable: its queue is the Mac
  game's, and Learn & Play's input is its own stream's ring.

  The window, the start and the sound are one program (2026-12-18): `lp-host.o` links the sound, `lp_main.c` starts it
  after the filter and before the image, and `lp-check` checks that order and that the program exports what the sound
  servers' modules look up in it. Stage 2 is written; what is left of it needs the game.

  Stage 3's setup is written (not released): `rs_install.py setup --learn-play`, or Learn & Play chosen in the
  installer's window, does what `learn-play.sh` does on the Mac, with its tools (`linux/install/rs_lp.py`): the
  Windows depot from Steam's console, the account's DLC, the copy in `learn-play/game`, Microsoft's DLLs (their
  cabinets read in Python, `win-x86/install/cab.py`, where the Mac uses `bsdtar`), a Python of the build's own (PyPI's
  wheels, pinned), the code image unpacked with the seed the AppImage carries when built with `RS_LP_SEED`, the build
  driver (`linux/install/lp_driver.py` is the interface), and the install in `learn-play/image` with an applications
  menu entry of its own; `run --learn-play` links the program again when the AppImage changed. Its tests pass on any
  machine (`test_rs_lp.py`, `test_cab.py`), and on x86-64 Linux it ran with a made-up game and a stand-in for the
  driver, up to the program's start, and from an AppImage built with the seed, up to the unpacker. The two together
  (2026-12-19): an AppImage built with the seed and `LP_SYSROOT=1` carries both; in a test home with no game and
  `--no-download`, its setup stops at the game with the Steam console command that downloads the Windows depot, and
  with a folder given that has no game, it says so. Nothing has run past the game's step with the setup and the
  driver together.

  Learn & Play's Settings and switches page is written (not released): with Learn & Play chosen, the installer's
  window opens a page of its own that writes `learn-play/settings.env` and `options.env`, which its program reads, with
  the built-in mods and the switches that program reads on Linux, the sound system, exclusive mode, its output and the
  render when asked among them, which its reader takes there (`lp_linux_options_keys` in `win-x86/app/lp_settings.c`;
  [INSTALL](INSTALL.md#learn--plays-settings-and-switches)). Its tests build the page with GTK on x86-64 Linux and
  check what it writes and where; no game has started from it yet.

  Stage 3's build driver is written (not released): `linux/install/lp_build_linux.py` translates the game and the
  Microsoft DLLs, compiles them on the player's PC and links them with the AppImage's `lp-host.o` (`lp-link.sh`), with
  `lp_build.py`'s steps and keys. Its compiler is the player's clang, else gcc (some of msvcr100's parts, which gcc 16
  stops on with an internal compiler error at -O2, are compiled again at -O1; jobs counted by the free memory), else a
  pinned clang 23.1.8 downloaded once (1.9 GB, checked by SHA-256) with the sysroot an AppImage carries when built with
  `LP_SYSROOT=1` (`linux/lp/lp-sysroot.sh`). The program is position-independent whatever the compiler's default, and
  the runtime's `rc_hook.c` and `rc_mid.c` are built at -O0 in it. After an AppImage of another version its relink is
  the link alone, from the libraries the build kept; it asks for a build only when the translator, the hook tables,
  the runtime's headers or the built-in fixes' list changed. Ran on x86-64 Linux with Microsoft's DLLs and a stand-in
  for the game's image; the game itself waits for its download.

  Nobody working on it had Learn & Play until 2026-12-18, so the game has not been translated or run on Linux, and
  the setup and the driver have not yet run together. What is left: [Next work](#next-work).
- **iPhone and iPad**: not applicable. The iPhone and iPad app (experimental, [ios/README.md](../../../ios/README.md))
  builds the Mac and Learn & Play editions' arm64 code; this edition runs x86-64 code as it is. Their status:
  [the Mac's plan](../../mac/PLAN.md#status), [Learn & Play's](../../windows/PLAN.md#status).

## Open issues

**Faults and limits**

- **The Steam Deck's PipeWire daemon crashed once** ([the Log](../LOG.md#log), 2026-12-01); not understood. An earlier
  crash there, in PipeWire's listing when the device watch and the game listed the inputs at once, is fixed: the
  listings take turns (2026-11-30).
- **PulseAudio asking in larger pieces**: on a Linux Mint 21.3 PC PulseAudio went on to ask for the game's sound in
  larger pieces in some starts, up to 448 to 640 frames at a time (688 at LatencyBuffer 2) to the end of the start, most
  often after its output had run dry at the main menu or the song list; in the others it asked for 128 frames at a time,
  or 128 to 256 ([the Log](../LOG.md#log), 2026-12-12). The engine renders when the output asks there (new in 1.23.0), so
  the output keeps its sound, but it then reads the guitar's queue as many times at once: with the slot more the queue
  trimmed about 12 and 43 times a second and ran empty about 9 and 26 in two starts whose output had run dry (in one of
  them the requests were seen to grow), and with a version that kept room for a whole request it ran empty 5,214 times
  and at least 1,800 and 2,600 times in two minutes. Why: its output ran dry at the Wi-Fi card's stalls (below; 35 of 39
  dry spells on their grid), and after an underrun PulseAudio raises its output's watermark, by its source, to the end
  of the start. Now the layer keeps the input and hands it to the game a block's worth before each render (new in 1.23.0;
  also for ALSA and exclusive mode, whose card is read on a thread of its own; [DESIGN.md](../DESIGN.md#audio)): four
  starts trimmed 1 to 7 times and ran empty 0 to 3 times, at the start or a stall alone, where the version before ran
  empty 542 times in a start, and exclusive mode had 16 and 3 trims, 5 and 1 empty reads, where it had had 72 and 269,
  14 and 107. Its cost: what the layer keeps follows PulseAudio's timing, about 6 to 7 ms in a start whose output
  doesn't run dry, but 10 to 15 ms (the sound read up to 21 ms old) once it has, as PulseAudio's requests then swing by
  up to about 22 ms ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)); exclusive mode keeps 4.4 ms. With the Wi-Fi off,
  five starts with the hand-over had no such dry spell to raise it, yet three kept 9 to 11 ms from their first seconds
  (the sound read 11.5 to 12.9 ms old) and two 5 to 6 (3.4 and 4.4 ms old), the input coming in lumps; the version
  before found nothing to read 1,600 times in a start there ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). The lumps
  were the desktop's Sound settings window's doing: its level meter recorded from the cable, so PulseAudio ran it at
  44.1 kHz, resampled for the game; with it closed the cable ran at 48 kHz, and four starts kept 5.5 to 7.1 ms, the
  sound read 3.0 to 6.6 ms old ([INSTALL.md](../INSTALL.md#known-issues) says to close it). Open: whether the hand-over
  could come down again when the swing stops (it gives up a buffer only after windows of 2 s with none made up).
  Listened to there through PulseAudio (three songs, 18 minutes): the tester heard it right and the delay felt good; the
  log had 3 trims, 2 empty reads and 2 dry spells, the layer keeping 6.3 ms and, after a dry spell, giving up six
  buffers to keep 4.5 ms to the end, the sound read 2.7 ms old. Not yet tried with an audio interface or on another
  PulseAudio desktop.
- **Stalls of about 0.4 s on the Linux Mint PC, from its Wi-Fi card** (found 2026-12-12): in most starts there, once or
  twice, a real-time audio thread of the game, or PulseAudio's own, stopped for 392 to 399 ms, a gap in the sound. The
  PC is on a cable, with its Wi-Fi card (a Realtek RTL8192CE) on but not connected; NetworkManager has it look for
  networks every two minutes, and its driver powers the card up for each scan with about 390 ms of busy waiting in the
  kernel, on one CPU, which Ubuntu 22.04's kernel (5.15, voluntary preemption) gives to no other thread meanwhile. A
  real-time thread woken on that CPU waits there, as the scheduler moves one off only for another real-time thread;
  ordinary threads are woken elsewhere. All 21 stalls of 46 starts fall on the scans' 121 s wall-clock grid, and with no
  game running a sleeping thread on each CPU overslept 393 to 399 ms on the scan's CPU alone, at three scans in a row
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). Not the game's: the desktop's own sound stops too, whenever
  PulseAudio's thread is the one woken there. With the Wi-Fi off, seven starts had none (19 of 46 had had one or two),
  and the sleeping threads none either. Left: whether the program should say so, as a troubleshooting line has it
  ([INSTALL.md](INSTALL.md#troubleshooting)), when it finds an unconnected Wi-Fi card on a kernel without full
  preemption.
- **JACK's input in pieces** (found by reading, not seen): `src/audio_jack.c` never sets `rs_audio_input_burst_frames`
  (PipeWire's backend does), so at a server period above 128 frames the input queue keeps no room for a piece of several
  slots. JACK runs the captures before the render in each callback, so the pieces don't swap places with the reads as
  PipeWire's did at 256 frames; a period above 128 frames has not been run. PipeWire's JACK library at 64 or 128 frames
  is not affected.
- **The game's own songs not listed for one player** (issue 18): the songs of the player's DLC were listed and
  the game's own were not. The machines here list both (the song list against the Mac's,
  [the Log](../LOG.md#log), 2026-12-08); the player's answer is still to come.
- **What needs the Metal renderer or macOS**: no renderer choice and no COLOR row (the Metal renderer's colour
  choice), and rearmed-mods' Tone Host, whose helper is a Mac program, does not run. The render API
  (`rs_render.h`) is here on OpenGL ([DESIGN.md](../DESIGN.md#renderer)); unlike the Metal core's, it counts every
  texture unit, so a hidden texture left bound to a unit the draw's program doesn't sample hides that draw too.

**Not tested or not done yet**

- **Learn & Play**: not on Linux in a release. Its Steam license has no Mac download; where Steam won't give an
  account the Mac depot, the setup points at Learn & Play's own setup, written and not released
  ([open question 14](#open-questions)).
- **arm64**: investigated only ([the steps](#arm64-the-steps)).
- **A JACK server of its own** (jackd): PipeWire's JACK library ran the game with sound and inputs; a jackd server has
  not been run, and JACK's latency has not been measured.
- **A cable plugged in and pulled out by hand** while the game runs: on the Linux Mint PC the cable put back never came
  back, through PulseAudio and in exclusive mode, which the layer now fixes (new in 1.23.0): the game's close of an input
  gone is answered as Core Audio does, each input keeps one UID string while it is listed or open, the inputs the game
  has started are kept running by the layer's watch (put back before the game looked, a capture that could not be
  started, tried again less and less often, or one ended on its own), the game is told of each change twice,
  exclusive mode lets go of a card pulled out, and the level the game last set is put back on the cable's control at
  each start of its capture. The layer's test pulls the cable out and puts it back, and on the Mint PC the cable came
  back each time, through PulseAudio and in exclusive mode: put back in its port, in another, and at once ([the
  Log](../LOG.md#log), 2026-11-29 and 2026-12-12; its level put back by the test alone). To try through PipeWire, and in
  exclusive mode over PipeWire. Left, read in the code and not seen:
  - in exclusive mode an output card pulled out stops the game's sound and, with the hand-over, every input's with it,
    and keeps its card from the desktop's sound server until the game ends; and an interface's input that stops on its
    own while the game's output holds the card leaves the list for the rest of the run;
  - with a JACK server of its own (jackd) the cable read beside JACK leaves the list once the game holds it, as the
    check that it is free finds it busy: the game's scan closes it in the scan that opened it, so it is never heard;
  - in exclusive mode over PipeWire, two inputs of one kind on different cards (an interface and a USB headset, or two
    cables, as for two players): the server stops listing a card the game takes, and the layer lists that card's
    inputs after the server's, so the list's order changes while the game's scan opens its inputs one by one by their
    place in it; one input may then be opened in place of another, and the other not at all for the run. The fix: a
    held card's inputs kept in the place they had (`audio_exclusive.c`, `inputs()`);
  - with ALSA and no sound server (or the settings' ALSA choice), a card that isn't USB is listed with the channels its
    device takes while it is free, and with two once the game holds it, so a guitar on such a card with other than two
    channels is silent. The fix: the count last read kept while the device is busy (`audio_alsa.c`);
  - a sound server restarted while the game runs: its sound never comes back, and with PulseAudio its inputs are tried
    on the connection that has gone;
  - an input listed that can't be opened holds up the game's own start or stop of another input at each try, up to 1 s
    in ALSA and exclusive mode while its card is busy (the tries 2 s apart at first, then up to 30 s);
  - the layer's test has no card of ALSA's, so exclusive mode's handling of inputs is read in the code alone: a device
    gone, its reader stopped and the device listed again; a reader shared by the entries of one device, and refused to
    another input of other channels on that device; no input of a card the game holds sent through the server; and
    the inputs of a held card kept in the list until the server lists other inputs of that card.
- **Exclusive mode and an interface whose inputs the server splits**: the default (UCM) profile of some interfaces
  (Behringer's UMC202HD, 204HD and 404HD, MOTU's M2 and M4, and others in alsa-ucm-conf) makes one input of each of
  the device's channels. Exclusive mode reads the device at the input's channel count, so a mono input hears the
  device's channels averaged (a guitar in input 2 heard 6 dB down, with input 1 mixed in), the same on each of them,
  and an input of other channels on that device (the M4's stereo pair) is refused. Through PipeWire or PulseAudio each
  is right. The fix: PipeWire says which channels of the device each is (`api.alsa.split.position` and
  `api.alsa.split.hw-position`), so the reader would open the device at its own channel count and give each input
  its channels. Read in the code and in alsa-ucm-conf and WirePlumber's sources; not seen (no such interface here).
  Older than the readers per device: before, one reader per card did the same.
- **Full resolution's pointer on a real scaled desktop**: checked on a virtual KWin screen only ([the
  Log](../LOG.md#log), 2026-11-29).
- **The game on another screen, on GNOME or another compositor** (new in 1.23.0): rearmed-mods' Start On Secondary
  Monitor, through `rs_window_screen`, was checked in KWin's virtual session with two screens, and then played on a
  desktop with two real screens ([the Log](../LOG.md#log), 2026-12-10 and 2026-12-11); not on GNOME or another
  compositor, whose Xwayland may not have KWin's coordinates.
- **A throw through the game's code** ([open question 15](#open-questions)).
- **The trims of the guitar input, on a Steam Deck** (new in 1.23.0): Linux's sessions had shown 300 and more trims each,
  where the Mac's show a few. At a Steam Deck's 256 frames PipeWire's backend handed each quantum over as two slots back
  to back without saying so, and in two starts of five the queue took them for stale and trimmed 46 and 77 times a
  minute, with 23 and 55 empty reads a minute; at 128 frames it did not. PipeWire's backend now says the size of its
  pieces, as PulseAudio's did, and the queue keeps room for a whole piece (none for PipeWire's pieces of two slots with
  the lean queue): no start trimmed after that without Lower guitar latency, at 256 frames with made-up devices on the
  Bazzite PC ([the Log](../LOG.md#log), 2026-12-12). Not yet played on a Steam Deck: a session at its default minimum
  quantum with `RS_AUDIO_LOG=1`, its trims and empty reads read from the log.

## Next work

To do before a release, and after it, with no promise of when:

- **The first release's AppImage, played**: `tools/release/linux.sh` and the Release workflow's Linux job build the
  AppImage for a release, `publish.sh` uploads it with the installer and checks it by download, and `bump.py` marks
  this plan's and its log's entries as released too. `linux.sh` has run on the Bazzite PC with podman, and the job
  with Docker on GitHub's runner, on a fork's test branch with the signing job off and nothing published (2026-12-10).
  1.23.0 is the first release made with them; its AppImage, downloaded from the release's page, is still to be played.
- **One case-insensitive file lookup**: the iPhone and iPad app's (`ci_path` in `tools/ws7/recomp/runtime/rc_file.c`,
  on iOS alone) and this edition's (`dw_path` in `linux/darwin/dw_file.c`) do the same job, the game's spelling of a
  path turned into the disk's, in two ways. The iOS one takes whichever match the folder lists first, and covers the
  runtime's file calls; this one takes the first in byte order, and covers the Darwin layer's too (`mkdir`, `rename`,
  `unlink`, `chdir`). One in the runtime, for both, would keep them alike; both turn a path before a mod's file provider
  sees it, where the Mac passes the game's spelling, which a mod's provider would have to agree with.
- **Rocksmith.ini forced as the Mac's and the iPhone and iPad app's**: `offline_ini` in `install/rs_install.py` writes
  the same keys, but differs from the Mac launcher's and the iOS app's (`tools/play-native/test_settings.py`,
  IniForcing, holds those two alike) in three cases: a repeated `[Net]` gets `AutoLogin=0` in the first alone and the
  key dropped from the rest (theirs: in each), `[Net] ` with a trailing space is taken as `[Net]` (theirs: not), and
  blank lines at the end are dropped. None leaves `AutoLogin=1` in force. Linux's writer as a third in those tests
  would say which way all three should go.
- **`loop_test.py`'s choice of channels**: a loop channel whose loudest sample is under 400 is not read (the
  Bazzite PC's cable came in at about 240), and a channel with the guitar on it by another way, an effects unit's
  output, is taken for the game's sound, 3 ms after the pluck. An answer that soon cannot be a game's; the level to
  look for could be the channel's own ([the Log](../LOG.md#log), 2026-12-09).
- **JACK's latency**, first through PipeWire's JACK library (`pw-jack`), then a jackd server of its own.
  `latency_test.py` finds the game's stream by the name `rs-rearmed`; the JACK client is `Rocksmith 2014`. With it, the
  JACK backend telling the trim the size of its input's pieces, as PipeWire's does ([Open issues](#open-issues)).
- **JACK's cable read through ALSA, handed over as the output asks**: where JACK hasn't got the Real Tone Cable, its
  backend reads it through ALSA beside the server, on the cable's own clock and thread, and hands it to the game as it
  comes. The layer's hand-over, which PulseAudio's and ALSA's inputs have (`hand_input`, `linux/darwin/dw_audio.c`), is
  made for such an input; it is a backend's whole, not an input's, so JACK's own ports would need to stay as they are.
  To be measured with the cable on a JACK server.
- **Steady latency for USB audio by default** (`RS_AUDIO_USB_STEADY`, off now): measured with the Blender and the Real
  Tone Cable on the Bazzite PC and on the Steam Deck (the Blender 21.1 ms at a minimum quantum of 128 and 25.5 at
  SteamOS's 256, against 23.8 to 26.8 and 34.1 to 38.5 without; the cable 22.2 and 24.5, against 27.2 and 32.5); then
  other interfaces and a played session of songs. The installer's window suggests it while a USB audio device is plugged
  in. Lower PipeWire's minimum buffer while playing (`RS_AUDIO_MIN_QUANTUM`) is a switch for SteamOS's 256, off; the
  window could suggest it where the minimum is above the game's buffer, now that a session of songs has played well at
  128 on the Deck; more sessions and other Decks first. Wi-Fi power saving off while playing (`RS_WIFI_POWER_SAVE_OFF`)
  is off too: the window could suggest it where steamos-manager has power saving on; one Deck's Wi-Fi so far. With
  the cable, in the
  output's callback, the lean queue keeps a second slot of the cable's sound (the cable is a clock of its own): whether
  it can be taken off without empty reads.
- **The settings page's layout on the Mac** (the maintainer's to say): this page shows the switches tried for less
  delay or a lighter picture in their groups, and a long description behind an information button; the Mac's sheet,
  Learn & Play's too, keeps them under Advanced, with its own short lines. Moving them there is a change to
  `optionSpecs`, and this page's `LINUX_NOT_ADVANCED` would follow it.
- **32 frames**, the launcher's least (18.0 ms on the Arch desktop in exclusive mode): the game still takes the guitar
  in slots of 128 frames, and the lean queue waits for a late slot three tenths of the output's buffer, 0.2 ms at 32,
  where a slot comes every 2.7 ms. A played session there missed eight times early on and kept the spare from then
  (`audio_in.c`, `wait_for_slot`): below a slot's size the wait, or the lean queue itself, wants another rule, within
  what the output's callback can spend waiting. The card's input has room for eight periods, 5.3 ms at 32; that
  session, with `RS_AUDIO_LOG` (whose writes are on the audio threads), ran over twice, and one without it did not.
  More room at small periods, measured for the delay it may add where the input follows the output's buffer (implicit
  feedback). Until then Lower guitar latency off is the advice at 32.
- **Song Stems on Linux**, after the first release ([Decisions](#decisions)): its helper and the GPU routes are on
  rearmed-mods' fork (`port/linux-stems`, `port/linux-stems-vulkan`); what was left on them is in
  [the Log](../LOG.md#log) (2026-12-10).
- **Steam as a Flatpak, and Debian's own package**, after the first release (`steam-installer`; Ubuntu's own, `steam` on
  Ubuntu 22.04's base, set the game up on the Linux Mint 21.3 PC, found running and started by `/usr/games/steam`,
  2026-12-12): the setup run with each, on a fresh Ubuntu 26.04.1 desktop: the Flatpak alone, opened before Steam has
  ever run and again signed in; the package for another user; then both for one user, with the package's Steam left
  signed out and then used once. It finds each (`steam_choice`, [DESIGN.md](../DESIGN.md#installer-and-build)) and
  starts it by its own program (new in 1.23.0); neither tried. What to read there: whether a write into the Flatpak's
  pipe from outside its sandbox reaches its Steam, where its `download_depot` puts the depot, and whether its Steam
  signs the other one out.
- **A copy of the game on another drive** than the home folder.
- **One PipeWire loop for the inputs**: the game's ten inputs are ten PipeWire loops, each with a real-time thread of
  its own, of the 25 RTKit gives a user ([the Log](../LOG.md#log), 2026-11-29). On the Bazzite PC at 64 frames
  (2026-12-09) each of the ten, the mixer's twelve channels apiece, took 34 to 55 µs of a 1.3 ms cycle and started 47 to
  101 µs into it; whether they have a part in the pops heard at 64 is not known.
- **From the review of the pull request** (2026-12-13), left for after the first release:
  - The guard's check of a command that opens a web page (`opens_url`, `netguard_rules.h`) misses `kde-open5`,
    `sensible-browser`, `x-www-browser`, `gio launch` and the like, and on Linux, with `-` among the characters a word
    may follow, it refuses a harmless command with an `--open ` or `-open ` option. A list of the openers by name
    would do both. The filter is not touched by it: what such a command reaches is a browser already running.
  - The program's own check of the image: the installer refuses a game program of another build by its SHA-256
    (`gamefiles.py`), but `rs-rearmed --image` checks the size alone, and only the edits check the bytes they replace;
    the overrides, hook points and mid points are written at the pinned addresses. A hash of the image at the start,
    or each site's bytes checked as an edit's are, would refuse another build there too.
  - Exclusive mode: `output_card()` lists the server's inputs outside `g_refresh_lock`; the output's fallback to
    PulseAudio doesn't say it renders when asked; `play()` ends for good when its card fails.
  - Smaller, in the sound: the run-time limit of 200 ms (`RLIMIT_RTTIME`, `audio_common.c`) is set for the whole
    process and kept where RTKit refuses (no thread is real-time then); `pthread_attr_setschedparam` is glibc's, which
    answers the Mac's priorities with `EINVAL` (the thread starts with its default); the input entries are never used
    again (32 devices listed in a run, no more); `input_captured` reads the channel count while a refresh rewrites it.
  - The AppImage runtime has libfuse (LGPL-2.1) in it, linked statically
    ([THIRD_PARTY_NOTICES.md](../../../THIRD_PARTY_NOTICES.md)); the runtime's release tag has its source and build. A
    release could carry libfuse 3.15.0's source and the runtime's patch to it beside the AppImage, as it once did
    FFmpeg's.
- **Left from X1**: the test programs built as x86-64 Mach-O, and `shims/libstdcxx`'s ABI test against the system's
  library ([X1](../LOG.md#x1-the-games-initializers-run)).
- **Learn & Play on x86-64 Linux** (not released), after stage 1 ([Status](#status)); on arm64,
  [step 6](#6-learn--play):
  - **Stage 2, its program**: its window, its start and its sound written, in one program ([Status](#status)). Its
    sound, to settle in a game run: the game's sink and guitar streams through each backend, Wwise's new sink on a
    change of the default output (no WASAPI notice of it here), calibration with the cable's control, and whether a
    request larger than the ring (a forced quantum, JACK at 1024) should be waited for with `RS_AUDIO_ONE_CALLBACK=0`
    too. Its window: SDL 3's, the counterpart of `lp_window.m`, the frame presented from the game's thread, the one EGL
    context passed to a thread that calls the device and let go of before a Win32 wait. Its start, `lp_main.c` on Linux:
    the home, the network guard and its system-call filter first, and mods only with it in force, as this edition's
    program has them. To settle in a game run: whether the game calls the device from a second thread (the log line of
    stage 1, and `LP_GL_LOG=1`'s hand-overs), and SDL's swap from the game's thread on X11, Xwayland, KWin, Mutter and
    NVIDIA's driver (if it fails: `eglSwapBuffers` of the program's own). Also to settle there: the three window modes
    and their Resets, the pacing of a hidden window, filtering on the layer's framebuffers, MangoHud around the
    program, and mods as `.so` files. MSAA: `picture_gl.c`'s twins take a target whose depth is a texture, and the
    layer's depth is a renderbuffer, so ANTI-ALIASING is not in its list until they take that too. Left out so far:
    whether Alt+Enter should be the game's own full screen, as in this edition's program. The app id, the applications
    menu entry, the linking again after the AppImage changes and the sound servers' modules beside the linked program
    (`audio_select.c` loads them from the program's own folder) are the setup's: stage 3.
  - **Stage 3, its setup** (written, [Status](#status)): to run with the game, the depot's download through Steam
    for Linux, the seed's unpacking of the real exe, the build driver and the program it links, a relink after an
    AppImage of another version (a relink that fails starts the program linked before, with its own libraries), the
    window's Stop during the build (it stops the driver's process group too), and the installer's window with Learn &
    Play chosen, looked at (the choice is there only when the AppImage has the program's part and a seed, or Learn &
    Play is set up), and its Settings and switches with the game: a page's switch at the next start, the sound system
    and exclusive mode among them. Not done: a release's `RS_LP_SEED` for the AppImage (optional in
    `tools/release/linux.sh` until Learn & Play is released here). Its start (`rs_lp.run`) puts the program in
    MangoHud for the Performance overlay, as the Mac game's does, but has none of the rest the Mac game's start does
    around its program: PipeWire's minimum buffer and Wi-Fi's power saving for the run. Its settings page leaves those
    out until it has them; to do on that page (`rs_settings.LP_OFFERED`): offer the Performance overlay, which the
    game's own ADV DISPLAY SETTINGS has, and drop Anti-aliasing, which does nothing on the Direct3D 9 layer's
    targets and which that menu leaves out. The
    redistributables' cabinets, which GNU tar can't read, are read by `cab.py` (`lp_install.py`'s `TestRedist` passes
    on Linux).
  - **The sysroot's notices**: an AppImage carries the pinned clang's sysroot (Ubuntu 22.04's glibc, gcc 12's runtime
    and libstdc++, alsa-lib) only when built with `LP_SYSROOT=1`, which the release doesn't set: before Learn & Play
    is released here, `THIRD_PARTY_NOTICES.md` names them with their licences (LGPL-2.1, GPL-3.0 with the runtime
    exception) and where their source is, and the release sets it. Without it, a PC with no compiler is told to
    install clang or gcc.
  - **Left from stage 1**: the release tools name Linux's build as the AppImage's `make check`, which has neither
    `check-gl`, `check-d3d9` nor `lp-check` (Learn & Play's setup and driver tests are in their `linux` suite);
    rearmed-mods has no Learn & Play build for Linux.
- **arm64**: [the steps](#arm64-the-steps), from step 0 on the Mac; the Asahi machine is not at hand.

## Risks

1. **The OpenGL driver** on arm64 (question 1). The Cg shim's `glsl` mode already covers a driver without ARB
   programs; a driver without a compatibility profile is the expensive case. Not a question on a desktop GPU.
2. **Audio latency**: a desktop sound server where the Mac app talks to the device. Measured in step 3; ALSA is the
   way out.
3. **A stub that is reached** through a pointer the call graph did not show. It names itself in the log and stops,
   so it costs a run, not a search. Step 0 is there to find these on the Mac first.
4. **Differences no prototype shows**: glibc's locale, `printf` and `strtod` corners, another `rand` sequence, the
   order `qsort` leaves equal items in. The check is the same session on the Mac app and the Linux one.
5. **Tile-based GPU and draws that sample their own target** (the tuner's glow), undefined in OpenGL: the Metal
   core needed a copy for it.
6. **An external display on a MacBook Air** needs DisplayPort over USB-C, which Asahi lists as in progress.
7. **Memory**: the build and the game on an 8 GB machine. The game takes about 1.2 GB on the Mac; ThinLTO's link is
   the peak of the build.
8. **A third host to keep in step.** Every change to shared code would have Linux to consider beside the two
   editions. The port's answer is a small footprint: the Darwin layer and the shell in their own folder.
9. **Steam updating the Mac build**: as for the Mac edition; `import_census.py --check` says at once when the
   imports changed.
10. **x86-64: moved instructions.** A patch over a short instruction takes its neighbours along; one that is a
    branch target, or misplaces a `rip`-relative operand, is a silent fault. The plan is made and checked at build
    time from the translator's own knowledge of each function, and a site that cannot take a jump gets a
    breakpoint; translating on x86-64 avoids the question.
11. **x86-64: a second mechanism.** Running the original code is not how the other hosts work, so a change to
    hooks, mid points or edits would have two forms to keep alike. The `rc_*` interface is the line between them.

## Decisions

Proposed at the start, none final before the step that tests it; the x86-64 steps
([X0](../LOG.md#x0-the-first-run-with-nothing-built) to [X5](../LOG.md#x5-fixes-and-mods)) have tested those they reach.

- **The Mac game first.** Learn & Play is the smaller port, and the iPhone and iPad app (`ios/`) began with it for that
  reason; this one begins with the game it can run. The shell, the renderer's window, the audio layer and the install
  are written for both. Learn & Play follows on x86-64 too (not released), translated as on the Mac, so that it has
  the same built-in fixes, switches and folders there as in the other editions.
- **A Darwin layer of our own**, a table made from `darwin-imports.tsv`, and not an existing macOS layer for
  Linux: the game needs a few hundred functions, most of them libc's, linked into an ELF program.
- **GNU libstdc++ from the system**, as the Mac app takes Apple's copy of it.
- **No Objective-C runtime**: the engine's four functions become native.
- **OpenGL on Mesa.** No Vulkan backend is planned: Mesa's OpenGL is not going away as Apple's is, and a Vulkan
  backend is the Metal core written again.
- **CoreAudio's device model as the audio seam**, as the iPhone and iPad app has it (`ios/compat`), so the audio policy
  stays one source for every host.
- **The game's own contracts stay the Mac's**: macOS key codes at the input sink, Darwin's layouts at the imports,
  the Mac target's names and tables, the folder layout and the process name. A Linux build of the Mac game is the
  Mac target on another host.
- **Offline by construction**: the game's network imports refuse; the guard is for mods.
- **On arm64, built on the player's machine from their own copy**, with Fedora's clang, lld and Python; nothing of
  the game is shipped, and nothing of Apple's headers is copied.
- **The Mac edition unchanged**: what Linux needs in shared code is compiled out on the Mac. What of the Linux
  edition's changes does reach the Mac is under [For the maintainer](#for-the-maintainer).
- **On x86-64 the game's code runs as it is**, behind the same `rc_*` interface, so overrides, fixes and mods stay
  one source; translation there stays possible and is checked to compile.
- **x86-64 before arm64**, as the proving ground for what both share.
- **No Vulkan backend on either CPU**; Zink is the way out where a driver lacks the compatibility profile.
- **The Mac game on Linux too, not the Windows one.** The tables, hook points and fixes are this image's; its code
  is 64-bit and runs on an x86-64 Linux as it is; what it asks of the system is mostly the C library. The Windows
  games are 32-bit programs that ask for Windows, which is Wine's work, and Proton does it today.
- **x86-64 ships as an AppImage** made from a folder that runs anywhere, with none of the game in it.
- **The x86-64 build is a `Makefile`** (`linux/Makefile`), not part of the Mac's CMake project: Bazzite has `make`
  and `gcc` on the host and no CMake, and the loader and the layer need the C library's headers alone. What
  needs more (EGL, SDL, PipeWire) builds in a distrobox.
- **An import with no answer is an address with no access**, not a function that logs: a read of an object is
  caught as a call is, and nothing is generated per import.
- **No filter, no mods** (2026-12-10): mods load only once the network guard's system-call filter is in force; where
  it can't be set, no mod is loaded, as Learn & Play loads mods only with its guard in the process. A mod is native
  code, and the guard's forms of the C library's calls alone don't hold for a raw system call or a program it starts.
- **Song Stems is the Mac's for now** (2026-12-10). The Mac's Neural Engine separates a song as it plays, and the Mac
  edition keeps something of its own for a while. rearmed-mods' Linux build for rearmed-mods itself has every mod but
  Tone Host and Song Stems; the Linux helper, which separates on the CPU, on an NVIDIA GPU through CUDA or on an AMD
  or Intel one through Vulkan, stays on the fork's `port/linux-stems` and `port/linux-stems-vulkan` for later
  ([the Log](../LOG.md#log), 2026-12-09 and 2026-12-10).
- **One release for every edition**: once the Linux edition is on `main`, each release needs a working Linux build
  beside the installer (`publish.sh` refuses one without the Linux files), and the notes' first entries announce it,
  so the next release of any kind is the Linux edition's first. The first waits for rearmed-mods' own release with its
  Linux build, so that it can say there is one; its version number is the maintainer's to choose. A Mac or Learn &
  Play release before then would take the Linux entries out of `docs/release/next.md` for that release (the Release
  workflow still builds the AppImage), or the edition would land on `main` only when its release is wanted.

## For the maintainer

- **Mods, and what differs on Linux.** A Linux build loads mods as `.so` files. rearmed-mods has a Linux build from
  its 0.22.0 (its sources as they are, a compat folder, the settings app in GTK; every mod but Tone Host and
  Song Stems); RS Companion has none. The headers, the names and the `rc_ctx` layout are the
  same as the Mac's. What a mod finds is not all the same ([mods](../DESIGN.md#built-in-fixes-and-mods)):
  - the home is `~/.local/share/rs-rearmed` (`$XDG_DATA_HOME/rs-rearmed`; `RS_NATIVE_HOME` wins), not
    `~/Library/Application Support/RS Re-ARMed`; mods are in its `mods/` (`RS_MODS_PATH` and `RS_LOAD_MODS` as on
    the Mac), the game's files in `game/`;
  - the process is `rs-rearmed`, not `Rocksmith2014`;
  - the game's image is at its own addresses, so `rc_slide` is 0 for the whole run (`src/direct.c`);
  - the game's code is read and run only once the mods have loaded, as the Mac's is: a mod may write the constants
    among it (`__TEXT`'s `__const`, writable and not run here) as the game runs, not its instructions, and switches
    its edit groups on and adds its mid points' hooks in its constructor;
  - there is no `game-dir` file and no `libnetguard.dylib`: the network guard is linked into the program;
  - `rs_picture_grade` and `rs_window_screen` are exports of the Linux program's alone (`src/rsl.h`), which
    rearmed-mods' Sunlight and Start On Secondary Monitor use.

  A mod that looks for the Mac's folders, the Mac's process name or the guard's library has to know Linux's. A
  change to any of these is a change to what rearmed-mods' Linux build rests on.
- **The network guard.** Mods load only behind it, as Learn & Play's rule has it, and only once its system-call
  filter (below) is in force: where the filter can't be set, no mod is loaded. The guard is the Mac's rules
  (`tools/ws8/netguard/netguard_rules.h`, shared with the Mac's `netguard.c`) in the program
  (`netguard_linux.c`), whose `connect`, `sendto`, `sendmsg`, `sendmmsg`, name lookups, `system` and `popen` take
  the place of the C library's for every library loaded after it. A send to `AF_UNSPEC` is judged as the kernel reads
  it (IPv4, and IPv6 from 24 bytes); only `connect`'s `AF_UNSPEC`, a disconnect, passes. Refusals go to
  `logs/netguard.log`. Beyond the Mac's: a seccomp filter (`rs_netguard_filter`), set before any mod loads, lets the
  game's process and every program it starts make no socket but a unix or netlink one, and no io_uring, so a mod's raw
  system call and its `curl` or helper are kept off the network too; loopback IP is refused with the rest. It sets
  `no_new_privs`: a setuid program started from the game runs without its privileges. A mod that needs a local server
  has a unix socket.
- **Shared code** (new in 1.23.0). What the Linux edition changed outside `linux/` and `docs/linux`. What reaches the
  Mac and Learn & Play came in commits of its own before the edition's, each with what was checked on the Mac in its
  message: among them the guitar input queue's crossfade, Lower guitar latency and the hand-over's two values
  (`audio_in.c`), the game-file copy's account, the Steam layer's rule for a non-Steam shortcut, Seven-String's WC1b,
  the renderer's one hash, the network guard's rules in one header, the mid point rule (`rc_mids_fix`), and the
  `#ifdef __linux__` branches of the runtime, the built-in fixes, the Steam layer and the game's AES. What is Linux's
  alone or names its pages came with the edition's own commit: the release tools' Linux part and the Release
  workflow's Linux job, CMake's `linux.*` tests, the latency tool (`tools/latency`) and the title logo's
  (`tools/loadscreen`), `rs_render.h`'s and `docs/mac/METAL.md`'s word on its OpenGL renderer, and the texts that name
  the edition (README.md, AGENTS.md, CONTRIBUTING.md, `docs/EDITIONS.md`, the issue template, `docs/release`, the
  `/release` skill, THIRD_PARTY_NOTICES.md, and the Mac's and Windows' pages where they link Linux's). A change to any
  of it reaches Linux too (`tools/release/scope.py` says which suites). What of the input queue was played on the
  Mac, and what was not reached there, is in [its plan](../../mac/PLAN.md#open-issues).
- **Learn & Play on Linux** (not released). What its stage 1 changed outside `linux/` and `docs/` is compiled out on
  the Mac, or leaves the Mac's objects as they were (compared byte for byte), but for two changes that are meant:
  `LP_THREAD_CPU`'s reading of the threads (`win-x86/shims/win32_frame.c`), whose line reads the same on the Mac, and
  the 32-bit differential test's runner, which sets each case's rounding and flushing on the Mac too. On Linux,
  Learn & Play's mod loader takes a library with `rc_mod_abi` among its ELF names (`runtime/rc_mods.c`), so a mod for
  it there would be a `.so` file built with `rc_mod.h`, as the hook tests' are; no released program has that yet.
- **JACK, to check**: its input in pieces ([Open issues](#open-issues)), and its latency, never measured
  ([Next work](#next-work)).

## arm64: the steps

Each step ends in something that runs, so a wrong turn shows early. Sizes are of new or changed code and are
estimates from the Mac's counterparts. If x86-64 goes first, the Darwin layer, the shell, the OpenGL path, the audio
layer and the install arrive from it, and steps 1 to 4 here are what is left of each.

### 0. Count what a session reaches (on the Mac)

The table's classes come from reading; a run settles them.

- A switch in the thunk generator (`thunks/gen_thunks.py`) that counts the calls of each import, and notes the
  arguments that decide a stand-in: each `sysctl` name, each audio property selector by kind of device, each
  CoreFoundation and IOKit key. Written to a file in `logs/` when the game quits. Off, the thunks are as they are.
- A build of the Mac app with it, and one session through what the game has: the title, a profile, a song with a
  guitar, Score Attack, a Guitarcade game, Session Mode, a lesson with its video, the tone designer, Multiplayer's
  screens, ENUMERATE, a paste into the song search, EXIT GAME.
- The result goes into `darwin-imports.tsv`: every `stub` confirmed or moved, and the rows a session reaches
  marked, so step 1 starts with what the game needs first.

Needs: the Mac, the game, a guitar, one build. No Linux.

### 1. The tree builds on Linux, and the game's initializers run

No window and no sound: any arm64 Linux does, a virtual machine on the Mac included.

- **A build for Linux**: a driver under `linux/` that runs the same generators with Linux's tools
  ([the table](../ARM64.md#installer-and-build)); everything of ours compiled with `-fsigned-char` and frame
  pointers. The shared sources have no platform conditional today; the port adds them in as few files as it can.
- **The runtime**: its dozen Darwin calls, the two assembly files, the `va_list`, the `jmp_buf` size, the main
  thread's stack, `.so` mods ([the table](../ARM64.md#runtime)). About 150 lines in 10 files.
- **Thunks without the macOS SDK**: the Darwin layer's own header as `sigs.py`'s source of prototypes, and
  `import_census.py`'s reader in the place of `xcrun objdump`.
- **The Darwin layer, first cut**: the table from `darwin-imports.tsv`; the `same` rows; the `adapt` and `emulate`
  rows the initializers and the boot reach (memory, threads and their static initializers, `errno`, the rune table,
  files, time); every other row a function that logs its name and stops. About 1,500 lines with its tests.
- **The three native overrides** in the place of the engine's Objective-C: the clipboard, the alert, the folder
  listing, in a list of their own so that the Mac build is as it was.
- **Tests on Linux**: `shims/libstdcxx`'s ABI test and its 93 names against the system's library, the first thing
  to run; `recomp.hooks` in both runtimes; a test of each adapter against Darwin's layout and numbers.

Done when: `--bind-only` binds all 681 imports with none unresolved, and `--init-only` runs the game's 3,487
initializers.

### 2. A picture

Needs a GPU with an OpenGL compatibility context: the Asahi machine (Mesa's software renderer in a virtual machine
would do for correctness).

- **First, an hour on the machine**: what Mesa offers there (`eglinfo`, `glxinfo`): a compatibility profile, the ARB
  programs, S3TC. The renderer's route depends on it.
- **libRSOpenGL's OpenGL path on EGL**: the context (a window's and a surfaceless one), the loader, the CGL names,
  Apple's legacy identity reported, OpenGL as the default ([Renderer](../ARM64.md#renderer)). 500-800 lines. Its
  offscreen test and the 44 GL sequences then run on Mesa.
- **The shims built for Linux**: Cg (in its `glsl` mode), Bink (FFmpeg for Linux), Steam (its folders), the
  game's libraries.
- **The shell**: a window, the frame clock, input in the game's terms, the display's modes
  ([Platform](../ARM64.md#platform)). About 1,500 lines.
- **A silent audio layer**: CoreAudio's device model with one output and no input, its callback on a timer, so
  that Wwise runs.

Done when: the title screen, the menus by keyboard and mouse, and a song's note highway, without sound.

### 3. Sound and the guitar

Needs the machine, and an interface or the cable.

- **The audio layer on PipeWire**: the device list with each channel, the output graph and its mixer, the input
  callbacks at 128 frames, a real-time thread, the default output followed
  ([Audio](../ARM64.md#audio)). About 1,500 lines.
- **The FFT** behind the note detection and the tuner (`vDSP_fft_zop`), if step 1 has not needed it yet. The
  x86-64 build's is PFFFT, which has a NEON form for arm64 (not built there yet).
- **Latency measured**, against the Mac app's figures on the same hardware
  ([Mac install](../../mac/INSTALL.md#audio-latency)).

Done when: the tuner hears a string, calibration finishes, and a song is played with a guitar.

### 4. Install and play, from a clean machine

- **The game's files** with `gamefiles.py`: Steam's Linux folders, a reflink copy, and the route for the Mac depot
  that works on Asahi ([the routes](../ARM64.md#installer-and-build)).
- **Install and start**: the program and its libraries under `~/.local/share/rs-rearmed`, a launcher script with
  the launch rules of `launch.sh`, a `.desktop` file, the logs, the settings files written by a command.
- **Offline**: the guard's Linux form for a process with mods (on x86-64: `tools/ws8/netguard/netguard_linux.c`,
  linked into the program).
- **Mods**: the `.so` loader. The mods players have need Linux builds from their own projects
  ([for the maintainer](#for-the-maintainer)).
- **The player's pages** ([README.md](../README.md), [INSTALL.md](../INSTALL.md), written for x86-64) take in arm64:
  requirements, build, where things are, playing.

Done when: the documented commands take a fresh Fedora Asahi Remix from a clone to a song.

### 5. Parity and performance

Each on its own, as wanted: the picture's extras on OpenGL (render scale, MSAA, anisotropic filtering, the overlay
through MangoHud; done on x86-64); measured runs (`tools/perf` reads macOS's process tables today); the optimised
build (ThinLTO and PGO with lld); the fences against the kernel's x86 memory order on Apple silicon; the tests'
rules in `tools/release/scope.py` and both `TESTING.md` pages; the editions' comparison table.

### 6. Learn & Play

Its window on the shell, its audio engine on the audio layer, Direct3D 9 with a window on the OpenGL path, and
about 50 lines of small replacements ([Learn & Play](../ARM64.md#learn--play)). Written and built, not run here.

## Open questions

To find out:

- **1.** **Mesa on the Apple GPU**: is there a compatibility profile, and with the ARB programs? Without a compatibility
  profile the stream would need its alpha test and legacy calls rewritten for a core context, a much larger step 2
  (or Zink under it).
- **2.** **The Mac game's files on Asahi**: does `download_depot` work in the Steam that runs there, and where do its
  files land on the host? Else which other route.
- **3.** **128 frames through PipeWire** with a USB interface: clean, or is a direct ALSA device needed? (On x86-64:
  PipeWire gives the game's inputs 128 frames on the Bazzite PC, and songs play with no crackle;
  [X3](../LOG.md#x3-sound-and-the-guitar).)
- **4.** **Which imports a session reaches** (step 0), and whether the two locale calls and the Ethernet address read
  are among them.
- **6.** **x86-64**: can LLVM's Mach-O linker make the test programs with no macOS SDK; how fast is the translated game
  there against the original. (Answered on Bazzite, 2026-11-28: 0x100000000 is free in a Linux process, and
  memory may be made executable.)
- **15.** **A throw through the game's code** on Linux: the unwind tables are registered, and 212 of the 3,487
  initializers have no frame description there. Whether any function that an exception passes has none (Apple's
  linker keeps a compact form of its own beside DWARF) is for the first throwing path to show: the game's file
  reading throws and catches inside Crypto++.
- **14.** **Who can download the Mac depot.** The game on Steam is one app with a Windows and a Mac depot, and an
  account that has it for the Mac has both; whether every account that bought it for Windows does is for the
  console to say (`missing license for depot`). Learn & Play's license has no Mac download
  ([Windows install](../../windows/INSTALL.md)), so its owners are not served by this port.

To decide:

- **12.** **Whether the Mac edition takes any of it**: the three native functions in the place of the engine's
  Objective-C, and the game's socket imports refused at the import as Learn & Play's are, would each work on the
  Mac as well. AGENTS.md asks that the editions stay alike; that is the maintainer's call.
- **13.** **Whether upstream wants a Linux port**, and when to ask. (Answered: asked with the pull request that
  brought the edition to `main`; before then its branch kept its changes to shared code small and compiled out on the
  Mac.)
