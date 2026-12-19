# Installing the Linux port

The Linux edition runs the Steam macOS version of Rocksmith 2014 Remastered on an x86-64 PC with
Linux. Its installer gets the game from your own Steam account and sets it up in your home folder; RS Re-ARMed itself
contains none of the game. This page takes you through the install. Every detail (each setting, the game files,
building it yourself, the machines it has been played on) is in [the install guide in full](details/INSTALL.md).

## Requirements

- An x86-64 PC with a Linux desktop (Wayland or X11): Ubuntu 22.04 or newer, or another distribution with glibc 2.35
  or newer.
- **Steam**, signed in with an account that owns **Rocksmith 2014 Edition - Remastered**. Steam used to sell it as one
  app with a Windows and a Mac version: the installer has Steam download the Mac one and your DLC, so the game doesn't
  have to be installed in Steam.
- A Real Tone cable or an audio interface.
- Python 3, `openssl`, and GTK 3 for Python for the installer's window. Most desktops have all three; the installer
  says what to install if one is missing.
- Room for Steam's download (6.4 GB and your DLC) and for RS Re-ARMed's copy of the game (about as much again;
  none extra on btrfs or XFS when Steam's folder is on the same file system as your home folder).

For **Learn & Play**, see [Learn & Play](#learn--play). More on each requirement:
[Requirements](details/INSTALL.md#requirements).

## Install with the installer

### 1. Get the installer

Download `RS_Re-ARMed-<version>-x86_64.AppImage` from the
[latest release](https://github.com/bbelgg/rs-rearmed/releases/latest).

Or build the AppImage from git:
[From git, in one step](details/INSTALL.md#from-git-in-one-step).

### 2. Open it

Make the AppImage executable, then double-click it in your file manager. To make it executable, right-click it, open
**Properties** and allow it to run as a program, or run this in a terminal:

```sh
chmod +x RS_Re-ARMed-*-x86_64.AppImage
```

The **RS Re-ARMed Installer** window opens. Run it as yourself, not as root or with `sudo`.

![The installer's window as it opens](../images/linux-installer.png)

### 3. Click Install

Leave **Mac game folder** empty and click **Install**. The installer then:

1. has Steam download the Mac game. Steam's own window doesn't show this download; the installer does.
2. has Steam download each DLC your account owns.
3. makes RS Re-ARMed's copy of the game.
4. adds RS Re-ARMed to your applications menu.

With the game already downloaded this takes a few minutes; otherwise, as long as the download takes. You can use the
computer meanwhile. If the install is stopped, the next one carries on from where it was.

### 4. When it needs you

Whenever the installer needs something from you, a box above the log says what, with a button for it. Do what it
says and the installer carries on by itself.

![The installer asking you to sign in to Steam](../images/linux-installer-steam.png)

| The box says | What to do |
|---|---|
| **Install Steam** | Click **Get Steam**, install Steam, open it and sign in. |
| **Sign in to Steam** | Sign in with the account that owns the game. If Steam is in Offline Mode, open the Steam menu and choose **Go Online…**. |
| **This Steam account doesn't have the game** (or **the Mac game**) | Open the Steam menu, choose **Change Account…**, and sign in with the account that owns it. If the account has Learn & Play, see [Learn & Play](#learn--play). |
| **Steam is downloading the game**, **…your DLC** | Nothing: leave Steam open. |
| **The download has stopped moving**, **Steam couldn't download the game** | Check your internet connection and that Steam is signed in, then click **Try Again**. |
| **One step in Steam, please** | Rare: Steam didn't start the download by itself. In Steam's console, which the installer opens, click in the box at the bottom, paste or type the command the installer's box shows, and press Enter. |

Every box, and what each step does: [The steps](details/INSTALL.md#the-steps).

### 5. Play

When the install is done, the box says **RS Re-ARMed is installed**: click **Play**. From then on, start
**RS Re-ARMed** from your applications menu. The menu entry starts its own copy of the AppImage, so you can delete
the one you downloaded. Use this entry rather than one an AppImage manager (Gear Lever, AppImageLauncher) makes,
which opens the installer each time.

At its first start the game copies in your Steam saves, if Steam has them, and plays on that copy: RS Re-ARMed never
writes Steam's saves, and progress made here isn't copied back.

## Settings and switches

**Settings and switches…** in the installer sets the game's options: the built-in mods (custom songs, skipping the
intro screens and more), the sound and the picture. A change takes effect the next time the game starts, with
nothing to reinstall. To open the installer again, right-click **RS Re-ARMed** in the applications menu and choose
**Installer and Settings**.

![The Settings and switches window, at its built-in mods; the sound and picture settings are further down](../images/linux-installer-settings.png)

Each setting, and its switch for a terminal: [Settings and switches](details/INSTALL.md#settings-and-switches).

## Playing

The game runs offline: no Steam, no Ubisoft login, no network.

- **An audio interface**: in the game, open Path/Input (Ctrl at the main menu), choose DIRECT CONNECT, then
  Available Inputs, and pick the input whose bar moves as you play.
- **Custom songs**: put their Mac versions (`*_m.psarc`) in `~/.local/share/rs-rearmed/game/dlc`. PC versions
  (`*_p.psarc`) don't load.
- **New DLC**: open the installer and click **Refresh Game Files**. Custom songs you put in `game/dlc` need no
  refresh: the game finds them at its next start.
- **Full screen**: F11 or Alt+Enter ([Window modes](details/INSTALL.md#window-modes)).
- **Keys**: where the game says DELETE (for example to skip the tuner), press **Delete**, not Backspace
  ([Keys](details/INSTALL.md#keys)).
- **Less guitar delay**: in the game's Audio settings, set the audio engine setting to 1 and restart the game (2 if
  the sound crackles; the game's default is 4). On PipeWire, put an audio interface on its **Pro Audio** profile in
  the desktop's sound settings, and in Settings and switches turn on **Lower guitar latency** and, with a USB
  interface or the Real Tone cable, **Steady latency for USB audio**. Every step:
  [Audio latency](details/INSTALL.md#audio-latency).
- **On a Steam Deck**: its settings are under [On a Steam Deck](details/INSTALL.md#on-a-steam-deck). To play from
  Game Mode, add RS Re-ARMed to Steam as a non-Steam game.

## Learn & Play

*Not released yet.*

The installer can also set up **Rocksmith 2014 Learn & Play**, the edition Steam sells for Windows only. It builds the
Windows game for your PC, as the Mac's Learn & Play edition does.

You need, besides the [requirements](#requirements) above:

- Steam signed in with an account that owns **Learn & Play**.
- **clang** or **gcc**, from your distribution's packages. clang is preferred: it needs less memory.
- About 6 GB for Steam's download, as much again for RS Re-ARMed's copy (none extra on btrfs or XFS), and 2 GB for
  the build.
- Time for the first build: about 40 minutes with gcc on the Bazzite PC.

To install, choose **Game: Learn & Play** in the installer and click **Install**. The installer has Steam download
the game and your DLC, gets the Microsoft libraries the game needs, builds the game, and adds **RS Re-ARMed Learn &
Play** to the applications menu. When it needs you, it asks as for the Mac game ([step 4](#4-when-it-needs-you)).

- **Settings**: choose **Game: Learn & Play**, then **Settings and switches…**. It has a page of its own.
- **Custom songs**: the PC versions (`*_p.psarc`), in `~/.local/share/rs-rearmed/learn-play/game/dlc`.
- **Your profile**: Learn & Play plays as the Steam account that owns it. If your profile is on another account, set
  **Steam account** on its settings page to that account's number (its folder name in `Steam/userdata/`).

Every detail: [Learn & Play](details/INSTALL.md#learn--play).

## Update and uninstall

- **Update**: when a newer version is out, the installer shows **Version … is available**. Download the new AppImage
  and open it once: the applications menu then starts that version. Nothing else is downloaded or rebuilt, and your
  saves, settings and game files are kept.
- **Learn & Play** (not released): after an update, its first start links it for the new version, in a few seconds.
  A release that changes how the game is translated needs a new build: until you make it, Learn & Play starts as the
  version before. To build it, choose **Game: Learn & Play** in the installer and click **Install Again**. The game
  files are kept, so only the build runs.
- **Uninstall**:
  1. If **Steady latency for USB audio** is on, turn it off in Settings and switches: its rule applies to every USB
     audio device, even with the game gone.
  2. To keep your progress, back up `~/.local/share/rs-rearmed/steam/`.
  3. Delete `~/.local/share/rs-rearmed`, `~/.local/share/applications/rs-rearmed.desktop` and
     `~/.local/share/icons/hicolor/scalable/apps/rs-rearmed.svg`, and for Learn & Play
     `~/.local/share/applications/rs-rearmed-learn-play.desktop`.

  Steam's download of the Mac game stays in Steam's own folder: [where it is](details/INSTALL.md#update-and-uninstall).

## Known issues

- As in the [Mac edition](../mac/INSTALL.md#known-issues):
  - no online features;
  - progress made in RS Re-ARMed is not copied back to your Steam saves;
  - only the one Steam macOS build of the game is supported;
  - the game lists 10 inputs at most;
  - a calibration stopped partway still counts as done;
  - of two custom songs that share an arrangement ID or a song key, one may not be listed (on Linux, which one can
    differ from the Mac, as it follows the order of the files in `game/dlc`, which depends on the file system);
  - in Multiplayer, each player chooses their input through their own profile.
- The Linux edition is new: it has been played on [six machines](PLAN.md#tested-on).
- Only Mac song archives (`*_m.psarc`) load, 7-string charts included. Official DLC comes in its Mac version; custom
  songs in their PC versions (`*_p.psarc`) don't load, and RS Re-ARMed has no converter
  ([How the game finds DLC](details/INSTALL.md#how-the-game-finds-dlc)).
- The Steam Deck's PipeWire daemon crashed once while the game ran; not understood yet.
- On a desktop that runs PulseAudio itself (not PipeWire's PulseAudio service), the guitar can lag: in some runs its
  sound waits 12 to 21 ms before the game reads it, instead of 3 to 9, until the game is restarted. Close the
  desktop's Sound settings window while you play (its level meter records from the guitar's input, and PulseAudio
  then resamples it), and turn off a Wi-Fi card that is on but not connected ([Troubleshooting](#troubleshooting)).
  If the guitar still lags or crackles, use **Exclusive mode**, which bypasses PulseAudio. In full:
  [Open issues](details/PLAN.md#open-issues).
- In exclusive mode, an interface that the sound server splits into one input per channel (the default profile of
  Behringer's UMC202HD, 204HD and 404HD, MOTU's M2 and M4, and others) is read wrong: a mono input hears the device's
  channels averaged, and a stereo pair of that device is refused. Play it through PipeWire or PulseAudio instead.
  Found by reading the code; not yet seen ([PLAN.md](PLAN.md#open-issues)).
- A sound server restarted while the game runs leaves the game without sound until the game is started again. Found
  by reading the code; not yet seen.
- Some setups haven't been tried yet, such as Steam as a Flatpak and a standalone JACK server:
  [the list](PLAN.md#open-issues).
- RS Re-ARMed keeps its copy of the game in its own folder: keeping the copy on the game's drive, as the Mac's
  **Game files** choice does, isn't available yet ([Game files](details/INSTALL.md#game-files)).
- The Mac's colour choice (COLOR in Adv Display Settings) belongs to its Metal renderer, which Linux doesn't have.
- The game, and any program it or a mod starts, can open no network connection, even to this PC: only local
  sockets. A sound server or display reached over the network (`PULSE_SERVER=tcp:…`, or `DISPLAY=localhost:10.0`
  from `ssh -X`) doesn't work with the game; the usual local ones do.
- Learn & Play (not released):
  - it crashes as you quit it; not looked into yet;
  - while it is set up, Steam's window comes to the front for each DLC it downloads;
  - it has no anti-aliasing, and not yet the Mac game's switches for PipeWire's minimum buffer, Wi-Fi power saving
    and the latency buffer;
  - it plays as the Steam account that owns it ([your profile](#learn--play)).
- Mods need a Linux build (`.so`); a Mac `.dylib` doesn't load. rearmed-mods has one from its 0.22.0, with
  every mod but Tone Host, whose helper is a Mac program, and Song Stems, a Mac feature for now.
  RS Companion has no Linux build.

## Troubleshooting

The logs are in `~/.local/share/rs-rearmed/logs/`: `installer.log` from the installer and `last-run.log` from the
game. The installer's **Show Log File** opens the folder.

| Problem | What to do |
|---|---|
| Nothing happens when you open the AppImage | Make it executable ([step 2](#2-open-it)). If it still doesn't open, run it from a terminal to see why; for a message about FUSE, see [What the desktop will ask](details/INSTALL.md#what-the-desktop-will-ask). |
| A message that Python 3, GTK or `openssl` is missing | Install what it names with your distribution's package manager. |
| No guitar sound | In the game's settings, check INPUT: Real Tone cable, or DIRECT CONNECT for an audio interface. |
| The guitar crackles or lags | Crackles: turn off, one at a time, the switches you turned on for less delay, or set the game's audio engine setting one higher. Lags: see **Less guitar delay** under [Playing](#playing). Keep **Real-time audio thread** on (the default). Through PulseAudio itself, see [Known issues](#known-issues). |
| Other programs have no sound while the game runs | **Exclusive mode** has the sound card: turn it off. |
| The sound stops for about 0.4 s, at most once every two minutes | A Wi-Fi card that is on but not connected: turn the Wi-Fi off, or connect it. |
| Anything else | Look up the message in [the full list](details/INSTALL.md#troubleshooting), or open an issue. |

When you [open an issue](https://github.com/bbelgg/rs-rearmed/issues), attach `installer.log` and `last-run.log`, and
the output of this command, which lists your system, graphics driver, sound system and Steam's folders. It changes
nothing and names no Steam account.

```sh
./RS_Re-ARMed-*-x86_64.AppImage machine                      # the AppImage you downloaded, from its folder
~/.local/share/rs-rearmed/app/RS_Re-ARMed.AppImage machine   # or, once installed, RS Re-ARMed's own copy
```
