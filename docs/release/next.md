# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use: the bold lead says what is now true, the rest says what it was
like before. Say which edition when it isn't both. tools/release/bump.py moves these entries into the release
notes and empties this file. -->

- **The game finds its profiles when Steam starts it as a non-Steam game.** Steam gives a program added to it with
  Add a Non-Steam Game its own number for the shortcut, and the offline Steam layer took that for the game's, so such
  a start looked for the saves in an empty folder of that number and asked for a new profile. It now keeps the game's
  own (221680) for a shortcut's number. (Both editions: the shared Steam layer. Found in a Steam Deck's Game Mode on
  the Linux branch.)
