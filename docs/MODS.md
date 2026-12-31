# Writing a mod

A mod is a library of native code that RS Re-ARMed loads into the game as it starts. It is written in C, or any language
that can build a C library. One source works in both games, on the Mac and on Linux.

New in 1.25.0: songs and notes, the highway, charts, hotkeys, settings, edits of files in the archives, drawing text, a
mod's own folder, the order of hooks, `RC_MOD_NEEDS` and the companion feed.

## Start from the template

[`tools/mod-template`](../tools/mod-template) has a small mod and its build script. The mod shows the song's name in the
game's files and the notes hit, in a corner. It has a setting and a hotkey. You need a C compiler: on a Mac, Xcode's
command line tools (`xcode-select --install`).

```sh
tools/mod-template/build.sh --install
```

This builds `my-mod.dylib` on a Mac, or `my-mod.so` on Linux, and copies it to the `mods/` folder of each game you have
installed. `NAME=other-name` in front of the command names it otherwise.

Start the game and look for `[rc] mod loaded: my-mod.dylib` in the log. What your mod writes to `stderr` is there too.
The log is `logs/last-run.log` in the game's home:

| Game | On a Mac | On Linux |
|---|---|---|
| The Mac game | `~/Library/Application Support/RS Re-ARMed/` | `~/.local/share/rs-rearmed/` |
| Learn & Play | `learn-play/` in that folder | `learn-play/` in that folder |

To keep a mod in a folder of its own, copy the template there and set `RS_REARMED` to a checkout of this repository. A
Mac library is for arm64. A Linux one runs on the kind of PC it was built on.

## Which call for what

Always include `rc_mod.h`: Learn & Play loads no library built without it. Add the header of each part you use. The
headers say how each call behaves.

| To | Use | Header |
|---|---|---|
| Know the menu, the song, its time, and the notes hit and missed | `rc_game_on`, `rc_game_get` | `rc_game.h` |
| Read a player's notes in time order | `rc_game_on` with `RC_GAME_CHART`, then `rc_chart_get` in the event | `rc_game.h` |
| Move to another place in the song | `rc_game_seek` | `rc_game.h` |
| Pause, resume, leave or start a song, or bring the window to the front | `rc_game_can_control`, then `rc_game_pause` and the others | `rc_game.h` |
| Know who plays: instrument, tuning, level, hits | `rc_player_follow`, `rc_player_get` | `rc_player.h` |
| Know which note the game hears a player play | `rc_player_heard` | `rc_player.h` |
| Change the highway: speed, length, shape, camera, colours, or hide its parts | `rc_highway_on`, `rc_highway_on_spot`, `rc_highway_on_camera`, `rc_highway_on_colours` | `rc_highway.h` |
| Leave out, change, hide, move or judge notes | `rc_note_on_spawn`, `rc_note_on_look`, `rc_note_on_judge` | `rc_notes.h` |
| Set the difficulty level, the song's speed, or a loop | `rc_play_on_level`, `rc_play_speed`, `rc_play_loop` | `rc_play.h` |
| Read or change a whole arrangement: notes, chords, phrases, tones | `rc_chart_keep` with `rc_chart_of`, `rc_chart_on_load` | `rc_chart.h` |
| Know the inputs, and give a player another | `rc_inputs`, `rc_input_choose` | `rc_input.h` |
| Read or change an option of a player's profile | `rc_profile_number`, `rc_profile_set_number` | `rc_profile.h` |
| Know a song's arrangements, choose one, or offer a variant | `rc_arrangement_on_page`, `rc_arrangement_choose` | `rc_arrangement.h` |
| Take the place of a built-in feature | `rc_feature_replace` | `rc_feature.h` |
| Take a hotkey, or press a key | `rc_key_on`, `rc_key_send` | `rc_keys.h` |
| Press the game's controller buttons, or hear the ones a mod presses | `rc_button_send`, `rc_button_on` | `rc_button.h` |
| Give the player settings | `rc_setting_add` | `rc_settings.h` |
| Change a file in any of the game's archives, but not a song's in `dlc/` | `rc_asset_edit` | `rc_asset.h`, `rc_asset_help.h` |
| Give the game a file of your own | `rc_file_provide` | `rc_file.h` |
| Draw text, pictures and rectangles over the game | `rs_overlay_register` | `rs_overlay.h` |
| Replace or hide a texture | `rs_render_match` | `rs_render.h` |
| Draw on the highway, at places of the game's world | `rs_scene_on_draw` | `rs_render.h` |
| Keep files of your own | `rc_mod_dir` | `rc_hook.h` |
| Run code around a function of the game | `rc_hook_add_name` | `rc_hook.h` |
| Change something inside a function | `rc_edit_enable`, `rc_mid_add_name`, `rc_mid_add_order` | `rc_mid.h` |

Take the first that does the job. The ones near the top are the same in every edition. A hook point needs more care: you
deal with the game's own arguments and memory ([how hooks work](recompiler/README.md#hook-points)). The names of the
hook points, edits and mid points are in [`tools/targets/names`](../tools/targets/names): `hooks.list`, `edits.list` and
`mids.list`.

## The highway and the arrangements

A mod gives a function, and the game's thread calls it: once a frame for a highway, and for each note as it appears,
moves and is judged. This mod makes Player 2's notes come twice as fast, and shows notes only when they are near:

```c
#include "rc_highway.h"
#include "rc_mod.h"
#include "rc_notes.h"

RC_MOD_NEEDS(2, "1.25.0");

static void faster(rc_highway *h, void *user) { if (h->player == 1) h->seconds /= 2; }
static void near(const rc_live *n, rc_look *l, void *user) { l->hide = n->kind != RC_LIVE_BEAT && n->at > 0.3f; }
__attribute__((constructor)) static void init(void) {
  rc_highway_on(faster, NULL);
  rc_note_on_look(near, NULL);
}
```

Save it as `my.c`, and build it with `tools/mod-template/build.sh --install my.c`. There are more in
[the sample mods](../tools/mods/samples/README.md).

- Your function starts from the game's own values each time. Stop changing one, and it is the game's again.
- With two mods, the second gets what the first made.
- An edit of a chart (`rc_chart_on_load`) is made once, as the song loads. Two players on one arrangement share a chart.
- **An altered song isn't saved.** These alter a song: leaving out, changing or judging notes, changing when they can
  be hit, setting the level, slowing the song, looping and editing the chart. Its mastery and scores are then not
  written to the player's profile. If your mod makes a song easier or harder another way, call `rc_play_alter`.

## The game's controller buttons

RS Re-ARMed reads no controller, but the games still know what each button of a console's controller does on each screen.
A mod can press those buttons from its own input: a controller, a foot switch or MIDI.

- Call `rc_button_init` in the constructor, then `rc_button_send(RC_BUTTON_START, 1)` and `(…, 0)` from any thread.
- **Repeat what is held.** The game doesn't. To go on through a list, wait 400 ms, then send the press again about
  every 100 ms.
- **Start only pauses.** To go on with the song by it too, send `RC_BUTTON_BACK` while the pause menu is up. Do it for a
  new press alone (`repeat` is 0), or holding Start pauses the song and goes straight on.
  [`remote.c`](../tools/mods/samples/remote.c) does this.
- **Listen with `rc_button_on`** to take a button, or two held together, that a mod sends. Don't read that mod's controller
  yourself: everything would be pressed twice. `repeat` is 1 when a held button is sent again.
- Buttons don't set off hotkeys. While the MOD SETTINGS page is open, they control it.
- In Learn & Play, once a mod asks for the buttons, the keyboard's F1 to F10 do what L1, L2, R1, R2, Start, View,
  Triangle, Square, L3 and R3 do.

## Pausing and starting a song

Don't press buttons for this. These calls find the way through the game's menus, and press again what the game missed.

```c
rc_game_can_control();   // in the constructor: 0, or -1 when this game or build can't
```

Then, from any thread:

- `rc_game_pause()` and `rc_game_resume()` work in any song.
- `rc_game_leave_song()` goes to the song's page. In Learn a Song only.
- `rc_game_play_song()` works on that page, or right after `rc_game_leave_song()`. The two together start the same song
  again, with its arrangement loaded anew. It presses Select, so it is Play Song unless the player has moved to another entry.
  It can't choose the song, and the tuner comes first. Without a cable the game stops at its TUNE UP! message, and the
  song starts once the player chooses OK there.

They answer 0 when it is on its way, or so already, and -1 when it can't be done from here. `rc_game_on` tells when it has
happened. A new request replaces the last one. Resuming and starting bring the game's window to the front.

A request that isn't done in 30 seconds is dropped, with a line in the log. Requests wait while
the MOD SETTINGS page is open, and the 30 seconds keep running.

[`remote.c`](../tools/mods/samples/remote.c) does each when you write PAUSE, RESUME, LEAVE or PLAY to its pipe.

## The rules

- **Ask in the constructor.** It runs before any of the game's code. Hooks, edits, events, keys and settings are all
  asked for there, and the controller buttons. If you only read the state with `rc_game_get`, call it once there too:
  that starts the following.
- **Say what you need.** Put `RC_MOD_NEEDS(2, "1.25.0")` in your mod: the interface's level (`RC_MOD_API` in
  `rc_hook.h`) and the release that brought it. An older RS Re-ARMed then doesn't load the mod, and its log says which
  release to get. 1.24.0 and before don't know this. There, a mod with newer calls fails with a load error.
- **Know your thread.** Events, keys, settings, and the highway's and the notes' functions come on the game's thread,
  where you may call the game. The overlay and `rs_scene_on_draw` draw on another. There, read the state with
  `rc_game_get`, and don't call the game.
- **Hotkeys rest while the player may be typing.** That is in a text entry and in a song search. A click in a song
  list may have opened the search, so it counts too. Escape or another screen ends it. In Learn & Play, Shift opens the
  search. A hotkey with Shift still works there until the player types.
- **Don't wait.** Reading a big file or sleeping in an event stops the game. Use a thread of your own. That
  thread should wait in `read` or `poll`, not in `fgets` or `fread`, or Learn & Play can't quit.
- **Stay offline.** The network guard refuses every connection to the internet. On Linux, only unix sockets work.
- **Never write the player's saves or the game's archives.**

## Beside other mods

- Mods can hook the same function, up to 32 hooks before it and 32 after. They run in the order of their file names.
  With `rc_hook_add_order`, lower numbers run first.
- A hook that runs before the function can make the call itself, by returning something other than 0. The function and
  the hooks after it then don't run. Do that only when you must.
- Two mods can edit the same game file. Each gets what the one before it made.
- When two mods take the same key, or change the same texture, the log names both. The first to ask keeps the key. The
  last to change the texture wins.
- Settings are on one page, MOD SETTINGS. It opens from the game's Adv Display Settings, or with Control+O.

## When something is wrong

Set these in the environment ([on a Mac](mac/details/INSTALL.md#settings-and-switches), [on
Linux](linux/details/INSTALL.md#settings-and-switches)). RS Re-ARMed's lines about a mod name it. Start your own with
your mod's name.

| Switch | What it does |
|---|---|
| `RS_MODS_OFF=NAME,NAME` | Leaves out these mods. Also in the installer's settings |
| `RS_LOAD_MODS=0` | Loads no mods. Also in the settings |
| `RS_MODS_PATH=PATH` | Loads another folder of mods, or one library |
| `RS_MODS_TIME=1` | Logs how long each mod takes in a frame, every 10 seconds. Also in the settings |
| `RS_MODS_SAVE_ALTERED=1` | Saves an altered song too. For tests, with a profile you can lose |
| `RC_HOOK_TRACE=NAME,NAME` | Logs the first calls of these hook points |
| `RS_FILE_LOG=1` | Logs the files a mod gives the game. Also in the settings |

After a crash, the log names any mod that was part of it. An edit of a file that never runs has no line: check the
file's name.

## The companion feed

A program beside the game can follow it without a mod: a stream overlay, practice statistics, lights. The player turns
it on with **Companion feed** in the settings (`RS_FEED=1`).

The feed is a unix socket, `feed.sock`, in [the game's home](#start-from-the-template).

Only the player's own account can open it. It only tells: what a program sends is ignored. To see it, run `nc -U
feed.sock` in that folder.

Each line is a JSON object. `event` says what it is:

| `event` | When | Fields of its own |
|---|---|---|
| `hello` | First, once | `feed` (the format, 1), `app`, `game` (`mac-x64` or `win-x86`) |
| `state` | Second: how things are now | |
| `menu` | Another menu or screen | |
| `selected` | A song's preview plays in a list | |
| `start`, `pause`, `resume` | The song's sound starts, pauses, goes on | |
| `end` | The song is over, was left or started over | `finished`: true if it played to its end |
| `time` | Ten times a second while a song plays | |
| `tone` | A player's tone changes | `player`, `tone` |
| `note` | A note or chord was hit or missed | `player`, `hit`, `counted`, `at`, `played`, `chord`, `string`, `fret`, `frets` |
| `notes` | The counts of hits and misses went up | |

All but `hello` also have `menu`, `song` (the song's key), `time` (seconds, -1 without a song), `hits` and `misses` (-1
where the game keeps none). Players and tones are counted from 0. `string` is counted from 0, the lowest of the six,
and is -1 for a chord. On a guitar with more, the seventh is 6 and the eighth 7. `frets` has eight numbers, one for
each string from the lowest, -1 for one that isn't played. `at` is the note's time, and `played` when it was hit (for a
miss, the note's time). `counted` is false for a note the game leaves out of its counts. `tone` is the tone's slot.
Skip an event or a field you don't know: later releases may add some.