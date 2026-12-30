# Whole-image build

`build.sh [--jobs N] [gen_image.py options]` builds the whole game image:

1. It generates C for every function start in `__text`. The generation is incremental: a translation unit (TU) file
   is rewritten only when its content changes, so ninja recompiles only those.
2. It builds `libgame_rc.a` with ninja.
3. It links `smoke/smoke_main.c` against the runtime and the import thunks. Undefined symbols at that link are listed
   in `obj/undefined.txt`. They are stubbed with aborting functions, so the test can still run.
4. It checks zlib's `adler32` and `crc32` against the system libz.

`app/build-m4.sh` runs it with the override skip lists.

Run alone, it puts the generated C in `analysis/ws7/recomp/gen`, and the objects and `libgame_rc.a` in
`analysis/ws7/recomp/obj`. Git ignores both. The generated C is large, and `gen` may be a symlink to another disk.
`RC_GEN_DIR` and `RC_OBJ_DIR` move them; `app/build-m4.sh` sets them to `gen` and `obj` in its build folder.

Other environment variables: `RC_CFLAGS` (default `-w -DRC_ABI_TRUST`), `RC_OPT` (`-O2`), `RC_TSO`, `RC_IMAGE`,
`RC_PY`, `RS_NINJA`, `RC_SMOKE` (`0` skips the smoke test) and `RC_TARGET` (default `mac-x64`). The script's header
says what each does.

- `optflags.sh`: the optimisation switches that every build script sources.
  - `RC_LTO=thin` compiles the TUs, runtime, thunks and overrides as bitcode. ThinLTO then runs at the app link, at
    `RC_OPT`, with `RC_LTO_JOBS` threads and `-Wl,-cache_path_lto` (`RC_LTO_CACHE`).
  - `RC_PGO=gen` adds `-fprofile-instr-generate`. The app names the profile `RC_PGO_DIR/rs-%p%c.profraw`. It uses
    continuous mode because the game ends with `_exit`, which skips the profile writer.
  - `RC_PGO=use:FILE` adds `-fprofile-instr-use`. The profile is an implicit ninja input.
  - `--o1` TUs are never bitcode, so the link-time optimiser can't take them past -O1.
  - With `RC_LTO`, the smoke test is skipped unless `RC_SMOKE=1`, because it would be a second whole-image LTO link.
- `pgo-merge.sh OUT.profdata DIR|FILES`: runs `llvm-profdata merge` on a gen build's `.profraw` files.
- `gen_image.py`: the translation, in parallel. It chunks the TUs by instruction count (`--chunk-insns`), makes
  stubs for rejected functions, and writes `decls.h`, `table.c`, `manifest.json` and `build.ninja`.
  - `--skip FILE` (repeatable): the functions not to translate, a line `ADDR`, `ADDR drop`, `ADDR empty` or `ADDR wrap`
    each ([what each means](../../../../docs/recompiler/README.md#the-64-bit-front-end-mac)).
  - `--o1 FILE`: functions compiled alone at -O1.
  - `--only LO-HI`: that address range alone, for experiments.
  - `--target ID`: the game's tables (`tools/targets`), its edits and mid points, and a check of the image against
    `target.toml`.
  - `--tso-ranges FILE`: TUs in those ranges get `-DRC_MO_TSO` (`RC_TSO`). The default is the whole image. Two kinds
    of access stay unfenced inside them ([which](../../../../docs/recompiler/README.md#the-64-bit-front-end-mac)).
    `RC_RELAXED=0` turns the relaxed list off when the C is generated.
- `gen_image_pe.py`: the same for a 32-bit PE image. `win-x86/install/lp_build.py` runs it, and so do
  `win-x86/build/translate.sh` and `build_modules.sh` by hand
  ([docs/recompiler](../../../../docs/recompiler/README.md#the-32-bit-front-end-windows)). `--no-gaps` leaves out code
  that nothing refers to ([PE images](../../../../docs/recompiler/README.md#pe-images-several-per-process)).
