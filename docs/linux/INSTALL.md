# Installing the Linux port

The Linux edition runs the Steam macOS version of Rocksmith 2014 Remastered on an x86-64 Linux PC. The installer gets
the game from your own Steam account; RS Re-ARMed contains none of it. Every detail (each setting, the game files,
building it yourself) is in [the install guide in full](details/INSTALL.md).

## Requirements

- An x86-64 PC with a Linux desktop (Wayland or X11) and glibc 2.35 or newer: Ubuntu 22.04 or newer, or another
  distribution as recent.
- **Steam**, signed in with an account that owns **Rocksmith 2014 Edition - Remastered**. The installer has Steam
  download the game's Mac version and your DLC, so the game doesn't need to be installed in Steam.
- A Real Tone cable or an audio interface.
- Python 3, `openssl`, and GTK 3 for Python. Most desktops have them; the installer says if one is missing.
- Disk space: 6.4 GB for Steam's download plus your DLC, and as much again for RS Re-ARMed's copy (nothing extra on
  btrfs or XFS, when Steam's folder is on the same file system as your home folder).

Learn & Play needs a little more: [Learn & Play](#learn--play). More on each requirement:
[Requirements](details/INSTALL.md#requirements).

## Install with the installer

### 1. Get the installer

Download `RS_Re-ARMed-<version>-x86_64.AppImage` from the
[latest release](https://github.com/bbelgg/rs-rearmed/releases/latest). To build it from git instead:
[From git, in one step](details/INSTALL.md#from-git-in-one-step).

### 2. Open it

Make the AppImage executable, then double-click it. To make it executable, right-click it, open **Properties** and
allow it to run as a program, or run:

```sh
chmod +x RS_Re-ARMed-*-x86_64.AppImage
```

The **RS Re-ARMed Installer** window opens. Run it as yourself, not as root or with `sudo`.

![The installer's window as it opens](../images/linux-installer.png)

### 3. Click Install

Leave **Mac game folder** empty and click **Install**. The installer:

1. has Steam download the Mac game (the installer shows this download; Steam's window doesn't);
2. has Steam download each DLC your account owns;
3. makes RS Re-ARMed's copy of the game;
4. adds RS Re-ARMed to your applications menu.

This takes a few minutes if the game is already downloaded, otherwise as long as the download. If the install is
stopped, the next one carries on where it was.

### 4. When it needs you

When the installer needs something from you, a box above the log says what, with a button for it. Do what it says
and the installer carries on.

![The installer asking you to sign in to Steam](../images/linux-installer-steam.png)

| The box says | What to do |
|---|---|
| **Install Steam** | Click **Get Steam**, install Steam, open it and sign in. |
| **Sign in to Steam** | Sign in with the account that owns the game. If Steam is in Offline Mode, choose **Go Online…** in the Steam menu. |
| **This Steam account doesn't have the game** (or **the Mac game**) | In the Steam menu, choose **Change Account…** and sign in with the account that owns it. If the account has Learn & Play, see [Learn & Play](#learn--play). |
| **Steam is downloading the game**, **…your DLC** | Nothing: leave Steam open. |
| **The download has stopped moving**, **Steam couldn't download the game** | Check your internet connection and that Steam is signed in, then click **Try Again**. |
| **One step in Steam, please** | Rare. In Steam's console, which the installer opens, paste the command the box shows into the box at the bottom and press Enter. |

Every box, and what each step does: [The steps](details/INSTALL.md#the-steps).

### 5. Play

When the box says **RS Re-ARMed is installed**, click **Play**. After that, start **RS Re-ARMed** from your
applications menu. You can delete the AppImage you downloaded: the menu entry starts its own copy. Use this entry, not
one an AppImage manager (Gear Lever, AppImageLauncher) makes, which opens the installer each time.

At its first start the game copies your Steam saves, if there are any, and plays on that copy. Steam's saves are never
written, and progress made here isn't copied back.

## Settings and switches

**Settings and switches…** in the installer sets the game's options: the built-in mods (custom songs, skipping the
intro screens and more), the sound and the picture. A change applies at the game's next start, with nothing to
reinstall. To open the installer again, right-click **RS Re-ARMed** in the applications menu and choose **Installer
and Settings**.

![The Settings and switches window, at its built-in mods; the sound and picture settings are further down](../images/linux-installer-settings.png)

Each setting, and its switch for a terminal: [Settings and switches](details/INSTALL.md#settings-and-switches).

## Playing

The game runs offline: no Steam, no Ubisoft login, no network.

- **An audio interface**: in the game, open Path/Input (Ctrl at the main menu), choose DIRECT CONNECT, then Available
  Inputs, and pick the input whose bar moves as you play.
- **Custom songs**: put their Mac versions (`*_m.psarc`) in `~/.local/share/rs-rearmed/game/dlc`. PC versions
  (`*_p.psarc`) don't load. The game finds new ones at its next start.
- **New DLC**: open the installer and click **Refresh Game Files**.
- **Full screen**: F11 or Alt+Enter ([Window modes](details/INSTALL.md#window-modes)).
- **Keys**: where the game says DELETE (for example to skip the tuner), press **Delete**, not Backspace
  ([Keys](details/INSTALL.md#keys)).
- **Less guitar delay**:
  - in the game's Audio settings, set the audio engine setting to 1 and restart the game (2 if the sound crackles;
    the default is 4);
  - on PipeWire, put an audio interface on its **Pro Audio** profile in the desktop's sound settings;
  - in Settings and switches, turn on **Lower guitar latency**, and with a USB interface or the Real Tone cable,
    **Steady latency for USB audio**.

  Every step: [Audio latency](details/INSTALL.md#audio-latency).
- **On a Steam Deck**: see [On a Steam Deck](details/INSTALL.md#on-a-steam-deck). To play from Game Mode, add
  RS Re-ARMed to Steam as a non-Steam game.

## Learn & Play

*Not released yet.*

The installer can also set up **Rocksmith 2014 Learn & Play**, the Windows-only edition. It builds the game on your
PC. You need, besides the [requirements](#requirements):

- Steam signed in with an account that owns **Learn & Play**.
- **clang** or **gcc**, from your distribution's packages. clang is better: it needs less memory.
- 5.5 GB for Steam's download, as much again for RS Re-ARMed's copy (nothing extra on btrfs or XFS), and 2 GB for the
  build.
- Time: the first build takes about 40 minutes on a 6-core PC with gcc.

To install it:

1. In the installer, choose **Game: Learn & Play**.
2. Click **Install**. Steam downloads the game and your DLC, and the installer builds it. When it needs you, a box
   says so, as in [step 4](#4-when-it-needs-you).
3. Start **RS Re-ARMed Learn & Play** from your applications menu.

- **Settings**: choose **Game: Learn & Play**, then **Settings and switches…**.
- **Custom songs**: their PC versions (`*_p.psarc`), in `~/.local/share/rs-rearmed/learn-play/game/dlc`.
- **Your profile**: Learn & Play plays as the Steam account that owns it. If your profile is on another account, open
  **Advanced** on its settings page and set **Steam account** to that account's number (its folder name in
  `Steam/userdata/`).

Every detail: [Learn & Play](details/INSTALL.md#learn--play).

## Update and uninstall

- **Update**: when the installer shows **Version … is available**, download the new AppImage from the
  [latest release](https://github.com/bbelgg/rs-rearmed/releases/latest), make it executable ([step 2](#2-open-it))
  and open it once. That is the whole update: the applications menu now starts the new version, nothing is downloaded
  or rebuilt, and your saves, settings and game files are kept.
- **Learn & Play** (not released): its first start after an update takes a few seconds longer. Now and then a release
  needs Learn & Play built again: its release notes say so, and Learn & Play's first start tells you; until then it
  starts as before. To build it, choose **Game: Learn & Play** and click **Install Again**. The game isn't downloaded
  again.
- **Uninstall**:
  1. If **Steady latency for USB audio** is on, turn it off in Settings and switches. Its rule applies to every USB
     audio device, even with the game gone.
  2. To keep your progress, back up `~/.local/share/rs-rearmed/steam/` (Learn & Play's: `learn-play/steam/` in that
     folder).
  3. Delete `~/.local/share/rs-rearmed`, `~/.local/share/applications/rs-rearmed.desktop` and
     `~/.local/share/icons/hicolor/scalable/apps/rs-rearmed.svg`; with Learn & Play, also
     `~/.local/share/applications/rs-rearmed-learn-play.desktop`.

  Steam's download of the game stays in Steam's folder: [where it is](details/INSTALL.md#update-and-uninstall).

## Known issues

- As in the [Mac edition](../mac/INSTALL.md#known-issues):
  - no online features;
  - progress isn't copied back to your Steam saves;
  - only the one Steam macOS build of the game is supported;
  - the game lists 10 inputs at most;
  - a calibration stopped partway counts as done;
  - of two custom songs that share an arrangement ID or song key, one may not be listed;
  - in Multiplayer, each player chooses their input through their own profile.
- The Linux edition is new: it has been played on [six PCs](PLAN.md#tested-on).
- Only Mac song archives (`*_m.psarc`) load, 7-string charts included. Custom songs in their PC versions
  (`*_p.psarc`) don't, and RS Re-ARMed has no converter ([How the game finds DLC](details/INSTALL.md#how-the-game-finds-dlc)).
- The Steam Deck's PipeWire crashed once while the game ran; not understood yet.
- On a desktop that runs PulseAudio itself (not PipeWire), the guitar can lag in some runs until the game is
  restarted. Close the desktop's Sound settings window while you play, and turn off a Wi-Fi card that isn't
  connected. If it still lags or crackles, use **Exclusive mode** ([Open issues](PLAN.md#open-issues)).
- In exclusive mode, an interface that the sound server splits into one input per channel (Behringer's UMC202HD,
  204HD and 404HD, MOTU's M2 and M4, and others) is read wrong. Play it through PipeWire or PulseAudio instead. Found
  in the code; not yet seen.
- If the sound server restarts while the game runs, the game has no sound until you restart it. Found in the code;
  not yet seen.
- Not tried yet: Steam as a Flatpak, a standalone JACK server, and [more](PLAN.md#open-issues).
- RS Re-ARMed's copy of the game is always in its own folder: the Mac's **Game files** choice, which keeps it on the
  game's drive, isn't available yet ([Game files](details/INSTALL.md#game-files)).
- There is no COLOR setting in Adv Display Settings: it belongs to the Mac's Metal renderer.
- The game, and any program it or a mod starts, can open no network connection, even to this PC. A sound server or
  display over the network (`PULSE_SERVER=tcp:…`, or `ssh -X`) doesn't work with the game; the usual local ones do.
- Learn & Play (not released):
  - it crashes as you quit it (not looked into yet);
  - during setup, Steam's window comes to the front for each DLC it downloads;
  - it has no anti-aliasing, and no **Latency buffer**, **Lower PipeWire's minimum buffer while playing** or
    **Wi-Fi power saving off while playing** yet.
- Mods need a Linux build (`.so`); a Mac `.dylib` doesn't load. rearmed-mods has one from 0.22.0, with every mod but
  Tone Host and Song Stems. RS Companion has none.

## Troubleshooting

The logs are in `~/.local/share/rs-rearmed/logs/`: `installer.log` from the installer and `last-run.log` from the
game (Learn & Play's are in `learn-play/logs/`). The installer's **Show Log File** opens the folder.

| Problem | What to do |
|---|---|
| Nothing happens when you open the AppImage | Make it executable ([step 2](#2-open-it)). If it still doesn't open, run it from a terminal to see why; for a message about FUSE, see [What the desktop will ask](details/INSTALL.md#what-the-desktop-will-ask). |
| A message that Python 3, GTK or `openssl` is missing | Install what it names with your distribution's package manager. |
| No guitar sound | In the game's settings, check INPUT: Real Tone cable, or DIRECT CONNECT for an audio interface. |
| The guitar crackles | Turn off, one at a time, the switches you turned on for less delay, or set the game's audio engine setting one higher. Keep **Real-time audio thread** on. |
| The guitar lags | See **Less guitar delay** under [Playing](#playing), and, with PulseAudio itself, [Known issues](#known-issues). |
| Other programs have no sound while the game runs | **Exclusive mode** has the sound card: turn it off. |
| The sound stops for about 0.4 s, at most every two minutes | A Wi-Fi card that is on but not connected: turn the Wi-Fi off, or connect it. |
| Anything else | Look up the message in [the full list](details/INSTALL.md#troubleshooting), or open an issue. |

When you [open an issue](https://github.com/bbelgg/rs-rearmed/issues), attach `installer.log` and `last-run.log`, and
the output of this command. It lists your system, graphics driver, sound system and Steam's folders, changes nothing
and names no Steam account.

```sh
./RS_Re-ARMed-*-x86_64.AppImage machine                      # the AppImage you downloaded, from its folder
~/.local/share/rs-rearmed/app/RS_Re-ARMed.AppImage machine   # or, once installed, RS Re-ARMed's own copy
```
