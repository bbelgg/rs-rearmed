# AGENTS.md

Guidance for coding agents (and people) working in this repository. The player-facing overview is
[README.md](README.md); the contribution rules are [CONTRIBUTING.md](CONTRIBUTING.md).

## Three editions, one project

RS Re-ARMed builds a native arm64 Mac app from either of two games, and runs both on Linux:

| | Mac | Windows (Learn & Play) | Linux |
|---|---|---|---|
| Game | Steam macOS Rocksmith 2014 Remastered, x86-64 | Learn & Play, 32-bit Windows (Windows-only on Steam) | the Mac game, its x86-64 code run as it is (translated on arm64); and Learn & Play, translated on the player's PC (from 1.24.0) |
| Runs on | an Apple Silicon Mac | an Apple Silicon Mac | an x86-64 PC with Linux (glibc 2.35 and up); an arm64 one as a beta (from 1.24.0) |
| Status | released (see `VERSION`) | released (see `VERSION`) | released from 1.23.0 (see `VERSION`; [its status](docs/linux/PLAN.md#status)) |
| Code | `shims/`, `tools/ws7`, `tools/play-native`, root `CMakeLists.txt` | `win-x86/` (on top of the shared pieces) | `linux/`, with its own `Makefile` (on top of the shared pieces) |
| Docs | [docs/mac](docs/mac/README.md) | [docs/windows](docs/windows/README.md) | [docs/linux](docs/linux/README.md) |
| Installs as | `RS Re-ARMed.app` | `RS Re-ARMed Learn & Play.app` | `RS_Re-ARMed-<version>-x86_64.AppImage`, or `-aarch64.AppImage` on arm64, copied into the home's `app/`, with an applications menu entry |
| On iPhone and iPad | `ios/` (experimental, not released; built by its owner for their own device) | `ios/`, the same one | not applicable: `ios/` builds the other two editions' arm64 code |

On x86-64 the Linux edition translates nothing of the Mac game: its x86-64 code runs as it is, under a loader
(`linux/src`) and a Darwin layer (`linux/darwin`, with what it does about each of the game's imports in
`linux/darwin-imports.tsv`), in an SDL 3 window drawn with OpenGL through EGL, packaged as an AppImage built on Ubuntu
22.04. Its program compiles the recompiler's runtime but not the recompiler: the hook points, mid points, the files a
mod serves and the mod loader are the Mac edition's. It runs the Mac game, so it keeps to the Mac edition's names,
switches, folders and messages, as the Mac and Learn & Play editions keep to each other's. Its programs build, and their
C tests run, on Linux alone (x86-64 or arm64); its Python tests run anywhere. Learn & Play on Linux (new in 1.24.0) is
the exception: the setup translates the Windows game with the recompiler and builds it on the player's PC (`linux/lp`,
`linux/install/rs_lp.py`, `lp_build_linux.py`). So is arm64 Linux (a beta, new in 1.24.0), where the Mac game is
translated on the player's PC too (`linux/mac`, `linux/src/translated.c`, `linux/install/rs_mac.py`,
`mac_build_linux.py`).

iPhone and iPad have no edition of their own: `ios/` builds the Mac and Learn & Play editions for them, each
edition's translation and runtime and the shared renderer compiled for iOS, in one app shell (experimental, not
released; each owner builds it for their own device from their own copy of the game, [ios/README.md](ios/README.md)).
A change to either of those editions reaches that app too; what the app does differently (the network guard below,
no mods) is in its README.

Android has none either (`android/`, a beta, not released): the Linux edition's code, an app for Learn & Play and one
for the Mac game, built with the NDK on the owner's PC for their own device ([android/README.md](android/README.md)).
What the shared code needs for it is an `#ifdef __ANDROID__`. A change to Linux's Learn & Play reaches that app too, and
one to its Mac game's arm64 build the other. They load only mods made for Android, and don't start without the network
guard's filter.

Shared: the recompiler (`tools/ws7/recomp`, 64-bit and 32-bit PE front ends,
[docs/recompiler](docs/recompiler/README.md)), whose runtime Linux compiles too; the renderer (`shims/opengl`,
libRSOpenGL with its Metal backend; Learn & Play's D3D9 layer draws through it, and Linux has its OpenGL path); the
shader corpus tools (`tools/metal`, the Mac and Learn & Play's); CoreAudio (`shims/coreaudio`; Linux takes its guitar
input, `rs_audio_input.c`); the videos' library over FFmpeg (`shims/bink`: the Mac game's on the Mac, and both
games' on Linux); the offline Steam behaviour (`shims/steam/src`, which Learn & Play's Steam face and Linux compile);
the mod loader and its ABI (`tools/ws7/recomp/runtime/rc_mods.c`, `rc_mod.h`); the built-in fixes the games do the
same way (`tools/ws7/recomp/overrides/mods/mods_shared.c`, `framerate.c`; Linux compiles every built-in fix of the
Mac's); how the games' JSON is read natively (`overrides/mods/json_values.h`, Learn & Play's and Linux's); the
installer app (`tools/installer`, the Mac and Learn & Play's; Linux has `linux/install`); the iPhone and iPad app
(`ios/`: one app shell and one build and deploy for either game, the Mac and Learn & Play's); the game-file copy
(`tools/play-native/gamefiles.py`, all three) and the per-game tables (`tools/targets`, all three).

The network guard is the same rule in three forms: the Mac edition loads `tools/ws8/netguard` into the game on
every launch; Learn & Play has no host socket to guard (no `socket`, `connect` or name lookup is linked into
it), and its Win32 seam refuses the same things at the game's own calls (`win-x86/shims/win32_net.c`). A mod is
native code and could make a socket, so Learn & Play loads mods only with the same guard in the process
(`win-x86/app/lp_main.c`). Linux links the guard into its program (`tools/ws8/netguard/netguard_linux.c`, with the
same rules, `netguard_rules.h`), so it is in force for the game and for every mod, with no library to load; its
system-call filter (`rs_netguard_filter`) keeps the process and every program it starts to unix and netlink
sockets (no sandbox: a service outside it, asked over such a socket, can still go online; [Linux
design](docs/linux/DESIGN.md#online-services)), and mods load only when that filter is in force. On iPhone and iPad the
Mac edition's guard is narrower: iOS can't insert a library, so the runtime binds the game image's imports of the
guard's names to its decisions (`ios/mac/rc_ios_bind.c`), and native code linked into the app is checked for those
imports at build time instead (`ios/check.sh`); the app loads no mods.

**The aim is to keep the editions as consistent as possible.** A player should get the same
features, switches, folders, messages and behaviour from any of them, and a developer should find the same
structure in each part of the code and docs. So every change has to consider the other editions.

### For every change

1. **Ask whether it applies to the other editions.** A fix, feature, switch, mod, installer step,
   diagnostic or doc change made for one edition almost always has a counterpart in the others. What touches the
   Mac game (its fixes, names, hook points, files, Steam, its settings) reaches Linux too.
2. **Prefer one shared implementation.** If more than one edition needs it, put it in shared code (or make the
   existing Mac piece usable from `win-x86/` or `linux/`) rather than writing it twice. The Windows and Linux ports
   reuse the Mac port's working pieces wherever they can; carry names, fixes, hooks and mods across by matching
   functions, not by reimplementing them.
3. **Do them all in the same piece of work when you can.** If another edition can't get it now (different
   game code, not yet reachable, needs a run on the other game or on Linux), say so in the commit message and
   record it as open work in that edition's `PLAN.md`.
4. **Changing shared code changes every edition that uses it.** Build and run the tests of each
   (see [Testing](#testing); `tools/release/scope.py` says which a file reaches), and keep the Mac edition's released
   behaviour unchanged unless the change is meant for it too.
5. **Keep the names in step.** Environment variables, folder layout under
   `~/Library/Application Support/RS Re-ARMed/` (on Linux `~/.local/share/rs-rearmed/`, laid out the same), log
   names, installer wording and key bindings should match between the editions. Where one has to differ (e.g. `LP_`
   build variables), keep the shape parallel and document each.
6. **Update the comparison.** If a change alters what one edition supports, update the
   "Mac, Windows and Linux compared" table in [README.md](README.md) and the `Status` section of the editions'
   `PLAN.md` files.
7. **Ask whether it breaks a mod players have installed.** No test here fails when it does. If the change touches
   anything in [What they hold us to](#what-they-hold-us-to), check it
   ([how](#when-a-change-touches-any-of-that)). If it breaks one, tell the maintainer and
   [write it up](#a-change-that-breaks-a-mods-older-versions).

### Docs mirror each other

`docs/mac`, `docs/windows` and `docs/linux` have the same set of files: README, INSTALL, CAPTURE, DESIGN,
PERFORMANCE, PLAN and TESTING. Mac also has METAL. Linux also has ARM64 (the arm64 findings) and LOG (its plan's
dated log). INSTALL, PERFORMANCE and PLAN are short pages for players. Each one's full text is the page of the same
name in the edition's `details/` folder. The short pages share one set of headings across the editions, and so do
the details pages, wherever the topics match, so they can be read side by side. When you add or change a section in
one, add or adjust the matching section in the others, even if it only says "not yet" or "not applicable". A fact
goes once on the details page; the short page says what the player does and links there. Keep an anchor that
other files link to, and update the links when a section moves. Recompiler material goes in `docs/recompiler`, not
in an edition's docs. What a release needs (the notes' entries, the known issues, the steps) goes in
`docs/release`, once for all.

### Writing for players

Pages players read (README.md, each edition's README and INSTALL, the short PLAN and PERFORMANCE pages,
`docs/release/next.md`, the Known issues) and text in the installer and settings are for someone who wants to
install and play.

- Start with what the player needs to do or know. Causes, internals and edge cases go on a details page
  (DESIGN.md, TESTING.md, an edition's `details/` pages), linked.
- Short sentences in everyday words. Most are under 25 words.
- Say each thing once. Don't restate the heading or repeat a point in other words.
- No function names, file names or explanations of how a fix works, unless the player types, picks or sees them.
- No hedging, padding or sales tone.
- Numbers only when they help a player decide: how long a build takes, how much space it needs.
- A release-note entry: a bold first line saying what changed for the player, then one to three plain sentences.
  Bullets only for a large feature, and only a few.
- Installer and settings text: short labels ("Automatic", "HDMI 0 (disconnected)"), and one or two plain sentences
  for a description.

Developer pages (DESIGN, TESTING, `docs/recompiler`, the READMEs beside the code) keep their full detail, with the
same short sentences, and each thing said once. This file is the exception: it is for agents and stays detailed.

Before player-facing text is committed, someone who didn't write it reads it as a player in a hurry would: another
person, or an agent that didn't write it. They flag anything long, vague, repeated or technical.

## Rules that hold for all

- **No game content in the repository.** No game files, extracted or decrypted binaries, generated C,
  build output, or logs and dumps with game content. Anything from the game, or from Microsoft's DLLs, is
  read from the user's install at build time ([CONTRIBUTING.md](CONTRIBUTING.md)).
- **Offline.** The game must never contact Ubisoft, Steam or anything else. Keep the network guard (and
  Learn & Play's `win32_net.c`), the offline Steam layer and the online stub in force; never run with switches that weaken them
  (`RS_NETGUARD=log`, `RS_STEAM_KEEP_CREDENTIALS`) unless the maintainer asks, and never print or
  decode stored credentials (`crd`).
- **Users' saves are not written.** Steam profiles are copied in once; the app uses only its own copy.
- **Public repository.** No personal names, emails, home paths, host names, machine-specific volumes or
  session scratch paths in files or commit messages. Commit as the repository's configured identity,
  with `TZ=UTC`.
- **Ask before any push, tag, release or other remote change.**

## Projects that build on this one

Three projects of their own run inside the game as mods. Players have them installed, each is released on its own,
and no test of this repository builds or runs them: a change here can break one with nothing here failing.

| Project | What it is | What it takes from here |
|---|---|---|
| [rearmed-mods](https://github.com/glebb/rearmed-mods) | RSMods' features: `rearmed-mods.dylib`, one file for the Mac and Learn & Play editions, with its settings app, the ToneHost add-on and the Song Stems helper; a Linux build, `rearmed-mods.so`, from 0.22.0 (the settings app in GTK, all but ToneHost and Song Stems, the Mac's for now) | its own copy of the mod headers (its `include/rs-rearmed`); the runtime the executables export; by name, the hook points, offsets, symbols, edits and mid points of `tools/targets`; the overlay and render APIs; on Linux, `rs_picture_grade` and `rs_window_screen`, the Darwin layer's Core Audio calls (`dw_AudioObject…`, `dw_CFStringGetCString`, `dw_CFRelease`) and SDL 3's `SDL_GetModState`, found in the process |
| [RS Companion](https://github.com/glebb/rs-mac-companion) | `librscompanion.dylib`, which follows the song and its tone changes for its app; no Linux build | no header of ours: it declares `rc_mod_abi`, `rc_target`, `rc_slide`, `rc_hook_add_name` and the first 16 registers of `rc_ctx` itself, hooks `frontend_open_file` and `ak_post_event_name`, and reads the game's memory from `rc_slide` (the Mac image at the original game's addresses, Learn & Play's 4 GB guest window) |
| rearmed-songbridge | `songbridge.dylib`: each edition reads the other platform's song archives | builds against a checkout of this repository (its `RS_REARMED`): `rc_mod.h`, `rc_file.h`; its tests compile `runtime/rc_file.c` and read archives with `tools/psarc_extract.py` |

### What they hold us to

- **The mod interface.** The headers a mod includes (`rc.h`, `rc_rt.h`, `rc_call.h`, `rc_hook.h`, `rc_abi.h`,
  `rc_cc.h`, `rc_mod.h`, `rc_mid.h`, `rc_file.h`, `rc_asset.h`, `rc_asset_help.h`, `rc_game.h`, `rc_highway.h`,
  `rc_notes.h`, `rc_play.h`, `rc_player.h`, `rc_chart.h`, `rc_arrangement.h`, `rc_input.h`, `rc_profile.h`,
  `rc_feature.h`, `rc_keys.h`, `rc_button.h`, `rc_settings.h` in `tools/ws7/recomp/runtime`,
  `tools/ws7/recomp/overrides/rc_ov.h`, `shims/include/rs_overlay.h`, `rs_render.h`) and everything the executables export to mods. Adding is safe. Removing
  or renaming something, changing a prototype or a struct's layout (`rc_ctx`, the mid point frame, `rc_file_info`), or
  which libraries the loader takes (`rc_mod_abi`) is a break. The mods players have are binaries built with an earlier
  copy of the headers: what those call has to keep working, not only what compiles today.
- **Names** (`tools/targets/names` and each target's maps). A hook point, offset, symbol, edit or mid point keeps its
  name, its meaning and, for a hook point, its arguments, in both targets. The groups marked as a mod's ("the mods
  library", "a mod's: rearmed-mods") are used by a released library, and so may every hook point be.
- **What a mod sees happen.** A hook sees the Mac's call on either target, the game's files go through `rc_file_*`,
  mods load from `mods/` at startup. A change of route breaks a mod with every header and name intact: when 1.15
  bound the Mac game's file imports to the runtime, RS Companion before 1.9.0 stopped seeing songs.
- **The install.** What their installers and libraries use under `~/Library/Application Support/RS Re-ARMed/`
  (`mods/`, `learn-play/mods/`, `game/`, `game-dir`, `libnetguard.dylib`), the process names `Rocksmith2014` and
  `rs2014_lp`, and `RS_NATIVE_HOME`, `RS_MODS_PATH`, `RS_LOAD_MODS`.
- **On Linux** ([what a mod finds different](docs/linux/DESIGN.md#built-in-fixes-and-mods)), with the same
  headers, names and `rc_ctx` layout as the Mac's: the home is `~/.local/share/rs-rearmed/`
  (`$XDG_DATA_HOME/rs-rearmed`; `RS_NATIVE_HOME` wins), with `mods/` and `game/` in it; a mod is a `.so` file in
  `<home>/mods/` (`RS_MODS_PATH`, `RS_LOAD_MODS` as on the Mac); the process is `rs-rearmed`; `rc_slide` is 0 for
  the whole run, as the image is at its own addresses; there is no `game-dir` file and no `libnetguard.dylib`, as the
  guard is linked into the program; a mid point's hook is added in the mod's constructor, as the mid points are
  written once the mods have loaded and one added later is refused (`rc_mids_fix` in `rc_mid.c`); the system-call
  filter allows no socket but a unix or netlink one, in the game and in any program a mod starts: IP is refused,
  loopback too, which the Mac's guard allows; mods load only when that filter is in force; and `rs_picture_grade`
  and `rs_window_screen` (`linux/src/rsl.h`) are the Linux program's own exports, which rearmed-mods' Sunlight and
  Start On Secondary Monitor use; rearmed-mods also finds the Darwin layer's Core Audio calls by their names
  (`dw_AudioObjectGetPropertyData`, `…GetPropertyDataSize`, `…SetPropertyData`, `…HasProperty`,
  `dw_CFStringGetCString`, `dw_CFRelease`: exported because the program links with `-rdynamic`) for Override Input
  Volume, and SDL 3's `SDL_GetModState` for the Control and Shift keys; and with PulseAudio and ALSA (exclusive mode
  too) an input's buffer passes `si_io` on the output's thread, not the input's, as the layer hands the input over as
  the output asks (rearmed-mods' Pitch Shifter hooks it). A change to any of these is a change to what rearmed-mods'
  Linux build rests on; `make -C linux check` holds the program to the names it looks up and is linked to
  (`linux/test/mod_names.list`).
- **Learn & Play on Linux** (new in 1.24.0; [what a mod finds](docs/linux/DESIGN.md#built-in-fixes-and-mods)), with the
  headers, names and `rc_ctx` layout of the Mac's Learn & Play: the home is `<home>/learn-play/`; a mod is a `.so` file
  in `<home>/learn-play/mods/` (`RS_MODS_PATH`, `RS_LOAD_MODS`), loaded only with the system-call filter in force; the
  process is `rs2014_lp`; `rc_target()` is `win-x86` and `rc_slide` the base of the 4 GB guest window, as on the Mac;
  the game runs in the folder `learn-play/game-dir` names (`LP_GAME_DIR` wins; else `learn-play/game/`), where a mod
  keeps its settings; `rs_picture_grade`, `rs_window_screen`, the six `dw_` calls and `SDL_GetModState` are found in
  the process as in the Mac game's program; the render API is `libRSOpenGL.so`'s, with Learn & Play's hashes.
  `make -C linux check` holds it to `linux/lp/test/lp_mod_names.list`.

- **On Android** ([its mods](android/README.md#how-it-differs-from-the-linux-edition)), as on arm64 Linux, but: a mod
  is made with the NDK, and finds the runtime in `libgame.so`, which is linked with `-z global` for it; the overlay
  and render APIs it finds by linking `libRSOpenGL.so` itself; the installer of a mod puts its Android library into
  `android/mods/` of the game's folder on the PC, and `android/deploy.py` takes it from there.

### What the installer takes of a mod's release

The Third-party mods page of the Mac installer (`tools/installer/ThirdPartyMods.swift`) and of the Linux one
(`linux/install/rs_mods.py`) installs, updates and removes the mods listed in `tools/installer/mods.json`: rearmed-mods and
songbridge. Here the dependency runs the other way:
the installer rests on what those projects release, from rearmed-mods 0.23.1 and songbridge 0.5.1.

- **`mod.json` and `mod.json.sig`** in each release, made and signed by the mod's own `release/mod_json.py`:
  `format` 1, `mod`, `version`, and `files`, each with `system`, `machine`, `name`, `needs` (the oldest RS Re-ARMed, by
  game: `mac`, `learn-play`), `size` and `sha256`; a Mac file also `app` and `macos`. A field may be added. One that is
  removed or changes its meaning needs a new `format`, which the installers in use refuse.
- **The key.** Each mod has its own. The public one is in the mod's `release/files.json` and in `mods.json`: keep them
  the same. The private ones are the mods' (a secret of each repository on GitHub), never here. The installers in use
  trust only the key they were built with, so a new key needs a release of this repository.
- **The app**: its name and bundle id as in `mods.json`, and `--install --home DIR`, which exits with 0 when every
  installed game has this version or a newer one, else says why on stderr. On Linux, an AppImage for each `machine`, with
  the same `--install --home DIR` (without GTK); `--menu`, which keeps a copy of it at `app_linux` of `mods.json` in the
  data folder and adds it to the applications menu; and `X-AppImage-Version` in the desktop entry at its root.
- **The library**: its file name, and the version text in it (`version_tag`).

Installers in use can't be changed: whatever changes here has to keep working with both mods' newest releases, and
whatever a mod changes has to keep working with the installers already out.

### When a change touches any of that

1. **Prefer not to break.** Keep the old name, call or file working beside the new one.
   `tools/targets/mod_use.py` (in the `targets` suite) holds the tables and the headers to every name each project's
   newest release uses (`tools/targets/mods/*.use`): a name gone, a game that no longer has one, a hook point's call
   changed. With `--program FILE` it also asks a built program for the functions. After a release of one of them, make
   its file again: `mod_use.py --read NAME VERSION LIBRARY`.
2. **Check each project that has a checkout** (usually beside this one: `../rearmed-mods`, `../rearmed-songbridge`;
   RS Companion's is `rs-mac-companion`). With `RS` set to this checkout:
   - rearmed-mods, from its folder, its sources against this tree's headers (its own build uses its copies, so it
     passes whatever changed here), and `grep -rn NAME src` for a name that changes:

     ```sh
     for c in src/*.c; do clang -arch arm64 -fsyntax-only -Wall -Wno-unused-function -Isrc -Ipitch \
       -I$RS/tools/ws7/recomp/runtime -I$RS/tools/ws7/recomp/overrides -I$RS/shims/include \
       -DREARMED_MODS_VERSION='"check"' "$c"; done
     ```
   - rearmed-songbridge, from its folder: `RS_REARMED=$RS ./build.sh` and `RS_REARMED=$RS ./build.sh --test`.
   - RS Companion: nothing of it builds against this repository, and its tests run against a stand-in for this one.
     Read the change against "RS Re-ARMed's mod interface" in its `native/rscompanion.c` and its
     `docs/when-the-game-updates.md`.

   - rearmed-mods on Linux: its Linux build (`linux/build.sh`), on x86-64 Linux, for a change to what the Linux
     program offers a mod ([On Linux](#what-they-hold-us-to)) or to a name, hook point or header that build uses.

   These only read the other repository (build output aside). Change nothing there unless that is the task.
3. **A compile shows that the source still fits, not that the installed libraries still work.** When the change gets
   a game run, make it with the three libraries in the mods folders and read the log for them: `[rc] mod loaded:`
   for each, no `mod not loaded`, and no missing hook point or name in their own lines (`[rsmods]`, `[songbridge]`,
   the companion's log). A Linux run has `rearmed-mods.so` alone to load, from `<home>/mods/`. Without a game run, say
   that the installed libraries were not run.

### Tell the maintainer

Whenever one of the three breaks, may break, or could not be checked (no checkout, no game run), say so to the
maintainer at the top of the report of the work: which project, which versions, what stops working for a player who has
it, which change does it, and what each side would need. Do this when the break is intended too; the commit message alone
is not telling. A break that isn't the point of the task waits, uncommitted, for the maintainer's word on how to go on.

The maintainer decides whether the break stays. When it does, write it up (next section). The fix on the other side is
that repository's own work, with its own commit and release.

### A change that breaks a mod's older versions

A break that stays is written up in the same commit as the change that makes it, without being asked. One found later, in
a release that is already out, is written up as soon as it is known. The write-up is what makes the game start without the
mod, and what tells the player: without it they get a crash and no reason.

1. **The list.** In the mod's entry of `tools/installer/mods.json` (RS Companion is under `others`), set both:
   - `oldest`: the first version of the mod that works. When none is out yet, the version the mod's project will release
     with the fix; ask the maintainer for it, don't guess.
   - `since`: the RS Re-ARMed release the change is in. For a change not out yet, the next release.
2. **The programs' copy.** Run `tools/installer/mods_known.py`, which makes `rc_mods_known.inc`. Then run the `mods`,
   `hooks` and `linux` suites.
3. **The release note.** An entry in `docs/release/next.md`: the mod, the version that works, and what the player does.
   For example: "**Re-ARMed Mods needs version X.Y.Z or later.** The game starts without an older one. The installer
   offers the update."
4. **The known issue.** While no version that works is out, a line in the Known issues of `README.md` and of each
   affected edition's `INSTALL.md`. Take it out when one is released.
5. **The commit message** names the mod, the versions that stop working and why.
6. **The order of the releases.** The mod's fixed version comes out before ours, with `needs` in its `mod.json` if it
   doesn't work with the older RS Re-ARMed. Until it is out, the installers can only offer to remove the mod.

The game then leaves older versions out and says so, and the installers offer the update or the removal
([design](docs/mac/DESIGN.md#mods)). Later, raise `oldest` for a new break, with its `since`, but never lower it or take it
out: the change stays in later releases.

RS Companion's library has no version text yet. So any `oldest` of it leaves out every version, until one has
`rs-companion-version:` and its version in it. Tell the maintainer so before setting it.

## Code and commits

- Follow the style of the surrounding code: comment density, naming, idiom. C for the runtime and shims,
  Python for the tooling, Swift for the installer app, shell for the build and install scripts.
- On a branch or in a pull request, one change per commit. The subject starts with the area, then says what is
  now true, e.g.
  `Installer: each edition keeps the Steam account that owns it`, `Win-x86: …`, `Recompiler (32-bit): …`,
  `Docs: …`, `Shell: …`, `Metal: …`, `Audio: …`, `Linux: …`, `Installer (Linux): …`. The body says why, and
  notes what the other editions got or still need.
- `main` stays clean: larger work goes on a branch or pull request and lands as a squash merge, one commit per
  piece of work, with the same kind of subject and a body that sums up the whole of it. What a branch needed on
  the way (merges from other branches, work in progress, fix-ups, review fixes) stays out of `main`'s history.
  Unrelated pieces land as separate commits. Before any push, check the unpushed history reads this way.

## Releasing

One release covers every edition: the installer for the Mac and Learn & Play, and the Linux edition's two AppImages,
x86-64 and arm64 (a beta), built on Linux (`tools/release/linux.sh` and `linux.sh aarch64`, or the Release workflow).
The steps and their scripts (`tools/release`) are in [docs/release/README.md](docs/release/README.md), and Claude
Code's `/release` follows them.

- As work lands: a change a player or a mod's author will notice gets its entry in `docs/release/next.md`, and an
  issue opened or closed changes the Known issues of `README.md` and the edition's `INSTALL.md`, in the same piece of
  work (the release notes carry no Known issues section). An entry in a `PLAN.md`
  that isn't out yet says `(not released)`.
- A release checks what its changes call for (`tools/release/scope.py`), and says what it left unrun. A new
  directory or test suite gets its rule there.
- A release that changed anything of [what the mods of other projects use](#what-they-hold-us-to) is checked against
  them before it is published, and the maintainer hears the result with the rest of what the release checked. A break it
  finds is [written up](#a-change-that-breaks-a-mods-older-versions) before the release, and every `since` set for this
  release has the version it is published as.
- A release's installer and its Linux AppImages are signed with the maintainer's update key (`RS_UPDATE_KEY`), which
  those in use check before they replace themselves with it. Like the seed it is never in the repository; never print
  it, and sign nothing but a release's zip and AppImages with it
  ([docs/release/README.md](docs/release/README.md#the-update-signature)).
- Publishing (`tools/release/publish.sh … --yes`, or the Release workflow with Publish on,
  [docs/release/README.md](docs/release/README.md#on-github)) is the remote change to ask about, every time.

## Building

- Mac: [docs/mac/INSTALL.md](docs/mac/INSTALL.md#build-by-hand) (CMake and Ninja from the build's venv,
  no Homebrew), or the installer (`tools/installer`, `tools/play-native/install.sh`).
- Learn & Play: `tools/play-native/learn-play.sh`, or by hand per [win-x86/README.md](win-x86/README.md).
  Translating the game takes 15-25 minutes; run long builds in the background.
- Linux, on Linux alone (x86-64 or arm64): [docs/linux/INSTALL.md](docs/linux/details/INSTALL.md#build-by-hand). `make
  -C linux all` builds the program into `build/linux`, with the library of Learn & Play's videos (the Mac game's is the
  game's own), and `make -C linux gl` the renderer's and Cg's libraries; `linux/install/container-build.sh`
  (`container-build.sh aarch64` for arm64) builds the AppImage in a container of Ubuntu 22.04, and
  `linux/install/build-from-git.sh` does the whole of it from git. None of these builds has anything of a game in it. On
  x86-64 the Mac game is not translated: its code runs as it is. Learn & Play, and the Mac game on arm64, are translated
  and compiled on the player's PC by the installer's setup (`linux/install/rs_lp.py`, `rs_mac.py`).
- iPhone and iPad (the Mac and Learn & Play editions): `ios/build_mac.sh` and `ios/build_lp.sh` (`device` or
  `simulator`), then `ios/deploy_mac.sh` and `ios/deploy_lp.sh` to put the app, the game files and the saves on it,
  per [ios/README.md](ios/README.md).
- Android, on x86-64 Linux: `android/build_lp.py` or `android/build_mac.py`, then `android/deploy.py`
  ([android/README.md](android/README.md#build)).
- Build output goes under `build/` or `$RS_BUILD_DIR`, never into the tree.
- Don't build while a game run is in progress.

## Testing

- Mac: [docs/mac/TESTING.md](docs/mac/TESTING.md). Mostly `ctest --test-dir build --output-on-failure`,
  plus the Steam layer and netguard checks listed there.
- Learn & Play: [docs/windows/TESTING.md](docs/windows/TESTING.md). The installer unit tests
  (`python3 -m unittest discover -s win-x86/install -p 'test_*.py'`), the shim `make … test` targets,
  the D3D9 host test, and the recompiler's 32-bit difftest.
- Linux: [docs/linux/TESTING.md](docs/linux/TESTING.md). On x86-64 Linux `make -C linux check` (the Darwin layer, the
  calls into the game, the patches, the network guard, Steam, the initializers with the image) and `make -C linux
  check-gl` (the renderer and Cg); anywhere, `python3 -m unittest discover -s linux/install` and the
  `linux/test_*.py` tests (`ctest -R '^linux\.'` on a Mac, where what needs Linux skips); and an unattended game run.
  On GitHub, the Tests workflow's Linux job builds and tests it ([On GitHub](docs/linux/TESTING.md#on-github)).
- iPhone and iPad: `ios/check.sh` builds the Mac and Learn & Play editions' apps for the device and the simulator
  without game files, and checks their native code for network imports; the rest needs the simulator or a device
  ([Mac testing](docs/mac/TESTING.md#iphone-and-ipad)).
- Android: `android/check.sh` (without game files; it needs Android's SDK and NDK, and skips without them),
  `make -C linux check-gles` on Linux, and with the game on a device `android/test/smoke.sh`
  ([android/README.md](android/README.md#check)).
- Shared: `python3 tools/targets/check.py`, `tools/play-native/test_gamefiles.py`, the `opengl.*` tests.
- Any edition: `tools/release/check.py` runs the suites a change calls for (`tools/release/scope.py` says which,
  `--all` runs every one). It builds, so not during a game run. It runs on the Mac, so it names Linux's build and
  run as owed: make them on x86-64 Linux (the Tests workflow's Linux job makes the build of each push's last commit),
  or say they weren't.
- Other projects' mods: none of the suites above builds or runs them. A change to what they use gets the checks of
  [Projects that build on this one](#projects-that-build-on-this-one).
- Tests that need game files skip when the files aren't there; say so when reporting results.
- On GitHub: the Tests workflow (`.github/workflows/tests.yml`) runs on every push and pull request, with no game file:
  `tools/release/check.py --all` on GitHub's Mac (check `Mac`), and where the commit has the Linux edition its build and
  tests (check `Linux`; `Linux (arm64)` for the arm64 AppImage) ([docs/mac/TESTING.md](docs/mac/TESTING.md#on-github)).
  It runs no game, and GitHub's Mac has no OpenGL: a test that draws with it gets the CTest label `needs-opengl`, which
  that run leaves out.
- Before treating something as a port bug, check that the original game doesn't do the same (under
  Rosetta for Mac, on Windows for Learn & Play; for Linux, the Mac edition or the original under Rosetta).
- When you drive the game's UI (scripted input or computer use), write down how you got through each
  screen in the edition's `TESTING.md`, so the next run doesn't have to rediscover it.
