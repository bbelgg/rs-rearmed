# Android (beta)

`android/` is to Android what [`ios/`](../ios/README.md) is to iPhone and iPad. The game is translated on the owner's PC
from their own copy and compiled for arm64, for their own device. The app itself has nothing of the game in it: the PC
copies the game's library and files beside it. Neither is ever shared. Learn & Play and the Mac game have an app each,
made of the same parts, which can be on one phone. What is below is about both, but where it names one.

## Status

| | On the Android 16 emulator | On a Galaxy S25 Ultra (Android 17, Adreno 830) |
|---|---|---|
| Start, menus, a whole song | works; one crash, since mended (below) | both games play; one crash of Learn & Play's as a song started, not explained and not seen again |
| Home screen and back, a call, screen off | works | not tried |
| Touch, a game controller, Android's keyboard | works | touch works; the others not tried |
| Sound | a recording of the game matches Linux's | plays |
| Guitar: the Real Tone Cable, a USB interface, the microphone | not tried | the Real Tone Cable: works in both games. With a USB input there the others aren't listed, as Android records from one device at a time. The rest not tried |
| Speed | says nothing about a phone | both run well |
| The network guard's filter | can't be set there; set on an arm64 PC's Android 17, with the game too | set, in the phone probe: 25 of 25 checks right |

No other phone has been tried, and none with a graphics chip that isn't an Adreno.

The phone probe's drawing tests all pass on that phone, S3TC textures are taken as they are, and it measured a delay of
10 ms for the speaker and 3 ms for the microphone.

The emulator translates the arm64 code on an x86-64 PC. The phone probe (below) and the app itself have also run on an
arm64 PC's Android 17, with 4 KB and 16 KB pages: the menus, a song to its end, the home screen and back. Everything is
drawn on the processor there, at 2 to 5 frames a second. (Learn & Play. The Mac game has run on the emulator alone.)

One of seven runs crashed 16 seconds after a song's end, on the game's sound thread (`0x17cf690`). It is a fault of the
game's own, in both games and on every system: the menus' thread changes a list of sound parameters with no lock while
the sound thread reads it. Both apps have the other editions' lock for it, which the sound thread never waits for
([the built-in fixes](../docs/linux/DESIGN.md#built-in-fixes-and-mods), `RS_MODS_SOUND_LOCK`).

### The Mac game

Seen on the Android 16 emulator, with 4 KB and 16 KB pages: the title, a profile, the menus, Adv Display Settings, a
song to its end after ten trips to the home screen, the song search with Android's keyboard, a video (every frame the
same as x86-64 Linux's), the launcher with its settings, songs and saves, the files taken in on the device, and both
apps side by side. The pictures are x86-64 Linux's of the same screens, and so is the sound, but for gaps where the
emulator is too slow. Not tried there: a guitar, more than one player.

It differs from Learn & Play's app in little:

- The icon is blue. The song search's key is `/`, and its songs are `*_m.psarc`.
- Its settings are the Linux edition's for the Mac game, with the latency buffer among them.
- The game's events and frames are one thread's, as on Linux. Its image is at its own address, or elsewhere where
  Android has something there (seen on the emulator as far as the main menu).
- Android's malloc makes no tagged pointers in it, as the game's own code was never given any.

## From the installer

An installer made with the app's parts does all of the next two chapters itself, on an x86-64 PC: **Settings and
switches…**, then **Put on a Phone…** ([the player's guide](../docs/linux/INSTALL.md#on-an-android-phone-beta)).
`linux/install/rs_android.py` is what runs:

- **Google's tools.** The NDK's compiler and adb are downloaded from Google and checked by their SHA-256, once the
  player has accepted Google's licence. The licence doesn't let the project pass them on. Of the NDK, only what the
  build runs is kept.
- **The app's parts.** What is the same for everyone is ready-made in the AppImage: the app without a game, and the
  compiled parts the game's library is linked with. So the player's PC needs no SDK, JDK, `make` or headers. The game is
  translated and compiled there, as in a build by hand, and the app is signed with the player's own key.
- **The phone.** The window says what to do on it, and goes on by itself once it is connected and allowed.

The parts are made on a PC that has all that [Build](#build) names, and go into the AppImage with `ANDROID_PARTS`:

    android/build_lp.py --make-parts DIR
    android/build_mac.py --make-parts DIR
    ANDROID_PARTS=DIR linux/install/container-build.sh

They have nothing of a game. They have to be of the same commit as the AppImage: its installer takes parts of its own
version alone. Without `ANDROID_PARTS`, and on arm64 PCs, for which Google has no NDK, the installer has no such button.

## Build

By hand, on an x86-64 PC with Linux:

- The game installed by the Linux edition's setup ([docs/linux/INSTALL.md](../docs/linux/INSTALL.md)). Its files and its
  image are used, and nothing of them is changed.
- The [Android SDK](https://developer.android.com/studio#command-line-tools-only)'s platform-tools, build-tools and a
  platform (36 or later), and the [NDK](https://developer.android.com/ndk/downloads) r30 (30.0.16248370). They come
  under Google's licence, which you accept as you download them. A JDK, 11 or later (tried with 21).
- `make`, `pkg-config`, `curl` and OpenGL's headers (Fedora: `mesa-libGL-devel`; Ubuntu: `libgl-dev`).
- 3 GB free.

`ANDROID_HOME`, `ANDROID_NDK_HOME` and `JAVA_HOME` name the SDK, the NDK and the JDK (or `--sdk`, `--ndk`, `--jdk`).
Then:

    android/build_lp.py                       # Learn & Play: the first time about 10 minutes
    android/build_mac.py                      # the Mac game: 15 to 30 minutes

Each takes up a stopped build where it was, and makes again only what has changed. `out/learn-play.apk` and
`out/mac.apk` have nothing of the game. `out/files/` has: keep it to yourself.

The signing key is made the first time, in `android/` of the game's folder. **Keep it.** Android takes an update from
the same key alone, and removing the app removes the saves in it. `--key` names another folder: one key will do for both
apps.

## Put it on a phone

Android 11 or later on arm64 with OpenGL ES 3.0, and 6.5 GB free. The game takes 1.1 GB of memory: 4 GB in the phone may
be too little.

1. On a Samsung, turn Auto Blocker off (Settings > Security and privacy). It blocks USB debugging.
2. Turn USB debugging on: Settings > About phone, tap the build number seven times, then Developer options.
3. Connect the phone, allow the PC on its screen, and:

       android/deploy.py install files launch    # about 6 GB, the first time
       android/deploy.py --edition mac install files launch    # the Mac game: 7 GB

Android may warn of an unknown app, and Play Protect may ask to send it to Google for a check. It has nothing of the
game to send. Installing with adb needs no developer registered with Google.

The app asks for the microphone at its first start: the guitar is one to Android. Without it the game has no guitar.

- **The copy** goes on where it was stopped, and compares every file's SHA-256. A stored Ubisoft login is never sent.
  A file of `game/Update/` that is gone on the PC goes from the phone too (players 3 and 4 switched off, say); others
  stay. Songs in `dlc/`, custom and bought ones, stay behind: `deploy.py songs DIR` copies some, `RS_ANDROID_DLC=1` all.
  So do the game's own backups of profiles, and the Mac game's `Rocksmith.ini`: the phone has its own.
- **Without a cable**: `android/pack_files.py OUT` (`--edition mac OUT`) makes the same files into a few large ones.
  Download them to the phone over your own network, open the app, tap Add the Game and choose them. The order doesn't
  matter, each file is checked, and the other game's are refused. After an update of the app only the last part is new.
  They hold the game: for your own phone alone. Delete them after. (Tried on the Android 16 emulator.)
- **The saves**: `deploy.py pull` brings them to the PC, into dated folders (`steam.android-<date>`,
  `userdata.android-<date>`; what players 3 and 4 have: `players.txt.android-<date>`), and compares each file. `files`
  copies saves only to a device that has none: the last ones pulled, or else the PC's own. So after pull, uninstall and
  `install files` they are back. `deploy.py restore` puts the last ones pulled on a device that has others by now; those
  stay beside them, as `steam.before-<time>`.
- **The settings** (`settings.env`, `options.env`, `guitar-input.ini`) are copied only where the device has none.
  `deploy.py settings` copies the PC's over the device's.
- `deploy.py check` compares the game's library and files with the PC's, and deletes on the device what differs: `files`
  then copies it again. `deploy.py log` brings the last run's log. With several devices, `-s SERIAL` names one.
- While files are copied, the app answers only the `deploy.py` that started it: both show that they have the word it was
  started with. It ends by itself when no PC comes for half a minute. Anyone who may use adb on the PC can run a
  `deploy.py` too.
- **A move to a new phone** takes the saves along, as far as Android's own transfer does it (tried on the emulator
  alone). The game's library and files stay behind.

**To remove it**: `deploy.py pull` or the launcher's Saves for the saves, then uninstall the app as any other, with its
data. Turn USB debugging off and Auto Blocker on again.

## The launcher

The app's icon opens it, and it is there again when the game ends. While the game runs, the icon goes back to the game.

- **Play**, or, while the game isn't on the phone or not all of it, Add the Game: the downloaded files taken in (above).
- **Settings**: the options and built-in mods of the other editions' installers that do something here, with stats on
  the screen, the frame rate (60, 90, 120) and the picture's size first. They count from the game's next start. It
  writes only what isn't the default, into `options.env` and `settings.env`, as those installers do.
- **Songs**: a folder of the phone whose songs are copied in each time the app opens. 200 MB of the phone stay free.
  Songs that could not be copied, or a folder that can't be read any more, are told of here and once on the screen.
- **Saves**: a copy as one ZIP file, where you choose, and one put back. Those that were there stay beside it, as
  `steam.before-<time>` and `userdata.before-<time>`. A stored Ubisoft login is left out, both ways.
- **Log**: the last two runs' logs, given to an app you choose.

Under Advanced are the trials for less guitar delay, as on a PC: a smaller block of the sound engine, lower guitar
latency, sound rendered when it is needed. None of them has been tried with a guitar on a phone.

What is offered comes from the project's own lists (`linux/install/rs_settings.py`): `android_settings.py` has which of
them apply and a phone's words for them, and `build_lp.py` puts the result into the APK. Left out of Learn & Play's: the
latency buffer, which the Linux edition's start writes into the game's `Rocksmith.ini` and nothing does here. The Mac
game's app does.

## Play

| Do | It is |
|---|---|
| Tap | A click there. What the game's menus name at the bottom (ENTER, ESC, SPACE) can be tapped too |
| Swipe up or down | The mouse wheel: the list follows the finger and rolls on |
| The S Pen, a mouse | The pen is a finger, a mouse is a mouse |
| Hold, or drag sideways | The mouse with its button held: sliders, the scroll bar |
| Tap with two fingers, or Android's Back | ESC |
| Tap in a song | PAUSE comes up at the right for some seconds |
| Tap with three fingers | The keys shown or hidden, in a song too |

The keys are in the black beside the picture on a long phone, and over its right edge behind a KEYS button elsewhere.
The picture is 16:9 and clear of the camera's cut-out. Fill the screen, in the launcher's settings, takes a longer
screen whole, with the menus stretched. Android's keyboard comes up by itself where the game asks for a name. For the
song search tap its field, then KEYBOARD.

A game controller's A, B, X, Y are Enter, Esc, Space and the song search, L1 and R1 Ctrl and Tab, and its cross and left
stick the arrows.

A song waits in its pause menu after the home screen, the screen off or a call. The app stays in memory as long as
Android lets it; after that it starts from the title.

## How it differs from the Linux edition

- **The window**: SDL 3's own activity with a small subclass, in a process of its own beside the launcher's.
  `linux/lp/lp_window.c` does the rest, as on Linux, and `linux/src/shell.c` for the Mac game.
- **Drawing**: OpenGL ES 3.0, through a layer under libRSOpenGL (`linux/gl/gles.c`). The driver has to draw into float
  textures; anisotropic filtering and a border clamp are used where it has them. S3TC textures go to a driver that takes
  them, and are unpacked to RGBA8 elsewhere, up to 0.7 GB of them. `RS_GL_ES_TEX=etc2` makes ETC2 of them instead: a
  quarter of the memory, but slower to load. A program the driver refuses is named in the log (`[rs-gles]`), and only
  what that program draws is missing.
- **Sound**: AAudio, as a backend of the layer the Linux edition uses (`compat/rs_audio_aaudio.c`, with its switches at
  the top). It goes to the phone's own choice of output, with one exception: while a USB interface that also plays is
  plugged in, it goes to the phone's headphones or speaker, as some phones can't record from an interface they play
  through. Sound output in the launcher leaves it to the phone (`RS_AUDIO_OUTPUT_NODE=phone`). The input is taken with
  Android's voice recognition preset, which every phone gives without noise reduction or gain control.
- **Speed**: 60 frames a second, or `RS_FPS`. The app asks for a screen rate that fits, and keeps to its own clock while
  the screen runs at another. The launcher's settings and the key bar's MORE have 60, 90 and 120, and the picture's
  size, for the next start. The game's own FRAME RATE has them too, and 30, in place of the screen's rate. Android is
  told what each frame's work took and what it may take (a performance hint session, Android 13), so that the
  processor's clock isn't lowered for a frame that waits in between (`RS_ANDROID_HINT=0`: not told). With low-latency
  presentation (`RS_METAL_DRAWABLES=2`) a song's frames wait for the graphics chip, at any of the rates. A menu whose
  frames come late by that stops waiting until the next song, and a song with one frame of eight late does for ten
  seconds, then for twenty and so on (`app/rs_android_wait.h`): the processor and the chip then work side by side.
- **Stats on the screen** (`RS_HUD`: 0 off, 1 the frame rate, 2 everything, the default for now): the frame rate, what a
  frame takes the game's thread and the graphics chip, the slowest of the last seconds, the processor cores in use, the
  memory, the sound's gaps, the heat and the battery's temperature. Of a slow frame the part that holds it up is red. A
  tap on them marks the moment in the log, with the late frames before it.
- **Files**: in the app's private storage. The game's library is one of them, and the app loads it only if its SHA-256
  is the one the build wrote beside it and both are of the same build. Otherwise it says what to copy.
- **Saves**: a Steam account's, as on Linux. Where the device has another account's saves than the copy of the game
  files names, and only that one's, those are used.
- **Log**: `logs/last-run.log` in the app's folder, which the Files app shows. It keeps every line at a crash, and has a
  line a minute on the frames, the memory and the phone's heat. Each screen of the game has a line as it ends: its
  frames a second, what a frame took the thread and the chip, where the thread waited (the swap, the chip, before it
  drew, and as it drew, with the target it waited longest in) and its processor's clock.
- **Mods**: a library made with the NDK (`--target=aarch64-linux-android30 -fsigned-char`), against the same headers
  as any other mod. It finds the runtime by itself; one that draws (`rs_overlay.h`, `rs_render.h`) is linked with
  `libRSOpenGL.so`, whose names stay its own. A PC's or a Mac's doesn't load. They come from the PC alone:
  `android/mods/*.so` of the game's folder there (`<home>/android/mods`, Learn & Play's
  `<home>/learn-play/android/mods`), where a mod's own installer puts it, go into the app's `mods/` with `files` or
  `mods` of `deploy.py`. One that is gone on the PC goes on the phone too. The Files app shows that folder and can't
  write in it. rearmed-mods' settings, `game/RSMods.ini`, go with a mod where the device has none, as the app's own do,
  and the Files app can write them. They load as on Linux, only with the guard's filter in force. Load mods at startup,
  in the launcher's settings, is off for a game that doesn't start with one. For a mod, `RS_NATIVE_HOME` and `HOME` are
  the app's folder, and there is no ToneHost, no window and no settings app of its own. With a mod there the app and
  `deploy.py songs` take the other game's songs and feedpaks too, as a mod may read them. `pack_files.py`'s downloads
  have no mods.
- **Offline**: the app has no INTERNET permission, and the network guard with its system-call filter is in the program
  as on Linux. Without that filter the game doesn't start. An emulator on an x86-64 PC can't have it, as it runs the
  arm64 code through its own system calls: only a build for tests starts there.

## The phone probe

An app with nothing of a game, to run on a phone first (`build_stub.sh`). It takes about a minute, shows what it finds
and says when it is finished. It beeps quietly for a few seconds, to time the way from the speaker to the microphone.
Nothing is sent, and of the microphone it keeps the level only. It runs the D3D9 layer's test
(`win-x86/test/d3d9_test.c`) on the phone's own OpenGL ES, in a process of its own: a driver that crashes there ends
that test alone.

Its log is in the phone's Downloads (`rs-rearmed-probe-<time>.txt`), in the Files app under RS Re-ARMed probe, and with
adb in `/sdcard/Android/data/io.github.bbelgg.rsrearmed.probe/files/`. It holds:

- the model, the chip, Android's version, security patch and build, the kernel's version, and the time of the run
- the processor's kinds and clocks, the memory, page size and free storage, the battery's charge and temperature, the
  heat
- the screen's modes; OpenGL ES: names, versions, extensions, formats and limits; the shader compiler's errors
- the sound devices with their types, rates and channels, the streams tried and their delays, the input's level
- the USB devices connected: ids, names and interfaces
- what the network guard refused, and how the last run ended

It does not hold serial numbers, the name the owner gave the phone, accounts, the phone number, networks or the names of
Bluetooth devices.

## Check

    android/check.sh                    # needs no game: both builds of the probe, the gestures, the sound, the copy, the offline
                                        # rule, the launcher's settings, the APK's contents
    android/test/smoke.sh               # needs a device with the game: the menu, a song to its end, 10 trips to the home screen
                                        # (--edition mac)
    android/build_stub.sh               # the probe's APK, in build/android/stub
    make -C linux check-gles            # the renderer's tests on OpenGL ES 3, on a Linux PC

`check.sh` and `build_stub.sh` also take `RS_SDL_AAR`: SDL 3's Android package, unpacked. The probe's drawing test needs
the OpenGL headers; without them it is left out. `RS_ANDROID_APK=<file> android/check.sh` says whether an APK is a
release.

`build_lp.py --test` and `build_mac.py --test` make a build for tests. It starts in an emulator without the network
guard's filter, takes `RS_ANDROID_ARGS`, and reads switches from `debug.env` in its folder, but none of the guard's. It
ends where the app calls Java from the stack the Mac game's code runs on, which a phone refuses and an emulator lets
pass. `deploy.py` copies that file only with `RS_ANDROID_DEBUG_ENV=1`. `RS_ANDROID_MOVE_IMAGE=1` there keeps the Mac
game's image from its own address. `RS_ANDROID_LOSE_CONTEXT=1` there loses the graphics after the home screen, to see
the message.

## What's here

| File | What it is |
|---|---|
| `build_lp.py`, `build_mac.py`, `android.mk` | The builds: Learn & Play's, with the steps of both, and the Mac game's; the C of them, which `linux/Makefile` includes |
| `pack_files.py`, `RsImport.java` | The files as downloads for a phone that isn't at the PC; the app's screen that takes them in |
| `deploy.py`, `app/rs_android_deploy.c` | The files to the device and the saves back; the app's half of it |
| `app/AndroidManifest.xml`, `app/res/` | The manifest (two permissions), the theme, the icon, what goes along to a new phone |
| `app/java/.../RsLauncher.java`, `RsSettings.java`, `RsSaves.java` | The launcher; its settings; the saves out and back in |
| `android_settings.py`, `RsOptions.java` | What the settings offer, made of the project's lists; `options.env` and `settings.env` |
| `app/java/.../RsActivity.java` | SDL's activity, with the microphone's permission, the system's bars and the screen's mode |
| `RsKeyBar.java`, `RsAudio.java`, `RsSongs.java`, `RsFiles.java` | The key bar; the sound devices; the song folder; the app's folder in the Files app |
| `RsGame.java`, `app/rs_android_nogame.c` | The game's library checked and loaded; the APK's own library, which starts when there is none |
| `app/rs_android.h`, `rs_android_app.c` | The native half both games share: the back button, the keyboard's text, the background |
| `app/rs_android_touch.c`, `rs_android_face_sdl.c` | The gestures; the touch screen and the key bar as SDL's events |
| `app/rs_android_log.c`, `rs_android_pace.c` | The log, a crash's too; 60 frames a second on any screen |
| `app/rs_android_rules.c` | When the game may start, and what a build for tests may do |
| `compat/` | The sound: AAudio as a backend of `linux/darwin/dw_audio.c` |
| `learn-play/lp_android.c`, `lp-link.sh` | Learn & Play's own part, and the link of the game's library |
| `mac/mac_android.c`, `mac-link.sh` | The Mac game's own part (its start, its picture on the screen), and the link of its library |
| `stub/`, `build_stub.sh` | The app without a game: the phone probe |
| `pack_apk.py`, `build_common.sh` | The APK, put together and signed; what the builds share |
| `check.sh`, `test/` | The checks |
