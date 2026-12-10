# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use: the bold lead says what is now true, the rest says what it was
like before. Say which edition when it isn't every one. tools/release/bump.py moves these entries into the release
notes and empties this file. -->

- **Seven-String Guitar no longer throws a note check's return off** (the Mac and Linux editions): one of its edits
  gave a function of the note detection (`0x100110f60`, which a note with some techniques reaches) 32 bytes more
  stack and didn't give them back at its end, so the function returned with the stack out of step and its
  caller's registers taken from the wrong places. On Linux the game crashed mid-song, on the note detection's
  thread. The edit's partner at the function's end is in the Mac target's tables now.
- **RS Re-ARMed now runs on Linux.** A third edition plays the Steam macOS version of Rocksmith 2014 Remastered on an
  x86-64 PC with Linux: the game's own x86-64 code runs as it is, not through Wine or Proton. It is one AppImage for
  any distribution with glibc 2.35 or newer (it is built on Ubuntu 22.04), and its first start sets the game up from
  your own Steam: Steam for Linux downloads the Mac edition and the DLC your account owns, and the game doesn't have
  to be installed in Steam. It has the Mac edition's built-in fixes, Settings and switches… and folders, in
  `~/.local/share/rs-rearmed` laid out as the Mac app's home, with the sound through PipeWire, JACK, PulseAudio or
  ALSA and the picture through OpenGL. It reads the Mac song archives (`*_m.psarc`), as the Mac game does: custom
  songs must be the Mac versions, and the PC archives (`*_p.psarc`) of a Windows or Proton setup are not read. Not on
  Linux: Learn & Play (Steam has no Mac download of it), and what needs Metal (MetalFX upscaling, the colour choice).
  Mods are Linux builds (`.so`), released on their own: rearmed-mods has one, with all its mods but Tone Host, whose
  helper is a Mac program, and Song Stems, a Mac feature for now; RS Companion and rearmed-songbridge have none.
  Played on a Bazzite PC, a Steam Deck and an Arch desktop. Before, RS Re-ARMed ran on Apple Silicon Macs alone.
  Install: below, and the [Linux install guide](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/INSTALL.md).
- **Mods for Linux** (Linux edition): a mod is a `.so` for x86-64 Linux, built against the same headers (`rc_mod.h`
  and the rest), with the Mac target's hook points, edits, mid points and names, loaded from
  `~/.local/share/rs-rearmed/mods/`; a Mac `.dylib` doesn't load there. What differs from the Mac: the process is
  `rs-rearmed`; `rc_slide` is 0, as the game's image is at its own addresses; there is no `game-dir` file and no
  `libnetguard.dylib`, as the network guard is in the program, and no socket but a local one can be made, by a mod or
  a program it starts; the mid points are written and the game's code made read-and-run once the mods have loaded,
  so a mod adds its mid points' hooks in its constructor (one added later is refused, with a line in the log); and
  the program exports `rs_picture_grade`, a colour grade of the whole picture
  ([details](https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/DESIGN.md#built-in-fixes-and-mods)). Before,
  a mod was a Mac `.dylib` alone.
- **The game finds its profiles when Steam starts it as a non-Steam game.** Steam gives a program added to it with
  Add a Non-Steam Game its own number for the shortcut, and the offline Steam layer took that for the game's, so such
  a start looked for the saves in an empty folder of that number and asked for a new profile. It now keeps the game's
  own (221680) for a shortcut's number. (The Mac and Learn & Play editions, and Linux's from its start: the shared
  Steam layer. Found in a Steam Deck's Game Mode with the Linux edition.)
- **Lower guitar latency** (Mac edition), a new switch under Audio and guitar input in Settings and switches
  (Advanced), off by default: the guitar's input keeps no spare buffer, 2.7 ms less delay at the default 128 frames,
  if the interface keeps up. When a session's timing keeps finding the input late, the spare comes back, and it goes
  again once it has been unneeded for half a minute. Measured on Linux through an interface: 25.4 ms from its input to
  its output without it, 22.7 ms with it. (`RS_AUDIO_INPUT_LEAN=1`. Learn & Play's input queue has no spare of this
  kind.)
- **Dropping stale guitar input no longer clicks.** Drop stale guitar input (on by default) cut a buffer's worth of
  the guitar's sound out at once, 2.7 ms at 128 frames, a jump that could click; the sound now fades from the buffer
  it drops into the newest one over one buffer's length, with no added delay. (Mac edition. Learn & Play drops stale
  input its own way, without the fade yet.)
- **The setup finds your Steam account when Steam has no ownership ticket or appmanifest for the game.** It said "no
  Steam account found" and recorded none; it now records the account Steam last signed in, the one the game plays as
  anyway. Where Steam has the ticket, as on a Mac with the game installed in Steam, nothing changes. (The Mac and
  Learn & Play editions, and Linux's from its start: the shared game-file copy.)
