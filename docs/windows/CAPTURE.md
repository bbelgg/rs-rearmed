# Getting the Learn & Play game image on a Windows PC

You need nothing on this page if you use the released installer. This page is for building from a clone, or for
making a release.

## Which path do I need?

| I want to… | Use |
|---|---|
| Install the game with the released installer | Neither: it has the seed |
| Build a clone of the repository, with no seed | **Path A** (harvest) |
| Ship a release for a new Steam build of the game | **Path B** (seed) |

The Windows game's code is encrypted on disk and only decrypted in memory while it runs. The build needs it
decrypted: the game image. The released installer makes it on the Mac by itself.

## Path A: harvest the image

For a build without the seed. It takes about 5 minutes on a Windows PC where you own the game on Steam.

The harvester reads the running game's memory, with no debugger or injection. It ships prebuilt at
`win-x86/harvest/rsharvest2.exe` ([its README](../../win-x86/harvest/README.md)). The PC needs nothing installed for
it.

### On your Mac

The installer and `learn-play.sh` do this by themselves when they find no seed. They put the files in `harvest` in
the build folder. To do it by hand, export the harvester's files to a folder you can take to the PC:

```bash
python3 win-x86/install/lp_install.py harvest-export ~/Desktop/harvest-kit
```

### On the Windows PC

1. Install **Rocksmith 2014 Learn & Play** from Steam if it isn't there.
2. In the `harvest-kit` folder, double-click **`harvest-game.bat`**. The game starts, with the recorder.
3. Reach the main menu, start any song, and play about 30 seconds.
4. Switch to the recorder window and press **Enter**. It writes **`Desktop\rs-harvest.zip`**.

### Back on your Mac

Copy `rs-harvest.zip` to the Mac and unzip it. Choose the folder in the installer app, or run:

```bash
tools/play-native/learn-play.sh ~/Downloads/rs-harvest
```

The capture is your own game's data and stays with you. You need it once: the image built from it is kept for later
runs.

## Path B: capture the seed

A maintainer does this once for each Steam build of the game. With the seed, `lp_unpack.py` unpacks the exe on any
Mac, with no Windows. The seed ships in the released installer app (about 190 KB, no game code), never in git. With
it, the installer and `learn-play.sh` make the game image by themselves.

The seed is VMProtect's state partway through unpacking. It is made on the Mac, in a QEMU VM that runs Windows with a
GDB stub (`qemu_vm.sh`, `qemu_capture.py` and `make_seed.py --from-gdb` in `win-x86/unpack/`). It takes about two
hours, most of it the Windows install. It needs a 32-bit Windows ISO and a Path A capture of the same build.

The steps are in [win-x86/unpack/README.md](../../win-x86/unpack/README.md). To put a seed into a release, see
[Shipping the seed](../../win-x86/unpack/README.md#shipping-the-seed). To try one from a clone:

```bash
LP_SEED=/path/to/seed.bin tools/play-native/learn-play.sh
```
