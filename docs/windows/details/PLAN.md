# Windows port: status and plan, in full

The short version: [PLAN.md](../PLAN.md).

The Mac port's plan: [Mac plan](../../mac/PLAN.md). How things are checked: [TESTING.md](../TESTING.md). The
measurements: [PERFORMANCE.md](PERFORMANCE.md). Earlier releases are in git and on the
[Releases](https://github.com/bbelgg/rs-rearmed/releases) page.

## Status

What the edition does today, in the order of the [Mac plan](../../mac/details/PLAN.md#status). An item that says "as
the Mac edition" is described there. What has not been tested is under [Open issues](#open-issues).

**The game**

- **Released**: `VERSION` says which release this is. An item marked as not released is on `main` only.
- **Checked on**: one Mac (M2), with a 75 Hz external display and the built-in Retina screen.
- **Works**: the game offline, with the Uplay screens skipped. Songs to the end, Score Attack, the Guitarcade, Session
  Mode, Nonstop Play, the video lessons and the Tone Designer. Custom songs and DLC. Enumerate, EXIT GAME and
  Refresh Game Files. Command-Q and the close button, in 0.3-0.5 s. The built-in fixes, with no intro screens or Auto
  Save warning.
- **Performance**: a song holds the display's rate: 60 fps on a 60 Hz display, 74.9 on 75 Hz. It takes 51.7-53.5% of
  a core and 1.38-1.39 GB. That is about the CPU of the original under Rosetta. The Mac edition takes 44.4-45.9% and
  1.26-1.28 GB ([PERFORMANCE.md](PERFORMANCE.md#toward-the-mac-edition)). The title is up in about 7 s. Guest memory
  doesn't grow over songs in a row.
- **Rocksmith 1 songs**: by the Mac edition's rule and code. The DLC pack's songs show for the DLC that count as owned
  (new in 1.17.1). A copy or refresh finds those from Steam and its files. One was found by a search and played to the
  note highway with its DLC counted as owned. Without that, it wasn't listed. In 1.17.0, all of them showed while the
  CDLC skip was on.
- **Two players**: a song with each player on their own input, as the Mac edition.

**Sound and input**

- **Guitar input**: a Real Tone cable device (a virtual one named like the cable), the microphone, and other
  interfaces through Direct Connect. Every channel is in the input list. Input channel and gain, and calibration that
  can boost.
- **Output**: follows the system's default.
- **Game Mode**: the app's category is music, as the Mac edition.
- **Trackpad scrolling**: lists scroll with a trackpad, and always have. The pixels add up into steps
  (`rsp_scroll_steps`, shared with the Mac shell), so both editions move the same number of rows for the same swipe.

**Picture**

- **Renderer**: Metal only, through the Mac edition's renderer. A window, full screen, Retina.
- **Screen shape**: the game draws at its screen's or window's own shape, with no bars, as the Mac edition. The
  original fits a 16:9 picture into the screen ([DESIGN.md](../DESIGN.md#screen-and-window)). A window resized in
  Windowed mode becomes the game's resolution. `RS_WINDOW_ANY_SHAPE=0` keeps the original.
- **Retina, colour and a sharper picture**: as the Mac edition. The renderer is shared.
- **Sharpening** (new in 1.21.0): `RS_METAL_SHARPEN`, as the Mac edition. Compiled, not run yet.
- **Performance overlay and low latency** (new in 1.20.0): `RS_METAL_HUD` and `RS_METAL_DRAWABLES`, as the Mac
  edition, from the same header (`shims/platform/include/rsp_layer.h`). Compiled, not run yet.
- **The tuner's red peg** (new in 1.18.0): as the Mac edition, from the renderer's rule for a draw that samples its own
  target ([DESIGN.md](../DESIGN.md#direct3d-9)). Before the rule, the tuner also turned purple with a back buffer of
  1102x717 or 1104x718, in 9 of 10 runs at those sizes. With the rule, five runs at 1102x717 and one at 1470x956 show
  the tuner as it should be.
- **Render scale** (new in 1.18.0; above 100% new in 1.22.0): `RS_METAL_SCALE=N`, as the Mac edition, from the same
  header. The desktop the game sees, and a resized window, are at N%. 50% (a 735x478 frame) was played full screen on a
  1470x956 Retina screen to a song's note highway, and is fine. Above 100 (more pixels, scaled down to the screen's when
  there are more than it has) has not been run in this game.
- **In the game's menu** (new in 1.20.0; SHARPENING and the rows that take effect at once new in 1.21.0): OPTIONS →
  ADV DISPLAY SETTINGS lists eleven of the picture switches after the game's own rows. They are the Mac edition's
  thirteen without RENDERER and MULTITHREADED GL ENGINE, as this edition has Metal only. A change is saved to
  `options.env` ([INSTALL.md](INSTALL.md#settings-and-switches)). SHARPENING, ANTI-ALIASING, TEXTURE FILTERING and
  COLOR take effect at once (not yet run here); the others at the next start. Played on a test build: the rows, their
  values, FRAME RATE's slider, ANY WINDOW SHAPE's checkbox, LOW LATENCY greyed at a fixed frame rate, and a change saved
  and set back. Not tried: dragging the list's scroll bar with the mouse, a switch set for the session, and the
  installed app's next start with a changed row.

**Built-in fixes** (the Mac edition's, on this game's own functions and with the same switches:
[DESIGN.md](../DESIGN.md#built-in-fixes-and-mods))

- **Switched off in the installer**: as the Mac edition. `lp_settings.c` reads `learn-play/settings.env` and
  `learn-play/options.env` (new in 1.17.0) before anything reads a switch. It logs what it used at the top of
  `last-run.log`, as the Mac launcher does.
- **Memory in a long session** (new in 1.17.0): the game no longer grows by about 5 MB a minute while a song plays.
  Present empties an autorelease pool of the game thread's each frame. Before, the Metal backend's render encoders and
  replaced buffers stayed for the whole run ([PERFORMANCE.md](PERFORMANCE.md#a-long-run)).
- **Batched DLC mounting**: the loop waits for each mount to finish, so every archive of a large library is mounted.
  "Enumerating downloadable content..." stays until every song is in the lists. A large library mounts in half the
  time (new in 1.17.0), as in the Mac edition and from its source:
  - the asset loader thread doesn't pause 10 ms between files while archives are mounted;
  - the flag is held for manifests still to come;
  - a step no longer asks every mounted archive for the shader cache's files.

  With 2,250 archives, 2,100 of them the Mac edition's through a mod, the text used to show for 42 s, and a search
  right after it found 1,494 of 1,977 matches. Now the text and the last song end together after 20 s. 150 archives
  take 0.6 s.
- **Calibration and the tuner at any frame rate** (new in 1.16.0): as the Mac edition, from the same source, with this
  game's eight points.
- **Skip Tuner in the Guitarcade** (new in 1.16.0): as the Mac edition, from the same source, with this game's point.
- **The white loading screen and Learn a Song's long songs** (new in 1.21.0): as the Mac edition, from the same
  source, with this game's points. Not run in the game yet.
- **A lock on the menus' sound parameters** (not released): as the Mac edition, from the same source, on this game's four
  functions. Run on Linux, not on a Mac yet.
- **Learn a Song's scroll bar** (new in 1.18.0): as the Mac edition, by the same overlay. This game's song list is the
  same file. The other lists, and a bar for those that had none (new in 1.18.0): as the Mac edition, by the same rule.
- **A fixed frame rate** (new in 1.16.0): `RS_FPS=N`, the installer's Frame rate, with the Mac edition's rule and clock
  (`shims/platform/include/rsp_fps.h`). Vsync is off, and a frame comes every 1/N s, whatever the display's rate.
- **Shared with the Mac edition** (new in 1.16.0): these are the Mac's source (`overrides/mods/mods_shared.c`,
  `framerate.c`): the switches, the log (its lines start `[rs-mods] `, as the Mac's), the start, the intro skip, the
  song ownership during a mount, Player 2's saved input and the frame rate fixes. So is what the batched DLC mounting
  does around its steps (new in 1.17.0). DESIGN.md says what stays this port's own, and why. For Player 2's saved
  input, this game's `input_bind` is a hook point: the Mac's call, with its second argument folded away. The shared
  hook frees the name's text, which this port's own version left behind, as the Mac's did.
- **By name** (new in 1.16.0): `win32_overrides.c` names every function, global and field of the game through
  `tools/targets/win-x86`, as the Mac's overrides do through `mac-x64` ([DESIGN.md](../DESIGN.md#per-game-tables)).
  The list of functions it replaces is a table too (`names/overrides/win32.list`), and the translation's skip file is
  made from it.

**Installer and game files**

- **Installer**: the Mac edition's GUI installer. It has Steam download the pinned Windows build and the account's
  DLC.
- **The installer updates itself** (new in 1.17.0): as the Mac edition. It is the same app.
- **Where the game files are kept**: as the Mac edition, by the same code.
- **The download code is shared with the Mac edition**: the Steam steps, the room check, the link to another disk,
  Steam's log and the wait are in `tools/play-native/gamefiles.py`. The Mac game uses them when it isn't installed in
  Steam. `lp_install.py` keeps this game's figures.
- **The game image**: unpacked on the Mac from the user's own exe with the release's seed, or made from a capture for
  a build without one ([win-x86/unpack](../../../win-x86/unpack/README.md)).

**Mods**

- **Loading and hook points**: 25 of the Mac's 28 hook points for mods. The latest released is `si_io`, a guitar
  input's buffers before the game has them (new in 1.18.0). The Mac game's CoreAudio input function has no counterpart
  here, so the capture stream runs the hooks. The overlay API, the render API, the `mods/` folder and one mod ABI with
  the Mac ([DESIGN.md](../DESIGN.md#built-in-fixes-and-mods)): `rearmed-mods.dylib` runs as the same file. No mod code
  runs without the network guard.
  - **The three not here** are among the seven new with the Mac's work on inputs and players (new in 1.24.0). This
    game has them in place. The other four of the seven, `input_list` (not released), `mp_options_select`,
    `mp_main_select` and `mp_main_back`, are here.
  - **For a third and a fourth player** (new in 1.24.0) there are 168 more, and 130 of them have an address here. The
    other 38 are functions of the Mac's that this game has inlined or in another shape. Their work is done here by
    names of that shape, edits or mid points (`string_colour_at`'s by the mid points `colours_player1` to `19`).
- **Files a mod serves**: as the Mac edition, through the Win32 seam's file calls.
- **Edits and mid points, and 7-string charts**: as the Mac edition, with this game's tables
  (`tools/targets/win-x86/edits.map`, `mids.map`). The points that are the Mac's own are `none` here. Also as the Mac
  edition, new in 1.21.0: native charts, eight-string guitars, extended basses and local co-op. Two groups are this
  game's own: `seven_glow` and `seven_barre`.
- **What the game names for mods**: as the Mac edition, with these differences:
  - The palette textures are BGRA here, so their hashes differ from the Mac's.
  - The note the game hears and the note counts are reached as RSMods reaches them on this game: the counts from the
    UI manager, and in Score Attack by its own names.
  - The Mac's names for its game's own route, `game_root_state` to `component_type`, are unsupported here (new in
    1.19.0).
  - The hooks on the tone change and on the song lists' names are wrapped at the functions RSMods patches.
- **Your own plug-in** (rearmed-mods' ToneHost add-on): played with Helix Native at 64 frames, as on the Mac. Its open
  work is kept with it.
- **The tables** (`tools/targets/win-x86`): every name has an entry, and `check.py` covers both targets. Most symbols
  and offsets are read from the Windows code. The map says why for the rest: inlined, folded or specialised by LTCG,
  or no counterpart. 205 names have `custom` conventions (LTCG register arguments), which their overrides read by hand.

**iPhone and iPad**

- **iPhone and iPad** (experimental, not released, built from a clone: [ios/README.md](../../../ios/README.md)): the
  game, seam and renderer compiled for iOS. It is played by touch, with a key bar that hides in a song, and takes
  guitar input from the Real Tone Cable or an interface. It was run on an iPhone 15 Plus with a free Apple account,
  built without the two entitlements (`LP_IOS_BASIC=1`), before the app became shared with the Mac edition. Since
  then it is compiled (`ios/check.sh`) and not run on a device. The deploy leaves `dlc/` out unless asked
  (`LP_IOS_DLC=1`; new in 1.24.0). Songs go into `game/dlc` with the Files app or come from the song folder, as in the
  Mac edition; not yet tried with this game on a device. The Mac edition's counterpart, run on an iPad Air:
  [its plan](../../mac/details/PLAN.md#status).

**Linux**

- **x86-64 Linux** (new in 1.24.0): plays. The Linux edition's installer sets this game up and builds it on the
  player's PC, with this installer's steps and tools. It has the same Win32 layer. The D3D9 layer draws through the
  renderer's OpenGL path, and this audio layer runs on the Linux edition's sound. Where it stands:
  [the Linux plan](../../linux/details/PLAN.md#status).
- **The videos on Linux** (not released) are native: FFmpeg's decoder, in a library of its own, in the place of the
  translated `bink2w32.dll`. Its pictures are the DLL's, bit for bit, in every video of the game
  ([design](../DESIGN.md#video-bink)). Played on the Bazzite PC (2026-12-24): the credits, and two lessons' videos, one
  to its end, paused, resumed and left. The Mac, iPhone and iPad still translate the DLL.
- **arm64 Linux**, a beta (new in 1.24.0): the Linux edition's arm64 AppImage sets up this game or the Mac one. This one
  is tested on a Raspberry Pi 5 and an M1 MacBook Air with Fedora Asahi Remix
  ([the Linux plan](../../linux/details/PLAN.md#status)).

## Open issues

**Faults and limits**

- **Two videos ended the game** where the DLL is translated, as on the Mac: lesson 8's `ge_video_8i.bk2` and the credits
  (`rc_fail: jump table at 0x12028b3e`). The translator found eight of the eleven cases of a switch whose index is
  masked and then added to. It finds all of them now (`xlat/jumptab.py`, not released). With the DLL translated so both
  videos decode to their ends on Linux, and the credits played in the game there. On a Mac neither has been played since.
- **The white loading screen can still stay**, when the game's loading threads are much slower than the rest. With 10
  microseconds added to each `tolower`, 2 of 2 test starts on Linux never reached the title. The log had no
  `menu load:` line, so the built-in fix for that screen did not come into it. Starts pinned to one core were fine, and
  no normal start has shown it. Seen without the native CRT functions, and not looked into further.
- **The native Vorbis decoder and Kiss FFT on the Mac** (not released): `win32_vorbis.c` and `win32_kissfft.c` are in
  the Mac's build too, and run the game's own there. What is owed is in [the Mac plan](../../mac/details/PLAN.md).
- winmm's device names stop at 31 characters. On that fallback path, a long interface name can lose its channel.
- **A JPEG picture would end the program**, except on Linux (native there, not released). The translator reads one word
  too many of a jump table in the start of the game's Huffman decoder (0x199eba0: the switch at 0x199ef56), and leaves the
  function out. Neither the game nor any of 2,242 custom songs has a JPEG, so nobody meets it.
  - That word is one of those in `tools/targets/win-x86/false_relocs.map`, which only look like addresses. A build without
    the dead code, as Linux's is, knows them, so it has the function, and it agrees with the native one. The Mac's will
    have it with `RS_BUILD_ONLINE=0` (below).
  - The table's own bound applied (`xlat/x86_32.py`: `_jt_resolve`) does it too. 53 other functions have such a table;
    there the words too many only add cases that nothing reaches.
- **A large library's mounting time**: 2,250 archives take 19 to 20 s here, 8.6 ms each. The Mac edition takes 2.3 to
  3.3 ms an archive. Three things differ, none of them measured apart:
  - 2,100 of these archives are the Mac edition's, which a mod serves in this game's form as they are opened.
  - This loop waits for each archive's file to be closed, by a thread of the game's. The Mac's waits on the game's own
    queue of packages (`dlc_package` and `dlc_package_queue`, not matched here).
  - A frame of the mounting took 87 ms, 50 of them the loop's budget.
  - On Linux, with the look-ups in archives native and more (not released), 1,949 of this game's own take 1.7 s
    ([Linux performance](../../linux/details/PERFORMANCE.md#learn--plays-route)).
- **What started the purple tuner** was not found. The loop it grew in is gone: the glow's blur no longer reads its own
  last frame. But what first put purple into the glow's texture, at its right edge, is not known. It happened at a
  1102x717 and a 1104x718 back buffer, not at 1280x720 or 1470x956, and nothing the game drew there explains it. The
  red peg has not been compared with the game on Windows.
- **The white loading screen and Learn a Song's long songs** have fixes that have not been run in this game: the menu
  movie's request asked for again (`RS_MODS_MENU_RETRY`), and four alternate arrangements on the page
  (`RS_MODS_ARRANGEMENTS`). The page shows four alternates at a time, and the arrow keys and the wheel scroll the rest;
  Page Up and Down don't ([the Mac plan](../../mac/details/PLAN.md#open-issues)).
- **The lock on the menus' sound parameters** (`RS_MODS_SOUND_LOCK`, not released) has run on Linux alone. A build and
  its check are owed on a Mac ([the Mac plan](../../mac/details/PLAN.md#open-issues)).
- **A tone's sound banks and the archives of a long sitting** (`RS_MODS_TONE_BANKS`, `RS_MODS_LONG_PLAY`, not
  released) have run on Linux alone too, and the same is owed for them.
- **Two crashes seen once each**: one on the stage at the tuner skip (`lp: signal 10: guest address 0x0`), and a fault
  at guest address 0x168 before it. Neither has come back.
- **A song ending a few seconds in**: with the machine heavily loaded by other builds, a song went back to its page
  soon after it started, in most runs. The profile was saved as at a song's end, and there was no game exception
  (`RC32_LOG_RAISE`). Not looked into further.
- **Two COM object tables**: the D3D9, audio and Steam faces share the seam's thunk cells, vtables and guest memory
  (`win32_guestobj.c`). But the audio and D3D9 faces still each keep their own table of objects and their own
  `IUnknown`. D3D9's also has internal references and forwarded counts.
- **CPU and memory**: more than the Mac edition on the same route
  ([PERFORMANCE.md](PERFORMANCE.md#toward-the-mac-edition)). The memory order costs about 1 ms a frame at the
  display's rate ([PERFORMANCE.md](PERFORMANCE.md#memory-order)).
- **Shaders the list doesn't have**: the corpus has the programs seen in runs. The Guitarcade's games wait for a guitar
  at calibration, so it has only their effects, and it has one venue of Venue Mode. Run them with `LP_SHADER_LOG` and
  add them ([TESTING.md](../TESTING.md#shaders-of-a-run)). A program not in it stalls about 0.25 s the first time.
- **After a macOS update** the first play compiles again unless the warm-up is run again. The Mac edition does it at
  its next start when safe load is on. Here it would be `rs_gfx_prepare` at context creation, with a line on the black
  window.
- **One DLC archive differs between depots**: one name (`notegew2_p.psarc`) has two versions, 2 bytes apart. The copy
  keeps one. What the bytes do has not been read.
- **Song archives per platform**: this game reads the PC archives (`*_p.psarc`), and RS Re-ARMed has no converter
  ([Mac plan](../../mac/details/PLAN.md#open-issues)).
- **A new exe build** needs a loaded copy of the game for its relocation sites. Nothing reads them out of the capture
  VM yet.
- Fixed function not implemented (logged once): vertex blending, sphere maps, bump mapping, user clip planes, point
  sprites.

**Not tested or not done yet**

- **Seven-String's frame edits against their functions' ends**:
  - The Mac table's WC1 grew a function's frame without giving it back at its end. That crashed the Linux edition
    mid-song. WC1b mends it for the Mac game (new in 1.23.0).
  - This game's four frame edits (NGP `0x01365243`, PUBNL `0x01067b03`, RQ1 `0x01339533`, WC1 `0x013f60b3`) haven't
    been read against their functions' epilogues.
  - One that ends with `mov esp, ebp` needs nothing more. One that ends with `add esp` needs its partner.
- **The wait for the screen**, on the Mac, iPhone and iPad. Present asks for its drawable once the game has drawn the
  frame, and waits there until one is free (`nextDrawable` in `rsmtl_gfx_present`). The finished frame lies while it
  waits, and the game has read its keys and its song's clock before. The Linux edition waits at the end of Present
  ([Linux design](../../linux/DESIGN.md#screen-and-window); not released). To be measured on a Mac first.
- **The notes against the music**, on the Mac, iPhone and iPad (not released). The Linux edition has it. What
  changes here stays off until someone has tried it:
  - `RS_AUDIO_WAKE=1`, with `ExclusiveMode=0`. The highway should then move as evenly as with `ExclusiveMode=1`, and
    `RS_AUDIO_LOG=1` says every five seconds how far ahead of the device the game writes, with no underruns
    ([DESIGN.md](../DESIGN.md#audio)). If it does, it becomes the default (`wa_host_wakes_polls` in `wa_coreaudio.c`).
  - `RS_NOTE_TIMING`: [the Mac plan](../../mac/details/PLAN.md#open-issues).
  - The four switches of [the guitar's delay in the sound engine](../../mac/DESIGN.md#the-guitars-delay-in-the-sound-engine),
    a trial: [the Mac plan](../../mac/details/PLAN.md#open-issues). The smaller blocks of the sound engine
    (`RS_WWISE_BLOCK`) are the Mac game's alone.
  - The notes drawn as the Mac game's lie against the music. The stream's part of the figure is shared
    (`wa_render_ahead`). Core Audio's part has to be written, as `lp_audio_notes_early` is for Linux.
- **The published installer**: recent releases' installer hasn't been run, nor a full install from the tag. The
  install scripts and test installs were.
- **The installer's update of itself** (new in 1.17.0): as the Mac edition
  ([Mac plan](../../mac/details/PLAN.md#open-issues)).
- **Game files**: the Game files choice and the move of the copy, by hand on this edition. A download from the real
  Steam since the download code moved into `gamefiles.py`.
- **The Mac's build without the dead code** (not released): Linux's leaves out what the game can't reach, a quarter of
  the C ([DESIGN.md](../DESIGN.md#what-the-build-leaves-out)). The Mac's has everything in it, as before. On a Mac,
  `RS_BUILD_ONLINE=0` does the same for `learn-play.sh`. Somebody has to build it there, run the suites and play every
  screen of [the run without the dead code](../TESTING.md#a-build-without-the-dead-code). Then `leaves_out` in
  `win-x86/install/lp_build.py`, and the two build scripts, can do it by default, with **Build the old online code too**
  in the installer's Advanced settings. The iPhone and iPad app's build takes the same switch
  (`RS_BUILD_ONLINE=0 ios/build_lp.sh`), and hasn't been tried with it.
- **The Mac's build side by side** (not released): Linux's builds the game and the DLLs at once, the largest file first
  and by the free memory ([DESIGN.md](../../linux/DESIGN.md#installer-and-build)). The Mac's goes one image after
  another, as before. `lp_build.Crew` is the Mac's to take too: `Builder.crew`, with what clang takes there, tried on a
  Mac of 8 GB and one of more. What the Mac's setup has of the same work, and nobody has run there yet, is a
  translator and a maker of the code image that take a fraction of the time. The translator writes the same C, and the
  image is checked by its SHA-256.
- **Batched DLC mounting**, not run with the new code:
  - a library of thousands of this game's own archives (the large one here is mostly the Mac edition's, through a
    mod);
  - Enumerate with new archives to mount;
  - an enumeration started while the flag is held for manifests (in the shared source's test only);
  - `RS_MODS_BUDGET_MS=0`;
  - an archive in `dlc/` that brings a shader's hash file (the step's question then goes to the whole file system;
    none exists to try);
  - a mount that is not finished (the steps then go on after 1 s, with a line in the log);
  - a manifest that does not come (the mounting then goes on after 5 s, with a line in the log). The shared source's
    test has that case; no game run has either.
- **A mount that takes more than a second**: this loop then takes its steps without waiting.
  - A step taken before a mount is finished drops its archive, as the loop before 1.14.1 did for every one. The log
    then has `DLC: N archives were not mounted`, after the line that says the wait was given up.
  - The loop waits on the count of open song archives, not on the step's own file. So an archive another part of the
    game closes meanwhile ends the wait early.
  - Neither was seen with 2,250 archives. The Mac's rule (5 s, on what the game has left to load) needs this game's
    `dlc_package` matched.
- **Auto Save**: the skip with a Real Tone cable or a Microphone profile. The title screen's own call of the dialog is
  read from the code, not seen in a run. The title's tick can show the warning for 4 s when a flag is set. What sets
  the flag isn't known, so neither is whether a player can reach it. If one can, the skip needs the tick wrapped too,
  to clear its timer.
- **Guitar input**: as in the [Mac plan](../../mac/details/PLAN.md#open-issues). Guitar latency against the Mac edition
  has not been measured.
- **A mod on the guitar input** (`si_io`, new in 1.18.0): the game heard what a test mod and rearmed-mods' Drop Pedal
  wrote, with the Mac's microphone as the input ([TESTING.md](../TESTING.md#unattended-runs)). Not played: a guitar, a
  cable or an interface, two players, the waveIn path, and a device that can't run at 48 kHz. The audio layer's test
  has the hooks on a stream at another rate than its device, without the game.
- **Two players**: a cable with an interface, two interfaces, and SWAP CABLE ASSIGNMENT on interfaces. Two inputs have
  not been played since Player 2's saved input became the shared hook. A single player's way to the note highway never
  calls `input_bind`. So in the game only the hook's place in the table is checked, and the unit tests stand for what
  it does.
- **Calibration and the tuner at any frame rate**: with a guitar above 60 Hz, alone and with two players. One route to
  the note highway ran at `RS_FPS=120` with the hooks on (119-120 fps in the menus). What they do to calibration and
  the tuner there has not been played. `RS_FPS` itself has not been run on a 60 Hz or a 120 Hz screen, in a window, or
  above 120.
- **The fixes from the code review of 2026-11-09**: a thread that ends gives its stack, TEB and TLS blocks to the next;
  a guest path that starts with `/` is a host path only inside the game's own folders; and `HeapAlloc` clears a block
  it uses again. Four songs were played with a guitar since, in Learn a Song, with no fault. No long session yet, where
  the reused blocks matter. What the shared code got from the same review is in the
  [Mac plan](../../mac/details/PLAN.md#open-issues).
- **A long run** (thirty minutes of Nonstop Play, as the [Mac plan](../../mac/details/PLAN.md#open-issues)'s;
  [PERFORMANCE.md](PERFORMANCE.md#a-long-run)): it found the leak every release so far had, 5 MB a minute in a song.
  The leak is fixed (new in 1.17.0), checked for ten minutes, not yet for thirty. Left:
  - a song's start stops the picture for 2.2 s, where the Mac edition's takes 0.8 s. Most of this library is served by
    a mod as it is opened; that was not measured apart.
  - four frames over 50 ms inside songs in half an hour, the longest 657 ms, in the first song. The Mac edition had
    none.
  - the guest window's memory rose 22 MB in 29 minutes over eight songs. That is the game's own heap, and was not
    looked into.
  - rearmed-mods logs 40 `game note` lines a second here: 2.7 MB of log in half an hour.
- **The code review of 2026-11-17** (new in 1.17.0): as in the [Mac plan](../../mac/details/PLAN.md#open-issues),
  which lists what it left for both editions. Its fixes passed the suites. This game was relinked on them and run once
  to the note highway with the three mod libraries loaded: `150 archives mounted in 8 frames, 0.47 s, their songs in
  the lists 0.21 s later`, with 1,490 of the 1,500 file questions alone, as before them. Not played with a guitar. The
  changed translator makes the same code for this game, file for file. This edition's own fixes:
  - a provider's close now runs outside the handle table's lock;
  - a provider is not asked about a file opened for writing;
  - Learn & Play's audio suite links again. It had not since 1.14.0, and no release's checks selected it.
  - the translation is made again when the edits or mid points change. A build by hand with `LP_TRANSLATE=0` still
    takes `game/obj` as it is, whatever changed in the tables.
- **Mods**: a file provider that changes what an archive holds; the note the game hears and the song lists' names,
  both played on the Mac only; a mod's hook on the tone change (the game ran on the wrapped function with rearmed-mods
  loaded); Song Stems with its own helper (it was played with a stand-in for it); the colors in other modes (they were
  checked in one song).
- **Screen shape**: an ultrawide screen, a drag of the window by hand, macOS full screen from a window, and full screen
  on a second display.
- **Retina, colour and a sharper picture**: run once, full screen on a built-in Retina screen. The upscaled picture
  itself wasn't looked at (snapshots are the back buffer), and nothing was compared with them off.
- **Rocksmith 1 DLC found as owned** (new in 1.17.1): as in the [Mac edition](../../mac/details/PLAN.md#open-issues).
  No account that owns one has been at hand. In the game the DLC was named by hand. `test_steam32` covers the face's
  answers, and `test_settings.py` the AppIDs set by hand.
- **The DLC of an account with only Learn & Play** (new in 1.24.0): with no ownership ticket, the list comes from
  Steam's caches ([Mac design](../../mac/DESIGN.md#installer-and-build)). Checked against the caches of a Steam whose
  ticket names the same 73. The fetch itself has not yet run with an account that has no ticket.
- **The new heap on Apple's systems** (not released). The guest's heap and the native `malloc` and `new` are on by default
  on Linux, and off on the Mac, iPhone and iPad, where nobody has run them yet
  ([DESIGN.md](../DESIGN.md#libraries)). What is owed there: the seam's tests (`test_heap`), `crt_probe`, and a run through
  the menus and a song with `LP_HEAP=new LP_NATIVE_HEAP=1`. Then the defaults in `win32_heap.c` and `win32_crtheap.c` can
  change. 1.24.0's heap (`win32_heap_old.c`) goes a release after that.
- **Game Mode**: that macOS leaves it off for this app.
- **Present but not tested**: the Workshop's other screens, the DLC preview, and the prebuilt harvester
  (`win-x86/harvest/rsharvest2.exe`).

## Next work

Being looked into, with no promise of if or when:

- **The native D3DX on the Mac and iOS** (new, not released). It is in the program there, and the translated DLLs still
  run, as nobody has run it on a Mac yet. To do:
  1. Play with `LP_NATIVE_D3DX=1`, a song and a Guitarcade game, and compare the picture with `LP_NATIVE_D3DX=0`.
  2. Make it the default (`native_d3dx` in `win-x86/app/lp_main.c`).
  3. Leave the two DLLs out of the build and the download (`NATIVE` in `win-x86/install/lp_build.py`, `build.sh`,
     `build_modules.sh`, `ios/build_lp.sh`).
- **The native videos on the Mac and iOS** (new, not released). `win32_bink.c` is in the program there too, and finds no
  library: nobody has built one yet. To do:
  1. Build the Mac edition's `bink2` target as `libRSBink.dylib`, and put it beside the program.
  2. Compare it with the DLL (`bink_probe`, [testing](../TESTING.md)), and play the credits and a lesson's video.
  3. Have the build make the library, and leave the DLL out, as for D3DX.
- **The faster C on a Mac, an iPhone and an iPad.** On Linux the translation has forms that take a tenth off the game's own
  thread ([Linux](../../linux/details/PERFORMANCE.md#learn--plays-route), not released). A translation made on a Mac keeps
  the ones it had ([the Mac's forms](../../recompiler/README.md#the-macs-forms)). What is owed there:
  - A build with `RC_FORMS=new` in the environment of the setup, on a Mac and with `ios/build_lp.sh`, and a song and the
    menus played with it. The recompiler's suites pass with both forms, and for arm64 Linux.
  - Then the default for every system (`NEW_FORMS` in `tools/ws7/recomp/xlat/spills.py`), and the CPU of a song measured
    before and after.
  - What a Mac's translation has of it already, as it isn't behind the switch: the condition bits of the x87 status word
    are in a byte of their own (`cc` in `rc_fpu`), and a copy of a small known size is done in place.
- **The native drawing on the Mac, the iPhone and the iPad** (`win-x86/shims/win32_draw.c`, `win32_render.c`,
  [DESIGN.md](../DESIGN.md#native-drawing)). It is compiled there and off, as nobody has run it there. What is owed:
  - a song and the menus with `LP_NATIVE_DRAW=check`, which has to log `0 different`;
  - the same with `LP_NATIVE_DRAW=1`, and its pictures;
  - the game thread's time with each;
  - the large static buffers, which are uploaded whole there, 2.4 MB a frame in a song, of which the draws read a tenth.
    On Linux `d3d9_buffer_from` leaves the rest out.
- **More of the engine's drawing, native** (not released: a mesh's place, a single mesh, and the textures of the shaders
  that sample a mesh's own are). Left: the lights of a mesh (0x1759150), and the steps that two classes of shader have of
  their own (0x17bb150, 0x17be840). A light, a bone and a value worked out from two others still go through the engine's
  own functions, one by one. A whole song with `LP_NATIVE_DRAW=check` logged no difference on Linux; the game thread's
  time with `=1` and with `=0` is owed.
- **Leave the Real Tone Cable out of the device list of Microphone and Direct Connect.** The Mac game does this
  already (new in 1.24.0). Its built-in fix hooks `input_list` (the Mac's 0x10044a480). That function puts the ten
  inputs into a vector of name, index and cable flag, which the list dialog alone reads. This game's function is not
  found yet; it is likely near `input_bind`, 0x1344640. The same fix takes the cables out here too, once these are
  known:
  - the function's address;
  - its entry's layout: `input_list_entry`, `_index`, `_cable`, and the 32-bit string's.
- **The CRT's native strings, numbers and calendar on Apple's systems** (not released). They are on by default on Linux,
  and off on the Mac, iPhone and iPad, where nobody has run them yet ([DESIGN.md](../DESIGN.md#libraries)). What is
  owed there: `crt_probe` (it must say `0 functions with differences`), a run through the menus and a song with
  `LP_NATIVE_CRT=check` (it must say `0 differ`), and one with `LP_NATIVE_CRT=1`. Then `w32_crt_register` in
  `win-x86/shims/win32_crt.c` can turn them on there too.
- **The CRT's native start-up on Apple's systems** (not released): the same is owed for `LP_NATIVE_START`
  ([DESIGN.md](../DESIGN.md#libraries)), with `pair_probe` in the place of `crt_probe`. On Linux the
  menus, a whole song, three lessons and the end by EXIT GAME ran with `LP_NATIVE_START=check`.
- **An end without the game's own** (Linux, not released). One run of 27 that left by EXIT GAME stopped after the
  drawing device's release, with status 0 and no `w32: ExitProcess(0)`; the profile had been saved. It looks like an
  `exit()` by one of the libraries. The log names the thread now, should it come again.
- **The game's open libraries, native** (not released). On Linux its PNG and its JPEG are the Mac game's there
  ([DESIGN.md](../DESIGN.md#libraries)). The Mac and iOS builds have the two files too, which hand every call to the
  game's own.
  - To have them on the Mac, iPhone and iPad: libpng 1.6 and libjpeg-turbo built for them
    (`linux/pictures/build-pictures.sh` has no Linux in it but its name) with `-DLP_PICTURES`. Owed then: `pictures_compare`
    and a start on each.
  - **Lua** is left as it is. In the Mac game the whole library is behind 106 functions with C's own calling convention.
    Here the compiler has worked across the library's edge. 72 functions of it are called from outside: 33 of the
    interface, 32 of them with their arguments in registers of the compiler's choice, and 39 that are internal. 915 of the
    1,030 functions that call it hold a piece of the interface themselves, and read and write Lua's 32-bit structs in
    place.
    - So a native Lua would have to work on those very structs: its whole source built with 32-bit guest addresses for
      its pointers, an adapter for each of the 72 with its own registers, its memory from the game's allocator, and its
      errors going back through the game's frames.
    - All of that would be new code in every script's way, for a version that stays 5.1.4. The Mac game's Lua
      is the same source as the library here, so nothing newer is missed. In a song Lua isn't in the profile. Not
      measured: Guitarcade and the lessons, whose games are Lua scripts (473, all but 7 the Mac game's to the byte).
- **Two things that make a large library ready sooner on Linux** (not released), for the Mac and iOS. Each needs a
  run there first, and its time before and after:
  - The game's strings counted natively. The code is in the Mac's build, turned off: `LP_NATIVE_TEXT=1` runs it, and
    `=check` compares it ([DESIGN.md](../DESIGN.md#libraries)).
  - A folder's names kept (`rc_folder.c`). The Mac's file system finds a name in any letter case. But for a file that
    isn't there, `ci_find` still reads the whole folder.
- **A third and a fourth player** (new in 1.24.0): a beta, on by default since 2026-12-21. The setting is **Players** in
  Settings and switches, `RS_MODS_PLAYERS`: 4 by default, and at 2 nothing of this is read or run. It is the Mac
  edition's, from the same code. [The Mac's plan](../../mac/details/PLAN.md#next-work) says what each part does and how
  far it has been run there. What differs here is in
  [DESIGN.md](../DESIGN.md#a-third-and-a-fourth-player-in-this-edition), and
  [TESTING.md](../TESTING.md#three-and-four-players-in-a-song) says how to run it and what the runs showed.
  - **Run on test signals**: on 2026-12-19, Play a Song with four to the song's end and its results, and with three to
    the pause menu. On 2026-12-20, the two views of highways side by side with four.
  - **The code**: every `players*.c` file is written for both games. What differs is in `players_game.h`: a pointer's
    width, the order of a result's place, a string by value, a call that takes its arguments in registers.
    `rc_call_name` reaches a `custom` function whose prototype names its registers
    ([recompiler](../../recompiler/README.md#overrides-and-hook-points)).
  - **Here as on the Mac**:
    - a song for four and for three, in Play a Song and Nonstop Play: the split game; the highways' views, clicks and
      cameras; the optimized view of highways side by side, and its setting;
    - the guitars: this game's keeper is given four places by edits, where the Mac has a keeper a player;
    - the tones and the mixer;
    - the Multiplayer options, with Player 2's profile as a row and a second page for players 3 and 4;
    - the tuner shown twice, with Calibrate for players 3 and 4, and the pause menu's small tuners and names;
    - the song's page with a button for each, the results shown twice, and Nonstop Play's numbers between songs;
    - the title, lyrics and skyline;
    - players 3 and 4's profiles written back by the game's save code. What they choose is kept in `players.txt` in
      this edition's home (`LP_HOME`, where the Mac's is `RS_NATIVE_HOME`; `players_saved.c`).
  - **In the tables** (`tools/targets/win-x86`): the functions were found by matching them with the Mac's, and the
    evidence is with each name. 130 of the 168 hook points of a song have an address.
    - 14 of those are this game's own shapes of a Mac function: an entity's id where the Mac passes its address, a
      string by value, a value last on the stack. Among them are `scene_add_id`, `song_camera_id`,
      `notification_show_by_value` and `tone_knob_moved`. The Mac's table has them `unsupported`.
    - The other 38 are `unsupported` here: inlined, in another shape, or not needed. Each entry says which name, edit or
      mid point does its work, or why none does.
    - The edit group `four_players` has 264 edits here, 73 in the Mac's. They change the loops over two players, the
      size of the detection service and every place that looks a player's detector up, the parts' groups, the guitar
      keeper's four places, the places that know a player's input, and the checks of a player before the strings'
      colours.
  - **The overlay** (`tools/play-native/cache_overlay.py players GAME_DIR learn-play`): its players' files are made from
    this game's banks (`audio/windows/init.bnk`, `core.bnk`) and its `cache.psarc`. `bank_players.py` reads the banks
    unchanged.
    - The start makes it again when the setting has changed since it was made (`players_overlay` in `lp_main.c`, with
      the Mac's `[menus]` lines).
    - This edition's FrontEnd_OpenFile (`win32_overrides.c`) asks `rs_mods_players_name` first, as the Mac's hook does.
    - The installer offers the setting for both editions. iPhone and iPad refuse it (`players_here` in
      `mods_shared.c`).
    - On Linux (new in 1.24.0) the start makes the overlay before the program runs (`linux/install/rs_lp.py`,
      [Linux's plan](../../linux/details/PLAN.md#next-work)).
  - **The strings' colours**: the Mac game asks `string_colour_at` for a string's colour. This game works it out in
    place, in 16 functions. Each checks the player against its two first, so a third or a fourth player's strings were
    white. Nineteen mid points (`colours_player1` to `19`), where each function has the player before its check, give
    players 3 and 4 the game's player with the same set. Seen in a run with four: every highway coloured.
  - **A colour set neither of the game's two has** (not released): players 1 and 2 on the usual colours and Player 3 or
    4 on the colour-blind ones, or the other way round. In 1.24.0 that player had Player 1's. Now those places read a
    set of the player's own ([DESIGN.md](../DESIGN.md#a-third-and-a-fourth-player-in-this-edition)). Seen on Linux on
    2026-12-28 in a song for four, players 1 and 2 on the usual colours, 3 and 4 on the colour-blind ones: each
    player's strings, notes and open notes had their own. The glow of a string about to be played has the colours of
    Player 1's set for everybody, as in the original and in the Mac game.
  - **The glow of Player 4's strings** (not released): in 1.24.0 they stayed dark in both games as a note came to them,
    as the game has places for three of the song's cameras alone
    ([the Mac's design](../../mac/DESIGN.md#a-third-and-a-fourth-player), The picture). Seen on Linux on 2026-12-28 in a
    song for four, in both games: they light up with the other three players'.
  - **The tuner of players 3 and 4** (not released): its necks and the strings' glow after it have the Mac game's fixes
    ([the Mac's design](../../mac/DESIGN.md#the-tuner)), whose faults were never seen in this game. Seen on Linux on
    2026-12-28 with four, before a song, from its pause menu twice, and in the song after it and after a restart: the
    pegs are red and the strings light up, as before them.
  - **Left**:
    1. **The rest of a game run.**
       - Run so far: the overlay, the options' two pages and the tuner twice; a song for four to its end and the
         results, each player's notes scored; a song for three to its pause menu, with players 3 and 4's profiles
         written; Calibrate for players 3 and 4, to its end; Nonstop Play with four, three songs and out.
       - Not yet: a second run with what was chosen ([TESTING.md](../TESTING.md#three-and-four-players-in-a-song)).
       - Not yet on a Mac: a microphone chosen by its name ("Mic: NAME", the Mac's code), which was run on Linux on
         2026-12-22.
       - Not yet on a Mac: three or four players with the game's resolution below the screen's. Each player's part is
         now cut from the game's picture instead of the whole back buffer (`before_clip_lp` in `players_view.c`). It
         was seen on Linux with `RS_METAL_SCALE=150`.
    2. **More players' word**, as on the Mac, and what three and four highways cost here
       ([PERFORMANCE.md](PERFORMANCE.md#hook-points)).
    3. **What the Mac's plan has left** holds here too: the difficulty players 3 and 4 reach, Nonstop Play's favourites
       and tuning filter for them, and what the review of the code found.
- **iPhone and iPad** ([ios/README.md](../../../ios/README.md), not released).
  - **Where it is**: built and run on an iPhone 15 Plus with a free Apple account. The game starts, draws through Metal
    and reaches its menus. BC textures are decoded on the CPU there, and there is no MSAA or MetalFX by default.
  - **Touch** (new in 1.23.0): one finger is the mouse, two fingers the wheel and Escape. A key bar has the keys the
    menus name, and hides while a song is played (the game's current menu, `lp_current_menu`). Tried on the iPhone
    from the title through the menus, the tuner and a song, its pause menu and Riff Repeater.
  - **Guitar input** (new in 1.23.0), played on the device at a 128-frame I/O buffer, each calibrated and heard in a
    song: an HX Stomp, listed per channel, its DI on channel 5 by `guitar-input.ini` in the app's folder, with the
    game's sound out of the Stomp; and the Real Tone Cable.
  - **Left of the touch layout**: Session Mode's and the Guitarcade's playing screens hiding the bar (their menu names
    are a guess until a run logs them), the Tone Designer and the Multiplayer screens by touch, the bar's place on an
    iPad, and a game controller.
  - **Left besides**: a song played to the end; memory over a long session; mods built into the app; an input plugged
    in while the game runs. The session takes such an input, but the game lists its inputs only at its start; the Mac
    edition's game looks again by itself.
  - **The picture's shape**: the Mac edition found its game's 2D layer laid out 16:9 and stretched to the screen's
    shape, and is 16:9 with bars on iOS by default. Learn & Play's game probably does the same. If a look on a device
    confirms it, its default may have to follow (`RS_WINDOW_ANY_SHAPE=0`).
  - **Saves**: the deploy copies the saves (`steam/`, `userdata/`) only to an app that has none, as the Mac edition's
    does. `ios/deploy_lp.sh pull` brings them back (new in 1.23.0; not yet run with Learn & Play).
  - **Left from the Mac edition's iOS work**:
    - Holding a loading thread's GPU work in the background (`rs_gl_background`, which only the Mac edition's face
      calls). Learn & Play's game thread goes on presenting slowly there, which the iPhone allowed. To try on a device.
    - Starting the sound and the guitar input again after a call, Siri or a reset of iOS's media services. The Mac
      edition's restarts its units after Siri, a call or the background (`ios/compat/rs_hal_ios.m`), but not yet after
      a reset. Learn & Play's RemoteIO units are not restarted yet.
  - **A USB input**: the session takes it over the built-in microphone, when it is set up and when it is plugged in
    later, for both editions (new in 1.23.0; not yet run with Learn & Play). What this game does when the input under
    its open stream changes is to be looked at on a device before a release.
  - **The microphone with a cable plugged in**: the choice is open for both editions
    ([the Mac plan](../../mac/details/PLAN.md#next-work)).
  - **Open for this edition on iOS, in one place**:
    - the 16:9 bars. They are the Mac edition's default. They aren't applied here, as the stretch of the 2D layer is
      not yet looked at on this game;
    - the interruption restart;
    - the background GPU gate;
    - a run of the shared app on a device of its own.
  - **The song folder** could be read in place (local, iCloud-downloaded, USB) instead of copied into
    `dlc/ios-import`. A network share may still want the copy. Deferred, for both editions.

- **Parity**: the checks the Mac port has had that are left here: long sessions, and guitar latency against it.
- **Choosing both players' inputs on the Multiplayer screen** with **Players** at 2, as in the
  [Mac plan](../../mac/details/PLAN.md#next-work). With Players at its default, every player has an INPUT row there.
- **The rest of the menus' pauses** (new in 1.24.0). Measured with about 2,000 songs on a Linux PC (i7-7700):

  | | Before | With the changes |
  |---|---|---|
  | Learn a Song opens | 0.49 s | 0.12 s |
  | Lessons opens | 0.49 s | 0.07 s |
  | A profile save | 0.28 s | 0.06 s |

  The changes are the JSON, the allocator and zlib made native ([DESIGN.md](../DESIGN.md#libraries)), and fewer
  registers stored at calls ([recompiler](../../recompiler/README.md#decode-and-memory)). What is left is spread thinly
  over the game's own list code. The Mac's and iOS's builds have the same changes; neither has been run with them yet.
- **The game's libraries, native** (not released). The game's encryption and its zlib's inflate are native on Linux
  ([DESIGN.md](../DESIGN.md#libraries)). The Mac and iOS builds have the same code in them, with the game's own running.
  Owed there: a build, a start and a song with `LP_NATIVE_CRYPTO=check` and `LP_NATIVE_ZLIB=check` (the log says
  `0 different`), then the default set to native in `win32_native.h`. Their zlib is the system's, which nothing here has
  been compared with. The 7-Zip archives' native decoder isn't in those builds: the
  [Mac plan](../../mac/details/PLAN.md#next-work) says what adding it takes.
- **The engine's walks through its scene and the rest of its scene's functions, four long loops and the note
  detection's spectra, native** (not released), on Linux ([DESIGN.md](../DESIGN.md#libraries)). The Mac and iOS builds
  have the scene's and the loops in them, with the
  game's own running. Owed there: a build, a start and a song with `LP_NATIVE_SCENE=check` and `LP_NATIVE_LOOPS=check`
  (the log says `0 different`), and the processor's time with `=1` and with `=0`. Then the default set to native in
  `win32_native.h`. For the spectra they have no native form. Apple's vDSP could do there what PFFFT does on Linux.
  - Owed for a JSON object's new member put in its place: a sign-in with `LP_NATIVE_JSON=1` against one without, and
    `=check`. That one alone of the native JSON is off there.
  - Owed for the look-ups in archives: the mounting of a large library with `LP_NATIVE_ARCHIVES=1` and with `=0`, and
    with `=check`.
  - Owed for the two sound effects: a song with `LP_NATIVE_EFFECTS=check`, and the sound thread's time with `=1` and
    with `=0`. They may save more on arm64, where the expander's translation has a fence at each access (`relaxed.map`).
  - The sound engine's limiter, delay, equaliser, shaper and reverbs, the note detection's sums, the functions around
    the note highway, the searches for the scene's things and the particles (`LP_NATIVE_SOUND`, `_REVERB`, `_DETECT`,
    `_HIGHWAY`, `_THINGS`, `_GLUE`): on x86-64 Linux the menus, the tuner, a whole song and a lesson's exercises with a
    recorded guitar, and a video lesson, all of them on `=check`, logged no difference. Of the functions that `check`
    compares, two were never called there: the filter's form that takes one sample at a time, and an emitter's step.
    With all of them, on a PC from 2014 and in the same venue, a song takes 8 to 9% less of the processor: 8 to 10% less
    on the game thread, 12 to 15% on the sound's, 16 to 18% on the note detection's. Owed: the installed mods, and a run
    with `LP_TRAIL=0`, as what is fetched ahead pays only where the scene isn't in the caches. On arm64 Linux their
    comparison tests have run by emulation. The only differences are denormals: with those off, the translated game
    drops them there in the x87's loads and stores too, which a PC doesn't, and so where a sample is only moved. The
    native limiter and the reverb's plain delay keep them, as a PC does, so `=check` may name these two there. A song
    and the times are owed on arm64. The limiter may save more there, as its translation has a fence at each access. The
    note detection's sums use the cosine and the power of the machine's own C runtime, as the game's own there do.
- **The guitar input's crossfade and Lower guitar latency**, as the Mac edition has them
  ([Mac plan](../../mac/details/PLAN.md#status)). Here the capture stream's trim (`wa_capture_available`,
  `win-x86/shims/audio/wa_engine.c`) drops stale input at once, without the fade, down to one period. There is no
  switch to keep less. The installer offers Lower guitar latency to the Mac edition only. `lp_settings.c` already reads
  its switch, `RS_AUDIO_INPUT_LEAN`.
- **The sound engine's render in the output's callback**, as Linux's `RS_AUDIO_ONE_CALLBACK=1` does it. There it saved
  2.7 ms on made-up devices and 2.6 through an interface, with the render asked of the engine's thread with a deadline
  of three quarters of a period. The [Mac plan](../../mac/details/PLAN.md#next-work) has it too. Here the Windows
  game's Wwise mixes on its own thread into its sink, and PortAudio's callback takes the pieces from there to WASAPI's
  buffer.
  - On Linux each piece is mixed as the output asks for it, with `RS_AUDIO_LAST_MOMENT=1` (a trial, off, not released;
    [Linux design](../../linux/DESIGN.md#audio)). The game's side of it is in `win-x86/shims/win32_lastmoment.c`.
  - On a Mac, the host (`wa_coreaudio.c`) would have to ask and wait on Core Audio's thread, as Linux's
    `ask_for` does (`wa_host_asks`). Not tried. An app with the switch set does nothing.
- **LOW LATENCY and PERFORMANCE OVERLAY at once in ADV DISPLAY SETTINGS**, as the Mac edition takes them. Their rows
  take effect at the next start here, since `lp_window.m` sets its layer's drawables and HUD once, as the game starts.
  It would need what the Mac's presenter does (`rsp_live_switch`): the layer set again by the next present after a
  change, and the HUD only in a game started with it.
- **Performance** ([PERFORMANCE.md](PERFORMANCE.md#opportunities-by-expected-payoff)), by expected payoff:
  - the note detection and the Wwise thread, where relaxing more functions gave nothing, and what is left is the
    threads' own work or not safe to relax;
  - the D3D9 layer's bookkeeping;
  - zero-copy dynamic buffers;
  - the index-range scan of the draw-time upload;
  - memory: the guest copies of D3D9 buffers.
- **Measured runs**: what is left of `tools/perf` is in the [Mac plan](../../mac/details/PLAN.md#next-work), for both
  editions.
- **A fault report that waits**: Linux's fault handler sets an alarm of five seconds before it reports. So a report
  that waits on a lock another thread holds still ends the process ([Linux log](../../linux/LOG.md), 2026-12-11).
  `lp_main.c`'s `on_fault` asks `dladdr` once, with no such alarm, before it hands the fault back to the system. The
  Mac app's handler has the same open ([Mac plan](../../mac/details/PLAN.md#next-work)). Never seen; not looked into.
- **Linux, arm64 and x86-64**: the Mac game plays on x86-64 Linux in the Linux edition (new in 1.23.0,
  [docs/linux](../../linux/README.md)). This game plays there too (new in 1.24.0), and on arm64 Linux as a beta
  ([Status](#status)). Left on arm64 ([its plan](../../linux/details/PLAN.md#6-learn--play)): speed on a Raspberry Pi 5
  (about 19 frames a second at 1920x1080), Steam on Fedora Asahi Remix, and mods, which need an arm64 build.
- **Wine's C runtime in place of Microsoft's** (not released). `win-x86/crt/wine` makes `msvcr100` and `msvcp100` from
  Wine's source, already translated, and `win-x86/crt/tests/pair.py` compares their answers with Microsoft's
  ([its page](../../../win-x86/crt/wine/README.md)). The Linux AppImages carry them, for x86-64 and arm64. Left:
  - whether our packages may carry Wine's code, which is under the LGPL: the maintainers' decision. An AppImage without
    it takes Microsoft's pair by itself;
  - the Mac, iPhone and iPad keep Microsoft's pair until somebody has played with Wine's there. What that takes: the
    installer app carries `lp-crt.tar.xz`, `lp_build.py` compiles its C and `lp_crt.c` and links them in the place of
    the two modules, off until then;
  - a run on an arm64 Linux PC ([Linux plan](../../linux/details/PLAN.md#status)).
- **One code base for both games**: what is shared, and what is still written twice, is in the
  [Mac plan](../../mac/details/PLAN.md#next-work).

## Risks

1. **Renderer fidelity**: D3D9 semantics through GL to Metal. The menus, the stages and the note highway render.
   Scenes not played yet may show gaps.
2. **Steam updating the Windows build**: the pinned manifest keeps installs working. A new build means a new seed, new
   import tables and a new `target.toml`.
3. **The seed**: the release's installer carries it. A new exe build needs a new one, from a loaded copy of the game
   ([Open issues](#open-issues)). Without a seed, a user needs a Windows PC once.

## Decisions

- **Two targets, one source tree.** Per-game data is in per-target tables, and native code names the game through them
  (`tools/targets`), the built-in fixes included. The import sites, and the vtables the online layer patches, have
  tables of their own (`win-x86/imports`, `win-x86/online`).
- **A built-in fix that needs nothing of one game alone is the Mac's source**
  ([Mac plan](../../mac/details/PLAN.md#decisions)). One that does is written here, for a function left out of
  translation or wrapped (`names/overrides/win32.list`).
- **Offline by design, as the Mac edition**: the offline Steam layer and the offline online layer. No host socket is
  linked in. The Win32 seam refuses the game's own network calls (`win-x86/shims/win32_net.c`), and mods load only with
  the network guard in the process.
- **A 32-bit guest in a reserved 4 GB window.**
- **Microsoft's DLLs translated, or replaced by the little the game uses of them.** The C and C++ libraries are
  translated, as the game relies on their data's layout: Microsoft's, or on Linux Wine's, which has the same (not
  released). There, native overrides are only for functions with plain
  contracts: the CRT's math, its memory functions and `strchr`, its string formatting, and (not released) its strings,
  numbers from text, calendar, sorting and paths ([DESIGN.md](../DESIGN.md#libraries)). What shares state inside
  msvcr100 stays translated. D3DX has a plain contract throughout, and the game uses 12 of its functions. So it is
  native on Linux (new, not released) ([DESIGN.md](../DESIGN.md#d3dx)).
- **Direct3D 9 implemented on `libRSOpenGL`**, so the Metal core and its caches are shared.
- **Metal only**: every Mac this edition runs on has Metal, so no OpenGL renderer or fallback is planned here.
- **One pinned Windows build** (depot 221683, manifest 8918188356915973501), downloaded by the Mac Steam client. No
  steamcmd.
- **No Rosetta, no Homebrew, no .NET in the install**: native arm64 and the tools macOS ships. The Microsoft DLLs are
  the user's own, from Steam's Common Redistributables or Microsoft's redistributables, checked by SHA-256.
- **The game image from the user's own exe**, unpacked on the Mac with a seed that holds no game code. A build without
  a seed uses a one-time capture of the user's own game, with the harvester prebuilt beside its source.
- **The user's installed game and saves are only read**, and Steam's download folder is used as in the
  [Mac plan](../../mac/details/PLAN.md#decisions).
