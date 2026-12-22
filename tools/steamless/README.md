# Steamless tools

`decrypt.py` makes the decrypted Rocksmith 2014 binary that every Mac build starts from.

## The DRM scheme

Rocksmith 2014's macOS binary uses **Valve SteamStub DRM**, in its macOS form. In the x86-64 slice:

- `__text` is the code XORed with a repeating 8-byte key. The same key runs from the first byte to the last. Once
  decrypted, `__text` begins with the C runtime's start-up code. No Mach-O bundle is embedded in it.
- The last 288 bytes of the slice, at the end of `__LINKEDIT`, are a block with the magic `eojx{`. It holds the names
  a loader needs: `_NSCreateObjectFileImageFromMemory`, `_NSLinkModule`, `_NSLookupSymbolInModule`, `_ptrace`,
  `_vm_allocate` and others.
- The rest of the file is unchanged, so it can be decrypted without running anything.

### Key addresses (x86_64 slice)

`decrypt.py` reads the slice's and `__text`'s addresses from the file's own headers, so none are kept here. The
supported build's layout and hashes (`image_base`, `text`, `image_sha256`, `text_sha256`) are pinned in
`tools/targets/mac-x64/target.toml`.

## `decrypt.py`

```bash
python3 tools/steamless/decrypt.py [--game DIR] [--output FILE]
python3 tools/steamless/test_decrypt.py     # its tests, on a made-up Mach-O
```

It writes the x86-64 slice, with `__text` decrypted, to `build/steamless/Rocksmith2014_x64_decrypted` (git ignores
it). `--game` names the game folder or the binary. The default is `$RS_GAME_DIR`, else Steam's default
library. It needs no game launch, no Rosetta and no Steam account. Your Steam copy is only read.

The key comes from your own binary; the repository holds none of it. Two known patterns give it: the C runtime's
start-up code at the top of `__text`, and the compilers' 8-byte NOP as `__text`'s most common aligned block. The two
must agree. The key is never printed.

The result is checked against the pins in `target.toml`. A binary that isn't the game (exit status 1), or another
build of it (exit status 2), is refused in plain words, and nothing is written. A Steam copy with a mod's extra load
commands has the pinned `__text` and a different header. It is used, and the tool says so. For the clean depot
binary, the output matches `image_sha256` byte for byte.
