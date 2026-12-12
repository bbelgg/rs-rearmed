# Performance of the Linux port

How the Linux edition (not released) performs: how soon you hear the guitar, what the picture costs the graphics card,
and how long the game takes to start. Every figure here, with how it was measured, is in
[the measurements in full](details/PERFORMANCE.md). The other editions: [Mac](../mac/PERFORMANCE.md),
[Windows](../windows/PERFORMANCE.md).

## Summary

| | Result | Conditions |
|---|---|---|
| Guitar to sound | **21.4 ms** | from the string to the game's sound: audio engine setting 1, a USB interface on its Pro Audio profile, PipeWire at 128 frames, Lower guitar latency and Render sound when it is needed on; 17.9 ms at 64 frames |
| Against the Mac edition | the same, within 1 ms | 23.3 ms to the Mac's 22.9 in an earlier run (2026-11-28), through the same interface and cable |
| Against the Windows game under Proton | 2.6 to 5.7 ms sooner | 21.4 ms to its 27.1 at 128 frames, 17.9 to 20.5 at 64; the Windows game under GE-Proton 11 with RS_ASIO and PipeASIO, at the same audio engine setting |
| A Steam Deck | **21.1 ms** | from the interface's input to its output (clicks, about 2 ms more than plucks), with Lower guitar latency, Steady latency for USB audio and Lower PipeWire's minimum buffer while playing; 38.5 ms with only Lower guitar latency on |
| Start | 5 s to the title | with the intro screens skipped; 17 s without |
| Picture | 36% of the graphics card | a Ryzen 5 PRO 4650GE's Radeon graphics at 1080p and 60 fps |
| CPU, frame times, memory | not measured yet | [Not measured yet](#not-measured-yet) |

## Audio latency

![From the string to the game's sound: the Linux edition 17.9 ms and 21.4 ms, the Windows game under Proton 20.5 ms and 27.1 ms](../images/linux-latency.svg)

About half the delay is the game's own: it reads the guitar in blocks of 128 frames (2.7 ms at 48 kHz) and makes its
sound in blocks of 256 (5.3 ms); the rest is the sound system's and the interface's. What you can change, in the
installer's **Settings and switches** unless a row says otherwise:

| Setting | Effect |
|---|---|
| **The audio engine setting** (in the game's Audio settings) | Set it to 1, or 2 if the sound crackles. At the game's default, 4, the Mac edition measured 38 ms where it measured 22.9 at 1. |
| **Sound system** | PipeWire is the quickest. Through PipeWire's PulseAudio service the game took 16 ms more. PulseAudio itself works, but its delay can differ each time the game starts ([Known issues](INSTALL.md#known-issues)). JACK hasn't been measured. |
| **Your interface's Pro Audio profile** (in the desktop's sound settings) | 25.4 ms in each of five starts of the game, by clicks sent round a cable (which read about 2 ms more than plucks); 27.1 to 30.2 ms on the default profile. |
| **Lower guitar latency** | 2.7 ms less at 128 frames, on PipeWire or JACK: no spare block of guitar input is kept. Turn it off if the guitar crackles. |
| **Steady latency for USB audio** | With Render sound when it is needed, which it turns on: 2.6 ms less on a PC, and the same delay each time the game starts; 13 ms less on a Steam Deck (38.5 to 25.5 ms). |
| **Output device buffer** | 64 frames took 3.5 ms off 128 in one run, and nothing in another; it may pop. |
| **Exclusive mode** | The game has the sound card to itself. On a PC it is no quicker than PipeWire on Pro Audio; it helps where the system adds more delay, as PulseAudio does. |

How to set each one: [Audio latency](details/INSTALL.md#audio-latency). Each measurement in full:
[Audio latency](details/PERFORMANCE.md#audio-latency).

### A Steam Deck

![A Steam Deck from the interface's input to its output: 38.5 ms as SteamOS ships, 29.5 ms with PipeWire's minimum buffer lowered, 25.5 ms with Steady latency for USB audio, 21.1 ms with both](../images/linux-latency-deck.svg)

SteamOS keeps PipeWire's buffer at 256 frames or more. Turn on **Steady latency for USB audio** and **Lower PipeWire's
minimum buffer while playing** in Settings and switches: together they take the Deck from 38.5 ms to 21.1, within a
millisecond or two of a PC. With the Real Tone cable, from 37.9 ms to 22.2.
[Its settings](details/INSTALL.md#on-a-steam-deck).

## Renderer

The picture is drawn with OpenGL, on Mesa's driver or NVIDIA's. What the render scale costs, on a Ryzen 5 PRO
4650GE's Radeon graphics at 1920x1080 and 60 fps, in the Tone Designer:

| Render scale | Graphics card busy |
|---|---|
| 100% | 36% |
| 150% | 72% |
| 200% | 99% |

Sharpening at High (100%) takes about 6 percentage points more. MSAA is off by default on Linux, where the Mac's
default is 4x: a PC's built-in graphics pays more for it than an Apple GPU does. Its cost here hasn't been measured.
[More](details/PERFORMANCE.md#renderer).

## Start-up and first play

| Step | Time |
|---|---|
| The title screen | 5 s with the intro screens skipped, 17 s without |
| Loading 1,987 song archives | 9 s on a Steam Deck, the main menu at 33 fps meanwhile |
| The game's code loaded and started | under 20 ms |

[More](details/PERFORMANCE.md#start-up-and-first-play).

## Not measured yet

CPU use by thread, frame times, memory use and a long run have not been measured on Linux yet. The other editions
measure them with `tools/perf`, which reads macOS's process tables and doesn't run on Linux yet. What is known of
where the CPU goes: [Where the CPU goes](details/PERFORMANCE.md#where-the-cpu-goes).

## Reproducing

```sh
python3 linux/latency_test.py                                  # the game alone, between made-up PipeWire devices
python3 linux/latency_test.py --interface NAME                 # through an interface and a cable back into it
python3 tools/latency/loop_test.py --device NAME               # while you play: from the string to the game's sound
```

Run them from a clone of the repository with the program built (`make -C linux all gl`). `latency_test.py` runs the
game on a copy of your RS Re-ARMed folder, so nothing of yours is changed; `loop_test.py` records the interface while
you play. Every option and what to check first: [Reproducing](details/PERFORMANCE.md#reproducing).
