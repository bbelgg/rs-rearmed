# Installing the Linux port, in full

The short guide, with pictures and the known issues: [INSTALL.md](../INSTALL.md).

The Linux edition runs the Steam macOS version of Rocksmith 2014 Remastered on an x86-64 PC with Linux:
the game's own x86-64 code, untranslated, under RS Re-ARMed's loader and Darwin layer, in an SDL 3 window, drawn with
OpenGL on Mesa or NVIDIA's driver. The program is an AppImage that holds nothing of the game; its setup gets the game
from your own Steam account and makes RS Re-ARMed's copy of it in your home folder. What the setup makes from your copy
may not be shared. It is played on a PC with Bazzite (an AMD Ryzen 5 PRO 4650GE with its Radeon graphics), and has been
checked on a Steam Deck ([its settings](#on-a-steam-deck)) and on an Arch desktop with an NVIDIA GeForce RTX 2080 Ti and
a PulseAudio daemon. It has been installed and played on two Ubuntu PCs with Steam as Canonical's snap: Ubuntu 24.04 (an
Intel Core i7-4790S with its HD Graphics 4600) and Ubuntu 26.04.1 (an Intel Core i7-7700 with its HD Graphics 630); and
on a Linux Mint 21.3 PC (an Intel Core i7-4790S with its HD Graphics 4600, on Ubuntu 22.04's base) with Ubuntu's own
Steam package and a PulseAudio daemon. What hasn't been tested is under [Known issues](../INSTALL.md#known-issues).
On arm64 Linux (beta, not released) the AppImage sets up either game, built on the PC ([arm64 (beta)](#arm64-beta)). The
Mac game has been set up and run there on an M1 MacBook Air ([ARM64.md](../ARM64.md#where-the-mac-game-stands)).

Rocksmith 2014 Edition - Remastered is one app on Steam with a Windows and a Mac edition, and the setup has Steam
download the Mac one. Whether every account that bought the game for Windows can download the Mac edition is for
Steam to say; the setup tells you when Steam refuses it ([The steps](#the-steps)). Rocksmith 2014 **Learn & Play**,
which Steam sells for Windows only, has no Mac download: the setup builds the Windows game instead (not released,
[Learn & Play](#learn--play)).

## Requirements

- An x86-64 PC with Linux and a desktop (Wayland or X11), with a C library as new as glibc 2.35, Ubuntu 22.04's,
  or newer. The AppImage is built on Ubuntu 22.04 for that reason; a desktop that old has not been tried yet. The
  processor needs SSSE3, as the game's code is the Mac build's, run as it is: every Intel processor from the Core 2
  (2006) on has it, and AMD's from the FX and the 2012 A-series on, but not a Phenom or an Athlon II. The setup and
  every start check, and say so.
- **Steam** for Linux, signed in with an account that owns **Rocksmith 2014 Edition - Remastered**. The game doesn't
  have to be installed in Steam: the setup has Steam download its Mac edition (6.4 GB) and each DLC the account owns
  into Steam's own download folder. Steam must be on the PC and signed in for that; the setup says what to do when it
  isn't. Steam can be Valve's or the distribution's package, or Canonical's snap; with more than one, the setup takes
  the one that runs, else the one the copy was made with, else the one used last, and starts it by its own program
  (`installer.log` and `status` say which, and why). Tried: Valve's (Bazzite, SteamOS, Arch), the snap (Ubuntu 24.04
  and 26.04.1) and Ubuntu's own package (`steam`, on Linux Mint 21.3). Not tried: Flathub's Flatpak, and Debian's own
  package (`steam-installer`), which the setup finds too.
- A Real Tone cable, or an audio interface or another input the game accepts.
- An OpenGL driver that gives a compatibility context through EGL: Mesa's, or NVIDIA's own. Played with Mesa on the
  Bazzite PC's Radeon graphics, on a Steam Deck and on the Ubuntu PCs' Intel HD Graphics 4600 and 630, and with NVIDIA's
  driver on the Arch desktop's GeForce; other graphics drivers: not checked.
- A sound system: PipeWire (recommended), JACK, PulseAudio, or none, with the game on the sound cards through ALSA
  ([Audio latency](#audio-latency)). The AppImage carries SDL 3 and uses the system's own C and C++ libraries, ALSA,
  OpenGL and sound servers.
- Python 3, which the setup and every start run, and `openssl`, with which the setup's tools read the game's
  archives (the AppIDs of the DLC, the menu overlay, the title logo). For the installer's window, GTK 3 for Python
  (PyGObject); without it the setup runs in a terminal, or in a progress window of `zenity` where that is installed.
- FUSE for the AppImage ([What the desktop will ask](#what-the-desktop-will-ask)).
- An internet connection for Steam's downloads; to build the AppImage, for the build's own downloads as well
  ([Build by hand](#build-by-hand)).
- Room for Steam's download, 6.4 GB plus the DLC, and for RS Re-ARMed's copy of the game files
  ([Game files](#game-files)): none extra on btrfs or XFS, where the copy is clones, when Steam's folder is on the
  same file system as your home folder; else a real copy (the Bazzite PC's: 312 files, 7.7 GB).
- A few minutes for the setup with the game already downloaded, and as long as Steam's download takes otherwise. The
  DLC take a few seconds apiece: 187 in about eight minutes on the Bazzite PC.

### What the desktop will ask

RS Re-ARMed asks the desktop for no permission of its own: the guitar's input is a capture stream of the sound
system, as any recording program has. What it needs from the desktop, and what happens without it:

| When | What | If it isn't there |
|---|---|---|
| Opening the AppImage | FUSE: the AppImage's runtime mounts the image with it (`/dev/fuse` and `fusermount3`; the Bazzite PC has both). Nothing to answer. | Not checked on a desktop. The runtime can unpack the AppImage instead: `--appimage-extract` makes `squashfs-root/`, whose `AppRun` starts the same program ([TESTING.md](../TESTING.md)). |
| Any start | Python 3 (`python3`) | A message (started from the desktop, in a window where `zenity` or `kdialog` is installed), and nothing starts. Install Python 3 with your distribution's package manager. |
| The installer's window | a display, and GTK 3 for Python | The setup runs in the terminal, or in `zenity`'s progress window (opened from the desktop with neither, a message says what to install, and nothing starts), and the switches are set by hand in `settings.env` and `options.env` ([Settings and switches](#settings-and-switches)). |
| The setup, at Steam's steps | Steam open and signed in, with the account that owns the game | The box above the log says what to do ([The steps](#the-steps)); the setup waits and goes on by itself. |
| The game's sound starts | a real-time thread for the game's audio: from the scheduler where your limits allow it, else from the desktop's portal, which asks RTKit for the session's programs (RTKit itself turns away one started from another session), else from RTKit on the system's D-Bus. Nothing to answer. | An ordinary thread, as in the original game. |
| Exclusive mode | the sound cards, from the sound server that holds them (D-Bus's device reservation), given back when the game ends | What can't be had goes through the sound server, as without exclusive mode, and the log says so. |

## Install with the installer

Download `RS_Re-ARMed-<version>-x86_64.AppImage` from the [latest
release](https://github.com/bbelgg/rs-rearmed/releases/latest), or make one from git ([From git, in one
step](#from-git-in-one-step)). Make it executable and open it from the file manager. With nothing set up yet, it opens
**RS Re-ARMed Installer**, the Linux counterpart of the Mac installer's window: the game folder, **Settings and
switches…**, **Install** with its progress, what Steam needs from you in a box of its own, and the log.

Leave **Mac game folder** empty and click **Install**. Whenever the setup needs you, the box above the log says what
to do, with a button for it, and the setup goes on by itself when that is done. **Stop** in the box ends the run; with
no box, **Close** and then **Stop and Close** do. What is done is kept, and the next run goes on from there.

From a terminal (`./RS_Re-ARMed-<version>-x86_64.AppImage`) with nothing set up, the AppImage runs the setup in the
terminal instead, then starts the game. Started from the desktop without GTK for Python, it shows the setup's progress
and Steam's steps in a `zenity` window (Cancel stops it), then starts the game; without `zenity` either, it says what to
install and starts nothing, as a setup nobody could follow would download 7 GB unseen. Either way the setup adds
RS Re-ARMed to the applications menu, as the window's box does. Run it as yourself, not as root or with `sudo`: the game
is set up in your own home folder, with your own Steam, and it says so and stops when run as root.

### The steps

1. **Downloading the Mac game.** The setup looks for the Mac game in Steam's download folder and in each Steam
   library; where it isn't, it has Steam download it, with your own account, without installing it
   (`download_depot 221680 221682 2035751420671775739`, the build RS Re-ARMed is made for, handed to the Steam that
   runs as its own program would hand it on: nothing is typed, and no window comes up for it). Steam puts it in
   `steamapps/content/app_221680/depot_221682` under the folder its client runs in (on the Bazzite PC,
   `~/.local/share/Steam/steamrt64/`). Steam's own window doesn't show this download; the progress is in the
   installer. What can come up:

   | The box says | What to do |
   |---|---|
   | **Install Steam** | Click Get Steam (Steam's website opens), install Steam (your distribution has it too), open it and sign in. On an arm64 PC the button opens [the install guide](../INSTALL.md#arm64-beta) instead. |
   | **Steam is starting** | Wait: Steam may update itself first. If it asks you to sign in, use the account that owns the game. |
   | **Sign in to Steam** | Sign in, in Steam's window, with the account that owns the game. In Offline Mode, open the Steam menu and choose Go Online…. |
   | **This Steam account doesn't have the Mac game** | Steam says the signed-in account can't download the Mac edition. If another account owns the game, open the Steam menu, choose Change Account…, and sign in with it: Steam restarts, and the setup goes on by itself. If what the account has is Learn & Play, click Stop and set that up instead ([Learn & Play](#learn--play), not released). |
   | **This Steam account doesn't have the game** | Open the Steam menu, choose Change Account…, and sign in with the account that owns it. |
   | **Steam is downloading the game**, **Steam is downloading your DLC** | Nothing: leave Steam open. If the setup is stopped, the next one continues from where it was. |
   | **Steam lost its connection**, **The download has stopped moving**, **Steam couldn't download the game** | Check the PC's internet connection, and that Steam is open and signed in. It goes on by itself; for the last two, Try Again starts the download again at once. |
   | **One step in Steam, please** | Rare: Steam didn't start the download by itself. Its console is open, and the command is on the clipboard where `wl-copy`, `xclip` or `xsel` is installed: click in the box at the bottom of the console window, paste or type the command the box names, and press Enter. |

2. **The game's code** is read from Steam's copy on disk and decrypted into the home folder's `image/`. The game
   isn't started. If it isn't the build RS Re-ARMed is made for, the setup says so and stops. Beside it goes a copy of
   the game's own video library (`libBink2Macx64.dylib`), which plays the lessons' and the calibration's videos.
3. **Downloading your DLC.** Steam for Linux doesn't install the Mac game, so nothing installs its DLC: the setup
   has Steam fetch each DLC your account owns, a depot of its own each, one after another ("12 of 187"). The list
   of what the account owns is its ownership ticket where Steam wrote one, else Steam's caches (the licenses in its
   package cache whose app info names the game as their parent). One that fails doesn't stop the setup: Refresh Game
   Files gets it later.
4. **Copying the game files**: RS Re-ARMed's own copy of the game, `~/.local/share/rs-rearmed/game`
   ([Game files](#game-files)), with the [title logo](#the-title-logo) and the menu overlay. On btrfs the Bazzite
   PC's 312 files, 7.7 GB, were cloned in eight seconds.
5. **The applications menu**: an entry for RS Re-ARMed, when **Add the game to the applications menu** is on.

- **Mac game folder** stays empty for Steam's download; choose a folder (**Browse…**) only for a game that is
  somewhere else, such as a copy from a Mac. The installer remembers it for the next **Install Again**, for each game.
  With a folder chosen, no DLC is downloaded.
- **Settings and switches…** sets the game's switches ([Settings and switches](#settings-and-switches)). A change
  takes effect the next time the game starts, with nothing to reinstall.
- **Download my DLC with Steam** is on by default; off, the setup leaves the DLC, and a refresh with it on fetches
  them later.
- **Refresh Game Files** (shown once the game is set up) has Steam fetch DLC you bought since, and syncs the copy
  with Steam's folders again ([Game files](#game-files)).
- **Show Log File** opens the `logs` folder, with `installer.log`. Every setup and refresh writes it, the one before
  kept as `previous-installer.log`.
- Closing the window while it works asks first (**Stop and Close** or **Keep Going**).
- When a newer release is out, **Version … is available** shows beside the title, a link to the release's page
  ([Update and uninstall](#update-and-uninstall)).

When a run ends, the box above the log says how: **RS Re-ARMed is installed**, with **Play** and **Show Log File**
and the folder for [custom songs](#how-the-game-finds-dlc); or that the install did not finish, with **Try Again**
and **Show Log File**. **Install** becomes **Install Again**. **Close** ends the installer. Later, start
**RS Re-ARMed** from the applications menu; its action **Installer and Settings** opens this window again. With the
menu's entry, a copy of the AppImage is kept in the home folder's `app/`, and the entry starts that, so the file you
opened can be moved or deleted. An AppImage manager (Gear Lever, AppImageLauncher) isn't needed, and an entry one
makes starts the file it keeps, which opens the installer's window each time, as a newly downloaded AppImage does:
use RS Re-ARMed's own entry to play.

### Learn & Play

Not released. With **Game: Learn & Play** chosen (offered when the AppImage carries the seed, or Learn & Play is set
up), **Install** takes the steps of the Mac installer's Learn & Play build
([Windows install](../../windows/INSTALL.md#the-steps)) with Linux's tools, into
`~/.local/share/rs-rearmed/learn-play/`:

1. **The Windows game**: Steam downloads it (depot 221683) and your DLC, as for the Mac game, unless **Windows game
   folder** names a copy. RS Re-ARMed's copy goes in `learn-play/game`.
2. **Microsoft's libraries**: from Steam's Common Redistributables, else from Microsoft.
3. **The game's code**: your exe, unpacked with the seed the AppImage carries.
4. **The build**: the code translated to C, compiled with the PC's clang, else its gcc, and linked with the
   AppImage's part of the program. The first build takes the longest (about 40 minutes with gcc on a 6-core PC)
   and needs about 2 GB, of which about 900 MB stays: the program, and what later builds and relinks use. **Close**,
   then **Stop and Close**, ends it; the next Install goes on from there.
5. **The install**: the program in `learn-play/image`, and **RS Re-ARMed Learn & Play** in the applications menu, when
   **Add the game to the applications menu** is on.

From a terminal: `./RS_Re-ARMed-<version>-x86_64.AppImage setup --learn-play` (`--game DIR` for a folder), then
`run --learn-play`.

- **No compiler**: the setup says to install clang or gcc, before Steam is asked for the game. An AppImage built with `LP_SYSROOT=1` downloads a pinned
  clang 23 once instead (1.9 GB, 0.6 GB of it kept in `learn-play/tools`).
- **The profile**: the copy records the account whose license has Learn & Play, and every account's saves are copied
  at the first start. To play another account's profile, set **Steam account** (`RS_STEAM_ID`: a SteamID64 or the
  number in `Steam/userdata/<number>`) under **Advanced** on its settings page.
- **Custom songs** go in `learn-play/game/dlc`, as PC archives (`*_p.psarc`); **mods** are `.so` files in
  `learn-play/mods/`, loaded behind the network guard as for the Mac game.
- **Its logs** are in `learn-play/logs/`.
- **Settings and switches**: [its page](#learn--plays-settings-and-switches).
- **After an update**: [Update and uninstall](#update-and-uninstall).

#### arm64 (beta)

Not released. The arm64 AppImage, `RS_Re-ARMed-<version>-aarch64.AppImage` (`linux/install/container-build.sh
aarch64`, glibc 2.34 or newer), sets up either game. The steps are the ones above, and the Mac game's program is
built on the PC too, as Learn & Play's is. (An AppImage built with `MAC_GAME=0` has Learn & Play alone and no **Game**
row.)

- **Tested on**: Learn & Play on a Raspberry Pi 5 with the 64-bit Raspberry Pi OS (V3D 7.1, OpenGL 3.1, Mesa 24.2.8),
  and both games on an M1 MacBook Air with Fedora Asahi Remix (16 KB pages, Mesa's Apple GPU driver).
- **The Mac game**: its program goes into `image/` in the home, beside the game's code, and the build into `build/`
  (`$RS_BUILD_DIR/mac-arm64` when set). It needs about 1.5 GB free and keeps about 0.4 GB. The whole setup took 19
  and a half minutes on the M1 from a copy of the game's folder, with gcc at two jobs (2026-12-22); a Raspberry Pi 5
  may take hours, which is an estimate: the Mac game hasn't been tried there. At a start after an update the program is
  linked again, in a few seconds; when the game has to be built again, a window says so ([the setup](../ARM64.md#the-setup-on-arm64)).
- **Steam**: its client is x86-64. On the Pi, the Steam snap (Canonical's, from its stable channel, with Raspberry Pi
  OS's own `snapd` package) runs it with FEX, and the setup finds it by the program
  each process was started as. Fedora's package on Fedora Asahi Remix runs it with FEX in a small virtual machine
  (muvm); whether the setup's download reaches Steam there has not been checked. **Windows game folder** takes a
  copy of the game from another PC instead, with no Steam and so no saves or DLC; not yet tried on arm64. The Mac
  game's setups on the M1 took such a copy (**Mac game folder**).
- **The build**: the PC's clang or gcc, as on x86-64 (a release's AppImage carries no compiler). On a Raspberry Pi 5
  Learn & Play's whole setup took about 4 hours, the download included (2026-12-19). Raspberry Pi OS's default kernel
  for the Pi 5 has 16 KB pages; the Steam snap's emulator needs 4 KB, so the Pi ran `kernel=kernel8.img` (in
  `/boot/firmware/config.txt`).
- **Speed**: on the Pi 5 a song in Learn & Play plays at about 19 frames a second at 1920x1080 and the menus at about
  31; the GPU is the limit ([the plan](PLAN.md#status)). A lower resolution is faster.
- **Sound**: on the Pi 5, **Exclusive mode** couldn't open the output (card 0), and the game played through PipeWire.
- **The Mac game's videos** (the lessons' and the calibration's) are played by the game's own library, built with it. On
  the M1, 34 of 34 videos decode as on x86-64, and a lesson's was seen; its sound hasn't been listened to yet
  ([Video](../ARM64.md#video-bink)).
- **Mods**: an arm64 `.so` in `mods/`, or `learn-play/mods/` for Learn & Play. None is released yet.

## Build by hand

The AppImage is built from git. Nothing of the game is in the source or the AppImage. The build is for x86-64
Linux alone.

### From git, in one step

```sh
curl -fsSLO https://raw.githubusercontent.com/bbelgg/rs-rearmed/main/linux/install/build-from-git.sh
sh build-from-git.sh            # the source in ./rs-rearmed; run it again later to update and rebuild
```

It needs git, and podman or docker, and says which is missing. It gets the source (`main`) into `rs-rearmed` (or
the folder you name), builds the AppImage in a container (step 2 below), and ends by naming it. The first build
downloads the build system and its tools and can take 15 minutes or more. Run again, it updates the source
(`git pull --ff-only`) and builds again. A copy made before the Linux edition came to `main`, from its branch
`port/linux-x86_64`, is moved to `main` the first time this script runs on it; a copy of the script downloaded from
that branch keeps building the branch, so download it again as above. `REPO` and `BRANCH` name another repository or
branch, `CONTAINER_ENGINE` another container tool.

### 1. Clone

```sh
git clone https://github.com/bbelgg/rs-rearmed.git
cd rs-rearmed
```

All commands below run from the repository root.

### 2. The build, in a container

```sh
linux/install/container-build.sh      # build/linux-release/RS_Re-ARMed-<version>-x86_64.AppImage
```

A program runs on systems whose C library is as new as the one it was built with, so the AppImage to hand out is
built on an old system: a container (podman, else docker) of Ubuntu 22.04 (`linux/install/Containerfile`: glibc
2.35, with SDL 3.4.20 built from its source). The script runs the build and its tests there
(`make … all gl check appimage`) and says which C library the result asks for. The first run needs the network,
for the base image, its packages, SDL 3's source, zlib-ng's source and appimagetool with its runtime; the last four
are fixed releases, each checked against its SHA-256. The AppImage is about 3 MB.

### 3. The build on the system at hand

```sh
make -C linux all gl           # build/linux: rs-rearmed and its libraries
make -C linux check check-gl   # the build's tests
make -C linux appimage         # build/linux/RS_Re-ARMed-<version>-x86_64.AppImage
make -C linux appdir           # or the same as a folder, build/linux/AppDir, whose AppRun starts it
```

An AppImage made this way asks for this system's C library or a newer one. What the targets need:

| Target | Needs |
|---|---|
| `all` | a C and C++ compiler, `make`, Python 3 and `curl` (zlib-ng's source is downloaded once and checked); SDL 3's headers for the window (without them `rs-rearmed` is built without it, and `--run` says so and stops), ALSA's for the sound (with SDL 3's), and PipeWire's, PulseAudio's and JACK's for each of their modules, built where its headers are |
| `gl` | OpenGL's and EGL's headers |
| `appimage` | `curl`: appimagetool and its runtime are downloaded once and checked |

`linux/install/Containerfile` lists Ubuntu's packages for all of them. On an image-based system such as Bazzite or
SteamOS the host has no headers to build with: build in a distrobox, or with `container-build.sh`, and run the game
on the host.

| Variable | Default | Meaning |
|---|---|---|
| `OUT` | `build/linux` | where `make -C linux` puts the build |
| `CFLAGS` | `-O2 -g` | the compiler's flags |
| `PYTHON` | `python3` | the Python the build's generators run with |
| `RC_IMAGE` | `build/steamless/Rocksmith2014_x64_decrypted` | the game's decrypted code, for `make check`'s run of the game's initializers (skipped without it) |
| `CONTAINER_ENGINE` | podman, else docker | the container tool of `container-build.sh` and `build-from-git.sh` |

### 4. Set up and play

From a clone, after step 3's `make -C linux all gl`, the setup and the start are `linux/install/rs_install.py`:

```sh
python3 linux/install/rs_install.py           # the game, after the setup when there has been none
python3 linux/install/rs_install.py setup     # once: the game from Steam, its DLC, RS Re-ARMed's copy, its code
python3 linux/install/rs_install.py refresh   # later: DLC bought since, and the copy checked
python3 linux/install/rs_install.py status    # what is set up, and where
python3 linux/install/rs_install.py run -- --size 1920x1080   # the game, with arguments for rs-rearmed
python3 linux/install/rs_install.py installer # the installer's window
python3 linux/install/rs_install.py menu      # RS Re-ARMed in the applications menu
python3 linux/install/rs_install.py machine   # what this machine has of what the game needs, for a report
```

The AppImage takes the same commands: `./RS_Re-ARMed-<version>-x86_64.AppImage status`. `setup --game DIR` takes the
Mac game from a folder (a copy from a Mac, say); `--no-download` asks nothing of Steam; `--no-dlc` leaves the DLC.
`--home DIR` (before the command) uses another home folder, and `--steam DIR` another Steam folder (setup, refresh,
run and status take it alike).

| Variable | Default | Meaning |
|---|---|---|
| `RS_NATIVE_HOME` | `$XDG_DATA_HOME/rs-rearmed`, else `~/.local/share/rs-rearmed` | the home folder ([Where things are](#where-things-are)) |
| `RS_STEAM_DIR` | the folder of the Steam that runs, else of the one the copy was made with, else of the installed one used last (the system's, the Flatpak's or the snap's) | Steam's folder, and so which Steam: it is started by its own program |
| `RS_STEAM_EXE` | that Steam's own program (`steam`, `flatpak run com.valvesoftware.Steam`, the snap's `steam`) | a program that stands in for Steam, for a test: it is started, and handed each command on its command line, not through Steam's pipe |
| `RS_DLC_FETCH` | on | `0`: no DLC asked of Steam |
| `RS_ALLOW_ROOT` | off | `1`: run as root all the same, in a container whose root is you (rootless podman's) |
| `RS_REARMED_BIN` | the AppImage's, else the clone's `build/linux/rs-rearmed` | the program to start |

## Game files

The game reads only its own copy, `~/.local/share/rs-rearmed/game/`, so a Steam update, an uninstall or a cleared
download can't break it. The setup makes it with the Mac's tool, as it is (`tools/play-native/gamefiles.py`), from
Steam's download of the Mac game: the game's archives and folders, `metadata`, `Rocksmith.ini`, and from the DLC
downloads the Mac archives, `*_m.psarc`. It also records in `game/.rearmed/steam.env` the DLC the account owns and
the account the game plays as (and the language, where Steam's record of an install of the game names one).

The copy is made as the Mac edition makes one from [Steam's download](../../mac/INSTALL.md#game-files) of a game that
isn't installed in Steam (or from the folder given to the setup), with what differs on Linux:

- **The account.** Steam writes the game's ownership ticket when the game is started through it, which the Mac game
  never is on Linux, and the Mac game is not installed in Steam. Without a ticket or an install (of the Windows
  edition, say) to choose by, as the Mac edition chooses, the copy takes the account Steam last signed in
  (`loginusers.vdf`, which the offline Steam layer plays as too) and records it. To choose another, set `RS_STEAM_ID`
  (a SteamID64 or the number in `Steam/userdata/<number>`) for a refresh:
  `RS_STEAM_ID=<number> ./RS_Re-ARMed-<version>-x86_64.AppImage refresh`.
- **The language** is English, unless `RS_STEAM_LANGUAGE` says otherwise, or Steam's record of an install of the game
  in its own library (`steamapps/appmanifest_221680.acf`, which an install of the Windows edition leaves) names
  another.
- **The saves** are copied once, at the first start, from Steam's own, `userdata/<account>/221680/remote`, for each
  account that has them there, without `crd`. Otherwise the game starts with a new profile.

Each copy or refresh also makes the **Direct Connect overlay**, `game/Update/patcharchives.psarc`, as in the
[Mac edition](../../mac/INSTALL.md#game-files), with the Linux list of Adv Display Settings
([Settings and switches](#settings-and-switches)). The first start of a version whose overlay tool
(`cache_overlay.py`) has changed makes it again, where the Mac installer's Build & Install would have, and so does the
first after **Players** was switched on or off since the overlay was made (3 and 4 have the same files), as on the Mac.

- **Disk use.** Where the file system has clones (btrfs, XFS) and Steam's folder is on the same one, every file is a
  clone, made by the kernel's own call: seconds, and no extra space, though `du` counts the full size. Elsewhere the
  copy is a real one, after a check for room.
- **A Steam library on another drive.** The copy is always in the home folder: a real copy when the drive is another
  file system. Keeping the copy on the game's drive, as the Mac's **Game files** choice does: not yet.
- **Refresh** after new DLC or custom songs: **Refresh Game Files** in the installer, or `refresh`. It has Steam fetch
  the DLC bought since (Steam open and signed in; otherwise it says so and goes on), copies new and changed files,
  removes what the sources no longer have, touches nothing else, and makes the title logo again if a new
  `static.psarc` came. With Steam's download gone the copy keeps the game's files and still takes new DLC.
- **Stopped copies** continue on the next run. `game/.rearmed/manifest.json`, written last, marks a copy complete;
  until then a start says the copy is incomplete and asks for the setup again.

### How the game finds DLC

The game looks in one place only, the `dlc` folder of its own copy (`~/.local/share/rs-rearmed/game/dlc`), when it
starts, as in the [Mac edition](../../mac/INSTALL.md#how-the-game-finds-dlc). The same five points, with what differs
here:

1. **What gets into `game/dlc`.** The setup has Steam download each DLC your account owns as a download of its own
   ([the steps](#the-steps)). A copy or a refresh then takes every `*_m.psarc`, in subfolders too, from those
   downloads and from the `dlc` folder of `steamapps/common/Rocksmith2014` in each Steam library, and nothing else:
   the PC archives, `*_p.psarc`, stay behind. A file the sources no longer have is removed from the copy at the next
   refresh.
2. **Which archives the game shows.** As in the Mac edition, from `game/.rearmed/steam.env`: the DLC your account
   owns, and the AppID of every archive in `game/dlc`.
3. **Custom songs** need the built-in CDLC signature skip, which is on unless you switched it off in Settings and
   switches…. Put them straight into `game/dlc`, as the Mac version, `_m.psarc`: every setup ends by naming that
   folder, the game has them at its next start, whatever AppID they carry, and no refresh removes a song you put
   there. Songs in the `dlc` folder of `steamapps/common/Rocksmith2014` in a Steam library work too: a copy or a
   refresh brings them over.
4. **Songs of the first Rocksmith.** The game shows the ones whose DLC you own, as in the Mac edition. Steam itself
   is not asked on Linux, as Steam for Linux comes without Valve's library to ask it with: Steam's files answer
   (that account's ownership tickets, Steam's package cache, and the first Rocksmith installed by Steam with the DLC),
   and the installer's log says so. On the Bazzite PC the package cache gave what the Mac edition's question to
   Steam gave (3 of 141). `game/.rearmed/rs1-dlc.txt` lists every such DLC with its AppID, its songs and whether it
   counts.
5. **New songs.** **ENUMERATE** in the main menu, which on the Mac takes new archives in while you play, is the same
   code here; not checked on Linux. DLC bought since, and changed or removed songs, need a refresh.

The design, with the game's own calls, is in [DESIGN.md](../DESIGN.md#steam).

### The title logo

The setup makes RS Re-ARMed's logo once, in the copy (`game/static.psarc.rearmed`), with Python and `openssl` alone
(`tools/loadscreen/logo.py`, about four seconds); if it can't, the game shows its own. Each start links
`game/static.psarc` to it, or to the game's own (`static.psarc.original`). A refresh that brings a new
`static.psarc` makes it again. `RS_REARMED=0` (or the branding off in the installer's Settings and switches…) shows
the game's own title logo. The window's title (`Rocksmith 2014 (RS Re-ARMed)`) and the applications menu's name
(`RS Re-ARMed`) stay as they are. More on the logo: [tools/loadscreen](../../../tools/loadscreen/README.md).

## Where things are

In the table, `…` is `~/.local/share/rs-rearmed` (`$XDG_DATA_HOME/rs-rearmed` where that is set; `RS_NATIVE_HOME`
or `--home` for another place), laid out as the Mac app's home is.

| Where | What |
|---|---|
| `~/.local/share/applications/rs-rearmed.desktop` | the applications menu's entry, with its action Installer and Settings (before the setup, a hidden one the installer's window writes for its icon) |
| `~/.local/share/icons/hicolor/scalable/apps/rs-rearmed.svg` | its icon |
| `…/app/RS_Re-ARMed.AppImage` | the copy of the AppImage the menu's entry starts |
| `…/game/` | the game folder the game reads: RS Re-ARMed's own copy of the game files ([Game files](#game-files)) and its `Rocksmith.ini`, with the offline keys forced at every start |
| `…/game/dlc/` | the songs the game has: your DLC, and the place for custom songs ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `…/game/.rearmed/` | the copy's manifest (written last), where it comes from (`source.json`), the Steam facts (`steam.env`: the DLC, the first Rocksmith's DLC found as owned, the language, the account), the first Rocksmith's DLC with their songs (`rs1-dlc.txt`), the setup's `Rocksmith.ini`, and the mark of the version that made the menu overlay (`overlay-tool`) |
| `…/game/static.psarc` | a link each start sets: to `static.psarc.original`, the game's own, or `static.psarc.rearmed`, the [title logo](#the-title-logo) |
| `…/image/Rocksmith2014_x64_decrypted` | the game's code, decrypted, which `rs-rearmed` loads |
| `…/image/libBink2Macx64.dylib` | a copy of the game's video library (RAD's Bink 2), which `rs-rearmed` loads beside it |
| `…/steam/<account>/221680/remote/` | your profiles and progress |
| `…/logs/` | `last-run.log` and `previous-run.log` (the game's), `installer.log` and `previous-installer.log` (the setup's and the refresh's), `netguard.log` (the network guard's refusals), `seed.log` (the saves copied from Steam's) |
| `…/mods/` | mods loaded at startup |
| `…/settings.env` | if you switched any off: the built-in mods switched off ([Settings and switches](#settings-and-switches)) |
| `…/options.env` | if you set any: every other switch set ([Settings and switches](#settings-and-switches)) |
| `…/guitar-input.ini` | if you made one: the guitar input's channel and gain ([Guitar input](#guitar-input)) |
| `…/input-level-calibrated` | made by the game's first calibration: the level saved in your profile counts from then on; delete it to start over ([Guitar input](#guitar-input)) |
| `…/dlc-fetched.json` | the DLC already fetched from Steam, or found to have nothing to fetch, which the next setup or refresh skips |

On the first start your Steam saves are copied once into `steam/`, without `crd` (stored Ubisoft credentials).
RS Re-ARMed never writes your Steam saves.

Every start of the game writes `logs/last-run.log` (all of the game's output; a copy of it where the output goes to a
terminal), and every setup or refresh writes `logs/installer.log`, however it runs. Each starts with the version and,
in a packaged build, the commit it was built from (`RS Re-ARMed v<version> (<commit>) on Linux`; the installer's
`RS Re-ARMed Installer v<version> (<commit>) on Linux`), and the run before each is kept as `previous-run.log` and
`previous-installer.log`.

## Playing

Start **RS Re-ARMed** from the applications menu. It runs offline: no Steam client, no Ubisoft login, no network.
Enter on the title screen goes straight to the profile list. Custom songs (CDLC) load as they are, in their Mac
version, `*_m.psarc`: put them in `game/dlc` ([How the game finds DLC](#how-the-game-finds-dlc)). Changed or removed
songs and new DLC need a [refresh](#game-files).

One game runs at a time. Each start forces `[Net] AutoLogin=0` and no browser in the copy's `Rocksmith.ini`, which
otherwise keeps what the game saved.

### Keys

The game takes the keyboard as on the Mac: each key by its place, as the Mac's key there, with the character your
layout types. Space, Enter, Esc, Tab, Backspace, Delete, the arrows, F1-F12, Home, End, Page Up, Page Down, the
letters, digits, punctuation and the keypad reach the game, and Ctrl as the Mac's Control (Path/Input at the main
menu), and the mouse's left and right buttons and its wheel. The window must be in front. F11 and Alt+Enter are the
window's ([Window modes](#window-modes)), not the game's.

| Game prompt | Press |
|---|---|
| ENTER | Enter |
| ESC | Esc |
| DELETE (for example "Skip Tuner") | **Delete** (not Backspace) |
| SPACE / TAB | the same keys |
| CTRL (Path/Input) | Ctrl |

From the title to a song: Enter (title), Enter (profile, or New profile), Enter (LEARN A SONG), Enter (the song),
Enter (Play Song), then tune, or skip with Delete and Enter on "Yes, continue without tuning".

### Window modes

F11 or Alt+Enter switches between full screen and a window, as Shift-Command-F does on the Mac, and so does the
desktop's own way into full screen (its shortcut or a window rule): the game is told either way. The game's own
Windowed Mode setting (Visual Settings) is followed at the start; `RS_FULLSCREEN=1` or `0` forces full screen or a
window at every start. Full screen covers the display the window is on. On Wayland the desktop chooses where a window
opens; with rearmed-mods' Start On Secondary Monitor, full screen opens on the display it names, and on X11 a window
does too.

The window starts at 1280 x 720 and can't be made smaller than 800 x 600. Drag the edges to resize: the new size, in
pixels, becomes the game's resolution, and the window takes any shape (`RS_WINDOW_ANY_SHAPE=0` keeps it at 16:9). The
game follows the shape itself, as in the [Mac edition](../../mac/INSTALL.md#window-modes). The pointer hides when it
rests and comes back when it moves.

### Renderer

OpenGL only: the renderer's library (`libRSOpenGL`, the Mac's OpenGL path) on the system's OpenGL through EGL,
which answers the game as every Mac's OpenGL does (version 2.1, with Apple's list of extensions), so the game takes
the paths it takes on a Mac. There is no Metal renderer, so no choice, no fallback and no `renderer` file. The
Metal renderer's picture switches are done on OpenGL here (render scale, sharper upscaling, sharpening, full
resolution, anti-aliasing, texture filtering, low-latency presentation, and the performance overlay as MangoHud),
but not its colour choice ([Settings and switches](#settings-and-switches)).

`logs/last-run.log` names the graphics card, its driver and the window system
(`[rs-rearmed] graphics: …, by … (OpenGL …); the window through …`). On a laptop with two graphics cards, the
applications menu's entry asks the desktop to start the game on the dedicated one (`PrefersNonDefaultGPU`).

### Audio latency

1. In the game's Audio settings, set the audio engine setting to 1, then restart the game. If the sound crackles,
   use 2. The game's default is 4.
2. Listen through headphones or an audio interface.
3. Use PipeWire, with an audio interface on its **Pro Audio** profile (in the desktop's sound settings), and turn on
   **Lower guitar latency** (`RS_AUDIO_INPUT_LEAN=1`) in Settings and switches.
4. With a USB interface or the Real Tone Cable, turn on **Steady latency for USB audio** (`RS_AUDIO_USB_STEADY=1`) as
   well. The installer's window suggests it while a USB audio device is plugged in, until you answer (Turn On or No
   Thanks). Turning it on writes a WirePlumber rule,
   `~/.config/wireplumber/wireplumber.conf.d/51-rs-rearmed-usb-audio.conf`, that runs USB audio devices on PipeWire's timer without its handling of USB's batch transfers, and restarts
   WirePlumber (other sound stops for a moment); turning it off removes the rule. On Pro Audio, PipeWire otherwise
   queues a period more for the interface's output in most starts (2.7 ms at 128 frames); on a Steam Deck, whose
   profiles are not Pro Audio, it is the batch handling that adds the most. It needs WirePlumber 0.5 or later, and
   applies to every program using those devices. With the rule in place each start turns on **Render sound when it is
   needed (trial)** (`RS_AUDIO_ONE_CALLBACK=1`) unless that is set. Together they took the Blender's 22.7 ms to 20.1
   in every start on a PC, and on a Steam Deck 34.1 ms to 25.5, or to 21.1 with step 5; the Real Tone Cable on the
   Deck 32.5 ms to 24.5, or to 22.2 with step 5 ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). Switch them off if
   the guitar ticks or drops out.
5. Where PipeWire's smallest block is larger than the game's (SteamOS: 256 frames, against the game's 128), turn on
   **Lower PipeWire's minimum buffer while playing** (`RS_AUDIO_MIN_QUANTUM=1`): each start lowers PipeWire's minimum to
   the game's buffer, and puts it back when the game ends (`logs/last-run.log` says both). It applies to every program
   playing meanwhile. By hand it is `pw-metadata -n settings 0 clock.min-quantum 128`, which lasts until PipeWire
   restarts.

The setting is `LatencyBuffer` in the copy's `Rocksmith.ini`: the game's output buffer in steps of 256 frames
(5.3 ms). Each start keeps it, and sets it to `RS_LATENCY_BUFFER` when that is set. The buffer asked of the sound
system is `RS_AUDIO_FRAMES` (default 256; 128 at `LatencyBuffer=1`); the sound system may use a larger one.

**Sound** goes through the first of PipeWire, JACK and PulseAudio that is running, else straight to the sound cards
through ALSA; **Sound system** in Settings and switches (`RS_AUDIO_BACKEND=pipewire`, `jack`, `pulse` or `alsa`)
chooses one. Each server's part is a library of its own beside the program, used where that server's library is
installed, so the game starts on any of them; `logs/last-run.log` says which it used (`[audio] sound through …`).

| Sound system | Delay, measured on the Bazzite PC | Notes |
|---|---|---|
| PipeWire | 15.6 ms through the game alone; through a 12-channel USB mixer and a cable from its output to an input: 27.1 to 30.2 ms on the mixer's default profile, 25.4 ms on its Pro Audio profile, 22.7 ms on Pro Audio with Lower guitar latency | recommended |
| JACK | not measured | the server must run at 48,000 Hz, or the game goes on to the next sound system; the cards JACK doesn't have (the Real Tone cable, mostly) are read through ALSA beside it, on their own clock |
| PulseAudio | 31.6 ms through the game alone (PipeWire's PulseAudio service, at 64 frames) | works, with more delay; through PulseAudio itself the guitar can lag or crackle in some starts ([Known issues](../INSTALL.md#known-issues)) |
| ALSA (exclusive mode) | through the same mixer and cable: 22.0 to 25.3 ms at 64 frames, 28.0 to 29.7 ms at 128 | other programs have no sound on the game's cards while it runs |

"Through the game alone" is `linux/latency_test.py`: a second copy of the game between two made-up PipeWire devices,
at audio engine setting 1. The figures through the mixer are clicks sent round the cable, a separate start of the
game each; on the default profile PipeWire runs the interface's input and output on two clocks, and where they fall
against each other changes at each start. A player's delay, pluck to sound, through the same mixer in the Tone
Designer (`tools/latency/loop_test.py`): 23.3 ms on Linux on the Pro Audio profile, and 22.9 ms on the Mac edition.
How they were measured: [PERFORMANCE.md](../PERFORMANCE.md).

**Exclusive mode** (`RS_AUDIO_EXCLUSIVE=1`, the installer's Exclusive mode, or `ExclusiveMode=1` in the
`[Audio]` section of the copy's `Rocksmith.ini`, the Windows game's own line) opens the game's cards through ALSA on
any sound system, taken from the sound server for as long as the game runs (PipeWire, PulseAudio and JACK all let
them go). It plays on the audio interface the guitar is on (a USB card that records and plays), else on the
computer's own card; the installer's **ALSA output** (`RS_AUDIO_EXCLUSIVE_OUTPUT`) chooses another from the outputs
this computer has, a monitor's HDMI or DisplayPort output with the monitor's name. A graphics card's sound has an
output for each of its HDMI and DisplayPort connectors and no device 0; given such a card alone, the game plays on
the output a monitor is connected to, and the log says which. At 128 frames it keeps two periods in the card where PipeWire keeps about one; at 64
(`RS_AUDIO_FRAMES=64`) it comes out as PipeWire on Pro Audio. It is a way to a low delay where the sound system
offers no Pro Audio profile for the interface. After a dropout past its first seconds, exclusive mode keeps one
more period queued for the rest of the run; the log says when.

Systems differ. On a Steam Deck (SteamOS 3.9, whose PipeWire works in blocks of at least 256 frames and had no Pro
Audio profile for the mixer), the same mixer and cable measured 37.5 ms as SteamOS ships, 29.2 ms at a smallest
block of 128 frames and 26.5 ms at 64; in exclusive mode 30.2 ms at 128 frames and 24.5 ms at 64, and 27.9 ms at
128 after a change to exclusive mode's buffer the next day. With Steady latency for USB audio and the render in the
output's callback (steps 4 and 5): 25.5 ms at SteamOS's 256 frames, and 21.1 ms at 128; through the Real Tone Cable
24.5 and 22.2 ms, against 32.5 ms as SteamOS ships. The settings for a Deck are under
[On a Steam Deck](#on-a-steam-deck).

### Guitar input

As in the Mac edition ([Guitar input](../../mac/INSTALL.md#guitar-input)), from the same code
(`shims/coreaudio/rs_audio_input.c`): the list with each channel of an audio interface as an input of its own, the
calibration that can boost a quiet input, the per-device `Channel` and `GainDb`, and the `RS_AUDIO_INPUT…` switches.
What differs on Linux:

- The file is `guitar-input.ini` in the home folder, `~/.local/share/rs-rearmed/guitar-input.ini`, not the Mac's.
- A device's name, the section's in the file, is its sound card's, as ALSA names it; the game lists it as
  `<name> channel 5`. The Real Tone cable is "Rocksmith USB Guitar Adapter", the name the game knows it by.
- An audio interface is a USB card that plays as well as records. A USB microphone is not one.
- The level the game sets: the cable's is its own capture control, as on the Mac; any other input's is a gain of
  RS Re-ARMed's, which counts once calibration has run (`input-level-calibrated` in the home folder).
- With PipeWire, an input that comes or goes while the game runs is told to the game.
- Not released yet: in the Mac game, the list of Microphone and Direct Connect leaves the Real Tone cable out, as on the
  Mac. In both games the second input of a name is listed as "NAME 2", also as on the Mac. On Linux that isn't only two
  identical interfaces: a laptop's two microphones share one name, and so do the inputs some interfaces are split into.
  A section of `guitar-input.ini` has the name without that number, and counts for every device of the name.

Played with a Real Tone cable and with a 12-channel USB mixer, which the game lists as "Blender channel 1" to
"channel 10".

### Two players

As in the Mac edition ([Two players](../../mac/INSTALL.md#two-players)), from the same code.

### Three and four players

As in the Mac edition ([Three and four players](../../mac/INSTALL.md#three-and-four-players)), from the same code:
a beta, on by default, and played on Linux too, with Real Tone Cables among the inputs. A microphone is chosen as there
([A microphone](../../mac/INSTALL.md#a-microphone)); none has been played here. Learn & Play (not released) has the beta
as well, with its own **Players** on its settings page. What is left is in [PLAN.md](PLAN.md#next-work).

#### Turning it off

In **Settings and switches**, set **Players** to **2 (off)** under Multiplayer, Save, and start the game again ([as on
the Mac](../../mac/INSTALL.md#turning-it-off)). Nothing of this then runs, and that start makes the game's own menus
again. By hand it is the line `RS_MODS_PLAYERS=2` in `~/.local/share/rs-rearmed/options.env` (Learn & Play's:
`learn-play/options.env` in that folder).

### On a Steam Deck

These are the settings of a session played on a Steam Deck (SteamOS 3.9) through a 12-channel USB mixer, which
played as well as on a PC. On that Deck the delay from the guitar to the sound measured 21.1 ms through the mixer and
22.2 to 23.2 ms through the Real Tone Cable, against 34 to 38 ms and 32.5 to 37.9 ms as SteamOS ships
([Audio latency](#audio-latency)).

In the game, set the audio engine setting to 1 ([Audio latency](#audio-latency), step 1). In Settings and switches:

| Setting | Value | Why |
|---|---|---|
| Output device buffer (`RS_AUDIO_FRAMES`) | 128 | smaller blocks of sound, less delay |
| Lower guitar latency (`RS_AUDIO_INPUT_LEAN`) | On | no spare buffer of guitar input |
| Steady latency for USB audio (`RS_AUDIO_USB_STEADY`) | On | with an audio interface or the Real Tone Cable; it turns on the next one too |
| Render sound when it is needed (trial) (`RS_AUDIO_ONE_CALLBACK`) | On | each block of sound made with the newest guitar input |
| Lower PipeWire's minimum buffer while playing (`RS_AUDIO_MIN_QUANTUM`) | On | SteamOS keeps PipeWire's buffers at 256 frames or more; this lowers the minimum to the game's 128 while the game runs |
| Render scale (`RS_METAL_SCALE`) | 75% | less graphics work |
| Sharper upscaling (`RS_METAL_UPSCALE`) | Off | |
| Low-latency presentation (`RS_METAL_DRAWABLES`) | On (2) | |
| Multithreaded GL engine (`RS_GL_MTENGINE`) | On | |
| Performance overlay (`RS_METAL_HUD`) | as you like | MangoHud's frame rate and load, which SteamOS has |

The picture settings are the ones that session used; its frame rate was not measured. They come from one Deck,
with one mixer and the cable. If the sound crackles or drops out, turn off Lower PipeWire's minimum buffer while
playing first, then Render sound when it is needed.

In Game Mode, with the game added to Steam as a non-Steam game, the same settings hold, and two things differ:

- **Wi-Fi power management off.** With it on, as SteamOS has it, the driver of the LCD model's Wi-Fi (Realtek's,
  `rtw88`) holds a processor for up to 4 ms at a time while it sends, and the game's sound threads, which have to run
  every 2.7 ms, wait for it. In Game Mode, where Steam keeps the network busier than on the desktop, a thread like
  theirs was held up 16 times by more than 1 ms in 3 minutes, and the sound dropped out; with power management off, not
  once by more than 0.35 ms, and the same song played without a glitch. Turn it off in Steam: Settings, System, Enable
  Developer Mode; then Settings, Developer, Enable Wi-Fi Power Management off. SteamOS keeps that in NetworkManager's
  settings, so it holds after a restart. Or, to have it off only while the game runs, turn on **Wi-Fi power saving off
  while playing** (`RS_WIFI_POWER_SAVE_OFF`) in Settings and switches. Since SteamOS keeps the setting, a run that ends
  without switching it on again (the battery ran out, the session was killed) would leave it off: the next start of
  the game switches it on again and says so in its log ("left off by an earlier run"). Not tried: the OLED model, whose
  Wi-Fi is another maker's.
- **The performance overlay is Steam's.** Under gamescope, Performance overlay (`RS_METAL_HUD`) shows nothing:
  gamescope gives MangoHud a configuration that hides it, for Steam's own overlay. Use the Performance Overlay Level
  in the Quick Access menu instead.

## Settings and switches

Every `RS_*` switch below is set in the installer (**Settings and switches…**, also the applications menu's
Installer and Settings), except `RS_NATIVE_HOME` and `RS_MODS_PATH`, and the diagnostics switches in
[TESTING.md](../TESTING.md#diagnostics). The page has the Mac installer's switches, keys, titles and groups
([linux/install/rs_settings.py](../../../linux/install/rs_settings.py), which a test holds to the Mac installer's
source), without the ones about something Linux has not got (Metal's colour choice, CoreAudio's device scan,
Learn & Play's desktop size), and with seven of Linux's own: **Sound system**, **Exclusive mode**, **ALSA
output**, **Render sound when it is needed (trial)** (`RS_AUDIO_ONE_CALLBACK`), **Steady latency for USB audio**
(`RS_AUDIO_USB_STEADY`), which also writes or removes a WirePlumber rule as it is saved, **Lower PipeWire's minimum
buffer while playing** (`RS_AUDIO_MIN_QUANTUM`) ([Audio latency](#audio-latency)), and **Wi-Fi power saving off while
playing** (`RS_WIFI_POWER_SAVE_OFF`) ([On a Steam Deck](#on-a-steam-deck)). Two have Linux's names: **Full
resolution** (`RS_METAL_RETINA`) and **Sharper upscaling**
(`RS_METAL_UPSCALE`). **Reset to Defaults** sets every control on the page back to its default; **Save** writes the
files.

Under each option is one line: what it is for, and whether to use it. The ⓘ after it has the whole description, on
hover, or at a click or a touch in a bubble that also names the option's key and file. The groups are the Mac's, with
the switches tried for less delay or a lighter picture in them rather than under Advanced, where the Mac keeps them:
**ALSA output**, **Calibration boost**, **Lower guitar latency**, **Drop stale guitar input** and **Real-time audio
thread** in Audio and guitar input, **Render scale**, **Texture filtering**, **Low-latency presentation** and
**Multithreaded GL engine** in Picture. Advanced has the rest: the guitar input's file and list, the Steam account's
settings and the logs.

The page writes the built-in mods to `settings.env` and every other switch to `options.env` in
`~/.local/share/rs-rearmed/` (or the home folder it was opened with), which every start reads; without the files
everything is the game's own setting. The files are the Mac's, line for line: lines of `KEY=0` or `KEY=1` for the
built-in mods and the other on/off switches, and `KEY=value` for the rest, `#` for a comment, the first line of a key
counting. Other keys are ignored; a switch the Linux build has not got is passed on and does nothing. The top of
`logs/last-run.log` says what was used (`[settings] …`, `[options] …`), with a `[steam]` line for how many of the first
Rocksmith's DLC count as owned.

```
RS_MODS_INTRO=0
RS_REARMED=0
```

```
RS_AUDIO_BACKEND=pipewire
RS_AUDIO_INPUT_LEAN=1
```

Every switch is an environment variable, and a start passes on the environment it was started with: a variable set
there wins over both files (and the log says so, `… not used: the environment has …`):

```sh
RS_FPS=30 ./RS_Re-ARMed-<version>-x86_64.AppImage run
```

**In the game.** OPTIONS → ADV DISPLAY SETTINGS lists eleven of the switches after the game's own rows: FRAME RATE,
ANY WINDOW SHAPE, MULTITHREADED GL ENGINE, LOW LATENCY, SHARPER UPSCALING, FULL RESOLUTION, RENDER SCALE, SHARPENING,
ANTI-ALIASING, TEXTURE FILTERING and PERFORMANCE OVERLAY (the Mac edition's thirteen without RENDERER and COLOR, two of
them under Linux's names). A change is written to `options.env`, as the installer writes it. LOW LATENCY, SHARPENING,
ANTI-ALIASING and TEXTURE FILTERING take effect at once, the others the next time the game starts. A switch the
environment sets to another value than `options.env` shows that value, greyed, with SET FOR THIS SESSION; LOW LATENCY
is greyed at a fixed FRAME RATE, and SHARPER UPSCALING with the render scale at 100% or more. They come with the menu
overlay, so not with `RS_MODS_OVERLAY=0`. Learn & Play (not released) lists the same rows in the same words, and its
PERFORMANCE OVERLAY is MangoHud too.

Each row is a switch set away from its default, and what that does on Linux.

| Switch | Default | What |
|---|---|---|
| `RS_MODS_BYPASS=0` | on | the CDLC signature skip, a rewrite of [RSBypass](https://github.com/aik002/RSBypass), off: custom songs are not listed |
| `RS_MODS_FIXES=0` | on | the [rs-mac-fixes](https://github.com/glebb/rs-mac-fixes) behaviours off: large song libraries load more slowly, and the extra keyboard keys, the End key in menus and the higher open-file limit go |
| `RS_MODS_BUDGET_MS=N` | 16 | the time per frame for mounting DLC archives, in ms (the Mac edition's default is 50); 0 mounts one per frame and asks every file question of the whole file system, as the game does |
| `RS_MODS_INTRO=0` | on | the intro screens play |
| `RS_MODS_AUTOSAVE=0` | on | the Auto Save warning shows after profile select |
| `RS_MODS_OVERLAY=0` | on | the game reads `cache.psarc` alone, without the overlay: no DIRECT CONNECT, SHOP instead of ENUMERATE and UPLAY instead of EXIT GAME, and no rows of RS Re-ARMed's in Adv Display Settings ([Game files](#game-files)) |
| `RS_MODS_MULTIPLAYER=0` | on | [two players](#two-players): Player 2 on a Real Tone cable only |
| `RS_MODS_PLAYERS=2`, or `3` | 4 | Players: `2` turns [three and four players](#three-and-four-players) (a beta) off, `3` is up to three. Needs the menu overlay and any input for Player 2, so it is off with `RS_MODS_OVERLAY=0` or `RS_MODS_MULTIPLAYER=0`; the first start after it is switched on or off makes the overlay again |
| `RS_MODS_PLAYERS_VIEW=normal` | optimized | Highways side by side, with three or four players: the game's own view of each, whole and smaller, in place of [the optimized one](../../mac/INSTALL.md#three-and-four-players), which is closer, fills the player's part of the screen and moves as little as it can |
| `RS_REARMED=0` | on | the game's own title logo ([The title logo](#the-title-logo)); set for a setup or refresh, no logo is made |
| `RS_MODS_FRAME_RATE=0` | on | calibration and the tuner count in frames, as in the original, which goes wrong above 60 Hz |
| `RS_MODS_GUITARCADE_SKIP=0` | on | a Guitarcade game's tuner has no Skip Tuner, as in the original |
| `RS_MODS_MENU_RETRY=0` | on | a menu asked for before the game's file index has its file is not asked for again, as in the original: the screen can stay white for good |
| `RS_MODS_ARRANGEMENTS=0` | on | Learn a Song's page fills a slot for every arrangement of a song, as in the original: a song with more than five crashes it |
| `RS_MODS_LOG=1` | off | log what the built-in fixes apply to `logs/last-run.log` |
| `RS_STEAM_DLC=LIST`, or `none` | your DLC, and the AppID of every archive in the copy's `dlc/` | only these AppIDs (or none) count as the game's DLC, in place of the list the copy keeps. For tests ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `RS_STEAM_ID=N` | the account the copy recorded: on Linux mostly the one Steam last signed in | the Steam account the game plays as ([Game files](#game-files)) |
| `RS_STEAM_LANGUAGE=NAME` | English, or Steam's record of an install of the game | the game's language, as Steam names it (`german`; [Game files](#game-files)) |
| `RS_STEAM_OWNED=LIST` | none | AppIDs of the first Rocksmith's DLC that count as owned beside the ones a copy or refresh found. For tests: a copy finds the DLC you own, so no player needs it ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `RS_STEAM_PERSONA=NAME` | the name of the account Steam last logged in, else `Player` | the player name the game gets from Steam |
| `RS_METAL_RETINA=1` | off | Full resolution: on a desktop scaled above 100%, the game draws every pixel of the screen, which can take up to four times the graphics work; off, the desktop enlarges the picture. At 100% it makes no difference |
| `RS_METAL_SCALE=N` | 100 | the game renders at N% of the window's size, 50-200. Below 100 each frame is scaled up to the window: less graphics work for a softer picture, menus and text too. Above 100 it is drawn larger and scaled down (supersampling): a cleaner picture for more graphics work. On the Bazzite PC's Radeon at 1920 x 1080, the Tone Designer at 60 frames a second kept the GPU busy 36% of the time at 100%, 72% at 150% and 99% at 200% |
| `RS_METAL_UPSCALE=0` | on | Sharper upscaling off: below a render scale of 100%, a plain bilinear scale instead of a bicubic one |
| `RS_METAL_ANISO=N` | 16 | the least anisotropic filtering of mipmapped textures, 1-16 (at most what the driver has); 1 keeps the game's own |
| `RS_METAL_MSAA=N` | 1 (off) | MSAA on the game's 3D picture: 2, 4 or 8. Off by default on Linux, unlike the Mac's 4: graphics built into the processor pay for it |
| `RS_METAL_SHARPEN=N` | 0 | sharpen the picture on the screen by N%, 0-100, after any scaling (at 100% on the Bazzite PC at 1080p, 6 points more of the GPU's time) |
| `RS_METAL_DRAWABLES=2` | the driver's own queue | low-latency presentation: with vsync, each frame is finished before the next one starts, so none waits in a queue |
| `RS_METAL_HUD=1` | off | MangoHud over the game, where it is installed: the frame rate, frame times, and the processor's and graphics' load; with NVIDIA's driver without the graphics' readings, which make the picture hitch once a second there (`MANGOHUD_CONFIG=read_cfg,gpu_stats=0`: MangoHud's own settings file, without them), unless `MANGOHUD_CONFIG` is set |
| `RS_WINDOW_ANY_SHAPE=0` | on | a window keeps 16:9, as in the original ([Window modes](#window-modes)) |
| `RS_FULLSCREEN=1`, or `0` | the game's setting | full screen, or a window, at every start |
| `RS_FPS=N` | the display's rate | a fixed frame rate, a whole number from 1 to 1000, with vsync off |
| `RS_GL_MTENGINE=1` | off | Mesa's multithreaded OpenGL: the game's drawing calls carried out on a thread of the driver's |
| `RS_AUDIO_BACKEND=NAME` | the first that is running | the sound system: `pipewire`, `jack`, `pulse` or `alsa` ([Audio latency](#audio-latency)) |
| `RS_AUDIO_EXCLUSIVE=1` | off, or `ExclusiveMode` in `Rocksmith.ini` | exclusive mode: the game takes its sound cards through ALSA ([Audio latency](#audio-latency)) |
| `RS_AUDIO_EXCLUSIVE_OUTPUT=CARD[,DEVICE]` | the interface the guitar is on, else the computer's own card | where the game plays with ALSA: a card by its number, its id (the word in brackets in `/proc/asound/cards`) or a part of its name, and one of its outputs (`/proc/asound/pcm`); without one, device 0, or on a graphics card the HDMI or DisplayPort output a monitor is connected to. The installer's list writes `ID,DEVICE` (`NVidia,3`); `hw:1,3` is taken too |
| `RS_AUDIO_FRAMES=N` | 256; 128 at `LatencyBuffer=1` | the buffer asked of the sound system, in frames (32-4096); 0: the game's own ([Audio latency](#audio-latency)) |
| `RS_LATENCY_BUFFER=N` | the game's setting | the game's `LatencyBuffer`, 1-16, which each start then writes ([Audio latency](#audio-latency)) |
| `RS_AUDIO_RT=0` | on | the game's audio thread is not a real-time thread |
| `RS_AUDIO_INPUT_TRIM=0` | on | stale guitar audio is not dropped |
| `RS_AUDIO_INPUT_LEAN=1` | off | Lower guitar latency: no spare buffer of guitar input, 2.7 ms less delay at 128 frames, with PipeWire and JACK; best where the input and the output share one clock (an interface on Pro Audio). A start whose timing keeps finding the buffer late takes the spare back, until it has gone unneeded for half a minute. With PulseAudio, exclusive mode and ALSA the guitar input keeps no spare buffer anyway (it is handed to the game as the output asks) |
| `RS_AUDIO_INPUT_HAND_OVER=0` | on | with PulseAudio, exclusive mode and ALSA, the guitar input handed to the game as it comes, as with PipeWire and JACK, not kept and handed over as the output asks ([DESIGN.md](../DESIGN.md#audio)) |
| `RS_AUDIO_ONE_CALLBACK=1` | off; on with `RS_AUDIO_USB_STEADY`'s rule in place, and with PulseAudio (`=0`, or Off in the window, turns it off there) | Render sound when it is needed (trial): the game's sound engine renders in the output's own callback, a block when it is needed, rather than on its own thread a period ahead: 2.7 ms less delay at 128 frames, through an interface on Pro Audio with `RS_AUDIO_USB_STEADY` ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)) |
| `RS_AUDIO_MIN_QUANTUM=1` | off | Lower PipeWire's minimum buffer while playing: where PipeWire's minimum quantum (`clock.min-quantum`) is larger than the game's buffer, each start lowers it to the game's and a helper of the launcher's puts it back when the game ends ([Audio latency](#audio-latency)) |
| `RS_WIFI_POWER_SAVE_OFF=1` | off | Wi-Fi power saving off while playing: where steamos-manager has it on, each start switches it off (as Steam's developer setting Enable Wi-Fi Power Management does) and a helper of the launcher's switches it on again when the game ends; after a run that ended without it (power lost, the session killed), the next start does ([On a Steam Deck](#on-a-steam-deck)) |
| `RS_AUDIO_USB_STEADY=1` | off; the window suggests it while a USB audio device is plugged in | Steady latency for USB audio: saving it writes a WirePlumber rule (PipeWire's timer, without USB's batch handling, for USB audio devices) and restarts WirePlumber; off removes it. A lower delay, the same at every start, with an interface or the Real Tone Cable ([Audio latency](#audio-latency)) |
| `RS_AUDIO_INPUT…`, `RS_AUDIO_CHANNEL_ENTRIES=N` | | the guitar input's channel, gain, level and list: [Guitar input](#guitar-input) |
| `RS_AUDIO_STABLE_UIDS=0` | on | the game's own device scan, which opens each input again whenever a device comes or goes |
| `RS_AUDIO_LOG=1` | off | log the audio setup to `logs/last-run.log` |
| `RS_STEAM_LOG=1`, `RS_FILE_LOG=1` | off | log the offline Steam layer's calls, and the files a mod serves, to `logs/last-run.log` |
| `RS_LOAD_MODS=0`, `RS_MODS_PATH=PATH` | every `.so` in `mods/` | no mods; another folder of mods, or one library (in the environment only) |
| `RS_NATIVE_HOME=DIR` | `~/.local/share/rs-rearmed` | another folder for the game files, settings, saves, logs and `guitar-input.ini`, as `--home DIR` |

Not in the Linux build: `RS_METAL_COLORS` (the Metal renderer's colour choice), `RS_GL_BACKEND` (OpenGL is the only
renderer), `RS_AUDIO_SET_RATE`, `RS_AUDIO_RS_NAMES` and `RS_AUDIO_INPUTS_FIRST` (CoreAudio's device scan),
`RS_AUDIO_FAKE_INPUT`, `RS_AUDIO_FAKE_CABLES` and `RS_AUDIO_FAKE_GAIN_DB` (the Mac's test input and cables), and
`RS_D3D9_DISPLAY` (Learn & Play's). Learn & Play's page has two of them, `RS_AUDIO_RS_NAMES` and `RS_D3D9_DISPLAY`
([below](#learn--plays-settings-and-switches)).

Without a switch: the offline Steam layer (`libsteam_api` with no client, saves in `steam/`), the game's own network
calls refused, the network guard in the program, the Uplay sign-in prompt skipped, and the offline keys in
`Rocksmith.ini`. Diagnostics switches: [TESTING.md](../TESTING.md#diagnostics).

Mods: every `.so` in `~/.local/share/rs-rearmed/mods/` is loaded at startup, in name order, and survives a new version
(`RS_LOAD_MODS=0` starts without them; `RS_MODS_PATH` loads another folder or one library). A mod is a shared library
built against `tools/ws7/recomp/runtime/rc_mod.h`, with the same names and hook points as on the Mac, but a Linux build
of its own: a Mac `.dylib` does not load here. `linux/test/mods/test_mod.c` is a small one, with its build line. Mods
load only behind the network guard, which is linked into the program and logs its refusals to `logs/netguard.log`, and
only with its system-call filter in force, which holds for a program a mod starts too (no socket but a local one; no
sandbox, though: a service outside it, asked over a local socket, can still go online): where the filter can't be set,
the game runs without mods and says so (`[rc] mods not loaded`, as Learn & Play without its guard). How mods hook the
game: [DESIGN.md](../DESIGN.md#built-in-fixes-and-mods); which mods have a Linux build: [Known
issues](../INSTALL.md#known-issues).

### Learn & Play's settings and switches

Not released. With **Game: Learn & Play** chosen, **Settings and switches…** opens Learn & Play's own page, laid out
as this one. It writes `settings.env` and `options.env` in `learn-play/`, which its program reads at every start, as
the Mac's Learn & Play app does (the `[settings]` and `[options]` lines of `learn-play/logs/last-run.log`). The Mac
game's files are not touched.

It has the same built-in mods (**Faster loading and other fixes** in Learn & Play's words, with no keyboard keys of
the Mac game's), and the switches its program reads on Linux:

- the Mac installer's Learn & Play switches, with **Rocksmith device names** (`RS_AUDIO_RS_NAMES`: only the Real Tone
  Cable is called Rocksmith) and **Desktop size** (`RS_D3D9_DISPLAY`, under Advanced);
- **Players** (`RS_MODS_PLAYERS`, up to 4 by default, a beta) and **Highways side by side** (`RS_MODS_PLAYERS_VIEW`), as
  for the Mac game ([Three and four players](#three-and-four-players)). The first start after a change of Players makes
  the menus again, which takes some seconds;
- **Multithreaded GL engine** (`RS_GL_MTENGINE`) and **Performance overlay** (MangoHud), as on the Mac game's page;
- **Latency buffer** (`RS_LATENCY_BUFFER`), as on the Mac game's page: each start writes it into
  `learn-play/userdata/game/Rocksmith.ini` (`[Audio] LatencyBuffer`). Empty: the game's own setting, which you can also
  change in its Audio settings;
- six of Linux's own: **Sound system**, **Exclusive mode**, **ALSA output**, **Render sound when it is needed
  (trial)** (`RS_AUDIO_ONE_CALLBACK`; Automatic: on with PulseAudio), **Lower PipeWire's minimum buffer while playing**
  (`RS_AUDIO_MIN_QUANTUM`; it does nothing for sound in exclusive mode) and **Wi-Fi power saving off while playing**
  (`RS_WIFI_POWER_SAVE_OFF`). The last two are put back when the game ends, as for the Mac game.

**Exclusive mode** is a choice of three: by default it follows `ExclusiveMode` in Learn & Play's `Rocksmith.ini`,
which is on as the Windows game comes, so the game takes its sound cards through ALSA unless **Off**
(`RS_AUDIO_EXCLUSIVE=0`) is chosen. **Texture filtering** is read but not yet seen working in a game.

Not on the page:

- **Lower guitar latency**, **Stable device identities** and **Set devices to 48 kHz**: they belong to the Mac game's
  sound. Learn & Play's input is its own stream's ring, it copies a device's identity, and its sound is always 48 kHz.
- **Steady latency for USB audio**: a WirePlumber rule for every program, which the Mac game's page writes or removes.
  Where it is on, Learn & Play has it too.

## iPhone and iPad

Not applicable: the iPhone and iPad app (experimental, not released, [ios/README.md](../../../ios/README.md)) is the Mac
and Learn & Play editions' arm64 code, built and put on the device from a Mac install of either, and this edition runs
the Mac game's x86-64 code on a PC. See [the Mac edition's section](../../mac/INSTALL.md#iphone-and-ipad).

## Update and uninstall

- **Update**: the installer's window asks GitHub for the newest release when it opens, and when there is a newer one it
  shows **Version … is available**, a link to the release's page; it doesn't replace itself. Download the new AppImage,
  or build again (`sh build-from-git.sh` updates the source and builds), then open the new AppImage once: with the game
  set up it opens the installer's window, and the applications menu's copy in `app/` becomes that version (from a
  terminal: `./RS_Re-ARMed-<version>-x86_64.AppImage menu`). Its first start makes the copy's menu overlay again where
  the tool for it changed ([Game files](#game-files)). Your saves and the game files are kept. A build from git has
  the version of the last release, and the window names a newer one when there is one. On
  x86-64 nothing is downloaded or built again for the Mac game: its code runs as it is.
- **Learn & Play** (not released): the first start after an update links its program again with the new AppImage's
  part, in seconds, from what the last build kept. When the new version changed the translator, the hook tables, the
  runtime's headers or the list of built-in fixes, the link is refused: a window says so, the program linked before
  starts instead, with the menus it had, and **Install Again** with **Game: Learn & Play** builds it anew, with the
  game files kept. A build folder on another disk, given to `setup --learn-play` with `RS_BUILD_DIR`, is kept for later
  starts and installs (`learn-play/build-dir`): with its disk not connected, both ask for it. The build folder's path can't have a space in
  it; where RS Re-ARMed's own folder has one, the setup says how to give the build another. If you no longer have the
  disk, delete `learn-play/build-dir`, and the next install builds in RS Re-ARMed's own folder.
- **New DLC or custom songs**: a [refresh](#game-files).
- **Uninstall**: where **Steady latency for USB audio** is on, switch it off first in Settings and switches, which
  takes away its rule for WirePlumber (or delete `~/.config/wireplumber/wireplumber.conf.d/51-rs-rearmed-usb-audio.conf`
  and run `systemctl --user restart wireplumber`): it applies to every USB audio device, not only while the game runs.
  Then delete `~/.local/share/rs-rearmed` (back up `steam/` first to keep your progress),
  `~/.local/share/applications/rs-rearmed.desktop` and `~/.local/share/icons/hicolor/scalable/apps/rs-rearmed.svg`
  (with Learn & Play, `rs-rearmed-learn-play.desktop` too, not released). Learn & Play alone goes with
  `~/.local/share/rs-rearmed/learn-play` and that entry.
  Steam's download of the Mac game stays in Steam's download folder (`steamapps/content/app_221680`, under the folder
  Steam's client runs in), with the DLC downloads beside it (a `depot_<number>` folder each, in `app_221680` or in
  an `app_<number>` folder of its own); delete them there if you want the space back. Where the copy is clones of
  them (btrfs, XFS), that frees nothing until the copy goes too.

## Known issues

They are kept in one place, the short guide's [Known issues](../INSTALL.md#known-issues); the work still to do on
them is in the [plan](../PLAN.md#open-issues).

## Troubleshooting

Logs: `~/.local/share/rs-rearmed/logs/` (`last-run.log`, `previous-run.log`, `installer.log`,
`previous-installer.log`, `netguard.log`). `RS_MODS_LOG=1` and `RS_AUDIO_LOG=1` add what the built-in fixes and the
audio setup do.

| Message | What to do |
|---|---|
| `RS Re-ARMed needs Python 3, which is not on this system` | Install Python 3 with your distribution's package manager, then start RS Re-ARMed again. |
| `The first setup needs a window to show its progress and Steam's steps` | Opened from the desktop with neither GTK 3 for Python nor `zenity`: install one with your distribution's package manager (`python3-gobject`, or `python3-gi` with `gir1.2-gtk-3.0`; or `zenity`), or open RS Re-ARMed from a terminal. |
| `The installer's window needs a desktop and GTK 3 for Python` | Install the package the message names (`python3-gobject`, or `python3-gi` with `gir1.2-gtk-3.0`), or do the same from a terminal: `setup`, `refresh` and `run`, with the switches in `settings.env` and `options.env`. |
| `The setup needs the openssl program, which isn't on this system` | Install the `openssl` package with your distribution's package manager, then run the setup again. The setup's tools read the game's archives with it: the custom songs' AppIDs, the title logo and the menus' extra settings. |
| `RS Re-ARMed has no copy of the game's files in … yet: install it first` | Open the installer and click Install, or run `setup`. |
| `The copy of the game's files is incomplete (a setup or refresh was stopped)` | Run the setup again: what is copied is kept. |
| `RS Re-ARMed is already running`, `RS Re-ARMed is running: quit the game first` | One game runs at a time, and a setup or refresh doesn't run while the game does: quit the game first. After an update the game takes some seconds longer to start: give it a moment. |
| `this copy of the game is a different build from the one RS Re-ARMed is made for` | The game folder you chose has another build. Leave **Mac game folder** empty (no `--game`): Steam's download is the build RS Re-ARMed is made for. |
| `Rocksmith2014.app is not in …: that is not the Mac game's folder` | The folder you chose must be the Mac game's, with `Rocksmith2014.app` in it; or leave it empty for Steam's download. |
| `not enough free space for the game files` | The copy can't be clones here (another file system than btrfs or XFS, or Steam's folder on another one), so it is a real copy: free the space it names and run it again (what is copied is kept), or set another home folder on a drive with room (`--home`, `RS_NATIVE_HOME`). |
| `note: Steam isn't signed in, so no DLC was downloaded`, `Steam's files don't list this account's DLC yet` | Quit Steam, open it again, sign in with the account that owns the game, then **Refresh Game Files**. |
| `rs-rearmed is not built (make -C linux all gl)` | From a clone: build first ([3. The build on the system at hand](#3-the-build-on-the-system-at-hand)). |
| `[videos] the game's Bink library (libBink2Macx64.dylib) is not in …` | The home folder has no copy of the game's video library, and the Mac game's folder it was set up from has gone: the game runs, and closes when it opens a video, as a lesson does. Run the setup again. |
| `[rs-rearmed] no display` | The game was started outside a desktop session: start it from the desktop, or from a terminal in it. |
| `[rs-rearmed] no window with an OpenGL compatibility context` | The OpenGL driver gives no compatibility context through EGL. Open an issue with `last-run.log`, naming the graphics card and driver. |
| `[audio] no sound server answered (PipeWire, JACK, PulseAudio)` | The game has the sound cards through ALSA, and other programs have no sound on them while it runs. Start the sound server, or choose one under **Sound system**. |
| `[audio] the real-time thread "rs-wwise" (…) ran 150 ms without a pause: the audio's threads are ordinary for 5 s` | A thread of the game's sound was busy for longer than a real-time thread may be, as the game's audio engine is at a new profile's first sign-in on a slower PC: its threads were made ordinary, so the game goes on (where the kernel would have ended it), and a line after it says they are real-time again. Nothing to do; if it comes often, the sound may break up then. |
| `[audio] PulseAudio's output ran dry` | PulseAudio found none of the game's sound to play: a gap. One to five in a start are common. If the count reaches 100: turn **Real-time audio thread** on, or use exclusive mode or PipeWire. |
| `[audio] RS_AUDIO_BACKEND=…: … did not answer, so the first that does` | The sound system chosen isn't running here (a JACK server not at 48,000 Hz is passed over too): choose Automatic, or start that one. |
| `the performance overlay (RS_METAL_HUD=1) needs MangoHud, which is not installed here` | Install MangoHud, or turn the overlay off. |
| `the performance overlay: MANGOHUD_CONFIG is set, so MangoHud reads the GPU as it says` | With NVIDIA's driver, if the picture hitches once a second, add `gpu_stats=0` to your `MANGOHUD_CONFIG`, or turn the overlay off. |
| `[rc] mods not loaded: the network guard's system-call filter could not be set` | The system refused the guard's filter (`logs/netguard.log` says why: a kernel without seccomp filters, or a sandbox that allows none), so the game runs without its mods, which could reach the network without it. Start it outside the sandbox, or on a kernel with seccomp. |
| `[rs-rearmed] the game called …, which has no answer yet` | The game reached something the Linux build doesn't answer yet. Open an issue with `last-run.log`. |
| The sound stops for about half a second every two minutes | A Wi-Fi card that is on but not connected: the desktop has it look for networks every two minutes, and some cards' drivers hold a processor for about 0.4 s to wake the card, on kernels that don't preempt there (Ubuntu 22.04's and Linux Mint 21's), and the sound's threads stop with it. Seen with a Realtek RTL8192CE. If the PC is on a cable, turn the Wi-Fi off (the desktop's network menu is enough); else connect it to a network. |
| Other programs have no sound while the game runs | Exclusive mode, or ALSA as the sound system, has their cards: turn it off, or choose PipeWire. |
| No sound from a monitor's speakers in exclusive mode | Choose the monitor's output under **ALSA output**: the list names the monitor connected to each HDMI and DisplayPort output. A card's number alone has the game look for the output with a monitor; one without a monitor plays nowhere. |
| No guitar sound | Check the INPUT setting in the game (Real Tone cable, microphone, DIRECT CONNECT), and that the input is in its list; with `RS_AUDIO_LOG=1` the log has the inputs and each level set. |
| The game runs at a few frames a second on a Wayland desktop | Leave SDL's video driver to SDL: don't set `SDL_VIDEO_DRIVER` (or `SDL_VIDEODRIVER`). Forcing X11 (`SDL_VIDEO_DRIVER=x11`) ran at about 2 frames a second with NVIDIA's driver under KDE Plasma's Wayland session. |
| The game crashes | Open an issue with `last-run.log` and `previous-run.log`. |

When you report how it went, the useful details are your distribution, graphics card and sound system (PipeWire,
PulseAudio or JACK), your guitar input (the Real Tone cable or an audio interface), and the two logs in
`~/.local/share/rs-rearmed/logs/`: `installer.log` from the setup and `last-run.log` from the game. Each starts with
the version and build; the run before each is kept as `previous-installer.log` and `previous-run.log`.
`./RS_Re-ARMed-<version>-x86_64.AppImage machine` prints most of the rest: the system, the OpenGL driver and what it
offers, the sound system and its inputs, Steam's folders and FUSE. It reads only, and names no account.
