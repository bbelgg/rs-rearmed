# iPhone and iPad (experimental)

Learn & Play on iOS: the same translated game, Win32 seam, D3D9 layer, libRSOpenGL and 32-bit runtime as the Mac app
([win-x86](../win-x86/README.md)), compiled for iOS, in an app of its own that the developer signs with their own
Apple team and puts on their own device from a Mac. Nothing of it can go to the App Store: the app carries a game
image made from the user's own copy of the game.

Learn & Play came first because its game only talks to our Win32 seam, so of the Mac app only the window
(`win-x86/app/lp_window.m`) and the audio device list are the Mac's. The Mac edition's game calls AppKit itself, so
its app gives it a UIKit face in place of AppKit (`ios/mac/rsp_ios.m`): the app is `RS Re-ARMed`, beside Learn &
Play's and sharing its UIKit part. The game is built and linked into it, with its start, the network guard and its
sound ([The Mac game](#the-mac-game)); the stub engine stays as a build that needs no game files
([The Mac edition](#the-mac-edition-stub-engine)).

## What's here

| File | What it is |
|---|---|
| `build_lp.sh` | the build: translation, DLLs, libRSOpenGL, seam, runtime, the app's resources, the Xcode build |
| `deploy_lp.sh` | install, the game files, the saves and the settings to the device (or the simulator), launch, the log back, the saves back (`pull`) |
| `build_mac.sh`, `deploy_mac.sh` | the Mac edition's: libRSOpenGL, the platform shell, the game's shims and overrides, its translation (the Mac build's), the 64-bit runtime and `rc_main.c` with the game or the stub engine, the network guard, the Xcode build; install, the game files, the saves and the settings, launch (or the game's checks), the log back, the saves back (`pull`) |
| `build_common.sh`, `deploy_common.sh` | what the builds and deploys of both editions share: the SDK, libRSOpenGL, the icon, the Xcode build; install, the game files' copy, the saves' (only to an app that has none), launch, the log, `pull` |
| `app/rs_ios_app.m`, `app/rs_ios.h` | the app both editions share: UIKit, the window scene, touch and keys, the key bar, iOS's keyboard, songs from outside, alerts, background and foreground; `rs_ios.h` is what an edition's face gives it |
| `learn-play/lp_ios.m` | Learn & Play's face: its start (`lp_main`), the Metal layer the game's D3D9 device draws into, the input to the Win32 seam |
| `mac/rsp_ios.m` | the Mac edition's face, the UIKit twin of `shims/platform/src/rsp_shell.m`: its start (`rcapp_main`), the game's view and its Metal layer, the frames paced by a CADisplayLink, the input as the Mac's key codes and points, `MessageBox`, the log |
| `mac/rsp_ios_launch.c` | what `tools/play-native/launch.sh` does before the Mac game starts, in C: the game's copy checked, `settings.env`, `options.env` and the copy's Steam facts (Learn & Play's reader), the title logo's link, `Rocksmith.ini`'s forced keys, the Steam layer, the network guard's log |
| `mac/rc_ios_bind.c`, `mac/lua_ios.h` | what of the Mac game's imports the runtime binds on iOS (`rc_image.c`) before it looks anywhere else: the network guard's list to the guard (`tools/ws8/netguard`); the Mac's AUHAL to RemoteIO; what iOS lacks and the game reaches: one display, no cursor, the fatal-error alert; Lua's `os.execute` refused |
| `app/Info.plist`, `learn-play/LearnPlay.entitlements`, `mac/RSReARMed.entitlements` | landscape, full screen, the microphone, the Files app; Learn & Play's 4 GB guest window and more memory, the Mac edition's more memory |
| `basic.entitlements` | none (`LP_IOS_BASIC=1`, `RS_IOS_BASIC=1`): what a free Apple account's provisioning takes for Learn & Play |
| `compat/CoreAudio/CoreAudio.h`, `compat/rs_hal_ios.m` | the Mac's audio device API on the iOS audio session, so the WASAPI faces stay one source |
| `retarget.py` | marks simulator objects as the device's, or the Mac's as either's (the generated C is the same for all three) |
| `project.yml`, `RSReARMed.xcodeproj`, `LearnPlay.xcconfig`, `RSReARMed.xcconfig` | the Xcode project, one target per edition (XcodeGen's spec and its output) |
| `check.sh` | what builds without the game, for both editions (`tools/release/scope.py`'s `ios.compile`) |

What changed in the shared code for it, all of it compiled out or unchanged on the Mac:
`win-x86/app/lp_main.c` (the app's folders on iOS, no mods, `lp_main` run from the app's own `main`),
`win-x86/shims/audio/wa_engine.c` (RemoteIO in place of the HAL unit), `shims/opengl/src/metal` (no managed storage,
no MetalFX and no pipeline cache on disk in the simulator), and `LP_CFLAGS` in `win-x86/build/translate.sh` and `build_modules.sh`. For the Mac
edition: `shims/platform/src/rsp_present_metal.m` (a UIView's layer), `rsp_present.h`, the new `rsp_frame.c` (the frame
and its pacing, platform-free), `tools/ws7/recomp/app/rc_main.c` (`rcapp_main`, run from the app; no shims, no mods),
`tools/ws8/netguard/netguard.c` (its decisions callable, `rs_netguard_<name>`, for the binding; `system` and `popen`
refuse every command on iOS), `shims/opengl/src/metal/mtl_context.m` (no command buffer committed while the app is in
the background), `win-x86/app/lp_settings.c` (compiled into the Mac edition's app too), the runtime's
`tools/ws7/recomp/runtime/rc_image.c` (the game's imports asked of `mac/rc_ios_bind.c` first) and `rc_file.c` (a path
not there as written looked up without case), `shims/steam/src/shim.cpp` (`RS_STEAM_GAME_DIR`, the game's folder when
the executable isn't in it, which only the app sets) and `shims/coreaudio/rs_audio_fake.c` (a live channel the
guitar's capture feeds, `rs_audio_fake_live_*`, which only the app and its test register). The app names
`guitar-input.ini` in its folder (`RS_AUDIO_INPUT_FILE`, which `options.env` can set otherwise, as on the Mac).

## Requirements

- A Mac with the edition installed by the RS Re-ARMed Installer (the game files, the image, the DLLs and the saves
  come from it) and its build's Python (`build/venv`); for the Mac edition also its app built
  (`tools/ws7/recomp/app/build-m4.sh`)
- Xcode with the iOS SDK (built with Xcode 26.5), signed in to an Apple account (Xcode > Settings > Accounts)
- An iPhone or iPad with Developer Mode on (Settings > Privacy & Security > Developer Mode). Free space: Learn & Play
  about 5.5 GB, the Mac edition 7.1 GB, plus the songs added ([Songs](#songs)).
  The first copy's time was not measured; the device stays unlocked while it runs
- **Mac edition**: a free Apple account is enough. It asks for `increased-memory-limit`, which a free account accepts;
  `extended-virtual-addressing` is refused to it and not needed (measured on an iPad Air M4 and an iPhone 16e).
  **Learn & Play** asks for both: a paid Apple Developer account takes them, a free account's provisioning refuses
  them, and `LP_IOS_BASIC=1` builds without. A free account's builds last 7 days and it allows 3 apps on a device
- With several devices paired, `RS_IOS_DEVICE` (Learn & Play's `LP_IOS_DEVICE`) names the one to use; by default it is
  the first `xcrun devicectl list devices` lists, and a locked one refuses the install
- Each owner builds for their own device and nothing is shared: the app carries the game, so there is no IPA,
  TestFlight or sideloading source

## Build and install

```sh
ios/build_lp.sh device               # 30-40 minutes the first time: the translation
ios/deploy_lp.sh device install files
ios/deploy_lp.sh device launch       # or tap Learn & Play on the device
```

With the simulator built already, the device build can take its libraries instead of compiling them again:

```sh
ios/build_lp.sh device from-simulator gl shims runtime bundle app
```

The simulator (`ios/build_lp.sh simulator`, `ios/deploy_lp.sh simulator install files launch`) gets a link to the
Mac's copy of the game files instead of a copy.

## Where things are

The app's Documents folder, which the Files app (On My iPhone > Learn & Play) and the Finder (the device's Files) show,
is what `~/Library/Application Support/RS Re-ARMed/learn-play` is on the Mac: `game/`, `steam/`, `userdata/`, `logs/`,
`settings.env`, `options.env`. `ios/deploy_lp.sh device log` copies `logs/last-run.log` back to
`build/ios/last-run-device.log`.

The app's identifier is `io.github.bbelgg.rs-rearmed.learn-play.ios.<team>`, under the Mac app's prefix. Earlier
builds were `io.github.rsrearmed.learnplay.<team>`: on a device that has one, this build installs as a second app with
its own Documents, so run `ios/deploy_lp.sh` again and delete the old app.

## Songs

The deploy leaves out `dlc/`, the songs of the Mac's copy: a song library can be larger than the device. The game's
own songs come with the game files; in their place the deploy puts a note, `game/dlc/put-songs-here.txt`, which makes
the folder for the rest, and three ways bring them:

- **Finder or Files**: put the songs straight into `game/dlc` in the app's folder (the Files app: On My iPad > the
  app > game > dlc). The game reads them there, with no copy. The Finder's view of the device (its Files tab) takes
  files only at the app's top level: drop them there and move them into `game/dlc` in the Files app. The Mac game takes the Mac
  version, `*_m.psarc`; Learn & Play the PC version, `*_p.psarc`.
- **The song folder** (the key bar's MORE, Choose Song Folder…): a folder elsewhere on the device or in iCloud
  Drive whose songs, in its subfolders too, are copied into `game/dlc/ios-import` at every start and every return to
  the app (a subfolder's named after it, `Album~song_m.psarc`, so that two of one name are both kept); a song gone
  from the folder goes from `ios-import` too. Don't choose a folder inside the app's own folder:
  every song would be there twice.
- **AirDrop and "Open with"**: a `.psarc` opened with the app (AirDropped, or from the Files app or the share sheet)
  is copied into `game/dlc/ios-import` and kept there.

Then **ENUMERATE** in the game's main menu lists the new songs (or start the app again). A later `deploy … files`
leaves `game/dlc` as it is: it adds to the device's folders and never removes from them.

`RS_IOS_DLC=1` (Learn & Play's `LP_IOS_DLC=1`) copies the Mac's `dlc/` too, as the deploy did before. The copy is
first made in the build folder, linked when the game is on the same volume and otherwise copied: then the deploy
refuses when `dlc/` doesn't fit there. `devicectl` reports the device's capacity, not its free space, so the deploy
says how large `dlc/` is and waits 5 seconds: check Settings > General > iPad (or iPhone) Storage first. A song of the
Mac's with the name of one on the device replaces it; the others stay.

In the simulator `game/` is a link to the Mac's copy, so songs put there, and the song folder's `ios-import`, are
written into that copy.

## Playing

The touch screen alone plays the game; no keyboard or mouse is needed.

| Touch | Does |
|---|---|
| One finger | the mouse: a touch moves the pointer there and holds the left button until it lifts. The game's menus, lists, sliders and the hints at the bottom of a screen ("ESC Back") take a tap |
| Two fingers up or down | the mouse wheel: a list moves a row every few millimetres, fingers up bringing up what is below |
| Two-finger tap | Escape: back, and in a song the pause menu |
| The key bar | the keys the game's screens name, in two columns at the right edge: KEYBOARD, ENTER, ESC, SPACE, DELETE (Skip Tuner), CTRL (Path/Input), the song search (SHIFT in Learn & Play, / in the Mac game), MORE; the arrows, TAB and ALT. A button is the key held while it is touched |
| Three-finger tap | shows or hides the key bar until the next screen |
| KEYBOARD | iOS's keyboard, for the song search (its key first) and a profile's name; its Return is ENTER and puts it away |
| MORE | the app's menu: the song folder |

The key bar fades after 5 seconds without a touch on any screen and comes back at the next one (which goes to the
game too). It is up in the menus and goes away at once while a song, Session Mode or a Guitarcade game is played, so the
picture is the game's alone; the pause menu (a two-finger tap) brings it back. A keyboard works as on the Mac. On an
iPad a trackpad or a mouse works too: the pointer moves the game's without a click, a click is a tap, and scrolling is
the wheel.

From the title to a song: ENTER (title), ENTER (profile), LEARN A SONG, the song, Play Song, then DELETE (Skip Tuner)
and ENTER on "Yes, continue without tuning"; in the song a two-finger tap pauses, and EXIT leaves it.

### Audio

The session's route, at 48 kHz with a 128-frame I/O buffer (2.7 ms). In the Mac edition the interface or the cable can
be plugged in at any time, also while the game runs ([below](#the-mac-game)). For Learn & Play plug it in before
starting the game, which lists its inputs once, at its start.
- A class-compliant USB interface is the input and the output, as one device, with an entry per channel as on the
  Mac: an HX Stomp is listed as "HX Stomp channel 1" to "channel 8", and its DI is channel 5. As the game lists ten
  inputs and the touch layout can't yet pick every entry, the channel can be set instead in `guitar-input.ini` in the
  app's folder (the Files app), as on the Mac ([Guitar input](../docs/windows/INSTALL.md#guitar-input)); the interface
  is then one entry:

  ```ini
  [HX Stomp]
  Channel=5
  ```

  Measured on an iPhone 15 Plus: 1.5 ms of input and 1.0 ms of output latency from iOS on top of the buffers.
- The Real Tone Cable is "Rocksmith USB Guitar Adapter", the name the game knows; the sound then comes from the
  speaker (iOS adds 15.6 ms there) or from headphones.
- Without either, the built-in microphone and the speaker.
- The sound comes from the interface when one is plugged in: iOS routes a USB interface's input and output together
  and ignores the speaker override while it is there, so the game's sound can't be on the phone's speaker with the
  guitar on the interface. Use the interface's own outputs or headphones.
- If the game doesn't list the interface, unplug it and plug it in again (with Learn & Play, start the game again):
  `RS_AUDIO_LOG=1` in `options.env` logs the route iOS gives (`[rs-audio] ios:` lines, with every input it offers).

### Picture and heat

The game fills the screen at the screen's own shape, clear of the Dynamic Island or the notch (thin black margins at
both sides, the safe area iOS gives): its desktop is that area 720 pixels high (1362x720 on an iPhone 15 Plus), and the app asks the game for that resolution at its start, as the Mac app does for a resized window;
the game keeps it in Rocksmith.ini. `RS_METAL_RETINA=1` makes it the screen's own pixels (2796x1290 there: more heat),
`RS_METAL_SCALE=N` fewer. That is Learn & Play's; the Mac game is 16:9 in the middle of the screen with black bars
around it (above and below on an iPad, at the sides on a phone), 720 pixels high: its 3D view would take any shape,
but its 2D layer (the title, the menus) is laid out 16:9 and stretched to the screen, a quarter too tall on an iPad's
1.44:1. `RS_WINDOW_ANY_SHAPE=1` in `options.env` fills the screen all the same. Learn & Play's game very likely draws
its 2D layer the same way; `RS_WINDOW_ANY_SHAPE=0` gives it the game's own 16:9 bars.

A phone's GPU gets less to do than a Mac's by default: no MSAA (`RS_METAL_MSAA=1`), no MetalFX upscaling
(`RS_METAL_UPSCALE=0`), the game's own texture filtering (`RS_METAL_ANISO=1`). `options.env` in the app's folder sets
them otherwise, as on the Mac ([the switches](../docs/windows/INSTALL.md#settings-and-switches)); `RS_METAL_SCALE=N`
(50-100) renders fewer pixels still.

## The Mac edition (stub engine)

So far without the game: the stub engine (`tools/ws7/recomp/app/build.sh --stub`'s) stands in for it, whose frames
show what the input does. The pointer is a white square, a button down turns the picture green, a key red for a
moment, the wheel moves a white line, and TAB on the key bar puts up a `MessageBox` from inside the engine's delivery
of the key, as a game's can come (the frames wait for its OK; the app goes on: the face posts its input from a queue of
its own, so the main thread never waits for the engine's input lock, which the delivery holds). It needs no game files and runs with a free Apple account, which
is given `increased-memory-limit`.

```sh
ios/build_mac.sh device gl platform stub app   # a few minutes; RS_IOS_BASIC=1 without increased-memory-limit
ios/deploy_mac.sh device install launch
ios/deploy_mac.sh device log                   # build/ios/last-run-mac-device.log
```

`ios/build_mac.sh device` with no steps builds the game's app instead ([below](#the-mac-game)), whose bundle id is the
same.

Its start logs the memory iOS gives the app (`os_proc_available_memory`) and whether the GPU samples BC textures:

```
rs: memory: 6134 MB available to the app, 7720 MB in the device; GPU Apple A18 GPU, BC textures sampled
```

| Device | Available to the app, `increased-memory-limit` | Without it (`RS_IOS_BASIC=1`) | In the device |
|---|---|---|---|
| iPhone 16e (A18, iOS 27.2) | 6134 MB | 3367 MB | 7720 MB |
| iPad Air 11" (M4, iOS 26.5) | 12280 MB | 5112 MB | 11869 MB |

It is the limit iOS sets the app, not what is free (on the iPad it is above the device's memory). Both GPUs sample BC
textures; the simulator decodes them and reports no limit (0 MB).

The app is `io.github.bbelgg.rs-rearmed.ios.<team>`, with its own Documents folder (`logs/`, `game/`: the shaders it
keeps). In the background the CADisplayLink stops and the frame in flight ends before iOS is told the app has gone;
no frame is drawn until it comes back, and libRSOpenGL holds any other thread that would submit GPU work (a game's
loading thread) until then.

## The Mac game

The game builds for iOS and the simulator, and links into the app. Its start does what the Mac's launcher does
(`mac/rsp_ios_launch.c`) in the app's Documents folder, which is the Mac's RS Re-ARMed folder to it (`RS_NATIVE_HOME`):
the copy of the game files must be complete, `settings.env` and `options.env` count as on the Mac and are logged at
the top of `logs/last-run.log`, `static.psarc` is linked to the title logo, `Rocksmith.ini` gets `AutoLogin=0`,
`DisableBrowser=1` and `LatencyBuffer` as the launcher writes them, the Steam layer runs in stub mode with its cloud in
`steam/` (never with stored credentials, `crd`), and the account is the one whose saves are there. Its checks need no
game files: `--bind-only` (the image loaded and its imports bound) and `--init-only` (and its initializers run).

**Offline.** iOS can't inject the network guard into the game, so the runtime binds the game's imports of every name of
its list (`connect`, `connectx`, `sendto`, `sendmsg`, `gethostbyname`, `gethostbyname2`, `getaddrinfo`,
`getipnodebyname`, `gethostbyaddr`, `getnameinfo`, `system`, `popen`) to the guard's own decisions (`mac/rc_ios_bind.c`,
`tools/ws8/netguard`), and `socket` to one that logs it; a command (`system`, `popen`) is always refused, iOS having no
shell. The log is `logs/netguard.log`, as on the Mac. The difference from the Mac: the guard covers the game image's
imports, not native code linked into the app. None of that calls a socket or a resolver (FFmpeg is built with
`--disable-network`), and `check.sh` checks every native library and object of both apps for an import of the guard's
names. The guard's suite (`tools/ws8/netguard/build.sh --test`) compiles the binding for macOS and checks each name of
the list binds to a refusal.

**Touch.** As Learn & Play ([Playing](#playing)): the key bar follows the Mac game's current menu, read as
rearmed-mods reads it (`rs_ios_menu` in `mac/rsp_ios.m`), so it goes away in `LearnASong_Game` and the other `_Game`
screens; the song search's key is `/`. On an iPad Air, by touch alone: the title, the profile, the main menu, a song
and back, with the key bar gone in the song and back in its pause menu. The app's icon is the project's own guitar pick (`tools/installer/make-icon.swift
--pick`), not the game's.

**Sound.** The game plays through the Mac's AUHAL, which iOS doesn't have: its graph gets RemoteIO in its place, which
plays on the audio session's route, and setting the output device is answered as done (`mac/rc_ios_bind.c`).

**Guitar input.** The game reads its inputs from the Mac's HAL, which iOS doesn't have either: the session's input
reaches it as the test input's device ([testing](../docs/mac/TESTING.md#unattended-runs)), named after the route's
input port with an entry per channel, each a `live` channel that RemoteIO, input only, feeds at the game's rate
(`compat/rs_audio_live_ios.m`). Its clock follows
the capture's, and the session's I/O buffer stays at 128 frames whatever the game's latency setting asks. It needs
the microphone permission and an input (the built-in microphone is one) when the game starts. `RS_AUDIO_FAKE_INPUT`
puts the test input in its place, as on the Mac, but only from the launch's environment: `options.env` takes only the
installer's switches and ignores it, and `deploy_mac.sh launch` can't pass it, so launch the app with
`xcrun devicectl device process launch --device <device> --environment-variables '{"RS_AUDIO_FAKE_INPUT":"calibrate"}'
<bundle id>`. After Siri, a call or the background the session is made active again and the game's sound and the
capture started again (`compat/rs_hal_ios.m`; an interruption that ends while the app is in the background, when it
comes back): seen after Siri and the background, a call not yet tried. After a reset of iOS's media services the
session is set up again, but the game's sound can't start again (`audio: the sound could not start again (-50)`): the
game stays silent, without a crash, until it is started again. Rebuilding the game's graph after a reset is open work
(`audio_out.c`). `RS_AUDIO_LOG=1` logs the ring between the two every 10 s (`test input: live ring ...`). The settings
in `settings.env` and `options.env` are applied when the app loads, before the game's libraries read them.

A USB input (the cable, an interface) is the session's input whenever it is plugged in: at the start, while the game
runs, or while the app is in the background. iOS can keep the built-in microphone with one plugged in, so the app asks
for the USB input when the inputs offered or the route change and at each return to the foreground, until the route has
it; after that it doesn't ask again while the route has another input (`compat/rs_usb_pick.h`). But iOS keeps what the
app asked for above the player's choice in Control Center: on an iPad Air with iPadOS 26 the microphone chosen there with
the cable plugged in lasted until the return to the game. To play on the microphone, unplug the cable. (The app can't
drop its request: without it that iPad went back to the microphone at once.) Unplugged, the built-in microphone is the
input again. The game takes it as on the Mac, where it closes an input that is gone and opens a new one: the test input's
device leaves the list, and comes back under the new port's name and channels once the game has closed it (2 to 3
seconds, `follow` in `compat/rs_audio_live_ios.m`). A song pauses with the game's own message when the cable is pulled,
and goes on with the cable back. Learn & Play shares only the first half: the session takes a later input, but its
game's list stays the one of its start (not run on a device).

On an iPad Air (M4) with the Real Tone Cable, which the game takes for the cable ("Found Rocksmith Cable"): listed,
calibrated, a song played through with its notes detected, the ring at its 256 frames all along (never dry, skipped or
dropped; the clock about -17 ppm from the output's); LatencyBuffer 1 to 4 each clean; Siri mid-song and a trip to the
background, the sound and the input back each time. The cable plugged in at the main menu of a game started without
it, pulled and plugged in again in a song, plugged in while the app was in the background, and pulled and plugged in
again there: heard each time without starting the game again. Not tried: an interface plugged in while the game runs,
and iOS before 26.

It needs the Mac app built first (`tools/ws7/recomp/app/build-m4.sh`, or the installer's build): its translation of
the game is the iOS one too. The generated C calls nothing but the runtime and three of libc's names, so `retarget.py`
marks the Mac's objects as iOS's (or the simulator's) instead of compiling them again. The rest is compiled for iOS:
shims/game's libraries and the overrides (`RC_PLATFORM_CFLAGS`), the Steam, Cg and Bink shims (Bink's FFmpeg built
for each platform by `shims/bink/build-ffmpeg.sh`), each linked in as one object with only its library's names
global, where the Mac app carries a dylib, and the GNU C++ runtime (`shims/libstdcxx/gnu`) the game imports. The steps
split their flags on spaces, so the checkout and the build folder need paths without them.

```sh
RS_MAC_M4=build/m4 ios/build_mac.sh device     # under a minute, given the Mac build; the app is about 125 MB
ios/deploy_mac.sh device install files         # the game files: 7.1 GB the first time, without the songs
ios/deploy_mac.sh device launch                # or tap RS Re-ARMed on the device
RS_IOS_ARGS=--init-only ios/deploy_mac.sh device launch
```

`files` copies the Mac's copy of the game files (without the Mac's app, the title logo's link and `Rocksmith.ini`,
which the app makes), `settings.env`, `options.env` and `guitar-input.ini` from `RS_NATIVE_HOME` (default
`~/Library/Application Support/RS Re-ARMed`), and the saves, `steam/`, only to an app that has none: the device's
progress is its own from then on and doesn't sync with the Mac's. `ios/deploy_mac.sh device pull` brings it back into a
dated folder beside the Mac's (`steam.device-<date>`), never over it. Learn & Play's deploy does the same with its
`steam/` and `userdata/`. The simulator gets a link to the Mac's copy of the game files, so it writes that copy's
`Rocksmith.ini`. The Mac game lowercases the paths it opens, which only a Mac's file system takes as they are: on iOS
the runtime looks up a path that isn't there as written without case (`rc_file.c`), as Learn & Play's seam does, or
the game finds neither `dlc/` nor the menu overlay in `Update/` (ENUMERATE).

```
init-only: MessageBox classref -> native class, instance ShowAlert:withDescription: present
init-only: image loaded in 0.031 s, 3487 initializers run in 0.111 s; classrefs redirected: 1; unresolved 34 slots / 25 symbols
```

Of the 25 names left unresolved, 3 are the Mac app's own (`dyld_stub_binder`, `objc_msgSend_stret`,
`_objc_empty_vtable`), and 22 are what only the Mac shell calls, which `mac/rsp_ios.m` replaces: AppKit's (14 with
its classes), CoreVideo's display link (7) and `Gestalt`. CoreGraphics' display calls, Carbon's alert and
`objc_collectingEnabled` are `mac/rc_ios_bind.c`'s; OpenGL's and CGL's are libRSOpenGL's, linked in.

## Status

Both editions: [docs/mac/PLAN.md](../docs/mac/PLAN.md#next-work) and [docs/windows/PLAN.md](../docs/windows/PLAN.md#next-work)
(iPhone and iPad); how it is tried: [Mac](../docs/mac/TESTING.md#iphone-and-ipad),
[Learn & Play](../docs/windows/TESTING.md#iphone-and-ipad).

- **Mac edition**: run on an iPad Air 11" (M4) with the Real Tone Cable, by touch alone, from the title to a song and
  back; Siri and the background mid-song survived. Not yet tried: an iPhone, an iPad mini, an iPad's trackpad or mouse,
  a FaceTime call mid-song, Session Mode's and the Guitarcade's playing screens hiding the key bar, a game controller.
- **Learn & Play**: built (`check.sh` compiles its app), not run on a device since the app became shared. Its game was
  run on an iPhone 15 Plus before. Open: the 16:9 bars (the Mac edition's default, not applied here), the sound and the
  guitar input started again after an interruption, the background GPU gate, and a run of its own on a device.
- **Both**: mods (iOS loads no library from outside the app: they would have to be built into it), a controller.
- **The GNU C++ runtime** (`shims/libstdcxx/gnu`, the Mac's libstdc++ imports, off by default on the Mac): the contents
  match GNU's, but `capacity()` of a string past about 4 KB differs (4096 against 8135); `_M_extract` reads by prefix
  when more than one basefield bit is set, where GNU reads decimal; a formatted number is cut at 399 characters
  without setting a state bit; output follows `LC_NUMERIC` rather than always `"C"`. The stress test diffs only the
  stream transcript, so it can't catch the first two.
