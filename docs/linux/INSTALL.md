# Installing the Linux port

RS Re-ARMed runs Rocksmith 2014 on Linux: the Mac version of Rocksmith 2014 Remastered, or
[Learn & Play](#learn--play). The installer gets the game from your own Steam account; RS Re-ARMed contains none of it.
Every detail is in [the install guide in full](details/INSTALL.md).

## Requirements

- An x86-64 PC with a Linux desktop (Wayland or X11) and glibc 2.35 or newer: Ubuntu 22.04 or newer, or another
  distribution as recent. An arm64 PC works too, as a beta: [arm64 (beta)](#arm64-beta).
- **Steam**, signed in with an account that owns **Rocksmith 2014 Edition - Remastered**. On Steam it is one
  game with a Windows and a Mac version. The installer has Steam download the Mac one and your DLC, so the game doesn't
  need to be installed in Steam.
- A Real Tone cable or an audio interface.
- Python 3, `openssl`, and GTK 3 for Python. Most desktops have them; the installer says if one is missing.
- Disk space: 6.4 GB for Steam's download, plus your DLC. RS Re-ARMed's own copy takes as much again. On btrfs or XFS
  it takes nothing extra, if Steam is on the same disk as your home folder.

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
chmod +x RS_Re-ARMed-*.AppImage
```

The **RS Re-ARMed Installer** window opens. Run it as yourself, not as root or with `sudo`.

![The installer's window as it opens](../images/linux-installer.png)

### 3. Click Install

Leave **Game** at **Rocksmith 2014 for Mac** and **Mac game folder** empty, then click **Install**. For Learn & Play,
see [Learn & Play](#learn--play). The installer:

1. has Steam download the Mac game (the installer shows this download; Steam's window doesn't);
2. has Steam download each DLC your account owns;
3. makes RS Re-ARMed's copy of the game;
4. adds RS Re-ARMed to your applications menu.

This takes a few minutes if the game is already downloaded, otherwise as long as the download. If the install is
stopped, the next one carries on where it was.

To use a copy of the Mac game you already have, choose its folder under **Mac game folder**. Your DLC isn't downloaded
then.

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

- **An audio interface**: in the game, open Path/Input (Ctrl at the main menu) and choose DIRECT CONNECT. Open Available
  Inputs and pick the input whose bar moves as you play.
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
PC. You need the same PC, Python, `openssl`, GTK and audio input as [above](#requirements), but not Rocksmith 2014
Remastered. Instead:

- Steam signed in with an account that owns **Learn & Play**.
- **clang** or **gcc**. Install one first. On Ubuntu or Linux Mint: `sudo apt install build-essential`. clang needs
  less memory.
- Disk space: 5.5 GB for Steam's download plus your DLC, as much again for the copy ([as above](#requirements)), and
  2 GB for the build.
- Time: the first build takes about 40 minutes on a 6-core PC with gcc.

To install it:

1. In the installer, set **Game** to **Learn & Play**.
2. Click **Install**. Steam downloads the game and your DLC, and the installer builds it. When it needs you, a box
   says so, as in [step 4](#4-when-it-needs-you).
3. Start **RS Re-ARMed Learn & Play** from your applications menu.

- **Settings**: choose **Game: Learn & Play**, then **Settings and switches…**.
- **Sound**: Learn & Play takes the sound card for itself, so other programs are silent while it runs. To change that,
  set **Exclusive mode** to **Off** in its settings.
- **Custom songs**: their PC versions (`*_p.psarc`), in `~/.local/share/rs-rearmed/learn-play/game/dlc`.
- **Your profile**: Learn & Play plays as the Steam account that owns it. If your profile is on another account, open
  **Advanced** in its settings. Set **Steam account** to that account's folder number in `Steam/userdata/`.

Every detail: [Learn & Play](details/INSTALL.md#learn--play).

## arm64 (beta)

*Not released yet.*

On an arm64 PC, RS Re-ARMed can set up either game. It builds the game on your PC. This is a beta:

| | M1 MacBook Air, Fedora Asahi Remix | Raspberry Pi 5 |
|---|---|---|
| **Rocksmith 2014 for Mac** | Plays smoothly. The build takes about 20 minutes. | Not tried. Expect the build to take hours. |
| **Learn & Play** | Plays. | Plays, at a lower resolution. The setup takes about 4 hours. |

You need:

- A Steam account that owns the game you want.
- A 64-bit Linux with glibc 2.34 or newer. On a Raspberry Pi: the 64-bit Raspberry Pi OS, version 12 (Bookworm) or
  newer.
- The Python, `openssl`, GTK and audio input of [Requirements](#requirements).
- clang or gcc. On Raspberry Pi OS: `sudo apt install build-essential`. On Fedora: `sudo dnf install gcc`.
- Free space:
  - the Mac game: 6.4 GB for the download plus your DLC, as much again for RS Re-ARMed's copy, and 1.5 GB for the build;
  - Learn & Play: 5.5 GB plus your DLC, as much again, and 2 GB.
- Steam. Install it before you open the installer. On Raspberry Pi OS, install Steam's snap:
  1. On a Raspberry Pi 5, run `sudo nano /boot/firmware/config.txt`, add the line `kernel=kernel8.img` at the end, and
     save. Steam doesn't run there without it.
  2. Run `sudo apt install snapd` and restart.
  3. Run `sudo snap install steam`, open Steam and sign in.

  On Fedora Asahi Remix, downloading through Steam hasn't been tried. If it doesn't work, copy the game's folder from
  another computer: from a Mac for the Mac game, from a Windows PC for Learn & Play. Choose it under **Mac game folder**
  or **Windows game folder**. Your DLC isn't downloaded then.

To install it:

1. Download `RS_Re-ARMed-<version>-aarch64.AppImage` from the
   [latest release](https://github.com/bbelgg/rs-rearmed/releases/latest), make it executable and open it, as in
   [step 2](#2-open-it).
2. Set **Game** to **Rocksmith 2014 for Mac** or **Learn & Play**, whichever you own, and click **Install**. To
   stop the build, click **Close**, then **Stop and Close**. The next install goes on from there.
3. Start **RS Re-ARMed** or **RS Re-ARMed Learn & Play** from your applications menu.

On a Raspberry Pi 5, choose a lower resolution in the game's Visual Settings. At 1920x1080 a song in Learn & Play plays
at about 19 frames a second.

If something goes wrong, see [Troubleshooting](#troubleshooting), and say in your issue which arm64 PC you have. Every
detail: [arm64 (beta)](details/INSTALL.md#arm64-beta).

## Update and uninstall

- **Update**: when the installer shows **Version … is available**, download the new AppImage from the
  [latest release](https://github.com/bbelgg/rs-rearmed/releases/latest), make it executable ([step 2](#2-open-it))
  and open it once. Your saves, settings and game files are kept.
- **Learn & Play**, and the Mac game on arm64 (not released): the first start after an update takes a few seconds
  longer. If a message says the game has to be built again, open the installer, choose the game under **Game**, and
  click **Install Again**. Until then the version you had still starts.
- **Uninstall**:
  1. If **Steady latency for USB audio** is on, turn it off in Settings and switches. Its rule applies to every USB
     audio device, even with the game gone.
  2. To keep your progress, back up `~/.local/share/rs-rearmed/steam/` (Learn & Play's: `learn-play/steam/` in that
     folder).
  3. Delete RS Re-ARMed's folder and its menu entries. In a terminal:

     ```sh
     rm -rf ~/.local/share/rs-rearmed ~/.local/share/applications/rs-rearmed.desktop \
       ~/.local/share/applications/rs-rearmed-learn-play.desktop \
       ~/.local/share/icons/hicolor/scalable/apps/rs-rearmed.svg
     ```

  To remove only Learn & Play, delete `~/.local/share/rs-rearmed/learn-play` and its menu entry,
  `~/.local/share/applications/rs-rearmed-learn-play.desktop`.

  Steam's download of the game stays in Steam's folder: [where it is](details/INSTALL.md#update-and-uninstall).

## Known issues

- As in the [Mac edition](../mac/INSTALL.md#known-issues):
  - no online features;
  - progress isn't copied back to your Steam saves;
  - only one Steam version of each game is supported;
  - the game lists 10 inputs at most;
  - a calibration stopped partway counts as done;
  - of two custom songs that share an arrangement ID or song key, one may not be listed;
  - [three and four players](details/INSTALL.md#three-and-four-players) are a beta, on by default. To turn it off, set
    **Players** to **2 (off)** in **Settings and switches**.
- The Linux edition is new: it has been played on [eight PCs](PLAN.md#tested-on), two of them arm64.
- The Mac game loads only Mac custom songs (`*_m.psarc`), 7-string charts included. Learn & Play loads only PC ones
  (`*_p.psarc`). RS Re-ARMed has no converter ([How the game finds DLC](details/INSTALL.md#how-the-game-finds-dlc)).
- The Steam Deck's PipeWire crashed once while the game ran; not understood yet.
- On a desktop that runs PulseAudio itself (not PipeWire), the guitar can lag in some runs until the game is
  restarted. Close the desktop's Sound settings window while you play, and turn off a Wi-Fi card that isn't
  connected. If it still lags or crackles, use **Exclusive mode** ([Open issues](PLAN.md#open-issues)).
- In exclusive mode, some interfaces may be read wrong: Behringer UMC202HD, 204HD and 404HD, MOTU M2 and M4, and
  others. Turn **Exclusive mode** off for them. Learn & Play has it on by default.
- If the sound server restarts while the game runs, start the game again to get its sound back.
- Not tried yet: playing to a microphone, Steam as a Flatpak, a standalone JACK server, and
  [more](PLAN.md#open-issues).
- You can't choose where the game files are kept: they are always in RS Re-ARMed's own folder
  ([Game files](details/INSTALL.md#game-files)).
- There is no COLOR setting in Adv Display Settings: it belongs to the Mac's Metal renderer.
- The game, and any program it or a mod starts, can open no network connection, even to this PC. A sound server or
  display over the network (`PULSE_SERVER=tcp:…`, or `ssh -X`) doesn't work with the game; the usual local ones do.
- Learn & Play (not released):
  - during setup, Steam's window comes to the front once for each DLC;
  - it hasn't been tried on a Steam Deck.
- arm64 (beta):
  - the only arm64 PCs tried are an M1 MacBook Air (both games) and a Raspberry Pi 5 (Learn & Play);
  - downloading the Mac game through Steam hasn't been tried on arm64.
- Mods need a Linux build (`.so`); a Mac `.dylib` doesn't load. Put them in `~/.local/share/rs-rearmed/mods/`; for Learn
  & Play, in `learn-play/mods/` in the same place.
  - For x86-64, rearmed-mods has one from 0.22.0, without ToneHost and Song Stems.
  - For arm64 none is released yet.
  - RS Companion has no Linux build.
- rearmed-mods 0.22.0 and older don't work well with three and four players. In the Mac game, Custom Tunings and Default
  Tones stop working. In Learn & Play, players 3 and 4 miss their menus while either is on. Update rearmed-mods, or set
  **Players** to **2 (off)**.
- rearmed-mods' settings app doesn't work with Learn & Play on Linux.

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
| Other programs have no sound while the game runs | **Exclusive mode** has the sound card: turn it off. Learn & Play has it on by default. |
| The sound stops for about 0.4 s, at most every two minutes | A Wi-Fi card that is on but not connected: turn the Wi-Fi off, or connect it. |
| Anything else | Look up the message in [the full list](details/INSTALL.md#troubleshooting), or open an issue. |

When you [open an issue](https://github.com/bbelgg/rs-rearmed/issues), attach `installer.log` and `last-run.log`, and
the output of this command. It lists your system, graphics driver, sound system and Steam's folders, changes nothing
and names no Steam account.

```sh
./RS_Re-ARMed-*.AppImage machine                             # the AppImage you downloaded, from its folder
~/.local/share/rs-rearmed/app/RS_Re-ARMed.AppImage machine   # or, once installed, RS Re-ARMed's own copy
```
