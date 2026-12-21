# Installing the Linux port

RS Re-ARMed plays the Mac version of Rocksmith 2014 Remastered on a Linux PC. The installer gets the game from your
own Steam account and sets it up in your home folder. RS Re-ARMed itself contains none of the game. Every detail,
from each setting to building it yourself, is in [the full install guide](details/INSTALL.md).

## Requirements

- An x86-64 PC with a Linux desktop (Wayland or X11).
- Ubuntu 22.04 or newer, or another distribution with glibc 2.35 or newer.
- Steam, signed in with an account that owns **Rocksmith 2014 Edition - Remastered**. Steam sold the game as one
  app with a Windows and a Mac version. The installer has Steam download the Mac version and your DLC, so the game
  doesn't need to be installed in Steam.
- A Real Tone cable or an audio interface.
- Python 3, `openssl` and GTK 3 for Python. Most desktops have them. If one is missing, the installer tells you
  what to install.
- Free space for Steam's download (6.4 GB plus your DLC) and for RS Re-ARMed's copy of the game (about the same
  again). On btrfs or XFS the copy takes no extra space if Steam's folder is on the same file system as your home.

Rocksmith 2014 **Learn & Play** has no Mac version, so this edition can't play it yet. More on each requirement:
[Requirements](details/INSTALL.md#requirements).

## Install with the installer

Five steps.

### 1. Get the installer

Download `RS_Re-ARMed-<version>-x86_64.AppImage` from the
[latest release](https://github.com/bbelgg/rs-rearmed/releases/latest).

### 2. Open it

Make the AppImage executable, then double-click it in your file manager. To make it executable, right-click it, open
**Properties** and allow it to run as a program. Or run this in a terminal:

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

If the game is already downloaded, this takes a few minutes. Otherwise it takes as long as the download. You can use
the computer meanwhile. If the install is stopped, the next one carries on from where it was.

### 4. When it needs you

When the installer needs something from you, a box above the log says what, with a button for it. Do what it says,
and the installer carries on by itself.

![The installer asking you to sign in to Steam](../images/linux-installer-steam.png)

| The box says | What to do |
|---|---|
| **Install Steam** | Click **Get Steam**, install Steam, open it and sign in. |
| **Sign in to Steam** | Sign in with the account that owns the game. If Steam is in Offline Mode, open the Steam menu and choose **Go Online…**. |
| **This Steam account doesn't have the game** (or **the Mac game**) | Open the Steam menu, choose **Change Account…**, and sign in with the account that owns it. |
| **Steam is downloading the game**, **…your DLC** | Nothing: leave Steam open. |
| **The download has stopped moving**, **Steam couldn't download the game** | Check your internet connection and that Steam is signed in, then click **Try Again**. |
| **One step in Steam, please** | Rare: Steam didn't start the download by itself. The installer opens Steam's console and copies the command to the clipboard if it can. Click in the box at the bottom, paste or type the command the installer's box shows, and press Enter. |

Every box, and what each step does: [The steps](details/INSTALL.md#the-steps).

### 5. Play

When the box says **RS Re-ARMed is installed**, click **Play**. From then on, start **RS Re-ARMed** from your
applications menu. The menu entry starts its own copy of the AppImage, so you can delete the one you downloaded.

Use this menu entry, not one an AppImage manager (Gear Lever, AppImageLauncher) makes. Theirs opens the installer
each time.

At its first start the game copies in your Steam saves, if Steam has them, and plays on that copy. RS Re-ARMed never
writes Steam's saves, and progress made here isn't copied back.

## Playing

The game runs offline: no Steam, no Ubisoft login, no network.

- **An audio interface**: in the game, open Path/Input (Ctrl at the main menu) and choose DIRECT CONNECT. Then open
  Available Inputs and pick the input whose bar moves as you play.
- **Custom songs**: put their Mac versions (`*_m.psarc`) in `~/.local/share/rs-rearmed/game/dlc`. PC versions
  (`*_p.psarc`) don't load. The game finds new songs at its next start.
- **New DLC**: open the installer and click **Refresh Game Files**.
- **Full screen**: F11 or Alt+Enter ([Window modes](details/INSTALL.md#window-modes)).
- **Keys**: where the game says DELETE (for example to skip the tuner), press **Delete**, not Backspace
  ([Keys](details/INSTALL.md#keys)).
- **Less guitar delay**:
  1. In the game's Audio settings, set the audio engine setting to 1 and restart the game. Use 2 if the sound
     crackles. The game's default is 4.
  2. On PipeWire, put an audio interface on its **Pro Audio** profile in the desktop's sound settings.
  3. In Settings and switches, turn on **Lower guitar latency**.
  4. With a USB interface or the Real Tone cable, also turn on **Steady latency for USB audio**.

  Every step: [Audio latency](details/INSTALL.md#audio-latency).
- **Two players**: each player sets their input in their own profile (Path/Input, then DIRECT CONNECT and the input).
  Not yet tried on Linux ([Two players](details/INSTALL.md#two-players)).
- **On a Steam Deck**: see [its settings](details/INSTALL.md#on-a-steam-deck). To play from Game Mode, add RS Re-ARMed
  to Steam as a non-Steam game.

## Settings and switches

**Settings and switches…** in the installer sets the game's options: the built-in mods (custom songs, skipping the
intro screens and more), the sound and the picture. A change applies the next time the game starts. You don't need
to install again.

To open the installer again, right-click **RS Re-ARMed** in the applications menu and choose **Installer and
Settings**.

![The Settings and switches window, at its built-in mods; the sound and picture settings are further down](../images/linux-installer-settings.png)

Each setting, and its switch for a terminal: [Settings and switches](details/INSTALL.md#settings-and-switches).

## Update and uninstall

**Update**: when a newer version is out, the installer shows **Version … is available**. Download the new AppImage
and open it once. The applications menu then starts that version. Your saves and the game files are kept.

**Uninstall**:

1. If **Steady latency for USB audio** is on, turn it off in Settings and switches. Its rule applies to every USB
   audio device, even with the game gone.
2. To keep your progress, back up `~/.local/share/rs-rearmed/steam/`.
3. Delete `~/.local/share/rs-rearmed`, `~/.local/share/applications/rs-rearmed.desktop` and
   `~/.local/share/icons/hicolor/scalable/apps/rs-rearmed.svg`.

Steam's download of the Mac game stays in Steam's own folder. To get that space back:
[Update and uninstall](details/INSTALL.md#update-and-uninstall).

## Known issues

Why each happens, and what else to know: [Known issues](details/INSTALL.md#known-issues).

- **The same as on the Mac** ([Mac known issues](../mac/INSTALL.md#known-issues)):
  - No online features.
  - Progress made in RS Re-ARMed is not copied back to your Steam saves.
  - Only the one Steam Mac build of the game is supported.
  - The game lists 10 inputs at most.
  - A calibration stopped partway still counts as done.
  - Of two custom songs that share an arrangement ID or a song key, one may not be listed.
  - In Multiplayer, each player chooses their input through their own profile.
- **Tested on six PCs so far** ([the list](PLAN.md#tested-on)). Tell us how it runs on yours.
- **Only Mac song archives load** (`*_m.psarc`), 7-string charts included. PC versions of custom songs (`*_p.psarc`)
  don't load, and RS Re-ARMed has no converter.
- **Guitar lag on PulseAudio.** If your desktop runs PulseAudio instead of PipeWire, the guitar sometimes lags until
  you restart the game. Close the desktop's Sound settings window while you play. Turn off a Wi-Fi card that is on but
  not connected. If it still lags or crackles, use **Exclusive mode**. The `machine` command under
  [Troubleshooting](#troubleshooting) names your sound system.
- **Exclusive mode and some interfaces.** Interfaces that the sound server splits into one input per channel are read
  wrong in exclusive mode. Among them are Behringer's UMC202HD, 204HD and 404HD and MOTU's M2 and M4. Play them through
  PipeWire or PulseAudio instead. Predicted from the code; no one has hit it yet.
- **Sound server restarts.** If the sound server restarts while the game runs, the game has no sound until you
  restart it. Predicted from the code; no one has hit it yet.
- **Steam Deck.** Its PipeWire crashed once while the game ran. The cause isn't known yet. Tell us if it happens to
  you.
- **Setups not tried yet**, such as Steam as a Flatpak and a standalone JACK server: [the list](PLAN.md#open-issues).
- **The game copy is always in your home folder.** You can't move it to another drive yet.
- **No COLOR choice** in Adv Display Settings. It is Mac-only.
- **No network, even to this PC.** The game, and any program it or a mod starts, can't open a network connection,
  not even to this PC. Only local sockets work. So a sound server or display on another computer
  (`PULSE_SERVER=tcp:…`, `ssh -X`) doesn't work. Local ones do.
- **Mods need a Linux build** (`.so`). A Mac `.dylib` doesn't load. rearmed-mods has one from its 0.22.0, with every
  mod but Tone Host and Song Stems. RS Companion has no Linux build.

## Troubleshooting

The logs are in `~/.local/share/rs-rearmed/logs/`: `installer.log` from the installer and `last-run.log` from the
game. The installer's **Show Log File** opens the folder.

| Problem | What to do |
|---|---|
| Nothing happens when you open the AppImage | Make it executable ([step 2](#2-open-it)). If it still doesn't open, run it from a terminal to see why. For a message about FUSE, see [What the desktop will ask](details/INSTALL.md#what-the-desktop-will-ask). |
| A message that Python 3, GTK or `openssl` is missing | Install what it names with your distribution's package manager. |
| No guitar sound | In the game's settings, check INPUT: Real Tone cable, or DIRECT CONNECT for an audio interface. |
| The guitar crackles | Turn off, one at a time, the switches you turned on for less delay. Or set the game's audio engine setting one higher. Keep **Real-time audio thread** on (the default). |
| The guitar lags | See **Less guitar delay** under [Playing](#playing). On PulseAudio, see [Known issues](#known-issues). |
| Other programs have no sound while the game runs | **Exclusive mode** has the sound card: turn it off. |
| The sound stops for about 0.4 s, at most once every two minutes | A Wi-Fi card that is on but not connected causes this. Turn the Wi-Fi off, or connect it. |
| Anything else | Look up the message in [the full list](details/INSTALL.md#troubleshooting), or open an issue. |

When you [open an issue](https://github.com/bbelgg/rs-rearmed/issues), attach `installer.log` and `last-run.log`.
Also attach the output of this command. It lists your system, graphics driver, sound system and Steam's folders. It
changes nothing and names no Steam account.

```sh
./RS_Re-ARMed-*-x86_64.AppImage machine                      # the AppImage you downloaded, from its folder
~/.local/share/rs-rearmed/app/RS_Re-ARMed.AppImage machine   # or, once installed, RS Re-ARMed's own copy
```

## Build by hand

You can build the AppImage from git yourself, on x86-64 Linux. One script does it all:
[From git, in one step](details/INSTALL.md#from-git-in-one-step). Every build step: [Build by hand](details/INSTALL.md#build-by-hand).
