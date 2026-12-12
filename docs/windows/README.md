# Windows port (Learn & Play)

RS Re-ARMed for Rocksmith 2014 **Learn & Play**, a purchased edition that Steam offers for
Windows only: its 32-bit Windows game, recompiled into a native arm64 Mac app. Released; `VERSION` says which
release this is. It has had far less testing than the Mac port ([PLAN.md](PLAN.md#status)).

| Document | For | What |
|---|---|---|
| [INSTALL.md](INSTALL.md) | players | requirements, the installer, the install from a clone, game files, playing, switches, known issues, troubleshooting |
| [CAPTURE.md](CAPTURE.md) | builders | getting the game image without the released installer: the harvest on a Windows PC, and the seed capture for a release |
| [DESIGN.md](DESIGN.md) | developers | how the port works: the game image, the multi-image runtime and 4 GB window, the Win32 seam, D3D9 and D3DX, the CRT, audio, Bink, Steam, online, input, mods, the installer |
| [PERFORMANCE.md](PERFORMANCE.md) | both | frame times, CPU per thread, the memory order, the build, options, the Mac port on the same Mac |
| [PLAN.md](PLAN.md) | developers | status, open issues, next work, risks, decisions |
| [TESTING.md](TESTING.md) | developers | the tests in the repository, installer tests, game runs, diagnostics, offline checks, release checks |

The renderer is the Mac port's: [METAL.md](../mac/METAL.md). Code: [win-x86/README.md](../../win-x86/README.md).
The shared recompiler: [docs/recompiler](../recompiler/README.md). The Mac port and the Linux port (not released), for
side-by-side reading (the same headings where the topics match): [docs/mac](../mac/README.md),
[docs/linux](../linux/README.md).
How the two games differ: [EDITIONS.md](../EDITIONS.md).
