# The C of the Android app, included by linux/Makefile when the compiler is the NDK's: the Linux edition's build has the
# most of it (Learn & Play's lp-host.o, the renderer's two libraries), and here is what is Android's own.
#
#   make -C linux android-lp CC=... CXX=... OUT=...      (android/build_lp.py runs it, with the NDK's tools in CC, CXX,
#   LD
#                                                        and AR, and SDL 3's Android package as pkg-config's sdl3)
#
# $(OUT)/learn-play/lp-host.o, lp-link.sh   everything of Learn & Play's library but the game, linked with it on the
#                                          owner's PC: the Linux edition's, with the app's own C and AAudio in it
# $(OUT)/libRSOpenGL.so, libRSSystemGL.so   the renderer, which the APK carries
# $(OUT)/libRSBink.so                       the videos (shims/bink), which it carries too
# $(OUT)/android/libmain.so                 the APK's own: the app with no game in it (app/rs_android_nogame.c), which
#                                          takes the files from the PC, and says so when there is no game yet
ANDROID_DIR = ../android
ANDROID_OUT = $(OUT)/android
override CC += -I$(abspath $(ANDROID_DIR))/app -I$(abspath $(ANDROID_DIR))/compat
# (a name of its own in each library, by which Android's linker knows it again however it was opened)
ANDROID_SO = -Wl,-soname,$(notdir $@) -Wl,-z,max-page-size=16384 -Wl,--no-undefined
ANDROID_LP_LINK = $(ANDROID_DIR)/learn-play/lp-link.sh
ANDROID_CFLAGS = -std=gnu11 -O2 -g -fPIC -Wall -Wextra -Wno-unused-parameter -Wno-comment $(LP_SDL_CFLAGS) -Icompat -Idarwin -Isrc -I$(POLICY) \
    -I$(PLATFORM)/include
ANDROID_H = $(wildcard $(ANDROID_DIR)/app/*.h $(ANDROID_DIR)/compat/*.h src/rsl*.h darwin/dw*.h)

# In the game's library: the app's native half, its sound and Learn & Play's part
android_names = $(basename $(notdir $(sort $(wildcard $(ANDROID_DIR)/$(1)/*.c))))
ANDROID_APP = $(filter-out rs_android_nogame,$(call android_names,app))
ANDROID_LP_OBJ = $(patsubst %,$(ANDROID_OUT)/%.o,$(ANDROID_APP) $(call android_names,compat) $(call android_names,learn-play))
$(ANDROID_OUT)/lp_watched.o: ANDROID_CFLAGS += -DRC_GUEST32 -I$(RUNTIME)
$(ANDROID_LP_OBJ): $(ANDROID_OUT)/%.o: %.c $(ANDROID_H)
	@mkdir -p $(ANDROID_OUT)
	$(CC) $(ANDROID_CFLAGS) -include compat/rs_linux.h -c -o $@ $<
vpath %.c $(ANDROID_DIR)/app $(ANDROID_DIR)/compat $(ANDROID_DIR)/learn-play

# In the APK's (the logs of its own: the game's last one stays the game's)
ANDROID_NOGAME_OBJ = $(patsubst %,$(ANDROID_OUT)/nogame/%.o,$(ANDROID_APP) rs_android_nogame sdl_keys netguard_linux compat)
$(ANDROID_OUT)/nogame/%.o: ANDROID_DARWIN = -include compat/rs_linux.h
$(ANDROID_OUT)/nogame/netguard_linux.o $(ANDROID_OUT)/nogame/compat.o: ANDROID_DARWIN =
$(ANDROID_NOGAME_OBJ): $(ANDROID_OUT)/nogame/%.o: %.c $(ANDROID_H)
	@mkdir -p $(ANDROID_OUT)/nogame
	$(CC) $(ANDROID_CFLAGS) $(ANDROID_DARWIN) -DRS_ANDROID_NO_GAME -c -o $@ $<
vpath netguard_linux.c $(NETGUARD)
vpath compat.c compat
vpath sdl_keys.c src
$(ANDROID_OUT)/libmain.so: $(ANDROID_NOGAME_OBJ)
	$(CC) -shared $(ANDROID_SO) -o $@ $^ $(SDL_LIBS:-lGL=) -llog -landroid -ldl -lm

android-lp: $(OUT)/learn-play/lp-host.o $(OUT)/learn-play/lp-link.sh $(OUT)/libRSOpenGL.so $(OUT)/libRSSystemGL.so $(OUT)/libRSBink.so \
    $(ANDROID_OUT)/libmain.so
.PHONY: android-lp

# --- the Mac game's ------------------------------------------------------------------------------------------------
#
#   make -C linux android-mac CC=... CXX=... OUT=...     (android/build_mac.py)
#
# $(OUT)/mac-game/   everything of the Mac game's library but the game: the Linux edition's for arm64 (mac/mac.mk), with
#                    the app's own C and AAudio in it, and the GNU C++ library the game was linked with (libstdc++
#                    4.2.1's ABI: shims/libstdcxx/gnu, which the Mac's translated build and iOS take for the same
#                    reason)
# $(OUT)/libCg.so, libsteam_api.so   the Cg and Steam libraries, which the APK carries beside the renderer's two. They
# and
#                    the game's library share one C++ library, the NDK's libc++_shared.so, in the APK too
ANDROID_MAC_LINK = $(ANDROID_DIR)/mac/mac-link.sh
MAC_AST_FLAGS = $(filter --target=%,$(CC)) $(addprefix -isystem,$(filter %/sys/include,$(CC)))  # (OpenGL's headers: build_lp.py)
GNU_CXX = ../shims/libstdcxx/gnu
ANDROID_MAC_NAMES = $(call android_names,mac) lp_settings lp_screen rsp_ios_launch
ANDROID_MAC_OBJ = $(patsubst %,$(ANDROID_OUT)/mac/%.o,$(ANDROID_APP) $(call android_names,compat) $(ANDROID_MAC_NAMES) gnu_stdcxx gnu_throw)
override CC += -I$(abspath $(ANDROID_DIR))/mac $(shell pkg-config --cflags sdl3)
$(ANDROID_OUT)/mac/%.o: %.c $(ANDROID_H) $(wildcard $(ANDROID_DIR)/mac/*.h)
	@mkdir -p $(ANDROID_OUT)/mac
	$(CC) $(ANDROID_CFLAGS) $(ANDROID_MAC_CFLAGS) -include compat/rs_linux.h -c -o $@ $<
# (what the Mac's launcher does before a start, as the iPhone app has it in C)
$(ANDROID_OUT)/mac/rsp_ios_launch.o $(ANDROID_OUT)/mac/mac_android.o: ANDROID_MAC_CFLAGS = -I../win-x86/app \
    -Drs_ios_fail=rs_android_fail -Drs_netguard_init=rs_mac_guard_on
$(ANDROID_OUT)/mac/mac_watched.o: ANDROID_MAC_CFLAGS = -I$(RUNTIME)
vpath %.c $(ANDROID_DIR)/mac
vpath lp_settings.c ../win-x86/app
vpath lp_screen.c ../win-x86/app
vpath rsp_ios_launch.c ../ios/mac
$(ANDROID_OUT)/mac/gnu_stdcxx.o: $(GNU_CXX)/gnu_stdcxx.cpp
	@mkdir -p $(ANDROID_OUT)/mac
	$(CXX) -std=c++17 -O2 -g -fPIC -nostdinc++ -w -c -o $@ $<
$(ANDROID_OUT)/mac/gnu_throw.o: $(GNU_CXX)/gnu_throw.cpp
	@mkdir -p $(ANDROID_OUT)/mac
	$(CXX) -std=c++17 -O2 -g -fPIC -w -c -o $@ $<
$(OUT)/mac-game/mac-host.o: $(ANDROID_MAC_OBJ)
android-mac: $(addprefix $(OUT)/mac-game/,mac-host.o mac-link.sh libz.a modules.txt protos.json) \
    $(addprefix $(OUT)/,libRSOpenGL.so libRSSystemGL.so libRSBink.so libCg.so libsteam_api.so) $(ANDROID_OUT)/libmain.so
.PHONY: android-mac
