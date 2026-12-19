# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use: the bold lead says what is now true, the rest says what it was
like before. Say which edition when it isn't every one. tools/release/bump.py moves these entries into the release
notes and empties this file. -->

**Learn & Play starts with Exclusive Fullscreen at a lower render scale** (Learn & Play). With Windowed Mode set to
Exclusive Fullscreen and a resolution the game no longer offers (one chosen before the render scale, `RS_METAL_SCALE`,
was turned down, or on a larger screen), the game on the Mac ended a moment after its window opened. Now it takes the
screen's size at the render scale, as if chosen in Visual Settings. Learn & Play on Linux, new in this release, does
the same from the start.

**Signing in to a new profile no longer ends the game on a slower PC** (Linux). The first sign-in of a profile just
made keeps the game's audio engine busy for a moment, and on a Steam Deck or an older PC that was long enough for Linux
to end the game, as it ends a real-time thread that runs too long without a pause: the window closed after a short
freeze, with nothing in the log. Now the audio's threads step down from real-time for a few seconds instead, and the log
says so.

**The Steam account chosen by hand takes its number from Steam's userdata folder too.** `RS_STEAM_ID` (Steam account
in the settings) set to the number of `Steam/userdata/<number>` now plays as that account, as the guides say it does;
before, only the long SteamID64 did, and with the short number the game showed no profile.

**The installer's window has RS Re-ARMed's icon on KDE Plasma** (Linux). Before the Mac game was set up, or with
Learn & Play's alone, its title bar showed the Wayland logo: Plasma takes that icon only from an applications entry of
the window's name. The window now writes a hidden one, in no menu, when there is none. The entries name the icon by its
file, so Plasma's taskbar shows it also when an earlier AppImage was opened in the same login.

**Learn & Play runs on Linux** (Linux). The Linux installer now sets up Rocksmith 2014 Learn & Play, the Windows-only
edition: Steam downloads it, and the installer builds it on your PC. Before, the Linux edition played the Mac game
alone.

- Choose **Game: Learn & Play** in the installer. It needs clang or gcc, about 2 GB free for the build, and time for
  the first build (about 40 minutes on a 6-core PC with gcc). It adds **RS Re-ARMed Learn & Play** to the applications
  menu.
- It has its own **Settings and switches** page, with the sound system and exclusive mode.
- **Adv Display Settings** has the Linux edition's picture rows, without anti-aliasing.
- After an update it relinks itself at its first start, in seconds. A release that needs it built again says so here.
- Mods are `.so` files in `~/.local/share/rs-rearmed/learn-play/mods/`; `rc_target()` is `win-x86`, as on the Mac.

[Learn & Play on Linux](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/INSTALL.md#learn--play).
