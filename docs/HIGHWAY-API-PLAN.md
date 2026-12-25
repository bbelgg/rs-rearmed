# Plan: mods control the note highway and arrangements

Written 2026-12-25. It extends the mod interface of the `mod-api` branch (level 2, for 1.25.0). What came of it is in
[section 9](#9-what-was-built); sections 1 to 8 are the plan as it was made.

**Goal.** A mod can read and change everything about a highway and what is played on it, with one source for both games.
**Proof.** Three and four players runs as a mod that uses only the public headers, with the built-in version out of
the app.

How sure each fact is:

- **Read**: seen in the game's code or in ours.
- **Inferred**: follows from what was read. Needs a game run.
- **Open**: not found yet.

## 1. What we learned

### The highway is simpler than expected

Notes, chords and beat lines share one list of live objects, one speed value and one function that places them. So a
small set of hook points covers most of the highway. The Mac's functions, and Learn & Play's:

| What | Mac | Learn & Play | How sure |
|---|---|---|---|
| Notes appear (the loop, each frame) | `0x10043d4d0` | `0x13665f0` | Read |
| Make a single note / a chord | `0x1007d9af0` / `0x1007d9b90` | `0xf8aff0` / `0xf8b070` | Read. Answering 0 is safe on the Mac: the game does it itself, and asks again next frame |
| Notes go | `0x10043e070` | `0x1366c20` | Read |
| Place every live object, each frame | `0x1004386e0` | `0x1362d10` | Read |
| Time to a place on the highway | `0x1001b2620` | `0x1033990` | Read: a straight line, length 480 |
| Seconds of highway shown (EffectiveDelay) | `0x1002ba1c0` | `0xfa01f0` | Read. It sets both speed and how early notes appear |
| Is this note being played? | `0x100438b00` | `0x1363010` | Read: slot 19 of the same class table in both |
| A note is judged | `note_judged` | `note_judged` | A hook point today |
| Timing windows (4 values) | `0x1002b9b50`…`9d90` | `0xf9fd80`…`fed0` | Read. The numbers are in the game's settings |
| The hand position's lane light | `0x1001b3000` | Open | Read |
| Beat lines | `0x10043dcd0` | `0x13669c0` | Read |
| Dynamic difficulty | `0x1004265f0` | `0x1334610` | Read; medium confidence for Learn & Play |
| Force a level (the game's own code) | `0x100690ad0` | Open | Read; what the game uses it for is inferred |
| The chart is loaded | `0x1001eb6a0` | `0x10d9f80` | Read. The whole layout in memory is known on the Mac |

The game keeps the song, levels, live notes, camera and guitar once per player. Two things are shared by all players:
the seconds of highway (its cache ignores which player asks) and a global scale.

### Three and four players is close to being a mod

Its files are written as a mod is, and every game function they use can be found by name. What a mod lacks:

1. **Names.** Hook points, edits and mid points are fixed when the game is translated. A mod can't bring its own.
2. **Files made before the start.** The sound banks and the scene archive (`game_split.psarc`) can't be edited through
   `rc_asset_edit`.
3. **Players and highways as things to ask about.** No call gives a player's chart, screen area or camera.
4. **Services.** Menu pages, inputs and profile saving have no public calls.
5. **Smaller switches.** `four_players` is one group: profiles, tones, lights and more, all or nothing.
6. **Taking over.** A mod can't cleanly replace a built-in feature.

### Limits in the way

| Limit | Now | Needed |
|---|---|---|
| Hook points | 256 places, 198 taken; the build refuses more | 512, in `rc_hook.c`, `gen_image.py` and `gen_image_pe.py` |
| Order of mid point hooks | The order they were added | `rc_mid_add_order`, as hook points have |
| Strings in `rc_note` | 6 | 8 |
| Players | 4, as numbers in the edits | Stays 4 |

## 2. Rules for the design

- **Say what, not where.** A mod asks for "player 2's highway" or "this note". Addresses, struct offsets and the
  differences between the games stay in the app.
- **The app hooks once.** It owns each hook point and calls the mods in order. Nothing is hooked until a mod asks.
- **Handles, not pointers.** A live note is a number that goes stale safely.
- **Structs can grow.** Each has a size field, or is read through a call that takes one.
- **Changes from several mods add up.** Offsets add, scales multiply. Where only one can win (a level, a judgement),
  the first that answers wins and the log names both.
- **An altered song isn't saved.** When a mod changes levels, windows, judging or the chart, the app marks the song.
  Its scores and difficulty are then kept out of the profile unless the player allows it.
- **Undone on its own.** What a mod changed for a song ends with the song.
- **The low-level names stay.** `seven_*` and the rest keep working for released mods. The new API adds names.
- **It says what it can do.** `rc_can("notes.place")` answers for this game and platform.

## 3. The interface

New headers, all included by `rc_mod.h`. The names are proposals.

### `rc_player.h`: who is playing

- How many play, and for each: path, instrument, strings, tuning, capo, left-handed, input, profile name.
- Their arrangement (id, name, path), level, hits, misses, streak and accuracy.
- Events: a player joins, leaves, or changes arrangement.

### `rc_chart.h`: the chart, read and written

- **Read, per player:** all levels, phrases, phrase iterations, sections, beats, anchors, hand shapes, chords, bends,
  slides, techniques, tones, events and lyrics.
- **Write:** `rc_chart_edit(fn, user)` runs while an arrangement loads. The mod gets plain arrays it can change, add to
  and remove from. The app checks the result, rebuilds counts and links, and gives it to the game.
- Helpers: keep one level, transpose, drop chords, mirror strings, shift time, cut to a range.

```c
static int no_chords(rc_chart *c, void *user) {      // chords become their lowest note
  for (int i = 0; i < c->nnotes; i++) if (c->notes[i].chord >= 0) rc_chart_lowest(c, i);
  return 1;                                          // changed
}
```

### `rc_notes.h`: live notes

- **Before one appears** (`rc_note_on_spawn`): keep it, leave it out, or give another in its place.
- **While it is there** (`rc_note_on_place`, each frame): offset, scale, turn, colour, opacity, hidden. It gets the
  note, the player and how far along the highway it is.
- **Judging** (`rc_note_on_judge`): hit, miss, or let the game decide. This is what autoplay, another detector, a MIDI
  instrument or a remote player needs.
- **Windows:** early and late limits for notes and chords, for all or for one note.
- **List:** every live note of a player, with its state.

"Hidden" and "left out" differ. A hidden note is still judged. One left out is not, but the song's totals still count
it (inferred). To change the totals, edit the chart.

### `rc_highway.h`: the highway

- **Speed and length:** seconds shown and length, each per player, at any time.
- **Shape:** a function from time, string and fret to a place, which bends, tilts or waves the highway.
- **Camera:** position, turn, zoom and fret range, per player, as a change to the game's own or in its place.
- **Screen area:** where each highway is, and what is cut off.
- **Parts on and off:** strings, frets, inlays, headstock, lane light, beat lines, fret numbers, chord boxes and names,
  finger marks, next-note marks, hit effects, phrase bar, lyrics, the room.
- **Colours:** strings, notes, sustains, lanes and fret numbers, per player.
- **To the screen:** `rc_highway_project(player, time, string, fret, &x, &y)`, so an overlay can follow a note.

### `rc_play.h`: how the song is played

- The level: follow the game, a fixed level, a percentage, or one per phrase. Mastery on or off.
- Speed of the song, a loop between two times, grey time, and tones by time.

### `rc_arrangement.h`: which arrangement

- List a song's arrangements, and choose one for a player, before a song or as it restarts.
- Offer a **virtual** arrangement: an existing one with an edit, under a name of its own in the song's page.
- Later: a wholly new arrangement from a mod's own chart.

### `rs_render.h` version 2: a mod's own drawing in the highway

- Coloured and textured quads and lines at a time, string and fret, in front of or behind the notes, in every highway.
- Named palettes, so a mod needs no texture hashes. On Metal and on OpenGL.

### For more players and other large mods

| Header | What it gives |
|---|---|
| `rc_view.h` | An extra highway: group, view, camera and screen area. Up to 4 |
| `rc_part.h` | An extra player in a song: song game, guitar, tones, detector, in step with the others |
| `rc_input.h` | Inputs by name, bound to a player, with level and calibration |
| `rc_profile.h` | A profile for a player, read and saved by the app with its own safety rules |
| `rc_page.h` | Rows, lists filled as the game runs, meters and buttons in the game's menus, and shown-twice pages |
| `rc_asset.h`, more | Edits in any archive, `audio.psarc` and scenes too; JSON, sound bank and movie helpers in C |
| `rc_feature.h` | `rc_feature_replace("players")`: a mod stands in for a built-in feature, which then doesn't start |

## 4. The work, in order

Each phase ends with something a mod can use, in both games, with tests, docs and a sample mod.

### Phase 0: before 1.25.0 ships

`rc_chart_get` and `rc_note` can't change once mods are built with them. While `mod-api` is unreleased:

- Give `rc_note` eight strings and room to grow, or pass its size in `rc_chart_get`.
- Give `rc_chart_get` a player.
- The later phases go on `mod-api` too, and stay level 2, as no release has that level yet. The branch can still be
  merged and released after any phase, as each one ends with something that works.

### Phase 1: names and proof

1. Raise the hook point limit. Add `rc_mid_add_order`.
2. Name the functions of section 1, and the structs (song game, live note, level table, song, level, anchor, note), in
   both games' tables. Learn & Play's offsets differ and need reading. Several of its functions take arguments in
   registers, which the tables can already say.
3. Write one probe mod and run the experiments below. **Nothing after this phase is promised until they pass.**

| Experiment | Passes when | If it fails |
|---|---|---|
| Leave out every other note | They never show, and the song ends normally | Hide them, or edit the chart |
| Two players, two speeds | Each highway keeps its own | Change length only |
| Change speed during a song | Notes move smoothly and none is judged twice | Change it between phrases |
| Bend the placing function | Notes, sustains and beat lines follow | Move each object after it is placed |
| Force level 0 and the highest | The notes change, and the profile doesn't | Edit the chart to one level |
| Judge every note a hit, by hook | Counts and streak agree with the game's | The game's own always-hit switch |
| Give the loader a longer chart | It loads, plays and unloads, ten times over | Grow the lists in the game's memory |
| Colour one note | Only that note changes | Colour by string and player |

### Phase 2: reading

`rc_player.h`, the reading half of `rc_chart.h`, the list of live notes, and `rc_highway_project`.
Small risk, and useful at once: overlay text can sit beside the right highway with three or four players.
*Sample: names of coming notes beside them.*

### Phase 3: the highway

Speed, length, shape, camera, parts, colours. This replaces the workarounds in rearmed-mods: guessing the camera,
writing colour tables each frame, texture hashes, and searching memory for objects to hide.
*Samples: a waving highway; a speed per player.*

### Phase 4: notes and play

Spawning, placing, judging, windows, levels, loops, and the altered-song rule.
*Samples: notes that fade before they arrive; autoplay with a ghost.*

### Phase 5: charts and arrangements

- **How a changed chart gets in.** The app writes it in the game's own file format and gives it to the game's loader in
  place of the original, before anything is parsed (`seven_native_sng`). The game then allocates and derives everything
  itself. The original goes back once parsing is done (`seven_xb1`).
- Seven-String Guitar rewrites charts at the same point and puts data of its own after them. The app's turn has to come
  after it, and keep that data.
- **To find out first:** whether two players on one arrangement share a loaded chart, and how to tell whose is loading.
- Virtual arrangements, then a study of wholly new ones.

*Samples: chords to single notes; a "Lead, easy" arrangement.*

### Phase 6: a mod's own drawing

`rs_render.h` version 2. Needs a study of where in the frame to draw, so that depth and split screen are right.
*Sample: a hit-timing trail.*

### Phase 7: more players

1. Split `four_players` into groups that are each safe alone: profiles, detection, tones, views, guitars. The old name
   stays and turns on all.
2. `rc_view.h`, then `rc_part.h`, from the players' code.
3. Inputs, profiles and pages as services of the app.
4. The asset work: archives, sound banks, scenes. Files are made when the mods have loaded, before the game's first
   open, and kept until something they came from changes.
5. `rc_feature.h`.

*Sample: a second highway for the same player, with another arrangement.*

### Phase 8: three and four players as a mod

Build it as a library in this repository first, with only the public headers on its include path, and ship it with the
app. The compiler then proves the interface is enough. Moving it to a repository of its own is a later choice.

| Its part | Uses |
|---|---|
| Song games, waits (`players_song.c`) | `rc_part.h` |
| Views, layout, camera (`_view`, `_camera`, `_scene`) | `rc_view.h`, `rc_highway.h`, `rc_asset.h` |
| Guitars, colours, phrase bar, text | `rc_part.h`, `rc_highway.h` |
| Tones, sound banks | `rc_part.h`, `rc_asset.h` |
| Inputs, profiles, sign-in, saved choices | `rc_input.h`, `rc_profile.h`, `rc_mod_dir` |
| Tuner, results, mixer, pause, options, Nonstop Play | `rc_page.h` |
| Arrangement choice | `rc_arrangement.h` |

It passes when the existing four-player runs (four, three, two and alone; song, pause, restart, results, Nonstop Play)
give the same result as the built-in version. Two things have to keep working for released mods:
`rs_players_colour_for` with `rs_players_guitar_for`, and the value of `RS_MODS_PLAYERS`.

## 5. Tests

- **Without the game:** a made-up song game for each header; a chart read, written and read again must be the same;
  every struct's size held by a test.
- **Tables:** each new name is in both games or has a reason why not. Linux gets a line in `patch-sites.tsv` for each.
- **Game runs:** one short run per phase in each game, to the highway, with rearmed-mods, RS Companion and songbridge
  loaded. Phases 4, 5 and 8 also need pause, restart, leaving and the song's end.
- **Speed:** `RS_MODS_TIME=1` with four highways. Placing runs for each part of each note, each frame, so it is the call
  to measure.
- **Linux:** needs a run on Linux itself. The interface there has been built, never run.
- **iPhone and iPad:** no mods, so players 3 and 4 stay off as now. The builds must still pass.

## 6. Risks

| Risk | What we do |
|---|---|
| Learn & Play has copies of some functions in place (fret positions: about 15) | Use the shared placing function; mid points where there is no other way |
| A forced level or edited chart reaches the profile | The altered-song rule comes before the calls that need it |
| A mod slows the frame or the sound thread | Mods are never called on the sound thread; slow ones are named in the log |
| Two mods change the same thing | The rules in section 2, and a log line |
| Moving players out breaks what works | It stays built in until the library passes the same runs |
| The interface grows too large to keep | A header is marked *trial* until a real mod uses it, and may change until then |

## 7. Still open

- What fades the highway's far end, and its floor. Lengthening it may show an edge.
- Where the level shown is normally written. Two of the places are known.
- Learn & Play's forced level and lane light.
- Which song modes use the three other versions of the frame's update.
- How the song's page builds its list, for new arrangements.
- Which songs a mod may alter in Score Attack, if any.

## 8. For the maintainer to decide

1. **Phase 0's change to `rc_note` and `rc_chart_get`** before 1.25.0. Recommended: yes. It is small now and a break
later.
2. **Altered songs aren't saved** by default. Recommended: yes, with a setting.
3. **Where the players' mod lives.** Recommended: in this repository, shipped with the app and on by default.
4. **How far to go.** Phases 0 to 5 give mods the highway and arrangements. Phases 7 and 8 are the larger half, and
   their gain is mostly a cleaner app.

## 9. What was built

All of it is on `mod-api`, level 2, for 1.25.0 (not released). [docs/MODS.md](MODS.md) says how a mod uses it, and
each header has the whole of its own part. `tools/mods/samples` has six sample mods.

| Phase | What came of it |
|---|---|
| 0 | `rc_note` has eight strings and room to grow; `rc_chart_get` takes a player |
| 1 | 32 hooks at a point, mid points with an order, and the names of both games |
| 2 | `rc_player.h`, the reading half of `rc_chart.h`, `rc_notes_live`, `rc_highway_project` |
| 3 | `rc_highway.h`: speed, length, shape, camera and its place in the window, parts, colours |
| 4 | `rc_notes.h` and `rc_play.h`: what appears, how it looks, the timing windows, what is a hit, levels, loops, song speed |
| 5 | `rc_chart_on_load` and its edits; `rc_arrangement.h` with variants |
| 6 | `rs_render.h` version 2: lines, triangles and pictures in a player's scene |
| 7 | `rc_input.h`, `rc_profile.h`, `rc_feature.h`, and `rc_asset_edit` for any archive of the game's but `dlc/` |
| 8 | `tools/mods/players`: players 3 and 4 as a library, built from the same code as the built-in ones |

### Not built, and why

- **`rc_view.h`, `rc_part.h`, `rc_page.h`**, and four_players split into groups. The library of phase 8 needs all of
  the group and runs on the public runtime without them. They would be an interface with no user.
- **Variants on the game's own song page.** The page's list is made from the game's database of songs. A mod shows its
  variants itself.
- **A chart for each of two players on one arrangement.** The game loads one and both read it.
- **The far end's fade.** It isn't scaled with a longer highway. At 1.6 times the length no edge was seen.

### What the game runs changed

- With one player the game never says which camera is the highway's. It is read from the scene's pipeline.
- A note's own copy of its place is not kept up in a song. The place comes from its node in the scene, and so do size
  and fade, which did nothing before.
- A note that the game doesn't fade itself has no mark of how it can be faded, so both ways are used.
- A locked arrangement can be chosen, but the game refuses it at PLAY.
- The game goes on placing the highway after a song's end, and saves after that. The mark of an altered song was gone by
  then and Learn & Play saved the song. The mark now stays until the next song.
- A chord's box has a size of its own. A look's `scale` is times that size.
- `rc_highway_spot`, and a highway's `length`, worked only in a mod that also asked for the places. Asking for the highway
  is now enough. An open string has no place of its own, so fret 0 gets -1.
