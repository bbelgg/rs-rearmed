# Installing the Windows port (Learn & Play), in full

The short guide: [INSTALL.md](../INSTALL.md).

Rocksmith 2014 **Learn & Play** is a purchased edition that Steam offers for Windows only. Its license has no Mac
download, so the [Mac edition](../../mac/INSTALL.md) can't use it. RS Re-ARMed builds that Windows game into a native
arm64 Mac app, on your Mac, from your own copy. Nothing it produces may be shared. Songs, scoring, the Guitarcade,
Session Mode, Nonstop Play, lessons and the window modes work. What hasn't been tested is under
[Known issues](#known-issues).

On Linux, the Linux edition's installer sets this game up the same way: on x86-64 PCs, and on arm64 PCs as a beta
([Learn & Play on Linux](../../linux/INSTALL.md#learn--play)).

## Requirements

- A Mac with Apple Silicon (M1 or later), macOS 12 Monterey or later.
- Rocksmith 2014 **Learn & Play** on your Steam account. **Steam** for Mac, signed in with that account, downloads the
  Windows game for you: about 5.5 GB, plus about 16 MB for each DLC. All of it must be free up front, on a disk you
  choose or on the startup disk.
- A Real Tone cable, or another audio input the game accepts. macOS asks for microphone access the first time the game
  listens for your guitar ([What macOS will ask](#what-macos-will-ask)).
- Apple's command line tools, with their `python3`. The installer starts their installation when they are missing,
  and you click Install in Apple's window.
- Nothing else: no Rosetta, no Homebrew, no CMake, no steamcmd, no .NET. No Windows PC either, with the released
  installer ([Without the seed](#without-the-seed-the-one-time-capture)).
- An internet connection while building, for:
  - Steam's download;
  - the source of the release;
  - the build's Python packages (Capstone, Unicorn and pefile, with pip);
  - Microsoft's redistributables, only if Steam's copy is missing.
- About 25 minutes for the first build on an M2 (8 cores), about 2 GB free in the build folder, and 8 GB of memory
  ([what it needs](PERFORMANCE.md#the-build-memory-and-time)).
- The installer keeps 2 GB of the startup disk free for macOS, and counts that in before it starts.
- Room for the app's own copy of the game files ([Game files](#game-files)). It takes no extra space when Steam's
  download is on an APFS volume: the startup disk, or an external drive the download was redirected to, where the copy
  then goes. Otherwise it takes about 6 GB plus the DLC on the startup disk.

### What macOS will ask

These windows come from macOS, not from the installer, and can be hidden behind other windows. If a step stands
still, look for one. After two minutes without news, the installer says so too.

| When | The window | Answer | If you say no |
|---|---|---|---|
| The first step, without Apple's command line tools | Install the command line developer tools? | Install, then Agree. No password. | The installer waits. Open Apple's Installer shows it again. |
| The first step, with Xcode installed but new or just updated | Xcode's license, then "install additional required components" | Agree; Install, and your Mac's password (it goes to macOS, not to the installer) | The build can't run. The installer waits: Open Xcode shows it again. |
| A build folder or Steam download on another disk | RS Re-ARMed Installer, or Steam, would like to access files on a removable volume | Allow | That step fails. Turn it on in System Settings, Privacy & Security, Files & Folders, under the app's name, then Try Again. |
| The game's first start, when its files are on another disk | The game would like to access files on a removable volume. It asks once, for the game, as this edition has no launcher. | Allow | The game says it can't read its files, and stops. Turn it on in the same place in System Settings, then start the game again. |
| The game first listens for your guitar | The game would like to access the microphone | Allow | No guitar sound. Turn it on in System Settings, Privacy & Security, Microphone, then restart the game. |

The game doesn't use your Documents, Desktop or Downloads folders, so it never asks for them. If you put the build
folder in one of those, macOS asks the installer once.

Files & Folders lists only the apps macOS has asked, and you can't add one there. If the installer or the game says
macOS refused a folder, the message names the path. Then:

1. If the app isn't in Files & Folders, add it under **Full Disk Access** with the **+** button. Then quit it and open
   it again. The installer is wherever you keep it, such as Downloads. Learn & Play is in Applications in your home
   folder.
2. If the refused path is inside an app, add the app under **App Management** too, in the same place.
3. In a folder no privacy setting covers, such as the install's own or Steam's, the file is locked instead. The
   message says so. Unlock it in the Finder: **File > Get Info**, then untick **Locked**.

The Mac edition has the same table: [What macOS will ask](../../mac/details/INSTALL.md#what-macos-will-ask).

### Without the seed: the one-time capture

The Windows game's code is encrypted on disk, and only decrypted in memory while it runs. The released installer
carries a small seed (`seed.bin`, no game code). With it, the installer unpacks your own exe on the Mac, so **nothing
here applies to it**.

A build from a clone of this repository has no seed. It needs one you supply (`LP_SEED`), or a capture of your own
game's code, made once on a Windows PC in about 5 minutes. The install prepares the folder to take there and says what
to do. The steps are in [CAPTURE.md](../CAPTURE.md#path-a-harvest-the-image). The capture stays with you, and the image
built from it is kept for later runs.

## Install with the installer

Download and open **RS Re-ARMed Installer** as for the
[Mac edition](../../mac/details/INSTALL.md#install-with-the-installer). One installer builds both games, and macOS has
to be told to open it the first time.

Choose **Game: Learn & Play** (preselected when the Mac game is not installed) and click **Build & Install**. That is
all, if Steam is on this Mac and signed in with the account that owns Learn & Play. The installer does the same steps
as `tools/play-native/learn-play.sh`, from the source of its own release. The box above the log and **Stop** work as in
the Mac edition.

### The steps

1. **Checking Apple's tools**, then **Downloading source** and **Checking prerequisites**, as in the
   [Mac edition](../../mac/details/INSTALL.md#the-steps).
2. **Downloading the Windows game.** The installer opens Steam if it isn't open, and tells it to download the game,
   with your own account, into a folder of its own. Your Mac game and saves are never touched. Steam's window doesn't
   show this download; the progress is in the installer. What can come up:

   | The box says | What to do |
   |---|---|
   | **Install Steam** | Click Get Steam, install it and open it. |
   | **Steam is starting** | Wait. Steam may update itself first. |
   | **Sign in to Steam** | Sign in, in Steam's window, with the account that owns Learn & Play. |
   | **This Steam account doesn't have the game** | Open the Steam menu, choose Change Account…, and sign in with the one that owns it. Steam restarts, and the download starts by itself. |
   | **Steam lost its connection**, **The download has stopped moving**, **Steam couldn't download the game** | Check the Mac's internet connection. It goes on by itself, or click Try Again. If Steam was closed, the installer opens it again, and the download continues from where it was. |
   | **One step in Steam, please** | Rare: Steam ignored the installer. Its console is open and the command is copied: click in the box at the bottom of the console, press ⌘V, then Return. |

   If there isn't room on the startup disk, the installer asks for a folder on another disk. An external drive works;
   if macOS asks whether Steam may use it, click Allow. Or free some space and click Check Again. What Steam has
   already downloaded moves to the new folder. The [Mac edition](../../mac/details/INSTALL.md#the-steps) gets its game
   the same way when it isn't installed in Steam, into the same download folder. So a folder chosen for one edition is
   the other's too.
3. **Downloading your DLC.** Each DLC is a Steam download of its own. The installer reads which DLC your Steam account
   owns, and has Steam fetch them one after another ("12 of 73"). If it is stopped, the next run continues. One that
   fails doesn't stop the install: the box at the end names it, and Refresh Game Files tries again.
4. **Copying the game files**: the app's own copy of the game, `…/RS Re-ARMed/learn-play/game`
   ([Game files](#game-files)). It goes on the same APFS disk as Steam's download, where it takes seconds and no
   extra space.
5. **Getting Microsoft libraries**: the four DLLs the game loads. They come from Steam's Common Redistributables on
   your Mac, or from Microsoft's own redistributables if those are missing. Every file is checked.
6. **Code image**: your own exe is unpacked on the Mac, in a few minutes. A build without the seed asks for a capture
   folder here, or stops and says what to do.
7. **Building the game**: the game and the libraries are translated to C and compiled into one arm64 app. This is the
   long part. If it is stopped, run it again and it continues where it was.
8. **Installing**: `~/Applications/RS Re-ARMed Learn & Play.app`. The build files are deleted afterwards, except about
   140 MB of translated code that makes a later run much quicker.
9. **Preparing shaders**: the installed app compiles the game's Metal shaders once, so the first play doesn't stall on
   them. It takes about 20 seconds the first time, and a second on later installs. **Skip** ends it early; the game then
   compiles the rest as it first uses them.

The other choices:

- **Windows game folder** stays empty for Steam's download. Choose a folder only for a game copied from elsewhere,
  such as a Windows PC.
- **Refresh Game Files** (shown once the game is installed) has Steam fetch DLC you bought since. It also syncs the
  app's copy of the game files with Steam's folders again ([Game files](#game-files)).
- **Game files**, **Settings and switches…**, **Build folder**, quitting, the log and a newer release are as in the
  [Mac edition](../../mac/details/INSTALL.md#the-steps). For **Game files**, the game's drive is the one Steam's
  download is on.
- **Renderer** has no effect here ([Renderer](#renderer)).

A run ends as in the Mac edition: the box above the log says how, and the log's last lines say where everything is,
with the folder for [custom songs](#how-the-game-finds-dlc). Later, start **RS Re-ARMed Learn & Play** from
`~/Applications` (double-click, Launchpad or Spotlight).

## Install from a clone

```bash
tools/play-native/learn-play.sh [CAPTURE]      # or: tools/play-native/install.sh --learn-play [CAPTURE]
```

The same steps as the installer, in a terminal. With a seed (`LP_SEED`, or `win-x86/unpack/seed.bin`; git has none)
it needs nothing else. `CAPTURE` is an unzipped capture folder to use instead (or `LP_HARVEST`). With neither, the
first run prepares the capture folder, opens it and stops; run it again with the folder. Re-run it to update.
`tools/play-native/learn-play.sh --refresh` only refreshes the game files.

An earlier run's code image is used again when it is the one this version is made for (`image_sha256` in
`tools/targets/win-x86/target.toml`; `lp_install.py image-check EXE` says whether it is). Otherwise the seed makes it
again. Without a seed, the image of an earlier capture is used as it is.

| Variable | Default | Meaning |
|---|---|---|
| `RS_BUILD_DIR` | `build` in the repository | the build folder (no spaces in its path): the build goes to its `win-x86/lp`, the DLLs to `win-x86/dlls`, the image to `win-x86/image` |
| `LP_GAME_DIR` | Steam's download folder | the Windows game folder to copy from (for example a copy from a Windows PC) |
| `LP_HOME` | `~/Library/Application Support/RS Re-ARMed/learn-play` | the app's folder. The copy goes to its `game/`; for a game on another APFS drive, that is a link to the copy there |
| `RS_GAME_COPY_DIR` | `LP_HOME`, or the game's drive when that is another APFS drive | where a new copy goes: `DIR/learn-play/game`, with `game/` a link to it. `home`: in `LP_HOME`, whatever the drive. `drive`: on the game's drive. These two also move a copy that is in the other place ([Game files](#game-files)) |
| `LP_DOWNLOAD_DIR` | Steam's own folder | a folder on another disk for Steam's download, when the startup disk is short of space |
| `LP_SEED` | `win-x86/unpack/seed.bin` | the unpacker's seed |
| `LP_HARVEST`, `LP_HARVEST_V1` | none | the capture folder, when it is not given as `CAPTURE`; a harvester v1 capture of the same build, as its reference |
| `RS_STEAM_DIR` | `~/Library/Application Support/Steam` | the Steam folder |
| `LP_NATIVE_APP` | `~/Applications/RS Re-ARMed Learn & Play.app` | where to install the app |
| `LP_KEEP_BUILD` | the translated code is kept | `1`: keep all build files; `0`: delete them all, the cache too |
| `LP_JOBS` | what the cores and the memory allow | parallel jobs |
| `RS_BUILD_ONLINE` | on | `0`: leave out the code the game can't reach, the old online services above all: a shorter build (not released; not tried on a Mac yet: [the design](../DESIGN.md#what-the-build-leaves-out)) |
| `RS_WARM_SHADERS` | on | `0`: no "Preparing shaders" at the end. Run `tools/play-native/warm-shaders.sh "<the app>"` later to do it then |
| `RS_SHADER_CORPUS` | on | `0`: no shader corpus |
| `RS_MSL_CORPUS_FILE` | none | bundle this `rsmsl-corpus.bin` instead of making one |
| `RC_PY` | `venv/bin/python` in `RS_BUILD_DIR` | a Python with the packages of `win-x86/install/requirements.txt` |

The steps one at a time: `python3 win-x86/install/lp_install.py --help`.

## Game files

The app reads only its own copy, `~/Library/Application Support/RS Re-ARMed/learn-play/game/`, as Steam may clear its
download folder. The copy is made by `lp_install.py game-copy`, with `tools/play-native/gamefiles.py`. It has:

- the Windows game folder;
- the PC song archives, `*_p.psarc`, from the Windows game folder's `dlc/` and from the Mac game's `dlc` folder in each
  Steam library;
- in `game/.rearmed/steam.env`: your DLC, the language, and the account the game plays as.

That account is the one whose license has Learn & Play (depot 221683), whichever account is logged in later. With no
ownership ticket or appmanifest to name it, it is the account Steam last signed in. To choose it yourself, set
`RS_STEAM_ID` for a refresh: a SteamID64, or the number in `Steam/userdata/<number>`.

Where each of those comes from, for this game and for a Mac game from Steam's download (which is copied the same way):
[the Mac edition's table](../../mac/details/INSTALL.md#game-files). The language is English, unless the Mac game's
appmanifest is in Steam's library or `RS_STEAM_LANGUAGE` is set.

The **Direct Connect overlay** is made as in the Mac edition, from the copy's `cache.psarc` and `static.psarc`. The
copy's tools read the game's archives the same way too. But Learn & Play's exe shows what they need only once it is
unpacked. So the first copy leaves your DLC's list and the overlay to the build step, which keeps a note of it
(`game/.rearmed/toc-key`). A refresh after that needs neither the image nor the game folder.

- **Disk use.** On the same APFS volume the copy is clones: it takes seconds and no extra space, though `du` and the
  Finder count the full size. Once the copy is made, Steam's download may be deleted. If the copy is made of clones,
  deleting Steam's download frees nothing.
- **Steam's download on another drive.** As for a Steam library on another drive in the
  [Mac edition](../../mac/details/INSTALL.md#game-files), with the installer's **Game files** choice and
  `RS_GAME_COPY_DIR`. Here the copy on the drive is `RS Re-ARMed/learn-play/game` at its top, and the link to it is
  `…/learn-play/game`. A real copy takes about 6 GB plus DLC. `RS_GAME_COPY_DIR=DIR` puts a new copy in
  `DIR/learn-play/game`.
- **Refresh** after new DLC: **Refresh Game Files** in the installer, or `tools/play-native/learn-play.sh --refresh`.
  It has Steam fetch the DLC bought since, copies new and changed files, removes what the sources no longer have, and
  touches nothing else. `RS_DLC_FETCH=0` skips the fetch, and a fetch that fails does not stop the refresh. With
  Steam's download gone, the copy keeps the game's files and still takes new DLC, and a copy on Steam's drive can still
  be moved home. While Steam is still downloading the game, nothing is copied.
- **Stopped copies** continue on the next run. `game/.rearmed/manifest.json`, written last, marks a copy complete.
  Until then the app asks for a refresh and quits.

### How the game finds DLC

The game looks in one place only, when it starts: the `dlc` folder of its own copy
(`…/RS Re-ARMed/learn-play/game/dlc`), as in the [Mac edition](../../mac/details/INSTALL.md#how-the-game-finds-dlc).
The same five points, with what differs here:

1. **What gets into `game/dlc`.** Steam doesn't install the Windows game here, so nothing installs its DLC. Instead the
   installer has Steam download each DLC your account owns, as a download of its own ([the steps](#the-steps)). A copy
   or a refresh then takes every `*_p.psarc`, in subfolders too, from:
   - those downloads;
   - the Windows game folder's `dlc`;
   - the Mac game's `dlc` folder in each Steam library (Steam puts the PC archives there as well).

   It takes nothing else: the Mac archives, `*_m.psarc`, stay behind. A file the sources no longer have is removed
   from the copy at the next refresh.
2. **Which archives the game shows.** As in the Mac edition, from `game/.rearmed/steam.env`: the DLC your account's
   license lists, and the AppID of every archive in `game/dlc`.
3. **Custom songs** need one more thing: the built-in CDLC signature skip. It is on unless you switched it off in
   Settings and switches…. Put the songs straight into `game/dlc`, in the PC version, `_p.psarc`. Every install ends by
   naming that folder, and it is there even with no DLC. The game has the songs at its next start, whatever AppID they
   carry, and no refresh removes a song you put there. Songs in the Mac game's `dlc` folder in a Steam library work
   too: a copy or a refresh brings them over.
4. **Songs of the first Rocksmith.** As in the [Mac edition](../../mac/details/INSTALL.md#how-the-game-finds-dlc):
   - the game shows the songs of the first Rocksmith's DLC you own;
   - a copy or refresh finds those from Steam and its files, and says in the installer's log what it found;
   - `game/.rearmed/rs1-dlc.txt` lists every such DLC with its AppID, its songs and whether it counts.

   The account is the one Learn & Play plays as.
5. **New songs.** While you play, **ENUMERATE** in the main menu takes new archives from the folders the copy is made
   from, with no restart. It also finds ones put straight into `game/dlc`. DLC bought since, and changed or removed
   songs, need a refresh, which has Steam fetch the new DLC first.

The design, with the game's own calls, is in [DESIGN.md](../DESIGN.md#steam).

### The title logo

As in the [Mac edition](../../mac/details/INSTALL.md#the-title-logo), except that the build makes the logo, not the
install. A refresh that brings a new `static.psarc` removes it, and the next build makes it again.

The branding switch (`RS_REARMED=0`, or off in the installer's Settings and switches…) shows the game's own title
(`Rocksmith 2014 Learn & Play`) as the logo. It is also the app's name in the Dock, the menu and the window title. The
window title changes at the next start, the Dock and menu names at the next install. A tile already kept in the Dock
keeps the name it was added with: remove it and add the app again for the new name.

## Where things are

In the table, `…` is `~/Library/Application Support/RS Re-ARMed`.

| Where | What |
|---|---|
| `~/Applications/RS Re-ARMed Learn & Play.app` | the game: `rs2014_lp`, libRSOpenGL, the network guard, the game image and the DLL images; ad-hoc signed |
| `~/Library/Application Support/RS Re-ARMed/learn-play/game/` | the game folder the app reads: its own copy of the game files ([Game files](#game-files)). For a game on another APFS drive, a link to `<drive>/RS Re-ARMed/learn-play/game`, where the copy is |
| `…/learn-play/game/dlc/` | the songs the game has: your DLC, and the place for custom songs ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `…/learn-play/game/.rearmed/` | the copy's manifest (written last); where the copy comes from (`source.json`); the Steam facts (`steam.env`: your DLC, the first Rocksmith's DLC found as owned, the language, the account); and the first Rocksmith's DLC with their songs (`rs1-dlc.txt`, and Steam's answer about them in `rs1-owned.json`) |
| `…/learn-play/game/static.psarc` | a link the app sets at each start: to `static.psarc.original`, the game's own, or to `static.psarc.rearmed`, the [title logo](#the-title-logo) |
| `…/learn-play/game-dir` | the folder the game reads (one line) |
| `…/learn-play/gamefiles.py` | the tool that refreshes the copy |
| `…/learn-play/userdata/` | the game's writes: `game/Rocksmith.ini` (audio and display settings) |
| `…/learn-play/steam/<account>/221680/remote/` | your profiles and progress |
| `…/learn-play/logs/` | `last-run.log`, `previous-run.log`, `netguard.log` (with mods) |
| `…/learn-play/mods/` | mods loaded at startup |
| `…/learn-play/settings.env` | if you switched any off: the built-in mods switched off in the installer ([Settings and switches](#settings-and-switches)) |
| `…/learn-play/options.env` | if you set any: every other switch set in the installer ([Settings and switches](#settings-and-switches)) |
| `…/guitar-input.ini` | if you made one: the guitar input's channel and gain, for both editions ([Guitar input](#guitar-input)) |
| `…/learn-play/input-level-calibrated` | made by the game's first calibration: from then on, the level saved in your profile counts. Delete it to start over ([Guitar input](#guitar-input)) |

On the first start, your Steam saves for the game, if Steam has any on this Mac, are copied once into `steam/`. They
are copied without `crd` (stored Ubisoft credentials). RS Re-ARMed never writes your Steam saves.

## Playing

Start **RS Re-ARMed Learn & Play** from `~/Applications`. It runs offline: no Steam client, no Ubisoft login, no
network. Enter on the title screen goes straight to the profile list.

Custom songs (CDLC) load as they are, in their PC version, `*_p.psarc` ([Known issues](#known-issues)). Put them in
`game/dlc` ([How the game finds DLC](#how-the-game-finds-dlc)). To add a song while you play, put it there (or in the
Mac game's `dlc` folder) and press **ENUMERATE** in the main menu. It is in the list a moment later, with no restart.
Changed or removed songs, and new DLC, need a [refresh](#game-files).

### Keys

The game reads the keyboard through DirectInput: a Mac key arrives as the Windows key in the same place. The window
must be in front.

| Game prompt | Press |
|---|---|
| ENTER | Return |
| ESC | Esc |
| DELETE (for example "Skip Tuner") | **fn + Delete** (plain Delete is Backspace, which the game takes as "back") |
| SPACE / CTRL / TAB / SHIFT / ALT | the same keys |

From the title to a song: Return (title), Return (profile, or New profile), Return (LEARN A SONG), Return (the song),
Return (Play Song). Then tune, or skip with fn + Delete and Return on "Yes, continue without tuning". Return on the
tuner itself is Calibrate, which waits for the guitar.

### Window modes

The game starts full screen: a borderless window over the main screen. Its own setting picks the mode, at once and
without a restart: from the main menu, Space (Tools) > Options > Visual Settings > Windowed Mode, then Windowed,
Non-Exclusive Fullscreen or Exclusive Fullscreen. Resolutions, below it, sets the size. The mode is saved as
`[Renderer.Win32] Fullscreen` in `userdata/game/Rocksmith.ini`. Full screen from a window covers the display the
window is on.

In a window, drag the edges to resize. The new size becomes the game's resolution, and the window takes any shape.
The green button, Control-Command-F or Shift-Command-F gives macOS full screen, at the screen's size. In the game's own
full screen, either key gives a window of the screen's shape instead. The game stays in its full-screen mode, so
resizing that window scales the picture. Command-Q, the close button and the game's own Exit all quit through the game's
shutdown. The display mode never changes.

The game follows the shape itself, with no bars, as in the
[Mac edition](../../mac/details/INSTALL.md#window-modes). On Windows this game keeps a 16:9 picture with bars.
`RS_WINDOW_ANY_SHAPE=0` does that here too, and a resized window then scales the picture with its shape kept.

### Renderer

Metal only, so there is no choice and no fallback ([Known issues](#known-issues)).

### Audio latency

The two steps of the [Mac edition](../../mac/details/INSTALL.md#audio-latency) hold here:

1. In the game's Audio settings, set the audio engine setting to 1, then restart the game. Use 2 if the sound
   crackles. The game's default is 4.
2. Listen through headphones or a USB audio interface, not the built-in speakers (about 20 ms of processing).

The setting is `[Audio] LatencyBuffer` in `userdata/game/Rocksmith.ini`, and only the game sets it: there is no
`RS_LATENCY_BUFFER` (on Linux there is). The output device's buffer is `RS_AUDIO_FRAMES` (default 256; 128 on an
interface that also has inputs; the sound engine's block when that is a smaller one). The delay has not been measured
against the Mac edition.

### Guitar input

The same as in the Mac edition, from the same code and the same `guitar-input.ini`:
[Guitar input](../../mac/details/INSTALL.md#guitar-input). All of these hold here:

- the list with each channel of an interface;
- the calibration that can boost;
- the per-device `Channel` and `GainDb`;
- the `RS_AUDIO_INPUT…` switches.

Only a device named "Rocksmith USB Guitar Adapter" counts as the Real Tone cable.

Two devices of the same name are told apart as on the Mac ("NAME 2"). Unlike on the Mac, the list of
Microphone and Direct Connect still has the Real Tone cable here.

On iPhone and iPad (experimental) the file is `guitar-input.ini` in the app's folder, the one the Files app shows
([ios/README.md](../../../ios/README.md#playing)).

### Two players

As in the Mac edition: [Two players](../../mac/details/INSTALL.md#two-players). While
[three and four players](#three-and-four-players) are on, as they are by default, the profile and the inputs are chosen
on the Multiplayer options. SWAP CABLE ASSIGNMENT on interfaces hasn't been played in this edition yet.

### Three and four players

As in the Mac edition ([Three and four players](../../mac/details/INSTALL.md#three-and-four-players)), from the same
code. It is a beta and on by default. It needs **Menu additions** and **Two players on any input**, which are on by
default too. The menu overlay with the files of players 3 and 4 is made from this game's own files.

The options, the song's page, the tuner, the results and the rest are the Mac edition's. That includes
[a microphone](../../mac/details/INSTALL.md#a-microphone) for any player.

- What players 3 and 4 choose on the options is kept in `players.txt` in Learn & Play's home
  (`~/Library/Application Support/RS Re-ARMed/learn-play/`).
- What they change in their profiles is written to them in the app's copy of the saves, as on the Mac.

What has been run and what is left: [PLAN.md](PLAN.md#next-work).

#### Turning it off

1. In the installer, choose Learn & Play and open **Settings and switches…**.
2. Under Multiplayer, set **Players** to **2 (off)** and click Save.
3. Start the game again ([as on the Mac](../../mac/details/INSTALL.md#turning-it-off)).

Nothing of this then runs, and that start makes the game's own menus again. By hand, it is the line
`RS_MODS_PLAYERS=2` in `options.env` in Learn & Play's home.

## Settings and switches

Every `RS_*` switch below is set in the installer (**Settings and switches…**). The exceptions are `RS_MODS_PATH`,
set only with `launchctl setenv` or `open --env`, and the other diagnostics switches in
[TESTING.md](../TESTING.md#diagnostics).

The installer writes the built-in mods to `settings.env`, and every other switch to `options.env`, in
`~/Library/Application Support/RS Re-ARMed/learn-play/`. The app reads them at every start. Without the files,
everything is the game's own setting. By hand, the files are lines of `KEY=0` or `KEY=1` for the built-in mods and the
other on/off switches, and `KEY=value` for the rest. Other lines are ignored. A switch only the Mac edition has is
passed on and does nothing. The top of `logs/last-run.log` says what was used. The Mac edition has its own files, read
the same way.

```
RS_MODS_INTRO=0
RS_REARMED=0
```

```
RS_METAL_MSAA=2
RS_AUDIO_FRAMES=128
```

**In the game.** OPTIONS → ADV DISPLAY SETTINGS lists eleven of the switches after the game's own rows: FRAME RATE,
ANY WINDOW SHAPE, LOW LATENCY, METALFX UPSCALING, FULL RETINA RESOLUTION, RENDER SCALE, SHARPENING, ANTI-ALIASING,
TEXTURE FILTERING, COLOR and PERFORMANCE OVERLAY. These are the Mac edition's thirteen without RENDERER and
MULTITHREADED GL ENGINE.

A last row, MOD SETTINGS, opens the page with your mods' settings (new in 1.25.0). Control+O
opens it too. If it doesn't, press Escape first. The arrow keys change a setting, and Escape closes the page. The page is for mods
that keep their settings there. With none, the row is greyed with NO MOD HAS ANY, and nothing opens. Re-ARMed Mods has
its settings in its own app.

- A change is written to `options.env`, as the installer writes it.
- SHARPENING, ANTI-ALIASING, TEXTURE FILTERING and COLOR take effect at once, as in the Mac edition. The others take
  effect the next time the game starts. The Mac edition also takes LOW LATENCY at once, and PERFORMANCE OVERLAY in a
  game started with it.
- A switch set for the login session (`launchctl setenv`) still wins. Its row shows the session's value, greyed, with
  SET FOR THIS SESSION.
- LOW LATENCY is greyed at a fixed FRAME RATE. The exception is when `RS_METAL_DRAWABLES` has a value the row has no
  choice for (3); the row can then take it out. METALFX UPSCALING is greyed with nothing upscaled.
- The list scrolls with the focus, and its scroll bar can be dragged.
- The rows come with the menu overlay, so not with `RS_MODS_OVERLAY=0`.
- On Linux the list is the Linux edition's, in its words
  ([Linux's settings](../../linux/details/INSTALL.md#settings-and-switches)).

Every switch is an environment variable, and the app reads its own: there is no launcher in between. Start the app
with `open --env`, or set the switch for the login session with `launchctl setenv`, as for the
[Mac edition](../../mac/details/INSTALL.md#settings-and-switches), which then sees it too. Either wins over both files:

```bash
open -n --env RS_FULLSCREEN=0 "$HOME/Applications/RS Re-ARMed Learn & Play.app"
```

The installer's Settings and switches… names every switch set with `launchctl setenv`, since it wins over the page.
Its Clear overrides… unsets them, after asking.

Each row is a switch set away from its default, and what that does. Everything is compiled into the app.

| Switch | Default | What |
|---|---|---|
| `RS_MODS_BYPASS=0` | on | the CDLC signature skip, a rewrite of [RSBypass](https://github.com/aik002/RSBypass), off: the song-file signature check and the list of known song keys work as in the original, and custom songs are not listed |
| `RS_MODS_FIXES=0` | on | the [rs-mac-fixes](https://github.com/glebb/rs-mac-fixes) behaviours this game has, off: faster loading with large libraries (the batched DLC mounting, the song path cache and the number-table hash) and a higher open-file limit |
| `RS_MODS_BUDGET_MS=N` | 50 | the time per frame for mounting DLC archives, in ms. 0 mounts one per frame and asks every file question of the whole file system, as the game does |
| `RS_MODS_INTRO=0` | on | the intro screens play |
| `RS_MODS_AUTOSAVE=0` | on | the Auto Save warning shows after profile select |
| `RS_MODS_OVERLAY=0` | on | the game reads `cache.psarc` alone, without the overlay: no DIRECT CONNECT, SHOP instead of ENUMERATE, UPLAY instead of EXIT GAME, and the lists' scroll bars as the game has them ([Game files](#game-files)) |
| `RS_MODS_MULTIPLAYER=0` | on | [two players](#two-players): Player 2 on a Real Tone cable only |
| `RS_MODS_PLAYERS=2`, or `3` | 4 | Players: `2` turns [three and four players](#three-and-four-players) (a beta) off, `3` is up to three. Needs the menu overlay and any input for Player 2, so it is off with `RS_MODS_OVERLAY=0` or `RS_MODS_MULTIPLAYER=0`. The first start after it is switched on or off makes the overlay again |
| `RS_MODS_PLAYERS_VIEW=normal` | optimized | Highways side by side, with three or four players: the game's own view of each, whole and smaller. [The optimized view](../../mac/details/INSTALL.md#three-and-four-players) is closer, fills the player's part of the screen and moves as little as it can |
| `RS_MODS_PLAYER3_PROFILE=NAME`, `RS_MODS_PLAYER4_PROFILE=NAME`, `RS_MODS_PLAYER3_INPUT=NAME`, `RS_MODS_PLAYER4_INPUT=NAME` | none | for tests, with three or four players on: the saved profile and the input (as the game lists it) that a third and a fourth player start with, in place of what was chosen the last time ([TESTING.md](../TESTING.md#three-and-four-players-in-a-song)) |
| `RS_REARMED=0` | on | the game's own title as the logo and app name ([The title logo](#the-title-logo)). Set for the build, no logo is made |
| `RS_MODS_FRAME_RATE=0` | on | calibration and the tuner count in frames, as in the original, which goes wrong above 60 Hz |
| `RS_NOTE_TIMING=N` | 0 | the notes and the lyrics come N ms sooner against the music, -300 to 300, or later below 0, on top of the game's own Display Lag Correction (OPTIONS, VISUAL SETTINGS). When a note counts as hit stays as it is. Not on the installer's page yet, and not tried on a Mac (not released; [DESIGN.md](../../mac/DESIGN.md#the-notes-against-the-music)) |
| `RS_AUDIO_GUITAR_START=1`, `RS_AUDIO_GUITAR_LIMITERS=1`, `RS_AUDIO_GUITAR_GATE=1`, `RS_AUDIO_LAST_LIMITER=1` | off | Four switches named Guitar delay (a trial, not released, not tried on a Mac): 2, 2, 2 and 1 ms less guitar delay in the game's sound engine, each by one number of its sound settings ([DESIGN.md](../../mac/DESIGN.md#the-guitars-delay-in-the-sound-engine)) |
| `RS_AUDIO_ONE_CALLBACK=1` | off; on with a smaller `RS_WWISE_BLOCK` (`=0`, or Off on the page, turns it off there) | Render sound when it is needed (a trial, not released, not tried on a Mac): each piece of sound is mixed as the output asks for it, with the newest guitar sound in it, and none is kept ready ([Less guitar delay: trials](../../mac/details/INSTALL.md#less-guitar-delay-trials)) |
| `RS_AUDIO_INPUT_LEAN=1` | off | Lower guitar latency (a trial here, not released, not tried on a Mac): the game's own buffer of the guitar's sound is kept to one block. Without it, what a slow moment leaves there is heard late from then on, by up to 37 ms |
| `RS_WWISE_BLOCK=64`, or `32` | 128 | Sound engine block (a trial, not released, not tried on a Mac): the frames of sound the game's sound engine mixes at a time, for less guitar delay ([Less guitar delay: trials](../../mac/details/INSTALL.md#less-guitar-delay-trials)). `RS_AUDIO_FRAMES` follows it unless that is set, and it switches `RS_AUDIO_ONE_CALLBACK` on unless that is set |
| `RS_MODS_GUITARCADE_SKIP=0` | on | a Guitarcade game's tuner has no Skip Tuner, as in the original |
| `RS_MODS_MENU_RETRY=0` | on | a menu asked for before the game's file index has its file is not asked for again, as in the original: the screen can stay white for good |
| `RS_MODS_ARRANGEMENTS=0` | on | Learn a Song's page fills a slot for every arrangement of a song, as in the original: a song with more than five crashes it |
| `RS_MODS_SOUND_LOCK=0` | on | the menus and the sound share a list with no lock between them, as in the original: the game can crash now and then as a menu opens or closes |
| `RS_MODS_TONE_BANKS=0` | on | a guitar tone can miss that one of its sounds has loaded, as in the original: the main menu can then stay an empty room after Multiplayer |
| `RS_MODS_LONG_PLAY=0` | on | the game has numbers for 100 archives of songs, guitars and rooms, as in the original: it crashes in a very long sitting, after about 110 songs or 35 sign-ins of a second player |
| `RS_MODS_LOG=1` | off | log what the built-in fixes apply to `logs/last-run.log` |
| `RS_STEAM_DLC=LIST`, or `none` | your DLC, and the AppID of every archive in the copy's `dlc/` | only these AppIDs (or none) count as the game's DLC, in place of the list the copy keeps. For tests: that list has every song in the copy already, so no player needs it ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `RS_STEAM_ID=N` | the account whose license has the game | the Steam account the game plays as ([Game files](#game-files)) |
| `RS_STEAM_LANGUAGE=NAME` | the Mac game's in Steam, else English | the game's language, as Steam names it (`german`; [Game files](#game-files)) |
| `RS_STEAM_OWNED=LIST` | none | AppIDs of the first Rocksmith's DLC that count as owned, beside the ones a copy or refresh found. For tests: a copy finds the DLC you own, so no player needs it ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `RS_STEAM_PERSONA=NAME` | the name of the account Steam last logged in, else `Player` | the player name the game gets from Steam |
| `RS_METAL_UPSCALE=0` | on | no MetalFX upscaling on a Retina screen: a plain bilinear scale, as on macOS 12, which has no MetalFX |
| `RS_METAL_RETINA=1` | off | render every pixel of a Retina screen, about 4x the GPU work. Otherwise the game renders in points, and each frame is scaled up to the screen's pixels |
| `RS_METAL_SCALE=N` | 100 | the game renders at N% of its size, 50-200. More below the table |
| `RS_METAL_COLORS=vivid` | sRGB | leave the picture untagged, so a wide-colour (P3) screen, such as a Mac's own, shows it more saturated than the game made it |
| `RS_METAL_ANISO=N` | 16 | the least anisotropic filtering of mipmapped textures, 1-16. 1 keeps the game's own (1x to 4x) |
| `RS_METAL_MSAA=N` | 4 | MSAA on the game's 3D picture (its screen-sized targets with depth): 1 (off), 2, 4 or 8 |
| `RS_METAL_SHARPEN=N` | 0 | sharpen the picture on the screen by N%, 0-100, after any upscaling |
| `RS_METAL_DRAWABLES=2`, or `3` | 3 with vsync, 2 without | the frames queued for the screen. 2 with vsync is low-latency presentation: each frame is on the screen a refresh sooner, and a late one is shown as a repeat |
| `RS_METAL_HUD=1` | off | Apple's Metal Performance HUD over the game (macOS 13 and later): its frame rate, frame times and GPU memory |
| `RS_WINDOW_ANY_SHAPE=0` | on | 16:9 with bars, as on Windows, and a resized window keeps the game's resolution ([Window modes](#window-modes)) |
| `RS_FULLSCREEN=1\|0` | the game's setting | force full screen, or a window |
| `RS_D3D9_DISPLAY=WxH` | the screen's size | the desktop size the game sees |
| `RS_FPS=N` | the display's rate | a fixed frame rate, a whole number from 1 to 1000, with vsync off |
| `RS_AUDIO_FRAMES=N` | 256; `RS_WWISE_BLOCK` when smaller | the output device's buffer, in frames (at least 32). 0 leaves the device's ([Audio latency](#audio-latency)) |
| `RS_AUDIO_RT=0` | on | the audio thread is not a real-time thread |
| `RS_AUDIO_WAKE=1` | off | with `ExclusiveMode=0`, the game's sound thread wakes as the device takes its sound, not every millisecond, so that the notes move evenly. On in the Linux edition; not tried on a Mac (not released; [DESIGN.md](../DESIGN.md#audio)) |
| `RS_AUDIO_INPUT_TRIM=0` | on | stale guitar audio is not dropped |
| `RS_AUDIO_SET_RATE=0` | on | a device is not switched to 48 kHz |
| `RS_AUDIO_RS_NAMES=0` | on | keep CoreAudio's device names (by default only the cable is called "Rocksmith") |
| `RS_AUDIO_INPUT…`, `RS_AUDIO_CHANNEL_ENTRIES=N` | | the guitar input's channel, gain, level and list: [Guitar input](../../mac/details/INSTALL.md#guitar-input) |
| `RS_AUDIO_FAKE_INPUT=…`, `RS_AUDIO_FAKE_GAIN_DB=N` | none | for tests: an input device that isn't there, "RS Re-ARMed Test Input", whose channels play WAV files, tones or silence ([Mac testing](../../mac/TESTING.md#unattended-runs)) |
| `RS_AUDIO_FAKE_CABLES=…` | none | for tests: Real Tone Cables that aren't there, one a WAV file, tone or silence each ([Mac testing](../../mac/TESTING.md#unattended-runs)) |
| `RS_AUDIO_LOG=1` | off | log the audio setup to `logs/last-run.log` |
| `RS_STEAM_LOG=1`, `RS_FILE_LOG=1` | off | log the offline Steam layer's calls, and the files a mod serves, to `logs/last-run.log` |
| `RS_LOAD_MODS=0`, `RS_MODS_PATH=PATH` | every `.dylib` in `mods/` | no mods; another folder of mods, or one library (`launchctl setenv` or `open --env` only) |
| `RS_MODS_OFF=NAME,NAME` | none | these mods in `mods/` aren't loaded |
| `RS_FEED=1` | off | for a stream overlay or another program on this computer: the song, and the notes hit ([Mods](../../MODS.md#the-companion-feed)) |
| `RS_MODS_TIME=1` | off | log how long each mod takes in a frame |
| `LP_HOME=DIR` | `~/Library/Application Support/RS Re-ARMed/learn-play` | another folder for settings, saves and logs. The installer's Settings and switches… writes to the default folder only |
| `LP_GAME_DIR=DIR` | the folder in `game-dir` | another game folder (any folder with the game; the copy check is skipped) |

**Render scale** (`RS_METAL_SCALE=N`):

- N% is of the game's size. With `RS_METAL_RETINA=1`, it is of the backing pixels.
- Below the screen's pixels, each frame is scaled up to them with MetalFX. That is less GPU work for a softer picture,
  menus and text too.
- Above them, it is scaled down (supersampling). That is a cleaner picture, with less shimmer on thin lines and fine
  textures, for more GPU work. Not yet tried in this edition.
- On a Retina screen without `RS_METAL_RETINA=1`, N% is of its points. So 200% is the screen's own pixels, and nothing
  is scaled down.
- With `RS_METAL_RETINA=1`, 200% is four times the screen's pixels: 6720x4200 for one that looks like 1680x1050.

Without a switch, as in the Mac edition, the offline Steam layer is in place and the Uplay sign-in prompt is skipped.
The game's own network calls are refused. Diagnostics switches: [TESTING.md](../TESTING.md#diagnostics).

Mods: every `.dylib` in `~/Library/Application Support/RS Re-ARMed/learn-play/mods/` is loaded at startup, and
survives a reinstall. A mod has to be built with `rc_mod.h`
([how](../../MODS.md)). The same dylib then runs in the Mac edition. One built
without it is left out, with a line in the log. Mods load only with the network guard in the process, which logs to
`logs/netguard.log`. How mods hook the game: [DESIGN.md](../DESIGN.md#built-in-fixes-and-mods). What a mod can't do
here yet: [Known issues](#known-issues).

## On an Android phone

Not yet from a Mac. The Linux edition's installer, on an x86-64 PC, builds either game's app and puts it on a phone (a
beta, not released): [how](../../linux/INSTALL.md#on-an-android-phone-beta).

## iPhone and iPad

Experimental, not released, built from a clone. The same game, seam and renderer are compiled for iOS, in an app you
sign with your own Apple account and put on your own device from this Mac. The game files, saves and settings are
copied from this install. It is played by touch, with the Real Tone Cable or a USB audio interface. It was run on an
iPhone 15 Plus by the iOS branch's author, before the app became shared with the Mac edition. It has not been run on a
device here since.

The steps and the details: [ios/README.md](../../../ios/README.md). Custom songs AirDropped to the device land in the
Files app's Downloads. They are copied in from a song folder the app is given once, or by opening them with the app.
The Mac edition's: [iPhone and iPad](../../mac/details/INSTALL.md#iphone-and-ipad).

### What it takes

- Xcode with the iOS SDK (built with 26.5), signed in to an Apple account, and a device with Developer Mode on (iOS 17
  or later). The first build translates the game: 30-40 minutes.
- Free space on the device: about 5.5 GB for the game files, plus the songs you add ([Songs](#songs)).
- The first copy's time was not measured. The device has to stay unlocked while it runs. Later copies send only what
  changed.

### Songs

As the [Mac edition's](../../mac/details/INSTALL.md#songs), with the PC version of the songs (`*_p.psarc`). The deploy
leaves out `dlc/`. Songs get into `game/dlc` in two ways:

- with Finder or the Files app, straight into `game/dlc` (On My iPhone > Learn & Play > game > dlc), where they are
  read in place;
- from the song folder in the key bar's MORE, or by AirDrop and "Open with". These are copied into
  `game/dlc/ios-import`. Don't choose a folder inside the app's own.

Then choose **ENUMERATE** in the main menu. A later deploy never removes or replaces them. `LP_IOS_DLC=1` copies the
Mac's `dlc/` as well, checked against this Mac's free space; the device's can't be read from the Mac. Not yet run with
Learn & Play on a device.

### Accounts

- A free Apple account's builds last 7 days. After that, the app is built and installed again. A free account allows
  3 apps on a device, and the device has to trust the developer once.
- The app asks for `extended-virtual-addressing` and `increased-memory-limit`. A free account accepts the second and
  refuses the first (measured on an iPad Air and an iPhone 16e). So `LP_IOS_BASIC=1` builds without both: the way the
  iPhone 15 Plus run was made. A paid account takes both.

### Saves

As the [Mac edition's](../../mac/details/INSTALL.md#saves): the device's progress is its own, and doesn't sync with the
Mac's. The deploy copies `steam/` and `userdata/` only to an app that has none, never over it.
`ios/deploy_lp.sh device pull` brings the device's back beside the Mac's (not yet run with Learn & Play).

### Built by each owner, never shared

As the [Mac edition's](../../mac/details/INSTALL.md#built-by-each-owner-never-shared): the build carries the game, so
there is no IPA, TestFlight or sideloading source. Each owner builds for their own device.

### More than one device

`LP_IOS_DEVICE=<name or identifier>` (the Mac edition's `RS_IOS_DEVICE`) chooses the device. Otherwise the first
device `xcrun devicectl list devices` lists is used, and a locked one refuses the install.

## Update and uninstall

- **Update**: open the installer. It offers a newer release at its start, and **Update Now** replaces the installer
  with that release's, as in the [Mac edition](../../mac/details/INSTALL.md#update-and-uninstall). One installer serves
  both games. Then choose Learn & Play and click **Build & Install**: the game stays as it is until you do. By hand,
  pull and run `learn-play.sh` again. The game image is reused, and so is the translated code when the new version can
  use it. Otherwise the build takes as long as the first; the release notes say so. Your saves are kept, and the game
  files are refreshed.
- **New DLC**: a [refresh](#game-files).
- **Uninstall**: delete the app and `~/Library/Application Support/RS Re-ARMed/learn-play`. Back up `steam/` first to
  keep your progress. That removes the copy of the game files too, unless the game is on another drive. Then
  `learn-play/game` is only a link, and the copy is on that drive, in `RS Re-ARMed/learn-play/game` at its top (or in
  the folder `ls -l` of that link shows): delete it too. The Windows game Steam downloaded stays in Steam's download
  folder: `~/Library/Application Support/Steam/Steam.AppBundle/Steam/Contents/MacOS/steamapps/content/app_221680`, or
  where you redirected it. Delete it there if you want the space back; the app no longer needs it.
  `guitar-input.ini` stays too, as the Mac edition reads it.

## Known issues

- As in the [Mac edition](../../mac/details/INSTALL.md#known-issues):
  - no online features;
  - progress is not copied back to your Steam saves;
  - the game lists 10 inputs at most;
  - a calibration stopped partway still counts as run;
  - two custom songs that share an arrangement ID or a song key can't both be listed. This was seen with the Mac game,
    and not checked in Learn & Play.
- Only the one pinned build of the Windows game is supported.
- The iPhone and iPad app (experimental, see [ios/README.md](../../../ios/README.md)) loads no mods.
- It has had far less testing than the Mac edition. Not tested yet: the Workshop beyond the tone designer, and the DLC
  preview ([PLAN.md](PLAN.md#status)).
- Two crashes have been seen once each, and not reproduced yet.
- It uses more memory than the Mac edition (1.4 GB against 1.3 GB) and more CPU (about 7-8 points of a core in a
  song).
- The note the game hears, the tone change hook and the song list titles have been played on the Mac edition only so
  far.
- [Three and four players](#three-and-four-players) are a beta, with the Mac's
  [known issues](../../mac/details/INSTALL.md#known-issues) ([turning it off](#turning-it-off)).
- rearmed-mods 0.22.0 and older don't know three and four players. With Custom Tunings or Default Tones on, players 3
  and 4 miss their menus. Update rearmed-mods, or [turn three and four players off](#turning-it-off).
- Song archives: the Windows game reads the PC files, `*_p.psarc`, not the Mac `*_m.psarc`. Custom songs need the
  `_p.psarc` (PC) version; a Mac-only collection does not load. Official DLC has both in each DLC's Steam depot, and
  only the `_p` one goes into the copy.
- A shader the install's list doesn't have is compiled the first time it is used: a short stall, once. That goes for
  the Guitarcade's games, and may for some venues.
- After a macOS update, every shader is compiled again as the game uses it. To have it done first, run
  `tools/play-native/warm-shaders.sh "$HOME/Applications/RS Re-ARMed Learn & Play.app"`, or click Build & Install
  again.
- Metal only: there is no OpenGL choice or fallback, and none is planned. `RS_GL_BACKEND=gl` draws offscreen, for the
  tests.
- Mods:
  - Mods built without `rc_mod.h` are left out, with a line in the log.
  - While a mod hooks `input_sink` or `set_app_focus`, input reaches the game a frame later.
  - 25 of the Mac's 28 hook points for mods, the overlay API and `OV_VCALL` are there. The three missing are
    `cables_can_swap`, `play_detect_input` and `detect_for_input`.
  - A mod can't yet use what else the Mac app exports beyond `rc_mod.h`, such as `ov_fn`. The mod then fails to load,
    with the reason in the log.
  - A mod can't yet change an event's arguments in `input_sink`. It can keep the event from the game.
  - A mod can't yet pass floating point arguments to `rc_call_guest`. `rc_call_name_f` can, and `rc_call_name_regs`
    calls a function that takes its own registers.
  - A mod can't yet give the game a pointer to the mod's own memory. The game gets null, with a line in the log.
    `rc_guest_alloc` gives memory the game can have.
  - A mod can't yet quit by `game_frame`'s result. It is not taken, with a line in the log. A pre hook still skips the
    tick.
  - A field this game doesn't have gives `RC_NO_OFF`: test `RC_HAS_OFF`.
- iPhone and iPad ([experimental, built from a clone](#iphone-and-ipad)):
  - An app built with a free Apple account stops opening after 7 days, and is built and installed again. A free
    account allows 3 apps on a device.
  - It has not been run on a device since the app was shared with the Mac edition. Not tried yet: a call mid-song, an
    iPad's trackpad or mouse, and Session Mode's and the Guitarcade's playing screens hiding the key bar.
  - It isn't 16:9 with bars yet: it fills the screen.
  - Its sound and guitar input aren't started again after a call, and its loading thread's GPU work isn't held in the
    background.
  - The device's progress doesn't sync with the Mac's.
  - Plug the cable or the interface in before starting the game. The game lists its inputs only at its start, so one
    plugged in later isn't in its list until it is started again. The Mac edition takes it while the game runs.
  - With the cable plugged in, the microphone can't be chosen (seen with the Mac edition). Unplug the cable to play on
    it.
  - The deploy can't read the device's free space: with `LP_IOS_DLC=1`, check it in Settings first.
  - The Finder takes files only at the top of the app's folder: move songs into `game/dlc` in the Files app.

## Troubleshooting

Logs: `~/Library/Application Support/RS Re-ARMed/learn-play/logs/` (`last-run.log`, `previous-run.log`, and
`netguard.log` with mods). The installer's are in `~/Library/Logs/RS Re-ARMed Installer/`. `RS_MODS_LOG=1` and
`RS_AUDIO_LOG=1` add what the built-in fixes and the audio setup do. `open -n --env LP_LOG=1 …` adds the game's Windows
calls ([TESTING.md](../TESTING.md#diagnostics)).

A line `lp: online: offline RSConnect layer` means the offline layer is in place. If a Ubisoft login screen still
shows, press Esc (Cancel). Never type an email or password there.

The app's alerts say what to do themselves: no copy of the game files or an incomplete one, the drive with them not
connected, and macOS not letting it read the files. The others:

| Message | What to do |
|---|---|
| `the Xcode command line tools are missing` | In a terminal: `xcode-select --install`, then run it again. The installer starts this by itself. |
| `a different build of the game` | Steam served another build than the one RS Re-ARMed is made for; the message names both. |
| "The startup disk is short of space" | Free the space it names: macOS needs it, wherever the build folder is. A folder on another disk doesn't help with that. |
| `not enough free space for the download` | Choose (or set `LP_DOWNLOAD_DIR` to) a folder on a disk with room. |
| `Steam's download folder is …, on a drive that isn't connected` | Connect the drive, or choose another folder. |
| `could not install the Python packages` | pip needs the network once. |
| `no seed.bin` | This copy has no offline unpacker: use the released installer, or make a capture. |
| `no harvest folder at …` | Unzip `rs-harvest.zip` and pass the folder, not the zip. |
| `not enough free space for the build` | Free some space, or set `RS_BUILD_DIR` to a folder on another disk. |
| `note: Steam isn't signed in, so no DLC was downloaded`, `Steam's files don't list this account's DLC yet` | Quit Steam, open it again, sign in with the account that owns the game, then **Refresh Game Files**. |
| a path with spaces refused | Use a build folder and a clone whose paths have no spaces. |
| The game starts in the wrong mode or size | `RS_FULLSCREEN=0`, or fix `[Renderer.Win32]` in `userdata/game/Rocksmith.ini`. |

The rest is the same as in the [Mac edition's table](../../mac/details/INSTALL.md#troubleshooting): Apple's command line
tools that don't run, `not enough free space for the game files`, Rocksmith 1 DLC songs that are missing, songs or
profiles missing after switching Steam accounts, no guitar sound, and a crash. Where it says `install.sh
--refresh-game`, use `learn-play.sh --refresh`. The account a refresh records is the one whose license has Learn & Play.
