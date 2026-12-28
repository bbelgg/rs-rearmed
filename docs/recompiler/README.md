# The recompiler

`tools/ws7/recomp` is the static recompiler that both ports are built with. It translates a game binary's machine
code to C once, at build time, and the C is compiled for arm64. Nothing is translated while the game runs. It has
two front ends, one per game binary, and one back end:

| | Mac port | Windows port (Learn & Play) |
|---|---|---|
| Input | x86-64 Mach-O, SysV ABI | 32-bit x86 PE, MSVC ABI (`cdecl`, `stdcall`, `thiscall`, `fastcall`) |
| Front end | `xlat/core.py` | `xlat/x86_32.py` (`Translator32`, the same emitters in 32-bit mode) |
| Generator | `build/gen_image.py` | `build/gen_image_pe.py` |
| Guest memory | the image at its slide in the host address space | a 4 GB window; guest address = `rc_mem + (uint32_t)addr` |
| Runtime | `runtime/rc_*` | `runtime/rc_*` plus `runtime/rc32_*` (`-DRC_GUEST32`) |
| Tables | `tools/targets/mac-x64` | `tools/targets/win-x86`, `win-x86/imports` (import sites) |

How each port uses it: [Mac design](../mac/DESIGN.md), [Windows design](../windows/DESIGN.md).

## What the C looks like

- Every function of the image becomes `F_<addr>(rc_ctx *c)`.
- Guest registers live in `rc_ctx`.
- The arithmetic flags are C locals of the function. This is exact for compiler-generated code, which never reads
  flags across a call. A few hand-written 32-bit helpers answer in a flag, or leave the caller's flags alone; they
  pass them through `c->ret_flags`.
- Calls between translated functions are C calls. Indirect calls and jumps look up the target address
  (`rc_lookup`, `rc32_icall`).
- Jump tables are resolved at translation time (`xlat/jumptab.py`).
- Capstone decodes. Its Python module makes an instruction a view of the library's structures and copies some of them at
  each look, which was more than half of a translation. `xlat/decode.py` reads an instruction once, into a plain object
  with the module's names and values, up to eight at a time. `RC_CAPSTONE_INSNS=1` takes the module's own again.
- Calls to imports go to thunks generated from prototypes (`thunks/`).
- A guest function handed to native code as a callback, such as a thread's start routine or a `qsort` comparator,
  becomes a trampoline from a fixed pool (`runtime/rc_tramp.c`).

The generator chunks the functions into translation units by instruction count. It writes:

- `decls.h`;
- `table.c`, from address to function;
- `manifest.json`, with each function's status, instruction count and inferred convention;
- a `build.ninja` that makes `libgame_rc.a`.

A function the front end can't translate gets a stub. If it is called, the stub fails and logs its address.
Translation is deterministic: the same image and options give the same C, whatever `--jobs` or `--batch` is.

## Per-game tables

Everything tied to one binary lives in `tools/targets/<target>/`: function addresses, calling conventions, struct
offsets, and the instructions a mod edits. The rest of the tree uses names. So one source builds for either game, and
one mod reads both. The files, what `targets.py gen` writes from them for a build, and the macros native code uses
are in [tools/targets/README.md](../../tools/targets/README.md).

- **No literal addresses or offsets in code.** Native code names what it touches of the game (`runtime/rc_abi.h`,
  `overrides/rc_ov.h`). That covers the Mac's override modules, the seam and the app, and Learn & Play's built-in
  fixes (`win-x86/shims/win32_overrides.c`). It also covers the differential tests (`shims/game/harness`,
  `shims/game/test`), which name the originals they run through mac-x64's tables.
- **Every target has a line for every name**: 1,595 symbols and 653 offsets. `unsupported REASON` says the game has
  no counterpart.
  - `win-x86` marks 274 symbols and 39 offsets that way: inlined by LTCG, Mac-only, not needed, or not proved. The
    other 1,321 and 614 are read from the Windows code.
  - `mac-x64` marks 76 and 48: what only Learn & Play's code has or needs.
- **A name means the same thing in every target that has it**, because a mod built once reads both. When the two
  games have something in different forms, each form has a name. Learn & Play's path table lock is `path_table_cs`,
  a `CRITICAL_SECTION`. The Mac's is `path_table_lock`, a pthread mutex.
- **What each build leaves out of translation is a table too.** An override module's functions are a list of names
  (`names/overrides/<module>.list`). `gen` writes the generator's skip file from it, with the target's addresses.
  There is one per module of the Mac build, `win32.list` for Learn & Play's built-in fixes, and `text.list` and
  `archive.list` for two modules of the Mac game's Linux builds alone. The code nothing
  reaches is in each target's `drops.map` ([Functions left out](#functions-left-out)).
- **`tools/targets/check.py`** (ctest `targets.check`) keeps the lists, the maps and the code in step, Learn & Play's
  own sources included ([what it fails on](../../tools/targets/README.md#adding-a-game-function-global-or-field)).

The Windows build uses its tables for the hook points, edits and mid points (`gen_image_pe.py --target`), for what a
mod asks for by name, and for its built-in fixes.

## Overrides and hook points

### Overrides

An override module (`tools/ws7/recomp/overrides`) defines `F_<addr>` for a game function in native code. The
generator is told with `--skip FILE` and doesn't generate it ([the skip file's lines](#the-64-bit-front-end-mac)).
The Mac port replaces whole libraries this way: zlib, libpng, libjpeg, Lua, the crypto, the efd framework, the
audio engine's CoreAudio side, the online layer, and the built-in fixes.

### Hook points

`runtime/rc_hook.h` has the calls.

- `rc_hook_add_name(name, pre, post, user)` runs code before and after a named game function. The names are in
  `tools/targets/names/hooks.list`. There are 28 points for mods, of which Learn & Play has 25. There are 168 more for
  a third and a fourth player (new in 1.24.0), of which the Mac game has 154 and Learn & Play 130. Both games have
  eleven more (not released): two for the native 7-Zip decoder of the Linux edition (`sz_folder_decode`,
  `sz_crc_update`), four for the lock on the menus' sound parameters, and one for a tone's sound banks
  (`tone_bank_loaded`), and four for the guitar's delay. And there are 6 for what a song does, in both games (new in
  1.25.0).
- Any number of hooks can share a point. They run as they were added, and mods load in the order of their file names.
  `rc_hook_add_order(name, pre, post, user, order)` puts one earlier (below 0) or later (new in 1.25.0).
- `rc_hook_add(addr, ...)` takes a Mac address.
- `rc_target()` names the target.

Both apps export this runtime to mods. A name the game doesn't have gives -1 and a log line, at load, in either
edition. Such a name is `unsupported` in the game's `symbols.map` and not taken by its platform layer.

A hook point is translated as `W_<addr>`. Until a hook is registered (`rc_hook_on`), its `F_<addr>` costs one load
and a branch more than the function. The generators refuse more than 512 hook points.

The apps' own code hooks them too. The built-in fixes that are one source for both editions
(`overrides/mods/mods_shared.c`) are hooks by name, built into both apps as a mod is built. They are the intro skip, the
song ownership during a mount, Player 2's saved input, the lock on the menus' sound parameters, and a tone's sound
banks told on the game's thread.

### What a hook sees

On every target a hook gets the Mac's SysV call.

- On the Mac, the hook gets the guest's context.
- On the 32-bit guest, its `rc_ctx *` is a view of the call (`runtime/rc32_hook.c`). The arguments are in
  `rdi rsi rdx rcx r8 r9` and `xmm0-7`, whatever the convention. A guest pointer shows as a host pointer; null stays
  null. The stack pointer points at a host copy of the return address.

What a hook changes goes back. Arguments go back before the original runs. The result goes back after it, to `eax`,
`edx:eax` or `st0`, by the prototype. A hook that makes the call itself gets the guest's `ret N` done for it. So
`rc_args` and `ov_ret_*`, which a mod has inline, mean the same in both.

The view is made from the point's prototype in `symbols.map`. Which prototypes are adapted and which are refused is
in [tools/targets](../../tools/targets/README.md#hook-points-on-a-target-with-another-abi). A stdcall, thiscall or
fastcall prototype is checked against the function's own `ret N` (`rc_hook_code_pops`, from the translator, which
warns too). `RC_HOOK_TRACE=name,name` logs a point's raw calls, refused ones included, to check a table in a run.

### Mods

`runtime/rc_mod.h` is what a mod includes. One source makes one arm64 dylib for both editions. The guide for authors is
[Writing a mod](../MODS.md), with a template.

- `RC_OFF`, `RC_SLOT`, `RC_ADDR` and `RC_GA` look the name up when the mod runs (`rc_off`, `rc_addr`, from the tables
  in `rc_target.c`).
- A guest pointer is read with `rc_mod_ptr` and `RC_HOST`.
- `OV_GUEST` calls by the game's convention (`rc_call_name`). That includes a Learn & Play `custom` function whose
  prototype names its registers. `rc_call_name_regs` is for any other, with the registers it takes its arguments in.
  `rc_call_name_f` is for a float among the arguments.
- Memory handed to the game must be guest memory: get it from `rc_guest_alloc` (malloc on the Mac, the guest's arena
  on a 32-bit guest). A pointer outside guest memory reaches the game as null, with a log line.
- `runtime/rc_mods.c` loads the `mods/` folder for both apps. It names the mod in each log line about one, and in a
  crash.
- `RC_MOD_API` (`rc_hook.h`) is the interface's level. A mod says which it needs with `RC_MOD_NEEDS`. The loader reads
  that from the file, before any of its code runs. Raise the level in a release that adds to the interface.

Learn & Play loads only a library that has `rc_mod_abi`, which `rc_mod.h` defines. A library built without it has
the Mac's offsets compiled in and reads a pointer as 8 bytes, so none of its code runs. The Mac loads both kinds.

### Files a mod serves

The header is `runtime/rc_file.h`, which `rc_mod.h` includes, and the code is `runtime/rc_file.c`. What it is for:
[Mac design](../mac/DESIGN.md#built-in-fixes-and-mods).

`rc_file_provide` registers a provider, at most eight. A provider answers for files the game opens for reading:
their size, date and bytes. It can add names to a folder's listing, and hide names the folder has.

A served file is a descriptor of its own: a placeholder opened on `/dev/null`, with a record beside it. Because it is
a real descriptor, the editions' file layers change in one way only. They call the runtime's `rc_file_*` functions in
place of the system's:

- the Mac through its import thunks (`thunks/gen_thunks.py`: `FILE_FUNCS`). A served `FILE` is `funopen`'s, with the
  placeholder as its `fileno`;
- Learn & Play in its Win32 seam (`win32_kfile.c`, `win32_ksync.c`).

For a file no provider serves, each `rc_file_*` function calls the system's. With no provider registered, this costs
one test of a counter.

Not offered:

- writing;
- a folder that doesn't exist;
- on the Mac, a file function other than the twelve bound ones. The game imports no other, and `gen_thunks.py` says
  so at the build if one appears.

A name a provider adds to a folder is listed once, whatever its letter case. A served `FILE` is buffered as a file
is (4 KB). A provider's `close` runs with no lock of the runtime's or the seam's held. `RS_FILE_LOG=1` logs each
served open, and each listing a provider added to.

### Edits of the game's files

The header is `runtime/rc_asset.h`, which `rc_mod.h` includes, and the code is `runtime/rc_asset.c`.

Many of the game's data files are inside its archives. A mod that replaces a whole archive undoes another mod's change
to it. So a mod registers an edit of the one file with `rc_asset_edit`, in its constructor. The runtime makes every
mod's edits in one new file, and the game opens that.

A file of any of the game's own archives can be edited, by its name there. The runtime finds the archive. There are two
routes to the game:

- **By name**: a file in one of the `cacheN.7z` archives of `cache.psarc`, and a movie (`.gfx`) of `static.psarc`. The
  game opens these by name, and the runtime gives it another file.
- **In the archive**: a file in any other `.psarc` of the game's folder or of a folder in it (`audio.psarc`,
  `base/game_split.psarc`), and a file in a `.7z` there, as the scenes are. The game opens these archives as files, and
  the runtime serves it the archive with the edits in it.

Not the songs in `dlc/`. Their files belong to one song each, there may be thousands, and a song's notes have an
interface of their own (`rc_chart.h`).

By name, what happens and when:

- The first time the game opens such an archive or movie, the runtime reads the version the game would have had: the
  overlay's for players 3 and 4, then the overlay's, then the game's own.
- It gives each edit the file, in the order the edits were registered. Each gets what the last one made.
- It writes the result to a `.part` file and renames it. Later opens in the run get the same file.
- An archive is written again with the other files' packed bytes as they were. The new version of a file is packed
  without matches (`rc_lzma_encode_literals`), so the archive grows.
- One edit runs at a time. Another thread that opens the same file waits for it. An edit that opens the file through
  the game gets the game's own.
- With no edit registered, a file opens as before, for one test of a counter.

In the archive:

- The game reads its `.psarc` files through `runtime/rc_file.c`. The runtime has a provider of its own there
  (`rc_file_provide_first`), registered once the mods have loaded, and only when there is an edit.
- The first time the game opens an archive, or asks for its size, the runtime reads its table of contents and runs the
  edits of the files in it. An archive with none of them is the game's own file, as before.
- What the game reads is the archive as its packer would have made it with the changed files
  (`rc_psarc_edit`): the same files in the same order, a new table with the game's encryption, the changed files packed
  again. The packer's own rules are kept: `.wem`, `.bk2`, `.7z` and `.sng` files are stored without packing, and a
  large one of the first three begins at a multiple of 8 KB.
- Only the table and the changed files are in memory. Every other byte is read from the archive as the game asks for
  it. Nothing is written.
- The provider is asked before the mods' own, and opens the archive through them. So an archive that a mod serves with
  `rc_file_provide`, or the scene for players 3 and 4, is edited as it is served, whichever mod loaded first.
  rearmed-songbridge serves archives in `dlc/` alone, which the edits leave to it.
- The overlay's copies of the sound banks for players 3 and 4 are edited too. The edit runs once for each copy, as the
  game opens one or the other by the number of players.

Where the files opened by name are written, by the name the game opens them by:

| Runtime | On disk, in the game's folder | The game's name for it |
|---|---|---|
| 64-bit | `mod-edits/cache7.7z`, `mod-edits/gfxassets-views-ge_game.gfx` | the same |
| 32-bit | `Update/mod-edits-cache7.7z`, ... | `c:\rocksmith2014\update\mod-edits-cache7.7z`, ... |

The game's archives are never written. Files of an earlier run are removed when the first one is made. A run without
edits leaves them there, and nothing reads them.

When something goes wrong, there is a log line and the game still gets a file:

- An edit that fails, or gives nothing, is left out. The others are made.
- An edit registered after the game opened its first file with edits is refused.
- When an archive is damaged, or the new file can't be made, written or opened, the game opens the one it would have.
- An edit of a name that no archive has gives no line. The archives are read only when the game opens them.

Each edit's line has the mod's library, the file and its sizes before and after. All start with `[rc] file edit`.

A mod may still take a whole archive over with its own hook on `frontend_open_file`. If no edit is for that archive,
this works as before. If one is, the two don't combine. On the Mac and on Linux with the Mac game, the file with the
edits wins. In Learn & Play the mod's hook runs first, and its file wins.

`runtime/rc_asset_help.h` has helpers for a mod's edit, all in the header: a value of a JSON text by its path
(`rc_json_find`, `rc_json_replace`) and a chunk of a Wwise sound bank by its four letters (`rc_bnk_find`).

`overrides/mods/mods_shared.c` chooses the file for both editions (`rs_mods_open_file`). `runtime/rc_psarc.c` and
`runtime/rc_7z.c` read the archives, with the key in the game's image. They and `rc_asset_int.h` are the runtime's own:
a mod can't link to them, and may have its own copies.

### Native code on the guest's own context

The overrides run on the guest's own context.

- `OV_ARGS_OF(name, a, c)` reads the arguments by the name's convention.
- `OV_ARGS_CC(a, c, cc)` does the same for a helper that serves several functions.
- Neither compiles for a `custom` function; those are read by hand.
- `ov32_ret` and `ov32_ret_f` end an override.

### Inside a function: edits and mid points

The code is `xlat/inner.py` and `runtime/rc_mid.h`, which `rc_mod.h` includes. A hook point takes a whole function.
Some changes have to reach inside one. For example, a mod that gives the guitar a seventh string widens arrays the
game sizes for six, in hundreds of places. There are two finer tools for that. Each is a table per target and a list
of names in `tools/targets/names` ([the formats](../../tools/targets/README.md#edits-and-mid-points)).

**An edit** (`edits.map`) is a range of whole instructions that the function has twice: as the game has them, and as
the edit makes them. The group's switch, `rc_edit_on[group]`, picks one.

- The translator reads the range from the image and compares it with the table's check.
- Patches that keep every instruction where it was become one edit per changed instruction. So a jump into the range
  still lands on an instruction.
- Most edits change only numbers: a stride, a displacement, a count. When both forms are one instruction that
  translates to the same C but for its numbers, it is one statement, and the switch picks each number. Otherwise the
  two forms are branches, and both go on at the end of the range.
- Nothing outside the range may jump into it. One of the range's own instructions may jump to another, for example when
  an if and its else are both replaced. That jump stays inside the game's form.
- In an `=HEX` replacement, a branch may not land inside the range, and a call pushes an address of the new code.
- A mod switches a group on with `rc_edit_enable` in its constructor. The switches are fixed once the mods folder has
  loaded (`rc_mods.c`), before the game runs. So no object the game makes is seen by both forms.
- When the switch is off, an edited number costs a load and a select, and a branch form a load and a branch.
- An edit that comes in several numbers has a group for each, `NAME_128`, `NAME_64`. These may be at one address, with
  the same range and check, and one of them is switched on. The translated code has them all: a statement with a select
  for each number that differs, or a branch for each form (the sound engine's block, `RS_WWISE_BLOCK`).
- There is room for 64 groups and 1,024 mid points (`RC_EDIT_GROUPS`, `RC_MID_POINTS`). `targets.py` and `check.py`
  refuse more.

**A mid point** (`mids.map`) is a call before one instruction, made when a mod has hooked it.

- A mod hooks it with `rc_mid_add_name` in its constructor (`rc_mid_add_order` for a place among the other hooks, as
  `rc_hook_add_order` has it), as it switches edit groups on. The Linux edition runs the
  game's code as it is: it writes a point into that code once the mods have loaded, and refuses a later hook.
- The registers go to `rc_ctx`, and the flags are packed.
- The hook reads and writes the point's values by name: `rc_mid_get`, `rc_mid_set`, and `_f` for floats. A pointer
  shows as a host pointer. The hook may change the flags.
- The hook then either lets the instruction run, or goes on at one of the continuations.
- Without hooks a point costs a load and a branch.
- A hook may call game code (`OV_GUEST`). After the hooks, every register and xmm register is put back as the point
  found it, except those a hook set with `rc_mid_set` or `rc_mid_set_f`.
- A bad name, index or hook is refused with a log line.
- The apps' own code may hook them as well. The built-in frame rate fixes (`overrides/mods/framerate.c`) are one
  source, built into both apps as a mod is built, with hooks at eight points.

The tables are checked where the function is translated:

- the old bytes must be the image's;
- a range must start and end on an instruction, with no jump into it from outside;
- the new bytes must decode to whole instructions;
- a continuation must be an instruction of the function.

A failure there stops the build (`TableError`), and so does an entry no translated function reached. An unsupported
function, by contrast, only becomes a stub. A function with a mid point is not translated as a relaxed one.

### DLL exports and virtual methods (32-bit)

The 32-bit runtime overrides an export of a translated DLL by name (`rc32_override_add(dll, name, fn)`), which is
used for msvcr100's math. It replaces virtual methods by writing host thunk cells into game vtables, which the
online layer uses.

### Functions left out

A quarter of Learn & Play's code and a tenth of the Mac game's is code the game can't reach. Most of it is the old
online services: Quazal Rendez-Vous, UbiServices, and the OpenSSL, cURL, zlib and cJSON they bring. The offline
layer answers the game's calls before they get there. Both generators can leave such functions out, by a list of
addresses (`tools/targets/<target>/drops.map`, [its form](../../tools/targets/README.md#functions-left-out)).

- **`ADDR drop`** in a skip file: no C for the function, and no place in the table of addresses. For one that another line
  marks `wrap`, only the original goes: the native function stands alone (32-bit).
- **`ADDR empty`**: a function that only returns. It is for a start-up function, without arguments, of a library left
  out: the game's list of initializers still calls it, and it has nothing left to do.
- **A dropped function that is reached all the same** ends the run, not by jumping into nothing. The log has its address
  (`… which this build leaves out`), and in the 32-bit runtime the caller's. The program then ends as at its own exit,
  where it has set one (`rc_end_run`, `rc32_end_run`). The generator writes the list into `table.c` for that
  (`rc_left_out`, `rc32_left_out`).
- **The list can't break the C.** If translated code calls a listed function directly, the 32-bit generator translates
  it after all and says so. The 64-bit one leaves an undefined name, which the build's link stops at. A function that
  has a name in the tables is refused: an override module, a hook point or a mod may need it.

| Build | Left out | `RS_BUILD_ONLINE` |
|---|---|---|
| Learn & Play on Linux | yes | `1` builds everything in, for developers |
| The Mac game on arm64 Linux | yes | `1`, the same |
| The Mac's apps, iPhone and iPad | no: not built and played there yet | `0` leaves it out (not on iPhone and iPad) |
| The Mac game on x86-64 Linux | nothing is translated | |

How the lists were made, and what proves them: [Windows design](../windows/DESIGN.md#what-the-build-leaves-out).

## The 64-bit front end (Mac)

`gen_image.py IMAGE OUT [--skip FILE]... [--o1 FILE] [--tso-ranges FILE] [--only LO-HI] [--target T]` translates every
function start in `__text`.

- `--skip FILE` (repeatable) names the functions not to translate. A line `ADDR` means an override module provides
  `F_ADDR`, which stays in `rc_table`. `ADDR drop` and `ADDR empty` leave a function out
  ([Functions left out](#functions-left-out)). `ADDR wrap` makes a hook point: `W_ADDR`, with a generated `F_ADDR` that
  runs the hooks. `ADDR own` is an
  override whose function stays translated too, as `W_ADDR`, for the override to call.
- `--o1 FILE` compiles the listed functions alone at `-O1`.

Memory ordering: x86 is TSO and arm64 is not. So translation units get `-DRC_MO_TSO`, and their memory accesses are
fenced. Two kinds are not fenced:

- RIP-relative loads from sections nothing writes after load (`RC_LDC`);
- the relaxed functions: audio and note detection kernels, fenced only at entry, at exit and around their calls
  (`runtime/rc_int.h`). They are listed in `tools/targets/names/relaxed.list`. `xlat/relaxed.py` says what makes a
  function safe to list. `RC_RELAXED=0`, when the C is generated, fences them too.

The build's scripts and switches: [tools/ws7/recomp/build/README.md](../../tools/ws7/recomp/build/README.md).

### A library beside the image

On arm64 Linux the game's own Bink library can be translated too (`RS_BUILD_BINK=1`,
[Linux](../linux/ARM64.md#rads-library-translated)): 1.24.0 plays the videos with it. This is the
counterpart of the 32-bit front end's [several images](#pe-images-several-per-process), for one library.

- `library/gen_library.py LIBRARY OUT --image IMAGE` moves the library, linked at 0, to the first free megabyte after
  the image, and translates it all. Its functions are fenced throughout. It writes the C, the moved library file and a
  table named `rc_library_bink`. The library's thunks are made from the moved file (`gen_thunks.py --library`).
- What the library's code needs and the game's doesn't is added there (`LibraryTranslator`, `rc_library_gen.h`), not in
  `xlat/` or `runtime/`. Those are in the build key of every translated game. A change made there for another reason can
  take these in.
- It takes the game's library as Steam has it (`bink_sha256` in the target's `target.toml`). `--any-file` lets it take
  any. It refuses:
  - another library;
  - one it can't translate whole;
  - one that needs more than its bytes, pointers and imports at load (initializers, thread variables, weak binds).
- `rc_image.c` loads it, on Linux alone (`library/rc_library.h`). The library goes in the image's own mapping, so
  `rc_slide`, `rc_in_image` and the table of indirect calls serve both.

## The 32-bit front end (Windows)

`gen_image_pe.py IMAGE OUT [--jobs N] [--wrappers TSV] [--module NAME] [--skip FILE]... [--no-gaps] [--target ID]
[--opt -O2]`.

A `--skip` line `ADDR` is an override, as on the Mac. A line `ADDR wrap` keeps the function translated, as
`W_<addr>`. The override module's `F_<addr>`, which every call and `rc32_table` reach, runs native code and calls
`W_<addr>` for the original. Wrapping works in the main image only. The game's skip file is generated, as the Mac's
are: `skip/win32.skip`, from `names/overrides/win32.list` and its `wrap` marks
([tools/targets](../../tools/targets/README.md#in-a-build)). `ADDR drop` and `ADDR empty` leave a function of the main
image out ([Functions left out](#functions-left-out)), and `--no-gaps` what nothing refers to
([below](#pe-images-several-per-process)).

`--target ID` makes the target's hook points, edits and mid points, in the main image only. A hook point that is also
an override is `N_<addr>` in the override module, and the hooks run around that.

### Decode and memory

- Capstone `CS_MODE_32`. A memory operand is `RC_M(guest) = rc_mem + (uint32_t)guest`, so the cast does the address
  wrap. `lea` and address arithmetic wrap at 32 bits. `FS:` operands address the per-thread TEB (`c->fs`).
- **A register plus an offset** of up to 32 KB, which most operands are, is `RC_MR(register, offset)`: the sum without
  the cast, one addressing mode of the processor's instead of two or three instructions. Where the guest's sum would
  wrap, both forms fault: the guest's in its first 64 KB or its last 256 MB, this one in the 64 KB that
  `rc32_mem.c` keeps free on either side of the window.
- Stack slots are 4 bytes. `call` pushes a 32-bit return address, and `ret N` adds `4 + N` to `esp`. Inside
  translated code, the split between caller and callee of `stdcall`, `thiscall` and `fastcall` needs nothing more.
- `call/jmp [IAT slot]` goes to the import's thunk, `I_<slot>`. Any other indirect transfer goes through `RC32_ICALL`:
  a look at the shared lookup cache and a call at the site, then `rc32_icall` on a miss. That gives the predictor one
  branch per site, as `rc_icall` does on the Mac.
- **What a call through a pointer mostly reaches** (`Translator32.call_pointer`). The target's
  [`likely.map`](../../tools/targets/README.md#likely-calls) names the functions the busiest of these calls went to in
  recordings of the game.
  - At such a call the pointer is compared with them first. The one it is has a direct call, or is there in place when it
    is small. Anything else is looked up as before. So a wrong guess costs a compare and changes nothing.
  - Each function is still entered by its own address, a hook point through its hooks.
  - A call the map hasn't is a rare one: it is looked up in `rc32_icall`, not at the site.
- With `--target`, `InterlockedIncrement` and `InterlockedDecrement` become one atomic in place (the game's reference
  counts). Without `--target` they don't, because the difftest stops at imports.
- **The stack check in place.** MSVC's `__security_check_cookie` is a function that is
  `cmp ecx, [cookie]; jne fail; ret`. A call of it is translated as that compare, with the call itself in the branch
  for a wrong cookie. The return address still goes below `esp`, as the call would have left it. The game calls it
  from 11,054 places. A function of that shape is always called, not translated in place, in three cases
  (`Translator32.keep_calls`, `stack_check`). It is a hook point, an override module defines or wraps it, or the
  tables edit it or put a mid point in it.
- **Registers around a call** (`xlat/spills.py`). Registers are C locals inside a function and fields of `rc_ctx`
  between functions.
  - A call or a return stores the registers the function may have written since the last store or load on any path to
    it. The others are in `rc_ctx` already. So `rc_ctx` holds the same as if all sixteen were stored, at every call,
    hook point, mid point, import, exception and return.
  - After a call the function loads the registers it names. Nothing is assumed about the function called.
  - Most of the game's functions name no xmm register. Storing and loading all eight took a tenth of the main thread's
    time in the menus' pauses.
- **Small functions in place** (`Translator32.inline_calls`). A direct call of a function of at most 16 instructions,
  with no call in it, is translated as the function's own statements, on the caller's locals. Such a function is a
  getter, or a jump to an import.
  - The return address still goes on the guest's stack, and what the function's own `ret` finds there is compared, without
    the way through `rc_ctx`. The flags are the function's own. A jump out of it stores and loads as a call does.
  - That is 18,000 of the game's 380,000 calls, and about a fifth of the ones a menu makes.
  - These are always called: a hook point, an override, an edited function, one with a mid point or a resume point, and
    a relaxed one.
  - `RC_INLINE_INSNS=0` at the translation turns it off. Like `RC_SPILLS` and `RC_RELAXED`, it isn't in the
    translation's key, so a finished build has to be translated again for it.
- Also handled:
  - the direction flag;
  - `pushad`/`popad`;
  - `pushfd`/`popfd`. Bits outside the modelled ones are carried, so the CPUID-availability toggle works. `popfd`
    with TF raises a single-step exception;
  - `enter`/`leave`, the `loop` family, `rdtsc` and `xlat`;
  - segment-register reads, as flat selectors.
- **Packer import sites** (`--wrappers TSV`: call site, stub, kind, resume address, pushed register, import).
  VMProtect turned each `call/jmp [slot]` into a call to a stub. A listed site decodes as the original import call,
  and decoding continues at the resume address. An import the IAT lacks gets a slot of its own. An unnamed one calls
  `rc32_wrapper_unresolved`, which logs the site and fails.
- `runtime/rc32_mem.c` reserves the 4 GB window at start, as `PROT_NONE`, and commits it in pieces. The first 64 KB
  stay unmapped, so a null pointer faults. It hands out guest stacks, TEBs and heap from an arena that steps over the
  images. On Linux the window is on huge pages where the system has them, all but the stacks
  ([Linux design](../linux/DESIGN.md#huge-pages)).
- A thread's stack is what `CreateThread` asked for, but at least the main image's `SizeOfStackReserve` and at least
  1 MB, with a guard below it. A thread that ends gives its stack and TEB to the next one (`rc32_thread_end`).

### Memory ordering

As on the Mac, every translation unit of every image, the DLLs included, gets `-DRC_MO_TSO` (`gen_image_pe.py`). So
memory accesses are fenced. Without it, clang hoists a load out of a spin loop and emits `b .`. A thread that arrives
with the flag set then spins at 100% of a core. And arm64 reorders what the game publishes to its
other threads.

These are not fenced:

- `esp`-based and frame-pointer accesses (`RC_LDS`, `RC_STS`);
- loads from a fixed address in a section nothing writes, a constant or a table of them (`read_only`, `RC_LDC`).

A `rep movs` or `rep stos` that takes the `memmove`/`memset` path is fenced before and after, not store by store.
`ldapr`/`stlr` in place of the fences are no faster (measured on an M2), and they fault on an access across 16 bytes.

The relaxed functions are named in two places: `relaxed.list`, by the names in `win-x86`'s `symbols.map`, and
`tools/targets/win-x86/relaxed.map`, by address. `relaxed.map` is read for `--target`, so for the game only. They are
the hottest DSP functions of the Wwise thread and the note detection, and the helpers they call. Each is checked as
the list's are.

A relaxed function here can call only other relaxed ones, unless its `relaxed.map` entry is marked `+calls`. Then it
may also call fenced code directly, such as the C runtime's `memcpy` or its `pow`. Each such call gets the function's
exit fence before it and its entry fence after it. So to other threads the function is one block between its calls.

A listed function stays fenced if the check refuses it or it has a mid point. Its callers then treat it as fenced
code. Indirect calls and calls of imports stay refused. Either front end reads the `+calls` mark, but only
this target has one.

### SSE

`xlat/emit_sse.py` turns an SSE instruction into a call of its helper, `rc_<mnemonic>` in `runtime/rc_sse.h`, for both
front ends. `rc32_sse.h` has what the 32-bit one needs beyond it. A helper has three forms:

- **On x86-64, the instruction itself.** What computes with floats is `asm`. In C the compiler may turn the operands
  round, and of two NaNs the first one's is the answer; or fold them, rounded to nearest. What only moves, compares or
  counts bits is an intrinsic. A build with AVX flags gets the `asm` in its VEX form, with the operands held in their
  places: clang's assembler turns those of four instructions round where that saves a byte.
- **On arm64, NEON**, with x86's answers put in for a NaN, for min and max, and for a conversion out of range.
  One differs on purpose. Where `hsubps`, `addsubps` and their doubles subtract a NaN, the processor gives it as it is,
  and Rosetta 2 with its sign turned. Learn & Play's do as the processor does, and the Mac game's as Rosetta 2.
- **Per lane, in C** (`-DRC_SSE_GENERIC`), which a test holds the other two to.

Rounding, flush to zero and denormals as zero are the host's own, set as the guest sets its MXCSR (`rc_ldmxcsr`).
Learn & Play's sound thread sets flush to zero. Nothing in that game sets denormals as zero. The compiler isn't told
that an instruction reads MXCSR, so it may move one past a guest's `ldmxcsr`. The game's one function with an `ldmxcsr`,
the sound thread's, computes nothing itself. Of the DLLs only the C library has any, for the exception flags.

Left in C on x86-64:

- `rcpps`, `rsqrtps` and their scalars are the exact 1/x and 1/sqrt(x). The processor's are estimates, and Intel's and
  AMD's differ.
- AES, byte by byte: the CPUID the runtime reports has none, so nothing runs it.
- `comiss`, `ucomiss` and their doubles are compares in the generated C. clang makes one compare of them, gcc two or
  three.
- `cvttsd2si` is two compares and a conversion. The C runtime's `_ftol2_sse` has it in some 90 files with no other SSE,
  which a player's update would have to compile again for little.

### x87 and MMX

`xlat/emit_x87.py` decodes x87 from the escape opcode and ModRM. The register stack is doubles in `rc_ctx.fpu`
(`runtime/rc32_x87.h`). It covers:

- loads and stores, and arithmetic;
- compares: `fcom*`, `fucom*`, `fcomi*`, `ftst`, `fxam`;
- the control and status words;
- `fprem(1)`, `frndint`, `fscale`, `fxtract` and the transcendentals;
- `fldenv`/`fnstenv`/`fnsave`/`frstor`;
- the `fnstsw ax; test ah` and `_ftol2` idioms.

Values are computed as `double`, which is what MSVC's default precision control gives. MMX maps onto the SSE helpers.

`xlat/x87_locals.py` rewrites a function's generated C afterwards, so that its x87 state is in C locals. Without this,
every `ST(k)` is reloaded after each guest access, because that access's fence has a memory clobber.

- Compiled code has the same number of values on the x87 stack each time it comes to an instruction. So a forward
  analysis over the function, branches and loops with it, knows TOP and the tags, and which local each `ST(k)` is.
- A compare keeps its two operands. A `test ah, MASK` or `sahf` behind the `fnstsw ax` then asks for them directly.
- `rc_ctx` has all of it wherever something looks: at every call, return, hook point, mid point, import and exception,
  and at the instructions that work on `c->fpu` themselves. After a call everything is read again.
- Two things aren't kept: the value of an empty register, and which registers the tags call empty once the x87 stack has
  overflowed or run empty.
- `RC_X87` at the translation: `memory` leaves every instruction on `rc_ctx`, `runs` is the form before (`x87_runs`,
  straight-line code alone), `locals` is this one.

### The Mac's forms

A translation made on a Mac, for the iPhone and the iPad too, still has these:

- the wrapped address (`RC32_WRAP` in `rc32_gen.h`);
- the x87 `runs`;
- no `likely.map`;
- every return address compared by way of `rc_ctx`.

That is until a game has been built and run there with the new forms
([Windows plan](../windows/details/PLAN.md#next-work)). `RC_FORMS=new` at the translation makes the new ones there, and
`RC_FORMS=old` the Mac's anywhere (`xlat/spills.py`, `NEW_FORMS`).

### Conventions

The convention of each function is inferred from the first instructions' use of `ecx`/`edx` and from the `ret` form.
It is recorded in `manifest.json` (`{"pops": N, "conv": "cdecl|stdcall|thiscall|fastcall"}`). It is a default, not
ground truth. `rc32_call` calls the guest from native code, with stack arguments, and with `ecx`/`edx` for
`thiscall`/`fastcall`.

### SEH and C++ exceptions

`runtime/rc32_seh.c` is a frame-based dispatcher: the `FS:[0]` chain, `RaiseException`, `RtlUnwind`.

A function with resume points `setjmp`s at entry. Resume points are `__except` blocks, catch continuations, and the
return of a `setjmp` call. A jump to a resume point `longjmp`s there, dropping the host frames in between.

- `__except` blocks belong to the function that sets up the frame. The scope tables are read from the
  `__SEH_prolog4` and the push set-ups.
- Catch continuations belong to that function too, or to the funclet of the catch the `try` is inside. `cxx_scopes`
  finds them from the frame's `__ehhandler` thunk, its `FuncInfo`, the catch funclets, and the
  `mov eax, offset CONT; ret` that ends each funclet.
- `_CxxThrowException`, `__CxxFrameHandler3`, `_setjmp3` and `longjmp` are the CRT's own code, translated. A `setjmp`
  call keeps its real return address, which `longjmp` then jumps to.
- `RC32_LOG_RAISE=N` logs the first N exceptions and the first N resumes.

Only exceptions the guest raises itself are delivered. A host fault (access violation), `#DE` or `int3` ends the
process with the fault logged, and an `__except` around it doesn't run. At a fault the guest's registers are in C
locals of the generated code, not in `rc_ctx`. So there is no `CONTEXT` to hand a filter, and no stack to run it on.
Nothing the game was seen to do needs it.

### PE images, several per process

`xlat/pe.py` reads sections, relocations, imports, exports, TLS and the SafeSEH table. Function discovery starts from
the entry, the exports, the TLS callbacks and the SafeSEH handlers. It then follows direct calls, relocated code
pointers, and the gaps between functions. Relocated code pointers are relocated words in code sections, except the
entries of indexed tables. Pieces that decode to instructions MSVC never emits are rejected.

A pointer can lead to data that decodes for a while. Where it ends in bytes that are no instruction, what led there
isn't followed again (`dead_end`): `D3DCompiler_42.dll` has 5,200 such pointers into a few blocks.

The gaps are a guess about code that nothing refers to. `--no-gaps` leaves them out, for an image whose relocation table
has every address. What the target's tables name is then translated too, as native code or a mod may call it.

- In Learn & Play, almost every gap was the padding before a loop, and the "function" there the rest of the one around
  it.
- Microsoft's DLLs keep their vtables among the code. A vtable can lie right behind a jump table, or in data that
  decoded as code, and the gaps were how its functions were found. Without them, each relocated word that leads to code
  no function has is followed. In the five DLLs that leaves no pointer into a gap (compared with the discovery that has
  the gaps).
- With `--target`, `--no-gaps` also takes the words of `tools/targets/<target>/false_relocs.map` out of the relocation
  table. Learn & Play's table is rebuilt, and 2,038 of its words only look like addresses. No byte of the image changes.
- A call of an address without a function then says so in the log and ends the run, as with
  [functions left out](#functions-left-out).

Several images share one process (`runtime/rc32_image.c`):

- Each image is generated as its own tree. `--module NAME` prefixes its globals (`NAME_rc32_mod`, `NAME_I_<slot>`).
  `F_<addr>` names are unique by address.
- `rc32_image_add(&mod, path)` is called per DLL, then `rc32_image_load(game)` or `rc32_images_bind()`. Every image
  runs at its preferred base, and the loader refuses overlaps. A DLL that must live elsewhere is translated from a
  rebased copy (`win-x86/d3dx/rebase_pe.py`).
- An import of another loaded image's export, by name or ordinal, is bound to the export's real address. Forwarders
  are followed. So data exports work. Other imports go to the host: `rc32_import_call` for the main image,
  `rc32_host_import` for a module.
- `rc32_images_init` runs `DllMain(DLL_PROCESS_ATTACH)` in dependency order, and registers the detach calls with
  `atexit`. `rc32_image_defer` keeps a DLL for `LoadLibrary`.
- `rc32_image_base`, `rc32_image_export` and `rc32_image_alias` answer `GetModuleHandle`, `GetProcAddress` and a
  second name (`msvcrt.dll` for msvcr100).
- Before it fails, `rc32_icall` offers an address no image knows to the registered host functions
  (`rc32_hostfn_hook_add`). The Win32 seam's COM objects are host functions in guest vtables this way.

### Known gaps

- AVX/AVX2 and SSE4.2 string paths are not translated. The CPUID the runtime reports selects the SSE2 paths, so they
  are dead code. The same holds for 3DNow! in d3dx9's math library.
- A few functions have computed jump tables that overlap their own code, such as the CPUID parser in
  `systemdetection.dll`. An inner jump stays unresolved, and they fail if reached. Nothing in the game reaches them.
- `DLL_THREAD_ATTACH`/`DETACH` are not sent.

## Tests

How to run them: [Mac testing](../mac/TESTING.md#the-recompiler),
[Windows testing](../windows/TESTING.md#the-recompiler).

- **The 32-bit front end** (`test/x86/difftest.py`). It runs each translated function, and the original bytes under
  Unicorn, from the same seeded state. Then it compares the end state: status, the GPRs, xmm0-7, the x87 stack, MMX,
  and the stack, scratch, TEB and writable sections. `test/x86/handcases.py` builds a small PE of hand-written
  snippets, so these paths are tested without any DLL. The snippets cover x87 idioms, flag corners, the four
  conventions, string ops, MMX, SSE, jump tables, the stack check and discovery cases.

  The comparator accepts these known differences:
  - flags images spilled below the final `esp`;
  - AF, and x87 C0/C2/C3 after arithmetic;
  - a NaN's sign and payload;
  - values beyond `double`'s exponent range;
  - last-bit rounding in a case that ran a transcendental;
  - a case whose x87 stack overflows or runs empty, as made-up registers make some do;
  - Unicorn's own results for partial `fprem`, out-of-domain `fsqrt`/`fyl2x`, `f2xm1` of a small number, and
    `ret imm16` from `0x8000` up.

  Unicorn is also told that `in` and `out` fault at user level, and that a compare clears C1. Its processor starts each
  case afresh, segment registers too, as data that reads as code can load them (an `iretd` in `d3dx9_42.dll` does).
- **The SSE helpers** (`test/x86/ssecases.py`, release suite `sse`, and `make -C linux check`). It compiles this
  machine's forms and the per-lane ones, and on x86-64 the forms with AVX flags and the instructions themselves. All
  have to give the same bits: for every pair of a list of special values in every lane, for random operands, and in
  every state of MXCSR a guest can set. The estimates (`rcpps` and the rest) are held to their error. The sign of a NaN
  that `hsubps` and `addsubps` subtract is held to its bits, on arm64 for Learn & Play and for the Mac game. A helper
  added without its instruction here fails. It needs a C compiler and no Python package.
- **What `rc_ctx` holds** (`test/x86/spillcases.py`). It checks the analysis on small functions with the answers beside
  them. Then it translates snippets, and the DLLs given, twice: as usual, and with every register stored and loaded at
  every call and no function in place (`RC_SPILLS=whole`). The two run the same cases, and every register in `rc_ctx` is
  compared at every function's entry and return.

  `test/x86/spillrun.c` does the same where the host or another function reads and changes registers:
  - imports and the functions they call back;
  - a wrapped function (as a hook point is);
  - an exception whose handler changes registers and continues;
  - `setjmp` and `longjmp`;
  - six threads at once.

  The other tests run with `RC_SPILLS=check`. A register that a store leaves out is compared with `rc_ctx` there, and a
  difference ends the case as a mismatch.
- **x87 code in locals** (`test/x86/x87cases.py`, release suite `x87`). It makes up functions of x87 code with branches,
  loops, calls and compares. Each has to end as under Unicorn. `rc_ctx` has to be the same at every entry and return
  as in a translation with every x87 instruction on it (`RC_X87=memory`). The flags after a compare are held to a list.
- **Exceptions** need the CRT, so the difftest doesn't reach them. `test/x86/ehcases.py` builds a small PE of
  hand-written exception code, with the frames and tables MSVC writes. It has:
  - a catch that only its continuation leaves;
  - a throw from below a frame with a destructor;
  - a `try` inside a catch;
  - `__except` around an inner frame;
  - `setjmp` and `longjmp` through the IAT and through a thunk, with a frame to unwind;
  - an inner `setjmp`;
  - `ebx`, `esi` and `edi` back as the `setjmp` found them.

  `handcases` checks what discovery finds in it. `crt_probe -eh` (`win-x86/crt/tests`) runs it on the real, translated
  msvcr100.
- **Hook points, mods and served files**, without a game (`test/hooks`, ctest `recomp.hooks`). One mod dylib, built
  once, runs in the 64-bit and the 32-bit runtime and reads the same call in both. It does this for each convention:
  cdecl, stdcall, thiscall, fastcall, register arguments, floats, 64-bit values, stack arguments past the sixth, and
  folded ones. It changes arguments and results, makes the call itself, and calls game code first.

  The same mod switches edit groups on and hooks a mid point in its constructor. The test checks the refusals (no such
  group, none on this game, too late), the hook's values, flags and continuation, and a point that is `none`. It
  checks that registers the hook changed without setting them are put back.

  `test_files` checks the file provider. `test_assets64` and `test_assets32` check the edits of the game's files, on
  archives the test makes. They cover two mods' edits of one file, edits that fail, a movie, which archive the file
  comes from, threads, and archives cut short or with any byte changed. `test_7z` checks the 7z reader and writer.
  `test_framerate` checks the arithmetic of the built-in frame rate fixes
  (`overrides/mods/framerate.h`), with the game's whole-millisecond frame times. `test_note_timing64` and
  `test_note_timing32` check where a song's notes are drawn against its music (`overrides/mods/note_timing.c`), for
  each game's pointers, and `test_guitar_delay64` and `test_guitar_delay32` the numbers of the guitar's delay
  (`overrides/mods/guitar_delay.c`). `test_shared64` and `test_shared32` link the built-in fixes both editions share
  (`overrides/mods/mods_shared.c`, one object built as a mod is) with each runtime, and with tables of that game's
  kind.
- **Edits and mid points in translated code, 32-bit.** `test/x86/innercases.py` builds a small PE and translates it
  with edits and mid points of its own (`gen_image_pe.py --inner`). It runs the edited snippets against Unicorn twice:
  switches off against the image, and on against a copy with the new bytes. `test/x86/midrun.c` runs the mid points
  with and without hooks, against the answers in the test. The test also checks that bad tables are refused.
- **The same, 64-bit.** `test/x64/innercases.py` (ctest `recomp.inner64`) builds a small x86-64 Mach-O, linked at an
  address of its own. Its functions are translated with edits and mid points, and `test/x64/run64.c` runs them from
  seeded states. With the switches off they run against Unicorn on the image. With them on, they run against Unicorn
  on a copy with the new bytes, or, where the length changes, against a twin function written with the edited
  instructions. Its runner is built as the Mac build compiles: with every register through `rc_ctx` at calls, and
  with `RC_ABI_TRUST`.
- **What is left out.** `test/x86/dropcases.py` and `test/x64/dropcases.py` (release suites `drop32` and `drop64`, ctest
  `recomp.drop64`) build a small PE and a small Mach-O, and translate each whole and without some functions.
  - What is left is the same C and gives the same results. An empty start-up function returns.
  - A call of a dropped function through a pointer writes the line that names it, and ends the run by the program's own
    exit. Without one it fails, as a call of no function does.
  - 32-bit only: a listed function that translated code calls directly is translated after all. `--no-gaps` drops what
    nothing refers to and keeps what a table names, and a listed address that is no function, or is overridden, is
    refused or left alone.
- **The decoder**: `test/decodecases.py` (release suite `decode`) holds `xlat/decode.py`'s instructions to Capstone's
  own, in both modes: random bytes, and every opcode with ModRM bytes of every kind. All that the translator can ask of
  one has to be the same. It needs Capstone.
- **A library beside the image, 64-bit**: `library/test_library.py` (ctest `recomp.library`, release suite `library`).
  It builds a small Mach-O library, translates it, and checks what is written and what is refused. On Linux, on either
  CPU, it also compiles the result with `rc_image.c` and `$CC`, and runs it (`library/library_run.c`). The run covers
  calls between the image and the library each way, `pmaddubsw`, the short switch, the image moved, and a missing or
  another file. It needs Capstone.
- **The Mach-O's tables, 64-bit**: `tools/ws7/vtables/test_macho.py` (release suite `macho`). It builds a small x86-64
  Mach-O with every rebase and bind opcode, the three bind tables, function starts and symbols of each kind. It checks
  `macho.py`'s own reader of them (`Dyld`). Off the Mac, the translator and `thunks/imports.py` use that reader in place
  of `objdump --macho` and `nm -U`.
  - It checks the tables, the text the reader prints as LLVM's tools do, and what `macho.Image` and
    `imports.slot_info` make of it.
  - With `llvm-objdump` and `llvm-nm` on `PATH` (or Xcode's `objdump` and `nm`), it compares that text with theirs line
    for line.
  - With the decrypted image at `RC_IMAGE`, it does the same for the image, and compares its binds with
    `linux/import_census.py`'s decoder.
  - On the Mac the translator still asks Xcode's tools, until this comparison has been made there.
- **The 64-bit front end as a whole** is checked by the Mac build itself. The whole image regenerates byte for byte
  across runs and scheduling. The shims' differential tests compare replaced functions against the original code.

## Running it by hand

```sh
cd tools/ws7/recomp
# translate and compile one PE image (arm64)
"$RC_PY" -I build/gen_image_pe.py IMAGE.dll OUTDIR --jobs 8 --cflags=-w
ninja -C OUTDIR
```

The Mac image is built through `app/build-m4.sh` ([Mac install](../mac/INSTALL.md#build-by-hand)). The Windows images
are built through `win-x86/install/lp_build.py` ([Windows install](../windows/INSTALL.md)). Game images and
Microsoft's DLLs are build inputs only: never commit them or anything generated from them.
