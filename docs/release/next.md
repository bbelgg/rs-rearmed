# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use: the bold lead says what is now true, the rest says what it was
like before. Say which edition when it isn't every one. tools/release/bump.py moves these entries into the release
notes and empties this file. -->

- **RS Re-ARMed now runs on Linux.** A third edition plays the Steam macOS version of Rocksmith 2014 Remastered on an
  x86-64 PC with Linux: the game's own x86-64 code runs as it is, not through Wine or Proton. It is one AppImage for any
  distribution with glibc 2.35 or newer (it is built on Ubuntu 22.04), and its first start sets the game up from your
  own Steam: Steam for Linux (tried with Valve's, Ubuntu's own package and Canonical's snap) downloads the Mac edition
  and the DLC your account owns, and the game doesn't have to be installed in Steam. It has the Mac edition's built-in
  fixes, Settings and switches and folders, in `~/.local/share/rs-rearmed` laid out as the Mac app's home, with the
  sound through PipeWire, JACK, PulseAudio or ALSA and the picture through OpenGL. It reads the Mac song archives
  (`*_m.psarc`), as the Mac game does: custom songs must be the Mac versions, and the PC archives (`*_p.psarc`) of a
  Windows or Proton setup are not read. Not on Linux: Learn & Play (Steam has no Mac download of it), and what needs
  Metal (MetalFX upscaling, the colour choice). Mods are Linux builds (`.so`), below. Played on a Bazzite PC, a Steam
  Deck, an Arch desktop, two Ubuntu PCs (24.04 and 26.04.1) and a Linux Mint 21.3 PC. Before, RS Re-ARMed ran on Apple
  Silicon Macs alone. Install: below, and the [Linux install
  guide](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/INSTALL.md).
- **Mods for Linux** (Linux edition): a mod is a `.so` for x86-64 Linux, built against the same headers (`rc_mod.h` and
  the rest), with the Mac target's hook points, edits, mid points and names, loaded from
  `~/.local/share/rs-rearmed/mods/`; a Mac `.dylib` doesn't load there. The overlay API (`rs_overlay.h`) and the render
  API (`rs_render.h`, on OpenGL, with the Mac edition's hashes) work as on the Mac. What differs from the Mac
  ([details](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/DESIGN.md#built-in-fixes-and-mods)): the process
  is `rs-rearmed`; `rc_slide` is 0, as the game's image is at its own addresses; there is no `game-dir` file and no
  `libnetguard.dylib`, as the network guard is in the program; its system-call filter lets a mod, and any program a mod
  starts, make no socket but a unix or netlink one: IP is refused, loopback too, so a mod's local server takes a unix
  socket where the Mac's guard allows loopback (it is no sandbox: a service outside it, such as the system's name lookup
  or a running browser, asked over a local socket can still go online); mods load only while that filter is in force
  (where it can't be set, none is loaded, as Learn & Play loads mods only with its guard); the mid points are written
  and the game's code made read-and-run once the mods have loaded, so a mod adds its mid points' hooks in its
  constructor (one added later is refused, with a line in the log); with PulseAudio and ALSA (exclusive mode too) a
  guitar input's buffer passes the hook point `si_io` on the output's thread, not the input's; and the program exports
  `rs_picture_grade`, a colour grade of the whole picture, and `rs_window_screen`, the screen the game's window starts
  on. rearmed-mods' Linux build, from its 0.22.0, has all its mods but Tone Host, whose helper is a Mac program, and
  Song Stems, a Mac feature for now; RS Companion has none. Before, a mod was a Mac `.dylib` alone.
- **The Mac edition and Learn & Play run on iPhone and iPad (experimental).** Built from a clone with your own Apple
  account (Xcode 26.5) and put on your device from your Mac with the game files, saves and settings from your install
  ([ios/README.md](https://github.com/bbelgg/rs-rearmed/blob/main/ios/README.md)); nothing is shared or published,
  because the app carries the game. Both are played by touch alone (one finger the mouse, two fingers the wheel and
  Escape, a bar of the keys the menus name that hides while a song is played), with guitar input from the Real Tone
  Cable or a USB audio interface (in the Mac edition also one plugged in while the game runs). The Mac edition has been
  run on an iPad Air (a free Apple account is enough): the game offline with the network guard in place, a song with a
  real guitar, the sound and the input back after Siri or a trip to the background, 16:9 with bars on any screen
  (`RS_WINDOW_ANY_SHAPE=1` fills it). Learn & Play was run on an iPhone 15 Plus before the app became shared, and not on
  a device since. Your song library isn't copied with the game files, as it can be larger than the device: put songs
  into the app's `game/dlc` with the Files app, or give the app a song folder once (the key bar's MORE) to have them
  copied in, or open one with the app (AirDrop), then press ENUMERATE; a later deploy leaves them alone, and
  `RS_IOS_DLC=1` (`LP_IOS_DLC=1`) copies your Mac's songs too, refused when they don't fit on your Mac first. The
  device's saves are its own: the deploy copies yours only to an app that has none, and `pull` brings them back. The app
  loads no mods.
- **Seven-String Guitar no longer throws a note check's return off** (Mac edition): one of the edits rearmed-mods'
  Seven-String Guitar switches on gave a function of the note detection (`0x100110f60`, which a note with some
  techniques reaches) 32 bytes more stack and didn't give them back at its end, so with Seven-String on the function
  returned with the stack out of step and its caller's registers taken from the wrong places. It was found when the
  Linux edition, which runs the same edits, crashed mid-song with Seven-String on, on the note detection's thread;
  with the fix the same song no longer crashes there. The Mac edition's edit is the same table's, translated, so its
  function read the same wrong places: what that did there is inferred from the code, not seen in a song. The edit's
  partner at the function's end is in the Mac target's tables now; the Linux edition has it from its start.
- **The game finds its profiles when Steam starts it as a non-Steam game.** Steam gives a program added to it with
  Add a Non-Steam Game its own number for the shortcut, and the offline Steam layer took that for the game's, so such
  a start looked for the saves in an empty folder of that number and asked for a new profile. It now keeps the game's
  own (221680) for a shortcut's number. (Learn & Play, whose app is the program Steam starts, though not tried there,
  and Linux's from its start: the shared Steam layer. The Mac edition's launcher passes none of Steam's settings to
  the game, so it never had this. Found in a Steam Deck's Game Mode with the Linux edition.)
- **Lower guitar latency**, a new switch under Audio and guitar input in Settings and switches (Advanced), off by
  default: the guitar's input keeps no spare buffer, 2.7 ms less delay at the default 128 frames, if the interface keeps
  up. When a session's timing keeps finding the input late, the spare comes back, and it goes again once it has been
  unneeded for half a minute. Measured on Linux through an interface: 25.4 ms from its input to its output without it,
  22.7 ms with it. Played on a Mac with the output at 32 frames, with no problem heard, though at 32 it may keep its
  spare all the same: off is the advice at 32 for now. (`RS_AUDIO_INPUT_LEAN=1`. The Mac edition, and Linux's from its
  start with PipeWire and JACK: the Mac game's guitar input, which both run; with PulseAudio, exclusive mode and ALSA,
  Linux's guitar input keeps no spare anyway. Learn & Play's input queue has no spare of this kind.)
- **Dropping stale guitar input no longer clicks.** Drop stale guitar input (on by default) cut a buffer's worth of
  the guitar's sound out at once, 2.7 ms at 128 frames, a jump that could click; the sound now fades from the buffer
  it drops into the newest one over one buffer's length, with no added delay. (The Mac edition, and Linux's from its
  start: the Mac game's guitar input, which both run. Learn & Play drops stale input its own way, without the fade
  yet.)
- **The setup finds your Steam account when Steam has no ownership ticket or appmanifest for the game.** It said "no
  Steam account found" and recorded none; it now records the account Steam last signed in, the one the game played as
  anyway, and the game keeps playing as it, whoever signs in to Steam later, until the game files are refreshed, as with
  an account found by its license. Where Steam has the ticket, as on a Mac with the game installed in Steam, nothing
  changes. (The Mac and Learn & Play editions, and Linux's from its start: the shared game-file copy.)
