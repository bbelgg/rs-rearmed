# Performance of the Mac port

On an M2 MacBook Air, a song plays at the display's full frame rate on under half of one CPU core. That is about a
sixth less than the original game under Rosetta.

Most figures come from that Mac, with 16 GB of memory, on its own 60 Hz Retina screen or a 75 Hz external display.
The render scale figures come from an M1 MacBook Air. Another Mac gives other figures. Every measurement, the Mac it
was taken on and how it was made are on [the full performance page](details/PERFORMANCE.md).

## Summary

A song, full screen on the M2's own screen, with the picture at the installer's defaults (MetalFX upscaling, 4x
anti-aliasing, 16x texture filtering), the game's High quality and mods loaded:

| | Mac edition |
|---|---|
| Frame rate | 60 fps, the display's rate. 75 fps on a 75 Hz display. |
| CPU | 44-46% of one core |
| Memory | 1.3 GB |
| GPU | a little over half busy |
| Against the original game under Rosetta | about a sixth less CPU, with a sharper picture and a smaller audio buffer |
| Against Learn & Play on the same Mac | Learn & Play takes 52-54% of a core and 1.4 GB |

More: [Summary](details/PERFORMANCE.md#summary).

## Audio latency

The delay you hear runs from plucking a string to the game's sound. What you can set for less delay:

| What you set | Effect |
|---|---|
| Audio engine setting 1, in the game's Audio settings | 22.9 ms, against 38 ms at the game's default of 4 |
| Headphones or an audio interface, not the Mac's speakers | the speakers add about 20 ms |
| **Lower guitar latency**, in Settings and switches | about 3 ms less, measured on Linux; not measured on a Mac. Leave it off if you set **Output device buffer** to 32. |

How to set them: [Audio latency](details/INSTALL.md#audio-latency). How it was measured:
[Audio latency](details/PERFORMANCE.md#audio-latency).

## Renderer

Metal, the default, takes about 5% less CPU a frame than OpenGL. The picture settings cost GPU time, not CPU time:

| Setting | Cost |
|---|---|
| MetalFX upscaling, on a Retina screen | about a quarter of the GPU's work. Off: a softer picture, and about half the GPU's power (3.4 W instead of 6.1 W on an M1), for less heat and longer battery. |
| Render scale at 50% | saves less than turning upscaling off: 5.6 W instead of 6.1 W on the M1 |
| 4x anti-aliasing | about 4% of the GPU's work |
| Multithreaded GL engine (OpenGL only) | a 4% shorter frame thread, but 2% more CPU in all |

On a non-Retina external display the settings make little difference. The highest quality took about 0.2 W more GPU
power and 0.2 W more CPU power than the lowest. More: [Renderer](details/PERFORMANCE.md#renderer) and
[Measured runs](details/PERFORMANCE.md#measured-runs).

## CPU and memory

Measured side by side on 2026-11-10, with the same Mac and song, the original game under Rosetta took 51% of a core
and 0.93 GB. This edition took 42-43% of a core and 1.2 GB. It also drew a sharper picture, ran the audio with half
the buffer and had mods loaded. The Summary's figures are from a later day, when the same Mac measured about two
points higher. Its larger song library accounts for part of the memory
([Against Rosetta](details/PERFORMANCE.md#against-rosetta)).

In a 30-minute run of Nonstop Play, memory, CPU and frame rate stayed level
([A long run](details/PERFORMANCE.md#a-long-run)).

## Start-up and first play

- The title screen is up in 7.4-7.8 s, and takes keys by 12 s.
- A library of 2,326 song archives loads in 5 to 8 s; one of 147 in a third of a second.
- The first play of a song after an install had one 0.6 s pause at Play Song, and none in the song. The second play
  had none.
- Preparing shaders, at the end of an install, takes 4.5 to 6.5 minutes the first time, and seconds after that.

More: [Start-up and first play](details/PERFORMANCE.md#start-up-and-first-play).

## The build: memory and time

A first install took 12 minutes on the M2, plus 4.5 to 6.5 minutes for preparing shaders. The build's memory use
hasn't been measured. More: [The build: memory and time](details/PERFORMANCE.md#the-build-memory-and-time).

## Reproducing

How these were measured, and the scripts to repeat them: [Reproducing](details/PERFORMANCE.md#reproducing).
