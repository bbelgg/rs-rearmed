# Installing the Linux port

RS Re-ARMed plays Rocksmith 2014 on Linux: the Mac version of Rocksmith 2014 Remastered, or
[Learn & Play](#learn--play). The installer gets the game from your own Steam account. RS Re-ARMed itself contains none
of it. Every detail, from each setting to building it yourself, is in [the full install guide](details/INSTALL.md).

## Requirements

- An x86-64 PC with a Linux desktop (Wayland or X11). An arm64 PC works too, as a beta: [arm64 (beta)](#arm64-beta).
- Ubuntu 22.04 or newer, or another distribution with glibc 2.35 or newer.
- **Steam**, signed in with an account that owns **Rocksmith 2014 Edition - Remastered**. On Steam it is one game with a
  Windows and a Mac version. The installer has Steam download the Mac version and your DLC, so the game doesn't need to
  be installed in Steam.
- A Real Tone cable or an audio interface.
- A Mesa or NVIDIA graphics driver.
- A processor with SSSE3: any Intel since 2006, or an AMD since about 2012. The installer tells you if yours is too old.
- Python 3, `openssl` and GTK 3 for Python. Most desktops have them. If one is missing, the installer tells you
  what to install.
- Free space: 6.4 GB for Steam's download, plus your DLC. RS Re-ARMed's own copy takes as much again. On btrfs or XFS
  it takes nothing extra, if Steam is on the same disk as your home folder.

Learn & Play needs a little more: [Learn & Play](#learn--play). More on each requirement:
[Requirements](details/INSTALL.md#requirements).

## Install with the installer

Five steps.

### 1. Get the installer

Download `RS_Re-ARMed-<version>-x86_64.AppImage` from the
[latest release](https://github.com/bbelgg/rs-rearmed/releases/latest).

### 2. Open it

Make the AppImage executable, then double-click it. To make it executable, right-click it, open **Properties** and
allow it to run as a program. Or run this in a terminal:

```sh
chmod +x RS_Re-ARMed-*.AppImage
```

The **RS Re-ARMed Installer** window opens. Run it as yourself, not as root or with `sudo`.

![The installer's window as it opens](../images/linux-installer.png)

### 3. Click Install

Leave **Game** at **Rocksmith 2014 for Mac** and **Mac game folder** empty, then click **Install**. For Learn & Play,
see [Learn & Play](#learn--play). The installer:

1. has Steam download the Mac game. Steam's own window doesn't show this download; the installer does.
2. has Steam download each DLC your account owns.
3. makes RS Re-ARMed's copy of the game.
4. adds RS Re-ARMed to your applications menu.

If the game is already downloaded, this takes a few minutes. Otherwise it takes as long as the download. If the
install is stopped, the next one carries on from where it was.

To use a copy of the Mac game you already have, choose its folder under **Mac game folder**. Your DLC isn't downloaded
then.

### 4. When it needs you

When the installer needs something from you, a box above the log says what, with a button for it. Do what it says,
and the installer carries on by itself.

![The installer asking you to sign in to Steam](../images/linux-installer-steam.png)

| The box says | What to do |
|---|---|
| **Install Steam** | Click **Get Steam**, install Steam, open it and sign in. |
| **Steam is starting** | Wait. Steam may update itself first. |
| **Sign in to Steam** | Sign in with the account that owns the game. If Steam is in Offline Mode, open the Steam menu and choose **Go Online…**. |
| **This Steam account doesn't have the game** (or **the Mac game**) | Open the Steam menu, choose **Change Account…**, and sign in with the account that owns it. If the account has Learn & Play, see [Learn & Play](#learn--play). |
| **Steam is downloading the game**, **…your DLC** | Nothing: leave Steam open. |
| **Steam lost its connection** | Check your internet connection. The installer goes on by itself. |
| **The download has stopped moving**, **Steam couldn't download the game** | Check your internet connection and that Steam is signed in, then click **Try Again**. |
| **One step in Steam, please** | Rare. The installer opens Steam's console. Paste or type the command the installer's box shows into the box at the bottom of the console, and press Enter. |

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
- **Two players**: open MULTIPLAYER. Choose Player 2's profile under PROFILE, and each player's input under INPUT. On
  the next page, leave players 3 and 4 at "-" ([Two players](details/INSTALL.md#two-players)).
- **On a Steam Deck**: see [its settings](details/INSTALL.md#on-a-steam-deck). To play from Game Mode, add RS Re-ARMed
  to Steam as a non-Steam game.

### Three and four players

Up to four players can play on one screen, in MULTIPLAYER's Play a Song and Nonstop Play. Each has their own highway,
input and tone. This is a beta and on by default. Few people have tried it yet, so please
[report](https://github.com/bbelgg/rs-rearmed/issues) what goes wrong.

1. Save a profile for each player first.
2. Open MULTIPLAYER. Choose Player 2's profile under PROFILE, and an input for players 1 and 2 under INPUT.
3. Press CONTINUE. On the second page, choose a profile and an input for players 3 and 4. "-" means nobody plays.
4. Choose Play a Song or Nonstop Play. The other modes are for two players. The tuner comes twice: for players 1 and 2,
   then for 3 and 4.

INPUT lists every input by name, and again as a microphone ("Mic: NAME"). It skips an input another player has. Use one
microphone at most, and headphones for everyone: a microphone also hears the other guitars and the speakers.

**To turn it off**, open **Settings and switches…** in the installer, set **Players** to **2 (off)**, click Save and
start the game again. MULTIPLAYER is then the game's own, and each player's input is the one in their profile.

More: [Three and four players](details/INSTALL.md#three-and-four-players).

### HDR

On an HDR screen or projector, stage lamps and other lights can be brighter than white. Text and menus stay as bright as
before. HDR is off by default. It has been seen on one HDR projector, with KDE Plasma and an NVIDIA card. Please
[report](https://github.com/bbelgg/rs-rearmed/issues) how it looks on yours.

1. Turn on HDR in your desktop's display settings. You need a Wayland desktop with colour management, such as KDE
   Plasma, GNOME, Hyprland or sway. There is no HDR on X11.
2. In **Settings and switches…**, set **HDR**. **Auto HDR** suits most screens. **Real glow** also keeps the brightness
   of lights that shine over each other, for more graphics work. In the game, **OPTIONS → ADV DISPLAY SETTINGS** has the
   same **HDR**. A change there takes effect the next time the game starts.
3. Set the brightness by eye. This command shows a test picture that says what to do:
   `./RS_Re-ARMed-<version>-x86_64.AppImage hdr-test`

**Vivid colours**, in the same setting, makes the picture more saturated on a wide-colour screen, and no brighter.

More: [HDR](details/INSTALL.md#hdr).

## Settings and switches

**Settings and switches…** in the installer sets the game's options: the built-in mods (custom songs, skipping the
intro screens and more), the number of players, the sound and the picture. A change applies the next time the game
starts. You don't need to install again.

To open the installer again, right-click **RS Re-ARMed** in the applications menu and choose **Installer and
Settings**.

![The Settings and switches window, at its built-in mods; the sound and picture settings are further down](../images/linux-installer-settings.png)

Change your mods' settings in the game: **OPTIONS → ADV DISPLAY SETTINGS → MOD SETTINGS**, or Control+O (new in
1.25.0).

Each setting, and its switch for a terminal: [Settings and switches](details/INSTALL.md#settings-and-switches).

## Third-party mods

Mods are optional extras from other projects. They aren't part of RS Re-ARMed, and the game works without them.

1. Quit the game, open the installer and click **Third-party mods…**.
2. Click **Install** beside the one you want. **Read more on GitHub** opens its page.
3. Click **Open** to set it up. In Re-ARMed Mods, most mods are off until you turn them on.

If you have both games, the mod goes into both. Its app is added to the applications menu. When a mod has a new
version, the installer offers it at its next start. To take a mod out, click **Remove** beside it. Its settings are kept,
and its app stays in the menu until you delete it ([Uninstall](#update-and-uninstall)).

A new version of RS Re-ARMed may not work with an old version of a mod. The game then starts without the mod and tells
you. Open the installer to update or remove it.

You can also put mods in `~/.local/share/rs-rearmed/mods/` yourself, as `.so` files (for Learn & Play, in
`learn-play/mods/` there). They load at every start.

## Learn & Play

The installer can also set up **Rocksmith 2014 Learn & Play**, the Windows-only edition. It builds the game on your
PC. You need the same PC, Python, `openssl`, GTK and audio input as [above](#requirements), but not Rocksmith 2014
Remastered. Instead:

- Steam signed in with an account that owns **Learn & Play**.
- **clang** or **gcc**. Install one first. On Ubuntu or Linux Mint: `sudo apt install build-essential`. clang needs
  less memory.
- Free space: 5.5 GB for Steam's download plus your DLC, as much again for the copy ([as above](#requirements)), and
  2 GB for the build.
- Time: the first build takes about 8 minutes on a 4-core PC (not released; with 1.24.0 about 40 on a 6-core PC).

To install it:

1. In the installer, set **Game** to **Learn & Play**.
2. Click **Install** (**Build & Install** in the next release). Steam downloads the game and your DLC, and the
   installer builds it. When it needs you, a box
   says so, as in [step 4](#4-when-it-needs-you).
3. Start **RS Re-ARMed Learn & Play** from your applications menu.

Short of space? (not released) **Game files** puts the installer's copy of the game on another drive, for either game.
**Build folder** does the same for the build, and **Delete build files after install** frees about 0.5 GB when it is
done. The next version may then have to build the game again.

Then:

- **Settings**: choose **Game: Learn & Play**, then **Settings and switches…**.
- **Sound**: Learn & Play takes the sound card for itself, so other programs are silent while it runs. To change that,
  set **Exclusive mode** to **Off** in its settings. Do this too if you have a Behringer UMC or MOTU M interface:
  exclusive mode may read it wrong.
- **Custom songs**: put their PC versions (`*_p.psarc`) in `~/.local/share/rs-rearmed/learn-play/game/dlc`.
- **Your profile**: Learn & Play plays as the Steam account that owns it. If your profile is on another account, open
  **Advanced** in its settings. Set **Steam account** to that account's folder number in `Steam/userdata/`.

Every detail: [Learn & Play](details/INSTALL.md#learn--play).

## arm64 (beta)

On an arm64 PC, RS Re-ARMed can set up either game. It builds the game on your PC. This is a beta (the
times are 1.24.0's):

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
  - the Mac game: 6.4 GB for the download plus your DLC, as much again for RS Re-ARMed's copy, and 1.5 GB for the
    build;
  - Learn & Play: 5.5 GB plus your DLC, as much again, and 2 GB.
- Steam. Install it first, as below.

**First, install Steam.** On Raspberry Pi OS, install Steam's snap:

1. On a Raspberry Pi 5, run `sudo nano /boot/firmware/config.txt`, add the line `kernel=kernel8.img` at the end, and
   save. Steam doesn't run there without it.
2. Run `sudo apt install snapd` and restart.
3. Run `sudo snap install steam`, open Steam and sign in.

On Fedora Asahi Remix, downloading through Steam hasn't been tried. If it doesn't work, copy the game's folder from
another computer: from a Mac for the Mac game, from a Windows PC for Learn & Play. Choose it under **Mac game folder**
or **Windows game folder**. Your DLC isn't downloaded then.

**Then install the game**:

1. Download `RS_Re-ARMed-<version>-aarch64.AppImage` from the
   [latest release](https://github.com/bbelgg/rs-rearmed/releases/latest), make it executable and open it, as in
   [step 2](#2-open-it).
2. Set **Game** to **Rocksmith 2014 for Mac** or **Learn & Play**, whichever you own, and click **Install**. To
   stop the build, close the window, then click **Stop and Close**. The next install goes on from there.
3. Start **RS Re-ARMed** or **RS Re-ARMed Learn & Play** from your applications menu.

On a Raspberry Pi 5, choose 1280x720 in the game's Visual Settings. Its graphics draw a song in Learn & Play at about 40
frames a second then, and at about 20 at 1920x1080 ([more](PERFORMANCE.md#a-raspberry-pi-5)). A first install there
starts with low picture settings (not released).

If something goes wrong, see [Troubleshooting](#troubleshooting), and say in your issue which arm64 PC you have. Every
detail: [arm64 (beta)](details/INSTALL.md#arm64-beta).

## On an Android phone (beta)

The installer can put either game on your Android phone, as an app. It is a beta: so far one phone has been tried, a
Galaxy S25 Ultra. The Real Tone Cable works there in both games.

What stays behind:

- The songs in the game's `dlc` folder: your custom songs, and the DLC you bought. The app can take songs in later,
  from a folder on the phone ([the launcher's Songs](../../android/README.md#the-launcher)).
- Mods, except the ones that have an Android version.

You need:

- The game installed with this installer, on an x86-64 PC. Learn & Play needs its build files too: if you had them
  deleted after the install, turn **Delete build files after install** off and click **Install Again** first.
- A phone or tablet with Android 11 or later and 8 GB free, and a USB cable that carries data.
- About 750 MB of downloads from Google, the first time: its Android build tools. They come under Google's licence,
  which the installer shows you first.

Then:

1. Open the installer, choose the game and click **Settings and switches…**. Under **On an Android phone (beta)**, near
   the end of the page, click **Put on a Phone…**.
2. Read Google's licence. To go on, click **I Accept, Continue**. The installer builds the app from your game, which
   takes 10 to 30 minutes.
3. When the box says **Connect your phone**, do what it says. On a Samsung, turn Auto Blocker off first. Then allow this
   computer on the phone.
4. The installer copies the app and the game, 6 to 7 GB. When it says it is done, open **RS Re-ARMed Mac** or
   **RS Re-ARMed Learn & Play** on the phone.

Do the same again to update the app. Your saves on the phone stay. If you stop it, the next time goes on from where it
was.

- **Never share the app's files**: the game on the phone is your own copy.
- **Keep the key.** The first time, the installer makes `android-signing-key.json` in
  `~/.local/share/rs-rearmed/android/`. Android takes an update from the same key alone, and removing the app removes
  the saves in it.
- When you are done, turn USB debugging off, and Auto Blocker on again.

How to play on the phone, its settings, songs and saves: [the Android guide](../../android/README.md#the-launcher).

## Update and uninstall

**Update**: when a newer version is out, the installer offers it when it opens. Click **Update Now**: the new version
takes this one's place and opens. Your saves, settings and game files are kept.

If there is no **Update Now** (1.24.0 and earlier don't have it), download the new AppImage from the
[latest release](https://github.com/bbelgg/rs-rearmed/releases/latest), make it executable ([step 2](#2-open-it)) and
open it once.

For Learn & Play, and the Mac game on arm64, the first start after an update takes a few seconds longer.
If a message says the game has to be built again, open the installer, choose the game under **Game**, and click
**Install Again**. Until then the version you had still starts.

**Uninstall**:

1. If **Steady latency for USB audio** is on, turn it off in Settings and switches. Its rule applies to every USB
   audio device, even with the game gone.
2. To keep your progress, back up `~/.local/share/rs-rearmed/steam/`. Learn & Play's is `learn-play/steam/` in the
   `rs-rearmed` folder.
3. If you put a game on an Android phone, keep `~/.local/share/rs-rearmed/android/android-signing-key.json`: copy it
   somewhere else. Without it, the app on the phone can't be updated any more, only removed, and its saves go with it.
4. Delete RS Re-ARMed's folder and its menu entries. In a terminal:

   ```sh
   rm -rf ~/.local/share/rs-rearmed ~/.local/share/applications/rs-rearmed.desktop \
     ~/.local/share/applications/rs-rearmed-learn-play.desktop \
     ~/.local/share/icons/hicolor/scalable/apps/rs-rearmed.svg
   ```
5. If you put the game files or the build on another drive, delete `RS Re-ARMed` or `rs-rearmed-build` there too.

6. If you installed third-party mods, delete their apps too:

   ```sh
   rm -rf ~/.local/share/rearmed-mods ~/.local/share/rearmed-songbridge \
     ~/.local/share/applications/rearmed-mods.desktop ~/.local/share/applications/rearmed-songbridge.desktop \
     ~/.local/share/icons/hicolor/scalable/apps/rearmed-mods.svg \
     ~/.local/share/icons/hicolor/scalable/apps/rearmed-songbridge.svg
   ```

To remove only Learn & Play, delete `~/.local/share/rs-rearmed/learn-play` and its menu entry,
`~/.local/share/applications/rs-rearmed-learn-play.desktop`.

Steam's download of the game stays in Steam's own folder. To get that space back:
[Update and uninstall](details/INSTALL.md#update-and-uninstall).

## Known issues

Why each happens, and what else to know: [Known issues](details/INSTALL.md#known-issues).

- **The same as on the Mac** ([Mac known issues](../mac/INSTALL.md#known-issues)):
  - No online features.
  - Progress made in RS Re-ARMed is not copied back to your Steam saves.
  - Only one Steam version of each game is supported.
  - The game lists 10 inputs at most.
  - A calibration stopped partway still counts as done.
  - Of two custom songs that share an arrangement ID or a song key, one may not be listed.
- **[Three and four players](#three-and-four-players)** are a beta, on by default. To turn it off, set **Players** to
  **2 (off)** in **Settings and switches**.
  - Nonstop Play ignores the favourites and the tuning filter of players 3 and 4.
  - If you give player 3 or 4 another profile, start the game again before you change anything in that profile, or the
    changes are lost.
- **Tested on eight PCs so far**, two of them arm64 ([the list](PLAN.md#tested-on)). Tell us how it runs on yours.
- **Each game loads its own kind of custom song.** The Mac game loads only Mac ones (`*_m.psarc`), 7-string charts
  included. Learn & Play loads only PC ones (`*_p.psarc`). RS Re-ARMed has no converter.
- **Guitar lag on PulseAudio.** If your desktop runs PulseAudio instead of PipeWire, the guitar sometimes lags until
  you restart the game. Close the desktop's Sound settings window while you play. Turn off a Wi-Fi card that is on but
  not connected. If it still lags or crackles, use **Exclusive mode**. The `machine` command under
  [Troubleshooting](#troubleshooting) names your sound system.
- **Exclusive mode and some interfaces.** Some interfaces may be read wrong in exclusive mode: Behringer's UMC202HD,
  204HD and 404HD, MOTU's M2 and M4, and others. Turn **Exclusive mode** off for them. Learn & Play has it on by
  default. Predicted from the code; no one has hit it yet.
- **Sound server restarts.** If the sound server restarts while the game runs, the game has no sound until you
  restart it. Predicted from the code; no one has hit it yet.
- **Steam Deck.** Its PipeWire crashed once while the game ran. The cause isn't known yet. Tell us if it happens to
  you.
- **Setups not tried yet**, such as playing to a microphone, Steam as a Flatpak and a standalone JACK server:
  [the list](PLAN.md#open-issues).
- **The game copy on another drive** (not released) needs a drive with links, such as ext4, btrfs or NTFS. exFAT and FAT
  don't work.
- **[HDR](#hdr)** has been seen on one HDR projector so far. It isn't there on X11 or in a Steam Deck's Game Mode. With
  NVIDIA's driver before version 610 it probably has 8 bits a colour, which is less smooth.
- **No network, even to this PC.** The game, and any program it or a mod starts, can't open a network connection. So a
  sound server or display reached over the network (`PULSE_SERVER=tcp:…`, `ssh -X`) doesn't work. The usual local ones
  do.
- **Learn & Play**:
  - During setup, Steam's window comes to the front now and then: once for every 20 DLC.
  - It hasn't been tried on a Steam Deck.
- **arm64 (beta)**:
  - The only arm64 PCs tried are an M1 MacBook Air (both games) and a Raspberry Pi 5 (Learn & Play).
  - Downloading the Mac game through Steam hasn't been tried on arm64.
- **Mods need a Linux build** (`.so`). A Mac `.dylib` doesn't load. Put them in `~/.local/share/rs-rearmed/mods/`; for
  Learn & Play, in `learn-play/mods/` in the same place.
  - rearmed-mods has one for x86-64 from 0.22.0, and for arm64 (beta) from 0.23.0, without ToneHost and Song Stems.
  - RS Companion has no Linux build.
- **rearmed-mods 0.22.0 and older with three and four players.** In the Mac game, Custom Tunings and Default Tones stop
  working. In Learn & Play, players 3 and 4 miss their menus while either is on. Update rearmed-mods, or set **Players**
  to **2 (off)**.
- **rearmed-mods' settings app** works with Learn & Play on Linux from 0.23.0.

## Troubleshooting

The logs are in `~/.local/share/rs-rearmed/logs/`: `installer.log` from the installer and `last-run.log` from the
game. Learn & Play's are in `learn-play/logs/` in the `rs-rearmed` folder. The installer's **Show Log File** opens the
folder.

| Problem | What to do |
|---|---|
| Nothing happens when you open the AppImage | Make it executable ([step 2](#2-open-it)). If it still doesn't open, run it from a terminal to see why. For a message about FUSE, see [What the desktop will ask](details/INSTALL.md#what-the-desktop-will-ask). |
| A message that Python 3, GTK or `openssl` is missing | Install what it names with your distribution's package manager. |
| No guitar sound | In the game's settings, check INPUT: Real Tone cable, or DIRECT CONNECT for an audio interface. |
| The guitar crackles | Turn off, one at a time, the switches you turned on for less delay. Or set the game's audio engine setting one higher. Keep **Real-time audio thread** on (the default). |
| The guitar lags | See **Less guitar delay** under [Playing](#playing). On PulseAudio, see [Known issues](#known-issues). |
| Other programs have no sound while the game runs | **Exclusive mode** has the sound card: turn it off. Learn & Play has it on by default. |
| The sound stops for about 0.4 s, at most once every two minutes | A Wi-Fi card that is on but not connected causes this. Turn the Wi-Fi off, or connect it. |
| Anything else | Look up the message in [the full list](details/INSTALL.md#troubleshooting), or open an issue. |

When you [open an issue](https://github.com/bbelgg/rs-rearmed/issues), attach `installer.log` and `last-run.log`.
Also attach the output of this command. It lists your system, graphics driver, sound system and Steam's folders. It
changes nothing and names no Steam account.

```sh
./RS_Re-ARMed-*.AppImage machine                             # the AppImage you downloaded, from its folder
~/.local/share/rs-rearmed/app/RS_Re-ARMed.AppImage machine   # or, once installed, RS Re-ARMed's own copy
```

## Build by hand

You can build the AppImage from git yourself, on x86-64 Linux. One script does it all:
[From git, in one step](details/INSTALL.md#from-git-in-one-step). Every build step:
[Build by hand](details/INSTALL.md#build-by-hand).
