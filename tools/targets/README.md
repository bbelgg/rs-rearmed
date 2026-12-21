# Per-game tables

Everything the build knows about one game binary — which address a function is at, how its arguments are
passed, where a field sits in a struct — lives here, one directory per supported binary. The rest of the
tree uses names only, so the same source builds for every target. This file is the reference for the files
and what is made of them; [docs/recompiler](../../docs/recompiler/README.md#per-game-tables) has the design.

```
tools/targets/
  mac-x64/           the macOS game (Steam, x86-64 Mach-O)
    target.toml      identity of the image (SHA-256), front end, ABI, image layout, and what an install pins
                     (the depot, the program); flat `key = value` lines
    symbols.map      NAME  ADDRESS  CONVENTION  PROTOTYPE   functions and globals the build touches
    offsets.map      NAME  VALUE                            struct fields, sizes, vtable slots (NAME_slot)
    drops.map        MODULE  ADDRESS                        dead code once MODULE replaces a library wholesale
    edits.map        GROUP  ADDRESS  LEN:CHECK  EDIT        instructions a mod can switch to others (below)
    mids.map         NAME  ADDRESS  (VALUES) [-> CONTS]      mid points: a mod's hook before one instruction (below)
  win-x86/           Learn & Play (Steam, 32-bit PE): the same files, without drops.map; target.toml also pins
                     Microsoft's DLLs
    relaxed.map      ADDRESS [+calls] WHY                   relaxed functions relaxed.list doesn't name (xlat/relaxed.py)
  names/             shared by every target
    overrides/*.list the functions each override module replaces: the Mac's modules, and win32.list, Learn &
                     Play's built-in fixes (`NAME wrap`: kept translated beside the native one)
    hooks.list       hook points (the names mods use with rc_hook_add_name)
    seam.list        what the platform seam (app/seam_platform.c) calls and reads
    refs.list        other functions and globals native code calls or reads (also the shims/game tests)
    offsets.list     the struct fields, sizes and vtable slots native code uses
    relaxed.list     functions the translator emits without per-access fences (xlat/relaxed.py)
    edits.list       edit groups (rc_edit_enable), mids.list mid points (rc_mid_add_name)
  targets.py         reads the tables; `gen` writes what one build needs, `addr NAME...` prints addresses
  check.py           the lists, the maps and the code agree (below)
  test_targets.py    check.py on the committed tables, and that it catches what it should (ctest: targets.check)
```

Every target has a line for every name. A map line `NAME unsupported REASON` says the target has no
counterpart: an override or hook point is then left out of that target's build, and native code that uses the
name does not compile for it (code can test `#ifndef RC_UNSUPPORTED_<name>`).

## In a build

`RC_TARGET` (default `mac-x64`) picks the target. `targets.py gen [--target ID] OUTDIR` writes

- `rc_target_names.h`: `RC_ADDR_<name>`, `RC_FN_<name>`, `RC_WFN_<name>`, `RC_CC_<name>`, `RC_OFF_<name>`, used
  through the macros of `tools/ws7/recomp/runtime/rc_abi.h` (`RC_ADDR(name)`, `RC_FN(name)`, `RC_GA(name)`,
  `RC_OFF(name)`, `RC_SLOT(name)`; `RC_WFN(name)` is the translated function of one the build wraps, and
  `RC_NFN(name)`, win-x86 only, the native function of one that is a hook point too) and `overrides/rc_ov.h`
  (`OV_GUEST(name, ...)`, `OV_ARGS_OF(name, a, c)`, `OV_ALIAS`);
- `rc_target.c`: the names for the runtime: the hook points (`rc_hook_add_name`, `rc_target`), with how each
  one's call looks on a target that isn't SysV, `offsets.map` and `symbols.map` for a mod (`rc_off`, `rc_addr`), and
  the edit groups and mid points (`rc_edit_enable`, `rc_mid_add_name`);
- `skip/<module>.skip`: the generators' skip lists, one per override module (its names' addresses, and its
  `drops.map` lines as `ADDR drop`), and `hooks.skip` (`ADDR wrap` for each hook point). A name its list marks
  `wrap` gets an `ADDR wrap` line too. That mark is the 32-bit generator's (`gen_image.py` reads `ADDR wrap` as
  a hook point), so a list that has it, `win32.list`, makes a skip file for a 32-bit target only.

Who runs it: `tools/ws7/recomp/app/build-m4.sh` for the Mac build, into `OUTDIR/target`, which the override, seam
and app builds use (`RC_TARGET_DIR`; run alone, each makes its own). Learn & Play's build makes win-x86's the same
way (`win-x86/build/build.sh`, `translate.sh`, `build_shims.sh`, `win-x86/install/lp_build.py`): the translation
takes `skip/win32.skip`, and the built-in fixes (`win-x86/shims/win32_overrides.c`) are compiled against
`rc_target_names.h`, as the Mac's overrides are. The CMake build makes one per target it needs
(`cmake/RSTargetNames.cmake`): the differential tests of `shims/game` and `shims/platform` map the Mac image, so
they use mac-x64's, and their `RS_ORIG_*`, `RS_KEY_*` and `RS_RANGE_*` defines are `RC_ADDR(name)`
(`shims/game/include/rs_names.h`).

## Hook points on a target with another ABI

The runtime shows a hook the Mac's SysV call whatever the game's convention
([docs/recompiler](../../docs/recompiler/README.md#overrides-and-hook-points)), and goes by the prototype in
`symbols.map`, so a hook point's prototype has to be right (`targets.py hook_abi`; `check.py` fails on one it
can't read). `hook_abi` compares it with the Mac's: the same arguments in the same order, the same kind of
result, an integer's width aside. What differs is adapted in the prototype, or hooks on that point are refused
at run time, with both prototypes in the log line. The forms only hook points need:

```
frontend_open_file  0x0101ba80  custom    void **(void **out, const char *path@ecx)     # a register argument
ui_event            0x01163d50  stdcall   void(void *menu, int event=0x98, int arg=0)   # folded away: its one value
game_frame          0x01479df0  thiscall  bool<service_manager_state=7>(void *m=hidden) # not in the Mac's call; a bool
                                                                                        # that is a field having a value
rr_speed_ratio      0x00f89360  cdecl     float<100/x>(float slider_percent)            # the Mac has 100 / this result
si_open             0x017c50a0  custom    bool<zero>(void *self@edi, int slot, ...)     # the Mac's bool is this result being 0
```

A point a map marks `unsupported` can still run: the platform layer takes it with `rc_hook_add_seam` (Learn &
Play's `input_sink` and `set_app_focus`, `win-x86/shims/win32_input.c`, and `si_io`, its capture stream's,
`win-x86/shims/audio/wa_engine.c`). So Learn & Play has 23 of the 28 hook points for mods, 20 in its table and these three;
it lacks `input_mode_is_cable` and `cables_can_swap`, inlined into their callers, `input_list`, not found in it yet,
and the two lookups of a note detector, `play_detect_input` and `detect_for_input`, which it has in place wherever one
is asked for. Of the 162 for a third and a fourth player (not released) the Mac game has 149 and Learn & Play 123: 13
are Learn & Play's own shapes of a Mac function (an entity's id where the Mac passes its address, a string by value,
`scene_add_id`, `notification_show_by_value` and the like), `unsupported` in the Mac's table, and Learn & Play's other
39 are the Mac's functions it has inlined or in another shape, each saying which name, edit or mid point does its work
there (`string_colour_at`'s by the mid points `colours_player1` to `19`).

A call by name (`rc_call_name`, a mod's `OV_GUEST`) to a `custom` function passes the prototype's arguments, which
are the Mac's in the Mac's order, where the prototype says: so a prototype with every register named is all it takes,
and one that names none is refused.

A `custom` function without an `@register` is refused too, and so is a stdcall, thiscall or fastcall one whose
stack arguments don't match its own `ret N`. A cdecl or `custom` function's `ret` says nothing of its arguments,
so no check stands behind those prototypes: 10 of the 17 points `win-x86` has.

## Edits and mid points

Where a mod has to change a function from the inside (`runtime/rc_mid.h`,
[docs/recompiler](../../docs/recompiler/README.md#overrides-and-hook-points)). The generators read both tables of the
target they build (`gen_image.py`, `gen_image_pe.py --target`); an entry that doesn't fit the image stops the build.

```
# edits.map: the group (names/edits.list), where, the length of the range and a check of its bytes (the first 8 hex
# digits of their SHA-256: the table holds no bytes of the game, the translator reads them from the image), and the
# edit: patches inside the range (+OFFSET=HEX, the same length), or =HEX, instructions in place of the whole range (any
# length, decoded from its address; flow goes on at the range's end). A note after # says what it is.
seven_string   0x00f8cce5  6:a37c44af  +2=6402          # a row stride 0x1cc -> 0x264
seven_string   0x01113e9a  2:92858753  =68b0000000      # a size pushed, 0x40 -> 0xb0: a longer instruction
other_group    unsupported REASON                        # a group this target has no edits for

# mids.map: the point (names/mids.list), where (before that instruction), its values by type, name and place, and
# where it may go on instead (instructions of the same function)
seven_gke      0x01117711  (void *profile@esi, void *other@edi) -> differ=0x01117928
other_point    none REASON                               # this target needs no call at that moment
third_point    unsupported REASON                        # this target has no such moment found
```

`none` and `unsupported` differ: `none` says the target's code needs nothing at that moment (it reaches the same
result another way, say through a function an edit already widens), so a mod's hook on it is taken and never called
and the mod works on; `unsupported` says the moment is missing here, and the hook is refused. A mod tells them apart
with `rc_mid_is_none` (rc_mid.h). Edit groups have no `none`: a group with nothing to change on a target is
`unsupported` there.

A value's place is a general register (`eax`..`edi`, `rax`..`r15`), `xmm0`-`xmm15`, `st0`-`st7` (a 32-bit
guest), or memory at a general register plus an offset (`[esp+0x18]`); its type is a hook prototype's (`int`,
`uint8_t`, `float`, `double`, a pointer, ...). The same name on two targets should have the same values and
continuations, so one mod reads both; the check holds the built-in fixes to that (below), and four points of
rearmed-mods' Seven-String Guitar differ between the games (`seven_psn2`, `seven_psn2_after`, `seven_s3`,
`seven_md1`), which that mod reads by target, and `seven_native_psarc` has the same values in another form: the
header magic as the file has it on the Mac, byte-swapped in Learn & Play (and only the magic counts on the Mac).
`test_targets.py` (`InnerRules`) holds every other point to the same values and continuations in both.

Three rules from the Mac's tables. A code address a hook reads at a point (a return address at `[rsp]`, say) is
where the image is mapped on the Mac, the image address in Learn & Play: compare it with the mapped address (`RC_A`),
not the table's. A patch keeps every instruction's length, so a displacement that outgrows its byte needs `=HEX`,
the whole instruction replaced. And where clang unrolled a six-string loop that Learn & Play's edits lengthen, there
is no count to edit: the Mac needs a mid point of its own that does the extra strings, `none` on Learn & Play.

A branch in an `=HEX` replacement is to the game's code: a target before the range or from its end on is the
game's instruction there (the range's end is the usual way on), and one inside the range stops the build. So a
replacement longer than its range can't branch forward to an instruction of its own past the range's end: that
address is the game's, and the branch goes there without a word from the build (the Mac's PE0 sent every bass
string 0-3 into the game's code so, until 2026-11-27). Lay it out with no such branch, and `test_targets.py` checks
it (with capstone).

## Adding a game function, global or field

1. Add the name to the list in `names/` for the code that uses it.
2. Add its address (or offset) to every target's map, or mark it `unsupported` there with a reason. What two
   games have in different forms gets a name for each form, `unsupported` in the other target: a name means
   the same thing wherever it resolves.
3. Use it by name: `OV_GUEST(path_intern, ...)`, `RC_GA(game_config)`, `RC_OFF(si_state)`.

Comments may cite addresses of a game binary as evidence; code may not use them.

`python3 tools/targets/check.py` (and the test) fails until every target has the name, and also when

- a map has a name no list has, a list has a name twice, an overridden or hooked name is not a function, or a
  hook point's prototype can't be shown to a hook;
- native code uses a name no list has. It reads the override, seam and app sources (`tools/ws7/recomp/overrides`,
  `app`), the differential tests of `shims/game`, and Learn & Play's own sources (`win-x86/shims`, `win-x86/app`,
  `win-x86/online`);
- that code names a mid point or an edit group no list has (`rc_mid_add_name("NAME")`, `rc_edit_enable("NAME")`,
  a table's rows `{"NAME", "value", ...}`), or a value or continuation a target's entry of the point lacks
  (`rc_mid_value(P, "NAME")`, `rc_mid_cont(P, "NAME")`, where `P` was given a point by name in the same file):
  the fix would be off when that game runs;
- an address or an offset is no number, or an `offsets.map` line has more than a name and an offset before its
  comment;
- Learn & Play's own sources, built for that game alone, use a name `win-x86` marks `unsupported`: it would not
  compile there.
