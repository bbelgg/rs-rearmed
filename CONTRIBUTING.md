# Contributing

Issues and pull requests are welcome.

## Keep game content out

RS Re-ARMed ships no game code or assets, and every commit has to keep it that way. Never commit:

- game files of any kind (archives, audio, video, textures, the binary, icons, saves);
- decrypted or otherwise extracted game binaries;
- generated C, objects or anything else from a build directory;
- logs, screenshots or dumps that contain game content beyond what is needed to describe a bug.

If a change needs something from the game, read it from the user's install at build time.

## Code

- Follow the style of the surrounding code.
- Keep each commit to one change, with a message that says what it does and why. A pull request is squashed
  into one commit when it's merged, so its title and description should sum up the whole of it.
- Before reporting a bug in the port, check that it does not also happen in the original game: under
  Rosetta for the Mac edition, on Windows for Learn & Play, and for Linux in the Mac edition or the original
  under Rosetta.
- How each edition works and how it is tested: [docs/mac](docs/mac/README.md),
  [docs/windows](docs/windows/README.md), [docs/linux](docs/linux/README.md),
  [docs/recompiler](docs/recompiler/README.md).
- A change to one edition usually has a counterpart in the others: [AGENTS.md](AGENTS.md) says how to handle that,
  and which tests to run.
- A change a player or a mod's author will notice gets its entry in
  [docs/release/next.md](docs/release/next.md) in the same pull request.
- A pull request's checks, `Mac` and `Linux`, are the Tests workflow's: the repository's test suites, run on
  GitHub with no game ([docs/mac/TESTING.md](docs/mac/TESTING.md#on-github)).

## Licence

RS Re-ARMed is MIT-licensed (see `LICENSE`). By contributing, you agree that your contributions are
licensed under the MIT licence.
