# Getting the game image on Linux

The Linux edition needs no capture: no Windows PC, no harvester and no seed. Those belong to Learn & Play, whose
Windows exe is packed with VMProtect ([Windows capture](../windows/CAPTURE.md)). The Linux edition runs the Steam macOS
game, which is only encrypted by SteamStub, so everything happens on the Linux machine during the setup.

Learn & Play on Linux (not released) needs no capture either: the AppImage carries the seed, as the Mac installer
does, and its setup unpacks your own exe with it ([Windows capture](../windows/CAPTURE.md)).

## Path A: harvest the image

Not needed. The setup has Steam for Linux download the Mac game, then decrypts its code from the file on disk with the
Mac edition's own tool (`tools/steamless/decrypt.py`), in a few seconds, without starting the game. How the setup does
it: [INSTALL.md](INSTALL.md); how it works: [DESIGN.md](DESIGN.md#getting-the-game-image).

## Path B: capture the seed

Not applicable. A seed is VMProtect state, and the Mac game has no VMProtect.

## Which path do I need?

Neither. Open the AppImage and run the setup.
