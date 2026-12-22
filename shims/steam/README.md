# Steam API replacement

`libsteam_api.dylib` is a universal (arm64 + x86_64) drop-in for the Steamworks library. Rocksmith 2014 loads it
from `@loader_path/libsteam_api.dylib`. It exports the 12 symbols the game imports, plus `SteamAPI_InitSafe`,
`SteamAPI_IsSteamRunning`, `SteamAPI_GetHSteamPipe`, `SteamAPI_ReleaseCurrentThreadMemory` and
`SteamInternal_FindOrCreateGameServerInterface`.

```
make          # builds build/libsteam_api.dylib and ./libsteam_api.dylib
make check    # exports vs. the game's imports, both slices
make test     # vtable-slot check, ABI tests (arm64, and x86_64 under Rosetta), Enumerate, mode auto
```

The native app bundles the arm64 slice (`tools/ws7/recomp/app/build.sh`). The launcher
(`tools/play-native/launch.sh`) always runs it in stub mode. Learn & Play compiles the same sources into its
32-bit Steam face: [win-x86/shims/steam](../../win-x86/shims/steam/README.md).

## Backends

- **stub** works fully offline. It is what an installed game runs.
  - It has mock `ISteamClient/User/Friends/Utils/Apps/UserStats/RemoteStorage` objects. Every other interface,
    `ISteamHTTP` included, gets a 160-slot object that returns 0 from every slot. The game never gets a NULL
    interface.
  - `SteamAPI_RunCallbacks` runs a local dispatcher for callbacks and call results. `RequestCurrentStats` produces
    `UserStatsReceived_t`, `StoreStats` produces `UserStatsStored_t`, and the async cloud reads and writes produce
    their call results.
  - Steam Cloud is a directory, `<data_dir>/<account>/221680/remote`. Writes are atomic (temp file + rename).
  - On first use the directory is **seeded with a copy** of the real `Steam/userdata/<account>/221680/remote`: the
    `*_PRFLDB` profiles and `LocalProfiles.json`. The real Steam folder is never written.
  - `crd`, the game's stored Uplay credentials, is left out, and removed from an existing copy. Only
    `RS_STEAM_KEEP_CREDENTIALS=1` keeps it. With it the game signs in to Ubisoft by itself, so no install sets it.
  - The identity (SteamID, persona) comes from `config/loginusers.vdf`. The language comes from the game's
    appmanifest.
  - What the account owns:
    - the base app (221680);
    - the DLC Steam installed, read from the `dlcappid` entries of the appmanifest's `InstalledDepots`. Steam installs
      only DLC the account owns;
    - 248750, a free DLC that most custom songs carry (the toolkit's default).

    The game hides every song whose archive's AppID is not owned.
  - The game folder may be a folder of symlinks. Then the appmanifest is found next to the real install, through
    its `steam_appid.txt` or `static.psarc` link, in whichever Steam library holds it (for example one on an
    external drive).
  - It handles the main menu's Enumerate entry (`src/enumerate.h`). The entry makes the game ask `IsOverlayEnabled`,
    and the stub takes that question as the press. New archives are copied into the install's `dlc/`, and a
    `DlcInstalled_t` for 248750 makes the game scan them
    ([DESIGN.md](../../docs/mac/DESIGN.md#built-in-fixes-and-mods)).
- **real** forwards to Valve's library, which talks to the Steam client.
  - The Steam client ships a universal `libsteam_api.dylib` in
    `Steam.AppBundle/.../Frameworks/Steam Helper.app/Contents/MacOS/`, and the shim finds it.
  - That library is from a modern SDK and **no longer exports `SteamAPI_Init`**, so it can't be dropped in as it
    is. The shim maps `SteamAPI_Init` onto `SteamAPI_InitSafe`, or onto `SteamInternal_SteamAPI_Init` if `InitSafe`
    is missing.
  - The old interface version strings (`SteamUser020`, ...) pass through unchanged, and the Steam client still
    serves them.
- **auto** is the default when nothing is set. It is real when Valve's library loads and `SteamAPI_Init` succeeds
  through it, and stub otherwise. Listeners the game registered before a failed `SteamAPI_Init` belong to the stub
  from then on.

## Settings

Each setting is an `RS_STEAM_*` environment variable or a key of `steam_shim.ini`
([steam_shim.ini.example](steam_shim.ini.example) lists them). The variable wins.

The file is looked for in two places (`load_config` in `src/shim.cpp`):

1. `.rearmed/steam_shim.ini` in the folder that holds the app bundle. For an installed Mac game, that is the copy of
   the game files, `…/RS Re-ARMed/game/.rearmed/`, which a reinstall keeps.
2. `steam_shim.ini` beside the library.

When the executable isn't in the game's folder, `RS_STEAM_GAME_DIR` names that folder. The iOS app sets it to its
`Documents/game`. `GetAppInstallDir` answers with it, and ENUMERATE copies new songs to it.

On Linux the library also reads Steam's own folder, for the account's name (`config/loginusers.vdf`). It uses
`RS_STEAM_DIR`, an environment variable only, which the Linux edition's start sets to the Steam install chosen at
setup. Without it, the library takes the first of these that has a `steamapps` folder:

- `~/.steam/root`
- `~/.steam/steam`
- `~/.local/share/Steam`
- the Flatpak's `~/.var/app/com.valvesoftware.Steam/.local/share/Steam`
- the snap's `~/snap/steam/common/.local/share/Steam`

An install needs no file. The launcher passes `RS_STEAM_MODE=stub` and `RS_STEAM_DATA_DIR` (`…/RS Re-ARMed/steam`).
It also passes four settings from `game/.rearmed/steam.env`, which `tools/play-native/gamefiles.py` writes with the
copy. Each is passed only if it isn't set already, by `launchctl setenv` or by the installer's `options.env`:

- `RS_STEAM_DLC` / `dlc`: `installed`, `none`, or a comma-separated list of app ids.
  - `installed`, the default, is the appmanifest's DLC and 248750.
  - A list means only those apps. The install passes one: the installed DLC, 248750, and every AppID the copy's
    `dlc/` archives carry. So custom songs show up whatever AppID they carry.
  - A list set by hand takes the place of the install's list. Only a test has a use for that.
- `RS_STEAM_OWNED` / `owned`: a comma-separated list of apps the account owns outside this game's DLC.
  - Only `BIsSubscribedApp` reports them, not `BIsDlcInstalled` or `GetDLCCount`.
  - The install fills it with the first Rocksmith's DLC that count as owned. The game asks about them for each song
    of the RS1 compatibility pack ([DESIGN.md](../../docs/mac/DESIGN.md#steam)).
  - This is the one key where a value set by hand doesn't replace the install's. The launcher adds its AppIDs to the
    copy's. A test uses this to make one more DLC count.
- `RS_STEAM_LANGUAGE` / `language`.
- `RS_STEAM_ID` / `steam_id`: the account whose license has the game, as a SteamID64 or as the number of its
  `userdata/<number>` folder. It holds whichever account is logged in to Steam later.

The app id comes from `SteamAppId`, which Steam sets for a game it starts, or from `app_id`. Without either, it's read
from `steam_appid.txt` beside the program, else it is 221680.

A non-Steam shortcut's app id is ignored. Steam starts a program added as a non-Steam game with the shortcut's own id,
and a Steam Deck's Game Mode starts one that way. That id has the top bit set, which no Steam app's has. Used, it
would send the profiles, stats and appmanifest lookups to the wrong place. The log (`RS_STEAM_LOG=1`) says when
this happens, on every edition but Learn & Play, whose Steam face starts the layer another way.
