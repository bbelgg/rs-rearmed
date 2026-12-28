# Tests of the Win32 seam that need no game.
#   make test    run tests/test_ksync (kernel32 waits from host threads), then again with LP_WAKE_ALL=1,
#                tests/test_nofile (the open-file limit) and tests/test_close (CloseHandle against the
#                other handle calls, under the address sanitizer), tests/test_kfile (paths and finds),
#                tests/test_input (input_sink and set_app_focus, the hook points of the input layer, and
#                si_io handed on to the audio layer), tests/test_digits ("%f"'s digits, win32_crtfmt.c),
#                tests/test_crt (the native msvcr100 functions by msvcr100's rules, win32_crt*.c),
#                tests/test_heap (the guest's heap, win32_heap.c), then the heap before it (LP_HEAP=old),
#                tests/test_frames (the host frames a diagnostic follows, rc32_seh.c), tests/test_kernel32
#                (what the C runtimes alone ask of kernel32 and ntdll), on Linux tests/test_lastmoment (each
#                piece of sound mixed as the output asks for it, win32_lastmoment.c) and tests/test_block (the
#                sound engine's smaller blocks, the cabinets with them, win32_block.c), and
#                tests/test_d3dx (the native D3DX on a made-up compiled effect, whole and damaged, under the
#                address sanitizer)
#
# On the Mac with clang for arm64; on x86-64 Linux with the host's compiler (CC=gcc or CC=clang) and the Linux
# edition's Darwin names (linux/compat: rs_linux.h first in every file, compat.c linked in).
OUT      ?= build
root     := ../../..
runtime  := $(root)/tools/ws7/recomp/runtime
CFLAGS   := -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -DRC_GUEST32 \
            -I$(runtime) -I..
ifeq ($(shell uname -s),Darwin)
CC       := clang -arch arm64
else
compat   := $(root)/linux/compat
CFLAGS   += -pthread -I$(compat) -include $(compat)/rs_linux.h
COMPAT   := $(OUT)/compat.o
# (test_ksync has a reading of the clock of its own)
WRAP     := -Wl,--wrap=clock_gettime
endif

RT := rc32_mem rc32_teb rc32_image rc32_seh rc_file $(if $(COMPAT),rc_folder)
$(OUT)/rt_%.o: $(runtime)/%.c $(runtime)/rc_file.h $(runtime)/rc_folder.h | $(OUT)
	$(CC) $(CFLAGS) -w -c $< -o $@
$(OUT)/win32_ksync.o: ../win32_ksync.c ../win32_handles.h ../win32_shims.h $(runtime)/rc_file.h | $(OUT)
	$(CC) $(CFLAGS) -w -c $< -o $@
$(OUT)/win32_guestobj.o: ../win32_guestobj.c ../win32_guestobj.h | $(OUT)
	$(CC) $(CFLAGS) -w -c $< -o $@
$(OUT)/test_ksync: test_ksync.c $(OUT)/win32_ksync.o $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) $^ $(WRAP) -o $@
$(OUT)/asan_ksync.o: ../win32_ksync.c ../win32_handles.h ../win32_shims.h $(runtime)/rc_file.h | $(OUT)
	$(CC) $(CFLAGS) -fsanitize=address -g -w -c $< -o $@
$(OUT)/test_close: test_close.c $(OUT)/asan_ksync.o $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) -fsanitize=address -g $^ -o $@
$(OUT)/win32_kfile.o: ../win32_kfile.c ../win32_handles.h ../win32_shims.h $(runtime)/rc_file.h | $(OUT)
	$(CC) $(CFLAGS) -w -c $< -o $@
$(OUT)/test_kfile: test_kfile.c test_kfile_stubs.c $(OUT)/win32_kfile.o $(OUT)/win32_ksync.o $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) $^ -o $@
$(OUT)/test_input: test_input.c ../win32_input.c ../win32_shims.h $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) -w test_input.c ../win32_input.c $(RT:%=$(OUT)/rt_%.o) $(COMPAT) -o $@
$(OUT)/test_nofile: test_nofile.c $(runtime)/rc_nofile.h $(COMPAT) | $(OUT)
	$(CC) $(CFLAGS) $< $(COMPAT) -o $@
CRT      := $(filter-out $(addprefix ../win32_crt,fmt.c math.c heap.c eh.c stream.c file.c start.c own.c cpp.c),$(wildcard ../win32_crt*.c)) no_own.c
$(OUT)/test_digits: test_digits.c ../win32_crtfmt.c $(CRT) ../win32_crt.h ../win32_shims.h $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) $< $(CRT) $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT) -lm -o $@
$(OUT)/test_crt: test_crt.c $(CRT) ../win32_crt.h ../win32_shims.h $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) $< $(CRT) $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT) -lm -o $@
# (the D3DX files with the test's guest memory in the seam's place: its blocks end at a page nobody may read)
D3DX := ../d3d9/d3d9_thunk.c ../win32_guestobj.c $(runtime)/rc32_mem.c
D3DX_O := $(OUT)/asan_win32_d3dx.o $(OUT)/asan_win32_d3dx_effect.o
$(D3DX_O): $(OUT)/asan_%.o: ../%.c ../win32_d3dx.h ../win32_shims.h ../win32_guestobj.h ../d3d9/d3d9_thunk.h | $(OUT)
	$(CC) $(CFLAGS) -I../d3d9 -fsanitize=address -g -Dw32_galloc=test_galloc -Dw32_gfree=test_gfree -c $< -o $@
$(OUT)/test_d3dx: test_d3dx.c $(D3DX) $(D3DX_O) $(COMPAT)
	$(CC) $(CFLAGS) -I../d3d9 -fsanitize=address -g -w $^ -lm -o $@
$(OUT)/test_heap: test_heap.c ../win32_heap.c ../win32_heap_old.c ../win32_shims.h $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) test_heap.c ../win32_heap.c ../win32_heap_old.c $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT) -o $@
$(OUT)/test_frames: test_frames.c $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) $^ -o $@
$(OUT)/test_kernel32: test_kernel32.c ../win32_kernel32.c ../win32_ntdll.c ../win32_heap.c ../win32_heap_old.c ../win32_shims.h \
    $(OUT)/win32_kfile.o $(OUT)/win32_ksync.o $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) -w $(filter %.c %.o,$^) -o $@
ifneq ($(COMPAT),)
targets  := $(root)/tools/targets
$(OUT)/target/rc_target_names.h: $(targets)/targets.py \
    $(wildcard $(targets)/win-x86/* $(targets)/names/* $(targets)/names/overrides/*)
	@mkdir -p $(OUT)/target
	python3 -I $(targets)/targets.py gen --target win-x86 $(OUT)/target >/dev/null
LAST     := $(OUT)/test_lastmoment
$(LAST): test_lastmoment.c ../win32_lastmoment.c ../win32_shims.h ../audio/wa_engine.h \
    $(root)/shims/coreaudio/rs_audio_bell.h $(OUT)/target/rc_target_names.h $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) -I$(OUT)/target -I$(root)/shims/coreaudio $(filter %.c %.o,$^) -lm -o $@
BLOCK    := $(OUT)/test_block
$(BLOCK): test_block.c ../win32_block.c ../win32_shims.h ../win32_efd.h $(root)/shims/coreaudio/rs_audio_block.h \
    $(OUT)/target/rc_target_names.h $(OUT)/win32_guestobj.o $(RT:%=$(OUT)/rt_%.o) $(COMPAT)
	$(CC) $(CFLAGS) -I$(OUT)/target -I$(root)/shims/coreaudio $(filter %.c %.o,$^) -lm -o $@
$(OUT)/compat.o: $(compat)/compat.c $(wildcard $(compat)/*.h $(compat)/*/*.h) | $(OUT)
	$(CC) -O2 -Wall -Wextra -I$(compat) -c $< -o $@
endif
$(OUT):
	mkdir -p $@

test: $(OUT)/test_ksync $(OUT)/test_nofile $(OUT)/test_close $(OUT)/test_kfile $(OUT)/test_input $(OUT)/test_digits \
      $(OUT)/test_crt $(OUT)/test_d3dx $(OUT)/test_heap $(OUT)/test_frames $(OUT)/test_kernel32 $(LAST) $(BLOCK)
	$(OUT)/test_ksync
	$(OUT)/test_ksync herd
	$(OUT)/test_nofile
	$(OUT)/test_close
	$(OUT)/test_kfile
	$(OUT)/test_input
	$(OUT)/test_digits
	$(OUT)/test_crt
	$(OUT)/test_d3dx
	LP_HEAP=new $(OUT)/test_heap
	LP_HEAP=old $(OUT)/test_heap
	$(OUT)/test_frames
	$(OUT)/test_kernel32
	$(LAST)
	$(if $(LAST),$(LAST) 32)
	$(if $(BLOCK),$(BLOCK) 128 && $(BLOCK) 64 && $(BLOCK) 32)

clean:
	rm -rf $(OUT)

.PHONY: test clean
