# Linux: status and plan

The other editions' plans: [Mac plan](../mac/PLAN.md), [Windows plan](../windows/PLAN.md). How things are checked is in
[TESTING.md](TESTING.md), the measurements in [PERFORMANCE.md](PERFORMANCE.md). What the port needs and why is in
[DESIGN.md](DESIGN.md) for x86-64 and [ARM64.md](ARM64.md) for arm64; this page is what to do about it, in what order,
and what has been done, with what was measured and how in [the Log](#log). A path here that starts with `src/`,
`darwin/`, `gl/`, `compat/`, `install/` or `test/` is under `linux/`; one that starts with `runtime/`, `overrides/`
or `thunks/` is the recompiler's, under `tools/ws7/recomp`.

## Status

What the edition does today. What has not been tested or done is under [Open issues](#open-issues).

- **Released**: not yet. The edition is on the branch `port/linux-x86_64`, not on `main`, and an entry here says
  (not released) until a release has it. A release builds the AppImage in a container of Ubuntu 22.04
  (`tools/release/linux.sh`, the Release workflow's Linux job) (not released).
- **Checked on**: the Bazzite PC (an AMD Ryzen 5 PRO 4650GE with its Radeon graphics; Bazzite 45, glibc 2.44, Mesa
  26.3.1, PipeWire 1.6.11), where it is played; a Steam Deck (SteamOS 3.9, PipeWire 1.6.8); an Arch desktop (an NVIDIA
  GeForce RTX 2080 Ti on NVIDIA's own driver) with a PulseAudio daemon ([the Log](#log), 2026-11-28 to 2026-12-10).
- **x86-64: played** (not released; 2026-11-28, on the Bazzite PC). The Mac game's own code runs as it is, under a
  loader and a Darwin layer of the project's ([X1](#x1-the-games-initializers-run) to [X5](#x5-fixes-and-mods)). A
  player has played songs, official and custom, from a library of about 2,000, with the Real Tone Cable and with a
  12-channel USB interface: menus, videos, full screen, the tuner and calibration, note detection, no crackle.
- **Sound** (not released): the game's Core Audio calls go to PipeWire, JACK or PulseAudio, each a module beside the
  program, else to the sound cards through ALSA itself (`src/audio_select.c`: the installer's Sound system,
  `RS_AUDIO_BACKEND`, else the first that answers); exclusive mode (`RS_AUDIO_EXCLUSIVE=1`, or `ExclusiveMode=1` in
  Rocksmith.ini) opens the game's cards through ALSA for it alone. On PipeWire the game's calls are PipeWire streams,
  each channel of an interface an input of its own, inputs that come and go told to the game, the engine's thread
  real-time. From the interface's input to its output, through the game, by a cable loop: 25.4 ms on the interface's Pro
  Audio profile at 128 frames, 22.7 ms with the lean input queue (`RS_AUDIO_INPUT_LEAN=1`), 20.1 ms with the installer's
  Steady latency for USB audio (`RS_AUDIO_USB_STEADY`, a rule for WirePlumber) and the engine's render in the output's
  callback, which that switch turns on; 64 frames took nothing more off. The Mac on the same interface measured 22.9 ms
  ([the Log](#log), 2026-11-28), and Windows with ASIO measured 21.5 ms through the game at 128 frames
  (RSModsPlus issue 81). What is left is mostly the game's own blocks: its 128-frame input slots, its 256-frame engine
  block and its output ring. The other sound systems, exclusive mode and the Steam Deck are measured in the Log
  (2026-11-29 to 2026-12-08). Against the Windows game under Proton on the same PC, with RS_ASIO and PipeASIO on the
  same PipeWire graph, by plucks: 21.4 ms to its 27.1 at 128 frames, 17.9 ms to its 20.5 at 64 (2026-12-09).
- **Picture** (not released): the renderer's OpenGL path through EGL, on Mesa or NVIDIA's own driver, in a window of
  SDL 3's. The render scale (50 to 200%, supersampling above 100), sharpening, full resolution on a scaled desktop,
  MSAA, anisotropic filtering, low-latency presentation and the performance overlay (MangoHud's, where it is
  installed) are done on OpenGL. Adv Display Settings lists eleven of the picture switches, the Mac's thirteen without RENDERER and COLOR
  (`tools/play-native/cache_overlay.py`: `LINUX_MENU_OPTIONS`).
- **Videos** (not released; 2026-12-10): the game's own Bink library, RAD's `libBink2Macx64.dylib`, loaded beside the
  image as the image is, plays them, as Learn & Play's own `bink2w32.dll` does there; the setup copies it beside the
  image, and a start copies it when an older setup left none. The AppImage carries no FFmpeg, and a release no FFmpeg
  source ([DESIGN.md](DESIGN.md#video-bink)). Played: a lesson's video with its sound, on the Bazzite PC.
- **Fixes and mods** (not released): the built-in fixes whole (hook points, mid points, edit groups); the overlay
  API, and the render API on OpenGL with the Mac edition's hashes; mods load as `.so` files, behind the network
  guard linked into the program (`tools/ws8/netguard/netguard_linux.c`) and its system-call filter, which holds for
  a raw system call and for the programs a mod starts too. `rearmed-mods` builds for Linux from its
  own sources, with its settings app in GTK (a fork's `port/linux` branch), and has all its mods but Tone Host, whose
  helper is a Mac program; its note and highway colours run with the render API, and Song Stems' helper separates
  songs on the CPU, or on an NVIDIA GPU that its `gpu.sh` has set up, from the settings app's Set Up GPU or a terminal
  (the fork's `port/linux-stems` branch), or through Vulkan on an AMD or Intel GPU: a card, or the processor's own
  where the game draws with another (`port/linux-stems-vulkan`).
  Sunlight's picture grade is the Linux shell's own (`rs_picture_grade`).
- **Install** (not released): `install/rs_install.py` sets the game up from the player's own Steam (the Mac depot,
  the DLC, the first Rocksmith's DLC the account owns), puts it in the applications menu, and starts it; its window
  (`install/rs_gui.py`, GTK) follows the Mac installer's, Settings and switches with every option the Linux build
  has. The packaged edition is an AppImage built on Ubuntu 22.04 (glibc 2.35 and up).
- **Asked for** (2026-11-27, the project's issue 18): a Linux build, by a player on Bazzite with KDE, as an
  AppImage.
- **The machines in mind**: for x86-64 a PC with Bazzite, the image-based Fedora the request came from, and a
  Steam Deck; for arm64 an Apple silicon Mac with Fedora Asahi Remix, not yet at hand.
- **In the tree** (not released): in `docs/linux`, the edition's pages, the arm64 findings ([ARM64.md](ARM64.md))
  and this plan; in `linux/`, the table of the Mac game's 681 imports with what the Linux build does about each
  (`darwin-imports.tsv`, checked against the image by `import_census.py`), the first run (`first_run.py`), the
  x86-64 build (`Makefile`: the loader and patching in `src`, the Darwin layer in `darwin`, the shell, the OpenGL
  libraries) and its tests, the install (`install/`), and the latency tools (`latency_test.py`, with
  `tools/latency/loop_test.py` beside it).

## Open issues

**Faults and limits**

- **The Steam Deck's PipeWire daemon crashed once** (the Log, 2026-12-01); not understood. An earlier crash there, in
  PipeWire's listing when the device watch and the game listed the inputs at once, is fixed: the listings take turns
  (2026-11-30).
- **JACK's input in pieces** (found by reading, not seen): `src/audio_jack.c` never sets
  `rs_audio_input_burst_frames` (PulseAudio's backend does): a JACK server at a period above 128 frames hands the
  input over in pieces of several slots, and with the lean queue the input could run empty. PipeWire's JACK library
  at 64 or 128 frames is not affected.
- **Trims of the guitar input**: Linux's sessions show 300 and more trims each, where the Mac's showed 3 or 4
  (2026-12-09). A trim drops a slot of the guitar's sound (2.7 ms at 128 frames), which could click; the crossfade that
  now follows one is shared code, played on the Mac too ([For the maintainer](#for-the-maintainer)). Nothing of them
  has been heard in the sessions played on Linux, but why there are so many is not known.
- **What needs the Metal renderer or macOS**: no renderer choice and no COLOR row (the Metal renderer's colour
  choice), and rearmed-mods' Tone Host, whose helper is a Mac program, does not run. The render API
  (`rs_render.h`) is here on OpenGL ([DESIGN.md](DESIGN.md#renderer)); unlike the Metal core's, it counts every
  texture unit, so a hidden texture left bound to a unit the draw's program doesn't sample hides that draw too.

**Not tested or not done yet**

- **Steam as a Flatpak**: the setup looks for its folder (`~/.var/app/com.valvesoftware.Steam`) and starts it with
  `flatpak run`, a command on its command line as for any Steam; not tried.
- **A copy of the game on another drive** than the home folder: not done.
- **Learn & Play**: not on Linux. Its Steam license has no Mac download; where Steam won't give an account the Mac
  depot, the setup says that Learn & Play can't be used on Linux yet ([open question 14](#open-questions)).
- **arm64**: investigated only ([the steps](#arm64-the-steps)).
- **A JACK server of its own** (jackd): PipeWire's JACK library ran the game with sound and inputs; a jackd server has
  not been run, and JACK's latency has not been measured.
- **A cable plugged in and pulled out by hand** while the game runs: a virtual input made to appear was told to the
  game, and the layer's test pulls out a made-up interface (the Log, 2026-11-29).
- **Full resolution's pointer on a real scaled desktop**: checked on a virtual KWin screen only (the Log,
  2026-11-29).
- **The AppImage on a desktop as old as its base** (Ubuntu 22.04), with a display and a graphics driver: built and
  tested in the container, and run on the Bazzite host (the Log, 2026-11-28).
- **A throw through the game's code** ([open question 15](#open-questions)).

## Next work

To do before a release, and after it, with no promise of when:

- **The release's Linux job on GitHub** (not released): `tools/release/linux.sh` and the Release workflow's Linux job
  build the AppImage for the release, `publish.sh` uploads it with the installer and checks it by download, and
  `bump.py` marks this plan's entries as released too. `linux.sh` has run on the Bazzite PC with podman, and the job
  with Docker on GitHub's runner, on a fork's test branch with the signing job off and nothing published (2026-12-10);
  the AppImage it made is still to be played. The upload, its check by download and `bump.py`'s marks run first in a
  release.
- **Linux in what a release says** (not released): done are the notes' entries (`docs/release/next.md`: the edition
  for players, and what a mod finds on Linux for mods' authors), their Install section (`install.md`: the AppImage's
  steps and its update beside the installer's), the issue template's Linux fields and logs, and the Known issues of
  README.md and INSTALL.md (no PC archives, no ToneHost) ([the Log](#log), 2026-12-10). Left for the release itself,
  once the edition is on `main`: the words that it is not released or has no AppImage to download (README.md's
  opening, Install, comparison and Known issues; AGENTS.md's table; `docs/release/README.md`; this edition's
  README.md, INSTALL.md, TESTING.md's Release checks and [Status](#status), whose Released line `bump.py` would turn
  into "an entry here says (new in …) until a release has it"); the branch `port/linux-x86_64`, which
  `build-from-git.sh` and INSTALL.md's clone take and the Mac and Windows plans name; and "in a fork" for
  rearmed-mods' Linux build, where rearmed-mods releases it itself.
- **A newer release, told**: the Mac installer asks GitHub for the newest release at each start (`latestRelease` in
  `tools/installer/RSReARMedInstaller.swift`) and offers it, its signature checked against the update key. Linux's
  installer asks nothing, so a player hears of a release only from its page. To do: the same question from the
  installer's window, outside the game and its network guard, with a link to the release's page; until then, the
  release notes say there is no such notice on Linux.
- **`loop_test.py`'s choice of channels**: a loop channel whose loudest sample is under 400 is not read (the
  Bazzite PC's cable came in at about 240), and a channel with the guitar on it by another way, an effects unit's
  output, is taken for the game's sound, 3 ms after the pluck. An answer that soon cannot be a game's; the level to
  look for could be the channel's own ([the Log](#log), 2026-12-09).
- **JACK's latency**, first through PipeWire's JACK library (`pw-jack`), then a jackd server of its own.
  `latency_test.py` finds the game's stream by the name `rs-rearmed`; the JACK client is `Rocksmith 2014`. With it,
  the JACK backend telling the trim the size of its input's pieces, as PulseAudio's does
  ([Open issues](#open-issues)).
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
- **Song Stems on the GPU in a game** (rearmed-mods' fork): the frame times while it separates (about 10 s a song on
  an RTX 2080 Ti); the 2.9 GB of the GPU's memory the helper keeps while the game runs, which it could let go of when
  it has been idle a while. The Vulkan route (the fork's `port/linux-stems-vulkan`) on a card, which no run has had
  yet: an AMD card (an R9 390, older than ROCm's, has Vulkan with the amdgpu driver) beside another GPU, and the frame
  times with the game on the same card. After the first release, a BS-RoFormer model on the GPU, and the other parts'
  levels in the game (a stem mixer).
- **Steam as a Flatpak**: the setup run with it.
- **rearmed-mods' line for a missing render API** said "or not on Metal" (`src/mod_colors.c`, the shared source), which
  on Linux could only be an RS Re-ARMed from before the API was on OpenGL. The fork's `port/linux-stems` has Linux's
  own line since 112cf7b (not released), and its settings app the colours' pages since 7860095.
- **A copy of the game on another drive** than the home folder.
- **One PipeWire loop for the inputs**: the game's ten inputs are ten PipeWire loops, each with a real-time thread of
  its own, of the 25 RTKit gives a user (the Log, 2026-11-29). On the Bazzite PC at 64 frames (2026-12-09) each of the
  ten, the mixer's twelve channels apiece, took 34 to 55 µs of a 1.3 ms cycle and started 47 to 101 µs into it;
  whether they have a part in the pops heard at 64 is not known.
- **Left from X1**: the test programs built as x86-64 Mach-O, and `shims/libstdcxx`'s ABI test against the system's
  library ([X1](#x1-the-games-initializers-run)).
- **Learn & Play**: on arm64, [step 6](#6-learn--play); on x86-64 nothing is planned, Proton running the Windows game
  ([Decisions](#decisions)).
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
([X0](#x0-the-first-run-with-nothing-built) to [X5](#x5-fixes-and-mods)) have tested those they reach.

- **The Mac game first.** Learn & Play is the smaller port, and upstream's iPhone port began with it for that
  reason; this one begins with the game it can run. The shell, the renderer's window, the audio layer and the
  install are written for both.
- **A Darwin layer of our own**, a table made from `darwin-imports.tsv`, and not an existing macOS layer for
  Linux: the game needs a few hundred functions, most of them libc's, linked into an ELF program.
- **GNU libstdc++ from the system**, as the Mac app takes Apple's copy of it.
- **No Objective-C runtime**: the engine's four functions become native.
- **OpenGL on Mesa.** No Vulkan backend is planned: Mesa's OpenGL is not going away as Apple's is, and a Vulkan
  backend is the Metal core written again.
- **CoreAudio's device model as the audio seam**, as upstream's iPhone port has it, so the audio policy stays one
  source for every host.
- **The game's own contracts stay the Mac's**: macOS key codes at the input sink, Darwin's layouts at the imports,
  the Mac target's names and tables, the folder layout and the process name. A Linux build of the Mac game is the
  Mac target on another host.
- **Offline by construction**: the game's network imports refuse; the guard is for mods.
- **On arm64, built on the player's machine from their own copy**, with Fedora's clang, lld and Python; nothing of
  the game is shipped, and nothing of Apple's headers is copied.
- **The Mac edition unchanged**: what Linux needs in shared code is compiled out on the Mac. What of this branch
  does reach the Mac is under [For the maintainer](#for-the-maintainer).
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

## For the maintainer

- **Mods, and what differs on Linux.** A Linux build loads mods as `.so` files. rearmed-mods has a Linux build in a
  fork (`port/linux`: its sources as they are, a compat folder, the settings app in GTK); RS Companion and
  rearmed-songbridge have none. The headers, the names and the `rc_ctx` layout are the same as the Mac's. What a
  mod finds is not all the same ([mods](ARM64.md#built-in-fixes-and-mods)):
  - the home is `~/.local/share/rs-rearmed` (`$XDG_DATA_HOME/rs-rearmed`; `RS_NATIVE_HOME` wins), not
    `~/Library/Application Support/RS Re-ARMed`; mods are in its `mods/` (`RS_MODS_PATH` and `RS_LOAD_MODS` as on
    the Mac), the game's files in `game/`;
  - the process is `rs-rearmed`, not `Rocksmith2014`;
  - the game's image is at its own addresses, so `rc_slide` is 0 for the whole run (`src/direct.c`);
  - the game's code is read and run only once the mods have loaded, as the Mac's is: a mod may write the constants
    among it (`__TEXT`'s `__const`, writable and not run here) as the game runs, not its instructions, and switches
    its edit groups on and adds its mid points' hooks in its constructor;
  - there is no `game-dir` file and no `libnetguard.dylib`: the network guard is linked into the program;
  - `rs_picture_grade` is an export of the Linux program's alone (`src/rsl.h`), which the fork's Sunlight uses.

  A mod that looks for the Mac's folders, the Mac's process name or the guard's library has to know Linux's. A
  change to any of these is a change to what the fork's build rests on.
- **The network guard.** Mods load only behind it, as Learn & Play's rule has it: the Mac's rules
  (`tools/ws8/netguard/netguard_rules.h`, shared with the Mac's `netguard.c`) in the program
  (`netguard_linux.c`), whose `connect`, `sendto`, `sendmsg`, `sendmmsg`, name lookups, `system` and `popen` take
  the place of the C library's for every library loaded after it. Refusals go to `logs/netguard.log`. Beyond the
  Mac's: a seccomp filter (`rs_netguard_filter`), set before any mod loads, lets the game's process and every program
  it starts make no socket but a unix or netlink one, and no io_uring, so a mod's raw system call and its `curl` or
  helper are kept off the network too; loopback IP is refused with the rest. It sets `no_new_privs`: a setuid program
  started from the game runs without its privileges. A mod that needs a local server has a unix socket.
- **Shared code** (not released). Changed on this branch outside `linux/`: this edition's docs (`docs/linux`);
  `README.md` and `AGENTS.md`, which name Linux as the third edition, with the other editions' doc indexes linking
  it; the tests' registration (`CMakeLists.txt`, `tools/release/scope.py` and its test, `docs/mac/TESTING.md`), a line in
  each plan; `THIRD_PARTY_NOTICES.md` (the AppImage's SDL 3 and its runtime); `tools/latency`
  (`loop_test.py`, the same measure on a Mac and on Linux);
  `#ifdef __linux__` branches in `shims/steam/src/shim.cpp` (Steam for Linux's folder),
  `tools/ws7/recomp/runtime/rc_file.c` (glibc's `fopencookie` for macOS's `funopen`), `rc_mods.c` (a mod is a
  `.so`) and `overrides/mods/menu_options_common.c` (no renderer choice on Linux), an `#if` of x86-64 Linux in
  `shims/game/src/crypto_aes.c` (AES-NI: the Mac's builds compile without it), with
  `tools/play-native/cache_overlay.py`'s Linux menu; the release (`tools/release`: `linux.sh` new, `publish.sh`
  refusing a release without the Linux files and uploading them, `bump.py` marking this plan, `scope.py` knowing Linux
  as an edition and `check.py` saying its build and run are owed, a Linux job in
  `.github/workflows/release.yml` that the macOS job waits for); the title logo's tools (`tools/loadscreen`); the network
  guard's rules moved into `netguard_rules.h` (the Mac's `netguard.c` builds the same rules from it, and its test
  builds on Linux too), with the families of socket the Linux filter lets be made, under `#ifdef __linux__`;
  `rc_mid.c`'s `rc_mids_fix`, which Linux alone calls (a mid point's hook after it is refused: the Mac and Learn &
  Play take one whenever it comes, as before; the hooks test checks both), with `rc_mid.h`'s and
  `docs/recompiler/README.md`'s word that a mod adds a mid point's hook in its constructor; and what reaches the Mac:
  - in `overrides/src/audio_in.c`: the input queue's log report and the lean queue (off by default), with its
    switch in the installers' lists (`tools/installer/RSReARMedInstaller.swift`, `tools/play-native/launch.sh`,
    `docs/mac/INSTALL.md`); room for an input that comes in pieces larger than a slot (0 on the Mac, so nothing
    changes there); the lean queue's wait for a late slot, which ends by the clock (with the lean queue on);
    and **the crossfade after a trim**, below;
  - in `tools/play-native/gamefiles.py`: the account from `loginusers.vdf` when nothing else names one, and a
    plainer line when Steam can't be asked.

  The lean switch changes nothing for a Mac player who leaves it off. The crossfade does.
- **The crossfade after a trim and the lean queue's way back, on the Mac** (not released). Both are shared code in
  `audio_in.c`: the crossfade reaches every Mac player, as the trim is on by default, and the way back the Mac players
  who turn on Lower guitar latency. The Mac app was built from this branch with warnings as errors,
  `tools/release/check.py --since upstream/main` passed its 24 suites (both editions' Steam layers and the renderer's
  included), and it was played on an M1 with a TC-Helicon Blender at 128 frames, LatencyBuffer 1, Metal, two sessions
  of songs with a guitar (2026-12-09): with the defaults 3 slots waited when the engine read (8.0 ms of sound), with 4
  trims, each crossfaded, and no empty read; with Lower guitar latency 2 slots (5.3 ms), with 3 trims and 2 empty
  reads in the input's first seconds and none after, lean throughout. No click or gap was heard in either, and the 2.7
  ms was not noticed by ear. Not reached on the Mac: the lean queue taking its spare back and giving it up again
  (`lean_again`), which needs eight misses; a long session. Learn & Play's trim has no fade, recorded in [its
  plan](../windows/PLAN.md#next-work). Since those sessions the lean queue's wait for a late slot ends by the clock
  (2026-12-10, [Log](#log)); on the Mac that shortens a wait that ends with nothing from about 2.2 ms to 1.6 at 256
  frames on a thread that is not real-time. Not played on the Mac since.
- **JACK, to check**: its input in pieces ([Open issues](#open-issues)), and its latency, never measured
  ([Next work](#next-work)).

## Two hosts, one order

Both ports need the same four pieces around the game: the Darwin layer that answers its imports, the shell, the
renderer's OpenGL path and the audio layer, with the install. They differ in what runs the game's code: on x86-64
the code itself, on arm64 its translation with the thunks and the runtime in front of the layer.

Proposed, and taken on 2026-11-28 when a Linux build was asked for: **x86-64 first, running the original code**,
then arm64.

- It needs the least to boot: a loader the project already has in its test harness, and the layer. No recompiler
  work, no thunks.
- It proves the shared pieces with code known to be right. A fault on arm64 could be the layer's, the thunks' or
  the translation's; on x86-64 run directly it can only be the layer's or the shell's.
- Its machine needs no reinstall, and its OpenGL driver is not a question.
- What arm64 then adds is [its step 1](#1-the-tree-builds-on-linux-and-the-games-initializers-run) without the
  layer, and the questions that are Asahi's own.

The cost is the second mechanism for hooks, mid points and edits ([x86-64, step 5](#x5-fixes-and-mods)), which can
be put off, or avoided by translating there too.

## x86-64

[What differs](DESIGN.md). Each step ends in something that runs.

### X0. The first run, with nothing built

On the machine itself, with Python and Steam alone:

- **The game's files**: Steam's console (`steam://open/console`, or Steam started with `-console`) and
  `download_depot 221680 221682 2035751420671775739`, the Mac game's depot at the build the tables are for
  (`tools/targets/mac-x64/target.toml`): 6.4 GB. Steam says where it put it, or that the account's license lacks
  the depot.
- **The image**: `python3 tools/steamless/decrypt.py --game <that folder>`.
- **The machine**: `python3 linux/first_run.py --machine` says what the open questions ask: the image's address
  free, the 259 `same` imports in the host's libraries, what OpenGL context EGL gives and with which of the game's
  extensions, PipeWire and its clock, Steam's folders, FUSE for an AppImage, what there is to build with.
- **The run**: `python3 linux/first_run.py`. Every import is counted; one that nothing answers stops the run and
  is named.

Done when: all 3,487 initializers run on x86-64 Linux, and the machine's report is in hand.

**Done 2026-11-28 on Bazzite**, first with the image decrypted on a Mac and copied over, then by this route whole:
`download_depot` in Steam on Bazzite puts the depot in
`~/.local/share/Steam/steamrt64/steamapps/content/app_221680/depot_221682` (Steam names the folder when it is
done), and `decrypt.py` there writes the same image, byte for byte. The run: 3,487 of 3,487, and the same 16 imports with the same counts as on the Mac. The
report:

| Asked | Bazzite 45, AMD Renoir graphics |
|---|---|
| The image's place | 0x100000000 is free, and memory may be made executable |
| The `same` imports | 259 of 259 found in the host's libraries (GNU libstdc++: 93 of 93) |
| OpenGL | a compatibility context from EGL with no window: 4.6 on Mesa 26.3.1 (radeonsi), GLSL 4.60 |
| The game's extensions | all six: the ARB vertex and fragment programs, `EXT_gpu_program_parameters`, S3TC, `EXT_bgra`, `ARB_get_program_binary` |
| Vulkan | 1.4 (RADV), were Zink ever wanted |
| Sound | PipeWire 1.6.11 at 48,000 Hz; its quantum is 1,024 frames by default and 32 at the least, so 128 and 256 are for the game to ask |
| Libraries on the host | `libpipewire-0.3`, `libjack`, `libasound` and `libSDL3` are all there |
| AppImage | `/dev/fuse` and `fusermount3` are there |
| To build with | `gcc` and the C library's headers on the host itself (enough for X1); no headers for EGL, SDL or PipeWire, so the later steps build in a distrobox |

### X1. The game's initializers run

- **The loader**, from `shims/game/harness/rsimage.c`: the image mapped at its own address, rebased, bound, its
  3,487 initializers run, an unanswered import named. About 400 lines.
- **The Darwin layer, first cut**, as in [arm64's step 1](#1-the-tree-builds-on-linux-and-the-games-initializers-run),
  bound by name with no thunks: the `same` rows, the `adapt` and `emulate` rows the initializers reach, and
  a function that names itself for every other row.
- **Tests without the game**: small programs built as x86-64 Mach-O (clang's Darwin target, LLVM's Mach-O linker;
  to check) that call the imports with Darwin's layouts and numbers and are run through the loader. The same
  programs serve arm64 through the translator.
- **`shims/libstdcxx`'s ABI test** against the system's library.

Done when: `--init-only` runs all 3,487 on an x86-64 Linux machine.

**Done 2026-11-28 on Bazzite.** `make -C linux` builds `build/linux/rs-rearmed` with the host's `gcc`, `make` and
Python and no other package; `rs-rearmed --init-only` maps the image at 0x100000000, binds its 681 imports and runs
all 3,487 initializers (a millisecond; the load takes 18).

- **The loader** (`src/loader.c`, `src/imports.c`, 492 lines). Nothing is rebased: the image is at its own
  address or the run stops. An import is the Darwin layer's where it has one, the host's own where the table
  says `same`, and otherwise an address in a region with no access, one per import: the first call or read of
  it stops the run with its name, its class, where it was called from and in which initializer (exit status 3).
  So a `same` row is the one way to the host's function: a name the table lacks is not bound by accident.
  `--count` puts a counter in front of every called import and lists the calls; `--bind-only` stops before
  the initializers.
- **Who answers today**: 259 the host's own, 15 the layer's, 407 nothing yet (adapt 26, emulate 64, runtime 11,
  shim 162, layer 31, refuse 15, stub 98).
- **The Darwin layer's first cut** (`darwin`, 9 functions and 6 objects): the five the initializers call
  (`pthread_key_create`, `pthread_mutexattr_settype`, `sched_get_priority_min` and `max`, `__bzero`), `__error`
  with the errno rule and its table of numbers, the rune table with `__maskrune`, `__tolower` and `__toupper`,
  the stack guard, the three standard streams and the task port. A function registers under its import's name
  where it is defined (`DW_FUNCTION`), gathered by the linker.
- **Unwinding.** The image's `__eh_frame` is registered with the host's unwinder (libgcc's, looked up at run
  time so that it is the one libstdc++ throws through). It finds a frame description for 3,275 of the 3,487
  initializers. No throw through the game's code has been tried yet.
- **Tests** (`test_loader.py`, ctest `linux.loader`): the build without a warning, the layer's own test
  (`test/layer_test.c`: each function called with Darwin's layouts and numbers), a made-up image whose
  initializer calls one import, an import with no answer named, and the real image's initializers with the
  counts `first_run.py` has.
- **Left for later**: the test programs built as Mach-O (the layer's own test and the made-up image stand in
  until arm64 needs them through the translator), and `shims/libstdcxx`'s ABI test against the system's library
  (it comes with the shims, in X2).

### X2. A picture

As [arm64's step 2](#2-a-picture) on a desktop GPU: the OpenGL path on EGL, the shims built as x86-64 libraries,
the shell, a silent audio layer. The seam's calls into the game are plain calls. The three functions in the place
of the engine's Objective-C and the online stub's nine go in as jumps at their functions' entries, the first of
[the patches](DESIGN.md).

Done when: the title screen, the menus, and a song's note highway without sound.

**Begun 2026-11-28: the game's start runs.** `rs-rearmed --boot DIR` calls the game's `GameBootstrap` after the
initializers, with DIR as the game's folder (the depot as Steam downloaded it), and it runs to its end: the game's
root, Lua, `Rocksmith.ini`, the display settings, the file system with `cache.psarc` opened, the main service.

- **The layer has 84 functions** now (`linux/darwin`): pthreads (objects with Darwin's static initializers made
  on first use, the numbers, scheduling accepted and not applied), Mach's clock, semaphores and port type, the
  `OSAtomic` calls, `sysctl` for the fourteen names and the one numbered question, the files (`open`'s flags,
  Darwin's `struct stat` and `struct dirent`, `fcntl`, `poll`, `select`, `sem_open`), `setjmp`, signals, the
  locale, `strerror`, and the fifteen network calls, refused. Who answers now: 259 the host, 90 the layer, 332
  nothing yet (emulate 41, shim 162, layer 31, stub 98).
- **Names in any letter case.** The game lower-cases the paths it builds (a `Steam` folder becomes `steam`), which
  macOS's file system forgives. The layer's `dw_path` finds a path that is not there as written by looking for
  each missing part under another case. Without it the game finds none of its files on Linux.
- **`sysctl` answers as an Intel Mac** on x86-64 (SSE2 and the rest present, `x86_64`, the CPU's frequency), not as
  the Apple silicon Mac the Mac app runs on: these are the answers the game's code was written against.
- **A survey** (`--survey`): a function with no answer is noted and returns 0, and the run goes on, so one run
  lists what a stage asks for. What follows such a call proves nothing; it is for making the list.
  `--frames N` then calls `GameFrame`. The first frame asks for the Steam library (`SteamAPI_Init`, its
  callbacks and contexts) and CoreAudio's devices; then the renderer.
- **The Steam library** (`shims/steam`, the Mac app's own sources) builds for Linux as `libsteam_api.so` beside the
  program, and the loader binds a `shim` row to the library of its name. Its three tests pass there as on the
  Mac (the vtable slots, the DLC folder, the library's behaviour). The game's interfaces are called straight
  through their vtables, and its callbacks straight back. What it took: `linux/compat`, four headers and one file
  with the macOS functions it calls (`copyfile`, `removefile`, `_NSGetExecutablePath`, the boot time), and one
  `#if defined(__linux__)` in `shims/steam/src/shim.cpp` for where Steam keeps its files. The saves go to
  `steam/` in the port's folder (`RS_NATIVE_HOME`, else `rs-rearmed` under XDG's data folder).
- **With it, three frames run in a survey**, and ask for the display's modes (`CGMainDisplayID`,
  `CGDisplayCopyAllDisplayModes`, CoreFoundation's arrays), CoreAudio's devices, and Cg: the renderer starts.
- **The display's modes and a small CoreFoundation** (`dw_display.c`, `dw_cf.c`): one display whose modes the
  shell will give; strings that read the image's own constant strings as well as the layer's, arrays, UUIDs, the
  locale; IOKit's registry answering that there is no Ethernet interface. The layer has 114 functions and 16
  objects; who answers: 259 the host, 130 the layer, 12 the Steam library, 280 nothing yet (emulate 7: vDSP and
  two matrix helpers; shim 150: Cg 29, OpenGL 105, Bink 16; layer 25: the audio devices and graph; stub 98).
- **The first three frames then stop at two things only**: CoreAudio's devices and `cgCreateContext`, where the
  renderer starts.
- **The renderer's libraries build from their own sources** (`make -C linux gl`, in a distrobox with Mesa's and
  EGL's headers): `libRSOpenGL.so` from `shims/opengl` (the wrapper table, the tracing and checking tools, the
  offscreen contexts) and `libCg.so` from `shims/cg`, unchanged. Under them is one new library,
  `libRSSystemGL.so` (`linux/gl/system_gl.c`): Mesa as the OpenGL backend expects Apple's framework to be. It
  answers CGL over EGL (an offscreen context is an EGL context on Mesa's surfaceless display; the current
  context is whichever EGL context is current), reports Apple's legacy identity (version 2.1, GLSL 1.20, the
  extension list the Metal core answers, with the ARB assembly programs where the driver has them), and has a
  forwarder for each of the table's 144 OpenGL names, since libglvnd does not export every older alias. The
  Mac build's generators make the table from Khronos's headers, put in the form they read
  (`gl/khronos_headers.py`). `linux/compat` gained Apple's OpenGL header names, Mach's clock, and
  `rs_linux.h`, which maps the two places the shared code names a macOS library. No shared source is changed.
- **Their own tests pass on the Bazzite PC's Radeon** (`make -C linux check-gl`): the offscreen context's 52
  checks with every call checked for an OpenGL error, and the Cg library's render test on its `arb` and `glsl`
  backends.
- **The shell** (`src/shell.c`, SDL 3): a window with a compatibility context made through EGL, the frame loop
  (one frame a refresh, or 60 a second where the swap does not wait), keys as macOS key codes with Cocoa's
  characters, the pointer, the wheel, focus, the window's size as the engine's resolution, the display's modes
  for the renderer's list. It stands on the Mac shell's C half (`rsp_engine.c`, `rsp_logic.c`, `rsp_paths.c`,
  `rsp_config.c`) and the app's seam (`seam_platform.c`), compiled as they are against the runtime's `rc.h`,
  `rc_abi.h` and `rc_rt.h` with the meaning they have where nothing is translated (an image address is the
  address; calling the game is a call): at first shadow copies in `linux/direct`, since the runtime's own headers
  with `src/direct.c` (below). So far one thread makes the context, starts the game and
  runs its frames, and the window is never full screen.
- **The audio layer's silent form** (`dw_audio.c`): one output device and the game's graph, its callback called
  on the clock and the sound dropped.
- **The game draws** (2026-11-28): `rs-rearmed --run GAME` goes through the intro (the publisher's logo, the
  brands) to the title screen, "Rocksmith 2014 Edition Remastered, Enter: Begin", and stays there: 3,600
  frames, a minute, with no fault and no import without an answer. Seen through `--picture`, which saves a
  frame as a file; with SDL's offscreen driver the run needs no display. Who answers: 259 the host, 157 the
  layer, 146 the project's libraries, 119 nothing yet (vDSP's 5, Bink's 16, and the 98 stubs).
- **Input works, and the first patches are in** (2026-11-28). `--keys 1300:return` types Enter on the title
  screen from a script. With the game's functions all its own, that opens the Uplay sign-in dialog. With the Mac
  app's `online` override module in place it opens the profiles' menu, over the rehearsal room in 3D.
  - **The module is the Mac app's, compiled as it is**: `overrides/src/online_glue.c`, `overrides/gen/online.c`
    and `shims/game/src/online_stub.cpp`, against the runtime's own headers (`rc.h`, `rc_abi.h`, `rc_rt.h`,
    `rc_ov.h`), which compile on Linux unchanged. `src/direct.c` has the runtime's functions as they are where
    nothing is translated: the slide is zero, `rc_call_guest` and a virtual call are calls, and the adapters
    between the game's functions and native ones do nothing. The seam uses the same headers.
  - **A patch is a jump at a function's entry** (`src/patch.c`): 13 bytes to a stub that puts the CPU's
    registers into an `rc_ctx`, calls the override, and returns its results to the game's caller. The nine
    functions are replaced whole, so no instruction of theirs is moved. This is the first form of
    [X5](#x5-fixes-and-mods)'s patches; hook points and mid points, which run the function's own instructions
    after the native code, still need the moving.
- **The menus go on** (scripted): a profile is made and saved (its `_PRFLDB` file and `LocalProfiles.json`, through
  the Steam library's storage), the auto-save notice, the choice of path with its pictures, the input selection.
  Two faults on the way were threads: the game asks for stacks sized for macOS, and glibc, which takes each
  thread's thread-local storage out of its stack, refused one once more libraries were loaded; the game then
  joined the thread it never got. A thread now has 1 MB at the least, and joining or detaching a handle of zero
  is `ESRCH`, as on macOS.
- **Videos play**: the Bink library builds from `shims/bink/bink_shim.c` as `libBink2.so` (`make -C linux bink`),
  over the same FFmpeg 7.1.2 with the same Bink 2 patch; `linux/bink/build-ffmpeg.sh` reads the version and
  the checksum from the Mac's script. The calibration screen's tutorial video is drawn. (Since 2026-12-10 the game's
  own library plays them, and FFmpeg is gone from the Linux build: [the Log](#log).)
- **Since then** (2026-11-28): songs played (the note highway), full screen, and the built-in fixes at hook points
  ([X5](#x5-fixes-and-mods)).

### X3. Sound and the guitar

**Sound out works** (2026-11-28). The audio graph's sound goes to a PipeWire stream (`src/audio_pipewire.c`, the
backend of `dw_audio.c`; the silent clock stays for a build or a machine without PipeWire, and `RS_AUDIO=silent`).
The stream asks for the game's buffer, 256 frames at 48,000 Hz, as its latency, and on the Bazzite PC PipeWire
gives it: 256 frames a call, 5.3 ms. The game is asked in buffers of its own size and PipeWire's requests are
met from a small queue between. The intro and the title play (the loudest sample of each five seconds is
logged with `RS_AUDIO_LOG=1`). Not measured yet: the latency end to end, and underruns under load (both since
measured: [the Log](#log), 2026-11-28).

**The Real Tone Cable is heard** (2026-11-28). The inputs are PipeWire's capture devices (`Audio/Source` nodes),
each a CoreAudio device to the game: named as its ALSA card is, which for the cable is "Rocksmith USB Guitar
Adapter", the name the game knows it by (open question 5: answered), with the maker the card's long name has
in front of that ("Hercules") and a model of the name and the USB ids. The game lists them, reads each one's
identifier, channels, name, maker, buffer range, rate and formats, sets a 128-frame buffer, makes an I/O
procedure and starts it; that opens a capture stream on the node asking for 128 frames, and PipeWire gives 128
(2.7 ms) on the Bazzite PC. The game opened the cable and the PC's own analog input, and at the calibration
screen its meter follows the cable. The FFT its note detection runs is `dw_accelerate.c` (vDSP's
`vDSP_fft_zop`, vDSP's scaling; radix 2 then, PFFFT since 2026-12-08). Done since (the Log, 2026-11-28 and 29): devices coming and going while
the game runs, each channel of an interface as an input of its own and the rest of the app's device policy
(`shims/coreaudio`, the `audio` override module), and real-time
scheduling for the game's audio thread.

**The input's level** (2026-11-28, from a player's first calibration on Linux). The game sets a level from 0 to 1
on an input (`volm`), starting a device at 0.375 and raising it during calibration. On the Mac that moves the
cable's own gain. Linux leaves the cable's capture control at its top, +10 dB of a range from -8 to +10, and
with the level not applied the guitar came in 11 dB hotter than the game expects: calibration passed on a soft
strum, and the game reported a sudden change of signal when it ended. Now, as the Mac app has it: the cable's
level is its ALSA capture control, the level being the control's place in its range (`src/audio_alsa.c`; 0.375
is step 14 of 37, -1.2 dB), read back from the hardware; any other input's level is a gain of ours on what is
captured, unity at 0.375 and +24 dB at 1.

[arm64's step 3](#3-sound-and-the-guitar) as it is: the audio layer on PipeWire, the FFT, latency measured, here
against the same machine's Proton route as well.

### X4. Install and play

[arm64's step 4](#4-install-and-play-from-a-clean-machine), with Steam at hand: the depot through its console or
`steamcmd`. No build of the game: the install decrypts the image.

**As an AppImage**, as asked. Run untranslated, the program holds none of the game's code: the loader, the Darwin
layer, the shell, the shims and the tools. So unlike a translated app it can be a download, made once, and the
player's part is the game's files from their own Steam. It is built as a folder that runs from wherever it is
(its libraries beside it, nothing installed), and the AppImage is that folder packed; a plain archive of the
same folder would serve a system without FUSE, or one that drops AppImages (none is made yet). The host's C
library, libstdc++, OpenGL driver and PipeWire are used, not carried. On an image-based system such as Bazzite
the build itself happens in a container (distrobox), since the host has no compiler.

**Done (2026-11-28): the setup and the start**, `install/rs_install.py`
([INSTALL.md](INSTALL.md#install-with-the-installer)).
The Mac's install tools run as they are (`tools/play-native/gamefiles.py`: the depot's download with Steam's
steps and progress, the DLC, the copy with its manifest and checks; `tools/steamless/decrypt.py`: the image),
with Linux's answers set from outside, so the Mac's code and its tests are untouched:

- **Steam's files** are where the Mac's are but for the downloads: `steamapps/content` is under the folder the
  client runs in (`steamrt64` on Bazzite 45). Its logs read the same, line for line, so the Mac's progress and
  failure reading works unchanged.
- **A command for the running Steam** is written into its pipe (`~/.steam/steam.pipe`), as `steam`'s own program
  hands on its command line when Steam runs (`'steam' '+download_depot' ...`, a line); the program itself
  (`steam +download_depot ...`, as on the Mac) only where no Steam reads the pipe, as each start of it shows a
  "Starting Steam..." window. The Flatpak's and the Snap's pipes are in their own homes, not yet tried.
- **The DLC.** Steam for Linux installs the Windows archives; the Mac ones are in each DLC's own depot, fetched
  one by one as Learn & Play's are. The list of what the account owns is the ownership ticket on the Mac. Steam
  writes that when a game is started through it, so a Linux machine that never ran the Windows game has none:
  there the list is the apps of the licenses in Steam's package cache that its app info gives the game as their
  parent (`appinfo.vdf`: binary, the keys as numbers into a string table since version 0x29). On the Bazzite PC:
  219 such apps, of which 187 have a depot (the songs) and 32 have none (the packs); all 187 came, in about
  eight minutes.
- **Clones** by `FICLONE`, tried with a real file and not ruled out by the device number first, as the Mac's
  check does: btrfs gives each subvolume its own. 312 files, 7.7 GB, cloned in eight seconds.
- **The start** is the Mac launcher's, in Python: `settings.env` and `options.env`, the copy's `steam.env`, the
  offline keys in `Rocksmith.ini`, the saves seeded from Steam's without `crd`, one game at a time (a lock the
  game's process holds), the output to `logs/last-run.log` (a copy of it where it goes to a terminal or a file),
  the run before's kept as `previous-run.log`, as the Mac's and Learn & Play's are. The setup's and refresh's
  output is in `logs/installer.log` however they run (the window, zenity's, a terminal), the one before kept as
  `previous-installer.log`. Each log starts with the version and the commit built (the package's `BUILD`, which
  `container-build.sh` writes).
- **With no terminal** the setup's progress and Steam's steps are in a window (zenity), and so is what went
  wrong.

**Done (2026-11-28): the packaged build.** `make -C linux appdir` lays the program, its libraries, the setup and
the Mac's tools it uses out as an AppImage's folder (`usr/bin/rs-rearmed` the command, `usr/lib/rs-rearmed` the
program with its libraries beside it, as it looks for them, `usr/share/rs-rearmed` the setup); `make -C linux
appimage` packs it with appimagetool 1.9.1 and the runtime of 2025-11-08, each downloaded once and checked
against its SHA-256. 3.2 MB, nothing of the game in it. On the Bazzite host (not the build's container) it set
the game up in the player's real folder and started it. The build system's SDL 3 is carried, the one library a
system may lack; the system's Python 3 runs the setup. Built on Fedora 45 it needs glibc 2.44, so the one to hand
out is built on an old base: `install/container-build.sh`, in a container of Ubuntu 22.04 with SDL 3 from source
(glibc 2.35; the log, 2026-11-28).

**Done (2026-11-28): the title logo.** The Mac draws the tag with Pillow, numpy, etcpak and a font of macOS's,
none of which a Linux desktop is sure to have. The tag itself is our own artwork and no part of the game, so it
is in the tree as a picture (`tools/loadscreen/tag.png`, which a test holds to what `rearmed.py` draws), and
`tools/loadscreen/logo.py` puts it on the two logo textures with the standard library alone: a PNG reader, DXT5
blocks decoded and encoded (the blocks under the tag only; its encoder is closer to the uncompressed picture
than the Mac build's, 30.7 dB against 27.0), the archive rewritten by `psarc_pack.py`. Four seconds in the
setup or a refresh, and each start links `static.psarc` to it.

**Done (2026-11-28): the installer's window**, `install/rs_gui.py`, after the Mac installer's, in GTK 3
through PyGObject (on the Bazzite host as on most desktops; Tk and the Qt bindings are not). The work is still
`rs_install.py`'s commands, run as a child that writes progress lines, as the Mac installer runs its scripts.
What differs from the Mac's window is what Linux has no use for: no build folder, no renderer choice, no second
game. Settings and switches is the Mac's page from the Mac's lists (`install/rs_settings.py`, which a test holds
to the Swift source: keys, titles, details, groups, defaults), each option with whether the Linux build has it.
The page greyed what was still to do; nothing is greyed now (the guitar input's channel, gain and list, the
frame rate, the window's shape and mode, mods at startup, the file log all came since). `RS_AUDIO_FRAMES` is the
output's buffer asked of PipeWire. Install puts the game in the applications menu. The window takes the Mac
installer's look since 2026-11-29: its proportions, quiet fields, a darker inset log, the sheet's title and
button strip, Advanced as a section that opens.

**The account** a copy plays as: Steam for Linux keeps no ownership tickets in `localconfig.vdf`, and the Mac game
is not installed in it, so the Mac's ways to choose find nothing; the account Steam last signed in
(`loginusers.vdf`, as the offline Steam layer plays as) is taken then, and recorded. Several accounts on one Steam
with no tickets: still that one. **The first Rocksmith's DLC** are not asked of Steam on Linux (the question needs
Valve's library, which Steam for Linux does not ship); Steam's package cache answers, and on the PC it gives what
the Mac's question gave (3 of 141). Not done: a copy on another drive than the home folder; Steam as a Flatpak.

### X5. Fixes and mods

**Hook points, mid points, edits, the overlay API and the whole fixes module are in, and `rearmed-mods` builds
for Linux and loads** (2026-11-28).

- **A hook point** is a 5-byte jump at the function's entry to a stub near the image (`src/patch.c`). The stub
  makes an `rc_ctx` of the CPU's registers and calls the runtime's own `rc_hook_call`; its `orig` runs the
  function from the context: the argument registers loaded, eight words of stack arguments copied, then the
  instructions the jump covered, moved behind the stubs, and a jump to the rest. The mover reads the few kinds
  of instruction a function starts with (pushes, moves, a stack adjustment, a `call`), corrects a displacement
  from the instruction pointer, and refuses anything else with a line naming the function. All 21 hook points'
  first instructions are of those kinds. The stubs' memory is just past the image, so that 32-bit displacements
  reach both ways; an override's jump is 5 bytes now too.
- **The runtime's `rc_hook.c` and the target's `rc_target.c` are compiled as they are**, and so is the fixes
  module (`overrides/mods`: `mods.c`, `mods_shared.c`, `framerate.c`, `menu_options*.c`, `fftsetup.c`). Its hooks
  register and run: no intro screens (the title is up in 5 seconds for 17), the Auto Save notice skipped, a
  song in `dlc/` counting as owned, the cache overlay's file opening, Player 2's input mode. Nine of the
  eleven functions it replaces are replaced (the keyboard's two, the mouse wheel, the thread priority, the path
  MD5 cache, the JSON-number hash's three, the `.sng` signature check, whose override runs the game's own
  check for other callers through its moved start).
- **A mid point** (a hook before one instruction inside a function) is the same jump, to a stub that steps over
  the 128 bytes a function may use below its stack pointer, saves the flags and every register into an `rc_ctx`,
  calls the runtime's own `rc_mid_call` (`rc_mid.c`, compiled as it is), takes the registers and flags back, and
  goes on: to the moved instruction and then the rest, or to the continuation a hook chose. The mover reads more
  kinds here (compares, branches, calls through memory, SSE arithmetic); a short branch becomes its long form.
  A continuation that lands among the covered instructions goes to the moved copy: `fs_exists` skips the call
  at its point that way. Only a point that has a hook is patched: the fixes' thirteen, all of which go in, and
  with them the two functions of the batched DLC mounting. The module then says: frame rate on at 8 of 8
  points, the Guitarcade Skip Tuner on, 12 options in Adv Display Settings.
- **Where a jump may be written** is not told by the bytes at the site: a branch of the function could land
  inside the five bytes. `linux/check_patch_sites.py` reads each site's whole function with the recompiler's
  disassembler and writes `linux/patch-sites.tsv` (address, bytes covered, yes or no; none of the game's bytes).
  It reads the function as the recompiler does (its discovery, which follows a switch's table), with the
  target's edits in, so an edit's own branches count. Of the 157 sites of the tables (21 hook points, 136 mid
  points) a jump cannot be written at five, all of the Seven-String mod's.
- **A breakpoint is the way in at those five**: the one byte at the point becomes `int3`, and the signal's handler
  goes on at the point's stub with every register as it was. It covers nothing but the instruction itself, so
  what goes to the instructions after it still lands. It costs a signal each time the point is reached (the five
  together: 125 times in the game's first hundred frames); should one prove hot in play, the faster forms are a
  two-byte jump to five free bytes nearby, or the instructions before the point moved as well.
- **An edit** (other instructions in the place of some: 620 on this game, 618 Seven-String's and 2 Plain
  Packages') is written into the loaded code when a mod switches its group on, from the highest address down.
  459 change bytes inside their range and 11 are new instructions that fit it. 150 are longer than their range:
  the new instructions go to a stub, corrected for where they are now, and the range becomes a jump to them;
  where the range is under five bytes (80 of them) the jump covers the instructions after it too, which are
  moved behind the new ones. `linux/patch-edits.tsv` has, for each longer edit, what the jump covers, how many
  instructions hold a distance to correct, and whether a jump can be written at all (it can at all 150; a
  breakpoint is written for a `no`). The program compares its own reading with the table's and checks the
  game's bytes against the edit's check; if one edit of a group cannot be written, those written are taken back
  and the group is refused, as on a game that has not got it. The mid points are written after the mods have
  loaded: one among an edit's bytes moves what the edit left, and one at an instruction an edit's jump covers
  (two of Seven-String's) goes in at the moved copy.
- **The mods themselves** are `rearmed-mods`' to build (its `linux/build.sh`). With Seven-String's edits on and
  no mod behind them the game stops early, as it must: the edits send it to arrays that the mod's hooks fill.
  With the mod, it runs.
- **Three things the build needed**: gcc reads a weak constant's default where it is used when optimizing, so
  `rc_hook.c` is built at `-O0` for the hook points' table to be the one `patch.c` gives; the fixes name the
  C++ allocator as Mach-O writes it (`__Znwm`); and `rc_nofile.h` asks `sysctlbyname` for the open-file limit
  (`linux/compat`).

The built-in fixes and mods are written against the runtime's hook points, mid points and edits. Two ways, decided
here with figures:

- **Patches** (taken): entry jumps for the 21 hook points and the overrides, the 459 in-place edits as byte
  patches, and a plan made at build time for the 136 mid points and the 161 edits that replace a range. First the
  built-in fixes' share (13 mid points), then the mods'.
- **Translate on x86-64 too**: the arm64 mechanism as it is, once arm64's step 1 exists. Measure its speed against
  the original first.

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
  ([the table](ARM64.md#installer-and-build)); everything of ours compiled with `-fsigned-char` and frame
  pointers. The shared sources have no platform conditional today; the port adds them in as few files as it can.
- **The runtime**: its dozen Darwin calls, the two assembly files, the `va_list`, the `jmp_buf` size, the main
  thread's stack, `.so` mods ([the table](ARM64.md#runtime)). About 150 lines in 10 files.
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
  Apple's legacy identity reported, OpenGL as the default ([Renderer](ARM64.md#renderer)). 500-800 lines. Its
  offscreen test and the 44 GL sequences then run on Mesa.
- **The shims built for Linux**: Cg (in its `glsl` mode), Bink (FFmpeg for Linux), Steam (its folders), the
  game's libraries.
- **The shell**: a window, the frame clock, input in the game's terms, the display's modes
  ([Platform](ARM64.md#platform)). About 1,500 lines.
- **A silent audio layer**: CoreAudio's device model with one output and no input, its callback on a timer, so
  that Wwise runs.

Done when: the title screen, the menus by keyboard and mouse, and a song's note highway, without sound.

### 3. Sound and the guitar

Needs the machine, and an interface or the cable.

- **The audio layer on PipeWire**: the device list with each channel, the output graph and its mixer, the input
  callbacks at 128 frames, a real-time thread, the default output followed
  ([Audio](ARM64.md#audio)). About 1,500 lines.
- **The FFT** behind the note detection and the tuner (`vDSP_fft_zop`), if step 1 has not needed it yet. The
  x86-64 build's is PFFFT, which has a NEON form for arm64 (not built there yet).
- **Latency measured**, against the Mac app's figures on the same hardware
  ([Mac install](../mac/INSTALL.md#audio-latency)).

Done when: the tuner hears a string, calibration finishes, and a song is played with a guitar.

### 4. Install and play, from a clean machine

- **The game's files** with `gamefiles.py`: Steam's Linux folders, a reflink copy, and the route for the Mac depot
  that works on Asahi ([the routes](ARM64.md#installer-and-build)).
- **Install and start**: the program and its libraries under `~/.local/share/rs-rearmed`, a launcher script with
  the launch rules of `launch.sh`, a `.desktop` file, the logs, the settings files written by a command.
- **Offline**: the guard's Linux form for a process with mods (on x86-64: `tools/ws8/netguard/netguard_linux.c`,
  linked into the program).
- **Mods**: the `.so` loader. The mods players have need Linux builds from their own projects
  ([for the maintainer](#for-the-maintainer)).
- **The player's pages** ([README.md](README.md), [INSTALL.md](INSTALL.md), written for x86-64) take in arm64:
  requirements, build, where things are, playing.

Done when: the documented commands take a fresh Fedora Asahi Remix from a clone to a song.

### 5. Parity and performance

Each on its own, as wanted: the picture's extras on OpenGL (render scale, MSAA, anisotropic filtering, the overlay
through MangoHud; done on x86-64); measured runs (`tools/perf` reads macOS's process tables today); the optimised
build (ThinLTO and PGO with lld); the fences against the kernel's x86 memory order on Apple silicon; the tests'
rules in `tools/release/scope.py` and both `TESTING.md` pages; the editions' comparison table.

### 6. Learn & Play

Its window on the shell, its audio engine on the audio layer, Direct3D 9 with a window on the OpenGL path, and
about 50 lines of small replacements ([Learn & Play](ARM64.md#learn--play)). Written and built, not run here.

## Open questions

To find out:

1. **Mesa on the Apple GPU**: is there a compatibility profile, and with the ARB programs? Without a compatibility
   profile the stream would need its alpha test and legacy calls rewritten for a core context, a much larger step 2
   (or Zink under it).
2. **The Mac game's files on Asahi**: does `download_depot` work in the Steam that runs there, and where do its
   files land on the host? Else which other route.
3. **128 frames through PipeWire** with a USB interface: clean, or is a direct ALSA device needed? (On x86-64:
   PipeWire gives the game's inputs 128 frames on the Bazzite PC, and songs play with no crackle;
   [X3](#x3-sound-and-the-guitar).)
4. **Which imports a session reaches** (step 0), and whether the two locale calls and the Ethernet address read
   are among them.
5. **The cable's name** as ALSA gives it, against the name the game looks for. (Answered: "Rocksmith USB Guitar
   Adapter", the name the game knows it by; [X3](#x3-sound-and-the-guitar).)
6. **x86-64**: can LLVM's Mach-O linker make the test programs with no macOS SDK; how fast is the translated game
   there against the original. (Answered on Bazzite, 2026-11-28: 0x100000000 is free in a Linux process, and
   memory may be made executable.)
15. **A throw through the game's code** on Linux: the unwind tables are registered, and 212 of the 3,487
    initializers have no frame description there. Whether any function that an exception passes has none (Apple's
    linker keeps a compact form of its own beside DWARF) is for the first throwing path to show: the game's file
    reading throws and catches inside Crypto++.
14. **Who can download the Mac depot.** The game on Steam is one app with a Windows and a Mac depot, and an
    account that has it for the Mac has both; whether every account that bought it for Windows does is for the
    console to say (`missing license for depot`). Learn & Play's license has no Mac download
    ([Windows install](../windows/INSTALL.md)), so its owners are not served by this port.

To decide:

7. **Which host first.** Proposed: x86-64 ([above](#two-hosts-one-order)). (Decided 2026-11-28: x86-64.)
8. **On x86-64, patches or translation** for the fixes and mods ([X5](#x5-fixes-and-mods)). (Decided: patches.)
9. **Where the Linux code lives.** Upstream's iPhone port has a folder of its own (`ios/app`, `ios/compat`) and
   compiled-out changes in the shared code. The same here: `linux/` for the build, the loader, the shell and the
   Darwin layer. (So it is, with the docs in `docs/linux`.)
10. **SDL 3, or Wayland and EGL by hand**, for the shell. SDL 3 is proposed: it is the smaller shell and brings X11.
    (Decided on x86-64: SDL 3, `src/shell.c`.)
11. **PipeWire's own API or its JACK face** for the audio layer. (Decided on x86-64: PipeWire's own API,
    `src/audio_pipewire.c`, with JACK a backend of its own beside it, `src/audio_jack.c`.)
12. **Whether the Mac edition takes any of it**: the three native functions in the place of the engine's
    Objective-C, and the game's socket imports refused at the import as Learn & Play's are, would each work on the
    Mac as well. AGENTS.md asks that the editions stay alike; that is the maintainer's call.
13. **Whether upstream wants a Linux port**, and when to ask. Until then the branch keeps its changes to shared
    code small and compiled out on the Mac.

## Log

- **2026-11-26.** Branch `port/linux-arm64` from 1.20.0. Read the docs and the sources; wrote `import_census.py`
  with its test and ran it on the pinned image (597 called imports, 84 data, as the thunk report has them);
  classed every import (`darwin-imports.tsv`) from the names, the sources and the call sites in a 1.20.0 build's
  generated C; checked the generated C for arm64 Linux (243 parts, no diagnostics); wrote the findings and this
  plan. Next: step 0's counting switch.
- **2026-11-26, x86-64.** Branch `port/linux-x86_64` on top of the arm64 one. Checked the generated C for x86-64
  Linux (243 parts, no diagnostics, through the runtime's per-lane helpers); read the image's load commands and
  counted its instructions (no system call, segment register or AVX; 4 KB segments; DWARF unwind tables); read the
  harness's loader; counted the edits and mid points by form and the overrides by purpose. Wrote `X86-64.md` (now
  [DESIGN.md](DESIGN.md)) and the x86-64 steps here. Next, if x86-64 goes first: X1's loader and the layer's
  first cut, with a script to run it.
- **2026-11-28.** A Linux build was asked for (issue 18: Bazzite, an AppImage), so x86-64 goes first. Wrote
  `first_run.py` and its test: the image mapped, bound and its initializers run in a Python process, each import
  counted; and `--machine`, the report of what the plan asks of a machine. Run on a Mac in an Intel process:
  3,487 of 3,487 initializers, 16 imports called (11 `same`, 5 with stand-ins); with Linux's rule on the Mac's
  libraries the same; an import with no answer stops it by name. The rune table the script makes for
  `_DefaultRuneLocale` equals macOS's own for all 256 characters, and macOS gives 15 and 47 as the priority range
  of every policy. Next: X0 on a Bazzite machine.
- **2026-11-28, X0 on Bazzite.** A PC with Bazzite 45 (KDE, Wayland; AMD Renoir graphics). With the decrypted image
  copied from the Mac: `import_census.py --check` agrees, `first_run.py` runs 3,487 of 3,487 initializers with the
  same 16 imports and counts as on the Mac, and both tests pass there (the three that need an x86-64 process
  included). The machine's report is in [X0](#x0-the-first-run-with-nothing-built): the address free, a
  compatibility context with all six extensions, PipeWire at 48 kHz. The report's OpenGL question had a mistake
  this run found: asked for no surface type, EGL looks for a window config, which a surfaceless display has not;
  it now asks for none. Not yet tried: `download_depot` in Steam on Linux. Next: X1's loader.
- **2026-11-28, X1.** The loader in C (`linux/src`), the Darwin layer's first cut (`linux/darwin`), a `Makefile`
  and `test_loader.py`, built and run on the Bazzite PC: 3,487 of 3,487 initializers, the 16 imports and counts
  of the first run, the image's unwind tables registered. Two things the run corrected: the decrypted image's
  `__LINKEDIT` ends where its bytes do, not on a page, so the mapping is rounded up; and Darwin's `_RuneLocale`
  is 3,208 bytes (checked against the Mac's own header). The operators new and delete are bound by the ordinary
  table though the image calls them, so a call's pointer is told by its section. Next: X2, which needs the
  game's files on the machine.
- **2026-11-28, the game's start.** The Mac depot downloaded by Steam on the Bazzite PC (`download_depot`; the
  folder is under `steamrt64`, which `first_run.py --machine` now finds; its paths no longer carry the account's
  name where the home folder is a link). Decrypted there: the same image as the Mac's. The layer grew from 9
  functions to 84 in one batch, led by a survey run, and `GameBootstrap` then ran whole on the first try with
  them, once paths were found in any letter case. `GameFrame` stops at the Steam library. Next: the Steam shim.
- **2026-11-28, the Steam library.** `shims/steam` built for Linux from its own sources (`linux/compat` for four
  macOS functions; one Linux branch in `shim.cpp`). Its tests pass on Bazzite. The game's first frames then
  initialize Steam and go on to the display's modes, the audio devices and Cg.
- **2026-11-28, CoreFoundation and the display.** `dw_cf.c` and `dw_display.c`, with their tests. What the first
  frames still ask for and do not get: CoreAudio's devices (two calls) and Cg.
- **2026-11-28, a picture.** A distrobox on the Bazzite PC for the headers. The renderer's libraries and the Cg
  library built from their sources over `libRSSystemGL.so`, their tests passing on the PC's GPU; the shell on
  SDL 3 over the Mac shell's C half and the seam; the audio layer silent. The game then drew its intro and its
  title screen. Two things the runs found: the game asks `pthread_mach_thread_np` for a thread it has not made
  (no port, not a fault), and the renderer needs `__invert_f4`.
- **2026-11-28, the first menu.** Keys from a script; the `online` override module from its own sources with a
  jump at each of its nine functions; the runtime's headers used as they are (the shadow copies in
  `linux/direct` of the step before are gone). Enter on the title screen opens the profiles' menu.
- **2026-11-28, sound.** A profile made by script, and the menus after it. Threads get a stack of 1 MB at the
  least. The graph's sound to PipeWire, which grants the 256 frames asked for.
- **2026-11-28, the cable, videos, the FFT.** With a Real Tone Cable plugged into the Bazzite PC: PipeWire's
  capture devices as the game's inputs, the Bink library over FFmpeg built for Linux, and vDSP's FFT. The
  scripted new-player flow reaches the calibration screen with its video playing and its meter live; 9,900
  frames without a fault. The loader then answers 583 imports, and the 98 left are the stubs.
- **2026-11-28, played.** A player calibrated with the cable on the Bazzite PC: notes are detected. The cable
  was too sensitive and calibration ended with the game's notice of a sudden change: the input's level was not
  applied. It is now (the cable's hardware control; a gain for other inputs). For a first song, the account's
  purchased DLC was copied into the game's `dlc` folder with the list of the DLC it owns in
  `.rearmed/steam_shim.ini`, as the Mac install records it; the Steam library then reports them owned. Getting
  DLC through Steam on Linux is the install's work (X4).
- **2026-11-28, a song, and the first fixes.** The player calibrated again (no notice this time) and played a
  song through headphones: no crackle, the notes detected, the latency at least as good as on Windows by his
  ear. Then hook points in the patch engine, and the fixes module compiled as it is: the intro is skipped.
- **2026-11-28, mid points.** The 13 mid points of the built-in fixes, through the runtime's `rc_mid.c`; the
  table of where a jump can be written, from the recompiler's disassembler. One fault on the way: a
  continuation inside the bytes a jump covers, now sent to the moved copy. The whole fixes module runs.
- **2026-11-28, the setup.** `install/rs_install.py`: the Mac's install tools with Linux's answers. On the
  Bazzite PC a full setup into a test folder: the game found in Steam's download, 187 DLC fetched through the
  running Steam, the copy cloned, the image decrypted, and the game started from that folder to its profile
  screen. (The real folder waits: a game was running, and the setup refuses then.)
- **2026-11-28, a crash in the display settings.** The player opened Visual Settings and the game stopped: the
  fixes' input handlers for those screens hand the game's own handler its eight arguments, and a call into the
  game passed six (`src/direct.c`). Arguments past the sixth now go on the stack, as the convention has them, and
  the runtime's general form (`rc_call_guest_regs`) is there too; `test/call_test.c` checks up to twelve, both
  kinds, the results and the stack's alignment. Checked in the game with scripted keys: both screens open, and
  their rows move and change.
- **2026-11-28, the AppImage.** The packaged build, and the player's first run of it on the Bazzite PC: the
  setup into the real folder (the game found, 312 files cloned, the image decrypted; the DLC had come in the
  test before), then the game.
- **2026-11-28, the title logo.** `tools/loadscreen/logo.py` and `tag.png`; made in the player's copy on the
  Bazzite PC by a refresh, and the title screen shows it.
- **2026-11-28, the installer's window.** `install/rs_gui.py` and `rs_settings.py`; on the Bazzite PC, under a
  display of its own, the window ran an install into a test folder to "RS Re-ARMed is installed", and the
  settings page shows the Mac's switches. `RS_AUDIO_FRAMES` in the audio layer.
- **2026-11-28, the window's switches.** The shell follows the engine's window mode, as the Mac's does (the
  game's Windowed Mode setting; F11 and Alt+Enter turn it over; `RS_FULLSCREEN` forces it), keeps a window to
  16:9 with `RS_WINDOW_ANY_SHAPE=0`, starts frames on its own clock with `RS_FPS`, and hides a resting pointer.
  A frame a refresh is now the display's own rate where the swap does not hold it, not 60: a 144 Hz screen was
  held to 60. `RS_GL_MTENGINE=1` is Mesa's multithreaded OpenGL (`mesa_glthread`), in the place of Apple's.
  Checked without a display for the pacing (600 frames: 20 s at 30, 10 s at the default) and on a virtual X
  display with a window manager for the mode (1600 x 900 full screen, 1280 x 720 as a window).
- **2026-11-28, Adv Display Settings on Linux.** The game's own four rows and three of ours: Frame Rate, Any
  Window Shape, Multithreaded GL Engine. The renderer's choice and Metal's eight rows are not in the Linux list
  (`cache_overlay.py` LINUX_MENU_OPTIONS for the menu's definition; `menu_options_common.c` for the fixes'
  half). A start with a newer program makes the copy's menu overlay again (its tool's hash is kept beside it),
  where the Mac's installer would have. Candidates for rows of their own later, each needing work in the
  renderer's OpenGL backend: anti-aliasing, texture filtering, a render scale.
- **2026-11-28, the guitar input.** The Mac app's policy file (`shims/coreaudio/rs_audio_input.c`) is compiled
  as it is, with `compat`'s CoreAudio names, and the audio layer shows the game its entries: the cable, each
  channel of an interface as an input of one channel ("HX Stomp channel 5"), the rest, ten in all; a device
  whose channel `guitar-input.ini` or `RS_AUDIO_INPUT_CHANNEL` names is one entry of that channel; a gain from
  the same settings; samples kept within -1 and 1. The level of an input that is not the cable is the Mac's rule
  now: a gain of ours that counts once calibration has run with it (`input-level-calibrated` in the home
  folder), and `RS_AUDIO_INPUT_LEVEL=0` leaves it out. An interface is a USB device that plays as well as
  records (PipeWire's sinks tell); a USB microphone is not one. Checked in the layer's test with a made-up
  interface of eight channels; **not yet with a real interface**. `RS_AUDIO_INPUT_TRIM` (the game's own queue
  of input buffers, a hook in the game's code) is not in.
- **2026-11-28, the audio module's game half.** `overrides/src/audio_in.c` and `audio_ring.c` compiled as they
  are (two more functions replaced, a hook on the sound engine's start): the input queue is read without its
  stale buffers (`RS_AUDIO_INPUT_TRIM`), and at the game's audio setting 1 the engine keeps two refills while the
  output's ring has one. The output's buffer is capped at half that ring, as the Mac's module caps it: 128
  frames at setting 1, 256 at the default 4 (seen in a run without sound). The module's third function, the
  engine thread's real-time policy in the device's workgroup, is macOS's; a real-time engine thread here would
  go through PipeWire's own way to one.
- **2026-11-28, mods load.** The Mac app's loader (`runtime/rc_mods.c`, with `.so` for `.dylib` here) runs
  between the hook points and the mid points: a mod's constructor asks for its hooks with the image mapped, and
  the mid points are written for the ones that have a hook by then. The program is linked to offer its functions
  to what it loads. The files a mod serves (`runtime/rc_file.c`, with glibc's `fopencookie` for `funopen` and
  Linux's structure fields) are behind the layer's nine file functions, the same nine the Mac's thunks send
  there; `RS_FILE_LOG=1` logs what is served. A test mod (`test/mods/test_mod.c`) is loaded from the mods
  folder, its hook runs around the game's frame, its provider is asked for the game's files and adds a name to
  the dlc folder's listing. Not in: edit groups (`rc_edit_enable`), refused with a log line for now. On this host an
  edit is bytes to change in the loaded code. Of the game's 620 (618 Seven-String's, 2 Plain Packages'): 470
  change bytes in place or fit their range; 70 are longer and their range holds a jump to a detour; 80 are
  longer in a range under five bytes, so the detour takes the next instructions too (5 of those run into
  another edit's range, to be made one detour); 3 lie under a mid point's jump (in-place ones, to be applied
  before the mid points are written). No branch lands inside any of the ranges. With the 5 mid points a jump
  cannot be written at ([patch-sites.tsv](../../linux/patch-sites.tsv), all Seven-String's), that is the work
  Seven-String needs here; Plain Packages needs its two edits.
- **2026-11-28, edit groups and the last five mid points.** `rc_edit_enable` writes a group into the game's code
  (`src/patch.c`), and a mid point where no jump can be written has a breakpoint. `check_patch_sites.py` now reads
  each function with the recompiler's own discovery and makes `patch-edits.tsv` beside `patch-sites.tsv`;
  `gen_edits.py` makes the build's table from `edits.map` and it. On the PC: all 620 edits written with a test mod
  that switches both groups on, the program's reading of the 150 longer ones agreeing with the table's; all 136 mid
  points hooked by a function that changes nothing (five by a breakpoint) and the game starting as it does
  without; and the forms one by one on code of the test's own (`test/patch_test.c`, in `make check`). What is
  left for a mod of `rearmed-mods` is its own build: a `.so` from its sources, and whatever of macOS it uses.
- **2026-11-28, the overlay API.** A mod draws over the game's frame through `shims/include/rs_overlay.h`, which
  the Mac shell's `rsp_overlay.c` implements on OpenGL with only calls the game makes too. It is compiled into the
  program as it is (two Apple names of calls mapped to the standard ones) and run by `src/shell.c` after the
  game's frame, before the frame is shown or saved. The test mod draws a square and an image and reads the frame
  back: the colours it drew, in the saved picture as well. Not there: the render API (`rs_render.h`), which is the
  Metal renderer's on the Mac; a mod finds it absent, as on the Mac's OpenGL renderer.
- **2026-11-28, rearmed-mods on Linux, and 1.21.0.** The mods library builds from its own sources as
  `rearmed-mods.so` (its repository's `linux/`: AES and SHA-256 for CommonCrypto, Mach's memory calls, the
  overlay's text with FreeType). Everything it asks of the program was there but the overlay API (above) and one
  thing a translated build has for nothing: **the image is writable**. The fixes and the mods change constants
  among the code's (`__TEXT`'s `__const`), which on the Mac is data like the rest of the image; the loader now
  maps every segment writable as well as what the file asks. The port was merged up to upstream 1.21.0, which
  rearmed-mods 0.20.0 is made for (new mid points, the edit groups `seven_line`, more names): the tables made
  again (186 sites, the same five by a breakpoint; 153 longer edits). On the PC, with Seven-String Guitar and
  Plain Packages on: 623 edits written, 165 mid points hooked, and the game through the title, the profiles and
  the main menu into Learn a Song's list, where with the edits and no mod it stopped at the first guitar. A
  volume key reaches the volume mod, which reads the game's mixer and draws its line of text over the frame. A
  fault outside the game's code is reported with its library and function now. Not there: the mods written
  against a Mac framework (Sunlight, Secondary Monitor, Override Input Volume), the ones that need the Metal
  renderer's render API (note and highway colours), the helpers that are Mac programs (Song Stems, Tone Host),
  and the mods' settings app.
- **2026-11-28, the Pro Audio profile and a lean input queue.** `latency_test.py --interface` sends clicks
  through the same cable loop, the game hearing the loop's left channel and its left output muted, so that each
  start of the game can be measured without a player. Clicks read about 2 ms more than plucks (a click's edge is
  sharp; a pluck's is not), so the figures below are a little above the ones further down. Each is a separate
  start of the game:

  | Linux, audio engine setting 1, PipeWire at 128 frames | from the interface's input to its output |
  |---|---|
  | the interface's default profile | 27.1, 28.2, 29.0, 29.0, 30.2 ms |
  | the default profile, `RS_AUDIO_INPUT_LEAN=1` | 26.1 ms, three starts of three |
  | the Pro Audio profile | 25.4 ms, five starts of five |
  | the Pro Audio profile, `RS_AUDIO_INPUT_LEAN=1` | **22.7 ms**, eight starts of eight |

  On the default profile PipeWire drives the interface's input and output as two devices, each on its own timer,
  and where the two fall against each other is set again at each start: the 23.8 ms below was a good start of
  that lottery. On Pro Audio the two share one clock, so every start is the same; one pluck run for each profile
  could not show it. The lean queue keeps no spare slot of guitar input (2.7 ms), and waits up to 0.8 ms for a
  buffer due in that time; without the wait it read the queue empty hundreds of times a start. A
  64-frame output buffer (`RS_AUDIO_FRAMES=64`) took nothing more off on Pro Audio. A player's three quarters of
  an hour of songs on Pro Audio with the lean queue: no empty reads in the queue's log, nothing heard.
- **2026-11-28, the latency a player hears, with a cable, on both systems.** `tools/latency/loop_test.py`: a cable
  from an output of the interface to a spare input, the guitar on another input, and the interface records the
  pluck beside the game's sound through one converter. The same mixer (a 12-channel USB one), the same cable, the
  game in its Tone Designer, audio engine setting 1:

  | | from the string to the game's sound |
  |---|---|
  | The Mac edition (Apple silicon, macOS) | 22.9 ms (22.0 to 24.1 of ten plucks); 38 ms at setting 4 |
  | Linux (Bazzite, PipeWire at 128 frames, the interface's default profile) | 23.8 ms (23.1 to 26.0 of eleven) |
  | Linux, the interface's Pro Audio profile | 23.3 ms (21.9 to 25.0 of nine) |

  The two are within a millisecond (but see the entry above on the default profile), and the estimate below (15.6 ms through the game and 8 by PipeWire's figures)
  was right. The first Linux run said 35.7 ms, and the 12 more were not the port's: the USB audio driver still
  had a switch set from finding out why this mixer was silent (`quirk_flags`, PLAYBACK_FIRST, which has the driver
  send its whole queue of output packets ahead of the sound: up to 12 ms that stays in front of everything). A
  click sent round the cable through a bare PipeWire link showed it (22.9 ms a trip at 128 frames with the
  switch, 13.9 without), and a restart cleared it. Worth knowing for anyone who tries that switch on a device
  with implicit feedback.
- **2026-11-28, the latency measured.** `latency_test.py` runs a second, windowless copy of the game on a copy of
  the player's folder, between two made-up PipeWire devices (a loopback pair as its input, a null sink as its
  output), takes it into the Tone Designer with scripted keys, plays clicks into the input and records what the
  game hears beside what it plays on one clock. On the PC, at audio engine setting 1 (the output 128 frames a
  call, the ring 256) and PipeWire at 128 frames: **15.6 ms** from the input to the output, the same for every
  click (15.6 to 15.8 of twelve, three runs). PipeWire's own figures for the interface (a buffer and 64 frames
  each way) add 8 ms: 23.6 ms, and the converters and USB besides, which nothing in the machine can see. No
  layer between the game and the sound system is in that: the game's CoreAudio calls are PipeWire streams. Two
  switches came with it, for a test's devices: `RS_AUDIO_ONLY_INPUT` (the one input listed) and
  `RS_AUDIO_OUTPUT_NODE` (the output's node; PipeWire's `PIPEWIRE_NODE` sends the inputs' streams there too,
  which had the game hearing itself). Not tried: smaller buffers than 128, and the same measure on the Mac.
- **2026-11-28, the AppImage on an old base.** `install/container-build.sh` builds the packaged edition in a
  container of Ubuntu 22.04 (`install/Containerfile`: gcc 11, glibc 2.35, PipeWire 0.3.48's headers, SDL 3.4.20
  from its source with Wayland and X11). The result asks for glibc 2.35 at most, and for the C++ library of gcc
  11. What the old system showed: PipeWire's buffer had no `requested` field yet (read by its place now, where
  the library that runs has it); and glibc's `exp10` was not exact before 2.39, so `__exp10` is `pow(10, x)`, as
  Apple's compiler means it (the layer's test caught 10 to the 3rd a hair off a thousand). The build's tests
  pass in the container, the setup's on its Python 3.10; on the Bazzite host the AppImage's `status` runs, and
  the program from that build goes through the menus into the Tone Designer with the same 15.6 ms from input to
  output. Not tried: a desktop that old with a display and a graphics driver (a container has neither).
- **2026-11-28, a real interface.** A mixer with a 12-channel USB input (TC-Helicon Blender) on the Bazzite PC:
  the game lists "Blender channel 1" to "channel 10" and opens them, 128 frames each. An input may have up to 32
  channels now (it was eight; the layer's buffer for what the game hears is the entry's own, not a thread's).
  The device itself needed help below the game: it sends no audio until it is sent the standard request that
  sets its sampling frequency, which Linux's USB audio driver leaves out for a device that already reports the
  rate; found with the kernel's USB monitor and by asking the device directly. That is the system's to fix (a
  request at plug-in, or a quirk in the kernel's driver), not the port's.
- **2026-11-29, inputs that come and go.** The game asks to be told when the system's device list changes and
  reads it again then; the layer took the request and never answered. Now the PipeWire backend counts the audio
  nodes that appear and go (a registry listener of its own), a watcher in the layer looks at that count while
  the game listens, counts the entries again, and calls the game's listener when the list is another. An entry
  whose device went while it was open has its capture ended, and a capture is not moved to another device.
  In the layer's test: a made-up interface pulled out while its input runs. With PipeWire: a virtual input made
  to appear while the game ran, and the game was told. Not tried by hand: a cable plugged in and pulled out.
- **2026-11-29, the engine thread real-time.** The audio module's third function, the sound engine's thread,
  which the Mac runs real-time in the output device's workgroup: here the layer calls the audio backend as that
  thread starts (`dw_thread_special`), and the backend asks for round robin at 20 as PipeWire's own threads have
  it: the scheduler itself where the user's limits allow, else the desktop's portal, else RTKit, over D-Bus with
  the system's own library (PipeWire's helper for this serves only threads it made). `RS_AUDIO_RT=0`: an
  ordinary thread, as the original. Seen granted where PipeWire's own threads are; in a session RTKit turns
  away (a remote login) both stay ordinary. To do: the game's ten inputs are ten PipeWire loops, each with a
  real-time thread of its own, of the 25 RTKit gives a user; one loop for all streams would do.
- **2026-11-28 and 29, the three mods of a Mac framework, and a colour grade.** Override Input Volume runs the
  Mac's source as it is: its Core Audio calls reach the program's own layer (exported as `dw_AudioObject…`), so
  it sees the inputs by the game's names and sets the level the game's calibration sets. Secondary Monitor moves
  SDL's window: full screen goes to the chosen screen, a window moves there on X11 (Wayland places windows
  itself). Sunlight hands its colour cube to the shell, which grades the shown frame after the overlay
  (`src/picture_grade.c`, `rs_picture_grade`: the frame copied to a texture and drawn back through a 3D one, the
  game's state written back; the overlay's own OpenGL keeps to the game's calls, for the Mac's Metal core, and a
  3D texture is not one of them). Checked in the game on a copy of the player's folder: the input kept at 40%, full
  screen sent to the screen at 0, 0, the main menu lifted by Sunlight's bright and back as it was with its key.
- **2026-11-29, the installer.** Its window follows the Mac installer's look (see [X4](#x4-install-and-play));
  `rs_gui.py` asks for GTK 3's Gdk itself, as PyGObject 3.58 otherwise loads Gdk 4 first when the window is
  started on its own. The account a copy plays as comes from `loginusers.vdf` where Steam for Linux has nothing
  else, and the setup says plainly that Steam is not asked about the first Rocksmith's DLC on Linux.
- **2026-11-29, exclusive mode.** As the Windows game's ExclusiveMode: with `RS_AUDIO_EXCLUSIVE=1` (the installer's
  Exclusive mode) or `ExclusiveMode=1` in Rocksmith.ini, the sound cards the game uses are opened through ALSA for
  it alone (`src/audio_exclusive.c`), taken from WirePlumber by the D-Bus device reservation and given back when the
  game ends. The output's period is the game's frames, two of them in the card's buffer. Measured through the
  12-channel mixer and its cable loop (`latency_test.py --exclusive`: the game's backend clicks and records, the card
  being the game's): at 64 frames 22.0 to 25.3 ms over four starts, as through PipeWire on the Pro Audio profile
  (20.0 to 22.7); at 128 frames 28.0 to 29.7, two whole periods in the card where PipeWire keeps about one. So on
  Linux exclusive mode is the Windows game's feature, not a quicker path than Pro Audio; it may be one where the
  desktop puts more in the way (SteamOS's loopback devices, a default profile's separate clocks). Tried and left out:
  periods of half the game's buffer (the output ran dry all along), and the card's input read on the output's
  thread, as JACK does (the delay then varied from click to click).
- **2026-11-29, supersampling.** The render scale goes up to 200% on Linux too, as on the Mac (the shared
  `rsp_scale.h`, merged from the Mac's change): above 100% the game's framebuffer 0 is a texture of ours at the
  render size with a depth and stencil buffer (`gl/picture_gl.c`: `rs_system_gl_screen`, bound wherever the game
  binds 0, the game told 0 when it asks), and the shell scales it down to the window before the overlay
  (`src/upscale.c`, the Mac's `rsm_downscale_fs` in GLSL: each pixel the mean of its footprint in linear light). The
  shell's passes, the mods' overlay and the colour grade draw to the window itself, the texture held back while
  they do (`rs_system_gl_screen_hold`). MSAA's twins follow the render size. On the Bazzite PC's Radeon (Ryzen 5
  PRO 4650GE), 1920 x 1080, the Tone Designer at 60 frames a second: the GPU busy 36% at 100%, 72% at 150% (2880 x
  1620) and 99% at 200% (3840 x 2160); its pictures show the edges' steps gone at 150% and the fine textures kept.
  `test_loader.py`'s picture tests pass at 200% and 50%, the test mod's overlay read back from the window.
- **2026-11-29, sharpening.** `RS_METAL_SHARPEN` (the installer's Sharpening, and its row in Adv Display
  Settings, at once through `rsp_live_switch`): the shown frame sharpened after any scaling and before the overlay
  (`src/upscale.c`, the Mac's `rsm_sharpen_fs` in GLSL: each pixel moved away from its four neighbours' mean by the
  percent / 200, kept within their range). At 100% on the Bazzite PC, 1080p: 6 points more of the GPU's time, the
  edges and lettering visibly harder.
- **2026-11-29, full resolution.** `RS_METAL_RETINA=1` (the Mac's Full Retina; the installer's and Adv Display
  Settings' Full Resolution, from the next start): on a desktop scaled above 100% the window asks for every pixel of
  the screen (SDL's high pixel density), the game is told the window's size in pixels, and the pointer's points are
  turned into them. Off, as before: the desktop enlarges the game's points. The upscaling row stays the render
  scale's alone. Checked on a virtual KWin screen at 200% (its own settings folder): a 1280 x 720 window drew at
  1280 x 674 off and 2560 x 1348 on. Not yet checked: the pointer on a real scaled desktop.
- **2026-11-29, every sound system.** A desktop on PulseAudio had a silent game with no inputs (the program was linked
  to PipeWire and found no daemon). Now each sound server's backend is a module beside the program
  (`libRSAudioPipeWire.so`, `libRSAudioJack.so`, `libRSAudioPulse.so`, each linked to its server's library alone), and
  `src/audio_select.c` takes the installer's Sound system (`RS_AUDIO_BACKEND`), else the first that answers of
  PipeWire (only where it has sound), JACK (at 48,000 Hz) and PulseAudio, else ALSA itself, the cards opened as
  exclusive mode opens them with ALSA's own device list. On the Bazzite PC, the latency test's made-up devices at 64
  frames: PipeWire 15.6 ms; PulseAudio (PipeWire's service) 31.6 ms, with the input queue's room for its 256-frame
  fragments (no empty reads); JACK (PipeWire's JACK library) and ALSA ran the game with sound and inputs. Not yet run
  on a PulseAudio daemon or a jackd server: the first is a player's Arch PC.
- **2026-11-30, a Steam Deck.** SteamOS 3.9 (PipeWire 1.6.8, clock.min-quantum 256, a loopback in front of every
  input, and no Pro Audio profile for a 12-channel USB mixer) with the mixer and a loop cable: 37.5 ms as SteamOS
  ships, 33.9 to 36.2 without the loopback, 29.2 at a minimum quantum of 128, 26.5 at 64; exclusive mode 30.2 at 128
  frames and 24.5 at 64. Found there: the device watch and the game listed the inputs at once and PipeWire crashed in
  its listing (the listings take turns now); `latency_test.py` needs the copy's profile in Direct Connect
  (`InputMode` 3, `DirectConnectDefaultInput` the device's name), as its made-up and named devices are no cable.
- **2026-12-01, exclusive mode on the Deck and on PulseAudio.** The game's end could hang in D-Bus (a blocking
  release of the card's name while the answering thread read the same connection): the two take turns now. The
  mixer's input, whose buffer the kernel ties to its output's (implicit feedback), overran with two periods: the
  output now has eight periods' room and keeps two queued (27.9 ms at 128 frames, no dropout in the test), and one
  more after a dropout. On an Arch desktop with a PulseAudio daemon: its record stream refused twelve channels
  without a channel map, and exclusive mode played on the computer's own card (an interface must be a USB card now).
  A newer Steam there keeps its app info in `appcache/appinfo/appinfo_00.vdf` to `_ff.vdf` (version 0x2a), and the
  setup found no DLC until it read them. The log has the guitar's loudest sample each second and each dropout's
  time. Seen, not yet understood: a blank second before the main menu's room, a cabinet texture missing on the Deck
  and the Arch desktop, and once a crash of the Deck's PipeWire daemon.
- **2026-12-08, upstream 1.22.0, and what a release asks for.** Merged 1.22.0 (13 new hook and mid points, each
  found and patched). The network guard is in the program now (`tools/ws8/netguard/netguard_linux.c`, the Mac's
  rules from `netguard_rules.h`): its `connect`, name lookups and `system` win over the C library's for every mod,
  and it logs to `logs/netguard.log` as the Mac's does; `make check` has a mod-like library try what the Mac's test
  tries (14 refusals). The logs are written on every run, the run before kept; the AppImage carries FFmpeg's licence
  and its build leaves FFmpeg's source beside it; an account Steam won't give the Mac depot is told that Learn &
  Play can't be used yet. Each frame now starts black, as the game's own drawView starts it on the Mac (a clear
  through the renderer's library before the game's frame, after supersampling's start). Tried against the blank
  second before the main menu's room: offscreen, with and without the clear, every fifth frame from the start to
  the room shows none (the profile's loading panel goes straight into the room's fade), so it is not shown fixed;
  it may want a real display, where the profile's settings could change the window as they load. What the clear
  did change offscreen: a frame drawn smaller than the window (a scripted `--size`) no longer has the buffer's old
  contents around it.
- **2026-12-08, the song list against the Mac's.** The Bazzite PC's copy and the Mac's have the same 1,987 archives
  (names and sizes), an identical `songs.psarc`, and the same three of the first Rocksmith's DLC owned
  (`RS_STEAM_OWNED`). Their `RS_STEAM_DLC` differ (220 AppIDs against 188, the Mac's all in the PC's), which changes
  nothing shown: during a mount the built-in CDLC signature skip has every archive of `dlc/` count as owned, whatever
  AppID it carries. The AppImage of this branch, offscreen, mounted the 1,987 and listed 2,089: 62 of the game's own
  songs, 52 of the first Rocksmith, the 3 of its DLC owned, 1,301 from archives without the custom song toolkit's
  mark (official DLC), 668 from archives with it, and 3 keys that both kinds give. The Mac listed 2,090: the same
  keys and one more, Nine Inch Nails' HYPERPOWER!, a custom song. Its one arrangement, a Lead, has the ID of another
  custom song's Lead (the same band's Only, which also has a Bass). The game keeps one arrangement an ID: of two
  archives that give it, the one later in the folder's listing keeps it (the DLC install step takes the list from its
  end, so that one is mounted first). The listing is the host's, unsorted (`rc_file_readdir`, `dw_readdir`): APFS's
  on the Mac, where Only comes first, and on the PC the order the files were written in, where HYPERPOWER! comes
  first. Recomputed from every archive's manifests, the shared IDs account for the whole difference. They also hide
  one song on both, Linkin Park's Given Up, whose two arrangements share their IDs with Somewhere I Belong's. And two
  custom songs give the same song key (TheDownwardSpiral: Hurt and March of the Pigs), so one of them is listed:
  Hurt on the PC, March of the Pigs on the Steam Deck. As far as the code shows this is not a port bug: the port hands
  the game the folder's names in the host's order, and what is kept is the game's own doing (not checked with the
  original game under Rosetta, nor in Learn & Play). New IDs for one song of a pair should end the clash (not tried).
  Known issues in INSTALL.md. The Steam Deck, given the same 1,987 archives, mounted them all and listed 2,088: one of
  the game's own songs fewer (Sabaka's Monochromic). Its own copy of the profile, last written on 2026-12-02, doesn't
  show that song. With a copy of the PC's profile it listed the PC's 2,089, the same keys from the same sources.
- **2026-12-08, vDSP's FFT by PFFFT** (not released). The layer's `vDSP_fft_zop` was a plain radix-2 transform in C;
  it is now PFFFT's (Julien Pommier's, FFTPACK's licence, `linux/third_party/pffft` as it is, its notice in
  THIRD_PARTY_NOTICES.md, which the AppImage carries), not FFTW, whose GPL the project's MIT licence can't take.
  Measured alone, a call with its copies is 5 to 6 times as fast: 8,192 points in 22.6 us on the Bazzite PC and
  42.0 us on the Steam Deck, against 136.9 and 238.2 ([PERFORMANCE.md](PERFORMANCE.md#where-the-cpu-goes)). The
  layer test checks it against a DFT in doubles, forward and inverse, with a stride and the output over the input,
  and the radix-2 path below 16 points the same way (which, as the old code was, did not allow the output over the
  input: fixed). One PFFFT setup a size serves the run, as the game makes new vDSP setups for each song and destroys
  none. In the game (offscreen, a copy of the PC's home, no mods): at the tuner, a 110 Hz tone into a made-up input
  named as the Real Tone Cable gave `vDSP_fft_zop: 4096 points, by PFFFT` and "Loosen the String!" on the low E at
  +507 cents, as the radix-2 build gave on the same run ([TESTING.md](TESTING.md#unattended-runs)). Not played with
  a guitar yet. The Mac edition has Apple's Accelerate and Learn & Play an FFT of its own, so neither has a
  counterpart.
- **2026-12-08, vForce by libmvec** (not released). The game calls vForce's `vcosf` and `vpowf` tens of thousands of
  times a second at the tuner (13.9 and 3.6 million calls in 6,000 frames); the layer did each as four calls of
  `cosf` and `powf`. They are glibc's vector functions now (libmvec, a part of glibc on x86-64): 4 to 5 times and 1.5
  times as fast, within 2 and 0.6 units in the last place of double precision (the layer test holds them to vForce's
  4). The Mac has Accelerate's vForce itself, so there is no counterpart.
- **2026-12-08, zlib-ng and AES-NI** (not released). Two more of the native library swaps. The game's zlib (its own
  zlib 1.2, plain C) is answered by zlib-ng 2.3.3, through the Mac's `zlib` override module, all eight functions;
  built static from its release (checked against its SHA-256, which matches Fedora's record of the same file), its
  names `rs_z_*` and kept out of the program's exported names. Its AES (the game's Crypto++ has no AES-NI) by the
  processor's instructions, through four functions of the Mac's `crypto` module: a new path of
  `shims/game/src/crypto_aes.c`, for x86-64 Linux alone. The new `linux/test/crypto_test.c` runs the shared crypto
  cases and every block of 49 archives through the game's functions and the replacements: 140,848 checks the same.
  Inflating is 1.9 times as fast, AES-CTR 5 and CFB 7. Mounting the library did not change measurably. In the game
  (offscreen, a copy of the PC's home): the tuner read the 110 Hz tone as before (+507 cents), and the song started,
  played and was heard. No mod names these functions (rearmed-mods, RS Companion and rearmed-songbridge checked).
  FFmpeg's x86 assembly, also on the list, was tried and left out: no difference to the Bink decoder
  ([PERFORMANCE.md](PERFORMANCE.md#opportunities-by-expected-payoff)). The Mac's rewrites are these same modules; its
  AES is the reference algorithm, and ARMv8's AES instructions are recorded as open work in its plan.
- **2026-12-08, the engine's render in the output's callback** (not released; a trial, off by default). The engine's
  thread (`ak_lengine_thread`) is Linux's own now, as the Mac's is (`linux/src/audio_glue.c`): as the game has it, and
  with `RS_AUDIO_LOG=1` each five seconds' renders timed. With `RS_AUDIO_ONE_CALLBACK=1` the render is made in the
  output's callback (`dw_audio_before_render`, every backend), so a block is made when it is needed rather than a period
  ahead. Through the game on made-up devices at 128 frames: 15.7 ms to 13.0, and with the lean input queue 13.0 to 10.3,
  a render about 0.1 ms of the 2.67 ms period ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). `latency_test.py
  --cable` names its input as the cable, for a profile on the cable. Through the interface on Pro Audio it took nothing
  off (22.7 ms either way), which was put down to the game's input and output being two streams that PipeWire runs side
  by side; the entry below has the cause, PipeWire's fill of the interface's output, and a period off with a rule. Then
  measured inside the game (`RS_AUDIO_EDGE_TRACE`): what the engine reads had come 0.1 ms before, and the game's share,
  8 to 14 ms, is Wwise's blocks of 256 frames and about one block more of its own, which one refill a voice does not
  change. One PipeWire node for the output and the inputs (`pw_filter`) was tried and taken out: 22.7 ms as before, and
  the desktop's volume for the game lost. What is left at 128 frames is PipeWire's and the interface's
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). The Mac and Learn & Play have the same thread, and have it as open
  work in their plans.
- **2026-12-08, steady latency for USB audio** (not released). The render in the output's callback came out 20.1 ms
  through the Blender in some starts and 22.7 in most, and the streams alone 10.1 or 12.8: in a slow start PipeWire
  keeps a period more queued for the interface's output (the kernel's `delay` for it, 384 to 496 frames against 288 to
  352), which on Pro Audio, where PipeWire drives a card by its interrupts, stays where the start put it. Measured
  inside the game first (a capture of what the engine read and wrote, not kept): the engine holds 366 frames from its
  read of the input to its write of the output in every start, a block of 256 and 110 more, so the variation is not the
  game's. A rule for WirePlumber 0.5 that drives USB nodes by PipeWire's timer with USB's batch handling off
  (`api.alsa.disable-tsched = false`, `api.alsa.disable-batch = true`) put every start at the fast figure: the streams
  alone 10.1 ms in 7 of 7, the game with the render in the callback 20.1 in 5 of 5, on the engine's thread 22.7. The
  timer alone gave 11.5 ms; the card's periods, the callbacks' order and the streams' buffers changed nothing; 64
  frames gave the game 18.7 to 20.1 ms with errors and dropped clicks. The installer's Settings and switches has the
  rule as **Steady latency for USB audio** (`RS_AUDIO_USB_STEADY`, off by default): saved on, it writes the rule to
  `~/.config/wireplumber/wireplumber.conf.d/51-rs-rearmed-usb-audio.conf` and restarts WirePlumber, saved off it takes
  it away, and an older WirePlumber, or none, is said rather than written for (`install/rs_settings.py`,
  `apply_usb_rule`). With the rule in place a start renders in the output's callback, unless `RS_AUDIO_ONE_CALLBACK` is
  set. `latency_test.py --hears PART` has the game hear another input than the interface's channel, such as the Real
  Tone Cable fed from one of the interface's outputs. Through the cable with the rule, put on and taken off by the
  installer's code: 21.0 ms in the callback (2 starts) and 23.0 on the thread, against 23.0 and 23.7 without it; in
  the callback the lean queue held two slots of the cable's sound, the cable being a clock of its own
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). Not tried: the Steam Deck, other interfaces, a played session. The
  Mac and Learn & Play have no PipeWire; nothing to carry over.
- **2026-12-08, the Steam Deck with steady latency** (not released). The Blender and its loop on the Deck, with the
  container's AppImage of 7d6746e run from a copy (`latency_test.py --program`, a home of copies and links: the Deck's
  ext4 has no clones), the lean queue: as SteamOS ships 38.5 ms on the engine's thread and 34.1 in the callback; at a
  minimum quantum of 128, 29.5 and 23.8 to 26.8; with the installer's rule as well, 23.8 and 21.1 to 22.1; with the rule
  at SteamOS's 256, 25.5. Through the Real Tone Cable (`--hears`): 37.9 and 32.5 as SteamOS ships, 24.5 in the callback
  with the rule at 256, 25.5 and 22.2 to 23.2 with it at 128, where the cable's input ran empty for the engine 1 to 8
  times a run in the callback. No dropout, and PipeWire counted no errors on the USB nodes or their loopbacks. The
  Deck's profiles drive the mixer by PipeWire's timer already, so there the rule's part is USB's batch handling, which
  it turns off. The rule was put on and taken off by the installer's code, and the Deck left at SteamOS's minimum
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). The AppImage's build had stopped at RS_AUDIO_EDGE_TRACE's newer
  PipeWire calls, which Ubuntu 22.04 lacks (7d6746e); the checks every change runs use the system's PipeWire, so the
  container's build is the only one to catch that.
- **2026-12-08, the render API on OpenGL** (not released). rearmed-mods' note and highway colours need the render API
  (`shims/include/rs_render.h`), which was the Metal core's alone. It is on the OpenGL path now: `gl/render_gl.c`, in
  `libRSSystemGL.so`, keeps the rules, finds a texture's rule at its upload by the hash of the same bytes the Metal
  core hashes (with the same function, now shared: `shims/opengl/src/rs_hash.h`), and at a draw with that texture bound
  skips the draw or binds a texture of its own with the mod's pixels to that unit, then puts the game's binding back
  ([DESIGN.md](DESIGN.md#renderer)). libRSOpenGL's `rs_render_*` take these on its OpenGL backend, and the program
  offers them to the mods, as the renderer's library is loaded to itself. `check-gl` runs the offscreen test's render
  API cases on OpenGL (82 checks), with what the API must leave as it was: the binding, the active unit, the
  pixel-store state and the unpack buffer, which Mesa's `glPopClientAttrib` does not put back. In the game
  ([TESTING.md](TESTING.md#unattended-runs)) all five of rearmed-mods' palettes were found by their Mac hashes, and
  the pictures show the test mod's turning notes and rearmed-mods' note and highway colours. The first run had the
  test mod's colours on the full-screen background as well: the Cg library's OpenGL calls went to the system's
  `libOpenGL` (the program has it for the overlay, and the program's libraries are searched before a library's own),
  passing the renderer by, so its record of what was bound to each unit was stale and the swap put the wrong texture
  back. The Cg library is now loaded with its own libraries first (`RTLD_DEEPBIND`, `src/imports.c`), and its calls
  reach the renderer as on the Mac; the renderer's record of the program in use and `RS_GL_CHECK`'s checks had missed
  them too. Not checked: the gutters' colour, which no draw of the run used, and Mesa's `glthread`. The Mac's OpenGL
  renderer still has no render API; the same rules would go in front of Apple's OpenGL ([its plan](../mac/PLAN.md)).
- **2026-12-08, the render asked of the engine's thread** (not released). Played on the Steam Deck with the render in
  the output's callback, the sound broke up for a few seconds at a song's start: a render there took 31 ms, and in the
  callback it held PipeWire's cycle that long, the input and every stream with it. The callback now asks the engine's
  thread (`ak_lengine_thread`) for the render and waits three quarters of its period at most, and does not ask while a
  render is still going: a slow render costs the output the periods it lasts, not PipeWire's cycle. Wwise's ring keeps
  its one writer. `RS_AUDIO_TEST_STALL=MS[,SECONDS]` holds a render to try it ([TESTING.md](TESTING.md#measured-runs)).
  On made-up devices with the lean queue: 10.3 ms as before, and with a render held 30 ms every five seconds the output
  went on without it each time, 13.0 ms against the engine's thread's 15.7 held the same way
  ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). Then played on the Deck, about 15 minutes of songs through the
  Blender: the slowest render 2.2 ms, the output without 2 blocks in all, no dropout. Early in the session the lean
  queue ran empty a few times and kept its spare slot for the rest of it (the guitar's sound 3.6 ms old when read,
  against 1.5 before): about 2 ms that a played start can still lose. The Mac and Learn & Play render on
  the engine's thread, as the game does; their plans' entries for the render in the callback say to ask it of the thread.
- **2026-12-08, PipeWire's minimum buffer lowered while playing** (not released). SteamOS keeps PipeWire's minimum
  quantum at 256 frames, so the game's 128 runs at 256 and the Deck measured 25.5 ms against 21.1 at 128; lowering it
  took `pw-metadata` in a terminal before each session. **Lower PipeWire's minimum buffer while playing**
  (`RS_AUDIO_MIN_QUANTUM`, off by default) in Settings and switches does it: a start where the minimum is above the
  game's buffer (`RS_AUDIO_FRAMES`, at most 128 a step of `LatencyBuffer`, as `dw_audio.c` works it out) sets it to the
  game's through PipeWire's settings metadata, and a helper started before the game's program waits on its process and
  puts the minimum back when it ends, unless it was set again meanwhile (`install/rs_install.py`, `lower_quantum`,
  `restore_quantum`). The log says both. Played on the Deck in the session above: lowered from 256 to 128 at the
  start, 256 again after. The first start from Game Mode left it at 128: the helper loaded `rs_settings` only once the
  game had ended, and the AppImage Steam started had taken its mount (the helper's folder) away by then. It loads it
  before it waits now, and a test runs it from a copy that is deleted while it waits. INSTALL.md has the settings of that session under "On a Steam Deck". The Mac and Learn &
  Play have no PipeWire; nothing to carry over.
- **2026-12-08, a start from Steam as a non-Steam game** (not released). Added to Steam and started in the Steam
  Deck's Game Mode, the game asked for a new profile: Steam gives such a program the shortcut's number as
  `SteamAppId` (3688439090 there), and the offline Steam layer took it for the game's, so the saves, the stats and the
  appmanifest were looked for under `steam/<account>/3688439090/`, empty. A shortcut's number has the top bit set,
  which no Steam app's has; the layer now passes it over and keeps 221680 (`shims/steam/src/shim.cpp`, `load_config`),
  and its tests run once more as a shortcut starts them (`make check-steam`, the Mac's `make test`): with the layer as
  it was, four checks fail. Shared: the Mac edition and Learn & Play have the same layer, and a player who added
  either app to Steam as a non-Steam game had the same; their tests (the Mac's `make test`, `win-x86`'s) were not run
  here. The rest of Game Mode is being tried: Steam's overlay in `LD_PRELOAD` (its 32-bit library is refused by the
  64-bit program, six harmless lines in the log), the window through gamescope's X11, the controls.
- **2026-12-08, sound in Game Mode** (not released). Played in the Deck's Game Mode with the settings of "On a Steam
  Deck", the sound dropped out, more than on the desktop; Steam's overlay, the game's logs, a fixed GPU clock, tearing
  and a fixed memory clock made no difference. A thread at the game's audio priority (round-robin 20 from rtkit),
  woken every 2.67 ms (`systemd-run --user`: rtkit refuses an SSH session), woke 1 to 4 ms late 2 to 8 times a minute
  in Game Mode and never on the desktop. A kernel trace (`trace-cmd`, scheduler and workqueue events) found each late
  wake-up inside the Wi-Fi driver's work (`rtw88_8822ce`: `rtw_tx_work`, `rtw_c2h_work`), which keeps a processor
  for 1.4 to 3.7 ms without preemption; Wi-Fi power management is on in SteamOS (`wifi.powersave=3`), and Steam's
  library keeps the network busy in Game Mode. With power management off (`iw dev wlan0 set power_save off`), 3
  minutes in Game Mode woke no later than 0.35 ms. Steam's developer switch Enable Wi-Fi Power Management, off, has
  steamos-manager write `wifi.powersave=2` into NetworkManager's settings
  (`/etc/NetworkManager/conf.d/99-valve-wifi-backend.conf`), which last. With it off, the song that had dropped out
  played in Game Mode without a glitch.
  INSTALL.md says so under "On a Steam Deck", with the performance overlay: gamescope gives MangoHud a configuration
  that hides it (`no_display`), so `RS_METAL_HUD` shows nothing there and Steam's overlay is the one to use. Also
  found, on the desktop: with rearmed-mods 7860095's highway colours (Custom Highway Colors, Rainbow Notes and
  Strings) and Prevent Buggy Tones on, the sound dropped out; with them off it played clean. Prevent Buggy Tones
  never acted in that run, so the colours are the likelier; not narrowed down further, and rearmed-mods' to look at.
  Nothing to carry over: the Mac and Learn & Play have neither this driver nor gamescope.
- **2026-12-08, Wi-Fi power saving off while playing** (not released). A switch in Settings and switches
  (`RS_WIFI_POWER_SAVE_OFF`, off by default) for a player who keeps power saving on otherwise: a start where
  steamos-manager has it on switches it off through steamos-manager's service on the session's bus, as Steam's
  developer setting does, without root, and a helper switches it on again when the game ends, unless it was switched
  on meanwhile (`rs_install.py`: `wifi_awake`, `restore_wifi`; the wait is the PipeWire helper's, `wait_for_game`).
  Without steamos-manager, or with power saving off already, the log says so and nothing changes. It applies on the
  desktop as in Game Mode: the cause is the driver's, and Game Mode only made it busier. Tried on the Deck with its
  steamos-manager, from a stand-in for the game: off at the start, on again at its end. Then played in Game Mode from
  the AppImage of e0f31fc, with Steam's setting on: off through the songs, which played clean, and on again (and
  PipeWire's minimum back to 256) once the game had ended.
  The installer's tests run the helper with a stand-in for `busctl`, from a copy deleted while it waits as the
  PipeWire helper's do. The Mac and Learn & Play have no steamos-manager; nothing to carry over.
- **2026-12-08, the Performance overlay on NVIDIA** (not released). On the Arch desktop (an RTX 2080 Ti, NVIDIA's open
  kernel module 595.71.05, X11) the main menu hitched about once a second. Not the mods (`RS_LOAD_MODS=0`), the frame
  pacing (`RS_FPS=144`) or NVIDIA's queue of frames (`__GL_MaxFramesAllowed=1`); gone with the overlay off
  (`RS_METAL_HUD=0`), and with it on without MangoHud's GPU readings (`MANGOHUD_CONFIG=gpu_stats=0`): MangoHud reads an
  NVIDIA GPU's load, clocks and temperature through NVML at each of its samples, and the game's frame waited for it.
  With NVIDIA's driver loaded (`/proc/driver/nvidia/version`) the launcher now starts MangoHud with
  `MANGOHUD_CONFIG=read_cfg,gpu_stats=0` (the player's own MangoHud.conf, without the GPU's readings; MangoHud's
  `read_cfg` reads the file first and the variable's options over it), unless `MANGOHUD_CONFIG` is set, which the log
  then says (`rs_install.py`, `hud_settings`). Then played there with the launcher's setting and the
  overlay on, without the hitch. The Mac edition and Learn & Play show Metal's overlay; nothing to carry over.
- **2026-12-08, the Arch desktop's delay** (not released). Measured for the first time, as the player plays there: the
  Blender in exclusive mode at 128 frames, the card list from ALSA (`RS_AUDIO_BACKEND=alsa`, the PulseAudio daemon's
  own path not being used), Lower guitar latency and the render in the output's callback on. 24.0 ms from the
  interface's input to its output (23.8 to 24.0 over twelve clicks), against 28.0 to 29.7 ms on the Bazzite PC in
  exclusive mode at 128 before the render moved into the callback; at 64 frames 20.0 ms (19.9 to 20.1), as low as
  PipeWire's Pro Audio path with both of the installer's latency switches on the Bazzite PC, with the input running
  over once (its eight periods' room, 10.7 ms, gone) a second after the clicks. Then played there at 64: songs
  without a dropout, and no output run dry or input run over in the log. At 32 frames, the launcher's least, 18.0 ms
  (18.0 over twelve clicks): each halving took three periods off, so the three figures are 16 ms and three periods,
  and below 32 little is left to gain from the period. Not played at 32.
- **2026-12-08, exclusive mode's own choice of card** (not released). With no audio interface plugged in and
  `RS_AUDIO_EXCLUSIVE_OUTPUT` empty, exclusive mode plays on the first card that plays and is no display's. On the Arch
  desktop that was card 0, ALSA's loopback card (snd-aloop), whose sound comes back on its own capture side and reaches
  no speaker. That card and the dummy card are passed over now, by the names their drivers give their PCM
  ("Loopback PCM", "Dummy PCM"; `audio_exclusive.c`, `first_playing_card`). Built and `make check` on the Bazzite PC,
  which has no loopback card: not run with one. Run from the installed AppImage, unpacked, on a
  home of copies and links (the game's archives linked), with `latency_test.py --interface Blender --exclusive`, which
  now names the game's input by the interface's part of the name, so that ALSA's list has it.
- **2026-12-08, the settings page tidied** (not released). The page had grown paragraphs under Linux's own options
  and those in Linux's words, up to 600 characters each, and a few switches took half the window. Each option now has
  one line of at most 100 characters, what it is for and whether to use it (`rs_settings.LINUX_BRIEF`), and an ⓘ
  after it with the whole description: on hover as a tooltip, and at a click or a touch in a bubble with the option's
  key and file (`rs_gui.py`, `info`). The ⓘ is drawn by the style sheet, the themes' information icons being
  different things (one a light bulb). The switches tried for less delay or a lighter picture are shown in their
  groups, not under Advanced (`LINUX_NOT_ADVANCED`: ALSA output, Calibration boost, Lower guitar latency, Drop stale
  guitar input, Real-time audio thread; Render scale, Texture filtering, Low-latency presentation, Multithreaded GL
  engine), and a group has an order of its own (`LINUX_ORDER`: the sound system and its buffers, the guitar's input,
  then what steadies the sound). The Mac's lists, which a test holds to the Swift source, are as they were.
  Multithreaded GL engine's description says that NVIDIA's driver, not being Mesa, ignores it. The names' column is
  measured again when Advanced opens, where a long name could be cut. Drawn in the rs-dev container under `xvfb-run`
  (`--page settings`, `advanced`, and the new `info`); not yet opened on a desktop or the Deck. The Mac's and Learn &
  Play's sheet: [Next work](#next-work).
- **2026-12-09, against the Windows game under Proton.** On the Bazzite PC, the route outside sources give Linux
  players for the Windows game, on PipeWire with no JACK: GE-Proton 11 with `PROTON_USE_WOW64=1` (Valve's Proton 11
  ignores the variable), RS_ASIO 0.7.5 beside the game (its output and first input on PipeASIO's first channel, the
  other inputs and the microphone off) and PipeASIO 1.10.0 built from source with its 32-bit half for WoW64 and
  registered in the game's prefix through umu-run, at a fixed buffer, linked to the mixer's Pro Audio ports; the game's
  `LatencyBuffer` from 4 to 1, `ExclusiveMode` and `Win32UltraLowLatencyMode` already on. It found PipeASIO and took the
  guitar from it at once. This edition as it is played there: PipeWire, the lean input queue, the render in the
  output's callback, `LatencyBuffer=1`. Plucks for 45 s with each, from the string to the game's sound: 21.4 ms
  against 27.1 ms at 128 frames, 17.9 ms against 20.5 ms at 64 ([PERFORMANCE.md](PERFORMANCE.md#against-rosetta)),
  the Windows game's stream at 64 counting 15 errors. A first take of this edition's at 128 gave 21.1 ms. On the way,
  `loop_test.py` took an effects unit's output on channel 9, the guitar 3.2 ms late, for the game's sound, and could
  not read the cable's channel at about 240 at its loudest: the figures are its reading of copies with that channel
  eight times louder, but for the Windows game at 128, which it read as recorded ([Next work](#next-work)).
- **2026-12-09, Song Stems on Linux** (rearmed-mods' fork, `port/linux-stems`; not released). The mod's helper,
  `rs-stems`, was a Mac program (Core ML on the Neural Engine, AAC for its cache); it builds for Linux now from the
  same sources, with Demucs exported to ONNX and run by ONNX Runtime on the CPU, an Opus cache, the lowest priority,
  and a network filter of its own, as a program the mod starts is outside this program's guard. The Re-ARMed Mods
  AppImage carries it and installs it into the home's `stems/`. A song of 5:50 separates in about three minutes on
  the Bazzite PC (four threads), its first 30 s in about 20 s; the Steam Deck (two threads) gives the same output to
  the byte, which is Demucs' own to 59 dB. Its peak is about 3 GB while it separates. Not yet played with in a game.
- **2026-12-09, Song Stems played, and on an NVIDIA GPU** (rearmed-mods' fork, `port/linux-stems`; not released).
  On the Bazzite PC the part's level worked once a song was separated, but while it separated the whole sound
  dropped out every few seconds and the frame times were uneven. The helper's threads, at the idle priority, still
  shared cores with the game's real-time threads: about 50 dropouts of the game's stream in 6 minutes, and the
  game's CPU time a third higher. While it separates, the helper now keeps to one cache group of the CPU and moves
  the game's real-time threads (its parent's) to the other, and gives them their CPUs back after: one dropout in 7
  minutes. The part goes out only once the separation is 20 s ahead, rather than in and out while it is barely
  ahead. Alone, the 6-core APU separates 1.7 to 1.9 times faster than the song whatever the threads (3, 4 or 6);
  while the game plays, about as fast as the song, so a first play there mostly keeps its part. On an NVIDIA GPU
  the helper separates a song of 6:04 in 9.6 s, its first 30 s in 2.5 s (the Arch desktop's RTX 2080 Ti, CUDA 13,
  2.9 GB of its memory, 16 s of CPU time; that PC's CPU took 120 s), 81 dB from the CPU's output. It takes ONNX
  Runtime's GPU package from the helper's `gpu/`, which `gpu.sh` fills from Microsoft's release, and the system's CUDA
  and cuDNN (Arch's `cuda` and `cudnn`: 13.5 and 9.29), or with `--download` NVIDIA's own copies of the CUDA runtime,
  cuBLAS, cuRAND and cuDNN from its packages on PyPI, in `gpu/nvidia/`, so the system needs only the driver. A PyTorch
  install's CUDA 12.6 won't do: ONNX Runtime 1.32's CUDA 12 build calls functions of CUDA 12.8. The settings app
  runs `gpu.sh` from Song Stems' settings (Set Up GPU where `nvidia-smi` finds a card, Download NVIDIA's Copies when
  the system's CUDA won't do, Remove), with what it says in a box under them. Not yet played in a game on the GPU.
- **2026-12-09, Ctrl reaches the game** (not released). At the main menu Ctrl opens Path/Input, and on Linux it did
  nothing, since the shell's first keys: its table had no modifier keys. The Mac's shell passes a modifier on from
  `flagsChanged:`, only while Control is down, as a key-down of the key's code with no character
  (`rsp_flags_changed_forwards`); the Linux shell now does the same with the Mac's rule, Super as Command and Alt as
  Option, and a held modifier doesn't repeat. A run on the Bazzite PC with the script's new `ctrl`
  (`--keys 1300:return,1700:return,2300:ctrl`) went from the main menu to PATH/INPUT. The Mac's key table in its
  INSTALL now lists CTRL too, which has always worked there.
- **2026-12-09, the shared code on the Mac.** Before the branch goes to `main`, the review's musts: upstream/main
  merged (no Known issues in the notes, `publish.sh` as the owner), `next.md` and the Mac and Learn & Play plans given
  the changes that reach them, and the Mac app built from the merged branch in a worktree of its own, with warnings as
  errors. `check.py --since upstream/main`: 24 suites passed. In the game on the Mac, from the installer's new Lower
  guitar latency row: the queue as in [For the maintainer](#for-the-maintainer); rearmed-mods 0.19.0 loaded, with its
  highway colours and Rainbow Notes on (the render API's rules by `rs_hash`), the profile found, the network guard
  blocking; and a start on the OpenGL renderer.
- **2026-12-10, two of the review's shoulds in the sound** (not released). The audio graph's buffers for the game's
  callbacks (256 KB) were thread-local, so every thread of the process had a copy taken out of its stack; they are now
  the graph's, made as it starts. The program's thread-local storage went from 0x40210 bytes to 0x210. They were what
  the 1 MB minimum stack was for: the game asks for 64 KB to 512 KB, and without the minimum the earlier build had a
  128 KB stack refused and crashed at the start, where this one started every thread at the game's size and ran the
  latency test's route. The minimum stays, as how deep the host's libraries go on those stacks is not measured. And
  the lean queue's wait for a late slot ends by the clock (`audio_in.c`, shared with the Mac): it counted 40 µs naps,
  each about 90 µs on a thread that is not real-time, and its 0.8 ms at 128 frames took 2.0. On the Bazzite PC, made-up
  devices, the lean queue at 128 frames, over SSH (where RTKit refused, so the Wwise thread was an ordinary one with
  50 µs of timer slack): 13.0 ms through the game on the engine's thread, 10.3 ms with the render asked by the output's
  callback, as on 2026-12-08; the queue at 1.5 to 2.0 slots with its trims crossfaded, and each wait that ended with
  nothing 0.81 to 0.83 ms (four in about 25 s of one start, none in another start of the earlier build, whose waits
  that found their slot ran to 1.6 ms). The Bazzite PC's profile seems to be on Direct Connect now: `latency_test.py`
  answered no click with `--cable`, and twelve without.
- **2026-12-10, the videos by the game's own Bink library** (not released). The review's should: the AppImage carried
  an FFmpeg with an unmerged Bink 2 patch, and a release FFmpeg's source beside it, to play what the game's own library
  plays. Now `linux/src/loader.c` loads RAD's `libBink2Macx64.dylib` from beside the image before the image's binds:
  one Mach-O reader for both, the library mapped where there is room and rebased by dyld's rebase opcodes, its exports
  from its symbol table, its segments read-only or read-execute as the file asks. Its 49 imports are answered from the
  same table (`linux/bink-imports.tsv` has the ten the image lacks: `lseek`, `pthread_cond_timedwait_relative_np` and
  `thread_policy_set`, new in the layer, and AudioQueue's seven, left unanswered: RAD's own sound output, which the
  game doesn't use). `import_census.py --library` checks the library against both tables; RAD's library is stripped,
  so a lazy bind is what makes an import a call there. A new class, `game`, has the 16 Bink rows. On the Bazzite PC,
  a copy of its home with rearmed-mods: the start copied the library from the Mac game's folder, `the Bink library's
  imports: 49 (48 called), 39 of them the image's too`, and Attaching Your Strap's video played whole, 960 frames, its
  sound in the null sink's recording (-35 dB against the menu's -70). The intro's logos turned out not to be Bink: the
  same pictures with the library and without, and no Bink call. Without the library the game's calls of it answer 0
  and it goes on without its videos. `make check`, the loader's tests (with a made-up library: a rebase, an export,
  its own import, a fault placed in it), the census's and the setup's passed there.
- **2026-12-10, the calls that change a folder find names in any case** (not released). `mkdir`, `rename`, `unlink`,
  `remove` and `chdir` were `same` rows, the C library's own, while `open`, `fopen`, `stat` and `opendir` went through
  the layer's case lookup: a path the game wrote in another case than the one on disk would have made a second folder
  beside the first, or failed to rename or delete (the pre-merge review; not seen in a game). They are the layer's now
  (`darwin/dw_file.c`, `adapt` rows), through `dw_path`: each part that is there found whatever its case, a new name
  kept as written in the folder found for it, and a new name there in another case taken as that one, as the Mac's
  file system does (`mkdir` says it exists, `rename` replaces it). The game imports no `rmdir`. The layer's test makes,
  renames, removes and changes into folders by names in other cases.
- **2026-12-10, Wi-Fi power saving left off by a run that ended badly** (not released). steamos-manager keeps Wi-Fi
  power saving in NetworkManager's settings, so a run whose helper never switched it on again (the battery ran out,
  the session was killed) left it off for good, which costs a Deck's battery (the pre-merge review). A start that
  switches it off now leaves a mark in the home (`logs/wifi-power-save-off`) that the helper takes away once power
  saving is on again; a later start that finds the mark, with no game running, switches it on again if it is still
  off and says it was "left off by an earlier run", or, where the switch is still on, keeps it off for its own run and
  starts its own helper (`install/rs_install.py`: `wifi_awake`, `restore_wifi`). The option's description says so. The
  tests stand in for steamos-manager, as the others do; the machines' own setting was not touched.
- **2026-12-10, a release's scope knows Linux** (not released). `tools/release/scope.py` had no Linux edition: a
  change to the shared code the program compiles (the input queue, the runtime's files, mods and mid points, the Steam
  layer, the renderer, the guard) called for no Linux build and no Linux game run, only the `linux` suite, whose
  Python tests build nothing off Linux (the pre-merge review). Now Linux is the third edition: `linux/` reaches it
  alone (the setup a run, the C tests a build), and each file of the other editions that `linux/Makefile` compiles or
  reads as it is reaches it beside the Mac edition, with "Linux's build" (the AppImage's `make check`: `linux.sh`, the
  Release workflow's Linux job) and "Linux's run" (an unattended run). `check.py`, which can't make either on a Mac,
  lists them as owed, and `checks.json` carries them into the release commit's Checked paragraph (`bump.py`). The
  release tools' test reads `linux/Makefile` and fails on a file of the other editions it names without such a rule.
  On this branch, since `upstream/main`: all three editions, their builds and their runs.
- **2026-12-10, the project's own pages name Linux as an edition** (not released). `AGENTS.md` and `README.md` said
  Linux was a branch, so an agent's rules for "the other edition" and a player's comparison left it out (the
  pre-merge review). `AGENTS.md` now has three editions: Linux's column in its table, what Linux shares (the
  recompiler's runtime, the renderer's OpenGL path, the guitar input, the Steam layer, every built-in fix, the
  game-file copy, the Mac target) and its guard, the rules for every change written for all three, and under the
  projects that build on this one what a mod meets on Linux (the home, `.so` mods, the process `rs-rearmed`, `rc_slide`
  0, no `game-dir` or `libnetguard.dylib`, `rs_picture_grade`), with rearmed-mods' fork to check; its Building and
  Testing have `make -C linux all`, `check`, `check-gl` and the Python tests. `README.md` has the edition in its
  opening, a Linux column in "Mac, Windows and Linux compared" (each row from this plan, INSTALL.md and TESTING.md:
  what was played marked as tested, the rest as present or not there), a Known issue, and Linux's links beside the
  others; `docs/release/README.md`, the `/release` skill and `bump.py`'s help say every edition where they said both.
- **2026-12-10, a mid point's hook after the start is refused** (not released). A mid point is written into the
  game's code once the mods have loaded, and only where it has a hook by then (`rsl_install_mids`), so a hook added
  later was taken and never run, with nothing said. `rsl_install_mids` now tells the runtime the points are written
  (`rc_mids_fix`, `rc_mid.c`), and from then `rc_mid_add_name` refuses a hook with a log line (`too late, the mid
  points are written`). The Mac and Learn & Play never call it: a translated point reads its hooks each time, and
  takes a late one as before (the hooks test, `tools/ws7/recomp/test/hooks`, checks both). `rc_mid.h` now says, for
  every edition, that a mod adds a mid point's hook in its constructor, a comment only. Every `rc_mid_add_name` of
  rearmed-mods (the Mac's and the Linux fork's) and of the built-in fixes is in a constructor: nothing refused.
- **2026-12-10, the network guard's system-call filter** (not released). The guard's forms of the C library's calls,
  as the Mac's, can't see a raw system call, the resolver's own code, or a program the game or a mod starts. `main.c`
  now sets a seccomp filter (`rs_netguard_filter`, `netguard_linux.c`; the families in `netguard_rules.h`) before the
  image and any mod load, on every thread, and every program started from the game keeps it: no socket but unix and
  netlink (loopback IP refused too), `io_uring_setup` answering `ENOSYS`, another ABI's call refused; nothing is
  killed. It sets `no_new_privs`. The netguard test checks it in a child process. On the Bazzite PC, a copy of the
  player's home with rearmed-mods 0.21.0 (Seven-String Guitar, Plain Packages, Non-Stop Play's timer, Song Stems and
  Discord on), MangoHud, the sound to a null sink: from the main menu into a song, played to frame 4,800. The game's
  process had the filter (`Seccomp: 2`, `NoNewPrivs: 1` in its `status`) and 8 sockets, none of IP; the Song Stems
  helper the mod started had the game's filter and its own (`Seccomp_filters: 2`) and connected; PipeWire took the
  sound and gave the input; `netguard.log` had the two start lines and no refusal. `rs_install.py`'s helpers are
  started before the filter and haven't got it. Not run: `RS_NETGUARD=log`, Steam's overlay in a game (its library
  makes unix sockets only), a sound server or display over TCP.
- **2026-12-10, the game's code read and run only** (not released). The loader mapped every segment writable as well
  as what the file asks, for the whole run (rearmed-mods on Linux, 2026-11-28), so the game's code was writable and
  executable throughout. Nothing writes an instruction once the game runs: what writes into `__TEXT` then is
  rearmed-mods' Non-Stop Play timer, its limit in `__const`; Seven-String's bass table goes there from its
  constructor, and the program's own writes (overrides, hook points, edits, mid points) are all at the start. Now
  `rsl_protect_code`, after the mid points: the pages of the sections of instructions are read-execute (5,095), every
  other page of a segment the file runs read-write and not run (the header, `__const`, `__cstring`, the unwind
  tables, `__LINKEDIT`), the patches' stubs read-execute, and the patch engine refuses a write after. In the run
  above: the image's code alone `r-xp` in its `maps`, the rest `rw-p`, the stubs `r-xp`; `Non-Stop Play timer:
  10.00 s` (its limit at image +0x13ed448, written as the game ran); Seven-String's 619 edits and 178 mid points
  written before, the song played, no fault. `make -C linux check` and `test_loader.py` (the test mod reads the
  protections and writes a constant of `__const`) passed. The Mac and Learn & Play translate the code: their image is
  data, and stays writable.
- **2026-12-10, the ALSA output chosen from a list, a monitor's too** (not released). On the Arch desktop, exclusive
  mode to the monitor's speakers had no sound whatever the ALSA output said: the game opened a card's device 0 alone
  (`plughw:N,0`), and a graphics card's sound has none, its outputs being devices 3, 7, 8 and on, one for each HDMI or
  DisplayPort connector. `RS_AUDIO_EXCLUSIVE_OUTPUT` now takes an output after the card (`NVidia,3`, or ALSA's
  `hw:1,3`), a card by its id first (`Generic` is card 0, not card 1's `Generic_1`), and a card with no device 0 named
  alone plays on the output whose jack control says a monitor is connected (`HDMI/DP,pcm=N Jack`), else its first, with
  a line in the log either way. The installer's ALSA output is a list of the outputs this computer has, from
  `/proc/asound` (not the loopback and dummy cards) by short names: a monitor's with the monitor's name from its ELD
  ("DELL U2720Q (HDMI 1)"), a USB device's by its name, one with nothing connected marked "(disconnected)" and last; a
  value it doesn't find stays in the list. On the Bazzite PC (an HDMI card with nothing connected, devices 3, 7 and 8,
  and an analog card): `Generic` played on device 3 with the log's line, `Generic,7`, `hw:0,8` and `Generic_1` opened
  what they name, `NVidia` went through PipeWire with "no card"; the page listed the four outputs. On the Arch desktop,
  whose monitor has speakers on the graphics card's HDMI, the list showed its outputs and exclusive mode played through
  the monitor. The Mac and Learn & Play have no ALSA: their output is the system's.
- **2026-12-10, the pre-merge review's nits** (not released). A processor without SSSE3, which the game's code uses
  (with SSE3, and nothing newer), is told so by the setup, each start and the program, where it had a SIGILL report: an
  AMD Phenom or Athlon II, an Intel Pentium 4. The home's folders are made with their parents, and a line says when they
  can't be. Of two names in one folder that differ in case alone, the lookup finds the first in byte order, not
  whichever the folder lists first. The output's copy to a terminal never waits for one that has stopped reading, so no
  thread of the game, the sound's included, waits on it: the review's case was PipeWire's callbacks writing to the log;
  the shared input queue's lines and the edge trace come from the sound's threads too, and all of them write to a pipe
  whose reader no longer waits. `make check` runs the setup's, the import table's and the first run's Python tests, so
  the AppImage's build runs them under Ubuntu 22.04's Python 3.10 (105, 16 and 7 passed there and on Fedora's 3.14). The
  build's base image is pinned by its digest. A literal address's lookup stays refused, the shared rule's comment says
  why, and `dw_audio.c`'s header says the backends play the sound. Output device buffer says at least 32 frames, as
  every edition takes, and the settings' Linux descriptions are shorter and plainer. On the Bazzite PC: `make check` and
  the container's build passed; a home under a missing folder was made, one that can't be was said.
- **2026-12-10, Linux in what a release says** (not released). The release's texts named the Mac and Learn & Play
  alone: the notes' What's new had no entry for the edition, their Install section said the release held only the
  installer, and the issue template asked a Linux player for the macOS version and the Mac model. Now `next.md` has
  the edition's entry for players (the Mac game on x86-64 Linux, an AppImage for glibc 2.35 and up set up from the
  player's Steam, with the Mac edition's fixes, switches and folders; Mac song archives alone; no Learn & Play and
  nothing of Metal's; mods as Linux builds released on their own) and one for mods' authors (what a mod finds
  different), and the shared entries name the editions they reach. `install.md` has the AppImage's steps
  (`RS_Re-ARMed-{version}-x86_64.AppImage`, the name `linux.sh` gives it, made executable and opened) and its update
  beside the installer's. The template asks for the edition, and on Linux for the distribution, the desktop and
  Wayland or X11, the graphics card and driver, the sound system and Exclusive mode, and how the game was started,
  with the logs in `~/.local/share/rs-rearmed/logs/`. README.md's and INSTALL.md's Known issues say that the PC
  archives (`*_p.psarc`) are not read, and README.md's that ToneHost has no Linux helper. The `/release` skill no
  longer lists FFmpeg's source among the Linux files. `bump.py --notes` gave the notes as a player reads them (the
  AppImage's name and the Linux guide's link at the version's tag), `bump.py --dry-run` found the template's example
  version, and the release tools' tests passed. What the release itself still changes is in [Next work](#next-work).
- **2026-12-10, the blank second and the cabinet, looked at again** (not released). Offscreen on the Bazzite PC, a
  run from a cold disk cache (the home's files dropped from it with `posix_fadvise`) and one from a warm one show the
  same frames: Loading profile, then for some 50 frames the room's bare wall, bright, then the amps dropping in and the
  camera turning to the menu. So the room's textures are not late from the disk. A colour texture the game makes with
  no data, filled with zeros or with large values before the game draws into it, changed nothing; the game's render
  targets are made with data. The cabinet: the main menu shows the amp of the profile's tone, and the Deck's profile
  shows a two-cabinet stack whose stands look open from the front; given that profile, the Bazzite PC draws them the
  same, so it is not the driver (the Deck's Van Gogh, the PC's Renoir). The same with culling off, with the Cg layer's
  GLSL translation (`RS_CG_BACKEND=glsl`, the Mac's path) in place of Mesa's ARB programs, and the game is given the
  same list of extensions as on the Mac (none dropped by Mesa), so it loads its textures the same way. Neither is
  compared with the Mac edition yet: the Mac game with that amp shows whether the stands are open there too, and its
  first second after Loading profile whether the bare wall is the game's own.
- **2026-12-10, a seven-string chart played** (not released). On the Arch desktop (NVIDIA's driver), with
  rearmed-mods' Linux build and Seven-String Guitar and Plain Packages on: a seven-string chart from RS Extended
  Range, which comes as a PC archive (`_rsxr_p.psarc`, its own `PSXR` format, not encrypted), converted to the Mac's
  (`_rsxr_m.psarc`) by RS Convert, is listed in Learn a Song and plays. RS Convert renames the archive's PC paths to
  the Mac's (`songs/bin/generic` to `macos`, `audio/windows` to `mac`) and leaves the charts and the sound as they
  were; the PC archive only renamed does not play. So the Linux edition takes 7-string charts as the Mac edition does,
  in a Mac archive, and the comparison in README.md says so.
- **2026-12-10, two issues that are not the port's** (not released). The main menu's open stands under a two-cabinet
  stack are the game's own model: the Mac edition, with the same amp, shows the same open rack. The TC-Helicon
  Blender's silence until it is sent its sampling rate is the device's and Linux's USB audio driver's, as the issue
  said: it is nothing the game or the port does, so it is no longer one of the [Open issues](#open-issues) or of
  INSTALL.md's Known issues.
- **2026-12-10, the blank second, found and fixed** (not released). On the Steam Deck's own screen in Game Mode,
  recorded ([TESTING.md](TESTING.md#by-hand-and-with-computer-use)), about one start in three showed it, with Mesa's
  multithreaded OpenGL on or off (2 of 6 off): as the main menu's room fades in, while the game enumerates its
  downloadable content, the room is flat white or flat black for about two seconds, the smoke and the menu drawn over
  it as usual. libRSOpenGL's frame tracer on those frames (an experiment: the shell doesn't end the tracer's frames)
  showed the programs that light the room given parameters that fade in from a starting value, `s·(1 − t) + t` as the
  fade `t` goes from 0 to 1, and `s` was 3.4e17 frame after frame (or below zero, for black). The game never writes
  it. macOS's allocator hands back a block of up to 32 KiB zeroed (it zeroes a tiny or small block when it is freed;
  measured on macOS 26, a larger one keeps what it held), so on the Mac the fade starts from 0; glibc hands back what
  the block last held, at any size. The Darwin layer now zeroes `malloc`, what `realloc` grows a block by, and
  `operator new` and `new[]` up to 32 KiB ([DESIGN.md](DESIGN.md#platform)). Eight starts on the Deck's screen with
  it showed none. Offscreen runs had not shown it (2026-12-08), presumably as the block held another value there. Not
  checked: whether the bright bare wall that offscreen runs show after Loading profile (the blank second looked at
  again, above) was the same.
- **2026-12-10, the archives mounted at 16 ms a frame** (not released). The DLC mounting's budget, 50 ms a frame as
  on the Mac, held the main menu's room to 15 frames a second on the Steam Deck while 1,987 archives mounted (8.0 s);
  at 16 ms it ran at 33 (9.0 s), at 8 ms at 48 (10.1 s) ([PERFORMANCE.md](PERFORMANCE.md#start-up-and-first-play)).
  Linux's default is 16 ms now (`mods_shared.h`, `RS_MODS_BUDGET_DEFAULT_S`); `RS_MODS_BUDGET_MS` sets another, and
  the Mac edition and Learn & Play keep 50. Measured with the recording of the Deck's screen and the mods' log line
  `DLC: N archives mounted in F frames`. Open: whether worker threads could take a step's reading, decrypting and
  inflating off the game's thread (a profile of the game's thread during a mounting says what a step spends its time
  on), and a first start with the archives not in the page cache.
- **2026-12-10, the DLC downloads without a window for each** (not released). On Ubuntu 24.04, each DLC's
  `download_depot`, handed to Steam on its program's command line, brought up Steam's "Starting Steam..." window,
  which took the focus, one DLC after another (the maintainer's install). Steam's program does nothing more, when
  Steam runs, than write its command line into Steam's pipe: Steam's log has it as `ExecCommandLine:
  "'.../steam' '+download_depot' '221680' '1122662'"`. The setup now writes that line itself
  (`install/rs_install.py`: `steam_pipe`, `pipe_command`), into the pipe of the Steam whose folder it uses (its
  home's `.steam/steam.pipe`), and runs the program only where no Steam reads it (or where `RS_STEAM_EXE` gives one).
  On the Bazzite PC, a console command sent so ran in Steam, with no program started; the tests read the line from a
  pipe of their own. Not yet seen: a whole DLC download this way, on Ubuntu.
- **2026-12-10, Song Stems on an AMD or Intel GPU, through Vulkan** (rearmed-mods' fork, `port/linux-stems-vulkan`;
  not released). ONNX Runtime has no ROCm provider since 1.23; its WebGPU plugin (PyPI's `onnxruntime-ep-webgpu`
  0.6.0, 7 MB) runs the helper's network through Dawn on the system's Vulkan. On the Bazzite PC's Ryzen 5 PRO 4650GE
  graphics, a song of 3:30 separated in 181 s against 207 s on its CPU, with 37 s of CPU time against 692 s and 1.25 GB
  of memory against 3.2 GB, 84 dB from the CPU's output. But not on the GPU the game draws with: the network's work
  reaches the GPU in pieces of tens of milliseconds, and the main menu went from 60 frames a second to 4.6 while a song
  separated there (17 with the work handed over a piece at a time), against 58.6 with the song on the CPU. So the
  helper reads the game's open device files in `/proc` and takes a GPU the game doesn't draw with (a second card, or
  the processor's own where the game draws on a card), never a software one; else the CPU, as it did in a game on that
  PC. Dawn takes a GPU by its place in its own list, and after the first segment the kernel's count of the helper's
  work says it went there (amdgpu, i915 and xe), else the CPU. `gpu.sh` sets it up where no NVIDIA driver answers (or
  with `--vulkan`) and, with two GPUs, loads the model with the game on each in turn; the settings app offers Set Up
  GPU where the system has two. Not yet run: two real GPUs with the game on one.
- **2026-12-10, Song Stems shares a graphics card with the game** (rearmed-mods' fork, `port/linux-stems-vulkan`; not
  released). What slowed the game was a GPU built into the processor: a card does each piece of the network many times
  faster, and with the game on an RTX 2080 Ti, songs separated there through CUDA with no slowdown seen in play. The
  helper now takes a card the game doesn't draw with, then the card it draws with, then a GPU built into the processor
  that the game doesn't draw with; a built-in GPU the game draws with is still left alone (`RS_STEMS_GPU=shared` takes
  it). `gpu.sh` checks with one GPU too, and where only that built-in GPU took the model, says so and removes its setup
  again; the settings app offers Set Up GPU wherever there is an AMD or Intel GPU. On the Bazzite PC's 4650GE: with the
  game on it, not set up; with a stand-in second GPU for the game, the built-in one taken. Not yet run: a card shared
  with the game through Vulkan (an R9 390, on the maintainer's PC).
