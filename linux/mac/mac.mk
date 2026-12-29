# The Mac game on arm64 Linux, included by linux/Makefile: its x86-64 code can't run there, so its translation runs in
# its place, by the recompiler's 64-bit route, as the Mac's arm64 app runs it (docs/linux/ARM64.md). Everything of the
# program but the game is built here, without the game, as one relocatable object, which the game's translation is
# linked with on the player's PC, as Learn & Play's lp-host.o is (lp/lp.mk).
#
#   make -C linux mac        build/linux/mac-game/mac-host.o, with mac-link.sh, modules.txt and protos.json beside it
#   make -C linux mac-check  the program linked with no game (mac/test/nogame.py): what mac-host.o asks of the
#                            translation and of the libraries, and the names a mod looks up in the program; and given
#                            the image (IMAGE), its imports bound and held to the x86-64 program's report
#   make -C linux mac-init-check MAC_BUILD=WORK
#                            the program the game's build made (install/mac_build_linux.py, in WORK) on the image: its
#                            names, its imports' report held as mac-check's, and the game's initializers run
#   make -C linux mac-library-check   the translation of the game's own video library (RS_BUILD_BINK=1), on a made-up one
#                            (test_library.py)
#   make -C linux mac-video-check MAC_BUILD=WORK RS_GAME_DIR=GAME RAD=PROGRAM
#                            some of the game's own videos decoded by that program and by RAD's code as it is, in
#                            x86-64's program (RAD, or VIDEO_LINES, a folder of its lines), frame by frame
#                            (video_test.py)
#   make -C linux mac-libraries-check MAC_BUILD=WORK ANSWERS=FILE
#                            the libpng, libjpeg-turbo and Lua in the game's place, called by the game's own translated
#                            code (../test/libraries_test.c), held to the answers of the game's own, which x86-64's
#                            test keeps in FILE (build/linux/libraries_test IMAGE --write FILE)
# arm64's make check runs all five; each says what it could not run (no image, no build of the game, no videos, no
# answers).
#
# mac-host.o is one `ld -r` of x86-64's program with its loader swapped (src/main.c, src/imports.c, the Darwin layer,
# the shell and its seam, the sound, the network guard, compat; src/translated.c in the place of loader.c, patch.c and
# direct.c), the recompiler's 64-bit runtime (RT64, with rc_hook, rc_mid, rc_mods, rc_file, rc_asset, the target's tables, and
# rc_ov.c, the override modules' own runtime: the Mac's `rt`), and the override modules modules.txt names: the skip
# lists (tools/targets: targets.py gen) the game's translation is made with, which leave out the functions those
# modules stand in for, in the Mac's order (tools/ws7/recomp/app/build-m4.sh). Not an archive: a member only mods call
# by name would never be pulled in from one.
ifeq ($(ARCH),aarch64)
ifneq ($(SDL_LIBS),)
MACO = $(OUT)/mac
MACDIR = $(OUT)/mac-game
# The override modules, all the Mac's app has and in its order (build-m4.sh), each from its own sources: `zlib` over
# zlib-ng; `lua`, `png` and `jpeg` over the libraries the x86-64 program has for them (linux/Makefile), through the
# Mac's adapters; `efd`, `efd_qi` and `dsp`, the Mac's own rewrites of the engine's foundation and of the note
# detection's window, for speed; `crypto` whole, in the form the Mac's fixes build has (crypto_mods: the DSA check's
# adapter under the name the fixes' sng_verify calls, rs_crypto_dsa_verify, with shims/game's crypto); `vorbis` and
# `kissfft`, the sound engine's Vorbis decoder and FFT, the ones Learn & Play has too; `online`, the game never calls
# home; `audio`, the queue's reader and the sink's ring, the Mac's own, and the sound engine's thread, Linux's
# (src/audio_glue.c); `text`, the game's strings counted; `archive`, a file looked for in all archives; `json`, the
# game's JSON read in place, with the translation of each function beside it (its W_, json.list's `wrap`); `mods`, the
# built-in fixes, with the LZMA SDK's decoder for one of them; and `hooks`, the hook points, which the translation wraps
# (gen_image.py: rc_hook_points) for the runtime's rc_hook.c. What the others stand in for is not in the translation, so
# there is no switch for it as the game runs: `make -C linux mac MAC_MODULES="zlib crypto online audio mods hooks"`
# leaves the others to the translation, whose build reads modules.txt.
# (and the game's busiest functions, overrides/src/busy.h: each module once its list is there, linux/Makefile's
# BUSY_HERE)
MAC_MODULES = $(strip zlib lua png jpeg efd efd_qi crypto vorbis kissfft online dsp audio text archive json \
    $(BUSY_HERE) mods hooks)
EFD_OBJ = $(EFD_SRC:%=$(OUT)/native/game_%.o)
MAC_OV_zlib = $(ZLIB_OBJ)
MAC_OV_lua = $(OUT)/native/ov_lua.o $(OUT)/native/lua_glue.o $(LUA_OBJ)
MAC_OV_png = $(OUT)/native/ov_png.o $(OUT)/native/png_glue.o $(PICTURES)/lib/libpictures.a
MAC_OV_jpeg = $(OUT)/native/ov_jpeg.o $(PICTURES)/lib/libpictures.a
MAC_OV_efd = $(OUT)/native/ov_efd.o $(OUT)/native/efd_glue.o $(EFD_OBJ)
MAC_OV_efd_qi = $(OUT)/native/ov_efd_qi.o $(EFD_OBJ)
MAC_OV_crypto = $(CRYPTO_OBJ)
MAC_OV_vorbis = $(VORBIS_OBJ)
MAC_OV_kissfft = $(KISSFFT_OBJ)
MAC_OV_online = $(OUT)/native/online.o $(OUT)/native/online_glue.o $(OUT)/native/online_stub.o
MAC_OV_dsp = $(OUT)/native/dsp_glue.o
MAC_OV_audio = $(OUT)/native/audio_in.o $(OUT)/native/audio_ring.o $(OUT)/native/audio_conv.o \
    $(OUT)/native/audio_ask.o $(OUT)/native/audio_glue.o
MAC_OV_text = $(TEXT_OBJ)
MAC_OV_archive = $(ARCHIVE_OBJ)
MAC_OV_json = $(JSON_OBJ)
MAC_OV_alloc = $(OUT)/native/alloc_glue.o
MAC_OV_scene = $(OUT)/native/scene_glue.o
MAC_OV_drawing = $(OUT)/native/drawing_glue.o
MAC_OV_effects = $(OUT)/native/effects_glue.o
MAC_OV_loops = $(OUT)/native/loops_glue.o
MAC_OV_highway = $(OUT)/native/highway_glue.o
MAC_OV_particles = $(OUT)/native/particles_glue.o
MAC_OV_things = $(OUT)/native/things_glue.o
MAC_OV_detect = $(OUT)/native/detect_glue.o
MAC_OV_nodes = $(OUT)/native/nodes_glue.o
MAC_OV_passes = $(OUT)/native/passes_glue.o
MAC_OV_mods = $(MODS_SRC:$(OVERRIDES)/mods/%.c=$(OUT)/native/mods_%.o) $(LZMA_OBJ)
MAC_OV_ALL = $(sort $(foreach m,$(MAC_MODULES),$(MAC_OV_$(m))))
# (the archive after the objects that call it)
MAC_OV_OBJ = $(filter %.o,$(MAC_OV_ALL)) $(filter %.a,$(MAC_OV_ALL))
# The adapters (overrides/gen), and what they call of shims/game, compiled as the Mac's CMake does
$(OUT)/native/ov_lua.o $(OUT)/native/ov_png.o $(OUT)/native/ov_jpeg.o $(OUT)/native/ov_efd.o $(OUT)/native/ov_efd_qi.o: \
    $(OUT)/native/ov_%.o: $(OVERRIDES)/gen/%.c $(wildcard $(OVERRIDES)/src/*.h) $(PICTURES)/lib/libpictures.a $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(PICTURES_CFLAGS) $(LUA_CFLAGS) $(NATIVE_CFLAGS) -ffp-contract=off -I$(OVERRIDES)/src -c -o $@ $<
# (How long a string is, `text` counts for `efd` too: that one adapter has another name here, as crypto's DSA check has.)
$(OUT)/native/ov_efd.o: NATIVE_CFLAGS += $(if $(filter text,$(MAC_MODULES)),-DRC_FN_rsg_efd_utf8string_length=rsl_efd_length_rewrite)
$(OUT)/native/png_glue.o $(OUT)/native/efd_glue.o $(OUT)/native/dsp_glue.o: $(OUT)/native/%.o: $(OVERRIDES)/src/%.c \
    $(PICTURES)/lib/libpictures.a $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(PICTURES_CFLAGS) $(NATIVE_CFLAGS) -ffp-contract=off -c -o $@ $<
EFD_SRC = ak_hash efd_log efd_id efd_util efd_fixedstring efd_msghelper
$(OUT)/native/game_%.o: $(GAME)/src/%.c $(GAME)/src/efd_internal.h $(GAME)/include/rs_efd.h $(GAME)/include/rs_game.h $(GAME)/include/rs_names.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -O2 -ffp-contract=off -c -o $@ $<
$(OUT)/native/game_%.o: $(GAME)/src/%.cpp $(GAME)/src/efd_internal.h $(GAME)/include/rs_efd.h $(GAME)/include/rs_game.h $(GAME)/include/rs_names.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CXX) -std=c++17 -O2 -g $(PIE) -fno-exceptions -fno-rtti -ffp-contract=off -Wall -Wextra -Wno-unused-parameter -Wno-invalid-offsetof \
	    -Icompat -include compat/rs_linux.h -I$(OUT)/target -I$(RUNTIME) -I$(GAME)/include -I../shims/include -c -o $@ $<
MAC_OBJ = $(OUT)/src/main.o $(OUT)/native/translated.o $(OUT)/src/imports.o $(OUT)/src/video.o $(OUT)/src/renderer.o $(OUT)/native/mods.o \
    $(OUT)/native/native_common.o $(LAYER_OBJ) $(SHELL_OBJ) $(OUT)/native/netguard.o $(OUT)/native/compat.o $(RT64_OBJ) \
    $(OUT)/native/rc_hook.o $(OUT)/native/rc_mid.o $(OUT)/native/rc_mods.o $(OUT)/native/rc_file.o \
    $(ASSET_OBJ) $(OUT)/native/rc_target.o $(OUT)/native/rc_ov.o $(MAC_OV_OBJ)

# How many game functions the modules stand in for: their skip lists' plain addresses and the ones they keep the game's
# own beside (`own`), each once (a `drop` is left out of the translation as no one's, a `wrap` is a hook point)
$(MACO)/mac_overrides.h: $(OUT)/target/rc_target_names.h mac/mac.mk
	@mkdir -p $(MACO)
	@for m in $(MAC_MODULES); do [ -f $(OUT)/target/skip/$$m.skip ] || { echo "no skip file for the override module $$m" >&2; exit 1; }; done
	n=$$(for m in $(MAC_MODULES); do grep -v '^#' $(OUT)/target/skip/$$m.skip; done | awk 'NF == 1 || $$2 == "own" { print $$1 }' | sort -u | wc -l) && \
	  echo "#define RSL_MAC_OVERRIDES $$n  // $(MAC_MODULES)" > $@
$(OUT)/native/translated.o: src/translated.c src/rsl.h $(MACO)/mac_overrides.h $(RT64_H) $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -I$(MACO) -c -o $@ $<
$(OUT)/native/rc_ov.o: $(OVERRIDES)/src/rc_ov.c $(OVERRIDES)/rc_ov.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<

$(MACDIR)/mac-host.o: $(MAC_OBJ)
	@mkdir -p $(MACDIR)
	$(LD) -r -o $@ $^
MAC_LINK_SH = $(or $(ANDROID_MAC_LINK),mac/mac-link.sh)
$(MACDIR)/mac-link.sh: $(MAC_LINK_SH)
	@mkdir -p $(MACDIR)
	cp $< $@
# (zlib-ng, which the `zlib` module is over: linked as the x86-64 program links it, its names the program's own)
$(MACDIR)/libz.a: $(ZLIBNG)/lib/libz.a
	@mkdir -p $(MACDIR)
	cp $< $@
$(MACDIR)/modules.txt: mac/mac.mk Makefile $(BUSY_HERE:%=$(TARGET)/names/overrides/%.list)
	@mkdir -p $(MACDIR)
	echo $(MAC_MODULES) > $@
# The thunks' prototypes (the Darwin layer's functions, the C library's and OpenGL's), read here by clang's AST and
# written to a file (gen_thunks.py --write-protos), so that the game's build on a player's PC makes the thunks with
# neither clang nor these sources and headers (--protos). The AST's clang is $(CC)'s where it is a clang, else clang,
# with $(CC)'s target and sysroot (a cross build's).
THUNKS = ../tools/ws7/recomp/thunks
MAC_AST_CLANG ?= $(if $(findstring clang,$(firstword $(CC))),$(firstword $(CC)),clang)
MAC_AST_FLAGS ?= $(filter --target=% --sysroot=% --gcc-toolchain=%,$(CC))
$(MACDIR)/protos.json: $(THUNKS)/gen_thunks.py $(THUNKS)/sigs.py $(THUNKS)/hdr_linux.c $(THUNKS)/protos_extra.c \
    $(wildcard darwin/*.c darwin/*.h src/*.c src/*.h compat/*.h) darwin-imports.tsv
	@mkdir -p $(MACDIR)
	RC_SIGS_CLANG="$(MAC_AST_CLANG)" $(PYTHON) -I $(THUNKS)/gen_thunks.py --host linux \
	    --clang-flags="$(MAC_AST_FLAGS)" --write-protos $@
mac: $(MACDIR)/mac-host.o $(MACDIR)/mac-link.sh $(MACDIR)/libz.a $(MACDIR)/modules.txt $(MACDIR)/protos.json

# --- mac-check ----------------------------------------------------------------------------------------------------
# The program linked by mac-link.sh as it is beside mac-host.o, with no game: nogame.py's stand-ins for the game's
# functions mac-host.o calls by name (its F_, W_ and I_ names, which stop) and an empty table of translated functions.
# Beside it the project's libraries, as the program is in the AppImage's folder.
$(MACO)/nogame.c: $(MACDIR)/mac-host.o mac/test/nogame.py
	nm -u $< | $(PYTHON) -I mac/test/nogame.py > $@
$(MACO)/nogame.o: $(MACO)/nogame.c
	$(CC) $(PIE) -c -o $@ $<
$(MACO)/check/rs-rearmed: $(MACDIR)/mac-host.o $(MACDIR)/mac-link.sh $(MACDIR)/libz.a $(MACO)/nogame.o $(OUT)/libsteam_api.so \
    $(OUT)/libRSBink.so | gl
	@mkdir -p $(MACO)/check
	CC="$(CC)" MAC_LIBS=$(abspath $(OUT)) sh $(MACDIR)/mac-link.sh $@ $(MACDIR)/mac-host.o $(MACO)/nogame.o
	cp $(OUT)/libsteam_api.so $(OUT)/libRSOpenGL.so $(OUT)/libRSSystemGL.so $(OUT)/libCg.so $(OUT)/libRSBink.so $(MACO)/check/

MAC_CHECK_HOME = $(abspath $(MACO))/check-home
mac-check: $(MACO)/check/rs-rearmed $(MACO)/nogame.o $(MACDIR)/protos.json mac/test/imports.expected test/mod_names.list
	@# What mac-host.o asks of the link: of the translation, its table and the game's functions (the stand-in is held to
	@# defining no more, in case its generator changes); every other name it needs (its weak ones aside) the libraries
	@# answer (the link above), none of them the program's own.
	@# And what it gives the translation: one function for each the modules stand in for (RSL_MAC_OVERRIDES)
	@n=$$(sed -n 's/^#define RSL_MAC_OVERRIDES \([0-9]*\).*/\1/p' $(MACO)/mac_overrides.h); \
	 f=$$(nm -g --defined-only $(MACDIR)/mac-host.o | awk '$$2 == "T" && $$3 ~ /^F_[0-9a-f]+$$/' | wc -l); \
	 [ "$$n" = "$$f" ] || { echo "mac-host.o defines $$f of the game's functions, and its modules ($(MAC_MODULES)) stand in for $$n"; exit 1; }; \
	 echo "mac-host.o: $$f of the game's functions, the modules' ($(MAC_MODULES))"
	@game=$$(nm -g --defined-only $(MACO)/nogame.o | awk '{print $$NF}' | sort); \
	 asked=$$(nm -u $(MACDIR)/mac-host.o | awk '$$1 == "U" {print $$2}' | sort); \
	 other=$$(echo "$$game" | grep -vE '^(F|W|I)_[0-9a-f]+$$' | grep -vx 'rc_table\|rc_table_len'); \
	 own=$$(echo "$$asked" | grep '^rsl_'); \
	 [ -z "$$other" ] || { echo "the stand-in for the game defines more than its table and functions:" $$other; exit 1; }; \
	 [ -z "$$own" ] || { echo "mac-host.o lacks the program's own" $$own; exit 1; }; \
	 echo "mac-host.o: $$(echo "$$game" | grep -cE '^(F|W|I)_') of the game's functions and its table asked of the translation; \
	the other $$(echo "$$asked" | grep -cvE '^(F|W|I)_[0-9a-f]+$$|^rc_table') names it asks for, of the libraries"
	@$(call mac_mod_names,$(MACO)/check/rs-rearmed)
	@# The thunks' prototypes, as the game's build on a player's PC reads them
	@$(PYTHON) -I mac/test/protos.py $(MACDIR)/protos.json darwin-imports.tsv
	@# (and the project's libraries beside it, none with libm's functions of its own either)
	@for l in libRSOpenGL.so libRSSystemGL.so libCg.so libRSBink.so libsteam_api.so; do \
	   libm=$$(nm -D --defined-only $(OUT)/$$l | awk '{print $$NF}' | grep -xE '$(LIBM_NAMES)' | tr '\n' ' '); \
	   [ -z "$$libm" ] || { echo "$$l (arm64) has libm's functions of its own ($$libm): linked from libm.a"; exit 1; }; \
	 done; echo "the project's libraries: none of libm's functions their own"
	@# Given the image: mapped and bound as the translated program binds it (--bind-only), and the report's lines on
	@# who answers the imports exactly the x86-64 program's on the same image (mac/test/imports.expected). The filter's
	@# line may say it could not be set (qemu-user has no seccomp): nothing here needs it, and no mod is loaded.
	@if [ -f "$(IMAGE)" ]; then rm -rf $(MAC_CHECK_HOME) && mkdir -p $(MAC_CHECK_HOME) && \
	   out=$$(RS_NATIVE_HOME=$(MAC_CHECK_HOME) RS_LOAD_MODS=0 $(MACO)/check/rs-rearmed --image "$(IMAGE)" --bind-only 2>&1); \
	   rc=$$?; echo "$$out" | sed 's/^/  | /'; rm -rf $(MAC_CHECK_HOME); \
	   [ $$rc = 0 ] || { echo "--bind-only: exit $$rc, not 0"; exit 1; }; \
	   echo "$$out" | grep -E '^(imports:|  no answer yet|the Bink library)' > $(MACO)/imports.got; \
	   diff -u mac/test/imports.expected $(MACO)/imports.got || { echo "the imports are not answered as on x86-64"; exit 1; }; \
	   echo "the image's imports: answered as on x86-64 ($$(head -c 40 mac/test/imports.expected)...)"; \
	 else echo "no image at $(IMAGE): the imports not bound"; fi

# --- mac-init-check -----------------------------------------------------------------------------------------------
# The program as the build on the PC with the game made it (install/mac_build_linux.py: its work folder, MAC_BUILD),
# on the image (IMAGE): the names a mod looks up exported, as mac-check holds the stand-in to them; and run as
# x86-64's check runs its program (--init-only): the image mapped and bound, the report's lines on who answers the
# imports exactly mac-check's (mac/test/imports.expected), and every one of the game's initializers run, translated, on
# the runtime's big native stack. A program with the game's own Bink library in it (RS_BUILD_BINK=1), and that library
# beside the image, is bound once more with RS_NATIVE_BINK=0: x86-64's report then (mac/test/imports-videos.expected).
# In homes of its own, with no mod. (Under qemu-user the filter's line says it could not be set, as in mac-check.)
MAC_EXE = $(MAC_BUILD)/out/rs-rearmed
MAC_INIT_HOME = $(abspath $(MACO))/init-home
MAC_BINK_HOME = $(abspath $(MACO))/bink-home
mac-init-check: mac/test/imports.expected mac/test/imports-videos.expected test/mod_names.list
	@if [ -z "$(MAC_BUILD)" ] || [ ! -f "$(MAC_EXE)" ]; then \
	   echo "no build of the game at MAC_BUILD=$(MAC_BUILD) (install/mac_build_linux.py build --work DIR): its program not run"; \
	 elif [ ! -f "$(IMAGE)" ]; then echo "no image at $(IMAGE): the game's program ($(MAC_EXE)) not run"; \
	 else $(MAKE) --no-print-directory mac-init-run; fi
mac-init-run:
	@$(call mac_mod_names,$(MAC_EXE))
	@rm -rf $(MAC_INIT_HOME) && mkdir -p $(MAC_INIT_HOME) && \
	 out=$$(RS_NATIVE_HOME=$(MAC_INIT_HOME) RS_LOAD_MODS=0 $(MAC_EXE) --image "$(IMAGE)" --init-only 2>&1); \
	 rc=$$?; echo "$$out" | sed 's/^/  | /'; rm -rf $(MAC_INIT_HOME); \
	 echo "$$out" | grep -E '^(imports:|  no answer yet|the Bink library)' > $(MACO)/imports.init.got; \
	 diff -u mac/test/imports.expected $(MACO)/imports.init.got || { echo "the imports are not answered as on x86-64"; exit 1; }; \
	 [ $$rc = 0 ] || { echo "--init-only: exit $$rc, not 0"; exit 1; }; \
	 echo "$$out" | grep -qE '^([0-9]+) of \1 initializers ran' || { echo "not every one of the initializers ran"; exit 1; }; \
	 echo "the game's program: its imports answered as on x86-64; $$(echo "$$out" | grep -oE '^[0-9]+ of [0-9]+ initializers ran')"
	@if ! nm --defined-only $(MAC_EXE) | grep -q ' rc_library_bink$$'; then echo "the game's own video library: not in this program (RS_BUILD_BINK=1)"; \
	 elif [ ! -f "$(dir $(IMAGE))libBink2Macx64.dylib" ]; then echo "no libBink2Macx64.dylib beside the image: the game's own video library not loaded"; \
	 else mkdir -p $(MAC_BINK_HOME); \
	   RS_NATIVE_BINK=0 RS_NATIVE_HOME=$(MAC_BINK_HOME) RS_LOAD_MODS=0 $(MAC_EXE) --image "$(IMAGE)" --bind-only 2>&1 \
	     | grep -E '^(imports:|  no answer yet|the Bink library)' > $(MACO)/imports.bink.got; \
	   diff -u mac/test/imports-videos.expected $(MACO)/imports.bink.got || { echo "with the game's own video library the imports are not answered as on x86-64"; exit 1; }; \
	   echo "with RS_NATIVE_BINK=0: the videos' imports answered by the game's own library, as on x86-64"; fi

# --- mac-video-check ----------------------------------------------------------------------------------------------
# The same program on the game's own videos: every VIDEO_EVERYth of them, or those with VIDEO_MATCH in their names.
RAD ?=
VIDEO_LINES ?=
VIDEO_EVERY ?= 80
VIDEO_MATCH ?=
mac-video-check:
	@if [ -z "$(MAC_BUILD)" ] || [ ! -f "$(MAC_EXE)" ]; then echo "no build of the game at MAC_BUILD=$(MAC_BUILD): its videos not decoded"; \
	 elif [ -z "$(RAD)$(VIDEO_LINES)" ]; then echo "no x86-64 program for RAD's code (RAD) and no lines of it (VIDEO_LINES): the game's videos not compared"; \
	 else $(PYTHON) -B video_test.py --image "$(IMAGE)" --game "$(RS_GAME_DIR)" --rad "$(RAD)" --lines "$(VIDEO_LINES)" \
	   --program "$(MAC_EXE)" --every $(VIDEO_EVERY) --match "$(VIDEO_MATCH)"; fi

# --- mac-libraries-check ------------------------------------------------------------------------------------------
# The test in the program's place: linked as the program is, with the game's translation, its thunks and, where the
# build has them, its videos.
ANSWERS ?=
OBJCOPY ?= objcopy
mac-libraries-check:
	@if [ -z "$(MAC_BUILD)" ] || [ ! -f "$(MAC_BUILD)/obj/libgame_rc.a" ]; then \
	   echo "no build of the game at MAC_BUILD=$(MAC_BUILD): its libpng, libjpeg and Lua not called"; \
	 elif [ ! -f "$(IMAGE)" ] || [ ! -f "$(ANSWERS)" ]; then \
	   echo "no image at $(IMAGE), or no answers of x86-64's at ANSWERS=$(ANSWERS): libpng, libjpeg and Lua not compared"; \
	 else $(MAKE) --no-print-directory mac-libraries-run; fi
mac-libraries-run: $(MACDIR)/mac-host.o $(MACDIR)/mac-link.sh $(MACDIR)/libz.a $(OUT)/test/libraries_test.o
	@mkdir -p $(MACO)/check
	$(OBJCOPY) --redefine-sym main=rsl_program_main $(MACDIR)/mac-host.o $(MACO)/libraries_host.o
	CC="$(CC)" MAC_LIBS=$(abspath $(OUT)) sh $(MACDIR)/mac-link.sh $(MACO)/check/libraries_test $(MACO)/libraries_host.o \
	    $(OUT)/test/libraries_test.o $(MAC_BUILD)/obj/thunks.o $(MAC_BUILD)/obj/libgame_rc.a \
	    $(wildcard $(MAC_BUILD)/obj/thunks_bink.o $(MAC_BUILD)/obj/libbink_rc.a) $(PICTURES)/lib/libpictures.a
	$(MACO)/check/libraries_test "$(IMAGE)" --against "$(ANSWERS)"

# The names a mod looks up in the program $(1) (test/mod_names.list): among its dynamic symbols, and SDL 3 one of its
# libraries, as x86-64's check holds its program to them
define mac_mod_names
names=$$(nm -D --defined-only $(1) | awk '{print $$NF}'); bad=0; \
for n in $$(grep -v '^#' test/mod_names.list); do \
  echo "$$names" | grep -qx "$$n" || { echo "$(1) (arm64) does not export $$n, which a mod looks up by name"; bad=1; }; \
done; \
readelf -d $(1) | grep -q 'NEEDED.*libSDL3\.so' || { echo "$(1) (arm64) does not load SDL 3 as its own library"; bad=1; }; \
[ $$bad = 0 ] || exit 1; \
echo "the names a mod looks up: $$(grep -vc '^#' test/mod_names.list) exported, SDL 3 among the program's libraries"; \
$(call mac_libm,$(1))
endef

# The maths library: the system's, loaded (NEEDED libm.so.6), not linked in from libm.a. A linker that finds no
# libm.so it can open (a sysroot's link to an absolute path) takes libm.a without a word, and with -rdynamic the
# program then gives its copy of libm's functions to every library in the process, the system's libm's in place.
# A few of the functions the program calls stand for the rest.
LIBM_NAMES = cos|sin|pow|exp|log|lround|floorf|expf
define mac_libm
readelf -d $(1) | grep -q 'NEEDED.*\[libm\.so\.6\]' || { echo "$(1) (arm64) does not load the system's maths library (libm.so.6): linked from libm.a?"; exit 1; }; \
libm=$$(nm -D --defined-only $(1) | awk '{print $$NF}' | grep -xE '$(LIBM_NAMES)' | tr '\n' ' '); \
[ -z "$$libm" ] || { echo "$(1) (arm64) has libm's functions of its own ($$libm): linked from libm.a"; exit 1; }; \
echo "the maths library: the system's, loaded, none of its functions the program's own"
endef

# --- mac-library-check --------------------------------------------------------------------------------------------
# The translation of the game's own video library and the runtime's loading of it, on a made-up library, built with
# $(CC) (its Python has to have capstone: PYTHON, or it says it skipped)
mac-library-check:
	CC="$(CC)" $(PYTHON) -B ../tools/ws7/recomp/library/test_library.py

check: mac-check mac-library-check mac-init-check mac-video-check mac-libraries-check

.PHONY: mac mac-check mac-init-check mac-init-run mac-library-check mac-video-check mac-libraries-check mac-libraries-run
endif
endif
