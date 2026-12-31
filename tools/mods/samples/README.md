# Sample mods

One small mod a file, showing how to change the highway and the notes ([the guide](../../../docs/MODS.md)). Run this in
the repository's folder, with the sample's name in both places:

```sh
NAME=wave tools/mod-template/build.sh --install tools/mods/samples/wave.c
```

| File | What it does | Calls |
|---|---|---|
| `wave.c` | The highway sways, and Player 2's notes come twice as fast | `rc_highway_on_spot`, `rc_highway_on` |
| `fading_notes.c` | Notes fade before they arrive | `rc_note_on_look` |
| `note_names.c` | The names of the coming notes beside them | `rc_notes_live`, `rc_highway_project` |
| `autoplay.c` | Player 1's part plays itself | `rc_note_on_judge` |
| `single_notes.c` | Chords become single notes | `rc_chart_on_load` |
| `trail.c` | A line across the highway where each note was hit, green in time and red early or late | `rs_scene_on_draw` |
| `remote.c` | Presses the game's controller buttons named in the pipe `mods-data/remote/buttons`; Start also resumes a paused song. PAUSE, RESUME, LEAVE and PLAY do that with the song | `rc_button_send`, `rc_button_on`, `rc_game_pause` |

A song that `autoplay.c` or `single_notes.c` changed isn't saved to the player's profile. An installed sample stays until
you delete its file from the game's `mods/` folder.
