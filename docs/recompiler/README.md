# The recompiler

`tools/ws7/recomp` is the static recompiler both ports are built with. It translates a game binary's
machine code to C once, at build time, and the C is compiled for arm64. Nothing is translated while the
game runs. It has two front ends, one per game binary, and one back end:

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

Every function of the image becomes `F_<addr>(rc_ctx *c)`. Guest registers live in `rc_ctx`; the
arithmetic flags are C locals of the function (exact for compiler-generated code, which never reads flags
across a call; the few hand-written 32-bit helpers that answer in a flag, or leave the caller's alone, pass
them through `c->ret_flags`). Calls between translated functions are C calls; indirect calls and jumps go
through a lookup of the target address (`rc_lookup`, `rc32_icall`). Jump tables are resolved at translation
time (`xlat/jumptab.py`). Calls to imports go to thunks generated from prototypes (`thunks/`). A guest
function handed to native code as a callback (a thread's start routine, a `qsort` comparator) is a
trampoline from a fixed pool (`runtime/rc_tramp.c`).

The generator chunks the functions into translation units by instruction count, writes `decls.h`,
`table.c` (address to function), `manifest.json` (per function: status, instruction count, inferred
convention) and a `build.ninja` that makes `libgame_rc.a`. A function the front end cannot translate gets
a stub that fails with its address when called. Translation is deterministic: the same image and options
give the same C whatever `--jobs` or `--batch` is.

## Per-game tables

Everything tied to one binary (function addresses, calling conventions, struct offsets, the instructions a mod
edits) lives in `tools/targets/<target>/`; the rest of the tree uses names, so one source builds for either game
and one mod reads both. The files, what `targets.py gen` writes from them for a build, and the macros native code
uses are in [tools/targets/README.md](../../tools/targets/README.md).

- **No literal addresses or offsets in code.** Native code names what it touches of the game
  (`runtime/rc_abi.h`, `overrides/rc_ov.h`): the Mac's override modules, the seam and the app, Learn & Play's
  built-in fixes (`win-x86/shims/win32_overrides.c`), and the differential tests (`shims/game/harness`,
  `shims/game/test`), which name the originals they run through mac-x64's tables.
- **Every target has a line for every name**: 1,265 symbols and 390 offsets. `unsupported REASON` says the game
  has no counterpart. `win-x86` has 201 symbols and 25 offsets marked that way (inlined by LTCG, Mac-only, not
  needed, or not proved), and the other 1,064 and 365 are read from the Windows code; `mac-x64` has 19 and 23,
  what only Learn & Play's code has or needs.
- **A name means the same thing in every target that has it**, since a mod built once reads both. What the two
  games have in different forms has a name for each: Learn & Play's path table lock is `path_table_cs`, a
  `CRITICAL_SECTION`, beside the Mac's `path_table_lock`, a pthread mutex.
- **What each build leaves out of translation is a table too.** An override module's functions are a list of
  names (`names/overrides/<module>.list`), and `gen` writes the generator's skip file from it with the target's
  addresses: one per module of the Mac build, and `win32.list` for Learn & Play's built-in fixes.
- **`tools/targets/check.py`** (ctest `targets.check`) keeps the lists, the maps and the code in step, Learn &
  Play's own sources included
  ([what it fails on](../../tools/targets/README.md#adding-a-game-function-global-or-field)).

The Windows build uses its tables for the hook points, edits and mid points (`gen_image_pe.py --target`), for
what a mod asks for by name, and for its built-in fixes.

## Overrides and hook points

- **Overrides.** An override module (`tools/ws7/recomp/overrides`) defines `F_<addr>` for a game function
  in native code; the generator is told with `--skip FILE` and does not generate it (`ADDR drop`: not
  generated and not in the table). The Mac port replaces whole libraries this way (zlib, libpng, libjpeg,
  Lua, the crypto, the efd framework, the audio engine's CoreAudio side, the online layer, the built-in
  fixes).
- **Hook points.** `runtime/rc_hook.h`: `rc_hook_add_name(name, pre, post, user)` runs code before and
  after a named game function (`tools/targets/names/hooks.list`: 28 points for mods, of which Learn & Play has 23, and 164 not released, for a
  third and a fourth player, of which the Mac game has 151 and Learn & Play 125);
  `rc_hook_add(addr, ...)` takes a Mac address; `rc_target()` names the target. Both apps export this runtime
  to mods. A name the game doesn't have (`unsupported` in its `symbols.map`, and not taken by its platform
  layer) gives -1 and a log line, at load, in either edition. A hook
  point is translated as `W_<addr>`, and its `F_<addr>` is one load and a branch more than the function
  until a hook is registered (`rc_hook_on`). The generators refuse more than 256. The apps' own code hooks them
  as well: the built-in fixes that are one source for both editions (`overrides/mods/mods_shared.c`: the intro
  skip, the song ownership during a mount, Player 2's saved input) are pre hooks by name, built into both apps as
  a mod is built.
- **What a hook sees.** The same on every target: the Mac's SysV call. On the Mac the hook gets the guest's
  context. On the 32-bit guest its `rc_ctx *` is a view of the call (`runtime/rc32_hook.c`): the arguments
  in `rdi rsi rdx rcx r8 r9` and `xmm0-7` whatever the convention, a guest pointer as a host pointer (null
  stays null), the stack pointer on a host copy of the return address. What a hook changes goes back:
  arguments before the original runs, the result after it (to `eax`, `edx:eax` or `st0`, by the prototype),
  and the guest's `ret N` for a hook that does the call itself. So `rc_args` and `ov_ret_*`, which a mod has
  inline, mean the same in both. The view is made from the point's prototype in `symbols.map`; which
  prototypes are adapted and which refused is in
  [tools/targets](../../tools/targets/README.md#hook-points-on-a-target-with-another-abi). A stdcall,
  thiscall or fastcall prototype is checked against the function's own `ret N` (`rc_hook_code_pops`, from
  the translator, which warns too). `RC_HOOK_TRACE=name,name` logs a point's raw calls, refused ones too, to
  check a table in a run.
- **Mods.** `runtime/rc_mod.h` is what a mod includes, one source and one arm64 dylib for both editions:
  `RC_OFF`, `RC_SLOT`, `RC_ADDR` and `RC_GA` look the name up when the mod runs (`rc_off`, `rc_addr`, from the
  tables in `rc_target.c`), a guest pointer is read with `rc_mod_ptr` and `RC_HOST`, and `OV_GUEST`
  calls by the game's convention (`rc_call_name`; `rc_call_name_f` with a float among the arguments;
  also a Learn & Play `custom` function whose prototype names its registers; `rc_call_name_regs` any other, with the
  registers it takes its arguments in). What the
  game is given has to be its own memory: `rc_guest_alloc`, malloc on the Mac, the guest's arena on a 32-bit
  guest; a pointer it can't see reaches it as null, with a log line. `runtime/rc_mods.c` is the `mods/` folder
  for both apps.
  Learn & Play loads only a library that has `rc_mod_abi` (`rc_mod.h` defines it): one built without it has the
  Mac's offsets compiled in and reads a pointer as 8 bytes, so none of its code runs. The Mac loads both.
- **Files a mod serves** (`runtime/rc_file.h`, which `rc_mod.h` includes; `runtime/rc_file.c`; what it is
  for: [Mac design](../mac/DESIGN.md#built-in-fixes-and-mods)). `rc_file_provide` registers a provider, at
  most eight: it answers for files the game opens for reading (their size, date and bytes), adds names to a
  folder's listing and hides ones the folder has. A served file is a descriptor of its own, a placeholder
  opened on `/dev/null` with a record beside it, so the editions' file layers stay as they are and call the
  runtime's `rc_file_*` functions in place of the system's: the Mac through its import thunks
  (`thunks/gen_thunks.py`: `FILE_FUNCS`; a served `FILE` is `funopen`'s, with the placeholder as its
  `fileno`), Learn & Play in its Win32 seam (`win32_kfile.c`, `win32_ksync.c`). Each is the system's
  function for a file no provider serves, and without a provider costs a test of a counter. Not offered:
  writing, a folder that does not exist, and on the Mac what goes by a file function other than the twelve
  bound ones (the game imports no other; `gen_thunks.py` says so at the build if one does). A name a provider
  adds to a folder is listed once whatever its letter case, a served `FILE` is buffered as a file is (4 KB),
  and a provider's `close` runs with no lock of the runtime's or the seam's held. `RS_FILE_LOG=1` logs each
  served open and each listing a provider added to.
- **Native code on the guest's own context** (the overrides): `OV_ARGS_OF(name, a, c)` reads by the name's
  convention, `OV_ARGS_CC(a, c, cc)` is the same for a helper that serves several functions, and neither compiles
  for a `custom` function: those are read by hand. `ov32_ret` and `ov32_ret_f` end an override.
- **Inside a function: edits and mid points** (`xlat/inner.py`, `runtime/rc_mid.h`, which `rc_mod.h` includes). A
  hook point takes a whole function. A change that has to reach into one (a mod that gives the guitar a seventh
  string widens arrays the game sizes for six, in hundreds of places) has two finer tools, each a table per target
  and a list of names in `tools/targets/names`
  ([the formats](../../tools/targets/README.md#edits-and-mid-points)):
  - An **edit** (`edits.map`) is a range of whole instructions the function has twice, as the game has them
    and as the edit makes them; the group's switch, `rc_edit_on[group]`, picks one. The translator reads the
    range from the image and compares it with the table's check. Patches that keep every instruction where
    it was become one edit per changed instruction, so a jump into the range stays a jump to an
    instruction. When both forms are one instruction that translates to the same C but for its numbers (a
    stride, a displacement, a count: most edits), it is one statement with each such number chosen by the
    switch; else the two are branches that both go on at the end of the range. Nothing outside the range may
    jump into it; a jump of the range's own instructions to another of them (an if and its else, all of it
    replaced) stays inside the game's form. In replacing instructions a branch may not land inside the range,
    and a call pushes an address of the new code. A mod switches a
    group on with `rc_edit_enable` in its constructor. The switches are fixed when the mods folder has
    loaded (`rc_mods.c`), before the game runs, so no object the game makes is seen by both. Off, an edited
    number costs a load and a select, a branch form a load and a branch. There is room for 64 groups and
    1,024 mid points (`RC_EDIT_GROUPS`, `RC_MID_POINTS`); `targets.py` and `check.py` refuse more.
  - A **mid point** (`mids.map`) is a call before one instruction when a mod has hooked it
    (`rc_mid_add_name`, in its constructor, as it switches edit groups on: the Linux edition, which runs the
    game's code as it is, writes a point into it once the mods have loaded and refuses a later hook). The
    registers go to `rc_ctx` and the flags are packed; the hook reads and writes the point's values by name
    (`rc_mid_get`, `rc_mid_set`, and `_f` for floats; a pointer as a host pointer), may change the flags,
    and either lets the instruction run or goes on at one of the continuations. Without hooks a point costs
    a load and a branch. A hook may call game code (`OV_GUEST`): after the hooks every register and xmm
    register is put back as the point found it, but those a hook set with `rc_mid_set` or `rc_mid_set_f`. A
    bad name, index or hook is refused with a log line. The apps' own code may hook them as well: the
    built-in frame rate fixes (`overrides/mods/framerate.c`) are one source built into both apps as a mod is
    built, with hooks at eight points.

  The tables are checked where the function is translated: the old bytes must be the image's, a range must start
  and end on an instruction with no jump into it, the new bytes must decode to whole instructions, a continuation
  must be an instruction of the function. A failure there, or an entry no translated function reached, stops the
  build (`TableError`), where an unsupported function would only become a stub. A function with a mid point is not
  translated as a relaxed one.
- **Windows.** The 32-bit runtime overrides an export of a translated DLL by name
  (`rc32_override_add(dll, name, fn)`, used for msvcr100's math) and replaces virtual methods by writing
  host thunk cells into game vtables (the online layer).

## The 64-bit front end (Mac)

`gen_image.py IMAGE OUT [--skip FILE]... [--o1 FILE] [--tso-ranges FILE] [--only LO-HI] [--target T]`
translates every function start in `__text`. A `--skip` line `ADDR` is an override, `ADDR drop` dead code
of a replaced library, `ADDR wrap` a hook point. `--o1 FILE` compiles listed functions alone at `-O1`.

Memory ordering: x86 is TSO and arm64 is not, so translation units get `-DRC_MO_TSO` and their memory
accesses are fenced. Not fenced: RIP-relative loads from sections nothing writes after load (`RC_LDC`),
and the relaxed functions, audio and note detection kernels fenced only at entry, at exit and around
their calls (`tools/targets/names/relaxed.list`; `xlat/relaxed.py` says what makes a function safe to
list; `RC_RELAXED=0` fences them too).

The build's scripts and switches: [tools/ws7/recomp/build/README.md](../../tools/ws7/recomp/build/README.md).

### A library beside the image

On arm64 Linux the game's own Bink library is translated too ([Linux](../linux/ARM64.md#video-bink)). The counterpart
of the 32-bit front end's [several images](#pe-images-several-per-process), for one library:

- `library/gen_library.py LIBRARY OUT --image IMAGE` moves the library, linked at 0, to the first free megabyte after
  the image and translates it all. Its functions are fenced throughout. It writes the C, the library's file moved
  (which its thunks are made from, `gen_thunks.py --library`), and a table named `rc_library_bink`.
- What its code needs and the game's doesn't is added there (`LibraryTranslator`, `rc_library_gen.h`). Not in `xlat/`
  or `runtime/`: those are in the build key of every translated game. A change made there for another reason can take
  these in.
- It takes the game's library as Steam has it (`bink_sha256` in the target's `target.toml`; any with `--any-file`), and
  refuses another, one it can't translate whole, or one that needs more than its bytes, pointers and imports at load
  (initializers, thread variables, weak binds).
- `rc_image.c` loads it, on Linux alone (`library/rc_library.h`). The library goes in the image's own mapping, so
  `rc_slide`, `rc_in_image` and the table of indirect calls serve both.

## The 32-bit front end (Windows)

`gen_image_pe.py IMAGE OUT [--jobs N] [--wrappers TSV] [--module NAME] [--skip FILE] [--target ID] [--opt -O2]`.

A `--skip` line `ADDR` is an override, as on the Mac. A line `ADDR wrap` keeps the function translated, as
`W_<addr>`, and the override module's `F_<addr>` (what every call and `rc32_table` reach) runs native code
and calls `W_<addr>` for the original (main image only). The game's skip file is generated, as the Mac's are:
`skip/win32.skip`, from `names/overrides/win32.list` and its `wrap` marks
([tools/targets](../../tools/targets/README.md#in-a-build)).

`--target ID` makes the target's hook points, edits and mid points (main image only). A hook point that is
also an override is `N_<addr>` in the override module, and the hooks run around that.

### Decode and memory

- Capstone `CS_MODE_32`. A memory operand is `RC_M(guest) = rc_mem + (uint32_t)guest`, so address wrap is
  the cast; `lea` and address arithmetic wrap at 32 bits. `FS:` operands address the per-thread TEB
  (`c->fs`).
- 4-byte stack slots; `call` pushes a 32-bit return address; `ret N` adds `4 + N` to `esp`. The split
  between caller and callee of `stdcall`/`thiscall`/`fastcall` needs nothing more inside translated code.
- `call/jmp [IAT slot]` goes to the import's thunk `I_<slot>`; any other indirect transfer goes through
  `RC32_ICALL`, a look at the shared lookup cache and a call at the site (one branch per site for the
  predictor, as `rc_icall` is on the Mac), then `rc32_icall` for a miss. With `--target`,
  `InterlockedIncrement` and `InterlockedDecrement` are one atomic in place (the game's reference counts);
  not without it, because the difftest stops at imports.
- **The stack check in place.** A call of a function that is `cmp ecx, [cookie]; jne fail; ret`, MSVC's
  `__security_check_cookie`, is translated as that compare, with the call itself in the branch for a wrong
  cookie; the return address still goes below `esp`, as the call would have left it. The game calls it
  from 11,054 places. A hook point, a function an override module defines or wraps, and one the tables edit
  or put a mid point in are never translated this way (`Translator32.keep_calls`, `stack_check`).
- **Registers around a call** (`xlat/spills.py`). Registers are C locals inside a function and fields of
  `rc_ctx` between functions. A call or a return stores the registers the function may have written since the
  last store or load on any path to it. The others already are in `rc_ctx`, which so holds the same at every call,
  hook point, mid point, import, exception and return as if all sixteen were stored. After a call the function
  loads the registers it names. Nothing is assumed about the function called. Most of the game's functions name
  no xmm register, and storing and loading all eight took a tenth of the main thread's time in the menus' pauses.
- **Small functions in place** (`Translator32.inline_calls`). A direct call of a function of at most 16
  instructions with no call in it is translated as the function's own statements, on the caller's locals: a
  getter, or a jump to an import. The return address still goes on the guest's stack and is compared, the flags
  are the function's own, and a jump out of it stores and loads as a call does. That is 18,000 of the game's
  380,000 calls and about a fifth of the ones a menu makes. A hook point, an override, an edited function, one
  with a mid point or a resume point and a relaxed one are always called. `RC_INLINE_INSNS=0` at the translation
  turns it off. (Like `RC_SPILLS` and `RC_RELAXED` it isn't in the translation's key, so a finished build has to be
  translated again for it.)
- The direction flag, `pushad`/`popad`, `pushfd`/`popfd` (bits outside the modelled ones are carried, so
  the CPUID-availability toggle works; `popfd` with TF raises a single-step exception), `enter`/`leave`,
  the `loop` family, `rdtsc`, `xlat`, segment-register reads as flat selectors.
- **Packer import sites** (`--wrappers TSV`: call site, stub, kind, resume address, pushed register,
  import). VMProtect turned each `call/jmp [slot]` into a call to a stub. A listed site decodes as the
  original import call and decoding continues at the resume address. An import the IAT lacks gets a slot
  of its own. An unnamed one calls `rc32_wrapper_unresolved`, which logs the site and fails.
- `runtime/rc32_mem.c` reserves the 4 GB window at start (`PROT_NONE`, committed in pieces; the first
  64 KB stay unmapped so a null pointer faults) and hands out guest stacks, TEBs and heap from an arena
  that steps over the images. A thread's stack is what `CreateThread` asked for, at least the main
  image's `SizeOfStackReserve` and 1 MB, with a guard below it; a thread that ends gives its stack and TEB
  to the next (`rc32_thread_end`).

### Memory ordering

As on the Mac: every translation unit of every image, the DLLs too, gets `-DRC_MO_TSO`
(`gen_image_pe.py`), so memory accesses are fenced. Without it clang hoists a load out of a spin loop (`b .`
in the object code: a thread that reaches it with the flag set hangs at 100% of a core) and arm64 reorders
what the game publishes to its other threads. Not fenced: `esp`-based and frame-pointer accesses (`RC_LDS`,
`RC_STS`), and loads from a fixed address in a section nothing writes, a constant or a table of them
(`read_only`, `RC_LDC`). A `rep movs` or `rep stos` taking the `memmove`/`memset` path is fenced before and
after, not store by store. `ldapr`/`stlr` in place of the fences are no faster (measured on an M2) and
fault on an access across 16 bytes.

The relaxed functions are `relaxed.list`'s, by the names in `win-x86`'s `symbols.map`, and those of
`tools/targets/win-x86/relaxed.map`, by address (read for `--target`, so the game only): the hottest DSP
functions of the Wwise thread and the note detection, and the helpers they call, each checked as the list's
are. A relaxed function here can call only other relaxed ones, unless its `relaxed.map` entry is marked
`+calls`: then it may call fenced code directly too (the C runtime's `memcpy`, its `pow`), and each such
call gets the function's exit fence before it and its entry fence after it, so the function is one block to
other threads between its calls. A listed function that stays fenced (one the check refuses, or one with a
mid point in it) is fenced code to its callers too. Indirect calls and calls of imports stay refused. Either
front end reads the mark; only this target has one.

### x87 and MMX

`xlat/emit_x87.py` decodes x87 from the escape opcode and ModRM. The register stack is doubles in
`rc_ctx.fpu` (`runtime/rc32_x87.h`): loads and stores, arithmetic, compares (`fcom*`, `fucom*`, `fcomi*`,
`ftst`, `fxam`), control and status words, `fprem(1)`, `frndint`, `fscale`, `fxtract`, the
transcendentals, `fldenv`/`fnstenv`/`fnsave`/`frstor`, and the `fnstsw ax; test ah` and `_ftol2` idioms.
Values are computed as `double`, which is what MSVC's default precision control gives. MMX maps onto the
SSE helpers.

`x87_runs` rewrites a function's generated C after the fact: in a run of x87 code with no label, jump or
call between, TOP moves by a known amount, so `ST(k)` becomes a C local named after its register relative
to TOP at the start of the run. `c->fpu` is read at the start of the run and written at the end, so between
runs the state is as it always was; only a register the run leaves empty isn't written. Without this every
`ST(k)` is reloaded after each guest access, whose fence has a memory clobber.

### Conventions

The convention of each function is inferred (the first instructions' use of `ecx`/`edx`, the `ret` form)
and recorded in `manifest.json` (`{"pops": N, "conv": "cdecl|stdcall|thiscall|fastcall"}`). It is a
default, not ground truth. `rc32_call` calls the guest from native code with stack arguments and
`ecx`/`edx` for `thiscall`/`fastcall`.

### SEH and C++ exceptions

`runtime/rc32_seh.c` is a frame-based dispatcher: the `FS:[0]` chain, `RaiseException`, `RtlUnwind`. A
function with resume points (`__except` blocks, catch continuations, the return of a `setjmp` call) `setjmp`s
at entry; a jump to a resume point `longjmp`s there, dropping the host frames in between. `__except` blocks
belong to the function that sets up the frame (scope tables read from the `__SEH_prolog4` and the push
set-ups). So do catch continuations (`cxx_scopes`: the frame's `__ehhandler` thunk, its `FuncInfo`, the catch
funclets and the `mov eax, offset CONT; ret` that ends each), or to the funclet of the catch the `try` is
inside. `_CxxThrowException`, `__CxxFrameHandler3`, `_setjmp3` and `longjmp` are the CRT's own code,
translated: a `setjmp` call keeps its real return address, which `longjmp` then jumps to. `RC32_LOG_RAISE=N`
logs the first N exceptions and the first N resumes.

Only exceptions the guest raises itself are delivered: a host fault (access violation), `#DE` or `int3` ends
the process with the fault logged, and an `__except` around one does not run. At a fault the guest's registers
are in C locals of the generated code, not in `rc_ctx`, so there is no `CONTEXT` to hand a filter or a stack
to run it on; nothing the game was seen to do needs it.

### PE images, several per process

`xlat/pe.py` reads sections, relocations, imports, exports, TLS and the SafeSEH table. Function discovery
seeds from the entry, exports, TLS callbacks and SafeSEH handlers, then follows direct calls, relocated
code pointers (relocated words in code sections, except the entries of indexed tables) and the gaps between
functions, rejecting pieces that decode to instructions MSVC never emits.

Several images share one process (`runtime/rc32_image.c`):

- Each image is generated as its own tree; `--module NAME` prefixes its globals (`NAME_rc32_mod`,
  `NAME_I_<slot>`). `F_<addr>` names are unique by address.
- `rc32_image_add(&mod, path)` per DLL, then `rc32_image_load(game)` or `rc32_images_bind()`. Every image
  runs at its preferred base; the loader refuses overlaps. A DLL that must live elsewhere is translated
  from a rebased copy (`win-x86/d3dx/rebase_pe.py`).
- An import of another loaded image's export (by name or ordinal, forwarders followed) is bound to the
  export's real address, so data exports work. Other imports go to the host: `rc32_import_call` for the
  main image, `rc32_host_import` for a module.
- `rc32_images_init` runs `DllMain(DLL_PROCESS_ATTACH)` in dependency order and registers the detach
  calls with `atexit`. `rc32_image_defer` keeps a DLL for `LoadLibrary`. `rc32_image_base`,
  `rc32_image_export` and `rc32_image_alias` answer `GetModuleHandle`, `GetProcAddress` and a second name
  (`msvcrt.dll` for msvcr100).
- `rc32_icall` offers an address no image knows to registered host functions
  (`rc32_hostfn_hook_add`) before failing; the Win32 seam's COM objects are host functions in guest
  vtables this way.

### Known gaps

- AVX/AVX2 and SSE4.2 string paths are not translated; the CPUID the runtime reports selects the SSE2
  paths, so they are dead. The same for 3DNow! in d3dx9's math library.
- A few functions whose computed jump tables overlap their own code (the CPUID parser in
  `systemdetection.dll`) leave an inner jump unresolved and fail if reached; nothing in the game reaches
  them.
- `DLL_THREAD_ATTACH`/`DETACH` are not sent.

## Tests

How to run them: [Mac testing](../mac/TESTING.md#the-recompiler),
[Windows testing](../windows/TESTING.md#the-recompiler).

- **The 32-bit front end** (`test/x86/difftest.py`) runs each translated function and the original bytes
  under Unicorn from the same seeded state and compares the end state: status, the GPRs, xmm0-7, the x87
  stack, MMX, and the stack, scratch, TEB and writable sections. `test/x86/handcases.py` builds a small PE
  of hand-written snippets (x87 idioms, flag corners, the four conventions, string ops, MMX, SSE, jump
  tables, the stack check, discovery cases), so these paths are tested without any DLL.

  Known differences the comparator accepts: flags images spilled below the final `esp`, AF, x87 C0/C2/C3
  after arithmetic, a NaN's sign and payload, values beyond `double`'s exponent range, last-bit rounding in
  a case that ran a transcendental, and Unicorn's own results for partial `fprem`, out-of-domain
  `fsqrt`/`fyl2x`, `f2xm1` of a small number and `ret imm16` from `0x8000` up. Unicorn is also told that
  `in` and `out` fault at user level, and that a compare clears C1.
- **What `rc_ctx` holds** (`test/x86/spillcases.py`): the analysis on small functions with the answers beside them;
  then snippets, and the DLLs given, translated twice, once with every register stored and loaded at every call and no
  function in place (`RC_SPILLS=whole`). The two run the same cases, and every register in `rc_ctx` is compared at
  every function's entry and return. `test/x86/spillrun.c` does the same where the host or another function reads and
  changes registers: imports and the functions they call back, a wrapped function (as a hook point is), an exception
  whose handler changes registers and continues, `setjmp` and `longjmp`, and six threads at once. The other tests run with
  `RC_SPILLS=check`: a register that a store leaves out is compared with `rc_ctx` there, and a difference ends the case
  as a mismatch.
- **Exceptions** need the CRT, so the difftest does not reach them. `test/x86/ehcases.py` builds a small PE
  of hand-written exception code, the frames and tables MSVC writes (a catch only its continuation leaves,
  a throw from below a frame with a destructor, a `try` inside a catch, `__except` around an inner frame,
  `setjmp` and `longjmp` through the IAT and through a thunk, with a frame to unwind, an inner `setjmp`, and `ebx`,
  `esi` and `edi` back as the `setjmp` found them).
  `handcases` checks what the discovery finds in it; `crt_probe -eh` (`win-x86/crt/tests`) runs it on the
  real, translated msvcr100.
- **Hook points, mods and served files**, without a game (`test/hooks`, ctest `recomp.hooks`): one mod
  dylib, built once, runs in the 64-bit and the 32-bit runtime and reads the same call in both, for each
  convention (cdecl, stdcall, thiscall, fastcall, register arguments, floats, 64-bit values, stack
  arguments past the sixth, folded ones), changes arguments and results, does the call itself and calls
  game code first. The same mod switches edit groups on and hooks a mid point in its constructor; the test
  checks the refusals (no such group, none on this game, too late), the hook's values, flags and
  continuation, a point that is `none`, and that registers the hook changed without setting them are put
  back. `test_files` checks the file provider, and `test_framerate` the arithmetic of the built-in frame rate
  fixes (`overrides/mods/framerate.h`), with the game's whole-millisecond frame times. `test_shared64` and
  `test_shared32` link the built-in fixes both editions share (`overrides/mods/mods_shared.c`, one object built
  as a mod is) with each runtime and tables of that game's kind.
- **Edits and mid points in translated code, 32-bit**: `test/x86/innercases.py` builds a small PE and
  translates it with edits and mid points of its own (`gen_image_pe.py --inner`). It runs the edited
  snippets against Unicorn twice: switches off against the image, on against a copy with the new bytes.
  `test/x86/midrun.c` runs the mid points with and without hooks against the answers in the test, and the
  test checks that bad tables are refused.
- **The same, 64-bit**: `test/x64/innercases.py` (ctest `recomp.inner64`) builds a small x86-64 Mach-O
  linked at an address of its own; its functions are translated with edits and mid points and run by
  `test/x64/run64.c` from seeded states, switches off against Unicorn on the image, on against Unicorn on a
  copy with the new bytes, or on a twin function written with the edited instructions where the length
  changes. Its runner is built with every register through `rc_ctx` at calls and with `RC_ABI_TRUST`, as
  the Mac build compiles.
- **A library beside the image, 64-bit**: `library/test_library.py` (ctest `recomp.library`, release suite `library`)
  builds a small Mach-O library, translates it and checks what is written, and what is refused. On Linux it also
  compiles the result with `rc_image.c` and runs it (`library/library_run.c`), with `$CC`, on either CPU: calls
  between the image and the library each way, `pmaddubsw`, the short switch, the image moved, and a missing or another
  file. It needs Capstone.
- **The Mach-O's tables, 64-bit**: `tools/ws7/vtables/test_macho.py` (release suite `macho`) builds a small x86-64
  Mach-O with every rebase and bind opcode, the three bind tables, function starts and symbols of each kind, and
  checks `macho.py`'s own reader of them (`Dyld`), which the translator and `thunks/imports.py` use off the Mac in
  the place of `objdump --macho` and `nm -U`: the tables, the text it prints as LLVM's tools do, and what
  `macho.Image` and `imports.slot_info` make of it. With `llvm-objdump` and `llvm-nm` on `PATH` (or Xcode's
  `objdump` and `nm`) it compares that text with theirs line for line; with the decrypted image at `RC_IMAGE`, the
  image's too, and its binds with `linux/import_census.py`'s decoder. On the Mac the translator still asks Xcode's
  tools, until this comparison has been made there.
- **The 64-bit front end as a whole** is checked by the Mac build itself: the whole image regenerates byte
  for byte across runs and scheduling, and the shims' differential tests compare replaced functions against
  the original code.

## Running it by hand

```sh
cd tools/ws7/recomp
# translate and compile one PE image (arm64)
"$RC_PY" -I build/gen_image_pe.py IMAGE.dll OUTDIR --jobs 8 --cflags=-w
ninja -C OUTDIR
```

The Mac image is built through `app/build-m4.sh` ([Mac install](../mac/INSTALL.md#build-by-hand)), the
Windows images through `win-x86/install/lp_build.py` ([Windows install](../windows/INSTALL.md)). Game
images and Microsoft's DLLs are build inputs only: never commit them or anything generated from them.
