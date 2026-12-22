# Installing the Mac port

You build RS Re-ARMed yourself, on your Mac, from your own Steam copy of Rocksmith 2014 for macOS: the build
recompiles the game to C and compiles that into an arm64 app. Nothing it produces may be shared.

## Requirements

- A Mac with Apple Silicon (M1 or later), macOS 12 Monterey or later.
- The Steam macOS version of **Rocksmith 2014 (Remastered)**, on your Steam account. It doesn't have to be
  installed in Steam: the installer finds it in any Steam library, and otherwise has Steam download it, as it does
  for [Learn & Play](../windows/INSTALL.md#the-steps). Then **Steam** must be on the Mac, signed in with that
  account, with about 7 GB free for the download, plus your DLC (16 MB each on average); the installer checks
  first, and offers a folder on another disk.
- A Real Tone cable, or another audio input the game accepts. macOS asks for microphone access the first
  time the game listens for your guitar ([What macOS will ask](#what-macos-will-ask)).
- Apple's command line tools, with their `python3`. The installer starts their installation when they are
  missing, and you click Install in Apple's window. Nothing else: no Homebrew, no Rosetta. The game is never
  started: the build reads it from disk.
- An internet connection while building: the source of the release, the FFmpeg 7.1.2 source for the Bink shim
  (from ffmpeg.org, checksum verified) and the build's Python packages (pip; CMake and Ninja among them).
- About 15 minutes for a first build and install on an M2, plus a few minutes for "Preparing shaders".
- The installer keeps 2 GB of the startup disk free for macOS, and counts that in before it starts.
- Room for RS Re-ARMed's own copy of the game files ([Game files](#game-files)): none extra when the game
  is on an APFS volume (the startup disk, or an external drive: the copy then goes onto that drive), else
  about 6.5 GB plus the DLC on the startup disk.

### What macOS will ask

These windows come from macOS, not from the installer, and can be hidden behind other windows. If a step stands
still, look for one; after two minutes without news the installer says so too.

| When | The window | Answer | If you say no |
|---|---|---|---|
| The first step, without Apple's command line tools | Install the command line developer tools? | Install, then Agree. No password. | The installer waits; Open Apple's Installer shows it again. |
| The first step, with Xcode installed but new or just updated | Xcode's license, then "install additional required components" | Agree; Install, and your Mac's password (it goes to macOS, not to the installer) | The build can't run. The installer waits: Open Xcode shows it again. |
| A build folder or Steam download on another disk | RS Re-ARMed Installer, or Steam, would like to access files on a removable volume | Allow | That step fails. Turn it on in System Settings, Privacy & Security, Files & Folders, under the app's name, then Try Again. |
| The game's first start, when its files are on another disk | RS Re-ARMed would like to access files on a removable volume: once for the launcher, once for the game | Allow, both times | The game says it can't read its files, and stops. Same place in System Settings, then start it again. |
| The game first listens for your guitar | The game would like to access the microphone | Allow | No guitar sound. Turn it on in System Settings, Privacy & Security, Microphone, then restart the game. |

The game does not use your Documents, Desktop or Downloads folders, so it never asks for them. If you put the build
folder in one of those, macOS asks the installer once.

Files & Folders lists only the apps macOS has asked, and you can't add one there. If the installer or the game says
macOS refused a folder and its app is not in that list, add the app under **Full Disk Access** with the **+** button
instead, then quit it and open it again: the installer is where you keep it (Downloads, say), the launcher and Learn &
Play are in Applications in your home folder. The installer's message names the path macOS refused; for one inside an
app, it can be App Management's too, in the same place. In a folder no privacy setting covers (the install's own, or
Steam's) the file is locked instead (the Finder's File, Get Info, Locked), and the message says so.

## Install with the installer

Download `RS.Re-ARMed.Installer.app.zip` from the [Releases](https://github.com/bbelgg/rs-rearmed/releases) page and
open it, which unzips it. Then open **RS Re-ARMed Installer**.

The installer is not notarized, so the first time macOS refuses to open it. Double-click it once and close the
message; then open **System Settings**, **Privacy & Security**, scroll down to the line about RS Re-ARMed
Installer, click **Open Anyway** and confirm. It can stay in Downloads.

Leave **Game** on Rocksmith 2014 for Mac and click **Build & Install**. It downloads the source of its own
release (and builds it only if it is, file for file, the source the installer was made from), builds everything
and installs it the same way as `tools/play-native/install.sh`. Whenever the installer needs you, a box above the
log says exactly what to do, with a button for it, and it goes on by itself when that is done. **Stop** in the box
ends the run; what is done is kept, and Build & Install goes on from there.

### The steps

1. **Checking Apple's tools.** If Apple's command line tools are missing, or you have Xcode and it isn't set up,
   macOS asks ([What macOS will ask](#what-macos-will-ask)). Installing the tools takes a few minutes.
2. **Downloading source** and **Checking prerequisites**, then **Finding the Mac game**: in any Steam library,
   where nothing more happens. If the game isn't installed in Steam, the installer has Steam download it, with
   your own account, without installing it, as it does the Windows game for
   [Learn & Play](../windows/INSTALL.md#the-steps): step 2 there has Steam's part, the boxes that can come up and
   the folder on another disk. One box is this edition's own, **This Steam account doesn't have the Mac game**: if
   that account has Learn & Play, click Stop and choose Learn & Play under Game; otherwise change to the
   account that owns the game. A game Steam is installing or updating just then is waited for instead.
3. **Downloading your DLC**: nothing for a game installed in Steam, which installs your DLC with the game. For
   a game from Steam's download, Steam fetches each DLC your account owns, as in step 3 for Learn & Play.
4. **Setting up Python environment**, then **Decrypting the game**, a few seconds: the game's code is read from
   the Steam copy on disk, which doesn't change. The game isn't started. If it isn't the build RS Re-ARMed is
   made for, it says so; Verify integrity in Steam usually mends that for an installed game.
5. **Building shims**, **Building the app** and **Packaging**, about 15 minutes in all, then **Preparing shaders**.

- **Renderer** chooses how the game draws: **Metal (recommended)** or **OpenGL** (see
  [Renderer](#renderer)). It starts on the renderer your install uses (OpenGL after a fallback), else on
  the one chosen last time.
- With Metal, **Preparing shaders** compiles the game's Metal shaders once: a few minutes on a first install,
  seconds after an update. **Skip** ends it early; the game then compiles the rest as it first uses them.
- **Build folder**: `~/Library/Caches/rs-rearmed-build` unless you choose another (the installer makes a
  `rs-rearmed-build` folder inside the one you pick and remembers it). Its path must not contain spaces.
  **Delete build files after install** removes them when it is done. For a folder on an external drive,
  macOS asks once whether the installer may use it.
- **Mac game folder** stays empty for the game in Steam (installed in a library, else Steam's download);
  choose a folder only for a game that is somewhere else, and it shows the folder you chose for the install
  you have.
- **Refresh Game Files** (shown once the game is installed) syncs RS Re-ARMed's copy with the game folder: after
  new DLC or custom songs, or a Steam update ([Game files](#game-files)).
- **Game files** matters only when the game is on another drive than your home folder: **On the game's drive**
  keeps RS Re-ARMed's copy there, with no extra space, and the game needs that drive connected; **On this Mac**
  makes a full copy in your home folder, and the game plays without the drive. It shows where the copy is now.
  Choose the other and click Build & Install or Refresh Game Files, and the copy is moved
  ([Game files](#game-files)).
- **Settings and switches…** (also ⌘,) sets the game chosen above: the built-in mods (custom songs,
  the rs-mac-fixes fixes, the intro and Auto Save skips, the menu additions, two players on any input, Skip
  Tuner in the Guitarcade, the frame rate fixes, the title logo), the number of players (a beta) and the other
  switches below, grouped with the common ones first and the rest under Advanced, which is open when one of its
  switches is set. A change takes effect the next time the game starts, with nothing to reinstall, once the game has
  been installed by a version after 1.16.0, except the branding's Dock, menu and launcher names, which wait for the
  next install, so Build & Install again for a new name; for a game from before, the page says that it takes only the
  built-in mods it knew ([Settings and switches](#settings-and-switches)). The page starts at what the files have, can
  copy the other edition's (what only this edition has stays), and Reset to Defaults returns everything to the defaults.
- Quitting the installer while it works stops the build (it asks first); Build & Install starts it again.
  The log of every run is kept in `~/Library/Logs/RS Re-ARMed Installer/`.
- A newer release is offered when the installer opens, with what is new in it, and stays as a button in the
  title row. **Update Now** replaces the installer with the new one and opens it; the game is not changed until
  you click Build & Install there ([Update and uninstall](#update-and-uninstall)).

When a run ends, the box above the log says how: **Start the Game** and **Show in Finder**, or **Try Again** and
**Show Log File** when a step didn't work. The log's last lines say where everything is, with the folder for
[custom songs](#how-the-game-finds-dlc). **Close** (or Escape) ends the installer. Later, start **RS Re-ARMed**
from `~/Applications` (double-click, Launchpad or Spotlight).

## Build by hand

All commands run from the repository root.

### 1. Clone

```bash
git clone https://github.com/bbelgg/rs-rearmed.git
cd rs-rearmed
```

Clone into a folder whose path has no spaces: the build scripts can't handle them.

### 2. Python environment

The recompiler needs Capstone, and the build uses the CMake and Ninja that pip installs next to it:

```bash
python3 -m venv build/venv
build/venv/bin/pip install -r requirements.txt
export RC_PY="$PWD/build/venv/bin/python"
export PATH="$PWD/build/venv/bin:$PATH"     # the venv's cmake and ninja for step 4
```

### 3. The game image

The game folder is `RS_GAME_DIR`, by default the game installed in Steam's own library
(`~/Library/Application Support/Steam/steamapps/common/Rocksmith2014`). When the game isn't installed in Steam,
`gamefiles.py mac-game` finds it in another Steam library, or has the running Steam download it into its download
folder (it says what to do in Steam, if anything; `--locate` only looks, and prints the folder last;
`mac-game-space` and `mac-game-redirect DIR` are the room check and the folder on another disk):

```bash
python3 tools/play-native/gamefiles.py mac-game
```

```bash
export RS_GAME_DIR="$(python3 tools/play-native/gamefiles.py mac-game --locate | sed -n 's/^game-folder //p')"
```

`tools/steamless` makes the decrypted image from your Steam copy in a few seconds, without running or changing it:

```bash
python3 tools/steamless/decrypt.py        # RS_GAME_DIR or --game: another game folder
export RC_IMAGE="$PWD/build/steamless/Rocksmith2014_x64_decrypted"
```

It checks the result against the build RS Re-ARMed is made for and refuses anything else.

### 4. The shims

```bash
cmake -S . -B build -G Ninja -DRS_GNU_STDCXX=OFF
cmake --build build                # the Bink (with FFmpeg), Cg and OpenGL shims, the game libraries
make -C shims/steam                # the offline Steam layer: shims/steam/build/libsteam_api.dylib
tools/ws8/netguard/build.sh        # the network guard: build/ws8/libnetguard.dylib
```

Use `build` in the repository root: the later steps look there. For development, configure with
`-DRS_WERROR=ON` to treat compiler warnings as errors; the installer leaves it off, so a warning
a newer or older compiler adds can't stop an install. `-DRS_GNU_STDCXX=OFF` leaves out the GNU C++ runtime the
iOS app links (`shims/libstdcxx/gnu`) and its tests, as the installer does: the app built here doesn't link it. For
development leave the switch out (it is on by default): the `libstdcxx.gnu.*` tests and `RC_GNU_STDCXX` need it.

### 5. The app

```bash
tools/ws7/recomp/app/build-m4.sh build/m4
```

This recompiles the game image to C, compiles it (the slowest part), makes the Metal shader corpus and links
`build/m4/app/Rocksmith2014.app`, then starts it once with `--init-only` as a check. Everything in the output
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
| `RS_SHADER_CORPUS` | on | `0`: no shader corpus |
| `RS_MSL_CORPUS_FILE` | none | bundle this `rsmsl-corpus.bin` instead of making one |
| `RS_MSL_VERIFY` | off | `1`: also check every corpus program against OpenGL (a few minutes) |
| `RC_GNU_STDCXX` | none | `1` (or an archive's path): link `shims/libstdcxx/gnu` (`cmake --build build --target libstdcxx_gnu`, in a build configured without `-DRS_GNU_STDCXX=OFF`) and bind the game's libstdc++ names to it, as on iOS; for testing |
| `RC_RELAXED` | on | `0`: fence the audio kernels too (for a suspected memory-ordering problem) |

What the optimisation switches measured: [PERFORMANCE.md](PERFORMANCE.md#build-options).

### 6. Install

```bash
tools/play-native/install.sh
```

It makes the [copy of the game files](#game-files), puts the app (`$RS_BUILD_DIR/m4/app/Rocksmith2014.app`, or
the path you pass) and the network guard in `~/Library/Application Support/RS Re-ARMed/`, creates the launcher
`~/Applications/RS Re-ARMed.app`, and prepares the Metal shaders (a few minutes the first time, a second on later
installs; `RS_WARM_SHADERS=0` skips it, `tools/play-native/warm-shaders.sh` does it later). Quit the game first.
Always start the game through the launcher, which sets it up to run offline: `Rocksmith2014.app` is not made to be
opened directly.

With a game from Steam's download (`RS_GAME_DIR` is its folder, or unset with the game not installed in Steam),
it first has Steam download the DLC your signed-in account owns, as the installer does (`gamefiles.py dlc-fetch`;
`RS_DLC_FETCH=0` skips it).

`RS_RENDERER=metal` or `opengl` chooses the renderer (default: the one the install has, else Metal).
`RS_NATIVE_HOME` and `RS_NATIVE_LAUNCHER` change the two install locations.

## Game files

The game reads only its own copy, `~/Library/Application Support/RS Re-ARMed/game/`, so a Steam update or uninstall
can't break it. `install.sh` makes the copy (`tools/play-native/gamefiles.py`): the game's archives and folders,
`metadata`, `Rocksmith.ini`, and from `dlc/` the Mac archives, `*_m.psarc`. It also records your installed DLC, the
language and the account the game plays as in `game/.rearmed/steam.env`: the account whose license has the Mac game,
whichever is logged in later (with no ownership ticket or appmanifest to name it, the account Steam last signed in). To
choose it yourself, set `RS_STEAM_ID` (a SteamID64 or the number in `Steam/userdata/<number>`) when you refresh, or with
`launchctl setenv` for the launcher.

**A game from Steam's download** (not installed in Steam) is copied the same way, with what Steam's install would
have brought coming from elsewhere:

| | Installed in Steam | From Steam's download |
|---|---|---|
| DLC | the game's `dlc` folder, where Steam installs it | the DLC downloads in Steam's download folder (each has the Mac and the PC archive), fetched by the install and by each refresh |
| Custom songs | the game's `dlc` folder | the `dlc` folder of `steamapps/common/Rocksmith2014` in a Steam library (make it if it isn't there) |
| The DLC you own | Steam's appmanifest | your account's ownership ticket in Steam's folder, or without one the licenses in Steam's caches, and the AppIDs the archives carry |
| The language | Steam's appmanifest | English, as for Learn & Play, unless `RS_STEAM_LANGUAGE` says otherwise (`launchctl setenv RS_STEAM_LANGUAGE german`) |
| Saves | copied in once from `Steam/userdata/<number>/221680/remote` | the same, when the game has run through Steam on this Mac before; otherwise the game starts with a new profile |

Steam may clear its download folder later: the copy is what the game reads, and a refresh then only adds DLC.

Each copy or refresh also makes the **Direct Connect overlay**, `game/Update/patcharchives.psarc`
(`tools/play-native/cache_overlay.py`), from your own `cache.psarc`, which isn't changed: it adds DIRECT CONNECT,
turns SHOP into ENUMERATE and UPLAY into EXIT GAME, and lets the scroll bars of Learn a Song, the Tone Designer and
the game's other lists be dragged from anywhere on them, with a bar for the lists that had none, Nonstop Play's songs
among them (those lists are menus of your `static.psarc`, also unchanged). If your cache can't be read, the copy
goes on without it and says so.

The copy's tools read the game's archives with what the game itself holds (`tools/play-native/psarc_key.py`;
nothing for it is in RS Re-ARMed). The game's program in the game folder shows it, and the copy keeps a note of it
(`game/.rearmed/toc-key`), so a refresh works with the game folder away.

- **Disk use.** On the same APFS volume as your home folder every file is a clone: seconds, and no extra space,
  though `du` and the Finder count the full size.
- **A Steam library on another drive.** On APFS the copy goes onto that drive as clones, in `RS Re-ARMed/game` at
  its top, and `…/RS Re-ARMed/game` is a link to it, so the game needs that drive connected. On a drive that can't
  clone (exFAT, HFS+, a network volume) it is a real copy in your home folder, about 6.5 GB without DLC, after a
  check for room. The installer's **Game files** choice ([the steps](#the-steps)) picks the place, and moves a
  copy that is in the other one; with the copy in your home folder macOS doesn't ask about the drive either.
  Everything in the copy moves, and the old one is removed only when the new one is whole, and only if it is
  the copy this install made: a folder the link was pointed at by hand, or another install's copy, is left. An
  earlier copy found on the drive is left too, and the new one goes beside it (`game 2`). By hand that is
  `RS_GAME_COPY_DIR=home` or `RS_GAME_COPY_DIR=drive` for an install or a refresh; with Steam's download gone a
  refresh still moves a copy home, and moving one to the drive waits for an install. `RS_GAME_COPY_DIR=DIR` puts
  a new copy in `DIR/game` (for the installer, `launchctl setenv`; its choice is then switched off). Without any
  of them a refresh keeps the copy where it is.
- **Refresh** after new DLC or custom songs, or a Steam update: **Refresh Game Files**, or
  `tools/play-native/install.sh --refresh-game`. It copies new and changed files, removes what the game folder no
  longer has, and touches nothing else. If the folder of a game installed in Steam is gone it changes nothing
  and says so. For a game from Steam's download it first has Steam fetch the DLC bought since (Steam open and
  signed in; otherwise it says so and goes on); with that download gone the copy keeps the game's files and
  still takes new DLC, and while Steam is still downloading the game nothing is copied.
- **Stopped copies** continue on the next run. `game/.rearmed/manifest.json`, written last, marks a copy complete;
  until then the launcher asks for a refresh.

### How the game finds DLC

The game looks in one place only, the `dlc` folder of its own copy (`…/RS Re-ARMed/game/dlc`), when it starts.
Nothing is downloaded by the game, and Steam's folders are read only when you press ENUMERATE.

1. **What gets into `game/dlc`.** Steam installs your DLC into the Mac game's `dlc` folder; for a game that isn't
   installed in Steam, the installer has Steam download each DLC your account owns as a download of its own ([the
   steps](#the-steps)). One that Steam says the account doesn't own is asked for again after a day, or at once when the
   account's ownership ticket lists it. A copy or a refresh takes every `*_m.psarc` there, in subfolders too (a
   `dlc/cdlc/` of custom songs keeps its place), and nothing else: the PC archives, `*_p.psarc`, stay behind. A file
   the game folder no longer has is removed from the copy at the next refresh.
2. **Which archives the game shows.** Each archive carries an AppID, and the game mounts it only when Steam
   lists that AppID as a DLC of the game and says it is installed. RS Re-ARMed's offline Steam layer answers
   that from `game/.rearmed/steam.env` (`RS_STEAM_DLC`), which the copy writes: the DLC Steam installed (for a
   game from Steam's download, the DLC your account's license lists), and the AppID of every archive in
   `game/dlc`, read from the archive itself. So a song shows whatever AppID it carries, with the Steam client
   closed.
3. **Custom songs** need one more thing, the built-in CDLC signature skip, which is on unless you switched it
   off in Settings and switches…. Put them straight into `game/dlc`, as the Mac version, `_m.psarc`: every install ends
   by naming that folder (it is there even with no DLC), the game has them at its next start, whatever AppID
   they carry, and no refresh removes a song you put there. Songs in the Steam game's `dlc` folder work too: a
   copy or a refresh brings them over.
4. **Songs of the first Rocksmith.** Its DLC songs are all in one archive that comes with the game
   (`rs1compatibilitydlc`), and the game shows each only when you own the first Rocksmith's DLC it came from, as
   the original does. A copy or refresh finds the ones you own and keeps them (`RS_STEAM_OWNED` in `steam.env`).
   A DLC counts when any of these has it:
   - the Steam client, asked as the game asks it, when it is open and signed in to the account RS Re-ARMed plays
     as. The answer is kept, so Steam can be closed afterwards;
   - that account's ownership tickets in Steam's files;
   - Steam's package cache, which has the licenses of the accounts that signed in to Steam on this Mac. It works
     with Steam closed, and doesn't say which of those accounts owns the DLC;
   - the first Rocksmith installed by Steam with the DLC.

   The installer's log says what each of them found and names the songs that show, and
   `game/.rearmed/rs1-dlc.txt` lists every DLC of the archive with its AppID, its songs and whether it counts.
   The songs of the first Rocksmith's disc are another archive (`rs1compatibilitydisc`), there when your account
   owns the import pack.
5. **New songs.** While you play, **ENUMERATE** in the main menu takes new archives from the game folder's `dlc`
   (and finds ones put straight into `game/dlc`) with no restart. DLC bought since, and changed or removed
   songs, need a refresh.

The design, with the game's own calls, is in [DESIGN.md](DESIGN.md#steam).

### The title logo

The install makes the logo once, in the copy; if it can't, the game shows its own. To rebuild it, or for what it
needs: [tools/loadscreen](../../tools/loadscreen/README.md). A refresh that brings a new `static.psarc` removes it,
and the next install makes it again. `RS_REARMED=0` (or the branding off in the installer's Settings and switches…)
shows the game's own title (`Rocksmith 2014`) as the logo and app name, in the Dock, the menu and the window title;
the window title changes at the next start, the Dock and menu names at the next install. The launcher in
~/Applications shows the same name (its file name stays `RS Re-ARMed.app`). A tile already kept in the Dock keeps
the name it was added with: remove it and add the app again for the new name.

## Where things are

In the table, `…` is `~/Library/Application Support/RS Re-ARMed`.

| Where | What |
|---|---|
| `~/Applications/RS Re-ARMed.app` | the launcher |
| `~/Library/Application Support/RS Re-ARMed/game/` | the game folder the game reads: RS Re-ARMed's own copy of the game files ([Game files](#game-files)), the installed `Rocksmith2014.app` and an offline `Rocksmith.ini`; for a game on another APFS drive a link to `<drive>/RS Re-ARMed/game`, where all of that is |
| `…/game/dlc/` | the songs the game has: your DLC, and the place for custom songs ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `…/game/.rearmed/` | the copy's manifest (written last), where it comes from (`source.json`), the Steam facts (`steam.env`: the installed DLC, the first Rocksmith's DLC found as owned, the language, the account), the first Rocksmith's DLC with their songs (`rs1-dlc.txt`, and Steam's answer about them in `rs1-owned.json`) and the install's `Rocksmith.ini` |
| `…/game/static.psarc` | a link the launcher sets at each start: to `static.psarc.original`, the game's own, or `static.psarc.rearmed`, the [title logo](#the-title-logo) |
| `…/game-dir`, `…/game-source` | the folder the game reads, and the folder the copy comes from (one line each) |
| `…/gamefiles.py` | the tool that refreshes the copy |
| `…/libnetguard.dylib` | the network guard, loaded into the game at every start |
| `…/steam/<account>/221680/remote/` | your profiles and progress |
| `…/logs/` | `last-run.log`, `previous-run.log`, `netguard.log`, `seed.log` |
| `…/mods/` | mods loaded at startup |
| `…/settings.env` | if you switched any off: the built-in mods switched off in the installer ([Settings and switches](#settings-and-switches)) |
| `…/options.env` | if you set any: every other switch set in the installer ([Settings and switches](#settings-and-switches)) |
| `…/renderer`, `…/renderer-fallback.txt` | `metal` or `opengl`, and why a fallback changed it ([Renderer](#renderer)) |
| `…/guitar-input.ini` | if you made one: the guitar input's channel and gain, for both editions ([Guitar input](#guitar-input)) |
| `…/input-level-calibrated` | made by the game's first calibration: the level saved in your profile counts from then on; delete it to start over ([Guitar input](#guitar-input)) |

On the first start your Steam saves are copied once into `steam/`, without `crd` (stored Ubisoft credentials).
RS Re-ARMed never writes your Steam saves.

## Playing

Start **RS Re-ARMed** from `~/Applications`. It runs offline: no Steam client, no Ubisoft login, no network. Enter
on the title screen goes straight to the profile list. Custom songs (CDLC) load as they are, in their Mac version,
`*_m.psarc`: put them in `game/dlc` ([How the game finds DLC](#how-the-game-finds-dlc)). To add a song while you
play, put it there (or in Steam's `dlc` folder) and press **ENUMERATE** in the main menu: it is in the list a
moment later, with no restart. Changed or removed songs and new DLC need a [refresh](#game-files).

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

From the title to a song: Return (title), Return (profile, or New profile), Return (LEARN A SONG), Return
(the song), Return (Play Song), then tune, or skip with fn + Delete and Return on "Yes, continue without tuning".

### Window modes

Shift-Command-F or Control-Command-F switches between full screen and a window. Full screen covers the display the
window is on, so with a second display, move the window there first. In a window, drag the edges to resize: the
new size becomes the game's resolution, and the window takes any shape (the original kept it at 16:9;
`RS_WINDOW_ANY_SHAPE=0` does too). The game follows the shape itself, in a window and in full screen alike: its
cameras keep their height and take the resolution's width, and its menus are laid out to the width, so nothing is
stretched. A 16:10 window shows a little less at the sides than 16:9, an ultrawide one more. Full screen hasn't
been run on a 16:10 or ultrawide screen yet.

### Renderer

The game draws with **Metal** by default, through RS Re-ARMed's own GL-on-Metal layer; **OpenGL** (Apple's,
as in the original Mac game) stays available. The choice is the file `renderer` in
`~/Library/Application Support/RS Re-ARMed/`; to switch without reinstalling, quit the game and write the
other one:

```bash
echo opengl > ~/Library/Application\ Support/RS\ Re-ARMed/renderer   # or: echo metal > ...
```

While it is set, `RS_GL_BACKEND=gl` or `RS_GL_BACKEND=metal` wins over the file. `logs/last-run.log`
says which one ran and why (`[rsp] renderer: metal (default)`).
`Rocksmith2014.app/Contents/MacOS/Rocksmith2014 --renderer-check` prints what a start would use.

**Fallback.** If Metal can't start on your Mac, the game starts with OpenGL (this start only). If two
starts with Metal in a row end abnormally (a crash or a force quit; a normal quit resets the count), the next
start uses OpenGL, writes `opengl` into `renderer`, shows a notification and explains it in
`renderer-fallback.txt`. Write `metal` into the file to try Metal again, or choose Metal in the installer.

### Audio latency

1. In the game's Audio settings, set the audio engine setting to 1, then restart the game. If the sound
   crackles, use 2. The game's default is 4.
2. Listen through headphones or a USB audio interface, not the built-in speakers (about 20 ms of
   processing).

The setting is `LatencyBuffer` in `Rocksmith.ini`: the game's output buffer in steps of 256 frames
(5.3 ms). The launcher keeps it across launches, and sets it to `RS_LATENCY_BUFFER` when that is set. The output
device's buffer is `RS_AUDIO_FRAMES` (default 256; 128 at `LatencyBuffer=1` and on an interface that also has
inputs).

### Guitar input

The game's list of inputs under Direct Connect (Path/Input, DIRECT CONNECT, then Available Inputs) shows each
channel of an audio interface: `HX Stomp channel 1` to `channel 8`, say. The bar beside each moves with its
signal, so play and pick the one that moves. The game stops at 10 inputs and the list doesn't scroll, so they go
in order: the Real Tone cable, interfaces, the built-in microphone, others such as a webcam, then virtual devices.
Every interface keeps at least one entry, and with too many channels they share the room. Not released yet: the
list of Microphone and Direct Connect leaves the Real Tone cable out, as REAL TONE CABLE is the mode that runs it,
and with two devices of the same name (two identical interfaces) the later one is listed as "NAME 2", so each
can be chosen; unplug the first and the other has the plain name at the next start. Neither has a switch.

The game's calibration sets the input's level, and can boost it by up to 24 dB, so a quiet interface reaches the
top of its meter. It doesn't change the volume of your interface in the system. Run calibration once: until then
the level saved in your profile is left out and the input stays as it is. The Real Tone cable works as in the
original.

Both can also be set per device, in `~/Library/Application Support/RS Re-ARMed/guitar-input.ini` (Learn & Play
reads the same file):

```ini
[HX Stomp]
Channel=5
```

The section is the device's name in Audio MIDI Setup. `Channel` counts from 1, and such a device has one entry in
the list. `GainDb=6` adds a fixed gain to the level: -24 to 36, default 0 (an HX Stomp needs none); above full
scale the signal clips, as in an interface. The file is read when an input opens, so restart the game after a
change and calibrate again.

Switches: `RS_AUDIO_INPUT_CHANNEL=N` and `RS_AUDIO_INPUT_GAIN_DB=N` (for every device), `RS_AUDIO_INPUT_FILE=PATH`
(another file), `RS_AUDIO_CHANNEL_ENTRIES=N` (the list's length, default 10; 0: one entry per device, in the
system's order), `RS_AUDIO_INPUT_LEVEL=0` (the level stays the device's own volume, with no boost) and
`RS_AUDIO_INPUT=0` (none of this). With `RS_AUDIO_LOG=1` the log has the channel, each level set, and every few
seconds the peak and the samples clipped.

### Two players

With [up to four players](#three-and-four-players) on, as it is by default, MULTIPLAYER opens the options at once: Player
2's profile is the row PROFILE there and each player's input is the row INPUT ([a microphone](#a-microphone) is chosen by
its name there too). Leave players 3 and 4 at "-" on the second page, and the song is for two.

With it off, MULTIPLAYER asks for Player 2's profile first, and each player's input is in their own profile. Load the
profile on its own, set Path/Input to DIRECT CONNECT or MICROPHONE, pick the input, and leave through the menus so it
saves. In MULTIPLAYER each player then has their own: `HX Stomp channel 5` for Player 1 and `HX Stomp channel 6` for
Player 2, say. Two interfaces, or a cable and an interface, go the same way but haven't been played yet. A profile on
REAL TONE CABLE needs a cable, as in the original. With both players in the same mode, SWAP CABLE ASSIGNMENT swaps
their inputs and saves them.

For two channels of one interface, leave `Channel` out of `guitar-input.ini` for it, so its channels are listed.
`RS_MODS_MULTIPLAYER=0` is the original rule for Player 2's input: Player 2 takes a Real Tone cable only.

### Three and four players

A beta, on by default: a third and a fourth player on the same screen, each with a highway, an input, a tone and a note
detection of their own, in Multiplayer's Play a Song and Nonstop Play. It has been played with guitars, Real Tone Cables
among them, but not by many people yet: please [report](https://github.com/bbelgg/rs-rearmed/issues) what goes wrong, and
[turn it off](#turning-it-off) if it gets in your way. Alone or with two players the songs are as before; what changes
for two is how MULTIPLAYER asks for Player 2's profile and the inputs ([Two players](#two-players)).

1. Save a profile for each player first. A saved profile is one player's.
2. MULTIPLAYER opens the options at once. Player 2's profile is the row PROFILE there, and is signed in a moment after
   it is chosen. When every saved profile is another player's, or more than 16 are saved (the row's most), the game's
   own profile screen comes first instead, where Player 2 chooses one or makes a new one. CONTINUE leads to a second
   page with players 3 and 4. PROFILE says who plays: choose a saved profile, or "-" for no one. INPUT is the player's
   input, and every player has OVERRIDE TO MAX. SWAP CABLE ASSIGNMENT is for two Real Tone Cables: it is lit only with
   players 1 and 2 both on REAL TONE CABLE and two cables connected, as any other input is chosen by its name.
3. Play a Song or Nonstop Play. Session Mode, Head-to-Head and Duet are for two players, and locked while more play. The
   song's page has OTHER ARRANGEMENTS for each player; without a choice there players 3 and 4 get the arrangement of their
   PATH, as they do in Nonstop Play. The tuner comes twice: players 1 and 2, then 3 and 4, and so do the results after
   Play a Song.

Highways that are side by side, all four with four players and the upper two with three, have a view of their own:
closer, on the frets being played, filling the player's part of the screen, and moving along the neck as seldom as it
can (a part that goes to and fro along the neck is shown whole instead of followed). **Highways side by side** in
Settings and switches chooses it: **Optimized** is that view and the default, **Normal** is the game's own view of
each highway, whole and smaller. Player 1's highway with three has the full width and the game's view in both.

What players 3 and 4 choose on the options (who plays and the input) is there the next time, in `players.txt` in the
app's home; they are heard only while Player 2 is signed in, so not by someone who plays alone. An input kept that way
that Player 2's profile names as well is Player 2's, and Player 3 or 4 then has none until another is chosen. Kept
there, too, is the mastery of what they play there, by profile and arrangement. What they change in their profile (the
rows, the volumes, the calibration) is written to that profile, in the app's copy of the saves (never Steam's), when
the game saves players 1 and 2; before the first write of a run the file as it was is kept beside it, with
`.before-players` after its name. A profile another player has is not written, and neither is one chosen for a player
who had another profile earlier in the same run: what is changed in it then is there until the game is closed, so
choose the profiles first and change them after a new start. With two Real Tone cables and more than two playing, the
game's warning that it doesn't know which cable is whose doesn't come, as each player has chosen an input; with two
playing it comes as ever. Nonstop Play's results between songs are players 1 and 2's. Three or four highways are more
work for the graphics.

#### A microphone

INPUT has the same inputs for every player: each by its name as Direct Connect, and after those each again as a
microphone, "Mic: NAME", for an instrument played to it. Right and Left pass over an input another player has. What is
chosen is saved in the player's profile, the microphone's name with it. A microphone hears all that is in the room, the
other guitars and the speakers too, so have one player at most on a microphone, the others plugged in, and everyone on
headphones: notes of another guitar can count as the player's, and a microphone near the speakers can howl.

#### Turning it off

In the installer, open **Settings and switches…** (⌘,), set **Players** to **2 (off)** under Multiplayer, Save, and start
the game again. Nothing of this then runs: MULTIPLAYER is the game's own for two, and each player's input is the one in
their profile. That start takes some seconds longer, as it makes the game's own menus again. **Up to 4 (default, beta)**
turns it on again the same way, and **Up to 3 (beta)** leaves Player 4 out. By hand it is the line `RS_MODS_PLAYERS=2` in
`options.env` ([Settings and switches](#settings-and-switches)).

It is also off with **Menu additions** or **Two players on any input** off, as it needs both, and when its files could not
be made from the copy of the game (`[menus] no files of players 3 and 4 in the copy` in `logs/last-run.log`). What players
3 and 4 chose and played stays in `players.txt` for when it is on again.

## Settings and switches

Every `RS_*` switch below is set in the installer (**Settings and switches…**), except `RS_GL_BACKEND` (the
installer's Renderer choice writes the `renderer` file), `RS_NATIVE_HOME` and `RS_MODS_PATH` (these three only
with `launchctl setenv`), and the other diagnostics switches in [TESTING.md](TESTING.md#diagnostics). The
installer writes the built-in mods to `settings.env` and every other switch to `options.env` in
`~/Library/Application Support/RS Re-ARMed/`, which the launcher reads at every start; without the files
everything is the game's own setting. By hand they are lines of `KEY=0` or `KEY=1` for the built-in mods and
the other on/off switches, and `KEY=value` for the rest: other lines are ignored (a switch only Learn & Play has
is passed on and does nothing), and the top of `logs/last-run.log` says what was used, with a `[steam]` line for
how many of the first Rocksmith's DLC count as owned. Learn & Play has its own
files, read the same way.

```
RS_MODS_INTRO=0
RS_REARMED=0
```

```
RS_METAL_MSAA=2
RS_AUDIO_FRAMES=128
```

Every switch is an environment variable. The launcher starts the game through macOS, so the game has the login
session's variables and what the launcher passes on (the `settings.env` and `options.env` switches, the
renderer, the Steam facts of the copy): a variable set in a Terminal does not reach it. Set a switch for the
login session, which wins over both files too and holds until you log out:

```bash
launchctl setenv RS_MODS_BYPASS 0     # takes effect on the next launch
launchctl unsetenv RS_MODS_BYPASS     # back to the default
```

The installer's Settings and switches… names every switch set this way, since it wins over the page, and its
Clear overrides… unsets them after asking.

Learn & Play sees a variable set this way too ([its switches](../windows/INSTALL.md#settings-and-switches)).

**In the game.** OPTIONS → ADV DISPLAY SETTINGS lists thirteen of the switches after the game's own rows: FRAME RATE,
ANY WINDOW SHAPE, RENDERER, MULTITHREADED GL ENGINE, LOW LATENCY, METALFX UPSCALING, FULL RETINA RESOLUTION, RENDER
SCALE, SHARPENING, ANTI-ALIASING, TEXTURE FILTERING, COLOR and PERFORMANCE OVERLAY. A change is written to `options.env`
(the renderer to the `renderer` file), as the installer writes it. LOW LATENCY, SHARPENING, ANTI-ALIASING, TEXTURE
FILTERING and COLOR take effect at once, the others the next time the game starts. PERFORMANCE OVERLAY takes effect at
once in a game started with it on (macOS 13 and later), else at the next start: the HUD is enabled only in a start with
it, as it costs CPU time each frame even hidden. At a start, a switch set for the login session (`launchctl setenv`; for
the renderer, `RS_GL_BACKEND`) still wins over the file, as over the installer's page, so its row shows the session's
value, greyed, with SET FOR THIS SESSION, until it is unset (`launchctl unsetenv`) and the game started again. One set
to the value `options.env` has can't be told apart: its row can be changed, but at the next start the session's value is
the one used. A row that can't do anything with the choices made is greyed, with why: the other renderer's, LOW LATENCY
at a fixed FRAME RATE, where two frames are queued anyway (unless `RS_METAL_DRAWABLES` has a value the row has no choice
for, such as 3: the row stays open, to take it out), and METALFX UPSCALING with nothing upscaled. The list scrolls with
the focus, and its scroll bar can be dragged. They come with the menu overlay
(`tools/ws7/recomp/overrides/mods/menu_options.c`), so not with `RS_MODS_OVERLAY=0`. Learn & Play lists eleven of them,
without RENDERER and MULTITHREADED GL ENGINE, each for the next start ([its
switches](../windows/INSTALL.md#settings-and-switches)).

Each row is a switch set away from its default, and what that does. Everything is compiled into the app; the
`RS_METAL_` switches are for the Metal renderer.

| Switch | Default | What |
|---|---|---|
| `RS_MODS_BYPASS=0` | on | the CDLC signature skip, a rewrite of [RSBypass](https://github.com/aik002/RSBypass), off: custom songs are not listed |
| `RS_MODS_FIXES=0` | on | the [rs-mac-fixes](https://github.com/glebb/rs-mac-fixes) behaviours off: more keyboard keys, the End key in menus, faster loading with large libraries, higher priority for worker threads, a higher open-file limit, lists scrolling with the wheel and the trackpad, and the note detection's FFT setups kept between songs (without it the game leaves about 1 MB behind for each song) |
| `RS_MODS_BUDGET_MS=N` | 50 | the time per frame for mounting DLC archives, in ms; 0 mounts one per frame and asks every file question of the whole file system, as the game does |
| `RS_MODS_INTRO=0` | on | the intro screens play |
| `RS_MODS_AUTOSAVE=0` | on | the Auto Save warning shows after profile select |
| `RS_MODS_OVERLAY=0` | on | the game reads `cache.psarc` alone, without the overlay: no DIRECT CONNECT, SHOP instead of ENUMERATE and UPLAY instead of EXIT GAME, and the lists' scroll bars as the game has them ([Game files](#game-files)) |
| `RS_MODS_MULTIPLAYER=0` | on | [two players](#two-players): Player 2 on a Real Tone cable only |
| `RS_MODS_PLAYERS=2`, or `3` | 4 | Players: `2` turns [three and four players](#three-and-four-players) (a beta) off, `3` is up to three. Needs the menu overlay and any input for Player 2, so it is off with `RS_MODS_OVERLAY=0` or `RS_MODS_MULTIPLAYER=0`; the first start after it is switched on or off makes the overlay again |
| `RS_MODS_PLAYERS_VIEW=normal` | optimized | Highways side by side, with three or four players: the game's own view of each, whole and smaller, in place of [the optimized one](#three-and-four-players), which is closer, fills the player's part of the screen and moves as little as it can |
| `RS_MODS_PLAYER3_PROFILE=NAME`, `RS_MODS_PLAYER4_PROFILE=NAME`, `RS_MODS_PLAYER3_INPUT=NAME`, `RS_MODS_PLAYER4_INPUT=NAME` | none | for tests, with three or four players on: the saved profile and the input, as the game lists it, a third and a fourth player start with, in place of what was chosen the last time ([TESTING.md](TESTING.md#by-hand-and-with-computer-use)) |
| `RS_REARMED=0` | on | the game's own title as the logo and app name ([The title logo](#the-title-logo)); set for the install, no logo is made |
| `RS_MODS_FRAME_RATE=0` | on | calibration and the tuner count in frames, as in the original, which goes wrong above 60 Hz |
| `RS_MODS_GUITARCADE_SKIP=0` | on | a Guitarcade game's tuner has no Skip Tuner, as in the original |
| `RS_MODS_MENU_RETRY=0` | on | a menu asked for before the game's file index has its file is not asked for again, as in the original: the screen can stay white for good |
| `RS_MODS_ARRANGEMENTS=0` | on | Learn a Song's page fills a slot for every arrangement of a song, as in the original: a song with more than five crashes it |
| `RS_MODS_LOG=1` | off | log what the built-in fixes apply to `logs/last-run.log` |
| `RS_STEAM_DLC=LIST`, or `none` | your DLC, and the AppID of every archive in the copy's `dlc/` | only these AppIDs (or none) count as the game's DLC, in place of the list the copy keeps. For tests: that list has every song in the copy already, so no player needs it ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `RS_STEAM_ID=N` | the account whose license has the game | the Steam account the game plays as ([Game files](#game-files)) |
| `RS_STEAM_LANGUAGE=NAME` | Steam's, else English | the game's language, as Steam names it (`german`; [Game files](#game-files)) |
| `RS_STEAM_OWNED=LIST` | none | AppIDs of the first Rocksmith's DLC that count as owned beside the ones a copy or refresh found. For tests: a copy finds the DLC you own, so no player needs it ([How the game finds DLC](#how-the-game-finds-dlc)) |
| `RS_STEAM_PERSONA=NAME` | the name of the account Steam last logged in, else `Player` | the player name the game gets from Steam |
| `RS_GL_BACKEND=gl`, or `metal` | the `renderer` file | the [renderer](#renderer), whatever the file says |
| `RS_METAL_UPSCALE=0` | on | no MetalFX upscaling on a Retina screen: a plain bilinear scale, as on macOS 12, which has no MetalFX |
| `RS_METAL_RETINA=1` | off | render every pixel of a Retina screen, about 4x the GPU work (otherwise the game renders in points and each frame is scaled up to the screen's pixels) |
| `RS_METAL_SCALE=N` | 100 | the game renders at N% of its size, 50-200 (of the backing pixels with `RS_METAL_RETINA=1`). Below the screen's pixels each frame is scaled up to them with MetalFX: less GPU work for a softer picture, menus and text too. Above them it is scaled down (supersampling): a cleaner picture, with less shimmer on thin lines and fine textures, for more GPU work. On a Retina screen without `RS_METAL_RETINA=1` N% is of its points, so 200% is the screen's own pixels and nothing is scaled down; with it, 200% is four times the screen's pixels (6720x4200 for one that looks like 1680x1050): on an M1 MacBook Air's own screen a song plays with much more detail, at a frame rate that drops but stays playable |
| `RS_METAL_COLORS=vivid` | sRGB | leave the picture untagged, so a wide-colour (P3) screen, such as a Mac's own, shows it more saturated than the game made it |
| `RS_METAL_ANISO=N` | 16 | the least anisotropic filtering of mipmapped textures, 1-16; 1 keeps the game's own (1x to 4x) |
| `RS_METAL_MSAA=N` | 4 | MSAA on the game's 3D picture (its screen-sized targets with depth): 1 (off), 2, 4 or 8 |
| `RS_METAL_SHARPEN=N` | 0 | sharpen the picture on the screen by N%, 0-100, after any upscaling |
| `RS_METAL_DRAWABLES=2`, or `3` | 3 with vsync, 2 without | the frames queued for the screen: 2 with vsync is low-latency presentation, each frame on the screen a refresh sooner and a late one shown as a repeat |
| `RS_METAL_HUD=1` | off | Apple's Metal Performance HUD over the game (macOS 13 and later): its frame rate, frame times and GPU memory |
| `RS_WINDOW_ANY_SHAPE=0` | on | a window keeps 16:9, as in the original ([Window modes](#window-modes)) |
| `RS_FPS=N` | the display's rate | a fixed frame rate, a whole number from 1 to 1000, with vsync off (not with `RS_RENDER_THREAD=0`, where the frames keep the display's rate) |
| `RS_GL_MTENGINE=1` | off | Apple's multithreaded GL engine (OpenGL only) |
| `RS_AUDIO_FRAMES=N` | 256 | the output device's buffer, in frames (at least 32); 0 leaves the device's ([Audio latency](#audio-latency)) |
| `RS_LATENCY_BUFFER=N` | the game's setting | the game's `LatencyBuffer`, 1-16, which the launcher then writes ([Audio latency](#audio-latency)) |
| `RS_AUDIO_RT=0` | on | the audio thread is not a real-time thread |
| `RS_AUDIO_INPUT_TRIM=0` | on | stale guitar audio is not dropped |
| `RS_AUDIO_INPUT_LEAN=1` | off | no spare buffer of guitar input, 2.7 ms less delay; if a session's timing keeps finding the buffer late, the spare comes back until it has gone unneeded for half a minute |
| `RS_AUDIO_STABLE_UIDS=0`, `RS_AUDIO_INPUTS_FIRST=0` | on | the game's own device scan, which loses an interface when another device, such as a webcam, fails to open |
| `RS_AUDIO_INPUT…`, `RS_AUDIO_CHANNEL_ENTRIES=N` | | the guitar input's channel, gain, level and list: [Guitar input](#guitar-input) |
| `RS_AUDIO_FAKE_INPUT=…`, `RS_AUDIO_FAKE_GAIN_DB=N` | none | for tests: an input device that isn't there, "RS Re-ARMed Test Input", whose channels play WAV files, tones or silence ([TESTING.md](TESTING.md#unattended-runs)) |
| `RS_AUDIO_FAKE_CABLES=…` | none | for tests: Real Tone Cables that aren't there, four at most, one a WAV file, tone or silence each ([TESTING.md](TESTING.md#unattended-runs)) |
| `RS_AUDIO_LOG=1` | off | log the audio setup to `logs/last-run.log` |
| `RS_STEAM_LOG=1`, `RS_FILE_LOG=1` | off | log the offline Steam layer's calls, and the files a mod serves, to `logs/last-run.log` |
| `RS_LOAD_MODS=0`, `RS_MODS_PATH=PATH` | every `.dylib` in `mods/` | no mods; another folder of mods, or one library (`launchctl setenv` only) |
| `RS_NATIVE_HOME=DIR` | `~/Library/Application Support/RS Re-ARMed` | another folder for the game files, settings, saves and logs, as at the install ([6. Install](#6-install)); the installer's Settings and switches… writes to the default folder only, and `guitar-input.ini` stays there |

Without a switch: the offline Steam layer (`libsteam_api` with no client, cloud saves in a local folder), the
network guard, the Uplay sign-in prompt skipped, and a device whose identifier can't be read left out of the
device scan (the original crashes at the title). Diagnostics switches: [TESTING.md](TESTING.md#diagnostics).

Mods: every `.dylib` in `~/Library/Application Support/RS Re-ARMed/mods/` is loaded at startup and survives a
reinstall (`RS_LOAD_MODS=0` starts without them; `RS_MODS_PATH` loads another
folder or one library and is only set with `launchctl setenv`). Include `tools/ws7/recomp/runtime/rc_mod.h` and
one dylib serves both editions:

```bash
clang -arch arm64 -dynamiclib -undefined dynamic_lookup -Itools/ws7/recomp/runtime -Itools/ws7/recomp/overrides \
    mod.c -o mod.dylib
```

`tools/ws7/recomp/test/hooks/probe_mod.c` is a small one; how mods hook the game:
[DESIGN.md](DESIGN.md#built-in-fixes-and-mods). A mod can also serve files to the game: ones it opens for
reading, their size and date, and names in a folder's listing (`rc_file.h`, which `rc_mod.h` includes). Mods made
for the original game that change its files may work as before: a modified `cache.psarc` is used as it is.

## iPhone and iPad

Experimental, not released, built from a clone: the Mac game in an app you sign with your own Apple account and put
on your own iPad (or iPhone) from this Mac, with the game files, saves and settings copied from this install. Played
by touch, with the Real Tone Cable or a USB audio interface. It has been run on an iPad Air 11" (M4); an iPhone and an
iPad mini are not yet tried. The steps and the details: [ios/README.md](../../ios/README.md#the-mac-game). Learn & Play
has the same section: [its](../windows/INSTALL.md#iphone-and-ipad).

### What it takes

- Xcode with the iOS SDK (built with 26.5), signed in to an Apple account, and a device with Developer Mode on
  (iOS 17 or later). The Mac app built first (`tools/ws7/recomp/app/build-m4.sh`, or the installer's build): the
  iOS build takes its translation of the game.
- Free space on the device: 7.1 GB for the game files, plus the songs you add ([Songs](#songs)).
- The first copy's time was not measured. The device has to stay unlocked while it runs; later copies send only what
  changed.

### Songs

The deploy copies the game's own songs and leaves out `dlc/`, the rest of your library, which can be larger than the
device. Songs, the Mac version (`*_m.psarc`), get onto the device three ways:

- **Finder or Files**: drop them straight into `game/dlc` in the app's folder: in the Files app, On My iPad > RS
  Re-ARMed > game > dlc. They are read in place, with no copy. The Finder's view of the device (its Files) takes files
  only at the app's top level: drop them there, then move them into `game/dlc` in the Files app.
- **The song folder** in the key bar's MORE: a folder of your choice on the device or in iCloud Drive, whose songs
  are copied into `game/dlc/ios-import` at every start and every return to the app. Don't choose a folder inside the
  app's own folder: every song would be stored twice.
- **AirDrop and "Open with"**: a song opened with the app is copied into `game/dlc/ios-import`.

Then press **ENUMERATE** in the main menu, or start the app again. A later deploy never removes or replaces a song
you put on the device. `RS_IOS_DLC=1` copies the Mac's `dlc/` as well, as the deploy did before: it is refused when
it doesn't fit on this Mac's build folder (with the game on another drive the files are copied there first), and the
device's free space can't be read from the Mac, so check it in Settings > General > iPad Storage first. Details:
[ios/README.md](../../ios/README.md#songs).

### Accounts

- A free Apple account is enough. Its builds last 7 days, after which the app is built and installed again; it allows
  3 apps on a device, and the device has to trust the developer once (Settings > General > VPN & Device Management).
- The app asks for `increased-memory-limit`, which a free account accepts (on the iPad Air it gives the app 12.3 GB, 5.1
  without). `extended-virtual-addressing` is refused to a free account and the Mac edition doesn't need it.
  `RS_IOS_BASIC=1` builds without either entitlement.

### Saves

The device's progress is its own and doesn't sync with the Mac's. The deploy copies `steam/` only to an app that has
none, never over it, and never writes Steam's own saves. `ios/deploy_mac.sh device pull` brings the device's progress
back into a dated folder beside the Mac's, never over it.

### Built by each owner, never shared

The build carries the game, so there is no IPA, no TestFlight and no sideloading source: each owner builds the app for
their own device from their own copy of the game. Nothing of it can go to the App Store.

### More than one device

With several devices paired, the first one `xcrun devicectl list devices` lists is used, and a locked one refuses the
install. `RS_IOS_DEVICE=<name or identifier>` chooses.

## Update and uninstall

- **Update**: open the installer. It asks GitHub for the newest release at every start (the installer does; the
  game never goes online), and offers a newer one: **Update Now** downloads that release's installer, checks
  that it carries RS Re-ARMed's signature, puts it in this one's place and opens it. Then click
  **Build & Install**, for each game you have installed: an installer builds its own version, so the game
  stays as it is until you do. Your saves are kept; the game files are refreshed. The installer of
  1.16.0 or earlier, one built in a checkout, or one macOS runs from a read-only place (move it to another
  folder in Finder first) opens the release's page instead: download the new installer there and run it. By
  hand, pull, repeat steps 4 and 5 and run `install.sh` again.
- **New DLC or custom songs, a Steam update**: a [refresh](#game-files).
- **Uninstall**: delete `~/Applications/RS Re-ARMed.app` and `~/Library/Application Support/RS Re-ARMed`
  (back up `steam/` first to keep your progress; the folder also holds Learn & Play's `learn-play/`, if you
  have it). That removes the copy of the game files too, unless the game is on another drive: then
  `…/RS Re-ARMed/game` is only a link, and the copy is on that drive, in `RS Re-ARMed/game` at its top (or
  in the folder `ls -l ~/Library/Application\ Support/RS\ Re-ARMed/game` shows): delete that `RS Re-ARMed`
  folder too (it also holds Learn & Play's `learn-play/game`, if you have it there). A game Steam downloaded
  without installing it stays in Steam's download folder, as
  [Learn & Play's](../windows/INSTALL.md#update-and-uninstall) does. `static.psarc.rearmed` in your Steam game
  folder, if an early version left one, can be deleted.

## Known issues

- No online features: Ubisoft services are not available.
- Progress made in RS Re-ARMed is not copied back to your Steam saves.
- Only the one Steam macOS build of Rocksmith 2014 is supported.
- The iPhone and iPad app (experimental, see [ios/README.md](../../ios/README.md)) loads no mods.
- The game lists 10 inputs at most. Two interfaces can fill that, as an 8-channel and a 2-channel one do, and then
  the built-in microphone isn't listed. A `Channel` in `guitar-input.ini` makes such an interface one entry, which
  leaves room ([Guitar input](#guitar-input)).
- Stopped partway, calibration still counts as run, so the level saved before it comes back until you run it to
  the end.
- Two custom songs that give an arrangement the same ID share it (as far as the code shows, the game's own behaviour):
  the archive later in the `dlc` folder's listing keeps it, and a song left with no arrangement of its own is not
  listed. Two that give the same song key are listed as one. A tool for custom songs that gives one of them new IDs
  (or a new key) should end it; not tried.
- With Metal, the first time a song, venue or mode is played, a few short stutters (up to about half a
  second) can show in its first half-minute while Metal compiles what it draws for the first time. Later
  plays are smooth.
- After a macOS update every shader is compiled again as the game uses it; run `tools/play-native/warm-shaders.sh` or
  click Build & Install again to have it done first.
- Mods that draw with OpenGL themselves show nothing with Metal; the rest of the mod works. Use a version
  that draws through the overlay API (`shims/include/rs_overlay.h`), or the OpenGL renderer.
- [Three and four players](#three-and-four-players) are a beta. Known in it: Nonstop Play passes over players 3 and 4's
  favourites and its tuning filter for them; what a player changes in a profile chosen after another one in the same run
  isn't kept. [Turning it off](#turning-it-off) gives the game's own Multiplayer for two, where each player chooses
  their input through their own profile.
- With rearmed-mods 0.22.0 or earlier and [Players](#three-and-four-players) on, the mods Custom Tunings and Default Tones
  do nothing: they don't know the menus made for players 3 and 4. Use a later rearmed-mods, or
  [turn Players off](#turning-it-off).
- 7-string charts (rearmed-mods' Seven-String Guitar) need a Mac song archive (`_m.psarc`); one published for Windows
  doesn't load here, and RS Re-ARMed has no converter.
- iPhone and iPad ([experimental, built from a clone](#iphone-and-ipad)): an app built with a free Apple account
  stops opening after 7 days and is built and installed again; a free account allows 3 apps on a device. Not tried
  yet: a FaceTime call mid-song (Siri was), an iPhone or an iPad mini, an iPad's trackpad or mouse, and Session Mode's
  and the Guitarcade's playing screens hiding the key bar. The device's progress doesn't sync with the Mac's. A cable
  or an interface plugged in while the game runs is its guitar input after 2 to 3 seconds (tried with the Real Tone
  Cable, not yet with an interface). With the cable plugged in, the microphone can't be chosen: unplug the cable to
  play on it. After a reset of iOS's media services (Settings > Developer > Reset Media Services, or iOS's own) the
  game is silent until it is started again; after Siri or the background its sound comes back. The deploy can't read
  the device's free space: with `RS_IOS_DLC=1` check it in Settings first. The Finder takes files only at the top of
  the app's folder: move songs into `game/dlc` in the Files app.

## Troubleshooting

Logs: `~/Library/Application Support/RS Re-ARMed/logs/` (`last-run.log`, `previous-run.log`,
`netguard.log`); the installer's in `~/Library/Logs/RS Re-ARMed Installer/`. `RS_MODS_LOG=1` and
`RS_AUDIO_LOG=1` add what the built-in fixes and the audio setup do.

The launcher's alerts (not installed, no copy of the game files or an incomplete one, the drive with them not
connected, the game already running, macOS not letting it read the files) and the scripts' `quit … first` and
`build … first` say what to do themselves. The others:

| Message | What to do |
|---|---|
| The installer: "Apple's command line tools are there but don't run" | You have Xcode and its license isn't accepted yet: open Xcode once and accept it. |
| `missing .../build/shims/game/librs_game.a` | Run step 4 with `build` as the build directory. |
| `warning: no arm64 libsteam_api.dylib` (or `libBink2Macx64.dylib`, `Cg`) | That shim was not built: run step 4. |
| `UnicodeDecodeError` from Python's `site.py` in step 2 | The repository is on a drive such as exFAT, where macOS writes `._` files. Run `find build/venv -name '._*' -delete`, step 2 again, then the `find` once more. |
| `thunk generation failed, see .../thunks.log` | Check that `RC_PY` points at the environment from step 2 and `RC_IMAGE` at the game image. |
| `warning: no RS2014.icns in ...` | The game is not in the default Steam library: set `RS_GAME_DIR`. |
| `link: undefined symbols, see .../undefined.txt` or `skip list did not converge` | The build did not complete. Open an issue with that file and the logs in the output directory. |
| FFmpeg checksum `FAILED` | The download was incomplete. Delete `build/ffmpeg-bink2/src` and build again. |
| `no native build at ...` or `... is not arm64` | Run step 5, or pass `install.sh` the path of the app it printed. |
| `not enough free space for the game files` | The game is on a volume that can't clone (not APFS), so the copy is a real one: free the space it names on the disk of your home folder and run it again (what is copied is kept), or set `RS_GAME_COPY_DIR` to a folder on a drive with room. |
| `... is not the game's folder` | `RS_GAME_DIR` (or the installer's game folder) must be the folder with `static.psarc` and `songs.psarc`. A refresh says this when the game was uninstalled in Steam or its library is not mounted: the copy is left as it is and keeps working. |
| `shader corpus: not made ...` | Check that step 4 built `build/shims/opengl/msl_verify` and `build/shims/cg/cg_corpus_load`, and that `RC_IMAGE` and `RS_GAME_DIR` are right; details in `<output>/shaders.log`. The app works without it. |
| `warm-shaders: failed ...` or `timed out` | Not fatal: the game compiles its shaders as it first uses them. Run `tools/play-native/warm-shaders.sh` to try again. |
| The game now starts with OpenGL, `renderer-fallback.txt` | Metal ended abnormally twice in a row ([Renderer](#renderer)). Write `metal` into `renderer` to try again; if it keeps crashing, open an issue with `last-run.log` and `previous-run.log`. |
| Launcher: "libnetguard.dylib is missing" | Run the last command of step 4, then step 6. The game never starts without the network guard. |
| Rocksmith 1 DLC songs you own are missing | The game shows the ones a copy or refresh found as owned ([How the game finds DLC](#how-the-game-finds-dlc)), and the installer's log has a `Rocksmith 1 DLC:` line for each place it looked. Open Steam, sign in to the account that owns them, then **Refresh Game Files** (or `install.sh --refresh-game`); the answer is kept, so Steam can be closed afterwards. `game/.rearmed/rs1-dlc.txt` lists every such DLC with its songs and whether it counts, and `last-run.log` says how many count at each start (`[steam] first Rocksmith DLC counted as owned`). |
| Songs or profiles missing after switching Steam accounts | **Refresh Game Files** (or `install.sh --refresh-game`): it records the account whose license has the Mac game in `game/.rearmed/steam.env`, and the launcher uses it whoever is logged in to Steam. Set `RS_STEAM_ID` to choose another ([Game files](#game-files)). |
| No guitar sound | Check the INPUT setting in the game (Real Tone cable, microphone, DIRECT CONNECT) and that macOS allowed microphone access. |
| The game crashes | Open an issue with `last-run.log` and `previous-run.log`. |
