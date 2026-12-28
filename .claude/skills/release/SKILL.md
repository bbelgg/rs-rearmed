---
name: release
description: Make an RS Re-ARMed release (every edition): scope the checks by what changed, run them, bump the version, write the notes and the release commit, package the installer and the Linux files, and publish after the maintainer's go-ahead. Use when asked to release, cut, ship or prepare a version.
---

# Release RS Re-ARMed

The process and its commands are in `docs/release/README.md`; read it first. This skill is the order to do
it in, what to decide yourself, and the one place to stop. Arguments: the new version (`1.13.0`), or nothing,
in which case propose one (a fix release bumps the last number, anything a player can newly do bumps the middle).

Keep it short. The point of this process is that a release takes minutes of attention: run what `scope.py` names
and nothing more, one game run per edition it names, and say what was left unrun instead of running it.

## 1. Preflight (read-only)

- `git status`, `git log --oneline origin/main..HEAD`, `cat VERSION`. On `main`? Anything uncommitted is either
  part of the release (ask if unclear) or stops it.
- `pgrep -x 'Rocksmith2014|rs2014_lp'`: a game run in progress means no builds; do the steps that only read
  and write text, and wait for the rest.
- `tools/release/scope.py`: show its answer. If it lists files with no rule, add the rules now.

## 2. Texts, while the checks run

Start `tools/release/check.py` in the background, then:

- `docs/release/next.md`: compare with `git log v<last>..HEAD`. Every change a player or mod author notices has
  an entry; add the missing ones in the notes' voice (what is now true, then what it was like).
- The Known issues of `README.md` and each edition's `INSTALL.md`: remove what this release fixes, add what it opens.
  The notes have no Known issues section; what this release left untested goes in the commit's "Checked" paragraph.
- `README.md`'s "Mac, Windows and Linux compared" and the Status sections of the editions' `PLAN.md` files, if what
  an edition supports changed. Unreleased entries carry `(not released)`; `bump.py` turns them into `(new in X.Y.Z)`,
  takes them out of the pages a player reads, and lists the other places that say "not released": go through them.

## 3. Checks

- `check.py` must end with no FAIL. Read the log of a failure before anything else; a skip is reported, not fixed.
  Its `owed` lines are Linux's build and run, and arm64 Linux's, which it can't make on a Mac: its `linux` suite
  passing is not them.
- Game runs, only for the editions `scope.py` names under "Game runs": `tools/release/smoke.sh --lp` and
  `--mac`, one after the other, never during a build. They need a current test build of that edition; build it
  (in the background, it takes a while) only if `scope.py` names the edition under "Game builds" and the test
  build is older than the change. Look at the last snapshot yourself.
- Linux, where `scope.py` names it: its build is `make check` in the release's Linux job (`linux.sh`, step 5), and
  its run an unattended run on an x86-64 Linux PC (`docs/linux/TESTING.md`, Unattended runs) in a copy of a set-up
  home, of each game the change reaches. On a PC with a graphics driver also `make -C linux check-gl check-d3d9
  lp-check`, which draw and so are not in `make check`. Without such a PC, say in the commit what was not made.
- arm64 Linux, where `scope.py` names its build or run: the arm64 AppImage's build (`linux.sh aarch64`, step 5) runs its
  `make check`, `mac-check` in it; a build of the game and its run are by hand on arm64 Linux, or under qemu-user with a
  cross compiler (`docs/linux/TESTING.md`, The recompiler); or say in the commit that they were not made.
- If a run can't be made here (no test build, no route command, no game files), don't work around it: ask
  whether the maintainer plays it by hand or the release goes out saying so, and record the answer in the commit.

## 4. The release commit

- `tools/release/bump.py X.Y.Z --dry-run`, then without. Read `build/release/notes-X.Y.Z.md` through once as a
  player would.
- Finish `build/release/commit-X.Y.Z.txt`: the subject `Release X.Y.Z: <what a player gets>`, the "Since"
  paragraph by area with what each edition got, the "Checked" paragraph completed with the game runs made or not.
- Commit everything of the release as that one commit, as the repository's identity with `TZ=UTC`, ending with
  the attribution line the session gives.

## 5. Package and the stop

- `RS_LP_SEED=<the seed> RS_UPDATE_KEY=<the update key> tools/release/package.sh`. The seed's and the key's
  places are the maintainer's; ask if they aren't in the environment or your notes. Never copy either into the
  tree, and never print the key or sign anything but a release's zip and AppImages with it.
- The Linux files: `tools/release/linux.sh` and `tools/release/linux.sh aarch64` (the arm64 beta) on an x86-64 Linux
  PC at the release commit, their `build/release` files copied into this one's (each AppImage and its list,
  `linux.txt` and `linux-aarch64.txt`). The arm64 one is emulated there and takes much longer: start it first, in the
  background. Without such a PC, steps 5 and 6 run on GitHub (below), whose Linux jobs make them.
- Then `RS_UPDATE_KEY=<the update key> tools/release/sign-linux.sh`, where the key is: a signature beside each
  AppImage, without which the AppImages in use can't replace themselves with this release.
- `tools/release/publish.sh X.Y.Z` (no `--yes`): every line must be `ok`.
  That includes `gh acts as` and `git pushes as` the repository's owner: never publish as another account, and
  never fix a NO there by switching `gh`'s active account (other repositories need it); give `GH_TOKEN` instead.
- **Stop and ask.** Show: the version, the commits to be pushed, the notes, the checks made and not made, the
  zip's and the AppImages' sizes and SHA-256. Publishing needs the maintainer's yes in this conversation, for this
  version; an earlier yes or a note saying they usually agree is not one.

## 6. Publish

- `tools/release/publish.sh X.Y.Z --yes`. If it stops, read why; `--resume` continues after a push.
  (Steps 5 and 6 can run on GitHub instead, once the release commit is pushed: the Release workflow,
  `docs/release/README.md`, On GitHub. Both the push and the workflow's start need the same yes.)
- Report the release's URL and the confirmed SHA-256, and what stays open (unrun checks, a run of the published
  installer). Record the same in your notes for the next release.

## Never

- Push, tag or publish without that yes. Push a `backup/*` or `release/*` branch.
- Weaken the network guard or the offline layers to get a check through.
- Put the seed, the update key, game files, logs with game content, home paths or machine names into the tree or a commit.
