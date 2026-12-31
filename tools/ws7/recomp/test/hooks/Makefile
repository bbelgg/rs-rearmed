# Hook points and the mods folder, without a game: the same mod dylib in a 64-bit (Mac) and a 32-bit
# (Learn & Play) runtime.
#   make test OUT=DIR    test_hooks64, test_hooks32 (dispatch and arguments for each convention, what a hook
#                        changes, refusals, names; the cost of a point without hooks), and probe_mod.dylib, the mod
#                        of the game runs (docs/*/TESTING.md); test_files (the files a mod serves, runtime/rc_file.h) and
#                        files_mod.dylib, the mod of its game runs; test_assets64, test_assets32 (the edits
#                        mods make of the files in the game's archives, runtime/rc_asset.h, on archives made by the
#                        test) and test_7z (those archives' reader and writer, runtime/rc_7z.c, on vectors_7z.h, which
#                        make_7z_vectors.py made); sound_list_mod.dylib, the mod of the game runs for the lock on the
#                        menus' sound parameters (RS_MODS_SOUND_LOCK); test_framerate (the arithmetic of the frame rate
#                        fixes, overrides/mods/framerate.h); test_note_timing64, test_note_timing32 (where a song's
#                        highway is drawn against its sound, overrides/mods/note_timing.c); test_guitar_delay64, test_guitar_delay32 (the
#                        numbers of the guitar's delay, overrides/mods/guitar_delay.c); test_fftsetup (the Mac game's FFT setups, kept and
#                        handed out again, overrides/mods/fftsetup.c); test_quit_tables (the quit's teardown of the
#                        JSON tables: freed when empty, kept when a load left entries, overrides/mods/quit_tables.c);
#                        test_players_saved (what players 3 and 4 chose and played, kept in a file, overrides/mods/players_saved.c); test_players_mixer (their
#                        volumes, overrides/mods/players_mixer.c); test_players_tuner (their tuner's turn and their
#                        calibration, and the game's saves aside from them, overrides/mods/players_tuner.c); test_players_song (their arrangements in
#                        Nonstop Play and whose guitar is made, overrides/mods/players_song.c, players_guitars.c); test_players_camera (the
#                        order of what is see-through in the optimized view, overrides/mods/players_camera.c);
#                        test_players_view (the camera for the glow of Player 4's strings, overrides/mods/players_view.c);
#                        test_audio_in (the guitar's queues with the lean queue on: what one
#                        player's input does leaves the other's alone, overrides/src/audio_in.c); test_audio_ask (a render for each ask of the output, and
#                        for each signal of the game's semaphore while none asks, overrides/src/audio_ask.c); test_mod_api (what mods are given of the game,
#                        and the companion feed: overrides/mods/game_state.c, song_chart.c, highway.c, highway_view.c, player_info.c, mod_keys.c, mod_buttons.c, game_control.c, mod_settings.c, feed.c); test_shared64, test_shared32 (the built-in fixes both
#                        editions share, overrides/mods/mods_shared.c: one object, built as a mod is, on both runtimes)
OUT      ?= build
root     := ../../../../..
recomp   := ../..
runtime  := $(recomp)/runtime
PY       ?= python3
CFLAGS   := -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -I$(runtime) -I$(recomp)/overrides -I$(root)/shims/include
builtin  := $(recomp)/overrides/mods
# the edits of the game's files, and what reads its archives: with zlib, and shims/game's AES (the Mac's app takes the
# system's, which test_assets64 has there)
game     := $(root)/shims/game
ASSETS   := $(runtime)/rc_asset.c $(runtime)/rc_7z.c $(runtime)/rc_psarc.c $(runtime)/rc_file.c $(game)/src/crypto_aes.c
ASSETS_H := $(wildcard $(runtime)/rc*.h) $(game)/include/rs_crypto.h archives.h
# what mods are given of the game, and the companion feed (mods_shared.c links them in)
API      := $(OUT)/game_state.o $(OUT)/song_chart.o $(OUT)/chart_sng.o $(OUT)/chart_edit.o $(OUT)/highway.o $(OUT)/highway_view.o $(OUT)/highway_parts.o $(OUT)/highway_colours.o $(OUT)/play_speed.o $(OUT)/player_info.o $(OUT)/mod_keys.o $(OUT)/mod_buttons.o $(OUT)/game_control.o $(OUT)/mod_settings.o $(OUT)/feed.o
SHARED   := $(API) $(OUT)/player_choice.o $(OUT)/mods_shared.o $(OUT)/mods_common.o $(OUT)/framerate.o $(OUT)/note_timing.o $(OUT)/guitar_delay.o $(OUT)/players.o $(OUT)/players_menu.o $(OUT)/players_signin.o \
            $(OUT)/players_song.o $(OUT)/players_view.o $(OUT)/players_tones.o $(OUT)/players_guitars.o $(OUT)/players_scene.o \
            $(OUT)/players_camera.o $(OUT)/players_mixer.o $(OUT)/players_tuner.o $(OUT)/players_results.o $(OUT)/players_nonstop.o $(OUT)/players_arrangement.o $(OUT)/players_saved.o $(OUT)/players_colours.o $(OUT)/players_skyline.o $(OUT)/players_pause.o $(OUT)/players_names.o $(OUT)/players_text.o
.DEFAULT_GOAL := all
ifeq ($(shell uname -s),Darwin)
CC       := clang -arch arm64
MOD      := $(CC) -dynamiclib -undefined dynamic_lookup $(CFLAGS)
SO       := dylib
FFT      := $(OUT)/test_fftsetup
LDLIBS   := -lobjc
HOOK64   := $(runtime)/rc_hook.c
MID64    := $(runtime)/rc_mid.c
HOOK32   := $(runtime)/rc_hook.c
MID32    := $(runtime)/rc_mid.c
else
# Linux (Learn & Play on x86-64): the host's compiler, $(CC), gcc or clang, and the macOS names the shared sources use
# from linux/compat, as linux/Makefile builds them. A test is position-independent, as every program is on the Mac,
# so none of its memory is below 4 GB, where the 32-bit runtime takes a value for a word and not a pointer
# (rc32_hook.c: guest_word); some compilers make a fixed-address one unless asked. A mod is a .so, and finds the runtime
# in the test that loads it (-rdynamic). rc_hook.c and rc_mid.c are objects at -O0, as linux/Makefile builds them
# too: their weak defaults of the tables are arrays of one element, and gcc optimizing takes a test's own table for
# that one element. test_fftsetup is left out: the setups it checks are Accelerate's, the Mac's.
compat   := $(root)/linux/compat
CFLAGS   += -fPIE -I$(compat) -include $(compat)/rs_linux.h
MOD      := $(CC) $(CFLAGS) -shared -fPIC
SO       := so
FFT      :=
COMPAT   := $(OUT)/compat.o
LDLIBS   := $(COMPAT) -pie -rdynamic -ldl -lm -pthread
$(OUT)/compat.o: $(compat)/compat.c $(wildcard $(compat)/*.h $(compat)/*/*.h) | $(OUT)
	$(CC) -O2 -Wall -Wextra -fPIE -I$(compat) -c $< -o $@
HOOK64   := $(OUT)/rt64/rc_hook.o
MID64    := $(OUT)/rt64/rc_mid.o
HOOK32   := $(OUT)/rt32/rc_hook.o
MID32    := $(OUT)/rt32/rc_mid.o
$(OUT)/rt64/%.o: $(runtime)/%.c $(wildcard $(runtime)/rc_*.h) | $(OUT)
	mkdir -p $(OUT)/rt64 && $(CC) $(CFLAGS) -O0 -c $< -o $@
$(OUT)/rt32/%.o: $(runtime)/%.c $(wildcard $(runtime)/rc*.h) | $(OUT)
	mkdir -p $(OUT)/rt32 && $(CC) $(CFLAGS) -O0 -DRC_GUEST32 -c $< -o $@
endif

all: $(OUT)/test_hooks64 $(OUT)/test_hooks32 $(OUT)/test_files $(OUT)/test_7z $(OUT)/test_assets64 $(OUT)/test_assets32 $(OUT)/test_framerate $(OUT)/test_note_timing64 $(OUT)/test_note_timing32 $(OUT)/test_guitar_delay64 $(OUT)/test_guitar_delay32 $(FFT) $(OUT)/test_quit_tables $(OUT)/test_players_saved $(OUT)/test_players_mixer $(OUT)/test_players_tuner $(OUT)/test_players_song $(OUT)/test_players_camera $(OUT)/test_players_view $(OUT)/test_audio_in $(OUT)/test_audio_ask $(OUT)/test_mod_api $(OUT)/test_highway $(OUT)/test_chart $(OUT)/test_scene64 $(OUT)/test_scene32 $(OUT)/test_choice64 $(OUT)/test_choice32 $(OUT)/template/my-mod.$(SO) samples $(OUT)/players/players.$(SO) $(OUT)/test_shared64 $(OUT)/test_shared32 $(OUT)/files_mod.$(SO) $(OUT)/sound_list_mod.$(SO) $(OUT)/mods/hooks_mod.$(SO) $(OUT)/plain/plain_mod.$(SO) $(OUT)/needs/now_mod.$(SO) $(OUT)/probe_mod.$(SO)

$(OUT)/target/rc_target_names.h: $(root)/tools/targets/targets.py $(root)/tools/targets/win-x86/symbols.map | $(OUT)
	$(PY) -I $(root)/tools/targets/targets.py gen --target win-x86 $(OUT)/target > /dev/null
$(OUT)/target64/rc_target_names.h: $(root)/tools/targets/targets.py $(root)/tools/targets/mac-x64/symbols.map $(root)/tools/targets/mac-x64/offsets.map | $(OUT)
	$(PY) -I $(root)/tools/targets/targets.py gen --target mac-x64 $(OUT)/target64 > /dev/null
$(OUT)/mods/hooks_mod.$(SO): hooks_mod.c $(wildcard $(runtime)/rc_*.h) | $(OUT)
	mkdir -p $(OUT)/mods && $(MOD) $< -o $@
$(OUT)/plain/plain_mod.$(SO): plain_mod.c | $(OUT)
	mkdir -p $(OUT)/plain && $(MOD) $< -o $@
# The mods of the loader's rules: what a library needs, one that is off, a folder of its own (needs_mod.c)
$(OUT)/needs/now_mod.$(SO): needs_mod.c plain_mod.c $(wildcard $(runtime)/rc_*.h) | $(OUT)
	mkdir -p $(OUT)/needs $(OUT)/home/mods && $(MOD) -DNEEDS_LATER needs_mod.c -o $(OUT)/needs/later_mod.$(SO)
	$(MOD) plain_mod.c -o $(OUT)/needs/off_mod.$(SO)
	$(MOD) needs_mod.c -o $@
$(OUT)/probe_mod.$(SO): probe_mod.c $(wildcard $(runtime)/rc_*.h) | $(OUT)
	$(MOD) $< -o $@
$(OUT)/files_mod.$(SO): files_mod.c $(wildcard $(runtime)/rc_*.h) | $(OUT)
	$(MOD) $< -o $@
$(OUT)/sound_list_mod.$(SO): sound_list_mod.c $(wildcard $(runtime)/rc_*.h) | $(OUT)
	$(MOD) $< -o $@
# (the mods it knows are the test's own)
KNOWN := -DRC_MODS_KNOWN='"$(CURDIR)/mods_known_test.inc"'
$(OUT)/test_hooks64: test_hooks.c mods_known_test.inc $(HOOK64) $(MID64) $(COMPAT) $(runtime)/rc_hook.c $(runtime)/rc_mods.c $(runtime)/rc_mid.c $(wildcard $(runtime)/rc_*.h) | $(OUT)
	$(CC) $(CFLAGS) $(KNOWN) test_hooks.c $(HOOK64) $(runtime)/rc_mods.c $(MID64) -o $@ $(LDLIBS)
$(OUT)/test_hooks32: test_hooks.c mods_known_test.inc $(HOOK32) $(MID32) $(COMPAT) $(OUT)/target/rc_target_names.h $(wildcard $(runtime)/*.c) $(wildcard $(runtime)/rc*.h) | $(OUT)
	$(CC) $(CFLAGS) -DRC_GUEST32 -I$(OUT)/target $(KNOWN) test_hooks.c $(HOOK32) $(runtime)/rc_mods.c $(MID32) $(runtime)/rc32_hook.c \
	    $(runtime)/rc32_mem.c $(runtime)/rc32_teb.c -o $@ $(LDLIBS)
$(OUT)/test_files: test_files.c $(runtime)/rc_file.c $(runtime)/rc_file.h $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) test_files.c $(runtime)/rc_file.c -o $@ $(LDLIBS)
$(OUT)/test_7z: test_7z.c vectors_7z.h $(runtime)/rc_7z.c $(runtime)/rc_7z.h $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) test_7z.c $(runtime)/rc_7z.c -o $@ -lz $(LDLIBS)
$(OUT)/assets/%_edit.$(SO): asset_mod.c $(wildcard $(runtime)/rc_*.h) | $(OUT)
	mkdir -p $(OUT)/assets && $(MOD) -DLINE='"from $*\n"' $< -o $@
$(OUT)/test_assets64: test_assets.c $(ASSETS) $(ASSETS_H) $(COMPAT) $(OUT)/assets/a_edit.$(SO) $(OUT)/assets/b_edit.$(SO)
	$(CC) $(CFLAGS) -I$(game)/include test_assets.c $(ASSETS) -o $@ -lz $(LDLIBS)
$(OUT)/test_assets32: test_assets.c $(ASSETS) $(ASSETS_H) $(COMPAT) $(OUT)/assets/a_edit.$(SO) $(OUT)/assets/b_edit.$(SO)
	$(CC) $(CFLAGS) -DRC_GUEST32 -DRC_PSARC_RS_AES -I$(game)/include test_assets.c $(ASSETS) -o $@ -lz $(LDLIBS)
$(OUT)/test_framerate: test_framerate.c $(recomp)/overrides/mods/framerate.h $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) test_framerate.c -o $@ $(LDLIBS)
$(OUT)/test_note_timing64 $(OUT)/test_note_timing32: test_note_timing.c $(OUT)/note_timing.o $(wildcard $(builtin)/*.h) $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -DGUEST=$(if $(findstring 64,$(notdir $@)),8,4) test_note_timing.c $(OUT)/note_timing.o -o $@ $(LDLIBS)
$(OUT)/test_guitar_delay64 $(OUT)/test_guitar_delay32: test_guitar_delay.c $(OUT)/guitar_delay.o $(wildcard $(builtin)/*.h) $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -DGUEST=$(if $(findstring 64,$(notdir $@)),8,4) test_guitar_delay.c $(OUT)/guitar_delay.o -o $@ $(LDLIBS)
$(OUT)/test_fftsetup: test_fftsetup.c $(builtin)/fftsetup.c $(builtin)/mods_shared.h | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_fftsetup.c $(builtin)/fftsetup.c -o $@
$(OUT)/test_quit_tables: test_quit_tables.c $(builtin)/quit_tables.c $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) test_quit_tables.c $(builtin)/quit_tables.c -o $@ $(LDLIBS)
$(OUT)/test_players_saved: test_players_saved.c $(OUT)/players_saved.o $(wildcard $(builtin)/*.h) $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_players_saved.c $(OUT)/players_saved.o -o $@ $(LDLIBS)
$(OUT)/test_players_mixer: test_players_mixer.c $(OUT)/players_mixer.o $(wildcard $(builtin)/*.h) $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_players_mixer.c $(OUT)/players_mixer.o -o $@ $(LDLIBS)
$(OUT)/test_players_tuner: test_players_tuner.c $(OUT)/players_tuner.o $(wildcard $(builtin)/*.h) $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_players_tuner.c $(OUT)/players_tuner.o -o $@ $(LDLIBS)
$(OUT)/test_players_song: test_players_song.c $(builtin)/players_song.c $(OUT)/players_guitars.o $(wildcard $(builtin)/*.h) $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_players_song.c $(OUT)/players_guitars.o -o $@ $(LDLIBS)
$(OUT)/test_players_camera: test_players_camera.c $(builtin)/players_camera.c $(wildcard $(builtin)/*.h) $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_players_camera.c -o $@ $(LDLIBS)
$(OUT)/test_players_view: test_players_view.c $(builtin)/players_view.c $(wildcard $(builtin)/*.h) $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_players_view.c -o $@ $(LDLIBS)
$(OUT)/test_audio_in: test_audio_in.c $(recomp)/overrides/src/audio_in.c $(recomp)/overrides/src/audio.h $(OUT)/target64/rc_target_names.h $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -I$(OUT)/target64 -I$(recomp)/overrides/src -I$(root)/shims/coreaudio test_audio_in.c -o $@ $(LDLIBS)
$(OUT)/test_audio_ask: test_audio_ask.c $(recomp)/overrides/src/audio_ask.c $(recomp)/overrides/src/audio.h $(root)/shims/coreaudio/rs_audio_bell.h $(OUT)/target64/rc_target_names.h $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) -I$(OUT)/target64 -I$(recomp)/overrides/src -I$(root)/shims/coreaudio test_audio_ask.c -o $@ $(LDLIBS)
# the template authors start from (docs/MODS.md), built by its own script with this tree's headers
$(OUT)/template/my-mod.$(SO): $(root)/tools/mod-template/mod.c $(root)/tools/mod-template/build.sh $(wildcard $(runtime)/rc_*.h) | $(OUT)
	CC="$(CC) -Wextra -Wno-unused-parameter -Werror" OUT=$(OUT)/template sh $(root)/tools/mod-template/build.sh
# the samples (tools/mods/samples), each by the same script
SAMPLES := $(patsubst $(root)/tools/mods/samples/%.c,$(OUT)/samples/%.$(SO),$(wildcard $(root)/tools/mods/samples/*.c))
$(OUT)/samples/%.$(SO): $(root)/tools/mods/samples/%.c $(root)/tools/mod-template/build.sh $(wildcard $(runtime)/rc_*.h) $(wildcard $(root)/shims/include/*.h) | $(OUT)
	CC="$(CC) -Wextra -Wno-unused-parameter -Werror" NAME=$* OUT=$(OUT)/samples sh $(root)/tools/mod-template/build.sh $<
samples: $(SAMPLES)
# the players of the app as a mod (tools/mods/players): that the mod interface alone builds it
$(OUT)/players/players.$(SO): $(wildcard $(root)/tools/mods/players/*) $(wildcard $(builtin)/players*.[ch]) $(builtin)/mods_common.c $(builtin)/mods_shared.h $(wildcard $(runtime)/rc_*.h) | $(OUT)
	CC="$(CC) -Wextra -Wno-unused-parameter -Wno-missing-field-initializers" OUT=$(OUT)/players sh $(root)/tools/mods/players/build.sh
$(OUT)/test_mod_api: test_mod_api.c $(API) $(COMPAT) $(wildcard $(builtin)/*.h) $(wildcard $(runtime)/rc_*.h) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_mod_api.c $(API) -o $@ $(LDLIBS)
choice_h := $(OUT)/player_choice.o $(COMPAT) $(wildcard $(builtin)/*.h) $(wildcard $(runtime)/rc_*.h)
$(OUT)/test_choice64: test_choice.c $(choice_h) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_choice.c $(OUT)/player_choice.o -o $@ $(LDLIBS)
$(OUT)/test_choice32: test_choice.c $(choice_h) | $(OUT)
	$(CC) $(CFLAGS) -DGUEST=4 -I$(builtin) test_choice.c $(OUT)/player_choice.o -o $@ $(LDLIBS)
scene    := test_scene_draw.c $(builtin)/scene_draw.c
scene_h  := $(wildcard $(builtin)/*.h) $(root)/shims/opengl/src/rs_scene.h $(COMPAT) $(wildcard $(runtime)/rc*.h)
$(OUT)/test_scene64: $(scene) $(scene_h) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) $(scene) -o $@ $(LDLIBS)
$(OUT)/test_scene32: $(scene) $(scene_h) | $(OUT)
	$(CC) $(CFLAGS) -DGUEST32 -I$(builtin) $(scene) -o $@ $(LDLIBS)
$(OUT)/test_chart: test_chart.c $(OUT)/chart_sng.o $(OUT)/chart_edit.o $(wildcard $(builtin)/*.h) $(COMPAT) $(wildcard $(runtime)/rc_*.h) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_chart.c $(OUT)/chart_sng.o $(OUT)/chart_edit.o -o $@ $(LDLIBS)
$(OUT)/test_highway: test_highway.c $(OUT)/highway.o $(OUT)/highway_view.o $(OUT)/highway_parts.o $(OUT)/highway_colours.o $(OUT)/player_info.o $(COMPAT) $(wildcard $(builtin)/*.h) $(wildcard $(runtime)/rc_*.h) | $(OUT)
	$(CC) $(CFLAGS) -I$(builtin) test_highway.c $(OUT)/highway.o $(OUT)/highway_view.o $(OUT)/highway_parts.o $(OUT)/highway_colours.o $(OUT)/player_info.o -o $@ $(LDLIBS)
# the shared fixes as both apps build them: one object for either runtime (no RC_GUEST32), names at run time
$(OUT)/%.o: $(builtin)/%.c $(wildcard $(builtin)/*.h) $(wildcard $(runtime)/rc_*.h) | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@
$(OUT)/test_shared64: test_mods_shared.c $(SHARED) $(HOOK64) $(MID64) $(COMPAT) $(runtime)/rc_hook.c $(runtime)/rc_mid.c \
    $(ASSETS) $(ASSETS_H)
	$(CC) $(CFLAGS) -I$(builtin) -I$(game)/include test_mods_shared.c $(SHARED) $(HOOK64) $(MID64) $(ASSETS) -o $@ -lz $(LDLIBS)
$(OUT)/test_shared32: test_mods_shared.c $(SHARED) $(HOOK32) $(MID32) $(COMPAT) $(ASSETS) $(ASSETS_H) $(wildcard $(runtime)/*.c)
	$(CC) $(CFLAGS) -DRC_GUEST32 -I$(builtin) -I$(game)/include test_mods_shared.c $(SHARED) $(HOOK32) $(MID32) \
	    $(ASSETS) $(runtime)/rc32_hook.c $(runtime)/rc32_mem.c $(runtime)/rc32_teb.c -o $@ -lz $(LDLIBS)
$(OUT):
	mkdir -p $@

test: all
	$(OUT)/test_hooks64 $(OUT)
	$(OUT)/test_hooks32 $(OUT)
	$(OUT)/test_files
	$(OUT)/test_7z
	$(OUT)/test_assets64 $(OUT)
	$(OUT)/test_assets32 $(OUT)
	$(OUT)/test_framerate
	$(OUT)/test_note_timing64
	$(OUT)/test_note_timing32
	$(OUT)/test_guitar_delay64
	$(OUT)/test_guitar_delay32
	$(FFT)
	$(OUT)/test_quit_tables
	$(OUT)/test_players_saved $(OUT)
	$(OUT)/test_players_mixer
	$(OUT)/test_players_tuner
	$(OUT)/test_players_song
	$(OUT)/test_players_camera
	$(OUT)/test_players_view
	$(OUT)/test_audio_in
	$(OUT)/test_audio_ask
	$(OUT)/test_mod_api $(OUT)
	$(OUT)/test_highway
	$(OUT)/test_chart
	$(OUT)/test_scene64
	$(OUT)/test_scene32
	$(OUT)/test_choice64
	$(OUT)/test_choice32
	$(OUT)/test_shared64
	$(OUT)/test_shared32

clean:
	rm -rf $(OUT)

.PHONY: all test clean samples
