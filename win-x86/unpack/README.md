# Offline VMProtect unpack (Learn & Play Windows exe)

Steam licenses the Learn & Play edition for Windows only. A Mac-only owner can download only the **Windows** game
(depot 221683). Its exe is 32-bit and packed with VMProtect: the real `.text`, `.rdata` and `.data` are empty on
disk, and are decrypted only in memory while the game runs.

This module makes the clean image the recompiler starts from. It works on the user's Mac, from the user's own exe,
**without running Windows and without shipping any game code**.

## How it works

VMProtect's bootstrap decompresses, relocates, resolves imports and jumps to the OEP. It is virtualised, and it
guards itself with an anti-debug verdict that no emulator input can clear. But the **decompression** of the four
sections runs *before, and independently of,* that verdict. It is a **deterministic** function of the VM state.

So a small *seed*, the VM state at the point where decompression begins, is captured **once** and shipped. On the
user's Mac the unpacker:

1. lays the user's exe from disk out at its section VAs (this is game content, which we never ship);
2. applies the seed: a small `.UBX` scratch delta, the VM registers, the GDT, and VM stack and heap scratch;
3. maps synthetic kernel32 stubs (VMProtect reads only one anti-hook byte per call target, and a benign
   `8b ff 55 8b ec` prologue passes it: **no real DLL bytes**);
4. runs the decompression in Unicorn and dumps the image.

The output is deterministic: the same exe and seed give the same SHA-256 on every run.

## Current status

**It works for the depot build (SHA-256 `bb056959...`, 24.5 MB), through to playing a song.** A run takes about
half a minute on an M2. The installer and `learn-play.sh` take this route whenever a seed is there
(`lp_install.py game-image`).

The output is the game as loaded at `0xf80000`, the base the port's tables are for. Its `.data` is as at load.

`OUT.relocs`, beside the output, holds the exact relocation sites. Without them the recompiler misses functions
reached only through a pointer. VMProtect's own relocation table stays packed, so the sites come from comparing
the output with a copy of the game loaded elsewhere (`make_seed.py --loaded`). For this build that copy was a
capture.

Compared with the image of a capture on Windows ([harvest](../harvest/README.md)):

- `.text`, `.rdata`, `.rsrc`, the import tables and the wrapper table are identical.
- `.data` is identical as far as the unpacked image stores it. Past that, the capture has runtime state, which the
  game runs without.
- VMProtect's own sections (`.UBX0/1/2`) differ. They are not translated.
- The translated functions are the same but for one, leaving out the overrides
  (`tools/targets/names/overrides/win32.list`).

## Making a seed: the QEMU capture

A full-system QEMU guest runs real Windows with real DLLs. VMProtect's bootstrap runs through to the game in it,
and the GDB stub's watchpoint is outside the guest's sight. This is a one-time developer step per exe build, on
the Mac. It takes about two hours, most of it the Windows install.

1. **Create the VM**: `./qemu_vm.sh create <windows.iso>`, a 32-bit Windows 10. With QEMU's default CPU, Windows
   never gets past its boot manager, so the script uses `-cpu max,hypervisor=off`.
2. **Put the exe in**: with the VM off, copy the exe into the shared folder (the folder is read at boot). Then
   run `./qemu_vm.sh run`.
3. **Boot**: `python3 -I qemu_capture.py <exe> capture.bin`, and stop it at the desktop.
4. **Start the game once** in the guest. Start it from a folder with `steam_api.dll`, `bink2w32.dll` and
   `d3dx9_42.dll`, with the Visual C++ 2010 runtime installed. It stops at "Please make sure Steam is running".
   **Leave that open**, and read its address:
   `powershell -noexit -c "(Get-Process Rocksmith2014).MainModule.BaseAddress"`.
5. **Capture**: run `python3 -I qemu_capture.py --base <address> <exe> capture.bin`, then start the game again.
   Windows randomises the address once per boot (`MoveImages=0` does not stop it), but a second copy lands where
   the first one is. The guest stops within seconds, on VMProtect's first write to `.text`.
6. **Make the seed**: `python3 -I make_seed.py --from-gdb capture.bin <exe> seed.bin --loaded rs_harvest2.bin`.
   It keeps only the pages the decompression touches. It blanks the text in them (the guest's environment and
   device paths), checks that the result is repeatable, and records the output's SHA-256.

`--loaded` is a flat copy of the game loaded at `--run-base` (default `0xf80000`), for the relocation sites. A
later build would need one too. The first copy, left open in step 4, is such a copy at its own address, but
nothing reads it out yet.

`capture.bin` holds the process's resident memory, Windows DLLs included. It stays on the machine it was made on.
Only `seed.bin` ships.

## Builds

A seed belongs to one exe build. `make_seed.py` records the exe's SHA-256 in it, and `lp_unpack.py` refuses any
other exe. A new Steam build needs a fresh capture and seed.

## What ships, and what does not

- **Shipped** in the release's installer: `seed.bin` (~190 KB gzip). It holds VMProtect's VM scratch and register
  state: nine pages, and a delta of 285 bytes against the exe. One of those bytes is `.text`'s first decompressed
  byte. Most of its size is the relocation sites, which are offsets only.
- **No third-party code** is in the seed.
- The seed is read with an unpickler that accepts plain data only, so a tampered file can't run code.
- **From the user**: their own `Rocksmith2014.exe` (depot 221683, pinned build). We ship none of it.

`.gitignore` keeps `seed.bin` out of this repository: it is a VM-state blob keyed to one build of a commercial
game. `lp_install.py` looks for `$LP_SEED`, then for `seed.bin` next to this module. The installer
app passes its own copy as `LP_SEED`. Without a seed, the image comes from a capture.

## Shipping the seed

A release's installer carries the seed, from wherever the maintainer keeps it. `tools/release/package.sh` builds
and zips the installer, and refuses to go on without the seed ([docs/release](../../docs/release/README.md)):

```
RS_LP_SEED=/path/to/seed.bin tools/release/package.sh
```

The installer alone:

```
RS_LP_SEED=/path/to/seed.bin tools/installer/build.sh
ls "tools/installer/RS Re-ARMed Installer.app/Contents/Resources/seed.bin"
```

`build.sh` refuses a file that isn't a seed, and a path that isn't there. Without `RS_LP_SEED` it takes
`win-x86/unpack/seed.bin` if that is there. Otherwise it builds an app without a seed, which falls back to a
capture and says so. Check the line it prints: `with the seed: ...`.

The tag's source archive has no seed, and needs none: the app keeps the seed in its bundle.

## Files

| File | Purpose |
|---|---|
| `lp_unpack.py` | The unpacker that ships. `unpack(exe, seed) -> bytes`, or run it as a CLI. Needs `unicorn` and `pefile`. |
| `make_seed.py` | Makes a seed at build time (developers only). `--from-gdb capture.bin` reads a QEMU capture. Without the option it reads a Qiling snapshot, which exists only for an older build. |
| `qemu_capture.py` | Captures VMProtect's state from a QEMU guest through its GDB stub. Standard library only, no gdb. |
| `qemu_vm.sh` | Starts the QEMU VM: `create`, `setup`, `run` (with the GDB stub). |
| `test_lp_unpack.py` | Unit tests. The fast tests always run. The integration test is opt-in, through environment variables. |
| `test_qemu_capture.py` | Tests the capture against a fake GDB stub. |

## Running

```
pip install -r win-x86/install/requirements.txt
python3 -I lp_unpack.py Rocksmith2014.exe seed.bin output.bin
```

Or the whole image, as the installers make it:

```
python3 win-x86/install/lp_install.py game-image GAME_FOLDER Rocksmith2014.exe --py VENV/bin/python
```

## Tests

```
python3 -m unittest discover -s win-x86/unpack -p 'test_*.py'
```

The full integration test needs the exe and a seed:

```
RS_UNPACK_EXE=Rocksmith2014.exe RS_UNPACK_SEED=seed.bin python3 -m unittest win-x86/unpack/test_lp_unpack.py
```
