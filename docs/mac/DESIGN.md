# How the Mac port works

The Mac port takes the x86-64 Steam build of Rocksmith 2014 for macOS, which would otherwise need Rosetta,
and makes a native arm64 app of it. The game's code is translated to C at build time by the shared
recompiler ([recompiler](../recompiler/README.md)); the parts of the game that tie it to Intel Macs,
Steam, Ubisoft's services and old system libraries are replaced by native code. User side:
[INSTALL.md](INSTALL.md). Status: [PLAN.md](PLAN.md).

## Overview

```
game image (tools/steamless, from your install)
   |  gen_image.py --skip <override lists>          tools/targets/mac-x64 (names -> addresses)
   v
libgame_rc.a (translated game) + overrides (native replacements) + runtime (rc_*)
   + platform shell (shims/platform) + seam (app/seam_platform.c)
   v  link (tools/ws7/recomp/app/build.sh, run by build-m4.sh)
Rocksmith2014.app, bundling libRSOpenGL, libsteam_api, the Bink and Cg shims
   v  tools/play-native/install.sh
~/Library/Application Support/RS Re-ARMed/game/   +   ~/Applications/RS Re-ARMed.app (launcher)
```

At run time the app maps the original image (cloned into `Contents/Resources`) for its data, and runs the
translated functions in its place. The game's own imports (system libraries, Steam, Bink, Cg, OpenGL) are
bound to the bundled replacements.

## Getting the game image

The Steam copy is encrypted by Valve's SteamStub DRM, which decrypts `__text` in memory at start: a repeating
8-byte XOR. `tools/steamless/decrypt.py` undoes it on the file, with the key it finds in your own binary (nothing
ships, and it prints nothing of it), and checks the result against the pin. The result is the input of every build.
The game is not started, the Steam copy isn't changed, and no Rosetta or Steam account is involved. The installer
decrypts on every run, in seconds, so an image kept from an earlier version can't be used by mistake. See
[tools/steamless/README.md](../../tools/steamless/README.md).

## Translation

`tools/ws7/recomp/app/build-m4.sh` drives it: the per-game tables (`targets.py gen`), the override
libraries, the translation (`build/build.sh` with the override skip lists), the compile, the shader corpus
and the link. The 64-bit front end and its switches (memory-order fences, relaxed functions, `-O1` list):
[recompiler](../recompiler/README.md#the-64-bit-front-end-mac).

## Per-game tables

`tools/targets/mac-x64` holds the image's identity (SHA-256), and `symbols.map`, `offsets.map`, `drops.map`,
`edits.map` and `mids.map`: every function, global and struct field the native code uses, by name. The override,
seam and app sources use names only. See [tools/targets/README.md](../../tools/targets/README.md).

## Runtime

`tools/ws7/recomp/runtime`: the context and call machinery (`rc.h`, `rc_call.h`), indirect-call lookup,
trampolines between native code and translated code (`rc_tramp`, `rc_native`), `setjmp`/`longjmp` across
guest frames (`rc_setjmp`), threads (`rc_thread`), Objective-C message sends (`rc_objc`), varargs
(`rc_va`), the hook points and mid points (`rc_hook`, `rc_mid`), the mods folder (`rc_mods`) and the files a mod
serves (`rc_file`).

## Platform

`shims/platform` rewrites the game's Cocoa shell in native code: the app and its window, the view, the
display link and render thread, input, file paths and `Rocksmith.ini` (`rsp_shell.m`, `rsp_paths.c`,
`rsp_config.c`). The engine sits behind function-pointer hooks; `tools/ws7/recomp/app/seam_platform.c`
connects them to the translated `GameBootstrap` and `GameFrame`. The shell takes the folder that holds the
`.app` as the game root, so the game reads only RS Re-ARMed's own copy of the game files
([Installer and build](#installer-and-build)).

The launcher (`tools/play-native/launch.sh`, run in the `~/Applications/RS Re-ARMed.app` bundle by `launch-stub.c`)
checks the copy is complete (telling a drive that is not connected from an incomplete copy), links `static.psarc` to the
title logo or the original, keeps the game's `Rocksmith.ini` offline ([Online services](#online-services)), passes the
built-in mods switched off in `settings.env` (only its nine switches) and the other switches set in `options.env` (only
its 39; a value in the environment wins over either), seeds the
offline Steam saves once, and starts the game with the network guard inserted (`open -n -a`). Nothing of Steam's is read
while the game runs, except `loginusers.vdf` for the account, and without it (Steam uninstalled) the account whose saves
are there.

### Screen and window

The shell follows the display's refresh rate (`RS_FPS` fixes a rate; its rule and clock are
`shims/platform/include/rsp_fps.h`, which Learn & Play uses too). On a Retina screen the game renders in
points and each frame is scaled up to the screen's pixels with MetalFX (`rs_gfx_set_output_size`,
[METAL.md](METAL.md#metal-core-shimsopenglsrcmetal)); `RS_METAL_RETINA=1` renders at backing-pixel size instead.
`RS_METAL_SCALE=N` renders at N% of either, 50-200 (`shims/platform/include/rsp_scale.h`, which Learn & Play uses
too): below the screen's pixels each frame is scaled up the same way, above them down (supersampling,
[METAL.md](METAL.md#metal-core-shimsopenglsrcmetal)). The drawable and the engine's resolution take that size, and
mouse positions are converted at that scale. Below 1 a division can't give a window's points back from the engine's
pixels, so `rsp_screen_width` and `rsp_screen_height` give the points last set (`rsp_engine.c`); otherwise a window
would be adopted again every 0.1 s.
A window takes any shape, where the original kept it at 16:9 (`RS_WINDOW_ANY_SHAPE=0` does too): the game sets
its cameras from its resolution and lays out its menus to the width, so it needs nothing more
([INSTALL.md](INSTALL.md#window-modes)). The screen saver and display sleep stay off while the game is open, in
a window or full screen: the view holds a display-sleep assertion for its whole life, as the original's does.

## Renderer

The game draws OpenGL 2.1 with Cg programs (Gamebryo) and GLSL 1.20 (Scaleform). Everything goes through
`libRSOpenGL` (`shims/opengl`), which runs it on Metal by default or on Apple's OpenGL; the Cg shim
(`shims/cg`) translates the ARB programs to GLSL. Design, defaults, fallback and status:
[METAL.md](METAL.md).

### Shader corpus

Made at build time from the game files and compiled by the install's warm-up: [METAL.md](METAL.md#shader-translation) and
[METAL.md](METAL.md#safe-load). Every pair the shaders could form is in it. Learn & Play's shaders pair too freely for that:
[its corpus](../windows/DESIGN.md#shader-corpus) has the programs seen in runs.

## Libraries

The game's statically linked libraries are replaced by native builds of the same code (override modules
`zlib`, `png`, `jpeg`, `lua`, `crypto`, `efd`, `dsp`; sources in `shims/game` and
`tools/ws7/recomp/overrides/src`). `shims/libstdcxx` provides the link stub for the system's
`libstdc++.6.dylib`, which the game links, and `shims/libstdcxx/gnu`, the 55 of its names that libc++ and libc++abi
don't export, natively, written from the ABI and tested against the system library ([TESTING.md](TESTING.md)): iOS has
no libstdc++. The released app doesn't link it; built with `RC_GNU_STDCXX`, it does, and `rc_image.c` binds the
game's libstdc++ names to it instead of the system's. `shims/game` has a differential harness that runs the original
x86-64 functions under Rosetta against the rewrites ([TESTING.md](TESTING.md)).

## Audio

The game's Wwise engine has a CoreAudio sink and its own guitar input. The audio override module
(`tools/ws7/recomp/overrides/src/audio_*.c`) replaces their CoreAudio side:

- **Output.** The device runs with a 256-frame buffer (`RS_AUDIO_FRAMES`; at most half the game's own buffer,
  so 128 at `LatencyBuffer=1`, and 128 on an interface that also has inputs, whose buffer the guitar input
  shares and opens at 128), and the game's ring is split so `LatencyBuffer=1` does not crackle
  (`RS_AUDIO_RING_SPLIT`). The Wwise thread is a real-time thread in the output device's audio workgroup
  (`RS_AUDIO_RT`). The game opens its sink once and never moves it, so when the default output changes the
  override stops the game's audio graph, gives its output unit the new device and starts it again.
- **Input buffers.** Stale guitar audio queued from the cable is dropped instead of played late
  (`RS_AUDIO_INPUT_TRIM`). A smaller buffer set on the guitar's device by another program, such as `rs-tonehost`
  at 64 frames, is collected into whole 128-frame slots before the game's input takes it (`audio_chan.c`).
- **The guitar input's channel and gain.** The game's I/O function handles one channel, or picks one of two; of
  a device with more it queues the start of the buffer as it is, a mix-up of channels. A hook (`si_io`,
  `audio_chan.c`) gives it a mono buffer of the chosen channel with the gain instead, and the game's mono path
  does the rest. Settings: `guitar-input.ini` ([INSTALL.md](INSTALL.md#guitar-input)).
- **A mod on the guitar input.** `si_io` is a hook point for mods too. A mod's hook comes after the one above, so it
  has that mono buffer, or the device's own with nothing set, and what it writes there is what the game's note
  detection and tones get. Learn & Play runs the same point from its capture stream (new in 1.18.0;
  [Windows design](../windows/DESIGN.md#audio)).
- **The list of inputs.** Each channel of an interface is an input of its own (`shims/coreaudio/rs_audio_input.c`,
  `audio_devs.c`). The game opens a device per slot, 10 at most, so a channel is a device to it: the list it reads has
  ids that hold the real device and the channel, in priority order, and the import thunks of the calls that take a
  device reach the real one. The device list of Microphone and Direct Connect (Path/Input's AVAILABLE INPUTS) has no
  Real Tone Cable: the game lists every open input there and, for a cable, asks to go to Real Tone Cable mode, the one
  mode that runs it. A built-in fix (`mods_shared.c`, a hook after the hook point `input_list`) takes the cables'
  entries out; the rows left keep their inputs' numbers. Not in Learn & Play yet (its list is not found).
- **An input's level.** Calibration raises the level in small steps until its meter reaches the top. It reaches
  a device through `volm`, which most interfaces lack (so it never finished) and which on the others is the
  player's own setting. So every input but the cable reports a volume of ours (`audio_devs.c`), and the level is
  a gain in the `si_io` hook: 0.375, where the game starts a device, is unity, and 1 is +24 dB. A level saved
  before counts for nothing until calibration has run once (`input-level-calibrated` in the folder keeps that).
  The cable keeps its hardware level and the game's own path.
- **Device identifiers.** Devices get stable identifiers, so an interface is not dropped from Direct Connect after
  another device fails to open, and input devices are listed first (`RS_AUDIO_STABLE_UIDS`; `RS_AUDIO_INPUTS_FIRST`
  applies with the list of inputs off, as the list has its own order). A device whose identifier can't be read is
  skipped (`audio_devs.c`). Two inputs of one name (two identical interfaces) are told apart, as the game finds an
  input by its name alone: the first by its UID keeps the name, a later one is "NAME 2", "NAME 3", before a channel
  is put after it (`rs_audio_dev_number` in `rs_audio_host.c`, Learn & Play's too; the rule, `rs_audio_name_number`,
  is in `rs_audio_input.c`, and Linux names its inputs by it in `dw_audio.c`). The number is a device's place among the connected ones of its name, so with the first
  unplugged the second has the plain name at the next start. The game asks for a name many times a second, so the
  numbers are worked out when the system's list of devices changes and kept until then. A Real Tone Cable is never
  numbered; the players' code tells two cables apart. There is no switch for it, nor for the list without cables
  above: both hold with every setting.
- **The test input.** With `RS_AUDIO_FAKE_INPUT` a capture device that isn't there, "RS Re-ARMed Test Input", is
  first in the system's list, its channels fed from WAV files, plucked tones or silence, so a game run needs no
  guitar ([TESTING.md](TESTING.md#unattended-runs)). Every HAL call the audio code makes with a device goes through
  `rs_audio_hal_*` (`shims/coreaudio/rs_audio_fake.c`), which answers the device's properties and runs its I/O
  functions on a real-time thread of its own at the device's rate; the import thunks send the game's start, stop and
  listener calls there too (`rs_audio_io_run`, `rs_audio_listen`). To the game it is an interface: an entry a
  channel, its own level, the game's I/O function called with a buffer of its channels as the HAL calls it. Without
  the switch the calls go straight to the system's. `RS_AUDIO_FAKE_CABLES` adds Real Tone Cables answered the same
  way, a device each after it, for runs with more than one cable.

The game-independent parts (buffer sizes, real-time threads, workgroups, stable UIDs, input-first order, the input's
settings and gain, the test input) are in `shims/coreaudio/rs_audio_host.c`, `rs_audio_input.c` and
`rs_audio_fake.c`, which Learn & Play shares ([Windows design](../windows/DESIGN.md#audio)). `RS_AUDIO_LOG=1` logs
the setup.

### Your own plug-in

rearmed-mods' ToneHost add-on plays the guitar through an Audio Unit in place of the game's tones, with a host of
its own beside the game. Its mod is the game's side: on a tone change the game sets each knob of the gear as a
Wwise RTPC by name, ahead of the change, and the mod passes them to the host (the hook point `ak_set_rtpc_name`)
and keeps `Mixer_Player1` at 0. The one change here is the 64-frame collection in `audio_chan.c`
([Audio](#audio)). The game's own tones don't get faster: Wwise's 256-frame blocks set their latency.

## Video (Bink)

The game plays its videos with Bink 2 (`libBink2Macx64.dylib`). `shims/bink` replaces it with a decoder on
a minimal static FFmpeg 7.1.2 build (downloaded and checksum-verified at build time).

## Steam

`shims/steam` is a drop-in `libsteam_api.dylib`. It runs in stub mode, which the launcher sets and the app defaults to:
no Steam client, Steam Cloud as a local folder (`steam/<account>/221680/remote`, seeded once from your Steam saves
without `crd`), the identity from `loginusers.vdf`, the base game, the installed DLC and 248750 (the DLC custom songs
carry) as owned. See [shims/steam/README.md](../../shims/steam/README.md). Learn & Play has the same behaviour from the
same code ([Windows design](../windows/DESIGN.md#steam)).

The game mounts a `dlc/` archive only when the AppID in its `appid.appid` is a DLC Steam lists and reports installed, so
custom songs that carry another AppID (or 248750, for an account without it) would not show.
`tools/play-native/gamefiles.py` reads the AppID of every archive in the copy's `dlc/` at each copy and refresh and adds
them to `RS_STEAM_DLC` in `game/.rearmed/steam.env`. Done at install rather than in the Steam layer: no psarc reading in
the game process, and one implementation for both editions.

The songs of `rs1compatibilitydlc` need more. The archive comes with the game and carries the base AppID, but each song
names the DLC of the first Rocksmith it came from, and the game asks `BIsSubscribedApp` for each and hides the songs of
those not owned. The editions keep that rule: a song shows for a DLC that counts as owned, and for no other, with the
CDLC skip on or off. Steam installs nothing for these DLC, so a copy or refresh looks in every place that can say who
owns them (`rs1_owned` in `gamefiles.py`), and one yes is enough:

- **The Steam client**, when the edition's account is the one signed in: a process of its own asks
  `BIsSubscribedApp` through Valve's library with the game's AppID, as the game would, and is gone before the game
  starts. `.rearmed/rs1-owned.json` keeps the answer for a refresh with Steam closed or on another account. Valve's
  library names each interface's accessor by its version, and a Steam update moves those on, so the asking takes the
  newest one there is; the account comes from the same library, or from Steam's log when the library has no way to it.
- **The account's ownership tickets** (`localconfig.vdf`): a ticket for the DLC itself, or the DLC list in the ticket
  of the game or of the first Rocksmith.
- **Steam's package cache** (`appcache/packageinfo.vdf`): a package that has the DLC. Steam keeps there the packages
  of the licenses of the accounts that signed in to it, so this needs no running Steam; it says an account of this
  Steam owns the DLC, not which.
- **The first Rocksmith installed by Steam**: the DLC of its installed depots, in any Steam library.

The sum goes into `RS_STEAM_OWNED` in `steam.env`, which the Steam layer reports through `BIsSubscribedApp` only: as
with real Steam, these are no DLC of this game. The copy says what each place found, one `Rocksmith 1 DLC:` line each,
and names every DLC that counts with its songs and the places that have it; `.rearmed/rs1-dlc.txt` lists every DLC of
the archive. AppIDs set by hand (`RS_STEAM_OWNED` in `options.env`, the installer's "First Rocksmith DLC list (for
tests)") are a test's way to make a DLC count: the launcher adds them to the copy's, where a value set by hand takes
the place of the copy's for the other three keys. It logs how many count at each start
(`[steam] first Rocksmith DLC counted as owned`).

## Online services

The game never reaches the network. Three layers see to it: the offline Steam layer ([Steam](#steam)), the online stub
and the network guard.

**The online stub.** The game's Rendez-Vous/Uplay layer is replaced by an offline one (the `online` override module:
`shims/game/src/online_stub.cpp`, `tools/ws7/recomp/overrides/src/online_glue.c`): no login is started, Enter on the
title screen goes straight to the profile list, and requests get the answers the game gives when Ubisoft's servers are
unreachable. `crd` is never read.

**The network guard.** `tools/ws8/netguard` is inserted into the game at every launch (the launcher refuses to start
without it). It refuses every connection and datagram that is not local (`connect`, `connectx`, `sendto`, `sendmsg`; an
address shorter than its family's counts as not local), every host-name lookup but `localhost`'s (`gethostbyname`,
`gethostbyname2`, `getipnodebyname`, `getaddrinfo`; the reverse lookups `gethostbyaddr` and `getnameinfo` for an address
that is not this machine's) and every attempt to open a web page (`system` and `popen` of a command with a URL of any
scheme, a `www.` address or the `open` command), and logs each to `logs/netguard.log`. It does not cover the resolver
library, dns_sd or CFHost, which nothing of the game or the port calls; an address from them would still be refused at
the connection.

A start that is not the launcher's (the game's app opened from the Finder or a debugger) has no guard inserted, as dyld
inserts only at a start: the app then starts itself again with the install's `libnetguard.dylib` inserted
(`netguard_start` in `rc_main.c`), and does not run when the guard still isn't in the process. A build with no install's
guard to find (a build folder's tests) says so in its log and runs with the other two layers. Learn & Play starts again
with the same guard when it has mods to load ([Windows design](../windows/DESIGN.md#online-services)).

On iPhone and iPad the guard is narrower. iOS can't insert a library, so the runtime binds the game image's imports of
the guard's names to the guard's own decisions (`ios/mac/rc_ios_bind.c`), with the same log; native code linked into
the app (FFmpeg, the app's own) is not covered at run time, and `ios/check.sh` checks it at build time for an import of
those names instead. The app loads no mods ([ios/README.md](../../ios/README.md#the-mac-game)).

**What the launcher passes.** The launcher gives the game four keys of `game/.rearmed/steam.env` and no others
(`RS_STEAM_DLC`, `RS_STEAM_OWNED`, `RS_STEAM_LANGUAGE`, `RS_STEAM_ID`): the file never chooses the Steam layer's mode,
folder or library, or keeps the stored credentials. Each is passed unless it is set already (`options.env`,
`launchctl setenv`), except `RS_STEAM_OWNED`, where the AppIDs set by hand are added to the file's
([Steam](#steam)). The game's `Rocksmith.ini` is the one it saved itself (the first
time, the copy of the install's), with `[Net] AutoLogin=0` and `[Renderer.MacOS] DisableBrowser=1` forced at every
launch, also in a file that lacks the key or its section; with no file at all the launcher writes one with just those.

## Input

The shell (`rsp_shell.m`) hands key, pointer and focus events to the engine through the game's own input
function and `SetAppFocus` (the hook points `input_sink` and `set_app_focus`), and adds the keyboard keys the
original lacked ([INSTALL.md](INSTALL.md#keys)). Learn & Play's input is a layer of its own
([Windows design](../windows/DESIGN.md#input)).

**Quitting.** Command-Q and the close button ask the engine to quit (`rsp_request_quit`: the ServiceManager's quit
byte), as EXIT GAME does from the game's own menu. The frames go on while the services shut down, and when the engine
says it is done the frame thread runs the game's shutdown (`game_shutdown`, from the main controller's `dealloc` as in
the original) and ends the process (`rsp_exit`). That shutdown's last check, of the game's JSON tables, crashed when the
quit came while the profile's gear was loading; the built-in fixes keep it from doing so
([A clean quit while the gear loads](#built-in-fixes-and-mods)).

## Built-in fixes and mods

Each fix is a native replacement of a game function or a hook on one, with a switch
([INSTALL.md](INSTALL.md#settings-and-switches)). `RS_MODS_LOG=1` logs what they apply, as `[rs-mods] ` lines in the
edition's log. The sources are in `tools/ws7/recomp/overrides/mods`:

- **One source for both editions.** A fix that needs nothing of one game alone is written as a mod is (`rc_mod.h`): it
  names the game's functions and fields and looks them up when it runs, so the same file is built into both apps.
  `mods_shared.c` has the switches, the log, the start (`rs_mods_start`: it reads the switches, raises the open-file
  limit and adds the hooks), the intro skip, the song ownership during a mount, what the two batched DLC mountings
  share (the song manifests, the loader thread's pause, a step's file questions), Player 2's saved input and Skip Tuner
  in the Guitarcade;
  `framerate.c` has the frame rate fixes. This edition starts them from a constructor, as the launcher has set the
  environment by then.
- **Each edition's own.** The batched DLC mounting loop, the Auto Save skip, the Direct Connect overlay's file open, the
  path cache, the number hash and the signature skip sit where the two games' code differs. This edition's are in
  `mods.c`, with four only it needs (the keys, the thread priority, in `fftsetup.c` the FFT setups and in `quit_tables.c`
  the quit's JSON tables): a function named in
  `tools/targets/names/overrides/mods.list` is left out of the translation and defined there, and the rest are pre hooks
  on hook points. Learn & Play's, and why each differs: [Windows design](../windows/DESIGN.md#built-in-fixes-and-mods).

What each does:

- **Built-in fixes** (`RS_MODS_FIXES`, `RS_MODS_BYPASS`): the rs-mac-fixes behaviours and the RSBypass signature skip.
  - Batched DLC mounting, the faster loading with a large library: the DLC coordinator's update runs its install step,
    which mounts one archive, for `RS_MODS_BUDGET_MS` a frame (default 50) instead of once. A step is a third of what
    puts an archive's songs in the lists: it opens the archive, asks for its song manifest and queues its package; the
    update's head, which the game calls once a frame, loads one package a call; and the asset loader thread reads the
    manifest, which the game takes in on its own thread. The menu's "Enumerating downloadable content..." and the
    song lists' filling in follow one flag, which the step that finds the list empty clears. So the loop does four
    things beside the steps:
    - it calls the head until nothing is left to load before the next step, so a package is loaded before the next
      archive is opened, several a frame;
    - while archives are mounted, the loader thread's pause between passes is 0.2 ms, not the game's 10 ms (the
      thread's loop is replaced; a pass ends at the first file it finishes, so the game's pause reads 85 manifests
      a second at the most);
    - if manifests asked for are not yet answered when the list is empty (two mid points count them), the flag is
      set again and held until they are, or until none has come for 5 s;
    - it keeps a step from growing with the library. Mounting an archive, the game asks its file system for the
      hash file of each of the ten shaders in its shader cache (`data/Shaders/Generated/NAME.sha1`), should the
      archive bring a newer one, and the file system asks every archive mounted there in turn: 2 ms a step with a
      hundred archives mounted, 19 ms with 2,300. Within one mounting, a question the step before had "no" for is
      asked of the archive this step mounted alone, by the game's own call on it (two more mid points, `fs_mount`
      and `fs_exists`); a "yes" goes to the whole file system after all, and at the mounting's end every question
      is asked of the whole file system once more, a different answer switching this off for the run. A step taken
      one a frame (`RS_MODS_BUDGET_MS=0`) asks as the game does.

    An enumeration the game starts while the flag is held (ENUMERATE pressed then) ends the hold: its archives are
    stepped from the next frame, and the manifests still to come are waited for with its own.

    Steps alone left packages and manifests behind: the text went with songs still coming into the lists and the
    menus slow to answer, for 2.7 s with 147 archives and for 33 s with 2,326 (1.16.0: the text for 24 s, and a
    song list opened 3 s after it had 1,227 matches of 2,037). Now the text and the last song end together, after 5 to 8 s
    with 2,326. The first of the four is this edition's own (`mods.c`: the packages the game has left to load,
    `dlc_package` and `dlc_package_queue`), and so is the replaced loop of the loader thread; the other three are
    one source with Learn & Play (`mods_shared.c`), whose loop waits for each mount in its own way, there because a
    step taken too early drops an archive ([Windows design](../windows/DESIGN.md#built-in-fixes-and-mods)). This
    game's steps drop none either way (checked in 1.16.0: [TESTING.md](TESTING.md#unattended-runs)).
  - The open-file limit, which the batched mounting needs: a large library has more archives open than the 256
    descriptors of an app started from Finder. The shared start raises it.
  - The song path cache: every mounted archive's file checks take the MD5 of the same paths again, under the path
    table's lock. The fix keeps the objects of 1,024 recent paths.
  - The number-table hash: the game hashes a double by its integer part, so every value in [0, 1) lands in one bucket.
    The fix hashes the value's bits.
  - The RSBypass signature skip: the song loader's call of the DSA verifier answers true, so unsigned custom songs load.
    The verifier's other caller keeps the real check.
  - This edition only: the keyboard keys the game's character table lacks and the End key in menus; and worker-thread
    priority, where macOS takes only the two of the game's values that put a thread at the bottom of the scheduler, so a
    request below the default gets the default; and the FFT setups (not in rs-mac-fixes): the note detection makes a
    vDSP setup for each song it starts and destroys none, about 1 MB a song for the whole run, as the original does.
    The game's import thunks for `vDSP_create_fftsetup` and `vDSP_destroy_fftsetup` ask the fix first, which makes
    one setup of each size, keeps it and hands it out again (a setup is tables for a size, never written after it
    is made), and leaves a destroy of a kept one undone.
- **No intro screens** (`RS_MODS_INTRO=0` plays the intro; shared, a pre hook on `boot_intro_update`): the boot service
  ticks the intro movie (logos, legal screens, intro video) in its boot phases 2 and 3 and shows the title only once the
  intro has ended. The movie's model is loaded as usual, but the movie is never started: the tick reports "not busy"
  until phase 3 has done its steps (archives mounted, venues), and then the intro takes the transition of the game's own
  skip key. Both parts matter: without the model loaded, or with the intro ended before phase 3's steps, the title
  screen never gets its menu movie.
- **Auto Save warning skipped** (`RS_MODS_AUTOSAVE=0` shows the dialog; a pre hook on `autosave_warning`): on
  `OnSignInFlowComplete` the game's UI event handler restores the player's input mode, shows `RS2AutosaveWarning` and
  starts a 4 s timer. The hook does the first and leaves out the rest: it stores a token in the handler's dialog slot
  and a zero in the timer, so the next tick goes on, as it does when the dialog's time is up. A NULL slot would stop the
  flow on the profile screen.
- **Two players on any input** (`RS_MODS_MULTIPLAYER=0` is the original). Two rules of the game's made two players need
  two cables. The Multiplayer screens ask whether Player 2 is in Real Tone mode and set them to it when not; here a
  profile on Direct Connect or the microphone counts as in the right mode (a pre hook on `input_mode_is_cable`, this
  edition's own). And a saved input is restored for Player 1 alone, while Player 2 takes the first free slot; a shared
  pre hook on `input_bind` finds Player 2's saved input first. It has to be that early: moving the input of a running
  stream crashes the I/O thread. A slot that Player 3 or 4 kept from another run is given up to Player 2
  (`rs_players_give_up`). A Real Tone Cable saved as Player 2's Direct Connect or microphone input is not
  taken (the game's own binding gives a cable to the cable mode alone, `input_cable_slot`), and the log says so. The menu overlay rewords the notice MULTIPLAYER INPUT SUPPORT, which said Player 2 must
  use the cable.
- **A third and a fourth player** (not released; a beta, `RS_MODS_PLAYERS`: 4 by default, 3, and at 2 or any other
  value nothing of it is read or run; [PLAN.md](PLAN.md#next-work) has what is there and what is left). So far the
  sound's data. The game opens its two main sound banks through FrontEnd_OpenFile, as `data/audio/mac/init.bnk` and
  `core.bnk` (after a try in the language's folder), and the tone manager's settings come from a `cacheN.7z`. With the
  switch on, the hook that opens the menu overlay's files opens `patchupdate/players/audio/mac/<name>` and
  `patchupdate/players/cacheN.7z` first (`rs_mods_players_name` in `mods_shared.c`), which the overlay holds when it
  was made with the same switch (`cache_overlay.py`'s `plan_players`, with `bank_players.py`): the banks with
  Player 2's buses, effects, parameters, input sound and events twice more, and `ToneManager.audio_nodes` with four
  entries. A bank the overlay doesn't have is the game's own, with a line in the log. Off with `RS_MODS_OVERLAY=0`, as
  their pages are the overlay's, and with `RS_MODS_MULTIPLAYER=0`, the original rule for two; and where a copy has no files
  of theirs (`Update/game_split.psarc`: an `audio.psarc` or a cache they can't be made from) the launchers start the game
  for two and say so (`players_overlay` in `launch.sh` and `lp_main.c`, `prepare` in Linux's `rs_install.py`). `rs_mods_start`
  sets `RS_MODS_PLAYERS` to the number the run has, 2 to 4, which a mod that reads it goes by (rearmed-mods does).
  Refused, with a log line, on iPhone and iPad (`players_here` in `mods_shared.c`). Learn & Play takes it, with the
  same code and its own banks (`audio/windows`), names, edits and mid points
  ([Windows design](../windows/DESIGN.md#built-in-fixes-and-mods)); Linux takes it too. Their inputs (`players.c`, the
  same switch; `RS_MODS_PLAYER3_INPUT` and `RS_MODS_PLAYER4_INPUT` each name an input as the game lists it,
  `<device> channel <n>` for a device with several). The game gives each input an id (0 and 2
  the two guitars, 1 and 3 the microphones, 5 none), each of its ten slots of open devices serves one id, and its
  detection service has a note detector for ids 0 and 2. Players 3 and 4 get the ids 6 and 8, which no code of the
  game's gives a meaning. After each bind of the game's (`input_bind`), and twice a second while a player has no
  slot (the game's first binding passes no hook point), the slot of the named input gets the player's id unless a
  guitar has it. A detector is made for the id first, by the game's constructor (`detector_init`), and the game's
  two lookups give it out while the id is in a slot: `play_detect_input`, by 91 calls, and `detect_for_input`,
  the same as the service's method, which the feed of an input's sound calls on the I/O thread. Both are hook
  points for it. The sound: the input manager starts a slot's sound from the names of two events, so at the frame
  after the game starts Player 1's (`Play_Player1_Input`), or after a player gets a slot later, it is asked to
  start theirs with `Play_Player3_Input` and `Play_Player4_Input`, the bank copies above; for a slot that plays
  already it says yes and does nothing. A detector's listening parts are made when a song starts the input, below; their
  sound is not stopped when Player 1's is, but it plays only while Player 2 is signed in, the game's own sign of
  Multiplayer, so that who plays alone doesn't hear a player kept from another run. Their profiles: the database service keeps a list,
  Persistent.Profiles, of one property object a player, and every option the game reads for a player (input mode,
  path, hand, Override to Max, 134 calls of one lookup) is that list's entry at the player's number. Its setup makes
  two entries and calls twelve per-player setups with the count 2. The edit group `four_players` makes those counts
  4, and at the mid point `players_profiles`, before the first of them, `players.c` adds two entries made as the
  game makes its own: both players then have a profile of defaults. A saved profile for one
  (`RS_MODS_PLAYER3_PROFILE`, `RS_MODS_PLAYER4_PROFILE`: its name) is read, and written back. The game's own way
  stops at two players in every layer (the profile list's command and the profile service refuse a third, and the
  object that loads and saves a player's file exists for two), so it is not used: the
  game's storage reads and parses a file of the save folder (`profile_storage`, as the service has it read
  `LocalProfiles.json`), that list gives the id of the profile of that name, and the members of the profile's own
  file are merged into the player's entry, over the defaults. What the player changes is in that entry, and goes back
  to the same file by the game's own code: the text the game's save makes of a player's entry (`profile_text`, which
  `GRProfileSave` calls with the player at +4 of its request) and the game's write of a save file (`save_file_write`,
  SaveSystemIO's: packed, encrypted and handed to the Steam storage's `FileWrite`, the app's copy of the saves). That
  is done after each save of the game's for players 1 and 2 (`profile_save_now`, which is the moment after a song, at
  CONTINUE on the options and the autosave), and before another profile is chosen for the player, for a profile whose
  text is another than at its read or its last write. The write's `done` is the game's own for its saves, given no
  context, so it frees and counts nothing. Never written: a profile another player has (the other of ours, or Player 1's
  or 2's, by the names of the save files the profile service gives theirs, `signin_save_name_slot`), one not read whole,
  any file but the one it was read from, anything while the Steam storage is not the Steam layer's own (it is looked up
  by `SteamInternal_CreateInterface` and has to be in the layer's image) or the service would write past it
  (`signin_cloud_slot`), and a profile read into an entry that has had another's in this run: the merge leaves in the
  entry what the other profile has and this one lacks, so the next run, which reads it into a fresh entry, writes it
  (the log says so once). Before the first write of a file in a run, the file as it is is kept beside it, its name and
  `.before-players`, with a line in the log. The input mode set in memory for the player's input (below) is in what is
  written. In the menus (`players_menu.c`) the Multiplayer options have a page for
  them. The game's screen is a list of rows from its definition, five a player, which its movie draws a panel a
  player for without scrolling, and its class fills by one function a player (`mp_options_player_rows`, called
  with 0 and 1), which looks for the rows named for the player's number plus one and does nothing when there are
  none; a row then carries its player's number, and a change goes to that player's profile by it. So the overlay
  made with the switch adds two stages of the same class and movie to the menus' manifest (`MP_Options3` with
  rows named for Player 3, `MP_Options34` with Player 4's too; `edit_players_options` in `cache_overlay.py`) and
  a mark in the action of the game's CONTINUE; at the mid point `players_options`, where the class is about to
  fill the rows, the fix sends a marked CONTINUE to the page of the run's count, and on such a page calls the
  game's function for players 2 and 3 and puts the name of the profile read into the name row's label (the
  movie has the name's own text for players 1 and 2 alone). Every player also has a row the game's screen
  doesn't: OVERRIDE TO MAX, the `DDOverrideMax` of the profile's options, which the game offers in a song's
  pause menu alone. The overlay makes the row from INVERT STRINGS' (`MaxP<n>`, a slider of NO and YES), and as
  the movie draws a row at its place in the order and a panel has room for five, a player's six rows share
  the five places. The game shows and moves the slider as any of the page, and knows no more of it: where the
  rows are filled the fix sets it from the player's profile with the game's own calls (`ui_find`,
  `profile_get_bool`, `ui_slider_set`, `ui_slider_refresh`), and at the mid point `players_options_row`, where
  the page hears of a slider that changed, one named `MaxP<n>` is written to that player's profile
  (`profile_set_bool`). CONTINUE then saves it with the profile for players 1 and 2, as the rest of the page.
  The handler marks the player of a row that changed in a byte for each of the game's two (page+0x402); for players 3
  and 4's rows that is past them, into padding here and onto the first meter in Learn & Play, so the mid point
  `players_row_marked` leaves their marks out.
  The main menu closes MULTIPLAYER while Player 1's input is Disconnected (0x100357380 each frame, and again as the
  button is pressed, 0x10035d340, by the byte it keeps at +0x4ca), as the game's Multiplayer has no input to give. With
  the switch each player has an INPUT row on the options, so it stays open (`players_menu.c`: `main_menu_access`,
  `main_menu_select`); the Tone Designer, closed by the same rule, is left closed.
  Players 3 and 4 also have PROFILE on their page (`ProfileP<n>`, made from the name's row): a slider with no
  words in its definition, whose places are "-" and the saved profiles in the game's order, worded by the fix
  where the page would word it (`ui_slider_text`). The one chosen is read into the player's (the one it had is written
  first, if it changed), and
  the player's rows are filled again as the page's build fills them: the game's function with the four sliders
  telling the page nothing (their `ui_slider_changed` emptied for the call), then the page told of each
  (`mp_options_row_changed`). Told as they are set, the page takes the path's row for the player changing the
  path, and gives the profile that path's first headstock before the headstock's row is read. The movie keeps
  the reach a slider was made with, so the row has sixteen places, and a move past the last profile is put
  back. The row is also who plays: a player with a profile is in, one at "-" is out, and they stay in order
  (Player 4 has a profile only while Player 3 has one, and loses it with Player 3's), so two, three or four
  play by the profiles chosen (`rs_players_playing`), up to the switch's count, with no count asked. INPUT (`InputP<n>`) is made the same way: "Disconnected" and the game's inputs
  by their names (the manager holds its ten one after another, `input_first`, `input_size`, each with its
  device's name, `input_name_slot`; inputs of the same name, as two Real Tone Cables are, are numbered in that order,
  "Rocksmith USB Guitar Adapter 1" and "… 2", where the game's own lookup by name finds the first alone; that lookup isn't asked for these players, as it takes all ten
  to be there, and an input kept from the last run is looked for before the game has made them). The one chosen is the player's from then on, in place of
  `RS_MODS_PLAYER3_INPUT`'s: the slot the player had is given up and its sound stopped, and the new one gets
  the player's id, detector and sound as at the start. An input another player has is passed over, on to the
  next free one, and with none that way the slider goes back. It is kept for the next run. Only a player who is in keeps
  an input from the others (`is_in` in `players.c`; also one whose profile is still looked for at the start): one who
  goes out lets go of the slot, its sound stopped, and keeps the name for when they are in again. One who is out and
  chooses an input has its slot for the meter while the page is shown, unheard, and anyone else can take it. Players 1 and
  2 have INPUT on the game's page, and theirs is their profile's, as the game's own Options writes it: Real
  Tone Cable, Disconnected, then each input but a Real Tone Cable (its place is the first) as the profile's Direct
  Connect input, and each of those again as its microphone, "Mic: NAME", the list players 3 and 4 have. An input another
  player has is passed over for them as well (`game_can`), and so is Real Tone Cable while every cable is another's. The
  row shows what the player plays on: where the input the profile names is another player's, the game has given the guitar
  the first free one, and that is shown (`rs_players_game_has`), with nothing written for it. When Player 2 signs in as
  another, the guitar would keep the slot it has while that fits the mode, so it is given the input the new profile names
  first (`game_take_named`). A choice is written to the profile (`profile_set_u8` with the mode's key, `profile_set_string`
  with the input's name) and put to work as the game does after it has written a mode (`input_mode_changed`,
  `input_mode_apply`: the player's sound stopped and started). The game keeps the slot a guitar once has
  whatever the profile then says (it binds an input that has none), so the fix moves the guitar's slot to the
  input chosen, or gives it up for a mode without one. The game saves the profile.
  The Multiplayer screens ask whether Player 2 is on a Real Tone Cable as they are built (`input_mode_is_cable`), and
  of one who is not they keep the mode (`CachedInputMode_<user id>`, given back and forgotten as Multiplayer is left
  or the profile signs in) and write Real Tone Cable. Two players on any input answers for a microphone and Direct
  Connect; with the row there, the players' hook on the same point answers for Disconnected too, or that choice
  would last until the page is next built. Nothing of the game's writes Player 1's mode but the player's own choice
  and that giving back, and players 3 and 4's input is not the game's to write.
  With more than two players the game's two warnings of two Real Tone Cables ("We don't know which cable you are
  using"), the dialog `TooManyGuitarInputs` at the tuner and the notice 34872, are not shown, as each player has
  chosen an input: their screen (0x1000e11a0) asks `too_many_inputs` before each, and from there (its return
  addresses `two_cables_dialog_ret`, `two_cables_notice_ret`) the answer is no and the notice's byte
  (`two_cables_notice_due`) is cleared. Elsewhere, and with two playing (`rs_players_playing`, whatever the switch
  says), the answer is the game's.
  A song for them (Play a Song; `players_song.h` says which file has what). *The games* (`players_song.c`): a song of
  the Multiplayer menu is a split game, a small object that makes two Learn a Song games, gives each its player's part
  of the song's definition (`Player1`, `Player2`) and passes every call on to both; a number (`game_part_set`: 1, 2, 0
  between) says whose part is worked on, and what is made then is that player's. Players 3 and 4 get a part each in
  the definition (the second's, with their number and arrangement) and a Learn a Song game each, made, loaded,
  updated, paused, asked and ended by hook points on the split game's own methods, which knows nothing of them. The
  moments of a song at which each of the two waits for the other wait for all. Their arrangement is what the game
  picks for their profile's PATH, as the song's page has no choice for them. With three playing there are three games,
  and no hidden fourth.
  *The scene* (`players_scene.c`): the second player's place in the world, camera and starting object are three
  entities of `base/game_split.psarc`. The overlay made with the switch has a copy of that archive with three more for
  each of players 3 and 4 (`plan_players_scene`), `Update/game_split.psarc`. The engine opens the archive as a file,
  so a file provider (`rc_file.h`) gives it the copy's bytes. Without the copy a song is for two, with a line in the
  log. The same overlay lengthens the lists of two in what a song keeps for each player (`edit_players_session`).
  *The picture* (`players_view.c`): everything drawn is in a group, 10 and 11 for the two players', and each of the
  two has a view (a list of what is drawn) and a click (a view drawn through a camera into a part of the screen).
  Players 3 and 4 have groups 12 and 13, a view and a click each, put after the game's in the same step of the frame.
  Four highways are a quarter of the screen each; with three, the first has the lower half and the other two the upper quarters (`rs_players_layout`). A
  click has two rectangles, where its picture goes and what is seen of it, and only the second changes: the glow of
  the strings is a step of its own that takes every picture for a whole screen, so each is drawn over the whole of it
  and gets to its place in the camera, whose frustum is made as much wider as the place is smaller (`rs_players_see`).
  The game hands OpenGL a scissor box and never turns the test on, as two pictures one above the other don't meet;
  here it is on for a click that has a part of the screen, and off before the next target is begun, whose clearing it
  would cut. The room's four steps are off, so the highways are on black, and the guitars' heads are hidden.
  The scene's lights go by the groups too: a thing that appears before its group is set gets all of them, and the
  light service takes off again those out of reach, for groups it has as a player's, so `four_players` adds 12 and 13.
  Left on, they were for a shader the game doesn't have: gray dots on the fretboard, and gray squares for the arrows
  that say which way a wrong fret was off.
  *The view of a highway beside another* (`players_camera.c`): there are two, chosen with **Highways side by side**
  (`RS_MODS_PLAYERS_VIEW`). *Normal* is the game's own: its camera and the whole of its picture in a quarter of the
  screen, where the frets are half the size they have with two players and the picture's upper half is empty.
  *Optimized*, the default, shows a piece of the neck of one width, 9.5 frets as wide as those by the nut (the game's
  own picture has 13 at its closest), and as much of the height as has the highway in it, so that the highway fills
  the quarter from under the bar of the song's phrases to the frets' numbers. The game works out for each frame which
  frets are played now and in the seconds to come, and where they are in the world (`song_camera_range`); the frets
  of its neck get narrower up the neck, so places are counted along the neck in the world and not in frets, and a
  piece has more frets in it up there. From that list a place on the neck is chosen that does for as many of the
  coming anchors as fit together, and the view stays there, with nothing moving, while what is played is near it.
  For a jump the view opens to include the hand still playing and the first new position together, then closes
  on the new place once it is played. The centre and width ease together from the size already on screen
  (`rs_players_place_for`, `rs_players_follow`). What lies a little outside and is soon over needs no move, and by the
  nut the picture ends a little before the nut, with room for a chord's name there, so one place does for the first
  eight frets. A hand that goes to and fro, or far and straight back, is not followed: it has a larger piece with all
  of it in, still, until one place will do for the next six seconds. Widening changes the proportions by at most
  5% from the close view. The extra height is shared above and below the highway. A place is chosen once for
  that stretch. The game's camera is told of that place in place of its range, so it stays as close as it gets, and
  each frame puts it straight in front of the place with its right axis along the strings, keeping the pitch
  of the game's camera. With four, the lower two quarters have no bar
  of the song's phrases over them, only the lyrics at the left, so their piece is smaller, 0.87 of the upper two's
  (`rs_players_scale`), and their highways reach up to under the lyrics; a place and its moves are chosen as the upper
  two's are, and only what the piece has whole to either side is less. That goes by where the quarter is, so a bass,
  a left-handed player or strings upside down there get the same. A highway that has the whole width (Player 1's
  with three) keeps the game's view in both.
  *The guitars* (`players_guitars.c`): the neck and strings come from a keeper with two places. Players 3 and 4 have a
  keeper each, a copy with empty places whose second player they are, worked with the game's own methods, the one
  that loads the packages the parts are in included.
  *The tones and the listening* (`players_tones.c`): the tone system keeps all it has for a player in pairs, some with
  no room after them. The edit group `four_players` makes the object larger, puts those pairs at its end with room for
  four, and raises the counts; every reader of a moved field has to be among the edits, also those outside the tone
  system (one missed read kept players 1 and 2 on their first tone). Their tones' definitions are in a store of their
  own, their effects are made from Player 1's stored ones, listening to `<knob>_02` and `<knob>_03`, and the detector
  is tuned from their own profile and arrangement. A change of tone ends when the player's rack of gear in the room
  has it; players 3 and 4 have no rack, so theirs ends when the tone is on. With the song their tones go and their
  detectors stop, as the game has it for its two. Where the edit group is off (Linux, when one of its edits could not
  be written), the tone system is the game's size and nothing of players 3 and 4 is read or written in it: they have
  no tones, with a line in the log.
  *The tuner* (`players_tuner.c`): the game's stage for two is shown twice, for players 1 and 2 and then for 3 and 4,
  with their profiles, inputs, names and own necks; inside an event sent from there the answers are the game's own.
  Players 3 and 4's guitars are made as their turn begins and emptied as it ends, because making a guitar seems to hide
  those already on the screen; the song makes its own. A skipped tuner is ended with the game's own `tuner_end` before
  it is let go, since it has picks in the picture and a light in the guitar's list. The pause menu's tuner has the
  game's picture for two, pair by pair, and the song's highways come back as it is left. The objects' effects (the
  strings' glow, the headstocks' mask) are drawn once for each camera their step was given, over the whole picture,
  and it has Player 3's from the song; for the second pair the game's two guitars go back to the song's cameras of the
  two halves. While the tuner is on, those cameras that no half draws with look far to the side and see nothing, set
  so again each frame, and are given back what they saw as the tuner is left.
  With three playing the second turn's lower half is nobody's: for each frame its click is off and its camera, the
  song's of Player 2, sees nothing, or that half would show Player 2's neck with the song's highway.
  The switch for a bass played on a guitar works for the pair that is shown, and a Disconnected player is left out, as the
  song's page of the game does; a microphone is tuned.
  A stage with one of the game's two left out has to be let onto the screen, and kept from going on before it is there.
  The menus ask a stage each frame whether it has come (its vtable's slot 11), and the tuner's (0x1008abda0) says no
  while either of its two has no tuner or one that isn't ready (+0x11): with a tuner let go as the stage is made, it
  stayed behind the song's page for good, its other tuner at work unseen. When that one had ended, the stage went on
  to the song from there, and the game's menu (its update 0x10036be00) kept the stage's view among those coming in: a
  view that leaves waits for those to have come, and the top view has the buttons only when none comes or leaves, so
  from the song on nothing took a key (no pause, no Riff Repeater; the results went on by their 20 seconds, and the
  song's page after them was dead). Player 2 on Disconnected with a third player playing did it. `tuner_stage_in`
  now answers for a stage with a player who has ended and has no tuner: the stages' own answer (`ui_stage_in`), and
  the wait for the tuners that are there. And `tuner_stage_complete` is put off, to be asked again the next frame,
  until the stage has been on the screen (its state 0x12, or 0xf) since it was made. Not after that: the answer to
  Skip Tuner's question ends the stage in one frame, in which the stage is coming back from under the question (9).
  The lines of each player's tuning at the stage's right ("E STANDARD") are the stage's data, written as it is shown
  (0x1008aa720, from the tunings it keeps for the pair at +0x274 and +0x28c), but the movie's `TunerScene` made their
  texts once and had nothing that wrote them again with new data, so the second turn kept the first pair's. The
  overlay's edit of `tunermenu.gfx` (`edit_tuner`) gives it the `UpdateTextFields` that the scenes' base calls when
  there is one, which writes each line's text and its place again. The stage tells its movie of its data (OnChange, by
  `ui_stage_state` 0xf, in the base update 0x1002f1620) only when a part of it changes; for the second pair
  `players_tuner.c` sets that state once the stage is on the screen with nothing new to show, and empties an absent
  player's line after each time the stage is shown.
  The session keeps the tuning a song has for a player by their instrument, a guitar's or a bass's
  (`player_instrument`, by the table `player_instrument_fixed` before the profile), and the table has nothing for
  players 3 and 4: it is made to say "ask" for them before their tunings are kept (`rs_players_instruments`), not when
  their guitars are first made, which is later. Before that the first song of a run kept a bass's tuning as a guitar's,
  and the tuner, which looked for a bass's, had E standard for it.
  Calibrate in the second turn opens the game's calibration page for two (`UIMenu_CalibrationMeter`, vtable 0x101809798,
  the stage `CalibrationMeter_MP`) for players 3 and 4. The page keeps everything by the player's number (0 and 1): the
  input of each at +0x440 (0 and 2, from its maker 0x100658b50), and from +0x280, 0xe0 a player, the names of the sound
  parameters it sets (`P%d_InputVol_CalibrationSwell`, `..._Calibration`, `..._Calibration_Return`, `P%d_NoiseFloor`) and
  the events it posts (`InputCalibrate_Start_P%d`, `_Stop_`, `_Full_`). It writes the result into the player's profile
  with `profile_set_float` (0x1001c1bd0) under `NoiseFloor` and `InputVolumeCalibration`, each with `Bass` after it for a
  bass, as `input_levels` reads them, and reads its meters from the input's detector (0x100232250, by
  `play_detect_input`). So as it takes its data (`calibration_load`, slot 5) the inputs become players 3 and 4's and the
  names say P3 and P4 (the same length, changed in the page's own text), and while its methods run (slots 6, 7, 8, 12,
  18) the profile of player 0 and 1 is that of 2 and 3, as for the stage. It is theirs only when it is made within three
  seconds of a button pressed in their turn; else it is the game's. With three, the page's own byte for two players
  (+0x4b4, the movie's `IsMultiplayer`) is cleared once its two meters are made, so it waits for Player 3 alone and the
  second meter, its name empty, is nobody's. As it goes, the stage is shown again for players 1 and 2; at its first
  frame with nothing new to show the stage is completed, which begins the turn of players 3 and 4 again whether or not
  they have tuned. The parameters `P3_`/`P4_InputVol_Calibration...` are not among the overlay's copies of the banks'
  (`tools/play-native/bank_players.py`), as the ones `players_tones.c` sets at a song's start are not.
  *The mixer* (`players_mixer.c`): the game keeps every volume, Player 2's too, in Player 1's profile, by a key for each
  row's ID. A row with an ID it doesn't know is shown and moved but written nowhere, so the rows of players 3 and 4 are
  such rows: their values start from the volumes of the player's own profile, and what is changed is put into it
  (`profile_set_float`, its Options, as the game keeps Player 1's), which is written with it (above). The sound is set where the game sets its own (`volumes_apply`), and when a volume, a profile or an
  instrument changes.
  *The pause menu's small tuners* (`players_pause.c`): as a song's pause menu is made, its stage puts an object in its
  data for a small tuner, and in multiplayer one for Player 2, makes the component each asks for, and gives the second
  its input (2; the first has 0). A component has its input's note detector find the pitch while it is there, and tells
  the bar the movie draws for it. After the game's two the same is made for each of players 3 and 4 who plays
  (`pause_stage_load`), on their own input, whose detector the game finds as it finds its own. The movie has a bar only
  for the two names it knows, so the overlay's edit of `pausemenu.gfx` (`edit_pause`) makes one for each of the two more
  that has data: where Player 2's was made, with those before it a step further up.
  *The names over the highways in the pause menu* (`players_names.c`): over a song's pause menu (and its Riff
  Repeater's) is the game's panel of names, which the game fills with a name, a path and an input for its two
  (`input_names_fill`) and says the screen is split; its movie puts each one's icon and name at the top right of their
  half. On that panel, and not the tuner's (`IsTuner`), the same is written for each of players 3 and 4, and for every
  player how far their icon and name go from the game's place of the first or second player to the top right of their
  own part of the screen (`rs_players_layout`). The overlay's edit of `dialog.gfx` (`edit_names`) has the movie make,
  place and hide theirs with the game's own code, run again with players 3 and 4 given as 1 and 2 and the panel's
  lists of icons and texts swapped for theirs (so that the game's other texts, a title's, never meet them), then moves
  each; a panel without them has theirs taken away.
  *The meters*: a meter's level is its input's note detector's, which the game starts in the menus for its own two
  inputs. The options page starts those of players 3 and 4 while it is shown and stops them half a second after.
  *The song's page* (`players_arrangement.c`): the overlay gives it a button for each of players 3 and 4, under IDs the
  page's movie has a place for and nothing else uses (`edit_players_arrangements`). A press is handed to the game as
  Player 2's, with Player 2's place in the list of arrangements lent to the player and put back as the page is built
  again. The choice is the song's, for the run. Every player's button has the name of their arrangement after its words.
  With any of the game's two on Disconnected the page writes what Disconnected Mode means for a song
  (`DisconnectedModeText` among its `TextFields`, in `song_page_texts`, 0x10033dfa0), where it has room above one
  player's button: with a button a player the words lay under the first rows. The game's Multiplayer didn't come there
  (it is closed to a Disconnected Player 1, and Player 2 had a cable). In multiplayer the text is taken out, and
  the page's `IsInputModeDisconnected`, which draws the text's box, unset, as the game has both for a player with an
  input.
  *The results* (`players_results.c`): the page after a song is shown twice, for players 1 and 2 and then for 3 and 4. The
  second is a stage of the overlay's (`edit_players_review`), as a page can't lead to itself. While it is made, what it
  asks about players 0 and 1 is answered for 2 and 3: the session's results, the statistics, the levels and the names.
  The game's statistics refuse a player past two, so the mastery of players 3 and 4 is worked out here by the game's own
  rules, from the saved profile's, and kept with their choices (below) each time it changes: the game keeps the
  statistics of players 1 and 2 alone, so those of players 3 and 4 are not in their profile. The second time no leaderboard is asked and no
  song counted. With three playing it is the page for one player, with Player 3's name in the artist's line. The missions
  are Player 1's, and hear nothing from the games of players 3 and 4 (`players_song.c`).
  *Between the songs of Nonstop Play* (`players_nonstop.c`): the page there (`NonStopPlay_Hub`) has under the played song
  the best mastery of its arrangement and its accuracy, Player 1's alone, with two playing as well: it asks the statistics
  about player 0 and has one place for each number. With more than two playing the numbers are each player's in turn,
  with "P1" to "P4" in front of the words, the page's time shared out between them. The page has a way to show its data
  again, which it uses when the next song is changed, and a turn is shown that way. Player 2's come from the game's
  statistics, for the arrangement they were last written for; those of players 3 and 4 are the ones kept for the results.
  What the page adds up over the whole of Nonstop Play it keeps for players 0 and 1 and shows at the end of a game for one
  only; nothing of that is changed, and none is kept for players 3 and 4.
  *Player 2's profile* (`players_signin.c`): the overlay made with the switch keeps the way by the screen that asks for it
  under another name in the main menu (`edit_players_main`), which the game doesn't look for, and Player 2 has PROFILE on
  the options. Where that row has no profile for them (each saved one has a player, or there are more than its 16
  places), a pre hook on `main_menu_select` gives the way its name back before the game looks (`second_way` in
  `players_menu.c`), and the screen comes, which also makes a new profile. The player is signed out and in by
  the profile service's own calls, with the id from the game's own list, so the game loads and saves the profile.
  *What is kept* (`players_saved.c`): what isn't in a profile is in a text file of ours, `players.txt` in the app's home:
  each player's last profile and input, and under a profile a line for each arrangement played with it as player 3 or 4:
  the six statistics of a song the results use (the best mastery and the one before it, the last and the one before
  it, the game's fifth, the times played), by the arrangement's identity. A song's begin a run with those, and with the
  profile's own best and count where its owner has got further since. At most 1024 arrangements are kept, the one kept
  longest going first. The rows of the options (PATH, the hand, the strings, the headstock, Override to Max) and the two
  volumes are kept there too by the profile until the profile is written: they are put over it as it is read, which
  makes it one to write, and once it is written they go from the file. A file of a run before profiles were written
  (version 2, with them) is read so, once. The environment's names win. A file that can't be read is passed over, a
  song's line with numbers that are none of a song's by itself, and a later version's file is never written over
  (version 1 had no songs).
  The difficulty a song has reached for a player is in the profile in memory by the player's number
  (`DynamicDifficulty` of the profile and of the song's entry in its `Songs`), so it is in what is written, where the
  game writes it for a player past two (not run).
  *A microphone* of player 3 or 4 is the input mode in their profile in memory, which the detector, the song and the gain
  read by the player's number. INPUT lists every input but a Real Tone Cable a second time as "Mic: NAME", and
  `players.txt`, `RS_MODS_PLAYER3_INPUT` and `RS_MODS_PLAYER4_INPUT` name one as `mic:NAME`. The device's name goes into
  the profile beside the mode (`set_mic`), as the game's Options write the two, so the profile played alone is on that
  microphone; a Direct Connect input's name does not. With no input (INPUT on
  "Disconnected") the mode is Disconnected, as the game's two have it: a song's game asks it whether to listen for the
  player's notes, and a mode left from an input they had earlier counted every note missed.
  *The text and the look*: the lyrics are the game's object with its height set each frame, in the strip between the two
  rows (`players_text.c`). The title and the tones' names are clips of one movie: their data gets a place and a size of
  ours, which the overlay's edit of `notifications.gfx` (`edit_notifications`) reads, so the title is in the same strip and
  a tone's name in its player's own part. The bars of the song's phrases are Player 1's, along the top for all
  (`players_skyline.c`). Each player's strings have the colors their own profile asks for (`players_colours.c`).
- **The same at any frame rate** (`RS_MODS_FRAME_RATE=0` is the original; shared: `framerate.c`, hooks at eight mid
  points, `fps_*`, with each game's places in its `mids.map`). The game's frame time is whole milliseconds with no lower
  bound, and some of its code counts frames, which goes wrong above 60 a second. Calibration sizes its averaging window
  as the frames of one second over buffers of 100 samples a player, so above 100 frames a second player 1's samples run
  into player 2's, and it moves the input level one step a frame, so its loop runs faster with the frame rate. The tuner
  gives a string that drifts two frames before its hold loses ground, and averages levels and notes one a frame for its
  volume and wrong instrument warnings. A menu panel's hold takes at least 1/15 s off its timer each frame. The hooks
  put each right by the frame's own time (`framerate.h` has the arithmetic), and only for a frame shorter than a 60 Hz
  one (under 14.5 ms): at a steady 60 Hz and below the game runs as it always has. (A 60 Hz game's short frame after a
  late one keeps its checks and takes its steps by its own time.) Above 100 frames a second calibration's average covers
  the buffer's 100 samples, less than the second it covers at 60 Hz.
- **Skip Tuner in the Guitarcade** (`RS_MODS_GUITARCADE_SKIP=0` is the original; shared: a hook at the mid point
  `tuner_skip_offer`, with each game's place in its `mids.map`). Where the tuner menu sets its buttons up, it offers
  Skip Tuner unless the stage its `OnComplete` names is `Guitarcade_Game`: that one test kept the button from a
  Guitarcade game's tuner, which left Cancel and Calibrate, and Calibrate comes back to the tuner. The skip itself is
  the menu's own whatever the stage: the same warning, then the step on that a finished tuning takes. So the hook only
  makes the test's answer yes. A player whose tuner would not finish could play no game but Gone Wailin', which has no
  tuner.
- **Loading-screen fix** (`RS_MODS_MENU_RETRY=0` is the original; shared: mid points `menu_request`, `menu_locate`,
  `menu_located` and `file_indexed` and a `game_frame` hook, with each game's places in its `mids.map`). A menu is a
  Scaleform movie, and its setup asks the asset locator for the movie's file once. At start-up the file index is still
  being built by worker threads; a locator that does not have the file yet refuses the request, throws it away and
  answers no, the request's caller ignores the answer, and the load group waits for a movie that is never made: the
  white loading screen, for good. It happens with a community fast-load `cache.psarc` when the CPU is busy (the index
  is late). The fix keeps each refused request (the movie, its id and its file's name), watches the index writer's tail
  for a file of that name (on the workers: it sets a flag under a short lock and nothing else) and, at the start of
  the next frame on the game thread, asks again once with the game's own request function and the id it had. If the
  flag never comes it asks again every 5 s, six times at most, with a warning in the log. An accepted request is
  forgotten; so is a movie that is not what it was when it was refused (its first word, its name), or one that has
  waited two minutes. The log has `menu load:` lines. With Metal, when `cache.psarc` is not the original, the shell
  also compiles the shaders before the game starts loading and then throttles the compiler ("safe load",
  [METAL.md](METAL.md#safe-load)), which keeps the CPU from being busy for the index.
- **Learn a Song with more than five arrangements** (`RS_MODS_ARRANGEMENTS=0` is the original; shared: the mid point
  `las_alt_slot`). The page's builder fills a slot, `altArrangementsP1_slot%d`, for every arrangement of the song but
  the selected one, and the page's movie has four. A fifth alternate asks Scaleform for a slot it does not have, which
  leaves a display node with nothing behind it, and the renderer crashes on it when it draws the page. At each alternate
  the builder has the slots it has filled in a local; with four filled the hook goes on at the loop's end, as the
  builder does for the selected arrangement, so the page shows four alternates. Songs with five or fewer arrangements
  are not touched. The rest are reached by scrolling, after RS Extended Range's list (`mods_shared.c`, the points
  `las_alt_slot`, `las_alt_label`, `las_alt_root`, `las_alt_page`, `menu_focus_step_up` and `_down`; the game's
  functions and the page's fields by name in `tools/targets`): the loop's point takes a window of four alternates from
  a scroll position, the first and last entry's label gets `(-N)` / `(+N)` for the alternates out of sight, and the menu
  class's focus steps (arrow keys and the mouse wheel) scroll the window when Down is on the last entry shown or Up on
  the first, the step itself made no steps long. A scroll runs the page's builder again, the way the game runs it on
  page entry: first the page's record vectors are emptied and the four slots removed (the movie redraws an entry only
  when its node is new), the recommendation buttons' `States` nodes taken out of the old buttons and given to the new
  ones (the focus setter refuses a button without it), the page's own focus lists put back around the build (it
  refills the ones it has), and the previous view definition root merged into the new one by `las_alt_root` (the song
  header); last the focus moves one entry away and back with the game's own steps, which is what makes the movie
  redraw, and a rebuilt entry's label ends in a space because the movie skips a label that is the text it drew before.
  A page opened anew starts at the top (`las_alt_page`, the page update). A game whose tables lack a point keeps the
  first four alternates. Page Up and Page Down do not scroll (Learn & Play has them as window messages, the Mac not at
  all).
  The co-op song page's list of arrangements (a page class of its own, the same menu class under it) shows every record
  in one column, about nine of them in the panel and the rest focusable but invisible below it. The movie keeps a row
  for each entry node and places it by the node's `SortOrder`, so the entries all stay and only the order changes:
  with more than eight records `coop_sort_order` (the builder, as it sets an entry's `SortOrder`) gives the eight in a
  window their rows 0 to 7 and the others a row below the panel, the window starting over the selected record. The
  menu class's focus steps go by record: the step scrolls the window onto the target record and runs the builder again
  (the page keeping its focus lists), then gives the game's own step the distance between the two entries in the page's
  focus id list, which the movie orders by `SortOrder` at page entry and so is in record order only while the window is at
  the top. Enter selects the map's entry for the focus's position, which is wrong then: `coop_select` takes the record
  from the focused entry's name, `arrangement<N>`. Each player's page has a window of its own (two slots, a slot free
  again when its page's first word is no longer the list's vtable).
- **Direct Connect choice** (`RS_MODS_OVERLAY=0` reads `cache.psarc` alone). The game code handles a fourth
  button on the cable screen, `othercable` (Direct Connect), and a fourth value of the INPUT slider, but the menu
  data (two JSON files in one of `cache.psarc`'s `cacheN.7z` archives) leaves them out. At each copy or refresh
  of the game files, `tools/play-native/cache_overlay.py` adds them to the user's own copies of the two files and
  stores the rewritten archive in `game/Update/patcharchives.psarc`, the patch container the engine mounts at
  `PatchUpdate/` when it is there. The tools read and write the archives' tables with the game's own key, found
  in the game's program (`tools/play-native/psarc_key.py`). The engine's patch layer takes only its own
  `.new`/`.delta` archives from the container, so a pre hook on `frontend_open_file` opens
  `PatchUpdate/cacheN.7z` first and the `cache.psarc` one when the overlay has none. `cache.psarc` is never
  changed, so a modded cache still works; one that has the entries gets no overlay.
- **Exit Game.** The main menu's UPLAY, which can't work here, becomes EXIT GAME in the same overlay
  (`ui_menu_pillar_main`: the label, a row the game has in every language, and the `OnSelect`, `ExitGame`). The
  game asks with its own dialog, then quits as it does on Cmd+Q.
- **Enumerate.** The main menu's SHOP becomes ENUMERATE in the same overlay (the label and sort orders only; its
  `OnSelect` still opens the Shop). Before it opens the Shop the game asks `ISteamUtils::IsOverlayEnabled`, and it asks
  nowhere else. The answer here is no, so the Shop never opens: the game stays in the menu and shows a notice, which the
  overlay rewords. That question is the press. The Steam layer (`shims/steam/src/enumerate.h`, shared with Learn & Play)
  copies new archives on a thread of its own from the folders in `.rearmed/source.json` into the copy's `dlc/`, then
  posts `DlcInstalled_t` for 248750, whose listener asks the DLC service to enumerate, and the game mounts what it
  finds. Only new names are written, so nothing the game has open is touched; `.rearmed/enumerated.txt` names them, so a
  refresh takes them into the manifest and `steam.env`, or removes one the source no longer has.
- **Song list scroll bar.** In Learn a Song's list, the scroll bar's thumb can be dragged only near the top of the
  list. The list's menu (`gfxassets/views/las_songslist.gfx`, a Scaleform movie in one of `cache.psarc`'s
  `cacheN.7z` archives) gives the game each part that can be clicked, with a depth, and a click goes to the deepest
  one under the mouse. The rows of songs reach over the bar, and the ones below the song in focus are deeper than
  the thumb. The game also takes the parts only now and then, so the thumb's clickable area stays where the thumb
  was. The overlay's copy makes that area the whole track, which doesn't move, above everything else: a few bytes of
  the list's ActionScript, each change as long as what it replaces. A click anywhere on the bar then grabs the
  thumb. A list it doesn't know is left as it is, and an archive holding it that can't be read or rewritten is left
  out of the overlay, without the menu's edits going with it. The game's other lists have the same script and the
  same bug: 24 movies of `static.psarc` (`gfxassets/views/<name>.gfx`: the Tone Designer's lists, settings, profile
  select, Session Mode's, the shop's and more). Most of them have no bar at all: the lists' class (ListScene) draws
  one only for a list that asks for it (ShowScrollBar), and 8 of the 25 do. So the overlay's copy also gives each
  list that doesn't ask a bar where the others have theirs, two pixels right of the list's panel, unless that is
  past the class's own place for it at the screen's right edge (Load Tone's short list and the skins have no room
  there), and takes the list's own count of entries when the game gives none (the inlays ask for a bar, but the game
  gives them no count, so they had none): actions added where UpdateScrollBar starts, so the script and the movie
  get longer (a script it can't be added to keeps the thumb's edit alone). The overlay holds each one edited, as it
  is beside the archives (`plan_movies`), and the hook on FrontEnd_OpenFile, which the game's Scaleform file opener
  calls for every movie, opens `patchupdate/gfxassets/views/<name>.gfx` first (`rs_mods_overlay_name` in
  `mods_shared.c`, one rule for both editions). A movie the overlay doesn't hold opens as before, through a mod's
  own hook too (rearmed-mods serves three).
- **RS Re-ARMed's options in ADV DISPLAY SETTINGS** (`RS_MODS_OVERLAY=0` leaves the menu as it is; Learn & Play has
  eleven of them, [its design](../windows/DESIGN.md)). The options, their switches and files and why a row is locked are
  one source with Learn & Play (`menu_options_common.c`); the rest of `menu_options.c` is this game's.
  The overlay adds a button for each of thirteen switches to the menu's definition
  (`manifests/ui_menu_pillar_options.database.json`), with their labels and descriptions as new rows of the game's
  text table (38901-38926, the English in every language), and the game lists, sorts and shows them with its own. The
  menu's code knows only the game's settings, so `tools/ws7/recomp/overrides/mods/menu_options.c` puts a native
  function in front of five of its methods, in the classes' vtables at the first frame: the list's refresh (each row's
  current value; the rows that can't apply locked, with why as their value, and those the session sets locked with its
  value: a switch whose value in the environment isn't `options.env`'s, since the launcher passes the file's lines and
  prefers the session's, or an `RS_GL_BACKEND` set neither by the launcher, for an OpenGL `renderer` file, nor by the
  shell's own restart, `rsp_renderer_env_given`), a press (Edit Setting opened on the switch), Edit Setting's build (a
  checkbox, or a notched slider as the game makes VISUAL QUALITY's) and its input (a change written to `options.env`,
  the renderer to `renderer`, and handed to the renderer at once where it can take it: `rsp_live_switch`). The menu's
  movie (`gfxassets/views/displaysettings.gfx` of `static.psarc`, through the same hook as the lists) gets two edits:
  a locked row's label in the movie's own greys, and the list, now longer than its panel, scrolled with the focus
  (SettingsScene's PopulateButtons wrapped), with the game's own scroll bar beside it. The menu has no code to drag
  that bar, so the fifth native function, in front of the list's input, does: a press on the bar starts a drag, and
  the game's own Up and Down move the focus to the row under the pointer.
- **Song ownership during a mount** (shared, a pre hook on `steam_dlc_owned`). The game checks an archive's AppID
  against the list it made once at start from `GetDLCCount`, so `RS_STEAM_DLC` can't answer for a song added later.
  While the install steps run the hook answers yes (each edition's mounting loop says when they do): an archive in
  `dlc/` counts as owned, whatever AppID it carries. `RS_MODS_BYPASS=0` asks the list again, and such a song then needs
  a refresh and a restart.
- **A clean quit while the gear loads** (always on; `quit_tables.c`, `num_table_free` and `json_key_table_free` in
  `mods.list`). The game interns every JSON key and string in one global table and every number in another, and the
  last release of an entry removes it. Its shutdown, which MainService's destructor ends with, frees the two tables and
  first checks that each is empty: when one isn't, it writes to address 0 (`0x1000f8c4d`, `0x1000f5212`), a trap here
  (exit status -5). A table isn't empty when the quit comes while documents are loading: loading a profile asks for its
  gear by name (`urn:database:json-db:gear_*`, the amps, cabinets, pedals and racks), the asset loader thread reads it
  and the ManifestManager takes it in on the game thread a few frames later, and a quit in between shuts the services
  down with those answers owed, whose documents are then never released. So Command-Q at the main menu right after
  the profile, or EXIT GAME, which goes back through the title and the profile first, crashed about one quit in two in
  the game tests, and never after a minute at the menu. The original Mac game has the same code. The replacements free
  an empty table as the game does and keep one that isn't, with its mutex, logging how much was left
  (`[rs-mods] quit: ... the table is kept`): nothing uses those documents before the process ends, and one released
  after all still finds its entry. Learn & Play's game has no such check (its teardown frees the table whatever is
  left).
- **Title logo.** `tools/loadscreen` builds `static.psarc.rearmed` in the copy (`install.sh`; never in Steam's folder)
  from the copy's `static.psarc.original` with a "Re-ARMed" tag on the title logo; the launcher uses it when it is there
  (`RS_REARMED=0` for the original). It isn't in the copy's manifest, so a refresh leaves it, except that a new
  `static.psarc` removes it.
- **Mods** (`tools/ws7/recomp/runtime/rc_mods.c`, shared): every `.dylib` in `<home>/mods/` is loaded at startup
  (`RS_MODS_PATH` names another folder or one library, `RS_LOAD_MODS=0` loads none). The executable exports the
  runtime, and `tools/ws7/recomp/runtime/rc_mod.h` is what a mod includes: one source and one arm64 dylib for
  this edition and Learn & Play ([recompiler](../recompiler/README.md#overrides-and-hook-points)). What a mod
  has:
  - **Hook points.** `rc_hook_add_name("game_frame", pre, post, user)` hooks a game function by name. The hook points
    are listed in `tools/targets/names/hooks.list`: 28 that are there for mods (Learn & Play has 23 of them) and, not
    released, 164 for three and four players, free to change: this game has 151 of them, and the other 13 are Learn &
    Play's own shapes of a Mac function (an entity's id where the Mac passes its address, a string by value), which
    the same `players*.c` hook there; Learn & Play has 125 of the 164.
    `rc_hook_add` with a game address keeps working; `rc_target()` returns `mac-x64`.
  - **Edits and mid points** (`rc_mid.h`), for a change inside a function. The tables (`tools/targets/mac-x64/edits.map`
    and `mids.map`) are for rearmed-mods: its Seven-String Guitar has the group `seven_string` (620 edits: the game's
    arrays for six strings grown to eight, the chord loops over eight strings, the extended bass's expected pitch) and
    `seven_line` (2 edits: the section string mask's bits of strings 6 and 7, switched by the mod's `string7_line`),
    and 139 mid points (among them the native charts' `seven_native_*`, the extended bass's `seven_lt0`, `seven_pbh`,
    `seven_s1_bass`, `seven_gkp`, and `seven_e8`, which says the chord loops cover eight strings); its Plain Packages
    has `plain_packages` (2 edits and a mid point). Learn & Play's injected `Entity_SetScale` calls of the fret range
    glow and the barre markers (`seven_glow`, `seven_barre`) are `unsupported` here: this game calls it from the C of
    the points `seven_frg*_setscale` and `seven_pubbc_setscale`. Twenty-five more mid points are the built-in fixes':
    the eight `fps_*` of the frame rate fixes, `tuner_skip_offer` of Skip Tuner in the Guitarcade, `manifest_request`,
    `manifest_response`, `fs_mount` and `fs_exists` of the batched DLC mounting, and the twelve of the stock-game fixes
    (the white loading screen's `menu_request`, `menu_locate`, `menu_located`, `file_indexed`; the arrangement lists'
    `las_alt_*`, `menu_focus_step_up` and `_down`, `coop_sort_order` and `coop_select`). Learn & Play has 731 edits in
    `seven_string`: many of this game's six-string loops are unrolled, so where Learn & Play's edits lengthen a loop,
    35 mid points of this edition's own (`none` in Learn & Play) do the extra strings. The 42 points only Learn & Play
    needs are `none` here. `tools/targets/test_targets.py` (`InnerRules`) holds both tables to what the mod's one
    source needs: every point of the Seven-String section placed or `none` in each game, the same values and
    continuations by name in both (but the four the mod reads by game), the injected calls in groups of their own.
  - **Files** (`rc_file_provide`, `rc_file.h`): a mod can serve files to the game. The game's file imports (`open`,
    `close`, `read`, `fstat`, `stat`, `fopen`, `opendir`, `readdir`, `closedir`: every one it has that reads a file or
    a folder) are bound to the runtime's `rc_file_*`, which ask the mod's provider first; the same interface as Learn &
    Play's. The build says so if the game imports another (`gen_thunks.py`).
  - **Drawing.** The overlay API (`shims/include/rs_overlay.h`) works on both renderers; a mod that changes a
    game texture uses the render API (`shims/include/rs_render.h`, Metal alone). Both: [METAL.md](METAL.md).

  A mod built for 1.4.x, without `rc_mod.h`, keeps working here as it was, and is left out on Learn & Play. The
  rearmed-mods library (`rearmed-mods.dylib`, from 0.3.0) is built with it: its names are under "the mods
  library" in `tools/targets/names`.

## Installer and build

```
choose the game ─┬─ Rocksmith 2014 for Mac → the game in Steam, else Steam downloads the depot and the DLC
                 │                            → static decrypt → shims, app → install → warm shaders → launcher
                 └─ Learn & Play → free space → Steam downloads the depot and the DLC → game-copy → Microsoft DLLs
                                    → code image → lp_install.py build → app-install → build-clean → warm shaders
```

- `tools/installer/RSReARMedInstaller.swift` (built by `tools/installer/build.sh`) is the GUI for both editions. For the
  Mac game it runs the manual steps of [INSTALL.md](INSTALL.md) with a progress bar: prerequisites, the Python
  environment, the game image (`decrypt.py`), the shims, the app, the install and the shader warm-up. For Learn & Play
  it runs [that edition's steps](../windows/DESIGN.md#installer-and-build). What the user has to do is shown in a box
  above the log, from the `guide` lines of the step that waits. Its Refresh Game Files button runs the installed
  `gamefiles.py refresh`. Its Settings and switches… sheet writes the chosen edition's `settings.env`
  (the built-in mods switched off, no file when every mod is on) and `options.env` (every other switch set), which
  that edition's launcher reads at every start; `tools/play-native/test_settings.py` checks
  that the installer and both launchers have the same keys. The standalone installer builds only a download that is,
  file for file, the source it was made from: `build.sh` builds in a digest of the source, and the app works it out over
  what it unpacked before anything runs.
- **The installer replaces itself, never the game.** At its start the app asks GitHub for the newest release (the
  one network question it asks unbidden; the game asks none). Update Now downloads that release's zip and the zip's
  signature, and only when the signature is the maintainer's (Ed25519, the public key built in; `tools/release`
  signs) is the zip unpacked. The app in it has to be this app at the version the release names, so a signed
  installer of an earlier release is not taken as a newer one, and whole (`codesign --verify`). Then the bundle is
  swapped by two renames on its own volume, put back if the second fails, and the new one is opened once the old
  process has gone. Since an installer builds exactly the source it was made from, the game changes only when the
  user clicks Build & Install in the new one. A copy in a checkout, in a folder it can't write to, or run by
  macOS from a read-only place does not try: its offer is the release's page.
- **The game from Steam's console** (`tools/play-native/gamefiles.py`, shared with Learn & Play). Neither edition needs
  its game installed in Steam. `mac-game` takes, in this order, the folder the user names, the game installed in a Steam
  library (the appmanifest says "installed"), and Steam's download of depot 221682, which it starts when the game is
  nowhere; a game Steam is installing or updating right then is waited for instead.
  - The download: `steam_osx +download_depot` with the app, depot and manifest of the edition's `target.toml` hands the
    running Steam the command; only if Steam ignores it for 30 seconds does `steam://open/console` open with the command
    on the clipboard. Steam's state is read from disk (`SteamGate`), and what is left for the user (install Steam, sign
    in, the right account) comes out as `guide` lines. The installer never handles credentials. steamcmd is not used: it
    is an Intel binary.
  - Room: Steam makes every file at full size first, so the whole depot must be free up front (`mac-game-space`); when
    it isn't, Steam's `steamapps/content` is linked to another disk (`mac-game-redirect`). The game's program is checked
    against the SHA-256 in `target.toml`.
  - The DLC (`dlc-fetch`): a downloaded game has none with it. Each DLC is a depot of its own, with the AppID as its id
    and both the `_m` and the `_p` archive. The DLC the account owns are read from the app ownership ticket in Steam's
    `localconfig.vdf`, which Steam writes once the game was started through it on this computer. Without one
    (Learn & Play, which Steam can't start on a Mac, or a Mac game never started through Steam) they are read from
    Steam's caches: the apps of the licenses in `packageinfo.vdf` that the app info gives the game as their parent, and
    all that is in a Learn & Play package (`cached_dlc`). Those are of every account of this Steam, and Steam refuses
    what the signed-in one doesn't own. Steam fetches them one after another with the same command. A state file
    remembers what is done, and what was refused to which account; one that fails is named and doesn't stop the install.
  - A downloaded game has no appmanifest either: the account is the one whose license has depot 221682, custom songs
    come from a Steam library's `common/Rocksmith2014/dlc`, the language is the Steam layer's default, and the saves are
    there only when the game has run through Steam on this Mac. A refresh of such a copy fetches new DLC first, and
    works with Steam's download folder cleared.
- **The game files** (`tools/play-native/gamefiles.py`, shared with Learn & Play): the install is
  self-contained, with RS Re-ARMed's own copy of the game files next to the installed app: APFS clones, which
  share the data with Steam's files until one side changes, when both are on one volume, else a real copy.
  `.rearmed/manifest.json`, written last, marks the copy complete; a refresh copies what changed and removes
  only files of the earlier copy. A game on another APFS drive is copied on that drive instead, as clones
  (`<drive>/RS Re-ARMed/game`, Learn & Play's `…/learn-play/game`), and the edition's `game` path is a symbolic
  link to it, so the launchers and a refresh use the same path; the copy's `.rearmed/link.json` names that link,
  and a second install does not take it over.
- `tools/play-native/install.sh` installs a build: the app and the network guard into
  `~/Library/Application Support/RS Re-ARMed/`, the launcher into `~/Applications` (`launch.sh`, run by the
  compiled `launch-stub.c`, so that macOS holds the app and not the shell responsible for its privacy
  questions), the renderer setting, then `warm-shaders.sh`.
- The generated C, objects and shader corpus stay in the build folder and are reused by the next build;
  a changed optimisation switch recompiles everything in that folder.
