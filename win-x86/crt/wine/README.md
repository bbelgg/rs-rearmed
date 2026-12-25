# Wine's C runtime for Learn & Play

(not released) Learn & Play needs Microsoft's C runtime, `msvcr100.dll` and `msvcp100.dll`. This folder makes a pair to
stand in for it from [Wine](https://www.winehq.org)'s open source, already translated to C.

**Linux uses it.** The AppImage carries it compiled, as one object, `lp-crt.o` (`linux/lp/lp.mk`). Learn & Play's setup
links that with the translated game, and gets nothing of Microsoft's. The Mac, iPhone and iPad still translate the
player's copies of Microsoft's two DLLs, until somebody has run Wine's there.

**It can be left out.** Whether our packages may carry Wine's code, which is under the LGPL, is for the maintainers to
decide. An AppImage built with `LP_MSCRT=1`, or where there is no `lp-crt.tar.xz`, has none of it. Its setup gets and
translates Microsoft's two, as in 1.24.0. Nothing else changes.

## Make it

On an x86-64 PC with podman or Docker:

```sh
win-x86/crt/wine/make.sh [--twice] [OUT]     # OUT: build/crt
```

It takes one to two minutes, and a few more the first time, for the container. It makes one file of 0.8 MB,
`lp-crt.tar.xz`:

| In it | What it is |
|---|---|
| `msvcr100.dll`, `msvcp100.dll` | The two DLLs. Their data is mapped at run time, as Microsoft's is. |
| `msvcr100/`, `msvcp100/` | Their code as C, the same for every processor. `imports.txt` lists what it asks of Windows. |
| `COPYING.LIB`, `LICENSE`, `AUTHORS`, `COPYRIGHT.musl`, `README.txt` | The licences, and where the source is. |

The same compilers make the same bytes: `--twice` makes it two times and compares. The file's SHA-256 shows whether two
people made the same one. (The words "Microsoft Corporation" in `msvcr100.dll` are Wine's own: its version block names
that company, as some programs look for it.) `tools/targets/win-x86/target.toml` has the one that the project's builds take
(`lp_crt_sha256`). `linux/install/container-build.sh` makes it when it isn't in `build/crt`, or when another is there.

The C is compiled as the game's is, with `-DRC_GUEST32 -DRC_MO_TSO -fno-strict-aliasing -ffp-contract=off` and the
runtime's headers. Without `RC_MO_TSO` its threads would go wrong on arm64. `lp_crt.c` puts the two DLLs beside it in
the object. So the program needs no file of theirs, and the code and its data can't come apart.

## Put your own in

Change the patch or anything else here, and make the file. Then one of these:

- **Build the AppImage with it**: `LP_CRT=/path/to/lp-crt.tar.xz linux/install/container-build.sh`.
- **Change the AppImage you have.** `make -C linux lp LP_CRT=/path/to/lp-crt.tar.xz` makes
  `build/linux/learn-play/lp-crt.o`. Unpack the AppImage with `--appimage-extract`, put that in the place of
  `squashfs-root/usr/lib/rs-rearmed/learn-play/lp-crt.o`, and start `squashfs-root/AppRun`.

Learn & Play is linked again at its next start, in seconds. No checksum stands in the way. The log's `lp: C runtime:`
line names Wine's version and the first figures of the file's SHA-256.

**Microsoft's, to compare**: `LP_MSCRT=1` at the setup gets, translates and links them
([Testing](../../../docs/windows/TESTING.md#diagnostics)).

## How

`make.sh` starts a container (`Containerfile`: the release's Ubuntu 22.04, with a compiler for 32-bit Windows), which runs
`build.sh`:

1. **Wine 11.0**, checked against its SHA-256, with `wine-11.0-lp.patch`. The patch says what it changes and why.
2. **The export lists**, `msvcr100.names` and `msvcp100.names`: the names that the game, D3DX, Wine's own `msvcp100` and our
   native functions ask for. `exports.py` cuts Wine's lists to them. What nothing asks for isn't translated.
3. **The two DLLs**, with Wine's own build.
4. **The C.** `gen_crt.py` runs the recompiler with the start of every function known from the DLL's symbols. The recompiler
   itself is unchanged, so no player's game is translated again. A DLL that can't be translated whole is refused, with the
   reason.

## Test it

- `python3 -m unittest discover -s win-x86/crt/wine -p 'test_*.py'`: the lists, and what `gen_crt.py` refuses. It needs no
  compiler. Without capstone the second half is skipped.
- `win-x86/crt/tests/pair.py lp-crt.tar.xz OUT` runs the pair without the game, and compares its answers with those of
  Microsoft's ([Testing](../../../docs/windows/TESTING.md#tests-in-the-repository)). `make -C linux check-lp-crt` does the
  same with `build/crt/lp-crt.tar.xz`, or `LP_CRT=FILE`.

## What differs from Microsoft's

Small things, as far as they are known: from `pair_answers.txt`, where most have a line for one pair and a line for the
other, and from random calls of both pairs. The game isn't known to meet any of them. The native functions, which are on
by default, answer as Microsoft's in the first list.

Files:

- `ftell` in text mode, in a file where only some lines end in CR LF. The two can be thousands of bytes apart, and Wine's
  is the nearer.
- A file misused: reading one that is open for writing sets no error flag, and `fprintf` into one that is open for reading
  returns 0, not -1.
- `fopen` takes modes that Microsoft's refuses (`rw`, `w+x`, `R`), and `rbt` is text, not binary.
- `errno` stays 0 when no more files can be open.
- `fgets` with room for one byte returns nothing, not an empty text.
- `fputc` of a line end writes out what was waiting.
- A seek that fails keeps what had been read. `fflush` of every stream says 0 when one can't be written.
  `errno` is 22, not 13, for a folder renamed into itself. `_getcwd` leaves a buffer that is too small as it was.
- `_stat` of a drive's root has a size and today's date. It finds `.` and a path that starts with `\\?\`, but no file or folder with a separator after its name.

Texts and numbers:

- The words of `strerror`, and of the errors that streams throw.
- The digits of a number from the 16th on: the last can be one off, and after the 17th Microsoft's are zeros. `%#g` of 0
  has a zero less.
- `fprintf` of a whole number with both a `0` flag and a precision, of a character or `%p` with a precision, and a
  negative precision given with `*`.
- Hexadecimal floats in streams.
- A stream's `<<` and `put` don't notice when the buffer has no room (no `badbit`), a number's text ends at the first
  character that fails, and an exception from the buffer comes out of the call. A seek clears `eofbit` first. On Linux
  the game's streams don't meet these: what it takes of them is native (`win-x86/shims/win32_crtstream.c`), after
  Microsoft's.
- `setlocale` takes `.65001` (UTF-8), which Microsoft's refuses.
- `swscanf_s` where the text ends before the first number: 0, not -1. `sscanf` and its like go past blanks for `%%`.

The rest:

- `_aligned_malloc` with an alignment that is no power of two returns 0, and doesn't call the invalid parameter handler.
- `std::uncaught_exception` is false once a `__try` block has taken a C++ exception, and while its destructors run.
- The functions given to `_onexit` don't run when a program ends with `ExitProcess` alone.
- `system` finds a command interpreter where Microsoft's finds none. Neither can start one.
- An exception in a thread of `_beginthreadex` that nothing takes doesn't get to the function given to `signal`.

## A newer Wine

1. Check the tarball against its signature, `wine-VERSION.tar.xz.sign` beside it. 11.0's is good, by the key
   `DA23 579A 74D4 AD9A F9D3 F945 CEFA C8EA AF17 519D`, that of Wine's maintainer.
2. Put the version, its SHA-256 and its day in `build.sh`, the version in `README.txt`, and move the patch over. Give each
   file it changes the new date.
3. Make it twice, and run both tests.
4. Put the new file's SHA-256 in `tools/targets/win-x86/target.toml`, the version in `THIRD_PARTY_NOTICES.md`, and play
   a song.

## The licence

Wine is under the GNU LGPL, version 2.1 or later, and so is what we change in it. A package that carries `lp-crt.tar.xz`,
or a program made with it, has to:

- say so, with the licence's text ([THIRD_PARTY_NOTICES.md](../../../THIRD_PARTY_NOTICES.md));
- offer the source beside the download: Wine's `wine-11.0.tar.xz` and this folder (`tools/release/linux.sh` puts the
  tarball, the patch and `lp-crt.tar.xz` with a release's files);
- let the player put a changed one in ([above](#put-your-own-in)).
