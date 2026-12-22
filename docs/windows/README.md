# Windows port (Learn & Play)

RS Re-ARMed for Rocksmith 2014 **Learn & Play**, which Steam offers for Windows only. It recompiles that 32-bit
Windows game into a native app for Apple Silicon Macs, on your Mac, from your own copy. It is released, but has had
far less testing than the Mac edition ([status](PLAN.md#status)).

## Start here

| To… | Read | Every detail |
|---|---|---|
| install it and play | [INSTALL.md](INSTALL.md): the installer step by step, playing, settings, known issues, troubleshooting | [details/INSTALL.md](details/INSTALL.md) |
| see how it performs | [PERFORMANCE.md](PERFORMANCE.md): frame rate, CPU and memory, start-up, the build | [details/PERFORMANCE.md](details/PERFORMANCE.md) |
| see where it stands and what's next | [PLAN.md](PLAN.md): status, open issues, next work | [details/PLAN.md](details/PLAN.md) |

## For developers

| Page | What it has |
|---|---|
| [DESIGN.md](DESIGN.md) | how the port works: the game image, the multi-image runtime and 4 GB window, the Win32 seam, D3D9 and D3DX, the CRT, audio, Bink, Steam, online, input, mods, the installer |
| [TESTING.md](TESTING.md) | the tests in the repository, installer tests, game runs, diagnostics, offline checks, release checks |
| [CAPTURE.md](CAPTURE.md) | getting the game image without the released installer: the harvest on a Windows PC, and the seed capture for a release |

The code: [win-x86/README.md](../../win-x86/README.md). The renderer is the Mac port's
([METAL.md](../mac/METAL.md)), and the shared recompiler is in [docs/recompiler](../recompiler/README.md). The Mac and
Linux ports, for side-by-side reading: [docs/mac](../mac/README.md), [docs/linux](../linux/README.md). Their pages
have the same headings where the topics match. What each edition supports:
[Mac, Windows and Linux compared](../../README.md#mac-windows-and-linux-compared). How the Mac game and Learn & Play
differ: [EDITIONS.md](../EDITIONS.md).
