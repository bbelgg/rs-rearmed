# RS Re-ARMed

![RS Re-ARMed title screen](docs/images/title-screen.png)

RS Re-ARMed plays Rocksmith 2014 natively on an Apple Silicon Mac, and on a Linux PC. It sets the game up from your own
Steam copy, and the game then plays offline.

This project contains no game code or assets, so you need your own copy of the game. Not affiliated with or
endorsed by Ubisoft. Rocksmith is a trademark of Ubisoft.

## Which edition

| Your computer | Your game on Steam | Edition |
|---|---|---|
| A Mac with Apple Silicon | Rocksmith 2014 Remastered for Mac | [Mac](docs/mac/README.md) |
| A Mac with Apple Silicon | Rocksmith 2014 Learn & Play, which Steam has for Windows only | [Learn & Play](docs/windows/README.md) |
| An x86-64 PC with Linux | Rocksmith 2014 Remastered (Steam downloads its Mac version), or [Learn & Play](docs/linux/INSTALL.md#learn--play) | [Linux](docs/linux/README.md) |
| An arm64 PC with Linux (beta) | Either game | [Linux, arm64](docs/linux/INSTALL.md#arm64-beta) |

If you own both games, see [which to build from](docs/EDITIONS.md).

## Why it exists

Apple is phasing out Rosetta and has deprecated OpenGL. Ubisoft no longer updates the game, and never brought Learn &
Play to the Mac. RS Re-ARMed keeps the game playing, and makes it better:

- **Native on the Mac.** No Rosetta. Metal draws the game by default. The Mac game keeps OpenGL as a choice and an
  automatic fallback.
- **Offline.** No Steam client while you play, and no Ubisoft sign-in. Every connection that isn't local is refused
  and logged.
- **Its own game files.** A Steam update or uninstall can't break it. On the same disk, the copy takes no extra
  space.
- **Smoother on the Mac** than the original, without its stalls, at your display's refresh rate. The fixes from
  [rs-mac-fixes](https://github.com/glebb/rs-mac-fixes) are built in.
- **Any audio interface**, not only the Real Tone cable. Direct Connect is in the menus, every channel is listed, and
  calibration can boost a quiet input. Guitar latency is lower. In multiplayer, each player has their own input.
- **Custom songs** work out of the box, with no CDLC patch: the fix from
  [RSBypass](https://github.com/aik002/RSBypass) is built in. **ENUMERATE** in the main menu adds new songs without a
  restart.
- **No intro screens.**
- **Mods** load from a `mods/` folder. [rearmed-mods](https://github.com/glebb/rearmed-mods) has RSMods' features and
  more, with an app to set them up. The installer can get it for you, under **Third-party mods…**.

Your Steam saves are copied in once and never written. Stored Ubisoft credentials are never copied. You can switch
off every fix in the installer, under **Settings and switches…**: [Mac](docs/mac/INSTALL.md#settings-and-switches),
[Learn & Play](docs/windows/INSTALL.md#settings-and-switches),
[Linux](docs/linux/INSTALL.md#settings-and-switches).

## Requirements

**Mac and Learn & Play:**

- A Mac with Apple Silicon (M1 or later) and macOS 12 or later. You don't need Rosetta or a Windows PC.
- **Rocksmith 2014 (Remastered)** for Mac, or **Learn & Play**, on your Steam account. It doesn't have to be installed
  in Steam: the installer has Steam download it. If the Mac game is installed, the installer uses it as it is. More:
  [Mac](docs/mac/INSTALL.md#requirements), [Learn & Play](docs/windows/INSTALL.md#requirements).
- A Real Tone cable or another audio input.

**Linux:**

- An x86-64 PC with a recent Linux: Ubuntu 22.04, or any system as new (glibc 2.35 or newer). An arm64 PC works too, as
  a beta.
- Steam, with an account that owns the game.
- A Mesa or NVIDIA graphics driver. Other drivers haven't been checked.
- A Real Tone cable or another audio input.

More: [Linux requirements](docs/linux/INSTALL.md#requirements), [Learn & Play](docs/linux/INSTALL.md#learn--play),
[arm64 (beta)](docs/linux/INSTALL.md#arm64-beta).

## Install

**On a Mac:**

1. Download `RS.Re-ARMed.Installer.app.zip` from [Releases](https://github.com/bbelgg/rs-rearmed/releases), unzip it
   and open it.
2. macOS refuses to open it the first time, as the installer isn't notarized. Click **Open Anyway** in **System
   Settings**, **Privacy & Security**.
3. Choose your game and click **Build & Install**. It tells you when it needs you. A first install takes about 20
   minutes for the Mac game and about 25 for Learn & Play, on an M2.
4. Start **RS Re-ARMed** or **RS Re-ARMed Learn & Play** from `~/Applications`.

The installer holds no game code. It builds the app on your Mac from your own copy. A built app contains the game's
code, so it can't be shared: never download one from anywhere.

To build by hand: [Mac](docs/mac/INSTALL.md#build-by-hand),
[Learn & Play](docs/windows/details/INSTALL.md#install-from-a-clone).

**On Linux:**

1. Download `RS_Re-ARMed-<version>-x86_64.AppImage` from [Releases](https://github.com/bbelgg/rs-rearmed/releases).
   On an arm64 PC (beta), download the `aarch64` AppImage instead.
2. Make it executable: in the file manager, open its **Properties** and allow it to run as a program.
3. Open it, choose your game and click **Install**. For Learn & Play, and for either game on arm64, install clang or gcc
   first: the installer builds those on your PC. On Ubuntu or Linux Mint: `sudo apt install build-essential`.

The steps in full are in [the Linux install guide](docs/linux/INSTALL.md). You can also build it from git
([From git, in one step](docs/linux/details/INSTALL.md#from-git-in-one-step)).

## Mac, Windows and Linux compared

The Mac and Learn & Play editions are released and playable. Learn & Play has had far less testing than the Mac
edition. The Linux edition plays the Mac game on the PCs it has been tried on, and Learn & Play
([status](docs/linux/PLAN.md#status)). arm64 Linux is a beta.

✅ works (tested) · ⚠️ there, but little or not tested · ❌ not there

| Feature | Mac | Learn & Play (on a Mac) | Linux |
|---|---|---|---|
| **Playing** | | | |
| Songs, Score Attack, Guitarcade, Session Mode, Nonstop Play, lessons with video | ✅ | ✅ | ✅ songs, Session Mode, lessons with video, Guitarcade; ⚠️ Score Attack, Nonstop Play |
| Rocksmith Workshop, tone designer | ✅ the tone designer; ⚠️ the Workshop's other screens | ✅ the tone designer; ⚠️ the Workshop's other screens | ✅ the tone designer; ⚠️ the Workshop's other screens |
| Local multiplayer, each player on their own input | ✅ two channels of one interface; ⚠️ a cable with an interface, two interfaces | ✅ two channels of one interface; ⚠️ a cable with an interface, two interfaces, SWAP CABLE ASSIGNMENT | ⚠️ two players alone not tried on Linux |
| Three or four players on one screen (beta, on by default; to turn it off, set **Players** to 2 in Settings and switches) | ⚠️ beta: Play a Song and Nonstop Play | ⚠️ beta: the Mac's code, Play a Song and Nonstop Play | ⚠️ beta: the Mac's code, played in test builds of both games |
| DLC and custom songs | ✅ | ✅ ¹ | ✅ ¹ |
| 7-string charts (rearmed-mods' Seven-String Guitar, after [rs7string](https://github.com/SomeeName/rs-extended-range)) | ✅ a chart needs a Mac archive (`_m.psarc`) | ✅ | ✅ the Mac's: a chart needs a Mac archive (`_m.psarc`) |
| Built-in fixes, Re-ARMed title logo, no intro screens or Auto Save warning | ✅ | ✅ | ✅ |
| Calibration and the tuner the same at any frame rate | ⚠️ not yet played with a guitar above 60 Hz | ⚠️ not yet played with a guitar above 60 Hz | ⚠️ not yet played with a guitar above 60 Hz |
| **Note timing**: the notes moved against the music, for a slow screen (not released) | ⚠️ a switch, `RS_NOTE_TIMING`, not tried | ⚠️ the same switch, not tried | ✅ in Settings and switches |
| **Less guitar delay** in the game's sound engine: smaller blocks of sound, each made when it is needed, and four more switches (trials, off; not released) | ⚠️ in Settings and switches; the blocks of 64 and 32 tried on one Mac | ⚠️ the same, not tried on a Mac | ⚠️ in Settings and switches, in both games; with a guitar only the Mac game's block of 128 has been played |
| Skip Tuner in a Guitarcade game's tuner | ✅ the button and its warning; ⚠️ a game played with a guitar after it | ✅ the button and its warning; ⚠️ a game played with a guitar after it | ⚠️ not tried on Linux |
| A fix for the white loading screen; no crash in Learn a Song's long songs (four alternate arrangements) | ⚠️ tested without the game, not played yet | ⚠️ tested without the game, not played yet | ⚠️ tested without the game, not played yet |
| A fix for the original game's rare crash as a menu opens or closes | ✅ | ⚠️ run on Linux, not on a Mac yet | ✅ x86-64; ⚠️ on arm64 the Mac game played with it, the crash itself not tried |
| ENUMERATE: new songs without a restart | ✅ | ✅ | ⚠️ not tried on Linux |
| EXIT GAME in the main menu | ✅ | ✅ | ✅ |
| Scroll bars you can drag from anywhere on the bar, in Learn a Song, the Tone Designer and the game's other lists, and a bar for lists that had none (Nonstop Play's songs, the Tone Designer's amps and pedals, ...) | ✅ | ✅ | ⚠️ not tried on Linux |
| Scrolling lists with the trackpad and the mouse wheel | ✅ | ✅ the same rows for the same swipe | ⚠️ the mouse wheel reaches the game; a touchpad not checked |
| **Install and offline** | | | |
| Installer app and install script | ✅ | ✅ | ✅ a GTK window and `rs_install.py`, in the AppImage; it tells you about a new release but doesn't install it |
| The game and your DLC downloaded by Steam, with nothing installed in Steam | ⚠️ when the game isn't installed in Steam; ✅ an installed game is used as it is | ✅ | ✅ either game, by Steam for Linux |
| The game files on another drive (the installer's Game files) | ✅ on the game's own drive | ✅ on the game's own drive | ✅ in any folder (not released); not yet tried on a second drive |
| Learn & Play on Linux, built on your PC by the Linux installer | not applicable | not applicable | ✅ on x86-64; ✅ on arm64 as a beta, tested on a Raspberry Pi 5 and an M1 MacBook Air: [how](docs/linux/INSTALL.md#learn--play) |
| The Mac game on arm64 Linux | not applicable | not applicable | ✅ as a beta, built on your PC and played on an M1 MacBook Air; ⚠️ on a Raspberry Pi 5 only in unattended runs: [how](docs/linux/INSTALL.md#arm64-beta) |
| Learn & Play needs no Microsoft library to set up (not released) | not applicable | ❌ four, from Steam or from Microsoft | ✅ |
| Switches set in the installer (Settings and switches…) | ✅ | ✅ | ✅ |
| Offline, no Ubisoft sign-in, your Steam profiles copied in once | ✅ | ✅ | ✅ the network guard built into the program |
| iPhone and iPad (experimental, built from a clone with your own Apple account: [ios/README.md](ios/README.md)) | ⚠️ run on an iPad Air with the Real Tone Cable, played by touch; not yet tried on an iPhone | ⚠️ run on an iPhone 15 Plus before the two editions shared one app; not run on a device since | not applicable: the iPhone and iPad app is the Mac and Learn & Play editions' arm64 code |
| Android phone (beta, not released; built from your own game and put on the phone by the Linux installer: [how](docs/linux/INSTALL.md#on-an-android-phone-beta)) | not applicable | not applicable | ⚠️ both games play on a Galaxy S25 Ultra; with a guitar on a Real Tone Cable; no other phone tried; mods need an Android version of their own |
| **Sound** | | | |
| Real Tone cable | ✅ | ✅ ² | ✅ |
| Microphone, other interfaces, Direct Connect | ✅ | ✅ | ✅ an interface's channels, Direct Connect; ⚠️ a microphone |
| Input channel and gain, every channel listed, calibration that can boost | ✅ | ✅ | ✅ the Mac's code |
| Low guitar latency: a small output buffer, and old guitar input dropped (**Drop stale guitar input**) | ✅ | ⚠️ in place, not measured | ✅ |
| The **Lower guitar latency** switch: no spare buffer of guitar input, for 2.7 ms less delay | ✅ | ❌ | ✅ |
| Your own plug-in in place of the game's tones (rearmed-mods' ToneHost add-on) | ✅ | ✅ | ❌ ToneHost's helper is a Mac program |
| **Picture** | | | |
| Window, full screen, Retina (MetalFX upscaling), sRGB colours on wide-colour screens | ✅ | ✅ the same renderer; the upscaled picture not checked | ✅ a window and full screen; ⚠️ the colour choice, as HDR's Vivid colours; ❌ MetalFX, which is Metal's |
| Choice of the resolution (not released) | ❌ the window's or the screen's; Render scale | ✅ in the game's Visual Settings | ✅ in Settings and switches; Learn & Play's also in the game |
| Render scale, 50-200%: less GPU work below 100%, a cleaner picture above (the installer's Render scale, under Advanced) | ✅ | ✅ 50% is fine; ⚠️ above 100% not yet tried | ✅ on OpenGL |
| The picture switches in the game's own menu (OPTIONS → ADV DISPLAY SETTINGS) | ✅ | ✅ the eleven that apply to Metal, without RENDERER and MULTITHREADED GL ENGINE; ⚠️ SHARPENING, ANTI-ALIASING, TEXTURE FILTERING and COLOR changing without a restart, not yet tried | ⚠️ the eleven that apply to OpenGL, without RENDERER and COLOR; HDR in COLOR's place (not released) |
| A 16:10 or ultrawide screen or window drawn at its own shape | ✅ a window of any shape; ⚠️ full screen on such a screen | ✅ a window of any shape, full screen on a MacBook's screen; ⚠️ an ultrawide screen | ✅ a window of any shape; ⚠️ full screen on such a screen |
| Sharper textures (anisotropic filtering, the game's LOD bias) and 4x MSAA | ✅ | ✅ the same renderer; not compared with them off | ⚠️ on OpenGL; not compared with them off |
| Sharpening, after any upscaling | ✅ | ⚠️ the same renderer, not yet tried | ✅ on OpenGL |
| Choice of the graphics card, on a computer with more than one | not applicable: an Apple Silicon Mac has one | not applicable | ⚠️ in Settings and switches, tried on one PC with two |
| HDR: lights brighter than white on an HDR screen (off by default) | ❌ | ❌ | ⚠️ Auto HDR and Real glow, on a Wayland desktop; seen on one HDR projector so far: [how](docs/linux/INSTALL.md#hdr) |
| A performance overlay (Apple's Metal HUD) and low-latency presentation | ✅ | ⚠️ the same code, not yet tried | ✅ MangoHud's, where it is installed; ⚠️ low-latency presentation |
| Frame rate follows the display | ✅ 60 and 75 Hz; ⚠️ 120 Hz | ✅ 60 and 75 Hz; ⚠️ 120 Hz | ✅ one frame a refresh of the display at 60 Hz ([measured](docs/linux/details/PERFORMANCE.md#measured-runs)); ⚠️ other rates |
| Metal renderer, shaders prepared at install | ✅ | ✅ | ❌ OpenGL, or Vulkan as a trial (not released) |
| OpenGL renderer and automatic fallback | ✅ | ❌ none planned | ✅ the default, on Mesa or NVIDIA's driver through EGL, and what a start falls back to where Vulkan can't run |
| Performance | ✅ the display's frame rate, about a sixth less CPU than the original under Rosetta ([details](docs/mac/details/PERFORMANCE.md#measured-runs)) | ✅ the display's frame rate, about the CPU of the original under Rosetta: 7-8 points of a core and 0.1 GB more than the Mac edition ([details](docs/windows/details/PERFORMANCE.md#toward-the-mac-edition)) | ✅ smooth on every x86-64 PC it's been tested on, from a gaming PC to an Intel desktop of 2014, and on a Steam Deck; on arm64 (beta) the Mac game is smooth on an M1, and Learn & Play is slow on a Raspberry Pi 5 at 1920x1080; in a song on a PC of 2014, 75% of a core in Learn & Play and 79% in the Mac game (not released) ([details](docs/linux/PERFORMANCE.md)) |
| **Mods** | | | |
| Mods (`mods/` folder) | ✅ | ✅ the same dylib | ✅ a mod built for Linux (`.so`) |
| Optional mods from other projects, installed and updated by the installer (Third-party mods…): [Re-ARMed Mods](https://github.com/glebb/rearmed-mods) and [Re-ARMed Song Bridge](https://github.com/innuendo486/rearmed-songbridge) (not released) | ✅ | ✅ | ✅ |
| [rearmed-mods](https://github.com/glebb/rearmed-mods) (`rearmed-mods.dylib`) | ✅ | ✅ the same file | ✅ its Linux build (`rearmed-mods.so`, from 0.22.0): all its mods except ToneHost and Song Stems, which are Mac-only for now |
| Colors of notes, the highway and strings, by mods | ✅ | ✅ | ✅ by rearmed-mods' Linux build |
| **For mod authors** | | | |
| Hook points, the overlay API and the render API | ✅ | ✅ the same dylib, built with `rc_mod.h`; 25 of the Mac's 28 hook points for mods | ✅ the Mac's hook points; the render API on OpenGL |
| Files a mod serves to the game (`rc_file.h`) | ✅ | ✅ | ✅ |
| Edits and mid points: a mod changes a function from the inside | ✅ | ✅ | ✅ |
| Edits of files inside the game's archives, shared by mods (`rc_asset.h`, new in 1.25.0) | ✅ | ✅ | ✅ the Mac game; ⚠️ Learn & Play, not yet run |
| Songs, notes, hotkeys and settings for mods, and the companion feed (`rc_game.h`, `rc_keys.h`, `rc_settings.h`, new in 1.25.0) | ✅ | ✅ | ✅ the Mac game; ⚠️ hotkeys from a real keyboard, and Learn & Play, not yet tried |
| Pausing, resuming, starting and leaving a song by a mod (`rc_game.h`, new in 1.25.0) | ✅ | ✅ | ✅ x86-64; ⚠️ arm64, not yet tried |
| The game's controller buttons, for a mod that reads a controller (`rc_button.h`, new in 1.25.0) | ✅ | ✅ | ✅ the Mac game; ⚠️ Learn & Play, not yet tried |

¹ Learn & Play reads the PC song archives (`*_p.psarc`). The Mac game reads the Mac ones (`*_m.psarc`), on the Mac and
on Linux. Official DLC comes in both, and the installer has Steam fetch what your account owns. Custom songs often
exist for one platform only.

² Tested with a virtual device named like the cable.

Status in detail: [Mac](docs/mac/PLAN.md#status), [Learn & Play](docs/windows/PLAN.md#status),
[Linux](docs/linux/PLAN.md#status).

## Known issues

In every edition:

- Three and four players are a beta, on by default. To turn it off, set **Players** to **2 (off)** in **Settings and
  switches** ([how](docs/mac/INSTALL.md#three-and-four-players)).
- rearmed-mods 0.22.0 and older don't work well with three and four players. In the Mac game, Custom Tunings and
  Default Tones stop working. In Learn & Play, players 3 and 4 miss their menus while either is on. Update
  rearmed-mods, or set **Players** to **2 (off)**.
- No online features.
- Progress is kept separately, and isn't copied back to your Steam saves.
- Each edition supports one Steam build of its game.
- Of two custom songs that share an arrangement ID or a song key, one may not be listed. As far as the code shows,
  the game does the same.

On the Mac (both editions):

- With Metal, the first play of a song, venue or mode can stutter briefly in its first half-minute.
- Mods that draw with OpenGL themselves show nothing on Metal. Use one that draws through the overlay API, or the Mac
  game's OpenGL renderer.
- The iPhone and iPad app (experimental, [ios/README.md](ios/README.md)) loads no mods.

On Linux:

- The Linux edition is new. It has been played on [eight PCs](docs/linux/PLAN.md#tested-on), two of them arm64.
- The Mac game loads only Mac custom songs (`*_m.psarc`), and Learn & Play only PC ones (`*_p.psarc`).
- With PulseAudio itself (not PipeWire), the guitar can lag in some runs. Close the desktop's Sound settings window
  while you play, or turn on **Exclusive mode**.
- In exclusive mode, some interfaces (Behringer UMC, MOTU M) may be read wrong. Play them through PipeWire or PulseAudio
  instead.
- If the sound server restarts while the game runs, start the game again to get its sound back.
- Mods need a Linux build (`.so`). rearmed-mods has one for the Mac game on x86-64 from 0.22.0, and for Learn & Play and
  arm64 (beta) from 0.23.0. ToneHost and Song Stems are Mac-only. RS Companion has no Linux build.
- arm64 (beta): the Mac game has been tried on an M1 MacBook Air only. On a Raspberry Pi 5, choose 1280x720: at
  1920x1080 Learn & Play runs at about 20 frames a second.

Every edition's full list: [Mac](docs/mac/INSTALL.md#known-issues),
[Learn & Play](docs/windows/INSTALL.md#known-issues), [Linux](docs/linux/INSTALL.md#known-issues). Plans, with no
promise of when: [Mac](docs/mac/PLAN.md#next-work), [Learn & Play](docs/windows/PLAN.md#next-work),
[Linux](docs/linux/PLAN.md#next-work).

## FAQ

**Is this an emulator?**
No. The game's code is translated once, when you install it, and then runs as a native app. Small native libraries
replace what ties the game to Intel Macs, Windows, Steam and online services. On an x86-64 Linux PC, the Mac game needs
no translation: it runs as it is.

**Does it need Steam, or change my Steam install?**
Steam is needed only to install. It isn't used while you play. Your installed game and your Steam saves are only
read. Steam downloads a game that isn't installed, and the DLC you own, into its own download folder. If you choose a
download folder on another disk, the installer links it into Steam's folder.

**Where are my saves and logs?**
In `~/Library/Application Support/RS Re-ARMed/`: saves in `steam/<account>/221680/remote/`, logs in `logs/`. Learn &
Play's are in the same places under `learn-play/`. The Linux edition's are under `~/.local/share/rs-rearmed/`.

**How do I add songs?**
Put custom songs in the app's own `dlc` folder:

- Mac: `~/Library/Application Support/RS Re-ARMed/game/dlc`, Mac archives (`*_m.psarc`).
- Learn & Play: `…/RS Re-ARMed/learn-play/game/dlc`, PC archives (`*_p.psarc`).
- Linux, the Mac game: `~/.local/share/rs-rearmed/game/dlc`, Mac archives (`*_m.psarc`).
- Linux, Learn & Play: `~/.local/share/rs-rearmed/learn-play/game/dlc`, PC archives (`*_p.psarc`).

The game finds them at its next start. On a Mac, **ENUMERATE** in the main menu adds them at once (not tried on
Linux yet). For DLC bought since the install, click **Refresh Game Files** in the installer.

**How do I update?**

- Mac and Learn & Play: open the installer. It offers the new release and replaces itself. Then click
  **Build & Install**.
- Linux: open the installer. It offers the new release, and **Update Now** replaces the AppImage. In 1.24.0 and earlier,
  download the new AppImage, make it executable and open it once. Sometimes a game that was built on your PC has
  to be built again, and a message says so ([Linux](docs/linux/INSTALL.md#update-and-uninstall)).

Your saves are kept.

**How do I uninstall?**
Back up `steam/` if you want your progress. Then delete the app and its folder, the one that holds `steam/`:
[Mac](docs/mac/INSTALL.md#update-and-uninstall), [Learn & Play](docs/windows/INSTALL.md#update-and-uninstall),
[Linux](docs/linux/INSTALL.md#update-and-uninstall).

**How do I get the lowest guitar delay?**
Set the game's audio engine setting to 1 and restart the game (2 if the sound crackles). Listen through headphones or
a USB interface, not the built-in speakers. More: [Mac](docs/mac/details/INSTALL.md#audio-latency),
[Linux](docs/linux/details/INSTALL.md#audio-latency).

**My interface has several inputs, or the guitar is too quiet.**
Set INPUT to DIRECT CONNECT in Path/Input and open Available Inputs. Play, pick the channel whose bar moves, then run
the game's calibration. More: [Guitar input](docs/mac/details/INSTALL.md#guitar-input).

**Where do I report bugs?**
In [GitHub Issues](https://github.com/bbelgg/rs-rearmed/issues). First check that the original game doesn't do the
same: under Rosetta, or on Windows for Learn & Play.

## Documentation

| | Mac edition | Learn & Play | Linux edition |
|---|---|---|---|
| Index | [docs/mac](docs/mac/README.md) | [docs/windows](docs/windows/README.md) | [docs/linux](docs/linux/README.md) |
| Install, build, play | [INSTALL.md](docs/mac/INSTALL.md) | [INSTALL.md](docs/windows/INSTALL.md) | [INSTALL.md](docs/linux/INSTALL.md) |
| Getting the game image | [CAPTURE.md](docs/mac/CAPTURE.md) | [CAPTURE.md](docs/windows/CAPTURE.md) | [CAPTURE.md](docs/linux/CAPTURE.md) |
| How it works | [DESIGN.md](docs/mac/DESIGN.md), [METAL.md](docs/mac/METAL.md) | [DESIGN.md](docs/windows/DESIGN.md) | [DESIGN.md](docs/linux/DESIGN.md), [ARM64.md](docs/linux/ARM64.md) |
| Performance | [PERFORMANCE.md](docs/mac/PERFORMANCE.md) | [PERFORMANCE.md](docs/windows/PERFORMANCE.md) | [PERFORMANCE.md](docs/linux/PERFORMANCE.md) |
| Status and plan | [PLAN.md](docs/mac/PLAN.md) | [PLAN.md](docs/windows/PLAN.md) | [PLAN.md](docs/linux/PLAN.md), [LOG.md](docs/linux/LOG.md) |
| Testing | [TESTING.md](docs/mac/TESTING.md) | [TESTING.md](docs/windows/TESTING.md) | [TESTING.md](docs/linux/TESTING.md) |

More:

- The recompiler the Mac and Learn & Play editions use: [docs/recompiler](docs/recompiler/README.md).
- How the two games differ: [EDITIONS.md](docs/EDITIONS.md).
- Writing a mod: [MODS.md](docs/MODS.md).
- How such a port is made, step by step: [FROM-SCRATCH.md](docs/FROM-SCRATCH.md).
- Making a release: [docs/release](docs/release/README.md).
- Contributing: [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits

- [N64: Recompiled](https://github.com/N64Recomp/N64Recomp) and
  [XenonRecomp](https://github.com/hedge-dev/XenonRecomp), for the static-recompilation approach.
- [rs-mac-fixes](https://github.com/glebb/rs-mac-fixes) by glebb.
- [RSBypass](https://github.com/aik002/RSBypass) by aik002.
- [RSMods](https://github.com/Lovrom8/RSMods) by Lovrom8. ENUMERATE and EXIT GAME do the job of its menu entries.
- CaludeZ33, contributor to the multiplayer for up to four players.
- The Rocksmith modding community.
- [FFmpeg](https://ffmpeg.org/), for Bink 2 decoding.
- [Wine](https://www.winehq.org/), whose C runtime Learn & Play's own on Linux is compared with (not released).
- [Lua](https://www.lua.org/), [libpng](http://www.libpng.org/pub/png/libpng.html) and
  [libjpeg](https://www.ijg.org/). On Linux also [libjpeg-turbo](https://libjpeg-turbo.org/),
  [zlib-ng](https://github.com/zlib-ng/zlib-ng), the [LZMA SDK](https://www.7-zip.org/sdk.html),
  [Tremor](https://xiph.org/vorbis/), [Kiss FFT](https://github.com/mborgerding/kissfft) and
  [PFFFT](https://bitbucket.org/jpommier/pffft).
- [Capstone](https://www.capstone-engine.org/), the disassembler used by the recompiler.

RS Re-ARMed's own code is MIT-licensed: see [LICENSE](LICENSE). Third-party components keep their own licences: see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
