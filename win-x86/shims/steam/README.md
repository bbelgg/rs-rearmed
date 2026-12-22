# steam_api.dll for the Windows build (offline)

This is the win-x86 counterpart of the Mac layer in [shims/steam](../../../shims/steam/README.md). It answers,
inside the process, what the 32-bit Learn & Play binary imports from `steam_api.dll`. It never loads Valve's
library, and never talks to Steam or the network.

```
make test                                   # guest-ABI test, no game needed
make slots STEAM_API_DLL=<game>/steam_api.dll PY=<python with capstone>
```

## What it does

- **Exports.** All are cdecl.
  - The flat API of the 2019 SDK the game's DLL comes from: `SteamAPI_Init`, `SteamAPI_RunCallbacks`,
    `SteamAPI_RegisterCallback` / `RegisterCallResult` and their `Unregister`s, `SteamInternal_ContextInit` /
    `CreateInterface` / `FindOrCreateUserInterface`, `SteamAPI_GetHSteamUser` / `Pipe`, `RestartAppIfNecessary`,
    and the rest.
  - The crash-reporting no-ops (`SteamAPI_SetMiniDumpComment`, `WriteMiniDump`, ...).
  - The game-server entry points, which all answer "no".
  - The pre-1.43 accessors (`SteamUser()`, ...), although this DLL no longer has them.
- **Interfaces** are guest objects whose vtables are thunk cells ([win32_guestobj.h](../win32_guestobj.h)). They
  use MSVC thiscall: `this` in ecx, the callee removes its stack words, and a `CSteamID` result goes through a
  hidden pointer.
  - Every slot of every interface in the DLL's flat API has its stack-word count. So even a method nothing
    implements returns cleanly (0, false or an invalid handle).
  - [gen_slots.py](gen_slots.py) generates [steam32_slots.h](steam32_slots.h) from the game's DLL. It reads each
    slot and its argument size from the code of the `SteamAPI_I<Interface>_<Method>` wrapper.
  - MSVC orders overloaded virtuals in reverse. So `ISteamUserStats::GetStat(float *)`, for example, is slot 1
    here and slot 2 on the Mac.
- **Behaviour** is the Mac layer's stub mode, built from the Mac layer's sources (the `Makefile` here).
  - `steam32_host.cpp` compiles the Mac layer's `interfaces.cpp`. The Mac layer's `shim.cpp` is linked too, for the
    settings and the log. That file's own `SteamAPI_*` functions, and with them the real backend, are never called.
  - So the answers are the same: the identity, the language and the owned apps ([Settings](#settings)); Steam
    Cloud in `<data_dir>/<account>/221680/remote`, seeded from Steam's copy without `crd`; and local stats and
    achievements.
  - Implemented: ISteamClient, ISteamUser, ISteamFriends, ISteamUtils, ISteamApps, ISteamUserStats and
    ISteamRemoteStorage. ISteamHTTP, ISteamMatchmaking and the rest are all-zero objects with the right layouts.
    An unknown version gets a 160-slot null object.
  - The main menu's Enumerate entry comes with that code (`enumerate.h`). `IsOverlayEnabled` counts as the
    press, and `steam32.c` posts the `DlcInstalled_t`.
- **Callbacks** are dispatched by `SteamAPI_RunCallbacks`, on the calling thread.
  - `UserStatsReceived_t` follows `RequestCurrentStats`, and `UserStatsStored_t` follows `StoreStats`. The call
    results of `FileWriteAsync` and `FileReadAsync` are dispatched the same way.
  - Structs use the Windows packing (8).
  - `CCallbackBase`'s vtable is `[0] Run(void *, bool, SteamAPICall_t)`, `[1] Run(void *)`,
    `[2] GetCallbackSizeBytes()`, in MSVC order. It was checked against the `CCallResult` objects the DLL itself
    builds.
- **Uplay.** The game does not reference `uplay_r1_loader.dll`: there is no import, and the name is in neither the
  captured image nor the packed exe. `steam32_dll_blocked()` names it, with the other Ubisoft loaders and Valve's
  client libraries, for a `LoadLibrary` shim to refuse.

## Settings

The app sets the Mac layer's `RS_STEAM_*` variables ([shims/steam](../../../shims/steam/README.md#settings))
before the game starts (`win-x86/app/lp_main.c`):

- `RS_STEAM_DATA_DIR`: `learn-play/steam`, the saves.
- From `game/.rearmed/steam.env`, which the copy of the game files records. Each is taken only if it isn't set
  already.
  - `RS_STEAM_DLC`: the installed DLC. That is 248750, and every AppID the copy's `dlc/` archives carry.
  - `RS_STEAM_OWNED`: the first Rocksmith's DLC that count as owned, for the songs of the RS1 compatibility pack.
    Only `BIsSubscribedApp` reads it. AppIDs set by hand are added to the copy's, not used in their place.
  - `RS_STEAM_LANGUAGE`.
  - `RS_STEAM_ID`: the account whose license has Learn & Play.
- Without Steam's `loginusers.vdf` (Steam uninstalled), `RS_STEAM_ID` is the one account with saves in the data
  folder.

This edition isn't set up through `steam_shim.ini`. The Mac layer looks for that file in two places: in `.rearmed/`
of the folder that holds the app bundle, and beside the binary. Learn & Play's app is in `~/Applications`, so the
first place isn't its game folder. The second is inside the signed bundle.

Without the variables, the Mac layer's defaults apply: the most recent account in `loginusers.vdf`, and the
language and DLC of an appmanifest for the game in Steam's own library, plus 248750. `RS_STEAM_MODE` changes
nothing here.

## How the seam uses it

- `win32_dispatch.c` answers every `steam_api.dll!*` import with `steam32_import(name)`.
- `win32_kernel32.c`'s `LoadLibraryA/W` fail with `ERROR_MOD_NOT_FOUND` when `steam32_dll_blocked(name)` is true.
- `win-x86/build/build_shims.sh` builds `libsteam32.a`, linked with `win32_guestobj.o` and `-lc++`.
- `GetUserDataFolder` hands out a host (POSIX) path, which the kernel32 file shims take as it is.
  `GetAppInstallDir` hands out the guest's path of the game, `C:\Rocksmith2014`.

The Windows port's design: [docs/windows/DESIGN.md](../../../docs/windows/DESIGN.md#steam).
