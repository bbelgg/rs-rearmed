# Making a release

One release covers every edition: one version, one tag, one installer for the Mac game and Learn & Play, and the
Linux edition's AppImages (x86-64 from 1.23.0; arm64, a beta, from 1.24.0). The steps that are the same
every time are scripts in `tools/release`, and what has to be built, tested and run is decided by what changed since
the last release, not by habit. With Claude Code, `/release` walks through all of it and stops before anything is
sent.

## Between releases

[next.md](next.md) is kept up to date as work lands, so a release doesn't have to reconstruct it: an entry for each
change a player or a mod's author will notice, written in the same piece of work as the change. It becomes the notes'
"What's new". The notes carry no "Known issues": those are in the Known issues of [README.md](../../README.md#known-issues)
and of each edition's INSTALL.md ([Mac](../mac/INSTALL.md#known-issues),
[Learn & Play](../windows/INSTALL.md#known-issues), [Linux](../linux/INSTALL.md#known-issues)), edited when an issue
opens or closes. A change that has Learn & Play on Linux built again (its translator, hook tables, runtime headers or
list of built-in fixes) says so in its entry: the player's relink refuses it, and the start says so in a window.

In each edition's `PLAN.md`, and in the Linux plan's log (`docs/linux/LOG.md`), mark an entry that isn't out yet with
`(not released)` or `(after 1.12.0, not released)`; the release turns it into `(new in 1.13.0)`. In the pages a player
reads (`README.md`, [EDITIONS.md](../EDITIONS.md), each edition's README, INSTALL, CAPTURE and PERFORMANCE) the release
takes the mark out, and `Not released yet: ` before a sentence too. `bump.py` lists every other "not released" in the
documentation, for whoever makes the release to go through. [install.md](install.md) is the notes' "Install" section.

## The steps

| Step | Command | What it does |
|---|---|---|
| 1. What to check | `tools/release/scope.py` | maps the files changed since the last tag to editions, game builds, suites and game runs |
| 2. Suites | `tools/release/check.py` | runs those suites, several at a time; a line each and `checks.json`, with Linux's build and run as owed where step 1 names them |
| 3. Game runs | `tools/release/smoke.sh --mac`, `--lp`; on x86-64 Linux an unattended run | one run to the note highway, for the editions step 1 names |
| 4. The edits | `tools/release/bump.py 1.13.0` | `VERSION`, the issue template, the "not released" marks, `next.md` emptied; the notes and a commit message draft |
| 5. The commit | by hand | `Release 1.13.0: …`, finished from the draft |
| 6. The installer | `RS_LP_SEED=… RS_UPDATE_KEY=… tools/release/package.sh` | the installer with the seed, zipped, with its SHA-256 and its signature |
| 6, Linux | `RS_LP_SEED=… tools/release/linux.sh`, on x86-64 Linux | the Linux edition's AppImage, built in a container of Ubuntu 22.04, and its SHA-256 |
| 6, arm64 Linux | `RS_LP_SEED=… tools/release/linux.sh aarch64`, on Linux | the arm64 AppImage (a beta), built the same way for arm64, and its SHA-256 |
| 7. Ready? | `tools/release/publish.sh 1.13.0` | every check of the tree, the history, the notes, the zip, the Linux files and the account it would act as; sends nothing |
| 8. Publish | `tools/release/publish.sh 1.13.0 --yes` | the tag, the push, a draft release with the zip, its signature and the Linux files, the upload compared by download, then published |

Step 4 edits the tree. Everything else the steps write (logs, `checks.json`, the notes, the commit message draft,
the zip) goes to `build/release` (`$RS_RELEASE_OUT`), which git ignores. Steps 2, 3 and 6 build or run, so they
refuse to start while a game is running.

### What decides the checks

`scope.py` has one rule per path prefix, and the longest prefix that matches a file decides for it: the editions
a change there reaches, whose game it makes stale, which suites cover it and whether a game run is called for. A
release of docs and installer changes needs no game build; a change under `win-x86/` needs no Mac run; a change to
the recompiler, the renderer or the tables needs both. What Learn & Play borrows from the Mac edition's folders
reaches both editions too: the Steam layer's sources (`shims/steam/src`), the shader warm-up
(`tools/play-native/warm-shaders.sh`) and the scripts' environment (`tools/rs-env.sh`). A file no rule knows
counts as everything and is listed, so give a new directory its rule in the same change. `--all` is there for a
release you want checked whole.

The Linux edition is the third: a change under `linux/` reaches it alone, and so do the Mac's sources its program
compiles as they are (`linux/Makefile`: the runtime's hook points, mid points, files and mods, the built-in fixes, the
input queue, the shell's C half, the renderer's OpenGL backend, Cg, the Steam layer, the guard's rules, the AES), which
reach it beside the Mac edition. So does what it takes of Learn & Play: its Win32, D3D9, audio and Steam layers, its
app and its setup, the 32-bit runtime and the translator. Its build is the AppImage's `make check` and its run an unattended one ([Linux
testing](../linux/TESTING.md#unattended-runs)), both on x86-64 Linux: `scope.py` names them under "Linux's build" and
"Linux's run", and `check.py`, which runs on the Mac, says they are owed rather than run, in its output and in
`checks.json`. Its `linux` suite is the edition's Python tests, which build nothing off Linux. The release's Linux job
(`linux.sh`) runs `make check` in its container, and so does the Tests workflow's Linux job for the last commit of each
push ([Linux testing](../linux/TESTING.md#on-github)); a Linux run on the release's code is made on a Linux PC, or the
release says it wasn't. What calls for Linux's build and run calls for arm64 Linux's too, all but the x86-64
loader; files only the arm64 build uses (the Mac game's program there and the 64-bit runtime in it:
[Linux ARM64](../linux/ARM64.md)) call for arm64's alone. `scope.py` lists them under "arm64 Linux
build" and "arm64 Linux run", and `check.py` says they are owed. `linux.sh aarch64` runs its `make check`, `mac-check`
in it; a build of the game and the run are made by hand. The test of the release tools holds the rules to
`linux/Makefile` and the two it includes: a file of the other editions it names without a rule that calls for Linux's build (or arm64's, for
what it names only for arm64) fails it.

What a release leaves unrun is said, not hidden: in the commit's "Checked for the release" paragraph.

### Game runs

Learn & Play's run uses the game's own input script ([Windows testing](../windows/TESTING.md#unattended-runs)) and
needs a test build and a test user folder. Linux's is an unattended run on an x86-64 Linux PC, the program's own
`--keys` script in a copy of a set-up home ([Linux testing](../linux/TESTING.md#unattended-runs)); `smoke.sh` has no
`--linux` yet. The Mac edition has no input script of its own, so its run takes a route
command from you ([Mac testing](../mac/TESTING.md#game-runs)); without one, play it by hand to the highway and
say so in the commit. Either way the pass line is "the game reached the highway and stayed up" (the Mac's route
command, `tools/perf/run.py --route-only`, fails when the game has ended or left the highway by the end of its
wait, as Learn & Play's run does), and the last snapshot is what shows it.

### The installer of a release

The installer downloads the source of its own version's tag, so the published installer can only be run after
step 8. To try it before, start it with `RS_SOURCE_URL` set to an archive of the release commit
(`git archive --format=tar.gz --prefix=rs-rearmed-1.13.0/ HEAD`), in a test home
([Mac testing](../mac/TESTING.md#installer-tests)). This is an extra, for a release that changes the installer.

### The Linux edition's files

The Linux edition is an AppImage with none of the game in it, built in a container of Ubuntu 22.04
(`linux/install/container-build.sh`): built with that system's C library, glibc 2.35, it runs there and on every
newer system. `tools/release/linux.sh` builds it, puts it in `build/release` and writes `linux.txt`, its size and
SHA-256. It carries no FFmpeg, so no source goes beside it: it plays the videos with the game's own Bink library, from
the player's copy of the game. It needs x86-64 Linux with podman or docker, so a release made on the Mac gets these
files from the Release workflow's Linux job ([On GitHub](#on-github)), or from a Linux PC at the release commit,
copied into `build/release`. `publish.sh` refuses a release without them, or with files other than the ones
`linux.txt` lists. The AppImage is not signed and doesn't update itself: a player downloads the new one.

The arm64 AppImage is a beta. It sets up both games:

- **Build**: `tools/release/linux.sh aarch64`, with the same seed. It refuses an AppImage without the Mac game's part;
  `MAC_GAME=0` makes one without it, on purpose. It lists the files in `linux-aarch64.txt`.
- **Where**: on an arm64 Linux PC it runs natively. On an x86-64 PC it is emulated, which needs qemu-user registered
  for arm64 (Fedora: `qemu-user-static`). There it took 18.5 minutes on a 6-core PC once the container's image was
  made (2026-12-21); making the image the first time takes some hours.
- **On GitHub**: the Release workflow builds it on an arm64 runner.
- **Publish**: `publish.sh` refuses a release without both AppImages. The release page labels this one
  "(arm64, beta)"; when it stops being a beta, change `rel_linux_label` in `tools/release/lib.sh`.
- **Updates**: the installer's update notice links the release page, and each player picks the file for their PC.

### The update signature

An installed installer replaces itself with a newer release's only when that release's zip carries the
maintainer's signature: `package.sh` signs the zip with the private key `RS_UPDATE_KEY` names
(`tools/release/sign.swift`, Ed25519) and writes `RS.Re-ARMed.Installer.app.zip.sig`, and `publish.sh` uploads it
beside the zip and checks both by download. The public half is `updatePublicKey` in the installer's source. A file
the installer downloads is not marked as a download, so macOS asks nothing when the new one opens: the signature
is the check there is. `tools/installer/test_update.sh` runs the whole update on made-up releases with a key of
its own; to see the window do it before a release is public, see
[Mac testing](../mac/TESTING.md#installer-tests).

A release without the `.sig`, or signed with another key, is still a release: the installers in use say so and
open its page. So a lost key costs every user one download by hand: make a new one
(`swift tools/release/sign.swift keygen FILE`), put its public half in `updatePublicKey`, and say in the notes
that this release is fetched from the page. A key someone else may have is replaced the same way, at once; the
installers already out keep trusting the old one, for what GitHub serves them as this project's newest release.

### If publishing stops half way

`publish.sh` creates the release as a draft and publishes it only when the uploaded zip downloads with the
SHA-256 `package.sh` wrote and the uploaded signature verifies on it. If it stops after the push, `publish.sh 1.13.0 --yes --resume` goes on from the tag
that is there. A zip rebuilt later has another checksum: publish the one that was checked.

`publish.sh` acts as the account that owns the repository (`origin`'s owner), never as whichever account `gh` has
active: on a Mac signed in to several GitHub accounts it takes the owner's token from `gh` when `GH_TOKEN` is not
set, and it stops unless both `gh` and git's credential for github.com answer as the owner. On GitHub the
workflow's own token makes the release.

### On GitHub

Steps 6 to 8 can also be run on GitHub, by the same scripts: the **Release** workflow
(`.github/workflows/release.yml`, Actions → Release → Run workflow, or
`gh workflow run release.yml -f version=1.13.0 -f publish=true`). Steps 1 to 5 stay where the games are: the
release commit is made as above and pushed to `main` first, which is a push to ask about like any other. The
workflow then checks that the head of `main` is that commit, writes the notes
(`bump.py --notes --next-from HEAD^`, since the release commit has emptied `next.md`), builds and signs the
installer, builds the Linux files on Linux runners (`linux.sh`, and `linux.sh aarch64` on an arm64 runner) and runs
`publish.sh`. With **Publish** off it stops at step 7 and sends nothing. It keeps the files for a week, to try first:
the run's artifacts `installer` (the zip, its signature, `package.txt` and the notes), `linux` and `linux-aarch64`
(each AppImage and its list). Its installer is tried with `RS_SOURCE_URL`
([The installer of a release](#the-installer-of-a-release)), which can be GitHub's archive of the release commit,
`https://github.com/bbelgg/rs-rearmed/archive/<commit>.tar.gz`. A run with Publish on builds them again from the same
commit. **Resume** is `--resume`.

Only the maintainers can run it, and only from `main`:

- GitHub starts a workflow by hand only for an account with write access to the repository.
- The workflow's first job refuses anyone but the names in it (a new maintainer is added there), and any branch
  but `main`.
- The update key is the secret `RS_UPDATE_KEY` of the environment `release`, which gives its secrets only to
  `main` and holds the job until one of its reviewers approves it. A workflow changed on another branch, or by a
  pull request, never sees the key.

The environment is set up once (Settings → Environments → `release`): the two maintainers as required
reviewers, deployment branches limited to `main`, and the secret, which is the one line of the key's file
(`gh secret set RS_UPDATE_KEY --env release < "$RS_UPDATE_KEY"` prints nothing of it). Whoever can change the
workflow on `main` and approve the job can use the key, so that is the same people as the ones who may hold it.

The seed is too large for a secret. The workflow's Mac and Linux jobs take it out of the newest published release's
installer, after checking that zip's signature with `updatePublicKey` (on Linux with OpenSSL); so a release with a new seed or a new update key is made by
hand. The zip is built on GitHub's Mac, with the SDK of the macOS the workflow names, which decides the installer's
look ([Mac testing](../mac/TESTING.md#installer-tests)), so its SHA-256 is that run's (the run's summary shows
`package.txt`), and no check or game run is made there: what the release was checked with is still the release
commit's to say.

The suites run on GitHub too, apart from any release: the **Tests** workflow (`.github/workflows/tests.yml`) runs
`check.py --all` on every push and pull request ([Mac testing](../mac/TESTING.md#on-github)). It runs no game:
step 3 is still the release's.

## Rules that hold

- Ask the maintainer before step 8 ([AGENTS.md](../../AGENTS.md)): it is the only step that changes anything remote.
  Starting the Release workflow with Publish on is step 8 too.
- The seed is never in git; `package.sh` and `linux.sh` take it from `RS_LP_SEED` and refuse to build a release's
  installer or AppImage without it ([Shipping the seed](../../win-x86/unpack/README.md#shipping-the-seed)). The
  Release workflow's jobs take it from the newest release's installer, its signature checked.
- The update key is never in git either, nor in a log or a message: `package.sh` takes its path from
  `RS_UPDATE_KEY` and refuses to go on without it, or with a key other than the one the installer trusts
  ([The update signature](#the-update-signature)). Only a release's zip is signed with it. Its one copy outside
  the maintainer's Mac is the `release` environment's secret ([On GitHub](#on-github)).
- What gets pushed is `main` as it should read: one commit per piece of work, the repository's identity, UTC, and
  no home paths or machine names. `publish.sh` checks the last three and lists the commits for the first.
