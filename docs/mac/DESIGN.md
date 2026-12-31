# How the Mac port works

The Mac port takes the x86-64 Steam build of Rocksmith 2014 for macOS and makes a native arm64 app of it. Without
the port, that build needs Rosetta. The shared recompiler translates the game's code to C at build time
([recompiler](../recompiler/README.md)). Native code replaces the parts that tie the game to Intel Macs, Steam,
Ubisoft's services and old system libraries. For players: [INSTALL.md](INSTALL.md). Status: [PLAN.md](PLAN.md).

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

At run time the app maps the original image, cloned into `Contents/Resources`, for its data. It runs the translated
functions in the image's place. The game's own imports (system libraries, Steam, Bink, Cg, OpenGL) are bound to the
bundled replacements.

## Getting the game image

Valve's SteamStub DRM encrypts the Steam copy. At start it decrypts `__text` in memory: a repeating 8-byte XOR.

- `tools/steamless/decrypt.py` undoes it on the file, with the key it finds in your own binary. No key ships, and
  the tool prints nothing of it.
- It checks the result against the SHA-256 pinned in `tools/targets/mac-x64/target.toml`. The result is the input
  of every build.
- The game isn't started, and the Steam copy isn't changed. No Rosetta and no Steam account are involved.
- The installer decrypts on every run, in seconds. So an image kept from an earlier version can't be used by
  mistake.

See [tools/steamless/README.md](../../tools/steamless/README.md).

## Translation

`tools/ws7/recomp/app/build-m4.sh` drives it, in this order:

1. the per-game tables (`targets.py gen`);
2. the override libraries;
3. the translation (`build/build.sh` with the override skip lists);
4. the compile;
5. the shader corpus;
6. the link.

The 64-bit front end and its switches (memory-order fences, relaxed functions, the `-O1` list):
[recompiler](../recompiler/README.md#the-64-bit-front-end-mac).

### What the build leaves out

What each override module replaces, and the code that is dead with it. Beyond that the Mac's app still translates
everything. `RS_BUILD_ONLINE=0`, set for `build-m4.sh`, also leaves out what the game can't reach with the modules in
(not released): 6,592 of its 63,110 functions, a tenth of the code.

- **The old online services**, 5,227 functions: Quazal Rendez-Vous, UbiServices, and the OpenSSL, cURL, zlib and cJSON
  they bring. The `online` module answers the game's calls before they get there.
- **Crypto++**, 1,365 functions. The `crypto` module has the three calls the game makes of it.
- 13 start-up functions of theirs are empty, as the game's list of initializers still calls them.

The game built for arm64 Linux has been without them since the same change
([Linux on arm64](../linux/ARM64.md#translation)). The Mac's app has yet to be built and played that way
([PLAN.md](details/PLAN.md#open-issues)). How the lists are made, and what happens if the game gets to one all the same:
[Windows design](../windows/DESIGN.md#what-the-build-leaves-out).

## Per-game tables

`tools/targets/mac-x64` holds the image's identity (SHA-256). Its `symbols.map`, `offsets.map`, `drops.map`,
`edits.map` and `mids.map` name every function, global and struct field the native code uses. The override, seam and
app sources use names only. See [tools/targets/README.md](../../tools/targets/README.md).

## Runtime

`tools/ws7/recomp/runtime` holds:

- the context and call machinery (`rc.h`, `rc_call.h`) and the indirect-call lookup;
- trampolines between native and translated code (`rc_tramp`, `rc_native`);
- `setjmp` and `longjmp` across guest frames (`rc_setjmp`);
- threads (`rc_thread`), Objective-C message sends (`rc_objc`) and varargs (`rc_va`);
- the hook points and mid points (`rc_hook`, `rc_mid`);
- the mods folder (`rc_mods`) and the files a mod serves (`rc_file`).

## Platform

`shims/platform` rewrites the game's Cocoa shell in native code: the app and its window, the view, the display link
and render thread, input, file paths and `Rocksmith.ini` (`rsp_shell.m`, `rsp_paths.c`, `rsp_config.c`). The engine
sits behind function-pointer hooks. `tools/ws7/recomp/app/seam_platform.c` connects them to the translated
`GameBootstrap` and `GameFrame`. The shell takes the folder that holds the `.app` as the game root. So the game reads
only RS Re-ARMed's own copy of the game files ([Installer and build](#installer-and-build)).

The launcher is `tools/play-native/launch.sh`. `launch-stub.c` runs it in the `~/Applications/RS Re-ARMed.app`
bundle. At each start it:

1. checks that the copy is complete, and tells apart a drive that isn't connected and a copy that is incomplete;
2. passes the built-in mods switched off in `settings.env`, and only the 11 keys that file may hold;
3. passes the other switches set in `options.env`, and only the 42 keys that file may hold;
4. links `static.psarc` to the title logo or the original;
5. keeps the game's `Rocksmith.ini` offline ([Online services](#online-services));
6. seeds the offline Steam saves, once;
7. starts the game with the network guard inserted (`open -n -a`).

A value already in the environment wins over either file.

While the game runs, the only Steam file it reads is `loginusers.vdf`, for the account. Without that file (Steam
uninstalled), the account is the one whose saves are there.

### Screen and window

- **Refresh rate.** The shell follows the display's refresh rate. `RS_FPS` fixes a rate. Its rule and clock are in
  `shims/platform/include/rsp_fps.h`, which Learn & Play uses too.
- **Retina.** On a Retina screen the game renders in points. MetalFX scales each frame up to the screen's pixels
  (`rs_gfx_set_output_size`, [METAL.md](METAL.md#metal-core-shimsopenglsrcmetal)). `RS_METAL_RETINA=1` renders at
  the backing-pixel size instead.
- **Render scale.** `RS_METAL_SCALE=N` renders at N% of either size, from 50 to 200
  (`shims/platform/include/rsp_scale.h`, which Learn & Play uses too). Below the screen's pixels each frame is scaled
  up the same way. Above them it is scaled down (supersampling, [METAL.md](METAL.md#metal-core-shimsopenglsrcmetal)).
  The drawable and the engine's resolution take that size, and mouse positions are converted at that scale.
- **Below 1x.** There a division can't give a window's points back from the engine's pixels. So
  `rsp_screen_width` and `rsp_screen_height` give the points last set (`rsp_engine.c`). Otherwise the window would be
  adopted again every 0.1 s.
- **Window shape.** A window takes any shape. The original kept it at 16:9, as `RS_WINDOW_ANY_SHAPE=0` does. The
  game sets its cameras from its resolution and lays out its menus to the width, so it needs nothing more
  ([INSTALL.md](details/INSTALL.md#window-modes)).
- **Screen saver.** The screen saver and display sleep stay off while the game is open, in a window or full screen.
  The view holds a display-sleep assertion for its whole life, as the original's does.

## Renderer

The game draws OpenGL 2.1, with Cg programs (Gamebryo) and GLSL 1.20 (Scaleform). Everything goes through
`libRSOpenGL` (`shims/opengl`). It runs the game's OpenGL on Metal by default, or on Apple's OpenGL. The Cg shim
(`shims/cg`) translates the ARB programs to GLSL. Design, defaults, fallback and status: [METAL.md](METAL.md).

### Shader corpus

The corpus is made at build time from the game files, and the install's warm-up compiles it
([METAL.md](METAL.md#shader-translation), [METAL.md](METAL.md#safe-load)). It holds every pair the shaders could form.
Learn & Play's shaders pair too freely for that: [its corpus](../windows/DESIGN.md#shader-corpus) holds the programs
seen in runs.

## Libraries

Native builds of the same code replace the game's statically linked libraries. They are the override modules `zlib`,
`png`, `jpeg`, `lua`, `crypto`, `efd` and `dsp`, with sources in `shims/game` and `tools/ws7/recomp/overrides/src`.
Linux has two more, `vorbis` and `kissfft` (not released, [Linux design](../linux/DESIGN.md#libraries)).

- `shims/libstdcxx` provides the link stub for the system's `libstdc++.6.dylib`, which the game links.
- `shims/libstdcxx/gnu` implements natively the 55 names of it that libc++ and libc++abi don't export. It is written
  from the ABI and tested against the system library ([TESTING.md](TESTING.md)). It exists because iOS has no
  libstdc++.
- The released app doesn't link `shims/libstdcxx/gnu`. A build with `RC_GNU_STDCXX` does, and `rc_image.c` then binds
  the game's libstdc++ names to it instead of the system's.
- `shims/game` has a differential harness. It runs the original x86-64 functions under Rosetta against the rewrites
  ([TESTING.md](TESTING.md)).

## Audio

The game's Wwise engine has a CoreAudio sink and its own guitar input. The audio override module
(`tools/ws7/recomp/overrides/src/audio_*.c`) replaces their CoreAudio side:

- **Output.**
  - The device runs with a 256-frame buffer (`RS_AUDIO_FRAMES`), or with a smaller block of the sound engine's
    (`RS_WWISE_BLOCK`). It is at most half the game's own buffer, so 128 at `LatencyBuffer=1`. It is also 128 on an
    interface that has inputs too: the guitar input shares its buffer and opens it at 128.
  - The game's ring is split, so `LatencyBuffer=1` doesn't crackle (`RS_AUDIO_RING_SPLIT`).
  - The Wwise thread is a real-time thread in the output device's audio workgroup (`RS_AUDIO_RT`).
  - The game opens its sink once and never moves it. So when the default output changes, the override stops the
    game's audio graph, gives its output unit the new device and starts it again.
- **Input buffers.**
  - Stale guitar audio queued from the cable is dropped instead of played late (`RS_AUDIO_INPUT_TRIM`).
  - Another program, such as `rs-tonehost` at 64 frames, may set a smaller buffer on the guitar's device. That audio
    is collected into whole 128-frame slots before the game's input takes it (`audio_chan.c`). With a sound engine
    block of 64 or 32 the slots are that size ([below](#the-sound-engines-block-and-its-render-when-it-is-needed)).
- **The guitar input's channel and gain.** The game's I/O function handles one channel, or picks one of two. With a
  device of more channels, it queues the start of the buffer as it is, a mix-up of channels. A hook (`si_io`,
  `audio_chan.c`) gives it a mono buffer of the chosen channel, with the gain applied, and the game's mono path does
  the rest. The settings are in `guitar-input.ini` ([INSTALL.md](details/INSTALL.md#guitar-input)).
- **A mod on the guitar input.** `si_io` is a hook point for mods too. A mod's hook comes after the one above. So it
  gets that mono buffer, or the device's own buffer when nothing is set. What the mod writes there is what the game's
  note detection and tones get. Learn & Play runs the same point from its capture stream (new in 1.18.0;
  [Windows design](../windows/DESIGN.md#audio)).
- **The list of inputs.** Each channel of an interface is an input of its own (`shims/coreaudio/rs_audio_input.c`,
  `audio_devs.c`). The game opens a device per slot, 10 at most, so to the game a channel is a device. The list it
  reads has ids that hold the real device and the channel, in priority order. The import thunks of the calls that
  take a device reach the real one.
- **No Real Tone Cable in the device list** of Microphone and Direct Connect (Path/Input's AVAILABLE INPUTS). The game
  lists every open input there. For a cable, it asks to go to Real Tone Cable mode, the one mode that runs it. A
  built-in fix (`mods_shared.c`, a hook after the hook point `input_list`) takes the cables' entries out. The rows left
  keep their inputs' numbers. Learn & Play has the same (not released).
- **An input's level.** Calibration raises the level in small steps until its meter reaches the top. The game sets
  a device's level through its `volm` property. Most interfaces have no `volm`, so calibration never finished on them.
  On the rest, `volm` is the player's own setting.
  - So every input but the cable reports a volume control that RS Re-ARMed provides (`audio_devs.c`), and the level
    is a gain in the `si_io` hook. 0.375, where the game starts a device, is unity, and 1 is +24 dB.
  - A level saved before counts for nothing until calibration has run once. `input-level-calibrated` in the folder
    records that.
  - The cable keeps its hardware level and the game's own path.
- **Device identifiers.** Devices get stable identifiers (`RS_AUDIO_STABLE_UIDS`). So an interface isn't dropped from
  Direct Connect after another device fails to open. Input devices are listed first. `RS_AUDIO_INPUTS_FIRST` applies
  only with the list of inputs off, as the list has its own order. A device whose identifier can't be read is skipped
  (`audio_devs.c`).
- **Two inputs of one name** (two identical interfaces) are told apart, as the game finds an input by its name alone.
  - The first by its UID keeps the name. A later one is "NAME 2", "NAME 3", before a channel is put after it. The code
    is `rs_audio_dev_number` in `rs_audio_host.c`, Learn & Play's too. The rule, `rs_audio_name_number`, is in
    `rs_audio_input.c`, and Linux names its inputs by it in `dw_audio.c`.
  - The number is a device's place among the connected ones of its name. So with the first unplugged, the second has the
    plain name at the next start.
  - The game asks for a name many times a second. So the numbers are worked out when the system's list of devices
    changes, and kept until then.
  - A Real Tone Cable is never numbered: the players' code tells two cables apart.
  - There is no switch for this, nor for the list without cables above. Both hold with every setting.
- **The test input.** With `RS_AUDIO_FAKE_INPUT`, a capture device that isn't there, "RS Re-ARMed Test Input", is
  first in the system's list. Its channels are fed from WAV files, plucked tones or silence. So a game run needs no
  guitar ([TESTING.md](TESTING.md#unattended-runs)).
  - Every HAL call the audio code makes with a device goes through `rs_audio_hal_*`
    (`shims/coreaudio/rs_audio_fake.c`). It answers the device's properties, and runs its I/O functions on a
    real-time thread of its own at the device's rate.
  - The import thunks send the game's start, stop and listener calls there too (`rs_audio_io_run`,
    `rs_audio_listen`).
  - To the game it is an interface: an entry per channel, its own level, and the game's I/O function called with a
    buffer of its channels, as the HAL calls it.
  - Without the switch, the calls go straight to the system's.
  - `RS_AUDIO_FAKE_CABLES` adds Real Tone Cables answered the same way, a device each after the test input. It is for
    runs with more than one cable.

The parts that don't depend on the game are in `shims/coreaudio/rs_audio_host.c`, `rs_audio_input.c` and
`rs_audio_fake.c`, which Learn & Play shares ([Windows design](../windows/DESIGN.md#audio)). They are the buffer
sizes, real-time threads, workgroups, stable UIDs, input-first order, the input's settings and gain, and the test
input. `RS_AUDIO_LOG=1` logs the setup.

### Your own plug-in

rearmed-mods' ToneHost add-on plays the guitar through an Audio Unit instead of the game's tones. It has a host of its
own beside the game. Its mod is the game's side:

- On a tone change, the game sets each knob of the gear as a Wwise RTPC by name, ahead of the change. The mod passes
  them to the host (the hook point `ak_set_rtpc_name`).
- The mod keeps `Mixer_Player1` at 0.

The one change it needs here is the 64-frame collection in `audio_chan.c` ([Audio](#audio)). The game's own tones
don't get faster: Wwise's 256-frame blocks set their latency.

## Video (Bink)

The game plays its videos with Bink 2 (`libBink2Macx64.dylib`). `shims/bink` replaces it with a decoder built on a
minimal static FFmpeg 7.1.2. The build downloads FFmpeg, checks its checksum, and applies two patches:

- `ffmpeg-bink2.patch`, FFmpeg's unmerged Bink 2 decoder;
- `ffmpeg-bink2-exact.patch` (not released), ours. The decoder left out some smoothing, and its pictures drifted from
  Bink's own as a video went on. With it, every frame of the game's 394 videos is the one RAD's library for the Mac
  makes, bit for bit. One sample of the sound in 2,700 is one off (of 32,768).

Learn & Play's `bink2w32.dll` makes other pictures where a vector points outside the picture. The library makes those
when it is told to (`RSBinkAsDll`, [Windows design](../windows/DESIGN.md#video-bink)).

On Linux it is `libRSBink.so`, and plays both games' videos (not released, [Linux
design](../linux/DESIGN.md#video-bink)).

## Steam

`shims/steam` is a drop-in `libsteam_api.dylib`. It runs in stub mode, which the launcher sets and the app uses by
default. In stub mode:

- there is no Steam client;
- Steam Cloud is a local folder, `steam/<account>/221680/remote`, seeded once from your Steam saves, without `crd`;
- the identity comes from `loginusers.vdf`;
- the base game, the installed DLC and 248750 (the DLC that custom songs carry) count as owned.

See [shims/steam/README.md](../../shims/steam/README.md). Learn & Play has the same behaviour from the same code
([Windows design](../windows/DESIGN.md#steam)).

**Custom songs' AppIDs.** The game mounts a `dlc/` archive only when the AppID in its `appid.appid` is a DLC that
Steam lists and reports installed. So custom songs that carry another AppID wouldn't show. Nor would songs that carry
248750, for an account that doesn't own it. At each copy and refresh, `tools/play-native/gamefiles.py` reads the AppID
of every archive in the copy's `dlc/`. It adds them to `RS_STEAM_DLC` in `game/.rearmed/steam.env`. This is done at
install, not in the Steam layer. The game process then reads no psarc, and both editions share one implementation.

**The songs of `rs1compatibilitydlc`** need more. The archive comes with the game and carries the base AppID. But
each song names the DLC of the first Rocksmith it came from. The game asks `BIsSubscribedApp` for each, and hides the
songs of those not owned. The editions keep that rule: a song shows for a DLC that counts as owned, and for no other,
with the CDLC skip on or off. Steam installs nothing for these DLC. So a copy or refresh looks in every place that can
say who owns them (`rs1_owned` in `gamefiles.py`). One yes is enough:

- **The Steam client**, when the edition's account is the one signed in.
  - A separate process asks `BIsSubscribedApp` through Valve's library, with the game's AppID, as the game would. It
    is gone before the game starts.
  - `.rearmed/rs1-owned.json` keeps the answer, for a refresh with Steam closed or on another account.
  - Valve's library names each interface's accessor by its version, and a Steam update moves those on. So the
    process takes the newest accessor there is.
  - The account comes from the same library, or from Steam's log when the library has no way to it.
- **The account's ownership tickets** (`localconfig.vdf`): a ticket for the DLC itself, or the DLC list in the ticket
  of the game or of the first Rocksmith.
- **Steam's package cache** (`appcache/packageinfo.vdf`): a package that has the DLC. That file holds the licensed
  packages of the accounts that have signed in to this Steam. So this needs no running Steam. It says that an account
  of this Steam owns the DLC, not which.
- **The first Rocksmith installed by Steam**: the DLC of its installed depots, in any Steam library.

The sum goes into `RS_STEAM_OWNED` in `steam.env`.

- The Steam layer reports these only through `BIsSubscribedApp`. As with real Steam, they are not DLC of this game.
- The copy reports what each place found, in one `Rocksmith 1 DLC:` line each. It names every DLC that counts, with
  its songs and the places that have it.
- `.rearmed/rs1-dlc.txt` lists every DLC of the archive.
- AppIDs set by hand are a test's way to make a DLC count: `RS_STEAM_OWNED` in `options.env`, or the installer's
  "First Rocksmith DLC list (for tests)". The launcher adds them to the copy's list
  ([What the launcher passes](#online-services)).
- The launcher logs how many count at each start (`[steam] first Rocksmith DLC counted as owned`).

## Online services

The game never reaches the network. Three layers see to it: the offline Steam layer ([Steam](#steam)), the online
stub and the network guard.

**The online stub.** An offline layer replaces the game's Rendez-Vous/Uplay layer. It is the `online` override
module (`shims/game/src/online_stub.cpp`, `tools/ws7/recomp/overrides/src/online_glue.c`).

- No login is started.
- Enter on the title screen goes straight to the profile list.
- Requests get the answers the game gives when Ubisoft's servers can't be reached.
- `crd` is never read.

**The network guard.** `tools/ws8/netguard` is inserted into the game at every launch. The launcher refuses to start
the game without it. The guard refuses, and logs to `logs/netguard.log`:

- every connection and datagram that isn't local (`connect`, `connectx`, `sendto`, `sendmsg`). An address shorter
  than its family's counts as not local;
- every host-name lookup but `localhost`'s (`gethostbyname`, `gethostbyname2`, `getipnodebyname`, `getaddrinfo`);
- the reverse lookups `gethostbyaddr` and `getnameinfo`, for an address that isn't this machine's;
- every attempt to open a web page: `system` and `popen` of a command with a URL of any scheme, a `www.` address or
  the `open` command.

It doesn't cover the resolver library, dns_sd or CFHost. Nothing of the game or the port calls them. An address from
them would still be refused at the connection.

**A start that isn't the launcher's**, such as the game's app opened from the Finder or a debugger, has no guard
inserted: dyld inserts a library only at a start.

- The app then starts itself again with the install's `libnetguard.dylib` inserted (`netguard_start` in
  `rc_main.c`). If the guard is still missing after the restart, the app stops.
- A build with no install's guard to find (a build folder's tests) says so in its log. It runs with the other two
  layers.
- Learn & Play starts again with the same guard when it has mods to load
  ([Windows design](../windows/DESIGN.md#online-services)).

**On iPhone and iPad** the guard is narrower. iOS can't insert a library. So the runtime binds the game image's
imports of the guard's names to the guard's own decisions (`ios/mac/rc_ios_bind.c`), with the same log. Native code
linked into the app (FFmpeg, the app's own) isn't covered at run time. Instead, `ios/check.sh` checks it at build time
for an import of those names. The app loads no mods ([ios/README.md](../../ios/README.md#the-mac-game)).

**What the launcher passes.** The launcher gives the game four keys of `game/.rearmed/steam.env` and no others:
`RS_STEAM_DLC`, `RS_STEAM_OWNED`, `RS_STEAM_LANGUAGE` and `RS_STEAM_ID`.

- So the file never chooses the Steam layer's mode, folder or library, and never keeps the stored credentials.
- Each key is passed unless it is set already (`options.env`, `launchctl setenv`): a value set by hand replaces the
  file's. The exception is `RS_STEAM_OWNED`: the AppIDs set by hand are added to the file's ([Steam](#steam)).

**`Rocksmith.ini`.** The game's `Rocksmith.ini` is the one it saved itself. The first time, it is the copy of the
install's. At every launch, `[Net] AutoLogin=0` and `[Renderer.MacOS] DisableBrowser=1` are forced, also in a file
that lacks the key or its section. With no file at all, the launcher writes one with just those.

## Input

The shell (`rsp_shell.m`) hands key, pointer and focus events to the engine, through the game's own input function
and `SetAppFocus` (the hook points `input_sink` and `set_app_focus`). It adds the keyboard keys the original lacked
([INSTALL.md](details/INSTALL.md#keys)). Learn & Play's input is a layer of its own
([Windows design](../windows/DESIGN.md#input)).

**Quitting.** Command-Q and the close button ask the engine to quit, as EXIT GAME does from the game's own menu
(`rsp_request_quit`: the ServiceManager's quit byte).

1. The frames go on while the services shut down.
2. When the engine says it is done, the frame thread runs the game's shutdown (`game_shutdown`, from the main
   controller's `dealloc`, as in the original).
3. It ends the process (`rsp_exit`).

That shutdown's last check, of the game's JSON tables, crashed when the quit came while the profile's gear was
loading. The built-in fixes prevent that ([A clean quit while the gear loads](#a-clean-quit-while-the-gear-loads)).

## Built-in fixes and mods

Each fix is a native replacement of a game function, or a hook on one, with a switch
([INSTALL.md](INSTALL.md#settings-and-switches)). `RS_MODS_LOG=1` logs what they apply, as `[rs-mods] ` lines in the
edition's log. The sources are in `tools/ws7/recomp/overrides/mods`:

- **One source for both editions.** A fix that needs nothing specific to one game is written the way a mod is
  (`rc_mod.h`). It names the game's functions and fields and looks them up when it runs. So the same file is built into
  both apps.
  - `mods_shared.c` has the switches, the log and the start (`rs_mods_start`: it reads the switches, raises the
    open-file limit and adds the hooks).
  - It also has the intro skip, the song ownership during a mount, Player 2's saved input, Skip Tuner in the
    Guitarcade and the lock on the menus' sound parameters.
  - It also has what the two batched DLC mountings share: the song manifests, the loader thread's pause and a step's
    file questions.
  - `framerate.c` has the frame rate fixes.
  - This edition starts them from a constructor, as the launcher has set the environment by then.
- **Each edition's own.** Some fixes sit where the two games' code differs: the batched DLC mounting loop, the Auto
  Save skip, the Direct Connect overlay's file open, the path cache, the number hash and the signature skip.
  - This edition's are in `mods.c`, with four fixes only this edition needs: the keys, the thread priority, the FFT
    setups (in `fftsetup.c`) and the quit's JSON tables (in `quit_tables.c`).
  - A function named in `tools/targets/names/overrides/mods.list` is left out of the translation and defined there.
    The rest are pre hooks on hook points.
  - Learn & Play's, and why each differs: [Windows design](../windows/DESIGN.md#built-in-fixes-and-mods).

### Built-in fixes

`RS_MODS_FIXES` and `RS_MODS_BYPASS` switch them. They are the rs-mac-fixes behaviours and the RSBypass signature
skip.

#### Batched DLC mounting

This makes loading faster with a large library. The DLC coordinator's update runs its install step, which mounts one
archive. The fix runs the step for `RS_MODS_BUDGET_MS` a frame (default 50), instead of once.

A step is one of three parts that put an archive's songs in the lists:

- The step opens the archive, asks for its song manifest and queues its package.
- The update's head, which the game calls once a frame, loads one package per call.
- The asset loader thread reads the manifest, and the game takes it in on its own thread.

The menu's "Enumerating downloadable content..." and the song lists' filling in follow one flag. The step that finds
no archive left to mount clears the flag. So besides the steps, the loop does four things:

1. It calls the head until nothing is left to load before the next step. So a package is loaded before the next
   archive is opened, several a frame.
2. While archives are mounted, the loader thread pauses 0.2 ms between passes, instead of the game's 10 ms. The
   thread's loop is replaced. A pass ends at the first file it finishes, so with the game's pause it reads 85
   manifests a second at most.
3. If manifests asked for aren't yet answered when no archive is left to mount, the flag is set again. Two mid points
   count them. The flag is held until they are answered, or until none has come for 5 s.
4. It keeps a step from growing with the library. When the game mounts an archive, it asks its file system for the
   hash file of each of the ten shaders in its shader cache (`data/Shaders/Generated/NAME.sha1`), in case the archive
   brings a newer one. The file system asks every archive mounted there in turn. That is 2 ms a step with a hundred
   archives mounted, and 19 ms with 2,300.
   - So within one mounting, a question that had "no" in the step before is asked only of the archive this step
     mounted. The game's own call on that archive asks it (two more mid points, `fs_mount` and `fs_exists`).
   - A "yes" goes to the whole file system after all.
   - At the mounting's end, every question is asked of the whole file system once more. A different answer switches
     this off for the run.
   - A step taken one a frame (`RS_MODS_BUDGET_MS=0`) asks as the game does.

The player may start an enumeration while the flag is held, by pressing ENUMERATE. That ends the hold. Its archives
are stepped from the next frame, and the manifests still to come are waited for along with its own.

Steps alone, as in 1.16.0, left packages and manifests behind. The text went away while songs were still coming into
the lists, and the menus were slow to answer:

- With 147 archives, for 2.7 s after the text went.
- With 2,326 archives, the text showed for 24 s, then the menus were slow for 33 s more. A song list opened 3 s after
  the text went showed 1,227 of the 2,037 matches.

Now the text and the last song end together, after 5 to 8 s with 2,326 archives.

Where the code is:

- The first of the four is this edition's own (`mods.c`: the packages the game has left to load, `dlc_package` and
  `dlc_package_queue`). So is the replaced loop of the loader thread.
- The other three are one source with Learn & Play (`mods_shared.c`). Learn & Play's loop waits for each mount in its
  own way, because there a step taken too early drops an archive
  ([Windows design](../windows/DESIGN.md#built-in-fixes-and-mods)). This game's steps drop none either way (checked in
  1.16.0: [TESTING.md](TESTING.md#unattended-runs)).

#### The other built-in fixes

- **The open-file limit**, which the batched mounting needs. A large library has more archives open than the 256
  descriptors of an app started from Finder. The shared start raises the limit.
- **The song path cache.** Every mounted archive's file checks take the MD5 of the same paths again, under the path
  table's lock. The fix keeps the objects of the 1,024 most recent paths.
- **The number-table hash.** The game hashes a double by its integer part, so every value in [0, 1) lands in one
  bucket. The fix hashes the value's bits.
- **The RSBypass signature skip.** The song loader's call of the DSA verifier answers true, so unsigned custom songs
  load. The verifier's other caller keeps the real check.
- **This edition only:**
  - The keyboard keys the game's character table lacks, and the End key in menus.
  - Worker-thread priority. macOS takes only two of the game's values, and both put a thread at the bottom of the
    scheduler. So a request below the default gets the default.
  - The FFT setups (not in rs-mac-fixes). The note detection makes a vDSP setup for each song it starts and destroys
    none. That leaks about 1 MB a song for the whole run, as in the original.
    - The game's import thunks for `vDSP_create_fftsetup` and `vDSP_destroy_fftsetup` ask the fix first.
    - It makes one setup of each size, keeps it and hands it out again. A setup is tables for a size, never written
      after it is made.
    - A destroy of a kept setup is left undone.

### No intro screens

`RS_MODS_INTRO=0` plays the intro. Shared: a pre hook on `boot_intro_update`.

The boot service ticks the intro movie (logos, legal screens, intro video) in its boot phases 2 and 3. It shows the
title only once the intro has ended.

- The movie's model is loaded as usual, but the movie is never started.
- The tick reports "not busy" until phase 3 has done its steps (archives mounted, venues). Then the intro takes the
  transition of the game's own skip key.
- Both parts matter. Without the model loaded, or with the intro ended before phase 3's steps, the title screen never
  gets its menu movie.

### Auto Save warning skipped

`RS_MODS_AUTOSAVE=0` shows the dialog. A pre hook on `autosave_warning`.

On `OnSignInFlowComplete`, the game's UI event handler restores the player's input mode, shows `RS2AutosaveWarning`
and starts a 4 s timer. The hook does the first and leaves out the rest:

- It stores a token in the handler's dialog slot and a zero in the timer. So the next tick goes on, as it does when
  the dialog's time is up.
- A NULL slot would stop the flow on the profile screen.

### Two players on any input

`RS_MODS_MULTIPLAYER=0` is the original.

Two rules of the game's meant that two players needed two cables:

- The Multiplayer screens ask whether Player 2 is in Real Tone mode, and set them to it when not. Here a profile on
  Direct Connect or the microphone counts as in the right mode (a pre hook on `input_mode_is_cable`, this edition's
  own).
- A saved input is restored for Player 1 alone, while Player 2 takes the first free slot. A shared pre hook on
  `input_bind` finds Player 2's saved input first. It has to be that early, because moving the input of a running
  stream crashes the I/O thread.
  - A slot that Player 3 or 4 kept from another run is given up to Player 2 (`rs_players_give_up`).
  - A Real Tone Cable saved as Player 2's Direct Connect or microphone input is not taken, and the log says so. The
    game's own binding gives a cable to the cable mode alone (`input_cable_slot`).

The menu overlay rewords the notice MULTIPLAYER INPUT SUPPORT, which said Player 2 must use the cable.

### A third and a fourth player

New in 1.24.0; a beta. `RS_MODS_PLAYERS` is 4 by default, or 3. At 2, or any other value, nothing of this is read or
run. What is there and what is left: [the plan](details/PLAN.md#next-work).

#### The switch and the files

- **The sound banks.** The game opens its two main sound banks through FrontEnd_OpenFile, as `data/audio/mac/init.bnk`
  and `core.bnk`, after a try in the language's folder. The tone manager's settings come from a `cacheN.7z`.
  - With the switch on, the hook that opens the menu overlay's files opens `patchupdate/players/audio/mac/<name>` and
    `patchupdate/players/cacheN.7z` first (`rs_mods_players_name` in `mods_shared.c`).
  - The overlay holds these files when it was made with the same switch (`cache_overlay.py`'s `plan_players`, with
    `bank_players.py`). The banks have Player 2's buses, effects, parameters, input sound and events twice more.
    `ToneManager.audio_nodes` has four entries.
  - A bank the overlay doesn't have is the game's own, with a line in the log.
- **When it is off.**
  - With `RS_MODS_OVERLAY=0`, as the players' pages are the overlay's.
  - With `RS_MODS_MULTIPLAYER=0`, the original rule for two.
  - Where a copy has no files of theirs (`Update/game_split.psarc`), because it has an `audio.psarc` or a cache they
    can't be made from. The launchers then start the game for two and say so (`players_overlay` in `launch.sh` and
    `lp_main.c`, `prepare` in Linux's `rs_install.py`).
  - On iPhone and iPad it is refused, with a log line (`players_here` in `mods_shared.c`).
- **For mods.** `rs_mods_start` sets `RS_MODS_PLAYERS` to the number the run has, 2 to 4. A mod that reads it goes by
  that (rearmed-mods does).
- **The other editions.** Learn & Play takes the switch, with the same code and its own banks (`audio/windows`), names,
  edits and mid points ([Windows design](../windows/DESIGN.md#built-in-fixes-and-mods)). Linux takes it too.

#### Their inputs

`players.c`, the same switch. `RS_MODS_PLAYER3_INPUT` and `RS_MODS_PLAYER4_INPUT` each name an input as the game lists
it: `<device> channel <n>` for a device with several.

- **The game's rules.** The game gives each input an id: 0 and 2 the two guitars, 1 and 3 the microphones, 5 none. Each
  of its ten slots of open devices serves one id. Its detection service has a note detector for ids 0 and 2.
- **The slot.** Players 3 and 4 get the ids 6 and 8, which no code of the game's gives a meaning. The slot of the named
  input gets the player's id, unless a guitar has it. This is done after each bind of the game's (`input_bind`), and
  twice a second while a player has no slot: the game's first binding passes no hook point.
- **The detector.** One is made for the id first, by the game's constructor (`detector_init`). The game's two lookups
  give it out while the id is in a slot. Both are hook points for it:
  - `play_detect_input`, called from 91 places.
  - `detect_for_input`, the same as the service's method. The feed of an input's sound calls it on the I/O thread.
  - A detector's listening parts are made when a song starts the input ([The tones and the
    listening](#a-song-for-them)).
- **The sound.** The input manager starts a slot's sound from the names of two events.
  - It is asked to start theirs with `Play_Player3_Input` and `Play_Player4_Input`, the bank copies above. This is at
    the frame after the game starts Player 1's (`Play_Player1_Input`), or after a player gets a slot later.
  - For a slot that plays already, it says yes and does nothing.
  - Their sound isn't stopped when Player 1's is. But it plays only while Player 2 is signed in, the game's own sign of
    Multiplayer. So who plays alone doesn't hear a player kept from another run.

#### Their profiles

- **The list.** The database service keeps a list, Persistent.Profiles, of one property object a player. Every option
  the game reads for a player is that list's entry at the player's number: input mode, path, hand, Override to Max, by
  134 calls of one lookup.
  - Its setup makes two entries, and calls twelve per-player setups with the count 2. The edit group `four_players`
    makes those counts 4.
  - At the mid point `players_profiles`, before the first of them, `players.c` adds two entries, made as the game makes
    its own. Both players then have a profile of defaults.
- **Reading a saved profile** (`RS_MODS_PLAYER3_PROFILE`, `RS_MODS_PLAYER4_PROFILE`: its name).
  - The game's own way stops at two players in every layer, so it isn't used. The profile list's command and the profile
    service refuse a third, and the object that loads and saves a player's file exists for two.
  - Instead, the game's storage reads and parses a file of the save folder (`profile_storage`, as the service has it
    read `LocalProfiles.json`). That list gives the id of the profile of that name.
  - The members of the profile's own file are then merged into the player's entry, over the defaults.
- **Writing it back.** What the player changes is in that entry. It goes back to the same file by the game's own code:
  - the text the game's save makes of a player's entry (`profile_text`, which `GRProfileSave` calls with the player at
    +4 of its request).
  - the game's write of a save file (`save_file_write`, SaveSystemIO's): packed, encrypted and handed to the Steam
    storage's `FileWrite`, the app's copy of the saves. The write's `done` is the game's own for its saves, given no
    context, so it frees and counts nothing.
- **When it is written.** A profile is written when its text is another than at its read or its last write:
  - after each save of the game's for players 1 and 2 (`profile_save_now`). That is the moment after a song, at CONTINUE
    on the options, and the autosave.
  - before another profile is chosen for the player.
- **Never written:**
  - a profile another player has: the other of ours, or Player 1's or 2's. That goes by the names of the save files the
    profile service gives theirs (`signin_save_name_slot`).
  - a profile not read whole.
  - any file but the one it was read from.
  - anything while the Steam storage is not the Steam layer's own, or while the service would write past it
    (`signin_cloud_slot`). The storage is looked up by `SteamInternal_CreateInterface`, and has to be in the layer's
    image.
  - a profile read into an entry that has had another's in this run. The merge leaves in the entry what the other
    profile has and this one lacks. The next run reads it into a fresh entry, and writes it. The log says so once.
- **The file as it was.** Before the first write of a file in a run, the file is kept beside it as it is, with
  `.before-players` after its name and a line in the log.
- The input mode set in memory for the player's input ([the options](#the-multiplayer-options)) is in what is written.

#### The Multiplayer options

`players_menu.c`.

**The page of players 3 and 4.**

- The game's screen is a list of rows from its definition, five a player. Its movie draws a panel a player for it,
  without scrolling. Its class fills it by one function a player (`mp_options_player_rows`, called with 0 and 1). That
  function looks for the rows named for the player's number plus one, and does nothing when there are none. A row then
  carries its player's number, and a change goes to that player's profile by it.
- So the overlay made with the switch adds two stages of the same class and movie to the menus' manifest:
  `MP_Options3` with rows named for Player 3, and `MP_Options34` with Player 4's too (`edit_players_options` in
  `cache_overlay.py`). It also puts a mark in the action of the game's CONTINUE.
- At the mid point `players_options`, the class is about to fill the rows. There the fix sends a marked CONTINUE to the
  page of the run's count. On such a page it calls the game's function for players 2 and 3, and puts the name of the
  profile read into the name row's label. The movie has the name's own text for players 1 and 2 alone.

**OVERRIDE TO MAX.** Every player also has this row, which the game's screen doesn't have. It is the `DDOverrideMax` of
the profile's options, which the game offers in a song's pause menu alone.

- The overlay makes the row from INVERT STRINGS' (`MaxP<n>`, a slider of NO and YES). The movie draws a row at its place
  in the order, and a panel has room for five. So a player's six rows share the five places.
- The game shows and moves the slider as any of the page, and knows no more of it.
- Where the rows are filled, the fix sets it from the player's profile with the game's own calls (`ui_find`,
  `profile_get_bool`, `ui_slider_set`, `ui_slider_refresh`).
- At the mid point `players_options_row`, the page hears of a slider that changed. One named `MaxP<n>` is written to
  that player's profile there (`profile_set_bool`). CONTINUE then saves it with the profile for players 1 and 2, as
  the rest of the page.
- The handler marks the player of a row that changed in a byte for each of the game's two (page+0x402). For players 3
  and 4's rows that is past them: into padding here, and onto the first meter in Learn & Play. So the mid point
  `players_row_marked` leaves their marks out.

**MULTIPLAYER stays open.** The main menu closes MULTIPLAYER while Player 1's input is Disconnected, as the game's
Multiplayer has no input to give. It checks this each frame (0x100357380) and again as the button is pressed
(0x10035d340), by the byte it keeps at +0x4ca. With the switch, each player has an INPUT row on the options, so
MULTIPLAYER stays open (`main_menu_access`, `main_menu_select`). The Tone Designer, closed by the same rule, is left
closed.

**PROFILE** (`ProfileP<n>`, made from the name's row) is on the page of players 3 and 4.

- It is a slider with no words in its definition. Its places are "-" and the saved profiles in the game's order. The fix
  words it where the page would (`ui_slider_text`).
- The one chosen is read into the player's. The one it had is written first, if it changed.
- The player's rows are then filled again as the page's build fills them. The game's function runs with the four sliders
  telling the page nothing (their `ui_slider_changed` emptied for the call). Then the page is told of each
  (`mp_options_row_changed`). Told as they are set, the page would take the path's row for the player changing the path.
  It would then give the profile that path's first headstock before the headstock's row is read.
- The movie keeps the reach a slider was made with. So the row has sixteen places, and a move past the last profile is
  put back.
- The row is also who plays. A player with a profile is in, and one at "-" is out. They stay in order: Player 4 has a
  profile only while Player 3 has one, and loses it with Player 3's. So two, three or four play by the profiles chosen
  (`rs_players_playing`), up to the switch's count, with no count asked.

**INPUT for players 3 and 4** (`InputP<n>`) is made the same way: "Disconnected", and the game's inputs by their names.

- The manager holds its ten one after another (`input_first`, `input_size`), each with its device's name
  (`input_name_slot`).
- Inputs of the same name, as two Real Tone Cables are, are numbered in that order: "Rocksmith USB Guitar Adapter 1"
  and "… 2". The game's own lookup by name finds the first alone. That lookup isn't asked for these players: it takes
  all ten to be there, and an input kept from the last run is looked for before the game has made them.
- The one chosen is the player's from then on, in place of `RS_MODS_PLAYER3_INPUT`'s. The slot the player had is given
  up and its sound stopped. The new one gets the player's id, detector and sound as at the start. It is kept for the
  next run.
- An input another player has is passed over, on to the next free one. With none that way, the slider goes back.
- Only a player who is in keeps an input from the others (`is_in` in `players.c`), or one whose profile is still looked
  for at the start. One who goes out lets go of the slot, its sound stopped, and keeps the name for when they are in
  again.
- One who is out and chooses an input has its slot for the meter while the page is shown, unheard. Anyone else can take
  it.

**INPUT for players 1 and 2** is on the game's page, and theirs is their profile's, as the game's own Options writes it.

- The row has Real Tone Cable, then Disconnected. Then comes each input but a Real Tone Cable (its place is the first)
  as the profile's Direct Connect input, and each of those again as its microphone, "Mic: NAME". This is the list
  players 3 and 4 have.
- An input another player has is passed over for them as well (`game_can`), and so is Real Tone Cable while every
  cable is another's.
- The row shows what the player plays on. Where the input the profile names is another player's, the game has given the
  guitar the first free one. That one is shown (`rs_players_game_has`), with nothing written for it.
- When Player 2 signs in as another, the guitar would keep the slot it has while that fits the mode. So it is first
  given the input the new profile names (`game_take_named`).
- A choice is written to the profile: `profile_set_u8` with the mode's key, `profile_set_string` with the input's
  name. It is put to work as the game does after it has written a mode (`input_mode_changed`, `input_mode_apply`: the
  player's sound stopped and started). The game saves the profile.
- The game keeps the slot a guitar once has, whatever the profile then says: it binds an input that has none. So the fix
  moves the guitar's slot to the input chosen, or gives it up for a mode without one.

**The mode the Multiplayer screens write.**

- As they are built, those screens ask whether Player 2 is on a Real Tone Cable (`input_mode_is_cable`). Of one who is
  not, they keep the mode and write Real Tone Cable. The mode is kept as `CachedInputMode_<user id>`, given back and
  forgotten as Multiplayer is left or the profile signs in.
- [Two players on any input](#two-players-on-any-input) answers for a microphone and Direct Connect. With the row there,
  the players' hook on the same point answers for Disconnected too. Otherwise that choice would last until the page is
  next built.
- Nothing of the game's writes Player 1's mode but the player's own choice and that giving back. The input of players 3
  and 4 is not the game's to write.

**Two cables.** With more than two players, the game's two warnings of two Real Tone Cables ("We don't know which cable
you are using") are not shown, as each player has chosen an input. They are the dialog `TooManyGuitarInputs` at the
tuner, and the notice 34872.

- Their screen (0x1000e11a0) asks `too_many_inputs` before each. From there (its return addresses
  `two_cables_dialog_ret` and `two_cables_notice_ret`) the answer is no, and the notice's byte
  (`two_cables_notice_due`) is cleared.
- Elsewhere, and with two playing (`rs_players_playing`, whatever the switch says), the answer is the game's.

#### A song for them

Play a Song; `players_song.h` says which file has what.

**The games** (`players_song.c`). A song of the Multiplayer menu is a split game. This small object makes two Learn a
Song games, gives each its player's part of the song's definition (`Player1`, `Player2`) and passes every call on to
both. A number (`game_part_set`: 1, 2, and 0 between) says whose part is worked on. What is made then is that
player's.

- Players 3 and 4 get a part each in the definition: the second's, with their number and arrangement.
- They also get a Learn a Song game each. It is made, loaded, updated, paused, asked and ended by hook points on the
  split game's own methods. The split game knows nothing of them.
- At some moments of a song, each of the two waits for the other. Those moments wait for all.
- Without a choice on [the song's page](#the-menus-around-a-song), their arrangement is what the game picks for their
  profile's PATH.
- With three playing there are three games, and no hidden fourth.

**The scene** (`players_scene.c`). The second player's place in the world, camera and starting object are three entities
of `base/game_split.psarc`.

- The overlay made with the switch has a copy of that archive with three more for each of players 3 and 4
  (`plan_players_scene`): `Update/game_split.psarc`.
- The engine opens the archive as a file, so a file provider (`rc_file.h`) gives it the copy's bytes. Without the
  copy, a song is for two, with a line in the log.
- The same overlay lengthens the lists of two in what a song keeps for each player (`edit_players_session`).

**The picture** (`players_view.c`). Everything drawn is in a group: 10 and 11 for the two players'. Each of the two
has a view (a list of what is drawn) and a click (a view drawn through a camera into a part of the screen).

- Players 3 and 4 have groups 12 and 13, with a view and a click each. These are put after the game's in the same step
  of the frame.
- Four highways are a quarter of the screen each. With three, the first has the lower half, and the other two the upper
  quarters (`rs_players_layout`).
- A click has two rectangles: where its picture goes, and what is seen of it. Only the second changes. The glow of the
  strings is a step of its own that takes every picture for a whole screen. So each picture is drawn over the whole of
  it, and gets to its place in the camera. That camera's frustum is made as much wider as the place is smaller
  (`rs_players_see`).
- That step draws the strings of a guitar through the camera the guitar was given. A part of the song gives its guitar
  its own camera (`guitar_camera`) once the game's service for cameras has turned that on, and the service has places
  for three. Player 4's camera is turned away there, so their strings had no glow in 1.24.0. `before_camera_on` gives
  the guitar the camera at the same moment (`part_camera_on`), under the name by which the part takes it back.
- The game hands OpenGL a scissor box and never turns the test on, as two pictures one above the other don't meet.
  Here it is on for a click that has a part of the screen. It is off before the next target is begun, whose clearing
  it would cut.
- The room's four steps are off, so the highways are on black. The guitars' heads are hidden.
- The scene's lights go by the groups too. A thing that appears before its group is set gets all of them. The light
  service takes off again those out of reach, for groups it has as a player's. So `four_players` adds 12 and 13. Left
  on, the lights were for a shader the game doesn't have: gray dots on the fretboard, and gray squares for the arrows
  that say which way a wrong fret was off.

**The view of a highway beside another** (`players_camera.c`). There are two, chosen with **Highways side by side**
(`RS_MODS_PLAYERS_VIEW`).

- *Normal* is the game's own: its camera and the whole of its picture in a quarter of the screen. There the frets are
  half the size they have with two players, and the picture's upper half is empty.
- *Optimized*, the default, shows a piece of the neck of one width: 9.5 frets as wide as those by the nut. The game's
  own picture has 13 at its closest. It shows as much of the height as has the highway in it. So the highway fills the
  quarter from under the bar of the song's phrases to the frets' numbers.
- How *Optimized* chooses a place:
  - The game works out for each frame which frets are played now and in the seconds to come, and where they are in the
    world (`song_camera_range`). The frets of its neck get narrower up the neck. So places are counted along the neck in
    the world, not in frets, and a piece has more frets in it up there.
  - From that list, a place on the neck is chosen that does for as many of the coming anchors as fit together. The view
    stays there, with nothing moving, while what is played is near it.
  - For a jump, the view opens to include the hand still playing and the first new position together. It closes on the
    new place once that is played. The centre and width ease together from the size already on screen
    (`rs_players_place_for`, `rs_players_follow`).
  - What lies a little outside and is soon over needs no move. By the nut, the picture ends a little before the nut,
    with room for a chord's name there. So one place does for the first eight frets.
  - A hand that goes to and fro, or far and straight back, is not followed. It has a larger piece with all of it in,
    still, until one place will do for the next six seconds. A place is chosen once for that stretch.
  - Widening changes the proportions by at most 5% from the close view. The extra height is shared above and below the
    highway.
- How it sets the camera:
  - The game's camera is told of that place in place of its range, so it stays as close as it gets.
  - Each frame puts it straight in front of the place, with its right axis along the strings. The pitch of the game's
    camera is kept.
- The order of what is see-through, the boxes of chords among it, goes by the way the camera looks.
  - The Mac game's renderer returns that wrongly. It keeps the inverse of the view with rows and columns exchanged, so
    the sorter gets the third number of the right axis, of the up axis and of the look.
  - The game's own camera is never quite level, and that little is what orders the boxes. A straight one has none of
    it: every box was as deep as the others, and they changed places from frame to frame.
  - The hook `renderer_camera` returns the way the camera looks, for the cameras put straight and no others. The boxes
    are then drawn from the far end to the near one, as in Learn & Play, whose renderer returns it rightly.
- With four, the lower two quarters have no bar of the song's phrases over them, only the lyrics at the left.
  - So their piece is smaller, 0.87 of the upper two's (`rs_players_scale`), and their highways reach up to under the
    lyrics.
  - A place and its moves are chosen as the upper two's are. Only what the piece has whole to either side is less.
  - That goes by where the quarter is. So a bass, a left-handed player or strings upside down there get the same.
- A highway that has the whole width (Player 1's with three) keeps the game's view in both.

**The guitars** (`players_guitars.c`). The neck and strings come from a keeper with two places. Players 3 and 4 have a
keeper each: a copy with empty places, whose second player they are. It is worked with the game's own methods, the one
that loads the packages the parts are in included.

**The tones and the listening** (`players_tones.c`). The tone system keeps all it has for a player in pairs, some with
no room after them.

- The edit group `four_players` makes the object larger, puts those pairs at its end with room for four, and raises the
  counts. Every reader of a moved field has to be among the edits, also those outside the tone system. One missed read
  kept players 1 and 2 on their first tone.
- Their tones' definitions are in a store of their own. Their effects are made from Player 1's stored ones, listening to
  `<knob>_02` and `<knob>_03`. The detector is tuned from their own profile and arrangement.
- A change of tone ends when the player's rack of gear in the room has it. Players 3 and 4 have no rack, so theirs ends
  when the tone is on.
- With the song, their tones go and their detectors stop, as the game has it for its two.
- The edit group can be off: on Linux, when one of its edits could not be written. The tone system is then the game's
  size, and nothing of players 3 and 4 is read or written in it. They have no tones, with a line in the log.

#### The tuner

`players_tuner.c`. The game's stage for two is shown twice, for players 1 and 2 and then for 3 and 4, with their
profiles, inputs, names and own necks. Inside an event sent from there, the answers are the game's own.

**The guitars and the picture.**

- Players 3 and 4's guitars are made as their turn begins and emptied as it ends, because making a guitar seems to hide
  those already on the screen. The song makes its own.
- A skipped tuner is ended with the game's own `tuner_end` before it is let go, since it has picks in the picture and a
  light in the guitar's list.
- The pause menu's tuner has the game's picture for two, pair by pair. The song's highways come back as it is left.
- The necks of players 1 and 2 stay in the picture after their turn, in the very places where 3 and 4's come. In
  1.24.0 this game showed those: no peg lit in the second turn. `necks_away` has them in the pictures of players 3 and
  4 for as long as that turn lasts, which the tuner doesn't show. Learn & Play has the same change; it was never seen
  to need it.
- The strings' glow goes in the views of its player's half of the picture, asked for by the player's number, and
  players 3 and 4 have neither half. In the song their part at work says which picture is theirs. A tuner has the part
  of player 1 or 2 at work, so theirs was in no view.
  - `before_add_halves` gives it the half of that part while the turn is theirs.
  - The tuner takes its camera back from the guitar as it ends, and the game then makes the glow for the song's camera
    again, with the tuner's part still at work. So after the pause menu's tuner the strings of players 3 and 4 stayed
    dark for the rest of the song, a restart too. `rs_players_view_glow` makes it once more, with their own part.
  - A part of the song lights the strings its next notes are on, but not while a tuner has its player. It asks for the
    tuner at the place of the player's input, and players 3 and 4 have the places of 1 and 2. So those strings were lit
    in the pause menu's tuner. `before_strings` lets no part of theirs do it while the turn is theirs
    (`part_strings_light`).
- The objects' effects (the strings' glow, the headstocks' mask) are drawn once for each camera their step was given,
  over the whole picture. The step has players 3 and 4's cameras from the song.
  - For the second pair, the game's two guitars go back to the song's cameras of the two halves.
  - While the tuner is on, the cameras that no half draws with look far to the side and see nothing. They are set so
    again each frame, and are given back what they saw as the tuner is left.
- With three playing, the second turn's lower half is nobody's. For each frame its click is off, and its camera, the
  song's of Player 2, sees nothing. Otherwise that half would show Player 2's neck with the song's highway.
- The switch for a bass played on a guitar works for the pair that is shown. A Disconnected player is left out, as the
  song's page of the game does. A microphone is tuned.

**A stage with one of the game's two left out** has to be let onto the screen, and kept from going on before it is
there.

- The fault: Player 2 on Disconnected, with a third player playing.
  - The menus ask a stage each frame whether it has come (its vtable's slot 11). The tuner's (0x1008abda0) says no while
    either of its two has no tuner, or one that isn't ready (+0x11). With a tuner let go as the stage is made, the stage
    stayed behind the song's page for good, its other tuner at work unseen.
  - When that one had ended, the stage went on to the song from there. The game's menu (its update 0x10036be00) kept
    the stage's view among those coming in. A view that leaves waits for those to have come, and the top view has the
    buttons only when none comes or leaves.
  - So from the song on, nothing took a key: no pause, no Riff Repeater. The results went on by their 20 seconds, and
    the song's page after them was dead.
- The fix:
  - `tuner_stage_in` now answers for a stage with a player who has ended and has no tuner: the stages' own answer
    (`ui_stage_in`), and the wait for the tuners that are there.
  - `tuner_stage_complete` is put off, to be asked again the next frame, until the stage has been on the screen (its
    state 0x12, or 0xf) since it was made. After that it isn't: the answer to Skip Tuner's question ends the stage in
    one frame, in which the stage is coming back from under the question (9).

**The lines of each player's tuning** at the stage's right ("E STANDARD") are the stage's data. They are written as it
is shown (0x1008aa720, from the tunings it keeps for the pair at +0x274 and +0x28c).

- The movie's `TunerScene` made their texts once, and had nothing that wrote them again with new data. So the second
  turn kept the first pair's.
- The overlay's edit of `tunermenu.gfx` (`edit_tuner`) gives it the `UpdateTextFields` that the scenes' base calls when
  there is one. It writes each line's text and its place again.
- The stage tells its movie of its data (OnChange, by `ui_stage_state` 0xf, in the base update 0x1002f1620) only when
  a part of it changes. For the second pair, `players_tuner.c` sets that state once the stage is on the screen with
  nothing new to show. It empties an absent player's line after each time the stage is shown.

**A bass's tuning.** The session keeps the tuning a song has for a player by their instrument, a guitar's or a bass's
(`player_instrument`, by the table `player_instrument_fixed` before the profile).

- The table has nothing for players 3 and 4. It is made to say "ask" for them before their tunings are kept
  (`rs_players_instruments`), not when their guitars are first made, which is later.
- Before that, the first song of a run kept a bass's tuning as a guitar's. The tuner looked for a bass's, and had E
  standard for it.

**Calibrate in the second turn** opens the game's calibration page for two for players 3 and 4
(`UIMenu_CalibrationMeter`, vtable 0x101809798, the stage `CalibrationMeter_MP`).

- What the page keeps, by the player's number (0 and 1):
  - the input of each at +0x440 (0 and 2, from its maker 0x100658b50).
  - from +0x280, 0xe0 a player: the names of the sound parameters it sets (`P%d_InputVol_CalibrationSwell`,
    `..._Calibration`, `..._Calibration_Return`, `P%d_NoiseFloor`), and the events it posts
    (`InputCalibrate_Start_P%d`, `_Stop_`, `_Full_`).
- It writes the result into the player's profile with `profile_set_float` (0x1001c1bd0), under `NoiseFloor` and
  `InputVolumeCalibration`, each with `Bass` after it for a bass, as `input_levels` reads them. It reads its meters from
  the input's detector (0x100232250, by `play_detect_input`).
- So as it takes its data (`calibration_load`, slot 5), the inputs become players 3 and 4's, and the names say P3 and
  P4 (the same length, changed in the page's own text). While its methods run (slots 6, 7, 8, 12, 18), the profile of
  player 0 and 1 is that of 2 and 3, as for the stage.
- It is theirs only when it is made within three seconds of a button pressed in their turn. Otherwise it is the game's.
- With three, the page's own byte for two players (+0x4b4, the movie's `IsMultiplayer`) is cleared once its two meters
  are made. So it waits for Player 3 alone, and the second meter, its name empty, is nobody's.
- As it goes, the stage is shown again for players 1 and 2. At its first frame with nothing new to show, the stage is
  completed. That begins the turn of players 3 and 4 again, whether or not they have tuned.
- The parameters `P3_`/`P4_InputVol_Calibration...` are not among the overlay's copies of the banks'
  (`tools/play-native/bank_players.py`). Nor are the ones `players_tones.c` sets at a song's start.

#### The menus around a song

**The mixer** (`players_mixer.c`). The game keeps every volume, Player 2's too, in Player 1's profile, by a key for each
row's ID. A row with an ID it doesn't know is shown and moved, but written nowhere. The rows of players 3 and 4 are such
rows.

- Their values start from the volumes of the player's own profile. What is changed is put into it (`profile_set_float`,
  its Options, as the game keeps Player 1's), and [written with it](#their-profiles).
- The sound is set where the game sets its own (`volumes_apply`), and when a volume, a profile or an instrument changes.

**The pause menu's small tuners** (`players_pause.c`). As a song's pause menu is made, its stage puts an object in its
data for a small tuner, and in multiplayer one for Player 2. It makes the component each asks for, and gives the
second its input (2; the first has 0). A component has its input's note detector find the pitch while it is there, and
tells the bar the movie draws for it.

- After the game's two, the same is made for each of players 3 and 4 who plays (`pause_stage_load`), on their own input.
  The game finds its detector as it finds its own.
- The movie has a bar only for the two names it knows. So the overlay's edit of `pausemenu.gfx` (`edit_pause`) makes one
  for each of the two more that has data: where Player 2's was made, with those before it a step further up.

**The names over the highways in the pause menu** (`players_names.c`). Over a song's pause menu (and its Riff
Repeater's) is the game's panel of names. The game fills it with a name, a path and an input for its two
(`input_names_fill`) and says the screen is split. Its movie puts each one's icon and name at the top right of their
half.

- On that panel, and not the tuner's (`IsTuner`), the same is written for each of players 3 and 4. For every player it
  is also written how far their icon and name go. That is from the game's place of the first or second player to the
  top right of their own part of the screen (`rs_players_layout`).
- The overlay's edit of `dialog.gfx` (`edit_names`) has the movie make, place and hide theirs with the game's own
  code. The code is run again with players 3 and 4 given as 1 and 2, and the panel's lists of icons and texts swapped
  for theirs. So the game's other texts, a title's, never meet them. Then it moves each. A panel without them has
  theirs taken away.

**The meters.** A meter's level is its input's note detector's, which the game starts in the menus for its own two
inputs. The options page starts those of players 3 and 4 while it is shown, and stops them half a second after.

**The song's page** (`players_arrangement.c`). The overlay gives it a button for each of players 3 and 4, under IDs the
page's movie has a place for and nothing else uses (`edit_players_arrangements`).

- A press is handed to the game as Player 2's. Player 2's place in the list of arrangements is lent to the player, and
  put back as the page is built again. The choice is the song's, for the run.
- Every player's button has the name of their arrangement after its words.
- With any of the game's two on Disconnected, the page writes what Disconnected Mode means for a song
  (`DisconnectedModeText` among its `TextFields`, in `song_page_texts`, 0x10033dfa0). It has room for that above one
  player's button; with a button a player, the words lay under the first rows. The game's Multiplayer didn't come
  there: it is closed to a Disconnected Player 1, and Player 2 had a cable.
- In multiplayer the text is taken out. The page's `IsInputModeDisconnected`, which draws the text's box, is unset. The
  game has both so for a player with an input.

**The results** (`players_results.c`). The page after a song is shown twice, for players 1 and 2 and then for 3 and 4.
The second is a stage of the overlay's (`edit_players_review`), as a page can't lead to itself.

- While it is made, what it asks about players 0 and 1 is answered for 2 and 3: the session's results, the statistics,
  the levels and the names.
- The game keeps the statistics of players 1 and 2 alone, and refuses a player past two. So those of players 3 and 4 are
  not in their profile. Their mastery is worked out here by the game's own rules, from the saved profile's. It is
  [kept with their choices](#what-is-kept) each time it changes.
- The second time, no leaderboard is asked and no song counted.
- With three playing, it is the page for one player, with Player 3's name in the artist's line.
- The missions are Player 1's, and hear nothing from the games of players 3 and 4 (`players_song.c`).

**Between the songs of Nonstop Play** (`players_nonstop.c`). Under the played song, the page there (`NonStopPlay_Hub`)
has the best mastery of its arrangement and its accuracy. They are Player 1's alone, with two playing as well: it asks
the statistics about player 0, and has one place for each number.

- With more than two playing, the numbers are each player's in turn, with "P1" to "P4" in front of the words. The
  page's time is shared out between them. The page has a way to show its data again, which it uses when the next song
  is changed. A turn is shown that way.
- Player 2's come from the game's statistics, for the arrangement they were last written for. Those of players 3 and 4
  are the ones kept for the results.
- What the page adds up over the whole of Nonstop Play, it keeps for players 0 and 1, and shows at the end of a game for
  one only. Nothing of that is changed, and none is kept for players 3 and 4.

**Player 2's profile** (`players_signin.c`). Player 2 has PROFILE on the options. So the overlay made with the switch
keeps the way by the screen that asks for it under another name in the main menu (`edit_players_main`), which the game
doesn't look for.

- The row can have no profile for them: each saved one has a player, or there are more than its 16 places. Then a pre
  hook on `main_menu_select` gives the way its name back before the game looks (`second_way` in `players_menu.c`). The
  screen comes, which also makes a new profile.
- The player is signed out and in by the profile service's own calls, with the id from the game's own list. So the game
  loads and saves the profile.

#### What is kept

`players_saved.c`. What isn't in a profile is in a text file of ours, `players.txt` in the app's home.

- It has each player's last profile and input. Under a profile it has a line for each arrangement played with it as
  player 3 or 4, by the arrangement's identity.
  - The line has the six statistics of a song the results use: the best mastery and the one before it, the last and the
    one before it, the game's fifth, and the times played.
  - A song's begin a run with those, and with the profile's own best and count where its owner has got further since.
  - At most 1024 arrangements are kept, the one kept longest going first.
- The rows of the options (PATH, the hand, the strings, the headstock, Override to Max) and the two volumes are kept
  there too, by the profile, until the profile is written. They are put over it as it is read, which makes it one to
  write. Once it is written, they go from the file.
- A file of a run before profiles were written (version 2, with them) is read so, once. A later version's file is never
  written over. Version 1 had no songs.
- The environment's names win.
- A file that can't be read is passed over. So is, by itself, a song's line with numbers that are none of a song's.
- The difficulty a song has reached for a player is in the profile in memory by the player's number
  (`DynamicDifficulty` of the profile and of the song's entry in its `Songs`). So it is in what is written, where the
  game writes it for a player past two (not run).

#### A microphone for players 3 and 4

A microphone is the input mode in their profile in memory. The detector, the song and the gain read it by the player's
number.

- INPUT lists every input but a Real Tone Cable a second time as "Mic: NAME". `players.txt`, `RS_MODS_PLAYER3_INPUT` and
  `RS_MODS_PLAYER4_INPUT` name one as `mic:NAME`.
- The device's name goes into the profile beside the mode (`set_mic`), as the game's Options write the two. So the
  profile played alone is on that microphone. A Direct Connect input's name does not go in.
- With no input (INPUT on "Disconnected") the mode is Disconnected, as the game's two have it. A song's game asks the
  mode whether to listen for the player's notes. A mode left from an input they had earlier counted every note missed.

#### The text and the look

- The lyrics are the game's object with its height set each frame, in the strip between the two rows (`players_text.c`).
- The title and the tones' names are clips of one movie. Their data gets a place and a size of ours, which the overlay's
  edit of `notifications.gfx` (`edit_notifications`) reads. So the title is in the same strip, and a tone's name in its
  player's own part.
- The bars of the song's phrases are Player 1's, along the top for all (`players_skyline.c`).
- Each player's strings have the colors their own profile asks for (`players_colours.c`).

### The same at any frame rate

`RS_MODS_FRAME_RATE=0` is the original. Shared: `framerate.c`, with hooks at eight mid points (`fps_*`), and each
game's places in its `mids.map`.

The game's frame time is whole milliseconds with no lower bound. Some of its code counts frames, which goes wrong above
60 a second:

- Calibration sizes its averaging window as the frames of one second, over buffers of 100 samples a player. So above
  100 frames a second, player 1's samples run into player 2's.
- Calibration moves the input level one step a frame, so its loop runs faster with the frame rate.
- The tuner lets a string drift for two frames before its hold loses ground. It averages levels and notes one a frame,
  for its volume and wrong-instrument warnings.
- A menu panel's hold takes at least 1/15 s off its timer each frame.

The hooks put each right by the frame's own time (`framerate.h` has the arithmetic):

- They act only for a frame shorter than a 60 Hz one (under 14.5 ms). At a steady 60 Hz and below, the game runs as
  it always has.
- At 60 Hz, a late frame is followed by a short one (11 ms after 22). That short frame still makes every check the
  game makes, and takes its steps by its own time.
- Above 100 frames a second, calibration's average covers the buffer's 100 samples. That is less than the second it
  covers at 60 Hz.

### The notes against the music

`RS_NOTE_TIMING=N` moves the notes N milliseconds against the music (-300 to 300; 0 unless set). Shared:
`note_timing.c`. The setting is on the Linux edition's page alone so far ([PLAN.md](details/PLAN.md#open-issues)).

Both games take a song's time from its sound. Each frame, the song's player asks the sound engine where its music is
(Wwise's `GetSourcePlayPosition`, whole milliseconds; the Mac's 0x100246210, Learn & Play's 0xfcc550). That is the
place the engine is mixing, not what is heard: a piece waits to be played once it is mixed. From there:

- **The lyrics, the notes counted as missed and the note detection** take that time as it is.
- **The highway** has two more things added, for what it draws and nothing else:
  - the profile's own **Display Lag Correction** (OPTIONS, VISUAL SETTINGS): 0 to 300 ms, 50 in a new profile, read as
    the song is loaded (`song_part_lag`);
  - up to 80 ms less for a song slowed down (`song_part_ahead`).

So the game has a setting for a slow screen, which moves the notes and not when they count as hit. It can only bring
them sooner. `RS_NOTE_TIMING` adds to the same sum, and to the lyrics' time: above 0 the notes come sooner, below 0
later, for speakers that play a little late. A player who follows a sound that is far later plays too late for the game.

For a song slowed down it adds as much less, so that the milliseconds stay the clock's. The speed is what the sound was
last told (`Time_Stretch`, read at the hook point `ak_set_rtpc_name`), not Riff Repeater's slider: at 88 on it a song
plays at 0.74 of its speed, by the game's own curve. The Mac game has that curve written out where it tells the sound.
So a mod's answer at `rr_speed_ratio` doesn't change the speed there, and isn't asked for.

- A song's part makes its times anew each frame, in a method that all of its classes have (`song_part_tick_slot`). A
  native one is put in front of it in the vtable of a song's class, as for
  [Adv Display Settings](#rs-re-armeds-options-in-adv-display-settings). It runs the game's and adds the shift. The part
  comes from the hook point of its camera, `song_camera_range`. So there is no new hook point, and no game has to be
  translated again.
- The lyrics' time is moved at the hook point `lyrics_update`, after the mods' own hooks there. A mod still has the
  song's own time.
- An edition can also draw the notes as much sooner as its sound leaves sooner after its mixing than the Mac game's
  (`rs_notes_sound_early`; `RS_MODS_NOTE_SYNC=0` is the original). Learn & Play on Linux does
  ([Linux design](../linux/DESIGN.md#audio)). A change of that goes in at 2 ms a second while a highway is there.

### The guitar's delay in the sound engine

A trial, off by default and shared (`guitar_delay.c`): four numbers of the game's own sound settings hold a player's
guitar back, and each has a switch that changes it as the game loads it. The switches are on both installers' pages, for
both games. They have not been tried on a Mac ([PLAN.md](details/PLAN.md#open-issues)).

| Switch | What it changes | Less delay |
|---|---|---|
| `RS_AUDIO_GUITAR_START=1` | The event that starts a guitar waits 480 frames (10 ms), and the engine's blocks are 256. The guitar so starts inside a block, and 96 frames of it wait in the engine for as long as it plays. On: 512, two whole blocks. | 2 ms |
| `RS_AUDIO_GUITAR_LIMITERS=1` | The two peak limiters on a guitar's way, before its tone (-8 dB, 50:1) and after it (-0.1 dB, 10:1), hold it back by 1 ms each to see a peak before it comes. On: by one frame. | 2 ms |
| `RS_AUDIO_GUITAR_GATE=1` | The noise gate opens in 1 ms. On: in 0.1 ms. This is for a note after a silence; one after another note finds the gate open. | about 2 ms |
| `RS_AUDIO_LAST_LIMITER=1` | The last limiter (-0.5 dB, 50:1), for the song's sound too, looks 1 ms ahead. On: one frame. | 1 ms |

- **What it costs.** The first switch changes when the guitar starts and nothing of its sound. With the others a peak is
  over before the limiter answers, or a click gets through the gate. In the measurements made-up strings kept their
  loudest peaks to 0.1 dB, and sharp clicks came out up to 4% higher
  ([figures](../linux/details/PERFORMANCE.md#less-guitar-delay-inside-the-engine-the-trials)).
- **How.** `ak_action_delay` is what an event's action waits: a play action's 480 becomes 512. `ak_limiter_settings`
  and `ak_expander_settings` copy an effect's settings from a sound bank into the effect. The hook after them puts the
  changed number over the copy. The bank stays as it is, and the parameters that the game sets in play (the gate's
  threshold) come later and aren't touched.
- **Whose effect it is** goes by its settings, which are those three limiters' alone among the 20 in the game's banks,
  and the gates' alone among the expanders. A number that isn't the game's is left as it is.
- **Not 0 for the look-ahead.** Under one frame (0.000021 s) the limiter's own loop never ends, in both games.

### The sound engine's block, and its render when it is needed

Two more trials for less guitar delay, off by default (not released). Both came from the Linux edition, where they are
measured ([figures](../linux/details/PERFORMANCE.md#less-guitar-delay-inside-the-engine-the-trials)). On a Mac they were
played at 64 and 32 once, on an M1 ([what it showed](details/PLAN.md#open-issues)), and the delay wasn't measured.

**`RS_WWISE_BLOCK=128`, 64 or 32.** The engine makes 256 frames of sound at a time, 5.3 ms, whatever the output's buffer
is. The size is a constant all through its code.

- The translation has all four sizes in it, and the switch chooses at the start. So nothing is translated or built
  again for another one. The edit groups `wwise_block_128`, `_64` and `_32` (`tools/targets/mac-x64/edits.map`) each
  have a switch in the translated code. Without the switch the code does what it did
  ([the recompiler](../recompiler/README.md)).
- `audio_ring.c` reads the switch and turns its group on. The cabinets' convolution for a smaller block is
  `audio_conv.c`. Linux has more on both ([its design](../linux/DESIGN.md#audio)).
- With 64 or 32 the game takes the guitar in blocks of that size too, where it asks for 128. `audio_chan.c` hands it
  slots of what it takes (`rs_audio_input_slot`). With slots of 128 the game would read the first half or quarter of
  each and drop the rest.
- The output's buffer is the block's size too, unless `RS_AUDIO_FRAMES` says another (`rs_audio_default_frames`). A
  larger one takes several blocks at a time. That gains nothing, and the guitar's queue holds five blocks at most. With
  an input and an output on two clocks it then ran over again and again, and each time was a dropout. A buffer that is
  set larger all the same keeps no spare slot in the queue (`trim_limit` in `audio_in.c`), so that the queue is trimmed
  before it is full.
- The output's buffer can be as large as the game's ring, not half of it (`rs_audio_output_cap`), as each block
  comes when the output asks for it. On an interface that has inputs too it is at most the guitar's slot.

**`RS_AUDIO_ONE_CALLBACK=1`.** As the game has it, the engine's thread renders what the output's ring has room for, a
period ahead. On, the output's own callback asks that thread for the render just before the game's sink reads the ring,
with the guitar's sound that has come by then. It is on by itself with a smaller block; `=0` turns it off there.

- The rule is one code for every edition (`overrides/src/audio_ask.c`). The callback waits three quarters of its period
  at most, and doesn't ask while a render is still going. So a slow render costs the output a dropout and not the
  device's cycle.
- The game's silent output has no callback to ask. The game goes over to it when the output device goes away, and it
  frees a place in the ring by the clock and signals the engine's semaphore. So after 100 ms without a callback the
  thread renders once for each of those signals, until a callback asks again. Without that the ring stayed empty and the
  game could stop.
- Here the callback is the one the game gives its audio graph (`AUGraphSetNodeInputCallback`). `audio_out.c` puts its
  own in front (`ask_first`), which asks, waits and calls the game's.
- The wait is a Mach semaphore each way with a counter beside it (`shims/coreaudio/rs_audio_bell.h`; a futex on Linux).
- The engine's thread stays in the device's workgroup, and follows a change of device between two renders.
- `RS_AUDIO_LOG=1` logs each five seconds' renders, their time, and how many the output went on without.

In Learn & Play both are that game's own ([Windows design](../windows/DESIGN.md)).

### Skip Tuner in the Guitarcade

`RS_MODS_GUITARCADE_SKIP=0` is the original. Shared: a hook at the mid point `tuner_skip_offer`, with each game's
place in its `mids.map`.

Where the tuner menu sets up its buttons, it offers Skip Tuner unless the stage its `OnComplete` names is
`Guitarcade_Game`.

- That one test kept the button from a Guitarcade game's tuner. That left Cancel and Calibrate, and Calibrate comes
  back to the tuner. So a player whose tuner wouldn't finish could play no game but Gone Wailin', which has no tuner.
- The skip itself is the menu's own, whatever the stage: the same warning, then the step a finished tuning takes. So
  the hook only makes the test answer yes.

### Loading-screen fix

`RS_MODS_MENU_RETRY=0` is the original. Shared: the mid points `menu_request`, `menu_locate`, `menu_located` and
`file_indexed`, and a `game_frame` hook, with each game's places in its `mids.map`.

- **The bug.** A menu is a Scaleform movie. Its setup asks the asset locator for the movie's file once. At start-up,
  worker threads are still building the file index. A locator that doesn't have the file yet refuses the request,
  throws it away and answers no. The request's caller ignores the answer. The load group then waits for a movie that
  is never made: the white loading screen, for good.
- **When it happens.** With a community fast-load `cache.psarc` when the CPU is busy, so the index is late.
- **The fix.** It keeps each refused request: the movie, its id and its file's name. It watches the index writer's
  tail for a file of that name. On the workers it only sets a flag under a short lock. At the start of the next frame,
  on the game thread, it asks once more, with the game's own request function and the id it had.
  - If the flag never comes, it asks again every 5 s, six times at most, with a warning in the log.
  - It forgets an accepted request. It also forgets a movie that has changed since it was refused (its first word,
    its name), and one that has waited two minutes.
  - The log has `menu load:` lines.
- **With Metal**, when `cache.psarc` isn't the original, the shell also compiles the shaders before the game starts
  loading, then throttles the compiler ("safe load", [METAL.md](METAL.md#safe-load)). That keeps the CPU free for the
  index.

### A lock on the menus' sound parameters

`RS_MODS_SOUND_LOCK=0` is the original. Shared: hooks on four of the game's functions, `rtpc_cache_add`,
`rtpc_cache_drop`, `rtpc_cache_update` and `audio_service_end`.

- **The bug.** Some menus show the value of a sound parameter of Wwise's (an RTPC): Session Mode's meters, the main
  menu's radio. The game keeps a list of the ones its menus follow, a `std::map` in its AudioService.
  - A page puts its own in as it opens and takes them out as it closes, on the game thread. The game's log calls that
    `RegisterRTPCForCaching`.
  - Once a block of sound, a callback of Wwise's walks the list on the sound thread and writes the values.
  - No lock keeps the two apart. A walk at the list's end as the last entry goes follows a null pointer. One at an
    entry that has just gone writes a value into freed memory.
- **When it happens.** Now and then, as a page opens or closes. It was found in a test build under load, which crashed
  16 seconds after a song's end. The fault is the original's, in both games. On x86-64 Linux the Mac game's own code,
  not translated, crashes of it too.
- **The fix.** The functions that change the list hold a lock, and the walk only tries it. When it is taken, the walk is
  left out, and the values stay a block older.
  - The sound thread never waits, so the menus can't make it late. The game thread waits for one walk at most.
  - No deadlock can come of it: the walk has Wwise's own lock around it, but it doesn't wait for this one.
  - Wwise's lock would keep the two apart too. But the sound thread holds that one while it makes a whole block of
    sound, and the menus would wait for that.
  - The end of the game's AudioService empties the list before Wwise forgets the callback. It holds the lock to its
    own end.
- **How long it is held.** On an x86-64 PC under load: under a microsecond for a change, and 3 to 16 for a walk with
  four parameters in the list, in either game. In Session Mode, which has the most, a walk took up to 20 on average.
- **What it costs the sound thread**, with a busy program for every processor of that PC: one or two microseconds a
  block. Meanwhile the game thread lost its processor with the lock in hand, for up to 26 ms. A sound thread that waited
  would have been that late. Nothing of this has been measured on a Mac.
- **The check** is a mod that changes the list all the time
  ([TESTING.md](TESTING.md#unattended-runs)).

### A tone's sound banks, told on the game's thread

`RS_MODS_TONE_BANKS=0` is the original. Shared: hooks on two of the game's functions, `tone_update` and
`tone_bank_loaded`.

- **The bug.** Each effect of a guitar tone is in a sound bank of its own. A tone waits for its banks, and goes on when
  the last one is there.
  - The game thread asks Wwise for a bank (0x1002c55d0). Only when that call is back does it note that the bank is on its
    way, and which tone waits for it.
  - Wwise tells that a bank is there on a thread of its own (`tone_bank_loaded`, 0x1002c04b0), which puts on the tones
    that wait for it.
  - A bank that is there before the notes are made finds no tone waiting. The notes then say that it is still on its way,
    for good. The tone is never put on, and its player's change of tone never ends.
- **What it does.** Back from Multiplayer, the main menu waits for Player 2's change of tone to end
  (`tone_change_busy`). It then stays an empty room, without its words. The game still draws, and quits.
- **When it happens.** A bank is there within a millisecond on a fast disk. So the game thread only has to lose its
  processor just after it asked. Player 2's tone must need a bank that Player 1's hasn't loaded: a new profile's does, as
  it starts with the default tone. The fault is the original's, in both games.
- **The fix.** Wwise's thread only notes the bank's name. The game thread then calls the game's own `tone_bank_loaded`,
  before and after the tone system's work of a frame (`tone_update`), which is where banks are asked for. The game's
  notes are made by then, and a tone goes on a frame later at most.
  - No lock is held across a call of the game's. One around the asking would be a deadlock: Wwise's thread tells of a
    bank with the AudioService's lock held, and asking takes that lock.
  - Room for 64 banks. With none left, Wwise's thread does it at once, as in the original.
- **The check** holds the game thread after each bank it asks for ([TESTING.md](TESTING.md#unattended-runs)).

### The archives of a long sitting

`RS_MODS_LONG_PLAY=0` is the original. Shared: the edit group `archive_numbers`, one number in each game.

- **The bug.** The game gives each archive it loads for a song, a guitar or a room a number, the lowest free one of 100
  to 199 (`EntityStreamer`, 0x1003d1f20). It never frees one: an archive it lets go of keeps its entry in the list.
  - The 101st archive gets no number. It is loaded all the same. But it can't be let go of any more, and stays in one of
    the 20 places there are for archives in memory.
  - About 13 archives later every place is taken. The game takes a place from the empty list, and crashes: `Segmentation
    fault: address 0x20, at 0x100377f72 (the game's code)`.
- **When it happens.** A song takes one number, or two for the first one. A second player's sign-in takes three, for
  their guitar, and each visit to Multiplayer signs them in again. Both games crashed on the 36th visit of one
  sitting. By the count, about 110 songs would do it too. The fault is the original's, in both games.
- **The fix.** The numbers go up to 999. The game only compares them with each other, and itself leaves out the ones
  from 1000 on where it looks for the next archive to read. The list it goes through gets longer in the same measure.
  What that costs with hundreds of entries has not been measured.
- **The check** is many visits to Multiplayer ([TESTING.md](TESTING.md#unattended-runs)).

### Learn a Song with more than five arrangements

`RS_MODS_ARRANGEMENTS=0` is the original. Shared: the mid point `las_alt_slot`.

- **The bug.** The page's builder fills a slot, `altArrangementsP1_slot%d`, for every arrangement of the song but the
  selected one. The page's movie has four slots. A fifth alternate asks Scaleform for a slot it doesn't have. That
  leaves a display node with nothing behind it, and the renderer crashes on it when it draws the page.
- **The fix.** At each alternate, the builder has the slots it has filled in a local. With four filled, the hook goes
  on at the loop's end, as the builder does for the selected arrangement. So the page shows four alternates. Songs
  with five or fewer arrangements aren't touched.
- **Scrolling.** The rest are reached by scrolling, as RS Extended Range's list does. The code is in `mods_shared.c`,
  at the points `las_alt_slot`, `las_alt_label`, `las_alt_root`, `las_alt_page`, `menu_focus_step_up` and `_down`.
  The game's functions and the page's fields are named in `tools/targets`.
  - The loop's point takes a window of four alternates from a scroll position.
  - The label of the first and last entry gets `(-N)` or `(+N)` for the alternates out of sight.
  - The menu class's focus steps (arrow keys and the mouse wheel) scroll the window when Down is on the last entry
    shown, or Up on the first. The step itself is then made no steps long.
- **A scroll runs the page's builder again**, as the game does on page entry:
  1. The page's record vectors are emptied and the four slots removed. The movie redraws an entry only when its node
     is new.
  2. The recommendation buttons' `States` nodes are taken out of the old buttons and given to the new ones. The focus
     setter refuses a button without one.
  3. The page's own focus lists are put back around the build, as the builder refills the ones it has.
  4. `las_alt_root` merges the previous view definition root (the song header) into the new one.
  5. Last, the focus moves one entry away and back with the game's own steps. That is what makes the movie redraw. A
     rebuilt entry's label ends in a space, because the movie skips a label that is the text it drew before.
- A page opened anew starts at the top (`las_alt_page`, the page update).
- A game whose tables lack a point keeps the first four alternates.
- Page Up and Page Down don't scroll. Learn & Play has them as window messages, and the Mac doesn't have them at all.

#### The co-op song page

The co-op song page's list of arrangements is a page class of its own, with the same menu class under it. It shows
every record in one column: about nine in the panel, and the rest below it, focusable but invisible.

- The movie keeps a row for each entry node and places it by the node's `SortOrder`. So the entries all stay, and
  only the order changes.
- With more than eight records, `coop_sort_order` (in the builder, as it sets an entry's `SortOrder`) gives the eight
  in a window the rows 0 to 7. The others get a row below the panel. The window starts over the selected record.
- The menu class's focus steps go by record. A step scrolls the window onto the target record and runs the builder
  again, with the page keeping its focus lists. Then it gives the game's own step the distance between the two entries
  in the page's focus id list. The movie orders that list by `SortOrder` at page entry, so it is in record order only
  while the window is at the top.
- Enter selects the map's entry for the focus's position, which is then wrong. So `coop_select` takes the record from
  the focused entry's name, `arrangement<N>`.
- Each player's page has its own window. There are two slots. A slot is free again when its page's first word is no
  longer the list's vtable.

### Direct Connect choice

`RS_MODS_OVERLAY=0` reads `cache.psarc` alone.

- The game's code handles a fourth button on the cable screen, `othercable` (Direct Connect), and a fourth value of the
  INPUT slider. But the menu data leaves them out. That data is two JSON files in one of `cache.psarc`'s `cacheN.7z`
  archives.
- At each copy or refresh of the game files, `tools/play-native/cache_overlay.py` adds them to the user's own copies
  of the two files. It stores the rewritten archive in `game/Update/patcharchives.psarc`. That is the patch container
  the engine mounts at `PatchUpdate/` when it is there.
- The tools read and write the archives' tables with the game's own key, found in the game's program
  (`tools/play-native/psarc_key.py`).
- The engine's patch layer takes only its own `.new` and `.delta` archives from the container. So a pre hook on
  `frontend_open_file` opens `PatchUpdate/cacheN.7z` first, and the `cache.psarc` one when the overlay has none. When
  mods have edits of its files, the archive with those edits comes before both
  ([Built-in fixes and mods](#built-in-fixes-and-mods)).
- `cache.psarc` is never changed, so a modded cache still works. One that already has the entries gets no overlay.

### Exit Game

The main menu's UPLAY can't work here. The same overlay makes it EXIT GAME (`ui_menu_pillar_main`: the label, a row
the game has in every language, and the `OnSelect`, `ExitGame`). The game asks with its own dialog, then quits as it
does on Cmd+Q.

### Enumerate

The same overlay makes the main menu's SHOP into ENUMERATE. It changes only the label and sort orders. Its `OnSelect`
still opens the Shop.

- Before it opens the Shop, the game asks `ISteamUtils::IsOverlayEnabled`, and it asks nowhere else. The answer here is
  no, so the Shop never opens. The game stays in the menu and shows a notice, which the overlay rewords. The Steam
  layer takes that call as the press of ENUMERATE.
- The Steam layer (`shims/steam/src/enumerate.h`, shared with Learn & Play) then copies new archives into the copy's
  `dlc/`, on a thread of its own, from the folders in `.rearmed/source.json`.
- It posts `DlcInstalled_t` for 248750. That event's listener asks the DLC service to enumerate, and the game mounts
  what it finds.
- Only new names are written, so nothing the game has open is touched.
- `.rearmed/enumerated.txt` names them. A refresh then takes them into the manifest and `steam.env`, or removes one the
  source no longer has.

### Song list scroll bar

In Learn a Song's list, the scroll bar's thumb could be dragged only near the top of the list.

- The list's menu is `gfxassets/views/las_songslist.gfx`, a Scaleform movie in one of `cache.psarc`'s `cacheN.7z`
  archives. It gives the game each part that can be clicked, with a depth. A click goes to the deepest part under the
  mouse.
- The rows of songs reach over the bar, and the ones below the song in focus are deeper than the thumb.
- The game also reads where the clickable parts are only now and then. So the thumb's clickable area stays where the
  thumb was.
- **The fix.** The overlay's copy makes that area the whole track, which doesn't move, above everything else. It
  changes a few bytes of the list's ActionScript, each change as long as what it replaces. A click anywhere on the bar
  then grabs the thumb.
- A list it doesn't know is left as it is. If an archive holding it can't be read or rewritten, it is left out of the
  overlay, and the menu's edits don't go with it.

#### The game's other lists

The game's other lists have the same script and the same bug: 24 movies of `static.psarc`
(`gfxassets/views/<name>.gfx`: the Tone Designer's lists, settings, profile select, Session Mode's, the shop's and
more).

- Most of them have no bar at all. The lists' class (ListScene) draws one only for a list that asks for it
  (ShowScrollBar), and 8 of the 25 do.
- So the overlay's copy also gives a bar to each list that doesn't ask for one. It goes where the other lists have
  theirs, two pixels right of the list's panel. A list gets none when that would be further right than the class's
  own place for a bar, at the screen's right edge. Load Tone's short list and the skins have no room there.
- It takes the list's own count of entries when the game gives none. The inlays ask for a bar, but the game gives them
  no count, so they had no bar.
- These are actions added where UpdateScrollBar starts, so the script and the movie get longer. A script they can't be
  added to keeps only the thumb's edit.
- The overlay holds each edited movie as it is, beside the archives (`plan_movies`).
- The game's Scaleform file opener calls FrontEnd_OpenFile for every movie. The hook on it opens
  `patchupdate/gfxassets/views/<name>.gfx` first (`rs_mods_overlay_name` in `mods_shared.c`, one rule for both
  editions).
- A movie the overlay doesn't hold opens as before, through a mod's own hook too. rearmed-mods serves three.

### RS Re-ARMed's options in ADV DISPLAY SETTINGS

`RS_MODS_OVERLAY=0` leaves the menu as it is. Learn & Play has eleven of these options
([its design](../windows/DESIGN.md)).

- The options, their switches and files, and why a row is locked, are one source with Learn & Play
  (`menu_options_common.c`). The rest of `menu_options.c` is this game's.
- The overlay adds a button for each of thirteen switches to the menu's definition
  (`manifests/ui_menu_pillar_options.database.json`). Their labels and descriptions are new rows of the game's text
  table (38901-38926, the English in every language). The game lists, sorts and shows them with its own.
- The menu's code knows only the game's settings. So `tools/ws7/recomp/overrides/mods/menu_options.c` puts a native
  function in front of five of its methods, in the classes' vtables, at the first frame:
  1. The list's refresh: each row's current value.
     - A row that can't apply is locked, with why as its value.
     - A row is also locked, showing its value, when the session set it. That happens in two cases:
       - The environment holds a value other than `options.env`'s. The launcher passes the file's lines, but prefers
         the session's.
       - `RS_GL_BACKEND` was set, and not by the launcher (for an OpenGL `renderer` file) or by the shell's own
         restart (`rsp_renderer_env_given`).
  2. A press: Edit Setting opens on the switch.
  3. Edit Setting's build: a checkbox, or a notched slider made as the game makes VISUAL QUALITY's.
  4. Edit Setting's input: a change is written to `options.env`, or for the renderer to `renderer`. It is handed to the
     renderer at once where it can take it (`rsp_live_switch`).
  5. The list's input, described below.
- The menu's movie (`gfxassets/views/displaysettings.gfx` of `static.psarc`, through the same hook as the lists) gets
  two edits:
  - a locked row's label in the movie's own greys;
  - the list, now longer than its panel, scrolled with the focus (SettingsScene's PopulateButtons wrapped), with the
    game's own scroll bar beside it.
- The menu has no code to drag that bar. The fifth native function, in front of the list's input, does it. A press on
  the bar starts a drag, and the game's own Up and Down move the focus to the row under the pointer.

### Song ownership during a mount

Shared: a pre hook on `steam_dlc_owned`.

The game checks an archive's AppID against a list it made once at start, from `GetDLCCount`. So `RS_STEAM_DLC` can't
answer for a song added later.

- While the install steps run, the hook answers yes: an archive in `dlc/` counts as owned, whatever AppID it carries.
  Each edition's mounting loop says when the steps run.
- `RS_MODS_BYPASS=0` asks the list again. Such a song then needs a refresh and a restart.

### A clean quit while the gear loads

Always on. `quit_tables.c`, with `num_table_free` and `json_key_table_free` in `mods.list`.

- The game interns every JSON key and string in one global table, and every number in another. The last release of an
  entry removes it.
- Its shutdown, which MainService's destructor ends with, frees the two tables. First it checks that each is empty.
  When one isn't, it writes to address 0 (`0x1000f8c4d`, `0x1000f5212`). Here that is a trap (exit status -5).
- A table isn't empty when the quit comes while documents are loading. Loading a profile asks for its gear by name
  (`urn:database:json-db:gear_*`: the amps, cabinets, pedals and racks). The asset loader thread reads it, and the
  ManifestManager takes it in on the game thread a few frames later. A quit in between shuts the services down with
  those answers owed, and their documents are never released.
- So in the game tests, about one quit in two crashed: Command-Q at the main menu right after the profile, or EXIT
  GAME, which goes back through the title and the profile first. None crashed after a minute at the menu. The original
  Mac game has the same code.
- The replacements free an empty table as the game does. They keep one that isn't empty, with its mutex, and log how
  much was left (`[rs-mods] quit: ... the table is kept`). Nothing uses those documents before the process ends, and
  one released after all still finds its entry.
- Learn & Play's game has no such check. Its teardown frees the table whatever is left.

### Title logo

`tools/loadscreen` builds `static.psarc.rearmed` in the copy (`install.sh`; never in Steam's folder). It builds it
from the copy's `static.psarc.original`, with a "Re-ARMed" tag on the title logo.

- The launcher uses it when it is there (`RS_REARMED=0` for the original).
- It isn't in the copy's manifest, so a refresh leaves it. The exception: a new `static.psarc` removes it.

### Mods

`tools/ws7/recomp/runtime/rc_mods.c`, shared. Every `.dylib` in `<home>/mods/` is loaded at startup. The
home is the launcher's (`RS_NATIVE_HOME`): with the game on another drive `<home>/game` is a link, and the folder above it
is not the home.

- `RS_MODS_PATH` names another folder or one library. `RS_LOAD_MODS=0` loads none.
- `RS_MODS_OFF=NAME,NAME` leaves those files out. A mod that needs a newer RS Re-ARMed (`RC_MOD_NEEDS`) is left out too.
  Each has a log line.
- The executable exports the runtime, and a mod includes `tools/ws7/recomp/runtime/rc_mod.h`. The guide for authors is
  [Writing a mod](../MODS.md).
- One source and one arm64 dylib serve this edition and Learn & Play
  ([recompiler](../recompiler/README.md#overrides-and-hook-points)).

**A mod that a change here breaks** is left out, before any of it runs, and the game starts without it. Shared by the
three editions.

- `tools/installer/mods.json` says which: a mod's `oldest` is the oldest version that works, and `since` the RS Re-ARMed
  release the change is in. With neither, every version works. Its `others` are mods the installers don't install, but
  know (RS Companion).
- The programs have the list compiled in (`rc_mods_known.inc`, made by `tools/installer/mods_known.py`).
- The loader knows a mod by the version text in it, or by its file's name. A library that doesn't say its version counts
  as too old. The log has `[rc] mod not loaded: FILE: NAME VERSION doesn't work with this RS Re-ARMed, …`.
- The Mac's two apps then ask, before the game has a window (`rc_mods_tell.h`): **Update or Remove…** opens the
  installer, **Play Without It** starts the game. With no answer in a minute the game starts.
- The installer asks at its start, when it is opened again and after a build: update, remove, or later
  ([Installer and build](#installer-and-build)).
- When a change needs it is in [AGENTS.md](../../AGENTS.md#a-change-that-breaks-a-mods-older-versions).

What a mod has:

- **Hook points.** `rc_hook_add_name("game_frame", pre, post, user)` hooks a game function by name. The hook points are
  listed in `tools/targets/names/hooks.list`:
  - 28 are there for mods. Learn & Play has 25 of them.
  - 6 are for what a song does and how it is played (`note_judged`, `song_play_*`), in both games. Mods get the same as
    events ([below](#what-the-game-is-doing)).
  - 168 are for three and four players, a beta, and free to change. This game has 154 of them. The other 14 are
    Learn & Play's own shapes of a Mac function (an entity's id where the Mac passes its address, a string by value),
    which the same `players*.c` hook there. Learn & Play has 130 of the 168.
  - `sz_folder_decode` and `sz_crc_update` are for the Linux edition's native 7-Zip decoder (not released). Both games
    have them, and nothing hooks them here ([PLAN.md](details/PLAN.md#next-work)).
  - Four, in both games, are for [the lock on the menus' sound parameters](#a-lock-on-the-menus-sound-parameters) (not
    released). A mod's hook there may look on, but has to leave the call to the game: the fix holds its lock from its
    hook before to its hook after, and a call the mod answers itself would leave it taken.

  `rc_hook_add` with a game address keeps working. `rc_target()` returns `mac-x64`.
- **Edits and mid points** (`rc_mid.h`), for a change inside a function. The tables
  (`tools/targets/mac-x64/edits.map` and `mids.map`) are for rearmed-mods.
  - Its Seven-String Guitar has the group `seven_string`: 620 edits. They grow the game's arrays for six strings to
    eight, make the chord loops go over eight strings, and set the extended bass's expected pitch.
  - It also has `seven_line`: 2 edits, the section string mask's bits of strings 6 and 7, switched by the mod's
    `string7_line`.
  - It has 152 mid points. Among them are the native charts' `seven_native_*`; the extended bass's `seven_lt0`,
    `seven_pbh`, `seven_s1_bass` and `seven_gkp`; and `seven_e8`, which says the chord loops cover eight strings.
  - Its Plain Packages has `plain_packages`: 2 edits and a mid point.
  - Learn & Play injects `Entity_SetScale` calls for the fret range glow and the barre markers (`seven_glow`,
    `seven_barre`). They are `unsupported` here. This game calls it from the C of the points `seven_frg*_setscale` and
    `seven_pubbc_setscale`.
  - Twenty-five more mid points are the built-in fixes':
    - the eight `fps_*` of the frame rate fixes;
    - `tuner_skip_offer` of Skip Tuner in the Guitarcade;
    - `manifest_request`, `manifest_response`, `fs_mount` and `fs_exists` of the batched DLC mounting;
    - the twelve of the stock-game fixes: the white loading screen's `menu_request`, `menu_locate`, `menu_located`
      and `file_indexed`, and the arrangement lists' `las_alt_*`, `menu_focus_step_up` and `_down`,
      `coop_sort_order` and `coop_select`.
  - Learn & Play has 731 edits in `seven_string`. Many of this game's six-string loops are unrolled. So where Learn &
    Play's edits lengthen a loop, 38 mid points of this edition's own do the extra strings. They are `none` in Learn &
    Play. The 48 points only Learn & Play needs are `none` here.
  - `tools/targets/test_targets.py` (`InnerRules`) holds both tables to what the mod's one source needs. Every point of
    the Seven-String section is placed or `none` in each game. Values and continuations are the same by name in both,
    except the four the mod reads by game. The injected calls are in groups of their own.
- **Files** (`rc_file_provide`, `rc_file.h`): a mod can serve files to the game. The game's file imports are bound to
  the runtime's `rc_file_*`, which ask the mod's provider first. They are `open`, `close`, `read`, `fstat`, `stat`,
  `fopen`, `opendir`, `readdir` and `closedir`: every import it has that reads a file or a folder. The interface is the
  same as Learn & Play's. The build reports it if the game imports another (`gen_thunks.py`).
- **Edits of the game's files** (`rc_asset_edit`, `rc_asset.h`): a mod can change a file inside a `cacheN.7z` of
  `cache.psarc`, or a movie of `static.psarc`. Every mod's edits go into one file, written to `mod-edits/` in the game's
  folder. The pre hook on `frontend_open_file` opens it before the overlay's and the game's own
  ([how it works](../recompiler/README.md#edits-of-the-games-files)).
- **The game's state, keys, buttons, songs and settings** (`rc_game.h`, `rc_keys.h`, `rc_button.h`, `rc_settings.h`):
  [below](#what-the-game-is-doing).
- **Drawing.** The overlay API (`shims/include/rs_overlay.h`) works on both renderers. Its text is drawn by CoreText,
  into an image kept while it is used. A mod that changes a game texture
  uses the render API (`shims/include/rs_render.h`, Metal only). Both: [METAL.md](METAL.md).

A mod built for 1.4.x, without `rc_mod.h`, keeps working here as it was. Learn & Play doesn't load such a mod. The
rearmed-mods library (`rearmed-mods.dylib`, from 0.3.0) is built with `rc_mod.h`. Its names are under "the mods
library" in `tools/targets/names`.

### What the game is doing

New in 1.25.0. The code is one source for every edition, written as a mod is, in `tools/ws7/recomp/overrides/mods`.
Nothing of it hooks the game until a mod, or the companion feed, asks for something.

- **Events and state** (`game_state.c`, `rc_game.h`).
  - A song is told by its sound. The game posts `Play_<key>` on one game object, and a song's sound is the only one
    there with a position that moves.
  - A pause stops that sound, and going on posts the event again from the same place. A jump inside a song that isn't
    paused, as Riff Repeater makes, starts no new song.
  - The pause menu's Restart calls nothing of its own that was found. The sound then begins where it first did, which a
    pause that ends never does. That makes it a new start.
  - The game calls `song_play_end` at the song's end, and when the player leaves by the pause menu. It is the song's end
    when the song isn't paused.
  - Events come on the game's thread, after its frame.
- **Notes** (`note_judged`). The game judges each note or chord once. A hit comes at the note's time, or when a late
  one is found. A miss comes when it is too late for a hit. A pause makes the game miss the notes it lies over.
- **The chart** (`song_chart.c`). It is read from the arrangement as the game loads it (`sng_*`), at full difficulty.
- **Keys** (`mod_keys.c`, `rc_keys.h`). A key a mod takes doesn't reach the game. While the player may be typing, in a
  text entry or a song search, no mod gets one.
- **Controller buttons** (`mod_buttons.c`, `rc_button.h`). For mods that read a controller, and those that listen.
  - `ui_inputmap.database.json` gives each controller button a key: Cross is Return, Circle Escape, the rest F1 to F10.
    `ui_inputactions.database.json` lists the keys and buttons for each thing a menu does, its MacOS and Win32 lists too.
    Both games take no controller name in those lists (tried 2026-12-29). The names `KeyF1` to `KeyF10` have the same
    keys, and no list uses them. So an edit of the file puts them beside the controller's. It also gives Switch Path its
    R1, and the Mac's Restore Gain its Triangle, which the lists lack.
  - A button is sent to `input_sink` as a key with a code of its own, from 0x80 up, so it sets off no hotkey. The Mac
    game's table of codes (`scaleform_keycode_table`) has no F1 to F10, and room for these. Learn & Play's are in
    `win32_input.c`. A few of Apple's keys have such codes too (Spotlight 0x81, brightness 0x90 and 0x91). The window
    leaves those out (`rsp_shell.m`, `w32_input_key`), so that they press no button.
  - A press and its release reach the game in two frames, and what is held goes up when the window leaves the front.
- **Pausing, starting and leaving a song** (`game_control.c`, `rc_game.h`). It presses the game's own buttons, a step a
  frame, until the game's state says that it is done.
  - A screen that has just come takes no button, so the first press waits 0.6 s, and a press that did nothing is made
    again. After 30 s it gives up, with a log line. A press takes a while to show, so what is asked for next waits for it.
  - Back pauses and goes on. Exit is the pause menu's last entry: Down seven times, where the cursor stays.
  - After Play Song the page stays up for 15 to 30 s, and nothing in the game's state says that it was taken. The hook
    point `song_page_open` does. A second request to play does nothing then.
  - The window comes to the front before a song goes on or starts (`rs_window_raise`). Without the front the game is
    silent and pauses the song, unless a mod keeps it on. `set_app_focus` says which it is.
- **Settings** (`mod_settings.c`, `rc_settings.h`). One page for every mod, drawn with the overlay API. Each mod's
  choices are in `settings.txt`, in its own folder: `<home>/mods-data/<mod>/` (`rc_mod_dir`).
- **The companion feed** (`feed.c`, `RS_FEED=1`). The events as lines of JSON on a unix socket in the home
  ([its format](../MODS.md#the-companion-feed)). It has a thread of its own, so a slow reader never holds the game up.

### Control of the highway

New in 1.25.0, in the same folder and by the same rule: nothing is hooked until a mod asks. The game's functions and
fields are named in `tools/targets` ("What a song does and how it is played").

- **One owner.** `highway.c` hooks each function once and asks the mods in turn, so no mod sees another's hooks. A change
  starts from the game's own value each time.
- **Speed and length** (`highway_seconds`, `highway_point`). The seconds shown set both how fast notes come and how early
  they appear. The far end is a place along the highway, so length is a factor on it.
- **Shape.** Every note, tail end and beat line gets its place from `highway_point`. What a mod adds there bends them
  all.
- **Notes** (`highway_make_note`, `highway_place_note`, `note_is_hit`). A changed note is a copy of the chart's. The game
  keeps the pointer, so the copy lives as long as the song.
- **Levels** (`highway_spawn`, `level_core`, `level_copy`). The game takes notes from the level its table has for each
  phrase. A mod's level is written there, and the game's own is put back while the game works out or saves levels.
- **An altered song** (`rc_play_altered`). `level_save`, `level_save_phrases`, `song_stats_save` and
  `score_attack_save` are skipped, so nothing of it reaches the profile. `RS_MODS_SAVE_ALTERED=1` saves it anyway, for
  tests.
- **Camera and places on the screen** (`highway_view.c`). Each part of a song is told its camera once. The place, turn
  and frustum are changed as the game sets the frustum, which it does every frame.
- **Parts** (`highway_parts.c`). The guitar's pieces are the scene's, lent to a player (`guitar_piece_on`), and are shown
  or hidden there. Chord names, fret numbers and the like are never made while they are hidden.
- **Colours** (`highway_colours.c`). The game has one table of string colours for everybody, and asks it with a player.
  The table is filled with that player's just before, and the game's own are back as the frame ends. Learn & Play reads
  it in place in 19 spots, where mid points say whose turn it is.
- **Charts** (`chart_sng.c`, `chart_edit.c`). The arrangement is read into plain arrays as the game is about to parse
  it, changed by the mods, checked, and written again in the game's own format. So the game allocates and links
  everything itself. A change that doesn't pass the check is dropped, with a line that names the mod.
- **Speed and loops** (`play_speed.c`). The speed is the sound engine's time stretch, which Riff Repeater uses.
- **Inputs, profiles and arrangements** (`player_choice.c`). The game's own functions do the work, on its thread. An input
  is given by name between songs only. A profile's option is changed only if the profile has it already. A song's
  arrangements are those on its page, and a choice is written where the page and the session keep it. A variant is an
  arrangement with a mod's edit, which runs as it loads.
- **Drawing on the highway** (`scene_draw.c`, `shims/opengl/src/rs_scene.c`). The mod's quads are drawn within the game's
  own drawing of each highway, by its camera ([Metal](METAL.md)).
- **Players 3 and 4 as a mod** (`tools/mods/players`). The same source as the built-in feature, built as a library with
  only the public headers. It shows that the interface is enough for a mod of that size. No release has it.

## Installer and build

```
choose the game ─┬─ Rocksmith 2014 for Mac → the game in Steam, else Steam downloads the depot and the DLC
                 │                            → static decrypt → shims, app → install → warm shaders → launcher
                 └─ Learn & Play → free space → Steam downloads the depot and the DLC → game-copy → Microsoft DLLs
                                    → code image → lp_install.py build → app-install → build-clean → warm shaders
```

- **The installer app.** `tools/installer/RSReARMedInstaller.swift` (built by `tools/installer/build.sh`) is the GUI
  for both editions.
  - For the Mac game it runs the manual steps of [INSTALL.md](INSTALL.md) with a progress bar: prerequisites, the
    Python environment, the game image (`decrypt.py`), the shims, the app, the install and the shader warm-up.
  - For Learn & Play it runs [that edition's steps](../windows/DESIGN.md#installer-and-build).
  - What the user has to do is shown in a box above the log, from the `guide` lines of the step that waits.
  - Its Refresh Game Files button runs the installed `gamefiles.py refresh`.
  - Its Settings and switches… sheet writes the chosen edition's `settings.env` and `options.env`. That edition's
    launcher reads them at every start. `settings.env` lists the built-in mods switched off; there is no file when
    every mod is on. `options.env` holds every other switch set. `tools/play-native/test_settings.py` checks that the
    installer and both launchers have the same keys.
  - `build.sh` builds a digest of the source into the standalone installer. Before anything runs, the app works out
    the digest over the source it downloaded and unpacked. When the two differ, nothing of the download runs.
- **The installer replaces itself, never the game.**
  - At its start, the app asks GitHub for the newest release. With a third-party mod installed it also asks for that
    mod's. Those are the only network questions it asks unbidden; the game asks none.
  - Update Now downloads that release's zip and the zip's signature. The zip is unpacked only when the signature is
    the maintainer's (Ed25519, with the public key built in; `tools/release` signs).
  - The app in the zip has to be this app at the version the release names. So a signed installer of an earlier
    release isn't taken as a newer one. It also has to be whole (`codesign --verify`).
  - Then the bundle is swapped by two renames on its own volume, and put back if the second fails. The new one is
    opened once the old process has gone.
  - An installer builds exactly the source it was made from, file for file. So the game changes only when the user
    clicks Build & Install in the new one.
  - A copy in a checkout, in a folder it can't write to, or run by macOS from a read-only place doesn't try. It offers
    the release's page instead.
- **Third-party mods…** (`tools/installer/ThirdPartyMods.swift`): optional mods of other projects, from their own
  releases. Nothing is installed unless the user clicks it, and Build & Install never does.
  - `tools/installer/mods.json` is the list: each mod's name, text, page, public key and app. Another mod is one more
    entry.
  - A release is described by its `mod.json`, signed with the mod's own key (`mod.json.sig`, Ed25519). It is read from
    the page's `releases/latest/download/`. Nothing of a release is used before the signature checks out.
  - The version is the signed one. So an old release put in a new one's place is an old version, and no update.
  - The download has to have the size and SHA-256 `mod.json` gives. The app in it has to have the list's bundle id and
    the signed version, and be whole (`codesign --verify`).
  - The app goes into `~/Applications`, or over the copy in `/Applications`. Then it installs its own library:
    `APP --install --home <home>`. When that fails, the app that was there is put back.
  - What is installed is read from the version text in each game's library. A newer library or app stays.
  - A game older than the release needs (`needs` in `mod.json`) is told to update first, and one on a drive that isn't
    connected to connect it. A running game, or the mod's own app open, stops the install before the download.
  - What the start's checks offer waits while a page is open.
  - **Remove** moves the mod's library to the Trash, from both games. Its settings and its own app stay.
  - A mod the game starts without ([Mods](#mods)) is asked about on its own, one question each: **Update** when its
    newest release works and fits this Mac, else **Open Its Page**; **Remove**; **Later**. A game built before `since`
    still runs the mod, so the question comes after Build & Install. A release that is too old itself isn't installed.
  - What a mod's release has to hold to is in [AGENTS.md](../../AGENTS.md#what-the-installer-takes-of-a-mods-release).
- **The game from Steam's console** (`tools/play-native/gamefiles.py`, shared with Learn & Play). Neither edition needs
  its game installed in Steam. `mac-game` takes the first of these that it finds:
  1. the folder the user names;
  2. the game installed in a Steam library (the appmanifest says "installed");
  3. Steam's download of depot 221682, which it starts when the game is nowhere.

  A game that Steam is installing or updating right then is waited for instead.
  - **The download.** `steam_osx +download_depot`, with the app, depot and manifest of the edition's `target.toml`,
    hands the running Steam the command. Only if Steam ignores it for 30 seconds does `steam://open/console` open,
    with the command on the clipboard.
    - Steam's state is read from disk (`SteamGate`). What is left for the user (install Steam, sign in, the right
      account) comes out as `guide` lines.
    - The installer never handles credentials.
    - steamcmd isn't used: it is an Intel binary.
  - **Room.** Steam makes every file at full size first, so the whole depot must be free up front
    (`mac-game-space`). When it isn't, Steam's `steamapps/content` is linked to another disk (`mac-game-redirect`).
    The game's program is checked against the SHA-256 in `target.toml`.
  - **The DLC** (`dlc-fetch`). A downloaded game comes with no DLC. Each DLC is a depot of its own, with the AppID as
    its id, and holds both the `_m` and the `_p` archive.
    - The DLC the account owns are read from the app ownership ticket in Steam's `localconfig.vdf`. Steam writes it
      once the game was started through it on this computer.
    - Without a ticket, they are read from Steam's caches. That covers Learn & Play, which Steam can't start on a Mac,
      and a Mac game never started through Steam. They are the apps of the licenses in `packageinfo.vdf` that the app
      info gives the game as their parent, and everything in a Learn & Play package (`cached_dlc`). Those may belong to
      any account of this Steam, and Steam refuses what the signed-in one doesn't own.
    - Steam fetches them one after another, with the same command.
    - A state file remembers what is done, and what was refused to which account. A DLC that fails is named and
      doesn't stop the install.
  - **No appmanifest.** A downloaded game has no appmanifest either. So:
    - the account is the one whose license has depot 221682;
    - custom songs come from a Steam library's `common/Rocksmith2014/dlc`;
    - the language is the Steam layer's default;
    - the saves are there only when the game has run through Steam on this Mac.

    A refresh of such a copy fetches new DLC first. It works with Steam's download folder cleared.
- **The game files** (`tools/play-native/gamefiles.py`, shared with Learn & Play). The install is self-contained, with
  RS Re-ARMed's own copy of the game files next to the installed app.
  - When both are on one volume, the copy is APFS clones, which share the data with Steam's files until one side
    changes. Otherwise it is a real copy.
  - `.rearmed/manifest.json`, written last, marks the copy complete.
  - A refresh copies what changed, and removes only files of the earlier copy.
  - A game on another APFS drive is copied on that drive instead, as clones (`<drive>/RS Re-ARMed/game`, or Learn &
    Play's `…/learn-play/game`). The edition's `game` path is a symbolic link to it, so the launchers and a refresh
    use the same path. The copy's `.rearmed/link.json` names that link, and a second install doesn't take it over.
- **`tools/play-native/install.sh`** installs a build:
  1. the app and the network guard, into `~/Library/Application Support/RS Re-ARMed/`;
  2. the launcher, into `~/Applications`. It is `launch.sh`, run by the compiled `launch-stub.c`, so that macOS holds
     the app responsible for its privacy questions, not the shell;
  3. the renderer setting;
  4. then `warm-shaders.sh`.
- **The build folder.** The generated C, objects and shader corpus stay in the build folder, and the next build reuses
  them. A changed optimisation switch recompiles everything in that folder.
