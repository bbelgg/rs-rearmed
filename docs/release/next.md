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
- **Learn & Play's DLC is downloaded for an account that has only Learn & Play.** The installer read which DLC you own
  from an entry Steam writes when it starts the game, which it can't do with Learn & Play on a Mac. It then said Steam
  hadn't saved the list yet, at each refresh too, and Learn a Song had one song. It now reads the licenses Steam keeps
  as well, which list the Bachsmith packs, the Classic Melody pack and the exercises that come with the game. If yours
  are missing, click **Refresh Game Files** in the new installer. The Mac edition does the same for a game that isn't
  installed in Steam and that Steam hasn't started on this Mac.
