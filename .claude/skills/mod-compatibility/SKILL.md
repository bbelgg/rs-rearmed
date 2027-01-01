---
name: mod-compatibility
description: Check a change against the released mods that build on RS Re-ARMed (rearmed-mods, RS Companion, rearmed-songbridge), and write up one that breaks them. Use when a change touches the mod headers, tools/targets names, exports, mod loading, the install folders, mods.json or the Third-party mods pages.
---

# Mod compatibility

What the mods rely on is in [AGENTS.md](../../../AGENTS.md#what-they-hold-us-to). Whatever the result here, a break, a
possible break or a check not made is told to the maintainer
([how](../../../AGENTS.md#tell-the-maintainer)).

## What the installer takes of a mod's release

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

## When a change touches any of that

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
     program offers a mod ([On Linux](../../../AGENTS.md#what-they-hold-us-to)) or to a name, hook point or header that build uses.

   These only read the other repository (build output aside). Change nothing there unless that is the task.
3. **A compile shows that the source still fits, not that the installed libraries still work.** When the change gets
   a game run, make it with the three libraries in the mods folders and read the log for them: `[rc] mod loaded:`
   for each, no `mod not loaded`, and no missing hook point or name in their own lines (`[rsmods]`, `[songbridge]`,
   the companion's log). A Linux run has `rearmed-mods.so` alone to load, from `<home>/mods/`. Without a game run, say
   that the installed libraries were not run.

## A change that breaks a mod's older versions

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
([design](../../../docs/mac/DESIGN.md#mods)). Later, raise `oldest` for a new break, with its `since`, but never lower it or take it
out: the change stays in later releases.

RS Companion's library has no version text yet. So any `oldest` of it leaves out every version, until one has
`rs-companion-version:` and its version in it. Tell the maintainer so before setting it.
