# Writing a mod

A mod is a library of native code that RS Re-ARMed loads into the game as it starts. It is written in C, or anything
that builds a library with C calls. One source works in both games, on the Mac and on Linux. To install mods others have
made, see [mods in the installation guide](mac/details/INSTALL.md).

Everything here but hook points, files, drawing and textures is new in 1.25.0.

## Start from the template

[`tools/mod-template`](../tools/mod-template) has a small mod and its build script. The mod shows the song and the
notes hit in a corner of the game. It has a setting and a hotkey.

```sh
tools/mod-template/build.sh --install
```

This builds `my-mod.dylib` on a Mac, or `my-mod.so` on Linux, and copies it to the `mods/` folder of each game you have
installed. Start the game and look for `[rc] mod loaded: my-mod.dylib` in `logs/last-run.log`.

To keep a mod in a folder of its own, copy the template there and set `RS_REARMED` to a checkout of this repository.
A Mac library is for arm64. A Linux one runs on the kind of PC it was built on.

## Which call for what

Include `rc_mod.h`, and the header of each part you use. The headers say how each call behaves.

| To | Use | Header |
|---|---|---|
| Know the menu, the song, its time, and the notes hit and missed | `rc_game_on`, `rc_game_get` | `rc_game.h` |
| Read the notes of the song | `rc_chart_get` | `rc_game.h` |
| Move to another place in the song | `rc_game_seek` | `rc_game.h` |
| Take a hotkey, or press a key | `rc_key_on`, `rc_key_send` | `rc_keys.h` |
| Give the player settings | `rc_setting_add` | `rc_settings.h` |
| Change a file inside the game's archives | `rc_asset_edit` | `rc_asset.h` |
| Give the game a file of your own | `rc_file_provide` | `rc_file.h` |
| Draw text, pictures and rectangles over the game | `rs_overlay_register` | `rs_overlay.h` |
| Replace or hide a texture | `rs_render_match` | `rs_render.h` |
| Keep files of your own | `rc_mod_dir` | `rc_hook.h` |
| Run code around a function of the game | `rc_hook_add_name` | `rc_hook.h` |
| Change something inside a function | `rc_edit_enable`, `rc_mid_add_name` | `rc_mid.h` |

Take the first that does the job. The ones near the top are the same in every edition. A hook point needs more care:
you deal with the game's own arguments and memory ([how hooks work](recompiler/README.md#hook-points)).

A texture that is a file in the game can also be changed with `rc_asset_edit`, by the file's name.

## The rules

- **Ask in the constructor.** It runs before any of the game's code. Hooks, edits, events, keys and settings are all
  asked for there.
- **Say what you need.** `RC_MOD_NEEDS(2, "1.25.0")` stops 1.25.0 and later from loading your mod where a newer release
  is needed, with a line in the log that says so. 1.24.0 and older don't know it. There the log has a load error.
- **Know your thread.** Events, keys and settings come on the game's thread, where you may call the game. The overlay
  draws on another. There, read the state with `rc_game_get`, and don't call the game.
- **Don't wait.** Reading a big file or sleeping in an event stops the game. Use a thread of your own.
- **Stay offline.** The network guard refuses every connection to the internet. On Linux, only unix sockets work.
- **Never write the player's saves or the game's archives.**

## Beside other mods

- Any number of mods can hook the same function. They run in the order of their file names. `rc_hook_add_order` puts
  one earlier or later.
- Two mods can edit the same game file. Each gets what the one before it made.
- When two mods take the same key, or change the same texture, the log names both. The first keeps the key.
- Settings are on one page, MOD SETTINGS. It opens from the game's Adv Display Settings, or with Control+O.

## When something is wrong

Set these in the environment ([how](mac/TESTING.md#diagnostics)). Each line in the log names the mod it is about.

| Switch | What it does |
|---|---|
| `RS_MODS_OFF=NAME,NAME` | Leaves out these mods. Also in the installer's settings |
| `RS_LOAD_MODS=0` | Loads no mods. Also in the settings |
| `RS_MODS_PATH=PATH` | Loads another folder of mods, or one library |
| `RS_MODS_TIME=1` | Logs how long each mod's hooks take in a frame. Also in the settings |
| `RC_HOOK_TRACE=NAME,NAME` | Logs the first calls of these hook points |
| `RS_FILE_LOG=1` | Logs the files a mod gives the game. Also in the settings |

After a crash, the log names each mod that was running at that moment.

## The companion feed

A program beside the game can follow it without a mod: a stream overlay, practice statistics, lights. The player turns
it on with **Companion feed** in the settings (`RS_FEED=1`).

The feed is a unix socket, `feed.sock`, in the game's home:

| Game | On a Mac, in `~/Library/Application Support/RS Re-ARMed/` | On Linux, in `~/.local/share/rs-rearmed/` |
|---|---|---|
| The Mac game | `feed.sock` | `feed.sock` |
| Learn & Play | `learn-play/feed.sock` | `learn-play/feed.sock` |

Only the player's own account can open it. It only tells: what a program sends is ignored. To see it, run
`nc -U feed.sock` in that folder.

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
| `note` | A note or chord was hit or missed | `player`, `hit`, `counted`, `at`, `played`, `chord`, `frets` |
| `notes` | The counts of hits and misses went up | |

All but `hello` also have `menu`, `song` (the song's key), `time` (seconds, -1 without a song), `hits` and `misses` (-1
where the game keeps none). Players and tones are counted from 0. `frets` has six numbers from the lowest string, -1 for
one that isn't played. Skip an event or a field you don't know: later releases may add some.
