# The x86-64 Linux build: the Mac game's own code, loaded and run as it is (docs/linux/DESIGN.md, docs/linux/LOG.md's X1).
#
#   make -C linux           build/linux/rs-rearmed
#   make -C linux check     the Darwin layer's own test; and the game's initializers, when the image is there; and
#                           the Python tests of the setup, the import table and the first run
#
# It needs a C compiler, make and Python, and of the system the C library's headers alone.
#
# On arm64 Linux (aarch64) the Mac game's x86-64 code can't run (docs/linux/ARM64.md), so it builds the parts of the
# games that are translated C: Learn & Play's (lp/lp.mk), and the Mac game's translated program's (`make -C linux
# mac`, mac/mac.mk), whose translation install/mac_build_linux.py makes from the game's decrypted image. The architecture is the compiler's, so a cross compiler (CC='clang --target=aarch64-linux-gnu
# --sysroot=...', with LD=ld.lld) builds for arm64 too.
OUT ?= ../build/linux
PYTHON ?= python3
ANDROID := $(findstring android,$(shell $(CC) -dumpmachine 2>/dev/null))
# (-fPIE: what goes into a position-independent program, as Learn & Play's is, whatever the compiler's default;
# for Android -fPIC, as there it goes into a library the app loads)
PIE = $(if $(ANDROID),-fPIC,-fPIE)
CFLAGS ?= -O2 -g $(PIE)
# GLES=1: with the OpenGL ES 3 layer (gl/gles.c), which Android's build always has. A Linux build has it for the tests
# alone (check-gles), never in a release; in an OUT of its own, as make doesn't see the switch change.
GLES ?= $(if $(ANDROID),1)
GLES_DEF = $(if $(filter 1,$(GLES)),-DRS_GLES)
IMAGE ?= $(or $(RC_IMAGE),../build/steamless/Rocksmith2014_x64_decrypted)

ifneq ($(shell uname -s),Linux)
$(error This builds on Linux, for x86-64 (where the game's code runs as it is) or arm64 (the games translated): see linux/README.md)
endif
ARCH := $(shell $(CC) -dumpmachine 2>/dev/null | cut -d- -f1)
ifeq ($(ARCH),aarch64)
# Plain char is signed on x86-64 and on the Mac's arm64, which the shared sources are written for, and unsigned on
# arm64 Linux: the compilers are told it is signed (every rule here and in lp/lp.mk compiles with $(CC) or $(CXX))
override CC += -fsigned-char
override CXX += -fsigned-char
else ifneq ($(ARCH),x86_64)
$(error This builds for x86-64 Linux or arm64 Linux, not $(ARCH) (the compiler's: $(CC) -dumpmachine): see linux/README.md)
endif

# -fno-strict-aliasing: the layer reads and writes the game's objects through its own types.
ALL_CFLAGS = -std=gnu11 -Wall -Wextra -fno-strict-aliasing -pthread $(CFLAGS) $(ALL_CFLAGS_EXTRA) -Isrc -Idarwin -I$(OUT) -I$(OUT)/target
# libmvec: glibc's vector maths (vForce's vcosf and vpowf, darwin/dw_accelerate.c), a part of glibc on x86-64 (on
# arm64 from glibc 2.38 alone, after Ubuntu 22.04's: the layer calls cosf and powf there)
LIBS = -ldl $(if $(filter x86_64,$(ARCH)),-lmvec) -lm -pthread -lstdc++

LAYER = $(sort $(wildcard darwin/*.c))
SRC = src/main.c src/loader.c src/imports.c src/video.c src/renderer.c $(LAYER)
OBJ = $(SRC:%.c=$(OUT)/%.o)

TARGET = ../tools/targets

# The app's native code that touches the game, from its own sources, against the recompiler runtime's own headers
# (src/direct.c has the runtime's functions as they are where nothing is translated; src/patch.c puts a native
# function in a game function's place). So far the `online` override module: the game stays offline.
RUNTIME = ../tools/ws7/recomp/runtime
OVERRIDES = ../tools/ws7/recomp/overrides
GAME = ../shims/game
NATIVE_CFLAGS = -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-unknown-pragmas -Wno-comment \
    -Wno-missing-field-initializers -Wno-format-truncation -Wno-attributes \
    -fno-strict-aliasing -pthread $(CFLAGS) -Isrc -Icompat -include compat/rs_linux.h -I$(OUT)/target -I$(RUNTIME) \
    -I$(OVERRIDES) -I$(OVERRIDES)/gen -I$(GAME)/include -I../shims/include
NATIVE_OBJ = $(OUT)/native/direct.o $(OUT)/native/patch.o $(OUT)/native/online_glue.o $(OUT)/native/online.o \
    $(OUT)/native/online_stub.o $(OUT)/native/rc_hook.o $(OUT)/native/rc_mid.o $(OUT)/native/rc_target.o $(OUT)/native/compat.o \
    $(OUT)/native/audio_in.o $(OUT)/native/audio_ring.o $(OUT)/native/audio_conv.o $(OUT)/native/audio_ask.o \
    $(OUT)/native/audio_glue.o $(OUT)/native/rc_mods.o \
    $(OUT)/native/rc_file.o $(OUT)/native/netguard.o $(OUT)/native/mods.o $(OUT)/native/native_common.o $(ZLIB_OBJ) \
    $(ASSET_OBJ) $(CRYPTO_OBJ) $(LZMA_OBJ) $(VORBIS_OBJ) $(KISSFFT_OBJ) $(OUT)/native/libraries.o $(OUT)/native/lua_glue.o \
    $(LUA_OBJ) $(TEXT_OBJ) $(ARCHIVE_OBJ) $(JSON_OBJ) $(BUSY:%=$(OUT)/native/%_glue.o) \
    $(MODS_SRC:$(OVERRIDES)/mods/%.c=$(OUT)/native/mods_%.o)
# The game's busiest functions (overrides/src/busy.h): override modules of their own, each native function in front of
# the game's own (RS_NATIVE_ALLOC, _SCENE, _DRAWING, _EFFECTS, _LOOPS, _HIGHWAY, _GLUE, _THINGS, _DETECT).
# mac/mac.mk has them for arm64.
BUSY = alloc scene drawing effects loops highway particles things detect nodes passes
# The built-in fixes (overrides/mods), compiled as they are, with the runtime's hook points (rc_hook.c) and the
# target's tables by name (rc_target.c, which targets.py writes beside rc_target_names.h).
MODS_SRC = $(sort $(wildcard $(OVERRIDES)/mods/*.c))
# (less the ones the Mac game has no counterpart of, `unsupported` in its symbols.map, which the Mac's build leaves out
# too: Learn & Play's alone)
$(OUT)/target/hooks.inc: $(TARGET)/names/hooks.list $(TARGET)/mac-x64/symbols.map
	@mkdir -p $(OUT)/target
	awk 'NR == FNR { if ($$2 == "unsupported") no[$$1] = 1; next } /^[a-z][a-z0-9_]*/ && !($$1 in no) { print "HOOK(" $$1 ")" }' \
	    $(TARGET)/mac-x64/symbols.map $< > $@
# (-O0, and for rc_mid.c below: each has weak, constant defaults for the tables another file gives it, the hook
# points' among them; optimizing, gcc reads a default's value where it is used, and the points would number none.)
$(OUT)/native/rc_hook.o: $(RUNTIME)/rc_hook.c $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -O0 -c -o $@ $<
# (rc_edit_enable there is the translated build's, where an edit group is a switch the translated code reads. The
# x86-64 program has its own, src/patch.c, which asks that one whether the group may go on and then writes the edits;
# arm64's runs the translation, and takes it as it is: linux/mac/mac.mk.)
$(OUT)/native/rc_mid.o: $(RUNTIME)/rc_mid.c $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -O0 $(if $(filter x86_64,$(ARCH)),-Drc_edit_enable=rc_edit_enable_translated) -c -o $@ $<
$(OUT)/native/rc_file.o: $(RUNTIME)/rc_file.c $(RUNTIME)/rc_file.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
$(OUT)/native/rc_mods.o: $(RUNTIME)/rc_mods.c $(RUNTIME)/rc_mods_known.inc $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
$(OUT)/target/mids.inc: gen_mids.py patch-sites.tsv $(TARGET)/mac-x64/mids.map
	@mkdir -p $(OUT)/target
	$(PYTHON) gen_mids.py $@
$(OUT)/target/edits.inc: gen_edits.py patch-edits.tsv $(TARGET)/targets.py $(TARGET)/mac-x64/edits.map
	@mkdir -p $(OUT)/target
	$(PYTHON) gen_edits.py $@
# (by itself: an edit group changes this file and not the header beside it, which then keeps its date)
$(OUT)/target/rc_target.c: $(OUT)/target/rc_target_names.h
	@:
$(OUT)/native/rc_target.o: $(OUT)/target/rc_target.c
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
$(OUT)/native/compat.o: compat/compat.c $(wildcard compat/*.h compat/*/*.h)
	@mkdir -p $(OUT)/native
	$(CC) -O2 -g -Wall -Wextra -Icompat -c -o $@ $<
$(OUT)/native/mods_%.o: $(OVERRIDES)/mods/%.c $(wildcard $(OVERRIDES)/mods/*.h) $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -I$(OVERRIDES)/mods -I../shims/platform/include -I../shims/coreaudio -I../shims/opengl/src -c -o $@ $<
$(OUT)/target/overrides_online.inc: $(TARGET)/names/overrides/online.list
	@mkdir -p $(OUT)/target
	sed -n 's/^\([a-z][a-z0-9_]*\).*/OV(\1)/p' $< > $@
# The `audio` override module's three: the input queue's reader and the sink's ring, the Mac's own code, and the
# sound engine's thread, Linux's (src/audio_glue.c: the Mac's runs it in the output device's workgroup).
$(OUT)/target/overrides_audio.inc: $(TARGET)/names/overrides/audio.list Makefile
	@mkdir -p $(OUT)/target
	sed -n 's/^\(input_queue_read\|ak_sink_ring_init\|ak_lengine_thread\)[ \t].*/OV(\1)/p' $< > $@
# Override modules `zlib` and `crypto`, as the Mac's are (tools/ws7/recomp/overrides: the adapters, and shims/game's
# crypto), for speed: the game's zlib 1.2 and Crypto++ here are its own x86-64 code, plain C with no SIMD. zlib's
# functions go to zlib-ng (zlib/build-zlib-ng.sh: its SIMD, chosen as it runs; static, its names rs_z_*), all eight
# of them, as on the Mac; of the crypto, the AES that the processor's instructions do (shims/game/src/crypto_aes.c:
# AES-NI, and Armv8's on arm64), the single blocks and the CTR and CFB decryption of the songs' files and the archives'
# tables. RS_NATIVE_CRYPTO=0 leaves the game's own, and `check` compares the DSA check's answer. The DSA check is the
# module's too, by the fixes' sng_verify (src/patch.c); the key unpacker is the game's own on x86-64 (on arm64 the
# module's, as on the Mac: mac/mac.mk).
ZLIBNG = $(OUT)/zlib-ng
$(ZLIBNG)/lib/libz.a: zlib/build-zlib-ng.sh
	CC="$(CC)" zlib/build-zlib-ng.sh $(ZLIBNG)
ZLIB_OBJ = $(OUT)/native/zlib.o
# The edits mods make of the game's files (rc_asset.h), with what reads its archives: over zlib-ng, and crypto_aes.c's AES
ASSET_OBJ = $(OUT)/native/rc_asset.o $(OUT)/native/rc_7z.o $(OUT)/native/rc_psarc.o
$(ASSET_OBJ): $(OUT)/native/%.o: $(RUNTIME)/%.c $(wildcard $(RUNTIME)/rc_*.h) $(GAME)/include/rs_crypto.h $(ZLIBNG)/lib/libz.a \
    $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) -I$(ZLIBNG)/include $(NATIVE_CFLAGS) -c -o $@ $<
CRYPTO_OBJ = $(OUT)/native/crypto.o $(OUT)/native/crypto_glue.o $(OUT)/native/crypto_aes.o $(OUT)/native/crypto_bn.o \
    $(OUT)/native/crypto_dsa.o $(OUT)/native/crypto_game.o
# Override module `json`: the game's JSON read in place, by the rules Learn & Play's has (mods/json_values.h), each
# function in front of the game's own (RS_NATIVE_JSON).
JSON_OBJ = $(OUT)/native/json_glue.o
$(OUT)/target/overrides_json.inc: $(TARGET)/names/overrides/json.list
	@mkdir -p $(OUT)/target
	sed -n 's/^\([a-z][a-z0-9_]*\).*/OV(\1)/p' $< > $@
$(OUT)/native/json_glue.o: $(OVERRIDES)/src/json_glue.c $(OVERRIDES)/mods/json_values.h $(OUT)/target/overrides_json.inc \
    $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -I$(OVERRIDES)/mods -c -o $@ $<
$(OUT)/target/overrides_zlib.inc: $(TARGET)/names/overrides/zlib.list
	@mkdir -p $(OUT)/target
	sed -n 's/^\([a-z][a-zA-Z0-9_]*\).*/OV(\1)/p' $< > $@
$(OUT)/target/overrides_crypto.inc: $(TARGET)/names/overrides/crypto.list Makefile
	@mkdir -p $(OUT)/target
	sed -n 's/^\(rsg_rijndael_encrypt\|rsg_rijndael_decrypt\|rsg_cryptopp_aes_ctr_decrypt\|rsg_cryptopp_aes_cfb_decrypt\)[ \t]*$$/OV(\1)/p' $< > $@
# Override modules `text`, the game's strings counted eight characters at a time (RS_NATIVE_TEXT), and `archive`, a file
# looked for in all archives (RS_NATIVE_ARCHIVES)
TEXT_OBJ = $(OUT)/native/text_glue.o
ARCHIVE_OBJ = $(OUT)/native/archive_glue.o
$(OUT)/target/overrides_text.inc $(OUT)/target/overrides_archive.inc $(BUSY:%=$(OUT)/target/overrides_%.inc): \
    $(OUT)/target/overrides_%.inc: $(TARGET)/names/overrides/%.list
	@mkdir -p $(OUT)/target
	sed -n 's/^\([a-z][a-z0-9_]*\).*/OV(\1)/p' $< > $@
$(TEXT_OBJ) $(ARCHIVE_OBJ): $(OUT)/native/%.o: $(OVERRIDES)/src/%.c $(OVERRIDES)/src/utf8_text.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
$(OUT)/native/zlib.o: $(OVERRIDES)/gen/zlib.c $(OVERRIDES)/src/zlib_glue.h $(ZLIBNG)/lib/libz.a $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) -I$(ZLIBNG)/include $(NATIVE_CFLAGS) -I$(OVERRIDES)/src -c -o $@ $<
# (The DSA check's adapter under another name, as the Mac's fixes build has it: its address is the fixes' sng_verify,
# which on arm64, as on the Mac, calls it by the name rs_crypto_dsa_verify, mac/mac.mk; on x86-64 that is
# src/patch.c's, which calls this one, or with RS_NATIVE_CRYPTO=0 the game's own check.)
$(OUT)/native/crypto.o: $(OVERRIDES)/gen/crypto.c $(GAME)/include/rs_crypto.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -DRC_FN_rsg_cryptopp_dsa_sha1_verify=$(if $(filter x86_64,$(ARCH)),rsl_crypto_dsa_rewrite,rs_crypto_dsa_verify) \
	    -c -o $@ $<
$(OUT)/native/crypto_glue.o: $(OVERRIDES)/src/crypto_glue.c $(GAME)/include/rs_crypto.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
$(OUT)/native/crypto_%.o: $(GAME)/src/crypto_%.c $(GAME)/src/crypto_internal.h $(GAME)/include/rs_crypto.h $(ZLIBNG)/lib/libz.a \
    $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) -I$(ZLIBNG)/include $(NATIVE_CFLAGS) -O2 -c -o $@ $<
# The LZMA SDK's decoder (shims/game/third_party/lzma-26.06, as it is), for the 7-Zip archives of a start, in either
# game (overrides/mods/sevenzip.c, with zlib-ng's crc32). Its loop is the SDK's own assembly: arm64's as it is, and
# x86-64's, which the SDK has for MASM alone, in GNU syntax (x86_64.py there makes it).
LZMA = $(GAME)/third_party/lzma-26.06
LZMA_OBJ = $(OUT)/native/LzmaDec.o $(OUT)/native/Lzma2Dec.o $(OUT)/native/LzmaDecOpt.o
LZMA_LOOP = $(LZMA)/$(if $(filter x86_64,$(ARCH)),LzmaDecOpt-x86_64.S,Asm/arm64/LzmaDecOpt.S)
$(OUT)/native/LzmaDec.o $(OUT)/native/Lzma2Dec.o: $(OUT)/native/%.o: $(LZMA)/C/%.c $(wildcard $(LZMA)/C/*.h)
	@mkdir -p $(OUT)/native
	$(CC) -O2 -g $(PIE) -fvisibility=hidden -Wall -DZ7_LZMA_DEC_OPT -c -o $@ $<
$(OUT)/native/LzmaDecOpt.o: $(LZMA_LOOP) $(wildcard $(LZMA)/Asm/arm64/*.S)
	@mkdir -p $(OUT)/native
	$(CC) -c -o $@ $<
SEVENZIP_CFLAGS = -I$(LZMA)/C -I$(ZLIBNG)/include
$(OUT)/native/mods_sevenzip.o: NATIVE_CFLAGS := $(SEVENZIP_CFLAGS) $(NATIVE_CFLAGS)
$(OUT)/native/mods_sevenzip.o: $(wildcard $(LZMA)/C/*.h) $(ZLIBNG)/lib/libz.a
# The games' libpng, libjpeg and Lua, the Mac's modules `png`, `jpeg` and `lua` (overrides/gen, src), each one source for
# both games on either CPU: libpng 1.6 and libjpeg-turbo with libjpeg 8's interface (pictures/build-pictures.sh: static,
# their names hidden), and Lua 5.1.4 with LNUM (shims/game/third_party, as the Mac's CMake builds it: the scripts are
# compiled for it; its core and lauxlib.c, as the standard libraries are the game's own, over the same functions). On
# x86-64 src/libraries.c puts them in the game's place; on arm64 the modules' adapters do, as on the Mac (mac/mac.mk).
PICTURES = $(OUT)/pictures
PICTURES_CFLAGS = -I$(PICTURES)/include
$(PICTURES)/lib/libpictures.a: pictures/build-pictures.sh $(ZLIBNG)/lib/libz.a
	CC="$(CC)" pictures/build-pictures.sh $(PICTURES) $(ZLIBNG)
LUA = $(GAME)/third_party/lua-5.1.4-lnum/src
LUA_CFLAGS = -DLNUM_DOUBLE -DLNUM_INT64 -I$(LUA)
LUA_CORE = lapi lcode ldebug ldo ldump lfunc lgc llex lmem lnum lobject lopcodes lparser lstate lstring ltable ltm lundump \
    lvm lzio lauxlib
LUA_LIBS = lbaselib ldblib lmathlib loadlib loslib lstrlib ltablib
LUA_OBJ = $(LUA_CORE:%=$(OUT)/lua/%.o)
$(LUA_OBJ) $(LUA_LIBS:%=$(OUT)/lua/%.o): $(OUT)/lua/%.o: $(LUA)/%.c $(wildcard $(LUA)/*.h)
	@mkdir -p $(OUT)/lua
	$(CC) -std=gnu89 -w $(CFLAGS) -O2 -fwrapv -ffp-contract=off -fvisibility=hidden $(LUA_CFLAGS) -c -o $@ $<
$(OUT)/native/lua_glue.o: $(OVERRIDES)/src/lua_glue.c $(OVERRIDES)/src/lua_glue.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) $(LUA_CFLAGS) -c -o $@ $<
$(OUT)/target/overrides_png.inc $(OUT)/target/overrides_jpeg.inc $(OUT)/target/overrides_lua.inc: \
    $(OUT)/target/overrides_%.inc: $(TARGET)/names/overrides/%.list
	@mkdir -p $(OUT)/target
	sed -n 's/^\([a-z][a-zA-Z0-9_]*\).*/OV(\1)/p' $< > $@
$(OUT)/native/libraries.o: src/libraries.c src/rsl.h $(OVERRIDES)/src/lua_glue.h $(PICTURES)/lib/libpictures.a $(OUT)/target/rc_target_names.h \
    $(OUT)/target/overrides_png.inc $(OUT)/target/overrides_jpeg.inc $(OUT)/target/overrides_lua.inc
	@mkdir -p $(OUT)/native
	$(CC) $(PICTURES_CFLAGS) $(LUA_CFLAGS) $(NATIVE_CFLAGS) -I$(OVERRIDES)/src -c -o $@ $<
# Override module `vorbis`: Wwise's Vorbis decoder, one for both games (shims/game/src/ak_vorbis.c, which Learn & Play's
# has too, lp/lp.mk). (-ffp-contract=off: its samples are the game's to the bit, on either processor.)
VORBIS_OBJ = $(OUT)/native/vorbis_glue.o $(OUT)/native/ak_vorbis.o
$(OUT)/target/overrides_vorbis.inc: $(TARGET)/names/overrides/vorbis.list
	@mkdir -p $(OUT)/target
	sed -n 's/^\([a-z][a-z0-9_]*\).*/OV(\1)/p' $< > $@
$(OUT)/native/ak_vorbis.o: $(GAME)/src/ak_vorbis.c $(GAME)/include/rs_vorbis.h
	@mkdir -p $(OUT)/native
	$(CC) -std=gnu11 -Wall -Wextra $(PIE) -O2 -ffp-contract=off $(CFLAGS) -I$(GAME)/include -c -o $@ $<
# Override module `kissfft`: Wwise's Kiss FFT, one for both games too, its project's release as it is.
KISSFFT = $(GAME)/third_party/kissfft-131.2.0
KISSFFT_LIB = $(OUT)/native/kiss_fft.o $(OUT)/native/kiss_fftr.o
KISSFFT_OBJ = $(OUT)/native/kissfft_glue.o $(KISSFFT_LIB)
$(OUT)/target/overrides_kissfft.inc: $(TARGET)/names/overrides/kissfft.list
	@mkdir -p $(OUT)/target
	sed -n 's/^\([a-z][a-z0-9_]*\).*/OV(\1)/p' $< > $@
$(KISSFFT_LIB): $(OUT)/native/%.o: $(KISSFFT)/%.c $(wildcard $(KISSFFT)/*.h)
	@mkdir -p $(OUT)/native
	$(CC) -std=gnu11 $(PIE) -O2 -ffp-contract=off -DNDEBUG -DKISS_FFT_USE_ALLOCA $(CFLAGS) -c -o $@ $<
$(OUT)/native/kissfft_glue.o: $(OVERRIDES)/src/kissfft_glue.c $(KISSFFT)/kiss_fftr.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -I$(KISSFFT) -c -o $@ $<
$(OUT)/native/vorbis_glue.o: $(OVERRIDES)/src/vorbis_glue.c $(GAME)/include/rs_vorbis.h $(GAME)/include/rs_vorbis_game.h \
    $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
$(OUT)/native/audio_%.o: $(OVERRIDES)/src/audio_%.c $(OVERRIDES)/src/audio.h $(wildcard ../shims/coreaudio/*.h) \
    $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -I../shims/coreaudio -c -o $@ $<
$(OUT)/native/audio_glue.o: src/audio_glue.c $(OVERRIDES)/src/audio.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -I$(OVERRIDES)/src -I../shims/coreaudio -c -o $@ $<
# The network guard (tools/ws8/netguard): the Mac's rules, in its Linux form, linked into the program, whose exported
# names the libraries loaded into it (a mod) find before the C library's. On every start, as the Mac's is.
NETGUARD = ../tools/ws8/netguard
$(OUT)/native/netguard.o: $(NETGUARD)/netguard_linux.c $(NETGUARD)/netguard_rules.h
	@mkdir -p $(OUT)/native
	$(CC) -std=gnu11 -Wall -Wextra -pthread $(CFLAGS) -c -o $@ $<
ifeq ($(ARCH),aarch64)
# The recompiler's 64-bit runtime (tools/ws7/recomp/runtime), for the Mac game translated on arm64 Linux, where its
# code can't run as it is: the image mapped and bound, the threads' guest contexts, the calls each way between
# native and translated code, setjmp, and variadic calls. On x86-64 src/direct.c stands in for it. `make -C linux
# rt64`. (-fno-omit-frame-pointer: rc_thread.c follows the frame chain; the assembly without rs_linux.h, C's.)
RT64 = rc_image rc_thread rc_tramp rc_native rc_setjmp rc_va
RT64_OBJ = $(RT64:%=$(OUT)/rt64/%.o) $(OUT)/rt64/rc_tramp_arm64.o $(OUT)/rt64/rc_native_arm64.o
RT64_H = $(RUNTIME)/rc.h $(RUNTIME)/rc_rt.h $(RUNTIME)/rc_call.h $(RUNTIME)/rc_cc.h $(RUNTIME)/rc_int.h compat/mach-o/loader.h \
    ../tools/ws7/recomp/library/rc_library.h
$(RT64:%=$(OUT)/rt64/%.o): $(OUT)/rt64/%.o: $(RUNTIME)/%.c $(RT64_H) $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/rt64
	$(CC) $(NATIVE_CFLAGS) -fno-omit-frame-pointer -c -o $@ $<
$(OUT)/rt64/%_arm64.o: $(RUNTIME)/%_arm64.S
	@mkdir -p $(OUT)/rt64
	$(CC) $(CFLAGS) -c -o $@ $<
rt64: $(RT64_OBJ)
endif
$(OUT)/native/direct.o: src/direct.c $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
# (on either CPU: the mods folder's loading, and what the native code needs of the program; linux/mac/mac.mk has them
# in arm64's program too)
$(OUT)/native/mods.o $(OUT)/native/native_common.o: $(OUT)/native/%.o: src/%.c src/rsl.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
$(OUT)/native/patch.o: src/patch.c src/rsl.h $(OUT)/target/rc_target_names.h $(OUT)/target/overrides_online.inc $(OUT)/target/hooks.inc \
    $(OUT)/target/overrides_audio.inc $(OUT)/target/overrides_zlib.inc $(OUT)/target/overrides_crypto.inc \
    $(OUT)/target/overrides_text.inc $(OUT)/target/overrides_archive.inc $(BUSY:%=$(OUT)/target/overrides_%.inc) \
    $(OUT)/target/overrides_vorbis.inc $(OUT)/target/overrides_kissfft.inc $(OUT)/target/mids.inc $(OUT)/target/edits.inc
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
$(OUT)/native/online_glue.o: $(OVERRIDES)/src/online_glue.c $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
$(OUT)/native/online.o: $(OVERRIDES)/gen/online.c $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) -c -o $@ $<
# (-fPIE on arm64, where the Mac game's program is position independent, mac/mac-link.sh, and a cross compiler's
# default may not be: its vtables are then no such program's)
$(OUT)/native/online_stub.o: $(GAME)/src/online_stub.cpp $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CXX) -std=c++17 -O2 -g $(if $(filter x86_64,$(ARCH)),,$(PIE)) -fno-exceptions -fno-rtti -Wall -Wextra -Wno-unused-parameter -Icompat -include compat/rs_linux.h \
	    -I$(OUT)/target -I$(RUNTIME) -I$(GAME)/include -I../shims/include -c -o $@ $<
LAYER_OBJ = $(LAYER:%.c=$(OUT)/%.o)

# The guitar input's policy, the Mac app's own source (shims/coreaudio/rs_audio_input.c: the settings file, the
# list's entries, the level), compiled as it is with compat's CoreAudio names; the audio layer uses it.
POLICY = ../shims/coreaudio
POLICY_OBJ = $(OUT)/darwin/rs_audio_input.o
$(POLICY_OBJ): $(POLICY)/rs_audio_input.c $(POLICY)/rs_audio_input.h $(POLICY)/rs_audio_host.h $(POLICY)/rs_audio_fake.h \
    $(wildcard compat/*/*.h compat/*.h)
	@mkdir -p $(dir $@)
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -fno-strict-aliasing -pthread $(CFLAGS) -Icompat -I$(POLICY) -c -o $@ $<
$(OUT)/darwin/dw_audio.o: ALL_CFLAGS += -Icompat -I$(POLICY)
OBJ += $(POLICY_OBJ)
LAYER_OBJ += $(POLICY_OBJ)

# A name in a folder whatever its letter case (darwin/dw_file.c asks it), one source with Learn & Play's Win32 seam
FOLDER_OBJ = $(OUT)/darwin/rc_folder.o
$(FOLDER_OBJ): $(RUNTIME)/rc_folder.c $(RUNTIME)/rc_folder.h
	@mkdir -p $(dir $@)
	$(CC) $(ALL_CFLAGS) -c -o $@ $<
$(OUT)/darwin/dw_file.o: ALL_CFLAGS += -I$(RUNTIME)
OBJ += $(FOLDER_OBJ)
LAYER_OBJ += $(FOLDER_OBJ)

# PFFFT (third_party/pffft, as it is): the FFT under vDSP's (darwin/dw_accelerate.c), built with its own flags (SSE's
# form on x86-64, NEON's on arm64: it chooses by the compiler's architecture).
PFFFT = third_party/pffft
PFFFT_OBJ = $(OUT)/darwin/pffft.o
$(PFFFT_OBJ): $(PFFFT)/pffft.c $(PFFFT)/pffft.h
	@mkdir -p $(dir $@)
	$(CC) -std=gnu11 -O2 -g $(CFLAGS) -c -o $@ $<
$(OUT)/darwin/dw_accelerate.o: ALL_CFLAGS += -I$(PFFFT)
OBJ += $(PFFFT_OBJ)
LAYER_OBJ += $(PFFFT_OBJ)

# The shell (the window, the frame loop, input) is in the program where SDL 3 is there to build with: the Mac
# shell's C half and the app's seam from their own sources, and src/shell.c.
SDL_LIBS := $(shell pkg-config --libs sdl3 2>/dev/null)
ifneq ($(SDL_LIBS),)
PLATFORM = ../shims/platform
APP = ../tools/ws7/recomp/app
# (-Wno-comment and the two after it: the shared sources are written for clang on the Mac)
SHELL_CFLAGS = -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-comment -Wno-unused-variable -Wno-format-truncation \
    -Wno-unused-result \
    -fno-strict-aliasing -pthread $(CFLAGS) $(GLES_DEF) $(shell pkg-config --cflags sdl3) \
    -DRSL_HAVE_SHELL -Isrc -Idarwin -Icompat -include compat/rs_linux.h -I$(OUT)/target -I$(RUNTIME) -I$(PLATFORM)/include -I$(PLATFORM)/src -I$(APP) \
    -I../shims/opengl/src
SHELL_OBJ = $(OUT)/shell/shell.o $(OUT)/shell/seam_platform.o $(OUT)/shell/rsp_engine.o $(OUT)/shell/rsp_logic.o \
    $(OUT)/shell/rsp_paths.o $(OUT)/shell/rsp_config.o $(OUT)/shell/rsp_overlay.o $(OUT)/shell/rsp_overlay_text.o $(OUT)/shell/overlay_text.o $(OUT)/shell/picture_grade.o \
    $(OUT)/shell/gl_pass.o $(OUT)/shell/upscale.o $(OUT)/shell/hdr.o $(OUT)/shell/hdr_window.o $(OUT)/shell/hdr_picture.o \
    $(OUT)/shell/sdl_keys.o $(OUT)/shell/sdl_screen.o $(OUT)/shell/frame_wait.o \
    $(OUT)/shell/vk_window.o $(OUT)/shell/overlay_gl.o
# (rsp_overlay.c, the overlay API for mods, makes its own OpenGL calls in the window's context: the system's library,
# libGL.so.1, which every desktop with OpenGL has, and not libOpenGL.so.0, which Ubuntu 26.04's desktop has not.)
SDL_LIBS += -lGL
ALL_CFLAGS_EXTRA = -DRSL_HAVE_SHELL
# Sound (src/rsl_audio.h): ALSA's backend and the choice of a sound system are the program's; each sound server's
# backend is a module beside it, linked to that server's library alone, built where its headers are here, so that a
# system without the library still starts the game.
# (Android has no ALSA, and takes the rules below for what its backend, android.mk's, shares with these)
ALSA_LIBS := $(if $(ANDROID),-llog,$(shell pkg-config --libs alsa 2>/dev/null))
ifneq ($(ALSA_LIBS),)
ALL_CFLAGS_EXTRA += -DRSL_HAVE_AUDIO
AUDIO_CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -fno-strict-aliasing -pthread $(CFLAGS) \
    $(if $(ANDROID),,$(shell pkg-config --cflags alsa)) -Isrc -Idarwin
AUDIO_LIBS = $(ALSA_LIBS) -ldl
SHELL_OBJ += $(OUT)/shell/audio_common.o \
    $(if $(ANDROID),,$(OUT)/shell/audio_alsa.o $(OUT)/shell/audio_exclusive.o $(OUT)/shell/audio_select.o)
$(OUT)/shell/audio_common.o $(OUT)/shell/audio_alsa.o $(OUT)/shell/audio_exclusive.o $(OUT)/shell/audio_select.o: \
    $(OUT)/shell/%.o: src/%.c src/rsl.h src/rsl_audio.h darwin/dw.h
	@mkdir -p $(OUT)/shell
	$(CC) $(AUDIO_CFLAGS) -c -o $@ $<
# A module: the program's functions (audio_common.c, audio_alsa.c) found in it when it is loaded (-rdynamic)
AUDIO_MODULE = $(CC) $(AUDIO_CFLAGS) -fPIC -shared -fvisibility=hidden
AUDIO_MODULES =
PW_LIBS := $(shell pkg-config --libs libpipewire-0.3 2>/dev/null)
ifneq ($(PW_LIBS),)
AUDIO_MODULES += $(OUT)/libRSAudioPipeWire.so
$(OUT)/libRSAudioPipeWire.so: src/audio_pipewire.c src/rsl_audio.h darwin/dw.h
	$(AUDIO_MODULE) $(shell pkg-config --cflags libpipewire-0.3) -o $@ $< $(PW_LIBS)
endif
PULSE_LIBS := $(shell pkg-config --libs libpulse 2>/dev/null)
ifneq ($(PULSE_LIBS),)
AUDIO_MODULES += $(OUT)/libRSAudioPulse.so
$(OUT)/libRSAudioPulse.so: src/audio_pulse.c src/rsl_audio.h darwin/dw.h
	$(AUDIO_MODULE) $(shell pkg-config --cflags libpulse) -o $@ $< $(PULSE_LIBS)
endif
JACK_LIBS := $(shell pkg-config --libs jack 2>/dev/null)
ifneq ($(JACK_LIBS),)
AUDIO_MODULES += $(OUT)/libRSAudioJack.so
$(OUT)/libRSAudioJack.so: src/audio_jack.c src/rsl_audio.h darwin/dw.h
	$(AUDIO_MODULE) $(shell pkg-config --cflags jack) -o $@ $< $(JACK_LIBS)
endif
endif
$(OUT)/shell/shell.o: src/shell.c src/rsl.h src/rsl_sdl.h src/rsl_vk.h src/hdr.h ../shims/opengl/src/rs_gfx.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/shell
	$(CC) $(SHELL_CFLAGS) -c -o $@ $<
$(OUT)/shell/picture_grade.o $(OUT)/shell/gl_pass.o $(OUT)/shell/upscale.o $(OUT)/shell/hdr.o $(OUT)/shell/hdr_window.o \
    $(OUT)/shell/hdr_picture.o: $(OUT)/shell/%.o: src/%.c src/rsl.h src/rsl_sdl.h src/gl_pass.h src/hdr.h \
    $(PLATFORM)/include/rsp_hdr.h
	@mkdir -p $(OUT)/shell
	$(CC) $(SHELL_CFLAGS) -c -o $@ $<
# (the mods' text: FreeType and fontconfig are found as the game runs, and their headers alone are needed here)
TEXT_CFLAGS := $(if $(shell pkg-config --exists freetype2 fontconfig 2>/dev/null && echo 1),-DRSL_HAVE_TEXT \
    $(shell pkg-config --cflags freetype2 fontconfig))
$(OUT)/shell/overlay_text.o: src/overlay_text.c
	@mkdir -p $(OUT)/shell
	$(CC) $(SHELL_CFLAGS) $(TEXT_CFLAGS) -c -o $@ $<
# (the keys, the window's screen, a frame's wait for it and the Vulkan renderer's window, which Learn & Play's shares:
# linux/lp/lp.mk)
$(OUT)/shell/sdl_keys.o $(OUT)/shell/sdl_screen.o $(OUT)/shell/frame_wait.o $(OUT)/shell/vk_window.o: $(OUT)/shell/%.o: \
    src/%.c src/rsl.h src/rsl_sdl.h src/rsl_vk.h ../shims/opengl/src/rs_gfx.h
	@mkdir -p $(OUT)/shell
	$(CC) $(SHELL_CFLAGS) -c -o $@ $<
$(OUT)/shell/seam_platform.o: $(APP)/seam_platform.c $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/shell
	$(CC) $(SHELL_CFLAGS) -c -o $@ $<
# (The overlay names Apple's form of two calls, for a context that has only that; Mesa has the standard form. And it makes
# them through a table, src/overlay_gl.h: the system's calls, or with the Vulkan renderer that one's.)
$(OUT)/shell/rsp_overlay.o: SHELL_CFLAGS += -DglGenVertexArraysAPPLE=glGenVertexArrays -DglBindVertexArrayAPPLE=glBindVertexArray \
    -DRSP_OVERLAY_GL='"overlay_gl.h"'
$(OUT)/shell/rsp_overlay.o: src/overlay_gl.h
$(OUT)/shell/overlay_gl.o: src/overlay_gl.c src/overlay_gl.h src/rsl.h
	@mkdir -p $(OUT)/shell
	$(CC) $(SHELL_CFLAGS) -DGL_GLEXT_PROTOTYPES -c -o $@ $<
$(OUT)/shell/rsp_%.o: $(PLATFORM)/src/rsp_%.c $(wildcard $(PLATFORM)/include/*.h)
	@mkdir -p $(OUT)/shell
	$(CC) $(SHELL_CFLAGS) -c -o $@ $<
endif

ifeq ($(ARCH),x86_64)
all: $(OUT)/rs-rearmed $(OUT)/libsteam_api.so $(OUT)/libRSBink.so $(AUDIO_MODULES)
else
all: lp $(OUT)/libRSBink.so $(AUDIO_MODULES)
endif

# The renderer's libraries need OpenGL's and EGL's headers (on Bazzite: in a distrobox): `make -C linux gl`.
gl: $(OUT)/libRSSystemGL.so $(OUT)/libRSOpenGL.so $(OUT)/libCg.so

# (The run path: a packaged build has its own SDL 3 beside the program, for a system without one. -rdynamic: the
# mods the program loads call its functions: the hook points, the game's names, calls into the game.)
# (--exclude-libs: zlib-ng's names stay the program's own, not offered to the libraries loaded into it.)
$(OUT)/rs-rearmed: $(OBJ) $(NATIVE_OBJ) $(SHELL_OBJ) $(PICTURES)/lib/libpictures.a $(ZLIBNG)/lib/libz.a
	$(CC) $(LDFLAGS) -rdynamic -o $@ $(OBJ) $(NATIVE_OBJ) $(SHELL_OBJ) $(PICTURES)/lib/libpictures.a \
	    -Wl,--exclude-libs,libz.a $(ZLIBNG)/lib/libz.a $(LIBS) $(SDL_LIBS) $(AUDIO_LIBS) -Wl,-rpath,'$$ORIGIN'

# A mod, as the mods folder holds them: a shared library that names the game's points (runtime/rc_mod.h) and finds
# the program's functions when it is loaded (the program is linked to offer them: -rdynamic). The test's own.
$(OUT)/test/mods/%.so: test/mods/%.c $(OUT)/target/rc_target_names.h
	@mkdir -p $(dir $@)
	$(CC) -std=gnu11 -Wall -Wextra -O2 -g -shared -fPIC -I$(RUNTIME) -I$(OVERRIDES) -I../shims/include -I$(OUT)/target -o $@ $<

# The project's replacement libraries, from the sources the Mac app builds them from (shims/), each a shared
# library beside the program. compat/ has the few macOS functions they call.
SHIM_CXXFLAGS = -std=c++17 -O2 -g -Wall -Wextra -Wno-unused-parameter -fPIC -fvisibility=hidden -fno-exceptions -Icompat
STEAM = ../shims/steam/src
COMPAT_H = $(wildcard compat/*.h compat/*/*.h)
$(OUT)/shims/compat.o: compat/compat.c $(COMPAT_H)
	@mkdir -p $(OUT)/shims
	$(CC) -O2 -g -Wall -Wextra -fPIC -fvisibility=hidden -Icompat -c -o $@ compat/compat.c

$(OUT)/libsteam_api.so: $(STEAM)/shim.cpp $(STEAM)/interfaces.cpp $(STEAM)/shim.h $(STEAM)/enumerate.h $(OUT)/shims/compat.o
	$(CXX) $(SHIM_CXXFLAGS) -shared $(ANDROID_SO) -o $@ $(STEAM)/shim.cpp $(STEAM)/interfaces.cpp $(OUT)/shims/compat.o -ldl -pthread

# --- the renderer: libRSOpenGL and Cg from their own sources (shims/opengl, shims/cg), over libRSSystemGL ---
# libRSSystemGL.so is Mesa as libRSOpenGL's OpenGL backend expects Apple's OpenGL to be (gl/system_gl.c).
# rs_linux.h, included first, maps the two places the shared code names a macOS library.
GLDIR = $(OUT)/gl
OGL = ../shims/opengl
CGS = ../shims/cg/src
# (-Wno-unused-function, -Wno-unknown-pragmas: the shared sources are written for clang on the Mac)
GL_CFLAGS = -O2 -g -fPIC -fvisibility=hidden -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-unknown-pragmas \
    -Icompat -include compat/rs_linux.h \
    -I$(GLDIR) -I$(OGL)/src

$(GLDIR)/system_gl_table.c: $(GLDIR)/gl_api.inc gl/gen_system_gl.py
	$(PYTHON) gl/gen_system_gl.py $(GLDIR)/gl_api.inc $@

# (render_gl.c, the render API for mods: the shared texture hash, rs_hash.h, and the API's header, rs_render.h; -lm for
# picture_gl.c's lround, which gcc on x86-64 and clang on arm64 both call: not every system's libGL brings libm in)
# (with GLES=1 the OpenGL ES 3 layer and the recorder of the OpenGL calls too: gl/gles.h, gl/glrec.h)
GLES_SRC = $(if $(GLES_DEF),gl/gles.c gl/gles_shader.c gl/gles_tex.c gl/glrec.c)
GLES_DEP = $(if $(GLES_DEF),$(GLES_SRC) gl/gles_etc.h $(GLDIR)/glrec_record.inc)
$(GLDIR)/glrec_record.inc: gl/gen_glrec.py $(GLDIR)/gl_api.inc
	$(PYTHON) gl/gen_glrec.py $(GLDIR)/headers $@ $(GLDIR)/glrec_replay.inc
$(OUT)/libRSSystemGL.so: gl/system_gl.c gl/picture_gl.c gl/render_gl.c gl/tile_gl.c gl/halves_gl.c gl/tile_gl.h \
    gl/hdr_gl.c gl/hdr_gl.h gl/gles.h gl/glrec.h $(GLES_DEP) $(GLDIR)/system_gl_table.c $(COMPAT_H) \
    $(PLATFORM)/include/rsp_scale.h $(PLATFORM)/include/rsp_hdr.h $(OGL)/src/rs_hash.h ../shims/include/rs_render.h
	$(CC) -O2 -g -fPIC -fvisibility=hidden -Wall -Wextra $(if $(GLES_DEF),$(GLES_DEF) -Wno-unused-parameter -I$(GLDIR) -Igl) \
	    -Icompat -I$(PLATFORM)/include -I$(OGL)/src -I../shims/include -shared $(ANDROID_SO) -o $@ \
	    gl/system_gl.c gl/picture_gl.c gl/render_gl.c gl/tile_gl.c gl/halves_gl.c gl/hdr_gl.c $(GLES_SRC) \
	    $(GLDIR)/system_gl_table.c $(if $(ANDROID),,-lGL) -lEGL -lm -ldl -pthread

# The wrapper table and the enum names, by the Mac build's own generators, from Khronos's headers.
$(GLDIR)/headers/gl.h: gl/khronos_headers.py $(wildcard compat/OpenGL/*.h)
	@mkdir -p $(GLDIR)
	$(PYTHON) gl/khronos_headers.py $(GLDIR)/headers

$(GLDIR)/gl_api.inc: $(GLDIR)/headers/gl.h $(OGL)/tools/gen-gl-api.py $(OGL)/game-gl-imports.txt $(OGL)/extra-gl-imports.txt
	$(PYTHON) $(OGL)/tools/gen-gl-api.py $(OGL)/game-gl-imports.txt $(OGL)/extra-gl-imports.txt $(GLDIR)/headers \
	    $(GLDIR)/gl_api.inc $(GLDIR)/rsmtl_stubs.c

$(GLDIR)/gl_enums.inc: $(GLDIR)/headers/gl.h $(OGL)/tools/gen-gl-enums.py
	$(PYTHON) $(OGL)/tools/gen-gl-enums.py $(GLDIR)/headers $@

OGL_SRC = $(OGL)/src/rsgl.c $(OGL)/src/gltrace.c $(OGL)/src/rs_gfx.c $(OGL)/src/rs_scene.c
$(OUT)/libRSOpenGL.so: $(OGL_SRC) $(wildcard $(OGL)/src/*.h) $(OGL)/src/vk/rsvk.h $(GLDIR)/gl_api.inc $(GLDIR)/gl_enums.inc $(OUT)/shims/compat.o
	$(CC) -std=gnu11 $(GL_CFLAGS) -shared $(ANDROID_SO) -o $@ $(OGL_SRC) $(GLDIR)/rsmtl_stubs.c $(OUT)/shims/compat.o -ldl -lm -pthread

# --- videos: both games' Bink library, libRSBink.so (src/imports.c binds the Mac game's imports to it, and
# win-x86/shims/win32_bink.c opens it for Learn & Play): the Mac edition's (shims/bink), over the same FFmpeg with the
# same patches, a library of its own as FFmpeg's licence asks. Its build downloads FFmpeg's source, checked against its
# SHA-256: under a minute the first time. (With RS_NATIVE_BINK=0 the Mac game's own library, RAD's, is loaded beside the
# image in its place: src/loader.c.)
BINK = ../shims/bink
FFMPEG = $(OUT)/ffmpeg/linux-$(ARCH)
FFMPEG_VERSION := $(shell sed -n 's/^version=//p' $(BINK)/build-ffmpeg.sh)
$(FFMPEG)/lib/libavcodec.a: $(BINK)/build-ffmpeg.sh $(wildcard $(BINK)/third_party/*.patch)
	CC="$(CC)" $(BINK)/build-ffmpeg.sh $(OUT)/ffmpeg linux-$(ARCH)
# (only Bink's functions are exported, as from the Mac's library: exports.txt has the same names with an underscore)
$(OUT)/ffmpeg/bink.map: $(BINK)/exports.txt
	@mkdir -p $(OUT)/ffmpeg
	sed -n 's/^_\(.*\)/\1;/p' $< | { echo '{ global:'; cat; echo 'local: *; };'; } > $@
BINK_LINK = $(FFMPEG)/lib/libavformat.a $(FFMPEG)/lib/libavcodec.a $(FFMPEG)/lib/libavutil.a $(OUT)/shims/compat.o -lm -pthread
$(OUT)/libRSBink.so: $(BINK)/bink_shim.c $(BINK)/bink2_abi.h $(FFMPEG)/lib/libavcodec.a $(OUT)/ffmpeg/bink.map $(OUT)/shims/compat.o
	$(CC) -std=gnu11 -O3 -g -fPIC -fvisibility=hidden -Wall -Wextra -Wno-unused-parameter -Icompat -include compat/rs_linux.h \
	    -I$(FFMPEG)/include -shared $(ANDROID_SO) -o $@ $< -Wl,--version-script=$(OUT)/ffmpeg/bink.map -Wl,-Bsymbolic -Wl,--exclude-libs,ALL \
	    $(BINK_LINK)
bink: $(OUT)/libRSBink.so
# The library as the Mac game uses it (shims/bink/test/bink_play.c), over videos made of nothing whose pictures RAD's
# own decoders are known to make (made_up.py), and as Learn & Play's asks for them. check-lp-bink (lp/lp.mk) is that
# game's face
$(OUT)/bink_play: $(BINK)/test/bink_play.c $(BINK)/bink2_abi.h $(OUT)/libRSBink.so
	$(CC) -std=gnu11 -O2 -g -Wall -D_GNU_SOURCE -Icompat -include compat/rs_linux.h -I$(BINK) -o $@ $< $(OUT)/shims/compat.o \
	    -L$(OUT) -lRSBink -Wl,-rpath,'$$ORIGIN'
check-bink: $(OUT)/bink_play
	$(PYTHON) -I $(BINK)/test/made_up.py $(OUT)/bink_play --io --hash
	$(PYTHON) -I $(BINK)/test/made_up.py --dll $(OUT)/bink_play --as-dll --io --hash
check: check-bink

# The Vorbis decoder both games share, by itself (test/vorbis_test.c): sounds made up on the spot, whose sum is the same
# on either processor; and given the image and the game (IMAGE, RS_GAME_DIR), some of the game's own by its own code too,
# on x86-64 (vorbis_test.py; on arm64 against VORBIS_X86, x86-64's vorbis_test).
VORBIS_SUM = e6b488bbf62e85ea
$(OUT)/vorbis_test: test/vorbis_test.c test/game_image.h $(OUT)/native/ak_vorbis.o $(GAME)/include/rs_vorbis.h $(GAME)/include/rs_vorbis_game.h \
    $(OUT)/target/rc_target_names.h
	$(CC) -std=gnu11 -Wall -Wextra $(PIE) -O2 -pthread $(CFLAGS) $(LDFLAGS) -I$(GAME)/include -I$(OUT)/target -o $@ \
	    test/vorbis_test.c $(OUT)/native/ak_vorbis.o -lm
check-vorbis: $(OUT)/vorbis_test
	@$(OUT)/vorbis_test made-up > $(OUT)/vorbis.got; cat $(OUT)/vorbis.got; grep -q "sum $(VORBIS_SUM)$$" $(OUT)/vorbis.got || \
	  { echo "not the sum they have elsewhere, $(VORBIS_SUM)"; exit 1; }
	@if [ -z "$(RS_GAME_DIR)" ]; then echo "no game (RS_GAME_DIR): none of its own sounds"; \
	 elif [ $(ARCH) = x86_64 ]; then $(PYTHON) -I vorbis_test.py --image "$(IMAGE)" --game "$(RS_GAME_DIR)" --test $(OUT)/vorbis_test; \
	 elif [ -n "$(VORBIS_X86)" ]; then \
	   $(PYTHON) -I vorbis_test.py --image "$(IMAGE)" --game "$(RS_GAME_DIR)" --test $(OUT)/vorbis_test --other "$(VORBIS_X86)"; \
	 else echo "no x86-64 vorbis_test (VORBIS_X86): none of the game's own sounds"; fi
check: check-vorbis

# Kiss FFT, the sound engine's in both games, by itself, and given the image against the Mac game's own (x86-64)
$(OUT)/kissfft_test: test/kissfft_test.c test/game_image.h $(KISSFFT_LIB) $(OUT)/target/rc_target_names.h
	$(CC) -std=gnu11 -Wall -Wextra -fPIE -O2 $(CFLAGS) $(LDFLAGS) -I$(KISSFFT) -I$(OUT)/target -o $@ test/kissfft_test.c $(KISSFFT_LIB) -lm
check-kissfft: $(OUT)/kissfft_test
	$(OUT)/kissfft_test $(wildcard $(IMAGE))
check: check-kissfft

# --- the Vulkan renderer (shims/opengl/src/vk), a library beside libRSOpenGL.so, which opens it with RS_GL_BACKEND=vulkan
# and falls back to OpenGL without it: `make -C linux vulkan`. A trial: `gl` doesn't build it. It
# needs Vulkan's headers, the Vulkan Memory Allocator's (vk_mem_alloc.h) and glslang's libraries (on Fedora vulkan-headers,
# VulkanMemoryAllocator-devel, glslang-devel); the system's libvulkan is opened as the game runs.
# The parts of the Metal core with no Objective-C in them are compiled as they are, as C (RSM_INTERNAL_H names the header
# they include). C++'s runtime is linked in where the compiler has it to link (libstdc++-static), and hidden: the library
# exports one name.
VKS = $(OGL)/src/vk
VKO = $(OUT)/vk
VK_CFLAGS = $(GL_CFLAGS) -Wno-missing-field-initializers -fno-strict-aliasing -I../shims/include -I$(PLATFORM)/include -I$(OGL)/src/metal -DRSM_INTERNAL_H='"vk/vk_internal.h"'
VK_SRC = $(wildcard $(VKS)/*.c)
VK_CXX = $(wildcard $(VKS)/*.cpp)
VK_MTL = mtl_state mtl_extras mtl_texlog
VK_OBJ = $(VK_SRC:$(VKS)/%.c=$(VKO)/%.o) $(VK_CXX:$(VKS)/%.cpp=$(VKO)/%.o) $(VK_MTL:%=$(VKO)/%.o) $(VKO)/rsmtl_stubs.o
# (glslang's; -lSPIRV-Tools* are for a glslang built with its optimizer, as Fedora's is, which isn't used)
VK_LIBS ?= -lglslang -lglslang-default-resource-limits -lSPIRV-Tools-opt -lSPIRV-Tools
VK_STATIC_CXX = $(if $(filter /%,$(shell $(CXX) -print-file-name=libstdc++.a)),-static-libstdc++ -static-libgcc)
vulkan: gl $(OUT)/libRSVulkan.so $(OUT)/cg_corpus_load $(OUT)/lp_shaders
# What takes the games' shaders out of the player's own files for it (install/rs_shaders.py): the Mac's tools for its Metal
# corpus (tools/metal/make-corpus.sh)
$(OUT)/cg_corpus_load: ../shims/cg/tests/corpus_load.c $(OUT)/libCg.so $(OUT)/libRSOpenGL.so $(OUT)/shims/compat.o
	$(CC) -std=gnu11 $(GL_CFLAGS) -I$(CGS) -o $@ $< $(OUT)/shims/compat.o -L$(OUT) -lCg -lRSOpenGL -Wl,-rpath,'$$ORIGIN' -ldl -lm -pthread
$(OUT)/lp_shaders: ../win-x86/shaders/lp_shaders.c $(addprefix ../win-x86/shims/d3d9/d3d9_,ffp_gen.c shader.c) $(wildcard ../win-x86/shims/d3d9/*.h) \
    $(GLDIR)/gl_api.inc
	$(CC) -std=gnu11 $(GL_CFLAGS) -Wno-missing-field-initializers -Wno-format-truncation -DRC_GUEST32 -I../win-x86/shims/d3d9 -I../win-x86/shims -I$(RUNTIME) -o $@ $(filter %.c,$^) -lm
$(VK_OBJ): $(wildcard $(VKS)/*.h $(OGL)/src/*.h) $(GLDIR)/gl_api.inc $(COMPAT_H)
$(VKO)/%.o: $(VKS)/%.c
	@mkdir -p $(VKO)
	$(CC) -std=gnu11 $(VK_CFLAGS) -c -o $@ $<
$(VKO)/vk_ready.o: $(VKS)/known_pipelines.tsv
$(VKO)/vk_ready.o: VK_CFLAGS += -DRSM_KNOWN_LIST='"$(VKS)/known_pipelines.tsv"'
$(VKO)/%.o: $(VKS)/%.cpp
	@mkdir -p $(VKO)
	$(CXX) -std=c++17 $(VK_CFLAGS) -c -o $@ $<
$(VKO)/mtl_%.o: $(OGL)/src/metal/mtl_%.m
	@mkdir -p $(VKO)
	$(CC) -std=gnu11 $(VK_CFLAGS) -x c -c -o $@ $<
$(VKO)/rsmtl_stubs.o: $(GLDIR)/gl_api.inc
	@mkdir -p $(VKO)
	$(CC) -std=gnu11 $(VK_CFLAGS) -c -o $@ $(GLDIR)/rsmtl_stubs.c
$(VKO)/rsvk.map:
	@mkdir -p $(VKO)
	echo '{ global: rsvk_open; local: *; };' > $@
$(OUT)/libRSVulkan.so: $(VK_OBJ) $(OUT)/shims/compat.o $(VKO)/rsvk.map
	$(CXX) -shared $(VK_STATIC_CXX) -o $@ $(VK_OBJ) $(OUT)/shims/compat.o -Wl,--version-script=$(VKO)/rsvk.map -Wl,--no-undefined \
	    -Wl,--as-needed $(VK_LIBS) -ldl -lm -pthread

# Only the Cg API is exported, as the Mac's library exports it (cg.exports: the same names with an underscore).
$(GLDIR)/cg.map: $(CGS)/cg.exports
	@mkdir -p $(GLDIR)
	sed -n 's/^_\(.*\)/\1;/p' $< | { echo '{ global:'; cat; echo 'local: *; };'; } > $@

$(OUT)/libCg.so: $(wildcard $(CGS)/*.cpp $(CGS)/*.h) $(GLDIR)/cg.map $(OUT)/libRSOpenGL.so $(OUT)/shims/compat.o
	$(CXX) -std=c++17 $(GL_CFLAGS) -shared $(ANDROID_SO) -o $@ $(CGS)/cg_shim.cpp $(CGS)/arb_parse.cpp $(CGS)/arb_glsl.cpp \
	    $(OUT)/shims/compat.o -Wl,--version-script=$(GLDIR)/cg.map -L$(OUT) -lRSOpenGL -Wl,-rpath,'$$ORIGIN' -ldl -pthread

# The Steam library's own tests (shims/steam/tests), as its Makefile runs them on the Mac: the interfaces' vtable
# slots, the DLC folder's listing, and the library's behaviour, with a home and a data folder of their own.
# st_mtimespec is Darwin's name for st_mtim, in one test.
STEAM_TESTS = ../shims/steam/tests
check-steam: $(OUT)/libsteam_api.so
	$(CXX) $(SHIM_CXXFLAGS) -fvisibility=default $(STEAM_TESTS)/test_vtables.cpp $(STEAM)/shim.cpp $(STEAM)/interfaces.cpp \
	    $(OUT)/shims/compat.o -o $(OUT)/shims/test_vtables -ldl -pthread
	$(CXX) $(SHIM_CXXFLAGS) -Dst_mtimespec=st_mtim $(STEAM_TESTS)/test_enumerate.cpp $(OUT)/shims/compat.o \
	    -o $(OUT)/shims/test_enumerate -pthread
	$(CXX) -std=c++17 -O1 $(STEAM_TESTS)/test_shim.cpp -L$(OUT) -lsteam_api -Wl,-rpath,'$$ORIGIN/..' -o $(OUT)/shims/test_shim
	$(OUT)/shims/test_vtables
	$(OUT)/shims/test_enumerate
	@rm -rf $(OUT)/shims/home $(OUT)/shims/data && mkdir -p $(OUT)/shims/home $(OUT)/shims/data
	env -u RS_STEAM_LANGUAGE -u RS_STEAM_ID -u RS_STEAM_PERSONA -u RS_STEAM_LOG -u RS_STEAM_REAL_LIB -u SteamAppId \
	    -u RS_STEAM_DIR -u RS_STEAM_GAME_DIR RS_STEAM_MODE=stub \
	    RS_STEAM_DATA_DIR=$(abspath $(OUT))/shims/data HOME=$(abspath $(OUT))/shims/home \
	    RS_STEAM_DLC=248750,258341 RS_STEAM_OWNED=206166,222041 $(OUT)/shims/test_shim
	@rm -rf $(OUT)/shims/data && mkdir -p $(OUT)/shims/data  # started as a non-Steam shortcut: Steam's number for it passed over
	env -u RS_STEAM_LANGUAGE -u RS_STEAM_ID -u RS_STEAM_PERSONA -u RS_STEAM_LOG -u RS_STEAM_REAL_LIB -u RS_STEAM_DIR \
	    -u RS_STEAM_GAME_DIR SteamAppId=3688439090 RS_STEAM_MODE=stub \
	    RS_STEAM_DATA_DIR=$(abspath $(OUT))/shims/data HOME=$(abspath $(OUT))/shims/home \
	    RS_STEAM_DLC=248750,258341 RS_STEAM_OWNED=206166,222041 $(OUT)/shims/test_shim
	@rm -rf $(OUT)/shims/data $(OUT)/shims/steamdir && mkdir -p $(OUT)/shims/data $(OUT)/shims/steamdir/config
	printf '"users"\n{\n\t"76561197960265738"\n\t{\n\t\t"PersonaName"\t\t"Named"\n\t\t"MostRecent"\t\t"1"\n\t}\n}\n' \
	    > $(OUT)/shims/steamdir/config/loginusers.vdf  # Steam's folder, as the start names it
	env -u RS_STEAM_LANGUAGE -u RS_STEAM_ID -u RS_STEAM_PERSONA -u RS_STEAM_LOG -u RS_STEAM_REAL_LIB -u SteamAppId \
	    -u RS_STEAM_GAME_DIR RS_STEAM_DIR=$(abspath $(OUT))/shims/steamdir RS_TEST_PERSONA=Named \
	    RS_STEAM_MODE=stub RS_STEAM_DATA_DIR=$(abspath $(OUT))/shims/data HOME=$(abspath $(OUT))/shims/home \
	    RS_STEAM_DLC=248750,258341 RS_STEAM_OWNED=206166,222041 $(OUT)/shims/test_shim

# The renderer's own tests that need no window (shims/opengl/test, shims/cg/tests), as the Mac's ctest runs them:
# an offscreen context drawn into and read back with exact pixels, and the Cg library's hand-written programs on
# both of its backends, every call checked for an OpenGL error.
GL_TEST_FLAGS = -std=gnu11 -O1 -g -Wno-deprecated-declarations -Icompat -include compat/rs_linux.h -I$(GLDIR) -I$(OGL)/src
GL_TEST_LIBS = -L$(OUT) -lRSOpenGL -Wl,-rpath,'$$ORIGIN/..' -ldl -lm -pthread
$(GLDIR)/gfx_offscreen_test: $(OGL)/test/gfx_offscreen_test.c $(OUT)/libRSOpenGL.so
	$(CC) $(GL_TEST_FLAGS) $< $(OUT)/shims/compat.o -o $@ $(GL_TEST_LIBS)
# (the context over a window's own, rs_gfx_create_current, on SDL's window without a display: Learn & Play's)
$(GLDIR)/gfx_current_test: $(OGL)/test/gfx_current_test.c $(OUT)/libRSOpenGL.so
	$(CC) $(GL_TEST_FLAGS) $< $(OUT)/shims/compat.o -o $@ $(shell pkg-config --cflags --libs sdl3) -lEGL $(GL_TEST_LIBS)
$(GLDIR)/cg_render_test: ../shims/cg/tests/render_test.c $(OUT)/libCg.so $(OUT)/libRSOpenGL.so
	$(CC) $(GL_TEST_FLAGS) -I$(CGS) $< $(OUT)/shims/compat.o -o $@ -L$(OUT) -lCg $(GL_TEST_LIBS)
# (what a tile-based chip need not move: on, on with what is given up filled first, and off)
$(GLDIR)/tile_gl_test: test/tile_gl_test.c $(OUT)/libRSOpenGL.so
	$(CC) $(GL_TEST_FLAGS) $< $(OUT)/shims/compat.o -o $@ $(GL_TEST_LIBS)
check-gl: gl $(GLDIR)/gfx_offscreen_test $(GLDIR)/gfx_current_test $(GLDIR)/cg_render_test $(GLDIR)/tile_gl_test
	for tiles in 1 poison 0; do RS_GL_BACKEND=gl RS_GL_CHECK=1 RS_GL_TILES=$$tiles $(GLDIR)/tile_gl_test || exit 1; done
	@# (uploads in halves, around a fault of v3d's: every one, and as the chip has it)
	$(CC) $(GL_TEST_FLAGS) test/halves_gl_test.c $(OUT)/shims/compat.o -o $(GLDIR)/halves_gl_test \
	    -L$(OUT) -lRSOpenGL -Wl,-rpath,'$$ORIGIN/..' -ldl -lm -pthread
	RS_GL_BACKEND=gl RS_GL_CHECK=1 RS_GL_HALVES=1 $(GLDIR)/halves_gl_test
	env -u RS_GL_HALVES RS_GL_BACKEND=gl RS_GL_CHECK=1 $(GLDIR)/halves_gl_test
	RS_GL_BACKEND=gl RS_GL_CHECK=1 $(GLDIR)/gfx_offscreen_test
	env -u RS_GL_BACKEND SDL_VIDEODRIVER=offscreen RS_GL_CHECK=1 $(GLDIR)/gfx_current_test
	RS_GL_BACKEND=gl RS_CG_BACKEND=arb $(GLDIR)/cg_render_test
	RS_GL_BACKEND=gl RS_CG_BACKEND=glsl RS_CG_PAIR_CACHE=0 $(GLDIR)/cg_render_test
check-gl: check-hdr

# HDR (src/hdr.h): its mathematics on the CPU, as the Mac's ctest runs them; and in OpenGL, with no HDR screen, the
# formulas in their shaders and a frame made as the games make theirs, through both programs' ways into the window,
# its values read back as nits: with and without multisampling, a render scale, and a window of 8 bits.
HDR_TEST_SRC = test/hdr_gl_test.c src/hdr.c src/hdr_window.c src/gl_pass.c src/upscale.c src/picture_grade.c src/sdl_screen.c \
    src/vk_window.c src/frame_wait.c $(PLATFORM)/src/rsp_overlay.c
$(OUT)/hdr_gl_test: $(HDR_TEST_SRC) src/hdr.h src/gl_pass.h $(PLATFORM)/include/rsp_hdr.h $(OUT)/shims/compat.o | gl
	$(CC) $(GL_TEST_FLAGS) -Wall -Wno-comment -Isrc -I$(PLATFORM)/include -I../shims/include $(HDR_TEST_SRC) $(OUT)/shims/compat.o -o $@ \
	    $(shell pkg-config --cflags --libs sdl3) -L$(OUT) -lRSOpenGL -Wl,-rpath,'$$ORIGIN' -ldl -lm -pthread
$(OUT)/rsp_hdr_test: $(PLATFORM)/test/rsp_hdr_test.c $(PLATFORM)/include/rsp_hdr.h
	$(CC) -std=gnu11 -Wall -Wextra -O2 -I$(PLATFORM)/include -o $@ $< -lm
HDR_TEST = env -u RS_METAL_SCALE -u RS_METAL_MSAA -u RS_HDR_WHITE -u RS_HDR_PEAK -u RS_HDR_BITS -u RS_METAL_SHARPEN SDL_VIDEODRIVER=offscreen
check-hdr: $(OUT)/hdr_gl_test $(OUT)/rsp_hdr_test
	$(OUT)/rsp_hdr_test
	@for t in "formulas" "off" "auto" "auto lp" "glow" "glow lp"; do $(HDR_TEST) $(OUT)/hdr_gl_test $$t 2>$(OUT)/hdr_gl_test.log \
	   || { cat $(OUT)/hdr_gl_test.log; exit 1; }; done
	@for e in "RS_METAL_MSAA=4 glow" "RS_METAL_MSAA=4 glow lp" "RS_METAL_MSAA=4 auto lp" "RS_METAL_SCALE=150 glow" \
	   "RS_METAL_SCALE=50 auto" "RS_HDR_BITS=8 auto" "RS_HDR_BITS=8 glow lp"; do set -- $$e; v=$$1; shift; printf "$$v "; \
	   $(HDR_TEST) $$v $(OUT)/hdr_gl_test $$* 2>$(OUT)/hdr_gl_test.log || { cat $(OUT)/hdr_gl_test.log; exit 1; }; done
.PHONY: check-hdr

# The Vulkan renderer's tests (test/check_vulkan.sh): the choice of the renderer and every way back to OpenGL (vk_poor.c
# stands before the system's libvulkan and hides what a poorer card lacks); its window (vk_window_test.c), and the picture's
# way into it against the OpenGL shell's (test/vk_picture_test.c); the Metal core's cases on Vulkan and on OpenGL, the
# pictures compared; and what draws through the renderer: Cg's test and the D3D9 layer's. On Mesa's software driver with
# Vulkan's validation layer, which both have to be here (Fedora: mesa-vulkan-drivers, vulkan-validation-layers);
# RS_VK_CARD=1 adds the graphics card. `make -C linux check-vulkan`
$(GLDIR)/vk_select_test: $(OGL)/test/vk_select_test.c $(OUT)/libRSOpenGL.so
	$(CC) $(GL_TEST_FLAGS) $< $(OUT)/shims/compat.o -o $@ $(GL_TEST_LIBS)
$(GLDIR)/vk_trouble_test: $(OGL)/test/vk_trouble_test.c $(OUT)/libRSOpenGL.so
	$(CC) $(GL_TEST_FLAGS) $< $(OUT)/shims/compat.o -o $@ $(GL_TEST_LIBS)
$(GLDIR)/vulkan_core_test: $(OGL)/test/metal_core_test.c $(OUT)/libRSOpenGL.so
	$(CC) $(GL_TEST_FLAGS) $< $(OUT)/shims/compat.o -o $@ $(GL_TEST_LIBS)
$(VKO)/poor/libvulkan.so.1: $(OGL)/test/vk_poor.c $(OGL)/test/vk_poor_card.c
	@mkdir -p $(VKO)/poor
	$(CC) -std=gnu11 -O1 -g -Wall -shared -fPIC -fvisibility=hidden -o $@ $^ -ldl
$(GLDIR)/vk_window_test: $(OGL)/test/vk_window_test.c $(OUT)/libRSOpenGL.so
	$(CC) $(GL_TEST_FLAGS) $< $(OUT)/shims/compat.o -o $@ $(shell pkg-config --cflags --libs sdl3) $(GL_TEST_LIBS)
# (-rdynamic: the overlay finds the runtime's count of a mod's time by name)
$(GLDIR)/rsp_overlay_test: $(PLATFORM)/test/rsp_overlay_test.c $(PLATFORM)/src/rsp_overlay.c $(PLATFORM)/src/rsp_overlay_text.c \
    $(OUT)/shell/overlay_text.o $(OUT)/libRSOpenGL.so
	$(CC) $(GL_TEST_FLAGS) -rdynamic -Wno-comment -I$(PLATFORM)/include $(filter %.c %/overlay_text.o,$^) $(OUT)/shims/compat.o -o $@ $(GL_TEST_LIBS)
# (beside libRSSystemGL.so, where the shell's supersampling looks for it)
VK_PICTURE_SRC = test/vk_picture_test.c src/vk_window.c src/frame_wait.c src/upscale.c src/picture_grade.c \
    src/gl_pass.c src/sdl_screen.c src/hdr.c src/hdr_window.c \
    $(PLATFORM)/src/rsp_overlay.c ../win-x86/app/lp_screen.c
$(OUT)/vk_picture_test: $(VK_PICTURE_SRC) $(OUT)/libRSOpenGL.so
	$(CC) $(SHELL_CFLAGS) -I$(GLDIR) -I../win-x86/app $(VK_PICTURE_SRC) $(OUT)/shims/compat.o -o $@ \
	    $(SDL_LIBS:-lGL=) -L$(OUT) -lRSOpenGL -Wl,-rpath,'$$ORIGIN' -ldl -lm -pthread
check-vulkan: vulkan $(GLDIR)/vk_select_test $(GLDIR)/vk_trouble_test $(GLDIR)/vulkan_core_test $(VKO)/poor/libvulkan.so.1 $(GLDIR)/gfx_offscreen_test \
    $(GLDIR)/gfx_current_test $(GLDIR)/cg_render_test $(GLDIR)/d3d9_test \
    $(GLDIR)/vk_window_test $(OUT)/vk_picture_test $(OUT)/hdr_gl_test $(GLDIR)/rsp_overlay_test
	test/check_vulkan.sh $(OUT)

# A recording of a game's OpenGL calls drawn again (gl/test/glreplay.c), by OpenGL or by the Vulkan renderer, for pictures to
# compare and for times. A recording holds the game's textures and shaders: it stays on the PC it was made on.
# `make -C linux glreplay`
$(GLDIR)/glrec_replay.inc: gl/gen_glrec.py $(GLDIR)/gl_api.inc
	$(PYTHON) gl/gen_glrec.py $(GLDIR)/headers $(GLDIR)/glrec_record.inc $@
glreplay: $(GLDIR)/glreplay
$(GLDIR)/glreplay: gl/test/glreplay.c $(GLDIR)/glrec_replay.inc
	$(CC) -std=gnu11 -O2 -g -Wall -Wno-misleading-indentation -I$(GLDIR) $< -o $@ -ldl

# Learn & Play's D3D9 layer (win-x86/shims/d3d9, with the pieces of its Win32 layer and runtime it is linked with)
# and its host test, as win-x86/test/d3d9_test.sh runs them on the Mac: no game and no guest code, the layer's draws
# read back pixel by pixel, here on the renderer's OpenGL backend with every call checked for an OpenGL error. The
# layer takes Darwin's clock from compat/, as the renderer does. With the context's hand-over between threads
# (lp/d3d9_ctx_egl.c), which the test runs on two.
LP = ../win-x86
D3D9_TEST_SRC = $(LP)/test/d3d9_test.c $(sort $(wildcard $(LP)/shims/d3d9/*.c)) $(LP)/shims/win32_d3d9.c \
    $(LP)/shims/win32_frame.c $(LP)/shims/win32_guestobj.c $(RUNTIME)/rc32_mem.c $(RUNTIME)/rc32_image.c \
    $(RUNTIME)/rc32_teb.c $(RUNTIME)/rc32_seh.c lp/d3d9_ctx_egl.c
$(GLDIR)/d3d9_test: $(D3D9_TEST_SRC) $(wildcard $(LP)/shims/d3d9/*.h) $(OUT)/libRSOpenGL.so
	$(CC) -std=gnu11 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-format-truncation \
	    -DRC_GUEST32 -Icompat -include compat/rs_linux.h -I$(RUNTIME) -I$(LP)/shims -I$(LP)/shims/d3d9 -I$(OGL)/src \
	    -I$(PLATFORM)/include $(D3D9_TEST_SRC) $(OUT)/shims/compat.o -o $@ $(GL_TEST_LIBS)
check-d3d9: gl $(GLDIR)/d3d9_test
	RS_GL_BACKEND=gl RS_GL_CHECK=1 $(GLDIR)/d3d9_test
	RS_GL_BACKEND=gl RS_GL_CHECK=1 RS_METAL_MSAA=4 $(GLDIR)/d3d9_test
	RS_GL_BACKEND=gl RS_GL_CHECK=1 RS_GL_TILES=1 $(GLDIR)/d3d9_test
	RS_GL_BACKEND=gl RS_GL_CHECK=1 RS_GL_TILES=poison $(GLDIR)/d3d9_test
	RS_GL_BACKEND=gl RS_GL_CHECK=1 LP_D3D9_FILL=check $(GLDIR)/d3d9_test
	RS_GL_BACKEND=gl RS_GL_CHECK=1 LP_D3D9_UNSYNC=1 LP_D3D9_MAPPED=1 LP_D3D9_FILL=check $(GLDIR)/d3d9_test
	RS_GL_BACKEND=gl RS_GL_CHECK=1 LP_D3D9_UNSYNC=1 $(GLDIR)/d3d9_test

# The renderer's, the Cg library's and the D3D9 layer's tests on OpenGL ES 3 (gl/gles.c): as Mesa has it, and as a phone's
# lesser OpenGL ES may be (no S3TC, 256 vertex uniform vectors, 3.0, no extension the layer asks for). Then the OpenGL
# calls of one run recorded (gl/glrec.c) and drawn again by gl/test/glreplay.c, on desktop OpenGL and on OpenGL ES. And a
# run with programs the driver refuses: a line of the log each, and no OpenGL error. A build of its own, as no release has
# either (GLES=1).
# `make -C linux check-gles`
GLES_TEST = RS_GL_BACKEND=gl RS_GL_CHECK=1 RS_GL_ES=1
GLES_LESS = RS_GL_ES_S3TC=0 RS_GL_ES_UNIFORMS=256 RS_GL_ES_30=1 RS_GL_ES_STRICT=1
check-gles:
	$(MAKE) OUT=$(OUT)/gles GLES=1 check-gles-built
check-gles-built: check-gl check-d3d9
	$(GLES_TEST) $(GLDIR)/gfx_offscreen_test
	env -u RS_GL_BACKEND RS_GL_CHECK=1 RS_GL_ES=1 SDL_VIDEODRIVER=offscreen $(GLDIR)/gfx_current_test
	$(GLES_TEST) RS_CG_BACKEND=glsl RS_CG_PAIR_CACHE=0 $(GLDIR)/cg_render_test
	$(GLES_TEST) $(GLES_LESS) $(GLDIR)/gfx_offscreen_test
	$(GLES_TEST) $(GLES_LESS) RS_CG_BACKEND=glsl RS_CG_PAIR_CACHE=0 $(GLDIR)/cg_render_test
	$(GLES_TEST) $(GLDIR)/d3d9_test
	$(GLES_TEST) RS_METAL_MSAA=4 $(GLDIR)/d3d9_test
	$(GLES_TEST) LP_D3D9_UNSYNC=1 LP_D3D9_MAPPED=1 $(GLDIR)/d3d9_test
	$(GLES_TEST) $(GLES_LESS) $(GLDIR)/d3d9_test
	$(GLES_TEST) RS_GL_ES_S3TC=0 RS_GL_ES_TEX=etc2 $(GLDIR)/d3d9_test
	$(CC) -std=gnu11 -O1 -g -Wall -Wextra gl/test/gles_tex_test.c gl/gles_tex.c -o $(GLDIR)/gles_tex_test -ldl
	RS_GL_ES=1 $(GLDIR)/gles_tex_test $(abspath $(OUT))/libRSSystemGL.so
	RS_GL_ES=1 $(GLES_LESS) $(GLDIR)/gles_tex_test $(abspath $(OUT))/libRSSystemGL.so
	RS_GL_ES=1 RS_GL_ES_S3TC=0 RS_GL_ES_TEX=etc2 $(GLDIR)/gles_tex_test $(abspath $(OUT))/libRSSystemGL.so
	$(CC) -std=gnu11 -O2 -g -Wall -Wno-misleading-indentation -I$(GLDIR) gl/test/glreplay.c -o $(GLDIR)/glreplay -ldl
	RS_GL_BACKEND=gl RS_GL_RECORD=$(GLDIR)/d3d9_test.rec $(GLDIR)/d3d9_test
	REPLAY_CHECK=1 $(GLDIR)/glreplay $(abspath $(OUT))/libRSSystemGL.so $(GLDIR)/d3d9_test.rec
	REPLAY_CHECK=1 RS_GL_ES=1 $(GLDIR)/glreplay $(abspath $(OUT))/libRSSystemGL.so $(GLDIR)/d3d9_test.rec
	REPLAY_CHECK=1 RS_GL_ES=1 RS_GL_ES_FAIL=3 $(GLDIR)/glreplay $(abspath $(OUT))/libRSSystemGL.so $(GLDIR)/d3d9_test.rec 2>/dev/null | grep -x 'errors 0'
	@rm -f $(GLDIR)/d3d9_test.rec

# Learn & Play's audio layer (win-x86/shims/audio: its shared core and its WASAPI and winmm faces, as they are, with
# linux/compat's Darwin names) on the Linux edition's sound: its host (lp/lp_audio.c) on the Darwin layer's Core Audio
# and the backends, as the Mac game's program has them. Where the program has its sound (SDL 3 and ALSA to build with).
# `make -C linux check-lp-audio` (run by check): the layer's test, test_audio, with no sound system, and on a made-up
# one (lp/test/made_up_backend.c) with its inputs as they come and handed over, each without and with
# RS_AUDIO_ONE_CALLBACK=1.
ifneq ($(AUDIO_CFLAGS),)
LPA = $(LP)/shims/audio
LPOUT = $(OUT)/lp
# (its objects in a folder of their own, with flags of their own: lp/lp.mk builds the program's beside it)
LPA_OUT = $(LPOUT)/audio
LPA_CFLAGS = -std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-format-truncation \
    -fno-strict-aliasing -pthread $(CFLAGS) -DRC_GUEST32 -Icompat -include compat/rs_linux.h -I$(RUNTIME) -I$(LP)/shims \
    -I$(LPA) -I$(POLICY) -Isrc -Idarwin -Ilp
LP_AUDIO_OBJ = $(LPA_OUT)/wa_engine.o $(LPA_OUT)/wa_ask.o $(LPA_OUT)/wa_com.o $(LPA_OUT)/wa_winmm.o
$(LP_AUDIO_OBJ): $(LPA_OUT)/%.o: $(LPA)/%.c $(wildcard $(LPA)/*.h) $(wildcard ../shims/coreaudio/*.h) \
    $(LP)/shims/win32_guestobj.h $(LP)/shims/win32_shims.h $(COMPAT_H)
	@mkdir -p $(LPA_OUT)
	$(CC) $(LPA_CFLAGS) -c -o $@ $<
$(LPA_OUT)/libwinaudio.a: $(LP_AUDIO_OBJ)
	rm -f $@ && $(AR) rcs $@ $^
$(LPA_OUT)/lp_audio.o: lp/lp_audio.c lp/lp_audio.h $(wildcard $(LPA)/*.h) $(wildcard ../shims/coreaudio/*.h) \
    darwin/dw_audio.h darwin/dw.h src/rsl.h src/rsl_audio.h $(COMPAT_H)
	@mkdir -p $(LPA_OUT)
	$(CC) $(LPA_CFLAGS) -c -o $@ $<
# What Learn & Play's program links for its sound (in lp/lp.mk's lp-host.o): the layer, its host, the backends'
# common code, ALSA's and the choice, and of the Darwin layer what they use (its Core Audio, and what that needs: an
# archive of the layer, of which the linker takes those). Each sound server's backend is a module beside the program,
# which finds the program's functions in it (-rdynamic).
$(LPA_OUT)/libdarwin.a: $(LAYER_OBJ)
	@mkdir -p $(LPA_OUT)
	rm -f $@ && $(AR) rcs $@ $^
LP_SOUND_OBJ = $(LPA_OUT)/lp_audio.o $(OUT)/shell/audio_common.o $(or $(ANDROID_LP_OBJ),$(OUT)/shell/audio_alsa.o \
    $(OUT)/shell/audio_exclusive.o $(OUT)/shell/audio_select.o) $(LPA_OUT)/libwinaudio.a $(LPA_OUT)/libdarwin.a
LP_SOUND_LIBS = $(AUDIO_LIBS) -lm -pthread
# The test: the layer through its guest objects, as on the Mac (with the Win32 layer's events and the 32-bit runtime)
LPA_RT = rc32_mem rc32_teb rc32_image rc32_seh rc_file
$(LPA_OUT)/rt_%.o: $(RUNTIME)/%.c
	@mkdir -p $(LPA_OUT)
	$(CC) $(LPA_CFLAGS) -w -c -o $@ $<
$(LPA_OUT)/win32_guestobj.o $(LPA_OUT)/win32_ksync.o: $(LPA_OUT)/%.o: $(LP)/shims/%.c
	@mkdir -p $(LPA_OUT)
	$(CC) $(LPA_CFLAGS) -w -c -o $@ $<
LP_TEST_SRC = $(LPA)/tests/test_audio.c lp/test/audio_setup.c lp/test/made_up_backend.c
$(LPOUT)/test_audio: $(LP_TEST_SRC) $(LP_SOUND_OBJ) $(LPA_OUT)/win32_guestobj.o $(LPA_OUT)/win32_ksync.o \
    $(LPA_RT:%=$(LPA_OUT)/rt_%.o) $(OUT)/shims/compat.o
	$(CC) $(LPA_CFLAGS) $(LDFLAGS) -rdynamic -o $@ $(LP_TEST_SRC) $(LP_SOUND_OBJ) $(LPA_OUT)/win32_guestobj.o \
	    $(LPA_OUT)/win32_ksync.o $(LPA_RT:%=$(LPA_OUT)/rt_%.o) $(OUT)/shims/compat.o $(LP_SOUND_LIBS)
# (the sound servers' modules beside it, as the program's are: --system finds them there)
LP_TEST_MODULES = $(AUDIO_MODULES:$(OUT)/%=$(LPOUT)/%)
$(LP_TEST_MODULES): $(LPOUT)/%: $(OUT)/%
	@mkdir -p $(LPOUT)
	ln -sf ../$* $@
check-lp-audio: $(LPOUT)/test_audio $(LP_TEST_MODULES)
	RS_AUDIO_LOG=1 $(LPOUT)/test_audio
	RS_AUDIO_LOG=1 $(LPOUT)/test_audio --made-up
	RS_AUDIO_LOG=1 $(LPOUT)/test_audio --made-up hand
	RS_AUDIO_LOG=1 $(LPOUT)/test_audio --made-up last
	RS_AUDIO_LOG=1 $(LPOUT)/test_audio --made-up hand last
LP_AUDIO_CHECK = check-lp-audio
endif

# (the shared audio policy's header, with compat's Core Audio names: the layer answers its calls)
$(OUT)/test/layer_test.o: ALL_CFLAGS += -Icompat -I$(POLICY)
# (its own reading of the wall clock: a clock set back while the layer waits)
$(OUT)/layer_test: $(OUT)/test/layer_test.o $(LAYER_OBJ)
	$(CC) $(LDFLAGS) -Wl,--wrap=clock_gettime -o $@ $^ $(LIBS)

# The layer's vector maths (darwin/dw_simd.c, dw_accelerate.c with PFFFT) on either architecture, against references
# in doubles: SSE's and libmvec's on x86-64, NEON's and the C library's on arm64.
$(OUT)/vector_test: $(OUT)/test/vector_test.o $(LAYER_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

# The zlib, AES and 7-Zip decoder the program puts in the game's place, against the game's own on the same inputs (the
# image loaded as the program loads it; RS_GAME_DIR, the game's folder, adds its archives and songs).
CRYPTO_TEST_CFLAGS = -I$(ZLIBNG)/include $(NATIVE_CFLAGS) -I$(GAME)/test -Wno-sign-compare -Wno-unused-variable
$(OUT)/test/crypto_test.o: test/crypto_test.c $(GAME)/test/crypto_cases.h $(ZLIBNG)/lib/libz.a $(OUT)/target/rc_target_names.h
	@mkdir -p $(dir $@)
	$(CC) $(CRYPTO_TEST_CFLAGS) -O2 -c -o $@ $<
$(OUT)/crypto_test: $(OUT)/test/crypto_test.o $(filter-out $(OUT)/src/main.o,$(OBJ)) $(NATIVE_OBJ) $(SHELL_OBJ) \
    $(PICTURES)/lib/libpictures.a $(ZLIBNG)/lib/libz.a
	$(CC) $(LDFLAGS) -rdynamic -o $@ $(filter-out $(ZLIBNG)/lib/libz.a,$^) -Wl,--exclude-libs,libz.a $(ZLIBNG)/lib/libz.a \
	    $(LIBS) $(SDL_LIBS) $(AUDIO_LIBS) -Wl,-rpath,'$$ORIGIN'

# The game's libpng, libjpeg and Lua and the libraries put in their place (src/libraries.c), on the same inputs.
LIBRARIES_CASES = vectors png_cases jpeg_cases picture_loaders lua_cases lua_api_cases lua_drive
$(OUT)/test/libraries_test.o: test/libraries_test.c $(LIBRARIES_CASES:%=$(GAME)/test/%.h) $(PICTURES)/lib/libpictures.a \
    $(OUT)/target/rc_target_names.h $(OUT)/target/overrides_lua.inc
	@mkdir -p $(dir $@)
	$(CC) $(PICTURES_CFLAGS) $(LUA_CFLAGS) -I$(ZLIBNG)/include $(NATIVE_CFLAGS) -I$(GAME)/test -Wno-sign-compare -Wno-unused-variable \
	    -Wno-cast-function-type -O2 -c -o $@ $<
$(OUT)/libraries_test: $(OUT)/test/libraries_test.o $(filter-out $(OUT)/src/main.o,$(OBJ)) $(NATIVE_OBJ) $(SHELL_OBJ) \
    $(PICTURES)/lib/libpictures.a $(ZLIBNG)/lib/libz.a
	$(CC) $(LDFLAGS) -rdynamic -o $@ $(filter-out $(ZLIBNG)/lib/libz.a,$^) -Wl,--exclude-libs,libz.a $(ZLIBNG)/lib/libz.a \
	    $(LIBS) $(SDL_LIBS) $(AUDIO_LIBS) -Wl,-rpath,'$$ORIGIN'

# The shared AES (shims/game/src/crypto_aes.c) with no game, on either architecture: the published answers, and the
# processor's instructions held to the reference code.
$(OUT)/aes_test: $(GAME)/test/aes_test.c $(GAME)/src/crypto_aes.c $(GAME)/src/crypto_internal.h $(GAME)/include/rs_crypto.h
	$(CC) -std=gnu11 -Wall -Wextra -O2 -g -pthread -I$(GAME)/include -o $@ $<
# The LZMA SDK's decoder as it is built above, its loop in assembly, held to its loop in C, with no game: streams that
# lzma_test.py packs, whole, in pieces and damaged.
$(OUT)/lzma_test: $(GAME)/test/lzma_test.c $(LZMA_OBJ) $(LZMA)/C/LzmaDec.c $(wildcard $(LZMA)/C/*.h)
	$(CC) -std=gnu11 -Wall -Wextra -O2 -g -o $@ $< $(LZMA_OBJ)
LZMA_TEST = $(PYTHON) $(GAME)/test/lzma_test.py $(OUT)/lzma_test
# The game's JSON run natively (overrides/src/json_glue.c) against the game's own functions, on values the game's parser
# makes of made-up texts (and of a profile, JSON_PROFILE), in this process: the image loaded as the program loads it.
$(OUT)/test/json_test.o: test/json_test.c $(OUT)/target/rc_target_names.h
	@mkdir -p $(dir $@)
	$(CC) $(NATIVE_CFLAGS) -O2 -c -o $@ $<
$(OUT)/json_test: $(OUT)/test/json_test.o $(filter-out $(OUT)/src/main.o,$(OBJ)) $(NATIVE_OBJ) $(SHELL_OBJ) \
    $(PICTURES)/lib/libpictures.a $(ZLIBNG)/lib/libz.a
	$(CC) $(LDFLAGS) -rdynamic -o $@ $(filter-out $(ZLIBNG)/lib/libz.a,$^) -Wl,--exclude-libs,libz.a $(ZLIBNG)/lib/libz.a \
	    $(LIBS) $(SDL_LIBS) $(AUDIO_LIBS) -Wl,-rpath,'$$ORIGIN'

# The Mac game's busiest functions run natively: `make -C linux busy-check IMAGE=... BUSY_ANSWERS=FOLDER`. On x86-64
# each test calls the game's own machine code and the native function, and keeps the game's answers in the folder; on
# arm64 the native one is held to those.
BUSY_HERE = $(strip $(foreach m,$(BUSY),$(if $(wildcard $(TARGET)/names/overrides/$m.list),$m)))
BUSY_ANSWERS ?= $(OUT)/busy-answers
# (on x86-64 they stand in for what clang made of the same sums at -O3, four side by side where it could: gcc does that
# at -O3, and once no sum has to set the processor's flags. The answers stay the same to the bit: the tests)
BUSY_FAST = $(if $(filter x86_64,$(ARCH)),-O3 -fno-trapping-math -fno-math-errno)
$(BUSY:%=$(OUT)/native/%_glue.o): $(OUT)/native/%_glue.o: $(OVERRIDES)/src/%_glue.c \
    $(wildcard $(OVERRIDES)/src/busy*.h) $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/native
	$(CC) $(NATIVE_CFLAGS) $(BUSY_FAST) -Wno-unused-variable -ffp-contract=off -c -o $@ $<
$(BUSY:%=$(OUT)/test/%_test.o): $(OUT)/test/%_test.o: test/%_test.c $(wildcard test/busy_*.h) \
    $(wildcard $(OVERRIDES)/src/busy*.h) $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/test
	$(CC) $(NATIVE_CFLAGS) -I$(OVERRIDES)/src -Wno-unused-variable -ffp-contract=off -c -o $@ $<
ifeq ($(ARCH),x86_64)
$(BUSY:%=$(OUT)/%_test): $(OUT)/%_test: $(OUT)/test/%_test.o \
    $(filter-out $(OUT)/src/main.o,$(OBJ)) $(NATIVE_OBJ) $(SHELL_OBJ) $(PICTURES)/lib/libpictures.a $(ZLIBNG)/lib/libz.a
	$(CC) $(LDFLAGS) -rdynamic -o $@ $(filter-out $(ZLIBNG)/lib/libz.a,$^) -Wl,--exclude-libs,libz.a $(ZLIBNG)/lib/libz.a \
	    $(LIBS) $(SDL_LIBS) $(AUDIO_LIBS) -Wl,-rpath,'$$ORIGIN'
BUSY_KEPT = --write
else
# (the runtime, and a function that stops in the place of each translated one a native one keeps beside it or calls: a
# weak one, for a test may have its own)
$(BUSY:%=$(OUT)/%_test): $(OUT)/%_test: $(OUT)/test/%_test.o $(OUT)/native/%_glue.o $(RT64_OBJ) \
    $(OUT)/native/compat.o
	nm -u $(OUT)/native/$*_glue.o | $(PYTHON) -I mac/test/nogame.py | grep -v rc_table | \
	    sed 's/^void [FWI]_/__attribute__((weak)) &/' > $(OUT)/test/$*_nogame.c
	$(CC) $(NATIVE_CFLAGS) $(LDFLAGS) -rdynamic -o $@ $^ $(OUT)/test/$*_nogame.c -ldl -lm -pthread
BUSY_KEPT = --against
endif
busy-check: $(BUSY_HERE:%=$(OUT)/%_test)
	@mkdir -p $(BUSY_ANSWERS); for m in $(BUSY_HERE); do \
	   if [ ! -f "$(IMAGE)" ]; then echo "no image at $(IMAGE): the native $$m not compared"; continue; fi; \
	   if [ "$(BUSY_KEPT)" = --against ] && [ ! -f $(BUSY_ANSWERS)/$$m.answers ]; then \
	     echo "no answers of x86-64's in $(BUSY_ANSWERS): the native $$m not compared"; continue; fi; \
	   $(OUT)/$${m}_test "$(IMAGE)" $(BUSY_KEPT) $(BUSY_ANSWERS)/$$m.answers || exit 1; \
	 done
.PHONY: busy-check
ifneq ($(BUSY_HERE),)
check: busy-check
endif

# The calls native code makes into the game's code (src/direct.c), on functions of the test's own.
$(OUT)/call_test: test/call_test.c $(OUT)/native/direct.o
	$(CC) -std=gnu11 -Wall -Wextra -O2 -g -o $@ $^ $(LIBS)

# The network guard as a mod meets it: the Mac's self-test, built as a library and loaded by a program the guard is
# linked into (test/netguard_host.c).
$(OUT)/test/netguard_test.so: $(NETGUARD)/netguard_test.c
	@mkdir -p $(OUT)/test
	$(CC) -std=gnu11 -Wall -O1 -fPIC -shared -D_GNU_SOURCE -Dmain=netguard_test_main -o $@ $<
$(OUT)/netguard_test: test/netguard_host.c $(OUT)/native/netguard.o
	$(CC) -std=gnu11 -Wall -Wextra -O2 -g -rdynamic -o $@ $^ -ldl -pthread

# The wait for the screen (src/frame_wait.c), against a desktop made up in the test, SDL's calls too: its headers alone.
# Where the shell is built (SDL 3).
ifneq ($(SDL_LIBS),)
$(OUT)/wait_test: test/wait_test.c src/frame_wait.c src/rsl_sdl.h src/rsl.h
	@mkdir -p $(OUT)
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -O2 -g $(shell pkg-config --cflags sdl3) -Isrc \
	    -o $@ test/wait_test.c src/frame_wait.c -ldl
WAIT_TEST = $(OUT)/wait_test
endif

# The real-time threads' run-time limit (src/audio_common.c): a real-time thread that runs past it goes on. Skipped
# where no thread can be made real-time (a container, a program started over SSH).
$(OUT)/rt_test: test/rt_test.c src/audio_common.c src/rsl_audio.h src/rsl.h darwin/dw.h
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -fno-strict-aliasing -O2 -g -pthread -Isrc -Idarwin \
	    -o $@ test/rt_test.c src/audio_common.c -ldl

# Exclusive mode's device list (src/audio_exclusive.c) over a made-up sound server: one listing of it at a time. Where
# the sound is built (ALSA).
ifneq ($(ALSA_LIBS),)
$(OUT)/listing_test: test/listing_test.c $(OUT)/shell/audio_exclusive.o $(OUT)/shell/audio_common.o \
    $(OUT)/shell/audio_alsa.o
	$(CC) $(AUDIO_CFLAGS) -o $@ $^ $(AUDIO_LIBS) -lm
LISTING_TEST = $(OUT)/listing_test
endif

# A name in a folder whatever its letter case, with the folder's names kept (runtime/rc_folder.c, both games')
$(OUT)/folder_test: test/folder_test.c $(RUNTIME)/rc_folder.c $(RUNTIME)/rc_folder.h
	@mkdir -p $(OUT)
	$(CC) -std=gnu11 -Wall -Wextra -O2 -g -pthread -o $@ $<

# The games' strings counted (overrides/src/utf8_text.h), against the game's way
$(OUT)/text_test: test/text_test.c $(OVERRIDES)/src/utf8_text.h
	@mkdir -p $(OUT)
	$(CC) -std=gnu11 -Wall -Wextra -O2 -g -o $@ $<

ifeq ($(ARCH),aarch64)
# The 64-bit runtime (RT64 above) with no game: calls each way between native code and functions of the test's own
# in translated code's place, setjmp and longjmp, threads, the big native stack of the app's seam, variadic calls by
# AAPCS64. Given the image (rt64_test IMAGE), the image bound as rc_image.c binds it here, held to x86-64's report.
# (the seam's calls into the shell are the test's own stand-ins: its big stack makes none)
RT64_APP = ../tools/ws7/recomp/app
$(OUT)/rt64/seam_platform.o: $(RT64_APP)/seam_platform.c $(RT64_APP)/seam.h $(OUT)/target/rc_target_names.h
	@mkdir -p $(OUT)/rt64
	$(CC) $(NATIVE_CFLAGS) -fno-omit-frame-pointer -I../shims/platform/include -I$(RT64_APP) -c -o $@ $<
$(OUT)/rt64_test: test/rt64_test.c $(RT64_OBJ) $(OUT)/rt64/seam_platform.o $(OUT)/native/compat.o
	$(CC) $(NATIVE_CFLAGS) -fno-omit-frame-pointer $(LDFLAGS) -rdynamic -o $@ test/rt64_test.c $(RT64_OBJ) \
	    $(OUT)/rt64/seam_platform.o $(OUT)/native/compat.o -ldl -lm -pthread
endif

# What the program writes into the game's code (src/patch.c: edits, mid points), on code of the test's own.
$(OUT)/patch_test: test/patch_test.c src/patch.c src/mods.c src/rsl.h
	$(CC) $(NATIVE_CFLAGS) -o $@ $<

$(OUT)/imports_table.inc: darwin-imports.tsv bink-imports.tsv gen_import_table.py import_census.py
	@mkdir -p $(OUT)
	$(PYTHON) gen_import_table.py $@

$(OUT)/src/imports.o: $(OUT)/imports_table.inc

# The game's addresses by name (RC_ADDR_<name>), from the Mac target's tables as every edition's build has them.
$(OUT)/target/rc_target_names.h: $(TARGET)/targets.py $(wildcard $(TARGET)/mac-x64/*) $(wildcard $(TARGET)/names/*)
	@mkdir -p $(OUT)/target
	$(PYTHON) $(TARGET)/targets.py gen --target mac-x64 $(OUT)/target >/dev/null

$(OUT)/src/main.o: $(OUT)/target/rc_target_names.h
# (the runtime's own header, rc_hook.h: the mods' home, their names in a crash report, the hook points' trace)
$(OUT)/src/main.o $(OUT)/src/loader.o: ALL_CFLAGS += -I$(RUNTIME)

$(OUT)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(ALL_CFLAGS) -MMD -MP -c -o $@ $<

# (EMULATED=1: a build in an emulated system, as container-build.sh makes one for another machine's architecture:
# the tests are told so (RS_EMULATED=1), and leave out what qemu-user can't do, saying so: the network guard's test
# the system-call filter, which qemu-user has not got, and the setup's a stopped build's end, whose signal it loses)
EMULATED_ENV = $(if $(filter 1,$(EMULATED)),RS_EMULATED=1 )
NETGUARD_TEST = $(EMULATED_ENV)$(OUT)/netguard_test $(OUT)/test/netguard_test.so
ifeq ($(ARCH),x86_64)
check: $(OUT)/rs-rearmed test/mod_names.list $(OUT)/layer_test $(OUT)/vector_test $(OUT)/call_test $(OUT)/patch_test \
    $(OUT)/netguard_test $(OUT)/test/netguard_test.so $(OUT)/crypto_test $(OUT)/libraries_test $(OUT)/json_test \
    $(OUT)/aes_test $(OUT)/lzma_test $(OUT)/rt_test $(LISTING_TEST) $(OUT)/folder_test $(OUT)/text_test $(WAIT_TEST) check-steam \
    $(LP_AUDIO_CHECK)
	$(OUT)/layer_test
	$(LISTING_TEST)
	$(OUT)/folder_test
	$(OUT)/folder_test off
	$(OUT)/text_test
	$(OUT)/vector_test
	$(OUT)/call_test
	$(OUT)/patch_test
	$(NETGUARD_TEST)
	$(OUT)/aes_test
	$(LZMA_TEST)
	$(OUT)/rt_test
	$(WAIT_TEST)
	@# the names a mod looks up in the program (test/mod_names.list): among its dynamic symbols, and SDL 3 its library
	@names=$$(nm -D --defined-only $(OUT)/rs-rearmed | awk '{print $$NF}'); bad=0; \
	 for n in $$(grep -v '^#' test/mod_names.list); do \
	   echo "$$names" | grep -qx "$$n" || { echo "rs-rearmed does not export $$n, which a mod looks up by name"; bad=1; }; \
	 done; \
	 readelf -d $(OUT)/rs-rearmed | grep -q 'NEEDED.*libSDL3\.so' || { echo "rs-rearmed does not load SDL 3 as its own library"; bad=1; }; \
	 [ $$bad = 0 ] && echo "the names a mod looks up: $$(grep -vc '^#' test/mod_names.list) exported, SDL 3 among the program's libraries"
	@if [ -f "$(IMAGE)" ]; then rm -rf $(OUT)/check-home && mkdir -p $(OUT)/check-home && \
	 RS_NATIVE_HOME=$(abspath $(OUT))/check-home RS_LOAD_MODS=0 $(OUT)/rs-rearmed --image "$(IMAGE)" --init-only && \
	 $(OUT)/crypto_test "$(IMAGE)" $(RS_GAME_DIR) && $(OUT)/libraries_test "$(IMAGE)" && $(OUT)/json_test "$(IMAGE)" $(JSON_PROFILE) && \
	 RS_NATIVE_JSON=check $(OUT)/json_test "$(IMAGE)" $(JSON_PROFILE); \
	 else echo "no image at $(IMAGE): the game's initializers not run, nor the zlib, AES, 7-Zip, libpng, libjpeg, Lua and JSON against the game's"; fi
	@# (the setup's Python the AppImage carries, under the build system's Python: Ubuntu 22.04's 3.10 in the container;
	@# test_loader.py is not here: it builds and runs the tests above itself)
	$(EMULATED_ENV)$(PYTHON) -m unittest discover -s install -p 'test_*.py'
	RC_IMAGE="$(abspath $(IMAGE))" $(PYTHON) test_import_census.py
	RC_IMAGE="$(abspath $(IMAGE))" $(PYTHON) test_first_run.py
else
# arm64: what of the checks is Learn & Play's (the guard, the sound's real-time threads and the sound layer, the Steam
# library its Steam face is built on, Adv Display Settings' rows: lp/lp.mk), the shared AES and LZMA decoder, the Darwin
# layer (its own test and its vector maths) and the recompiler's 64-bit runtime (the Mac game's, for its arm64 build), and the setup's
# Python tests; and the Mac game's translated program, with no game and as its build made it (mac/mac.mk: mac-check,
# mac-init-check)
check: $(OUT)/netguard_test $(OUT)/test/netguard_test.so $(OUT)/rt_test $(OUT)/aes_test $(OUT)/lzma_test $(OUT)/layer_test $(OUT)/vector_test \
    $(OUT)/folder_test $(OUT)/text_test $(OUT)/rt64_test $(LISTING_TEST) $(WAIT_TEST) check-steam $(LP_AUDIO_CHECK)
	$(NETGUARD_TEST)
	$(OUT)/aes_test
	$(LZMA_TEST)
	$(OUT)/layer_test
	$(LISTING_TEST)
	$(OUT)/folder_test
	$(OUT)/folder_test off
	$(OUT)/text_test
	$(OUT)/vector_test
	$(OUT)/rt_test
	$(WAIT_TEST)
	@if [ -f "$(IMAGE)" ]; then echo $(OUT)/rt64_test "$(IMAGE)"; $(OUT)/rt64_test "$(IMAGE)"; \
	 else echo $(OUT)/rt64_test; $(OUT)/rt64_test && echo "no image at $(IMAGE): not bound"; fi
	$(EMULATED_ENV)$(PYTHON) -m unittest discover -s install -p 'test_*.py'
endif

# The SSE of the translated games (tools/ws7/recomp/runtime/rc_sse.h, rc32_sse.h): this processor's forms of its helpers
# against the per-lane ones, and on x86-64 against the instructions themselves
.PHONY: check-sse
check-sse:
	@mkdir -p $(OUT)/test/sse
	cd ../tools/ws7/recomp && CC="$(CC)" $(PYTHON) -m test.x86.ssecases --out $(abspath $(OUT))/test/sse
check: check-sse

# With the NDK's compiler, the Android app's own (`make -C linux android-lp`, which android/build_lp.py runs)
ifneq ($(ANDROID),)
include ../android/android.mk
endif
# Learn & Play's program (its host part, without the game) and its checks: lp/lp.mk
include lp/lp.mk
# The Mac game's on arm64, translated (its host part, without the game) and its check: mac/mac.mk
include mac/mac.mk

# --- the packaged build -------------------------------------------------------------------------------------
#
# `make -C linux appdir`: the program, its libraries and the setup (install/rs_install.py with the Mac's tools it
# uses) as one relocatable folder, laid out as an AppImage's: usr/bin/rs-rearmed is the command (install/launch.sh),
# usr/lib/rs-rearmed the program with its libraries beside it (and the build system's SDL 3: the one library a
# system may lack; ALSA's, OpenGL's and the sound servers' are the system's own: a sound server's module is used
# only where its library is there), usr/share/rs-rearmed the setup.
# `make -C linux appimage` makes the AppImage of it with appimagetool, downloaded once (install/appimage.sh).
# Nothing of the game is in either: the setup gets the game from the user's own Steam.
# ANDROID_PARTS=DIR: with what the installer puts the games on an Android phone with (install/rs_android.py; x86-64's alone, as
# Google has no NDK for Linux on arm64): the app's ready-made parts, which android/build_lp.py and build_mac.py --make-parts DIR
# made on a PC with Android's SDK, and the builds that run on the player's PC. Nothing of a game or of the NDK is in them but
# what the NDK links into every app. Without it the installer has no button for it.
ANDROID_PARTS ?=
APPDIR = $(OUT)/AppDir
APPLIB = $(APPDIR)/usr/lib/rs-rearmed
APPSHARE = $(APPDIR)/usr/share/rs-rearmed
APP_VERSION := $(shell cat ../VERSION)
# The commit built, in the package's BUILD (the installer and the logs say it after the version): container-build.sh
# passes it, as the build container has no git; a build from a checkout finds it itself.
APP_BUILD ?= $(shell git -C .. describe --always --dirty 2>/dev/null)
APP_PROGRAMS = rs-rearmed libsteam_api.so libRSSystemGL.so libRSOpenGL.so libCg.so libRSBink.so $(notdir $(AUDIO_MODULES))
# On arm64 the AppImage carries, in the program's place, the Mac game's part (mac.mk's mac-game/: mac-host.o,
# mac-link.sh, libz.a, modules.txt, protos.json) and its build (install/mac_build_linux.py, install/rs_mac.py): its setup
# builds the Mac game's program on the PC, as Learn & Play's is built. MAC_GAME=0 (or empty) leaves them out, and the
# AppImage is Learn & Play's alone.
ifeq ($(ARCH),aarch64)
MAC_GAME ?= 1
APP_PROGRAMS := $(filter-out rs-rearmed $(if $(filter 1,$(MAC_GAME)),,libsteam_api.so),$(APP_PROGRAMS))
APP_MAC = $(if $(filter 1,$(MAC_GAME)),mac $(OUT)/libsteam_api.so)
endif
# VULKAN=1: with the Vulkan renderer, as a release's has it (install/container-build.sh; what it takes to build is at its
# target, above). The installer's page offers it where it is there.
ifeq ($(VULKAN),1)
APP_PROGRAMS += libRSVulkan.so cg_corpus_load lp_shaders
APP_VULKAN = vulkan
endif
SDL_SO := $(shell pkg-config --variable=libdir sdl3 2>/dev/null)/libSDL3.so.0
appdir: all gl lp $(APP_MAC) $(APP_VULKAN)
	rm -rf $(APPDIR)
	mkdir -p $(APPLIB) $(APPDIR)/usr/bin $(APPSHARE)/linux $(APPSHARE)/tools/play-native $(APPSHARE)/tools/steamless \
	    $(APPSHARE)/tools/targets/mac-x64 $(APPSHARE)/tools/loadscreen $(APPDIR)/usr/share/applications $(APPDIR)/usr/share/icons/hicolor/scalable/apps
	for f in $(APP_PROGRAMS); do strip --strip-debug -o $(APPLIB)/$$f $(OUT)/$$f || exit 1; done
	if [ -f $(APPLIB)/rs-rearmed ]; then chmod 755 $(APPLIB)/rs-rearmed; fi
	cp -L $(SDL_SO) $(APPLIB)/
	@# Learn & Play's program but the game, which its setup links with the translated game (lp/lp.mk)
	mkdir -p $(APPLIB)/learn-play
	strip --strip-debug -o $(APPLIB)/learn-play/lp-host.o $(LPDIR)/lp-host.o
	install -m 755 lp/lp-link.sh $(APPLIB)/learn-play/
ifneq ($(LP_CRT),)
	@# and Wine's C runtime, in a build made with it, with the licences' texts and what says where the source is
	strip --strip-debug -o $(APPLIB)/learn-play/lp-crt.o $(LP_CRT_O)
	mkdir -p $(APPSHARE)/wine-c-runtime
	for f in README.txt COPYING.LIB LICENSE AUTHORS COPYRIGHT.musl; do \
	    install -m 644 $(LP_CRT_DIR)/lp-crt/$$f $(APPSHARE)/wine-c-runtime/ || exit 1; done
endif
	@# with the sysroot for the compiler the setup downloads where the PC has none, only when asked (LP_SYSROOT=1): it
	@# is Ubuntu's C library, gcc's runtime and ALSA's library, which THIRD_PARTY_NOTICES.md doesn't list yet, so a
	@# release leaves it out (docs/linux/details/PLAN.md)
	if [ "$(LP_SYSROOT)" = 1 ]; then cp -a $(LPDIR)/sysroot $(APPLIB)/learn-play/ && \
	    rm $(APPLIB)/learn-play/sysroot/.made; fi
	@# and its build: the driver beside rs_install.py, with the tools it reads as they are in the repository (KIT)
	install -m 644 install/lp_build_linux.py $(APPSHARE)/
	$(PYTHON) -I install/lp_build_linux.py kit $(APPSHARE)
ifeq ($(ARCH),aarch64)
	@# the Mac game's setup on arm64 (install/rs_mac.py, which also says where the AppImage has no Mac game's part), the
	@# part, and the build driver with the tools it reads (its KIT)
	install -m 644 install/rs_mac.py install/mac_driver.py $(APPSHARE)/
	if [ "$(MAC_GAME)" = 1 ]; then mkdir -p $(APPLIB)/mac-game && \
	    strip --strip-debug -o $(APPLIB)/mac-game/mac-host.o $(MACDIR)/mac-host.o && \
	    install -m 755 $(MACDIR)/mac-link.sh $(APPLIB)/mac-game/ && \
	    install -m 644 $(MACDIR)/libz.a $(MACDIR)/modules.txt $(MACDIR)/protos.json $(APPLIB)/mac-game/ && \
	    install -m 644 install/mac_build_linux.py $(APPSHARE)/ && \
	    $(PYTHON) -I install/mac_build_linux.py kit $(APPSHARE); fi
endif
	@# and its setup (install/rs_lp.py): the Mac's steps and their tools, laid out as in the repository (lp_build.py,
	@# rebase_pe.py and the target's files are the kit's), with the unpacker's seed when the build is given one
	@# (RS_LP_SEED=FILE, as tools/release/package.sh names it: a release's, never in git; without it the setup says it
	@# can't make the code image)
	mkdir -p $(APPSHARE)/win-x86/install $(APPSHARE)/win-x86/unpack $(APPSHARE)/win-x86/image $(APPSHARE)/win-x86/imports
	install -m 644 ../win-x86/install/lp_install.py ../win-x86/install/cab.py $(APPSHARE)/win-x86/install/
	install -m 644 ../win-x86/unpack/lp_unpack.py $(APPSHARE)/win-x86/unpack/
	install -m 644 ../win-x86/image/lp_image.py $(APPSHARE)/win-x86/image/
	install -m 644 ../win-x86/imports/lp_harvest.py ../win-x86/imports/*.tsv $(APPSHARE)/win-x86/imports/
	if [ -n "$(RS_LP_SEED)" ]; then install -m 644 "$(RS_LP_SEED)" $(APPSHARE)/win-x86/unpack/seed.bin; fi
ifneq ($(ANDROID_PARTS),)
	for e in learn-play mac; do [ -f "$(ANDROID_PARTS)/$$e/parts.json" ] || { echo "ANDROID_PARTS: no parts of $$e in $(ANDROID_PARTS)" >&2; exit 1; }; done
	mkdir -p $(APPLIB)/android $(APPSHARE)/android
	cp -a "$(ANDROID_PARTS)/learn-play" "$(ANDROID_PARTS)/mac" $(APPLIB)/android/
	install -m 644 ../android/build_lp.py ../android/build_mac.py ../android/android_settings.py ../android/deploy.py ../android/pack_apk.py \
	    $(APPSHARE)/android/
	install -m 644 install/mac_build_linux.py $(APPSHARE)/
	$(PYTHON) -I install/mac_build_linux.py kit $(APPSHARE)
endif
	install -m 755 install/launch.sh $(APPDIR)/usr/bin/rs-rearmed
	install -m 644 install/rs_install.py install/rs_settings.py install/rs_gui.py install/rs_dropdown.py \
	    install/rs_cards.py install/rs_android.py install/rs_in_effect.py install/rs_lp.py install/rs_places.py \
	    install/rs_mods.py install/lp_driver.py install/rs_shaders.py \
	    ../VERSION ../LICENSE \
	    ../THIRD_PARTY_NOTICES.md $(APPSHARE)/
	install -m 644 $(OUT)/ffmpeg/src/ffmpeg-$(FFMPEG_VERSION)-linux-$(ARCH)/COPYING.LGPLv2.1 $(APPSHARE)/  # (FFmpeg's, in libRSBink.so)
	if [ -n "$(APP_BUILD)" ]; then echo "$(APP_BUILD)" > $(APPSHARE)/BUILD; fi
	install -m 644 ../tools/play-native/gamefiles.py ../tools/play-native/cache_overlay.py \
	    ../tools/play-native/bank_players.py ../tools/play-native/psarc_key.py $(APPSHARE)/tools/play-native/
	install -m 644 ../tools/steamless/decrypt.py $(APPSHARE)/tools/steamless/
	mkdir -p $(APPSHARE)/tools/installer
	install -m 644 ../tools/installer/mods.json $(APPSHARE)/tools/installer/
	install -m 644 ../tools/psarc_extract.py ../tools/psarc_pack.py $(APPSHARE)/tools/
	install -m 644 ../tools/loadscreen/logo.py ../tools/loadscreen/tag.png $(APPSHARE)/tools/loadscreen/
	install -m 644 ../tools/targets/targets.py $(APPSHARE)/tools/targets/
	install -m 644 ../tools/targets/mac-x64/target.toml $(APPSHARE)/tools/targets/mac-x64/
	if [ "$(VULKAN)" = 1 ]; then mkdir -p $(APPSHARE)/tools/metal $(APPSHARE)/shims/cg/tools $(APPSHARE)/win-x86/shaders && \
	    install -m 644 ../tools/metal/extract_scaleform.py $(APPSHARE)/tools/metal/ && \
	    install -m 644 ../shims/cg/tools/extract_corpus.py $(APPSHARE)/shims/cg/tools/ && \
	    install -m 644 ../win-x86/shaders/programs.tsv $(APPSHARE)/win-x86/shaders/ && \
	    chmod 755 $(APPLIB)/cg_corpus_load $(APPLIB)/lp_shaders; \
	    if [ -d /usr/local/share/licenses/rs-vulkan ]; then cp -r /usr/local/share/licenses/rs-vulkan $(APPSHARE)/licenses; fi; fi
	install -m 644 first_run.py import_census.py darwin-imports.tsv bink-imports.tsv $(APPSHARE)/linux/
	install -m 644 install/rs-rearmed.desktop $(APPDIR)/usr/share/applications/
	install -m 644 install/rs-rearmed.svg $(APPDIR)/usr/share/icons/hicolor/scalable/apps/
	sed '0,/^Exec=.*/s//&\nX-AppImage-Version=$(APP_VERSION)/' install/rs-rearmed.desktop > $(APPDIR)/rs-rearmed.desktop
	cp install/rs-rearmed.svg $(APPDIR)/rs-rearmed.svg
	ln -s rs-rearmed.svg $(APPDIR)/.DirIcon
	ln -s usr/bin/rs-rearmed $(APPDIR)/AppRun

# Beside the AppImage, the source of the FFmpeg in its libRSBink.so, as the LGPL asks: FFmpeg's release and the two
# patches, to publish with it (THIRD_PARTY_NOTICES.md); the build and the library's own source are this repository's.
appimage: appdir
	cp $(OUT)/ffmpeg/src/ffmpeg-$(FFMPEG_VERSION).tar.xz $(BINK)/third_party/ffmpeg-bink2.patch \
	    $(BINK)/third_party/ffmpeg-bink2-exact.patch $(OUT)/
	$(EMULATED_ENV)sh install/appimage.sh $(APPDIR) $(OUT)/RS_Re-ARMed-$(APP_VERSION)-$(ARCH).AppImage $(OUT)/appimagetool $(ARCH)

clean:
	rm -rf $(OUT)/src $(OUT)/darwin $(OUT)/test $(OUT)/target $(OUT)/shell $(OUT)/native $(OUT)/lua $(OUT)/rt64 $(OUT)/shims $(OUT)/lp $(OUT)/imports_table.inc $(OUT)/rs-rearmed \
	    $(OUT)/layer_test $(OUT)/vector_test $(OUT)/call_test $(OUT)/patch_test $(OUT)/netguard_test $(OUT)/aes_test $(OUT)/lzma_test $(OUT)/crypto_test $(OUT)/libraries_test $(OUT)/rt_test $(OUT)/rt64_test $(OUT)/vorbis_test $(OUT)/vorbis.got $(OUT)/kissfft_test $(OUT)/libsteam_api.so $(GLDIR) $(OUT)/libRSSystemGL.so $(OUT)/libRSOpenGL.so $(OUT)/libCg.so $(OUT)/libRSBink.so $(OUT)/vk $(OUT)/libRSVulkan.so \
	    $(OUT)/libRSAudio*.so $(OUT)/check-home $(APPDIR) $(OUT)/lp $(OUT)/learn-play $(OUT)/mac $(OUT)/mac-game

.PHONY: all gl vulkan check-vulkan glreplay bink check-bink check-vorbis check-kissfft check check-steam check-gl check-d3d9 check-gles check-gles-built check-lp-audio rt64 appdir appimage clean
-include $(OBJ:.o=.d) $(OUT)/test/layer_test.d $(OUT)/test/vector_test.d
