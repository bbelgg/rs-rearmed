# Performance of the Windows port (Learn & Play)

Frame rate, CPU, memory, start-up and build time for the Learn & Play edition. Every figure here, with how it was
measured, is in [the measurements in full](details/PERFORMANCE.md). The other editions: [Mac](../mac/PERFORMANCE.md),
[Linux](../linux/PERFORMANCE.md).

All figures come from one Mac: an M2 MacBook Air (16 GB), on its own 60 Hz Retina screen or a 75 Hz 2560x1440
display. Another Mac will give other figures.

## Summary

| | Result | Conditions |
|---|---|---|
| Frame rate | **The display's rate**: 60 fps, or 74.9 on a 75 Hz display | a song, full screen, with the picture options at their defaults and mods loaded |
| CPU | **About 52% of one core** | the same song; the Mac edition takes about 45% |
| Memory | **1.4 GB** | the same song; the Mac edition takes 1.3 GB |
| Start | **About 7 s** to the title | measured on 1.4.0 |
| Build | **About 25 minutes** | the first install, through the installer |

## Audio latency

The delay from the guitar to the game's sound hasn't been measured in this edition. What you can set for less
delay:

| Setting | Effect |
|---|---|
| **The audio engine setting** (in the game's Audio settings) | Set it to 1, then restart the game. Use 2 if the sound crackles. The game's default is 4. |
| **Headphones or a USB audio interface** | The Mac's built-in speakers add about 20 ms. |
| **Output device buffer** (Settings and switches) | A smaller buffer means less delay, but the sound may crackle. 256 frames by default, 128 on an interface that also has inputs. |

This edition has no **Lower guitar latency** switch.

How to set each one: [Audio latency](details/INSTALL.md#audio-latency). The Mac edition's measurements:
[Mac performance](../mac/PERFORMANCE.md#audio-latency).

## Renderer

This edition draws with Metal only, so there is no renderer to choose. What the picture options cost:

| Option | Cost |
|---|---|
| **Full Retina resolution** | About 4 times the graphics work. |
| **Render scale** below 100% | Less graphics work, for a softer picture. |
| **Render scale** above 100% | A cleaner picture, for more graphics work. Not yet tried in this edition. |
| **A window** | Less graphics work. In one run of 1.4.0 on the 75 Hz display, the graphics card was 35% busy in a 1280x720 window and 56-57% full screen. The CPU use stayed the same. |

More: [Renderer](details/PERFORMANCE.md#renderer).

## CPU and memory

In a song, this edition uses 7-8% more of one core than the Mac edition, and 0.11 GB more memory. That is about the
CPU the original Mac game uses under Rosetta, and the picture is better. Where it goes:
[Toward the Mac edition](details/PERFORMANCE.md#toward-the-mac-edition).

## Start-up and first play

Measured on 1.4.0: the title is up in about 7 s, and responds to keys after about 10 s. Quitting takes half a second
at most. Since 1.16.0, 150 song archives are in the lists in about 0.6 s, and a library of 2,250 takes 19 to 20 s.

### Shader preparation

The install's last step, **Preparing shaders**, compiles the game's shaders: 16.5 s the first time, a second after
that. Without it, the first play stutters for about 22 s more than later plays before the song starts. With it, about
1 s more. A shader the install didn't prepare stalls the picture for about a quarter of a second, once. After a macOS
update, prepare them again ([Known issues](INSTALL.md#known-issues)).

Each figure: [Shader preparation](details/PERFORMANCE.md#shader-preparation) and
[Start-up and first play](details/PERFORMANCE.md#start-up-and-first-play).

## The build: memory and time

On the M2, the first install through the installer takes about 25 minutes. Building the game is 19 minutes of it.
The build needs about 2 GB free in its folder and a Mac with 8 GB of memory.
Later installs reuse the translated code and are quicker, unless a new version has to translate the game again. The
release notes say when it does. Each step:
[The build: memory and time](details/PERFORMANCE.md#the-build-memory-and-time).

## Reproducing

To measure it yourself, from a clone: [Reproducing](details/PERFORMANCE.md#reproducing).
