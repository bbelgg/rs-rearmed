# Learn & Play's program on Linux (x86-64 and arm64), included by linux/Makefile: everything of it but the game,
# built here without the game, as one relocatable object the setup links with the translated game (stage 3).
#
#   make -C linux lp        build/linux/learn-play/lp-host.o, its C runtime lp-crt.o and lp-link.sh beside it
#   make -C linux check-lp-d3dx     the native D3DX (win32_d3dx*.c) on a made-up effect. make check runs it too
#   make -C linux check-lp-program  the program linked with no game (lp/test/lp_nogame.c): its start, the network guard
#                           and its filter first; and the names a mod looks up in it. make check runs it
#   make -C linux check-lp-bink  the videos, played through the game's bink2w32 imports. make check runs it
#   make -C linux check-lp-menu     Adv Display Settings' rows, the native half's against the overlay's. make check runs
#                           it too
#   make -C linux check-lp-crt      its C runtime, lp-crt.o, where the build has it: what it answers against what
#                           Microsoft's did. make check runs it too
#   make -C linux lp-check  check-lp-program, check-lp-menu and the window's test, which needs a graphics driver
#
# lp-host.o is one `ld -r` of the app (win-x86/app: lp_main.c, lp_screen.c, lp_settings.c; lp/: its window, its start
# and the D3D9 context's hand-over), the SDL and OpenGL code it shares with the Mac game's shell (src/: the keys, the
# window's screen, the scaling passes, a mod's colour grade), the Mac shell's C half (the overlay API for mods and the
# scroll steps), the Win32 seam and the D3D9 layer, the online layer, the built-in fixes the games share, the 32-bit
# runtime with Learn & Play's names (tools/targets win-x86), the 32-bit Steam face and the network guard. Not an
# archive: a member only mods call by name (the overlay API, rs_window_screen, rs_picture_grade, the runtime's rc_*)
# would never be pulled in from one. Its sound is LP_SOUND_OBJ (linux/Makefile): the audio layer, its host on this
# edition's sound and what that takes of the Darwin layer; where there is no ALSA to build with, lp_nosound.c.
ifneq ($(SDL_LIBS),)
OBJCOPY ?= objcopy
LPO = $(OUT)/lp
LPDIR = $(OUT)/learn-play
LP_TGT = $(LPO)/target
LP_SDL_CFLAGS := $(shell pkg-config --cflags sdl3)
# (as the seam's tests build it on Linux: the Darwin names it uses from compat/; -fno-omit-frame-pointer for the crash
# report's frame chain, lp_host_fault; -ffp-contract=off, as the translated game has it: on arm64 a product and a sum
# would become one instruction that rounds once, and what is native of the engine rounds twice, as the game does)
LP_CFLAGS = -std=gnu11 -O2 -g -fPIE -fno-omit-frame-pointer -ffp-contract=off -Wall -Wno-unused-parameter -Wno-comment \
    -Wno-format-truncation -Wno-missing-field-initializers -Wno-unused-result -fno-strict-aliasing -pthread \
    -D_GNU_SOURCE -DRC_GUEST32 \
    -DLP_VERSION='"$(APP_VERSION)"' $(LP_SDL_CFLAGS) -Icompat -include compat/rs_linux.h -I$(LP_TGT) -I$(RUNTIME) \
    -I$(LP)/shims -I$(LP)/shims/d3d9 -I$(OVERRIDES)/mods -I$(LP)/app -I$(OGL)/src -I$(PLATFORM)/include -I../shims/include -Ilp -Isrc
APP_VERSION ?= $(shell cat ../VERSION)

LP_APP_SRC = $(LP)/app/lp_main.c $(LP)/app/lp_screen.c $(LP)/app/lp_settings.c lp/lp_window.c lp/lp_host.c \
    lp/d3d9_ctx_egl.c
LP_SHARED_SRC = src/sdl_keys.c src/sdl_screen.c src/frame_wait.c src/gl_pass.c src/upscale.c src/picture_grade.c src/overlay_text.c \
    $(PLATFORM)/src/rsp_overlay.c $(PLATFORM)/src/rsp_overlay_text.c $(PLATFORM)/src/rsp_logic.c
LP_SEAM_SRC = $(sort $(wildcard $(LP)/shims/win32_*.c)) $(sort $(wildcard $(LP)/shims/d3d9/*.c)) $(LP)/online/online32.c
# (players*.c: a third and a fourth player, RS_MODS_PLAYERS, every one of them, as build_shims.sh has them on the Mac)
# (sevenzip: the 7-Zip archives of a start, over the LZMA SDK's decoder, linux/Makefile's LZMA_OBJ)
LP_FIXES = mods_shared framerate note_timing guitar_delay menu_options_common sevenzip game_state song_chart chart_sng chart_edit highway highway_view highway_parts highway_colours play_speed player_info player_choice scene_draw mods_common mod_keys mod_buttons mod_settings feed \
    $(patsubst $(OVERRIDES)/mods/%.c,%,$(sort $(wildcard $(OVERRIDES)/mods/players*.c)))
# (the game's encryption, win32_crypto.c: the Mac app's source of it, shims/game's)
LP_CRYPTO = crypto_aes crypto_bn crypto_dsa
LP_RT = rc32_mem rc32_image rc32_main rc32_teb rc32_seh rc32_wrappers rc32_hook rc_hook rc_mods rc_mid rc_file \
    rc_asset rc_7z rc_psarc rc_folder
LP_OBJ = $(patsubst %.c,$(LPO)/%.o,$(notdir $(LP_APP_SRC) $(LP_SHARED_SRC) $(LP_SEAM_SRC))) \
    $(LP_FIXES:%=$(LPO)/fix_%.o) $(LP_CRYPTO:%=$(LPO)/%.o) $(LZMA_OBJ) $(LP_RT:%=$(LPO)/rt_%.o) $(LPO)/rt_rc_target.o $(LPO)/pffft.o \
    $(LPO)/steam/steam32.o $(LPO)/steam/steam32_host.o $(LPO)/steam/macstub_shim.o \
    $(OUT)/native/netguard.o $(OUT)/native/ak_vorbis.o $(KISSFFT_LIB) $(OUT)/shims/compat.o
LP_SOUND_OBJ ?=

# Its C runtime, lp-crt.o: Wine's msvcr100 and msvcp100 (win-x86/crt/wine), their translated code compiled and their two
# files in it (lp_crt.c). The setup links it in the place of Microsoft's two, which it then needn't get. It is made from
# lp-crt.tar.xz: the one in build/crt, which has to be the one target.toml names, or any with LP_CRT=FILE. With LP_CRT= or
# without the file there is no lp-crt.o, and the setup gets Microsoft's, as with its LP_MSCRT=1.
LP_CRT ?= $(wildcard ../build/crt/lp-crt.tar.xz)
ifneq ($(LP_CRT),)
LP_CRT_O = $(LPDIR)/lp-crt.o
LP_CRT_SUM := $(firstword $(shell sha256sum "$(LP_CRT)"))
LP_CRT_WANT := $(if $(filter file,$(origin LP_CRT)),$(shell sed -n 's/^lp_crt_sha256 = "\(.*\)"/\1/p' $(TARGET)/win-x86/target.toml))
LP_CRT_ID := $(shell echo $(LP_CRT_SUM) | cut -c1-12)
LP_CRT_DIR = $(LPO)/crt-$(LP_CRT_ID)
LP_CRT_OBJ := $(patsubst lp-crt/%.c,$(LP_CRT_DIR)/lp-crt/%.o,$(filter %.c,$(shell tar -tf "$(LP_CRT)")))
endif

vpath %.c $(LP)/app lp src $(PLATFORM)/src $(LP)/shims $(LP)/shims/d3d9 $(LP)/online

$(LP_TGT)/rc_target_names.h: $(TARGET)/targets.py $(wildcard $(TARGET)/win-x86/*) $(wildcard $(TARGET)/names/*)
	@mkdir -p $(LP_TGT)
	$(PYTHON) -I $(TARGET)/targets.py gen --target win-x86 $(LP_TGT) >/dev/null
$(LP_TGT)/rc_target.c: $(LP_TGT)/rc_target_names.h
$(LPO)/overlay_text.o: LP_CFLAGS += $(TEXT_CFLAGS)
LP_H = $(wildcard $(LP)/shims/*.h $(LP)/shims/d3d9/*.h $(LP)/app/*.h lp/*.h src/rsl.h src/rsl_sdl.h src/gl_pass.h \
    $(OGL)/src/rs_gfx.h $(PLATFORM)/include/*.h $(OVERRIDES)/mods/json_values.h) $(BINK)/bink2_abi.h
# (rsp_overlay.c keeps Apple's form of two calls, which libRSOpenGL has, as on the Mac: the overlay draws into the back
# buffer at Present with the game's own OpenGL, and the program has no system library of OpenGL's)
$(LPO)/%.o: %.c $(LP_H) $(LP_TGT)/rc_target_names.h
	@mkdir -p $(LPO)
	$(CC) $(LP_CFLAGS) -c -o $@ $<
# the built-in fixes the games share, built as a mod is, by the game's names at run time (as build_shims.sh)
$(LPO)/fix_%.o: $(OVERRIDES)/mods/%.c $(wildcard $(OVERRIDES)/mods/*.h)
	@mkdir -p $(LPO)
	$(CC) -std=gnu11 -O2 -g -fPIE -fno-omit-frame-pointer -Wall -Wno-unused-parameter -Wno-format-truncation -pthread \
	    -D_GNU_SOURCE $(LP_FIX_CFLAGS) -Icompat -include compat/rs_linux.h -I$(RUNTIME) -I$(OVERRIDES) -I$(PLATFORM)/include -I../shims/include -c -o $@ $<
$(LPO)/fix_sevenzip.o: LP_FIX_CFLAGS = $(SEVENZIP_CFLAGS)
$(LPO)/fix_sevenzip.o: $(wildcard $(LZMA)/C/*.h) $(ZLIBNG)/lib/libz.a
# (rc_hook.c and rc_mid.c at -O0, as linux/Makefile builds them: each has weak, constant defaults for the tables the
# translated game gives it, the hook points' among them; optimizing, gcc reads a default's value where it is used, and
# the game's hook points would number none)
$(LPO)/rt_rc_hook.o $(LPO)/rt_rc_mid.o: LP_RT_OPT = -O0
$(LPO)/rt_%.o: $(RUNTIME)/%.c $(wildcard $(RUNTIME)/*.h $(RUNTIME)/*.inc) $(LP_TGT)/rc_target_names.h
	@mkdir -p $(LPO)
	$(CC) -std=gnu11 $(or $(LP_RT_OPT),-O2) -g -fPIE -fno-omit-frame-pointer -w -pthread -D_GNU_SOURCE -DRC_GUEST32 -Icompat \
	    -include compat/rs_linux.h $(LP_RT_INC) -I$(RUNTIME) -I$(LP_TGT) -c -o $@ $<
# (what reads the game's archives for the edits mods make of its files, rc_asset.h: over zlib-ng, and with the AES of the
# Mac game's program, crypto_aes.o)
$(LPO)/rt_rc_7z.o $(LPO)/rt_rc_psarc.o: LP_RT_INC = -I$(ZLIBNG)/include -I../shims/game/include
$(LPO)/rt_rc_7z.o $(LPO)/rt_rc_psarc.o: $(ZLIBNG)/lib/libz.a
$(LPO)/rt_rc_target.o: $(LP_TGT)/rc_target.c
	$(CC) -std=gnu11 -O2 -g -fPIE -w -DRC_GUEST32 -I$(RUNTIME) -I$(LP_TGT) -c -o $@ $<
# the 32-bit Steam face (win-x86/shims/steam: its own Makefile, with the host's compilers; one run of it makes all three)
$(LPO)/steam/steam32.o $(LPO)/steam/steam32_host.o $(LPO)/steam/macstub_shim.o &: \
    $(wildcard $(LP)/shims/steam/*.c $(LP)/shims/steam/*.cpp $(LP)/shims/steam/*.h $(STEAM)/*.cpp $(STEAM)/*.h) \
    $(LP)/shims/win32_guestobj.h
	$(MAKE) -s -C $(LP)/shims/steam OUT=$(abspath $(LPO))/steam CC="$(CC) -fPIE" CXX="$(CXX) -fPIE" $(abspath $(LPO))/steam/libsteam32.a

$(LPO)/win32_crypto.o: LP_CFLAGS += -I$(GAME)/include
$(LPO)/win32_crypto.o: $(GAME)/include/rs_crypto.h
$(LP_CRYPTO:%=$(LPO)/%.o): $(LPO)/%.o: $(GAME)/src/%.c $(GAME)/src/crypto_internal.h $(GAME)/include/rs_crypto.h
	@mkdir -p $(LPO)
	$(CC) -std=gnu11 -O2 -g -fPIE -fno-omit-frame-pointer -Wall -Wextra -pthread -D_GNU_SOURCE -Icompat -include compat/rs_linux.h \
	    -I$(GAME)/include -c -o $@ $<
# (the game's compress2 is zlib-ng's, win32_zlib.c: the members of its library that it takes, its names all rs_z_*)
$(LPO)/win32_zlib.o: LP_CFLAGS += -I$(ZLIBNG)/include
$(LPO)/win32_zlib.o: $(ZLIBNG)/lib/libz.a
# (the note detection's spectra are PFFFT's, win32_spectrum.c, as the Mac game's under vDSP: a build of its own with its
# names hidden, as the program's are what a mod's library is given first)
$(LPO)/win32_spectrum.o: LP_CFLAGS += -I$(PFFFT)
$(LPO)/pffft.o: $(PFFFT)/pffft.c $(PFFFT)/pffft.h
	@mkdir -p $(LPO)
	$(CC) -std=gnu11 -O2 -g -fPIE -fvisibility=hidden -c -o $@ $<
# (the sound engine's half of mixing at the last moment: the audio layer's headers)
$(LPO)/win32_lastmoment.o: LP_CFLAGS += -I$(POLICY)
# (its PNG and JPEG pictures are libpng's and libjpeg-turbo's, the Mac game's on Linux: linux/Makefile, PICTURES)
$(LPO)/win32_png.o $(LPO)/win32_jpeg.o: LP_CFLAGS += -DLP_PICTURES $(PICTURES_CFLAGS)
$(LPO)/win32_png.o $(LPO)/win32_jpeg.o: $(PICTURES)/lib/libpictures.a
# (its Vorbis decoder is the one the Mac game has here: linux/Makefile, VORBIS_OBJ)
$(LPO)/win32_vorbis.o: LP_CFLAGS += -DLP_VORBIS -I$(GAME)/include
# (and its sound engine's FFT: KISSFFT)
$(LPO)/win32_kissfft.o: LP_CFLAGS += -DLP_KISSFFT -I$(KISSFFT)
$(LPO)/win32_vorbis.o: $(GAME)/include/rs_vorbis.h $(GAME)/include/rs_vorbis_game.h
$(LPDIR)/lp-host.o: $(LP_OBJ) $(or $(LP_SOUND_OBJ),$(LPO)/lp_nosound.o) $(PICTURES)/lib/libpictures.a $(ZLIBNG)/lib/libz.a
	@mkdir -p $(LPDIR)
	$(LD) -r -o $@ $^
$(LPDIR)/lp-link.sh: lp/lp-link.sh
	@mkdir -p $(LPDIR)
	cp $< $@
# what the setup compiles and links with when it brings its own compiler (lp-sysroot.sh)
$(LPDIR)/sysroot/.made: lp/lp-sysroot.sh
	CC="$(CC)" sh lp/lp-sysroot.sh $(LPDIR)/sysroot
	touch $@
ifneq ($(LP_CRT),)
$(LP_CRT_DIR)/.made: | $(LPO)/crt.sum
	mkdir -p $(LP_CRT_DIR)
	tar -xf "$(LP_CRT)" --no-same-owner -C $(LP_CRT_DIR)
	touch $@
# (as the setup compiles the game's, gen_image.py's write_ninja: x86's order of memory accesses among them)
$(LP_CRT_OBJ): %.o: $(LP_CRT_DIR)/.made $(wildcard $(RUNTIME)/*.h)
	$(CC) -O2 -w -fPIE -fno-strict-aliasing -ffp-contract=off -DRC_GUEST32 -DRC_MO_TSO -I$(RUNTIME) -I$(@D) -c -o $@ $*.c
$(LP_CRT_DIR)/lp_crt.o: $(LP)/crt/wine/lp_crt.c $(LP_CRT_DIR)/.made
	wine=$$(sed -n 's/.* built from \(Wine [0-9.]*[0-9]\).*/\1/p' $(LP_CRT_DIR)/lp-crt/README.txt) && $(CC) -O2 -Wall -fPIE \
	    -DLP_CRT_DIR='"$(LP_CRT_DIR)/lp-crt"' -DLP_CRT_NAME="\"$$wine's (lp-crt.tar.xz $(LP_CRT_ID))\"" -c -o $@ $<
$(LP_CRT_O): $(LP_CRT_OBJ) $(LP_CRT_DIR)/lp_crt.o $(LPO)/crt.sum
	@mkdir -p $(LPDIR)
	$(LD) -r -o $@ $(LP_CRT_OBJ) $(LP_CRT_DIR)/lp_crt.o
else
lp: no-lp-crt
no-lp-crt:
	@echo "no lp-crt.tar.xz (win-x86/crt/wine/make.sh): Learn & Play's setup will get Microsoft's C runtime"
	@if [ -e $(LPDIR)/lp-crt.o ]; then echo "($(LPDIR)/lp-crt.o is an earlier build's: a setup from this folder takes it, an AppImage doesn't)"; fi
endif
# (another file, or none, is another program, whatever the files' dates; and at each build the file has to be the one of
# target.toml, which an update may have changed)
$(LPO)/crt.sum: FORCE
	@[ -z "$(LP_CRT_WANT)" ] || [ "$(LP_CRT_WANT)" = "$(LP_CRT_SUM)" ] || { \
	  echo "$(LP_CRT) is not the one of tools/targets/win-x86/target.toml (SHA-256 $(LP_CRT_SUM), not $(LP_CRT_WANT)):"; \
	  echo "make that one with win-x86/crt/wine/make.sh, or take this one all the same with LP_CRT=$(LP_CRT)"; exit 1; }
	@mkdir -p $(LPO); echo "$(LP_CRT_SUM)" | cmp -s - $@ || echo "$(LP_CRT_SUM)" > $@
FORCE:
lp: $(LPDIR)/lp-host.o $(LP_CRT_O) $(LPDIR)/lp-link.sh $(LPDIR)/sysroot/.made

# --- lp-check -----------------------------------------------------------------------------------------------------
# The program linked as lp-link.sh links it, with no game: lp_nogame.c's empty modules in the game's place, a stand-in
# for each of the game's functions lp-host.o calls by name (its W_ names: they abort), and lp-crt.o. Beside the sound
# servers' modules, as the program is in the AppImage's folder.
$(LPO)/nogame_calls.c: $(LPDIR)/lp-host.o
	nm -u $< | awk 'BEGIN {print "void lp_nogame_call(const char *name);"} \
	  $$2 ~ /^[WF]_[0-9a-f]+$$/ {print "void " $$2 "(void *c) { (void)c; lp_nogame_call(\"" $$2 "\"); }"}' > $@
LP_NOGAME_OBJ = $(LPO)/test_lp_nogame.o $(LPO)/nogame_calls.o $(LP_CRT_O)
$(LPO)/test_%.o: lp/test/%.c $(LP_H)
	$(CC) $(LP_CFLAGS) -c -o $@ $<
$(LPO)/nogame_calls.o: $(LPO)/nogame_calls.c
	$(CC) -fPIE -c -o $@ $<
$(LPO)/rs2014_lp: $(LPDIR)/lp-host.o $(LP_NOGAME_OBJ) $(LPO)/crt.sum lp/lp-link.sh $(LP_TEST_MODULES) | gl
	CC="$(CC)" LP_LIBS=$(abspath $(OUT)) LP_SOUND_LIBS="$(if $(LP_SOUND_OBJ),-l:libasound.so.2)" \
	    sh lp/lp-link.sh $@ $(LPDIR)/lp-host.o $(LP_NOGAME_OBJ)
	cp $(OUT)/libRSOpenGL.so $(OUT)/libRSSystemGL.so $(LPO)/

# The window's test: lp_window.c on the main thread, the game's thread making the device's context over it and
# presenting, with the input layer (win32_input.c) as the game has it, and the context handed between threads
# (d3d9_ctx_egl.c). Under SDL's offscreen driver always, and under xvfb-run (X11) where it is there, which checks the
# pictures.
LP_WT_SRC = lp/test/lp_window_test.c lp/test/lp_window_hand.c lp/lp_window.c lp/d3d9_ctx_egl.c $(LP)/app/lp_screen.c $(LP)/shims/win32_input.c src/sdl_keys.c \
    src/sdl_screen.c src/frame_wait.c src/gl_pass.c src/upscale.c src/picture_grade.c $(PLATFORM)/src/rsp_logic.c \
    $(RUNTIME)/rc32_mem.c $(RUNTIME)/rc32_teb.c $(RUNTIME)/rc32_image.c $(RUNTIME)/rc32_seh.c $(RUNTIME)/rc_file.c
$(LPO)/lp_window_test: $(LP_WT_SRC) $(LP_H) $(LP_TGT)/rc_target_names.h | gl
	$(CC) $(LP_CFLAGS) -w -I$(GLDIR) $(LP_WT_SRC) $(OUT)/shims/compat.o -o $@ $(SDL_LIBS:-lGL=) -L$(OUT) -lRSOpenGL \
	    -Wl,-rpath,'$$ORIGIN/..' -Wl,--wrap=rsl_display_refresh -ldl -lm -pthread

# Adv Display Settings' rows: the native half's list (the built-in fix as lp-host.o has it), Learn & Play's and the Mac
# game's, against the overlay's for each (cache_overlay.py on Linux: LP_LINUX_MENU_OPTIONS, LINUX_MENU_OPTIONS). A
# target of its own, which make check runs too (the AppImage's build, and so the Tests workflow's), as it needs neither
# the program nor a window: a change to one list and not the other fails there
$(LPO)/lp_menu_list: lp/test/lp_menu_list.c $(LPO)/fix_menu_options_common.o
	$(CC) -std=gnu11 -Wall -I$(OVERRIDES)/mods -o $@ $^ -lm
LP_MENU_ROWS = $(PYTHON) -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import cache_overlay as co; \
    print("\n".join(o[0] for o in getattr(co, sys.argv[2])))' ../tools/play-native
check-lp-menu: $(LPO)/lp_menu_list
	@for g in "lp LP_LINUX_MENU_OPTIONS" "mac LINUX_MENU_OPTIONS"; do set -- $$g; \
	   native=$$($(LPO)/lp_menu_list $$1) && overlay=$$($(LP_MENU_ROWS) $$2) || exit 1; \
	   [ "$$native" = "$$overlay" ] || { echo "Adv Display Settings ($$1): the native rows"; echo "$$native"; \
	     echo "and the overlay's ($$2)"; echo "$$overlay"; exit 1; }; \
	   echo "Adv Display Settings ($$1): the native half and the overlay have the same $$(echo "$$native" | wc -l) rows"; \
	   for d in "0 16X" "16 16X" "1 1X"; do shown=$$(env -u RS_METAL_ANISO $(LPO)/lp_menu_list $$1 $${d% *}) || exit 1; \
	     [ "$$shown" = "$${d#* }" ] || { echo "a TEXTURE FILTERING default of $${d% *} shows as $$shown"; exit 1; }; done; \
	 done
check: check-lp-menu

# The window's size as the game's resolution, with no game: win32_overrides.c compiled into the test, which has the calls
# into the game in its hand. In make check, as it needs no window.
$(LPO)/lp_resize_test: lp/test/lp_resize_test.c $(LP)/shims/win32_overrides.c $(OUT)/shims/compat.o $(LP_H) $(LP_TGT)/rc_target_names.h
	@mkdir -p $(LPO)
	$(CC) $(LP_CFLAGS) -w $< $(RUNTIME)/rc32_mem.c $(OUT)/shims/compat.o -o $@ -Wl,--unresolved-symbols=ignore-all -lm -pthread
check-lp-resize: $(LPO)/lp_resize_test
	$(LPO)/lp_resize_test 2>/dev/null || { $(LPO)/lp_resize_test; exit 1; }
check: check-lp-resize
# The C runtime, lp-crt.o: its answers have to be Microsoft's, which the test has written down
# (win-x86/crt/tests/pair_answers.txt)
ifneq ($(LP_CRT),)
check-lp-crt: $(LP_CRT_O)
	CC="$(CC)" $(PYTHON) $(LP)/crt/tests/pair.py --built $(LP_CRT_O) "$(LP_CRT)" $(LPO)/crt
else
check-lp-crt:
	@echo "Learn & Play's C runtime: not checked, there is no lp-crt.tar.xz (win-x86/crt/wine/make.sh)"
endif
check: check-lp-crt

LP_CHECK_HOME = $(abspath $(LPO))/check-home
lp-check: $(LPO)/lp_window_test check-lp-program check-lp-menu check-lp-resize
	$(CC) -Wall -I$(LP)/app $(LP)/test/lp_screen_test.c $(LP)/app/lp_screen.c -o $(LPO)/lp_screen_test -lm && $(LPO)/lp_screen_test
	@# (its log, a line a frame, in lp_window_test.log, shown when it fails)
	env -u RS_GL_BACKEND SDL_VIDEODRIVER=offscreen RS_GL_CHECK=1 $(LPO)/lp_window_test 2>$(LPO)/lp_window_test.log \
	  || { cat $(LPO)/lp_window_test.log; exit 1; }
	env -u RS_GL_BACKEND SDL_VIDEODRIVER=offscreen RS_GL_CHECK=1 $(LPO)/lp_window_test rate 2>$(LPO)/lp_window_test.log \
	  || { cat $(LPO)/lp_window_test.log; exit 1; }
	@if command -v xvfb-run >/dev/null; then \
	   echo "SDL_VIDEODRIVER=x11 xvfb-run $(LPO)/lp_window_test pictures"; \
	   env -u RS_GL_BACKEND -u WAYLAND_DISPLAY SDL_VIDEODRIVER=x11 RS_GL_CHECK=1 \
	     xvfb-run -a -s '-screen 0 1920x1080x24' sh -c '"$$0" pictures 2>"$$1"' $(LPO)/lp_window_test $(LPO)/lp_window_test.log \
	     || { cat $(LPO)/lp_window_test.log; exit 1; }; \
	 else echo "no xvfb-run: the window's pictures not checked"; fi
	@# (an X server of the test's own, which it ends: the display's number is the server's choice)
	@if command -v Xvfb >/dev/null; then \
	   echo "SDL_VIDEODRIVER=x11 $(LPO)/lp_window_test lost: the X server ends while the game runs"; \
	   rm -f $(LPO)/lost.display; Xvfb -displayfd 3 -screen 0 1920x1080x24 3>$(LPO)/lost.display >/dev/null 2>&1 & x=$$!; \
	   for k in 1 2 3 4 5 6 7 8 9 10; do [ -s $(LPO)/lost.display ] && break; sleep 0.5; done; \
	   env -u RS_GL_BACKEND -u WAYLAND_DISPLAY DISPLAY=:$$(cat $(LPO)/lost.display) SDL_VIDEODRIVER=x11 \
	     $(LPO)/lp_window_test lost $$x 2>$(LPO)/lp_window_test.log; rc=$$?; kill $$x 2>/dev/null; \
	   [ $$rc = 0 ] || { cat $(LPO)/lp_window_test.log; echo "exit $$rc"; exit 1; }; \
	 else echo "no Xvfb: the X server's end not checked"; fi

# (in make check, so that the AppImage's build and the Tests workflow's link it: a player's PC links the same objects
# with the translated game, at the end of a long build)
check-lp-program: $(LPO)/rs2014_lp lp/test/lp_mod_names.list
	@# The start, with no display and no game: the guard and its filter first, its log, the sound after them (a sound
	@# server, else ALSA; else none), then no image to map. Without RS_AUDIO, as RS_AUDIO=silent chooses no sound and
	@# says nothing of it; choosing plays nothing, and there is no game to play anything
	@rm -rf $(LP_CHECK_HOME) && mkdir -p $(LP_CHECK_HOME)
	@out=$$(env -u DISPLAY -u WAYLAND_DISPLAY -u LP_HOME -u LP_IMAGE -u LP_GAME_DIR -u LP_DLL_DIR -u LP_LOG_TO -u RS_AUDIO \
	   RS_NATIVE_HOME=$(LP_CHECK_HOME) LP_OFFSCREEN=1 $(LPO)/rs2014_lp 2>&1); rc=$$?; echo "$$out" | sed 's/^/  | /'; \
	 [ $$rc = 1 ] || { echo "the start without a game: exit $$rc, not 1"; exit 1; }; \
	 echo "$$out" | grep -q 'network guard' || { echo "no line of the network guard's"; exit 1; }; \
	 g=$$(echo "$$out" | grep -n -m1 'network guard' | cut -d: -f1); a=$$(echo "$$out" | grep -n -m1 '^\[audio\]' | cut -d: -f1); \
	 [ -n "$$a" ] && [ "$$a" -gt "$$g" ] || { echo "no line of the sound's after the network guard's"; exit 1; }; \
	 echo "$$out" | grep -q "C runtime: $(if $(LP_CRT),Wine,Microsoft)" || { echo "no line of the C runtime's, or another's"; exit 1; }; \
	 echo "$$out" | grep -q 'cannot map' || { echo "no 'cannot map'"; exit 1; }; \
	 [ -f $(LP_CHECK_HOME)/learn-play/logs/netguard.log ] || { echo "no logs/netguard.log in the home"; exit 1; }; \
	 echo "the start without a game: the guard first, its log in the home, the sound after it, exit 1 at the image"
	@# Installed (the program in <home>/image), with no game copy: the copy's message, exit 1
	@rm -rf $(LP_CHECK_HOME) && mkdir -p $(LP_CHECK_HOME)/learn-play/image && \
	 cp $(LPO)/rs2014_lp $(LPO)/libRSOpenGL.so $(LPO)/libRSSystemGL.so $(LP_CHECK_HOME)/learn-play/image/ && \
	 out=$$(env -u DISPLAY -u WAYLAND_DISPLAY -u LP_HOME -u LP_IMAGE -u LP_GAME_DIR -u LP_DLL_DIR -u LP_LOG_TO \
	   RS_NATIVE_HOME=$(LP_CHECK_HOME) LP_OFFSCREEN=1 $(LP_CHECK_HOME)/learn-play/image/rs2014_lp 2>&1); rc=$$?; \
	 echo "$$out" | sed 's/^/  | /'; \
	 [ $$rc = 1 ] || { echo "installed without the game's copy: exit $$rc, not 1"; exit 1; }; \
	 echo "$$out" | grep -q 'no copy of the game files' || { echo "no message about the game's copy"; exit 1; }; \
	 echo "installed without the game's copy: its message, exit 1"
	@rm -rf $(LP_CHECK_HOME)
	@# the names a mod looks up in the program (lp/test/lp_mod_names.list; the render API's in libRSOpenGL.so, its
	@# library), the program's names each sound server's module finds in it, and SDL 3 its library
	@names=$$(nm -D --defined-only $(LPO)/rs2014_lp | awk '{print $$NF}'); bad=0; \
	 gl=$$(nm -D --defined-only $(LPO)/libRSOpenGL.so | awk '{print $$NF}'); \
	 for n in $$(grep -v '^#' lp/test/lp_mod_names.list); do \
	   case $$n in \
	   libRSOpenGL.so:*) echo "$$gl" | grep -qx "$${n#*:}" || { echo "libRSOpenGL.so does not export $${n#*:}, which a mod looks up by name"; bad=1; } ;; \
	   *) echo "$$names" | grep -qx "$$n" || { echo "rs2014_lp does not export $$n, which a mod looks up by name"; bad=1; } ;; \
	   esac; \
	 done; \
	 readelf -d $(LPO)/rs2014_lp | grep -q 'NEEDED.*libRSOpenGL\.so' || { echo "rs2014_lp does not load libRSOpenGL.so"; bad=1; }; \
	 for m in $(AUDIO_MODULES); do \
	   for n in $$(nm -D --undefined-only $$m | awk '{print $$NF}' | grep -E '^(rs_|rsl_|dw_)'); do \
	     echo "$$names" | grep -qx "$$n" || { echo "rs2014_lp does not export $$n, which $$(basename $$m) needs"; bad=1; }; \
	   done; \
	 done; \
	 readelf -d $(LPO)/rs2014_lp | grep -q 'NEEDED.*libSDL3\.so' || { echo "rs2014_lp does not load SDL 3"; bad=1; }; \
	 [ $$bad = 0 ] && echo "the names a mod looks up in Learn & Play's: $$(grep -vc '^#' lp/test/lp_mod_names.list) exported, and what the sound modules ($(words $(AUDIO_MODULES))) need; SDL 3 among its libraries"

check: check-lp-program

# The native D3DX, by its own test of the seam's suite (win-x86/shims/tests)
check-lp-d3dx:
	$(MAKE) -s -C $(LP)/shims/tests CC="$(CC)" OUT=$(abspath $(LPO))/shims $(abspath $(LPO))/shims/test_d3dx
	@# (without its leak check, which needs ptrace: a build container may not have it, and qemu-user hasn't)
	ASAN_OPTIONS=detect_leaks=0 $(LPO)/shims/test_d3dx
check: check-lp-d3dx

# The videos, as the game plays them through its bink2w32 imports (win-x86/shims/win32_bink.c), without the game: the
# made-up ones (shims/bink/test/made_up.py), read by a reader of the test's own. The probe is the program's objects with
# its own main; with the DLL's translation too it compares the two players (win-x86/bink/tests/build.sh)
$(LPO)/lp-host-nomain.o: $(LPDIR)/lp-host.o
	$(OBJCOPY) --redefine-sym main=lp_program_main $< $@
$(LPO)/bink_probe $(LPO)/bink_probe_dll: $(LP)/bink/tests/bink_probe.c $(LPO)/lp-host-nomain.o $(LP_NOGAME_OBJ) $(LPO)/crt.sum $(OUT)/libRSBink.so | gl
	$(CC) $(LP_CFLAGS) -pie -rdynamic -o $@ $< $(LPO)/lp-host-nomain.o $(LP_NOGAME_OBJ) $(BINK_PROBE_DLL) -L$(OUT) -lRSOpenGL \
	    -l:libSDL3.so.0 $(if $(LP_SOUND_OBJ),-l:libasound.so.2) -l:libstdc++.so.6 -lz -ldl -lm -pthread -Wl,-rpath,'$$ORIGIN/..'
check-lp-bink: $(LPO)/bink_probe
	$(PYTHON) -I $(BINK)/test/made_up.py $(LPO)/bink_probe -hash -
check: check-lp-bink

.PHONY: lp lp-check check-lp-menu check-lp-program check-lp-crt check-lp-resize check-lp-d3dx check-lp-bink
endif
