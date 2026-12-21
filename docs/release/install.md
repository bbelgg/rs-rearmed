# The release notes' Install section

<!-- The same in every release. tools/release/bump.py fills in {version}. -->

This release has the installer for the Mac and the AppImage for Linux. Neither contains game code or assets. On a Mac,
the installer downloads the v{version} source and builds the game from your own Steam copy. On Linux, the AppImage
sets the game up from your own Steam copy. What they make can't be shared, so never download a built game from
anywhere.

### Mac: the Mac game or Learn & Play

You need:

- An Apple Silicon Mac with macOS 12 or later.
- Steam, with Rocksmith 2014 Remastered (the Mac game) or Rocksmith 2014 Learn & Play on your account.
- Apple's command line tools. If they are missing, the installer starts their installation.

1. Download `RS.Re-ARMed.Installer.app.zip` below, unzip it and open **RS Re-ARMed Installer**.
2. The first time, macOS refuses to open it, as Apple hasn't notarized it. Open **System Settings → Privacy &
   Security** and click **Open Anyway** next to the RS Re-ARMed Installer message.
3. Choose your game (Rocksmith 2014 for Mac, or Learn & Play) and click **Build & Install**. Whenever it needs you, a
   box above the log says what to do. It takes about 15 minutes for the Mac game on an M2, plus a few minutes for
   **Preparing shaders**. Learn & Play takes about 25. Downloading the game adds to that.
4. When it's done, start the game from the window the installer shows. Later, start it from `~/Applications`,
   Launchpad or Spotlight.

**Updating from an earlier version:** if your installer offers **Update Now** when you open it, take that. Otherwise
download this one and open it. Then click **Build & Install**. Your saves are kept.

- **Settings and switches…** needs the game installed by this version. A game installed by 1.11.0 to 1.16.0 obeys
  only the switches of the seven built-in mods it knew, and none of the others.
- If you patched the game for another tool, such as RS Companion, install that again afterwards.
- An earlier version may have left `static.psarc.rearmed` in your Steam game folder. You can delete it.

### Linux: the Mac game

You need:

- An x86-64 PC with Linux and a desktop, with glibc 2.35 or newer (Ubuntu 22.04 or any newer system).
- Python 3 and `openssl`.
- OpenGL through EGL: Mesa's, or NVIDIA's own driver.
- Steam for Linux, signed in with an account that owns Rocksmith 2014 Edition - Remastered. The game doesn't have to
  be installed in Steam.

Learn & Play can't be used on Linux.

1. Download `RS_Re-ARMed-{version}-x86_64.AppImage` below.
2. Make it executable: in the file manager, open its Properties and allow it to run as a program. Or run
   `chmod +x RS_Re-ARMed-{version}-x86_64.AppImage` in a terminal.
3. Open it from the file manager. The first time, it opens **RS Re-ARMed Installer**: leave **Mac game folder** empty
   and click **Install**. Steam downloads the Mac edition of the game (6.4 GB) and your DLC. Whenever the setup needs
   you, a box above the log says what to do.
4. When it's done, click **Play**. Later, start **RS Re-ARMed** from the applications menu.

**Updating:** the installer's window says when a newer release is out, with a link to its page. Download the new
AppImage, make it executable and open it once: it opens the installer's window. From then on, the applications menu
starts the new version. Your saves and game files are kept.

More: the install guides for [the Mac game](https://github.com/bbelgg/rs-rearmed/blob/v{version}/docs/mac/INSTALL.md),
[Learn & Play](https://github.com/bbelgg/rs-rearmed/blob/v{version}/docs/windows/INSTALL.md) and
[Linux](https://github.com/bbelgg/rs-rearmed/blob/v{version}/docs/linux/INSTALL.md), and the
[README](https://github.com/bbelgg/rs-rearmed/blob/v{version}/README.md) for features and known issues.

Not affiliated with or endorsed by Ubisoft. Rocksmith is a trademark of Ubisoft.
