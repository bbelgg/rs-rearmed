#!/bin/bash
# The Vulkan renderer's tests (`make -C linux check-vulkan` builds what they need and runs them):
#
#   check_vulkan.sh OUT [CASE...]      all of it, or those cases of the core's test
#
# Always with Vulkan's validation layer, whose every message is a failure, and on Mesa's software driver. The graphics card
# has its turn only with RS_VK_CARD=1: a fault there can stop the desktop that runs on it. The system's own Vulkan layers
# (overlays, filters) are off, and no window is opened on a desktop.
set -u
out=$(realpath "$1")
shift
gl=$out/gl
unset WAYLAND_DISPLAY DISPLAY RS_GRAPHICS_CARD RS_VK_DEVICE RS_VK_LESS RS_GL_BACKEND LP_HOME RS_NATIVE_HOME RS_METAL_CACHE RS_METAL_CACHE_DIR
export VK_LOADER_LAYERS_DISABLE='~implicit~'
icds=/usr/share/vulkan/icd.d
soft=$(ls $icds/lvp_icd*.json 2>/dev/null | head -1)
[ -n "$soft" ] || { echo "check-vulkan: Mesa's software driver isn't here (mesa-vulkan-drivers)"; exit 1; }
real=$(ldconfig -p | awk '/libvulkan.so.1 .*x86-64|libvulkan.so.1 .*AArch64/ {print $NF; exit}')
log=$out/vk/check.log
bad=0 n=0 all=$(( $# == 0 ))

# run NAME WANT-IN-THE-LOG ENV... -- COMMAND...: it has to succeed, without a word from the validation layer. never=TEXT
# before it: and without that in the log
run() {
  local name=$1 want=$2 e=()
  shift 2
  while [ "$1" != -- ]; do e+=("$1"); shift; done
  shift
  n=$((n + 1))
  if ! timeout 120 env "${e[@]}" "$@" >"$log" 2>&1; then
    echo "FAIL $name"; tail -25 "$log"; bad=$((bad + 1))
  elif grep -q '^\[rs-vk\] validation \(error\|warning\)' "$log"; then
    echo "FAIL $name: the validation layer speaks"; grep '^\[rs-vk\] validation' "$log" | cut -c1-600 | sort | uniq -c | head -12; bad=$((bad + 1))
  elif grep -q '^\[rs-vk\] RS_VK_POISON' "$log"; then
    echo "FAIL $name: a rule about passes is wrong"; grep '^\[rs-vk\] RS_VK_POISON' "$log" | sort | uniq -c; bad=$((bad + 1))
  elif grep -q '^vk_poor: too much' "$log"; then
    echo "FAIL $name: a small card can't do that"; grep '^vk_poor: too much' "$log" | sort | uniq -c | head; bad=$((bad + 1))
  elif [ -n "${never:-}" ] && grep -qF -- "$never" "$log"; then
    echo "FAIL $name: \"$never\" is in the log"; bad=$((bad + 1))
  elif [ -n "$want" ] && ! grep -qF -- "$want" "$log"; then
    echo "FAIL $name: no \"$want\" in the log"; cat "$log"; bad=$((bad + 1))
  else
    echo "ok   $name"
  fi
}

has() { n=$((n + 1)); if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: $2, not $3"; bad=$((bad + 1)); fi; }  # NAME IS WANT

lvp=(VK_DRIVER_FILES="$soft" RS_VK_DEVICE=llvmpipe RS_VK_VALIDATE=1)
if [ $# = 0 ]; then
  # --- the choice of the renderer, and each way back to OpenGL
  t=$gl/vk_select_test
  no="renderer: OpenGL (Vulkan was chosen, but"
  poor=("${lvp[@]}" LD_LIBRARY_PATH="$out/vk/poor" RS_VK_REAL="$real" RS_VK_VALIDATE=0 RS_GL_BACKEND=vulkan)
  run "OpenGL without being asked" "" "${lvp[@]}" -- "$t" gl
  run "Vulkan by the environment" "" "${lvp[@]}" RS_GL_BACKEND=vulkan -- "$t" vulkan
  run "Vulkan with the base alone" "" "${lvp[@]}" RS_VK_LESS=1 RS_GL_BACKEND=vulkan -- "$t" vulkan
  run "Vulkan chosen in the program" "" "${lvp[@]}" -- "$t" vulkan select-vulkan
  run "OpenGL chosen in the program" "" "${lvp[@]}" RS_GL_BACKEND=vulkan -- "$t" gl select-gl
  run "a software driver isn't taken by itself" "$no there is only a software driver" "${lvp[@]}" RS_VK_DEVICE= RS_GL_BACKEND=vulkan -- "$t" gl
  run "no such card" "$no no graphics card's name has" "${lvp[@]}" RS_VK_DEVICE=no-such RS_GL_BACKEND=vulkan -- "$t" gl
  # (the player's choice, RS_GRAPHICS_CARD: Mesa's software driver has the numbers 10005:0000, and no place)
  run "the card chosen" "" "${lvp[@]}" RS_VK_DEVICE= RS_GRAPHICS_CARD=10005:0000 RS_GL_BACKEND=vulkan -- "$t" vulkan
  run "the card chosen, by its place too" "" "${lvp[@]}" RS_VK_DEVICE= RS_GRAPHICS_CARD=10005:0000@0000:65:00.0 RS_GL_BACKEND=vulkan -- "$t" vulkan
  run "the card chosen has no Vulkan" "$no no Vulkan driver here offers the graphics card that was chosen (RS_GRAPHICS_CARD=10de:1e07))" "${lvp[@]}" RS_VK_DEVICE= RS_GRAPHICS_CARD=10de:1e07 RS_GL_BACKEND=vulkan -- "$t" gl
  run "a card's name goes before the choice" "" "${lvp[@]}" RS_GRAPHICS_CARD=10de:1e07 RS_GL_BACKEND=vulkan -- "$t" vulkan
  run "no card is chosen" "$no there is only a software driver" "${lvp[@]}" RS_VK_DEVICE= RS_GRAPHICS_CARD=auto RS_GL_BACKEND=vulkan -- "$t" gl
  run "no card" "$no no driver here offers a graphics card)" "${poor[@]}" RS_VK_DEVICE= RS_POOR_NONE=1 -- "$t" gl
  run "no Vulkan driver installed" "$no no driver here offers a graphics card)" "${lvp[@]}" VK_DRIVER_FILES=/none RS_VK_VALIDATE=0 RS_VK_DEVICE= RS_GL_BACKEND=vulkan -- "$t" gl
  run "a card without dynamic rendering" "has no VK_KHR_dynamic_rendering)" "${poor[@]}" RS_POOR_API=1.2 RS_POOR_EXT=VK_KHR_dynamic_rendering -- "$t" gl
  run "a card with Vulkan 1.0" "older than 1.1)" "${poor[@]}" RS_POOR_API=1.0 -- "$t" gl
  run "a card that says 1.1 and has the base" "" "${poor[@]}" RS_POOR_API=1.1 -- "$t" vulkan
  run "a window that is OpenGL's" "$no the window is OpenGL's)" "${lvp[@]}" SDL_VIDEODRIVER=offscreen RS_GL_BACKEND=vulkan -- "$gl/gfx_current_test"
  # (without the library: libRSOpenGL alone in a folder)
  mkdir -p "$out/vk/alone/gl" && cp "$out/libRSOpenGL.so" "$out/libRSSystemGL.so" "$out/vk/alone/" && cp "$t" "$out/vk/alone/gl/"
  run "no Vulkan library" "$no this build has no Vulkan renderer)" "${lvp[@]}" RS_GL_BACKEND=vulkan -- "$out/vk/alone/gl/vk_select_test" gl
fi

# --- shaders kept on disk (vk_cache.c): made once; and whatever is wrong with a file costs making that shader again, no more
core=$gl/vulkan_core_test
if [ $all = 1 ]; then
  kept=$out/vk/kept; rm -rf "$kept"; mkdir -p "$kept/spirv0-1.2.3" "$kept/spirv0-4.5.6"
  touch "$kept/spirv0-1.2.3/0123456789abcdef.spv" "$kept/spirv0-4.5.6/0123456789abcdef.spv" "$kept/spirv0-4.5.6/not-ours"
  mkdir "$kept/spirv-examples" && touch "$kept/spirv-examples/a.spv"
  disk=("${lvp[@]}" RS_GL_BACKEND=vulkan RS_METAL_CACHE_DIR="$kept" RS_METAL_CACHE_STATS=1)
  tri() { run "shaders on disk: $1" "$2" "${disk[@]}" "${@:3}" -- "$core" triangle; }  # (its two, and the clear's two)
  tri "the first time" "shaders: 0 from the disk, 4 made (0 files no good)"
  tri "from then on" "shaders: 4 from the disk, 0 made (0 files no good)"
  now=$(ls -d "$kept"/spirv[1-9]*); f=("$now"/*.spv)
  has "shaders on disk: a file each" "$(ls "$now" | wc -l)" 4
  truncate -s 100 "${f[0]}"                                                             # cut off in the head's reach
  truncate -s 0 "${f[1]}"                                                               # empty, as after a power cut
  cp "${f[3]}" "${f[2]}"                                                                # whole, but another shader's
  printf '\125\252' | dd of="${f[3]}" bs=1 seek=300 conv=notrunc status=none             # two bytes of the SPIR-V
  tri "four damaged ones" "shaders: 0 from the disk, 4 made (4 files no good)"
  tri "and good ones in their places" "shaders: 4 from the disk, 0 made (0 files no good)"
  printf 'RSVKSPV9' | dd of="${f[0]}" bs=1 conv=notrunc status=none                     # another format's head
  head -c 30 "${f[1]}" > "${f[1]}.x" && mv "${f[1]}.x" "${f[1]}"                        # not even a whole head
  tri "two more kinds" "shaders: 2 from the disk, 2 made (2 files no good)"
  touch -d '100 days ago' "$now/feedfeedfeedfeed.spv"; touch -d '2 days ago' "${f[2]}"
  touch -d '2 hours ago' "$now/x.1.tmp"; touch "$now/y.2.tmp"
  tri "some days later" "shaders: 4 from the disk, 0 made (0 files no good)"
  has "shaders on disk: what nobody has used for 90 days goes" "$(cd "$now" && ls | grep -c 'feed\|x.1')" 0
  has "shaders on disk: what is used stays, and what another process may be writing" "$(ls "$now" | wc -l)" 5
  has "shaders on disk: a use counts" "$(find "${f[2]}" -mtime -1 | wc -l)" 1
  has "shaders on disk: another version's go, and nothing that isn't ours" "$(cd "$kept" && find spirv0-* spirv-e* -type f | LC_ALL=C sort | tr '\n' ' ')" "spirv-examples/a.spv spirv0-4.5.6/not-ours "
  tri "nothing kept" "shaders: 0 from the disk, 4 made (0 files no good)" RS_METAL_CACHE=0
  tri "a folder that can't be made" "shaders aren't kept" RS_METAL_CACHE_DIR=/proc/none
  tri "a file where the folder should be" "shaders aren't kept" RS_METAL_CACHE_DIR="${f[0]}"
  tri "no helper threads" "shaders: 4 from the disk, 0 made (0 files no good), " RS_MTL_COMPILE_THREADS=0
  rm -f "${f[0]}"; chmod a-w "$now"
  [ -w "$now" ] || tri "a folder that can't be written" "couldn't be kept"  # (root can)
  chmod u+w "$now"
fi

# --- pipelines made before they are drawn with (vk_ready.c): what a run drew with is ready in the next one, unless the file
# that says so is damaged
if [ $all = 1 ]; then
  kept=$out/vk/ready; rm -rf "$kept"; mkdir -p "$kept"
  ready=("${lvp[@]}" RS_GL_BACKEND=vulkan RS_METAL_CACHE_DIR="$kept" RS_METAL_CACHE_STATS=1 RS_VK_READY_FIRST=1)
  try() { run "pipelines made ready: $1" "$2" "${ready[@]}" "${@:3}" -- "$core" blend; }
  try "the first time" "a pipeline is made in play: of a program that isn't known"
  has "pipelines made ready: they are noted" "$(head -c 10 "$kept/pipelines.txt")" "RSVKPIPE1 "
  never="made in play:" try "from then on" "; 0 of them in play"
  never="made in play:" try "with MSAA as well" "; 0 of them in play" RS_METAL_MSAA=4
  cp "$kept/pipelines.txt" "$kept/good"
  sed -i '2s/ 15 / 14 /' "$kept/pipelines.txt"
  try "a damaged list" "pipelines.txt is damaged: it isn't used"
  has "pipelines made ready: a good one in its place" "$(cmp "$kept/good" "$kept/pipelines.txt" && echo same)" same
  rm "$kept"/spirv*/*.spv
  try "no shaders for the list" "a pipeline is made in play: known, but not made ready"
  printf 'RSVKGLSL1\nv 13\nvoid main(){}\nf 90\nvoid' > "$kept/shaders.glsl"
  never="made in play:" try "a damaged file of shaders" "shaders.glsl is damaged after 1 shaders: the rest of it isn't used"
  has "pipelines made ready: a damaged file of shaders goes" "$(ls "$kept/shaders.glsl" 2>/dev/null)" ""
  try "nobody to make them" "a pipeline is made in play: known, but not made ready" RS_MTL_COMPILE_THREADS=0 RS_VK_READY_FIRST=0
fi

# --- a graphics card with too little memory, one that is lost, one that hangs, and a disk that is full: the run goes on where
# it can. Where it can't it says why, the next start is OpenGL's and says so, and the one after that is Vulkan's again
if [ $all = 1 ]; then
  t=$gl/vk_trouble_test home=$out/vk/home
  rm -rf "$home"; mkdir -p "$home"
  small=("${poor[@]}" RS_VK_VALIDATE=1 RS_NATIVE_HOME="$home" RS_METAL_CACHE=0)
  next() {  # after WHAT, with WHY: two starts
    run "$1: the next start" "$no the last game drawn with it had to stop: $2" "${small[@]}" -- "$gl/vk_select_test" gl
    run "$1: the start after that" "" "${small[@]}" -- "$gl/vk_select_test" vulkan
  }
  ends() {  # NAME WHY ENV... -- COMMAND...: the program ends itself (134: abort)
    local name=$1 why=$2 e=()
    shift 2
    while [ "$1" != -- ]; do e+=("$1"); shift; done
    shift
    n=$((n + 1))
    ( (ulimit -c 0; env "${small[@]}" "${e[@]}" timeout 60 "$@") >"$log" 2>&1; exit $? ) 2>/dev/null; local r=$?
    if [ $r = 134 ] && grep -qF "$why: the game can't go on, and its next start draws with OpenGL" "$log"; then echo "ok   $name"
    else echo "FAIL $name: exit $r"; tail -5 "$log"; bad=$((bad + 1)); fi
    next "$name" "$why"
  }
  ends "a card that is lost" "the graphics card was lost" RS_POOR_LOST=12 -- "$t" frames
  ends "a card that hangs" "the graphics card has stopped answering" RS_POOR_STUCK=12 -- "$t" frames
  run "a card whose memory is full" "no memory left for a picture of 1024x1024" "${small[@]}" RS_POOR_MEMORY=160 -- "$t" textures
  next "a card whose memory is full" "the graphics card ran out of memory"
  run "a small card, and what is deleted comes back" "" "${small[@]}" RS_POOR_MEMORY=160 -- "$t" churn
  run "a small card, and a texture nobody has filled" "" "${small[@]}" RS_POOR_MEMORY=160 -- "$t" empty
  has "a small card: no word for the next start" "$(ls "$home")" ""
  run "no memory for MSAA" "no memory left for MSAA: it is off" "${small[@]}" RS_POOR_MEMORY=64 RS_METAL_MSAA=4 -- "$t" msaa
  run "memory that is there only once it is used" "memory of the lazy kind is used" "${small[@]}" RS_POOR_LAZY=1 RS_METAL_MSAA=4 -- "$core" frame_rules
  mkdir -p "$out/vk/full"
  if unshare -rm mount -t tmpfs none "$out/vk/full" 2>/dev/null; then
    run "a full disk" "couldn't be kept" "${lvp[@]}" RS_GL_BACKEND=vulkan RS_METAL_CACHE_DIR="$out/vk/full" -- unshare -rm sh -c \
      'mount -t tmpfs -o size=8k none "$RS_METAL_CACHE_DIR" && head -c 6000 /dev/zero > "$RS_METAL_CACHE_DIR/x" && "$0" triangle' "$core"
  fi
fi

# --- the window (shims/opengl/test/vk_window_test.c), on surfaces with no display, and under xvfb-run where it is there: what it
# shows, sizes that change, and the errors a window's calls come back with; and what it can't be had for
if [ $# = 0 ]; then
  w=$gl/vk_window_test
  win=("${lvp[@]}" RS_GL_BACKEND=vulkan SDL_VIDEODRIVER=offscreen)
  bad_driver=(LD_LIBRARY_PATH="$out/vk/poor" RS_VK_REAL="$real")
  run "the window" " 0 failed" "${win[@]}" -- "$w"
  run "the window, the base alone" " 0 failed" "${win[@]}" RS_VK_LESS=1 -- "$w"
  run "the window, on one thread" " 0 failed" "${win[@]}" RS_VK_ONE_THREAD=1 -- "$w"
  run "the window, what is dropped painted" " 0 failed" "${win[@]}" RS_VK_POISON=1 -- "$w"
  for t in acquire@20:out-of-date,present@40:out-of-date,acquire@60:suboptimal,present@80:suboptimal \
           acquire@20:timeout,acquire@40:timeout*5,present@60:lost,acquire@100:lost swapchain@2:failed,present@30:out-of-date; do
    run "the window, and $t" " 0 failed" "${win[@]}" "${bad_driver[@]}" RS_POOR_WINDOW="$t" -- "$w" trouble
  done
  # (a window no one sees for four seconds, which the program isn't told: a new swapchain every two seconds, and not one
  # after the other)
  covered=("${win[@]}" "${bad_driver[@]}" RS_POOR_SCREEN=1-5) never="vk_poor: swapchain 5"
  run "the window, covered" " 0 failed" "${covered[@]}" -- "$w" covered
  run "the window, covered, low latency" " 0 failed" "${covered[@]}" BEHIND=0 -- "$w" covered
  run "the window, covered, low latency, presents that wait" " 0 failed" "${covered[@]}" BEHIND=0 RS_POOR_HOLDS=1 -- "$w" covered
  # (from the first frames on, and presents that wait: the program has to say so of its desktop, as nothing shows it)
  early=("${win[@]}" "${bad_driver[@]}" RS_POOR_SCREEN=0.05-4 RS_POOR_HOLDS=1 HOLDS=1)
  run "the window, covered at once, presents that wait" " 0 failed" "${early[@]}" -- "$w" covered
  run "the same with low latency" " 0 failed" "${early[@]}" BEHIND=0 -- "$w" covered
  never="vertical sync, and"
  run "the window, presents that wait, no word of the screen" "the newest frame shown (with" "${win[@]}" HOLDS=1 -- "$w"
  never=
  ends "a card that is lost under the window" "the graphics card was lost" SDL_VIDEODRIVER=offscreen RS_POOR_LOST=61 -- "$w" trouble
  ends "a card that hangs under the window" "the graphics card has stopped answering" SDL_VIDEODRIVER=offscreen RS_POOR_STUCK=60 -- "$w" trouble
  run "a card that has no swapchain" "has no VK_KHR_swapchain)" "${win[@]}" "${bad_driver[@]}" RS_POOR_API=1.2 RS_POOR_EXT=VK_KHR_swapchain -- "$w" none
  run "a window that takes no swapchain" "$no the window has no swapchain: the window system refuses it)" "${win[@]}" "${bad_driver[@]}" RS_POOR_WINDOW=swapchain@1:failed -- "$w" none
  if command -v xvfb-run >/dev/null; then
    run "the window, on X11" " 0 failed" "${win[@]}" SDL_VIDEODRIVER=x11 -- xvfb-run -a -s '-screen 0 1920x1080x24' "$w" picture scene resize seen
  fi
  if [ "${RS_VK_CARD:-0}" = 1 ] && [ $bad = 0 ]; then
    never="the desktop holds" run "the window, the graphics card" " 0 failed" RS_VK_VALIDATE=1 RS_GL_BACKEND=vulkan SDL_VIDEODRIVER=offscreen -- "$w"
    # (its driver tells when a frame is on the screen, which the software driver can't; and as Mesa before 26.2.6 has it)
    run "the window, the graphics card, a wait that runs out" " 0 failed" RS_VK_VALIDATE=1 RS_GL_BACKEND=vulkan \
      SDL_VIDEODRIVER=offscreen LD_LIBRARY_PATH="$out/vk/poor" RS_VK_REAL="$real" RS_POOR_SHOWN=1 -- "$w"
    run "the window, the graphics card, a desktop that holds presents" " 0 failed" RS_VK_VALIDATE=1 RS_GL_BACKEND=vulkan \
      SDL_VIDEODRIVER=offscreen LD_LIBRARY_PATH="$out/vk/poor" RS_VK_REAL="$real" RS_POOR_HOLDS=1 -- "$w"
  fi
  # the picture's way into it (test/vk_picture_test.c): the render scale, sharpening, a mod's grade, and Learn & Play's back
  # buffer in a window of another size, each against what the OpenGL shell makes of the same picture
  p=$out/vk_picture_test
  run "frames that take longer than a refresh begin evenly" " 0 failed" A=1 -- "$p" pace
  run "a third frame under way, by the rule" " 0 failed" A=1 -- "$p" third
  # (a desktop that takes three refreshes to show a frame, and one that takes two)
  run "a third frame under way, for a slow desktop" "three are on their way" "${win[@]}" "${bad_driver[@]}" RS_POOR_SCREEN=0-0 RS_POOR_DESK=120,18 -- "$p" desk 120 112 124
  slow=("${win[@]}" "${bad_driver[@]}" RS_POOR_SCREEN=0-0)
  run "the same with low latency, at 240 Hz" "three are on their way" "${slow[@]}" RS_METAL_DRAWABLES=2 RS_POOR_DESK=240,8 -- "$p" desk 240 210 248
  never="on their way" run "and none for a quick one" " 0 failed" "${win[@]}" "${bad_driver[@]}" RS_POOR_SCREEN=0-0 RS_POOR_DESK=120,5 -- "$p" desk 120 112 124
  run "a screen that gets another refresh rate" " 0 failed" A=1 -- "$p" rate
  while read -r name most share env args; do
    env=${env//,/ }
    run "picture: $name, OpenGL" "frame saved" SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 RS_GL_BACKEND=gl $env -- "$p" $args "$out/vk/gl.ppm"
    run "picture: $name, Vulkan" "frame saved" "${win[@]}" $env -- "$p" $args "$out/vk/vk.ppm"
    run "picture: $name, compared" "" A=1 -- "$p" compare "$out/vk/gl.ppm" "$out/vk/vk.ppm" "$most" "$share"
  done <<'CASES'
as-it-is 0 0 A=1 game 1280 720
half-size 1 0 RS_METAL_SCALE=50 game 1280 720
three-quarters 1 0 RS_METAL_SCALE=75 game 1280 720
three-quarters-bilinear 1 0 RS_METAL_SCALE=75,RS_METAL_UPSCALE=0 game 1280 720
one-and-a-half 1 0 RS_METAL_SCALE=150 game 1280 720
twice 1 0 RS_METAL_SCALE=200 game 1280 720
sharpened 1 0 RS_METAL_SHARPEN=100 game 1280 720
graded 2 0.1 GRADE=1 game 1280 720
all-of-it 6 0.5 RS_METAL_SCALE=75,RS_METAL_SHARPEN=60,GRADE=1 game 1280 720
back-buffer 0 0 A=1 fit 1280 720 1280 720
back-buffer-up 1 0 A=1 fit 1280 720 1920 1080
back-buffer-down 1 0 A=1 fit 1920 1080 1280 720
back-buffer-with-bars 1 0 A=1 fit 1280 720 1000 1000
back-buffer-all-of-it 6 0.5 RS_METAL_SHARPEN=60,GRADE=1 fit 1280 720 1000 1000
CASES
  # the mods' overlay (shims/platform/test/rsp_overlay_test.c), with the renderer's OpenGL calls
  run "the mods' overlay" " 0 failed" "${lvp[@]}" RS_GL_BACKEND=vulkan -- "$gl/rsp_overlay_test"
  # Learn & Play's window (lp/test/lp_window_test.c, which lp-check runs on OpenGL): the game's thread presenting while the
  # main one has the window; its pictures; and an X server that ends under it
  lp=$out/lp/lp_window_test
  run "Learn & Play's window" " 0 failed" "${win[@]}" -- "$lp"
  run "Learn & Play's window, another refresh rate" " 0 failed" "${win[@]}" -- "$lp" rate
  if command -v xvfb-run >/dev/null; then
    run "Learn & Play's window, its pictures" " 0 failed" "${win[@]}" SDL_VIDEODRIVER=x11 -- xvfb-run -a -s '-screen 0 1920x1080x24' "$lp" pictures
    rm -f "$out/vk/display"
    Xvfb -displayfd 3 -screen 0 1920x1080x24 3>"$out/vk/display" >/dev/null 2>&1 & x=$!
    for _ in 1 2 3 4 5 6 7 8 9 10; do [ -s "$out/vk/display" ] && break; sleep 0.5; done
    run "Learn & Play's window, the X server ends" " 0 failed" "${win[@]}" SDL_VIDEODRIVER=x11 DISPLAY=:"$(cat "$out/vk/display")" -- "$lp" lost "$x"
    kill "$x" 2>/dev/null
  fi
fi

# --- the core: the Metal core's cases (shims/opengl/test/metal_core_test.c), each drawn on OpenGL and on Vulkan and the
# pictures compared. With all the driver offers; with the base alone; with a Raspberry Pi 5's formats, where S3TC textures
# have to stay as they are, with the smallest limits Vulkan lets a card have, and with whatever a pass is told to drop
# painted, as that chip draws in tiles; and those that have some, on a card that can't sample any.
mkdir -p "$out/vk/dumps" && cd "$out/vk/dumps" || exit 1
[ $# = 0 ] && set -- $("$core" --list)
poor=(LD_LIBRARY_PATH="$out/vk/poor" RS_VK_REAL="$real" RS_POOR_API=1.2)
for c in "$@"; do
  how=(--compare "$c") log_has=" 0 failed"
  # (Mesa's OpenGL fails this one's own checks, on the software driver and on AMD's cards: what is drawn into a texture after
  # glGenerateMipmap doesn't come out of it. So the renderer is held to the checks alone)
  [ "$c" = fbo_mipmap ] && how=("$c") && export RS_GL_BACKEND=vulkan || unset RS_GL_BACKEND
  run "$c" "$log_has" "${lvp[@]}" -- "$core" "${how[@]}"
  # (a card needn't be able to draw a triangle as its edges, which neither game asks for: without, it is filled)
  [ "$c" = polygon_mode ] || run "$c, the base alone" "$log_has" "${lvp[@]}" RS_VK_LESS=1 -- "$core" "${how[@]}"
  never="can't sample S3TC" run "$c, a Pi's formats" "$log_has" "${lvp[@]}" "${poor[@]}" RS_POOR_FORMATS=pi RS_POOR_LIMITS=1 RS_VK_POISON=1 -- "$core" "${how[@]}"
  [[ $c == dxt || $c == pbo_bounds ]] &&
    run "$c, no S3TC" "can't sample S3TC" "${lvp[@]}" "${poor[@]}" RS_POOR_FORMATS=none -- "$core" "${how[@]}"
  [[ $c == frame_rules || $c == covering || $c == own_target || $c == msaa_switch || $c == msaa_covered ]] &&
    run "$c, with MSAA, what is dropped painted" "$log_has" "${lvp[@]}" RS_VK_POISON=1 RS_METAL_MSAA=4 -- "$core" "${how[@]}"
  if [ "$c" = covering ]; then  # (and that it spares what it may: six of the sixteen draws cover all, and the last one)
    run "$c, counted" "" "${lvp[@]}" RS_GL_BACKEND=vulkan RS_METAL_PASS_TIMES="$out/vk/passes.txt" -- "$core" "$c"
    has "$c: pictures neither loaded nor cleared" "$(grep -c ' neither, ' "$out/vk/passes.txt")" 7
  fi
  [[ $c == own_target ]] &&
    run "$c, all on one thread" "$log_has" "${lvp[@]}" RS_VK_ONE_THREAD=1 -- "$core" "${how[@]}"
  if [ "${RS_VK_CARD:-0}" = 1 ] && [ $bad = 0 ]; then  # (nothing unclean on the software driver goes there)
    run "$c, the graphics card" "$log_has" RS_VK_VALIDATE=1 -- "$core" "${how[@]}"
  fi
done

# --- what draws through the renderer: an offscreen context as the programs make one, the Cg library, and Learn & Play's
# Direct3D 9 layer, which finds out by itself how to send its uploads
if [ $all = 1 ]; then
  above() {
    local on=$1; shift
    run "the offscreen context$on" " 0 failed" "$@" RS_GL_BACKEND=vulkan RS_GL_CHECK=1 -- "$gl/gfx_offscreen_test"
    run "the Cg library$on" "ok (0 failures)" "$@" RS_GL_BACKEND=vulkan RS_CG_PAIR_CACHE=0 -- "$gl/cg_render_test"
    run "Learn & Play's Direct3D layer$on" " 0 failed" "$@" RS_GL_BACKEND=vulkan RS_GL_CHECK=1 -- "$gl/d3d9_test"
    run "Learn & Play's Direct3D layer with MSAA$on" " 0 failed" "$@" RS_GL_BACKEND=vulkan RS_GL_CHECK=1 RS_METAL_MSAA=4 -- "$gl/d3d9_test"
  }
  unset RS_GL_BACKEND
  above "" "${lvp[@]}"
  above ", the base alone" "${lvp[@]}" RS_VK_LESS=1
  above ", what is dropped painted" "${lvp[@]}" RS_VK_POISON=1
  [ "${RS_VK_CARD:-0}" = 1 ] && [ $bad = 0 ] && above ", the graphics card" RS_VK_VALIDATE=1
fi

# --- HDR (linux/test/hdr_gl_test.c, as check-hdr has it on OpenGL): what is above white in the window's values, and what isn't
if [ $all = 1 ]; then
  hdr=("${lvp[@]}" RS_GL_BACKEND=vulkan SDL_VIDEODRIVER=offscreen HDR_TEST_VULKAN=1 RS_METAL_CACHE=0)
  for e in "auto" "auto lp" "glow" "glow lp" "RS_METAL_MSAA=4 auto" "RS_METAL_MSAA=4 auto lp" "RS_METAL_MSAA=4 glow" "RS_METAL_MSAA=4 glow lp" \
           "RS_METAL_SCALE=150 glow" "RS_METAL_SCALE=50 auto" "RS_VK_LESS=1 auto" "RS_VK_LESS=1 glow lp" "RS_VK_LESS=1 RS_METAL_MSAA=4 glow" \
           "RS_VK_POISON=1 glow" "RS_VK_POISON=1 RS_METAL_MSAA=4 glow lp"; do
    env=() args=()
    for a in $e; do case $a in *=*) env+=("$a") ;; *) args+=("$a") ;; esac; done
    run "HDR: $e" " 0 failed" "${hdr[@]}" "${env[@]}" -- "$out/hdr_gl_test" "${args[@]}"
  done
fi

echo "check-vulkan: $n runs, $bad failed"
exit $((bad != 0))
