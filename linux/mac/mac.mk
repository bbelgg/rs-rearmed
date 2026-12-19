# The Mac game on arm64 Linux, included by linux/Makefile: its x86-64 code can't run there, so its translation runs in
# its place, by the recompiler's 64-bit route, as the Mac's arm64 app runs it (docs/linux/ARM64.md). Everything of the
# program but the game is built here, without the game, as one relocatable object, which the game's translation is
# linked with on the player's PC, as Learn & Play's lp-host.o is (lp/lp.mk). Not released.
#
#   make -C linux mac        build/linux/mac-game/mac-host.o, with mac-link.sh and modules.txt beside it
#   make -C linux mac-check  the program linked with no game (mac/test/nogame.py): what mac-host.o asks of the
#                            translation and of the libraries, and the names a mod looks up in the program; and given
#                            the image (IMAGE), its imports bound and held to the x86-64 program's report
#
# mac-host.o is one `ld -r` of x86-64's program with its loader swapped (src/main.c, src/imports.c, the Darwin layer,
# the shell and its seam, the sound, the network guard, compat; src/translated.c in the place of loader.c, patch.c and
# direct.c), the recompiler's 64-bit runtime (RT64, with rc_hook, rc_mid, rc_mods, rc_file, the target's tables, and
# rc_ov.c, the override modules' own runtime: the Mac's `rt`), and the override modules modules.txt names: the skip
# lists (tools/targets: targets.py gen) the game's translation is made with, which leave out the functions those
# modules stand in for, in the Mac's order (tools/ws7/recomp/app/build-m4.sh). Not an archive: a member only mods call
# by name would never be pulled in from one.
ifeq ($(ARCH),aarch64)
ifneq ($(SDL_LIBS),)
MACO = $(OUT)/mac
MACDIR = $(OUT)/mac-game
# `hooks`: the hook points, which the translation wraps (gen_image.py: rc_hook_points), with the runtime's rc_hook.c
MAC_MODULES = hooks
MAC_OBJ = $(OUT)/src/main.o $(OUT)/native/translated.o $(OUT)/src/imports.o $(OUT)/native/mods.o \
    $(OUT)/native/native_common.o $(LAYER_OBJ) $(SHELL_OBJ) $(OUT)/native/netguard.o $(OUT)/native/compat.o $(RT64_OBJ) \
    $(OUT)/native/rc_hook.o $(OUT)/native/rc_mid.o $(OUT)/native/rc_mods.o $(OUT)/native/rc_file.o \
    $(OUT)/native/rc_target.o $(OUT)/native/rc_ov.o

# How many game functions the modules stand in for: their skip lists' plain addresses (a `drop` is left out of the
# translation as no one's, a `wrap` is a hook point), each once
$(MACO)/mac_overrides.h: $(OUT)/target/rc_target_names.h mac/mac.mk
	@mkdir -p $(MACO)
	@for m in $(MAC_MODULES); do [ -f $(OUT)/target/skip/$$m.skip ] || { echo "no skip file for the override module $$m" >&2; exit 1; }; done
	n=$$(for m in $(MAC_MODULES); do grep -v '^#' $(OUT)/target/skip/$$m.skip; done | awk 'NF == 1' | sort -u | wc -l) && \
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
$(MACDIR)/mac-link.sh: mac/mac-link.sh
	@mkdir -p $(MACDIR)
	cp $< $@
$(MACDIR)/modules.txt: mac/mac.mk
	@mkdir -p $(MACDIR)
	echo $(MAC_MODULES) > $@
mac: $(MACDIR)/mac-host.o $(MACDIR)/mac-link.sh $(MACDIR)/modules.txt

# --- mac-check ----------------------------------------------------------------------------------------------------
# The program linked as mac-link.sh links it, with no game: nogame.py's stand-ins for the game's functions mac-host.o
# calls by name (its F_ and I_ names, which stop) and an empty table of translated functions. Beside it the project's
# libraries, as the program is in the AppImage's folder.
$(MACO)/nogame.c: $(MACDIR)/mac-host.o mac/test/nogame.py
	nm -u $< | $(PYTHON) -I mac/test/nogame.py > $@
$(MACO)/nogame.o: $(MACO)/nogame.c
	$(CC) -fPIE -c -o $@ $<
$(MACO)/check/rs-rearmed: $(MACDIR)/mac-host.o $(MACO)/nogame.o mac/mac-link.sh $(OUT)/libsteam_api.so | gl
	@mkdir -p $(MACO)/check
	CC="$(CC)" MAC_LIBS=$(abspath $(OUT)) sh mac/mac-link.sh $@ $(MACDIR)/mac-host.o $(MACO)/nogame.o
	cp $(OUT)/libsteam_api.so $(OUT)/libRSOpenGL.so $(OUT)/libRSSystemGL.so $(OUT)/libCg.so $(MACO)/check/

MAC_CHECK_HOME = $(abspath $(MACO))/check-home
mac-check: $(MACO)/check/rs-rearmed $(MACO)/nogame.o mac/test/imports.expected test/mod_names.list
	@# What mac-host.o asks of the link: of the translation, its table and the game's functions alone (the stand-in
	@# defines nothing else); every other name the libraries answer (the link above), none of them the program's own
	@game=$$(nm -g --defined-only $(MACO)/nogame.o | awk '{print $$NF}' | sort); \
	 asked=$$(nm -u $(MACDIR)/mac-host.o | awk '$$1 == "U" {print $$2}' | sort); \
	 other=$$(echo "$$game" | grep -vE '^(F|I)_[0-9a-f]+$$' | grep -vx 'rc_table\|rc_table_len'); \
	 own=$$(echo "$$asked" | grep '^rsl_'); \
	 [ -z "$$other" ] || { echo "the stand-in for the game defines more than its table and functions:" $$other; exit 1; }; \
	 [ -z "$$own" ] || { echo "mac-host.o lacks the program's own" $$own; exit 1; }; \
	 echo "mac-host.o: $$(echo "$$game" | grep -cE '^(F|I)_') of the game's functions and its table asked of the translation; \
	the other $$(echo "$$asked" | grep -cvE '^(F|I)_[0-9a-f]+$$|^rc_table') names it asks for, of the libraries"
	@# the names a mod looks up in the program (test/mod_names.list): among its dynamic symbols, and SDL 3 its library
	@names=$$(nm -D --defined-only $(MACO)/check/rs-rearmed | awk '{print $$NF}'); bad=0; \
	 for n in $$(grep -v '^#' test/mod_names.list); do \
	   echo "$$names" | grep -qx "$$n" || { echo "rs-rearmed (arm64) does not export $$n, which a mod looks up by name"; bad=1; }; \
	 done; \
	 readelf -d $(MACO)/check/rs-rearmed | grep -q 'NEEDED.*libSDL3\.so' || { echo "rs-rearmed (arm64) does not load SDL 3 as its own library"; bad=1; }; \
	 [ $$bad = 0 ] && echo "the names a mod looks up: $$(grep -vc '^#' test/mod_names.list) exported, SDL 3 among the program's libraries"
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

.PHONY: mac mac-check
endif
endif
