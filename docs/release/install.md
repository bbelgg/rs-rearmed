# The release notes' Install section

<!-- The same in every release. tools/release/bump.py fills in {version}. -->

This release has an installer for the Mac and AppImages for Linux. None of them contains any of the game. Each sets the
game up on your computer from your own Steam copy. The result can't be shared, so never download a ready-made game from
anywhere.

### Mac: the Mac game or Learn & Play

You need an Apple Silicon Mac with macOS 12 or later, and Steam with Rocksmith 2014 Remastered (the Mac game) or
Rocksmith 2014 Learn & Play on your account. Apple's command line tools are the only other requirement, and the
installer starts their installation if they are missing.

1. Download `RS.Re-ARMed.Installer.app.zip` below, unzip it and open **RS Re-ARMed Installer**.
2. The installer is not notarized by Apple, so the first time macOS refuses to open it. Open **System Settings →
   Privacy & Security** and click **Open Anyway** next to the RS Re-ARMed Installer message.
3. Choose your game (Rocksmith 2014 for Mac, or Learn & Play) and click **Build & Install**. Whenever it needs you, a
   box above the log says what to do. It takes about 15 minutes for the Mac game, plus a few for Preparing shaders, and
   about 25 for Learn & Play, plus the download.
4. When it's done, start the game from the window the installer shows. Later, start it from `~/Applications`,
   Launchpad or Spotlight.

**Updating:** open the installer you have. If it offers **Update Now**, take it; otherwise download this one. Then click
**Build & Install**. Your saves are kept. If you use RS Companion or another tool that patches the game, install it
again afterwards.

### Linux

You need:

- an x86-64 PC with a Linux desktop: Ubuntu 22.04 or newer, or another distribution as recent (glibc 2.35);
- Steam for Linux, signed in with an account that owns Rocksmith 2014 Edition - Remastered or Learn & Play;
- Python 3, `openssl`, and GTK 3 for Python. Most desktops have them.

The game doesn't have to be installed in Steam.

1. Download `RS_Re-ARMed-{version}-x86_64.AppImage` below.
2. Make it executable: in the file manager, open its Properties and allow it to run as a program, or run
   `chmod +x RS_Re-ARMed-{version}-x86_64.AppImage`.
3. Open it. Leave **Game** at **Rocksmith 2014 for Mac** and **Mac game folder** empty, then click **Install**. Steam
   downloads the Mac game (6.4 GB) and your DLC. Whenever the setup needs you, a box above the log says what to do.
4. When it's done, click **Play**. Later, start **RS Re-ARMed** from the applications menu.

To set up Learn & Play instead, install clang or gcc first, then set **Game** to **Learn & Play** in step 3. The first
build takes about 40 minutes:
[Learn & Play on Linux](https://github.com/bbelgg/rs-rearmed/blob/v{version}/docs/linux/INSTALL.md#learn--play).

**arm64 PCs (beta).** Download `RS_Re-ARMed-{version}-aarch64.AppImage` instead. It builds either game on your PC, so
install clang or gcc first. On an M1 MacBook Air the Mac game takes about 20 minutes to build. On a Raspberry Pi 5,
Learn & Play's setup takes about 4 hours, and the Mac game hasn't been tried. Steam needs extra steps there:
[read this first](https://github.com/bbelgg/rs-rearmed/blob/v{version}/docs/linux/INSTALL.md#arm64-beta).

**Updating:** download the new AppImage, make it executable and open it once. Your saves and game files are kept. If a
message says the game has to be built again, click **Install Again** in the installer.

See the install guides for [the Mac game](https://github.com/bbelgg/rs-rearmed/blob/v{version}/docs/mac/INSTALL.md),
[Learn & Play](https://github.com/bbelgg/rs-rearmed/blob/v{version}/docs/windows/INSTALL.md) and
[Linux](https://github.com/bbelgg/rs-rearmed/blob/v{version}/docs/linux/INSTALL.md), and the
[README](https://github.com/bbelgg/rs-rearmed/blob/v{version}/README.md) for features and known issues.

Not affiliated with or endorsed by Ubisoft. Rocksmith is a trademark of Ubisoft.
