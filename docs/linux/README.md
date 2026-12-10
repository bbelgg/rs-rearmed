# Linux port

RS Re-ARMed for Linux: the Steam macOS game of Rocksmith 2014 (Remastered), whose x86-64 code runs as it is on an
x86-64 Linux PC, under a loader and a Darwin layer of the project's, packaged as an AppImage. Not released: it is on the
`port/linux-x86_64` branch. It plays on the PCs it has been tried on ([PLAN.md](PLAN.md#status)); arm64 Linux is
investigated only ([ARM64.md](ARM64.md)).

| Document | For | What |
|---|---|---|
| [INSTALL.md](INSTALL.md) | players | requirements, the installer, the build from git, game files, playing, switches, known issues, troubleshooting |
| [CAPTURE.md](CAPTURE.md) | builders | why the Linux edition needs no capture |
| [DESIGN.md](DESIGN.md) | developers | how the port works: the game image, the loader and the patches, the Darwin layer, the shell, the renderer on EGL, audio, Steam, online, mods and the network guard, the installer |
| [ARM64.md](ARM64.md) | developers | what an arm64 Linux port needs, where the game would be translated as on the Mac |
| [PERFORMANCE.md](PERFORMANCE.md) | both | measured runs, where the CPU goes, the renderer against Rosetta and Windows, audio latency (JACK too), start-up, the build |
| [PLAN.md](PLAN.md) | developers | status, open issues, next work, risks, decisions, for the maintainer, the arm64 steps, open questions |
| [LOG.md](LOG.md) | developers | what was done and when: the x86-64 steps X0 to X5, the questions answered, the dated log |
| [TESTING.md](TESTING.md) | developers | the tests in the repository, installer tests, game runs, diagnostics, offline checks, release checks |

Code: [linux/README.md](../../linux/README.md). The renderer is the Mac port's ([METAL.md](../mac/METAL.md) has its
OpenGL path beside Metal). The shared recompiler: [docs/recompiler](../recompiler/README.md), which arm64 Linux would
use and x86-64 Linux does not. The Mac port and the Windows port, for side-by-side reading (the same headings where the
topics match): [docs/mac](../mac/README.md), [docs/windows](../windows/README.md).
