# iPhone and iPad (experimental)

`ios/` builds the Mac and Learn & Play editions for iPhone and iPad, in one app shell. Each developer signs the app
with their own Apple team and puts it on their own device from a Mac. The app carries a game image made from the
user's own copy of the game, so nothing of it is shared: it can't go to the App Store, and there is no IPA,
TestFlight or sideloading source.

- **Learn & Play** is the same translated game, Win32 seam, D3D9 layer, libRSOpenGL and 32-bit runtime as the Mac app
  ([win-x86](../win-x86/README.md)), compiled for iOS. It came first, because its game talks only to our Win32 seam.
  Only two parts of the Mac app are Mac-only: the window (`win-x86/app/lp_window.m`) and the audio device list.
- **The Mac edition**: its game calls AppKit itself, so its app gives it a UIKit face in place of AppKit
  (`ios/mac/rsp_ios.m`). The app is `RS Re-ARMed`, beside Learn & Play's, and shares its UIKit part. The game is built
  and linked into it, with its start, the network guard and its sound ([The Mac game](#the-mac-game)). The stub
  engine stays as a build that needs no game files ([The Mac edition](#the-mac-edition-stub-engine)).

## What's here

| File | What it is |
|---|---|
| `build_lp.sh` | Learn & Play's build: translation, DLLs, libRSOpenGL, seam, runtime, the app's resources, the Xcode build |
| `deploy_lp.sh` | Learn & Play's deploy to the device or the simulator: install; the game files, the saves and the settings; launch; the log back; the saves back (`pull`) |
| `build_mac.sh`, `deploy_mac.sh` | The Mac edition's build: libRSOpenGL, the platform shell, the game's shims and overrides, its translation (the Mac build's), the 64-bit runtime, `rc_main.c` with the game or the stub engine, the network guard, the Xcode build. Its deploy: install; the game files, the saves and the settings; launch (or the game's checks); the log back; the saves back (`pull`) |
| `build_common.sh`, `deploy_common.sh` | What both editions' builds and deploys share: the SDK, libRSOpenGL, the icon, the Xcode build; install, the copy of the game files, the saves' copy (only to an app that has none), launch, the log, `pull` |
| `app/rs_ios_app.m`, `app/rs_ios.h` | The app both editions share: UIKit, the window scene, touch and keys, the key bar, iOS's keyboard, songs from outside, alerts, background and foreground. `rs_ios.h` is what an edition's face gives it |
| `learn-play/lp_ios.m` | Learn & Play's face: its start (`lp_main`), the Metal layer the game's D3D9 device draws into, the input to the Win32 seam |
| `mac/rsp_ios.m` | The Mac edition's face, the UIKit twin of `shims/platform/src/rsp_shell.m`: its start (`rcapp_main`), the game's view and its Metal layer, frames paced by a CADisplayLink, input as the Mac's key codes and points, `MessageBox`, the log |
| `mac/rsp_ios_launch.c` | What `tools/play-native/launch.sh` does before the Mac game starts, in C: the game's copy checked; `settings.env`, `options.env` and the copy's Steam facts (with Learn & Play's reader); the title logo's link; `Rocksmith.ini`'s forced keys; the Steam layer; the network guard's log |
| `mac/rc_ios_bind.c`, `mac/lua_ios.h` | The Mac game's imports that the runtime binds on iOS (`rc_image.c`) before it looks anywhere else: the network guard's list, to the guard (`tools/ws8/netguard`); the Mac's AUHAL, to RemoteIO; what iOS lacks and the game reaches (one display, no cursor, the fatal-error alert); Lua's `os.execute`, refused |
| `app/Info.plist`, `learn-play/LearnPlay.entitlements`, `mac/RSReARMed.entitlements` | Landscape, full screen, the microphone, the Files app; for Learn & Play the 4 GB guest window and more memory; for the Mac edition more memory |
| `basic.entitlements` | None at all (`LP_IOS_BASIC=1`, `RS_IOS_BASIC=1`): what a free Apple account's provisioning accepts for Learn & Play |
| `compat/CoreAudio/CoreAudio.h`, `compat/rs_hal_ios.m` | The Mac's audio device API on the iOS audio session, so the WASAPI faces stay one source |
| `retarget.py` | Marks simulator objects as the device's, or the Mac's as either's. The generated C is the same for all three |
| `project.yml`, `RSReARMed.xcodeproj`, `LearnPlay.xcconfig`, `RSReARMed.xcconfig` | The Xcode project, one target per edition: XcodeGen's spec and its output |
| `check.sh` | What builds without the game, for both editions (`tools/release/scope.py`'s `ios.compile`) |

## Requirements

- A Mac with the edition installed by the RS Re-ARMed Installer, and the build's Python (`build/venv`). The game
  files, the image, the DLLs and the saves come from that install. For the Mac edition, its app must be built too
  (`tools/ws7/recomp/app/build-m4.sh`).
- Xcode with the iOS SDK (built with Xcode 26.5), signed in to an Apple account (Xcode > Settings > Accounts).
- An iPhone or iPad with Developer Mode on (Settings > Privacy & Security > Developer Mode).
- Free space on the device: about 5.5 GB for Learn & Play and 7.1 GB for the Mac edition, plus the songs you add
  ([Songs](#songs)). Keep the device unlocked while the copy runs. How long the first copy takes was not measured.
- A checkout and a build folder whose paths have no spaces. The build steps split their flags on spaces.
- An Apple account:
  - **Mac edition**: a free account is enough. The app asks for `increased-memory-limit`, which a free account
    accepts. `extended-virtual-addressing` is refused to a free account, and isn't needed (measured on an iPad Air M4
    and an iPhone 16e).
  - **Learn & Play** asks for both. A paid Apple Developer account accepts them; a free account's provisioning
    refuses them. `LP_IOS_BASIC=1` builds without them.
  - A free account's builds last 7 days, and it allows 3 apps on a device.
- With several devices paired, `RS_IOS_DEVICE` (Learn & Play's `LP_IOS_DEVICE`) names the one to use. By default it is
  the first that `xcrun devicectl list devices` lists. A locked device refuses the install.

## Build and install

Learn & Play:

```sh
ios/build_lp.sh device               # 30-40 minutes the first time: the translation
ios/deploy_lp.sh device install files
ios/deploy_lp.sh device launch       # or tap Learn & Play on the device
```

If the simulator is built already, the device build can take its libraries instead of compiling them again:

```sh
ios/build_lp.sh device from-simulator gl shims runtime bundle app
```

The simulator (`ios/build_lp.sh simulator`, `ios/deploy_lp.sh simulator install files launch`) gets a link to the
Mac's copy of the game files instead of a copy.

The Mac edition: the game's app is under [The Mac game](#building-and-deploying), and the stub engine under
[The Mac edition (stub engine)](#the-mac-edition-stub-engine).

## Where things are

Learn & Play's Documents folder is what `~/Library/Application Support/RS Re-ARMed/learn-play` is on the Mac:
`game/`, `steam/`, `userdata/`, `logs/`, `settings.env`, `options.env`. The Files app shows it under On My iPhone >
Learn & Play, and the Finder in the device's Files tab. `ios/deploy_lp.sh device log` copies `logs/last-run.log` back
to `build/ios/last-run-device.log`.

Learn & Play's identifier is `io.github.bbelgg.rs-rearmed.learn-play.ios.<team>`, under the Mac app's prefix. Earlier
builds were `io.github.rsrearmed.learnplay.<team>`. On a device that has one of those, this build installs as a second
app with its own Documents. Run `ios/deploy_lp.sh` again, and delete the old app.

The Mac edition's app is `io.github.bbelgg.rs-rearmed.ios.<team>`, for the game and the stub engine alike. For its
Documents folder, see [Start](#start).

## Songs

The deploy leaves out `dlc/`, the songs of the Mac's copy, because a song library can be larger than the device. The
game's own songs come with the game files. In place of `dlc/` the deploy puts a note,
`game/dlc/put-songs-here.txt`, which makes the folder for the rest. Songs arrive three ways.

- **Finder or Files.** Put the songs straight into `game/dlc` in the app's folder. In the Files app that is On My iPad
  > the app > game > dlc. The game reads them there, with no copy. The Finder's view of the device (its Files tab)
  takes files only at the app's top level: drop them there, then move them into `game/dlc` in the Files app. The Mac
  game takes the Mac version, `*_m.psarc`. Learn & Play takes the PC version, `*_p.psarc`.
- **The song folder** (the key bar's MORE, Choose Song Folder…). Choose a folder elsewhere on the device or in iCloud
  Drive. Its songs, in its subfolders too, are copied into `game/dlc/ios-import` at every start and every return to
  the app. A subfolder's song is named after it (`Album~song_m.psarc`), so two songs of one name are both kept. A song
  gone from the folder goes from `ios-import` too. Don't choose a folder inside the app's own folder: every song would
  be there twice.
- **AirDrop and "Open with".** A `.psarc` opened with the app is copied into `game/dlc/ios-import` and kept there. It
  can come by AirDrop, from the Files app, or from the share sheet.

Then **ENUMERATE** in the game's main menu lists the new songs, or start the app again. A later `deploy … files`
leaves `game/dlc` as it is: it adds to the device's folders and never removes from them.

`RS_IOS_DLC=1` (Learn & Play's `LP_IOS_DLC=1`) copies the Mac's `dlc/` too, as the deploy used to.

- The copy is first made in the build folder: linked when the game is on the same volume, copied otherwise. In the
  second case the deploy refuses when `dlc/` doesn't fit there.
- `devicectl` reports the device's capacity, not its free space. So the deploy says how large `dlc/` is and waits 5
  seconds. Check Settings > General > iPad (or iPhone) Storage first.
- A song of the Mac's with the name of one on the device replaces it. The others stay.

In the simulator `game/` is a link to the Mac's copy. Songs put there, and the song folder's `ios-import`, are written
into that copy.

## Playing

The touch screen alone plays the game. No keyboard or mouse is needed.

| Touch | Does |
|---|---|
| One finger | The mouse. A touch moves the pointer there and holds the left button until it lifts. The game's menus, lists, sliders and the hints at the bottom of a screen ("ESC Back") take a tap |
| Two fingers up or down | The mouse wheel. A list moves a row every few millimetres; fingers up bring up what is below |
| Two-finger tap | Escape: back, and in a song the pause menu |
| The key bar | The keys the game's screens name, in two columns at the right edge: KEYBOARD, ENTER, ESC, SPACE, DELETE (Skip Tuner), CTRL (Path/Input), the song search (SHIFT in Learn & Play, / in the Mac game), MORE; the arrows, TAB and ALT. A button holds its key while it is touched |
| Three-finger tap | Shows or hides the key bar until the next screen |
| KEYBOARD | iOS's keyboard, for the song search (press its key first) and a profile's name. Its Return is ENTER and puts it away. A capital in Learn & Play's name may come out lower-case, as it did on Android (not tried here) |
| MORE | The app's menu: the song folder |

The key bar:

- fades after 5 seconds without a touch, on any screen, and comes back at the next touch (which also goes to the
  game);
- is up in the menus;
- goes away at once while a song, Session Mode or a Guitarcade game is played, so the picture is the game's alone;
- comes back with the pause menu (a two-finger tap).

A keyboard works as on the Mac. On an iPad a trackpad or a mouse works too: moving the pointer moves the game's,
without a click. A click is a tap, and scrolling is the wheel.

From the title to a song:

1. ENTER on the title screen.
2. ENTER on the profile.
3. LEARN A SONG, then the song, then Play Song.
4. DELETE (Skip Tuner), then ENTER on "Yes, continue without tuning".

In the song a two-finger tap pauses, and EXIT leaves it.

### Audio

The session's route runs at 48 kHz with a 128-frame I/O buffer (2.7 ms). In the Mac edition the interface or the
cable can be plugged in at any time, even while the game runs ([below](#guitar-input)). For Learn & Play, plug it in
before starting the game, which lists its inputs only once, at its start.

- A class-compliant USB interface is the input and the output, as one device, with an entry per channel as on the
  Mac. An HX Stomp is listed as "HX Stomp channel 1" to "channel 8", and its DI is channel 5. The game lists ten
  inputs, and the touch layout can't yet pick every entry. So the channel can be set instead in `guitar-input.ini` in
  the app's folder (the Files app), as on the Mac ([Guitar input](../docs/windows/details/INSTALL.md#guitar-input)). The
  interface is then one entry:

  ```ini
  [HX Stomp]
  Channel=5
  ```

  The app sets `RS_AUDIO_INPUT_FILE` to `guitar-input.ini` in its folder. `options.env` can point it elsewhere, as on
  the Mac.

  Measured on an iPhone 15 Plus: iOS adds 1.5 ms of input and 1.0 ms of output latency on top of the buffers.
- The Real Tone Cable shows as "Rocksmith USB Guitar Adapter", the name the game knows. The sound then comes from the
  speaker (iOS adds 15.6 ms there) or from headphones.
- Without either, the built-in microphone and the speaker are used.
- The sound comes from the interface when one is plugged in. iOS routes a USB interface's input and output together,
  and ignores the speaker override while it is there. So the game's sound can't be on the phone's speaker with the
  guitar on the interface. Use the interface's own outputs, or headphones.
- If the game doesn't list the interface, unplug it and plug it in again (with Learn & Play, also start the game
  again). `RS_AUDIO_LOG=1` in `options.env` logs the route iOS gives: `[rs-audio] ios:` lines, with every input it
  offers.

### Picture and heat

Learn & Play's game fills the screen at the screen's own shape, clear of the Dynamic Island or the notch. That leaves
thin black margins at both sides, the safe area iOS gives. Its desktop is that area at 720 pixels high: 1362x720 on an
iPhone 15 Plus. The app asks the game for that resolution at its start, as the Mac app does for a resized window, and
the game keeps it in Rocksmith.ini.

The Mac game is 16:9 in the middle of the screen, 720 pixels high, with black bars around it: above and below on an
iPad, at the sides on a phone. Its 3D view would take any shape. But its 2D layer (the title, the menus) is laid out
16:9 and stretched to the screen, a quarter too tall on an iPad's 1.44:1. Learn & Play's game probably lays out its
2D layer the same way (not checked).

- `RS_WINDOW_ANY_SHAPE=1` in `options.env` makes the Mac game fill the screen anyway.
- `RS_WINDOW_ANY_SHAPE=0` gives Learn & Play the game's own 16:9 bars.
- `RS_METAL_RETINA=1` uses the screen's own pixels (2796x1290 on that iPhone), which means more heat.
- `RS_METAL_SCALE=N` (50-100) renders fewer pixels.

A phone's GPU gets less to do than a Mac's. The app's defaults are:

- one sample per pixel, so no MSAA (`RS_METAL_MSAA=1`);
- no MetalFX upscaling (`RS_METAL_UPSCALE=0`);
- the game's own texture filtering (`RS_METAL_ANISO=1`).

`options.env` in the app's folder can set them otherwise, as on the Mac
([the switches](../docs/windows/INSTALL.md#settings-and-switches)).

## The Mac edition (stub engine)

This build has no game: the stub engine (from `tools/ws7/recomp/app/build.sh --stub`) stands in for it. Its frames
show what the input does:

- the pointer is a white square;
- a button down turns the picture green;
- a key turns it red for a moment;
- the wheel moves a white line;
- TAB on the key bar puts up a `MessageBox` from inside the engine's delivery of the key, as a game's can come.

During the `MessageBox` the frames wait for its OK, but the app goes on. The face posts its input from a queue of its
own, so the main thread never waits for the engine's input lock, which the delivery holds.

The stub needs no game files. It runs with a free Apple account, which is given `increased-memory-limit`.

```sh
ios/build_mac.sh device gl platform stub app   # a few minutes; RS_IOS_BASIC=1 without increased-memory-limit
ios/deploy_mac.sh device install launch
ios/deploy_mac.sh device log                   # build/ios/last-run-mac-device.log
```

`ios/build_mac.sh device` with no steps builds the game's app instead ([below](#the-mac-game)), under the same bundle
id.

At its start the app logs the memory iOS gives it (`os_proc_available_memory`), and whether the GPU samples BC
textures:

```
rs: memory: 6134 MB available to the app, 7720 MB in the device; GPU Apple A18 GPU, BC textures sampled
```

| Device | Available to the app, `increased-memory-limit` | Without it (`RS_IOS_BASIC=1`) | In the device |
|---|---|---|---|
| iPhone 16e (A18, iOS 27.2) | 6134 MB | 3367 MB | 7720 MB |
| iPad Air 11" (M4, iOS 26.5) | 12280 MB | 5112 MB | 11869 MB |

This is the limit iOS sets for the app, not what is free. On the iPad it is above the device's memory. Both GPUs
sample BC textures. The simulator decodes them and reports no limit (0 MB).

The app's Documents folder holds `logs/` and `game/`, where the stub keeps the shaders. In the background the
CADisplayLink stops, and the frame in flight ends before iOS is told the app has gone. No frame is drawn until the app
comes back. Until then libRSOpenGL holds any other thread that would submit GPU work, such as a game's loading thread.

## The Mac game

The game builds for iOS and the simulator, and links into the app.

### Start

The game treats the app's Documents folder as the Mac's RS Re-ARMed folder (`RS_NATIVE_HOME`). Its start does what
the Mac's launcher does (`mac/rsp_ios_launch.c`), in that folder.

- The copy of the game files must be complete.
- `settings.env` and `options.env` are read as on the Mac, and are logged at the top of `logs/last-run.log`.
- `static.psarc` is linked to the title logo.
- `Rocksmith.ini` gets `AutoLogin=0`, `DisableBrowser=1` and `LatencyBuffer`, as the launcher writes them.
- The Steam layer runs in stub mode, with its cloud in `steam/`, never with stored credentials (`crd`). The account is
  the one whose saves are there.

Its checks need no game files: `--bind-only` loads the image and binds its imports, and `--init-only` also runs its
initializers.

### Offline

iOS can't inject the network guard into the game. Instead the runtime binds the game's imports of every name on the
guard's list to the guard's own decisions (`mac/rc_ios_bind.c`, `tools/ws8/netguard`). The names are `connect`,
`connectx`, `sendto`, `sendmsg`, `gethostbyname`, `gethostbyname2`, `getaddrinfo`, `getipnodebyname`,
`gethostbyaddr`, `getnameinfo`, `system` and `popen`. `socket` is bound to a function that logs it. A command
(`system`, `popen`) is always refused, as iOS has no shell. The log is `logs/netguard.log`, as on the Mac.

The difference from the Mac: the guard covers the game image's imports, not native code linked into the app. None of
that code calls a socket or a resolver; FFmpeg is built with `--disable-network`. `check.sh` checks every native
library and object of both apps for an import of the guard's names. The guard's suite
(`tools/ws8/netguard/build.sh --test`) compiles the binding for macOS, and checks that each name on the list binds to a
refusal.

### Touch

Touch works as in Learn & Play ([Playing](#playing)). The key bar follows the Mac game's current menu, read the way
rearmed-mods reads it (`rs_ios_menu` in `mac/rsp_ios.m`). So it goes away in `LearnASong_Game` and the other `_Game`
screens. The song search's key is `/`.

Tried on an iPad Air, by touch alone: the title, the profile, the main menu, a song and back. The key bar was gone in
the song and back in its pause menu.

### Sound

The game plays through the Mac's AUHAL, which iOS doesn't have. Its graph gets RemoteIO in its place, which plays on
the audio session's route. Setting the output device is answered as done (`mac/rc_ios_bind.c`).

### Guitar input

The game reads its inputs from the Mac's HAL, which iOS doesn't have either. The session's input reaches the game as
the test input's device ([testing](../docs/mac/TESTING.md#unattended-runs)). The device is named after the route's
input port, with an entry per channel. Each entry is a `live` channel that RemoteIO, input only, feeds at the game's
rate (`compat/rs_audio_live_ios.m`).

- Its clock follows the capture's. The session's I/O buffer stays at 128 frames, whatever the game's latency setting
  asks.
- It needs the microphone permission, and an input when the game starts. The built-in microphone is one.
- `RS_AUDIO_FAKE_INPUT` puts the test input in its place, as on the Mac, but only from the launch's environment.
  `options.env` takes only the installer's switches and ignores it, and `deploy_mac.sh launch` can't pass it. So launch
  the app with `xcrun devicectl device process launch --device <device> --environment-variables
  '{"RS_AUDIO_FAKE_INPUT":"calibrate"}' <bundle id>`.
- After Siri, a call or the background, the session is made active again, and the game's sound and the capture start
  again (`compat/rs_hal_ios.m`). An interruption that ends while the app is in the background is handled when it comes
  back. This was seen after Siri and the background; a call is not yet tried.
- After a reset of iOS's media services, the session is set up again, but the game's sound can't start again
  (`audio: the sound could not start again (-50)`). The game stays silent, without a crash, until it is started again.
  Rebuilding the game's graph after a reset is open work (`audio_out.c`).
- `RS_AUDIO_LOG=1` logs the ring between the two every 10 s (`test input: live ring ...`).
- The settings in `settings.env` and `options.env` are applied when the app loads, before the game's libraries read
  them.

A USB input (the cable, an interface) is the session's input whenever it is plugged in: at the start, while the game
runs, or while the app is in the background.

- iOS can keep the built-in microphone with a USB input plugged in. So the app asks for the USB input when the inputs
  offered or the route change, and at each return to the foreground, until the route has it. After that it doesn't
  ask again while the route has another input (`compat/rs_usb_pick.h`).
- iOS ranks what the app asked for above the player's choice in Control Center. On an iPad Air with iPadOS 26, the
  microphone chosen there with the cable plugged in lasted only until the return to the game. To play on the
  microphone, unplug the cable. The app can't drop its request: without it, that iPad went back to the microphone at
  once.
- Unplugged, the built-in microphone is the input again. The game takes the change as on the Mac, where it closes an
  input that is gone and opens a new one. The test input's device leaves the list, and comes back under the new port's
  name and channels once the game has closed it. That takes 2 to 3 seconds (`follow` in
  `compat/rs_audio_live_ios.m`).
- A song pauses with the game's own message when the cable is pulled, and goes on with the cable back.
- Learn & Play gets only the first part: the session switches to a later input, but the game's list stays as it was at
  its start (not run on a device).

Tried on an iPad Air (M4) with the Real Tone Cable, which the game takes for the cable ("Found Rocksmith Cable"):

- listed and calibrated;
- a song played through with its notes detected, and the ring at its 256 frames all along: never dry, skipped or
  dropped, with the clock about -17 ppm from the output's;
- LatencyBuffer 1 to 4, each clean;
- Siri mid-song and a trip to the background, with the sound and the input back each time;
- the cable plugged in at the main menu of a game started without it, pulled and plugged in again in a song, plugged
  in while the app was in the background, and pulled and plugged in again there. It was heard each time, without
  starting the game again.

Not tried: an interface plugged in while the game runs, and iOS before 26.

### Building and deploying

It needs the Mac app built first (`tools/ws7/recomp/app/build-m4.sh`, or the installer's build), because the Mac's
translation of the game is the iOS one too. The generated C calls nothing but the runtime and three of libc's names.
So `retarget.py` marks the Mac's objects as iOS's (or the simulator's) instead of compiling them again.

The app's icon is the project's own guitar pick (`tools/installer/make-icon.swift --pick`), not the game's.

The rest is compiled for iOS:

- shims/game's libraries and the overrides (`RC_PLATFORM_CFLAGS`);
- the Steam, Cg and Bink shims. Bink's FFmpeg is built for each platform by `shims/bink/build-ffmpeg.sh`. Each is
  linked in as one object with only its library's names global. The Mac app carries a dylib instead;
- the GNU C++ runtime (`shims/libstdcxx/gnu`) that the game imports.

```sh
RS_MAC_M4=build/m4 ios/build_mac.sh device     # under a minute, given the Mac build; the app is about 125 MB
ios/deploy_mac.sh device install files         # the game files: 7.1 GB the first time, without the songs
ios/deploy_mac.sh device launch                # or tap RS Re-ARMed on the device
RS_IOS_ARGS=--init-only ios/deploy_mac.sh device launch
```

`files` copies:

- the Mac's copy of the game files, without the Mac's app, the title logo's link and `Rocksmith.ini`, which the app
  makes;
- `settings.env`, `options.env` and `guitar-input.ini` from `RS_NATIVE_HOME` (default
  `~/Library/Application Support/RS Re-ARMed`);
- the saves, `steam/`, only to an app that has none. From then on the device's progress is its own, and doesn't sync
  with the Mac's.

`ios/deploy_mac.sh device pull` brings the device's saves back into a dated folder beside the Mac's
(`steam.device-<date>`), never over it. Learn & Play's deploy does the same with its `steam/` and `userdata/`.

The simulator gets a link to the Mac's copy of the game files, so it writes that copy's `Rocksmith.ini`.

The Mac game lowercases the paths it opens, and only a Mac's file system takes them as they are. On iOS the runtime
looks up a path that isn't there as written without case (`rc_file.c`), as Learn & Play's seam does. Without that the
game finds neither `dlc/` nor the menu overlay in `Update/` (ENUMERATE).

```
init-only: MessageBox classref -> native class, instance ShowAlert:withDescription: present
init-only: image loaded in 0.031 s, 3487 initializers run in 0.111 s; classrefs redirected: 1; unresolved 34 slots / 25 symbols
```

Of the 25 names left unresolved:

- 3 are the Mac app's own: `dyld_stub_binder`, `objc_msgSend_stret`, `_objc_empty_vtable`;
- 22 are what only the Mac shell calls, which `mac/rsp_ios.m` replaces: AppKit's (14, with its classes), CoreVideo's
  display link (7) and `Gestalt`.

CoreGraphics' display calls, Carbon's alert and `objc_collectingEnabled` are bound in `mac/rc_ios_bind.c`. OpenGL's
and CGL's are libRSOpenGL's, linked in.

## Shared code changed for iOS

These shared files have iOS-only changes. On the Mac they are compiled out or behave as before.

For Learn & Play:

- `win-x86/app/lp_main.c`: the app's folders on iOS, no mods, and `lp_main` run from the app's own `main`.
- `win-x86/shims/audio/wa_engine.c`: RemoteIO in place of the HAL unit.
- `shims/opengl/src/metal`: no managed storage; in the simulator, no MetalFX and no pipeline cache on disk.
- `LP_CFLAGS` in `win-x86/build/translate.sh` and `build_modules.sh`.

For the Mac edition:

- `shims/platform/src/rsp_present_metal.m`: a UIView's layer. Also `rsp_present.h`.
- The new `rsp_frame.c`: the frame and its pacing, free of any platform.
- `tools/ws7/recomp/app/rc_main.c`: `rcapp_main`, run from the app; no shims, no mods.
- `tools/ws8/netguard/netguard.c`: its decisions are callable (`rs_netguard_<name>`) for the binding. On iOS `system`
  and `popen` refuse every command.
- `shims/opengl/src/metal/mtl_context.m`: no command buffer is committed while the app is in the background.
- `win-x86/app/lp_settings.c`: compiled into the Mac edition's app too.
- The runtime's `tools/ws7/recomp/runtime/rc_image.c`: the game's imports are asked of `mac/rc_ios_bind.c` first.
  And `rc_file.c`: a path that isn't there as written is looked up without case.
- `shims/steam/src/shim.cpp`: `RS_STEAM_GAME_DIR`, the game's folder when the executable isn't in it. Only the app
  sets it.
- `shims/coreaudio/rs_audio_fake.c`: a live channel that the guitar's capture feeds (`rs_audio_fake_live_*`). Only the
  app and its test register one.

## Status

The plans of both editions: [docs/mac/PLAN.md](../docs/mac/PLAN.md#next-work) and
[docs/windows/PLAN.md](../docs/windows/PLAN.md#next-work) (iPhone and iPad). How it is tried:
[Mac](../docs/mac/TESTING.md#iphone-and-ipad), [Learn & Play](../docs/windows/TESTING.md#iphone-and-ipad).

- **Mac edition**: run on an iPad Air 11" (M4) with the Real Tone Cable, by touch alone, from the title to a song and
  back. It survived Siri and the background mid-song. Not yet tried: the game on an iPhone (the stub engine ran on an
  iPhone 16e), an iPad mini, an iPad's trackpad or mouse, a FaceTime call mid-song, Session Mode's and the
  Guitarcade's playing screens hiding the key bar, a game controller.
- **Learn & Play**: built (`check.sh` compiles its app), but not run on a device since the app became shared. Its game
  ran on an iPhone 15 Plus before that. Open: the 16:9 bars (the Mac edition's default, not applied here); the sound
  and the guitar input started again after an interruption; the background GPU gate; and a run of its own on a device.
- **Both**: mods, and a controller. iOS loads no library from outside the app, so mods would have to be built into
  it.
- **The GNU C++ runtime** (`shims/libstdcxx/gnu`: the Mac's libstdc++ imports, off by default on the Mac). The
  contents match GNU's, with these differences:
  - `capacity()` of a string past about 4 KB differs (4096 against 8135);
  - `_M_extract` reads by prefix when more than one basefield bit is set, where GNU reads decimal;
  - a formatted number is cut at 399 characters without setting a state bit;
  - output follows `LC_NUMERIC`, where GNU always uses `"C"`.

  The stress test diffs only the stream transcript, so it can't catch the first two.
