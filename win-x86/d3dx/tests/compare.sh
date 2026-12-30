#!/bin/sh
# Build and run d3dx_compare on x86-64 or arm64 Linux: the native D3DX (win-x86/shims/win32_d3dx*.c) against
# d3dx9_42.dll itself, translated, on the player's own files.
#
#   compare.sh <modules folder> <build/linux> <out dir> [d3dx_compare's arguments]
#
# The modules folder is that of a Learn & Play build with Microsoft's D3DX and C runtime in it (LP_BUILD_D3DX=1
# LP_MSCRT=1; <home>/learn-play/build/lp/modules, or build_modules.sh's), and build/linux has the renderer (make -C linux
# gl). It draws nothing: the D3D9 layer's device is an offscreen one.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
mods=$(cd "$1" && pwd)
gl=$(cd "$2" && pwd)
out=$3
shift 3
rt=$root/tools/ws7/recomp/runtime
shims=$root/win-x86/shims
compat=$root/linux/compat
mkdir -p "$out"
out=$(cd "$out" && pwd)
CC="${CC:-cc} -std=gnu11 -O2 -g -w -fPIE -fno-strict-aliasing -pthread -D_GNU_SOURCE -DRC_GUEST32 -DPROBE_D3D9 -I$compat -include $compat/rs_linux.h
 -I$rt -I$shims -I$shims/d3d9 -I$root/shims/opengl/src -I$root/shims/platform/include"
objs=
for f in "$here/d3dx_compare.c" "$here/probe_images.c" "$here/probe_win32.c" "$shims"/win32_d3dx.c "$shims"/win32_d3dx_effect.c \
         "$shims"/win32_guestobj.c "$shims"/d3d9/*.c "$rt"/rc32_mem.c "$rt"/rc32_image.c "$rt"/rc32_teb.c \
         "$rt"/rc32_seh.c "$rt"/rc32_wrappers.c "$root/linux/lp/d3d9_ctx_egl.c" "$compat/compat.c"; do
  o=$out/$(basename "$f" .c).o
  $CC -c "$f" -o "$o"
  objs="$objs $o"
done
libs=
for m in msvcr100 d3dx9_42 d3dcompiler_42; do libs="$libs $mods/$m/obj/libgame_rc.a"; done
${CC%% *} -pie -pthread $objs -Wl,--whole-archive $libs -Wl,--no-whole-archive -L"$gl" -lRSOpenGL -Wl,-rpath,"$gl" -lm -ldl \
  -o "$out/d3dx_compare"
RS_GL_BACKEND=gl "$out/d3dx_compare" "$mods" "$@"
