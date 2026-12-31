# Performance of the Linux port

How soon you hear the guitar, what the picture costs the graphics card, and how long the game takes to start. Every
figure, with how it was measured, is in [the measurements in full](details/PERFORMANCE.md). The other editions:
[Mac](../mac/PERFORMANCE.md), [Windows](../windows/PERFORMANCE.md).

The figures come from these machines:

- **The Bazzite PC**, for most of them: an AMD Ryzen 5 PRO 4650GE with its Radeon graphics, 16 GB of RAM and Bazzite
  45, on PipeWire, with a 12-channel USB mixer as its audio interface.
- **A Steam Deck**, through the same mixer.
- **The Linux Mint PC**, for PulseAudio: an Intel Core i7-4790S with its HD Graphics 4600, with the Real Tone cable.
- **An Intel Core i7-4790S** of 2014 with its HD Graphics 4600 and Ubuntu 24.04, for what both games take of the
  processor and of memory, and for their frames.
- **A Raspberry Pi 5**, for its graphics alone: 64-bit Raspberry Pi OS 12, Mesa 24.2.8.

Another PC, interface or sound system will give other figures.

## Summary

| | Result | Conditions |
|---|---|---|
| Guitar to sound | **21.4 ms** | The Bazzite PC, from the string to the game's sound. The mixer on its Pro Audio profile, PipeWire at 128 frames, audio engine setting 1, with **Lower guitar latency** and **Render sound when it is needed** turned on. |
| Against the Mac edition | the same, within 1 ms | The Bazzite PC 23.3 ms, an Apple silicon Mac 22.9 ms, through the same mixer and cable, in an earlier run (2026-11-28). |
| Against the Windows game under Proton | this edition 2.6 to 5.7 ms sooner | The Bazzite PC through the same mixer, both games at audio engine setting 1. This edition 21.4 ms and the Windows game 27.1 ms at 128 frames; 17.9 and 20.5 ms at 64. The Windows game ran under GE-Proton 11 with RS_ASIO and PipeASIO. |
| A Steam Deck | **21.1 ms** | Through the same mixer, with the settings under [A Steam Deck](#a-steam-deck). From the mixer's input to its output, by test clicks, which read about 2 ms more than a guitar does. |
| Start | 5 s to the title | The Bazzite PC, with the intro screens skipped. 17 s without. |
| Picture | 36% of the graphics card | The Bazzite PC's Radeon graphics at 1080p and 60 fps, in the Tone Designer. |
| CPU | Learn & Play **75% of a core**, 165% in 1.24.0. The Mac game **79%**, 83% in 1.24.0 (not released) | In a song at 60 fps, on the Core i7-4790S, a PC of 2014 ([CPU and memory](#cpu-and-memory)). |
| Frame times | 99% of the frames within 18 ms | Both games, in the same runs. |
| Memory | Learn & Play 661 MB, the Mac game 767 MB | In the same runs. |

## Audio latency

![From the string to the game's sound: the Linux edition 17.9 ms and 21.4 ms, the Windows game under Proton 20.5 ms and 27.1 ms](../images/linux-latency.svg)

Part of the delay is the game's own, and no setting takes it away. The game reads the guitar in blocks of 128 frames
(2.7 ms at 48 kHz) and makes its sound in blocks of 256 (5.3 ms). The rest comes from the sound system and the
interface, so it differs from one PC to another.

What you can change, in the installer's **Settings and switches** unless the row says otherwise. Figures are the
Bazzite PC's, through its USB mixer, unless the row says otherwise.

| Setting | Effect |
|---|---|
| **The audio engine setting** (in the game's Audio settings) | Set it to 1, or 2 if the sound crackles. On the Mac, 1 took about 15 ms off the game's default of 4 (22.9 against 38 ms). |
| **Sound system** | PipeWire was the quickest measured. PipeWire's PulseAudio service added 16 ms. With PulseAudio itself, the delay can change from start to start ([Known issues](INSTALL.md#known-issues)). JACK hasn't been measured. |
| **Your interface's Pro Audio profile** (in the desktop's sound settings) | 25.4 ms in each of five starts, against 27.1 to 30.2 ms on the default profile. These are test clicks, which read about 2 ms more than a guitar does. |
| **Lower guitar latency** | 2.7 ms less at 128 frames, on PipeWire. Turn it off if the guitar crackles. |
| **Steady latency for USB audio** | 2.6 ms less on the Bazzite PC, and the same delay at every start. 13 ms less on a Steam Deck (38.5 to 25.5 ms). It also turns on Render sound when it is needed. |
| **Output device buffer** | 64 frames instead of 128 took 3.5 ms off in one run, and nothing in another. It may pop. |
| **Exclusive mode** | The game has the sound card to itself. On the Bazzite PC it was no quicker than PipeWire on Pro Audio. It can help where the sound system adds more delay, as PulseAudio can. |

How to set each one: [Audio latency](details/INSTALL.md#audio-latency). Each measurement in full:
[Audio latency](details/PERFORMANCE.md#audio-latency).

### A Steam Deck

![A Steam Deck from the interface's input to its output: 38.5 ms as SteamOS ships, 29.5 ms with PipeWire's minimum buffer lowered, 25.5 ms with Steady latency for USB audio, 21.1 ms with both](../images/linux-latency-deck.svg)

SteamOS keeps PipeWire's buffer at 256 frames or more. In Settings and switches, turn on **Lower guitar latency**,
**Steady latency for USB audio** and **Lower PipeWire's minimum buffer while playing**, which is on by default on a
Deck (not released). With the first alone the Deck took 38.5 ms, from the interface's input to its output. All three
bring it to 21.1 ms, within a millisecond or two of the Bazzite PC. With the Real Tone cable: from 37.9 ms to 22.2 ms.
[Its settings](details/INSTALL.md#on-a-steam-deck).

## Renderer

The picture is drawn with OpenGL, on Mesa's driver or NVIDIA's. What the render scale costs on the Bazzite PC's
Radeon graphics, at 1920x1080 and 60 fps in the Tone Designer:

| Render scale | Graphics card busy |
|---|---|
| 100% | 36% |
| 150% | 72% |
| 200% | 99% |

Sharpening at High (100%) took about 6 percentage points more on the same graphics.

Anti-aliasing (MSAA) is off by default. Its cost in the Mac game hasn't been measured, so turn it on only if your
graphics card has room. In Learn & Play, 4x took a four-player song on the Linux Mint PC from about 53
frames a second to 36, at 1280x720.
[More](details/PERFORMANCE.md#renderer).

A picture is on the screen about 32 ms after the game has read your keys and its song's clock, in both games (not
released; at 60 Hz through X11, on an Intel Core i7-4790S with its own graphics and Mesa 25.2). In 1.24.0 it was 49 ms
in the Mac game and 65 ms in Learn & Play. With Mesa 26 the driver does as much itself (seen with a test window, not
with the games). Learn & Play's notes now lie against the music as the Mac game's do. If they don't match on your
screen or with your speakers: [The notes and the music](details/INSTALL.md#the-notes-and-the-music).
[More](details/PERFORMANCE.md#the-picture-and-the-music).
HDR (not released) is off by default, and costs nothing then. On the Bazzite PC's Radeon graphics at 1920x1080, the main
menu ran at about 110 frames a second without it, 75 with Auto HDR and 60 with Real glow
([more](details/PERFORMANCE.md#hdr)).

### A Raspberry Pi 5

The graphics chip is the limit, so the resolution decides. Choose 1280x720. What its graphics alone make of one recorded
moment of a song in Learn & Play, without the game's own work:

| Resolution | 1.24.0 | Now (not released) |
|---|---|---|
| 1920x1080 | 17 frames a second | 21 |
| 1280x720 | 30 | 42 |
| 960x540 | 44 | 65 |

A busier moment is slower: 38 at 1280x720. The Mac game's are about the same: 39 at 1280x720.

The gain needs no setting. Most of it is the texture filtering, which is the game's own there by default. **Texture
filtering** in Settings and switches brings the sharper 16x back, for about a fifth of the frame rate. Leave
**Anti-aliasing** off. [More](details/PERFORMANCE.md#a-raspberry-pi-5).

## CPU and memory

In a song at 60 frames a second, on the Core i7-4790S at 3.2 GHz (not released):

| | 1.24.0 | Now |
|---|---|---|
| Learn & Play | 165% of a core, 677 MB | **75%**, 661 MB |
| The Mac game | 83%, 668 MB | **79%**, 767 MB |

Learn & Play takes less than half of what it did, and a little less than the Mac game. Its sound engine and its note
detection use the processor's vector instructions, the game is translated into faster code, and the busiest of its
engine is native. [How it was measured](details/PERFORMANCE.md#measured-runs).

Not measured yet on Linux: a long run of either game, and their use of the processor on arm64. What is known of where
the CPU goes: [Where the CPU goes](details/PERFORMANCE.md#where-the-cpu-goes).

## Start-up and first play

| Step | Time |
|---|---|
| The title screen | 5 s with the intro screens skipped, 17 s without (the Bazzite PC) |
| Loading 1,987 song archives, 1.24.0 | 9 s on a Steam Deck, the main menu at 33 fps meanwhile |
| Loading 1,949 song archives, on the Core i7-4790S | 1.7 s in Learn & Play, 11.1 in 1.24.0; 1.2 s in the Mac game, 6.3 to 7.5 in 1.24.0 (not released) |
| The game's code loaded and started | under 20 ms (the Bazzite PC) |

There are no shaders to prepare before the first play. [More](details/PERFORMANCE.md#start-up-and-first-play).

## Reproducing

```sh
python3 linux/latency_test.py                                  # the game alone, between made-up PipeWire devices
python3 linux/latency_test.py --interface NAME                 # through an interface and a cable back into it
python3 tools/latency/loop_test.py --device NAME               # while you play: from the string to the game's sound
```

Run them from a clone of the repository, with the program built (`make -C linux all gl`). `latency_test.py` runs the
game on a copy of your RS Re-ARMed folder, so nothing of yours changes. `loop_test.py` records the interface while you
play. Every option, and what to check first: [Reproducing](details/PERFORMANCE.md#reproducing).
