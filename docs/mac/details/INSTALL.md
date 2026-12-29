# Installing the Mac port, in full

The short guide: [INSTALL.md](../INSTALL.md).

You build RS Re-ARMed yourself, on your Mac, from your own Steam copy of Rocksmith 2014 for macOS. The build
recompiles the game to C and compiles that into an arm64 app. Nothing it produces may be shared.

## Requirements

- A Mac with Apple Silicon (M1 or later), macOS 12 Monterey or later.
- The Steam macOS version of **Rocksmith 2014 (Remastered)**, on your Steam account. It doesn't have to be
  installed in Steam. The installer finds it in any Steam library. Otherwise it has Steam download it, as it does
  for [Learn & Play](../../windows/details/INSTALL.md#the-steps). For that download, **Steam** must be on the Mac and
  signed in with that account. The download needs about 7 GB, plus your DLC (16 MB each on average). The installer
  checks the space first, and offers a folder on another disk.
- A Real Tone cable, or another audio input the game accepts. macOS asks for microphone access the first
  time the game listens for your guitar ([What macOS will ask](#what-macos-will-ask)).
- Apple's command line tools, with their `python3`. When they are missing, the installer starts their
  installation, and you click Install in Apple's window. Nothing else is needed: no Homebrew, no Rosetta. The game
  is never started: the build reads it from disk.
- An internet connection while building. The build downloads the source of the release, the FFmpeg 7.1.2 source
  for the Bink shim (from ffmpeg.org, checksum verified) and its Python packages (with pip; CMake and Ninja among
  them).
- About 15 minutes for a first build and install on an M2, plus a few minutes for "Preparing shaders".
- The installer keeps 2 GB of the startup disk free for macOS, and counts that in before it starts.
- Room for RS Re-ARMed's own copy of the game files ([Game files](#game-files)). It needs no extra space when the
  game is on an APFS volume: the startup disk, or an external drive, where the copy then goes. Otherwise it needs
  about 6.5 GB plus the DLC on the startup disk.

### What macOS will ask

These windows come from macOS, not from the installer, and can be hidden behind other windows. If a step stands
still, look for one. After two minutes without news, the installer says so too.

| When | The window | Answer | If you say no |
|---|---|---|---|
| The first step, without Apple's command line tools | Install the command line developer tools? | Install, then Agree. No password. | The installer waits. Open Apple's Installer shows the window again. |
| The first step, with Xcode installed but new or just updated | Xcode's license, then "install additional required components" | Agree, then Install, and your Mac's password (it goes to macOS, not to the installer) | The build can't run. The installer waits; Open Xcode shows it again. |
| A build folder or Steam download on another disk | RS Re-ARMed Installer, or Steam, would like to access files on a removable volume | Allow | That step fails. Turn it on in System Settings, Privacy & Security, Files & Folders, under the app's name, then click Try Again. |
| The game's first start, when its files are on another disk | RS Re-ARMed would like to access files on a removable volume: once for the launcher, once for the game | Allow, both times | The game says it can't read its files, and stops. Turn it on in the same place, then start the game again. |
| The game first listens for your guitar | The game would like to access the microphone | Allow | No guitar sound. Turn it on in System Settings, Privacy & Security, Microphone, then restart the game. |

The game doesn't use your Documents, Desktop or Downloads folders, so it never asks for them. If you put the build
folder in one of those, macOS asks the installer once.

Files & Folders lists only the apps macOS has asked about, and you can't add one there. If the installer or the game
reports that macOS refused a folder and its app isn't in that list, add the app under **Full Disk Access** with the
**+** button, then quit and reopen it. The installer is wherever you keep it (Downloads, say). The launcher and Learn &
Play are in the Applications folder of your home folder. The installer's message names the path macOS refused. For a
path inside an app, App Management may need the app too, in the same place. Some folders, such as the install's own or
Steam's, aren't covered by any privacy setting. There the cause can be a locked file instead, which the message then
says. To unlock it, select it in the Finder, choose File, Get Info and clear Locked.

## Install with the installer

Download `RS.Re-ARMed.Installer.app.zip` from the [Releases](https://github.com/bbelgg/rs-rearmed/releases) page and
open it, which unzips it. Then open **RS Re-ARMed Installer**.

The installer isn't notarized, so the first time macOS refuses to open it. Double-click it once and close the
message. Then open **System Settings**, **Privacy & Security**, and scroll down to the line about RS Re-ARMed
Installer. Click **Open Anyway** and confirm. The installer can stay in Downloads.

Leave **Game** on Rocksmith 2014 for Mac and click **Build & Install**. The installer downloads the source of its
own release. It builds that source only if it is, file for file, the source the installer was made from. It builds
everything and installs it the same way as `tools/play-native/install.sh`. Whenever the installer needs you, a box
above the log says what to do, with a button for it. The installer goes on by itself once that is done. **Stop** in
the box ends the run. What is done is kept, and Build & Install goes on from there.

### The steps

1. **Checking Apple's tools.** If Apple's command line tools are missing, or you have Xcode and it isn't set up,
   macOS asks ([What macOS will ask](#what-macos-will-ask)). Installing the tools takes a few minutes.
2. **Downloading source** and **Checking prerequisites**, then **Finding the Mac game**. A game in any Steam library
   is used as it is. If the game isn't installed in Steam, the installer has Steam download it with your own
   account, without installing it. It does the same with the Windows game for
   [Learn & Play](../../windows/details/INSTALL.md#the-steps): step 2 there has Steam's part, the boxes that can come up
   and the folder on another disk. One box is this edition's own: **This Steam account doesn't have the Mac game**. If
   that account has Learn & Play, click Stop and choose Learn & Play under Game. Otherwise change to the account
   that owns the game. If Steam is installing or updating the game just then, the installer waits for it.
3. **Downloading your DLC**. For a game installed in Steam there is nothing to do: Steam installs your DLC with the
   game. For a game from Steam's download, Steam fetches each DLC your account owns, as in step 3 for Learn & Play.
4. **Setting up Python environment**, then **Decrypting the game**, which takes a few seconds. The game's code is
   read from the Steam copy on disk, which doesn't change, and the game isn't started. If the copy isn't the build
   RS Re-ARMed is made for, the installer says so. For an installed game, Verify integrity in Steam usually mends
   that.
5. **Building shims**, **Building the app** and **Packaging**, about 15 minutes in all, then **Preparing shaders**.

The choices in the window:

- **Renderer** chooses how the game draws: **Metal (recommended)** or **OpenGL** (see [Renderer](#renderer)). It
  starts on the renderer your install uses (OpenGL after a fallback), else on the one chosen last time.
- With Metal, **Preparing shaders** compiles the game's Metal shaders once. This takes a few minutes on a first
  install and seconds after an update. **Skip** ends it early; the game then compiles the rest as it first uses
  them.
- **Build folder**: `~/Library/Caches/rs-rearmed-build`, unless you choose another. The installer makes a
  `rs-rearmed-build` folder inside the one you pick, and remembers it. Its path must not contain spaces.
  **Delete build files after install** removes them when the install is done. For a folder on an external drive,
  macOS asks once whether the installer may use it.
- **Mac game folder** stays empty for the game in Steam: installed in a library, else Steam's download. Choose a
  folder only for a game that is somewhere else. For the install you have, it shows the folder you chose.
- **Refresh Game Files** (shown once the game is installed) syncs RS Re-ARMed's copy with the game folder. Use it
  after new DLC or custom songs, or a Steam update ([Game files](#game-files)).
- **Game files** matters only when the game is on another drive than your home folder. It shows where the copy is
  now ([Game files](#game-files)).
  - **On the game's drive** keeps RS Re-ARMed's copy there, with no extra space. The game then needs that drive
    connected.
  - **On this Mac** makes a full copy in your home folder, and the game plays without the drive.

  Choose the other one and click Build & Install or Refresh Game Files, and the copy is moved.
- **Settings and switches…** (also ⌘,) sets the game chosen above ([Settings and switches](#settings-and-switches)).
  - It has the built-in mods: custom songs, the rs-mac-fixes fixes, the intro and Auto Save skips, the menu
    additions, two players on any input, Skip Tuner in the Guitarcade, the frame rate fixes and the title logo.
    It also has the number of players (a beta) and the other switches below.
  - The common switches come first. The rest are under Advanced, which is open when one of its switches is set.
  - A change takes effect the next time the game starts, with nothing to reinstall. This holds once the game has
    been installed by a version after 1.16.0. For a game installed before, the page says that it takes only the
    built-in mods that version knew.
  - The exception is the branding's names in the Dock, the menu and the launcher, which wait for the next install.
    For a new name, click Build & Install again.
  - The page starts at what the files have. It can copy the other edition's settings (what only this edition has
    stays). Reset to Defaults returns everything to the defaults.
- Quitting the installer while it works stops the build. It asks first, and Build & Install starts the build again.
  The log of every run is kept in `~/Library/Logs/RS Re-ARMed Installer/`.
- A newer release is offered when the installer opens, with what is new in it. The offer stays as a button in the
  title row. **Update Now** replaces the installer with the new one and opens it. The game isn't changed until you
  click Build & Install there ([Update and uninstall](#update-and-uninstall)).

When a run ends, the box above the log says how it went. It offers **Start the Game** and **Show in Finder**, or,
when a step didn't work, **Try Again** and **Show Log File**. The log's last lines say where everything is, with the
folder for [custom songs](#how-the-game-finds-dlc). **Close** (or Escape) ends the installer. Later, start
**RS Re-ARMed** from `~/Applications` (double-click, Launchpad or Spotlight).

## Build by hand

All commands run from the repository root.

### 1. Clone

```bash
git clone https://github.com/bbelgg/rs-rearmed.git
cd rs-rearmed
```

Clone into a folder whose path has no spaces: the build scripts can't handle them.

### 2. Python environment

The recompiler needs Capstone. The build uses the CMake and Ninja that pip installs next to it:

```bash
python3 -m venv build/venv
build/venv/bin/pip install -r requirements.txt
export RC_PY="$PWD/build/venv/bin/python"
export PATH="$PWD/build/venv/bin:$PATH"     # the venv's cmake and ninja for step 4
```

### 3. The game image

The game folder is `RS_GAME_DIR`. By default it is the game installed in Steam's own library
(`~/Library/Application Support/Steam/steamapps/common/Rocksmith2014`). When the game isn't installed there,
`gamefiles.py mac-game` finds it in another Steam library. Failing that, it has the running Steam download the game
into its download folder, and says what to do in Steam, if anything:

```bash
python3 tools/play-native/gamefiles.py mac-game
```

`--locate` only looks, and prints the folder last. `mac-game-space` is the room check, and `mac-game-redirect DIR`
puts the download in a folder on another disk.

```bash
export RS_GAME_DIR="$(python3 tools/play-native/gamefiles.py mac-game --locate | sed -n 's/^game-folder //p')"
```

`tools/steamless` makes the decrypted image from your Steam copy in a few seconds, without running or changing it:

```bash
python3 tools/steamless/decrypt.py        # RS_GAME_DIR or --game: another game folder
export RC_IMAGE="$PWD/build/steamless/Rocksmith2014_x64_decrypted"
```

It checks the result against the build RS Re-ARMed is made for, and refuses anything else.

### 4. The shims

```bash
cmake -S . -B build -G Ninja -DRS_GNU_STDCXX=OFF
cmake --build build                # the Bink (with FFmpeg), Cg and OpenGL shims, the game libraries
make -C shims/steam                # the offline Steam layer: shims/steam/build/libsteam_api.dylib
tools/ws8/netguard/build.sh        # the network guard: build/ws8/libnetguard.dylib
```

Use `build` in the repository root: the later steps look there.

- For development, configure with `-DRS_WERROR=ON` to treat compiler warnings as errors. The installer leaves it
  off, so a warning that a newer or older compiler adds can't stop an install.
- `-DRS_GNU_STDCXX=OFF` leaves out the GNU C++ runtime that the iOS app links (`shims/libstdcxx/gnu`), and its
  tests. The installer does the same, as the app built here doesn't link it. For development, leave the switch out
  (it is on by default): the `libstdcxx.gnu.*` tests and `RC_GNU_STDCXX` need it.

### 5. The app

```bash
tools/ws7/recomp/app/build-m4.sh build/m4
```

This recompiles the game image to C and compiles it, which is the slowest part. It makes the Metal shader corpus and
links `build/m4/app/Rocksmith2014.app`, then starts it once with `--init-only` as a check. Everything in the output
folder is derived from the game: keep it on your Mac.

Variables the build reads:

| Variable | Default | Meaning |
|---|---|---|
| `RS_BUILD_DIR` | `build` in the repository | where the app build goes when no output directory is given |
| `RC_IMAGE` | `build/steamless/Rocksmith2014_x64_decrypted` | the game image (step 3) |
| `RC_TARGET` | `mac-x64` | the per-game tables in `tools/targets/<target>` |
| `RC_PY` | `venv/bin/python` in `RS_BUILD_DIR` | Python with Capstone (step 2) |
| `RS_GAME_DIR` | the default Steam library, else Steam's download of the game | the game folder; the app's icon is copied from it |
| `SHIM_STEAM`, `SHIM_BINK`, `SHIM_CG` | the builds from step 4 | other arm64 builds of those shims |
| `SHIMS_BUILD` | `build/shims/game` | where the game libraries from step 4 are |
| `RC_OPT` | `-O2` | optimisation level of the generated C |
| `RC_O1` | none | file of function addresses compiled alone at `-O1` |
| `RC_LTO` | none | `thin`: ThinLTO across the generated C, the runtime and the overrides |
| `RC_LTO_JOBS` | `6` | ThinLTO threads while linking |
| `RC_PGO` | none | `gen`: an instrumented build; `use:FILE.profdata`: optimise with a profile |
| `RC_PGO_DIR` | `<output>/pgo` | where an instrumented game writes its profiles |
| `RC_JOBS` | all cores | parallel compile jobs |
| `RS_BUILD_ONLINE` | on | `0`: leave out the code the game can't reach, the old online services above all: a shorter build (not released; not tried on a Mac yet: [the design](../DESIGN.md#what-the-build-leaves-out)) |
| `RS_SHADER_CORPUS` | on | `0`: no shader corpus |
| `RS_MSL_CORPUS_FILE` | none | bundle this `rsmsl-corpus.bin` instead of making one |
| `RS_MSL_VERIFY` | off | `1`: also check every corpus program against OpenGL (a few minutes) |
| `RC_GNU_STDCXX` | none | for testing. `1` (or an archive's path) links `shims/libstdcxx/gnu` and binds the game's libstdc++ names to it, as on iOS. Build it with `cmake --build build --target libstdcxx_gnu`, in a build configured without `-DRS_GNU_STDCXX=OFF` |
| `RC_RELAXED` | on | `0`: fence the audio kernels too (for a suspected memory-ordering problem) |

What the optimisation switches measured: [PERFORMANCE.md](PERFORMANCE.md#build-options).

### 6. Install

```bash
tools/play-native/install.sh
```

Quit the game first. The script:

- makes the [copy of the game files](#game-files).
- puts the app and the network guard in `~/Library/Application Support/RS Re-ARMed/`. The app is
  `$RS_BUILD_DIR/m4/app/Rocksmith2014.app`, or the path you pass.
- creates the launcher, `~/Applications/RS Re-ARMed.app`.
- prepares the Metal shaders: a few minutes the first time, a second on later installs. `RS_WARM_SHADERS=0` skips
  this, and `tools/play-native/warm-shaders.sh` does it later.

Always start the game through the launcher, which sets it up to run offline. `Rocksmith2014.app` isn't made to be
opened directly.

When the game comes from Steam's download, the script first has Steam download the DLC your signed-in account owns,
as the installer does (`gamefiles.py dlc-fetch`). That is the case when `RS_GAME_DIR` is that download folder, or
when it is unset and the game isn't installed in Steam. `RS_DLC_FETCH=0` skips this.

`RS_RENDERER=metal` or `opengl` chooses the renderer. The default is the one the install has, else Metal.
`RS_NATIVE_HOME` and `RS_NATIVE_LAUNCHER` change the two install locations.

## Game files

The game reads only its own copy, `~/Library/Application Support/RS Re-ARMed/game/`, so a Steam update or uninstall
can't break it. `install.sh` makes the copy (`tools/play-native/gamefiles.py`). It holds the game's archives and
folders, `metadata`, `Rocksmith.ini`, and from `dlc/` the Mac archives, `*_m.psarc`.

The copy also records three things in `game/.rearmed/steam.env`: your installed DLC, the language, and the account
the game plays as. That account is the one whose license has the Mac game, whichever account is logged in later.
With no ownership ticket or appmanifest to name it, it is the account Steam last signed in. To choose it yourself,
set `RS_STEAM_ID` when you refresh: a SteamID64, or the number in `Steam/userdata/<number>`. For the launcher, set it
with `launchctl setenv`.

**A game from Steam's download** (not installed in Steam) is copied the same way. What Steam's install would have
brought comes from elsewhere:

| | Installed in Steam | From Steam's download |
|---|---|---|
| DLC | the game's `dlc` folder, where Steam installs it | the DLC downloads in Steam's download folder (each has the Mac and the PC archive), fetched by the install and by each refresh |
| Custom songs | the game's `dlc` folder | the `dlc` folder of `steamapps/common/Rocksmith2014` in a Steam library (make it if it isn't there) |
| The DLC you own | Steam's appmanifest | your account's ownership ticket in Steam's folder. Without one, the licenses in Steam's caches. Either way, also the AppIDs the archives carry |
| The language | Steam's appmanifest | English, as for Learn & Play, unless `RS_STEAM_LANGUAGE` says otherwise (`launchctl setenv RS_STEAM_LANGUAGE german`) |
| Saves | copied in once from `Steam/userdata/<number>/221680/remote` | the same, when the game has run through Steam on this Mac before. Otherwise the game starts with a new profile |

Steam may clear its download folder later. The copy is what the game reads, and a refresh then only adds DLC.

Each copy or refresh also makes the **Direct Connect overlay**, `game/Update/patcharchives.psarc`
(`tools/play-native/cache_overlay.py`). It is made from your own `cache.psarc`, which isn't changed. The overlay:

- adds DIRECT CONNECT.
- turns SHOP into ENUMERATE and UPLAY into EXIT GAME.
- lets the scroll bars of Learn a Song, the Tone Designer and the game's other lists be dragged from anywhere on
  them. Lists that had no bar get one, Nonstop Play's songs among them. Those lists are menus of your
  `static.psarc`, which is also unchanged.

If your cache can't be read, the copy goes on without the overlay and says so.

The copy's tools read the game's archives with what the game itself holds (`tools/play-native/psarc_key.py`).
Nothing for it is in RS Re-ARMed. The game's program in the game folder shows it. The copy keeps a note of it
(`game/.rearmed/toc-key`), so a refresh works with the game folder away.

- **Disk use.** On the same APFS volume as your home folder, every file is a clone. The copy takes seconds and no
  extra space, though `du` and the Finder count the full size.
- **A Steam library on another drive.**
  - On APFS the copy goes onto that drive as clones, in `RS Re-ARMed/game` at its top. `…/RS Re-ARMed/game` is a
    link to it, so the game needs that drive connected.
  - On a drive that can't clone (exFAT, HFS+, a network volume) the copy is a real one, in your home folder: about
    6.5 GB without DLC, after a check for room.
  - The installer's **Game files** choice ([the steps](#the-steps)) picks the place, and moves a copy that is in the
    other place. With the copy in your home folder, macOS doesn't ask about the drive either.
  - Everything in the copy moves. The old copy is removed only when the new one is whole, and only if it is the copy
    this install made. A folder the link was pointed at by hand, or another install's copy, is left. An earlier copy
    found on the drive is left too, and the new one goes beside it (`game 2`).
  - By hand, set `RS_GAME_COPY_DIR=home` or `RS_GAME_COPY_DIR=drive` for an install or a refresh. With Steam's
    download gone, a refresh still moves a copy home; moving one to the drive waits for an install.
  - `RS_GAME_COPY_DIR=DIR` puts a new copy in `DIR/game`. For the installer, set it with `launchctl setenv`; the
    installer's choice is then switched off.
  - Without any of these, a refresh keeps the copy where it is.
- **Refresh** after new DLC or custom songs, or a Steam update: **Refresh Game Files**, or
  `tools/play-native/install.sh --refresh-game`.
  - It copies new and changed files, removes what the game folder no longer has, and touches nothing else.
  - If the folder of a game installed in Steam is gone, it changes nothing and says so.
  - For a game from Steam's download, it first has Steam fetch the DLC bought since. Steam must be open and signed
    in; otherwise the refresh says so and goes on.
  - With that download gone, the copy keeps the game's files and still takes new DLC. While Steam is still
    downloading the game, nothing is copied.
- **Stopped copies** continue on the next run. `game/.rearmed/manifest.json`, written last, marks a copy complete.
  Until then the launcher asks for a refresh.

### How the game finds DLC

The game looks in one place only, the `dlc` folder of its own copy (`…/RS Re-ARMed/game/dlc`), when it starts.
The game downloads nothing. Steam's folders are read only when you press ENUMERATE.

1. **What gets into `game/dlc`.** Steam installs your DLC into the Mac game's `dlc` folder. For a game that isn't
   installed in Steam, the installer has Steam download each DLC your account owns as a download of its own
   ([the steps](#the-steps)). One that Steam says the account doesn't own is asked for again after a day, or at once
   when the account's ownership ticket lists it. A copy or a refresh takes every `*_m.psarc` there, in subfolders too:
   a `dlc/cdlc/` of custom songs keeps its place. It takes nothing else, so the PC archives, `*_p.psarc`, stay behind.
   A file the game folder no longer has is removed from the copy at the next refresh.
2. **Which archives the game shows.** Each archive carries an AppID. The game mounts it only when Steam lists that
   AppID as a DLC of the game, and says it is installed. RS Re-ARMed's offline Steam layer answers that from
   `game/.rearmed/steam.env` (`RS_STEAM_DLC`), which the copy writes. The list has the DLC Steam installed (for a
   game from Steam's download, the DLC your account's license lists). It also has the AppID of every archive in
   `game/dlc`, read from the archive itself. So a song shows whatever AppID it carries, with the Steam client
   closed.
3. **Custom songs** also need the built-in CDLC signature skip. It is on unless you switched it off in Settings and
   switches…. Put them straight into `game/dlc`, as the Mac version, `_m.psarc`.
   - Every install ends by naming that folder. It is there even with no DLC.
   - The game has them at its next start, whatever AppID they carry.
   - No refresh removes a song you put there.
   - Songs can be kept on another disk: put a link to the song, or to a folder of songs, in `game/dlc`. While that
     disk is away, the game starts without them.
   - Songs in the Steam game's `dlc` folder work too: a copy or a refresh brings them over.
4. **Songs of the first Rocksmith.** Its DLC songs are all in one archive that comes with the game
   (`rs1compatibilitydlc`). As in the original, the game shows each only when you own the first Rocksmith's DLC it
   came from. A copy or refresh finds the ones you own and keeps them (`RS_STEAM_OWNED` in `steam.env`). A DLC counts
   when any of these has it:
   - the Steam client, asked as the game asks it. It must be open and signed in to the account RS Re-ARMed plays
     as. The answer is kept, so Steam can be closed afterwards.
   - that account's ownership tickets in Steam's files.
   - Steam's package cache, which has the licenses of the accounts that signed in to Steam on this Mac. It works
     with Steam closed, but doesn't say which of those accounts owns the DLC.
   - the first Rocksmith, installed by Steam with the DLC.

   The installer's log says what each of them found, and names the songs that show.
   `game/.rearmed/rs1-dlc.txt` lists every DLC of the archive with its AppID, its songs and whether it counts.
   The songs of the first Rocksmith's disc are another archive (`rs1compatibilitydisc`). It is there when your
   account owns the import pack.
5. **New songs.** While you play, **ENUMERATE** in the main menu takes new archives from the game folder's `dlc`,
   and finds ones put straight into `game/dlc`, with no restart. DLC bought since, and changed or removed songs,
   need a refresh.

The design, with the game's own calls, is in [DESIGN.md](../DESIGN.md#steam).

### The title logo

The install makes the logo once, in the copy. If it can't, the game shows its own. To rebuild it, or for what it
needs, see [tools/loadscreen](../../../tools/loadscreen/README.md). A refresh that brings a new `static.psarc`
removes it, and the next install makes it again.

`RS_REARMED=0`, or the branding off in the installer's Settings and switches…, shows the game's own title
(`Rocksmith 2014`). It becomes the logo and the app's name in the Dock, the menu and the window title. The window
title changes at the next start, and the Dock and menu names at the next install. The launcher in ~/Applications
shows the same name, though its file name stays `RS Re-ARMed.app`. A tile already kept in the Dock keeps the name
it was added with: remove it and add the app again for the new name.

## Where things are

In the table, `…` is `~/Library/Application Support/RS Re-ARMed`.

| Where | What |
|---|---|
| `~/Applications/RS Re-ARMed.app` | the launcher |
| `~/Library/Application Support/RS Re-ARMed/game/` | the game folder the game reads: RS Re-ARMed's own copy of the game files ([Game files](#game-files)), the installed `Rocksmith2014.app` and an offline `Rocksmith.ini`. For a game on another APFS drive, a link to `<drive>/RS Re-ARMed/game`, where all of that is |
| `…/game/dlc/` | the songs the game has: your DLC, and the place for custom songs ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `…/game/.rearmed/` | the copy's manifest (written last); where the copy comes from (`source.json`); the Steam facts (`steam.env`: the installed DLC, the first Rocksmith's DLC found as owned, the language, the account); the first Rocksmith's DLC with their songs (`rs1-dlc.txt`, and Steam's answer about them in `rs1-owned.json`); the install's `Rocksmith.ini` |
| `…/game/static.psarc` | a link the launcher sets at each start: to `static.psarc.original`, the game's own, or to `static.psarc.rearmed`, the [title logo](#the-title-logo) |
| `…/game-dir`, `…/game-source` | the folder the game reads, and the folder the copy comes from (one line each) |
| `…/gamefiles.py` | the tool that refreshes the copy |
| `…/libnetguard.dylib` | the network guard, loaded into the game at every start |
| `…/steam/<account>/221680/remote/` | your profiles and progress |
| `…/logs/` | `last-run.log`, `previous-run.log`, `netguard.log`, `seed.log` |
| `…/mods/` | mods loaded at startup |
| `…/settings.env` | the built-in mods switched off in the installer, if any ([Settings and switches](#settings-and-switches)) |
| `…/options.env` | every other switch set in the installer, if any ([Settings and switches](#settings-and-switches)) |
| `…/renderer`, `…/renderer-fallback.txt` | `metal` or `opengl`, and why a fallback changed it ([Renderer](#renderer)) |
| `…/guitar-input.ini` | if you made one: the guitar input's channel and gain, for both editions ([Guitar input](#guitar-input)) |
| `…/input-level-calibrated` | made by the game's first calibration. From then on, the level saved in your profile counts. Delete it to start over ([Guitar input](#guitar-input)) |

On the first start, your Steam saves are copied once into `steam/`, without `crd` (stored Ubisoft credentials).
RS Re-ARMed never writes your Steam saves.

## Playing

Start **RS Re-ARMed** from `~/Applications`. It runs offline: no Steam client, no Ubisoft login, no network. Return
on the title screen goes straight to the profile list.

Custom songs (CDLC) load as they are, in their Mac version, `*_m.psarc`. Put them in `game/dlc`
([How the game finds DLC](#how-the-game-finds-dlc)). To add a song while you play, put it there (or in Steam's `dlc`
folder) and press **ENUMERATE** in the main menu. It is in the list a moment later, with no restart. Changed or
removed songs, and new DLC, need a [refresh](#game-files).

### Keys

The game takes the Mac keyboard directly: space, Return, Esc, Tab, Backspace, the arrows, F1-F12, Home, End, Page
Up, Page Down, forward delete and punctuation. The window must be in front.

| Game prompt | Press |
|---|---|
| ENTER | Return |
| ESC | Esc |
| DELETE (for example "Skip Tuner") | **fn + Delete** |
| SPACE / TAB | the same keys |
| CTRL (Path/Input) | Control |

From the title to a song, press Return five times: on the title, the profile (or New profile), LEARN A SONG, the
song, and Play Song. Then tune, or skip with fn + Delete and Return on "Yes, continue without tuning".

### Window modes

Shift-Command-F or Control-Command-F switches between full screen and a window. Full screen covers the display the
window is on, so with a second display, move the window there first.

In a window, drag the edges to resize. The new size becomes the game's resolution, and the window takes any shape.
The original kept it at 16:9, and `RS_WINDOW_ANY_SHAPE=0` does too. The game follows the shape itself, in a window
and in full screen alike. Its cameras keep their height and take the resolution's width, and its menus are laid out
to the width, so nothing is stretched. A 16:10 window shows a little less at the sides than 16:9, and an ultrawide
one more. Full screen hasn't been run on a 16:10 or ultrawide screen yet.

### Renderer

The game draws with **Metal** by default, through RS Re-ARMed's own GL-on-Metal layer. **OpenGL** (Apple's, as in
the original Mac game) stays available. The choice is the file `renderer` in
`~/Library/Application Support/RS Re-ARMed/`. To switch without reinstalling, quit the game and write the other one:

```bash
echo opengl > ~/Library/Application\ Support/RS\ Re-ARMed/renderer   # or: echo metal > ...
```

While it is set, `RS_GL_BACKEND=gl` or `RS_GL_BACKEND=metal` wins over the file. `logs/last-run.log` says which
renderer ran and why (`[rsp] renderer: metal (default)`). `Rocksmith2014.app/Contents/MacOS/Rocksmith2014
--renderer-check` prints what a start would use.

**Fallback.** If Metal can't start on your Mac, the game starts with OpenGL, for this start only. If two starts with
Metal in a row end abnormally, in a crash or a force quit, the next start uses OpenGL. A normal quit resets the
count. That start writes `opengl` into `renderer`, shows a notification and explains it in
`renderer-fallback.txt`. To try Metal again, write `metal` into the file, or choose Metal in the installer.

### Audio latency

1. In the game's Audio settings, set the audio engine setting to 1, then restart the game. If the sound
   crackles, use 2. The game's default is 4.
2. Listen through headphones or a USB audio interface, not the built-in speakers, which add about 20 ms of
   processing.

The setting is `LatencyBuffer` in `Rocksmith.ini`: the game's output buffer, in steps of 256 frames (5.3 ms). The
launcher keeps it across launches, and sets it to `RS_LATENCY_BUFFER` when that is set. The output device's buffer
is `RS_AUDIO_FRAMES`. Its default is 256, or 128 at `LatencyBuffer=1` and on an interface that also has inputs, and
no more than the sound engine's block when that is a smaller one.

#### Less guitar delay: trials

Switches in the installer's Settings and switches…, the same ones for both games, change the game's sound engine for
less delay between the guitar and its sound. All are off and not released, and none has been tried on a Mac. The figures
are the Linux edition's, at 128 frames where nothing else is said. They are there to be compared by ear: switch on one
at a time, start the game again and play. The first adds nothing to hear but the delay. The others could change the
sound a little, and what to listen for is in the last column.

| Switch | Less delay | Listen for |
|---|---|---|
| Guitar delay: start on a whole block | 2 ms | nothing |
| Guitar delay: limiters without look-ahead | 2 ms | the very start of a hard pick stroke, with a loud guitar |
| Guitar delay: a quicker noise gate | about 2 ms for a note after a silence | clicks or crackling as a quiet note starts or a string is touched |
| Guitar delay: last limiter without look-ahead | 1 ms, for the song too | the loudest moments of a song |
| Render sound when it is needed | the Mac game 3 ms, Learn & Play 8 to 11 | crackles, gaps |
| Sound engine block, at 64 with the output device buffer at 64 | the Mac game about 5 ms, Learn & Play 1 to 3 on top of the one above, which goes on with it | crackles, gaps |

The last two change nothing in the sound itself, but leave the Mac less time to make it. **Lower guitar latency** goes
with them.

- **Render sound when it is needed** (`RS_AUDIO_ONE_CALLBACK`): the game then has no finished sound in hand, so a Mac that
  is too busy for it has crackles or gaps. If you hear any, switch it off, or set a larger **Output device buffer**. In
  Learn & Play the game's own latency buffer (`LatencyBuffer`) makes no difference with it.
- **Sound engine block** (`RS_WWISE_BLOCK`): this game makes 256 frames of sound at a time as it comes, Learn & Play
  128. Both can make 64 or 32. The **Output device buffer** follows it when that is left empty. A larger one takes the
  gain away. Nothing is built again for it: the next start has it.

`RS_AUDIO_LOG=1` (**Log the audio setup**) says in `last-run.log` which block is in use, and how many blocks came too late.
How they work: [the four](../DESIGN.md#the-guitars-delay-in-the-sound-engine) and
[the last two](../DESIGN.md#the-sound-engines-block-and-its-render-when-it-is-needed).

### Guitar input

The game's list of inputs under Direct Connect (Path/Input, DIRECT CONNECT, then Available Inputs) shows each
channel of an audio interface: `HX Stomp channel 1` to `channel 8`, say. The bar beside each moves with its
signal, so play and pick the one that moves.

The game stops at 10 inputs and the list doesn't scroll, so they go in this order: the Real Tone cable, interfaces,
the built-in microphone, others such as a webcam, then virtual devices. Every interface keeps at least one entry,
and with too many channels they share the room.

The list of Microphone and Direct Connect leaves the Real Tone cable out, as REAL TONE CABLE is the
mode that runs it. With two devices of the same name (two identical interfaces), the later one is listed as "NAME 2",
so each can be chosen. If you unplug the first, the other has the plain name at the next start. Neither has a switch.

The game's calibration sets the input's level. It can boost it by up to 24 dB, so a quiet interface reaches the top
of its meter. It doesn't change your interface's volume in the system. Run calibration once: until then, the level
saved in your profile is left out and the input stays as it is. The Real Tone cable works as in the original.

Both can also be set per device, in `~/Library/Application Support/RS Re-ARMed/guitar-input.ini`. Learn & Play
reads the same file.

```ini
[HX Stomp]
Channel=5
```

- The section is the device's name in Audio MIDI Setup.
- `Channel` counts from 1. A device with a `Channel` has one entry in the list.
- `GainDb=6` adds a fixed gain to the level: -24 to 36, default 0. An HX Stomp needs none. Above full scale the
  signal clips, as in an interface.
- The file is read when an input opens, so restart the game after a change, and calibrate again.

Switches:

- `RS_AUDIO_INPUT_CHANNEL=N` and `RS_AUDIO_INPUT_GAIN_DB=N`: the same, for every device.
- `RS_AUDIO_INPUT_FILE=PATH`: another file.
- `RS_AUDIO_CHANNEL_ENTRIES=N`: the list's length, default 10. With 0, each device has one entry, in the system's
  order.
- `RS_AUDIO_INPUT_LEVEL=0`: the level stays the device's own volume, with no boost.
- `RS_AUDIO_INPUT=0`: none of this.
- `RS_AUDIO_LOG=1`: the log has the channel and each level set. Every few seconds it also has the peak and the
  samples clipped.

### Two players

How this goes depends on whether [up to four players](#three-and-four-players) is on, as it is by default.

**With it on**, MULTIPLAYER opens the options at once. The row PROFILE there is Player 2's profile, and the row INPUT is
each player's input. [A microphone](#a-microphone) is chosen by its name there too. For a song for two, leave players 3
and 4 at "-" on the second page.

**With it off**, MULTIPLAYER asks for Player 2's profile first, and each player's input is in their own profile. Load
the profile on its own, set Path/Input to DIRECT CONNECT or MICROPHONE, and pick the input. Leave through the menus so
it saves. In MULTIPLAYER each player then has their own input: `HX Stomp channel 5` for Player 1 and
`HX Stomp channel 6` for Player 2, say. Two interfaces, or a cable and an interface, work the same way, but haven't
been played yet. A profile on REAL TONE CABLE needs a cable, as in the original. With both players in the same mode,
SWAP CABLE ASSIGNMENT swaps their inputs and saves them.

For two channels of one interface, leave `Channel` out of `guitar-input.ini` for it, so its channels are listed.
`RS_MODS_MULTIPLAYER=0` keeps the original rule for Player 2's input: a Real Tone cable only.

### Three and four players

A beta, on by default: a third and a fourth player on the same screen, in Multiplayer's Play a Song and Nonstop Play.
Each has a highway, an input, a tone and a note detection of their own. It has been played with guitars, Real Tone
Cables among them, but not by many people yet. Please [report](https://github.com/bbelgg/rs-rearmed/issues) what goes
wrong, and [turn it off](#turning-it-off) if it gets in your way.

Alone or with two players, the songs are as before. What changes for two is how MULTIPLAYER asks for Player 2's profile
and the inputs ([Two players](#two-players)).

1. Save a profile for each player first. A saved profile is one player's.
2. Open MULTIPLAYER: the options come at once.
   - Player 2's profile is the row PROFILE there. Player 2 is signed in a moment after it is chosen.
   - The game's own profile screen comes first instead when every saved profile is another player's, or more than 16
     are saved (the row's most). Player 2 chooses a profile there, or makes a new one.
   - CONTINUE leads to a second page, with players 3 and 4. PROFILE says who plays: choose a saved profile, or "-" for
     no one. INPUT is the player's input.
   - Every player has OVERRIDE TO MAX.
   - SWAP CABLE ASSIGNMENT is for two Real Tone Cables. It is lit only with players 1 and 2 both on REAL TONE CABLE and
     two cables connected, as any other input is chosen by its name.
3. Choose Play a Song or Nonstop Play. Session Mode, Head-to-Head and Duet are for two players, and locked while more
   play.
   - The song's page has OTHER ARRANGEMENTS for each player. Without a choice there, players 3 and 4 get the
     arrangement of their PATH, as they do in Nonstop Play.
   - The tuner comes twice: for players 1 and 2, then for 3 and 4. So do the results after Play a Song.

**Highways side by side.** These are all four with four players, and the upper two with three. They have a view of
their own: closer, on the frets being played, and filling the player's part of the screen. It moves along the neck as
seldom as it can. A part that goes to and fro along the neck is shown whole instead of followed. **Highways side by
side** in Settings and switches chooses the view:

- **Optimized**, the default, is that view.
- **Normal** is the game's own view of each highway, whole and smaller.

With three players, Player 1's highway has the full width and the game's view in both.

**What is kept.**

- What players 3 and 4 choose on the options (who plays, and the input) is there the next time. It is in `players.txt`
  in the app's home, with the mastery of what they play there, by profile and arrangement.
- Players 3 and 4 are heard only while Player 2 is signed in, so not by someone who plays alone.
- If Player 2's profile names the same input as one kept for player 3 or 4, it is Player 2's. The other player then has
  none until another is chosen.
- What players 3 and 4 change in their profile (the rows, the volumes, the calibration) is written to that profile when
  the game saves players 1 and 2. That is in the app's copy of the saves, never Steam's. Before the first write of a
  run, the file as it was is kept beside it, with `.before-players` after its name.
- Two kinds of profile are not written: one another player has, and one chosen for a player who had another profile
  earlier in the same run. What is changed in the second kind is there until the game is closed. So choose the
  profiles first, and change them after a new start.

**Other limits.**

- With two Real Tone cables and more than two playing, the game's warning that it doesn't know which cable is whose
  doesn't come, as each player has chosen an input. With two playing it comes as ever.
- Between the songs of Nonstop Play, the mastery and accuracy shown are each player's in turn. The game's sums over the
  whole of Nonstop Play are for players 1 and 2 alone.
- Three or four highways are more work for the graphics.

#### A microphone

INPUT has the same inputs for every player. Each is there by its name as Direct Connect. After those, each is there
again as a microphone, "Mic: NAME", for an instrument played to it. Right and Left pass over an input another player
has. What is chosen is saved in the player's profile, the microphone's name with it.

A microphone hears all that is in the room, the other guitars and the speakers too. Notes of another guitar can count as
the player's, and a microphone near the speakers can howl. So have one player at most on a microphone, the others
plugged in, and everyone on headphones.

#### Turning it off

1. In the installer, open **Settings and switches…** (⌘,).
2. Under Multiplayer, set **Players** to **2 (off)**, and click Save.
3. Start the game again. That start takes some seconds longer, as it makes the game's own menus again.

Nothing of this then runs. MULTIPLAYER is the game's own for two, and each player's input is the one in their profile.
**Up to 4 (default, beta)** turns it on again the same way, and **Up to 3 (beta)** leaves Player 4 out. By hand it is
the line `RS_MODS_PLAYERS=2` in `options.env` ([Settings and switches](#settings-and-switches)).

It is also off:

- with **Menu additions** or **Two players on any input** off, as it needs both.
- when its files could not be made from the copy of the game. `logs/last-run.log` then has
  `[menus] no files of players 3 and 4 in the copy`.

What players 3 and 4 chose and played stays in `players.txt` for when it is on again.

## Settings and switches

Every `RS_*` switch below is set in the installer (**Settings and switches…**), except:

- `RS_GL_BACKEND`: the installer's Renderer choice writes the `renderer` file instead.
- `RS_NATIVE_HOME` and `RS_MODS_PATH`: these, like `RS_GL_BACKEND`, are set only with `launchctl setenv`.
- the other diagnostics switches, in [TESTING.md](../TESTING.md#diagnostics).

The installer writes the built-in mods to `settings.env`, and every other switch to `options.env`, in
`~/Library/Application Support/RS Re-ARMed/`. The launcher reads both at every start. Without the files, everything
is the game's own setting. Learn & Play has its own files, read the same way.

By hand, the files hold lines of `KEY=0` or `KEY=1` for the built-in mods and the other on/off switches, and
`KEY=value` for the rest. Other lines are ignored. A switch only Learn & Play has is passed on and does nothing. The
top of `logs/last-run.log` says what was used. Its `[steam]` line says how many of the first Rocksmith's DLC count
as owned.

```
RS_MODS_INTRO=0
RS_REARMED=0
```

```
RS_METAL_MSAA=2
RS_AUDIO_FRAMES=128
```

Every switch is an environment variable. The launcher starts the game through macOS, so the game gets the login
session's variables and what the launcher passes on: the `settings.env` and `options.env` switches, the renderer
and the Steam facts of the copy. A variable set in a Terminal doesn't reach it. Set a switch for the login session
instead. It wins over both files and holds until you log out:

```bash
launchctl setenv RS_MODS_BYPASS 0     # takes effect on the next launch
launchctl unsetenv RS_MODS_BYPASS     # back to the default
```

The installer's Settings and switches… names every switch set this way, as it wins over the page. Its Clear
overrides… unsets them after asking. Learn & Play sees a variable set this way too
([its switches](../../windows/INSTALL.md#settings-and-switches)).

**In the game.** OPTIONS → ADV DISPLAY SETTINGS lists thirteen of the switches after the game's own rows: FRAME RATE,
ANY WINDOW SHAPE, RENDERER, MULTITHREADED GL ENGINE, LOW LATENCY, METALFX UPSCALING, FULL RETINA RESOLUTION, RENDER
SCALE, SHARPENING, ANTI-ALIASING, TEXTURE FILTERING, COLOR and PERFORMANCE OVERLAY.

A last row, MOD SETTINGS, opens the page with your mods' settings (new in 1.25.0). Control+O
opens it too. If it doesn't, press Escape first. The arrow keys change a setting, and Escape closes the page. The page is for mods
that keep their settings there. With none, the row is greyed with NO MOD HAS ANY, and nothing opens. Re-ARMed Mods has
its settings in its own app.

- A change is written to `options.env` (the renderer to the `renderer` file), as the installer writes it.
- LOW LATENCY, SHARPENING, ANTI-ALIASING, TEXTURE FILTERING and COLOR take effect at once. The others take effect the
  next time the game starts.
- PERFORMANCE OVERLAY takes effect at once in a game started with it on (macOS 13 and later), else at the next start.
  The HUD is enabled only in a start with it, as it costs CPU time each frame even when hidden.
- A switch set for the login session still wins over the file at a start, as it does over the installer's page.
  That is `launchctl setenv`, or `RS_GL_BACKEND` for the renderer. Its row shows the session's value, greyed, with
  SET FOR THIS SESSION. This lasts until the switch is unset (`launchctl unsetenv`) and the game started again.
- A session switch set to the same value as `options.env` can't be told apart. Its row can be changed, but at the
  next start the session's value is used.
- A row that can't do anything with the choices made is greyed, with the reason. These are the other renderer's
  rows, LOW LATENCY at a fixed FRAME RATE (where two frames are queued anyway), and METALFX UPSCALING with nothing
  upscaled. LOW LATENCY stays open if `RS_METAL_DRAWABLES` has a value the row has no choice for, such as 3, so it
  can be taken out.
- The list scrolls with the focus, and its scroll bar can be dragged.
- The rows come with the menu overlay (`tools/ws7/recomp/overrides/mods/menu_options.c`), so not with
  `RS_MODS_OVERLAY=0`.
- Learn & Play lists eleven of them, without RENDERER and MULTITHREADED GL ENGINE, each for the next start
  ([its switches](../../windows/INSTALL.md#settings-and-switches)).

Each row below is a switch set away from its default, and what that does. Everything is compiled into the app. The
`RS_METAL_` switches are for the Metal renderer.

| Switch | Default | What |
|---|---|---|
| `RS_MODS_BYPASS=0` | on | the CDLC signature skip, a rewrite of [RSBypass](https://github.com/aik002/RSBypass), off: custom songs are not listed |
| `RS_MODS_FIXES=0` | on | the [rs-mac-fixes](https://github.com/glebb/rs-mac-fixes) behaviours off. They are: more keyboard keys, the End key in menus, faster loading with large libraries, higher priority for worker threads, a higher open-file limit, lists scrolling with the wheel and the trackpad, and the note detection's FFT setups kept between songs (without it the game leaves about 1 MB behind for each song) |
| `RS_MODS_BUDGET_MS=N` | 50 | the time per frame for mounting DLC archives, in ms. With 0, one archive is mounted per frame, and every file question goes to the whole file system, as the game does |
| `RS_MODS_INTRO=0` | on | the intro screens play |
| `RS_MODS_AUTOSAVE=0` | on | the Auto Save warning shows after profile select |
| `RS_MODS_OVERLAY=0` | on | the game reads `cache.psarc` alone, without the overlay: no DIRECT CONNECT, SHOP instead of ENUMERATE, UPLAY instead of EXIT GAME, and the lists' scroll bars as the game has them ([Game files](#game-files)) |
| `RS_MODS_MULTIPLAYER=0` | on | [two players](#two-players): Player 2 on a Real Tone cable only |
| `RS_MODS_PLAYERS=2`, or `3` | 4 | Players: `2` turns [three and four players](#three-and-four-players) (a beta) off, and `3` is up to three. It needs the menu overlay and any input for Player 2, so it is off with `RS_MODS_OVERLAY=0` or `RS_MODS_MULTIPLAYER=0`. The first start after it is switched on or off makes the overlay again |
| `RS_MODS_PLAYERS_VIEW=normal` | optimized | Highways side by side, with three or four players: the game's own view of each, whole and smaller. [The optimized one](#three-and-four-players) is closer, fills the player's part of the screen and moves as little as it can |
| `RS_MODS_PLAYER3_PROFILE=NAME`, `RS_MODS_PLAYER4_PROFILE=NAME`, `RS_MODS_PLAYER3_INPUT=NAME`, `RS_MODS_PLAYER4_INPUT=NAME` | none | for tests, with three or four players on: the saved profile and the input (as the game lists it) that a third and a fourth player start with, in place of what was chosen the last time ([TESTING.md](../TESTING.md#by-hand-and-with-computer-use)) |
| `RS_REARMED=0` | on | the game's own title as the logo and app name ([The title logo](#the-title-logo)). Set for the install, no logo is made |
| `RS_MODS_FRAME_RATE=0` | on | calibration and the tuner count in frames, as in the original, which goes wrong above 60 Hz |
| `RS_NOTE_TIMING=N` | 0 | the notes and the lyrics come N ms sooner against the music, -300 to 300, or later below 0, on top of the game's own Display Lag Correction (OPTIONS, VISUAL SETTINGS). When a note counts as hit stays as it is. Not on the installer's page yet, and not tried on a Mac (not released; [DESIGN.md](../DESIGN.md#the-notes-against-the-music)) |
| `RS_WWISE_BLOCK=64`, or `128`, `32` | 256 | Sound engine block (a trial, not released, tried on one Mac): the frames of sound the game's sound engine makes at a time, for less guitar delay ([Less guitar delay: trials](#less-guitar-delay-trials)). `RS_AUDIO_FRAMES` follows it unless that is set, and it switches `RS_AUDIO_ONE_CALLBACK` on unless that is set |
| `RS_AUDIO_ONE_CALLBACK=1` | off; on with a smaller `RS_WWISE_BLOCK` (`=0`, or Off on the page, turns it off there) | Render sound when it is needed (a trial, not released, tried on one Mac with a smaller block): the game's sound engine makes each block when the output asks for it, with the newest guitar sound in it, not a period ahead ([Less guitar delay: trials](#less-guitar-delay-trials)) |
| `RS_AUDIO_GUITAR_START=1`, `RS_AUDIO_GUITAR_LIMITERS=1`, `RS_AUDIO_GUITAR_GATE=1`, `RS_AUDIO_LAST_LIMITER=1` | off | Four switches named Guitar delay (a trial, not released, not tried on a Mac): 2, 2, 2 and 1 ms less guitar delay in the game's sound engine, each by one number of its sound settings ([DESIGN.md](../DESIGN.md#the-guitars-delay-in-the-sound-engine)) |
| `RS_MODS_GUITARCADE_SKIP=0` | on | a Guitarcade game's tuner has no Skip Tuner, as in the original |
| `RS_MODS_MENU_RETRY=0` | on | as in the original, a menu asked for before the game's file index has its file is not asked for again. The screen can then stay white for good |
| `RS_MODS_ARRANGEMENTS=0` | on | as in the original, Learn a Song's page fills a slot for every arrangement of a song. A song with more than five crashes it |
| `RS_MODS_SOUND_LOCK=0` | on | as in the original, the menus and the sound share a list with no lock between them. The game can crash now and then as a menu opens or closes |
| `RS_MODS_TONE_BANKS=0` | on | as in the original, a guitar tone can miss that one of its sounds has loaded. The main menu can then stay an empty room after Multiplayer |
| `RS_MODS_LONG_PLAY=0` | on | as in the original, the game has numbers for 100 archives of songs, guitars and rooms. It crashes in a very long sitting: after about 110 songs, or 35 sign-ins of a second player |
| `RS_MODS_LOG=1` | off | log what the built-in fixes apply to `logs/last-run.log` |
| `RS_STEAM_DLC=LIST`, or `none` | your DLC, and the AppID of every archive in the copy's `dlc/` | only these AppIDs (or none) count as the game's DLC, in place of the list the copy keeps. For tests: that list already has every song in the copy, so no player needs it ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `RS_STEAM_ID=N` | the account whose license has the game | the Steam account the game plays as ([Game files](#game-files)) |
| `RS_STEAM_LANGUAGE=NAME` | Steam's, else English | the game's language, as Steam names it (`german`; [Game files](#game-files)) |
| `RS_STEAM_OWNED=LIST` | none | AppIDs of the first Rocksmith's DLC that count as owned, beside the ones a copy or refresh found. For tests: a copy finds the DLC you own, so no player needs it ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `RS_STEAM_PERSONA=NAME` | the name of the account Steam last logged in, else `Player` | the player name the game gets from Steam |
| `RS_GL_BACKEND=gl`, or `metal` | the `renderer` file | the [renderer](#renderer), whatever the file says |
| `RS_METAL_UPSCALE=0` | on | no MetalFX upscaling on a Retina screen: a plain bilinear scale, as on macOS 12, which has no MetalFX |
| `RS_METAL_RETINA=1` | off | render every pixel of a Retina screen, about 4x the GPU work. Otherwise the game renders in points, and each frame is scaled up to the screen's pixels |
| `RS_METAL_SCALE=N` | 100 | the game renders at N% of its size, 50-200 (of the backing pixels with `RS_METAL_RETINA=1`). Below the screen's pixels, each frame is scaled up to them with MetalFX: less GPU work for a softer picture, menus and text too. Above them it is scaled down (supersampling): a cleaner picture, with less shimmer on thin lines and fine textures, for more GPU work. On a Retina screen without `RS_METAL_RETINA=1`, N% is of its points, so 200% is the screen's own pixels and nothing is scaled down. With it, 200% is four times the screen's pixels: 6720x4200 for one that looks like 1680x1050. On an M1 MacBook Air's own screen, a song then plays with much more detail, at a frame rate that drops but stays playable |
| `RS_METAL_COLORS=vivid` | sRGB | leave the picture untagged, so a wide-colour (P3) screen, such as a Mac's own, shows it more saturated than the game made it |
| `RS_METAL_ANISO=N` | 16 | the least anisotropic filtering of mipmapped textures, 1-16. 1 keeps the game's own (1x to 4x) |
| `RS_METAL_MSAA=N` | 4 | MSAA on the game's 3D picture (its screen-sized targets with depth): 1 (off), 2, 4 or 8 |
| `RS_METAL_SHARPEN=N` | 0 | sharpen the picture on the screen by N%, 0-100, after any upscaling |
| `RS_METAL_DRAWABLES=2`, or `3` | 3 with vsync, 2 without | the frames queued for the screen. 2 with vsync is low-latency presentation: each frame is on the screen a refresh sooner, and a late one is shown as a repeat |
| `RS_METAL_HUD=1` | off | Apple's Metal Performance HUD over the game (macOS 13 and later): its frame rate, frame times and GPU memory |
| `RS_WINDOW_ANY_SHAPE=0` | on | a window keeps 16:9, as in the original ([Window modes](#window-modes)) |
| `RS_FPS=N` | the display's rate | a fixed frame rate, a whole number from 1 to 1000, with vsync off. Not with `RS_RENDER_THREAD=0`, where the frames keep the display's rate |
| `RS_GL_MTENGINE=1` | off | Apple's multithreaded GL engine (OpenGL only) |
| `RS_AUDIO_FRAMES=N` | 256; `RS_WWISE_BLOCK` when smaller | the output device's buffer, in frames (at least 32). 0 leaves the device's own ([Audio latency](#audio-latency)) |
| `RS_LATENCY_BUFFER=N` | the game's setting | the game's `LatencyBuffer`, 1-16, which the launcher then writes ([Audio latency](#audio-latency)) |
| `RS_AUDIO_RT=0` | on | the audio thread is not a real-time thread |
| `RS_AUDIO_INPUT_TRIM=0` | on | stale guitar audio is not dropped |
| `RS_AUDIO_INPUT_LEAN=1` | off | no spare buffer of guitar input, 2.7 ms less delay. If a session's timing keeps finding the buffer late, the spare comes back until it has gone unneeded for half a minute |
| `RS_AUDIO_STABLE_UIDS=0`, `RS_AUDIO_INPUTS_FIRST=0` | on | the game's own device scan, which loses an interface when another device, such as a webcam, fails to open |
| `RS_AUDIO_INPUT…`, `RS_AUDIO_CHANNEL_ENTRIES=N` | | the guitar input's channel, gain, level and list: [Guitar input](#guitar-input) |
| `RS_AUDIO_FAKE_INPUT=…`, `RS_AUDIO_FAKE_GAIN_DB=N` | none | for tests: an input device that isn't there, "RS Re-ARMed Test Input", whose channels play WAV files, tones or silence ([TESTING.md](../TESTING.md#unattended-runs)) |
| `RS_AUDIO_FAKE_CABLES=…` | none | for tests: Real Tone Cables that aren't there, four at most. Each is a WAV file, a tone or silence ([TESTING.md](../TESTING.md#unattended-runs)) |
| `RS_AUDIO_LOG=1` | off | log the audio setup to `logs/last-run.log` |
| `RS_STEAM_LOG=1`, `RS_FILE_LOG=1` | off | log the offline Steam layer's calls, and the files a mod serves, to `logs/last-run.log` |
| `RS_LOAD_MODS=0`, `RS_MODS_PATH=PATH` | every `.dylib` in `mods/` | no mods; or another folder of mods, or one library (`launchctl setenv` only) |
| `RS_MODS_OFF=NAME,NAME` | none | these mods in `mods/` aren't loaded |
| `RS_FEED=1` | off | for a stream overlay or another program on this computer: the song, and the notes hit ([Mods](../../MODS.md#the-companion-feed)) |
| `RS_MODS_TIME=1` | off | log how long each mod takes in a frame |
| `RS_NATIVE_HOME=DIR` | `~/Library/Application Support/RS Re-ARMed` | another folder for the game files, settings, saves and logs, as at the install ([6. Install](#6-install)). The installer's Settings and switches… writes to the default folder only, and `guitar-input.ini` stays there |

Without a switch, the game always has:

- the offline Steam layer: `libsteam_api` with no client, and cloud saves in a local folder.
- the network guard.
- the Uplay sign-in prompt skipped.
- a device whose identifier can't be read left out of the device scan. The original crashes at the title.

Diagnostics switches: [TESTING.md](../TESTING.md#diagnostics).

Mods: every `.dylib` in `~/Library/Application Support/RS Re-ARMed/mods/` is loaded at startup, and survives a
reinstall. One that is known to be too old for this version is left out, and the game says so at its start
([DESIGN.md](../DESIGN.md#mods)). `RS_LOAD_MODS=0` starts without them. `RS_MODS_PATH` loads another folder or one
library, and is only set with `launchctl setenv`. `RS_MODS_OFF` leaves some of them out. To write one:
[Writing a mod](../../MODS.md).

`tools/ws7/recomp/test/hooks/probe_mod.c` is a small one. How mods hook the game:
[DESIGN.md](../DESIGN.md#built-in-fixes-and-mods). A mod can also serve files to the game: the ones the game opens
for reading, their size and date, and names in a folder's listing (`rc_file.h`, which `rc_mod.h` includes). Mods
made for the original game that change its files may work as before: a modified `cache.psarc` is used as it is.

## On an Android phone

Not yet from a Mac. The Linux edition's installer, on an x86-64 PC, builds either game's app and puts it on a phone (a
beta, not released): [how](../../linux/INSTALL.md#on-an-android-phone-beta).

## iPhone and iPad

The iPhone and iPad app is experimental, not released, and built from a clone. It puts the Mac game in an app you
sign with your own Apple account, on your own iPad (or iPhone), from this Mac. The game files, saves and settings
are copied from this install. It is played by touch, with the Real Tone Cable or a USB audio interface. It has
been run on an iPad Air 11" (M4); an iPhone and an iPad mini are not yet tried. The steps and the details:
[ios/README.md](../../../ios/README.md#the-mac-game). Learn & Play has the same section:
[Learn & Play on iPhone and iPad](../../windows/INSTALL.md#iphone-and-ipad).

### What it takes

- Xcode with the iOS SDK (built with 26.5), signed in to an Apple account.
- A device with Developer Mode on, with iOS 17 or later.
- The Mac app, built first (`tools/ws7/recomp/app/build-m4.sh`, or the installer's build). The iOS build takes its
  translation of the game.
- Free space on the device: 7.1 GB for the game files, plus the songs you add ([Songs](#songs)).
- Time: the first copy's wasn't measured. The device has to stay unlocked while it runs. Later copies send only what
  changed.

### Songs

The deploy copies the game's own songs, and leaves out `dlc/`, the rest of your library, which can be larger than
the device. Songs, in the Mac version (`*_m.psarc`), get onto the device three ways:

- **Finder or Files**: drop them straight into `game/dlc` in the app's folder. In the Files app, that is On My iPad >
  RS Re-ARMed > game > dlc. They are read in place, with no copy. The Finder's view of the device (its Files) takes
  files only at the app's top level. Drop them there, then move them into `game/dlc` in the Files app.
- **The song folder** in the key bar's MORE: a folder of your choice on the device or in iCloud Drive. Its songs are
  copied into `game/dlc/ios-import` at every start and every return to the app. Don't choose a folder inside the
  app's own folder, or every song is stored twice.
- **AirDrop and "Open with"**: a song opened with the app is copied into `game/dlc/ios-import`.

Then press **ENUMERATE** in the main menu, or start the app again. A later deploy never removes or replaces a song
you put on the device.

`RS_IOS_DLC=1` copies the Mac's `dlc/` as well, as the deploy did before. It is refused when it doesn't fit in this
Mac's build folder; with the game on another drive, the files are copied there first. The device's free space can't
be read from the Mac, so check it first in Settings > General > iPad Storage. Details:
[ios/README.md](../../../ios/README.md#songs).

### Accounts

- A free Apple account is enough. Its builds last 7 days, after which the app is built and installed again. It
  allows 3 apps on a device. The device has to trust the developer once (Settings > General > VPN & Device
  Management).
- The app asks for `increased-memory-limit`, which a free account accepts. On the iPad Air it gives the app
  12.3 GB, against 5.1 without. `extended-virtual-addressing` is refused to a free account, and the Mac edition
  doesn't need it. `RS_IOS_BASIC=1` builds without either entitlement.

### Saves

The device's progress is its own, and doesn't sync with the Mac's. The deploy copies `steam/` only to an app that
has none, never over it, and never writes Steam's own saves. `ios/deploy_mac.sh device pull` brings the device's
progress back into a dated folder beside the Mac's, never over it.

### Built by each owner, never shared

The build carries the game, so there is no IPA, no TestFlight and no sideloading source. Each owner builds the app
for their own device, from their own copy of the game. Nothing of it can go to the App Store.

### More than one device

With several devices paired, the first one `xcrun devicectl list devices` lists is used, and a locked one refuses
the install. `RS_IOS_DEVICE=<name or identifier>` chooses.

## Update and uninstall

- **Update**: open the installer. At every start it asks GitHub for the newest release (the installer does; the
  game never goes online), and offers a newer one.
  - **Update Now** downloads that release's installer, and checks that it carries RS Re-ARMed's signature. It puts
    the new installer in this one's place and opens it.
  - Then click **Build & Install**, for each game you have installed. An installer builds its own version, so the
    game stays as it is until you do. Your saves are kept, and the game files are refreshed.
  - Some installers open the release's page instead: one from 1.16.0 or earlier, one built in a checkout, or one
    macOS runs from a read-only place. Download the new installer there and run it. For the last, move the
    installer to another folder in Finder first.
  - By hand, pull, repeat steps 4 and 5, and run `install.sh` again.
- **New DLC or custom songs, a Steam update**: a [refresh](#game-files).
- **Uninstall**:
  1. Back up `~/Library/Application Support/RS Re-ARMed/steam/` to keep your progress.
  2. Delete `~/Applications/RS Re-ARMed.app` and `~/Library/Application Support/RS Re-ARMed`. The folder also holds
     Learn & Play's `learn-play/`, if you have it: to keep that game, leave `learn-play/` and `guitar-input.ini`, which
     both games read. This removes the copy of the game files too, unless the game is on another drive.
  3. With the game on another drive, `…/RS Re-ARMed/game` is only a link. The copy is on that drive, in
     `RS Re-ARMed/game` at its top, or in the folder `ls -l ~/Library/Application\ Support/RS\ Re-ARMed/game` shows.
     Delete that `RS Re-ARMed` folder too. It also holds Learn & Play's `learn-play/game`, if you have it there: to
     keep that, delete only `RS Re-ARMed/game`.

  A game Steam downloaded without installing it stays in Steam's download folder, as
  [Learn & Play's](../../windows/INSTALL.md#update-and-uninstall) does. An early version may have left
  `static.psarc.rearmed` in your Steam game folder; it can be deleted.

## Known issues

- No online features: Ubisoft services are not available.
- Progress made in RS Re-ARMed is not copied back to your Steam saves.
- Only the one Steam macOS build of Rocksmith 2014 is supported.
- The iPhone and iPad app (experimental, see [ios/README.md](../../../ios/README.md)) loads no mods.
- The game lists 10 inputs at most. Two interfaces can fill that, as an 8-channel and a 2-channel one do, and then
  the built-in microphone isn't listed. A `Channel` in `guitar-input.ini` makes such an interface one entry, which
  leaves room ([Guitar input](#guitar-input)).
- A calibration stopped partway still counts as run. The level saved before it comes back until you run one to the
  end.
- Two custom songs that give an arrangement the same ID share it. As far as the code shows, this is the game's own
  behaviour. The archive later in the `dlc` folder's listing keeps the ID, and a song left with no arrangement of its
  own is not listed. Two songs that give the same song key are listed as one. A custom-song tool that gives one of
  them new IDs (or a new key) should end it; not tried.
- With Metal, the first time a song, venue or mode is played, a few short stutters can show in its first
  half-minute, of up to about half a second. Metal is compiling what it draws for the first time. Later plays are
  smooth.
- After a macOS update, every shader is compiled again as the game uses it. To have it done first, run
  `tools/play-native/warm-shaders.sh` or click Build & Install again.
- Mods that draw with OpenGL themselves show nothing with Metal; the rest of the mod works. Use a version that draws
  through the overlay API (`shims/include/rs_overlay.h`), or the OpenGL renderer.
- [Three and four players](#three-and-four-players) are a beta. Known in it:
  - Nonstop Play passes over players 3 and 4's favourites, and its tuning filter for them.
  - What a player changes in a profile chosen after another one in the same run isn't kept.
  - [Turning it off](#turning-it-off) gives the game's own Multiplayer for two, where each player chooses their input
    through their own profile.
- rearmed-mods 0.22.0 and older don't know three and four players. Custom Tunings and Default Tones stop working while
  **Players** is above 2. Update rearmed-mods, or [turn it off](#turning-it-off).
- 7-string charts (rearmed-mods' Seven-String Guitar) need a Mac song archive (`_m.psarc`). One published for Windows
  doesn't load here, and RS Re-ARMed has no converter.
- iPhone and iPad ([experimental, built from a clone](#iphone-and-ipad)):
  - An app built with a free Apple account stops opening after 7 days, and is then built and installed again. A
    free account allows 3 apps on a device.
  - Not tried yet: a FaceTime call mid-song (Siri was), an iPhone or an iPad mini, an iPad's trackpad or mouse, and
    Session Mode's and the Guitarcade's playing screens hiding the key bar.
  - The device's progress doesn't sync with the Mac's.
  - A cable or an interface plugged in while the game runs becomes its guitar input after 2 to 3 seconds. This was
    tried with the Real Tone Cable, not yet with an interface.
  - With the cable plugged in, the microphone can't be chosen: unplug the cable to play on it.
  - After a reset of iOS's media services (Settings > Developer > Reset Media Services, or iOS's own), the game is
    silent until it is started again. After Siri or the background, its sound comes back.
  - The deploy can't read the device's free space: with `RS_IOS_DLC=1`, check it in Settings first.
  - The Finder takes files only at the top of the app's folder: move songs into `game/dlc` in the Files app.

## Troubleshooting

Logs are in `~/Library/Application Support/RS Re-ARMed/logs/` (`last-run.log`, `previous-run.log`,
`netguard.log`). The installer's are in `~/Library/Logs/RS Re-ARMed Installer/`. `RS_MODS_LOG=1` and
`RS_AUDIO_LOG=1` add what the built-in fixes and the audio setup do.

The launcher's alerts say what to do themselves. They cover: not installed, no copy of the game files or an
incomplete one, the drive with them not connected, the game already running, and macOS not letting it read the
files. So do the scripts' `quit … first` and `build … first`. The other messages:

| Message | What to do |
|---|---|
| The installer: "Apple's command line tools are there but don't run" | You have Xcode and its license isn't accepted yet: open Xcode once and accept it. |
| `missing .../build/shims/game/librs_game.a` | Run step 4 with `build` as the build directory. |
| `warning: no arm64 libsteam_api.dylib` (or `libBink2Macx64.dylib`, `Cg`) | That shim was not built: run step 4. |
| `UnicodeDecodeError` from Python's `site.py` in step 2 | The repository is on a drive such as exFAT, where macOS writes `._` files. Run `find build/venv -name '._*' -delete`, step 2 again, then the `find` once more. |
| `thunk generation failed, see .../thunks.log` | Check that `RC_PY` points at the environment from step 2, and `RC_IMAGE` at the game image. |
| `warning: no RS2014.icns in ...` | The game is not in the default Steam library: set `RS_GAME_DIR`. |
| `link: undefined symbols, see .../undefined.txt` or `skip list did not converge` | The build did not complete. Open an issue with that file and the logs in the output directory. |
| FFmpeg checksum `FAILED` | The download was incomplete. Delete `build/ffmpeg-bink2/src` and build again. |
| `no native build at ...` or `... is not arm64` | Run step 5, or pass `install.sh` the path of the app it printed. |
| `not enough free space for the game files` | The game is on a volume that can't clone (not APFS), so the copy is a real one. Free the space it names on the disk of your home folder and run it again; what is copied is kept. Or set `RS_GAME_COPY_DIR` to a folder on a drive with room. |
| `... is not the game's folder` | `RS_GAME_DIR` (or the installer's game folder) must be the folder with `static.psarc` and `songs.psarc`. A refresh says this when the game was uninstalled in Steam or its library is not mounted. The copy is then left as it is, and keeps working. |
| `shader corpus: not made ...` | Check that step 4 built `build/shims/opengl/msl_verify` and `build/shims/cg/cg_corpus_load`, and that `RC_IMAGE` and `RS_GAME_DIR` are right. Details are in `<output>/shaders.log`. The app works without the corpus. |
| `warm-shaders: failed ...` or `timed out` | Not fatal: the game compiles its shaders as it first uses them. Run `tools/play-native/warm-shaders.sh` to try again. |
| The game now starts with OpenGL, `renderer-fallback.txt` | Metal ended abnormally twice in a row ([Renderer](#renderer)). Write `metal` into `renderer` to try again. If it keeps crashing, open an issue with `last-run.log` and `previous-run.log`. |
| Launcher: "libnetguard.dylib is missing" | Run the last command of step 4, then step 6. The game never starts without the network guard. |
| Rocksmith 1 DLC songs you own are missing | The game shows the ones a copy or refresh found as owned ([How the game finds DLC](#how-the-game-finds-dlc)). The installer's log has a `Rocksmith 1 DLC:` line for each place it looked. Open Steam, sign in to the account that owns them, then click **Refresh Game Files** (or run `install.sh --refresh-game`). The answer is kept, so Steam can be closed afterwards. `game/.rearmed/rs1-dlc.txt` lists every such DLC with its songs and whether it counts. `last-run.log` says how many count at each start (`[steam] first Rocksmith DLC counted as owned`). |
| Songs or profiles missing after switching Steam accounts | Click **Refresh Game Files** (or run `install.sh --refresh-game`). It records the account whose license has the Mac game in `game/.rearmed/steam.env`, and the launcher uses that account whoever is logged in to Steam. Set `RS_STEAM_ID` to choose another ([Game files](#game-files)). |
| No guitar sound | Check the INPUT setting in the game (Real Tone cable, microphone, DIRECT CONNECT), and that macOS allowed microphone access. |
| The game crashes | Open an issue with `last-run.log` and `previous-run.log`. |
