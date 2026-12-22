# Getting the game image on Linux

## Which path do I need?

Neither. Open the AppImage and run the setup.

The Linux edition needs no capture: no Windows PC, no harvester and no seed. A capture is for Learn & Play, whose
Windows program is packed with VMProtect. The Mac game is only encrypted by SteamStub. So everything happens on the
Linux PC during the setup.

Learn & Play on Linux (not released) needs no capture either. The AppImage carries the seed, as the Mac installer
does, and its setup unpacks your own exe with it ([Windows capture](../windows/CAPTURE.md)).

## Path A: harvest the image

Not needed. The setup has Steam for Linux download the Mac game. It then decrypts the game's code from the file on disk
with the Mac edition's own tool (`tools/steamless/decrypt.py`). This takes a few seconds and doesn't start the game. How
the setup does it: [The steps](details/INSTALL.md#the-steps). How it works:
[DESIGN.md](DESIGN.md#getting-the-game-image).

## Path B: capture the seed

Not applicable. A seed is VMProtect state, and the Mac game has no VMProtect.
