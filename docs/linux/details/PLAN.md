# Linux: status and plan, in full

The short version: [PLAN.md](../PLAN.md).

This page is where the edition stands, what is still to do, and in what order. The other pages:

- the other editions' plans: [Mac plan](../../mac/PLAN.md), [Windows plan](../../windows/PLAN.md);
- how things are checked: [TESTING.md](../TESTING.md); the measurements: [PERFORMANCE.md](../PERFORMANCE.md);
- what the port needs and why: [DESIGN.md](../DESIGN.md) for x86-64, [ARM64.md](../ARM64.md) for arm64;
- what has been done, with what was measured and how: [LOG.md](../LOG.md). It has the steps that brought the x86-64
  edition to a game played (X0 to X5), and [the Log](../LOG.md#log), by date.

A path here that starts with `src/`, `darwin/`, `gl/`, `compat/`, `install/` or `test/` is under `linux/`. One that
starts with `runtime/`, `overrides/` or `thunks/` is the recompiler's, under `tools/ws7/recomp`.

## Status

What the edition does today. What has not been tested or done is under [Open issues](#open-issues).

- **Released** from 1.23.0, its first release. An item marked as not released is on `main` only. A release builds
  the AppImage in a container of Ubuntu 22.04 (`tools/release/linux.sh`, the Release workflow's Linux job).
- **Checked on** ([the Log](../LOG.md#log), 2026-11-28 to 2026-12-12):
  - the Bazzite PC, where it is played: an AMD Ryzen 5 PRO 4650GE with its Radeon graphics; Bazzite 45, glibc 2.44,
    Mesa 26.3.1, PipeWire 1.6.11;
  - a Steam Deck: SteamOS 3.9, PipeWire 1.6.8;
  - an Arch desktop: an NVIDIA GeForce RTX 2080 Ti on NVIDIA's own driver, with a PulseAudio daemon, and PipeWire
    since;
  - an Ubuntu 24.04 PC: an Intel Core i7-4790S with its HD Graphics 4600, Steam as Canonical's snap. The setup took the
    game and its DLC from Steam, and a song has been played;
  - an Ubuntu 26.04.1 PC: an Intel Core i7-7700 with its HD Graphics 630; Mesa 26.0.8, Wayland, Steam as the snap. The
    same, with mods;
  - a Linux Mint 21.3 PC: an Intel Core i7-4790S with its HD Graphics 4600, on Ubuntu 22.04's base, whose glibc 2.35
    is the AppImage's floor; PulseAudio 15.99.1, Ubuntu's own Steam package. The setup took the game from Steam, and
    it has been played through PulseAudio and in exclusive mode.
- **x86-64: played** (new in 1.23.0), first on the Bazzite PC on 2026-11-28. The Mac game's own code runs as it is,
  under a loader and a Darwin layer of the project's ([X1](../LOG.md#x1-the-games-initializers-run) to
  [X5](../LOG.md#x5-fixes-and-mods)). A player has played songs, official and custom, from a library of about 2,000,
  with the Real Tone Cable and with a 12-channel USB interface. Menus, videos, full screen, the tuner and calibration,
  and note detection all work, with no crackle.
- **Sound** (new in 1.23.0).
  - The game's Core Audio calls go to PipeWire, JACK or PulseAudio, each a module beside the program. Else they go to
    the sound cards through ALSA itself. `src/audio_select.c` chooses: the installer's Sound system,
    `RS_AUDIO_BACKEND`, else the first that answers.
  - Exclusive mode (`RS_AUDIO_EXCLUSIVE=1`, or `ExclusiveMode=1` in Rocksmith.ini) opens the game's cards through
    ALSA, for it alone.
  - On PipeWire the game's calls are PipeWire streams. Each channel of an interface is an input of its own. The game is
    told of inputs that come and go. The engine's thread is real-time.
  - From the interface's input to its output, through the game, by a cable loop, on the interface's Pro Audio profile
    at 128 frames:
    - 25.4 ms as it is;
    - 22.7 ms with the lean input queue (`RS_AUDIO_INPUT_LEAN=1`);
    - 20.1 ms with the installer's Steady latency for USB audio (`RS_AUDIO_USB_STEADY`, a rule for WirePlumber) and
      the engine's render in the output's callback, which that switch turns on.

    64 frames took nothing more off.
  - The Mac on the same interface measured 22.9 ms ([the Log](../LOG.md#log), 2026-11-28). Windows with ASIO measured
    21.5 ms through the game at 128 frames (RSModsPlus issue 81).
  - What is left is mostly the game's own blocks: its 128-frame input slots, its 256-frame engine block and its output
    ring.
  - The other sound systems, exclusive mode and the Steam Deck are measured in [the Log](../LOG.md#log) (2026-11-29
    to 2026-12-08).
  - Against the Windows game under Proton on the same PC, with RS_ASIO and PipeASIO on the same PipeWire graph, by
    plucks: 21.4 ms to its 27.1 at 128 frames, and 17.9 ms to its 20.5 at 64 (2026-12-09).
  - On PulseAudio the server is asked for 128 frames at a time, and the engine renders when the output asks. With
    PulseAudio and ALSA (exclusive mode too) the guitar's input is handed to the game as the output asks (2026-12-12).
- **Picture** (new in 1.23.0): the renderer's OpenGL path through EGL, on Mesa or NVIDIA's own driver, in an SDL 3
  window.
  - Done on OpenGL: the render scale (50 to 200%, supersampling above 100), sharpening, full resolution on a scaled
    desktop, MSAA, anisotropic filtering, low-latency presentation, and the performance overlay (MangoHud's, where it
    is installed).
  - Adv Display Settings lists twelve switches: the Mac's thirteen without RENDERER, and HDR in COLOR's place (not
    released; `tools/play-native/cache_overlay.py`: `LINUX_MENU_OPTIONS`).
- **Videos**. Both games' are native (not released): the Mac edition's Bink library, over FFmpeg, on x86-64 and arm64,
  in the place of each game's own ([DESIGN.md](../DESIGN.md#video-bink)). Every frame of the 394 videos of each game is
  its own library's, bit for bit. The AppImage carries the library (`libRSBink.so`), and a release FFmpeg's source
  beside it. In 1.24.0 the Mac game plays them with its own Bink library, RAD's, loaded beside the image; with
  `RS_NATIVE_BINK=0` it still does.
- **Vorbis and Kiss FFT**. Both games decode their sounds with one decoder (not released), on x86-64 and arm64, made
  from the source the games' own was made from ([DESIGN.md](../DESIGN.md#libraries)). Every sample compared is each
  game's own ([TESTING.md](../TESTING.md#vorbis)). The sound engine's Kiss FFT is one for both too. Neither has been
  heard yet on an arm64 PC.
- **Learn & Play without Microsoft's libraries** (not released): its C runtime, its D3DX and its videos are native. So a
  setup downloads and translates nothing but the game ([design](../../windows/DESIGN.md#libraries)), and the AppImage
  has no other project's C runtime either.
- **Fixes and mods** (new in 1.23.0).
  - The built-in fixes run whole: hook points, mid points, edit groups.
  - The lock on the menus' sound parameters (not released), against a crash of the original's as a menu opens or closes,
    in both games. Checked on x86-64 with the list changed all the time ([TESTING.md](../TESTING.md#unattended-runs)).
    On arm64 that check ran for the Mac game under emulation. On an M1 with Asahi the game was played with the lock
    (2026-12-28), without the check. Learn & Play with it has not run on arm64.
  - The overlay API runs, and the render API on OpenGL with the Mac edition's hashes.
  - Mods load as `.so` files, behind the network guard linked into the program (`tools/ws8/netguard/netguard_linux.c`)
    and its system-call filter. The filter holds for a raw system call, and for the programs a mod starts too.
  - Mods load only once that filter is in force. Where it can't be set, none is loaded, as Learn & Play loads mods
    only with its guard in the process ([Decisions](#decisions)).
  - `rearmed-mods` builds for Linux from its own sources, with its settings app in GTK (from its 0.22.0). It has all
    its mods but two: ToneHost, whose helper is a Mac program, and Song Stems, the Mac's for now
    ([Decisions](#decisions)).
  - Its note and highway colours run with the render API. Sunlight's picture grade and Start On Secondary Monitor's
    choice of screen are the Linux shell's own (`rs_picture_grade`, `rs_window_screen`).
  - Seven-String Guitar plays a 7-string chart in a Mac archive. A song with it on no longer crashes on the note
    detection's thread, now that WC1b gives back the frame its WC1 edit grows ([the Log](../LOG.md#log), 2026-12-10).
- **Install** (new in 1.23.0).
  - `install/rs_install.py` sets the game up from the player's own Steam: the Mac depot, the DLC, and the first
    Rocksmith's DLC the account owns. It puts the game in the applications menu, and starts it.
  - Its window (`install/rs_gui.py`, GTK) follows the Mac installer's. Settings and switches has every option the
    Linux build has. It offers a newer release at its start as the Mac's does, and replaces itself with it once its
    signature checks out ([DESIGN.md](../DESIGN.md#installer-and-build); not released). Not yet against a real release,
    which needs the first one whose AppImages are signed.
  - The packaged edition is an AppImage built on Ubuntu 22.04 (glibc 2.35 and up).
- **Asked for** on 2026-11-27, in the project's issue 18: a Linux build, as an AppImage, by a player on Bazzite with
  KDE.
- **The machines in mind**: for x86-64, a PC with Bazzite (the image-based Fedora the request came from) and a Steam
  Deck. For arm64, an Apple silicon Mac with Fedora Asahi Remix. One, an Apple M1 with Asahi Linux, is at hand since
  2026-12-19. Its page size and its Mesa have been read there, and the Mac game's step 1 runs there.
- **In the tree** (new in 1.23.0):
  - in `docs/linux`: the edition's pages, the arm64 findings ([ARM64.md](../ARM64.md)), this plan and its log
    ([LOG.md](../LOG.md));
  - in `linux/`:
    - the table of the Mac game's 681 imports, with what the Linux build does about each (`darwin-imports.tsv`,
      checked against the image by `import_census.py`);
    - the first run (`first_run.py`);
    - the x86-64 build and its tests (`Makefile`: the loader and patching in `src`, the Darwin layer in `darwin`, the
      shell, the OpenGL libraries);
    - the install (`install/`);
    - the latency tools (`latency_test.py`, with `tools/latency/loop_test.py` beside it).
- **Learn & Play** (new in 1.24.0): plays. The Windows game is translated to C as on the Mac and built on the player's
  PC. It has the same Win32 layer (`win-x86/shims`), a Direct3D 9 layer that draws through the renderer's OpenGL path,
  an SDL 3 window, and an audio layer on this edition's sound ([DESIGN.md](../DESIGN.md#screen-and-window)).
  - **The setup** (`setup --learn-play`, or **Game: Learn & Play** in the installer's window) has Steam download the
    Windows game, or takes a folder. It unpacks the exe with the seed the AppImage carries (`RS_LP_SEED` at its
    build). Then it translates, compiles and links the game
    (`linux/install/lp_build_linux.py`) with the PC's clang or gcc. Where the AppImage has a sysroot (`LP_SYSROOT=1`),
    it can download a pinned clang 23.
  - It installs into `learn-play/` with a menu entry of its own. A newer AppImage relinks it at its first start
    ([INSTALL](INSTALL.md#learn--play)).
  - **Played** on 2026-12-19 on the Arch desktop, built there with clang, with the player's own profile
    (`RS_STEAM_ID`) and rearmed-mods loaded. Also built with gcc on the Bazzite PC (about 40 minutes)
    ([the Log](../LOG.md#log)).
  - **Without the game**, on x86-64 Linux with gcc and clang, these pass their tests: the Win32 layer, the Steam face,
    the online layer, the 32-bit runtime, the recompiler's tests and the D3D9 layer. `make -C linux lp-check` checks
    the program's window, start and sound ([TESTING.md](../TESTING.md#tests-in-the-repository)).
  - **Its settings**: a Settings and switches page of its own, and Adv Display Settings with this edition's rows
    ([INSTALL](INSTALL.md#learn--plays-settings-and-switches)).
  - **Its SSE** on x86-64 is the processor's own (not released), which takes a quarter to a third off its use of the
    processor in a song ([PERFORMANCE](PERFORMANCE.md#learn--plays-route)). An update that changes the runtime's
    headers alone compiles only the files it reaches ([DESIGN](../DESIGN.md#installer-and-build)).
  - **Its own thread** takes about a tenth less since (not released): the recompiler writes other C for it
    ([PERFORMANCE](PERFORMANCE.md#learn--plays-route)). Not measured on arm64, where the recompiler's suites pass.
  - **Its busiest functions** are native, on x86-64 and arm64 (not released): the walks through the scene, four long
    loops, the note detection's spectra, two of the sound engine's effects, and at the start the JSON objects and the
    look-ups in archives ([Learn & Play design](../../windows/DESIGN.md#libraries)). On x86-64 they take 10 points of a
    core off ([PERFORMANCE](PERFORMANCE.md#learn--plays-route)). On arm64 they pass the same tests under qemu-user.
    Nobody has timed them or played with them there.
  - **The engine's drawing** is native too, on x86-64 and arm64 (not released; [Learn & Play
    design](../../windows/DESIGN.md#native-drawing)).
  - **All of it together** takes less than half of 1.24.0's processor time in a song on x86-64, less than the Mac game
    ([PERFORMANCE](PERFORMANCE.md#measured-runs)). arm64 passes the tests under qemu-user; nobody has played or timed it
    there.
- **Both games' memory is on huge pages** where the system has them (not released, [DESIGN](../DESIGN.md#huge-pages)). It
  takes 3 points of a core off the Mac game, for about 100 MB. Not measured on arm64.
- **arm64, Learn & Play**, a beta (new in 1.24.0): the arm64 AppImage (`container-build.sh aarch64`) sets it up, built on
  the player's PC as on x86-64.
  - Tested on a Raspberry Pi 5, with Steam as the snap (its x86-64 client run by FEX), and on an M1 MacBook Air with
    Fedora Asahi Remix.
  - On the Pi 5 (V3D 7.1, Mesa 24.2.8) a song plays at about 19 frames a second at 1920x1080, with the dynamic
    buffers' uploads unsynchronized ([DESIGN.md](../../windows/DESIGN.md#direct3d-9)). The GPU is the limit
    ([step 6](#6-learn--play)). A frame of a song takes its graphics a quarter less time since (not released): the
    game's own texture filtering by default, and no picture loaded or stored that nobody reads
    ([Performance](PERFORMANCE.md#a-raspberry-pi-5)).
  - Owed there: a setup with [the shorter build](../DESIGN.md#installer-and-build) (not released), timed, and a song
    played after it. The Mac game's build on arm64 has the faster translator from the same work, and could take the
    rest: gcc's `-O1` for what takes no time in it, with a list of its own.
- **arm64, the Mac game**, a beta (new in 1.24.0): translated, compiled and linked for arm64 Linux on the x86-64 PC, and
  run there under qemu-user. Its imports are bound as on x86-64, and its 3,487 initializers run, translated
  ([step 1](#1-the-tree-builds-on-linux-and-the-games-initializers-run)).
  - On an M1 MacBook Air with Fedora Asahi Remix it reaches a song's note highway at 60 frames a second. It has been
    played there with the Real Tone Cable, smoothly ([ARM64.md](../ARM64.md#where-the-mac-game-stands)). The lessons'
    videos play there.
  - The arm64 AppImage sets it up, building the program on the PC
    ([step 4](#4-install-and-play-from-a-clean-machine)). That took about 20 minutes on the M1 (33 at one gcc job).
  - Not tried on a Raspberry Pi.
- **iPhone and iPad**: not applicable. The iPhone and iPad app (experimental,
  [ios/README.md](../../../ios/README.md)) builds the Mac and Learn & Play editions' arm64 code. This edition runs
  x86-64 code as it is. Their status: [the Mac's plan](../../mac/PLAN.md#status),
  [Learn & Play's](../../windows/PLAN.md#status).

## Open issues

**Faults and limits**

- **The Steam Deck's PipeWire daemon crashed once** ([the Log](../LOG.md#log), 2026-12-01). Not understood. An earlier
  crash there is fixed: PipeWire's listing crashed when the device watch and the game listed the inputs at once. The
  listings now take turns (2026-11-30).
- **PulseAudio asking in larger pieces.** On a Linux Mint 21.3 PC, in some starts, PulseAudio went on to ask for the
  game's sound in larger pieces to the end of the start: up to 448 to 640 frames at a time (688 at LatencyBuffer 2).
  It was most often after its output had run dry at the main menu or the song list. In the other starts it asked for
  128 frames at a time, or 128 to 256 ([the Log](../LOG.md#log), 2026-12-12).
  - The engine renders when the output asks there (new in 1.23.0), so the output keeps its sound. But it then reads the
    guitar's queue as many times at once.
  - With one extra slot in the queue, in two starts whose output had run dry, the queue trimmed about 12 and 43 times a
    second and ran empty about 9 and 26. In one of them the requests were seen to grow.
  - With a version that kept room for a whole request, it ran empty 5,214 times, and at least 1,800 and 2,600 times,
    in two minutes.
  - Why: its output ran dry at the Wi-Fi card's stalls (below; 35 of 39 dry spells were on their grid). After an
    underrun, PulseAudio raises its output's watermark, by its source, to the end of the start.
  - The fix (new in 1.23.0): the layer keeps the input and hands it to the game a block's worth before each render.
    ALSA and exclusive mode have it too; their card is read on a thread of its own ([DESIGN.md](../DESIGN.md#audio)).
    - Four starts trimmed 1 to 7 times and ran empty 0 to 3 times, at the start or a stall alone. The version before
      ran empty 542 times in a start.
    - Exclusive mode had 16 and 3 trims and 5 and 1 empty reads, where it had had 72 and 269, and 14 and 107.
  - Its cost: what the layer keeps follows PulseAudio's timing. That is about 6 to 7 ms in a start whose output doesn't
    run dry. Once it has, it is 10 to 15 ms (the sound read up to 21 ms old), as PulseAudio's requests then swing by up
    to about 22 ms ([PERFORMANCE.md](PERFORMANCE.md#the-hand-over)). Exclusive mode keeps 4.4 ms.
  - With the Wi-Fi off, five starts with the hand-over had no such dry spell to raise it. Yet three kept 9 to 11 ms from
    their first seconds (the sound read 11.5 to 12.9 ms old), and two kept 5 to 6 (3.4 and 4.4 ms old). The input came
    in lumps. The version before found nothing to read 1,600 times in a start there.
  - The lumps were the desktop's Sound settings window's doing. Its level meter recorded from the cable, so PulseAudio
    ran the cable at 44.1 kHz, resampled for the game. With the window closed the cable ran at 48 kHz. Four starts then
    kept 5.5 to 7.1 ms, the sound read 3.0 to 6.6 ms old. [INSTALL.md](../INSTALL.md#known-issues) says to close it.
  - Listened to there through PulseAudio (three songs, 18 minutes): the tester heard it right, and the delay felt good.
    The log had 3 trims, 2 empty reads and 2 dry spells. The layer kept 6.3 ms. After a dry spell it gave up six
    buffers, and kept 4.5 ms to the end, the sound read 2.7 ms old.
  - Open: whether the hand-over could come down again when the swing stops. It gives up a buffer only after windows of
    2 s with none made up.
  - Not yet tried with an audio interface, or on another PulseAudio desktop.
- **Stalls of about 0.4 s on the Linux Mint PC, from its Wi-Fi card** (found 2026-12-12). In most starts there, once
  or twice, a real-time audio thread of the game, or PulseAudio's own, stopped for 392 to 399 ms: a gap in the sound.
  - The PC is on a cable, with its Wi-Fi card (a Realtek RTL8192CE) on but not connected. NetworkManager has it look
    for networks every two minutes.
  - Its driver powers the card up for each scan, with about 390 ms of busy waiting in the kernel on one CPU. Ubuntu
    22.04's kernel (5.15, voluntary preemption) gives that CPU to no other thread meanwhile.
  - A real-time thread woken on that CPU waits there, as the scheduler moves one off only for another real-time thread.
    Ordinary threads are woken elsewhere.
  - All 21 stalls of 46 starts fall on the scans' 121 s wall-clock grid. With no game running, a sleeping thread on
    each CPU overslept 393 to 399 ms, on the scan's CPU alone, at three scans in a row
    ([PERFORMANCE.md](PERFORMANCE.md#stalls-of-04-to-05-s)).
  - It is not the game's: the desktop's own sound stops too, whenever PulseAudio's thread is the one woken there.
  - With the Wi-Fi off, seven starts had none, where 19 of 46 had had one or two. The sleeping threads had none either.
  - Left: whether the program should say so when it finds an unconnected Wi-Fi card on a kernel without full
    preemption. A troubleshooting line already does ([INSTALL.md](INSTALL.md#troubleshooting)).
- **JACK's input in pieces** (found by reading, not seen). `src/audio_jack.c` never sets
  `rs_audio_input_burst_frames`; PipeWire's backend does. So at a server period above 128 frames the input queue keeps
  no room for a piece of several slots. JACK runs the captures before the render in each callback, so the pieces don't
  swap places with the reads as PipeWire's did at 256 frames. A period above 128 frames has not been run. PipeWire's
  JACK library at 64 or 128 frames is not affected.
- **A changed refresh rate on an X server, while a game runs.** A game takes its screen's new rate at once on Wayland,
  and through Xwayland there (not released). On an X server without a Wayland desktop it doesn't: SDL 3.4.20 is told
  nothing of a change of the rate alone, and goes on giving the old one (seen on Xvfb with `xrandr`; not tried on a real
  Xorg). From 60 to 144 Hz the game is then mostly held at about 60 frames a second by its own wait, as it was on
  Wayland. From 144 to 60 Hz, with Mesa up to 25, one more finished picture waits, and the notes come 17 ms later
  (worked out, not measured). Starting the game again puts it right. A fix would ask the X server for that change itself
  (RandR's `RRCrtcChangeNotify`), or work out the rate from the driver's count of refreshes (`frame_wait.c`,
  `shown_but`).
- **The game's own songs not listed for one player** (issue 18). The songs of the player's DLC were listed, and the
  game's own were not. The machines here list both (the song list against the Mac's, [the Log](../LOG.md#log),
  2026-12-08). The player's answer is still to come.
- **What needs the Metal renderer or macOS.** There is no renderer choice and no COLOR row (the Metal renderer's colour
  choice, whose Vivid is one of HDR's levels here). rearmed-mods' ToneHost, whose helper is a Mac program, doesn't run.
  The render API (`rs_render.h`) is here, on OpenGL ([DESIGN.md](../DESIGN.md#renderer)). Unlike the Metal core's, it
  counts every texture unit. So a hidden texture left bound to a unit the draw's program doesn't sample hides that draw
  too.

- **Learn & Play** (new in 1.24.0):
  - Steam's window comes to the front for each command line the setup hands it, `-silent` or not. Steam's own
    behaviour. The DLC go 20 to a line (not released), so it comes up about 15 times for 220 DLC, not over 300.
    - **Owed on the Mac**: Skip the Rest, and no wait for a closed Steam when a build runs again with the DLC there.
      `gamefiles.DlcFetch` has `skip` for the first. The second is in Linux's `rs_install.fetch_dlc`.
    - **Owed**: a setup with that and an account's own DLC, on a PC, on arm64 (the snap's Steam, and Asahi's in its
      small virtual machine). There Steam is the same program, but it hasn't been seen.
  - `learn-play/game-dir` names the game folder by its whole path. So a copy of the home reads the first home's game
    until that file is changed ([TESTING.md](../TESTING.md#unattended-runs)).

**Not tested or not done yet**

- **The notes against the music, and the wait for the display** (not released): measured in both games
  ([PERFORMANCE.md](PERFORMANCE.md#the-picture-and-the-music)).
  - Left, on a PC: a player's eyes and ears at a real screen and real speakers; NVIDIA's driver, which doesn't say which
    of a window's pictures are on the screen, so its own queue stays there; an AMD card.
  - Left, of the sound: PulseAudio and JACK, where the difference to the Mac game is worked out and was not measured with
    the sound; the guitar's delay in exclusive mode.
- **Learn & Play** (new in 1.24.0): played with ALSA's exclusive mode and a USB interface, and with MangoHud. Not yet
  checked one by one:
  - the three window modes and their Resets;
  - a change of the default output while it plays;
  - calibration with the cable's control;
  - JACK;
  - Texture filtering;
  - the swap on each desktop (X11, Xwayland, KWin, Mutter).
- **arm64**: Learn & Play is a beta (new in 1.24.0) on a Raspberry Pi 5 and an M1 MacBook Air with Fedora Asahi Remix,
  not tried on other arm64 PCs. Steam under muvm on Fedora Asahi Remix is not checked ([step 6](#6-learn--play)). The
  Mac game is a beta there too, set up and run on the M1 alone ([the steps](#arm64-the-steps)).
- **Learn & Play's native D3DX, videos and C runtime on arm64** (new, not released).
  They are on there as on x86-64, and no game has been run with them: a song, a Guitarcade game, a lesson's video and the
  credits. With `LP_NATIVE_CRT=check` the log must say `0 differ`. The order in which threads see each other's memory is
  what an emulator doesn't test.
- **A JACK server of its own** (jackd). PipeWire's JACK library ran the game with sound and inputs. A jackd server has
  not been run, and JACK's latency has not been measured.
- **A cable plugged in and pulled out by hand** while the game runs. On the Linux Mint PC the cable put back never came
  back, through PulseAudio and in exclusive mode. The layer now fixes this (new in 1.23.0):
  - the game's close of an input that has gone is answered as Core Audio does;
  - each input keeps one UID string while it is listed or open;
  - the layer's watch keeps the inputs the game has started running. That covers an input put back before the game
    looked, a capture that could not be started (tried again less and less often), and one that ended on its own;
  - the game is told of each change twice;
  - exclusive mode lets go of a card pulled out;
  - the level the game last set is put back on the cable's control at each start of its capture.

  The layer's test pulls the cable out and puts it back. On the Mint PC the cable came back each time, through
  PulseAudio and in exclusive mode: put back in its port, in another, and at once ([the Log](../LOG.md#log),
  2026-11-29 and 2026-12-12; its level put back was checked by the test alone). Still to try: through PipeWire, and in
  exclusive mode over PipeWire. Left, read in the code and not seen:
  - In exclusive mode, an output card pulled out stops the game's sound, and with the hand-over every input's with it.
    It keeps its card from the desktop's sound server until the game ends. And an interface's input that stops on its
    own while the game's output holds the card leaves the list for the rest of the run.
  - With a JACK server of its own (jackd), the cable read beside JACK leaves the list once the game holds it. The check
    that it is free finds it busy, so the game's scan closes it in the scan that opened it. It is never heard.
  - In exclusive mode over PipeWire, two inputs of one kind on different cards (an interface and a USB headset, or two
    cables, as for two players). The server stops listing a card the game takes, and the layer lists that card's inputs
    after the server's. So the list's order changes while the game's scan opens its inputs one by one, by their place
    in it. One input may then be opened in place of another, and the other not at all for the run. The fix: keep a held
    card's inputs in the place they had (`audio_exclusive.c`, `inputs()`).
  - With ALSA and no sound server (or the settings' ALSA choice), a card that isn't USB is listed with the channels its
    device takes while it is free. Once the game holds it, it is listed with two. So a guitar on such a card with other
    than two channels is silent. The fix: keep the count last read while the device is busy (`audio_alsa.c`).
  - A sound server restarted while the game runs: its sound never comes back. With PulseAudio its inputs are tried on
    the connection that has gone.
  - An input listed that can't be opened holds up the game's own start or stop of another input at each try. That is
    up to 1 s in ALSA and exclusive mode while its card is busy. The tries are 2 s apart at first, then up to 30 s.
  - The layer's test has no card of ALSA's, so exclusive mode's handling of inputs is read in the code alone:
    - a device gone, its reader stopped and the device listed again;
    - a reader shared by the entries of one device, and refused to another input of other channels on that device;
    - no input of a card the game holds sent through the server;
    - the inputs of a held card kept in the list until the server lists other inputs of that card.
- **Exclusive mode and an interface whose inputs the server splits.** The default (UCM) profile of some interfaces
  makes one input of each of the device's channels. Among them are Behringer's UMC202HD, 204HD and 404HD, MOTU's M2 and
  M4, and others in alsa-ucm-conf.
  - Exclusive mode reads the device at the input's channel count. So a mono input hears the device's channels averaged,
    the same on each of them. A guitar in input 2 would be heard 6 dB down, with input 1 mixed in.
  - An input of other channels on that device (the M4's stereo pair) is refused.
  - Through PipeWire or PulseAudio each is right.
  - The fix: PipeWire says which channels of the device each input is (`api.alsa.split.position` and
    `api.alsa.split.hw-position`). The reader would open the device at its own channel count and give each input its
    channels.
  - Read in the code and in alsa-ucm-conf's and WirePlumber's sources. Not seen: there is no such interface here.
  - It is older than the readers per device. Before them, one reader per card did the same.
- **The resolution** (`RS_RESOLUTION`; Learn & Play's in its Rocksmith.ini; not released) is Linux's alone. Open: the
  Mac installer's page could have it too, for Learn & Play with no change to the game's program. The Mac game's needs a
  render scale of its own in full screen, as `shell.c` has here. In the game's own menu, SHARPER UPSCALING is greyed at
  a render scale of 100%, also where a resolution is scaled up.
- **Full resolution's pointer on a real scaled desktop**: checked on a virtual KWin screen only
  ([the Log](../LOG.md#log), 2026-11-29).
- **The game on another screen, on GNOME or another compositor** (new in 1.23.0). rearmed-mods' Start On Secondary
  Monitor, through `rs_window_screen`, was checked in KWin's virtual session with two screens. It was then played on a
  desktop with two real screens ([the Log](../LOG.md#log), 2026-12-10 and 2026-12-11). Not checked on GNOME or another
  compositor, whose Xwayland may not have KWin's coordinates.
- **A throw through the game's code** ([open question 15](#open-questions)).
- **The trims of the guitar input, on a Steam Deck** (new in 1.23.0).
  - Linux's sessions had shown 300 and more trims each, where the Mac's show a few.
  - At a Steam Deck's 256 frames, PipeWire's backend handed each quantum over as two slots back to back, without
    saying so. In two starts of five the queue took them for stale and trimmed 46 and 77 times a minute, with 23 and 55
    empty reads a minute. At 128 frames it did not.
  - PipeWire's backend now says the size of its pieces, as PulseAudio's did, and the queue keeps room for a whole
    piece. With the lean queue it keeps none for PipeWire's pieces of two slots.
  - After that, no start trimmed without Lower guitar latency, at 256 frames with made-up devices on the Bazzite PC
    ([the Log](../LOG.md#log), 2026-12-12).
  - Not yet played on a Steam Deck. Still to do: a session at its default minimum quantum with `RS_AUDIO_LOG=1`, with
    its trims and empty reads read from the log.

## Next work

To do before a release, and after it, with no promise of when:

- **The Mac game's JSON read natively** (not released): members, tunings, song records, lessons' songs, the profile's
  text and the keys ([DESIGN.md](../DESIGN.md#libraries)). Measured on x86-64
  ([PERFORMANCE.md](PERFORMANCE.md#the-menus-pauses)).
  - **On arm64** its functions gave the game's answers in `json_test`, on the translation, under emulation, but for the
    two look-ups by a text, which are newer. Not run in the game there, and not measured.
  - **Owed**: a player's session with `RS_NATIVE_JSON=check`, with Seven-String Guitar on.
  - **The Mac, iPhone and iPad** don't have it ([the Mac's plan](../../mac/details/PLAN.md#next-work)).
- **The Mac game's busiest functions natively** (not released): 112 of them, on x86-64 and arm64
  ([DESIGN.md](../DESIGN.md#libraries)). Each function that is native in Learn & Play and has a counterpart in the Mac
  game is among them, whether it gains time or not: the two games are to be as alike as they can be. They passed their
  tests on x86-64 against the game's own code, and a song played with every switch at `check` had no difference. For
  arm64 they passed them under qemu-user.
  - **Owed on arm64**: the whole translation with all of them, and a song on an arm64 PC with each switch at `check`,
    then at `0` against none for the time a frame, the sound engine and the note detection take.
  - **Not shown**: the order of memory between threads. It was read, and an emulator can't show it.
  - **The Mac, iPhone and iPad** don't have them ([the Mac's plan](../../mac/details/PLAN.md#next-work)).
- **Third-party mods in the installer** (not released): the page is there, as on the Mac
  ([design](../DESIGN.md#installer-and-build)). Both mods' published releases were installed with it on arm64 Ubuntu
  22.04 in a container, with FUSE and without. Still to do: the same on an x86-64 PC, a game run with mods installed
  this way, and one with a mod that is left out as too old.
- **HDR** (not released): `RS_HDR`, off by default ([how it works](../DESIGN.md#hdr)). Made on 2026-12-24 on the Bazzite
  PC, which has no HDR screen, from the window's own values, read back as nits. Since 2026-12-28 it has been seen on the
  Arch desktop: KWin, NVIDIA's driver and an HDR projector, both games' picture with OpenGL and with Vulkan.
  - **Left: to look closer.** What only an HDR screen shows: whether the lift is too much or too little, whether the two
    brightnesses are easy to set, whether a projector's own tone mapping spoils either, and flicker of the lift as lamps
    move.
  - **NVIDIA's driver**: which bits its OpenGL window got wasn't noted. Reports say that it has no Wayland window of 10
    bits, and half floats from version
    610. Before that the window should have 8 bits.
  - **GNOME, Hyprland and sway** weren't run. Each has a stand-in in `linux/test/test_hdr.py`, made from its source.
  - **What the picture was looked at in**: recordings of the OpenGL calls of Learn & Play (menus, songs, the tuner,
    lessons, the Guitarcade, the Tone Designer, two and four players) and of the Mac game (menus, a song), played back
    at each level, and runs of both games into a song. Not in: Session Mode, the Mac game's Guitarcade and Multiplayer,
    and most venues.
  - Vulkan's window would give NVIDIA 10 bits before 610. It would have to be fed from OpenGL. Only if 8 bits look poor.
  - The Mac and Learn & Play on a Mac have none of it. The curves are ready for them in `rsp_hdr.h` ([Mac
    plan](../../mac/details/PLAN.md#next-work)).
- **A third and a fourth player** (new in 1.24.0), a beta, on by default since 2026-12-21.
  [The Mac's plan](../../mac/details/PLAN.md#next-work) says what there is.
  - **All of it is the Mac's**: the code (`tools/ws7/recomp/overrides/mods/players*.c`), the names, the hook points,
    mid points and edits (every jump can be written, `patch-sites.tsv`), and the overlay's pages, sound banks and
    scene, made from the same files of the Mac game.
  - **This edition has** the settings: **Players** and **Highways side by side** in Settings and switches
    (`RS_MODS_PLAYERS`, `RS_MODS_PLAYERS_VIEW`). The AppImage has `bank_players.py`. The setup and a refresh make the
    overlay for the number of players set, and the first start after a change makes it again.
  - **The edit group** `four_players` is the first a built-in fix switches on before the image is there. So it is
    written with the hook points (`rsl_install_edits` in `src/patch.c`). Where an edit of the group can't be written
    here the group is off again. Players 3 and 4 then have no tones, with a line in the log (`players_tones.c`).
  - **Built** on x86-64 Linux on 2026-12-19: `make -C linux all` and `check` pass, `--init-only` with four players
    writes the `four_players` edits and runs every initializer, and the AppImage builds. The Mac's code was read
    against this edition's build on 2026-12-18. Two things that would not have compiled here were put right: the
    numbering of inputs asked the Mac's system in the file this edition compiles, and `players_scene.c` lacked a header
    glibc needs.
  - **Played** on Linux by 2026-12-21, with Real Tone Cables too, with no log kept. What a run has to show is in
    [TESTING.md](../TESTING.md#by-hand-and-with-computer-use).
  - **A microphone** chosen by its name ("Mic: NAME") was run in both games on 2026-12-22 with made-up inputs
    ([TESTING.md](../TESTING.md#by-hand-and-with-computer-use)). No notes have been played to a real one here.
  - **Learn & Play** here has it too (new in 1.24.0), on x86-64 and arm64. Its program is built with the same files
    (`linux/lp/lp.mk`), its page offers both settings, and its start makes the overlay (`rs_lp.py`). Three and four
    highways were seen in a song on x86-64 in a test build (2026-12-21).
  - **On arm64** its program builds, and so does the Mac game's, where the edit group is a switch in the translation
    (`rsl_install_edits` in `src/translated.c`). Neither has a run with three or four players recorded there.
  - **Open**: what three and four highways cost on OpenGL here, a Steam Deck's graphics first. How the sound systems
    give several players' channels, with one interface and with a Real Tone Cable each (an input's name is what this
    edition's audio layer lists). A test input for an unattended run: this edition has neither the Mac's
    (`RS_AUDIO_FAKE_INPUT`) nor its test cables (`RS_AUDIO_FAKE_CABLES`).
- **Play the first release's AppImage.**
  - `tools/release/linux.sh` and the Release workflow's Linux job build the AppImage for a release. `publish.sh`
    uploads it with the installer and checks it by download. `bump.py` marks this plan's and its log's entries as
    released too.
  - `linux.sh` has run on the Bazzite PC with podman. The job has run with Docker on GitHub's runner, on a fork's test
    branch with the signing job off and nothing published (2026-12-10).
  - 1.23.0 is the first release made with them. Its AppImage, downloaded from the release's page, is still to be
    played.
- **A large library ready sooner** (not released). What is done is in
  [PERFORMANCE.md](PERFORMANCE.md#start-up-and-first-play). Owed: a run on an arm64 PC, and the time a frame may take for
  the mounting (16 ms) measured again on a Steam Deck.
- **One case-insensitive file lookup.** The iPhone and iPad app's (`ci_path` in `tools/ws7/recomp/runtime/rc_file.c`,
  on iOS alone) and this edition's (`dw_path` in `linux/darwin/dw_file.c`) do the same job in two ways. Both turn the
  game's spelling of a path into the disk's.
  - The look-up in one folder, with the folder's names kept (`rc_folder.c`, not released), is one source for both games
    here. The iPhone and iPad app and the Mac's Learn & Play (`ci_find` in `win32_kfile.c`) read the folder each time,
    as before. They could take it too. That needs a build and a run on each.
  - The iOS one takes whichever match the folder lists first, and covers the runtime's file calls.
  - This one takes the first in byte order, and covers the Darwin layer's calls too (`mkdir`, `rename`, `unlink`,
    `chdir`).
  - One in the runtime, for both, would keep them alike.
  - Both turn a path before a mod's file provider sees it. The Mac passes the game's spelling, which a mod's provider
    would have to agree with.
- **Rocksmith.ini forced as the Mac's and the iPhone and iPad app's.** `offline_ini` in `install/rs_install.py` writes
  the same keys. But it differs from the Mac launcher's and the iOS app's in three cases
  (`tools/play-native/test_settings.py`, IniForcing, holds those two alike):
  - a repeated `[Net]` gets `AutoLogin=0` in the first alone, and the key dropped from the rest (theirs: in each);
  - `[Net] ` with a trailing space is taken as `[Net]` (theirs: not);
  - blank lines at the end are dropped.

  None leaves `AutoLogin=1` in force. Linux's writer as a third in those tests would say which way all three should
  go.
- **`loop_test.py`'s choice of channels.** A loop channel whose loudest sample is under 400 is not read. The Bazzite
  PC's cable came in at about 240. A channel with the guitar on it by another way, such as an effects unit's output, is
  taken for the game's sound, 3 ms after the pluck. An answer that soon can't be a game's. The level to look for could
  be the channel's own ([the Log](../LOG.md#log), 2026-12-09).
- **JACK's latency**, first through PipeWire's JACK library (`pw-jack`), then a jackd server of its own.
  `latency_test.py` finds the game's stream by the name `rs-rearmed`; the JACK client is `Rocksmith 2014`. With it,
  the JACK backend should tell the trim the size of its input's pieces, as PipeWire's does
  ([Open issues](#open-issues)).
- **JACK's cable read through ALSA, handed over as the output asks.** Where JACK hasn't got the Real Tone Cable, its
  backend reads it through ALSA beside the server, on the cable's own clock and thread. It hands it to the game as it
  comes. The layer's hand-over, which PulseAudio's and ALSA's inputs have (`hand_input`, `linux/darwin/dw_audio.c`), is
  made for such an input. But it applies to a whole backend, not to one input, so JACK's own ports would need to stay
  as they are. To be measured with the cable on a JACK server.
- **Steady latency for USB audio by default** (`RS_AUDIO_USB_STEADY`, off now).
  - Measured with the Blender and the Real Tone Cable on the Bazzite PC and on the Steam Deck. The Blender: 21.1 ms at
    a minimum quantum of 128 and 25.5 at SteamOS's 256, against 23.8 to 26.8 and 34.1 to 38.5 without. The cable: 22.2
    and 24.5, against 27.2 and 32.5.
  - Next: other interfaces, and a played session of songs. The installer's window suggests it while a USB audio device
    is plugged in.
  - Lower PipeWire's minimum buffer while playing (`RS_AUDIO_MIN_QUANTUM`) is a switch for SteamOS's 256. A
    session of songs has played well at 128 on the Deck, so it is on by default there (not released), and off
    elsewhere. Still to see: more sessions, and other Decks.
  - Wi-Fi power saving off while playing (`RS_WIFI_POWER_SAVE_OFF`) is on by default on a Deck too (not released).
    Tried with one Deck's Wi-Fi so far, the LCD model's.
  - With the cable, in the output's callback, the lean queue keeps a second slot of the cable's sound, as the cable is
    a clock of its own. To find out: whether it can be taken off without empty reads.
- **The settings page's layout on the Mac** (the maintainer's to say). This page shows the switches tried for less
  delay or a lighter picture in their groups, and a long description behind an information button. The Mac's sheet,
  and Learn & Play's, keep them under Advanced, with their own short lines. Moving them there is a change to
  `optionSpecs`, and this page's `LINUX_NOT_ADVANCED` would follow it.
- **32 frames**, the launcher's least (18.0 ms on the Arch desktop in exclusive mode).
  - The game still takes the guitar in slots of 128 frames. The lean queue waits for a late slot three tenths of the
    output's buffer: 0.2 ms at 32, where a slot comes every 2.7 ms.
  - A played session there missed eight times early on, and kept the spare from then (`audio_in.c`, `wait_for_slot`).
    Below a slot's size, the wait, or the lean queue itself, wants another rule, within what the output's callback can
    spend waiting.
  - The card's input has room for eight periods, 5.3 ms at 32. That session, with `RS_AUDIO_LOG` (whose writes are on
    the audio threads), ran over twice. One without it did not.
  - To do: more room at small periods, measured for the delay it may add where the input follows the output's buffer
    (implicit feedback).
  - Until then, the advice at 32 is Lower guitar latency off.
- **Graphics card** (`RS_GRAPHICS_CARD`, not released; [how it works](../DESIGN.md#the-graphics-card)). The Arch desktop
  has two, and draws on its NVIDIA card by this choice, with OpenGL and with Vulkan. Still to try there: its AMD card,
  and the window on a screen of the other card. The Mac and Learn & Play editions don't need it: an Apple Silicon Mac
  has one.
- **The Vulkan renderer** (a trial, not released; [how it works](../DESIGN.md#the-vulkan-renderer)). Both games have
  been played on it, a song from its start to its end ([figures](PERFORMANCE.md#the-vulkan-renderer)). HDR is in it, and
  has been seen on an HDR projector with NVIDIA's own driver. Not yet: Steam's overlay, anti-aliasing of Learn & Play's
  menus and texts in a frame that draws no 3D stage, and menus as fast as OpenGL's on an M1 with Asahi.
  - A present that holds the game, on Wayland without `wp_fifo_v1`. Behind a window no one sees, the game stands still
    until the window is seen again, and reads none of its events. It takes `SDL_VIDEODRIVER=wayland`, as SDL goes
    through Xwayland there by itself. And one of these: a driver that doesn't tell when a frame is on the screen, a
    window covered within the first 30 presents, or frames slower than the screen. In a headless compositor without that
    protocol one present on AMD's driver took 4.7 s, as long as the window was covered.
  - To do for that: look for `wp_fifo_manager_v1` in SDL's `wl_display` (`hdr_window.c` has the calls), and tell the
    renderer of a desktop without it, by a new field at the end of `rs_gfx_window`. Each frame then waits for the last
    from the start. Where the driver doesn't tell, the swapchain is `MAILBOX`, and `rsl_vk_wait` keeps the rate. Both
    held in that compositor. The look itself isn't written.
- **Song Stems on Linux** ([Decisions](#decisions)). Its helper and the GPU routes are on
  rearmed-mods' fork (`port/linux-stems`, `port/linux-stems-vulkan`). What was left on them is in
  [the Log](../LOG.md#log) (2026-12-10).
- **Steam as a Flatpak, and Debian's own package** (`steam-installer`).
  - Ubuntu's own (`steam`, on Ubuntu 22.04's base) set the game up on the Linux Mint 21.3 PC. It was found running and
    started by `/usr/games/steam` (2026-12-12).
  - The setup finds the Flatpak and Debian's package (`steam_choice`, [DESIGN.md](../DESIGN.md#installer-and-build))
    and starts each by its own program (new in 1.23.0). Neither has been tried.
  - The plan: run the setup with each on a fresh Ubuntu 26.04.1 desktop. The Flatpak alone, opened before Steam has
    ever run, and again signed in. The package for another user. Then both for one user, with the package's Steam left
    signed out, and then used once.
  - What to read there: whether a write into the Flatpak's pipe from outside its sandbox reaches its Steam; where its
    `download_depot` puts the depot; and whether its Steam signs the other one out.
- **One PipeWire loop for the inputs.** The game's ten inputs are ten PipeWire loops, each with a real-time thread of
  its own, of the 25 RTKit gives a user ([the Log](../LOG.md#log), 2026-11-29). On the Bazzite PC at 64 frames
  (2026-12-09), each of the ten (the mixer's twelve channels apiece) took 34 to 55 µs of a 1.3 ms cycle, and started 47
  to 101 µs into it. Whether they have a part in the pops heard at 64 is not known.
- **Left from the review of the pull request** (2026-12-13):
  - The guard's check of a command that opens a web page (`opens_url`, `netguard_rules.h`) misses `kde-open5`,
    `sensible-browser`, `x-www-browser`, `gio launch` and the like. On Linux, with `-` among the characters a word may
    follow, it also refuses a harmless command with an `--open ` or `-open ` option. A list of the openers by name
    would fix both. The filter is not touched by it: what such a command reaches is a browser already running.
  - The program's own check of the image. The installer refuses a game program of another build by its SHA-256
    (`gamefiles.py`). But `rs-rearmed --image` checks the size alone, and only the edits check the bytes they replace.
    The overrides, hook points and mid points are written at the pinned addresses. A hash of the image at the start,
    or each site's bytes checked as an edit's are, would refuse another build there too.
  - Exclusive mode: the output's fallback to PulseAudio doesn't say it renders when asked. `play()` ends for good when
    its card fails.
  - Smaller points in the sound:
    - The run-time limit of 200 ms (`RLIMIT_RTTIME`, `audio_common.c`) is set for the whole process, and kept where
      RTKit refuses, when no thread is real-time.
    - `pthread_attr_setschedparam` is glibc's, which answers the Mac's priorities with `EINVAL`. The thread starts with
      its default.
    - The input entries are never used again: 32 devices listed in a run, no more.
    - `input_captured` reads the channel count while a refresh rewrites it.
  - The AppImage runtime has libfuse (LGPL-2.1) in it, linked statically
    ([THIRD_PARTY_NOTICES.md](../../../THIRD_PARTY_NOTICES.md)). The runtime's release tag has its source and build. A
    release could carry libfuse 3.15.0's source and the runtime's patch to it beside the AppImage, as it once did
    FFmpeg's.
- **Left from X1**: the test programs built as x86-64 Mach-O, and `shims/libstdcxx`'s ABI test against the system's
  library ([X1](../LOG.md#x1-the-games-initializers-run)).
- **Learn & Play on x86-64 Linux**, still to do (on arm64: [step 6](#6-learn--play)):
  - **`learn-play/game-dir`** relative to the home.
  - **The sysroot's notices**, if a release ever sets `LP_SYSROOT=1`. It doesn't, so a PC with no compiler is told to
    install clang or gcc. `THIRD_PARTY_NOTICES.md` would name Ubuntu 22.04's glibc, gcc 12's runtime and libstdc++, and
    alsa-lib, with their licences (LGPL-2.1, GPL-3.0 with the runtime exception) and where their source is.
  - **rearmed-mods**: its changes for Learn & Play on Linux are its own release's.
- **The Mac game's own walk through its scene** waits for memory as Learn & Play's did. One function, which goes over an
  object's properties and what animates them (`0x100e3b5e0`), takes 6% of its thread in a song on x86-64, nearly all of
  it at two loads.
  - A trial put it in C and fetched ahead as Learn & Play's walk does (`win-x86/shims/win32_trail.h`). In one run on an
    Intel Core i7-4790S that took 1.2 to 1.7 points of a core off, of 48. It isn't in.
  - On arm64, where that code is translated, nothing has been timed. There the 64-bit translator would first have to
    keep the original beside a native function, for the switch and the comparison.
- **arm64**: [the steps](#arm64-the-steps).
  - Step 0 needs a Mac.
  - Step 1 is done, under emulation and on the Asahi machine.
  - Step 2 has a song's note highway on the machine's GPU, and the game in a window.
  - Step 3 has the tuner and calibration hearing a made-up cable, and the Real Tone Cable working.
  - Step 4 has the setup building the program on the PC, run on the M1.
  - Step 6 is Learn & Play. Both games are a beta in the arm64 AppImage (new in 1.24.0).

## Risks

1. **The OpenGL driver** on arm64 (question 1). Answered for the Apple GPU: Mesa there has the compatibility profile
   and the ARB programs. What is left is the run itself: a tile-based GPU, and Mesa's GLSL compiler
   ([the renderer](../ARM64.md#renderer)).
2. **Audio latency**: a desktop sound server, where the Mac app talks to the device. Measured in step 3. ALSA is the
   way out.
3. **A stub that is reached** through a pointer the call graph did not show. It names itself in the log and stops, so
   it costs a run, not a search. Step 0 is there to find these on the Mac first.
4. **Differences no prototype shows**: glibc's locale, `printf` and `strtod` corners, another `rand` sequence, the
   order `qsort` leaves equal items in. The check is the same session on the Mac app and the Linux one.
5. **Tile-based GPU and draws that sample their own target** (the tuner's glow), undefined in OpenGL. The Metal core
   needed a copy for it. Met on the M1 (Mesa's asahi driver): on OpenGL a texture barrier goes before such a draw
   (new in 1.24.0, `linux/gl/picture_gl.c`).
6. **An external display on a MacBook Air** needs DisplayPort over USB-C, which Asahi lists as in progress.
7. **Memory**: the build and the game on an 8 GB machine. The game takes about 1.2 GB on the Mac. ThinLTO's link is
   the peak of the build.
8. **A third host to keep in step.** Every change to shared code has Linux to consider beside the two other editions.
   The port's answer is a small footprint: the Darwin layer and the shell in their own folder.
9. **Steam updating the Mac build**: as for the Mac edition. `import_census.py --check` says at once when the imports
   changed.
10. **x86-64: moved instructions.** A patch over a short instruction takes its neighbours along. One that is a branch
    target, or one that misplaces a `rip`-relative operand, is a silent fault. The plan is made and checked at build
    time from the translator's own knowledge of each function. A site that can't take a jump gets a breakpoint.
    Translating on x86-64 would avoid the question.
11. **x86-64: a second mechanism.** Running the original code is not how the other hosts work. So a change to hooks,
    mid points or edits has two forms to keep alike. The `rc_*` interface is the line between them.

## Decisions

These were proposed at the start, and none is final before the step that tests it. The x86-64 steps
([X0](../LOG.md#x0-the-first-run-with-nothing-built) to [X5](../LOG.md#x5-fixes-and-mods)) have tested those they
reach.

- **The Mac game first.**
  - The tables, hook points and fixes are this image's. Its code is 64-bit and runs on an x86-64 Linux as it is. What it
    asks of the system is mostly the C library. The Windows games are 32-bit programs that ask for Windows. That is
    Wine's work, and Proton does it today.
  - Learn & Play is the smaller port, and the iPhone and iPad app (`ios/`) began with it for that reason. This one
    begins with the game it can run. The shell, the renderer's window, the audio layer and the install are written for
    both.
  - Learn & Play follows on x86-64 (new in 1.24.0). It is translated as on the Mac, so that it has the same built-in
    fixes, switches and folders. It is built on the player's PC, as what it makes holds the game's code.
- **A Darwin layer of our own**: a table made from `darwin-imports.tsv`, not an existing macOS layer for Linux. The
  game needs a few hundred functions, most of them libc's, linked into an ELF program.
- **GNU libstdc++ from the system**, as the Mac app takes Apple's copy of it.
- **No Objective-C runtime**: the engine's four functions become native.
- **OpenGL on Mesa, on both CPUs.** Mesa's OpenGL is not going away as Apple's is. A Vulkan renderer is the Metal core
  written again. Both games can be tried on it ([how it
  works](../DESIGN.md#the-vulkan-renderer), not released). Zink is the way out where a driver lacks the compatibility
  profile.
- **CoreAudio's device model as the audio seam**, as the iPhone and iPad app has it (`ios/compat`). So the audio policy
  stays one source for every host.
- **The game's own contracts stay the Mac's**: macOS key codes at the input sink, Darwin's layouts at the imports, the
  Mac target's names and tables, the folder layout and the process name. A Linux build of the Mac game is the Mac
  target on another host.
- **Offline by construction**: the game's network imports refuse. The guard is for mods.
- **On arm64, built on the player's machine from their own copy**, with Fedora's clang, lld and Python. Nothing of the
  game is shipped, and nothing of Apple's headers is copied.
- **The Mac edition unchanged**: what Linux needs in shared code is compiled out on the Mac. What of the Linux
  edition's changes does reach the Mac is under [For the maintainer](#for-the-maintainer).
- **On x86-64 the game's code runs as it is**, behind the same `rc_*` interface, so overrides, fixes and mods stay one
  source. Translation there stays possible, and is checked to compile.
- **x86-64 before arm64**, as the proving ground for what both share.
- **x86-64 ships as an AppImage**, made from a folder that runs anywhere, with none of the game in it.
- **The x86-64 build is a `Makefile`** (`linux/Makefile`), not part of the Mac's CMake project. Bazzite has `make` and
  `gcc` on the host and no CMake, and the loader and the layer need the C library's headers alone. What needs more
  (EGL, SDL, PipeWire) builds in a distrobox.
- **An import with no answer is an address with no access**, not a function that logs. A read of an object is caught
  as a call is, and nothing is generated per import.
- **No filter, no mods** (2026-12-10). Mods load only once the network guard's system-call filter is in force. Where it
  can't be set, no mod is loaded, as Learn & Play loads mods only with its guard in the process. A mod is native code.
  The guard's forms of the C library's calls don't hold for a raw system call or a program the mod starts.
- **Song Stems is the Mac's for now** (2026-12-10). The Mac's Neural Engine separates a song as it plays, and the Mac
  edition keeps something of its own for a while. rearmed-mods' Linux build has every mod but ToneHost and Song Stems.
  The Linux helper separates on the CPU, on an NVIDIA GPU through CUDA, or on an AMD or Intel one through Vulkan. It
  stays on the fork's `port/linux-stems` and `port/linux-stems-vulkan` for later ([the Log](../LOG.md#log),
  2026-12-09 and 2026-12-10).
- **One release for every edition.** Each release needs a working Linux build beside the installer: `publish.sh`
  refuses one without the Linux files. The first was 1.23.0.

## For the maintainer

- **Mods, and what differs on Linux.** A Linux build loads mods as `.so` files. rearmed-mods has a Linux build from
  its 0.22.0: its sources as they are, a compat folder, and the settings app in GTK, with every mod but ToneHost and
  Song Stems. RS Companion has none. The headers, the names and the `rc_ctx` layout are the same as the Mac's. What a
  mod finds is not all the same ([mods](../DESIGN.md#built-in-fixes-and-mods)):
  - The home is `~/.local/share/rs-rearmed` (`$XDG_DATA_HOME/rs-rearmed`; `RS_NATIVE_HOME` wins), not
    `~/Library/Application Support/RS Re-ARMed`. Mods are in its `mods/` (`RS_MODS_PATH` and `RS_LOAD_MODS` as on the
    Mac), and the game's files in `game/`.
  - The process is `rs-rearmed`, not `Rocksmith2014`.
  - The game's image is at its own addresses, so `rc_slide` is 0 for the whole run (`src/direct.c`).
  - The game's code is read and run only once the mods have loaded, as the Mac's is. A mod may write the constants
    among it as the game runs (`__TEXT`'s `__const`, writable and not run here), not its instructions. It switches its
    edit groups on and adds its mid points' hooks in its constructor.
  - There is no `game-dir` file and no `libnetguard.dylib`: the network guard is linked into the program.
  - `rs_picture_grade` and `rs_window_screen` are exports of the Linux program's alone (`src/rsl.h`). rearmed-mods'
    Sunlight and Start On Secondary Monitor use them.

  A mod that looks for the Mac's folders, the Mac's process name or the guard's library has to know Linux's. A change
  to any of these is a change to what rearmed-mods' Linux build rests on.
- **The network guard.** Mods load only behind it, as Learn & Play's rule has it, and only once its system-call filter
  (below) is in force. Where the filter can't be set, no mod is loaded.
  - The guard is the Mac's rules (`tools/ws8/netguard/netguard_rules.h`, shared with the Mac's `netguard.c`) in the
    program (`netguard_linux.c`). Its `connect`, `sendto`, `sendmsg`, `sendmmsg`, name lookups, `system` and `popen`
    take the place of the C library's, for every library loaded after it.
  - A send to `AF_UNSPEC` is judged as the kernel reads it: IPv4, and IPv6 from 24 bytes. Only `connect`'s
    `AF_UNSPEC`, a disconnect, passes.
  - Refusals go to `logs/netguard.log`.
  - Beyond the Mac's: a seccomp filter (`rs_netguard_filter`), set before any mod loads. It lets the game's process and
    every program it starts make no socket but a unix or netlink one, and no io_uring. So a mod's raw system call, and
    its `curl` or helper, are kept off the network too. Loopback IP is refused with the rest.
  - It sets `no_new_privs`: a setuid program started from the game runs without its privileges.
  - A mod that needs a local server has a unix socket.
- **Shared code** (new in 1.23.0): what the Linux edition changed outside `linux/` and `docs/linux`.
  - What reaches the Mac and Learn & Play came in commits of its own, before the edition's. Each says in its message
    what was checked on the Mac. Among them:
    - the guitar input queue's crossfade, Lower guitar latency and the hand-over's two values (`audio_in.c`);
    - the game-file copy's account;
    - the Steam layer's rule for a non-Steam shortcut;
    - Seven-String's WC1b;
    - the renderer's one hash;
    - the network guard's rules in one header;
    - the mid point rule (`rc_mids_fix`);
    - the `#ifdef __linux__` branches of the runtime, the built-in fixes, the Steam layer and the game's AES.
  - What is Linux's alone, or names its pages, came with the edition's own commit:
    - the release tools' Linux part and the Release workflow's Linux job;
    - CMake's `linux.*` tests;
    - the latency tool (`tools/latency`) and the title logo's (`tools/loadscreen`);
    - `rs_render.h`'s and `docs/mac/METAL.md`'s word on its OpenGL renderer;
    - the texts that name the edition: README.md, AGENTS.md, CONTRIBUTING.md, `docs/EDITIONS.md`, the issue template,
      `docs/release`, the `/release` skill, THIRD_PARTY_NOTICES.md, and the Mac's and Windows' pages where they link
      Linux's.
  - A change to any of it reaches Linux too. `tools/release/scope.py` says which suites.
  - What of the input queue was played on the Mac, and what was not reached there, is in
    [its plan](../../mac/PLAN.md#open-issues).
- **Learn & Play on Linux** (new in 1.24.0). Its changes outside `linux/` and `docs/` are compiled out on the Mac, or
  leave the Mac's objects as they were (compared byte for byte for stage 1), but for two that are meant:
  - `LP_THREAD_CPU`'s reading of the threads (`win-x86/shims/win32_frame.c`), whose line reads the same on the Mac;
  - the 32-bit differential test's runner, which sets each case's rounding and flushing on the Mac too.

  The audio layer's Core Audio units moved, as they were, into `wa_coreaudio.c`. A mod for it on Linux is a `.so` file
  with `rc_mod_abi` (`runtime/rc_mods.c`). What it finds: [DESIGN.md](../DESIGN.md#built-in-fixes-and-mods).
- **JACK, to check**: its input in pieces ([Open issues](#open-issues)), and its latency, never measured
  ([Next work](#next-work)).

## arm64: the steps

Each step ends in something that runs, so a wrong turn shows early. Sizes are of new or changed code, estimated from
the Mac's counterparts. x86-64 went first, so the Darwin layer, the shell, the OpenGL path, the audio layer and the
install arrive from it. Steps 1 to 4 here are what is left of each.

### 0. Count what a session reaches (on the Mac)

The table's classes come from reading. A run settles them.

- A switch in the thunk generator (`thunks/gen_thunks.py`) that counts the calls of each import. It notes the
  arguments that decide a stand-in: each `sysctl` name, each audio property selector by kind of device, each
  CoreFoundation and IOKit key. It writes to a file in `logs/` when the game quits. Off, the thunks are as they are.
- A build of the Mac app with it, and one session through what the game has: the title, a profile, a song with a
  guitar, Score Attack, a Guitarcade game, Session Mode, a lesson with its video, the tone designer, Multiplayer's
  screens, ENUMERATE, a paste into the song search, EXIT GAME.
- The result goes into `darwin-imports.tsv`. Every `stub` is confirmed or moved, and the rows a session reaches are
  marked. So step 1 starts with what the game needs first.

Needs: the Mac, the game, a guitar, one build. No Linux.

### 1. The tree builds on Linux, and the game's initializers run

No window and no sound: any arm64 Linux does, a virtual machine on the Mac included.

- **A build for Linux**: a driver under `linux/` that runs the same generators with Linux's tools
  ([the table](../ARM64.md#installer-and-build)). Everything of ours is to be compiled with `-fsigned-char` and
  frame pointers. The shared sources have no platform conditional today. The port adds them in as few files as it can.
- **The runtime**: its dozen Darwin calls, the two assembly files, the `va_list`, the `jmp_buf` size, the main thread's
  stack, and `.so` mods ([the table](../ARM64.md#runtime)). About 150 lines in 10 files.
- **Thunks without the macOS SDK**: the Darwin layer's own code as `sigs.py`'s source of prototypes. The recompiler's
  own reader of the Mach-O (`macho.py`, new in 1.24.0) takes the place of `xcrun objdump` and `nm`.
- **The Darwin layer, first cut**: the table from `darwin-imports.tsv`; the `same` rows; and the `adapt` and `emulate`
  rows the initializers and the boot reach (memory, threads and their static initializers, `errno`, the rune table,
  files, time). Every other row is a function that logs its name and stops. About 1,500 lines with its tests.
- **The three native overrides** in the place of the engine's Objective-C: the clipboard, the alert, the folder
  listing. They go in a list of their own, so that the Mac build is as it was.
- **Tests on Linux**: `shims/libstdcxx`'s ABI test and its 93 names against the system's library, the first thing to
  run; `recomp.hooks` in both runtimes; and a test of each adapter against Darwin's layout and numbers.
- **From Learn & Play's arm64 build** (step 6):
  - The Makefile's architecture switch, `-fsigned-char` and the cross build carry over (clang
    `--target=aarch64-linux-gnu` with an Ubuntu 22.04 arm64 sysroot, run under qemu-user).
  - The Darwin layer builds for arm64, `dw_simd.c` and `dw_accelerate.c` too (new in 1.24.0). It has PFFFT's NEON form,
    and `vcosf` and `vpowf` are four calls of `cosf` and `powf`. `linux/test/vector_test.c` holds both architectures to
    the same references.
  - A new thread inherits its maker's FPCR on Linux. So the 64-bit runtime's threads (`rc_thread.c`) need the default
    set, as `rc32_teb.c` now does.

Done when: `--bind-only` binds all 681 imports with none unresolved, and `--init-only` runs the game's 3,487
initializers.

**Where it stands** (new in 1.24.0; 2026-12-19): done, under emulation and on the Asahi machine.

- **What was built**: on the x86-64 PC, with clang 23 for arm64 Linux and an Ubuntu 22.04 arm64 sysroot. The program
  is the x86-64 edition's, with the translation in its loader's place (`src/translated.c`).
  - `make -C linux mac` builds all but the game (`mac-game/mac-host.o`). `install/mac_build_linux.py` translates the
    image, compiles it, makes the thunks and links `rs-rearmed`.
  - Off the Mac the image's tables are read in Python (`macho.py`). The thunks' prototypes come from the Darwin layer's
    code (`gen_thunks.py --host linux`).
- **Measured** (12 cores, `-j8`): 636 s in all. Translation 142 s, compile 491 s (249 objects), thunks 2.5 s, link
  0.2 s. `libgame_rc.a` is 138 MB, the program 108 MB.
- **Run under qemu-user**: `--bind-only` gives the x86-64 program's report on the same image, `imports: 681 (597
  called)`, with 98 stubs and none unresolved. `--init-only` runs 3,487 of 3,487 initializers in 2.2 s. `make -C linux
  check` on arm64 holds both to that ([TESTING.md](../TESTING.md#the-recompiler)).
- **Run on the Asahi machine** (an Apple M1 with Fedora Asahi Remix: 16 KB pages, glibc 2.44), the program and its
  libraries copied there with the image:
  - the same report, with the code read only in 1,272 pages of 16 KB;
  - the 3,487 initializers in 2-5 ms;
  - the system-call filter set, so a test mod loads with its hook points;
  - arm64's `make check` tests and `check-gl`'s pass.

  Nothing had to change for the pages or the C library. `layer_test`, which held the Darwin layer to x86-64's sysctl
  answers, is now arm64's too ([ARM64.md](../ARM64.md#where-the-mac-game-stands)).
- **Not done of the list above**: the three native overrides for the engine's Objective-C (no build has them; x86-64
  stubs those imports too), and `shims/libstdcxx`'s ABI test on Linux.
- **Left**: the initializers' results held to x86-64's, not only run; and one skip-list fixpoint for this driver and
  the Mac's `build-m4.sh`. (The setup runs the build now, with no `nm` and no clang needed for the thunks:
  [step 4](#4-install-and-play-from-a-clean-machine).)

### 2. A picture

Needs a GPU with an OpenGL compatibility context: the Asahi machine. Mesa's software renderer in a virtual machine
would do for correctness.

- **First, an hour on the machine**: what Mesa offers there: a compatibility profile, the ARB programs, S3TC. Done
  (2026-12-19): Mesa 26.3.2 on an Apple M1 has all three ([question 1](#open-questions)). So the renderer's route is
  the OpenGL path x86-64 has.
- **libRSOpenGL's OpenGL path on EGL**: the context (a window's and a surfaceless one), the loader, the CGL names,
  Apple's legacy identity reported, and OpenGL as the default ([Renderer](../ARM64.md#renderer)). 500-800 lines. Its
  offscreen test and the 44 GL sequences then run on Mesa.
- **The shims built for Linux**: Cg (in its `glsl` mode), Bink (FFmpeg for Linux), Steam (its folders), and the game's
  libraries.
- **The shell**: a window, the frame clock, input in the game's terms, and the display's modes
  ([Platform](../ARM64.md#platform)). About 1,500 lines.
- **A silent audio layer**: CoreAudio's device model with one output and no input, its callback on a timer, so that
  Wwise runs.

Done when: the title screen, the menus by keyboard and mouse, and a song's note highway work, without sound.

**Where it stands** (new in 1.24.0; 2026-12-20): done but for the menus by mouse. The pieces above are x86-64's, in the
program step 1 builds.

- **Under qemu-user on the x86-64 PC** (offscreen, no sound, Mesa's llvmpipe, at 1280x720), that program runs with
  nothing added for the picture. The title screen is there by frame 100, about 3 minutes in. With Enter at frames 200
  and 400, the profiles and the main menu follow by frame 500. The 600 frames end cleanly.
- **On the Asahi machine** (2026-12-20), offscreen on the M1's GPU (Mesa's asahi driver): the title, the profiles, the
  main menu, the song list, a song's page and the tuner, as on x86-64 with the same keys. The frames are 1280x720 at 60
  a second, with 653 MB resident.
- **Then a song's note highway** (2026-12-20): Walk This Way's notes scrolling at 60 frames a second, by the keys and
  the made-up cable of [TESTING.md](../TESTING.md#into-a-song-on-the-m1). The game has since run in a window on the
  machine's desktop.

Five fixes got it there ([ARM64.md](../ARM64.md#where-the-mac-game-stands)):

1. The game joins and detaches its threads again after joining them. The Darwin layer now answers that as macOS does.
2. A scripted run's window asked for below 800x600 is now made that size.
3. The game copies a path over itself with `strncpy`, which glibc's arm64 one cut short. Until the layer answered it,
   the game's boot never finished: a dark room, 33 frames a second, no tuner.
4. The tuner's target string is drawn red on the M1's GPU, as llvmpipe and x86-64 draw it. The game blurs its glow with
   draws that sample the texture they draw into. The asahi driver gave them the texture as the pass before left it.
   Linux's OpenGL library now puts a texture barrier before such a draw.
5. The game can take the Real Tone Cable as its input. glibc's arm64 refused the 64 KB stack it asks for a thread there,
   and the game crashed.

### 3. Sound and the guitar

Needs the machine, and an interface or the cable.

- **The audio layer on PipeWire**: the device list with each channel, the output graph and its mixer, the input
  callbacks at 128 frames, a real-time thread, and the default output followed ([Audio](../ARM64.md#audio)). About
  1,500 lines.
- **The FFT** behind the note detection and the tuner (`vDSP_fft_zop`), if step 1 has not needed it yet. The x86-64
  build's is PFFFT, which has a NEON form for arm64 (not built there yet).
- **Latency measured**, against the Mac app's figures on the same hardware
  ([Mac install](../../mac/details/INSTALL.md#audio-latency)).

Done when: the tuner hears a string, calibration finishes, and a song is played with a guitar.

**Where it stands** (new in 1.24.0; 2026-12-20): the layer is x86-64's.

- **On the Asahi machine, offscreen** with a private PipeWire and the made-up cable, tones played into it. The cable
  was found (128 frames, 2.7 ms, each way), and calibration finished. The tuner read the script's tones (swept a few
  cents around each string) and took all six, and the song started.
- **The sound engine's renders kept up**: 0.15 ms each on average, 10 in 210 s over half the 2.7 ms period, with no
  empty read of the input. On x86-64: 0.09 ms, and 1. Started over SSH, the run was refused a real-time thread by
  RTKit. x86-64's, started on the desktop, had one ([TESTING.md](../TESTING.md#unattended-runs)).
- **Pitch detection**: with the same samples at the cable's input, the game reads the same on the M1 as on x86-64, bit
  for bit. Its slower tuning there was the test's tone feed.
- **In a window on the machine's desktop** (2026-12-20), with the Real Tone Cable plugged in, the cable is found and
  works, by the player who ran it.
- **Not done, or not written up**: a song played with a guitar and its notes matched, sound heard, latency
  ([ARM64.md](../ARM64.md#where-the-mac-game-stands)).

### 4. Install and play, from a clean machine

- **The game's files** with `gamefiles.py`: Steam's Linux folders, a reflink copy, and the route for the Mac depot
  that works on Asahi ([the routes](../ARM64.md#installer-and-build)).
- **Install and start**: the program and its libraries under `~/.local/share/rs-rearmed`, a launcher script with the
  launch rules of `launch.sh`, a `.desktop` file, the logs, and the settings files written by a command.
- **Offline**: the guard's Linux form for a process with mods. On x86-64 it is `tools/ws8/netguard/netguard_linux.c`,
  linked into the program.
- **Mods**: the `.so` loader. The mods players have need Linux builds from their own projects
  ([for the maintainer](#for-the-maintainer)).
- **The player's pages** ([README.md](../README.md), [INSTALL.md](../INSTALL.md)) take in arm64: requirements, build,
  where things are, playing. They have it for both games ([arm64 (beta)](../INSTALL.md#arm64-beta)).

Done when: the documented commands take a fresh Fedora Asahi Remix from a clone to a song.

**The videos**: native, as on x86-64 (not released; [Video](../ARM64.md#video-bink)). In 1.24.0 the game's own Bink
library is translated with the game and plays them: on the M1, 34 of 34 were the same as x86-64's (2026-12-22). Left:
the native ones on a real arm64 PC, with their sound, and their frame rate on a Raspberry Pi 5.

**Where it stands** (a beta, new in 1.24.0; 2026-12-22): the arm64 AppImage sets the Mac game up. It gets the game's
files as on x86-64, builds the program there with the PC's clang or gcc, and installs it beside the image. At a start
after an update it links it again ([the setup](../ARM64.md#the-setup-on-arm64)).

- **Run on the M1** under Fedora Asahi Remix, from a copy of the game's folder: 33 minutes at one gcc job, 0.7 GB at
  its peak. At the two jobs an 8 GB PC gets now: 19 and a half minutes, 1.2 GB at its peak.
- **On the x86-64 PC**: the installer's tests, the AppImage's build and checks under emulation, and a player's build
  from its AppDir with a cross clang (633 s).
- **Left**: a Raspberry Pi 5; the route from Steam's download on arm64; and a song from a home the setup made.
- **Left too**: a run on an arm64 PC of the build [without its old online code and Crypto++](../ARM64.md#translation) (not
  released). It has run under emulation alone, and with traps in place of that code on x86-64. Learn & Play's, without
  [its own](../../windows/DESIGN.md#what-the-build-leaves-out), has been played on x86-64 and not on arm64.

### 5. Parity and performance

Each on its own, as wanted:

- the picture's extras on OpenGL: render scale, MSAA, anisotropic filtering, the overlay through MangoHud (done on
  x86-64);
- measured runs (`tools/perf` reads macOS's process tables today);
- the optimised build (ThinLTO and PGO with lld);
- the tests' rules in `tools/release/scope.py` and both `TESTING.md` pages;
- the editions' comparison table;
- **Asahi's per-process hardware memory order**, an idea. Apple silicon can run in x86's memory order, and Asahi's
  kernel offers it to a process (`PR_SET_MEM_MODEL`, which FEX uses; to check). Step 1's build fences the whole image,
  as the Mac's must. A probe for that mode at the start, and a build of the game without the fences where it is on,
  would drop them ([ARM64.md](../ARM64.md#translation)).

### 6. Learn & Play

Its window on the shell, its audio engine on the audio layer, Direct3D 9 with a window on the OpenGL path, and about
50 lines of small replacements ([Learn & Play](../ARM64.md#learn--play)). These came with Learn & Play on x86-64 Linux,
and its program builds for arm64.

- **Under qemu-user** (2026-12-19): cross-built, translated and linked, its checks run and the game started to its title
  screen. `container-build.sh aarch64` makes an arm64 AppImage, which a release builds as a beta (new in 1.24.0).
- **On a Raspberry Pi 5** (64-bit Raspberry Pi OS, V3D 7.1, Mesa 24.2.8): that AppImage set the game up with the Steam
  snap, run by FEX. A song plays at about 19 frames a second at 1920x1080, the menus at about 31. The GPU is the limit.
  What is lighter there since (not released), and what is left to win:
  [Performance](PERFORMANCE.md#a-raspberry-pi-5).
- **On an M1 MacBook Air** with Fedora Asahi Remix (16 KB pages): the setup and the game work, with the Real Tone Cable.
- **Left**: a song on the Pi 5 timed in play since; the last two full-screen steps there as one; Steam under muvm on
  Fedora Asahi Remix; a song with mods on arm64; and other arm64 PCs, such as an ARM laptop.
- **The Tests workflow** has an arm64 job (GitHub's arm64 runners, a real kernel, so the filter's check runs), not run
  yet.

## Open questions

To find out:

- **1.** **Mesa on the Apple GPU**: is there a compatibility profile, and with the ARB programs? Without a
  compatibility profile, the stream would need its alpha test and legacy calls rewritten for a core context. That is a
  much larger step 2 (or Zink under it). (Answered on an Apple M1, 2026-12-19: Mesa 26.3.2 gives OpenGL 4.6 in both the
  core and the compatibility profile, OpenGL ES 3.2, `ARB_vertex_program`, `ARB_fragment_program` and
  `EXT_texture_compression_s3tc`. The page size is 16 KB.)
- **2.** **The Mac game's files on Asahi**: does `download_depot` work in the Steam that runs there, and where do its
  files land on the host? Else, which other route?
- **3.** **128 frames through PipeWire** with a USB interface: clean, or is a direct ALSA device needed? On x86-64,
  PipeWire gives the game's inputs 128 frames on the Bazzite PC, and songs play with no crackle
  ([X3](../LOG.md#x3-sound-and-the-guitar)).
- **4.** **Which imports a session reaches** (step 0), and whether the two locale calls and the Ethernet address read
  are among them.
- **6.** **x86-64**: can LLVM's Mach-O linker make the test programs with no macOS SDK? How fast is the translated game
  there, against the original? (Partly answered on Bazzite, 2026-11-28: 0x100000000 is free in a Linux process, and
  memory may be made executable.)
- **14.** **Who can download the Mac depot.** The game on Steam is one app with a Windows and a Mac depot. An account
  that has it for the Mac has both. Whether every account that bought it for Windows does is for the console to say
  (`missing license for depot`). Learn & Play's license has no Mac download
  ([Windows install](../../windows/INSTALL.md)). Its owners have its own setup (new in 1.24.0, [Status](#status)).
- **15.** **A throw through the game's code** on Linux. The unwind tables are registered, and 212 of the 3,487
  initializers have no frame description there. Apple's linker keeps a compact form of its own beside DWARF. Whether
  any function that an exception passes has none is for the first throwing path to show. The game's file reading
  throws and catches inside Crypto++.

To decide:

- **12.** **Whether the Mac edition takes any of it.** Two pieces would each work on the Mac as well: the three native
  functions in the place of the engine's Objective-C, and the game's socket imports refused at the import, as Learn &
  Play's are. AGENTS.md asks that the editions stay alike. That is the maintainer's call.
- **13.** **Whether upstream wants a Linux port**, and when to ask. (Answered: asked with the pull request that brought
  the edition to `main`. Before then its branch kept its changes to shared code small and compiled out on the Mac.)
