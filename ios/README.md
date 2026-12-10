# iPhone and iPad (experimental)

Learn & Play on iOS: the same translated game, Win32 seam, D3D9 layer, libRSOpenGL and 32-bit runtime as the Mac app
([win-x86](../win-x86/README.md)), compiled for iOS, in an app of its own that the developer signs with their own
Apple team and puts on their own device from a Mac. Nothing of it can go to the App Store: the app carries a game
image made from the user's own copy of the game.

Learn & Play came first because its game only talks to our Win32 seam, so of the Mac app only the window
(`win-x86/app/lp_window.m`) and the audio device list are the Mac's. The Mac edition's game calls AppKit itself, so
it needs an AppKit stand-in before it can run here. What is here of it so far is its app, `RS Re-ARMed`, beside
Learn & Play's and sharing its UIKit part: the Mac shell on UIKit, running the stub engine in place of the game
([The Mac edition](#the-mac-edition-stub-engine)), and the game itself built and linked into it, so far started only
as far as its checks ([The Mac game](#the-mac-game-built-not-yet-started)).

## What's here

| File | What it is |
|---|---|
| `build_lp.sh` | the build: translation, DLLs, libRSOpenGL, seam, runtime, the app's resources, the Xcode build |
| `deploy_lp.sh` | install, the game files and the user's folder to the device (or the simulator), launch, the log back |
| `build_mac.sh`, `deploy_mac.sh` | the Mac edition's: libRSOpenGL, the platform shell, the game's shims and overrides, its translation (the Mac build's), the 64-bit runtime and `rc_main.c` with the game or the stub engine, the Xcode build; install, launch (with the game's checks), the log back |
| `build_common.sh`, `deploy_common.sh` | what the builds and deploys of both editions share: the SDK, libRSOpenGL, the icon, the Xcode build; install, launch, the log |
| `app/rs_ios_app.m`, `app/rs_ios.h` | the app both editions share: UIKit, the window scene, touch and keys, the key bar, iOS's keyboard, songs from outside, alerts, background and foreground; `rs_ios.h` is what an edition's face gives it |
| `learn-play/lp_ios.m` | Learn & Play's face: its start (`lp_main`), the Metal layer the game's D3D9 device draws into, the input to the Win32 seam |
| `mac/rsp_ios.m` | the Mac edition's face, the UIKit twin of `shims/platform/src/rsp_shell.m`: its start (`rcapp_main`), the game's view and its Metal layer, the frames paced by a CADisplayLink, the input as the Mac's key codes and points, `MessageBox`, the log |
| `mac/rc_ios_bind.c`, `mac/lua_ios.h` | what the Mac game imports from libraries iOS lacks and reaches, which the runtime binds on iOS (`rc_image.c`): one display, no cursor, the fatal-error alert; Lua's `os.execute` refused |
| `app/Info.plist`, `learn-play/LearnPlay.entitlements`, `mac/RSReARMed.entitlements` | landscape, full screen, the microphone, the Files app; Learn & Play's 4 GB guest window and more memory, the Mac edition's more memory |
| `basic.entitlements` | none (`LP_IOS_BASIC=1`, `RS_IOS_BASIC=1`): what a free Apple account's provisioning takes for Learn & Play |
| `compat/CoreAudio/CoreAudio.h`, `compat/rs_hal_ios.m` | the Mac's audio device API on the iOS audio session, so the WASAPI faces stay one source |
| `retarget.py` | marks simulator objects as the device's, or the Mac's as either's (the generated C is the same for all three) |
| `project.yml`, `RSReARMed.xcodeproj`, `LearnPlay.xcconfig`, `RSReARMed.xcconfig` | the Xcode project, one target per edition (XcodeGen's spec and its output) |
| `check.sh` | what builds without the game, for both editions (`tools/release/scope.py`'s `ios.compile`) |

What changed in the shared code for it, all of it compiled out or unchanged on the Mac:
`win-x86/app/lp_main.c` (the app's folders on iOS, no mods, `lp_main` run from the app's own `main`),
`win-x86/shims/audio/wa_engine.c` (RemoteIO in place of the HAL unit), `shims/opengl/src/metal` (no managed storage,
no MetalFX in the simulator), and `LP_CFLAGS` in `win-x86/build/translate.sh` and `build_modules.sh`. For the Mac
edition: `shims/platform/src/rsp_present_metal.m` (a UIView's layer), `rsp_present.h`, the new `rsp_frame.c` (the frame
and its pacing, platform-free) and `tools/ws7/recomp/app/rc_main.c` (`rcapp_main`, run from the app; no netguard, no
shims, no mods). The app names
`guitar-input.ini` in its folder (`RS_AUDIO_INPUT_FILE`, which `options.env` can set otherwise, as on the Mac).

## Requirements

- A Mac with Learn & Play installed by the RS Re-ARMed Installer (the game files, the image, the DLLs and the saves
  come from it) and its build's Python (`build/venv`)
- Xcode with the iOS SDK (built with Xcode 26.5), signed in to an Apple account (Xcode > Settings > Accounts)
- An iPhone or iPad with Developer Mode on (Settings > Privacy & Security > Developer Mode), about 7 GB free
  (5.5 GB without `dlc/`)
- A paid Apple Developer account for the two entitlements (`extended-virtual-addressing`, `increased-memory-limit`);
  a free account's provisioning refuses them, and the app's builds last 7 days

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

## Playing

The touch screen alone plays the game; no keyboard or mouse is needed.

| Touch | Does |
|---|---|
| One finger | the mouse: a touch moves the pointer there and holds the left button until it lifts. The game's menus, lists, sliders and the hints at the bottom of a screen ("ESC Back") take a tap |
| Two fingers up or down | the mouse wheel: a list moves a row every few millimetres, fingers up bringing up what is below |
| Two-finger tap | Escape: back, and in a song the pause menu |
| The key bar | the keys the game's screens name, in two columns at the right edge: KEYBOARD, ENTER, ESC, SPACE, DELETE (Skip Tuner), CTRL (Path/Input), SHIFT (the song search), MORE; the arrows, TAB and ALT. A button is the key held while it is touched |
| Three-finger tap | shows or hides the key bar until the next screen |
| KEYBOARD | iOS's keyboard, for the song search (SHIFT first) and a profile's name; its Return is ENTER and puts it away |
| MORE | the app's menu: the song folder |

The key bar fades after 5 seconds without a touch on any screen and comes back at the next one (which goes to the
game too). It is up in the menus and goes away at once while a song, Session Mode or a Guitarcade game is played, so the
picture is the game's alone; the pause menu (a two-finger tap) brings it back. A keyboard works as on the Mac.

From the title to a song: ENTER (title), ENTER (profile), LEARN A SONG, the song, Play Song, then DELETE (Skip Tuner)
and ENTER on "Yes, continue without tuning"; in the song a two-finger tap pauses, and EXIT leaves it.

### Audio

The session's route, at 48 kHz with a 128-frame I/O buffer (2.7 ms). Plug the interface or the cable in
before starting the game: the game lists its inputs once, at its start (a device plugged in later takes the game's
sound, not its guitar input, until the game is started again).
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
- If the game doesn't list the interface, unplug it and plug it in again (or start the game again): `RS_AUDIO_LOG=1`
  in `options.env` logs the route iOS gives (`[rs-audio] ios:` lines, with every input it offers).

### Picture and heat

The game fills the screen at the screen's own shape, clear of the Dynamic Island or the notch (thin black margins at
both sides, the safe area iOS gives): its desktop is that area 720 pixels high (1362x720 on an iPhone 15 Plus), and the app asks the game for that resolution at its start, as the Mac app does for a resized window;
the game keeps it in Rocksmith.ini. `RS_METAL_RETINA=1` makes it the screen's own pixels (2796x1290 there: more heat),
`RS_METAL_SCALE=N` fewer.

A phone's GPU gets less to do than a Mac's by default: no MSAA (`RS_METAL_MSAA=1`), no MetalFX upscaling
(`RS_METAL_UPSCALE=0`), the game's own texture filtering (`RS_METAL_ANISO=1`). `options.env` in the app's folder sets
them otherwise, as on the Mac ([the switches](../docs/windows/INSTALL.md#settings-and-switches)); `RS_METAL_SCALE=N`
(50-100) renders fewer pixels still.

## The Mac edition (stub engine)

So far without the game: the stub engine (`tools/ws7/recomp/app/build.sh --stub`'s) stands in for it, whose frames
show what the input does. The pointer is a white square, a button down turns the picture green, a key red for a
moment, the wheel moves a white line, and TAB on the key bar puts up a `MessageBox` from inside a frame, as the game's
come (the frames wait for its OK; the app goes on). It needs no game files and runs with a free Apple account, which
is given `increased-memory-limit`.

```sh
ios/build_mac.sh device              # a few minutes; RS_IOS_BASIC=1 without increased-memory-limit
ios/deploy_mac.sh device install launch
ios/deploy_mac.sh device log         # build/ios/last-run-mac-device.log
```

`ios/build_mac.sh device gl platform stub app` builds it; the default steps build the game's app instead
([below](#the-mac-game-built-not-yet-started)), whose bundle id is the same.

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
no frame is drawn until it comes back.

## The Mac game (built, not yet started)

The game builds for iOS and the simulator, and links into the app; so far it is started only as far as its checks,
which need no game files: `--bind-only` (the image loaded and its imports bound) and `--init-only` (and its
initializers run, the C++ runtime's `ios_base::Init` among them). Its engine doesn't start on iOS yet: the network
guard isn't there.

It needs the Mac app built first (`tools/ws7/recomp/app/build-m4.sh`, or the installer's build): its translation of
the game is the iOS one too. The generated C calls nothing but the runtime and three of libc's names, so `retarget.py`
marks the Mac's objects as iOS's (or the simulator's) instead of compiling them again. The rest is compiled for iOS:
shims/game's libraries and the overrides (`RC_PLATFORM_CFLAGS`), the Steam, Cg and Bink shims (Bink's FFmpeg built
for each platform by `shims/bink/build-ffmpeg.sh`), each linked in as one object with only its library's names
global, where the Mac app carries a dylib, and the GNU C++ runtime (`shims/libstdcxx/gnu`) the game imports. The steps
split their flags on spaces, so the checkout and the build folder need paths without them.

```sh
RS_MAC_M4=build/m4 ios/build_mac.sh device     # under a minute, given the Mac build; the app is about 125 MB
ios/deploy_mac.sh device install
RS_IOS_ARGS=--init-only ios/deploy_mac.sh device launch
```

```
init-only: MessageBox classref -> native class, instance ShowAlert:withDescription: present
init-only: image loaded in 0.031 s, 3487 initializers run in 0.111 s; classrefs redirected: 1; unresolved 34 slots / 25 symbols
```

Of the 25 names left unresolved, 3 are the Mac app's own (`dyld_stub_binder`, `objc_msgSend_stret`,
`_objc_empty_vtable`), and 22 are what only the Mac shell calls, which `mac/rsp_ios.m` replaces: AppKit's (14 with
its classes), CoreVideo's display link (7) and `Gestalt`. CoreGraphics' display calls, Carbon's alert and
`objc_collectingEnabled` are `mac/rc_ios_bind.c`'s; OpenGL's and CGL's are libRSOpenGL's, linked in.

## Status

See [docs/windows/PLAN.md](../docs/windows/PLAN.md) (iPhone and iPad). Open: mods (iOS loads no
library from outside the app: they would have to be built into it), a controller.
