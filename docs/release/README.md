# Making a release

One release covers every edition. It has one version, one tag, one installer for the Mac game and Learn & Play, and
the Linux edition's AppImages: x86-64 from 1.23.0, and arm64, a beta, from 1.24.0. The steps that are the same every
time are scripts in `tools/release`. What has to be built, tested and run is decided by what changed since the last
release, not by habit. With Claude Code, `/release` walks through all of it and stops before anything is sent.

## Between releases

Keep [next.md](next.md) up to date as work lands, so a release doesn't have to reconstruct it. Each change a player or
a mod's author will notice gets an entry, written in the same piece of work as the change. The file becomes the notes'
"What's new".

The notes have no "Known issues". Those are in the Known issues of [README.md](../../README.md#known-issues) and of
each edition's INSTALL.md ([Mac](../mac/INSTALL.md#known-issues), [Learn & Play](../windows/INSTALL.md#known-issues),
[Linux](../linux/INSTALL.md#known-issues)). Edit them when an issue opens or closes.

Some changes mean that a player of Learn & Play on Linux has to build the game again: a change to its translator, hook
tables, runtime headers or list of built-in fixes. Say so in the change's entry. The player's relink refuses the old
build, and the start says so in a window.

A change that breaks the versions of a mod players have needs that mod's oldest working version set, so the game starts
without the older ones and says so ([AGENTS.md](../../AGENTS.md#a-change-that-breaks-a-mods-older-versions)).

In each edition's `PLAN.md`, and in the Linux plan's log (`docs/linux/LOG.md`), mark an entry that isn't out yet with
`(not released)` or `(after 1.12.0, not released)`. The release turns it into `(new in 1.13.0)`.

The pages a player reads are `README.md`, [EDITIONS.md](../EDITIONS.md) and each edition's README, INSTALL, CAPTURE and
PERFORMANCE, with those in `details/`. There the release takes the mark out, and `Not released yet: ` before a sentence
too. `bump.py` lists every other "not released" in the documentation. Whoever makes the release goes through them.

[install.md](install.md) is the notes' "Install" section.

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
| 6, signatures | `RS_UPDATE_KEY=… tools/release/sign-linux.sh`, where the key is | a signature beside each AppImage |
| 7. Ready? | `tools/release/publish.sh 1.13.0` | every check of the tree, the history, the notes, the zip, the Linux files and the account it would act as; sends nothing |
| 8. Publish | `tools/release/publish.sh 1.13.0 --yes` | the tag, the push, a draft release with the zip, its signature, the Linux files and theirs, the upload compared by download, then published |

Step 4 edits the tree. Everything else the steps write goes to `build/release` (`$RS_RELEASE_OUT`), which git
ignores: logs, `checks.json`, the notes, the commit message draft and the zip. Steps 2, 3 and 6 build or run, so they
refuse to start while a game is running.

### What decides the checks

`scope.py` has one rule per path prefix. The longest prefix that matches a file decides for it:

- the editions a change there reaches;
- whose game it makes stale;
- which suites cover it;
- whether it calls for a game run.

A release of docs and installer changes needs no game build. A change under `win-x86/` needs no Mac run. A change to
the recompiler, the renderer or the tables needs both. What Learn & Play borrows from the Mac edition's folders reaches
both editions: the Steam layer's sources (`shims/steam/src`), the shader warm-up (`tools/play-native/warm-shaders.sh`)
and the scripts' environment (`tools/rs-env.sh`).

A file no rule knows counts as everything, and is listed. So give a new directory its rule in the same change. `--all`
checks a release whole.

The Linux edition is the third. A change under `linux/` reaches it alone. Some Mac sources are compiled into the Linux
program unchanged, so a change to them reaches both editions. `linux/Makefile` lists them: the runtime's hook points,
mid points, files and mods, the built-in fixes, the input queue, the shell's C half, the renderer's OpenGL backend, Cg,
the Steam layer, the guard's rules and the AES. A change to what Linux takes of Learn & Play reaches Linux too: its
Win32, D3D9, audio and Steam layers, its app and its setup, the 32-bit runtime and the translator.

- **Linux's build** is the AppImage's `make check`, on x86-64 Linux.
- **Linux's run** is an unattended one on x86-64 Linux ([Linux testing](../linux/TESTING.md#unattended-runs)).
- `scope.py` names both under "Linux's build" and "Linux's run". `check.py` runs on the Mac, so it lists them as owed,
  not run, in its output and in `checks.json`.
- The `linux` suite is the edition's Python tests. Off Linux they build nothing.
- The release's Linux job (`linux.sh`) runs `make check` in its container. So does the Tests workflow's Linux job, for
  the last commit of each push ([Linux testing](../linux/TESTING.md#on-github)).
- A Linux run on the release's code is made on a Linux PC, or the release says it wasn't.
- **arm64 Linux.** What calls for Linux's build and run calls for arm64 Linux's too, all but the x86-64 loader. Files
  only the arm64 build uses call for arm64's alone: the Mac game's program there and the 64-bit runtime in it
  ([Linux ARM64](../linux/ARM64.md)). `scope.py` lists them under "arm64 Linux build" and "arm64 Linux run", and
  `check.py` says they are owed. `linux.sh aarch64` runs its `make check`, with `mac-check` in it. A build of the game
  and the run are made by hand.
- The test of the release tools (`test_release.py`) holds the rules to `linux/Makefile` and the two makefiles it
  includes. It fails if they name a file of another edition whose rule doesn't call for Linux's build, or arm64's for
  what they name only for arm64.

Say what the release left unrun, in the commit's "Checked for the release" paragraph.

### Game runs

- **Learn & Play** uses the game's own input script ([Windows testing](../windows/TESTING.md#unattended-runs)). It
  needs a test build and a test user folder.
- **Linux** is an unattended run on an x86-64 Linux PC: the program's own `--keys` script, in a copy of a set-up home
  ([Linux testing](../linux/TESTING.md#unattended-runs)). `smoke.sh` has no `--linux` yet.
- **The Mac edition** has no input script of its own, so its run takes a route command from you
  ([Mac testing](../mac/TESTING.md#game-runs)). Without one, play it by hand to the highway and say so in the commit.

The run passes when the game reached the highway and stayed up. The last snapshot shows it. The Mac's route command,
`tools/perf/run.py --route-only`, fails when the game has ended or left the highway by the end of its wait. Learn &
Play's run does the same.

### The installer of a release

The installer downloads the source of its own version's tag. So the published installer can only be run after step 8.
To try it before, start it with `RS_SOURCE_URL` set to an archive of the release commit
(`git archive --format=tar.gz --prefix=rs-rearmed-1.13.0/ HEAD`), in a test home
([Mac testing](../mac/TESTING.md#installer-tests)). This is an extra, for a release that changes the installer.

### The Linux edition's files

The Linux edition is an AppImage with none of the game in it. It is built in a container of Ubuntu 22.04
(`linux/install/container-build.sh`), with that system's C library, glibc 2.35. So it runs there and on every newer
system.

- `tools/release/linux.sh` builds it, puts it in `build/release` and writes `linux.txt`: each file's size and SHA-256.
- **FFmpeg's source goes with it.** Both AppImages carry FFmpeg, in `libRSBink.so` (the games' videos), and the LGPL
  asks for its source where they are offered. So `linux.sh` puts FFmpeg's release (`ffmpeg-7.1.2.tar.xz`) and the two
  patches (`ffmpeg-bink2.patch`, `ffmpeg-bink2-exact.patch`) in `build/release` and in `linux.txt`, and `publish.sh`
  uploads them with the AppImage. They are the same for arm64. The rest of what the library is built from is the
  repository at the release's tag.
- **Nothing of Wine's goes in.** A developer's AppImage can carry Wine's C runtime for Learn & Play, to compare with
  this project's own ([its page](../../win-x86/crt/wine/README.md)). `linux.sh` refuses such a one, as the LGPL would
  ask for Wine's source beside it.
- It needs x86-64 Linux with podman or docker. A release made on the Mac gets these files from the Release workflow's
  Linux job ([On GitHub](#on-github)), or from a Linux PC at the release commit, copied into `build/release`.
- `publish.sh` refuses a release without them, or with files other than the ones `linux.txt` lists.
- `tools/release/sign-linux.sh` signs each AppImage with the update key ([The update signature](#the-update-signature)).
  It runs where the key is, not where the AppImages are built.

- **The Android button (beta).** `ANDROID_PARTS=DIR` beside the seed puts the Android app's ready-made parts in, and the
  installer then can build the games for a phone. Make them at the release commit, on a PC with Android's SDK and NDK
  ([From the installer](../../android/README.md#from-the-installer)). Without it the AppImage is as before, with no
  button. The Release workflow doesn't make them yet.

The arm64 AppImage is a beta. It sets up both games.

- **Build**: `tools/release/linux.sh aarch64`, with the same seed. It refuses an AppImage without the Mac game's part.
  `MAC_GAME=0` makes one without it, on purpose. It lists the files in `linux-aarch64.txt`.
- **Where**: on an arm64 Linux PC it runs natively. On an x86-64 PC it is emulated, which needs qemu-user registered
  for arm64 (Fedora: `qemu-user-static`). There it took 18.5 minutes on a 6-core PC, once the container's image was
  made (2026-12-21). Making the image the first time takes some hours.
- **On GitHub**: the Release workflow builds it on an arm64 runner.
- **Publish**: `publish.sh` refuses a release without both AppImages. The release page labels this one
  "(arm64, beta)". When it stops being a beta, change `rel_linux_label` in `tools/release/lib.sh`.
- **Updates**: the installer in an AppImage takes the new one for its own kind of PC. On the release page, each player
  picks the file for theirs.

### The update signature

An installed installer replaces itself with a newer release's installer only when that release's zip carries the
maintainer's signature. An AppImage does the same, with its own signature.

- `package.sh` signs the zip with the private key that `RS_UPDATE_KEY` names (`tools/release/sign.swift`, Ed25519). It
  writes `RS.Re-ARMed.Installer.app.zip.sig`.
- `publish.sh` uploads the signature beside the zip, and checks both by download.
- `sign-linux.sh` signs each AppImage with the same key, as `RS_Re-ARMed-<version>-<arch>.AppImage.sig`. It signs only
  the files the Linux lists name, and only with the key the installers trust. `publish.sh` uploads and checks these too.
- The public half is `updatePublicKey` in the Mac installer's source, and `UPDATE_KEY` in `linux/install/rs_install.py`.
  A test holds the two together.
- A file the installer downloads is not marked as a download, so macOS asks nothing when the new one opens. The
  signature is the only check.
- `tools/installer/test_update.sh` runs the whole update on made-up releases, with a key of its own. To watch the window
  update before a release is public, see [Mac testing](../mac/TESTING.md#installer-tests).

A release without the `.sig`, or signed with another key, is still a release. The installers in use still say it is out,
but can't update themselves to it: they offer its download page instead. `publish.sh` stops for the zip's `.sig`. For
an AppImage without one it only says so, and it stops for a wrong one. So a lost key costs every user one download by
hand. To replace it:

1. Make a new key: `swift tools/release/sign.swift keygen FILE`.
2. Put its public half in `updatePublicKey` and `UPDATE_KEY`.
3. Say in the notes that this release is fetched from the page.

If someone else may have the key, replace it at once, the same way. Installers already out still trust the old key
for whatever GitHub serves them as this project's newest release.

### If publishing stops half way

`publish.sh` creates the release as a draft. It publishes it only when the uploaded zip downloads with the SHA-256
that `package.sh` wrote, and the uploaded signature verifies on it. If it stops after the push,
`publish.sh 1.13.0 --yes --resume` goes on from the tag that is there. A zip rebuilt later has another checksum:
publish the one that was checked.

`publish.sh` acts as the account that owns the repository (`origin`'s owner), never as whichever account `gh` has
active. On a Mac signed in to several GitHub accounts, it takes the owner's token from `gh` when `GH_TOKEN` is not
set. It stops unless both `gh` and git's credential for github.com answer as the owner. On GitHub, the workflow's own
token makes the release.

### On GitHub

Steps 6 to 8 can also run on GitHub, by the same scripts: the **Release** workflow (`.github/workflows/release.yml`).
Start it from Actions → Release → Run workflow, or with
`gh workflow run release.yml -f version=1.13.0 -f publish=true`.

Steps 1 to 5 stay where the games are. Make the release commit as above and push it to `main` first. That push is a
remote change to ask about like any other. The workflow then:

1. checks that the head of `main` is that commit;
2. writes the notes (`bump.py --notes --next-from HEAD^`, since the release commit has emptied `next.md`);
3. builds the Linux files on Linux runners (`linux.sh`, and `linux.sh aarch64` on an arm64 runner), without the key;
4. builds and signs the installer, and signs the AppImages (`sign-linux.sh`), in the one job that has the key;
5. runs `publish.sh`.

With **Publish** off, it stops where step 7 does and sends nothing. It keeps the files it would have published for a
week, to try first: the run's artifacts `installer` (the zip, its signature and the AppImages', `package.txt` and the
notes), `linux` and `linux-aarch64` (each AppImage and its list). Try its installer with `RS_SOURCE_URL` ([The installer
of a release](#the-installer-of-a-release)). That can be GitHub's archive of the release commit,
`https://github.com/bbelgg/rs-rearmed/archive/<commit>.tar.gz`. A run with Publish on builds them again from the same
commit. The **Resume** option passes `--resume`.

Only the maintainers can run it, and only from `main`:

- GitHub starts a workflow by hand only for an account with write access to the repository.
- The workflow's first job refuses anyone but the names in it, and any branch but `main`. A new maintainer is added
  there.
- The update key is the secret `RS_UPDATE_KEY` of the environment `release`. That environment gives its secrets only
  to `main`, and holds the job until one of its reviewers approves it. A workflow changed on another branch, or by a
  pull request, never sees the key.

The environment is set up once, in Settings → Environments → `release`:

- the two maintainers as required reviewers;
- deployment branches limited to `main`;
- the secret: the one line of the key's file. `gh secret set RS_UPDATE_KEY --env release < "$RS_UPDATE_KEY"` prints
  nothing of it.

Whoever can change the workflow on `main` and approve the job can use the key. So those people are the same as the ones
who may hold it.

The seed is too large for a secret. The workflow's Mac and Linux jobs take it out of the newest published release's
installer, after checking that zip's signature with `updatePublicKey` (on Linux with OpenSSL). So a release with a new
seed or a new update key is made by hand.

The zip is built on GitHub's Mac, with the SDK of the macOS the workflow names. That SDK decides the installer's look
([Mac testing](../mac/TESTING.md#installer-tests)). So the zip and its SHA-256 come from that run. The run's summary
shows `package.txt`. No check or game run is made there: the release commit still says what the release was checked
with.

The suites also run on GitHub apart from any release. The **Tests** workflow (`.github/workflows/tests.yml`) runs
`check.py --all` on every push and pull request ([Mac testing](../mac/TESTING.md#on-github)). It runs no game: step 3
is still the release's.

## Rules that hold

- Ask the maintainer before step 8 ([AGENTS.md](../../AGENTS.md)). It is the only step that changes anything remote.
  Starting the Release workflow with Publish on is step 8 too.
- The seed is never in git. `package.sh` and `linux.sh` take it from `RS_LP_SEED`, and refuse to build a release's
  installer or AppImage without it ([Shipping the seed](../../win-x86/unpack/README.md#shipping-the-seed)). The
  Release workflow's jobs take it from the newest release's installer, once its signature is checked.
- The update key is never in git either, nor in a log or a message. `package.sh` and `sign-linux.sh` take its path from
  `RS_UPDATE_KEY`. Both refuse to go on without it, or with a key other than the one the installers trust
  ([The update signature](#the-update-signature)). Only a release's zip and its AppImages are signed with it. Its one
  copy outside the maintainer's Mac is the `release` environment's secret ([On GitHub](#on-github)).
- What gets pushed is `main` as it should read: one commit per piece of work, the repository's identity, UTC, and no
  home paths or machine names. `publish.sh` checks the last three, and lists the commits for the first.
