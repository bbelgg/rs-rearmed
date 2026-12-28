# Per-game tables

Everything the build knows about one game binary lives here, one directory per supported binary: the address of
each function, how its arguments are passed, where a field sits in a struct. The rest of the tree uses names only,
so the same source builds for every target. This page is the reference for the files and what is made from them.
The design is in [docs/recompiler](../../docs/recompiler/README.md#per-game-tables).

```
tools/targets/
  mac-x64/           the macOS game (Steam, x86-64 Mach-O)
    target.toml      identity of the image (SHA-256), front end, ABI, image layout, and what an install pins
                     (the depot, the program); flat `key = value` lines
    symbols.map      NAME  ADDRESS  CONVENTION  PROTOTYPE   functions and globals the build touches
    offsets.map      NAME  VALUE                            struct fields, sizes, vtable slots (NAME_slot)
    drops.map        MODULE  [empty]  ADDRESS...            functions a build leaves out (below)
    edits.map        GROUP  ADDRESS  LEN:CHECK  EDIT        instructions a mod can switch to others (below)
    mids.map         NAME  ADDRESS  (VALUES) [-> CONTS]      mid points: a mod's hook before one instruction (below)
  win-x86/           Learn & Play (Steam, 32-bit PE): the same files; target.toml also pins Microsoft's DLLs
    relaxed.map      ADDRESS [+calls] WHY                   relaxed functions relaxed.list doesn't name (xlat/relaxed.py)
    false_relocs.map ADDRESS...                             words its rebuilt relocation table has that are no
                                                            addresses (docs/recompiler, PE images)
    likely.map       RETURN-ADDRESS  FUNCTION... [...]      what calls through a pointer mostly reach (below)
    hot.map          PAGE  DIGITS...                        the functions that take the time in the game (below)
  names/             shared by every target
    overrides/*.list the functions each override module replaces: the Mac game's modules (on Linux alone json.list's
                     and those of its busiest functions, scene, drawing, effects and loops, each once it is there),
                     and win32.list, Learn & Play's built-in fixes (`NAME wrap`: kept beside the native one)
    hooks.list       hook points (the names mods use with rc_hook_add_name)
    seam.list        what the platform seam (app/seam_platform.c) calls and reads
    refs.list        other functions and globals native code calls or reads (also the shims/game tests)
    offsets.list     the struct fields, sizes and vtable slots native code uses
    relaxed.list     functions the translator emits without per-access fences (xlat/relaxed.py)
    edits.list       edit groups (rc_edit_enable), mids.list mid points (rc_mid_add_name)
  targets.py         reads the tables; `gen` writes what one build needs, `addr NAME...` prints addresses
  check.py           the lists, the maps and the code agree (below)
  hot.py             makes hot.map from recordings of the game, and reads it
  mod_use.py         what the released mods of other projects use is still there: mods/*.use, one file a mod,
                     made from its library with --read
  test_targets.py    check.py on the committed tables, and that it catches what it should (ctest: targets.check)
```

Every target has a line for every name. A map line `NAME unsupported REASON` says the target has no counterpart.
An override or hook point is then left out of that target's build. Native code that uses the name doesn't compile
for that target; code can test `#ifndef RC_UNSUPPORTED_<name>`.

## In a build

`RC_TARGET` picks the target; the default is `mac-x64`. `targets.py gen [--target ID] OUTDIR` writes three things.

- `rc_target_names.h`: `RC_ADDR_<name>`, `RC_FN_<name>`, `RC_WFN_<name>`, `RC_CC_<name>` and `RC_OFF_<name>`.
  Code uses them through macros:
  - those of `tools/ws7/recomp/runtime/rc_abi.h`: `RC_ADDR(name)`, `RC_FN(name)`, `RC_GA(name)`, `RC_OFF(name)` and
    `RC_SLOT(name)`. `RC_WFN(name)` is the translated function of one the build wraps. `RC_NFN(name)`, on win-x86
    only, is the native function of one that is also a hook point;
  - those of `overrides/rc_ov.h`: `OV_GUEST(name, ...)`, `OV_ARGS_OF(name, a, c)` and `OV_ALIAS`.
- `rc_target.c`: the names for the runtime.
  - The hook points (`rc_hook_add_name`, `rc_target`), with how each one's call looks on a target that isn't SysV.
  - `offsets.map` and `symbols.map`, for a mod (`rc_off`, `rc_addr`).
  - The edit groups and mid points (`rc_edit_enable`, `rc_mid_add_name`).
- `skip/<module>.skip`: the generators' skip lists, one per override module. Each has its names' addresses and its
  `drops.map` lines as `ADDR drop` or `ADDR empty`. A group of `drops.map` that is no override module has a file of its
  own. `hooks.skip` has `ADDR wrap` for each hook point. A name marked `wrap` in its list stays translated beside the
  override: `ADDR wrap` for the 32-bit generator, `ADDR own` for `gen_image.py` (64-bit), which reads `ADDR wrap` as a
  hook point. `win32.list`, `json.list` and the busiest functions' (`targets.py`'s MODULE_ABI) are
  for one game each, and make a skip file for its target only.

Who runs it:

- `tools/ws7/recomp/app/build-m4.sh`, for the Mac build, into `OUTDIR/target`. The override, seam and app builds use
  that folder (`RC_TARGET_DIR`); run alone, each makes its own.
- Learn & Play's build, for win-x86, the same way (`win-x86/build/build.sh`, `translate.sh`, `build_shims.sh`,
  `win-x86/install/lp_build.py`). The translation takes `skip/win32.skip`. The built-in fixes
  (`win-x86/shims/win32_overrides.c`) are compiled against `rc_target_names.h`, as the Mac's overrides are.
- The CMake build, one per target it needs (`cmake/RSTargetNames.cmake`). The differential tests of `shims/game` and
  `shims/platform` map the Mac image, so they use mac-x64's. Their `RS_ORIG_*`, `RS_KEY_*` and `RS_RANGE_*` defines
  are `RC_ADDR(name)` (`shims/game/include/rs_names.h`).

## Functions left out

`drops.map` lists functions of one binary that a build doesn't translate, because nothing reaches them. They go by
address, as they have no names, and one by one, never by range: other libraries' functions lie among them.

```
online       0x10096bcd0                                 # goes with the module `online`
online_code  0x14667f0 0x14668c0 0x1b252f0               # a group of its own: the build decides
online_code  empty 0x1c2dfc0                             # called all the same: an empty function in its place
```

- **An override module's name** is for what that module makes dead. It is in the module's skip file, so each build with
  the module leaves it out.
- **A name no list has** is a group of its own, with its own skip file. `online_code` is the old online services' code,
  and `crypto_code` Crypto++. In the Mac game each is dead once the module it is named after is in, in Learn & Play once
  the native code for it is. [Which builds leave them out](../../docs/recompiler/README.md#functions-left-out).
- **A function its list marks `wrap`** may be in such a group (Crypto++'s three in `win32.list`): then it has no original
  beside the native one.
- **`empty`** is for a function that something still calls, and that has nothing left to do. These are the start-up
  functions of the libraries left out, which the game calls from its list of initializers.

An address belongs on the list when nothing the build keeps can reach it: no call, no jump, no pointer in the data,
and no name of these tables. `check.py` fails on one with a name, but for the marked ones above. The proof is a run of the game without them
([Windows testing](../../docs/windows/TESTING.md#a-build-without-the-dead-code)). If the game reaches one all the same,
the run ends with its address in the log.

## The functions that take the time

`win-x86/hot.map` has the functions of the game and its DLLs that `perf` found running while the game was played: from
the start through the sign-in and the song list into a song. Learn & Play's setup on Linux compiles the others at `-O1`,
which saves it time ([design](../../docs/linux/DESIGN.md#installer-and-build)). Nothing else reads it.

```
image game 6483fc89...          the image the lines below are of, by its SHA-256
1559 d10 e20 f00                its functions at 0x1559d10, 0x1559e20 and 0x1559f00
```

- **A function that isn't listed** is compiled at `-O1`: a new one the translator finds, or one that never took
  time in our recordings. It runs the same, and hardly slower ([how much](../../docs/linux/details/PERFORMANCE.md#learn--plays-build)).
- **An image with another SHA-256** has no list. All of it is compiled at `-O2`.
- **To make it again**: [Linux testing](../../docs/linux/TESTING.md#where-the-time-goes). It isn't needed for a release. A
  part of the game that turns out slow is a reason, or a translator that finds many functions at other addresses. A
  new list is a new translation for every player, so change it with something else that needs one.

## Hook points on a target with another ABI

A hook always sees the Mac's SysV call, whatever the game's own convention
([docs/recompiler](../../docs/recompiler/README.md#overrides-and-hook-points)). The runtime goes by the prototype in
`symbols.map`, so a hook point's prototype has to be right. `targets.py hook_abi` reads it, and `check.py` fails on
one it can't read.

`hook_abi` compares the prototype with the Mac's: the same arguments in the same order, and the same kind of
result. An integer's width may differ. A difference is adapted in the prototype with the forms below: a register
argument, a value folded away, a hidden argument, or a result worked out from the game's. If it can't be adapted,
hooks on that point are refused at run time, and the log line shows both prototypes. These forms are only for hook
points:

```
frontend_open_file  0x0101ba80  custom    void **(void **out, const char *path@ecx)     # a register argument
ui_event            0x01163d50  stdcall   void(void *menu, int event=0x98, int arg=0)   # folded away: its one value
game_frame          0x01479df0  thiscall  bool<service_manager_state=7>(void *m=hidden) # not in the Mac's call; a bool
                                                                                        # that is a field having a value
rr_speed_ratio      0x00f89360  cdecl     float<100/x>(float slider_percent)            # the Mac has 100 / this result
si_open             0x017c50a0  custom    bool<zero>(void *self@edi, int slot, ...)     # the Mac's bool is this result being 0
```

A point that a map marks `unsupported` can still run: the platform layer takes it with `rc_hook_add_seam`. Learn &
Play does this for `input_sink`, `set_app_focus` and `input_mode_is_cable` (`win-x86/shims/win32_input.c`), and for
`si_io` on its capture stream (`win-x86/shims/audio/wa_engine.c`). So Learn & Play has 25 of the 28 hook points for
mods: 21 in its table and these four. It lacks:

- `cables_can_swap`, inlined into its callers;
- `play_detect_input` and `detect_for_input`, the two lookups of a note detector. Learn & Play has them in place
  wherever a detector is asked for.

Four more are for the lock on the menus' sound parameters (`rtpc_cache_add` to `audio_service_end`, not released). Both
games have them.

There are 168 more hook points for a third and a fourth player (new in 1.24.0). The Mac game has 154 of them and Learn &
Play 130.

- 14 are Learn & Play's own shapes of a Mac function, and `unsupported` in the Mac's table. Examples are an entity's id
  where the Mac passes its address, a string by value, `scene_add_id` and `notification_show_by_value`.
- The 38 that Learn & Play lacks are the Mac's functions that it has inlined or in another shape. Each line says which
  name, edit or mid point does its work there. For example, the mid points `colours_player1` to `19` do
  `string_colour_at`'s.

`sz_folder_decode` and `sz_crc_update`, in both games, are the native 7-Zip decoder's on Linux (not released).

A call by name (`rc_call_name`, a mod's `OV_GUEST`) to a `custom` function passes the prototype's arguments where the
prototype says. They are the Mac's arguments, in the Mac's order. So a prototype with every register named is all it
takes, and one that names none is refused. Where the stack has them in another order, `@stack0` is its first word and
`@stack1` the next (`guitar_piece_on`).

These prototypes are refused too:

- a `custom` function without an `@register`;
- a stdcall, thiscall or fastcall function whose stack arguments don't match its own `ret N`.

A cdecl or `custom` function's `ret` says nothing about its arguments, so nothing checks those prototypes. In
`win-x86`'s table, 10 of the 20 points for mods are like this, 3 of the 4 for the lock, and 62 of the 130 for a third
and a fourth player.

## Edits and mid points

These are for a mod that has to change a function from the inside (`runtime/rc_mid.h`,
[docs/recompiler](../../docs/recompiler/README.md#overrides-and-hook-points)). The generators read both tables of the
target they build (`gen_image.py`, `gen_image_pe.py --target`). An entry that doesn't fit the image stops the build.

```
# edits.map
seven_string   0x00f8cce5  6:a37c44af  +2=6402          # a row stride 0x1cc -> 0x264
seven_string   0x01113e9a  2:92858753  =68b0000000      # a size pushed, 0x40 -> 0xb0: a longer instruction
other_group    unsupported REASON                        # a group this target has no edits for

# mids.map
seven_gke      0x01117711  (void *profile@esi, void *other@edi) -> differ=0x01117928
other_point    none REASON                               # this target needs no call at that moment
third_point    unsupported REASON                        # this target has no such moment found
```

An `edits.map` line has:

- the group (`names/edits.list`);
- the address;
- `LEN:CHECK`: the range's length, then the first 8 hex digits of its bytes' SHA-256. The table holds no bytes of the
  game. The translator reads them from the image;
- the edit. It is either patches inside the range (`+OFFSET=HEX`, the same length), or `=HEX`: instructions in place
  of the whole range. Those may be any length and are decoded from the range's address. Flow goes on at the range's
  end.

Groups named by a number (`wwise_block_128`, `_64`, `_32`) are one edit in several sizes: their lines may stand at the
same address, with the same `LEN:CHECK`, and a player's switch turns one of them on.

A `mids.map` line has:

- the point (`names/mids.list`);
- the address. The point is before that instruction;
- its values, by type, name and place;
- where it may go on instead (`-> name=ADDR`). Those are instructions of the same function.

In either table, a note after `#` says what the line is.

`none` and `unsupported` differ.

- `none` says the target's code needs nothing at that moment. It reaches the same result another way, for example
  through a function an edit already widens. A mod's hook on it is accepted and never called, and the mod works on.
- `unsupported` says the moment is missing on this target, and the hook is refused.

A mod tells them apart with `rc_mid_is_none` (rc_mid.h). Edit groups have no `none`: a group with nothing to change
on a target is `unsupported` there.

A value's place is one of:

- a general register (`eax`..`edi`, `rax`..`r15`);
- `xmm0`-`xmm15`;
- `st0`-`st7`, on a 32-bit guest;
- memory at a general register plus an offset (`[esp+0x18]`).

Its type is one a hook prototype uses (`int`, `uint8_t`, `float`, `double`, a pointer, ...).

The same name on two targets should have the same values and continuations, so that one mod reads both. The check
holds the built-in fixes to that (below). `test_targets.py` (`InnerRules`) holds every other point to it too, with
these exceptions:

- Four points of rearmed-mods' Seven-String Guitar differ between the games: `seven_psn2`, `seven_psn2_after`,
  `seven_s3` and `seven_md1`. That mod reads them by target.
- `seven_native_psarc` has the same values in another form. The header magic is as the file has it on the Mac, and
  byte-swapped in Learn & Play. On the Mac only the magic counts.

Three rules for writing entries, learned from the Mac's tables:

- A hook may read a code address at a point, such as a return address at `[rsp]`. On the Mac that is where the image
  is mapped; in Learn & Play it is the image address. Compare it with the mapped address (`RC_A`), not the table's.
- A patch keeps every instruction's length. A displacement that outgrows its byte needs `=HEX`, with the whole
  instruction replaced.
- Where clang unrolled a six-string loop that Learn & Play's edits lengthen, there is no count to edit. The Mac needs
  a mid point of its own that does the extra strings; it is `none` on Learn & Play.

A branch in an `=HEX` replacement goes to the game's code. A target before the range, or at or after its end, is the
game's instruction at that address. Branching to the range's end is the normal way out. A target inside the range
stops the build.

So a replacement longer than its range can't branch forward to one of its own instructions past the range's end.
That address is the game's, and the build doesn't warn. Until 2026-11-27, the Mac's `PE0` edit (in the vector
tuning's expected pitch, group `seven_string`) sent every bass string 0-3 into the game's code this way.

Lay a replacement out with no such branch. `test_targets.py` checks for one, with capstone.

## Likely calls

`win-x86/likely.map` says what the busiest of the game's calls through a pointer mostly reach: a call's return address,
then the functions, the most called first, and `...` where many of its calls go elsewhere. At such a call the translator
compares the pointer with them before anything is looked up ([recompiler](../../docs/recompiler/README.md#decode-and-memory)).

It is a hint. A wrong line or a missing one changes how long something takes, never what it does. So nothing has to be added
here for a new fix or hook point.

To make it again, on Linux:

1. Translate the game with `RC_LIKELY=0` in the environment, so that every such call is looked up.
2. Play what should count, each run with `LP_PROF_CALLS=FILE`.
3. `python3 tools/ws7/recomp/build/likely.py --keep MAP FILE... > NEW`, then put the new file in the old one's place.

A new map is a new translation for every player, half an hour on their PC: change it with something else that needs one.

## Adding a game function, global or field

1. Add the name to the list in `names/` for the code that uses it.
2. Add its address (or offset) to every target's map, or mark it `unsupported` there with a reason. When two games
   have something in different forms, each form gets a name, `unsupported` in the other target. A name means the
   same thing wherever it resolves.
3. Use it by name: `OV_GUEST(path_intern, ...)`, `RC_GA(game_config)`, `RC_OFF(si_state)`.

Comments may cite addresses of a game binary as evidence; code may not use them.

`python3 tools/targets/check.py` (and its test) fails until every target has the name. It also fails when:

- a map has a name no list has, a list has a name twice, an overridden or hooked name is not a function, or a hook
  point's prototype can't be shown to a hook;
- native code uses a name no list has. It reads the override, seam and app sources (`tools/ws7/recomp/overrides`,
  `app`), the differential tests of `shims/game`, and Learn & Play's own sources (`win-x86/shims`, `win-x86/app`,
  `win-x86/online`);
- that code names a mid point or an edit group no list has. It looks at `rc_mid_add_name("NAME")`,
  `rc_edit_enable("NAME")` and a table's rows `{"NAME", "value", ...}`;
- that code names a value or continuation that a target's entry of the point lacks: `rc_mid_value(P, "NAME")` or
  `rc_mid_cont(P, "NAME")`, where `P` was given a point by name in the same file. The fix would be off when that game
  runs;
- an address or an offset is not a number, or an `offsets.map` line has more than a name and an offset before its
  comment;
- `drops.map` has an address twice, or one that has a name: any name in a group of its own, an overridden or hooked one
  in a module's (one marked `wrap` may be there);
- Learn & Play's own sources, built for that game alone, use a name that `win-x86` marks `unsupported`. It would not
  compile there.
