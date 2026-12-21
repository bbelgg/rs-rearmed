# RS Re-ARMed

![RS Re-ARMed title screen](docs/images/title-screen.png)

A native arm64 port of Rocksmith 2014 for Apple Silicon Macs. Your own copy of the game is statically recompiled
to C at build time, and small native libraries replace what ties it to Intel Macs, Windows, Steam and online
services. It builds from either of two games:

- **The Mac game**: the Steam macOS version of Rocksmith 2014 Remastered. [Docs](docs/mac/README.md).
- **Learn & Play**: a purchased edition that Steam offers for Windows only. [Docs](docs/windows/README.md).

There is a Linux edition too, for either game. On an x86-64 PC it runs the Mac game as it is and builds Learn & Play. On
an arm64 PC it builds both (beta). [Docs](docs/linux/README.md).

This project contains no game code or assets, so you need your own copy of the game. Not affiliated with or
endorsed by Ubisoft. Rocksmith is a trademark of Ubisoft.

## Why it exists

Rocksmith on the Mac stands on ground that is going away: Apple is phasing out Rosetta and has deprecated OpenGL, and
Ubisoft no longer updates the game and never brought Learn & Play to the Mac. RS Re-ARMed keeps it playing and makes
it better. The priorities:

- **Future-proof, whatever Apple or Ubisoft do.** Native code with no Rosetta, and Metal by default (the Mac game keeps
  OpenGL as a choice and automatic fallback). Offline: no Steam client while you play, no Ubisoft sign-in, and every
  connection that isn't local is refused and logged. The app has its own game files, so a Steam update or uninstall
  can't break it; on the same disk the copy takes no extra space.
- **A better game on the Mac.** It was always a bit laggy and buggy. Now it runs much smoother, without the stalls, at
  your display's refresh rate, with the fixes from [rs-mac-fixes](https://github.com/glebb/rs-mac-fixes) and
  [RSBypass](https://github.com/aik002/RSBypass) built in.
- **Proper support for external audio devices.** Any interface, not only the Real Tone cable: Direct Connect in the
  menus, every channel listed, calibration that can boost a quiet input, lower guitar latency, and multiplayer with
  each player on their own input.
- **Quality of life.** Custom songs out of the box, with no CDLC patch. **ENUMERATE** in the main menu adds new songs
  without a restart. No intro screens. Mods load from a `mods/` folder:
  [rearmed-mods](https://github.com/glebb/rearmed-mods) has RSMods' features and more, with an app to set them up.

Your Steam saves are copied in once and never written, and stored Ubisoft credentials are never copied. Every fix can
be switched off, and the switches are set in the installer (**Settings and switches…**):
[Mac](docs/mac/INSTALL.md#settings-and-switches), [Learn & Play](docs/windows/INSTALL.md#settings-and-switches),
[Linux](docs/linux/details/INSTALL.md#settings-and-switches).

## Requirements

- A Mac with Apple Silicon (M1 or later), macOS 12 or later.
- **Rocksmith 2014 (Remastered)** for Mac or **Learn & Play** on your Steam account
  ([Mac](docs/mac/INSTALL.md#requirements), [Learn & Play](docs/windows/INSTALL.md#requirements)). Neither has to
  be installed in Steam: the installer has Steam download it, and uses a Mac game that is installed as it is. No
  Rosetta and no Windows PC needed.
- A Real Tone cable or another audio input.

The Linux edition needs an x86-64 PC with a recent Linux (glibc 2.35 or newer) and Steam, with an account that owns the
game: [its requirements](docs/linux/INSTALL.md#requirements). An arm64 PC works too, as a beta:
[arm64 (beta)](docs/linux/INSTALL.md#arm64-beta).

## Install

Download `RS.Re-ARMed.Installer.app.zip` from [Releases](https://github.com/bbelgg/rs-rearmed/releases), unzip it
and open it. macOS refuses the first time, as it isn't notarized: click **Open Anyway** in **System Settings**,
**Privacy & Security**. Choose your game and click **Build & Install**; it tells you when it needs you. The installer
holds no game code: it builds the app on your Mac from your own copy. A built app contains the game's code, so it
can't be shared: never download one from anywhere. A first build takes about 15 minutes for the Mac game and about
25 for Learn & Play, on an M2.

Then start **RS Re-ARMed** or **RS Re-ARMed Learn & Play** from `~/Applications`.

To build by hand: [Mac](docs/mac/INSTALL.md#build-by-hand), [Learn & Play](docs/windows/INSTALL.md#install-from-a-clone).

On Linux, download `RS_Re-ARMed-<version>-x86_64.AppImage` from
[Releases](https://github.com/bbelgg/rs-rearmed/releases), make it executable and open it ([the Linux install
guide](docs/linux/INSTALL.md)), or build it from git ([From git, in one
step](docs/linux/details/INSTALL.md#from-git-in-one-step)). On an arm64 PC (beta), download the `aarch64` AppImage
instead.

## Mac, Windows and Linux compared

The Mac and Learn & Play editions are released and play. Learn & Play has had far less testing than the Mac edition.
The Linux edition plays the Mac game on the PCs it has been tried on ([status](docs/linux/PLAN.md#status)), and
Learn & Play. arm64 is a beta.

✅ works (tested) · ⚠️ present, not or hardly tested · ❌ not implemented

| Feature | Mac | Windows (Learn & Play) | Linux |
|---|---|---|---|
| Songs, Score Attack, Guitarcade, Session Mode, Nonstop Play, lessons with video | ✅ | ✅ | ✅ songs, Session Mode, lessons with video, Guitarcade; ⚠️ Score Attack, Nonstop Play |
| Rocksmith Workshop, tone designer | ⚠️ | ✅ the tone designer; ⚠️ the Workshop's other screens | ✅ the tone designer; ⚠️ the Workshop's other screens |
| Multiplayer (local), each player on their own input | ✅ two channels of one interface; ⚠️ a cable with an interface, two interfaces | ✅ two channels of one interface; ⚠️ a cable with an interface, two interfaces, SWAP CABLE ASSIGNMENT | ⚠️ the Mac's code |
| Three or four players on one screen (beta, on by default; **Players** in Settings and switches at 2 turns it off) | ⚠️ beta: Play a Song and Nonstop Play | ⚠️ beta: the Mac's code, Play a Song and Nonstop Play | ⚠️ beta: the Mac's code, played in test builds of both games |
| DLC and custom songs | ✅ | ✅ ¹ | ✅ ¹ |
| Mods (`mods/` folder), hook points, the overlay API and the render API | ✅ | ✅ the same dylib, built with `rc_mod.h`; 23 of the Mac's 28 hook points for mods | ✅ a mod built for Linux (`.so`), with the Mac's hook points; the render API on OpenGL |
| Files a mod serves to the game (`rc_file.h`) | ✅ | ✅ | ✅ |
| [rearmed-mods](https://github.com/glebb/rearmed-mods) (`rearmed-mods.dylib`) | ✅ | ✅ the same file | ✅ its Linux build (`rearmed-mods.so`, from 0.22.0): all its mods but ToneHost and Song Stems, the Mac's for now |
| Edits and mid points: a mod changes a function from the inside | ✅ | ✅ | ✅ |
| 7-string charts (rearmed-mods' Seven-String Guitar, after [rs7string](https://github.com/SomeeName/rs-extended-range)) | ✅ a chart needs a Mac archive (`_m.psarc`) | ✅ | ✅ the Mac's: a chart needs a Mac archive (`_m.psarc`) |
| Colors of notes, the highway and strings, by mods | ✅ | ✅ | ✅ by rearmed-mods' Linux build |
| Built-in fixes, Re-ARMed title logo, no intro screens or Auto Save warning | ✅ | ✅ | ✅ |
| Calibration and the tuner the same at any frame rate | ⚠️ not yet played with a guitar above 60 Hz | ⚠️ the same | ⚠️ the same |
| Skip Tuner in a Guitarcade game's tuner | ✅ the button and its warning; ⚠️ a game played with a guitar after it | ✅ ⚠️ the same | ⚠️ the same code |
| A menu asked for too early asked again (the white loading screen); Learn a Song's long songs (four alternate arrangements, no crash) | ⚠️ built and tested without the game, not played | ⚠️ the same | ⚠️ the same |
| Switches set in the installer (Settings and switches…) | ✅ | ✅ | ✅ |
| Offline, no Ubisoft sign-in, your Steam profiles copied in once | ✅ | ✅ | ✅ the network guard linked into the program |
| Real Tone cable | ✅ | ✅ ² | ✅ |
| Microphone, other interfaces, Direct Connect | ✅ | ✅ | ✅ an interface's channels, Direct Connect; ⚠️ a microphone |
| ENUMERATE: new songs without a restart | ✅ | ✅ | ⚠️ the same code, not checked on Linux |
| EXIT GAME in the main menu | ✅ | ✅ | ⚠️ the same overlay |
| Scroll bars dragged from anywhere on them: Learn a Song, the Tone Designer's lists and the game's other lists, and a bar for the lists that had none (Nonstop Play's songs, the Tone Designer's amps and pedals, ...) | ✅ | ✅ | ⚠️ the same code |
| Low guitar latency: a small output buffer, stale input dropped | ✅ | ⚠️ | ✅ |
| Lower guitar latency, the switch: no spare buffer of guitar input | ✅ | ❌ | ✅ |
| Your own plug-in in place of the game's tones (rearmed-mods' ToneHost add-on) | ✅ | ✅ | ❌ ToneHost's helper is a Mac program |
| Input channel and gain, every channel listed, calibration that can boost | ✅ | ✅ | ✅ the same code |
| Window, full screen, Retina (MetalFX upscaling), sRGB colours on wide-colour screens | ✅ | ✅ the same renderer; the upscaled picture not checked | ✅ a window and full screen; ❌ MetalFX and the colour choice, which are Metal's |
| A render scale, 50-200%: less GPU work below 100%, a cleaner picture above it (the installer's Render scale, under Advanced) | ✅ | ✅ 50% is fine; ⚠️ above 100% not yet tried | ✅ on OpenGL |
| The picture switches in the game's own menu (OPTIONS → ADV DISPLAY SETTINGS) | ✅ | ✅ the eleven that apply to Metal, without RENDERER and MULTITHREADED GL ENGINE; ⚠️ four taking effect at once, not yet tried | ⚠️ the eleven that apply to OpenGL, without RENDERER and COLOR |
| Scrolling lists with the trackpad and the mouse wheel | ✅ | ✅ the same rows for the same swipe | ⚠️ the mouse wheel reaches the game; a touchpad not checked |
| A 16:10 or ultrawide screen or window drawn at its own shape | ✅ a window of any shape; ⚠️ full screen on such a screen | ✅ a window of any shape, full screen on a MacBook's screen; ⚠️ an ultrawide screen | ✅ a window of any shape; ⚠️ full screen on such a screen |
| Sharper textures (anisotropic filtering, the game's LOD bias) and 4x MSAA | ✅ | ✅ the same renderer; not compared with them off | ⚠️ on OpenGL; not compared with them off |
| Sharpening, after any upscaling | ✅ | ⚠️ the same renderer, not yet tried | ✅ on OpenGL |
| A performance overlay (Apple's Metal HUD) and low-latency presentation | ✅ | ⚠️ the same code, not yet tried | ✅ MangoHud's, where it is installed; ⚠️ low-latency presentation |
| Frame rate follows the display | ✅ 60 and 75 Hz; ⚠️ 120 Hz | ✅ 60 and 75 Hz; ⚠️ 120 Hz | ⚠️ one frame a refresh of the display; not measured |
| Metal renderer, shaders prepared at install | ✅ | ✅ | ❌ OpenGL only |
| OpenGL renderer and automatic fallback | ✅ | ❌ none planned | ✅ the only renderer, on Mesa or NVIDIA's driver through EGL; no fallback |
| Installer app and install script | ✅ | ✅ | ✅ a GTK window and `rs_install.py`, in the AppImage; it tells you about a new release but doesn't install it |
| iPhone and iPad (experimental, built from a clone with your own Apple account: [ios/README.md](ios/README.md)) | ⚠️ run on an iPad Air with the Real Tone Cable, played by touch; not yet tried on an iPhone | ⚠️ run on an iPhone 15 Plus before the app was shared; not run on a device since | not applicable: the iPhone and iPad app is the Mac and Learn & Play editions' arm64 code |
| Learn & Play on Linux, built on your PC by the Linux installer (not released) | not applicable | ✅ on x86-64; ✅ on arm64 as a beta, tested on a Raspberry Pi 5 and an M1 MacBook Air: [how](docs/linux/INSTALL.md#learn--play) | ✅ its installer sets it up |
| The Mac game on arm64 Linux (not released) | not applicable | not applicable | ✅ as a beta, built on your PC and played on an M1 MacBook Air; ⚠️ not tried on a Raspberry Pi: [how](docs/linux/INSTALL.md#arm64-beta) |
| The game and your DLC downloaded by Steam, with nothing installed in Steam | ⚠️ when the game isn't installed in Steam; ✅ an installed game is used as it is | ✅ | ✅ either game, by Steam for Linux |
| Performance | ✅ the display's frame rate, about a sixth less CPU than the original under Rosetta ([details](docs/mac/PERFORMANCE.md#measured-runs)) | ✅ the display's frame rate, about the CPU of the original under Rosetta: 7-8 points of a core and 0.1 GB more than the Mac edition ([details](docs/windows/PERFORMANCE.md#toward-the-mac-edition)) | ✅ smooth on every x86-64 PC it's been tested on, from a gaming PC to an Intel desktop of 2014, and on a Steam Deck; on arm64 (beta) the Mac game is smooth on an M1, and Learn & Play is slow on a Raspberry Pi 5 at 1920x1080; not measured in detail yet ([details](docs/linux/PERFORMANCE.md)) |

¹ Learn & Play reads the PC song archives (`*_p.psarc`), the Mac game the Mac ones (`*_m.psarc`), on the Mac and on
Linux. Official DLC has both, and the installer has Steam fetch what your account owns; custom songs often exist for
one platform only.
² Tested with a virtual device named like the cable.

Status in detail: [Mac](docs/mac/PLAN.md#status), [Learn & Play](docs/windows/PLAN.md#status),
[Linux](docs/linux/PLAN.md#status). If you own both games: [which to build from](docs/EDITIONS.md).

## Known issues

- Three and four players are a beta, on by default. To turn it off, set **Players** to **2 (off)** in **Settings and
  switches** ([how](docs/mac/INSTALL.md#turning-it-off)).
- rearmed-mods 0.22.0 and older don't work well with three and four players. In the Mac game, Custom Tunings and Default
  Tones stop working. In Learn & Play, players 3 and 4 miss their menus while either is on. Update rearmed-mods, or set
  **Players** to **2 (off)**.
- No online features.
- Progress is kept separately and isn't copied back to your Steam saves.
- Each edition supports one Steam build of its game.
- Of two custom songs that share an arrangement ID or a song key, one may not be listed (as far as the code shows,
  the game's own behaviour).
- With Metal, the first play of a song, venue or mode can stutter briefly in its first half-minute.
- Mods that draw with OpenGL themselves show nothing on Metal: use the overlay API or the OpenGL renderer.
- The Linux edition is new: it has been played on [eight PCs](docs/linux/PLAN.md#tested-on), two of them arm64. The
  Mac game loads only Mac custom songs (`*_m.psarc`), and Learn & Play only PC ones (`*_p.psarc`).
- On Linux with PulseAudio itself (not PipeWire), the guitar can lag in some runs. Close the desktop's Sound settings
  window while you play, or turn on **Exclusive mode**.
- On Linux in exclusive mode, some interfaces (Behringer UMC, MOTU M) may be read wrong. Play them through PipeWire or
  PulseAudio instead.
- On Linux, if the sound server restarts while the game runs, start the game again to get its sound back.
- Mods on Linux need a Linux build (`.so`). For x86-64, rearmed-mods has one from 0.22.0, without ToneHost and Song
  Stems. For arm64 none is released yet. RS Companion has no Linux build.
- arm64 Linux (beta): the Mac game has been tried on an M1 MacBook Air only. On a Raspberry Pi 5, choose a lower
  resolution: at 1920x1080 Learn & Play runs at about 19 frames a second.
- The iPhone and iPad app (experimental, [ios/README.md](ios/README.md)) loads no mods.

More: [Mac](docs/mac/INSTALL.md#known-issues), [Learn & Play](docs/windows/INSTALL.md#known-issues),
[Linux](docs/linux/INSTALL.md#known-issues). Plans, with no promise of when: [Mac](docs/mac/PLAN.md#next-work),
[Learn & Play](docs/windows/PLAN.md#next-work), [Linux](docs/linux/PLAN.md#next-work).

## FAQ

**Is this an emulator?**
No. The game's code is translated once, when you install it, and then runs as a native app. On an x86-64 Linux PC the
Mac game needs no translation: it runs as it is.

**Does it need Steam, or change my Steam install?**
Steam is needed only to install, and isn't used while you play. Your installed game and your Steam saves are
only read. What the installer changes in Steam's folder: Steam downloads into its own download folder there (a game
that isn't installed in Steam, and the DLC you own), and when you have Steam download to another disk, the installer
links that folder there.

**Where are my saves and logs?**
In `~/Library/Application Support/RS Re-ARMed/`: saves in `steam/<account>/221680/remote/`, logs in `logs/`. Learn &
Play's are in the same places under `learn-play/`, and the Linux edition's under `~/.local/share/rs-rearmed/`.

**How do I add songs?**
Put custom songs in the app's own `dlc` folder, `~/Library/Application Support/RS Re-ARMed/game/dlc`
(`…/RS Re-ARMed/learn-play/game/dlc` for Learn & Play). On Linux it is `~/.local/share/rs-rearmed/game/dlc`, and
`~/.local/share/rs-rearmed/learn-play/game/dlc` for Learn & Play. The Mac game takes Mac archives (`*_m.psarc`),
Learn & Play PC archives (`*_p.psarc`). The game has them at its next start, or at
once with **ENUMERATE** in the main menu. For DLC bought since the install, click **Refresh Game Files** in the
installer.

**How do I update?**
- Mac and Learn & Play: open the installer. It offers the new release and replaces itself; then click
  **Build & Install**. Your saves are kept.
- Linux: download the new AppImage, make it executable and open it once. Your saves are kept. Sometimes a game that
  was built on your PC has to be built again, and a message says so
  ([Linux](docs/linux/INSTALL.md#update-and-uninstall)).

**How do I uninstall?**
Delete the app and the folder above, after backing up `steam/` if you want your progress:
[Mac](docs/mac/INSTALL.md#update-and-uninstall), [Learn & Play](docs/windows/INSTALL.md#update-and-uninstall),
[Linux](docs/linux/INSTALL.md#update-and-uninstall).

**How do I get the lowest guitar delay?**
Set the game's audio engine setting to 1 and restart it (2 if the sound crackles), and listen through headphones or
a USB interface, not the built-in speakers: [details](docs/mac/INSTALL.md#audio-latency), and
[on Linux](docs/linux/details/INSTALL.md#audio-latency).

**My interface has several inputs, or the guitar is too quiet.**
Set INPUT to DIRECT CONNECT in Path/Input and open Available Inputs. Play, pick the channel whose bar moves, then run
the game's calibration: [details](docs/mac/INSTALL.md#guitar-input).

**Where do I report bugs?**
In [GitHub Issues](https://github.com/bbelgg/rs-rearmed/issues). First check that the original game doesn't do the
same (under Rosetta, or on Windows for Learn & Play).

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

The recompiler the Mac and Learn & Play editions use: [docs/recompiler](docs/recompiler/README.md). How the two games
differ: [EDITIONS.md](docs/EDITIONS.md). How such a port is made, step by step: [FROM-SCRATCH.md](docs/FROM-SCRATCH.md).
Making a release: [docs/release](docs/release/README.md). Contributing: [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits

- [N64: Recompiled](https://github.com/N64Recomp/N64Recomp) and
  [XenonRecomp](https://github.com/hedge-dev/XenonRecomp), for the static-recompilation approach.
- [rs-mac-fixes](https://github.com/glebb/rs-mac-fixes) by glebb.
- [RSBypass](https://github.com/aik002/RSBypass) by aik002.
- [RSMods](https://github.com/Lovrom8/RSMods) by Lovrom8, for the menu entries that Enumerate and Exit Game do the job of.
- CaludeZ33, contributor to the multiplayer for up to four players.
- The Rocksmith modding community.
- [FFmpeg](https://ffmpeg.org/), for Bink 2 decoding.
- [Lua](https://www.lua.org/), [libpng](http://www.libpng.org/pub/png/libpng.html) and
  [libjpeg](https://www.ijg.org/).
- [Capstone](https://www.capstone-engine.org/), the disassembler used by the recompiler.

RS Re-ARMed's own code is MIT-licensed: see [LICENSE](LICENSE). Third-party components keep their own
licences: see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
