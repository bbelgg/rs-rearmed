# Linux port

RS Re-ARMed for Linux plays the Mac version of Rocksmith 2014 Remastered on an x86-64 PC or a Steam Deck. It needs no
Wine or Proton. The installer has Steam download the game with your own account. The AppImage contains none of it.
First released in 1.23.0 ([status](PLAN.md#status)).

It can also set up **Learn & Play**, the Windows-only edition (not released: [how](INSTALL.md#learn--play)). On an arm64
PC it sets up either game, as a beta ([arm64](INSTALL.md#arm64-beta)).

## Start here

| To… | Read | Every detail |
|---|---|---|
| install it and play | [INSTALL.md](INSTALL.md): the installer step by step, settings, known issues, troubleshooting | [details/INSTALL.md](details/INSTALL.md) |
| see how it performs | [PERFORMANCE.md](PERFORMANCE.md): guitar delay, the picture, start-up | [details/PERFORMANCE.md](details/PERFORMANCE.md) |
| see where it stands and what's next | [PLAN.md](PLAN.md): status, the PCs it has been tested on, open issues, next work | [details/PLAN.md](details/PLAN.md) |

![The RS Re-ARMed installer on Linux](../images/linux-installer.png)

## How it differs from Proton

Proton, Valve's compatibility tool built on Wine and DXVK, runs the Windows version of Rocksmith 2014 on Linux. This
edition runs the **Mac version** instead, which is much closer to Linux already.

What differs for a player:

| | This edition | The Windows game under Proton |
|---|---|---|
| Learn & Play | built on your PC from the Windows game (not released) | runs |
| Custom songs | the Mac versions (`*_m.psarc`); for Learn & Play, the PC versions | the PC versions (`*_p.psarc`) |
| Your progress | a copy of your Steam saves, made at the first start; not copied back | Steam's own saves |
| arm64 PCs | both games, built on your PC, as a beta (not released) | not compared |
| Disk space | Steam's download of the Mac game (6.4 GB and your DLC), and RS Re-ARMed's copy of it (none extra on btrfs or XFS, with Steam's folder on the same file system) | the Windows game, as Steam installs it |
| Setting up | one installer; custom songs work with no other tool, and the low-delay options are switches in its window | RS_ASIO and an ASIO driver such as PipeASIO, set up by hand for low delay |

The guitar's delay, measured on one PC from the string to the game's sound, with both games set for low delay:

| Buffer | This edition | The Windows game under GE-Proton 11, with RS_ASIO and PipeASIO |
|---|---|---|
| 128 frames | 21.4 ms | 27.1 ms |
| 64 frames | 17.9 ms | 20.5 ms |

Which PC, and how: [PERFORMANCE.md](PERFORMANCE.md#audio-latency). The picture's cost hasn't been compared.

### Why it runs this way

The chart shows where each game's calls go. Black: the games. Outlined in red: RS Re-ARMed's parts. Grey: Linux, Wine
and DXVK.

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

- **Many of the game's calls go straight to Linux.** Wine translates no code either, but it has to provide every Windows
  function the game calls. macOS and Linux are both Unix-like. On x86-64 they call functions the same way and have the
  same sizes of C types. The Mac game uses GNU's C++ library, as Linux does. So 243 of the 681 functions and objects the
  Mac game imports go straight to Linux's own libraries, among them maths, strings, memory and C++. RS Re-ARMed's Darwin
  layer handles what macOS does differently, such as file flags, error numbers and thread locks. It also stands in for
  macOS services such as Core Audio.
- **64-bit, like the system around it.** The Mac game is 64-bit. It runs in one 64-bit process and calls Linux's
  libraries directly. The Windows game is 32-bit. Wine runs it with 32-bit builds of its Linux libraries, or converts
  each call that crosses to the 64-bit side (its newer WoW64 mode). Anything the Windows game loads, such as an ASIO
  driver, needs a 32-bit build too.
- **Picture and sound.** The Mac game draws with OpenGL, which Linux's graphics drivers provide, through the Mac
  edition's renderer. Under Proton, DXVK turns the Windows game's Direct3D 9 into Vulkan. The Mac game's Core Audio
  calls become PipeWire, PulseAudio or JACK streams, or go to the sound card through ALSA. The Windows game's low-delay
  setup goes around Wine's audio drivers.
- **One code base with the Mac edition.** The Mac edition's built-in fixes are built here from the same source. Its
  hook points and mod interface keep their names and meaning. So a fix for the Mac game reaches Linux too.

How the port works, in full: [DESIGN.md](DESIGN.md).

## For developers

| Page | What it has |
|---|---|
| [DESIGN.md](DESIGN.md) | how the port works: the game image, the loader and the patches, the Darwin layer, the window, the renderer, audio, Steam, mods and the network guard, the installer |
| [TESTING.md](TESTING.md) | the tests, game runs, diagnostics, offline checks and release checks |
| [LOG.md](LOG.md) | what was done and when: the steps that brought the game up (X0 to X5), then a dated log |
| [ARM64.md](ARM64.md) | the arm64 Linux port: what it needs, and where Learn & Play and the Mac game stand there |
| [CAPTURE.md](CAPTURE.md) | why the Linux edition needs no capture |

- The code: [linux/README.md](../../linux/README.md).
- The renderer is the Mac port's. [METAL.md](../mac/METAL.md) covers its OpenGL path.
- The shared recompiler: [docs/recompiler](../recompiler/README.md).
- The Mac and Windows ports, with the same headings where the topics match: [docs/mac](../mac/README.md),
  [docs/windows](../windows/README.md).
- What each edition supports: [Mac, Windows and Linux compared](../../README.md#mac-windows-and-linux-compared).
- How the Mac game and Learn & Play differ: [EDITIONS.md](../EDITIONS.md).
