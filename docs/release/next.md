# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use. Each entry is a list item: a bold first line saying what changed
for the player, then one to three plain sentences. Say which edition when it isn't every one. Causes and how a fix
works go in the edition's docs, not here. tools/release/bump.py moves these entries into the release notes and
empties this file. -->

- **Up to four players on one screen, a beta** (every edition, on by default). Play a Song and Nonstop Play in
  Multiplayer now take a third and a fourth player, each with their own highway, input, tone and results. Save a profile
  for each player first, then choose the profiles and inputs under MULTIPLAYER.
  - Each player's **INPUT** lists every input by name, for Direct Connect and again as a microphone ("Mic: NAME"). It
    skips an input another player has. Use one microphone at most and headphones for everyone: a microphone also hears
    the other guitars and the speakers.
  - To turn it off, set **Players** to **2 (off)** in the installer's **Settings and switches…** and start the game
    again.
  - If you use rearmed-mods, update it to 0.23.0. Some mods in 0.22.0 and older don't work with this on.
  - Few people have tried it yet, so please report what goes wrong. Thanks to CaludeZ33, who contributed to it.

  [How it works](https://github.com/bbelgg/rs-rearmed/blob/main/docs/mac/INSTALL.md#three-and-four-players).
- **Learn & Play runs on Linux** (Linux). Install clang or gcc, set **Game** to **Learn & Play** in the installer and
  click **Install**. Steam downloads the game and the installer builds it on your PC. The build takes about 40 minutes
  on a 6-core PC.
  [How to set it up](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/INSTALL.md#learn--play).
- **Both games run on arm64 Linux, as a beta** (Linux). Download the `aarch64` AppImage and choose your game: the
  installer builds it on your PC.
  - The Mac game plays on an M1 MacBook Air, where the build takes about 20 minutes. It hasn't been tried on a
    Raspberry Pi.
  - Learn & Play plays on the M1 and on a Raspberry Pi 5. On the Pi the setup takes about 4 hours, and the game needs a
    lower resolution.

  [How to set it up](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/INSTALL.md#arm64-beta).
- **Learn & Play has to be built again this time** (Learn & Play). On the Mac, click **Build & Install** as usual and
  allow about 25 minutes. On Linux, if you set up Learn & Play, or the Mac game on arm64, with a test build, click
  **Install Again**. Your saves are kept.
- **Your DLC is found when you own only Learn & Play** (Learn & Play). The installer could say that Steam hadn't saved
  the list of your DLC yet, and Learn a Song had one song. If songs are missing, click **Refresh Game Files** in the new
  installer. The Mac game's DLC is now found this way too, when the game isn't installed in Steam.
- **Play Song works on PCs with an older processor** (Linux). On Ubuntu 22.04 and Linux Mint 21 the game could be slow
  and Play Song did nothing. This was mostly on processors made before 2013 (Intel) or 2015 (AMD).
- **Learn & Play no longer closes at start in Exclusive Fullscreen** (Learn & Play). It closed when the saved resolution
  was no longer in the game's list, for example after you lowered the render scale. Now it uses your screen's size.
- **Learn & Play's menus open faster** (Learn & Play). With about 2,000 songs on one Linux PC, Learn a Song and Lessons
  open in about 0.1 s instead of 0.5 s, and going back to the main menu takes 0.06 s instead of 0.3 s. Not measured
  on a Mac yet.
- **Two players can calibrate at the same time.** The first calibration of two players at once kept asking for more and
  never finished. Now it sets both levels.
- **Two inputs of the same name can both be used.** With two identical interfaces, the second is now listed as
  "NAME 2". Before, the game always used the first. On Linux one device can also show up as two inputs of the same
  name, such as a laptop's two microphones or an interface that the system splits. If you use such an input there, check
  your choice once.
- **An input's name is no longer cut short at an accented letter** (the Mac game on Linux). "Café Mic" was only "Caf" in
  the game; now it is "Cafe Mic". If you used such an input, choose it again once.
- **A Real Tone Cable is listed only as Real Tone Cable** (the Mac game). It no longer shows up under Microphone or
  Direct Connect, where it didn't work properly.
- **The guitar no longer stays silent on some interfaces** (Learn & Play on the Mac). It could happen after the game had
  used the same interface for another input.
- **With Lower guitar latency on, two players' inputs no longer disturb each other** (the Mac game). When one player's
  input stopped or ran late, the other's could lose a moment of sound.
- **Signing in to a new profile no longer closes the game on a slower PC** (Linux). On a Steam Deck or an older PC
  the game could freeze for a moment and then close.
- **Steam account can be the number of your Steam folder.** In the settings, **Steam account** now takes the number of
  your folder in `Steam/userdata/`. Before, only the longer SteamID64 worked, and the game showed no profile.
- **The installer's lists and icon look right on KDE Plasma** (Linux). A list could open with its first and last entries
  cut off, and the taskbar could show the Wayland logo. On any desktop, the mouse wheel over a list no longer changes
  it.
- **The game stays out of the applications menu if you want it so** (Linux). With **Add the game to the applications
  menu** off, opening the AppImage a second time added it anyway.
- **The installer remembers the game folder you chose** (Linux). When you open it again, the folder is filled in for
  **Install Again**. It also no longer opens a second window when an install fails.
- **For mod authors: seven more hook points**: `cables_can_swap`, `mp_options_select`, `mp_main_select`,
  `mp_main_back`, `input_list`, `play_detect_input` and `detect_for_input`. Learn & Play has `mp_options_select`,
  `mp_main_select` and `mp_main_back` of them.
  - In Learn & Play `rc_call_name` now also calls a `custom` function whose prototype names each argument's register.
    Before, that took `rc_call_name_regs`.
  - `rs_players_guitar_for` and `rs_players_colour_for` (found with `dlsym`) say whether a guitar or a colour is a third
    or fourth player's: 2 or 3, else -1. The other new hook points, for players 3 and 4, are part of the beta and may
    change.
  - Learn & Play on Linux takes `.so` mods in `~/.local/share/rs-rearmed/learn-play/mods/`. `rc_target()` returns
    `win-x86`, as on the Mac.
  - On arm64 Linux, a mod for either game is a `.so` built for arm64.
