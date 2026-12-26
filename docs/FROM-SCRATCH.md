# Static-recompiling Rocksmith 2014 to Apple Silicon

The aim is a native arm64 app, made by static recompilation from a Steam copy of the game. It boots, plays a song and
loads custom songs (CDLC). Nothing is emulated or translated at run time: every guest instruction is turned into C
ahead of time and compiled for arm64.

This file gives the shape of the work, and the few facts that are expensive to rediscover. It gives no addresses: you
recover those from your own copy. How this repository does each step: [the recompiler](recompiler/README.md),
[Mac design](mac/DESIGN.md), [Windows design](windows/DESIGN.md).

## The two editions

| | Mac edition | Learn & Play |
|---|---|---|
| Binary | x86-64 Mach-O, System V ABI | 32-bit PE, MSVC conventions |
| Steam | app 221680, depot 221682 | app 221680, depot 221683 (a Windows-only license) |
| On-disk protection | Valve SteamStub, a repeating XOR | a commercial packer; real code exists only in memory |
| Graphics API | OpenGL 2.1 + Cg | Direct3D 9 |
| C/C++ libraries | macOS frameworks | Microsoft's DLLs, which you also translate |

Do whichever edition the account owns. If it owns both, do the Mac first: it is far easier, and its results carry
over. Both editions are the same C++ source compiled twice. So once you have named functions in one, match them in the
other by strings, constants and call shape, rather than reversing twice.

## 1. Get a clean image to translate

The translator needs the game's real code as a plain file. Each edition hides it differently.

**Mac.** The x86-64 slice's `__text` is the machine code XORed with one repeating 8-byte key, the same from the first
byte to the last. The rest of the file is already plain. You don't need to run anything: recover the key from known
plaintext. Two anchors pin all 8 bytes:

- the first bytes of `__text` must decrypt to the C runtime's entry;
- the most common aligned 8-byte block must decrypt to the compiler's 8-byte NOP (`0f 1f 84 00 00 00 00 00`).

Apply the key and you have the image. It is largely stripped, so class names, RTTI and log strings are your naming
material.

**Learn & Play.** The exe is packed: `.text`, `.rdata` and `.data` are empty on disk, and only appear in memory as
the game starts. This is the one step that needs a Windows environment. It is also the one input that neither this
file nor the game can hand you. There are two routes. Both read *your own* copy and keep its code on your machine.

- *A Windows PC that runs the game.* Write a small 32-bit program that reads the running game from outside, with
  `ReadProcessMemory`. There is no debugger and no injection, so the anti-debugging never fires. Reach a song, then
  dump every committed page of the process and each loaded module's export table.

- *No Windows PC: capture and replay the unpacker (the "seed" route).* The packer's bootstrap decompresses the
  sections *before, and independently of,* its anti-debug check. That decompression is a deterministic function of a
  small amount of its runtime state: the output is the same every run. So you capture that state once and replay it
  on the Mac. The captured state holds the unpacker's scratch and registers, not game code, and is tied to one exe
  build. In outline:
  1. Run 32-bit Windows in QEMU with a GDB stub.
  2. Stop the game at its first write to `.text`, with a hardware watchpoint (the guest can't see it).
  3. Save the unpacker's registers, GDT and scratch pages.
  4. In Unicorn on the Mac, lay the exe out at its section addresses and apply the saved state.
  5. Map harmless stubs where the packer looks at its call targets.
  6. Run the decompression and dump the sections. Two runs must agree byte for byte.

  The steps, with what stops each one the first time:
  [win-x86/unpack](../win-x86/unpack/README.md#making-a-seed-the-qemu-capture).

Either route gives you the decompressed sections. Then rebuild a normal PE from them:

- the true section table;
- `.data` as captured, with the `.bss` tail zeroed;
- an import directory laid over the real IAT;
- the entry point `WinMainCRTStartup`;
- the packer's own sections left non-executable.

Two things to know:

- **Relocations.** The game's own relocation table stays packed. Recover it by comparing two copies loaded at
  different bases: the bytes that differ are the fixup sites. Without it, the translator misses every function
  reached only through a pointer. Leave words that only look like pointers untouched. Rewriting them corrupts the
  song-signature key, and no song will load.
- **Imports.** Most IAT slots are encrypted, and thousands of call sites are redirected through single-use stubs. Run
  each stub as a black box over the image until it lands on a known export. Feed the translator a table of call
  site, resume address and resolved import. No game function itself is virtualised, so this is all you must undo.

## 2. Translate the image

Generate C from the machine code and compile it for arm64. This is the bulk of the work.

- One C function per guest function, `F_<address>(ctx)`. The guest registers live in a context struct passed
  through. The arithmetic flags can be plain C locals, since compiler-emitted code never reads flags across a call.
  Carry them explicitly only for the few hand-written helpers that return one.
- Direct calls become C calls. Indirect calls and jumps go through an address→function lookup table. Resolve jump
  tables at translation time.
- **Find the functions.** On the Mach-O, the `LC_FUNCTION_STARTS` table lists them. On the PE, start from the entry
  point, exports, TLS callbacks and SafeSEH handlers. Then follow direct calls and relocated code pointers, and fill
  the gaps, rejecting runs that don't decode as real prologues.
- A function you can't translate becomes a stub that aborts with its own address. Never emit code that is quietly
  wrong.
- **Fence memory accesses from the start.** x86 is strongly ordered (TSO), and arm64 is not. Emit a barrier around
  translated loads and stores, except stack and read-only-data accesses. Without it, the compiler hoists loads out of
  the game's spin loops, and threads read each other's writes stale. Both show as rare hangs, not as obvious bugs. The
  cost is in a few DSP loops. Fence those only at entry, at exit and around their calls, after reading each for
  anything it shares with another thread.
- Make generation deterministic, and split the output into many translation units. Then a 15–25-minute build can
  run in parallel and resume.

The 32-bit front end needs more than the 64-bit one:

- the four MSVC calling conventions, inferred from `ecx`/`edx` use and the `ret N` form;
- the x87 stack: computing in `double` matches MSVC's default precision;
- MMX.

Report a CPU with SSE2 but no AVX or 3DNow!. Then the game never takes its wide-vector and 3DNow! paths.

**Build this tool before you trust any output:** a differential harness. It runs each translated function and the
original bytes from the same random start state, and compares the resulting registers and memory. Run the original
under an x86 emulator such as Unicorn, or under Rosetta on the Mac. Without it, a translation bug shows as a crash far
from its cause.

## 3. Give the translated code a world to run in

Common to both editions:

- a per-thread context;
- trampolines, so native callbacks can enter translated code;
- `setjmp`/`longjmp` across guest frames;
- varargs;
- an import thunk per external symbol, generated from its prototype.

**Mac.** Map the original image for its data, and run your translated functions in place of its code. Bind its
imports to the real arm64 frameworks through the thunks. A few imports have no arm64 form, and you supply them
yourself: Cg, `libsteam_api`, Bink, and a link stub for `libstdc++.6`. Objective-C message sends that return a struct
use a different ABI on arm64 than on x86-64. Replace the game's Cocoa shell (window, display link, input, paths) with
native code that calls the game's bootstrap and per-frame entry points.

**Learn & Play.** arm64 macOS leaves the low 4 GB unmapped. So reserve one 4 GB window, and address all guest memory
as `base + (uint32_t)addr`. Everything the guest points at lives inside it. Then:

- Translate the DLLs the game loads (msvcr100, msvcp100, d3dx9_42, D3DCompiler_42, bink2w32), rather than reimplementing
  them: the game relies on their exact data layouts. (Once the game plays, the C runtime can be written, one function
  after another, each held to the translated one's answers, until nothing of the two DLLs is left:
  [how](windows/DESIGN.md#libraries).) Take Microsoft's from the user's own Steam
  redistributables or from Microsoft's installers, and `bink2w32.dll` from the game folder. Load each at a fixed base,
  rebase any that collide, and run `DllMain` in dependency order. The game uses so little of D3DX that its two DLLs can
  be written instead ([what it uses](windows/DESIGN.md#d3dx)), and FFmpeg's decoder can take the place of `bink2w32.dll`
  ([the videos](windows/DESIGN.md#video-bink)).
- Implement the part of Win32 that the game and those DLLs call: kernel32, user32, gdi32, ole32, dinput8, avrt and a
  handful more, on POSIX and Cocoa. Route unknown imports to a by-name dispatcher that logs and fails. Report Windows
  6.x. COM objects are guest vtables of host function cells. The game quits without a DirectInput keyboard, so wire
  input early.
- Provide SEH: a frame-based dispatcher over the `FS:[0]` chain. The translated CRT does the C++ exception machinery
  itself. But your translator must recognise `__except` blocks and catch continuations, and turn them into resume
  points.

## 4. Draw, and get to a picture

**Mac.** Apple's OpenGL still runs on arm64: use it first, and leave Metal for later. Translate the game's Cg (ARB)
programs to GLSL.

**Learn & Play.** Implement the `IDirect3DDevice9` subset the game uses, on top of a GL-style layer. Translate SM2/SM3
shader bytecode to GLSL. Generate programs for the fixed-function pipeline, which Gamebryo uses heavily. The usual
D3D9↔GL conventions apply: half-pixel offset, depth range, constant-matrix order, vertex colour order.

**Audio.** On the Mac, the game's Wwise sink is CoreAudio already. On Learn & Play, its PortAudio/WASAPI path needs
CoreAudio-backed COM objects underneath. You need no guitar to reach gameplay: the tuner can be skipped.

If you suppress the intro movie to boot faster, still load its model and let the boot sequence finish its steps.
Otherwise the title screen never arrives.

## 5. Make it run offline

Several boot-time checks expect a signed-in client and a reachable network. Satisfy them locally, so the app runs
fully offline:

- A Steam layer that never loads Valve's library. It reports the identity from the local `loginusers.vdf`. It reports
  the base game and installed DLC as owned, and AppID 248750 too, which custom songs carry. It keeps cloud saves in a
  local folder and serves stats locally. On Learn & Play it is an MSVC `thiscall` interface; read its vtable's shape
  from the game's own `steam_api.dll`.
- A stand-in for the game's account and online layer. It returns the answers the game falls back to when there is no
  network, so the title screen goes straight to the profile list.

## 6. Load custom songs

A CDLC archive is a `.psarc` in the game's `dlc/` folder, named `*_m.psarc` for the Mac and `*_p.psarc` for Learn &
Play. Four gates keep a custom song out. Open all four:

1. **Ownership.** The game mounts an archive only if the AppID in its `appid.appid` entry is DLC that your Steam layer
   reports installed. List every present archive's AppID, or answer yes while the mount runs.
2. **Signature.** The song (SNG) loader calls a DSA verifier (data, length, hex key). Make that call succeed. Bypass
   it only at that call site: the verifier has other, legitimate callers.
3. **Song-key table (Learn & Play only).** The song list keeps an entry only if the CRC-32 of its `SongKey` is in a
   table built into the image. Make that lookup return true.
4. **Open-file limit.** Raise it at startup. A process started from the GUI gets 256 descriptors, and a large library
   needs far more.

If no custom song is at hand, repack one of the game's own songs under a new AppID (and, for Learn & Play, a new song
key). The community's psarc tooling documents the format.
