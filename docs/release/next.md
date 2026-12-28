# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use. Each entry is a list item: a bold first line saying what changed
for the player, then one to three plain sentences. Say which edition when it isn't every one. Causes and how a fix
works go in the edition's docs, not here. tools/release/bump.py moves these entries into the release notes and
empties this file. -->

- **The installer can install mods for you.** Click **Third-party mods…** to get Re-ARMed Mods or Re-ARMed Song
  Bridge, for the Mac game and Learn & Play, on the Mac and on Linux. They are optional extras from
  other projects, and nothing is installed unless you ask. When a mod you have gets a new version, the installer offers
  it. **Remove** takes a mod out again.
- **The game starts without a mod that no longer works.** If a new version of RS Re-ARMed doesn't work with a mod you
  have, the game leaves it out and tells you. The installer then offers to update or remove it.
- **Chord boxes no longer jump with three or four players.** In Rocksmith 2014 on the Mac and Linux, they could appear and
  disappear as they came closer.
- **A settings page for mods, in the game.** Open MOD SETTINGS from Adv Display Settings, or press Control+O. It has the
  settings of mods made for this release.
- **Mods made for this release can change the same game file.** Neither undoes the other's change.
- **You can turn off a single mod.** Add its file name under Mods turned off, in Settings and switches.
- **Mods load when the game is on another drive.** The Mac edition used to skip the mods in its mods folder when the
  game files were on another drive.
- **Companion feed.** Stream overlays and other programs on your computer can follow the song and the notes you hit. It is
  off until you turn it on in the settings.
- **For mod authors:** a [guide](https://github.com/bbelgg/rs-rearmed/blob/main/docs/MODS.md) and a template. A mod can now
  follow songs and notes, take hotkeys, draw text and have settings, with the same code in both games.
- **For mod authors: the controller buttons.** RS Re-ARMed itself still reads no controller. A mod that reads one can now
  press the game's own controller buttons, so you can use it in the menus and songs.
- **For mod authors: the highway and the arrangements.** A mod can change the highway's look and speed, what each note looks
  like, and draw on it. It can also choose arrangements, and change a song's notes, judging, difficulty and speed. Mastery
  and scores of a song altered that way aren't saved.
- **Learn & Play no longer ends itself at the credits**, or in one lesson's video.
- **The game no longer crashes now and then as a menu opens or closes**, for example after a song: a fault the original
  game has too.
- **Learn & Play has to be built again this time** (Learn & Play). On the Mac, click **Build & Install** as usual and
  allow about 25 minutes. On Linux, click **Install Again**, for the Mac game on arm64 too. Your saves are kept.
- **For mod authors: five more hook points** in both games. In `rtpc_cache_add`, `rtpc_cache_drop`, `rtpc_cache_update`
  and `audio_service_end`, a hook has to leave the call to the game, as a lock is held around it. `tone_bank_loaded`
  says, on the game's thread, that one of a guitar tone's sounds has loaded.
- **Both games on Linux: no more crash now and then at the start in exclusive mode.** With the sound card opened for the
  game alone, a start could, rarely, end after a few seconds.
- **Linux: both games run at full speed on GNOME 48 (Debian 13).** With vertical sync on, they ran at half the
  display's rate there on some graphics, about 30 frames a second at 60 Hz.
- **Linux: both games take a new refresh rate while they run**, on a Wayland desktop. Changed from 60 to 144 Hz in the
  desktop's settings, the game was mostly held at about 60 frames a second until you started it again.
- **Learn & Play on Linux: an even note highway with `ExclusiveMode=0`.** With that line in the game's `Rocksmith.ini`,
  one frame in six showed the notes a little too far or too short.
- **Learn & Play on Linux: no more small gaps in the sound in exclusive mode.** With some sound cards, a PC's built-in
  one among them, the music and the guitar had a gap of a few milliseconds now and then, up to about one a second.
- **Learn & Play on Linux: a clock set back while you play no longer stops the sound.** With `ExclusiveMode=0`, the game
  could go without sound for as long as the clock had been set back, an hour for a clock that was an hour ahead.
- **Learn & Play: no more grey highway after resizing the window at the start.** In Windowed mode, a window resized
  about two seconds after the start could leave the whole run without most of its shaders: a grey highway and amps, and
  a menu room with parts missing. The new size now waits a moment. On the Mac and on Linux.
- **An accented letter in a profile stays (Linux, the Mac game).** A letter past plain English in a player's profile, as in a
  name or a tone's title, was left out of the save, and out of what was read back from a Mac's save.
- **Refreshing the game files no longer stops at a song file with an odd name.** A song from an old zip can have a
  letter such as ö written in an old way in its file's name. If the game's **ENUMERATE** entry had copied it in, each
  refresh ended with an error.
- **Learn & Play's setup on Linux works with clang 14 to 16.**
  On a PC with one of these, such as Ubuntu 22.04 or Debian 12 with its own clang, it stopped with an error while it
  compiled the game.
- **The Linux installer offers a new version when it opens**, as the Mac's does, with what is new in it. **Update Now**
  replaces the AppImage with the new one, once its signature checks out. Before, only a small link beside the title told
  you. This version itself you still download from its page: the first update it can make is the one after it.
- **The Mac game's videos on the Mac look as they were made.** The picture drifted as a video went on, and half a second
  of the sound near its start was missing.
- **Linux: Steam's window comes up far less often while your DLC downloads.** It came to the front for each DLC. Now
  Steam is asked for 20 at a time, and its window comes up once for each 20. The downloads run side by side too.
- **Learn & Play: no Real Tone Cable in the list of Microphone and Direct Connect.** Neither mode runs a cable, and the
  Mac game leaves it out already. For mod authors, the hook point `input_list` works in Learn & Play too.
- **Learn & Play: players 3 and 4 have the string colours of their own profile.** A third or fourth player whose
  colour-blind setting was neither Player 1's nor Player 2's saw Player 1's colours. The Mac game had it right.
- **Player 4's strings light up as a note comes to them**, in both games, as the other three players' do.
- **Rocksmith 2014 (Mac and Linux): the tuner shows players 3 and 4 which peg to turn.** It lights up red, as it does
  for players 1 and 2. And their strings no longer stay dark in a song after the pause menu's tuner.
- **The main menu no longer stays an empty room after Multiplayer**, now and then: a fault the original game has too.
- **No crash any more in a very long sitting.** The original game crashes after about 110 songs without a restart, or
  after a second player has signed in about 35 times. In a party with Multiplayer that could come sooner.

- **Learn & Play on an x86-64 Linux PC needs a quarter to a third less of the processor.**
  Its sound and its note detection use the processor's vector instructions, as on arm64. The game has to be built again
  for this: open the installer, choose Learn & Play and click **Install Again**. Until then the version you had still
  starts.

- **Learn & Play's setup on Linux works with clang 14 to 16.**
  On a PC with one of these, such as Ubuntu 22.04 or Debian 12 with its own clang, it stopped with an error while it
  compiled the game.

- **Learn & Play on Linux sets up a quarter faster**: in about 30 minutes instead of 40 on a 6-core PC. Microsoft's D3DX
  is no longer downloaded, translated and compiled: this project's own code does its work. A game that is set up already
  takes it at its next start.
  and the game's video library are no longer translated and compiled on your PC: open code does their work, this
  project's own and FFmpeg's. A game that is set up already takes it at its next start.
- **Learn & Play has to be built again this time**, and so has the Mac game on arm64 Linux. On the Mac, click **Build &
  Install** as usual and allow about 25 minutes. On Linux a window says so at each start until then: open the installer,
  choose the game and click **Install Again**. Until then the version you had still starts. Your saves are kept.

- **Learn & Play on Linux is set up in a quarter of the time, and needs no Microsoft library.** On a PC with four cores
  its build took 7 minutes in place of 32. Nothing is downloaded from Microsoft any more: this project's own
  code and FFmpeg's do that work. In both games the old online code, which nothing in the game reaches any more,
  is no longer built either. For developers, **Build the old online code too** under Advanced builds it.

- **Learn & Play's setup on Linux works with clang 14 to 16.** On a PC with one of these, such as Ubuntu 22.04 or Debian
  12 with its own clang, it stopped with an error while it compiled the game.

- **Learn & Play on Linux needs less than half as much of the processor.** In a song, on a PC from 2014, it takes 75% of
  one core, and 165% before. The Mac game takes 79%, and 83% before, with about
  100 MB more memory.

- **A large song library is ready sooner on Linux, and the menus open faster.** With 1,949 songs on the same PC, the Mac
  game had them in 1.2 seconds instead of 6.3, and Learn & Play in 1.7 instead of 11.1. Learn &
  Play no longer stands still for a second after the sign-in. In the Mac game, Learn a Song stands still for 127 ms as it
  opens, not 262, and for 54 ms as it closes, not 182. Lessons opens in 28 ms, not 253.

- **On Linux both games now have the same current open libraries**, in the place of the old copies inside each: for
  unpacking, encryption, pictures, songs and videos. Nothing looks or sounds different, and what was fixed in them since
  2012 is fixed here too.
- **Learn & Play's credits no longer close the game on Linux**, nor does one of its lessons' videos.
  2012 is fixed here too. Both games start a little sooner: on an i7-7700 the title takes keys 0.3 seconds earlier.

- **Both games on Linux: a newer picture on the screen**, with AMD or Intel graphics and Mesa 25 or older, as Ubuntu
  24.04 and Linux Mint 22 have it. Where the game runs through X11, a frame is there one refresh sooner in a song of the
  Mac game's, and two in Learn & Play (17 and 33 ms at 60 Hz). Learn & Play's menus answer your keys 30 ms sooner. With
  Mesa 26 it was so already.

- **Learn & Play on Linux: the notes lie against the music as in the Mac game.** In 1.24.0 they reached the strike
  line later than there, by up to 30 ms. When a note counts as hit stays as it was.

- **Linux: look at the game's Display Lag Correction again**, if you have set it by eye (OPTIONS, VISUAL SETTINGS). The
  notes come sooner than before: with Mesa 25 or older by about 17 ms in the Mac game and 40 to 50 ms in Learn & Play,
  with Mesa 26 by up to 16 ms in Learn & Play alone. Lower the setting by as much. A new profile has 50, which is more
  than most computer monitors need. Begin there with 10.

- **Both games on Linux: Note timing.** A new setting in **Settings and switches** moves the notes and the lyrics
  against the music, in milliseconds, for a screen that shows the picture late or speakers that are a few milliseconds
  late. Set the game's own **Display Lag Correction** first (OPTIONS, VISUAL SETTINGS). Note timing adds to it, and can
  also bring the notes later. When a note counts as hit doesn't change.

- **Learn & Play on Linux: no more small gaps in the sound in exclusive mode.** With some sound cards, a PC's built-in
  one among them, the music and the guitar had a gap of a few milliseconds now and then, up to about one a second.

- **Learn & Play on Linux: an even note highway with `ExclusiveMode=0`.** With that line in the game's `Rocksmith.ini`,
  one frame in six showed the notes a little too far or too short.

- **Linux: both games run at full speed on GNOME 48 (Debian 13).** With vertical sync on, they ran at half the
  display's rate there on some graphics, about 30 frames a second at 60 Hz.

- **Low-latency presentation on Linux does more on a Wayland desktop.** With it on, a frame is on the screen up to a
  refresh sooner, if your PC has time to spare. Where it can't keep up, it is as without the setting for a while.

- **HDR on Linux, in both games.** On an HDR screen or projector, stage lamps and other lights can be brighter than
  white, while text and menus stay as they were. It is off by default: set **HDR** to **Auto HDR** or **Real glow** in
  **Settings and switches**, with HDR turned on in a Wayland desktop. The command `hdr-test` opens a test picture to
  set the brightness by eye. So far it has been checked by measuring the picture, not on an HDR screen: tell us how it
  looks.

- **Vivid colours on Linux.** The same **HDR** setting has the Mac's **Vivid**: a more saturated picture on a
  wide-colour screen, on a Wayland desktop with colour management.

- **Linux on a Raspberry Pi: a song's picture takes about a quarter less time.** The graphics chip no longer loads and
  stores pictures that nobody looks at, and textures have the game's own filtering there by default. **Texture filtering**
  in Settings and switches brings the sharper 16x back. Choose 1280x720 in the game's Visual Settings: a Raspberry Pi
  5's graphics then draw a song in Learn & Play at about 40 frames a second (one recorded moment, drawn again).

- **Learn & Play's credits no longer close the game**, nor does one of its lessons' videos.

- **The game no longer crashes now and then as a menu opens or closes**, for example after a song: a fault the original
  game has too.

- **Learn & Play on Linux: the notes lie against the music as in the Mac game.** They reached the strike line later than
  there, by up to 30 ms. When a note counts as hit stays as it was.
- **Both games on Linux: a newer picture on the screen**, with AMD or Intel graphics and Mesa 25 or older, as Ubuntu
  24.04 and Linux Mint 22 have it. Where the game runs through X11, a frame is there one refresh sooner in a song of the
  Mac game's, and two in Learn & Play (17 and 33 ms at 60 Hz). Learn & Play's menus answer your keys 30 ms sooner. With
  Mesa 26 it was so already.
- **Linux: look at the game's Display Lag Correction again**, if you have set it by eye (OPTIONS, VISUAL SETTINGS). The
  notes come sooner than before: with Mesa 25 or older by about 17 ms in the Mac game and 40 to 50 ms in Learn & Play,
  with Mesa 26 by up to 16 ms in Learn & Play alone. Lower the setting by as much. A new profile has 50, which is more
  than most computer monitors need. Begin there with 10.
- **Both games on Linux: Note timing.** A new setting in **Settings and switches** moves the notes and the lyrics
  against the music, in milliseconds, for a screen that shows the picture late or speakers that are a few milliseconds
  late. Set the game's own **Display Lag Correction** first (OPTIONS, VISUAL SETTINGS). Note timing adds to it, and can
  also bring the notes later. When a note counts as hit doesn't change. On arm64 Linux, the Mac game has to be built
  again for this version.
- **Learn & Play on Linux: an even note highway with `ExclusiveMode=0`.** With that line in the game's `Rocksmith.ini`,
  one frame in six showed the notes a little too far or too short.
- **Low-latency presentation on Linux does more on a Wayland desktop.** With it on, a frame is on the screen up to a
  refresh sooner, if your PC has time to spare. Where it can't keep up, it is as without the setting for a while.
- **Learn & Play: no more grey highway after resizing the window at the start.** In Windowed mode, a window resized
  about two seconds after the start could leave the whole run without most of its shaders: a grey highway and amps, and
  a menu room with parts missing. The new size now waits a moment. On the Mac and on Linux.

- **An accented letter in a profile stays (Linux, the Mac game).** A letter past plain English in a player's profile, as
  in a name or a tone's title, was left out of the save, and out of what was read back from a Mac's save.

- **The Mac game's videos on the Mac look as the game's own library shows them.** The picture drifted as a video went on,
  and half a second of the sound near its start was missing.

- **For mod authors: four more hook points**, `rtpc_cache_add`, `rtpc_cache_drop`, `rtpc_cache_update` and
  `audio_service_end`, in both games. A hook there has to leave the call to the game, as a lock is held around it.
- **The Mac game's setup on arm64 Linux uses the whole processor.** It chose how many files to compile at once from the
  memory free as the build began. With Steam still open on a Raspberry Pi 5 that could be one, to the end. Now more run
  as memory gets free, in Learn & Play's setup too.

- **The Mac game on arm64 Linux has its busiest functions as native code**, 51 of them: the walk through the scene, the
  drawing, the sound engine's effects and the note detection. Nothing looks or sounds different.
- **The Mac game on Linux has its busiest functions as native code**, on a PC and on arm64: 51 of them. They are the
  walk through the scene, the drawing, the sound engine's effects and the note detection. Nothing looks or sounds
  different.
- **The Mac game on Linux has its busiest functions as native code**, on a PC and on arm64: 59 of them. They are the
  walk through the scene, the drawing, small blocks of memory, the sound engine's effects and the note detection.
  Nothing looks or sounds different.
- **The Mac game on Linux has its busiest functions as native code**, on a PC and on arm64: 68 of them. They are the
  walk through the scene, the drawing, small blocks of memory, the note highway, the sound engine's effects and the
  note detection. Nothing looks or sounds different.
- **The Mac game on Linux has its busiest functions as native code**, on a PC and on arm64: 78 of them. They are the
  walk through the scene, the drawing, small blocks of memory, the note highway, the particles, the sound engine's
  effects and the note detection. Nothing looks or sounds different.
- **The Mac game on Linux has its busiest functions as native code**, on a PC and on arm64: 89 of them. They are the
- **The Mac game on Linux has its busiest functions as native code**, on a PC and on arm64: 95 of them. They are the
  walk through the scene, the drawing, small blocks of memory, the note highway, the particles, the searches for the
  scene's things, the sound engine's effects and the note detection. Nothing looks or sounds different.
- **The Mac game on Linux has its busiest functions as native code**, on a PC and on arm64: 112 of them, the ones Learn
  & Play has. They are the walk through the scene, the drawing, the note highway, the particles, small blocks of
  memory, the sound engine's effects and the note detection. Nothing looks or sounds different.

- **Trials for less guitar delay, in both games on the Mac and on Linux**, in **Settings and switches**. Four switches
  take 1 to 2 ms each off the way through the game's sound engine. **Sound engine block** makes the engine work in smaller
  steps: 128, 64 or 32 frames in place of 256 (Learn & Play: of 128). **Render sound when it is needed** is new on the Mac,
  and in Learn & Play: it takes off the most there, 8 to 16 ms, and leaves the sound as it is. All are off by default.
  Choose Off again if the guitar ticks or sounds wrong. The figures were measured on Linux.

- **For mod authors: seven more hook points** in both games. In `rtpc_cache_add`, `rtpc_cache_drop`, `rtpc_cache_update`
  and `audio_service_end` a hook has to leave the call to the game, as a lock is held around it. `ak_action_delay`,
  `ak_limiter_settings` and `ak_expander_settings` are the sound engine's, with a wait before a sound and two effects'
  settings.

- **Refreshing the game files no longer stops at a song file with an odd name.** A song from an old zip can have a
  letter such as ö written in an old way in its file's name. If the game's **ENUMERATE** entry had copied it in, each
  refresh ended with an error.
