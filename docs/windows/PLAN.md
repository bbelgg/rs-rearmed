# Windows port: status and plan

The Mac port's plan: [Mac plan](../mac/PLAN.md). How things are checked is in [TESTING.md](TESTING.md), the
measurements in [PERFORMANCE.md](PERFORMANCE.md); earlier releases are in git and on the
[Releases](https://github.com/bbelgg/rs-rearmed/releases) page.

## Status

What the edition does today, in the order of the [Mac plan](../mac/PLAN.md#status): an item that says "as the Mac
edition" is described there. What has not been tested is under [Open issues](#open-issues).

**The game**

- **Released**: `VERSION` says which release this is; an item marked as not released is on `main` only.
- **Checked on**: one Mac (M2) with a 75 Hz external display and the built-in Retina screen.
- **Works**: the game offline with the Uplay screens skipped; songs to the end, Score Attack, the Guitarcade, Session
  Mode, Nonstop Play, video lessons, the Tone Designer's Edit Tone; custom songs and DLC; Enumerate, EXIT GAME and
  Refresh Game Files; Command-Q and the close button, in 0.3-0.5 s; the built-in fixes, no intro screens or Auto Save
  warning.
- **Performance**: a song holds the display's rate, 60 fps on a 60 Hz display and 74.9 on 75 Hz, at 52-54% of a core
  and 1.5 GB, about the CPU of the original under Rosetta and more than the Mac edition's 42-43% and 1.2 GB
  ([PERFORMANCE.md](PERFORMANCE.md#toward-the-mac-edition)). The title is up in about 7 s. Guest memory doesn't grow
  over songs in a row.
- **Rocksmith 1 songs**: by the Mac edition's rule and code: the DLC pack's show for the DLC that count as owned
  (new in 1.17.1), found by a copy or refresh from Steam and its files. One was found by a search and played to the
  note highway with its DLC counted as owned, and was not listed without. 1.17.0 showed all of them while the CDLC
  skip was on.
- **Two players**: a song with each player on their own input, as the Mac edition.

**Sound and input**

- **Guitar input**: a Real Tone cable device (a virtual one named like the cable), the microphone and other interfaces
  through Direct Connect; every channel in the input list, input channel and gain, calibration that can boost.
- **Output**: follows the system's default.
- **Game Mode**: the app's category is music, as the Mac edition.
- **Trackpad scrolling**: lists scroll with a trackpad here, and always have; the pixels accumulate into
  steps (`rsp_scroll_steps`, shared with the Mac shell), so both editions move the same number of rows for the
  same swipe.

**Picture**

- **Renderer**: Metal only, through the Mac edition's renderer; a window, full screen, Retina.
- **Screen shape**: the game draws at its screen's or window's own shape, with no bars, as the Mac edition; the
  original fits a 16:9 picture into the screen ([DESIGN.md](DESIGN.md#screen-and-window)). A window resized in Windowed
  mode becomes the game's resolution. `RS_WINDOW_ANY_SHAPE=0` keeps the original.
- **Retina, colour and a sharper picture**: as the Mac edition, the renderer being shared.
- **Sharpening** (new in 1.21.0): `RS_METAL_SHARPEN`, as the Mac edition, the renderer being shared; compiled, not run
  yet.
- **Performance overlay and low latency** (new in 1.20.0): `RS_METAL_HUD` and `RS_METAL_DRAWABLES`, as the Mac edition,
  from the same header (`shims/platform/include/rsp_layer.h`); compiled, not run yet.
- **The tuner's red peg** (new in 1.18.0): as the Mac edition, from the renderer's rule for a draw that samples its
  own target ([DESIGN.md](DESIGN.md#direct3d-9)). Before it the tuner also turned purple with a back buffer of
  1102x717 or 1104x718, in 9 of 10 runs at those sizes; with the rule five runs at 1102x717 and one at 1470x956
  show the tuner as it should be.
- **Render scale** (new in 1.18.0; above 100% new in 1.22.0): `RS_METAL_SCALE=N`, as the Mac edition, from the same
  header: the desktop the game sees and a resized window at N%. Played full screen on a 1470x956 Retina screen to a
  song's note highway: 50% (a 735x478 frame) is fine. Above 100 (more pixels, scaled down to the screen's when there
  are more than it has): not yet run in this game.
- **In the game's menu** (new in 1.20.0; SHARPENING and the rows taking effect at once new in 1.21.0): OPTIONS →
  ADV DISPLAY SETTINGS lists eleven of the picture switches after the game's own rows, as the Mac edition's thirteen
  without RENDERER and MULTITHREADED GL ENGINE (this edition has Metal only), saved to `options.env`: SHARPENING,
  ANTI-ALIASING, TEXTURE FILTERING and COLOR taking effect at once (not yet run here), the others at the next start
  ([INSTALL.md](INSTALL.md#settings-and-switches)). Played on a test build: the rows, their values, FRAME RATE's slider,
  ANY WINDOW SHAPE's checkbox, LOW LATENCY greyed at a fixed frame rate and a change saved and set back. Not tried:
  dragging the list's scroll bar with the mouse, a switch set for the session, the installed app's next start with a
  changed row.

**Built-in fixes** (the Mac edition's, on this game's own functions and with the same switches:
[DESIGN.md](DESIGN.md#built-in-fixes-and-mods))

- **Switched off in the installer**: as the Mac edition; `lp_settings.c` reads `learn-play/settings.env` and
  `learn-play/options.env` (new in 1.17.0) before anything reads a switch, and logs what it used at the top of
  `last-run.log`, as the Mac launcher does.
- **Memory in a long session** (new in 1.17.0): the game no longer grows by about 5 MB a minute while a song
  plays. Present empties an autorelease pool of the game thread's each frame; before, the Metal backend's render
  encoders and replaced buffers stayed for the whole run ([PERFORMANCE.md](PERFORMANCE.md#a-long-run)).
- **Batched DLC mounting**: the loop waits for each mount to be finished, so every archive of a large library is
  mounted. "Enumerating downloadable content..." stays until every song is in the lists, and a large library
  mounts in half the time (new in 1.17.0), as in the Mac edition and from its source: the asset loader thread does
  not pause 10 ms between files while archives are mounted, the flag is held for manifests still to come, and a
  step no longer asks every mounted archive for the shader cache's files. With 2,250 archives, 2,100 of them the
  Mac edition's through a mod, the text showed for 42 s and a search right after it found 1,494 of 1,977 matches;
  now the text and the last song end together after 20 s, and 150 archives take 0.6 s.
- **Calibration and the tuner at any frame rate** (new in 1.16.0): as the Mac edition, from the same source with this
  game's eight points.
- **Skip Tuner in the Guitarcade** (new in 1.16.0): as the Mac edition, from the same source with this game's point.
- **The white loading screen and Learn a Song's long songs** (new in 1.21.0): as the Mac edition, from the same source
  with this game's points; not run in the game yet.
- **Learn a Song's scroll bar** (new in 1.18.0): as the Mac edition, by the same overlay; this game's song list is the
  same file. The other lists, and a bar for those that had none (new in 1.18.0): as the Mac edition, by the same rule.
- **A fixed frame rate** (new in 1.16.0): `RS_FPS=N`, the installer's Frame rate, with the Mac edition's rule and clock
  (`shims/platform/include/rsp_fps.h`): vsync off and a frame every 1/N s, whatever the display's rate.
- **Shared with the Mac edition** (new in 1.16.0): the switches, the log (its lines start `[rs-mods] ` as the Mac's)
  and the start, the intro skip, the song ownership during a mount, Player 2's saved input and the frame rate fixes are
  the Mac's source (`overrides/mods/mods_shared.c`, `framerate.c`; DESIGN.md says what stays this port's own and why),
  and so is what the batched DLC mounting does around its steps (new in 1.17.0).
  For Player 2's saved input this game's `input_bind` is a hook point, the Mac's call with its second argument folded
  away, and the shared hook frees the name's text, which this port's own version left behind as the Mac's did.
- **By name** (new in 1.16.0): `win32_overrides.c` names every function, global and field of the game through
  `tools/targets/win-x86`, as the Mac's overrides do through `mac-x64` ([DESIGN.md](DESIGN.md#per-game-tables)). The
  list of functions it replaces is a table too (`names/overrides/win32.list`), and the translation's skip file is made
  of it.

**Installer and game files**

- **Installer**: the Mac edition's GUI installer, which has Steam download the pinned Windows build and the
  account's DLC.
- **The installer updates itself** (new in 1.17.0): as the Mac edition, the same app.
- **Where the game files are kept**: as the Mac edition, by the same code.
- **The download code is shared with the Mac edition**: the Steam steps, the room check, the link to another disk,
  Steam's log and the wait are in `tools/play-native/gamefiles.py`, where the Mac game uses them when it isn't
  installed in Steam; `lp_install.py` keeps this game's figures.
- **The game image**: unpacked on the Mac from the user's own exe with the release's seed, or a capture for a build
  without one ([win-x86/unpack](../../win-x86/unpack/README.md)).

**Mods**

- **Loading and hook points**: 23 of the Mac's 28 hook points for mods. `si_io`, a guitar input's buffers before the
  game has them, is the latest released (new in 1.18.0): the Mac game's CoreAudio input function has no counterpart, so the
  capture stream runs the hooks. Not here: `input_mode_is_cable`, inlined into a function `win32_overrides.c`
  replaces, and four of the seven new with the Mac's work on inputs and players (not released; `mp_options_select`,
  `mp_main_select` and `mp_main_back` are here), which this game has in place or which are not found yet. The 164 for a
  third and a fourth player are not released, and 125 of them have an address here; the other 39 are functions of the Mac's
  that this game has inlined or in another shape, and their work is done here by names of that shape, edits or mid
  points (`string_colour_at`'s by the mid points `colours_player1` to `19`). The overlay API,
  the render API, the `mods/` folder and one mod ABI with the Mac ([DESIGN.md](DESIGN.md#built-in-fixes-and-mods)):
  `rearmed-mods.dylib` runs as the same file. No mod code runs without the network guard.
- **Files a mod serves**: as the Mac edition, through the Win32 seam's file calls.
- **Edits and mid points, and 7-string charts**: as the Mac edition, with this game's tables
  (`tools/targets/win-x86/edits.map`, `mids.map`); the points that are the Mac's own are `none` here. Also as the Mac
  edition, new in 1.21.0: native charts, eight-string guitars, extended basses and local co-op, and two groups of this
  game's own, `seven_glow` and `seven_barre`.
- **What the game names for mods**: as the Mac edition. The palette textures are BGRA here, so their hashes differ
  from the Mac's; the note the game hears and the note counts are reached as RSMods reaches them on this game (the
  counts from the UI manager, in Score Attack by its own names); the Mac's names for its game's own route,
  `game_root_state` to `component_type`, are unsupported here (new in 1.19.0); the hooks on the tone change and the
  song lists' names are wrapped at the functions RSMods patches.
- **Your own plug-in** (rearmed-mods' ToneHost add-on): played with Helix Native at 64 frames, as on the Mac. Its open
  work is kept with it.
- **The tables** (`tools/targets/win-x86`): every name has an entry, and `check.py` covers both targets. Most symbols
  and offsets are read from the Windows code; the map says why for the rest (inlined, folded or specialised by LTCG,
  or no counterpart). 104 names have `custom` conventions (LTCG register arguments), which their overrides read by
  hand.

**iPhone and iPad**

- **iPhone and iPad** (experimental, not released, built from a clone: [ios/README.md](../../ios/README.md)): the game,
  seam and renderer compiled for iOS, played by touch with a key bar that hides in a song, guitar input from the Real
  Tone Cable or an interface. It was run on an iPhone 15 Plus with a free Apple account (built without the two
  entitlements, `LP_IOS_BASIC=1`), before the app became shared with the Mac edition. Since then it is compiled
  (`ios/check.sh`) and not run on a device. The deploy leaves `dlc/` out unless asked (`LP_IOS_DLC=1`; not
  released): songs go into `game/dlc` with the Files app or come from the song folder, as in the Mac edition, not yet
  tried with this game on a device. The Mac edition's counterpart, run on an iPad Air:
  [its plan](../mac/PLAN.md#status).

**Linux**

- **x86-64 Linux** (not released): plays. The Linux edition's installer sets this game up and builds it on the
  player's PC, with this installer's steps and tools: the same Win32 layer, the D3D9 layer drawing through the
  renderer's OpenGL path, and this audio layer on the Linux edition's sound. Where it stands:
  [the Linux plan](../linux/details/PLAN.md#status).
- **arm64 Linux**, a beta (not released): the Linux edition's arm64 AppImage sets up this game or the Mac one.
  This one is tested on a Raspberry Pi 5 and an M1 MacBook Air with Fedora Asahi Remix
  ([the Linux plan](../linux/details/PLAN.md#status)).

## Open issues

**Faults and limits**

- winmm's device names stop at 31 characters, so on that fallback path a long interface name can lose its channel.
- **A large library's mounting time**: 2,250 archives take 19 to 20 s here, 8.6 ms each, where the Mac edition
  takes 2.3 to 3.3 ms an archive. Three things differ, none of them measured apart: 2,100 of these archives are the
  Mac edition's, which a mod serves in this game's form as they are opened; this loop waits for each archive's file
  to be closed, by a thread of the game's, where the Mac's waits on the game's own queue of packages (`dlc_package`
  and `dlc_package_queue`, not matched here); and a frame of the mounting took 87 ms, 50 of them the loop's budget.
- **What started the purple tuner** was not found. The loop it grew in is gone (the glow's blur no longer reads its
  own last frame), but not what first put purple into the glow's texture at its right edge at a 1102x717 and a
  1104x718 back buffer and not at 1280x720 or 1470x956: nothing the game drew there. The red peg has not been
  compared with the game on Windows.
- **The white loading screen and Learn a Song's long songs** have fixes that have not been run in this game: the
  menu movie's request asked for again (`RS_MODS_MENU_RETRY`) and four alternate arrangements on the page
  (`RS_MODS_ARRANGEMENTS`: four alternates at a time, the arrow keys and the wheel scrolling the rest; not Page Up and
  Down, [the Mac plan](../mac/PLAN.md#open-issues)).
- **Two crashes seen once each**: one on the stage at the tuner skip (`lp: signal 10: guest address 0x0`), and a fault
  at guest address 0x168 before it. Neither has come back.
- **A song ending a few seconds in**: with the machine heavily loaded by other builds, a song went back to its page
  soon after it started in most runs, with the profile saved as at a song's end and no game exception
  (`RC32_LOG_RAISE`). Not looked into further.
- **Two COM object tables**: the D3D9, audio and Steam faces share the seam's thunk cells, vtables and guest
  memory (`win32_guestobj.c`), but the audio and D3D9 faces still each keep their own table of objects and
  their own `IUnknown` (D3D9's also has internal references and forwarded counts).
- **CPU and memory**: more than the Mac edition on the same route
  ([PERFORMANCE.md](PERFORMANCE.md#toward-the-mac-edition)). The memory order costs about 1 ms a frame at the
  display's rate ([PERFORMANCE.md](PERFORMANCE.md#memory-order)).
- **Shaders the list doesn't have**: the corpus has the programs seen in runs. The Guitarcade's games wait for a guitar
  at calibration, so it has only their effects, and one venue of Venue Mode. Run them with `LP_SHADER_LOG` and add them
  ([TESTING.md](TESTING.md#shaders-of-a-run)). A program not in it stalls about 0.25 s the first time.
- **After a macOS update** the first play compiles again unless the warm-up is run again; the Mac edition does it at
  its next start when safe load is on. Here it would be `rs_gfx_prepare` at context creation, with a line on the black
  window.
- **One DLC archive differs between depots**: one name (`notegew2_p.psarc`) has two versions 2 bytes apart. The copy
  keeps one; what the bytes do has not been read.
- **Song archives per platform**: this game reads the PC archives (`*_p.psarc`), and RS Re-ARMed has no converter
  ([Mac plan](../mac/PLAN.md#open-issues)).
- **A new exe build** needs a loaded copy of the game for its relocation sites, which nothing reads out of the capture
  VM yet.
- Fixed function not implemented (logged once): vertex blending, sphere maps, bump mapping, user clip
  planes, point sprites.

**Not tested or not done yet**

- **Seven-String's frame edits against their functions' ends**: the Mac table's WC1 grew a function's frame
  without giving it back at its end, which crashed the Linux edition mid-song; WC1b mends it for the Mac game
  (new in 1.23.0). This game's four frame edits (NGP `0x01365243`, PUBNL `0x01067b03`, RQ1 `0x01339533`, WC1
  `0x013f60b3`) haven't been read against their functions' epilogues: one that ends with `mov esp, ebp` needs nothing
  more, one that ends with `add esp` needs its partner.
- **The published installer**: recent releases' hasn't been run, nor a full install from the tag; the install scripts
  and test installs were.
- **The installer's update of itself** (new in 1.17.0): as the Mac edition
  ([Mac plan](../mac/PLAN.md#open-issues)).
- **Game files**: the Game files choice and the move of the copy, by hand on this edition; a download from the real
  Steam since the download code moved into `gamefiles.py`.
- **Batched DLC mounting**: not run with the new code: a library of thousands of this game's own archives (the
  large one here is mostly the Mac edition's, through a mod), Enumerate with new archives to mount, an enumeration
  started while the flag is held for manifests (in the shared source's test only), `RS_MODS_BUDGET_MS=0`, an
  archive in `dlc/` that brings a shader's hash file (the step's question then goes to the whole file system; none
  exists to try), a mount that is not finished (the steps then go on after 1 s, with a line in the log) and a
  manifest that does not come (the mounting then goes on after 5 s, with a line in the log: the shared source's
  test has that case, no game run has either).
- **A mount that takes more than a second**: this loop then takes its steps without waiting, and a step taken
  before a mount is finished drops its archive, as the loop before 1.14.1 did for every one (the log then has
  `DLC: N archives were not mounted`, after the line that says the wait was given up). It waits on the count of
  open song archives, not on the step's own file, so an archive another part of the game closes meanwhile ends the
  wait early. Neither was seen with 2,250 archives; the Mac's rule (5 s, on what the game has left to load) needs
  this game's `dlc_package` matched.
- **Auto Save**: the skip with a Real Tone cable or a Microphone profile. The title screen's own call of the dialog is
  read from the code, not seen in a run: the title's tick can show the warning for 4 s when a flag is set; what sets it
  isn't known, so whether a player can reach it isn't either. If so, the skip needs the tick wrapped too, to clear its
  timer.
- **Guitar input**: as in the [Mac plan](../mac/PLAN.md#open-issues); and guitar latency against the Mac edition has not
  been measured.
- **A mod on the guitar input** (`si_io`, new in 1.18.0): the game heard what a test mod and rearmed-mods' Drop Pedal
  wrote, with the Mac's microphone as the input ([TESTING.md](TESTING.md#unattended-runs)). Not played: a guitar, a
  cable or an interface, two players, the waveIn path, and a device that can't run at 48 kHz (the audio layer's
  test has the hooks on a stream at another rate than its device, without the game).
- **Two players**: a cable with an interface, two interfaces, and SWAP CABLE ASSIGNMENT on interfaces. Two inputs have
  not been played since Player 2's saved input became the shared hook; a single player's way to the note highway never
  calls `input_bind`, so in the game only the hook's place in the table is checked, and the unit tests stand for what
  it does.
- **Calibration and the tuner at any frame rate**: with a guitar above 60 Hz, alone and with two players. One route
  to the note highway ran at `RS_FPS=120` with the hooks on (119-120 fps in the menus); what they do to calibration
  and the tuner there has not been played. `RS_FPS` itself has not been run on a 60 Hz or a 120 Hz screen, in a
  window, or above 120.
- **The fixes from the code review of 2026-11-09** (a thread that ends gives its stack, TEB and TLS blocks to the next,
  a guest path that starts with `/` is a host path only inside the game's own folders, and `HeapAlloc` clears a block it
  uses again): four songs played with a guitar since, in Learn a Song, with no fault; no long session, where the reused
  blocks matter. What the shared code got from the same review is in the [Mac plan](../mac/PLAN.md#open-issues).
- **A long run** (thirty minutes of Nonstop Play, as the [Mac plan](../mac/PLAN.md#open-issues)'s;
  [PERFORMANCE.md](PERFORMANCE.md#a-long-run)): it found the leak of every release so far, 5 MB a minute in a song,
  fixed (new in 1.17.0) and checked for ten minutes, not yet for thirty. Left: a song's start stops the picture for
  2.2 s where the Mac edition's takes 0.8 s (most of this library is served by a mod as it is opened; not
  measured apart); four frames over 50 ms inside songs in half an hour, the longest 657 ms in the first song
  (the Mac edition had none); the guest window's memory rose 22 MB in 29 minutes over eight songs, which is the
  game's own heap and was not looked into; rearmed-mods logs 40 `game note` lines a second here, 2.7 MB of log
  in half an hour.
- **The code review of 2026-11-17** (new in 1.17.0): as in the [Mac plan](../mac/PLAN.md#open-issues), which lists
  what it left for both editions; its fixes passed the suites, and this game was relinked on them and run once
  to the note highway with the three mod libraries loaded (`150 archives mounted in 8 frames, 0.47 s, their songs
  in the lists 0.21 s later`, 1,490 of the 1,500 file questions alone, as before them), not played with a guitar.
  The changed translator makes the same code for this game, file for file. This
  edition's own: a provider's close now runs outside the handle table's lock, a provider is not asked about a file
  opened for writing, Learn & Play's audio suite links again (it had not since 1.14.0, and no release's checks
  selected it), and the translation is made again when the edits or mid points change. A build by hand with
  `LP_TRANSLATE=0` still takes `game/obj` as it is, whatever changed in the tables.
- **Mods**: a file provider that changes what an archive holds; the note the game hears and the song lists' names,
  both played on the Mac only; a mod's hook on the tone change (the game ran on the wrapped function with rearmed-mods
  loaded); Song Stems with its own helper (it was played with a stand-in for it); the colors in other modes (they were
  checked in one song).
- **Screen shape**: an ultrawide screen, a drag of the window by hand, macOS full screen from a window, and full
  screen on a second display.
- **Retina, colour and a sharper picture**: run once, full screen on a built-in Retina screen; the upscaled picture
  itself wasn't looked at (snapshots are the back buffer), and nothing was compared with them off.
- **Rocksmith 1 DLC found as owned** (new in 1.17.1): as in the [Mac edition](../mac/PLAN.md#open-issues): no account
  that owns one has been at hand; in the game the DLC was named by hand (`test_steam32` covers the face's answers,
  `test_settings.py` the AppIDs set by hand).
- **The DLC of an account with only Learn & Play** (not released): with no ownership ticket, the list comes from Steam's
  caches ([Mac design](../mac/DESIGN.md#installer-and-build)). Checked against the caches of a Steam whose ticket names
  the same 73; the fetch itself not yet run with an account that has no ticket.
- **Game Mode**: that macOS leaves it off for this app.
- **Present but not tested**: the Workshop's other screens, the DLC preview, and the prebuilt harvester
  (`win-x86/harvest/rsharvest2.exe`).
- D3DX paths not exercised yet: `D3DXCreateEffectCompiler`, `D3DXCreateTextureFromFileExA`, the cube and
  volume loaders, `D3DXSaveSurfaceToFileInMemory`, effects with textures.

## Next work

Being looked into, with no promise of if or when:

- **No Real Tone Cable in the device list of Microphone and Direct Connect** (the Mac's is not released): the Mac
  edition's built-in fix hooks `input_list` (the Mac's 0x10044a480: the ten inputs into a vector of name, index and
  cable flag, read by the list dialog alone). This game's function is not found yet (likely near `input_bind`,
  0x1344640); with its address and its entry's layout (`input_list_entry`, `_index`, `_cable`, and the 32-bit
  string's) the same fix takes the cables out here too.
- **A third and a fourth player** (not released), a beta, on by default since 2026-12-21 (**Players** in Settings and
  switches, `RS_MODS_PLAYERS`: 4 by default, and at 2 nothing of this is read or run). The Mac edition's, from the
  same code: [the Mac's plan](../mac/PLAN.md#next-work) says what each part does and how far it has been run there,
  [DESIGN.md](DESIGN.md#built-in-fixes-and-mods) what differs here, and [TESTING.md](TESTING.md#by-hand-and-with-computer-use)
  how to run it. Run on 2026-12-19 on test signals, Play a Song with four to the song's end and its results and with three to the
  pause menu, on 2026-12-20 the two views of highways side by side with four
  ([TESTING.md](TESTING.md#by-hand-and-with-computer-use) has what the run showed):
  - **The code.** Every `players*.c` file is written for both games; what differs (a pointer's width, the order of a
    result's place, a string by value, a call that takes its arguments in registers) is in `players_game.h`, and
    `rc_call_name` reaches a `custom` function whose prototype names its registers
    ([recompiler](../recompiler/README.md#overrides-and-hook-points)). Here as on the Mac: a song for four and for three
    in Play a Song and Nonstop Play (the split game, the highways' views, clicks and cameras, the optimized view of highways side by side and its setting), the
    guitars (this game's keeper given four places by edits, where the Mac has a keeper a player), the tones, the
    Multiplayer options with Player 2's profile as a row and a second page for players 3 and 4, the mixer, the tuner
    shown twice with Calibrate for players 3 and 4, the pause menu's small tuners and names, the song's page with a
    button for each, the results shown twice, Nonstop Play's numbers between songs, the title, lyrics and skyline;
    players 3 and 4's profiles written back by the game's save code, and what they choose kept in `players.txt` in this
    edition's home (`LP_HOME`, where the Mac's is `RS_NATIVE_HOME`; `players_saved.c`).
  - **In the tables** (`tools/targets/win-x86`), found by matching this game's functions with the Mac's, the evidence
    with each name: 125 of the 164 hook points of a song have an address. 13 of those are this game's own shapes of a
    Mac function (an entity's id where the Mac passes its address, a string by value, a value last on the stack:
    `scene_add_id`, `song_camera_id`, `notification_show_by_value`, `tone_knob_moved` and the like), which the Mac's
    table has `unsupported`. The other 39 are `unsupported` here, inlined or in another shape, and their work is done
    by those names, the edits or mid points, each saying how. The edit group `four_players` has 228 edits here (73 in
    the Mac's): the loops over two players, the detection service made larger and every place that looks a player's
    detector up, the parts' groups, the guitar keeper's four places, the places that know a player's input.
  - **The overlay** (`tools/play-native/cache_overlay.py players GAME_DIR learn-play`): its players' files are made from
    this game's banks (`audio/windows/init.bnk`, `core.bnk`), which `bank_players.py` reads unchanged, and from its
    `cache.psarc`. The start makes it again when the setting has changed since it was made (`players_overlay` in
    `lp_main.c`, with the Mac's `[menus]` lines), and this edition's FrontEnd_OpenFile (`win32_overrides.c`) asks
    `rs_mods_players_name` first, as the Mac's hook does. The installer offers the setting for both editions;
    iPhone and iPad refuse it (`players_here` in `mods_shared.c`). On Linux (not released) the start makes the overlay
    before the program runs (`linux/install/rs_lp.py`, [Linux's plan](../linux/details/PLAN.md#next-work)).

  - **The strings' colours**: the Mac game asks `string_colour_at` for a string's colour; this game works it out in
    place, in 16 functions, each checking the player against its two first, so a third or a fourth player's strings
    were white. Nineteen mid points (`colours_player1` to `19`), where each function has the player before its check,
    give players 3 and 4 the game's player with the same set (seen in a run with four: every highway coloured).

  Left:
  1. **A colour set none of the game's two has.** With players 1 and 2 on the usual colours and Player 3 or 4 on the
     colour-blind ones (or the other way round), the Mac answers from the colour manager's table; here that player gets
     Player 1's colours, with a line in the log (`player N: the strings in Player 1's colours …`). Not run.
  2. **The rest of a game run.** Run so far: the overlay, the options' two pages, the tuner twice and a song for four
     to its end and the results, each player's notes scored, and for three to its pause menu, with players 3 and 4's
     profiles written; Calibrate for players 3 and 4, to its end; Nonstop Play with four, three songs and out. Not
     yet: on a Mac, a microphone chosen by its name ("Mic: NAME", the Mac's code; run on Linux on 2026-12-22), a
     second run with what was chosen ([TESTING.md](TESTING.md#by-hand-and-with-computer-use)), and, on a Mac, three or
     four players with the game's resolution below the screen's, where each player's part is now cut from the game's
     picture instead of the whole back buffer (`before_clip_lp` in `players_view.c`; seen on Linux with
     `RS_METAL_SCALE=150`).
  3. **More players' word**, as on the Mac, and what three and four highways cost here
     ([PERFORMANCE.md](PERFORMANCE.md#hook-points)).
  4. What the Mac's plan has left (the difficulty players 3 and 4 reach, Nonstop Play's favourites and tuning filter
     for them, what the review of the code found) holds here too.
- **iPhone and iPad** ([ios/README.md](../../ios/README.md), not released): built and run on an iPhone 15 Plus with a free
  Apple account; the game starts, draws through Metal (BC textures decoded on the CPU there; no MSAA or MetalFX by default) and
  reaches its menus. Played by touch alone (new in 1.23.0): one finger the mouse, two fingers the wheel and Escape, a
  key bar of the keys the menus name that hides while a song is played (the game's current menu, `lp_current_menu`);
  from the title through the menus, the tuner and a song, its pause menu and Riff Repeater, tried on the iPhone. Guitar
  input played on the device (new in 1.23.0): an HX Stomp (listed per channel, its DI on channel 5 by `guitar-input.ini`
  in the app's folder, the game's sound out of the Stomp) and the Real Tone Cable, each calibrated and heard in a song,
  at a 128-frame I/O buffer. Left of the touch layout: Session Mode's and the Guitarcade's playing screens hiding the
  bar (their menu names are a guess until a run logs them), the Tone Designer and the Multiplayer screens by touch,
  the bar's place on an iPad, a game controller. Left besides: a song played to the end, memory over a long session,
  the picture at the screen's own shape (the Mac edition found its game's 2D layer laid out 16:9 and stretched to the
  screen's shape, and is 16:9 with bars on iOS by default; Learn & Play's game very likely does the same, so its
  default may want to follow, `RS_WINDOW_ANY_SHAPE=0`, after a look on a device), mods built into the app, an input
  plugged in while the game runs (the session takes it, but the game lists its inputs only at its start; the Mac
  edition's game looks again by itself). The deploy copies the saves (`steam/`, `userdata/`) only to an app that has
  none, as the Mac edition's does, and `ios/deploy_lp.sh pull` brings them back (new in 1.23.0; not yet run with Learn &
  Play). Left from the Mac edition's iOS work: holding a loading thread's GPU work in the background
  (`rs_gl_background`, which only the Mac edition's face calls: Learn & Play's game thread goes on presenting slowly
  there, which the iPhone allowed), to try on a device; starting the sound and the guitar input again after a call, Siri
  or a reset of iOS's media services (the Mac edition's restarts its units after Siri, a call or the background,
  `ios/compat/rs_hal_ios.m`, but not yet after a reset; Learn & Play's RemoteIO units are not restarted yet). The
  session takes a USB input over the built-in microphone when it is set up and when it is plugged in later, for both
  editions (new in 1.23.0; not yet run with Learn & Play): what this game does when the input under its open stream
  changes is to be looked at on a device before a release. The choice of the microphone with a cable plugged in is open
  for both editions ([the Mac plan](../mac/PLAN.md#next-work)). Open for this edition on iOS, in one place: the 16:9
  bars (the Mac edition's default, not applied here: the stretch of the 2D layer is not yet looked at on this game),
  the interruption restart, the background GPU gate, and a run of the shared app on a device of its own. The song
  folder could be read in place (local, iCloud-downloaded, USB) instead of copied into `dlc/ios-import`; a network
  share may still want the copy (deferred, for both editions).

- **Parity**: the checks the Mac port has had that are left here: long sessions, and guitar latency against it.
- **Choosing both players' inputs on the Multiplayer screen**, as in the [Mac plan](../mac/PLAN.md#next-work).
- **The rest of the menus' pauses** (not released): with the formatting native ([DESIGN.md](DESIGN.md#libraries)), the
  save was about 0.37 s on a Linux PC, 40% of it the game's own zlib (`compress2`, which the game calls directly, so no
  import override reaches it). On Linux the link now gives it to zlib-ng, with no new translation: 0.26 s. On the Mac,
  whose linker can't do that, a built-in fix would (the name in `symbols.map` and an entry in the overrides' lists),
  with the next change that needs a new translation anyway; Linux's would then move there too. Into Learn a Song (about
  2,000 songs) takes about 0.45 s and into Lessons 0.51 s, three quarters of it the game's own list code: for each item,
  two functions (0x13fcae0, 0x13fc890) each take and give back a critical section and ask for the thread's id, about 3
  million import calls a pause. Built-in fixes in `tools/targets/names/overrides/win32.list` would replace them, and
  need a new translation.
- **The guitar input's crossfade and Lower guitar latency**, as the Mac edition has them ([Mac
  plan](../mac/PLAN.md#status)): here the capture stream's trim (`wa_capture_available`,
  `win-x86/shims/audio/wa_engine.c`) drops stale input at once, without the fade, down to one period, with no switch to
  keep less; the installer offers Lower guitar latency to the Mac edition only (the launcher's settings know the key,
  `lp_settings.c`).
- **The sound engine's render in the output's callback**, as Linux's `RS_AUDIO_ONE_CALLBACK=1` does it (2.7 ms less on
  made-up devices there and 2.6 through an interface, the render asked of the engine's thread with a deadline of three
  quarters of a period; the [Mac plan](../mac/PLAN.md#next-work) has it too): here the
  Windows game's Wwise renders on its own thread into WASAPI's buffer (`win-x86/shims/audio`); not looked into.
- **LOW LATENCY and PERFORMANCE OVERLAY at once in ADV DISPLAY SETTINGS**, as the Mac edition takes them: their
  rows take effect at the next start here, since `lp_window.m` sets its layer's drawables and HUD once, as the game
  starts. It would need what the Mac's presenter does (`rsp_live_switch`): the layer set again by the next present
  after a change, and the HUD only in a game started with it.
- **Performance** ([PERFORMANCE.md](PERFORMANCE.md#opportunities-by-expected-payoff)), by expected payoff: the note
  detection and the Wwise thread, where relaxing more functions gave nothing and what is left is the threads' own work
  or not safe to relax; the D3D9 layer's bookkeeping; zero-copy dynamic buffers; the index-range scan of the draw-time
  upload; memory (guest copies of D3D9 buffers).
- **Measured runs**: what is left of `tools/perf` is in the [Mac plan](../mac/PLAN.md#next-work), for both editions.
- **A fault report that waits**: Linux's fault handler sets an alarm of five seconds before it reports, so a report
  that waits on a lock another thread holds still ends the process ([Linux log](../linux/LOG.md), 2026-12-11).
  `lp_main.c`'s `on_fault` asks `dladdr` once, with no such alarm, before it hands the fault back to the system; the
  Mac app's handler has the same open ([Mac plan](../mac/PLAN.md#next-work)). Never seen; not looked into.
- **Linux, arm64 and x86-64**: the Mac game plays on x86-64 Linux in the Linux edition (new in 1.23.0,
  [docs/linux](../linux/README.md)). This game plays there too (not released), and on arm64 Linux as a beta
  ([Status](#status)). Left on arm64: speed on a Raspberry Pi 5 (about 19 frames a second at 1920x1080), Steam on
  Fedora Asahi Remix, and mods, which need an arm64 build ([its plan](../linux/details/PLAN.md#6-learn--play)).
- **One code base for both games**: what is shared and what is still written twice is in the
  [Mac plan](../mac/PLAN.md#next-work).

## Risks

1. **Renderer fidelity**: D3D9 semantics through GL to Metal. The menus, the stages and the note highway
   render; scenes not played yet may show gaps.
2. **Steam updating the Windows build**: the pinned manifest keeps installs working; a new build means a new
   seed, new import tables and a new `target.toml`.
3. **The seed**: the release's installer carries it, and a new exe build needs a new one, from a loaded copy of the game
   ([Open issues](#open-issues)). Without a seed a user needs a Windows PC once.

## Decisions

- Two targets, one source tree. Per-game data is in per-target tables, and native code names the game through them
  (`tools/targets`), the built-in fixes included; the import sites and the vtables the online layer patches have
  tables of their own (`win-x86/imports`, `win-x86/online`).
- A built-in fix that needs nothing of one game alone is the Mac's source ([Mac plan](../mac/PLAN.md#decisions)); one
  that does is written here, for a function left out of translation or wrapped (`names/overrides/win32.list`).
- Offline by design, as the Mac edition: the offline Steam layer and the offline online layer; no host socket is linked
  in, the Win32 seam refuses the game's own network calls (`win-x86/shims/win32_net.c`), and mods load only with the
  network guard in the process.
- A 32-bit guest in a reserved 4 GB window.
- Microsoft's DLLs translated, not rewritten; native overrides only for leaf functions with plain contracts
  (the CRT's math exports and its `memcpy`, `memmove`, `memset` and `memcpy_s`).
- Direct3D 9 implemented on `libRSOpenGL`, so the Metal core and its caches are shared.
- Metal only: every Mac this edition runs on has Metal, so no OpenGL renderer or fallback is planned here.
- One pinned Windows build (depot 221683, manifest 8918188356915973501), downloaded by the Mac Steam
  client; no steamcmd.
- No Rosetta, no Homebrew, no .NET in the install: native arm64 and tools macOS ships. The Microsoft DLLs are
  the user's own, from Steam's Common Redistributables or Microsoft's redistributables, checked by SHA-256.
- The game image from the user's own exe, unpacked on the Mac with a seed that holds no game code; for a build without
  one, a one-time capture of the user's own game, with the harvester prebuilt beside its source.
- The user's installed game and saves are only read, and Steam's download folder is used as in the
  [Mac plan](../mac/PLAN.md#decisions).
