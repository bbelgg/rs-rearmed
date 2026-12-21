# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use: the bold lead says what is now true, the rest says what it was
like before. Say which edition when it isn't every one. tools/release/bump.py moves these entries into the release
notes and empties this file. -->

- **Two inputs of the same name can both be used** (Mac and Learn & Play editions): with two identical interfaces
  the later one is listed as "NAME 2" (its channels "NAME 2 channel 1", ...). Before, the game found the first by
  the name whichever was chosen. A Real Tone Cable keeps its name. Not on Linux yet, where two such devices are
  still one to the game.
- **A Real Tone Cable is offered as Real Tone Cable alone** (Mac and Linux editions): the device list of Microphone
  and Direct Connect (Path/Input's AVAILABLE INPUTS, and the players' INPUT in Multiplayer) no longer lists a cable,
  and a cable saved as Player 2's Direct Connect or microphone input is no longer taken for it (the log says the
  profile's input was passed over). Before, a cable there was a choice the game then asked to change to Real Tone
  Cable mode, or ran in a mode that doesn't run one.
- **The first calibration of two players at once sets their levels.** Until the game's calibration has run once, the
  inputs stay at their own level, and a calibration is known by a run of level changes on one input. Two players
  calibrated together have their inputs stepped in turn, which broke every run, so their levels stayed as they were,
  the calibration kept asking for more and never finished. Each input now has its own run. Found with players 3 and 4
  on Learn & Play's test input, and run so in both; the same in every edition.
- **Learn & Play: an input or output has its sound after a stream with a smaller buffer on the same device.** The
  audio layer's unit took the most frames it handles from the device's buffer as it was before the stream set its
  own, so the guitar input opened after the game's other way of reading an input (waveIn) had used the device was
  refused every buffer and stayed silent. Found by the edition's audio tests on a Mac with an interface.
- **Three and four players on one screen, an experiment** (Mac and Learn & Play editions; off by default). **Players** in Settings
  and switches, 2, 3 or 4, adds a third and a fourth player to Multiplayer's Play a Song and Nonstop Play, each with a
  highway, an input, a tone and a note detection of their own. MULTIPLAYER opens the options, where Player 2's
  profile is a row, and a second page has Player 3 and 4's profiles and inputs, which are kept for the next time. The
  song's page has a choice of arrangement for each, the tuner and the results come twice, and the mixer has their
  volumes. Highways side by side keep the strings level and show the frets being played close up. For a big jump
  the view widens to show both positions with little change in the shape of the notes, then closes in again.
  **Highways side by side** in Settings and switches has Normal for the game's own view of each. What they change in their profiles (the rows, the volumes, the calibration) is written to them, in the
  app's copy of the saves, when the game saves its two players; a profile chosen for a player who had another one
  earlier in the same run is written from the next start on. With two Real Tone Cables and more than two playing, the
  game's warning that it doesn't know which cable is used doesn't come. Players 1 and 2's INPUT there offers a Real
  Tone Cable as Real Tone Cable alone, not again as Direct Connect (in the Mac edition). Not yet played with guitars. In Learn & Play a
  third or fourth player whose colour-blind setting is neither Player 1's nor Player 2's has Player 1's colours. The Linux edition has the setting and the Mac's code, built
  and checked there with no song run. With Players at its default nothing of it runs. Before, the game was for two.
- **For a mod's author: seven more hook points** (`cables_can_swap`, `mp_options_select`, `mp_main_select`,
  `mp_main_back`, `input_list`, `play_detect_input`, `detect_for_input`; Learn & Play has `mp_options_select`,
  `mp_main_select` and `mp_main_back` of them),
  and in Learn & Play `rc_call_name` reaches a `custom` function whose prototype names the register of each argument,
  which needed `rc_call_name_regs` before. The 162 hook points of a third and a fourth player are not released and
  may change. For a mod: `rs_players_guitar_for` (found with `dlsym`) is 2 or 3 while a third or fourth player's
  guitar is made, else -1, as on the Mac the game's code then sees Player 2; `rs_players_colour_for` is 2 or 3 while
  the Mac's colour getters answer a third or fourth player's question as Player 1's or Player 2's, else -1, for a mod
  whose colours differ by player.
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
