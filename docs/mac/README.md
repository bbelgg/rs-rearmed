# Mac port

RS Re-ARMed for the Mac turns the Steam macOS version of Rocksmith 2014 Remastered into a native app for Apple
Silicon, so the game no longer needs Rosetta. The installer builds the app on your Mac from your own copy of the
game. Released ([status](PLAN.md#status)).

## Start here

| To… | Read | Every detail |
|---|---|---|
| install it and play | [INSTALL.md](INSTALL.md): the installer step by step, settings, known issues, troubleshooting | [details/INSTALL.md](details/INSTALL.md) |
| see how it performs | [PERFORMANCE.md](PERFORMANCE.md): speed against Rosetta, guitar delay, the picture, start-up | [details/PERFORMANCE.md](details/PERFORMANCE.md) |
| see where it stands and what's next | [PLAN.md](PLAN.md): status, open issues, next work | [details/PLAN.md](details/PLAN.md) |

## For developers

| Page | What it has |
|---|---|
| [DESIGN.md](DESIGN.md) | how the port works: the game image, translation, the tables, the shell, the renderer, audio, Steam, online, mods, the installer |
| [METAL.md](METAL.md) | the renderer both editions draw through: the GL-on-Metal layer, defaults and fallback, safe load, the shader corpus, the overlay and render APIs |
| [TESTING.md](TESTING.md) | the tests in the repository, installer tests, game runs, diagnostics, offline checks, release checks |
| [CAPTURE.md](CAPTURE.md) | why the Mac edition needs no capture |

The shared recompiler: [docs/recompiler](../recompiler/README.md). The Windows and Linux ports have pages with the
same headings where the topics match: [docs/windows](../windows/README.md), [docs/linux](../linux/README.md). What
each edition supports: [Mac, Windows and Linux compared](../../README.md#mac-windows-and-linux-compared). How the Mac
game and Learn & Play differ: [EDITIONS.md](../EDITIONS.md).
