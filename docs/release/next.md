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
- **Up to four players on one screen, a beta** (every edition; on by default). Multiplayer's Play a Song and Nonstop
  Play have a third and a fourth player, each with a highway, an input, a tone and a note detection of their own. Save
  a profile for each player, then open MULTIPLAYER: it now opens the options at once, where Player 2's profile and each
  player's input are rows (with no saved profile free for Player 2, or more than 16 saved, the game's profile screen
  comes first, as before), and CONTINUE leads to a second page with players 3 and 4, who play when they have a profile
  there. Every player chooses from the same inputs, by name, as Direct Connect or as a microphone ("Mic: NAME"), and one
  another player has is passed over; have one player at most on a microphone, and everyone on headphones, as it hears the
  other guitars and the speakers. What they choose is kept for the next time, and they are heard only in Multiplayer. SWAP CABLE ASSIGNMENT is
  lit only with players 1 and 2 both on a Real Tone Cable, and two connected. The song's page has a choice of
  arrangement for each, the tuner and the results come twice, and the mixer has their volumes. Highways side by side
  keep the strings level and show the frets being played close up; for a big jump the view widens to show both
  positions, then closes in again (**Highways side by side** in Settings and switches has Normal for the game's own
  view). What they change in their profiles is written to them, in the app's copy of the saves. Before, the game was
  for two. **To turn it off**, set **Players** to **2 (off)** in the installer's **Settings and switches…** and start
  the game again: MULTIPLAYER is then the game's own for two. The first start after the update, and after a change of
  Players, takes some seconds longer, as the menus are made again. **rearmed-mods 0.22.0 and earlier don't know the new
  menus**: with Players on, their Custom Tunings and Default Tones do nothing on the Mac and Linux, and in Learn & Play
  they take the pages of players 3 and 4 away. That needs a rearmed-mods release after 0.22.0; until you have it, use
  those two mods with Players at 2 (off). If the new Multiplayer menus can't be made, the game starts with its own
  two-player menus. The beta is off, too, with Menu additions or Two players on any input off. It has been played with
  guitars and Real Tone Cables, but not by many people yet, so please report what goes wrong. Known: Nonstop Play
  passes over players 3 and 4's favourites and its tuning filter for them; what a player changes in a profile chosen
  after another one in the same run isn't kept; and in Learn & Play a third or fourth player whose colour-blind setting
  is neither Player 1's nor Player 2's has Player 1's colours. Thanks to CaludeZ33, who contributed to this feature.
- **With Lower guitar latency on, two players' inputs no longer disturb each other** (Mac and Linux editions; off by
  default). The guitar's input queues shared what the setting keeps track of, so when one player's input stopped or ran
  late the other's could lose a moment of sound. Each input now has its own.
- **For a mod's author: seven more hook points** (`cables_can_swap`, `mp_options_select`, `mp_main_select`,
  `mp_main_back`, `input_list`, `play_detect_input`, `detect_for_input`; Learn & Play has `mp_options_select`,
  `mp_main_select` and `mp_main_back` of them),
  and in Learn & Play `rc_call_name` reaches a `custom` function whose prototype names the register of each argument,
  which needed `rc_call_name_regs` before. The 162 hook points of a third and a fourth player are part of
  the beta and may change. For a mod: `rs_players_guitar_for` (found with `dlsym`) is 2 or 3 while a third or fourth player's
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
- **Play Song works on PCs with an older processor** (Linux). On Ubuntu 22.04 and Linux Mint 21 the game could be slow
  and Play Song did nothing. This was mostly on processors made before 2013 (Intel) or 2015 (AMD).
- **The installer shows RS Re-ARMed's icon on KDE Plasma** (Linux). Its title bar and taskbar could show the Wayland
  logo instead.
- **Learn & Play no longer closes at start in Exclusive Fullscreen** (Learn & Play). It closed when the saved resolution
  was no longer in the game's list, for example after you lowered the render scale. Now it uses your screen's size.
- **Learn & Play runs on Linux** (Linux). In the installer, set **Game** to **Learn & Play** and click **Install**.
  Steam downloads the game and the installer builds it on your PC, which takes about 40 minutes on a 6-core PC. You
  need clang or gcc, and 2 GB free for the build.
  [How to set it up](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/INSTALL.md#learn--play).
- **Learn & Play's menus open faster** (Learn & Play). Going back to the main menu and opening Learn a Song take less
  time with a large song library.
- **Learn & Play runs on arm64 Linux, as a beta** (Linux). On a Raspberry Pi 5 or another arm64 PC, download the
  `aarch64` AppImage. Setup takes about 4 hours on a Pi 5, and the game plays best there at a lower resolution. The Mac
  game isn't offered on arm64 yet.
  [How to set it up](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/INSTALL.md#arm64-beta).
