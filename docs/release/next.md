# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use. Each entry is a list item: a bold first line saying what changed
for the player, then one to three plain sentences. Say which edition when it isn't every one. Causes and how a fix
works go in the edition's docs, not here. tools/release/bump.py moves these entries into the release notes and
empties this file. -->

- **Signing in to a new profile no longer closes the game on a slower PC** (Linux). On a Steam Deck or an older PC,
  the game could freeze for a moment and then close, with nothing in the log. Now it keeps running, and the log says
  what happened.
- **The Steam account setting takes the short account number.** **Steam account** in the settings (`RS_STEAM_ID`)
  now takes the number in `Steam/userdata/<number>`, as the guides say, and the game plays as that account. Before,
  only the long SteamID64 worked, and with the short number the game showed no profile.
- **Learn & Play now downloads your DLC when your account has only Learn & Play.** Before, Learn a Song had one song,
  and at each refresh the installer said Steam hadn't saved your DLC list yet. If any DLC is missing, click **Refresh
  Game Files** in the new installer: it now also finds the Bachsmith packs, the Classic Melody pack and the bundled
  exercises. The Mac edition gets the same fix for a game that Steam hasn't installed or started on this Mac.
