# Installing the Linux port, in full

The short guide, with pictures: [INSTALL.md](../INSTALL.md).

The Linux edition runs the Steam Mac version of Rocksmith 2014 Remastered on an x86-64 PC with Linux. The game's own
x86-64 code runs untranslated, under RS Re-ARMed's loader and Darwin layer. It draws in an SDL 3 window, with OpenGL on
Mesa or NVIDIA's driver.

It can also set up the Windows-only edition, [Learn & Play](#learn--play).

The program is an AppImage that holds nothing of the game. Its setup gets the game from your own Steam account and
makes RS Re-ARMed's copy of it in your home folder. What the setup makes from your copy may not be shared.

It is played on the Bazzite PC and has been checked on five more x86-64 PCs, a Steam Deck among them
([Tested on](../PLAN.md#tested-on); [On a Steam Deck](#on-a-steam-deck)). What hasn't been tried yet is in the
plan's [Open issues](PLAN.md#open-issues).

On arm64 Linux (beta) the AppImage sets up either game, built on the PC ([arm64 (beta)](#arm64-beta)).
The Mac game has been set up and run there on an M1 MacBook Air
([ARM64.md](../ARM64.md#where-the-mac-game-stands)).

Rocksmith 2014 Edition - Remastered is one app on Steam with a Windows and a Mac edition, and the setup has Steam
download the Mac one. Whether every account that bought the game for Windows can download the Mac edition is for
Steam to say. The setup tells you when Steam refuses it ([The steps](#the-steps)).

Steam sells Rocksmith 2014 **Learn & Play** for Windows only, with no Mac download. The setup builds the Windows game
instead ([Learn & Play](#learn--play)).

## Requirements

- **The PC**: x86-64, with Linux and a desktop (Wayland or X11).
  - **The C library**: glibc 2.35 (Ubuntu 22.04's) or newer. The AppImage is built on Ubuntu 22.04 for that reason. The
    oldest system tried is Linux Mint 21.3, which has glibc 2.35.
  - **The processor** needs SSSE3, as the game's code is the Mac build's, run as it is. Every Intel processor from
    the Core 2 (2006) on has it. AMD's have it from the FX and the 2012 A-series on, but a Phenom or an Athlon II
    doesn't. The setup and every start check, and say so.
- **Steam** for Linux, signed in with an account that owns **Rocksmith 2014 Edition - Remastered**.
  - The game doesn't have to be installed in Steam. The setup has Steam download its Mac edition (6.4 GB) and each DLC
    the account owns into Steam's own download folder. Steam must be on the PC and signed in for that. The setup says
    what to do when it isn't.
  - Steam can be Valve's, the distribution's package, or Canonical's snap. With more than one, the setup takes the one
    that runs. Else it takes the one the copy was made with, else the one used last. It starts that Steam by its own
    program. `installer.log` and `status` say which, and why.
  - Tried: Valve's (Bazzite, SteamOS, Arch), the snap (Ubuntu 24.04 and 26.04.1), and Ubuntu's own package (`steam`,
    on Linux Mint 21.3). Not tried: Flathub's Flatpak, and Debian's own package (`steam-installer`). The setup finds
    those too.
- **A guitar input**: a Real Tone cable, an audio interface, or another input the game accepts.
- **An OpenGL driver** that gives a compatibility context through EGL: Mesa's, or NVIDIA's own.
  - Played with Mesa on the Bazzite PC's Radeon graphics, on a Steam Deck, and on the Ubuntu PCs' Intel HD Graphics
    4600 and 630. Played with NVIDIA's driver on the Arch desktop's GeForce.
  - Other graphics drivers: not checked.
- **A sound system**: PipeWire (recommended), JACK, PulseAudio, or none, with the game on the sound cards through ALSA
  ([Audio latency](#audio-latency)). The AppImage carries SDL 3. It uses the system's own C and C++ libraries, ALSA,
  OpenGL and sound servers.
- **Python 3**, which the setup and every start run.
- **`openssl`**. The setup's tools read the game's archives with it: the DLC's AppIDs, the menu overlay and the title
  logo. The third-party mods page needs OpenSSL 3, to check the mods' signatures.
- **GTK 3 for Python** (PyGObject), for the installer's window. Without it the setup runs in a terminal, or in a
  progress window of `zenity` where that is installed.
- **FUSE**, for the AppImage ([What the desktop will ask](#what-the-desktop-will-ask)).
- **An internet connection** for Steam's downloads. Building the AppImage also downloads what the build needs
  ([Build by hand](#build-by-hand)).
- **Disk space** for Steam's download (6.4 GB plus the DLC) and for RS Re-ARMed's copy of the game files
  ([Game files](#game-files)).
  - On btrfs or XFS the copy is made of clones and takes no extra space, if Steam's folder is on the same file system
    as your home folder.
  - Elsewhere it is a real copy. The Bazzite PC's was 312 files, 7.7 GB.
- **Time**: a few minutes with the game already downloaded. Otherwise as long as Steam's download takes. The DLC take
  a few seconds each: 187 in about eight minutes on the Bazzite PC.

### What the desktop will ask

RS Re-ARMed asks the desktop for no permission of its own. The guitar's input is a capture stream of the sound
system, as for any recording program. What it needs from the desktop, and what happens without it:

| When | What | If it isn't there |
|---|---|---|
| Opening the AppImage | FUSE. The AppImage's runtime mounts the image with it (`/dev/fuse` and `fusermount3`; the Bazzite PC has both). Nothing to answer. | Not checked on a desktop. The runtime can unpack the AppImage instead: `--appimage-extract` makes `squashfs-root/`, whose `AppRun` starts the same program ([TESTING.md](../TESTING.md)). |
| Any start | Python 3 (`python3`) | A message, and nothing starts. Started from the desktop, the message is in a window where `zenity` or `kdialog` is installed. Install Python 3 with your distribution's package manager. |
| The installer's window | A display, and GTK 3 for Python | The setup runs in the terminal, or in `zenity`'s progress window. Opened from the desktop with neither, a message says what to install, and nothing starts. The switches are then set by hand in `settings.env` and `options.env` ([Settings and switches](#settings-and-switches)). |
| The setup, at Steam's steps | Steam open and signed in, with the account that owns the game | The box above the log says what to do ([The steps](#the-steps)). The setup waits and goes on by itself. |
| The game's sound starts | A real-time thread for the game's audio. It comes from the scheduler where your limits allow it. Else from the desktop's portal, which asks RTKit for the session's programs. (RTKit itself turns away a program started from another session.) Else from RTKit on the system's D-Bus. Nothing to answer. | An ordinary thread, as in the original game. |
| Exclusive mode | The sound cards, from the sound server that holds them (D-Bus's device reservation). They are given back when the game ends. | What can't be had goes through the sound server, as without exclusive mode. The log says so. |

## Install with the installer

1. Download `RS_Re-ARMed-<version>-x86_64.AppImage` from the
   [latest release](https://github.com/bbelgg/rs-rearmed/releases/latest), or make one from git
   ([From git, in one step](#from-git-in-one-step)).
2. Make it executable and open it from the file manager. With nothing set up yet, it opens **RS Re-ARMed Installer**.
   This is the Linux counterpart of the Mac installer's window. It has the game folder, the renderer (not released),
   **Settings and switches…**, **Install** with its progress, a box for what Steam needs from you, and the log.
3. Leave **Mac game folder** empty and click **Install**.

Whenever the setup needs you, the box above the log says what to do, with a button for it. The setup goes on by itself
when that is done. **Stop** in the box ends the run. With no box, close the window
and click **Stop and Close**. What is done is kept, and the next run goes on from there.

Other ways it can run:

- **From a terminal** (`./RS_Re-ARMed-<version>-x86_64.AppImage`) with nothing set up, the setup runs in the
  terminal, then starts the game.
- **From the desktop without GTK for Python**, it shows the setup's progress and Steam's steps in a `zenity` window
  (Cancel stops it), then starts the game.
- **Without `zenity` either**, it says what to install and starts nothing. A setup nobody could follow would download
  7 GB unseen.

Either way the setup adds RS Re-ARMed to the applications menu, as the window does.

Run it as yourself, not as root or with `sudo`. The game is set up in your own home folder, with your own Steam. Run
as root, it says so and stops.

### The steps

1. **Downloading the Mac game.** The setup looks for the Mac game in Steam's download folder and in each Steam
   library. Where it isn't there, the setup has Steam download it with your account, without installing it.
   - The command is `download_depot 221680 221682 2035751420671775739`, the build RS Re-ARMed is made for. It is
     handed to the running Steam the way Steam's own program would hand it on. Nothing is typed, and no window comes
     up for it.
   - Steam puts it in `steamapps/content/app_221680/depot_221682`, under the folder its client runs in. On the
     Bazzite PC that is `~/.local/share/Steam/steamrt64/`.
   - Steam's own window doesn't show this download. The installer shows the progress.

   What can come up:

   | The box says | What to do |
   |---|---|
   | **Install Steam** | Click Get Steam (Steam's website opens). Install Steam (your distribution has it too), open it and sign in. On an arm64 PC the button opens [the install guide](../INSTALL.md#arm64-beta) instead. |
   | **Steam is starting** | Wait: Steam may update itself first. If it asks you to sign in, use the account that owns the game. |
   | **Sign in to Steam** | Sign in, in Steam's window, with the account that owns the game. In Offline Mode, open the Steam menu and choose Go Online…. |
   | **This Steam account doesn't have the Mac game** | Steam says the signed-in account can't download the Mac edition. If another account owns the game, open the Steam menu, choose Change Account…, and sign in with it. Steam restarts, and the setup goes on by itself. If the account has Learn & Play, click Stop and set that up instead ([Learn & Play](#learn--play)). |
   | **This Steam account doesn't have the game** | Open the Steam menu, choose Change Account…, and sign in with the account that owns it. |
   | **Steam is downloading the game**, **Steam is downloading your DLC** | Nothing: leave Steam open. If the setup is stopped, the next one continues from where it was. |
   | **Steam lost its connection**, **The download has stopped moving**, **Steam couldn't download the game** | Check the PC's internet connection, and that Steam is open and signed in. It goes on by itself. For the last two, Try Again starts the download again at once. |
   | **One step in Steam, please** | Rare: Steam didn't start the download by itself. Steam's console is open. The command is on the clipboard where `wl-copy`, `xclip` or `xsel` is installed. Click in the box at the bottom of the console window, paste or type the command the box names, and press Enter. |

2. **The game's code** is read from Steam's copy on disk and decrypted into the home folder's `image/`. The game isn't
   started. If it isn't the build RS Re-ARMed is made for, the setup says so and stops.
3. **Downloading your DLC.** Steam for Linux doesn't install the Mac game, so nothing installs its DLC. The setup has
   Steam fetch each DLC your account owns, each a download of its own, 20 at a time ("12 of 187"). Steam brings its
   window to the front for each 20.
   - The list of what the account owns comes from its ownership ticket, where Steam wrote one. Else it comes from
     Steam's caches: the licenses in its package cache whose app info names the game as their parent.
   - A DLC that fails doesn't stop the setup. Refresh Game Files gets it later.
   - A setup over one that has DLC only looks for new ones. Where Steam is closed it doesn't open it for that. Where
     Steam isn't signed in it waits 30 seconds, not two minutes (not released). Refresh Game Files does open Steam.
4. **Copying the game files.** This makes RS Re-ARMed's own copy of the game, `~/.local/share/rs-rearmed/game`
   ([Game files](#game-files)), with the [title logo](#the-title-logo) and the menu overlay. On btrfs the Bazzite PC's
   312 files, 7.7 GB, were cloned in eight seconds.
5. **The applications menu.** An entry for RS Re-ARMed is added, when **Add the game to the applications menu** is on.

The window's other controls:

- **Mac game folder** stays empty for Steam's download. Choose a folder (**Browse…**) only for a game that is
  somewhere else, such as a copy from a Mac. The installer remembers it for the next **Install Again**, for each game.
  With a folder chosen, no DLC is downloaded.
- **Renderer**, as in the Mac's window: OpenGL or Vulkan (a trial, not released). It is there only where the build has
  the Vulkan renderer, as a release's has. Its choice is in a file of its own, `renderer`, as the Mac's is. **Settings
  and switches** has the same setting.
- **Build folder** (not released), for a game that is built on your PC: Learn & Play, and the Mac game on arm64. With
  **Browse…** you choose another folder, on another drive too. The installer makes `rs-rearmed-build` in it. Its path
  can't have a space in it. The build files in the folder before are deleted once the new build is installed.
- **Delete build files after install** (not released), for the same games, off by default. It frees about 0.5 GB for
  Learn & Play and 0.3 GB for the Mac game, and deletes only what the installer made. The cost comes with a new
  version of RS Re-ARMed: the game then has to be built again, as long as the first time, where the kept files mostly
  make that a matter of seconds. On the Mac this box is the Mac game's alone, and Learn & Play's build cleans up by
  itself.
- **Game files** (not released): where RS Re-ARMed's copy of the game goes ([Game files](#game-files)).
- Each game has its own choice of renderer. It is saved as you make it, and applies the next time the game starts.
- **Settings and switches…** sets the game's other switches ([Settings and switches](#settings-and-switches)). A change
  applies the next time the game starts, with nothing to reinstall.
- **Your DLC** is always downloaded, as on the Mac (not released; before, a checkbox could leave it). With a game folder
  chosen, no DLC is downloaded. While it downloads, **Skip the Rest** in the box ends that step once Steam has
  finished those it is at, and Refresh Game Files gets the others later.
- **Refresh Game Files** shows once the game is set up. It has Steam fetch DLC you bought since, and syncs the copy
  with Steam's folders again ([Game files](#game-files)).
- **Show Log File** opens the `logs` folder, with `installer.log`. Every setup and refresh writes it. The one before is
  kept as `previous-installer.log`.
- Closing the window while it works asks first (**Stop and Close** or **Keep Going**).
- When a newer release is out, the window offers it when it opens, with what is new in it. **Update Now** replaces this
  AppImage with it, and **Open Download Page** goes to the release's page. After **Later**, **Version … is available:
  get it** stays beside the title and opens the offer again ([Update and uninstall](#update-and-uninstall)).

When a run ends, the box above the log says how it went:

- **RS Re-ARMed is installed**, with **Play**, **Show Log File** and the folder for
  [custom songs](#how-the-game-finds-dlc).
- Or that the install did not finish, with **Try Again** and **Show Log File**.

**Install** then becomes **Install Again**. Closing the window ends the installer. In gamescope, such as a Steam Deck's
Game Mode, windows have no X, so the installer has a **Close** button there.

Later, start **RS Re-ARMed** from the applications menu. Its action **Installer and Settings** opens this window
again. With the menu entry, a copy of the AppImage is kept in the home folder's `app/`, and the entry starts that. So
the file you opened can be moved or deleted.

You don't need an AppImage manager (Gear Lever, AppImageLauncher). An entry one makes starts the file it keeps. That
opens the installer's window each time, as a newly downloaded AppImage does. Use RS Re-ARMed's own entry to play.

### Learn & Play

Choose **Game: Learn & Play**. The choice is there when the AppImage carries the seed, or when Learn &
Play is set up. **Install** then takes the steps of the Mac installer's Learn & Play build
([Windows install](../../windows/details/INSTALL.md#the-steps)) with Linux's tools, into
`~/.local/share/rs-rearmed/learn-play/`:

1. **The Windows game.** Steam downloads it (depot 221683) and your DLC, as for the Mac game, unless **Windows game
   folder** names a copy. RS Re-ARMed's copy goes in `learn-play/game`.
2. **The game's code**: your exe, unpacked with the seed the AppImage carries. Three small Python packages for this and
   the next step come from PyPI.
3. **The build.** The code is translated to C, compiled with the PC's clang, else its gcc, and linked with the
   AppImage's part of the program.
   - The first build takes the longest: about 8 minutes on a 4-core PC ([figures](PERFORMANCE.md#learn--plays-build);
     not released, with 1.24.0 about 40 on a 6-core PC).
   - It needs about 2 GB. About 500 MB of that stays: the program, and what later builds and relinks use.
   - Closing the window, then **Stop and Close**, ends it. The next Install goes on from there.
4. **The install.** The program goes in `learn-play/image`, and **RS Re-ARMed Learn & Play** in the applications menu,
   when **Add the game to the applications menu** is on.

From a terminal: `./RS_Re-ARMed-<version>-x86_64.AppImage setup --learn-play` (`--game DIR` for a folder), then
`run --learn-play`.

- **Nothing of Microsoft's** is downloaded (not released; 1.24.0 gets four libraries of its). The AppImage's own code
  does what the game asks of them.
- **No compiler**: the setup says to install clang or gcc, before it asks Steam for the game. An AppImage built with
  `LP_SYSROOT=1` instead downloads a pinned clang 23 once (1.9 GB, of which 0.6 GB stays in `learn-play/tools`).
- **The profile**: the copy records the account whose license has Learn & Play. Every account's saves are copied at
  the first start. To play another account's profile, set **Steam account** under **Advanced** on its settings page.
  That is `RS_STEAM_ID`: a SteamID64, or the number in `Steam/userdata/<number>`.
- **Custom songs** go in `learn-play/game/dlc`, as PC archives (`*_p.psarc`).
- **Mods** are `.so` files in `learn-play/mods/`, loaded behind the network guard as for the Mac game.
- **Its logs** are in `learn-play/logs/`.
- **Settings and switches**: [its page](#learn--plays-settings-and-switches).
- **After an update**: [Update and uninstall](#update-and-uninstall).

### arm64 (beta)

The arm64 AppImage, `RS_Re-ARMed-<version>-aarch64.AppImage`, sets up either game. It is built with
`linux/install/container-build.sh aarch64` and needs glibc 2.34 or newer. The steps are the ones above. The Mac game's
program is built on the PC too, as Learn & Play's is. (An AppImage built with `MAC_GAME=0` has Learn & Play alone and
no **Game** row.)

- **Tested on**: Learn & Play on a Raspberry Pi 5 with the 64-bit Raspberry Pi OS (V3D 7.1, OpenGL 3.1, Mesa 24.2.8).
  Both games on an M1 MacBook Air with Fedora Asahi Remix (16 KB pages, Mesa's Apple GPU driver).
- **The Mac game**:
  - Its program goes into `image/` in the home, beside the game's code. The build goes into `build/`
    (`$RS_BUILD_DIR/mac-arm64` when set). It needs about 1.5 GB free and keeps about 0.4 GB.
  - The whole setup took 19 and a half minutes on the M1 from a copy of the game's folder, with gcc at two jobs
    (2026-12-22).
  - A Raspberry Pi 5 may take hours. That is an estimate: the Mac game hasn't been tried there.
  - The first start after an update links the program again, in a few seconds. When the game has to be built again, a
    window says so ([the setup](../ARM64.md#the-setup-on-arm64)).
- **Steam**: its client is x86-64.
  - On the Pi, the Steam snap runs it with FEX. The snap is Canonical's, from its stable channel, with Raspberry Pi
    OS's own `snapd` package. The setup finds it by the program each process was started as.
  - Fedora's package on Fedora Asahi Remix runs it with FEX in a small virtual machine (muvm). Whether the setup's
    download reaches Steam there has not been checked.
  - **Windows game folder** takes a copy of the game from another PC instead, with no Steam and so no saves or DLC.
    Not yet tried on arm64. The Mac game's setups on the M1 took such a copy (**Mac game folder**).
- **The build** uses the PC's clang or gcc, as on x86-64. A release's AppImage carries no compiler.
  - On a Raspberry Pi 5 Learn & Play's whole setup took about 4 hours, the download included (2026-12-19).
  - Raspberry Pi OS's default kernel for the Pi 5 has 16 KB pages, and the Steam snap's emulator needs 4 KB. So the Pi
    ran `kernel=kernel8.img` (in `/boot/firmware/config.txt`).
- **Speed**: on the Pi 5 a song in Learn & Play played at about 19 frames a second at 1920x1080 with 1.24.0, and the
  menus at about 31. The GPU is the limit. 1280x720 is about twice as fast.
  - Two things are lighter there since (not released): textures have the game's own filtering by default
    (`RS_METAL_ANISO`), and the graphics chip no longer loads and stores pictures nobody reads. That is worth a quarter
    of a song's frame ([Performance](PERFORMANCE.md#a-raspberry-pi-5)). Not timed in play yet.
  - A first install on a Pi starts with low picture settings, in both games (not released): `VisualQuality=0` (Low) in
    the game's `Rocksmith.ini`, and **Sharper upscaling** (`RS_METAL_UPSCALE`) off. It is done where the PC draws with
    the kernel's `v3d` driver alone, and never over settings you have made. Change them in the game's Visual Settings
    and in Settings and switches.
- **Sound**: on the Pi 5, **Exclusive mode** couldn't open the output (card 0), and the game played through PipeWire.
- **The Mac game's videos** (the lessons' and the calibration's): a lesson's was seen on the M1. Its sound hasn't been
  listened to yet ([Video](../ARM64.md#video-bink)).
- **Mods**: an arm64 `.so` in `mods/`, or in `learn-play/mods/` for Learn & Play. rearmed-mods has one
  from its 0.23.0.

## Build by hand

The AppImage is built from git. Nothing of the game is in the source or the AppImage. These steps are for x86-64 Linux.
The arm64 AppImage: [arm64 (beta)](#arm64-beta).

### From git, in one step

```sh
curl -fsSLO https://raw.githubusercontent.com/bbelgg/rs-rearmed/main/linux/install/build-from-git.sh
sh build-from-git.sh            # the source in ./rs-rearmed; run it again later to update and rebuild
```

- It needs git, and podman or docker. It says which is missing.
- It gets the source (`main`) into `rs-rearmed`, or the folder you name. It builds the AppImage in a container
  (step 2 below) and ends by naming it.
- The first build downloads the build system and its tools. It can take 15 minutes or more.
- Run again, it updates the source (`git pull --ff-only`) and builds again.
- A copy made before the Linux edition came to `main`, from its branch `port/linux-x86_64`, is moved to `main` the
  first time this script runs on it. A copy of the script downloaded from that branch keeps building the branch, so
  download it again as above.
- `REPO` and `BRANCH` name another repository or branch. `CONTAINER_ENGINE` names another container tool.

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

A program runs on systems whose C library is as new as the one it was built with, or newer. So the AppImage to hand
out is built on an old system: a container of Ubuntu 22.04 (podman, else docker).

- The container is `linux/install/Containerfile`: glibc 2.35, with SDL 3.4.20 built from its source.
- The script runs the build and its tests there (`make … all gl check appimage`). It says which C library the result
  asks for.
- The first run needs the network. It downloads the base images, their packages, the sources of SDL 3, zlib-ng, FFmpeg,
  libpng and libjpeg-turbo, and appimagetool with its runtime. The sources and appimagetool are fixed releases,
  each checked against its SHA-256.
- The AppImage is about 7 MB. Who hands it out has to offer FFmpeg's source with it, and our patches for it
  ([why](../../../THIRD_PARTY_NOTICES.md)). They are left beside it.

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
| `all` | A C and C++ compiler, `make`, Python 3, `curl`, `patch` and `xz`. The sources of zlib-ng, FFmpeg, libpng and libjpeg-turbo are downloaded once and checked. SDL 3's headers for the window: without them `rs-rearmed` is built without it, and `--run` says so and stops. ALSA's headers for the sound (with SDL 3's). PipeWire's, PulseAudio's and JACK's headers for their modules: each module is built where its headers are. |
| `gl` | OpenGL's and EGL's headers |
| `vulkan` (a trial, not released) | Vulkan's headers, the Vulkan Memory Allocator's, and glslang's libraries |
| `appimage` | `curl`: appimagetool and its runtime are downloaded once and checked |

`linux/install/Containerfile` lists Ubuntu's packages for all of them. An image-based system such as Bazzite or
SteamOS has no headers on the host to build with. Build in a distrobox, or with `container-build.sh`, and run the game
on the host.

| Variable | Default | Meaning |
|---|---|---|
| `OUT` | `build/linux` | where `make -C linux` puts the build |
| `CFLAGS` | `-O2 -g` | the compiler's flags |
| `PYTHON` | `python3` | the Python the build's generators run with |
| `RC_IMAGE` | `build/steamless/Rocksmith2014_x64_decrypted` | the game's decrypted code, for `make check`'s run of the game's initializers (skipped without it) |
| `VULKAN` | off; `container-build.sh`: `1` | `1`: `appimage` and `appdir` carry the Vulkan renderer (a trial, not released). `container-build.sh` has what that takes in its container, and leaves it out with `0` |
| `CONTAINER_ENGINE` | podman, else docker | the container tool of `container-build.sh` and `build-from-git.sh` |

### 4. Set up and play

From a clone, after step 3's `make -C linux all gl`, `linux/install/rs_install.py` does the setup and the start:

```sh
python3 linux/install/rs_install.py           # the game, after the setup when there has been none
python3 linux/install/rs_install.py setup     # once: the game from Steam, its DLC, RS Re-ARMed's copy, its code
python3 linux/install/rs_install.py refresh   # later: DLC bought since, and the copy checked
python3 linux/install/rs_install.py status    # what is set up, and where
python3 linux/install/rs_install.py run -- --size 1920x1080   # the game, with arguments for rs-rearmed
python3 linux/install/rs_install.py installer # the installer's window
python3 linux/install/rs_install.py menu      # RS Re-ARMed in the applications menu
python3 linux/install/rs_install.py mods      # the third-party mods; `mods --install NAME` installs or updates one, `mods --remove NAME` takes it out
python3 linux/install/rs_install.py machine   # what this machine has of what the game needs, for a report
```

The AppImage takes the same commands: `./RS_Re-ARMed-<version>-x86_64.AppImage status`.

- `setup --game DIR` takes the Mac game from a folder, such as a copy from a Mac.
- `--no-download` asks nothing of Steam. `--no-dlc` leaves the DLC, which the window has no choice for.
- `--home DIR` (before the command) uses another home folder.
- `--steam DIR` uses another Steam folder. Setup, refresh, run and status all take it.

| Variable | Default | Meaning |
|---|---|---|
| `RS_NATIVE_HOME` | `$XDG_DATA_HOME/rs-rearmed`, else `~/.local/share/rs-rearmed` | the home folder ([Where things are](#where-things-are)) |
| `RS_STEAM_DIR` | the folder of the Steam that runs; else of the one the copy was made with; else of the installed one used last (the system's, the Flatpak's or the snap's) | Steam's folder, and so which Steam. It is started by its own program. |
| `RS_STEAM_EXE` | that Steam's own program (`steam`, `flatpak run com.valvesoftware.Steam`, the snap's `steam`) | a program that stands in for Steam, for a test. It is started and handed each command on its command line, not through Steam's pipe. |
| `RS_DLC_FETCH` | on | `0`: no DLC asked of Steam |
| `RS_DLC_BATCH` | 20 | how many DLC Steam is asked for at once, 1 to 100. `1`: one after another, with Steam's window in front for each |
| `RS_ALLOW_ROOT` | off | `1`: run as root all the same, in a container whose root is you (rootless podman's) |
| `RS_REARMED_BIN` | the AppImage's, else the clone's `build/linux/rs-rearmed` | the program to start |

## Game files

The game reads only its own copy, `~/.local/share/rs-rearmed/game/`. So a Steam update, an uninstall or a cleared
download can't break it.

The setup makes the copy with the Mac's tool, as it is (`tools/play-native/gamefiles.py`), from Steam's download of
the Mac game. It takes the game's archives and folders, `metadata` and `Rocksmith.ini`. From the DLC downloads it takes
the Mac archives, `*_m.psarc`. It records in `game/.rearmed/steam.env` the DLC the account owns and the account the
game plays as. Where Steam's record of an install of the game names a language, it records that too.

The copy is made as the Mac edition makes one from [Steam's download](../../mac/details/INSTALL.md#game-files) of a game
that isn't installed in Steam, or from the folder given to the setup. What differs on Linux:

- **The account.** Steam writes the game's ownership ticket when the game is started through it. On Linux the Mac game
  never is, and it isn't installed in Steam. So there is no ticket or install to choose by, as the Mac edition does
  (an install of the Windows edition would be one). Instead the copy takes the account Steam last signed in
  (`loginusers.vdf`), which the offline Steam layer plays as too, and records it. To choose another, set `RS_STEAM_ID`
  for a refresh. It takes a SteamID64, or the number in `Steam/userdata/<number>`:
  `RS_STEAM_ID=<number> ./RS_Re-ARMed-<version>-x86_64.AppImage refresh`.
- **The language** is English, unless `RS_STEAM_LANGUAGE` says otherwise. Steam's record of an install of the game in
  its own library can also name another (`steamapps/appmanifest_221680.acf`, which an install of the Windows edition
  leaves).
- **The saves** are copied once, at the first start, from Steam's own: `userdata/<account>/221680/remote`, for each
  account that has them there, without `crd`. Otherwise the game starts with a new profile.

Each copy or refresh also makes the **Direct Connect overlay**, `game/Update/patcharchives.psarc`, as in the
[Mac edition](../../mac/details/INSTALL.md#game-files). It has the Linux list of Adv Display Settings
([Settings and switches](#settings-and-switches)). When a new version's overlay tool (`cache_overlay.py`) has
changed, its first start makes the overlay again. On the Mac the installer's Build & Install does this. The first start
after **Players** was switched on or off also makes it again, as on the Mac (3 and 4 have the same files).

- **Disk use.** Where the file system has clones (btrfs, XFS) and Steam's folder is on the same one, every file is a
  clone, made by the kernel's own call. That takes seconds and no extra space, though `du` counts the full size.
  Elsewhere the copy is a real one, after a check for room.
- **On another drive** (not released). **Game files** in the installer's window says where the copy is: **In your home
  folder**, or a folder you choose with **On another drive…**, in which it makes `RS Re-ARMed/`. **Install** or
  **Refresh Game Files** then moves the copy there, with everything in it, and removes the old one. It works for
  either game.
  - The game then needs that drive connected. Without it, a start and the installer say where the files are.
  - Mount the drive in the same place each time. If the files are gone for good, delete the link `game` in RS
    Re-ARMed's folder (`learn-play/game` for Learn & Play) and install again.
  - The drive needs a file system with links, such as ext4, btrfs, XFS or NTFS. exFAT and FAT are refused.
  - From a terminal: `setup --game-files FOLDER` or `refresh --game-files FOLDER`, and `home` for the home folder. There
    `game/` (or `learn-play/game/`) is made in FOLDER itself. `RS_GAME_COPY_DIR` does the same.
- **Refresh** after new DLC or custom songs: **Refresh Game Files** in the installer, or `refresh`.
  - It has Steam fetch the DLC bought since. Steam must be open and signed in; otherwise it says so and goes on.
  - It copies new and changed files and removes what the sources no longer have. It touches nothing else.
  - It makes the title logo again if a new `static.psarc` came.
  - With Steam's download gone, the copy keeps the game's files and still takes new DLC.
- **Stopped copies** continue on the next run. `game/.rearmed/manifest.json` is written last and marks a copy
  complete. Until then a start says the copy is incomplete and asks for the setup again.

### How the game finds DLC

The game looks in one place only when it starts: the `dlc` folder of its own copy
(`~/.local/share/rs-rearmed/game/dlc`). This is as in the
[Mac edition](../../mac/details/INSTALL.md#how-the-game-finds-dlc). The same five points, with what differs here:

1. **What gets into `game/dlc`.** The setup has Steam download each DLC your account owns, each a download of its own
   ([the steps](#the-steps)). A copy or a refresh then takes every `*_m.psarc`, in subfolders too, from two places:
   those downloads, and the `dlc` folder of `steamapps/common/Rocksmith2014` in each Steam library. It takes nothing
   else: the PC archives, `*_p.psarc`, stay behind. Official DLC comes in its Mac version. A file the sources no longer
   have is removed from the copy at the next refresh.
2. **Which archives the game shows.** As in the Mac edition, from `game/.rearmed/steam.env`: the DLC your account
   owns, and the AppID of every archive in `game/dlc`.
3. **Custom songs** need the built-in CDLC signature skip. It is on unless you switched it off in Settings and
   switches…. Put them straight into `game/dlc`, in their Mac version, `_m.psarc`. Every setup ends by naming that
   folder. The game has them at its next start, whatever AppID they carry. No refresh removes a song you put there.
   A link in `game/dlc` to a song, or to a folder of songs, on another disk works too.
   Songs in the `dlc` folder of `steamapps/common/Rocksmith2014` in a Steam library work too: a copy or a refresh
   brings them over.
4. **Songs of the first Rocksmith.** The game shows the ones whose DLC you own, as in the Mac edition. On Linux,
   Steam itself is not asked, as Steam for Linux comes without Valve's library to ask it with. Steam's files answer
   instead: that account's ownership tickets, Steam's package cache, and the first Rocksmith installed by Steam with
   the DLC. The installer's log says so. On the Bazzite PC the package cache gave the same answer as the Mac edition's
   question to Steam (3 of 141). `game/.rearmed/rs1-dlc.txt` lists every such DLC with its AppID, its songs and
   whether it counts.
5. **New songs.** **ENUMERATE** in the main menu takes new archives in while you play on the Mac. It is the same code
   here, not checked on Linux. DLC bought since, and changed or removed songs, need a refresh.

The design, with the game's own calls, is in [DESIGN.md](../DESIGN.md#steam).

### The title logo

The setup makes RS Re-ARMed's logo once, in the copy (`game/static.psarc.rearmed`). It needs only Python and
`openssl` (`tools/loadscreen/logo.py`), and takes about four seconds. If it can't, the game shows its own.

- Each start links `game/static.psarc` to it, or to the game's own (`static.psarc.original`).
- A refresh that brings a new `static.psarc` makes the logo again.
- `RS_REARMED=0`, or the branding off in Settings and switches…, shows the game's own title logo.
- The window's title (`Rocksmith 2014 (RS Re-ARMed)`) and the applications menu's name (`RS Re-ARMed`) stay as they
  are.

More on the logo: [tools/loadscreen](../../../tools/loadscreen/README.md).

## Where things are

In the table, `…` is `~/.local/share/rs-rearmed`. Where `$XDG_DATA_HOME` is set it is `$XDG_DATA_HOME/rs-rearmed`.
`RS_NATIVE_HOME` or `--home` puts it in another place. It is laid out as the Mac app's home is.

| Where | What |
|---|---|
| `~/.local/share/applications/rs-rearmed.desktop` | the applications menu's entry, with its action Installer and Settings. Before the setup, a hidden one that the installer's window writes for its icon. |
| `~/.local/share/icons/hicolor/scalable/apps/rs-rearmed.svg` | its icon |
| `…/app/RS_Re-ARMed.AppImage` | the copy of the AppImage the menu's entry starts |
| `…/game/` | the game folder the game reads: RS Re-ARMed's own copy of the game files ([Game files](#game-files)) and its `Rocksmith.ini`, with the offline keys forced at every start |
| `…/game/dlc/` | the songs the game has: your DLC, and the place for custom songs ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `…/game/.rearmed/` | the copy's manifest (written last); where the copy comes from (`source.json`); the Steam facts (`steam.env`: the DLC, the first Rocksmith's DLC found as owned, the language, the account); the first Rocksmith's DLC with their songs (`rs1-dlc.txt`); the setup's `Rocksmith.ini`; and the mark of the version that made the menu overlay (`overlay-tool`) |
| `…/game/static.psarc` | a link each start sets: to `static.psarc.original`, the game's own, or to `static.psarc.rearmed`, the [title logo](#the-title-logo) |
| `…/image/Rocksmith2014_x64_decrypted` | the game's code, decrypted, which `rs-rearmed` loads |
| `…/image/libBink2Macx64.dylib` | a copy of the game's own video library (RAD's Bink 2). 1.24.0 plays the videos with it; a later version has its own ([Video](../DESIGN.md#video-bink)) |
| `…/steam/<account>/221680/remote/` | your profiles and progress |
| `…/logs/` | `last-run.log` and `previous-run.log` (the game's); `installer.log` and `previous-installer.log` (the setup's and the refresh's); `netguard.log` (the network guard's refusals); `seed.log` (the saves copied from Steam's) |
| `…/mods/` | mods loaded at startup |
| `…/settings-page` | if you folded or opened a heading of that page: which are open |
| `…/settings.env` | if you switched any off: the built-in mods switched off ([Settings and switches](#settings-and-switches)) |
| `…/options.env` | if you set any: every other switch set ([Settings and switches](#settings-and-switches)) |
| `…/renderer` | if you chose one: what the game draws with, `opengl` or `vulkan` (a trial, not released). With Vulkan also `vulkan-session`, while the game runs, `vulkan-stopped`, from a game whose graphics card was lost or full to the next start, `renderer-fallback.txt`, after two crashes in a row, and `cache/vulkan/`: the game's shaders, taken from its files at the first start with Vulkan, as they came and as the graphics card takes them. Learn & Play has all of these in `learn-play/`. `cache/` can be deleted: the next start makes it again ([Settings and switches](#settings-and-switches)) |
| `…/guitar-input.ini` | if you made one: the guitar input's channel and gain ([Guitar input](#guitar-input)) |
| `…/input-level-calibrated` | made by the game's first calibration. The level saved in your profile counts from then on. Delete it to start over ([Guitar input](#guitar-input)). |
| `…/dlc-fetched.json` | the DLC already fetched from Steam, or found to have nothing to fetch. The next setup or refresh skips them. |

On the first start your Steam saves are copied once into `steam/`, without `crd` (stored Ubisoft credentials).
RS Re-ARMed never writes your Steam saves.

The logs:

- Every start of the game writes `logs/last-run.log`, with all of the game's output. Where the output goes to a
  terminal, the log is a copy of it.
- Every setup or refresh writes `logs/installer.log`, however it runs.
- Each log starts with the version. A packaged build adds the commit it was built from:
  `RS Re-ARMed v<version> (<commit>) on Linux`, or for the installer
  `RS Re-ARMed Installer v<version> (<commit>) on Linux`.
- The run before each is kept as `previous-run.log` and `previous-installer.log`.

## Playing

Start **RS Re-ARMed** from the applications menu. It runs offline: no Steam client, no Ubisoft login, no network.

- Enter on the title screen goes straight to the profile list.
- Custom songs (CDLC) load as they are, in their Mac version, `*_m.psarc`. Put them in `game/dlc`
  ([How the game finds DLC](#how-the-game-finds-dlc)).
- Changed or removed songs and new DLC need a [refresh](#game-files).
- One game runs at a time.
- Each start forces `[Net] AutoLogin=0` and no browser in the copy's `Rocksmith.ini`. The rest of it keeps what the
  game saved.

### Keys

The game takes the keyboard as on the Mac. Each key counts by its place, as the Mac's key there, with the character
your layout types.

- These reach the game: Space, Enter, Esc, Tab, Backspace, Delete, the arrows, F1-F12, Home, End, Page Up, Page Down,
  the letters, digits, punctuation and the keypad.
- Ctrl is the Mac's Control (Path/Input at the main menu).
- The mouse's left and right buttons and its wheel reach the game too.
- The window must be in front.
- F11 and Alt+Enter belong to the window ([Window modes](#window-modes)), not to the game.

| Game prompt | Press |
|---|---|
| ENTER | Enter |
| ESC | Esc |
| DELETE (for example "Skip Tuner") | **Delete** (not Backspace) |
| SPACE / TAB | the same keys |
| CTRL (Path/Input) | Ctrl |

From the title to a song: Enter (title), Enter (profile, or New profile), Enter (LEARN A SONG), Enter (the song),
Enter (Play Song). Then tune, or skip with Delete and Enter on "Yes, continue without tuning".

### Window modes

- **Full screen**: F11 or Alt+Enter switches between full screen and a window, as Shift-Command-F does on the Mac. The
  desktop's own way into full screen (its shortcut or a window rule) works too. The game is told either way.
- **At the start**: the game's own Windowed Mode setting (Visual Settings) is followed. `RS_FULLSCREEN=1` or `0`
  forces full screen or a window at every start.
- **The resolution** (not released): **Resolution** in **Settings and switches**, under Picture. The default is the
  screen's own in full screen, and 1280x720 in a window.
  - In full screen, the game draws at the resolution and its picture is scaled up to the screen. That is less graphics
    work, and a softer picture. The desktop's own resolution doesn't change. The picture keeps the screen's shape.
  - In a window, it is the size the window starts with. Dragging its edges changes that, as before.
  - The Mac game has no such setting in its menus (`RS_RESOLUTION`). Learn & Play has one, **Resolutions** in its Visual
    Settings, and the installer's Resolution is that same setting. A change in either place shows in the other. The
    game's Windowed Mode is Exclusive Fullscreen while it has a resolution of its own, as Non-Exclusive Fullscreen
    always has the screen's.
  - What decides it instead: a **Render scale** other than 100%, and Learn & Play's **Desktop size**. Resolution is then
    greyed, with the size that comes of it where that is known. In a window of the Mac game both count.
- **Which display**: full screen covers the display the window is on. On Wayland the desktop chooses where a window
  opens. With rearmed-mods' Start On Secondary Monitor, full screen opens on the display it names. On X11 a window
  does too.
- **Size**: the window starts at 1280 x 720 and can't be made smaller than 800 x 600. Drag the edges to resize. The
  new size, in pixels, becomes the game's resolution. The window takes any shape (`RS_WINDOW_ANY_SHAPE=0` keeps it at
  16:9). The game follows the shape itself, as in the [Mac edition](../../mac/details/INSTALL.md#window-modes).
- **Pointer**: it hides when it rests and comes back when it moves.

### Renderer

OpenGL only. The renderer's library (`libRSOpenGL`, the Mac's OpenGL path) runs on the system's OpenGL through EGL.
It answers the game as every Mac's OpenGL does (version 2.1, with Apple's list of extensions). So the game takes the
paths it takes on a Mac.

- There is no Metal renderer, so no choice, no fallback and no `renderer` file.
- The Metal renderer's picture switches are done on OpenGL here: render scale, sharper upscaling, sharpening, full
  resolution, anti-aliasing, texture filtering, low-latency presentation, and the performance overlay as MangoHud.
  Its colour choice is one of [HDR](#hdr)'s ([Settings and switches](#settings-and-switches)).
- `logs/last-run.log` names the graphics card, its driver and the window system
  (`[rs-rearmed] graphics: …, by … (OpenGL …); the window through …`).
- On a laptop with two graphics cards, the applications menu's entry asks the desktop to start the game on the
  dedicated one (`PrefersNonDefaultGPU`).

#### More than one graphics card

New, and not released. **Graphics card** in **Settings and switches**, under Picture (`RS_GRAPHICS_CARD`), says which
card the game draws on, with OpenGL and with Vulkan. It is there when the PC has more than one, or when one was chosen
before. Each game has its own choice. It has been used on one PC with two, an NVIDIA and an AMD card, to draw on the
NVIDIA one.

- **Automatic**, the default: OpenGL takes the card the desktop draws with, and Vulkan the first one the system lists.
  Which screen is the main one makes no difference.
- **A screen on another card**: the window can be on any screen. Where the screen is connected to another card, the
  driver hands each picture over to that one, which can cost some speed. So the card your screen is connected to is
  usually the best choice.
- **A card that was taken out**: the game takes one by itself, and the log says so. The choice stays, for when the card
  is back. The list then has it as "not found".
- **A card that can't draw here**: where the chosen card has no Vulkan, or can't draw into the window with it, the game
  draws with OpenGL. Where OpenGL doesn't start on it, OpenGL takes a card by itself.

`[graphics] the graphics card chosen: …` in `logs/last-run.log` is what was asked for. The card in use is in the
`graphics:` line with OpenGL, and in the `renderer:` line with Vulkan.

For one run, set it in a terminal: `RS_GRAPHICS_CARD=10de:1e07`, with the card's PCI numbers (`lspci -nn` lists them),
or `RS_GRAPHICS_CARD=auto` for Automatic.

### HDR

New, off by default, and for both games. Its picture has been measured, and seen on one HDR projector with an NVIDIA
card, with both renderers.

**HDR** in Settings and switches (`RS_HDR`), and in the game's OPTIONS → ADV DISPLAY SETTINGS, has three levels. A
change takes effect the next time the game starts.

- **Vivid colours** (`vivid`): the picture in the screen's own colours, as the Mac's Vivid. More saturated on a
  wide-colour screen, no brighter. It makes no difference where the desktop takes the screen for an ordinary one.
- **Auto HDR** (`auto`): the game's picture with the lights of its stage lifted above white. Its highway's lights go
  above white where they add up. Text, menus, videos and mods' overlays stay at ordinary white. The room behind the
  menus is a stage too, so the sun in its window is a little brighter than white. So is very bright paint, an orange
  amplifier's. While a lesson's video is on the screen, nothing of the stage is lifted.
- **Real glow** (`glow`): the same, and what the game's lights add up to on stage is kept, where the original cuts it
  off at white. Some of the Guitarcade's games draw their figures brighter than white, and those shine with it.

**What it needs**: a Wayland desktop with colour management (color-management-v1), and a screen with HDR turned on in
that desktop's settings. The log's `HDR` lines say what the desktop offers, what the window has, and the reason when the
picture stays the ordinary one. HDR turned on or off while the game runs is followed. It works with either renderer.

| Desktop | HDR here |
|---|---|
| KDE Plasma (KWin) | Yes. Its white is 200 nits or more. Where the screen's peak is no higher, as a projector's may be, set a lower **HDR white brightness**: the log and the test picture say so. |
| GNOME (Mutter 48 and later) | Yes. It doesn't tell the screen's peak, so 1000 nits are taken: set **HDR peak brightness**. |
| Hyprland | Yes. It turns the screen's HDR on once the game is in full screen. |
| sway 1.12 and later | Yes, with its Vulkan renderer and `output … hdr on`. No Vivid colours. |
| gamescope (a Steam Deck's Game Mode) | No: it doesn't offer the protocol to a game's OpenGL window. |
| X11, and a window through Xwayland | No. |

Only KWin was tried, with one HDR projector. What the others do is from their source and a stand-in for each.

**The window** has 10 bits a colour, or half floats, or 8 bits, the first that the graphics driver has. Mesa has 10
bits. NVIDIA's driver is said to have half floats from version 610, and 8 bits alone before that. 8 bits are less
smooth in dark places, and dithered.

**Two brightnesses**, in nits:

- **HDR white brightness** (`RS_HDR_WHITE`): white text and menus. Empty: as bright as the desktop shows white.
- **HDR peak brightness** (`RS_HDR_PEAK`): the most light any part of the picture gets, and never more than the desktop
  says the screen can show. Empty: that. Auto HDR's lamps stay below it: three quarters of the way from white to the
  peak on a dim screen, and 2.2 times white where the peak is four times white.

To set both by eye, run `hdr-test` after the AppImage's name, or `rs_install.py hdr-test`. It shows a test picture in
the game's own window: white beside the peak, numbered steps of nits, ramps and lamps. The arrow keys set the two,
Enter saves them for both games, and Escape leaves. A projector often maps bright light down by itself and shows far
fewer nits than it is sent, so trust your eyes and not the numbers. Starting points:

| Screen | White | Peak |
|---|---|---|
| A monitor or television | empty | empty |
| A monitor of the DisplayHDR 400 kind | empty | 400 |
| A projector in a dark room | 120 | 500 |

- **The performance overlay**: MangoHud draws in the window after everything else. Its colours are given to it as an HDR
  window has them, unless `MANGOHUD_CONFIG` is set. While the screen isn't in HDR they look grey.
- What it costs: [PERFORMANCE.md](PERFORMANCE.md#hdr). How it works: [DESIGN.md](../DESIGN.md#hdr).

### Audio latency

1. In the game's Audio settings, set the audio engine setting to 1, then restart the game. The game's default is 4.
   If the sound crackles at 1, use 2.
2. Listen through headphones or an audio interface.
3. Use PipeWire, with an audio interface on its **Pro Audio** profile (in the desktop's sound settings). Turn on
   **Lower guitar latency** (`RS_AUDIO_INPUT_LEAN=1`) in Settings and switches.
4. With a USB interface or the Real Tone cable, also turn on **Steady latency for USB audio**
   (`RS_AUDIO_USB_STEADY=1`).
   - The installer's window suggests it while a USB audio device is plugged in, until you answer (Turn On or No
     Thanks).
   - Turning it on writes a WirePlumber rule,
     `~/.config/wireplumber/wireplumber.conf.d/51-rs-rearmed-usb-audio.conf`. The rule runs USB audio devices on
     PipeWire's timer, without its handling of USB's batch transfers. It then restarts WirePlumber, so other sound
     stops for a moment. Turning it off removes the rule.
   - Why it helps: on Pro Audio, PipeWire otherwise queues one more period for the interface's output in most starts
     (2.7 ms at 128 frames). On a Steam Deck, whose profiles are not Pro Audio, the batch handling adds the most.
   - It needs WirePlumber 0.5 or later. It applies to every program using those devices.
   - With the rule in place, each start turns on **Render sound when it is needed (trial)**
     (`RS_AUDIO_ONE_CALLBACK=1`), unless that is set.
   - What the two took off: [PERFORMANCE.md](PERFORMANCE.md#audio-latency). Switch them off if the guitar ticks or
     drops out.
5. Where PipeWire's smallest block is larger than the game's, turn on **Lower PipeWire's minimum buffer while
   playing** (`RS_AUDIO_MIN_QUANTUM=1`). SteamOS is such a case: 256 frames, against the game's 128.
   - Each start lowers PipeWire's minimum to the game's buffer, and puts it back when the game ends.
     `logs/last-run.log` says both.
   - It applies to every program playing meanwhile.
   - By hand it is `pw-metadata -n settings 0 clock.min-quantum 128`, which lasts until PipeWire restarts.

The setting in step 1 is `LatencyBuffer` in the copy's `Rocksmith.ini`: the game's output buffer, in steps of 256 frames
(5.3 ms). Each start keeps it, and sets it to `RS_LATENCY_BUFFER` when that is set. The buffer asked of the sound system
is `RS_AUDIO_FRAMES`: 256 by default, 128 at `LatencyBuffer=1`, and no more than the sound engine's block when that is a
smaller one. The sound system may use a larger one.

**Sound** goes through the first of PipeWire, JACK and PulseAudio that is running. With none, it goes straight to the
sound cards through ALSA. **Sound system** in Settings and switches (`RS_AUDIO_BACKEND=pipewire`, `jack`, `pulse` or
`alsa`) chooses one. Each server's part is a library of its own beside the program. It is used where that server's
library is installed, so the game starts on any of them. `logs/last-run.log` says which it used
(`[audio] sound through …`).

| Sound system | Delay on the Bazzite PC | Notes |
|---|---|---|
| PipeWire | 22.7 ms through a 12-channel USB mixer on Pro Audio, with Lower guitar latency | Recommended. The other profiles and settings: [PERFORMANCE.md](PERFORMANCE.md#audio-latency). |
| JACK | not measured | The server must run at 48,000 Hz, or the game goes on to the next sound system. The cards JACK doesn't have (the Real Tone cable, mostly) are read through ALSA beside it, on their own clock. |
| PulseAudio | 31.6 ms through the game alone (PipeWire's PulseAudio service, at 64 frames), where PipeWire takes 15.6 | Works, with more delay. Through PulseAudio itself the guitar can lag or crackle in some starts ([Known issues](#known-issues)). |
| ALSA (exclusive mode) | through the same mixer: 22.0 to 25.3 ms at 64 frames, 28.0 to 29.7 ms at 128 | Other programs have no sound on the game's cards while it runs. |

How each figure was measured: [PERFORMANCE.md](PERFORMANCE.md#audio-latency).

**Exclusive mode** opens the game's cards through ALSA on any sound system. The game takes them from the sound
server for as long as it runs. PipeWire, PulseAudio and JACK all let them go.

- **Turn it on** with `RS_AUDIO_EXCLUSIVE=1`, the installer's Exclusive mode, or `ExclusiveMode=1` in the `[Audio]`
  section of the copy's `Rocksmith.ini`. That last one is the Windows game's own line.
- **Where it plays**: on the audio interface the guitar is on (a USB card that records and plays). Else on the
  computer's own card.
- **Another output**: the installer's **ALSA output** (`RS_AUDIO_EXCLUSIVE_OUTPUT`) chooses one from this computer's
  outputs. A monitor's HDMI or DisplayPort output shows with the monitor's name.
- **A graphics card's sound** has an output for each HDMI and DisplayPort connector, and no device 0. Given such a
  card alone, the game plays on the output a monitor is connected to. The log says which.
- **Its delay**: at 128 frames it keeps two periods in the card, where PipeWire keeps about one. At 64 frames
  (`RS_AUDIO_FRAMES=64`) it comes out the same as PipeWire on Pro Audio. So it is a way to a low delay where the sound
  system offers no Pro Audio profile for the interface.
- **After a dropout** past its first seconds, exclusive mode keeps one more period queued for the rest of the run. The
  log says when.

Systems differ. On a Steam Deck as SteamOS ships, the delay was 34.1 to 38.5 ms (2026-12-08). With steps 4 and 5 it was
21.1 ms through a USB mixer, and 22.2 ms through the Real Tone cable. Every Deck figure:
[PERFORMANCE.md](PERFORMANCE.md#audio-latency). The settings for a Deck: [On a Steam Deck](#on-a-steam-deck).

#### Less guitar delay: trials

Switches on the pages of Settings and switches, the same ones for both games and on the Mac's, all off and not
released, change the game's sound engine for less delay between the guitar and its sound. They are there to be compared
by ear: switch on one at a time, start the game again and play. The first adds nothing to hear but the delay. The others
could change the sound a little, and what to listen for is in the last column.

| Switch | Less delay | Listen for |
|---|---|---|
| Guitar delay: start on a whole block | 2 ms | nothing |
| Guitar delay: limiters without look-ahead | 2 ms | the very start of a hard pick stroke, with a loud guitar |
| Guitar delay: a quicker noise gate | about 2 ms for a note after a silence | clicks or crackling as a quiet note starts or a string is touched |
| Guitar delay: last limiter without look-ahead | 1 ms, for the song too | the loudest moments of a song |
| Render sound when it is needed | the Mac game 3 ms, Learn & Play 8 to 11 | crackles, gaps |
| Sound engine block, at 64 with the output device buffer at 64 | the Mac game about 5 ms, Learn & Play 1 to 3 on top of the one above, which goes on with it | crackles, gaps |

The last two change nothing in the sound itself, but leave the PC less time to make it. **Lower guitar latency** goes
with them.

- **Render sound when it is needed** (`RS_AUDIO_ONE_CALLBACK`): the game then has no finished sound in hand, so a PC that
  is too slow or too busy for it has crackles or gaps. If you hear any, switch it off, or set a larger **Output device
  buffer**. In Learn & Play the game's own latency buffer (`LatencyBuffer`) makes no difference with it.
- **Sound engine block** (`RS_WWISE_BLOCK`): the Mac game makes 256 frames of sound at a time as it comes, Learn & Play
  128. Both can make 64 or 32, on a PC and on arm64. The **Output device buffer** follows it when that is left empty. A
  larger one takes the gain away.

`RS_MODS_LOG=1` (**Log the built-in fixes**) has a line in `last-run.log` for each number that was changed. How they
work: [Mac design](../../mac/DESIGN.md#the-guitars-delay-in-the-sound-engine) and [Linux design](../DESIGN.md#audio).
Measured: [PERFORMANCE.md](PERFORMANCE.md#less-guitar-delay-inside-the-engine-the-trials).

### The notes and the music

If the notes reach the strike line before or after you hear them:

1. Set the game's own **Display Lag Correction** (TOOLS, OPTIONS, VISUAL SETTINGS). It is for a screen that shows the
   picture late, such as a TV without its game mode. It draws the notes sooner, by 0 to 300 ms. A new profile has 50,
   which is more than most computer monitors need: the notes then come before the music. Begin there with 10, and go on
   by eye and ear.
2. If that isn't enough, or the notes should come later, set **Note timing** in Settings and switches
   (`RS_NOTE_TIMING`, not released). It adds to the game's own, in milliseconds. Above 0 the notes come sooner. Below 0
   they come later, for speakers that play the sound a few milliseconds late. The next start of the game takes it.

Both move the notes on the screen, and Note timing moves the lyrics with them. Neither changes when a note counts as
hit. So Note timing doesn't help with speakers that are far too late, such as most Bluetooth ones. You would play as
late as you hear, and the game would count your notes as late. Use a cable.

Learn & Play's notes lie against its music as the Mac game's do (not released). In the original they come later, by up
to 16 ms at the settings the game comes with, depending on the sound system. `RS_MODS_NOTE_SYNC=0` brings that back.
How it is done: [DESIGN.md](../DESIGN.md#audio).

### Guitar input

This works as in the Mac edition ([Guitar input](../../mac/details/INSTALL.md#guitar-input)), from the same code
(`shims/coreaudio/rs_audio_input.c`). That covers the list with each channel of an audio interface as an input of its
own, the calibration that can boost a quiet input, the per-device `Channel` and `GainDb`, and the `RS_AUDIO_INPUT…`
switches. What differs on Linux:

- The file is `guitar-input.ini` in the home folder, `~/.local/share/rs-rearmed/guitar-input.ini`, not the Mac's.
- A device's name, and its section's name in the file, is its sound card's name, as ALSA names it. The game lists it as
  `<name> channel 5`. The Real Tone cable is "Rocksmith USB Guitar Adapter", the name the game knows it by.
- An audio interface is a USB card that plays as well as records. A USB microphone is not one.
- The level the game sets: for the cable, it is the cable's own capture control, as on the Mac. For any other input it
  is a gain of RS Re-ARMed's. That gain counts once calibration has run (`input-level-calibrated` in the home folder).
- With PipeWire, the game is told when an input comes or goes while it runs.
- In the Mac game, the list of Microphone and Direct Connect leaves the Real Tone cable out, as on
  the Mac. In both games the second input of a name is listed as "NAME 2", also as on the Mac.
  - On Linux that isn't only two identical interfaces. A laptop's two microphones share one name, and so do the inputs
    some interfaces are split into.
  - A section of `guitar-input.ini` has the name without that number, and counts for every device of the name.

Played with a Real Tone cable, and with a 12-channel USB mixer that the game lists as "Blender channel 1" to
"channel 10".

### Two players

As in the Mac edition ([Two players](../../mac/details/INSTALL.md#two-players)), from the same code.

### Three and four players

As in the Mac edition ([Three and four players](../../mac/details/INSTALL.md#three-and-four-players)), from the same
code. It is a beta, on by default. It has been played on Linux too, with Real Tone Cables among the inputs.

- A microphone is chosen as there ([A microphone](../../mac/details/INSTALL.md#a-microphone)). No microphone has been
  played here.
- Learn & Play has the beta as well, with its own **Players** on its settings page.
- What is left is in the plan's [Next work](PLAN.md#next-work).

#### Turning it off

In **Settings and switches**, set **Players** to **2 (off)** under Multiplayer, click **Save**, and start the game again
([as on the Mac](../../mac/details/INSTALL.md#turning-it-off)). Nothing of this then runs, and that start makes the
game's own menus again.

By hand it is the line `RS_MODS_PLAYERS=2` in `~/.local/share/rs-rearmed/options.env`. Learn & Play's is
`learn-play/options.env` in that folder.

### On a Steam Deck

These are the settings of a session played on a Steam Deck (SteamOS 3.9) through a 12-channel USB mixer. It played as
well as on a PC. On that Deck the delay from the guitar to the sound was:

- 21.1 ms through the mixer, against 34.1 to 38.5 ms as SteamOS ships;
- 22.2 to 23.2 ms through the Real Tone cable, against 32.5 to 37.9 ms.

In the game, set the audio engine setting to 1 ([Audio latency](#audio-latency), step 1). In Settings and switches:

| Setting | Value | Why |
|---|---|---|
| Output device buffer (`RS_AUDIO_FRAMES`) | 128 | smaller blocks of sound, less delay |
| Lower guitar latency (`RS_AUDIO_INPUT_LEAN`) | On | no spare buffer of guitar input |
| Steady latency for USB audio (`RS_AUDIO_USB_STEADY`) | On | with an audio interface or the Real Tone cable; it turns on the next one too |
| Render sound when it is needed (trial) (`RS_AUDIO_ONE_CALLBACK`) | On | each block of sound made with the newest guitar input |
| Lower PipeWire's minimum buffer while playing (`RS_AUDIO_MIN_QUANTUM`) | On, as it is by default on a Deck (not released) | SteamOS keeps PipeWire's buffers at 256 frames or more; this lowers the minimum to the game's 128 while the game runs |
| Render scale (`RS_METAL_SCALE`) | 75% | less graphics work |
| Sharper upscaling (`RS_METAL_UPSCALE`) | Off | |
| Low-latency presentation (`RS_METAL_DRAWABLES`) | On (2) | |
| Multithreaded GL engine (`RS_GL_MTENGINE`) | On | |
| Performance overlay (`RS_METAL_HUD`) | as you like | MangoHud's frame rate and load, which SteamOS has |

The picture settings are the ones that session used. Its frame rate was not measured. They come from one Deck, with
one mixer and the cable. If the sound crackles or drops out, first turn off Lower PipeWire's minimum buffer while
playing. Then turn off Render sound when it is needed.

In Game Mode, with the game added to Steam as a non-Steam game, the same settings hold. Two things differ:

- **Wi-Fi power management has to be off.**
  - With it on, as SteamOS has it, the LCD model's Wi-Fi driver (Realtek's, `rtw88`) holds a processor for up to 4 ms
    at a time while it sends. The game's sound threads, which have to run every 2.7 ms, wait for it.
  - Game Mode keeps the network busier than the desktop does. There, a thread like the game's sound threads was held
    up 16 times by more than 1 ms in 3 minutes, and the sound dropped out. With power management off, it was never
    held up by more than 0.35 ms, and the same song played without a glitch.
  - On a Steam Deck the game does it by default (not released): **Wi-Fi power saving off while playing**
    (`RS_WIFI_POWER_SAVE_OFF`) in Settings and switches is on there. Power saving is then off while the game runs, and
    on again after. SteamOS keeps the setting, so a run that ends without switching it back on (the battery ran out,
    the session was killed) would leave it off. The next start of the game switches it on again and says so in its log
    ("left off by an earlier run").
  - To turn it off for good, in Steam: Settings, System, Enable Developer Mode. Then Settings, Developer, and turn
    Enable Wi-Fi Power Management off. SteamOS keeps that in NetworkManager's settings, so it holds after a restart.
  - Not tried: the OLED model, whose Wi-Fi is another maker's.
- **The performance overlay is Steam's.** Under gamescope, Performance overlay (`RS_METAL_HUD`) shows nothing.
  gamescope gives MangoHud a configuration that hides it, for Steam's own overlay. Use the Performance Overlay Level in
  the Quick Access menu instead.

## Settings and switches

The installer's **Settings and switches…** sets every `RS_*` switch below, and the **Renderer** (the same setting
as in the installer's window). The applications menu's Installer and Settings opens it too. The exceptions are
`RS_NATIVE_HOME`, `RS_MODS_PATH`, and the diagnostics switches in [TESTING.md](../TESTING.md#diagnostics).

The page has the Mac installer's switches, keys, titles and groups
([linux/install/rs_settings.py](../../../linux/install/rs_settings.py); a test holds it to the Mac installer's
source).

- **Left out**: the switches for what Linux hasn't got. These are Metal's colour choice (whose Vivid is HDR's here),
  CoreAudio's device scan and Learn & Play's desktop size.
- **Linux's own twelve**:
  - **Resolution** ([Window modes](#window-modes)), for Learn & Play its own Resolutions setting.
  - **Graphics card** (`RS_GRAPHICS_CARD`), on a PC with more than one ([More than one graphics
    card](#more-than-one-graphics-card)).
  - **Note timing** (`RS_NOTE_TIMING`) ([The notes and the music](#the-notes-and-the-music)).
  - **Sound system**, **Exclusive mode** and **ALSA output**.
  - **Steady latency for USB audio** (`RS_AUDIO_USB_STEADY`). Saving it also writes or removes a WirePlumber rule.
  - **Lower PipeWire's minimum buffer while playing** (`RS_AUDIO_MIN_QUANTUM`) ([Audio latency](#audio-latency)).
  - **Wi-Fi power saving off while playing** (`RS_WIFI_POWER_SAVE_OFF`) ([On a Steam Deck](#on-a-steam-deck)).
  - **HDR** (`RS_HDR`), **HDR white brightness** and **HDR peak brightness** ([HDR](#hdr)).
- **One more on arm64**, where the setup builds the game: **Build the old online code too** (`RS_BUILD_ONLINE`, under
  Advanced; not released).
- **Two with Linux's names**: **Full resolution** (`RS_METAL_RETINA`) and **Sharper upscaling** (`RS_METAL_UPSCALE`).
- **Import from Learn & Play**, on the Mac game's page, copies Learn & Play's settings and switches into the page. Learn
  & Play's page has **Import from Mac**. What only this page's game has stays as it is. Nothing else is copied: no
  saves, songs or mods.
- **Reset to Defaults** sets every control on the page back to its default. **Save** writes the files. Until then,
  neither button has changed anything, and **Cancel** leaves the settings as they were.

Each option has its switch, list or field at the right (switches in place of checkboxes: not released). Space turns a
switch, and so does a click on its words. Under each option is one short line. The ⓘ after its name has the whole
description. It shows on hover, or in a bubble at a click or a touch. The bubble also names the option's key and file.

The groups are the Mac's. The switches tried for less delay or a lighter picture, and the logs, are in their groups
here, not under Advanced, where the Mac keeps them:

- in Audio and guitar input: **ALSA output**, **Calibration boost**, **Lower guitar latency**, **Drop stale guitar
  input**, **Real-time audio thread** and [the trials for less guitar delay](#less-guitar-delay-trials);
- in Picture: **Render scale**, **Texture filtering** and **Low-latency presentation**;
- in Startup and logging: the logs, together at its end (not released).

**Every heading folds** (not released). Click one to hide what is under it, for example **Built-in mods** if you never
change those. The page remembers it for the next time, for both games. **HDR white brightness** and **HDR peak
brightness** show once **HDR** is on, or with the arrow beside it.

**Options that go together** (not released):

- **Multithreaded GL engine** (`RS_GL_MTENGINE`) is right under **Renderer**. It is OpenGL's alone, so it is greyed with
  Vulkan, whose renderer always works on a thread of its own.
- With **Exclusive mode** on, **Sound system** is greyed and shows ALSA, which exclusive mode always uses. What you had
  chosen is kept, and is back once exclusive mode is off. In Learn & Play it is on by default.
- **Lower guitar latency** (in Learn & Play **Guitar delay: mix at the last moment**) has the other options that shorten
  the guitar's delay under its arrow. Turning it on turns them all on, and you can switch off any of them again. Turning
  it off puts them back. **Sound engine block** stays a choice of its own, as it goes with the output device buffer.

**An empty field shows what it comes to** (not released), in dimmer letters: the game's own latency buffer, the output
buffer that follows from it, the screen's frame rate, the account's name. Nothing is set until you type a value, and
emptying the field goes back to it. `auto` stands for what only the running game knows. In the same way **Window mode**
names the game's own setting, and so does Learn & Play's **Exclusive mode**.

Advanced has the rest: the guitar input's file and list, and the Steam account's settings.

**The files.** The page writes the built-in mods to `settings.env`, and every other switch to `options.env`. Both are
in `~/.local/share/rs-rearmed/`, or in the home folder the page was opened with. Every start reads them. Without the
files, everything is the game's own setting.

- The files are the Mac's, line for line. Lines of `KEY=0` or `KEY=1` are for the built-in mods and the other on/off
  switches. `KEY=value` is for the rest. `#` starts a comment.
- The first line of a key counts. Other keys are ignored. A switch the Linux build hasn't got is passed on and does
  nothing.
- The top of `logs/last-run.log` says what was used (`[settings] …`, `[options] …`). A `[steam]` line says how many of
  the first Rocksmith's DLC count as owned.

```
RS_MODS_INTRO=0
RS_REARMED=0
```

```
RS_AUDIO_BACKEND=pipewire
RS_AUDIO_INPUT_LEAN=1
```

**The environment.** Every switch is an environment variable, and a start passes on the environment it was started
with. A variable set there wins over both files. The log then says so (`… not used: the environment has …`).

```sh
RS_FPS=30 ./RS_Re-ARMed-<version>-x86_64.AppImage run
```

**In the game.** OPTIONS → ADV DISPLAY SETTINGS lists twelve of the switches after the game's own rows: FRAME RATE,
ANY WINDOW SHAPE, MULTITHREADED GL ENGINE, LOW LATENCY, SHARPER UPSCALING, FULL RESOLUTION, RENDER SCALE, SHARPENING,
ANTI-ALIASING, TEXTURE FILTERING, HDR (not released) and PERFORMANCE OVERLAY. These are the Mac edition's thirteen
without RENDERER, two of them under Linux's names, and with HDR in COLOR's place.

A last row, MOD SETTINGS, opens the page with your mods' settings (new in 1.25.0). Control+O
opens it too. If it doesn't, press Escape first. The arrow keys change a setting, and Escape closes the page. The page is for mods
that keep their settings there. With none, the row is greyed with NO MOD HAS ANY, and nothing opens. Re-ARMed Mods has
its settings in its own app.

- A change is written to `options.env`, as the installer writes it.
- LOW LATENCY, SHARPENING, ANTI-ALIASING and TEXTURE FILTERING apply at once. The others apply the next time the game
  starts.
- HDR has the four choices of Settings and switches: OFF, VIVID COLORS, AUTO HDR and REAL GLOW ([HDR](#hdr)). The two
  brightnesses are in Settings and switches alone.
- A switch the environment sets to another value than `options.env` shows that value, greyed, with SET FOR THIS
  SESSION.
- LOW LATENCY is greyed at a fixed FRAME RATE. SHARPER UPSCALING is greyed with the render scale at 100% or more.
- MULTITHREADED GL ENGINE is greyed, with OPENGL ONLY, while Vulkan draws (not released). Vulkan always has a thread of
  its own for this.
- The rows come with the menu overlay, so not with `RS_MODS_OVERLAY=0`.
- Learn & Play lists the same rows in the same words. Its PERFORMANCE OVERLAY is MangoHud too.

Each row below is a switch set away from its default, and what that does on Linux.

| Switch | Default | What |
|---|---|---|
| `RS_MODS_BYPASS=0` | on | The CDLC signature skip off (a rewrite of [RSBypass](https://github.com/aik002/RSBypass)): custom songs are not listed. |
| `RS_MODS_FIXES=0` | on | The [rs-mac-fixes](https://github.com/glebb/rs-mac-fixes) behaviours off: large song libraries load more slowly. The extra keyboard keys, the End key in menus and the higher open-file limit go. |
| `RS_MODS_BUDGET_MS=N` | 16 | The time per frame for mounting DLC archives, in ms. The Mac edition's default is 50. 0 mounts one per frame and asks every file question of the whole file system, as the game does. |
| `RS_MODS_INTRO=0` | on | The intro screens play. |
| `RS_MODS_AUTOSAVE=0` | on | The Auto Save warning shows after profile select. |
| `RS_MODS_OVERLAY=0` | on | The game reads `cache.psarc` alone, without the overlay: no DIRECT CONNECT, SHOP instead of ENUMERATE and UPLAY instead of EXIT GAME, and no rows of RS Re-ARMed's in Adv Display Settings ([Game files](#game-files)). |
| `RS_MODS_MULTIPLAYER=0` | on | [Two players](#two-players): Player 2 on a Real Tone cable only. |
| `RS_MODS_PLAYERS=2`, or `3` | 4 | Players. `2` turns [three and four players](#three-and-four-players) (a beta) off, `3` is up to three. It needs the menu overlay and any input for Player 2, so it is off with `RS_MODS_OVERLAY=0` or `RS_MODS_MULTIPLAYER=0`. The first start after it is switched on or off makes the overlay again. |
| `RS_MODS_PLAYERS_VIEW=normal` | optimized | Highways side by side, with three or four players: the game's own view of each, whole and smaller. [The optimized one](../../mac/details/INSTALL.md#three-and-four-players) is closer, fills the player's part of the screen and moves as little as it can. |
| `RS_REARMED=0` | on | The game's own title logo ([The title logo](#the-title-logo)). Set during a setup or refresh, no logo is made. |
| `RS_MODS_FRAME_RATE=0` | on | Calibration and the tuner count in frames, as in the original, which goes wrong above 60 Hz. |
| `RS_NOTE_TIMING=N` | 0 | Note timing (not released): the notes and the lyrics come N ms sooner against the music, -300 to 300, or later below 0 ([The notes and the music](#the-notes-and-the-music)). |
| `RS_MODS_NOTE_SYNC=0` | on | Learn & Play's notes lie against its music as in the original, later than the Mac game's (not released; [The notes and the music](#the-notes-and-the-music)). |
| `RS_MODS_GUITARCADE_SKIP=0` | on | A Guitarcade game's tuner has no Skip Tuner, as in the original. |
| `RS_MODS_MENU_RETRY=0` | on | If the game asks for a menu before its file index has that menu's file, it doesn't ask again, as in the original. The screen can stay white for good. |
| `RS_MODS_ARRANGEMENTS=0` | on | Learn a Song's page fills a slot for every arrangement of a song, as in the original. A song with more than five crashes it. |
| `RS_MODS_SOUND_LOCK=0` | on | The menus and the sound share a list with no lock between them, as in the original. The game can crash now and then as a menu opens or closes. |
| `RS_MODS_TONE_BANKS=0` | on | A guitar tone can miss that one of its sounds has loaded, as in the original. The main menu can then stay an empty room after Multiplayer. |
| `RS_MODS_LONG_PLAY=0` | on | The game has numbers for 100 archives of songs, guitars and rooms, as in the original. It crashes in a very long sitting: after about 110 songs, or 35 sign-ins of a second player. |
| `RS_MODS_LOG=1` | off | Log what the built-in fixes apply to `logs/last-run.log`. |
| `RS_STEAM_DLC=LIST`, or `none` | your DLC, and the AppID of every archive in the copy's `dlc/` | Only these AppIDs (or none) count as the game's DLC, in place of the list the copy keeps. For tests ([How the game finds DLC](#how-the-game-finds-dlc)). |
| `RS_STEAM_ID=N` | the account the copy recorded: on Linux mostly the one Steam last signed in | The Steam account the game plays as ([Game files](#game-files)). |
| `RS_STEAM_LANGUAGE=NAME` | English, or Steam's record of an install of the game | The game's language, as Steam names it (`german`; [Game files](#game-files)). |
| `RS_STEAM_OWNED=LIST` | none | AppIDs of the first Rocksmith's DLC that count as owned, beside the ones a copy or refresh found. For tests: a copy finds the DLC you own, so no player needs it ([How the game finds DLC](#how-the-game-finds-dlc)). |
| `RS_STEAM_PERSONA=NAME` | the name of the account Steam last logged in, else `Player` | The player name the game gets from Steam. |
| `RS_METAL_RETINA=1` | off | Full resolution. On a desktop scaled above 100%, the game draws every pixel of the screen, which can take up to four times the graphics work. Off, the desktop enlarges the picture. At 100% it makes no difference. |
| `RS_RESOLUTION=WxH` | the screen's own; 1280x720 in a window | The Mac game's resolution, from 800x600 ([Window modes](#window-modes); not released). In full screen the game draws at most that size, in the screen's shape, scaled up to it. In a window it is the size at the start. `RS_METAL_SCALE` other than 100 decides it in full screen. Learn & Play's is in its own Rocksmith.ini. |
| `RS_METAL_SCALE=N` | 100 | The game renders at N% of the window's size, 50-200. Below 100, each frame is scaled up to the window: less graphics work for a softer picture, menus and text too. Above 100 it is drawn larger and scaled down (supersampling): a cleaner picture for more graphics work. What each costs: [PERFORMANCE.md](PERFORMANCE.md#renderer). |
| `RS_METAL_UPSCALE=0` | on | Sharper upscaling off: below a render scale of 100%, a plain bilinear scale instead of a bicubic one. |
| `RS_METAL_ANISO=N` | 16 (1 on a Raspberry Pi, not released) | The least anisotropic filtering of mipmapped textures, 1-16 (at most what the driver has). 1 keeps the game's own. |
| `RS_METAL_MSAA=N` | 1 (off) | MSAA on the game's 3D picture: 2, 4 or 8. Off by default on Linux, unlike the Mac's 4, as graphics built into the processor pay for it. |
| `RS_METAL_SHARPEN=N` | 0 | Sharpen the picture on the screen by N%, 0-100, after any scaling ([its cost](PERFORMANCE.md#renderer)). |
| `RS_HDR=auto`, `glow` or `vivid` | off | HDR: Auto HDR, Real glow or Vivid colours ([HDR](#hdr)). `RS_METAL_COLORS=vivid`, the Mac's switch, counts as `vivid` where `RS_HDR` isn't set. |
| `RS_HDR_WHITE=N` | the desktop's white | How bright white is in HDR, 50 to 1000 nits. |
| `RS_HDR_PEAK=N` | the screen's, as the desktop says, else 1000 | How bright the brightest lights are in HDR, 100 to 10000 nits. No more than the desktop says the screen can show. |
| `RS_GRAPHICS_CARD=VENDOR:DEVICE` | automatic | The graphics card the game draws on, by its PCI numbers, as `10de:1e07` (not released). One of two alike by its place too: `10de:1e07@0000:65:00.0`. `auto`: no choice, over the one in the installer ([More than one graphics card](#more-than-one-graphics-card)). |
| `RS_METAL_DRAWABLES=2` | off: one finished picture waits | Low-latency presentation: with vsync, each frame is finished before the next one starts, and none waits for the screen. Each is there up to a refresh sooner (not released). Where frames then come late, one waits again for a while. |
| `RS_METAL_HUD=1` | off | MangoHud over the game, where it is installed: the frame rate, frame times, and the processor's and graphics' load. With NVIDIA's driver it leaves out the graphics' readings, which make the picture hitch once a second there (`MANGOHUD_CONFIG=read_cfg,gpu_stats=0`: MangoHud's own settings file, without them), unless `MANGOHUD_CONFIG` is set. |
| `RS_WINDOW_ANY_SHAPE=0` | on | A window keeps 16:9, as in the original ([Window modes](#window-modes)). |
| `RS_FULLSCREEN=1`, or `0` | the game's setting | Full screen, or a window, at every start. |
| `RS_FPS=N` | the display's rate | A fixed frame rate, a whole number from 1 to 1000, with vsync off. |
| `RS_WAIT_FIRST=0` | on | For a comparison (not released): the wait for the screen, and how many finished pictures wait there, as the graphics driver and SDL have them. The keys and the notes on the screen are then older on X11, with Mesa 25 and earlier ([DESIGN.md](../DESIGN.md#screen-and-window)). |
| `RS_GL_BACKEND=vulkan`, or `gl` | the **Renderer** setting, else OpenGL | What the game draws with (a trial, not released). Where Vulkan can't run, the game draws with OpenGL in the same start, and `logs/last-run.log` says why (`[rs-gl] renderer:`). After two games in a row that ended in a crash, the setting goes back to OpenGL. The first time a screen comes up it can stutter, as its shaders are made then. Not with Vulkan yet: HDR ([DESIGN.md](../DESIGN.md#the-vulkan-renderer)). |
| `RS_GL_MTENGINE=1` | off | Mesa's multithreaded OpenGL: the game's drawing calls carried out on a thread of the driver's. |
| `RS_AUDIO_BACKEND=NAME` | the first that is running | The sound system: `pipewire`, `jack`, `pulse` or `alsa` ([Audio latency](#audio-latency)). |
| `RS_AUDIO_EXCLUSIVE=1` | off, or `ExclusiveMode` in `Rocksmith.ini` | Exclusive mode: the game takes its sound cards through ALSA ([Audio latency](#audio-latency)). |
| `RS_AUDIO_EXCLUSIVE_OUTPUT=CARD[,DEVICE]` | the interface the guitar is on, else the computer's own card | Where the game plays with ALSA. A card is named by its number, its id (the word in brackets in `/proc/asound/cards`) or a part of its name. DEVICE is one of its outputs (`/proc/asound/pcm`). Without one: device 0, or on a graphics card the HDMI or DisplayPort output a monitor is connected to. The installer's list writes `ID,DEVICE` (`NVidia,3`). `hw:1,3` is taken too. |
| `RS_AUDIO_FRAMES=N` | 256; 128 at `LatencyBuffer=1`; `RS_WWISE_BLOCK` when smaller | The buffer asked of the sound system, in frames (32-4096). 0: the game's own ([Audio latency](#audio-latency)). |
| `RS_LATENCY_BUFFER=N` | the game's setting | The game's `LatencyBuffer`, 1-16, which each start then writes ([Audio latency](#audio-latency)). |
| `RS_AUDIO_RT=0` | on | The game's audio thread is not a real-time thread. |
| `RS_AUDIO_INPUT_TRIM=0` | on | Stale guitar audio is not dropped. |
| `RS_AUDIO_INPUT_LEAN=1` | off | Lower guitar latency: no spare buffer of guitar input, 2.7 ms less delay at 128 frames, with PipeWire and JACK. Best where the input and the output share one clock (an interface on Pro Audio). A start whose timing keeps finding the buffer late takes the spare back, until it has gone unneeded for half a minute. With PulseAudio, exclusive mode and ALSA the guitar input keeps no spare buffer anyway: it is handed to the game as the output asks. In Learn & Play it keeps the game's own buffer of the guitar at one block, with every sound system (not released). |
| `RS_AUDIO_INPUT_HAND_OVER=0` | on | With PulseAudio, exclusive mode and ALSA: the guitar input is handed to the game as it comes, as with PipeWire and JACK. It is not kept and handed over as the output asks ([DESIGN.md](../DESIGN.md#audio)). |
| `RS_WWISE_BLOCK=64` | 256; Learn & Play 128 | Sound engine block (trial): 128, 64 or 32 frames made at a time in place of the game's own number, for less guitar delay ([DESIGN.md](../DESIGN.md#audio)). `RS_AUDIO_FRAMES` follows it unless that is set, and it switches `RS_AUDIO_ONE_CALLBACK` on unless that is set. Not released. |
| `RS_AUDIO_ONE_CALLBACK=1` | off; on with `RS_AUDIO_USB_STEADY`'s rule in place, and with PulseAudio (`=0`, or Off in the window, turns it off there) | Render sound when it is needed (trial). The game's sound engine renders in the output's own callback, a block when it is needed, not on its own thread a period ahead. That is 2.7 ms less delay at 128 frames, through an interface on Pro Audio with `RS_AUDIO_USB_STEADY` ([PERFORMANCE.md](PERFORMANCE.md#audio-latency)). In Learn & Play each piece of the game's sound is mixed as the sound system asks for it, and none is kept ready ([DESIGN.md](../DESIGN.md#audio), [PERFORMANCE.md](PERFORMANCE.md#learn--play-the-same-switches); not released). Not set, its output waits for sound the game hasn't written yet with PulseAudio, ALSA and exclusive mode (the last two not released). `=0` turns both off. |
| `RS_AUDIO_GUITAR_START=1`, `RS_AUDIO_GUITAR_LIMITERS=1`, `RS_AUDIO_GUITAR_GATE=1`, `RS_AUDIO_LAST_LIMITER=1` | off | A trial, not released: 2, 2, 2 and 1 ms less guitar delay in the game's sound engine, each by one number of its sound settings ([DESIGN.md](../../mac/DESIGN.md#the-guitars-delay-in-the-sound-engine)). In the window, both games: four switches named Guitar delay ([Less guitar delay: trials](#less-guitar-delay-trials)). |
| `RS_AUDIO_LAST_MOMENT=1` | off | Learn & Play: `RS_AUDIO_ONE_CALLBACK=1` and `RS_AUDIO_INPUT_LEAN=1` together, as the trial's first builds called them. The window writes those two in its place. |
| `RS_AUDIO_MIN_QUANTUM=1` | off (on a Steam Deck on, not released) | Lower PipeWire's minimum buffer while playing. Where PipeWire's minimum quantum (`clock.min-quantum`) is larger than the game's buffer, each start lowers it to the game's. A helper of the launcher's puts it back when the game ends ([Audio latency](#audio-latency)). |
| `RS_WIFI_POWER_SAVE_OFF=1` | off (on a Steam Deck on, not released) | Wi-Fi power saving off while playing. Where steamos-manager has it on, each start switches it off, as Steam's developer setting Enable Wi-Fi Power Management does. A helper of the launcher's switches it on again when the game ends. After a run that ended without it (power lost, the session killed), the next start does ([On a Steam Deck](#on-a-steam-deck)). |
| `RS_AUDIO_USB_STEADY=1` | off; the window suggests it while a USB audio device is plugged in | Steady latency for USB audio. Saving it writes a WirePlumber rule (PipeWire's timer, without USB's batch handling, for USB audio devices) and restarts WirePlumber. Off removes it. A lower delay, the same at every start, with an interface or the Real Tone cable ([Audio latency](#audio-latency)). |
| `RS_AUDIO_INPUT…`, `RS_AUDIO_CHANNEL_ENTRIES=N` | | The guitar input's channel, gain, level and list: [Guitar input](#guitar-input). |
| `RS_AUDIO_WAKE=0` | on | Learn & Play with `ExclusiveMode=0` (not released): the game's sound thread looks for room every millisecond, as in the original, and not as the output takes its sound. The notes then move less evenly ([DESIGN.md](../DESIGN.md#audio)). |
| `RS_AUDIO_STABLE_UIDS=0` | on | The game's own device scan, which opens each input again whenever a device comes or goes. |
| `RS_HUGE_PAGES=0` | on | The game's memory stays on ordinary pages ([DESIGN.md](../DESIGN.md#huge-pages)). In the environment only, for both games. |
| `RS_AUDIO_LOG=1` | off | Log the audio setup to `logs/last-run.log`. |
| `RS_BUILD_ONLINE=1` | off | For developers, on arm64 and for Learn & Play: the setup also builds the code the game can't reach, the old online services above all ([DESIGN.md](../DESIGN.md#what-the-build-leaves-out)). It takes effect at the next Install Again. The build then takes longer, and the game plays the same, offline (not released). |
| `RS_BUILD_FAST=0` | on | Learn & Play's build takes none of its short ways: one part after another, all of the game at `-O2` ([DESIGN.md](../DESIGN.md#installer-and-build)). Its build, and the Mac game's on arm64, then choose their number of jobs once, at the start. For whoever wants to rule them out (in the environment only; not released). |
| `RS_JOBS=N`, `LP_JOBS=N` | one for each processor thread, as far as they fit in the free memory | How many files the build compiles at once: the Mac game's on arm64, and Learn & Play's (in the environment only). |
| `RS_STEAM_LOG=1`, `RS_FILE_LOG=1` | off | Log the offline Steam layer's calls, and the files a mod serves, to `logs/last-run.log`. |
| `RS_LOAD_MODS=0`, `RS_MODS_PATH=PATH` | every `.so` in `mods/` | No mods; or another folder of mods, or one library (in the environment only). |
| `RS_MODS_OFF=NAME,NAME` | none | These mods in `mods/` aren't loaded. |
| `RS_FEED=1` | off | For a stream overlay or another program on this computer: the song, and the notes hit ([Mods](../../MODS.md#the-companion-feed)). |
| `RS_MODS_TIME=1` | off | Log how long each mod takes in a frame. |
| `RS_NATIVE_HOME=DIR` | `~/.local/share/rs-rearmed` | Another folder for the game files, settings, saves, logs and `guitar-input.ini`, as `--home DIR`. |

**Not in the Linux build**:

- `RS_METAL_COLORS` (the Metal renderer's colour choice), but for its `vivid`, which counts as `RS_HDR=vivid`;
- `RS_AUDIO_SET_RATE`, `RS_AUDIO_RS_NAMES` and `RS_AUDIO_INPUTS_FIRST` (CoreAudio's device scan);
- `RS_AUDIO_FAKE_INPUT`, `RS_AUDIO_FAKE_CABLES` and `RS_AUDIO_FAKE_GAIN_DB` (the Mac's test input and cables);
- `RS_D3D9_DISPLAY` (Learn & Play's).

Learn & Play's page has two of them, `RS_AUDIO_RS_NAMES` and `RS_D3D9_DISPLAY`
([below](#learn--plays-settings-and-switches)).

**Without a switch**: the offline Steam layer (`libsteam_api` with no client, saves in `steam/`); the game's own
network calls refused; the network guard in the program; the Uplay sign-in prompt skipped; and the offline keys in
`Rocksmith.ini`. Diagnostics switches: [TESTING.md](../TESTING.md#diagnostics).

**Mods**:

- Every `.so` in `~/.local/share/rs-rearmed/mods/` is loaded at startup, in name order. They survive a new version.
  One that is known to be too old for this version is left out, and the start says so
  ([design](../DESIGN.md#built-in-fixes-and-mods)).
  `RS_LOAD_MODS=0` starts without them. `RS_MODS_PATH` loads another folder or one library.
- A mod is a shared library built against `tools/ws7/recomp/runtime/rc_mod.h`. It has the same names and hook points
  as on the Mac, but needs a Linux build of its own: a Mac `.dylib` doesn't load here. To write one:
  [Writing a mod](../../MODS.md).
- Mods load only behind the network guard. The guard is linked into the program and logs its refusals to
  `logs/netguard.log`.
- Mods also need the guard's system-call filter in force. The filter holds for a program a mod starts too: no socket
  but a local one. It is no sandbox, though: a service outside it, asked over a local socket, can still go online.
- Where the filter can't be set, the game runs without mods and says so (`[rc] mods not loaded`). Learn & Play does
  the same without its guard.
- How mods hook the game: [DESIGN.md](../DESIGN.md#built-in-fixes-and-mods). Which mods have a Linux build:
  [Known issues](#known-issues).

### Learn & Play's settings and switches

With **Game: Learn & Play** chosen, **Settings and switches…** opens Learn & Play's own page, laid out
as this one. It writes `settings.env` and `options.env` in `learn-play/`. Its program reads them at every start, as the
Mac's Learn & Play app does (the `[settings]` and `[options]` lines of `learn-play/logs/last-run.log`). The Mac game's
files are not touched. **Renderer** is each game's own too (`learn-play/renderer`), here and in the installer's
window.

It has the same built-in mods, with **Faster loading and other fixes** in Learn & Play's words: it has no keyboard keys
of the Mac game's. It also has the switches its program reads on Linux:

- **The Mac installer's Learn & Play switches.** Among them are **Rocksmith device names** (`RS_AUDIO_RS_NAMES`: only
  the Real Tone Cable is called Rocksmith) and **Desktop size** (`RS_D3D9_DISPLAY`, under Advanced).
- **Players** (`RS_MODS_PLAYERS`, up to 4 by default, a beta) and **Highways side by side** (`RS_MODS_PLAYERS_VIEW`),
  as for the Mac game ([Three and four players](#three-and-four-players)). The first start after a change of Players
  makes the menus again, which takes some seconds.
- **Performance overlay** (MangoHud), as on the Mac game's page.
- **Latency buffer** (`RS_LATENCY_BUFFER`), as on the Mac game's page. Each start writes it into
  `learn-play/userdata/game/Rocksmith.ini` (`[Audio] LatencyBuffer`). Empty is the game's own setting, which you can
  also change in its Audio settings.
- **Lower guitar latency** (`RS_AUDIO_INPUT_LEAN`), as on the Mac game's page (a trial here, not released).
- **The trials for less guitar delay**, not released ([above](#less-guitar-delay-trials)): **Sound engine block**
  (`RS_WWISE_BLOCK`; 128, 64 and 32 here), **Render sound when it is needed** (`RS_AUDIO_ONE_CALLBACK`) and the four
  named **Guitar delay**, as on the Mac game's page.
- **Eleven of Linux's own**:
  - **Resolution** and **Graphics card**, as on the Mac game's page.
  - **HDR**, **HDR white brightness** and **HDR peak brightness**, as on the Mac game's page ([HDR](#hdr)).
  - **Note timing** (`RS_NOTE_TIMING`), as on the Mac game's page.
  - **Sound system**, **Exclusive mode** and **ALSA output**.
  - **Lower PipeWire's minimum buffer while playing** (`RS_AUDIO_MIN_QUANTUM`). It does nothing for sound in exclusive
    mode.
  - **Wi-Fi power saving off while playing** (`RS_WIFI_POWER_SAVE_OFF`).

  The last two are put back when the game ends, as for the Mac game.
- **Build the old online code too** (`RS_BUILD_ONLINE`, under Advanced; not released). It is for developers and takes
  effect at the next **Install Again** ([DESIGN.md](../DESIGN.md#what-the-build-leaves-out)).

**Exclusive mode** is a choice of three. By default it follows `ExclusiveMode` in Learn & Play's `Rocksmith.ini`, which
is on as the Windows game comes. So the game takes its sound cards through ALSA unless you choose **Off**
(`RS_AUDIO_EXCLUSIVE=0`). **Texture filtering** is read but not yet seen working in a game.

Not on the page:

- **Stable device identities** and **Set devices to 48 kHz**. They belong to the Mac game's sound. Learn & Play copies a
  device's identity, and its sound is always 48 kHz.
- **Steady latency for USB audio.** This is a WirePlumber rule for every program, which the Mac game's page writes or
  removes. Where it is on, Learn & Play has it too.

## On an Android phone

A beta: [how](../INSTALL.md#on-an-android-phone-beta), and [all about the app](../../../android/README.md). In a
terminal:

```sh
RS_Re-ARMed-<version>-x86_64.AppImage android [--learn-play] [--accept-licence] [--no-phone]
```

Without `--accept-licence` it shows Google's licence and asks. `--no-phone` ends after the build. What it adds is in
`android/` of the home: `tools/` (Google's, about 500 MB), `mac/` and `learn-play/` (the builds) and
`android-signing-key.json`. All but the key can be deleted: the next time makes it again. A game that is built in
another folder (**Build folder**, or `$RS_BUILD_DIR`) has its app's build there too, in `android/`.

## iPhone and iPad

Not applicable. The iPhone and iPad app (experimental, not released, [ios/README.md](../../../ios/README.md)) is the
Mac and Learn & Play editions' arm64 code. It is built and put on the device from a Mac install of either. This
edition runs the Mac game's x86-64 code on a PC. See [the Mac edition's section](../../mac/INSTALL.md#iphone-and-ipad).

## Update and uninstall

**Update.**

- The installer's window asks GitHub for the newest release when it opens. When there is a newer one, it
  offers it, with what is new in it.
- **Update Now** downloads the new AppImage and checks that it carries RS Re-ARMed's signature. It puts it in this
  one's place, under the same file name, and opens it. If anything goes wrong, this one stays as it was.
- Some offer only the release's page: 1.24.0 and earlier, a build in a checkout, an AppImage in a folder that can't be
  written to, and a system without the `openssl` program.
- By hand, download the new AppImage, or build again (`sh build-from-git.sh` updates the source and builds).
- Open the new AppImage once. With the game set up, it opens the installer's window, and the applications menu's copy
  in `app/` becomes that version. From a terminal: `./RS_Re-ARMed-<version>-x86_64.AppImage menu`.
- Its first start makes the copy's menu overlay again, where the tool for it changed ([Game files](#game-files)).
- Your saves and the game files are kept.
- A build from git has the version of the last release. The window names a newer one when there is one.
- On x86-64 nothing is downloaded or built again for the Mac game: its code runs as it is.

**Learn & Play**:

- The first start after an update links its program again with the new AppImage's part. That takes seconds, from what
  the last build kept.
- The link is refused when the new version changed the translator, the hook tables, the runtime's headers or the list
  of built-in fixes. A window says so. The program linked before starts instead, with the menus it had. **Install
  Again** with **Game: Learn & Play** builds it again, with the game files kept.
- When only the headers changed, that build compiles only the files the change reaches
  ([how](../DESIGN.md#installer-and-build)).
- A build folder on another disk, chosen under **Build folder** (not released) or given to `setup --learn-play` with
  `RS_BUILD_DIR`, is kept for later starts and installs (`learn-play/build-dir`). With its disk not connected, both ask
  for it. If you no longer have the disk, choose another folder in the window, or delete `learn-play/build-dir`. The
  next install then builds in RS Re-ARMed's own folder.
- The build folder's path can't have a space in it. Where RS Re-ARMed's own folder has one, the setup says how to give
  the build another.

**New DLC or custom songs**: a [refresh](#game-files).

**Uninstall.**

1. If **Steady latency for USB audio** is on, switch it off first in Settings and switches. That takes away its rule
   for WirePlumber. The rule applies to every USB audio device, not only while the game runs. By hand: delete
   `~/.config/wireplumber/wireplumber.conf.d/51-rs-rearmed-usb-audio.conf` and run
   `systemctl --user restart wireplumber`.
2. Back up `~/.local/share/rs-rearmed/steam/` to keep your progress.
3. Delete `~/.local/share/rs-rearmed`, `~/.local/share/applications/rs-rearmed.desktop` and
   `~/.local/share/icons/hicolor/scalable/apps/rs-rearmed.svg`. With Learn & Play, delete
   `rs-rearmed-learn-play.desktop` beside the first entry too. To remove Learn & Play alone, delete
   `~/.local/share/rs-rearmed/learn-play` and that entry.
4. The third-party mods' apps are their own: delete `rearmed-mods` and `rearmed-songbridge` in `~/.local/share`, and the
   entry and the icon of each, named the same, beside RS Re-ARMed's.
5. To get the space back, delete Steam's download of the Mac game too. It stays in Steam's download folder:
   `steamapps/content/app_221680`, under the folder Steam's client runs in. The DLC downloads are beside it, a
   `depot_<number>` folder each, in `app_221680` or in an `app_<number>` folder of its own. Where the copy is clones
   of them (btrfs, XFS), deleting them frees nothing until the copy goes too.
5. If the game files or the build are on another drive, delete `RS Re-ARMed` or `rs-rearmed-build` there too.

## Known issues

The short list is in the short guide's [Known issues](../INSTALL.md#known-issues). Here is why each happens, and what
else to know. The work still to do on them is in the [plan](../PLAN.md#open-issues).

- **The same as on the Mac** ([Mac known issues](../../mac/INSTALL.md#known-issues)). One differs a little: of two
  custom songs that share an arrangement ID or a song key, which one is listed can differ from the Mac. On Linux it
  follows the order of the files in `game/dlc`, which depends on the file system.
- **Only Mac song archives load in the Mac game.** Official DLC comes in its Mac version. Custom songs in their PC
  versions (`*_p.psarc`) don't load ([How the game finds DLC](#how-the-game-finds-dlc)). Learn & Play loads only those.
- **Guitar lag on PulseAudio.** On a desktop that runs PulseAudio itself, in some runs the guitar's sound waits 12 to
  21 ms before the game reads it, instead of 3 to 9, until the game is restarted.
  - The desktop's Sound settings window makes it worse. Its level meter records from the guitar's input, and
    PulseAudio then resamples the input.
  - A Wi-Fi card that is on but not connected makes PulseAudio's output run dry now and then, and the lag follows
    ([Troubleshooting](#troubleshooting)).
  - **Exclusive mode** bypasses PulseAudio.
  - In full: [Open issues](PLAN.md#open-issues).
- **Exclusive mode and interfaces split per channel.** Some interfaces' default profile makes one input of each
  channel: Behringer's UMC202HD, 204HD and 404HD, MOTU's M2 and M4, and others. In exclusive mode a mono input of such
  a device hears the device's channels averaged, and a stereo pair of it is refused. Found by reading the code; not
  yet seen ([Open issues](PLAN.md#open-issues)).
- **A sound server restarted while the game runs** leaves the game without sound until it is started again. Found by
  reading the code; not yet seen.
- **Steam Deck.** Its PipeWire crashed once while the game ran (2026-12-01). The cause isn't known
  ([Open issues](PLAN.md#open-issues)). An earlier crash there, when the device watch and the game listed the inputs at
  once, is fixed.
- **Setups not tried yet**: a standalone JACK server (jackd), Steam as a Flatpak or Debian's package, a second screen on
  GNOME, two players with **Players** at 2, the mouse pointer with **Full resolution** on a real scaled desktop, the
  main menu's ENUMERATE, and the AppImage on a desktop without FUSE ([Open issues](PLAN.md#open-issues)).
- **The game copy on another drive** (not released) needs a file system with links: not exFAT or FAT ([Game
  files](#game-files)). It hasn't been tried on a real second drive yet.
- **No renderer choice** in Adv Display Settings, and HDR in the place of COLOR, which belongs to the Mac's Metal
  renderer ([Renderer](#renderer)).
- **No network, even to this PC.** The game, and any program it or a mod starts, can open only local sockets. So a
  sound server or display reached over the network doesn't work with the game: `PULSE_SERVER=tcp:…`, or
  `DISPLAY=localhost:10.0` from `ssh -X`. The usual local ones do.
- **Mods.** rearmed-mods has a Linux build for x86-64 from its 0.22.0 and for arm64 from its 0.23.0, with every mod but
  two. ToneHost's helper is a Mac program. Song Stems is a Mac feature for now. RS Companion has no Linux build. The rest is in the
  [short list](../INSTALL.md#known-issues).

## Troubleshooting

Logs: `~/.local/share/rs-rearmed/logs/` (`last-run.log`, `previous-run.log`, `installer.log`,
`previous-installer.log`, `netguard.log`). `RS_MODS_LOG=1` and `RS_AUDIO_LOG=1` add what the built-in fixes and the
audio setup do.

| Message | What to do |
|---|---|
| `RS Re-ARMed needs Python 3, which is not on this system` | Install Python 3 with your distribution's package manager, then start RS Re-ARMed again. |
| `The first setup needs a window to show its progress and Steam's steps` | It was opened from the desktop with neither GTK 3 for Python nor `zenity`. Install one with your distribution's package manager (`python3-gobject`, or `python3-gi` with `gir1.2-gtk-3.0`; or `zenity`). Or open RS Re-ARMed from a terminal. |
| `The installer's window needs a desktop and GTK 3 for Python` | Install the package the message names (`python3-gobject`, or `python3-gi` with `gir1.2-gtk-3.0`). Or do the same from a terminal: `setup`, `refresh` and `run`, with the switches in `settings.env` and `options.env`. |
| `The setup needs the openssl program, which isn't on this system` | Install the `openssl` package with your distribution's package manager, then run the setup again. The setup's tools read the game's archives with it: the custom songs' AppIDs, the title logo and the menus' extra settings. |
| `RS Re-ARMed has no copy of the game's files in … yet: install it first` | Open the installer and click Install, or run `setup`. |
| `The copy of the game's files is incomplete (a setup or refresh was stopped)` | Run the setup again. What is copied is kept. |
| `RS Re-ARMed is already running`, `RS Re-ARMed is running: quit the game first` | One game runs at a time, and a setup or refresh doesn't run while the game does. Quit the game first. After an update the game takes some seconds longer to start: give it a moment. |
| `this copy of the game is a different build from the one RS Re-ARMed is made for` | The game folder you chose has another build. Leave **Mac game folder** empty (no `--game`): Steam's download is the build RS Re-ARMed is made for. |
| `Rocksmith2014.app is not in …: that is not the Mac game's folder` | The folder you chose must be the Mac game's, with `Rocksmith2014.app` in it. Or leave it empty for Steam's download. |
| `not enough free space for the game files` | The copy can't be clones here, so it is a real copy. (The file system isn't btrfs or XFS, or Steam's folder is on another one.) Free the space it names and run it again; what is copied is kept. Or set another home folder on a drive with room (`--home`, `RS_NATIVE_HOME`). |
| `note: Steam isn't signed in, so no DLC was downloaded`, `Steam's files don't list this account's DLC yet` | Quit Steam, open it again, and sign in with the account that owns the game. Then click **Refresh Game Files**. |
| `rs-rearmed is not built (make -C linux all gl)` | From a clone: build first ([3. The build on the system at hand](#3-the-build-on-the-system-at-hand)). |
| `[videos] the game's Bink library (libBink2Macx64.dylib) is not in …` | 1.24.0 and before: the home folder has no copy of the game's video library, and the Mac game's folder it was set up from has gone. The game runs, and closes when it opens a video, as a lesson does. Run the setup again, or a newer version. |
| `[rs-rearmed] no display` | The game was started outside a desktop session. Start it from the desktop, or from a terminal in it. |
| `[rs-rearmed] no window with an OpenGL compatibility context` | The OpenGL driver gives no compatibility context through EGL. Open an issue with `last-run.log`, naming the graphics card and driver. |
| `[audio] no sound server answered (PipeWire, JACK, PulseAudio)` | The game has the sound cards through ALSA, and other programs have no sound on them while it runs. Start the sound server, or choose one under **Sound system**. |
| `[audio] the real-time thread "rs-wwise" (…) ran 150 ms without a pause: the audio's threads are ordinary for 5 s` | Nothing to do. A thread of the game's sound was busy longer than a real-time thread may be. The game's audio engine does this at a new profile's first sign-in on a slower PC. Its threads were made ordinary, so the game goes on where the kernel would have ended it. A line after it says they are real-time again. If it comes often, the sound may break up then. |
| `[audio] PulseAudio's output ran dry` | PulseAudio found none of the game's sound to play: a gap. One to five in a start are common. If the count reaches 100: turn **Real-time audio thread** on, or use exclusive mode or PipeWire. |
| `[audio] RS_AUDIO_BACKEND=…: … did not answer, so the first that does` | The sound system chosen isn't running here. A JACK server not at 48,000 Hz is passed over too. Choose Automatic, or start that one. |
| `the performance overlay (RS_METAL_HUD=1) needs MangoHud, which is not installed here` | Install MangoHud, or turn the overlay off. |
| `the performance overlay: MANGOHUD_CONFIG is set, so MangoHud reads the GPU as it says` | With NVIDIA's driver, if the picture hitches once a second, add `gpu_stats=0` to your `MANGOHUD_CONFIG`. Or turn the overlay off. |
| `[rc] mods not loaded: the network guard's system-call filter could not be set` | The system refused the guard's filter. `logs/netguard.log` says why: a kernel without seccomp filters, or a sandbox that allows none. The game runs without its mods, which could reach the network without the filter. Start it outside the sandbox, or on a kernel with seccomp. |
| `[rs-rearmed] the game called …, which has no answer yet` | The game reached something the Linux build doesn't answer yet. Open an issue with `last-run.log`. |
| The sound stops for about half a second every two minutes | A Wi-Fi card that is on but not connected. If the PC is on a cable, turn the Wi-Fi off; the desktop's network menu is enough. Else connect it to a network. Why: the desktop has the card look for networks every two minutes. Some cards' drivers hold a processor for about 0.4 s to wake the card, on kernels that don't preempt there (Ubuntu 22.04's and Linux Mint 21's). The sound's threads stop with it. Seen with a Realtek RTL8192CE. |
| Other programs have no sound while the game runs | Exclusive mode, or ALSA as the sound system, has their cards. Turn it off, or choose PipeWire. |
| No sound from a monitor's speakers in exclusive mode | Choose the monitor's output under **ALSA output**. The list names the monitor connected to each HDMI and DisplayPort output. With a card's number alone, the game looks for the output with a monitor; an output without a monitor plays nowhere. |
| No guitar sound | Check the INPUT setting in the game (Real Tone cable, microphone, DIRECT CONNECT), and that the input is in its list. With `RS_AUDIO_LOG=1` the log has the inputs and each level set. |
| The game runs at a few frames a second on a Wayland desktop | Leave SDL's video driver to SDL: don't set `SDL_VIDEO_DRIVER` (or `SDL_VIDEODRIVER`). Forcing X11 (`SDL_VIDEO_DRIVER=x11`) ran at about 2 frames a second with NVIDIA's driver under KDE Plasma's Wayland session. |
| The game crashes | Open an issue with `last-run.log` and `previous-run.log`. |

When you report how it went, these details help:

- your distribution, graphics card and sound system (PipeWire, PulseAudio or JACK);
- your guitar input (the Real Tone cable or an audio interface);
- the two logs in `~/.local/share/rs-rearmed/logs/`: `installer.log` from the setup and `last-run.log` from the game.
  Each starts with the version and build. The run before each is kept as `previous-installer.log` and
  `previous-run.log`.

`./RS_Re-ARMed-<version>-x86_64.AppImage machine` prints most of the rest: the system, the OpenGL driver and what it
offers, the sound system and its inputs, Steam's folders and FUSE. It only reads, and names no account.
