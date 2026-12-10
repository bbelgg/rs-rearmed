# The next release: what's new

<!-- One entry for each change a player or a mod's author will notice, added in the same piece of work as the
change, in the words the release notes will use: the bold lead says what is now true, the rest says what it was
like before. Say which edition when it isn't both. tools/release/bump.py moves these entries into the release
notes and empties this file. -->

- **The Mac edition and Learn & Play run on iPhone and iPad (experimental).** Built from a clone with your own Apple
  account (Xcode 26.5) and put on your device from your Mac with the game files, saves and settings from your install
  ([ios/README.md](../../ios/README.md)); nothing is shared or published, because the app carries the game. Both are
  played by touch alone (one finger the mouse, two fingers the wheel and Escape, a bar of the keys the menus name that
  hides while a song is played), with guitar input from the Real Tone Cable or
  a USB audio interface. The Mac edition has been run on an iPad Air (a free Apple account is enough): the game
  offline with the network guard in place, a song with a real guitar, the sound and the input back after Siri or a
  trip to the background, 16:9 with bars on any screen (`RS_WINDOW_ANY_SHAPE=1` fills it). Learn & Play was run on an
  iPhone 15 Plus; custom songs AirDropped to the device are copied in from a song folder the app is given once. The
  device's saves are its own: the deploy copies yours only to an app that has none, and `pull` brings them back.
