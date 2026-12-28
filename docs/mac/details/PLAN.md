# Mac port: status and plan, in full

The short version: [PLAN.md](../PLAN.md).

The Windows port's plan: [Windows plan](../../windows/PLAN.md). How things are checked is in
[TESTING.md](../TESTING.md), and the measurements are in [PERFORMANCE.md](PERFORMANCE.md). Earlier releases are in
git and on the [Releases](https://github.com/bbelgg/rs-rearmed/releases) page.

## Status

What the edition does today. What has not been tested is under [Open issues](#open-issues).

**The game**

- **Released**: `VERSION` says which release this is. An item marked as not released is on `main` only.
- **Checked on**: an M2 MacBook Air, with a 75 Hz external display and its own Retina screen. Some runs were on an M1
  MacBook Air.
- **Works**: the whole game as a native arm64 app, offline. That is songs, Score Attack, DLC and custom songs,
  Session Mode, lessons with their videos, the Guitarcade and the Tone Designer. Enumerate and EXIT GAME are in
  the main menu. The built-in fixes work, with no intro screens or Auto Save warning.
- **Performance**: a song holds 60 fps on a 60 Hz display at 42-43% of a core and 1.2 GB, measured on 2026-11-10.
  That is about a sixth less CPU than the original under Rosetta, measured the same day. Later runs on the same Mac
  give 44-46% and 1.3 GB, with no change in the code ([PERFORMANCE.md](PERFORMANCE.md#measured-runs)). On 75 Hz it holds
  74.9 fps.
- **Rocksmith 1 songs**: the disc pack's and the DLC pack's are listed and played. The DLC pack's show for the DLC
  that count as owned (new in 1.17.1). A copy or refresh finds those from the Steam client, the account's ownership
  tickets, Steam's package cache and an installed first Rocksmith. The copy's log says what each found. One song was
  found by a search and played to the note highway with its DLC counted as owned. Without that, it was not listed.
  1.17.0 showed all of them while the CDLC skip was on.
- **Two players**: a song with each player on their own input, SWAP CABLE ASSIGNMENT included.

**Sound and input**

- **Guitar input**: the Real Tone cable, the microphone and other interfaces through Direct Connect, with lower
  latency than under Rosetta. Every channel is in the input list. Each input has a channel and gain, and a
  calibration that can boost.
- **Output**: follows the system's default.
- **The guitar input's queue** (new in 1.23.0), in `audio_in.c`, from the Linux edition, where both changes were
  measured and played ([Linux](../../linux/PERFORMANCE.md#audio-latency)):
  - A trim of stale input (`RS_AUDIO_INPUT_TRIM`, on) crossfades over one slot, from the slot it drops into the
    newest. Before, it jumped there and could click.
  - **Lower guitar latency** (`RS_AUDIO_INPUT_LEAN=1`, off) keeps no spare slot: 2.7 ms less at 128 frames. It takes
    the spare back while a session's timing keeps missing, and gives it up again after 30 s unneeded.
- **Game Mode**: the app's category is music, so macOS leaves Game Mode off. Game Mode made a plug-in host crackle.
- **Trackpad scrolling** (new in 1.20.0): checked in game runs on 2026-11-24.
  - Lists scroll with the trackpad, as on Learn & Play, and with a mouse wheel, which did nothing before.
  - The shell posts one wheel event a step (`rsp_scroll_step`). A built-in fix gives the game's own wheel route the
    store it misses (the mouse setter beside `key_down`). So both editions move the same number of rows for the same
    swipe.
  - The trackpad's steps accumulate `scrollingDeltaY` at 25 px a step. They are capped at 8 for a single event, with
    the excess dropped, and a new gesture starts clean. A wheel notch is one step.
  - The runs showed inertia that stops, the same movement with the pointer off the list, and one row a wheel notch.
    Nothing moved in the Tone Designer or in a song, and the Guitarcade's lists scrolled.

**Picture**

- **Renderer**: Metal by default, with OpenGL as the choice and the fallback. A window, full screen, Retina.
- **Screen shape**: the game sets its cameras and lays out its menus from its resolution. So a window or a screen of
  any shape draws undistorted (`RS_WINDOW_ANY_SHAPE`; the original kept 16:9).
- **Retina, colour and a sharper picture** (Metal): each frame is scaled up to a Retina screen's pixels with MetalFX,
  and tagged sRGB. It has the game's own texture LOD bias, 16x anisotropic filtering, and 4x MSAA on the game's
  screen-sized 3D targets ([METAL.md](../METAL.md#metal-core-shimsopenglsrcmetal)). The same renderer serves Learn &
  Play.
- **Sharpening** (new in 1.21.0): `RS_METAL_SHARPEN=N` sharpens the picture on the screen after any upscaling. It
  never goes past a pixel's neighbours, so edges don't ring ([METAL.md](../METAL.md#metal-core-shimsopenglsrcmetal)).
- **Performance overlay and low latency** (new in 1.20.0): `RS_METAL_HUD=1` shows Apple's Metal Performance HUD over
  the game (macOS 13 and later). `RS_METAL_DRAWABLES=2` queues two frames for the screen instead of three with vsync,
  so each is shown a refresh sooner ([INSTALL.md](INSTALL.md#settings-and-switches)).
- **The tuner's red peg** (new in 1.18.0): the game lights the peg of the string it listens to in red. It blurs the
  glow with draws that sample the texture they draw into. Metal gave such a draw the last frame's picture, so the
  peg stayed grey. Now the draw gets a copy of what was drawn before it
  ([METAL.md](../METAL.md#metal-core-shimsopenglsrcmetal)). Learn & Play's tuner turned purple from the same cause at
  some sizes. This edition's was not seen to (one run at 1103x717 before the rule).
- **Render scale** (new in 1.18.0; above 100% new in 1.22.0): `RS_METAL_SCALE=N`, the installer's Render scale
  (under Advanced), renders at N% (50-200).
  - Below the screen's pixels, the frame is scaled up with MetalFX. Above them, it is scaled down (supersampling: on
    a 1x screen, or with `RS_METAL_RETINA=1`).
  - Played at 75% and 50% on an M1 MacBook Air. On its own Retina screen, 50% took 0.5 W off the GPU's 6.1 W, where
    `RS_METAL_UPSCALE=0` takes 2.7 W off. On a 1x external display nothing was measurable
    ([PERFORMANCE.md](PERFORMANCE.md#measured-runs)).
  - On that display, 200% (3360x2100 scaled to 1680x1050) and 150% hold 60 fps on the tuner, with the strings'
    winding drawn evenly.
  - On the Air's own screen, 200% with `RS_METAL_RETINA=1` (6720x4200 scaled to 3360x2100, MSAA 4x) plays a song with
    much more detail. The frame rate drops but stays playable.
  - Not measured: the frame rates, and what they cost in GPU power.
- **In the game's menu**: OPTIONS → ADV DISPLAY SETTINGS lists thirteen of the picture switches after the game's own
  rows ([INSTALL.md](INSTALL.md#settings-and-switches)). New in 1.19.0. LOW LATENCY and PERFORMANCE OVERLAY came in
  1.20.0, and SHARPENING and the rows taking effect at once in 1.21.0.
  - They are saved where the installer saves them.
  - Five of them take effect at once, and PERFORMANCE OVERLAY too in a game started with it.
  - A row that can't apply is greyed, with the reason. So is one that a switch set for the session
    (`launchctl setenv`) holds.
  - The longer list scrolls, with a scroll bar that can be dragged.
  - Learn & Play lists eleven of them (new in 1.20.0), four taking effect at once. Those are not yet run there
    ([its plan](../../windows/PLAN.md#status)).

**Built-in fixes** ([DESIGN.md](../DESIGN.md#built-in-fixes-and-mods) says what each is for)

- **Switched off in the installer**: **Settings and switches…** writes `settings.env` (the built-in mods switched
  off) and `options.env` (every other switch) (new in 1.17.0). The launcher reads them at every start, so a change
  needs no reinstall ([INSTALL.md](INSTALL.md#settings-and-switches)).
- **Batched DLC mounting** (new in 1.16.0): the log says what a mounting did (`RS_MODS_LOG=1`), in Learn & Play's
  words. This game's loop drops no archive: the fault Learn & Play's loop had was looked for here and not found
  ([TESTING.md](../TESTING.md#unattended-runs)).
- **Faster mounting of a large library** (new in 1.17.0): "Enumerating downloadable content..." stays until every
  song is in the lists, and a large library mounts several times faster.
  - The loop loads each archive's package before it opens the next.
  - The asset loader thread doesn't pause 10 ms between files while archives are mounted.
  - The flag is held for manifests still to come.
  - A step no longer asks every mounted archive for the shader cache's files.
  - With 2,326 archives, 1.16.0 showed the text for 24 s, and went on loading for 33 s after it. A song list opened
    3 s after the text had gone had 1,227 of 2,037 matches. Now the text and the last song end together, after 5 to
    8 s. 147 archives take half a second.
- **FFT setups** (new in 1.17.0): the game made a vDSP FFT setup for each song and freed none, about 1 MB a song for
  the whole run. Now one of each size is kept and handed out again (`RS_MODS_FIXES`). Checked for nine minutes over
  two songs, with a guitar not played.
- **Calibration and the tuner at any frame rate** (new in 1.16.0): what the game counts in frames is put right by the
  frame's own time, for frames shorter than a 60 Hz one. At 60 Hz the game runs as before.
- **Skip Tuner in the Guitarcade** (new in 1.16.0): a Guitarcade game's tuner has the Skip Tuner a song's tuner has,
  with the same warning. The game left it out there, so only a finished tuning got a player into a game.
- **The white loading screen and Learn a Song's long songs** (new in 1.21.0). Both are one source with Learn & Play,
  and neither has been run in the game yet ([Open issues](#open-issues)).
  - A menu movie the game asked the file index for too early is asked for again when its file is indexed.
  - For a song with more than five arrangements, which crashed it, Learn a Song's page shows four alternate
    arrangements. The arrow keys and the wheel scroll the rest.
- **A lock on the menus' sound parameters** (not released): the game could crash as a menu opened or closed, by a fault
  of the original's ([DESIGN.md](../DESIGN.md#a-lock-on-the-menus-sound-parameters)). One source with Learn & Play. It
  has run on a Mac with this game ([Open issues](#open-issues)).
- **Learn a Song's scroll bar** (new in 1.18.0): it can be dragged from anywhere on it, through the menu overlay's copy
  of the song list. The game let it be grabbed only near the top of the list. The same holds for the game's 24 other
  lists, the Tone Designer's among them, through the overlay's copies of their movies. The 16 of them that had no bar
  have one: Nonstop Play's songs, the inlays, the Tone Designer's amps, pedals, cabinets and racks, Session Mode's,
  and more.
- **A fixed frame rate** (new in 1.16.0): the rule and clock of `RS_FPS=N`, the installer's Frame rate, are one source
  that Learn & Play uses too (`shims/platform/include/rsp_fps.h`). This edition runs as before.
- **Shared with Learn & Play** (new in 1.16.0): these are one source for both editions
  (`overrides/mods/mods_shared.c`, `framerate.c`):
  - the switches, the log and the start of the built-in fixes;
  - the intro skip, the song ownership during a mount, and Player 2's saved input;
  - the frame rate fixes;
  - what the batched DLC mounting does around its steps (new in 1.17.0).

  Learn & Play's own fixes name the game through the tables, as these do. One thing changes for this edition's
  player. The shared hook for Player 2's saved input frees the name's text when the game had to allocate it (a name
  longer than about 15 characters). This edition's own hook left that text behind at every call.

**Installer and game files**

- **Installer**: the GUI installer decrypts the game statically, with no Rosetta and no launch of the game.
- **The installer updates itself** (new in 1.17.0): a newer release is offered at the installer's start. Update Now
  replaces the installer with that release's, once its signature checks out
  ([DESIGN.md](../DESIGN.md#installer-and-build)). The game is rebuilt only when the user clicks Build & Install.
- **Third-party mods** (not released): the installer's Third-party mods… page installs and updates rearmed-mods and
  songbridge from their signed releases, for this edition and Learn & Play
  ([DESIGN.md](../DESIGN.md#installer-and-build)). The game hasn't been run yet with mods installed from it.
  A mod that a later release breaks is left out, and the game and the installer say so ([Mods](../DESIGN.md#mods)). No
  mod is on that list yet, so no game run has shown the question.
- **Where the game files are kept**: for a game on another drive, the installer's Game files choice keeps the copy on
  that drive as clones, or on this Mac as a real copy. An install or a refresh moves a copy that is in the other
  place (`place()` in `gamefiles.py`, shared with Learn & Play).
- **The game without a Steam install**: when the Mac game isn't installed in Steam, the installer and
  `gamefiles.py mac-game` have Steam download depot 221682 and the account's DLC. They use the code Learn & Play's
  download uses ([DESIGN.md](../DESIGN.md#installer-and-build)).
  - Such an install is in English, as there is no appmanifest.
  - DLC a family member shares is not fetched: the ownership ticket lists only the account's own, as for Learn &
    Play.
  - Without a ticket, the list is Steam's caches' (new in 1.24.0). See [Learn & Play's
    plan](../../windows/PLAN.md#open-issues).

**Mods**

- **Loading and hook points**: mods are loaded at startup from `mods/`, with name-keyed hook points (all 28). A mod
  built with `rc_mod.h` is one dylib for this app and Learn & Play, as `rearmed-mods.dylib` is.
  - 168 more are for three and four players (new in 1.24.0). 154 of them have an address in this game. The other 14 are
    Learn & Play's own shapes of a Mac function.
- **Files a mod serves**: a mod's file provider answers for the files the game opens, their sizes and folder listings
  (`rc_file.h`, [DESIGN.md](../DESIGN.md#built-in-fixes-and-mods)). The interface is the same in both editions.
- **Edits and mid points, and 7-string charts**: a mod changes a function from the inside.
  - The tables (`tools/targets/mac-x64/edits.map`, `mids.map`) carry rearmed-mods' Seven-String Guitar, after
    [rs7string](https://github.com/SomeeName/rs-extended-range), and Plain Packages. They are the same units as
    Learn & Play's.
  - The game's list of a chord's expected notes keeps six here (eight in Learn & Play). The mod's own chord detection
    judges larger chords in both editions.
  - Also new in 1.21.0: what the mod needs for RS Extended Range's native charts, eight-string guitars, five- and
    six-string basses and local co-op, and the edit groups `seven_line` (and Learn & Play's `seven_glow`,
    `seven_barre`). A 7-string and an 8-string chart were played in both editions; bass and co-op not yet.
- **Seven-String's frame given back** (new in 1.23.0): its WC1 edit grows the frame of `0x100110f60` from 0x30 bytes
  to 0x50. That function is part of the note detection, reached by a note with some techniques.
  - The function's one epilogue gave back 0x30. So with the mod on, it popped its caller's registers from 0x20 too
    low, and returned astray. WC1b (`tools/targets/mac-x64/edits.map`) gives back 0x50.
  - The table has had WC1 since 1.13.0. The fault was found on Linux, where the game's code runs as it is. There it
    crashed mid-song on the note detection's thread ([Linux's log](../../linux/LOG.md#log), 2026-12-10).
  - Here its effect was inferred from the code, not seen. A Mac build with the fix played a seven-string song
    through with Seven-String on, with no crash (2026-12-10).
- **What the game names for mods** (in `tools/targets`, the same names in both editions):
  - the colours of notes and the highway, through the [render API](../METAL.md#render-api-shimsincluders_renderh) on
    Metal, by the game's small palette textures;
  - the colours of the strings, in the game's own colour table;
  - the note the game hears: Player 1's pitch detection, guitar and bass;
  - Player 1's hits and misses, and the track's grey-note time, in Learn a Song and Score Attack. These are reached as
    the game's own code reaches them: from the game root's running game to its component of the note counts' type,
    `game_root_state` to `component_type` (new in 1.19.0). The earlier path, from the song's menu
    (`song_menu_game`), did not hold from run to run, and keeps its names;
  - a hook on the tone change (`tone_change`), for clearing the wait behind a stuck tone;
  - a hook on the song lists' names (`song_list_name`);
  - a hook on decoded song audio (`ak_src_submit`): each Wwise source's decoded block on its way to the mixer, with
    the source's file and position, and the game's Vorbis codebooks.
- **Your own plug-in** (rearmed-mods' ToneHost add-on): played with Helix Native, with the game's gear mapped onto
  it. Its open work is kept with it.

**iPhone and iPad**

- **iPhone and iPad** (experimental, not released, built from a clone:
  [ios/README.md](../../../ios/README.md#the-mac-game)): the Mac game runs on an iPad Air 11" (M4).
  - The app is signed with a free Apple account. It runs offline with the network guard bound.
  - It plays by touch alone from the title to a song and back. The Real Tone Cable was calibrated, and a song played
    with its notes detected, at 16:9 with bars.
  - Songs added on the device (new in 1.23.0): the deploy leaves `dlc/` out unless asked (`RS_IOS_DLC=1`). A song put
    in `game/dlc` with the Files app, and one copied in by the song folder, were each listed and played after
    ENUMERATE. A later deploy left both alone.
  - A cable or an interface plugged in or replugged while the game runs, or while it is in the background, becomes its
    guitar input (new in 1.23.0). This was run with the Real Tone Cable.
  - Learn & Play's counterpart: [its plan](../../windows/PLAN.md#status).

## Open issues

**Faults and limits**

- With the legacy fast-load `cache.psarc`, a start can stay on the white loading screen now and then. It is a race in
  the game. Metal's safe load avoids the stall that shader compiles would add. The built-in fix
  (`RS_MODS_MENU_RETRY`) asks for the menu again once its file is indexed. It is built and tested against a game of
  the test's own, and the game's sites are matched by their code. But it has not been played with such a
  `cache.psarc` yet. Until it has, on a white screen, quit and start again.
- A song with more than five arrangements shows four alternates at a time on Learn a Song's page, where it crashed the
  page. The arrow keys and the wheel scroll the rest, as RS Extended Range's page does. Page Up and Page Down don't:
  not done.
  - The scroll re-runs the page's builder and handles the movie's nodes. So it is the part of the fix most likely to
    need the game.
  - It is built and tested against a game of the test's own (both ABIs), with its sites matched by their code. It has
    not run in either game.
  - The co-op page's list (every arrangement in one column, about nine drawn) is windowed to eight the same way, by
    the entries' sort order.
- The lock on the menus' sound parameters (`RS_MODS_SOUND_LOCK`, not released) has run on Linux with both games, and on
  a Mac with this one. Without it the game crashed, with it the game ran on
  ([TESTING.md](../TESTING.md#unattended-runs)). Owed:
  - for Learn & Play on a Mac, a build, which translates the game again for the four new hook points, and that check
    with `sound_list_mod.dylib`;
  - for iPhone and iPad, a build (`ios/check.sh`) and a run on a device.
- A tone's sound banks told on the game's thread (`RS_MODS_TONE_BANKS`), and the numbers for 900 archives in one
  sitting (`RS_MODS_LONG_PLAY`; both not released) have had their checks on Linux alone
  ([TESTING.md](../TESTING.md#unattended-runs)). This game was built with them on a Mac and played, in and out of
  Multiplayer. Owed on a Mac: the checks, and a build of Learn & Play, which translates the game again for the hook
  point `tone_bank_loaded` and the edit group `archive_numbers`.
- The first play of a song after an install stutters briefly on Metal, as pipelines are built on first use. A draw
  that waits for a shader compile hurries it; the gain isn't measured.
- Mods that draw with OpenGL show nothing on Metal; they need the overlay API.
- A device that failed to open once (another program holding it) is not tried again when it is unplugged and plugged
  back in. The stable identifiers keep one string for each UID for the whole run. The game's device scan keeps the
  strings of the devices that failed, by pointer. Linux gives a device put back after the game closed it a new string
  (`linux/darwin/dw_audio.c`). Here it would need the system's device list followed. Read in the code, not seen.
- A cable pulled out and put back within a second (a loose cable) likely stays silent, if that happens before the
  game looks at its list again.
  - Its UID string is the same, so the game's scan takes it for the device it has open. But the device put back is a
    new one, on which nothing restarts the I/O procedure.
  - The original game's new string at each read would have opened it again. Linux restarts it (its layer's watch,
    `keep_started`).
  - To try on a Mac. If it is silent, the runtime would follow the system's device list and give a device put back a
    new string. Read in the code, not seen.
- An interface (not the cable) pulled out and put back while the game runs likely plays at unity, not at its
  calibrated level, until the game sets its level again. The runtime keeps its gain by the device's id
  (`audio_devs.c`, `soft_slot`), and a device put back has a new id. Linux keeps an input's level by its UID, and puts
  the cable's level back on its control at each start. Read in the code, not seen.
- A change of the device list that comes while the game looks at its list is lost. The game clears its mark of a
  change after it has looked (0x10133cbe0), so a device that came meanwhile isn't opened till the next change. Linux
  tells the game once more 1.5 s later. This is the game's own race. Read in the code, not seen.
- The tuner's red peg has not been compared with the original game. After the rule that brought it back, this edition
  was run at the built-in screen's size only.
- Renderer details:
  - `RS_GL_CHECK` keeps one pending error per thread, not per context.
  - `GL_TEXTURE_BASE_LEVEL` is ignored on Metal.
  - Shared CGL contexts are not supported on Metal.
  - Only the first GPU gets a disk cache.
  - A draw keeps its pipeline key while nothing it is made of has changed. But the game sets vertex state or the
    program before every draw, so no draw keeps one until the marks compare values.
- **Two of Lua's functions had the wrong names** (right in the tables now, not released; a build and a run on the Mac,
  the iPhone and the iPad are owed). The list of Lua's interface had 0x100e0fc90 as `lua_atpanic` and 0x100e142d0 as
  `luaL_addstring`. They are `lua_setlevel` and `luaL_addlstring`, by what they do and who calls them.
  - So in the released app, a text added by its length goes on to its end mark: the whole match, `%0`, in `gsub`, a
    text with a zero byte in it, a compiled chunk of `string.dump`. And a coroutine's start sets the thread it came from
    as the function for a fatal error, in the place of counting its depth.
  - A player is unlikely to have met it. None of the game's 473 scripts uses any of these, and with the wrong names all of
    them, driven by the test on Linux, do the same (`linux/test/libraries_test.c`). Found by calling each of the 106
    functions there, where the game's own code can be asked (`shims/game/test/lua_api_cases.h`).
- **Song archives per platform**: this game reads the Mac archives (`*_m.psarc`), Learn & Play the PC ones
  (`*_p.psarc`). Official DLC has both. A custom song, or a 7-string chart, often exists for one platform only. The
  song files are encrypted with a key per platform, which the other game doesn't have. Nothing from the game may be in
  this repository. So RS Re-ARMed has no converter, and will not get one.
- The installer keeps its preferences in the user's defaults, even when run with a test `HOME`
  ([TESTING.md](../TESTING.md#installer-tests)).

**Not tested or not done yet**

- **Rocksmith 1 DLC found as owned** (new in 1.17.1): no account that owns one has been at hand.
  - Three sources were run against the real Steam, with apps the test account does own: the asking of the Steam
    client, the tickets and the package cache. They said yes for the first Rocksmith, the import pack and a DLC of the
    game, and no for a DLC the account lacks.
  - An installed first Rocksmith was run only with a made-up appmanifest, and the rest with stand-ins
    ([TESTING.md](../TESTING.md#unattended-runs)).
  - In the game, the DLC was named by hand (`RS_STEAM_OWNED`). The song is listed and plays with it, and is not listed
    without it.
  - Not looked at: an account that owns a first Rocksmith DLC but not the first Rocksmith itself. Players of the
    original reported losing these songs that way.
- **The published installer**: recent releases' installer hasn't been run, nor a full install from the tag. The last
  was 1.6.0's. The install scripts and test installs were run.
- **The installer's update of itself** (new in 1.17.0): run on test copies with made-up releases, in the window too.
  - Not yet on a copy macOS approved at its first start. Such a copy may run from a read-only place, or be guarded
    against being replaced; both end at the release's page.
  - Not yet against a real release, which needs the first one that is signed
    ([TESTING.md](../TESTING.md#installer-tests)).
- **Game files**: a move of an installed copy back to the game's drive, by hand. For a game Steam downloads: the
  download from the real Steam, the installer's window on that route, and a game run from such a copy
  ([TESTING.md](../TESTING.md#installer-tests)).
- **Two of 1.12.0's fixes**, in the game, which no test reaches:
  - the restart with the network guard when the game's app is started directly;
  - the launcher forcing the game's offline settings when there is no `Rocksmith.ini` yet.
- **Auto Save**: the skip with a Real Tone cable or a Microphone profile. Learn & Play's title screen calls the dialog
  itself ([Windows plan](../../windows/PLAN.md#open-issues)); this game has not been read for such a call.
- **The app without its dead code** (not released): `RS_BUILD_ONLINE=0 tools/ws7/recomp/app/build-m4.sh` leaves out the
  old online services and Crypto++, a tenth of the game's C ([DESIGN.md](../DESIGN.md#what-the-build-leaves-out)). The
  game built for arm64 Linux is without them. The Mac's app has everything in it, as before, until somebody has done
  this on a Mac:
  - built it that way (a function left out that something still names stops the link), and run the suites;
  - played every screen of
    [the run without the dead code](../../windows/TESTING.md#a-build-without-the-dead-code), and found no
    `[rc] the game called 0x…, which this build leaves out` in the log;
  - then made it the default in `build-m4.sh`, with **Build the old online code too** in the installer's Advanced
    settings, as on Linux, and given `rc_end_run` the app's own exit;
  - and the same for the iPhone and iPad app, which takes the Mac's build of the game.
- **The notes against the music** (`RS_NOTE_TIMING`, not released;
  [DESIGN.md](../DESIGN.md#the-notes-against-the-music)): built into the game, and never run on a Mac. With nothing set,
  nothing of it runs. Left:
  - a run at 100 and at -100, where the highway and the lyrics have to move by that much;
  - then its row on the installer's page and its key in the launcher (`RSReARMedInstaller.swift`, `launch.sh`), and on
    iPhone and iPad. The Linux edition's page has it as one of its own (`LINUX_ONLY` in `rs_settings.py`).
- **The guitar's delay in the sound engine** (four switches, a trial, not released;
  [DESIGN.md](../DESIGN.md#the-guitars-delay-in-the-sound-engine)): built into the game and on the installer's page, and
  never run on a Mac. With nothing set, nothing of it runs. Left: to hear each with a guitar, and to choose which become
  the default and which go. On iPhone and iPad the app reads them from `options.env`, untried.
- **The sound engine's block, and its render when it is needed** (`RS_WWISE_BLOCK`, `RS_AUDIO_ONE_CALLBACK`; trials, off,
  not released; [DESIGN.md](../DESIGN.md#the-sound-engines-block-and-its-render-when-it-is-needed)): written with the
  Linux edition's code, and on the installer's page.
  - Built for the Mac and played on an M1 (MacBook Air, macOS 26.7) on 2026-12-28, with a Real Tone Cable connected, the
    Mac's own speakers, LatencyBuffer 1 and Lower guitar latency.
  - At 64, 55 s of title and menus: the output went on without 9 blocks, all while the game loaded, and none in the last
    30 s. A render took 0.1 ms there.
  - At 32, 110 s with a short song: 19 blocks while it loaded, 2 in the menus and 20 from the tuner on, each 0.67 ms of
    sound. A render took 0.06 ms, and now and then up to 1.1 ms.
  - The guitar was whole and no crackle was heard at either, in a short test. The cable is read by the game's own code.
    An interface or a microphone goes through `audio_chan.c`: a microphone was open beside the cable and its queue kept
    up, but nobody has played through one.
  - Left:
    - the tests, `ctest -R '^audio\.'`;
    - a run at the defaults, which has to sound as before, and one at 128;
    - whole songs at 64 and 32, and a guitar on an interface;
    - why a render at 32 is late now and then in a song. The wait is 0.5 ms there;
    - the order in which Core Audio calls an interface's input and output in one cycle. With the output first, the newest
      guitar sound misses the block, and the delay is a buffer longer than it could be;
    - the guitar's delay measured, against the Linux edition's figures.
- **The guitar input's queue** (new in 1.23.0): the trim's crossfade and Lower guitar latency.
  - Built for the Mac and played on an M1 with a TC-Helicon Blender at 128 frames, LatencyBuffer 1, Metal. Two
    sessions of songs with a guitar, on 2026-12-09, with a build of the Linux branch.
  - With the defaults, 3 slots waited when the engine read (8.0 ms of sound). There were 4 trims, each crossfaded, and
    no empty read.
  - With Lower guitar latency, 2 slots waited (5.3 ms). There were 3 trims, and 2 empty reads in the input's first
    seconds and none after; the queue stayed lean throughout.
  - No click or gap was heard in either, and the 2.7 ms was not noticed by ear.
  - Not reached on the Mac: the lean queue taking its spare back and giving it up again (`lean_again`), which needs
    eight misses; a long session.
  - Since those sessions, the lean queue's wait for a late slot ends by the clock (2026-12-10). It used to count its
    40 µs naps, which last longer than they ask. On an M1, a thread that is not real-time took 2.2 ms for the 1.6 at
    256 frames, and 1.1 for the 0.8 at 128. By the clock, it takes 1.6 and 0.8.
  - Played since, with that change (2026-12-10): a build of the Linux branch on a MacBook Air, with Lower guitar
    latency at 32 frames. In two sessions with `RS_AUDIO_LOG=1`, 2.0 slots waited when the engine read. The first had
    6 trims and 6 empty reads, the second 2 trims and none. Nothing amiss was heard.
  - At 32 frames, though, the lean queue waits 0.2 ms for a late slot, where a slot comes every 2.7 ms. A session at
    32 on Linux missed eight times early on, and kept the spare from then. Until the wait has another rule below a
    slot's size, the advice at 32 frames is to leave Lower guitar latency off, here as there.
- **Guitar input**:
  - the cable screen's Direct Connect button;
  - unplugging an interface while the game runs;
  - a Real Tone cable with this build;
  - the level with a second profile, which counts as calibrated with the first.
- **Two players**: a cable with an interface, and two interfaces. Two inputs have not been played since Player 2's
  saved input became the shared hook. What it hands the game is now memory kept for it, where it was the hook's own
  stack.
- **Calibration and the tuner at any frame rate**: with a guitar above 60 Hz, alone and with two players. The fixes
  came from a player's report: on a 120 Hz MacBook Pro, the Guitarcade's games went round between the tuner and
  calibration. Whether this was the cause is not known.
- **Batched DLC mounting**, with the new loop. Not run:
  - Enumerate with new archives to mount. A rescan with none was run: `147 archives mounted in 3 frames, 0.18 s`.
  - An enumeration started while the flag is held for manifests. The hold then ends and the new archives are
    stepped; this is in the shared source's test only.
  - The song count against a step a frame (`RS_MODS_BUDGET_MS=0`). It was the same with 147 archives in 1.16.0, and
    has not been compared since, nor with a large library.
  - An archive in `dlc/` that brings a shader's hash file. The step's question then goes to the whole file system;
    no such archive exists to try.
  - A package or manifest that doesn't come. The mounting then goes on after 5 s, with a line in the log. The hold
    itself was run, with the loader's pause left at the game's and without. A manifest that doesn't come is in the
    shared source's test.
  - A large library since the manifests, the loader's pause and the file questions became one source with Learn &
    Play. 147 archives gave the lines they gave before.

  What a mounting still costs is the game's own. It reads each archive's table and its song manifest, 2 to 3 ms an
  archive on the game's thread. Each file opened asks the archives mounted before it.
- **The fixes from the code review of 2026-11-09**: six songs played with a guitar since, with no fault; no long
  session.
- **A long run** (`tools/perf/soak.py`, thirty minutes of Nonstop Play on a 2,326-archive library;
  [PERFORMANCE.md](PERFORMANCE.md#a-long-run)): memory, CPU, frames and threads stayed level. What it showed, and is
  left:
  - Each played song's archive stays open, as the game mounts it: 25 more after eight songs. The raised open-file
    limit is for this.
  - rearmed-mods writes a `game note` line for every note to the log: 2 a second here, and 40 a second in Learn &
    Play.
  - Not run: longer than half an hour, a guitar, and Song Stems making stems for new songs (the helper's CPU stayed
    at 1% of a core).
- **The code review of 2026-11-17** (everything since the one before; new in 1.17.0): its fixes passed the suites.
  Each edition was built on them and run once to the note highway with rearmed-mods, RS Companion and songbridge
  loaded. This edition's log had `147 archives mounted in 6 frames, 0.32 s, their songs in the lists 0.10 s later`,
  and 1,460 of the 1,470 file questions alone, as before the fixes. Not played with a guitar. The installer app with
  its fixes was type-checked and not run. No copy was moved or downloaded with the real Steam. What the review found
  and left:
  - The frame rate fixes' hooks have no test of their own; their arithmetic has. Three of their points return from a
    function at its start when a 60 Hz game would not have made the call. What else those functions do each call, and
    what a tuner's miss past the third takes off its hold, has not been read in the game.
  - Batched DLC mounting:
    - The archive a step mounted is asked its file questions by the pointer taken at the mount call, with no
      reference held. A mount that fails and still asks has not been met.
    - An answer to a request made before a mounting ends its hold one manifest early.
    - A request to clear the coordinator's map that comes while the flag is held is dropped, as one is during any
      enumeration.
  - Files a mod serves: a provider gets paths in the game's spelling. A doubled `/` or a `.` is not removed, and one
    file spelled two ways has two identities. One thread closing a served file while another reads it is a use after
    free, where the system gives an error.
  - The installer:
    - With no saved choice, it preselects Learn & Play whenever the Mac game isn't installed in Steam. That no longer
      means the player has no Mac game.
    - Settings and switches… has not been opened since the two newest built-in mods joined it. No game has run with
      those in `settings.env`.
    - A copy stopped before its manifest was written, and then moved to the drive, lands there as real copies, not
      clones.
  - `RS_FPS` with `RS_RENDER_THREAD=0` only turns vsync off. The seam's unit test
    (`tools/ws7/recomp/app/test/build.sh`) is in no suite of `tools/release/scope.py`.
- **Mods**:
  - a file provider that changes what an archive holds;
  - the tuner's reading of a 7-string chart's low B, and a seven-row chord diagram;
  - the colours in other modes (they were checked in one song);
  - the stuck tone that the tone change hook is for, a rare bug that has not been met.
- **The videos' new decoder** (not released): the second FFmpeg patch and the sound's whole first frame
  ([DESIGN.md](../DESIGN.md#video-bink)) were made and tested on Linux, where the Mac game now plays its videos with
  this library. All 394 come out as RAD's library for the Mac makes them. On a Mac, still to do: the build,
  `ctest -R '^bink\.'`, a lesson's video in the game with its sound, and the same on iPhone and iPad.
- **Screen shape**: full screen on a 16:10 or ultrawide screen.
- **Hardware**: Macs and GPUs other than the M2 and M1 MacBook Air, 120 Hz ProMotion displays, sleep and wake,
  unplugging a display, the Retina mouse in songs, and a fresh player's first answer to macOS's question about another
  disk.

## Next work

Being looked into, with no promise of if or when:

- **A third and a fourth player** (new in 1.24.0), a beta, on by default since 2026-12-21. The switch is **Players** in
  Settings and switches, `RS_MODS_PLAYERS`: 4 by default, and at 2 nothing of this is read or run. The game is made
  for two players. The aim: three or four on one screen, each on an input of their own, in Play a Song and Nonstop
  Play, at 60 frames a second. How each built part works: [DESIGN.md](../DESIGN.md#a-third-and-a-fourth-player). How
  to run it: [TESTING.md](../TESTING.md#three-and-four-players-the-options). What is
  [built](#three-and-four-players-built) and what is [left](#three-and-four-players-left) is at the end of this
  section.
- **The open libraries of today** (not released). On Linux the Mac game's libpng is 1.6.59 and its libjpeg is
  libjpeg-turbo 3.2.2, on arm64 through this app's own adapters ([Linux design](../../linux/DESIGN.md#libraries)). Here
  they are the versions the game has, 1.5.13 and 8d, with their known faults. Neither game has such a picture, so nothing
  is urgent. To move: `linux/pictures/build-pictures.sh`'s two in the place of `shims/game/third_party`'s in
  `shims/game/CMakeLists.txt` (the adapters take either libpng). Owed then: `game.difftest.x86_64` with the differences
  the Linux page names, and a run.
- **Strings counted and archives asked natively** (not released), as the Mac game's Linux builds have them, where a large
  library is ready sooner ([Linux design](../../linux/DESIGN.md#libraries)). They are the `text` and `archive` override
  modules. Here they would be two more modules of the app's build. They need a run, and the mounting's time before and
  after.
- **iPhone and iPad** (the work is in [ios/README.md](../../../ios/README.md), none of it released): the Mac game runs
  on an iPad Air. Whether the project takes iOS into `main` and its releases is the maintainer's call.
  - How it got there, for whoever changes it:
    - the Mac shell on UIKit (`ios/mac/rsp_ios.m`, `shims/platform/src/rsp_frame.c`), sharing Learn & Play's UIKit
      part;
    - the game's GNU C++ runtime, which iOS lacks, built natively (`shims/libstdcxx/gnu`). It is tested against the
      system's, and a Mac app built with it (`RC_GNU_STDCXX`) plays a song with the same log
      ([TESTING.md](../TESTING.md#unattended-runs));
    - the game's translation, the Mac build's;
    - the network guard bound to its imports (`tools/ws8/netguard`). The guard's suite checks it, and native code is
      checked for none of them;
    - the launcher's work, done by the app (`ios/mac/rsp_ios_launch.c`);
    - sound through RemoteIO, and no GPU work in the background;
    - the guitar input as the test input's device, fed by RemoteIO, and started again after Siri or the background;
    - saves copied only to an app that has none (`ios/deploy_mac.sh pull` brings them back);
    - touch, with a key bar following the game's current menu, and an icon of the project's own pick.
  - Left:
    - the iPhone and the iPad mini, never tried;
    - a FaceTime call mid-song, an iPad's trackpad or mouse, and Session Mode's and the Guitarcade's playing screens
      hiding the key bar;
    - the game's sound after a reset of iOS's media services. It is silent until the game is started again: its
      graph has to be built again (`tools/ws7/recomp/overrides/src/audio_out.c`);
    - a USB interface plugged in while the game runs (the cable was run), and that on iOS before 26;
    - a way to play on the microphone with a cable plugged in. The choice in iPadOS's Control Center is undone at the
      return to the game ([ios/README.md](../../../ios/README.md#the-mac-game));
    - headphones unplugged while a cable is plugged in: a host test only. With two USB inputs, the other is asked
      for;
    - a game controller, mods built into the app, and a long session's memory;
    - whether a paid account's `extended-virtual-addressing` is worth anything. The free account's
      `increased-memory-limit` was enough.
  - The song folder could be read in place (local, iCloud-downloaded, USB), instead of copied into
    `dlc/ios-import`. A network share may still want the copy (deferred).
- **RSMods**: more of [RSMods](https://github.com/Lovrom8/RSMods)' features on RS Re-ARMed.
- **7-string charts**: left are the tuner on the low B and a seven-row diagram, each looked at on its own.
- **Choosing both players' inputs on the Multiplayer screen**: with **Players** at its default (above), every player
  has an INPUT row on the Multiplayer options (new in 1.24.0). With Players at 2, each player picks through their own
  profile. Whether the row is there for the game's two with the setting off is open.
- **Performance**: what the profile found to work on, with `dsp_fft` and the two Vorbis functions still fenced first
  ([PERFORMANCE.md](PERFORMANCE.md#opportunities-by-expected-payoff)).
- **HDR**, as Linux has it (not released; [its design](../../linux/DESIGN.md#hdr)): stage lamps brighter than white on a
  screen with room for it, a MacBook Pro's or an HDR display's. Not begun here.
  - Shared already: `shims/platform/include/rsp_hdr.h`, with the lift, the end, PQ and the shaders. The Metal core would
    take the formulas into its own shaders, and `platform.hdr` tests them.
  - Left: a `CAMetalLayer` of half floats with `wantsExtendedDynamicRangeContent`, its room from the screen's
    `maximumExtendedDynamicRangeColorComponentValue`, and an end for it in `rsp_hdr.h`, whose 1 is white. In the Metal
    core, the draw that ends the stage, the lessons' videos, which aren't lifted, and a cut at white in the fragment
    functions that draw over the stage (`glClampColor` does it on Linux). For Real glow, the float targets and those
    functions' ends. The same for Learn & Play and the iPhone and iPad app.
  - The switch would be Linux's `RS_HDR`. **Colour**'s Vivid (`RS_METAL_COLORS`) is one of its levels there.
- **The Vorbis decoder and the Kiss FFT both games share on Linux** (`shims/game/src/ak_vorbis.c` and
  `third_party/kissfft-131.2.0`, the override modules `vorbis` and `kissfft`, not released) would do here too. They are
  portable C, and nothing of them is fenced. Learn & Play on the Mac has both files in its build, switched off
  (`win32_vorbis.c` and `win32_kissfft.c` want `-DLP_VORBIS` and `-DLP_KISSFFT`). Owed, on a Mac: the modules in
  `overrides/build.sh` and the app's builds, `linux/test/vorbis_test.c` and `kissfft_test.c` built and run (against the
  game's own under Rosetta), and a song in each game.
- **AES on the processor's instructions**: the `crypto` module's AES (`shims/game/src/crypto_aes.c`) is the reference
  algorithm here. On x86-64 Linux the same file uses AES-NI. There it decrypts the songs' files 5 times, and the
  archives' tables 7 times, as fast as the game's own Crypto++
  ([Linux](../../linux/details/PERFORMANCE.md#zlib-aes-and-7-zip)). On arm64 Linux it uses ARMv8's (not released), which
  Apple silicon has too. For the Mac, iPhone and iPad that form is written and off: `-DRS_AES_ARMV8` in the build of
  `shims/game` turns it on. The test `game.aes` runs it on a Mac. Owed: that test's run, and a song played with it on.
  Whether a song's start would notice is not measured.
- **The 7-Zip archives by today's LZMA decoder** (not released). On Linux both games' are
  ([Linux design](../../linux/DESIGN.md#libraries)). The hook points are in this game's translation too, and nothing
  here uses them. To have it on the Mac, iPhone and iPad: `overrides/mods/sevenzip.c` and the SDK's `LzmaDec.c`,
  `Lzma2Dec.c` and `Asm/arm64/LzmaDecOpt.S` in `overrides/mods/build.sh` (Learn & Play: `build_shims.sh`,
  `ios/build_lp.sh`), over the system's zlib. Owed then: a start with `RS_NATIVE_7Z=check`, whose log says
  `0 different`.
- **The render API on the OpenGL renderer**: the note and highway colours are Metal's alone here. A Mac without
  Metal, or the fallback, has `rs_render_api_version` 0.
  - The Linux edition has the API on OpenGL, in its system OpenGL library (`linux/gl/render_gl.c`). It finds the rule
    at upload, and binds the mod's pixels, in a texture of their own, for the draw
    ([Linux](../../linux/DESIGN.md#renderer)).
  - Here the same would go in front of Apple's OpenGL, in `rsgl.c`'s GL backend or a library like Linux's.
    `rs_gfx.c` already takes the API from the system library where it has one.
- **What a tile-based graphics chip need not move**: Apple's chips draw a pass in memory of their own, as a Raspberry
  Pi's does. The Metal core stores every picture of a pass, wanted or not, and loads each that isn't cleared
  (`mtl_draw.m`). On Linux a depth that a clear is about to cover, and a target that a draw is about to cover, are given
  up first (`linux/gl/tile_gl.c`, not released).
  That took 3 to 6% off a frame on a Raspberry Pi 5
  ([Linux](../../linux/details/PERFORMANCE.md#a-raspberry-pi-5)). Here it would be the load and store actions of the
  core's passes, for Learn & Play too. Not measured.
- **A fault report that waits**: Linux's fault handler sets an alarm of five seconds before it reports. So a report
  that waits on a lock another thread holds still ends the process ([Linux log](../../linux/LOG.md), 2026-12-11).
  - The app's `crash_handler` (`tools/ws7/recomp/app/rc_main.c`) writes its lines with `write` alone. Then it writes a
    backtrace with `backtrace_symbols_fd`, which asks `dladdr` for each frame. It has no such alarm, before the
    system's report.
  - Learn & Play's handler asks it once ([Windows plan](../../windows/PLAN.md#next-work)).
  - Never seen; not looked into.
- **Measured runs** (`tools/perf`, [TESTING.md](../TESTING.md#measured-runs)), for both editions. Left:
  - the free frame rate and the GPU's time by pass in Learn & Play;
  - a check of the GPU's heat before a run;
  - the guitar input from a file, so that notes are hit and no interface is needed;
  - draws and passes a frame, to see that two runs drew the same;
  - a loop of songs that watches the memory for leaks.
- **Linux, arm64 and x86-64**: on x86-64 this game plays, in the Linux edition (new in 1.23.0)
  ([docs/linux](../../linux/README.md)).
  - The game's own code runs untranslated, with a Darwin layer for the 681 symbols it imports from macOS's libraries.
  - It has a shell on SDL 3, the renderer's OpenGL path on Mesa, and sound through PipeWire, PulseAudio, JACK or ALSA.
  - It has the built-in fixes and mods, and an AppImage whose setup takes the game from the player's Steam.
  - On arm64 the setup builds the game on the player's PC, as this edition's does, and Learn & Play too: a beta
    ([its plan](../../linux/PLAN.md)).
- **The videos by the game's own library**: RAD's `libBink2Macx64.dylib` can be translated from the player's game, as
  arm64 Linux did in 1.24.0 ([Linux](../../linux/ARM64.md#video-bink)). FFmpeg's decoder makes the same pictures by now,
  and took half the time there, under emulation. So this stays undone.
- **The menus' pauses with a large library**: Learn & Play's opened Learn a Song and Lessons in 0.5 s with about 2,000
  songs on a Linux PC. Most of that was the game's own JSON code, which it now reads natively
  ([Windows design](../../windows/DESIGN.md#libraries)).
  - This game has the same JSON classes. On Linux it reads them natively too (not released): the override module `json`
    (`tools/ws7/recomp/overrides/src/json_glue.c`), by the rules both games share (`mods/json_values.h`). A save of the
    profile holds the menus up for 54 ms there, 182 before ([Linux](../../linux/details/PERFORMANCE.md#the-menus-pauses)).
  - The Mac's, iPhone's and iPad's builds don't have the module yet, and nothing of theirs has changed. To take it in:
    add it to the modules `tools/ws7/recomp/overrides/build.sh` and `app/build-m4.sh` build and skip, its two memory
    barriers and `%f` (which it writes itself) included, translate the game again, and run it with `RS_NATIVE_JSON=check`
    through the menus. Its pauses are not measured there, and are longer, as its game is translated.
- **The game's busiest functions natively**: Linux has 112 of them as override modules
  (`tools/ws7/recomp/overrides/src`, not released; [Linux design](../../linux/DESIGN.md#libraries)): the walks through
  the scene, the drawing between the calls of OpenGL, the note highway, the particles, small blocks of memory, the
  sound engine's effects and the note detection. This edition translates the same code with the same fences, and could
  take the modules by `overrides/build.sh` and `app/build-m4.sh`. That waits for a first game run on arm64 Linux, and
  for a Mac: to build them, compare them there (`RS_NATIVE_SCENE=check` and the others), and measure `0` against none.
- **One code base for both games**:
  - Shared today:
    - the recompiler with its two front ends, the renderer, CoreAudio and the offline Steam behaviour;
    - the mod loader with its hook points and ABI, the per-game tables, and the built-in fixes that need nothing of
      one game alone;
    - the installer app, the game-file copy and Steam download, the measured runs and the release tools.
  - The largest pieces still written twice:
    - the start-up: `tools/play-native/launch.sh`, in shell, here, and `win-x86/app/lp_main.c`, in C, for Learn &
      Play;
    - the two window shells, `shims/platform/src/rsp_shell.m` and `win-x86/app/lp_window.m`;
    - the two builds, which compile the shared C with different flags.
  - The rest of the parity work is in the [Windows plan](../../windows/PLAN.md#next-work).

### Three and four players: built

Each part has run in this game. The runs were on the test input unless it says otherwise.

- **The sound's data.** What one player has of their own in the sound engine is there twice more: a chain of seven
  buses, four effects and a dozen parameters in `init.bnk`, the input's sound and its four events in `core.bnk`, and
  an entry of the tone manager's settings.
  - `tools/play-native/bank_players.py` copies Player 2's. The menu overlay made for them holds the banks under
    `players/`. A run with the switch opens them in place of the game's.
  - The launcher makes the overlay again at the first start after the setting has changed.
- **Inputs** (`players.c`). A player's input gets a slot with the player's id (6 and 8), a note detector the game's
  two lookups give out, and its sound started with the player's own events. In a run with the test input on four
  channels, both had slots and detectors, and the sound engine read their queues.
- **Profiles.** The game sets four profiles up, not two (the edit group `four_players`), so its lookups answer for
  players 3 and 4. A saved profile is read into one. It is written back to its file by the game's own save code when
  the game saves players 1 and 2 (new in 1.24.0).
- **The Multiplayer options** (`players_menu.c`, with the overlay's pages). A second page for players 3 and 4 comes
  after the game's.
  - Every player has INPUT and OVERRIDE TO MAX beside the game's rows. Players 3 and 4 have PROFILE.
  - PROFILE is who plays. A player with a profile is in, and one at "-" is out (Player 4 only while Player 3 is in). So
    two, three or four play with no count asked (`rs_players_playing`).
  - Players 1 and 2's INPUT is their profile's, and the game saves it. A third and a fourth player's profile and input
    are kept in a file of ours. In runs each row was changed for each player.
  - Player 2's profile is a row here too (`players_signin.c`), and the screen that asked for it is passed by.
  - A microphone can be any input, chosen by its name, for every player. Run on 2026-12-22 with the Mac's own microphone
    among the inputs, its sound on the meter; no notes were played to it.
- **A song for four and for three** (Play a Song; `players_song.c`, `players_scene.c`, `players_view.c`,
  `players_guitars.c`, `players_tones.c`). Four highways, a quarter of the screen each. With three, Player 1 is below
  at full width and the other two above. They are on black, with no room and no headstocks. Each has their own tone
  and their own note detection.
  - Each has the arrangement of the player's PATH, or the one chosen on the song's page. Nonstop Play has no page, so
    there it is the first of the song's of their PATH. The game's own question of each arrangement's kind
    (`arrangement_on_path`) is kept as it makes its two's lists (`nonstop_song_arrangements`), and asked for ours when
    the song comes.
  - Played to the end with four and with three: two leads, a rhythm and a bass on the test input. There were hits for
    the players with a guitar in their channel, and next to none for the one in silence. In the pause menu, each one's
    own note was at the output in turn. The tone changes of the third player's arrangement came.
  - Also run: pause, restart, a second song, ten songs in one run, eight fresh starts in a row, and the way out.
  - Player 4's strings light up as a note comes to them (not released; they stayed dark in 1.24.0). Seen on Linux on
    2026-12-28 in two songs, after a pause and a restart too. The arm64 game has to be translated again for the hook
    points (`part_camera_on`, and `part_strings_light` of the next). It has been on a Mac, but not played there with
    four.
  - At the tuner of players 3 and 4 the peg to turn is red and its string glows, and the strings still light up in a
    song after its pause menu's tuner (not released; neither did in this game in 1.24.0, and both did in Learn &
    Play). In the pause menu's tuner no string is lit but the one to tune. Seen on Linux on 2026-12-28 with four and
    with three on made-up microphones, before a song, from its pause menu twice, and in the song after it and after a
    restart.
  - Those runs were on OpenGL. Since then, ninety seconds of a song each on Metal, with four and with three.
  - With four on Metal, on an M2 and its own 60 Hz screen (1470x956 upscaled to 2940x1912): 60 frames a second, 6.5 ms
    of the game's work a frame, the GPU busy 87% of the time, 70% of a core.
  - The audio thread at `LatencyBuffer` 1 makes a buffer in 0.56 ms in the middle with four, and 1.0 ms at the most,
    of the 5.33 it has (two on OpenGL: 0.3 and 0.8). No buffer came late. Those costs are from before the closer view.
  - On Metal since: the notes hit, a second song, songs to their end, and Nonstop Play with four and with three, from
    song to song and out of it.
  - Played with real guitars since ([Left](#three-and-four-players-left), 1); not on a chart with more than six strings.
- **The menus for more than two** (`players_menu.c`, the overlay's pages).
  - A saved profile is one player's. PROFILE passes over a taken one, and a player of ours is out when player 1 or 2
    signs in with theirs.
  - The Multiplayer menu locks what is for two (Session Mode, Head-to-Head, Duet).
  - Swap Cable Assignment is for two Real Tone Cables. It is off unless players 1 and 2 are both on one and two are
    there, in Learn & Play too.
  - The input meters of players 3 and 4 show their own inputs, and a long input name keeps clear of them.
- **The tuner** (`players_tuner.c`) is shown twice before a song, for players 1 and 2 and then for 3 and 4, with their
  names, inputs and own necks. It comes in the same pairs from the pause menu, both pairs' headstocks whole there and,
  with three, the fourth's half empty (new in 1.24.0). The switch for a bass works for each pair.
  - Each turn has the lines of its own pair's tunings at its right (the overlay's edit of the tuner's movie,
    `edit_tuner`). Seen with four: the second turn's lines changed to players 3 and 4's. With three, the second turn's
    line of the fourth is emptied. That one is not seen yet: the run of three since the last part of the change (the
    stage told to show its data again) was not made.
  - Calibrate in their turn opens the calibration page for players 3 and 4 (with three, Player 3 alone), with their
    names and inputs. It writes its result into their profiles in memory. Back at the tuner, it is their turn again
    (new in 1.24.0).
  - Run on the test input's calibration signal with four: the page, its names, both inputs' levels set together, the
    page closing by itself, and the way back to their turn and the song. A level that is right for a guitar needs a
    guitar.
- **The mixer** (`players_mixer.c`): a guitar and a bass volume for each of players 3 and 4 too, muted while they have
  no input.
- **The pause menu's small tuners** (`players_pause.c`, the overlay's edit of the menu's movie): one for each player
  at its bottom left, Player 1's at the top, each on its player's own input.
- **The names in the pause menu** (`players_names.c`, the overlay's edit of the panel's movie): each player's name,
  and the icon of a path and an input, at the top right of their own highway. The pause menu's tuner keeps the pairs'
  names.
- **The view where highways are side by side** (`players_camera.c`; **Highways side by side** in Settings and switches,
  `RS_MODS_PLAYERS_VIEW`).
  - *Optimized*, the default: a piece of the neck 9.5 frets wide by the nut, which fills the quarter. It stays in one
    place on the neck until the hand leaves it, with the camera straight in front of it. A part that goes to and fro
    along the neck is shown whole in a larger piece, not followed.
  - *Normal*: the game's own view, whole and smaller.
  - The optimized camera now keeps the strings level and opens out for both ends of a jump, with up to 5% extra stretch
    (new in 1.24.0). The measurements below are from before that change.
  - A replay of the optimized view's choices on the 1,168 charts of the test library, with the neck's fret places as the
    game has them. The lower two quarters are those of a song for four.

    | | Upper two quarters | Lower two quarters | The view before it |
    |---|---|---|---|
    | The piece of the neck by the nut | 9.5 frets | 8.3 frets (0.87 as large) | a piece of the game's picture, 1.2 times as close |
    | Moves a minute | 1.91 (half the charts under 1.75) | 2.05 | 1.95, by the same count |
    | Still | 94% of the time | 94% of the time | |
    | A larger piece | 11% of the time | 11.5% of the time | 17% of the time |
    | The frets played not whole in the picture | 0.2% of the time | 0.4% of the time | |
    | A played fret's width in a quarter of a 2560-pixel screen | 118 pixels on average, 135 by the nut | 134 pixels on average, 155 by the nut | 111 pixels by the nut, fewer up the neck |

  - The lower two quarters have no bar over them, only the lyrics at the left. Their highway's far end was a quarter
    of the way down, whatever was played there (a bass, a left-handed player, strings upside down). So theirs is the
    smaller piece, up to under the lyrics, with the same places and moves as the upper two.
  - The view before it was anchored at the picture's bottom, with the camera left to the game. The upper 40% of a
    quarter was empty, and after a far move the picture was taken from the side for seconds.
  - Seen in runs of a song that goes along the whole neck (Are You Dead Yet?), with four in this edition (Player 4 a
    left-handed bass, in the lower right) and in Learn & Play: chords' names clear of the phrases' bar and whole by
    the nut, the lower two up to under the lyrics, and nothing slanted. The normal view was seen with four in both.
    With three, the optimized view was seen in this edition, before the last change of the height and of the room by
    the nut.
  - An earlier run of four on Metal, on the same M2, before this view: 60 frames a second, 6.6 ms of the game's work a
    frame, the GPU busy 88% of the time, no frame late. Not measured again.
- **The song's page** (`players_arrangement.c`): a button for each of players 3 and 4, as Player 2 has, and every
  player's arrangement in words on their button ("OTHER ARRANGEMENTS PLAYER 3: Rhythm").
- **The results** (`players_results.c`): the page comes again for players 3 and 4.
- **Between the songs of Nonstop Play** (`players_nonstop.c`): the game shows the played song's mastery and accuracy of
  Player 1 alone, with two playing as well. Here they are each player's in turn ("P1 MASTERY", "P2 MASTERY" and so on).
  - The game's sums over the whole of Nonstop Play are shown in a game for one only, and are left as they are. Players 1
    and 2's have nothing of anybody else's in them, and none are kept for players 3 and 4.
- **What players 3 and 4 choose** (`players_saved.c`) is there in the next run. Who plays on which input is in
  `players.txt` in the app's home. The rest is in their profiles, which are written (above). The file of each is kept
  beside it before its first write of a run, as `.before-players`. The Steam originals are never written.
- **Their mastery** is there in the next run too, in the same file, by profile and arrangement. A song's results start
  from what the profile reached as player 3 or 4, or from the profile's own when that is more.
- **The text and the look** (`players_text.c`, `players_skyline.c`, `players_colours.c`): the title and the lyrics
  between the rows, a tone's name in its player's part, one skyline along the top, and each profile's own string
  colors.

### Three and four players: left

1. **More players' word.** Played with real guitars, Real Tone Cables among the inputs, by 2026-12-21, with no log or
   figures kept here. The runs described above were on the test input, whose channels are in step and clean. Wanted
   from the beta:
   - which mixes of devices work: an interface with four inputs, more than one device, a microphone.
   - a chart with more than six strings.
   - the view judged by players.
2. **The difficulty players 3 and 4 have reached in a song.** The game keeps it in the profile in memory, by the
   player's number.
   - At a song's end, 0x1004251f0 writes `DynamicDifficulty` of the profile (`SightReadingLevel`,
     `SightReadingExperience`, and under the song's key `LevelUpThreshold`) and of the song's entry in `Songs`
     (`Phrases`, by a phrase's name its `Diff`, `Inc` and `Avg`; `LevelUp`; `Avg`). 0x100423970 reads them as a song
     begins.
   - Their profiles are written now (3), so whatever the game puts there for players 3 and 4 is kept.
   - Read in the game's code only. No run has looked at whether it writes them for a player past two, or whether a
     second song starts higher.
3. **Their profiles written** (new in 1.24.0). What players 3 and 4 change (the options' rows, the mixer's volumes, their
   calibration) is in their profile in memory. It goes to the profile's own file in the app's copy of the saves by the
   game's code, after each save of the game's for players 1 and 2 (`players.c`).
   - `players.txt` keeps the choices of profile and input. It also keeps the songs' statistics, which the game keeps
     in no profile but its two players'.
   - Run with the test input: Player 4's rows changed on the options were written at CONTINUE. They were there in the
     next run, read from the file alone.
   - Left: a run that changes a volume, and one with a song's end.
   - A profile chosen for a player who had another in the same run is read over that one's entry. What the first has and
     the second lacks stays in it. So such a profile is not written in that run (the log says so), and what the player
     changes after the switch is lost. Left: the entry made empty with the game's own defaults before each read, as the
     game does at a sign-in, which wants a game run to check.
   - A failed write in the second of an earlier good one is taken for written, as the file's time is in whole seconds.
4. **The other editions.**
   - **Linux**: the code, the tables, the setting and the overlay's making are there. It is built, its checks passed,
     and it was played on x86-64 Linux, with Real Tone Cables too ([Linux
     plan](../../linux/details/PLAN.md#next-work)).
   - **Learn & Play**: all of it, from the same code and its own tables ([Windows
     plan](../../windows/details/PLAN.md#next-work)). Run on test signals: Play a Song with four (to the song's end
     and its results) and with three, Calibrate and Nonstop Play with four, and the two views of highways side by side
     with four. Their strings' colours come by mid points, where that game works them out in place.
   - iPhone and iPad refuse the setting.
5. **Nonstop Play's arrangement for players 3 and 4** (new in 1.24.0). Until 2026-12-19 it was Player 2's, on a neck of
   their own path. So a bass player's highway had a guitar's notes, those of the fifth and sixth strings drawn off its
   four as long lines.
   - Now it is the first of the song's arrangements of their path. Run with four, a bass among them, three songs in each
     edition.
   - A path changed between two sessions counts for a second one that starts with the same song (run on the Mac
     2026-12-21: Player 3 from Lead to Bass).
   - Left: the game's own two get a favourite of theirs before the first (0x100039580), and keep to Nonstop Play's
     tuning filter (0x100039710). Ours get neither. A song with no arrangement of a player's path leaves them on
     Player 2's.
6. **From the review of the code** (2026-12-18), known and left:
   - Read in the code, with no fault seen in a run:
     - `players.txt` is passed over whole, and written anew at the next change, when a line in it is longer than the
       reader's buffer (a file changed by hand).
     - The copy `players_song.c` keeps of the session's last song for players 3 and 4 is made once a run, and lives to
       its end.
   - Tests: `test_players_tuner.c` has four playing alone. No test switches a profile mid-run with a write of the first
     between.
   - An input asked for that isn't there, or is another player's, leaves the profile's mode as it was. The tuner
     counts the player as one to tune, so their notes can count as missed.

Not to be done: a camera a player can change. Left as they are: the lyrics with three players, which touch the chords'
names over Player 3's highway, and the text other mods draw where two players have it (rearmed-mods' Current Note, key
and song timer), which is that project's.

## Risks

1. **Steam updating the Mac build**: the tables match one image (`image_sha256` in
   `tools/targets/mac-x64/target.toml`). A new build of the game means new tables before it can be built. The
   install's own copy of the game files keeps an existing install playing.
2. **OpenGL on macOS**: Apple has deprecated it. Metal is the default, so a removal would cost only the choice and
   the fallback.
3. **Renderer fidelity**: GL semantics on Metal. The game's scenes were checked for 1.3.0. Mods that draw with
   OpenGL need the overlay API.
4. **Hardware coverage**: checked on one Mac, with some runs on a second. Other GPUs, ProMotion displays, and sleep
   and wake are not checked ([Open issues](#open-issues)).

## Decisions

- **Static recompilation at build time, from the user's own copy.** Nothing of the game is shipped.
- **Offline by design.** The offline Steam layer, the offline online layer and the network guard are in force on
  every launch.
- **Metal by default**, as OpenGL is deprecated. OpenGL is kept as the choice and the automatic fallback.
- **Every native reference to the game by name goes through `tools/targets`**, so a change is written once for
  every target.
- **A built-in fix that needs nothing of one game alone is one source for both editions**, written as a mod is
  (`tools/ws7/recomp/overrides/mods/mods_shared.c`, `framerate.c`). The rest is each edition's own.
- **No Rosetta and no Homebrew in the install.** The game image is decrypted statically, and the build uses Apple's
  command line tools and its own Python packages.
- **The user's installed game and saves are only read.** The native build keeps its own copy. A game Steam
  downloads for the installer goes to Steam's own download folder. The installer links that folder to another disk
  when the user chooses one.
