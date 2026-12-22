# Title-screen logo: "Re-ARMed 2026"

The title-screen logo gets a red graffiti tag, "Re-ARMed 2026", tilted across "REMASTERED". All three editions use
the same logo textures.

The logo is optional. At each start, the Mac launcher (`tools/play-native/launch.sh`), the Learn & Play app
(`win-x86/app/lp_main.c`) and the Linux edition's start (`linux/install/rs_install.py`) link the game copy's
`static.psarc` to `static.psarc.rearmed`, if that file is there.
`RS_REARMED=0` keeps the original logo. The install's own `static.psarc` is never changed.

The installs write the tagged archive straight into the game copy, never into Steam's folder: `install.sh` on the
Mac, `lp_install.py build` for Learn & Play, and on Linux the setup (`rs_install.py`, with `logo.py`). By hand:

```bash
RS_GAME_DIR="$COPY" tools/loadscreen/build.sh "$COPY/static.psarc.rearmed"   # COPY: .../RS Re-ARMed/game or .../learn-play/game
```

| File | What it does |
|---|---|
| `build.sh <out.psarc> [variant]` | Takes `gfxassets/views/logo_elk_final.dds` and `logo_graded_elk_final.dds` (both used by `titlescreen.gfx`) from the `static.psarc` in `$RS_GAME_DIR`. If there is a `static.psarc.orig`, or a game copy's `static.psarc.original`, it reads that instead. It draws the tag on both, encodes them as DXT5 with etcpak behind the game's original 128-byte DDS header, and repacks the archive. The output is deterministic. |
| `logo.py <static.psarc> <out.psarc>` | The same result with only the standard library. It is for a machine without Pillow, numpy, etcpak and Marker Felt, such as the Linux setup (`linux/install/rs_install.py`). It reads the tag from `tag.png` and lays it over the two textures. Only the 4 x 4 blocks the tag touches are decoded and encoded again, with its own DXT5 encoder; every other block keeps its bytes. It takes about two seconds. |
| `tag.png` | The tag alone (variant A), transparent elsewhere. It is our own artwork, made by `rearmed.py --tag-only tag.png`. Where Pillow, numpy and the font are present, `test_logo.py` checks that it matches what `rearmed.py` draws. |
| `test_logo.py` | The test of `logo.py` (ctest `loadscreen.logo`): the PNG reader, the blocks, the painting and the tag. |
| `rearmed.py` | Draws the tag on a 1024x256 logo PNG. `--variant A\|B\|C`: A, the default, goes over "REMASTERED"; B also strikes out "2014 EDITION"; C slashes across the whole logo. `--seed N` sets the seed. |
| `../psarc_extract.py`, `../psarc_pack.py` | Read a psarc, and rebuild one with some entries replaced. The other entries' blocks are copied byte for byte. |

`build.sh` needs a Python with Pillow, numpy and etcpak. Name one with `RS_PY=...`, or let `build.sh` make a venv in
`$RS_BUILD_DIR/loadscreen-venv`, which needs the network once. It encodes with etcpak because Pillow's own DXT5
encoder smears thin outlines; etcpak keeps the edges clean.
