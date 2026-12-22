# Which game to build from

On a Mac, RS Re-ARMed builds from either the Mac game or Learn & Play, the edition Steam has for Windows only. If you
own one, build that one. If you own both, this page helps you choose. What each edition supports is in
[the README's comparison](../README.md#mac-windows-and-linux-compared).

On Linux you can set up either game too. An x86-64 PC runs the Mac game as it is, and Learn & Play is built on your PC
(not released: [how](linux/INSTALL.md#learn--play)). An arm64 PC builds both, as a beta
([how](linux/INSTALL.md#arm64-beta)). The comparison below is of the two Mac apps.

## In short

**Build from the Mac game** unless you want Learn & Play's tone effects, or your custom songs are only in PC format.
The Mac game has far more songs and more testing, and uses less CPU and memory.

You can also install both. They are separate apps with separate folders. Each copies your Steam profiles in once and
then keeps its own progress, so progress in one doesn't reach the other.

| | Mac game | Learn & Play |
|---|---|---|
| Songs in the game itself | 70 | 2 |
| Official DLC you own | ✅ | ✅ |
| Custom songs | Mac format (`*_m.psarc`) | PC format (`*_p.psarc`) |
| Lessons, Guitarcade, Session Mode, venues | ✅ | ✅ the same |
| iZotope tone effects | ❌ | ✅ [see below](#tone) |
| Testing | the most | far less |
| CPU in a song at 60 fps | 44-46% of a core | 52-54% of a core ([details](windows/details/PERFORMANCE.md#toward-the-mac-edition)) |
| Memory | about 1.3 GB | about 1.4 GB |
| First install on an M2 | about 20 minutes | about 25 minutes |
| Game download | about 6.4 GB | about 5.5 GB |

Learn & Play draws with Metal only. The Mac game also has OpenGL, as a choice and a fallback. The guitar's delay hasn't
been measured in Learn & Play, and it has no **Lower guitar latency** switch. The same rearmed-mods file works in both.
A few other mods may not work in Learn & Play. The rest is in
[the comparison](../README.md#mac-windows-and-linux-compared).

## Same game, different contents

Learn & Play is the newer package: the files in its main game archive are dated November 2024, the Mac game's
December 2022. But the two are the same generation of the game, on the same version of the Wwise audio engine. Learn &
Play adds no gameplay. The game's flow and menus, the Guitarcade, venues and lessons use the same data in both. The
exceptions are a few lesson files, sound banks and per-platform files such as shaders.

Learn & Play mostly takes things out:

- **Songs.** The Mac game has 70. Learn & Play has two: Brannan Street Blues, which the Mac game doesn't have, and the
  Rocksmith theme. Official DLC you own works in either. Learn & Play can't use the song archives of the Mac game
  itself.
- **What depended on those songs.** 9 of the 127 prizes, which unlock songs, and one mission, to play a song from the
  80s.
- **Lessons.** A few lessons have a plain voice line in place of one with a licensed song in it. One lesson video
  differs.

It adds little: PS4 and Xbox button art, Uplay key tips and a second cut of the credits video.

## Tone

This is the one difference worth choosing for. Learn & Play has four iZotope Trash effects: Multiband Distortion,
Filters, Delay and Dynamics. Its amps and pedals use the first three. The Mac game has none of them, so its gear is
built differently:

| Gear | Learn & Play | Mac game |
|---|---|---|
| 52 of the 63 amps | an extra Trash Multiband Distortion stage | no such stage, and some of the amp's other settings differ |
| 9 delays and echoes | Stereo Delay and Trash Delay | Stereo Delay |
| 5 phasers | Flanger and Trash Filters | Guitar Distortion moved by LFOs |
| The studio pitch rack | Harmonizer | Pitch Shifter |

The other 11 amps, all of them bass amps, use the same effects in both. So do the cabinets, the mod delay and the
studio delay.

**Nobody has compared the two by ear yet.** We only know the tones are built differently. We don't know how much
they differ, or which you would prefer. It is probably not an improvement in the newer build. It looks like a
difference between the Windows and Mac versions of the game, but the full Windows game isn't available here to check.

The Mac edition can't get these effects, and none are planned for it. Their settings exist only in Learn & Play's
files, which this project can't ship. The effects themselves are Learn & Play's 32-bit Windows code.

## Custom songs

Each game reads only its own format. The song files are encrypted per platform, so RS Re-ARMed can't convert them.
Official DLC comes in both. A custom song often exists for one platform only, so check the format of your collection
before choosing.

## How this was compared

From clean Steam downloads of both games (Mac depot 221682, Learn & Play depot 221683): every file in every game
archive, the effects in every sound bank, and the text and effects in both programs.

This would miss a fix inside the game's code that leaves no trace in its text. The two programs were built by
different compilers, so they weren't compared function by function.
