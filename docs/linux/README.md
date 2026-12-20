# Linux port

RS Re-ARMed for Linux runs the Steam macOS version of Rocksmith 2014 Remastered on an x86-64 PC with Linux, a Steam
Deck included, without Wine or Proton: the Mac game's own x86-64 code runs as it is, under RS Re-ARMed's loader. Steam
used to sell the game as one app with a Windows and a Mac version, and the installer has Steam download the Mac one
with your own account; the AppImage itself contains none of the game. First released in 1.23.0
([status](PLAN.md#status)).

It can also set up **Learn & Play**, the Windows-only edition, built on your PC as on the Mac (not released:
[how](INSTALL.md#learn--play)).

## Start here

| To… | Read | Every detail |
|---|---|---|
| install it and play | [INSTALL.md](INSTALL.md): the installer step by step, settings, known issues, troubleshooting | [details/INSTALL.md](details/INSTALL.md) |
| see how it performs | [PERFORMANCE.md](PERFORMANCE.md): guitar delay, the picture, start-up | [details/PERFORMANCE.md](details/PERFORMANCE.md) |
| see where it stands and what's next | [PLAN.md](PLAN.md): status, the PCs it has been tested on, open issues, next work | [details/PLAN.md](details/PLAN.md) |

![The RS Re-ARMed installer on Linux](../images/linux-installer.png)

## How it differs from Proton

Proton, Valve's compatibility tool built on Wine and DXVK, runs the Windows version of Rocksmith 2014 on Linux: Wine
provides the Windows functions the game calls. This edition takes another route: it runs the **Mac version**, which is
already much closer to Linux. Where each game's calls go (black: the games; outlined in red: RS Re-ARMed's; grey:
Linux, Wine and DXVK):

```mermaid
---
config:
  look: classic
---
flowchart TB
  subgraph ed["This edition"]
    mac["The Mac game<br>64-bit x86-64"]
    layer["RS Re-ARMed's Darwin layer and libraries<br>where macOS differs: files, threads,<br>picture, sound, Steam"]
  end
  subgraph px["Proton"]
    win["The Windows game<br>32-bit x86"]
    dx["DXVK<br>Direct3D 9 to Vulkan"]
    wine["Wine<br>the Windows API and its drivers"]
  end
  linux["Linux<br>its C and C++ libraries,<br>graphics drivers and sound servers"]
  mac -->|"243 of its 681 imports, directly"| linux
  mac --> layer --> linux
  win --> dx --> wine
  win --> wine --> linux
  classDef game fill:#111,stroke:#888,color:#fff
  classDef rs fill:#fff,stroke:#e4002b,stroke-width:2px,color:#111
  classDef sys fill:#e6e6e6,stroke:#b3b3b3,color:#111
  class mac,win game
  class layer rs
  class dx,wine,linux sys
```

- **Many of the game's calls go straight to Linux.** Wine doesn't translate code either, but it has to provide every
  Windows function the Windows game calls. macOS and Linux are both Unix-like: on x86-64 they share the calling
  convention and the sizes of C's types, and the Mac game uses GNU's C++ library, as Linux does. So 243 of the 681
  functions and objects the Mac game imports, its maths, string, memory and C++ library calls among them, are bound
  straight to Linux's own libraries. RS Re-ARMed's Darwin layer handles what macOS does differently, such as its file
  flags, error numbers and thread locks, and stands in for its services, such as Core Audio.
- **64-bit, like the system around it.** The Mac game is a 64-bit x86-64 program, so it runs in one 64-bit process
  with Linux's own libraries and calls them directly. The Windows game is a 32-bit program: Wine runs it with 32-bit
  builds of its Linux-side libraries or, in its newer WoW64 mode, by converting each call that crosses to the 64-bit
  side, and what the game loads, such as an ASIO driver for low delay, needs a 32-bit build too.
- **The picture and the sound.** The Mac game draws with OpenGL, which Linux's graphics drivers provide, through the
  Mac edition's renderer; under Proton, DXVK translates the Windows game's Direct3D 9 to Vulkan. The Mac game's Core
  Audio calls become PipeWire, PulseAudio or JACK streams, or go to the sound card through ALSA. For low delay, the
  Windows game's sound goes around Wine's audio drivers, through RS_ASIO and an ASIO driver such as PipeASIO, which
  players set up by hand. Measured on one PC, with both games set for low delay, from the string to the game's sound:
  this edition 21.4 ms and the Windows game under GE-Proton 11 (with RS_ASIO and PipeASIO) 27.1 ms at 128 frames, 17.9
  and 20.5 ms at 64 ([PERFORMANCE.md](PERFORMANCE.md#audio-latency): which PC, and how). The picture's cost hasn't
  been compared.
- **One code base with the Mac edition.** The Mac edition's built-in fixes are built here from the same source, and
  its hook points and mod interface keep their names and meaning, so a fix for the Mac game reaches Linux too.
- **Set up by its installer.** The installer sets the game up with custom songs working, with no other tool to add;
  the low-delay options are switches in its window.

Where the two differ for a player:

| | This edition | The Windows game under Proton |
|---|---|---|
| Learn & Play | built on your PC from the Windows game (not released) | runs |
| Custom songs | the Mac versions (`*_m.psarc`) | the PC versions (`*_p.psarc`) |
| Your progress | a copy of your Steam saves, made at the first start; not copied back | Steam's own saves |
| Disk space | Steam's download of the Mac game (6.4 GB and your DLC), and RS Re-ARMed's copy of it (none extra on btrfs or XFS, with Steam's folder on the same file system) | the Windows game, as Steam installs it |

## For developers

| Page | What it has |
|---|---|
| [DESIGN.md](DESIGN.md) | how the port works: the game image, the loader and the patches, the Darwin layer, the window, the renderer, audio, Steam, mods and the network guard, the installer |
| [TESTING.md](TESTING.md) | the tests, game runs, diagnostics, offline checks and release checks |
| [LOG.md](LOG.md) | what was done and when: the steps that brought the game up (X0 to X5), then a dated log |
| [ARM64.md](ARM64.md) | what the arm64 Linux port needs and where it stands, the game translated as on the Mac |
| [CAPTURE.md](CAPTURE.md) | why the Linux edition needs no capture |

The code: [linux/README.md](../../linux/README.md). The renderer is the Mac port's ([METAL.md](../mac/METAL.md) has
its OpenGL path), and the shared recompiler is in [docs/recompiler](../recompiler/README.md). The Mac and
Windows ports, for side-by-side reading: [docs/mac](../mac/README.md), [docs/windows](../windows/README.md). Their
pages have the same headings where the topics match; each of their INSTALL, PERFORMANCE and PLAN holds in one file what
this edition splits into a short page and one in `details/`.
What each edition supports: [Mac, Windows and Linux compared](../../README.md#mac-windows-and-linux-compared). How the
Mac game and Learn & Play differ: [EDITIONS.md](../EDITIONS.md).
