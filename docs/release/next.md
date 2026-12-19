# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use: the bold lead says what is now true, the rest says what it was
like before. Say which edition when it isn't every one. tools/release/bump.py moves these entries into the release
notes and empties this file. -->

**Signing in to a new profile no longer ends the game on a slower PC** (Linux). The first sign-in of a profile just
made keeps the game's audio engine busy for a moment, and on a Steam Deck or an older PC that was long enough for Linux
to end the game, as it ends a real-time thread that runs too long without a pause: the window closed after a short
freeze, with nothing in the log. Now the audio's threads step down from real-time for a few seconds instead, and the log
says so.

**The Steam account chosen by hand takes its number from Steam's userdata folder too.** `RS_STEAM_ID` (Steam account
in the settings) set to the number of `Steam/userdata/<number>` now plays as that account, as the guides say it does;
before, only the long SteamID64 did, and with the short number the game showed no profile.

**Learn & Play runs on Linux** (Linux). The Linux installer now sets up Rocksmith 2014 Learn & Play, the edition Steam
sells for Windows only, on an x86-64 PC: Steam downloads the Windows game, and the installer translates and builds it on
your PC, as the Mac installer does on a Mac. Before, the Linux edition played the Mac game alone, and told Learn &
Play's owners it couldn't be used on Linux.

- **Game: Learn & Play** in the installer's window sets it up and adds **RS Re-ARMed Learn & Play** to the applications
  menu. It needs clang or gcc, about 2 GB for the build, and time for the first build (about 40 minutes with gcc on one
  PC).
- **Settings and switches** has a page of its own for it, with the switches its program reads on Linux, the sound
  system and exclusive mode among them.
- **Adv Display Settings** in the game lists the Linux edition's picture switches, in the same words, without
  anti-aliasing. Its PERFORMANCE OVERLAY is MangoHud.
- **Updates**: a newer AppImage relinks it at its first start, in seconds. Only a release that changes how the game is
  translated needs a new build (Install Again).
- **Mods** are `.so` files in `~/.local/share/rs-rearmed/learn-play/mods/`, built with the same headers; `rc_target()`
  is `win-x86`, as on the Mac.

[Learn & Play on Linux](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/INSTALL.md#learn--play).
