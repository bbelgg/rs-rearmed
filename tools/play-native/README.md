# Everyday play: the native arm64 build

The install scripts and the Mac launcher. The user guides are [docs/mac/INSTALL.md](../../docs/mac/INSTALL.md) for
the Mac game and [docs/windows/INSTALL.md](../../docs/windows/INSTALL.md) for Learn & Play. Each guide's "Where
things are" lists what an install puts where ([Mac](../../docs/mac/details/INSTALL.md#where-things-are),
[Learn & Play](../../docs/windows/details/INSTALL.md#where-things-are)).

```bash
tools/play-native/install.sh [APP]       # after a build (tools/ws7/recomp/app/build-m4.sh); re-run to update
tools/play-native/install.sh --refresh-game   # sync the install's copy of the game files (new DLC, CDLC)
tools/play-native/warm-shaders.sh [APP]       # compile the Metal shaders again (after a macOS update)
python3 tools/play-native/test_gamefiles.py   # the copy's tests
python3 tools/play-native/test_cache_overlay.py   # the menu overlay's tests
python3 tools/play-native/test_bank_players.py   # players 3 and 4 in the sound banks
python3 tools/play-native/test_settings.py   # settings.env, options.env and the copy's steam.env, as both editions read them
```

`APP` defaults to the output of build-m4.sh under `$RS_BUILD_DIR` (default `build/` in the repository). Then start
**RS Re-ARMed** from `~/Applications`. These variables change the install:

- `RS_NATIVE_HOME` and `RS_NATIVE_LAUNCHER` move the install's folder and the launcher.
- `RS_RENDERER=metal|opengl` sets the renderer.
- `RS_WARM_SHADERS=0` skips the shader warm-up.
- `RS_GAME_COPY_DIR=DIR` puts the copy of the game files in `DIR/game`. `RS_GAME_COPY_DIR=home` puts it in the
  install's folder, and `RS_GAME_COPY_DIR=drive` on the game's drive. Either one also moves a copy from the other
  place.

| File | What |
|---|---|
| `install.sh` | The Mac install: the copy of the game files, the app, the title logo, the launcher and the shader warm-up. |
| `launch.sh`, `launch-stub.c` | The launcher in `RS Re-ARMed.app`. The small program runs the script, so macOS asks its privacy questions for the app, not for `/bin/bash`, and remembers the answer. |
| `learn-play.sh` | Learn & Play, from the game files to the installed app. The steps are those of `win-x86/install/lp_install.py`. |
| `gamefiles.py` | The install's own copy of the game files, for both editions: `sync`, `refresh`, `check` and `dlc-fetch`. `mac-game` finds the Mac game, or has Steam download it, with download code that Learn & Play's installer shares. The copy uses APFS clones when the game is on the same volume, and a real copy otherwise. |
| `bank_players.py` | Players 3 and 4 in the game's sound (a beta). It makes copies of the user's own `init.bnk` and `core.bnk`, and of the tone manager's settings, with Player 2's sound twice more. `cache_overlay.py` runs it and puts the copies under `players/`, unless the setting Players is at 2 (`RS_MODS_PLAYERS=2`). |
| `cache_overlay.py` | The menu overlay (Direct Connect, Enumerate, Exit Game): a patch archive made from the user's own `cache.psarc`. It also has players 3 and 4, unless the setting Players (`RS_MODS_PLAYERS`) is 2. After that setting changes, the first start makes the overlay again with `cache_overlay.py players GAME_DIR [EDITION]`. The Mac launcher and Linux's start do this, and so does Learn & Play's (`players GAME_DIR learn-play`, with the banks from `audio/windows`). |
| `psarc_key.py` | The archives' key, read from the player's own game image. Nothing of it is in the repository. |
| `warm-shaders.sh` | Runs the installed app, of either edition, with `--warm-shaders`. |

What the Mac launcher does at every launch:

- **Offline.** The Steam layer runs in stub mode: no Steam client, no Steam Cloud. The launcher forces
  `[Net] AutoLogin=0` and `[Renderer.MacOS] DisableBrowser=1` in the copy's `Rocksmith.ini`. libnetguard refuses
  every non-local connection. Enter on the title goes straight to the profile list, and no Uplay login is shown.
- **The Steam facts.** The copy recorded the DLC, the language and the account in `game/.rearmed/steam.env`. They go
  to the Steam layer as `RS_STEAM_*` variables, each one unless it is set already
  ([shims/steam](../../shims/steam/README.md#settings)).
- **Saves copied once.** The real Steam folder is read only on the first launch, and never written. The game saves its
  progress in `…/steam`. `crd` (stored Ubisoft credentials) is not copied, and any `crd` in the copy is deleted before
  each launch.
- **The game's own files.** The game reads only the copy in `game/`. A Steam update, uninstall or library move
  doesn't change it, and the Steam install itself is never changed. `--refresh-game` copies only new and changed
  files, and removes from the copy what the game folder lost.
- **The ini.** Once the game first saves `Rocksmith.ini` in the copy, that file is the game's own. Before that, the
  install's copy (if any) is used as the start. `RS_LATENCY_BUFFER=N` (1-16) overrides its `[Audio] LatencyBuffer`. Set
  it in the installer's Settings and switches…, or with `launchctl setenv`.
- **The title logo.** `static.psarc` is linked to `static.psarc.rearmed` when that file is there
  (`tools/loadscreen`). `RS_REARMED=0` keeps the original logo, and the game's own title as the Dock and menu name.
- **The start.** The game is started with `open -n -a … --env …`. If the launcher exec'd it instead, a launcher
  opened from the Finder would leave the game without a window.

## Learn & Play (the Windows game)

```bash
tools/play-native/learn-play.sh [HARVEST]   # or install.sh --learn-play; re-run to update
tools/play-native/learn-play.sh --refresh   # sync the app's copy of the game files (new DLC)
```

One run does everything:

1. Steam downloads the game and your DLC by itself. You don't paste a command into its console.
2. It gets the Microsoft DLLs and makes the game's code image.
3. It builds the game: about 25 minutes the first time on an M2. It needs about 2 GB free, and resumes if stopped.
4. It installs the app and warms up the Metal shaders.

Then start **RS Re-ARMed Learn & Play** from `~/Applications`. There is no launcher script: the app reads its
folders itself (`win-x86/app/lp_main.c`).

The build goes in `$RS_BUILD_DIR/win-x86/lp`. Afterwards only the translated libraries stay, as a cache for the
next run. `LP_KEEP_BUILD=1` keeps everything, and `LP_KEEP_BUILD=0` nothing. These variables name the inputs:
`LP_GAME_DIR` the game folder, `LP_SEED` the unpacker's seed, `LP_HARVEST` a capture, and `LP_DOWNLOAD_DIR` a
folder for Steam's download. The script's header describes each step.

Uninstall: [INSTALL.md](../../docs/windows/INSTALL.md#update-and-uninstall).
