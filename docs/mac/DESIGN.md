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
2. links `static.psarc` to the title logo or the original;
3. keeps the game's `Rocksmith.ini` offline ([Online services](#online-services));
4. passes the built-in mods switched off in `settings.env`, and only the 11 keys that file may hold;
5. passes the other switches set in `options.env`, and only the 40 keys that file may hold;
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

Native builds of the same code replace the game's statically linked libraries. They are the override modules
`zlib`, `png`, `jpeg`, `lua`, `crypto`, `efd` and `dsp`, with sources in `shims/game` and
`tools/ws7/recomp/overrides/src`.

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
  - The device runs with a 256-frame buffer (`RS_AUDIO_FRAMES`). It is at most half the game's own buffer, so 128 at
    `LatencyBuffer=1`. It is also 128 on an interface that has inputs too: the guitar input shares its buffer and
    opens it at 128.
  - The game's ring is split, so `LatencyBuffer=1` doesn't crackle (`RS_AUDIO_RING_SPLIT`).
  - The Wwise thread is a real-time thread in the output device's audio workgroup (`RS_AUDIO_RT`).
  - The game opens its sink once and never moves it. So when the default output changes, the override stops the
    game's audio graph, gives its output unit the new device and starts it again.
- **Input buffers.**
  - Stale guitar audio queued from the cable is dropped instead of played late (`RS_AUDIO_INPUT_TRIM`).
  - Another program, such as `rs-tonehost` at 64 frames, may set a smaller buffer on the guitar's device. That audio
    is collected into whole 128-frame slots before the game's input takes it (`audio_chan.c`).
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
minimal static FFmpeg 7.1.2. The build downloads FFmpeg and checks its checksum.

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
Steam lists and reports installed. So custom songs that carry another AppID wouldn't show. Nor would songs that carry 248750, for an account that
doesn't own it. At each copy and refresh, `tools/play-native/gamefiles.py` reads the AppID of every archive in
the copy's `dlc/`. It adds them to `RS_STEAM_DLC` in `game/.rearmed/steam.env`. This is done at install, not in the
Steam layer. The game process then reads no psarc, and both editions share one implementation.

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
  - It also has the intro skip, the song ownership during a mount, Player 2's saved input and Skip Tuner in the
    Guitarcade.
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

The menu overlay rewords the notice MULTIPLAYER INPUT SUPPORT, which said Player 2 must use the cable.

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
  `frontend_open_file` opens `PatchUpdate/cacheN.7z` first, and the `cache.psarc` one when the overlay has none.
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

`tools/ws7/recomp/runtime/rc_mods.c`, shared. Every `.dylib` in `<home>/mods/` is loaded at startup.

- `RS_MODS_PATH` names another folder or one library. `RS_LOAD_MODS=0` loads none.
- The executable exports the runtime, and a mod includes `tools/ws7/recomp/runtime/rc_mod.h`.
- One source and one arm64 dylib serve this edition and Learn & Play
  ([recompiler](../recompiler/README.md#overrides-and-hook-points)).

What a mod has:

- **Hook points.** `rc_hook_add_name("game_frame", pre, post, user)` hooks a game function by name. The 21 hook points
  are listed in `tools/targets/names/hooks.list`. All are functions of this game; Learn & Play has 20 of them.
  `rc_hook_add` with a game address keeps working. `rc_target()` returns `mac-x64`.
- **Edits and mid points** (`rc_mid.h`), for a change inside a function. The tables
  (`tools/targets/mac-x64/edits.map` and `mids.map`) are for rearmed-mods.
  - Its Seven-String Guitar has the group `seven_string`: 620 edits. They grow the game's arrays for six strings to
    eight, make the chord loops go over eight strings, and set the extended bass's expected pitch.
  - It also has `seven_line`: 2 edits, the section string mask's bits of strings 6 and 7, switched by the mod's
    `string7_line`.
  - It has 139 mid points. Among them are the native charts' `seven_native_*`; the extended bass's `seven_lt0`,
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
    Play's edits lengthen a loop, 35 mid points of this edition's own do the extra strings. They are `none` in Learn &
    Play. The 42 points only Learn & Play needs are `none` here.
  - `tools/targets/test_targets.py` (`InnerRules`) holds both tables to what the mod's one source needs. Every point of
    the Seven-String section is placed or `none` in each game. Values and continuations are the same by name in both,
    except the four the mod reads by game. The injected calls are in groups of their own.
- **Files** (`rc_file_provide`, `rc_file.h`): a mod can serve files to the game. The game's file imports are bound to
  the runtime's `rc_file_*`, which ask the mod's provider first. They are `open`, `close`, `read`, `fstat`, `stat`,
  `fopen`, `opendir`, `readdir` and `closedir`: every import it has that reads a file or a folder. The interface is the
  same as Learn & Play's. The build reports it if the game imports another (`gen_thunks.py`).
- **Drawing.** The overlay API (`shims/include/rs_overlay.h`) works on both renderers. A mod that changes a game texture
  uses the render API (`shims/include/rs_render.h`, Metal only). Both: [METAL.md](METAL.md).

A mod built for 1.4.x, without `rc_mod.h`, keeps working here as it was. Learn & Play doesn't load such a mod. The
rearmed-mods library (`rearmed-mods.dylib`, from 0.3.0) is built with `rc_mod.h`. Its names are under "the mods
library" in `tools/targets/names`.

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
  - At its start, the app asks GitHub for the newest release. That is the one network question it asks unbidden; the
    game asks none.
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
