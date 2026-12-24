# Mac port: status and plan

What the Mac edition does today, what is open, and what may come next. Every detail, with how each item was
checked and the risks, is in [the full plan](details/PLAN.md). The other editions' plans:
[Learn & Play](../windows/PLAN.md), [Linux](../linux/PLAN.md). Earlier releases are on the
[Releases](https://github.com/bbelgg/rs-rearmed/releases) page.

## Status

The Mac edition is released.

| Area | State |
|---|---|
| The game | The whole game, as a native app, offline: songs, Score Attack, DLC and custom songs, Session Mode, lessons with their videos, the Guitarcade and the Tone Designer. |
| Speed | A song holds 60 fps at under half of one core, about a sixth less CPU than the original under Rosetta. |
| Rocksmith 1 songs | Songs from the first Rocksmith play, both the disc's and its DLC. A DLC song shows only if your account owns it. |
| Two players | Each player plays on their own input. |
| Three and four players | A beta (new in 1.24.0), on by default: Play a Song and Nonstop Play for up to four on one screen. |
| Inputs of the same name | Two identical interfaces can both be used: the second is listed as "NAME 2" (new in 1.24.0). |
| Guitar input | The Real Tone cable, the microphone and audio interfaces, every channel listed. Per-device channel and gain, and a calibration that can boost a quiet input. **Lower guitar latency** is a setting. |
| Sound output | Follows the system's default output. |
| Scrolling | Lists scroll with the trackpad and the mouse wheel. |
| Picture | Metal by default, OpenGL as the choice and the fallback. A window of any shape, full screen, Retina. MetalFX upscaling, anti-aliasing, sharpening, a render scale and a performance overlay. |
| Settings in the game | OPTIONS → ADV DISPLAY SETTINGS has thirteen picture settings. |
| Fixes in the game | Custom songs, no intro screens or Auto Save warning, fast loading of large song libraries, and no memory lost per song. |
| Small fixes | The tuner and calibration above 60 Hz, Skip Tuner in the Guitarcade, and scroll bars that drag from anywhere. |
| Installer | Builds the app without Rosetta, updates itself, and can keep the game files on another drive. It has Steam download the game if it isn't installed. |
| Mods | Loaded from the mods folder; one library serves the Mac and Learn & Play editions. Mods can serve files to the game and change its functions. rearmed-mods uses this to play 7-string and 8-string charts. |
| iPhone and iPad | Experimental, not released: the game plays on an iPad Air, by touch, with the Real Tone Cable. |

Each area in full: [Status](details/PLAN.md#status).

### Tested on

| Machine | What was run |
|---|---|
| M2 MacBook Air, its own Retina screen and a 75 Hz external display | all of the Mac edition's testing, except the rows below |
| M1 MacBook Air | the render scale, and the guitar input with an audio interface |
| iPad Air 11" (M4) | the iPhone and iPad app |

## Open issues

| Issue | State |
|---|---|
| With a community fast-load `cache.psarc`, a start can stay on the white loading screen | Fixed in 1.21.0, but the fix hasn't been seen working in the game yet. If it happens, quit and start again. |
| Learn a Song crashed on a song with more than five arrangements | Fixed in 1.21.0, but the fix hasn't run in the game yet. Page Up and Page Down don't scroll that list yet. |
| The game could crash now and then as a menu opened or closed | Fixed (not released). It was the original game's fault. The fix has run on a Mac. |
| The first play of a song stutters briefly on Metal | Known. Later plays are smooth. |
| Mods that draw with OpenGL show nothing on Metal | They need to draw through RS Re-ARMed's overlay. |
| An audio device unplugged and plugged back in while the game runs | Found in the code, not seen yet. A cable put back within a second may stay silent. An interface put back may play at the wrong level until the game sets its level again. A device that failed to open once, because another program held it, isn't tried again. |
| A device plugged in at the same moment as another device change | May not show until you plug or unplug something again. Found in the code. The original game does the same. |
| Mac and PC song archives | The game plays Mac archives only. RS Re-ARMed has no converter and won't get one. |

Not tried yet:

- **Install and update**: a recent release's installer from start to finish, and the installer updating itself to a
  real release.
- **Playing**: two players on two interfaces, a guitar above 60 Hz, and Rocksmith 1 DLC with an account that owns it.
- **Hardware**: full screen on a 16:10 or ultrawide screen, Macs other than the two above, 120 Hz ProMotion
  displays, and sleep and wake.

The full list, with the tuner's red peg and other details: [Open issues](details/PLAN.md#open-issues).

## Next work

Being looked into, with no promise of when:

- **Three and four players** (new in 1.24.0): what players report from the beta, such as which mixes of interfaces,
  cables and microphones work. Also Nonstop Play's favourites and tuning filter for players 3 and 4.
- **iPhone and iPad**: the iPhone, the iPad mini, a trackpad or mouse, and an audio interface plugged in while the
  game runs. Whether iOS becomes part of the releases is the maintainer's call.
- **More of RSMods' features** in RS Re-ARMed.
- **7-string charts**: the tuner on the low B, and a seven-row chord diagram.
- **An INPUT row for two players on the Multiplayer screen when Players is set to 2 (off)**. With Players at its
  default, the row is there (new in 1.24.0).
- **Playing the videos with the game's own video code**, as the arm64 Linux edition does, so the install has no FFmpeg
  to build.
- **Faster menus with a large song library**, as in Learn & Play. On Linux this game has the same fix (not released). The
  Mac's pauses aren't measured yet.
- **Less CPU** while playing.
- **Less audio delay** between the guitar and the sound.
- **Note and highway colours with the OpenGL renderer**: today a mod can change them with Metal only.
- **Measured runs** of more of the game, and a check for memory leaks over many songs.
- **One code base for both games**: the start-up, the window and the build are still written twice.

Each item, with what it would take: [Next work](details/PLAN.md#next-work).

## Decisions

- **The app is built on your Mac, from your own copy of the game.** Nothing of the game is shipped.
- **Offline by design.** The game never goes online.
- **Metal by default.** OpenGL stays as the choice and the automatic fallback.
- **One set of fixes for both games.** A fix made for one reaches the other.
- **No Rosetta and no Homebrew in the install.**
- **Your installed game and saves are only read.** RS Re-ARMed keeps its own copy.

Why: [Decisions](details/PLAN.md#decisions).
