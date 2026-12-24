# Wine's C runtime for Learn & Play

(not released) Learn & Play needs Microsoft's C runtime, `msvcr100.dll` and `msvcp100.dll`. This folder makes a pair to
stand in for it from [Wine](https://www.winehq.org)'s open source, already translated to C.

**Nothing uses it yet.** Every build still translates the player's own copies of Microsoft's two DLLs. Leave the folder
out, and nothing else changes. Whether our packages may carry Wine's code, which is under the LGPL, is for the
maintainers to decide.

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
people made the same one.

The C is compiled as the game's is, with `-DRC_GUEST32 -DRC_MO_TSO -fno-strict-aliasing -ffp-contract=off` and the runtime's
headers. Without `RC_MO_TSO` its threads would go wrong on arm64.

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
## A newer Wine

1. Check the tarball against its signature, `wine-VERSION.tar.xz.sign` beside it. 11.0's is good, by the key
   `DA23 579A 74D4 AD9A F9D3 F945 CEFA C8EA AF17 519D`, that of Wine's maintainer.
2. Put the version, its SHA-256 and its day in `build.sh`, the version in `README.txt`, and move the patch over. Give each
   file it changes the new date.
3. Make it twice, and run the test.

## The licence

Wine is under the GNU LGPL, version 2.1 or later, and so is what we change in it. A package that carries `lp-crt.tar.xz`,
or a program made with it, has to:

- say so, with the licence's text ([THIRD_PARTY_NOTICES.md](../../../THIRD_PARTY_NOTICES.md));
- offer the source beside the download: Wine's `wine-11.0.tar.xz` and this folder;
- let the player put a changed one in. Their PC links the program, so a file that they made with `make.sh` can take the
  place of ours.
