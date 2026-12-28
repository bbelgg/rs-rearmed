# What ios/build_lp.sh and ios/build_mac.sh share, sourced by both once they have set here, root, plat (device or
# simulator), min (the lowest iOS version), b (the build root) and jobs: the platform's SDK and compilers, libRSOpenGL
# (step_gl), the app's icon from a picture (app_icon_from), and the Xcode build of one of the project's apps (xcode_app).
if [ $plat = device ]; then
  sdkname=iphoneos
  triple=arm64-apple-ios$min
else
  sdkname=iphonesimulator
  triple=arm64-apple-ios$min-simulator
fi
sdk=$(xcrun --sdk $sdkname --show-sdk-path)
mkdir -p "$b"
b=$(cd "$b" && pwd)
obj=$b/obj
CC="xcrun --sdk $sdkname clang -arch arm64 -target $triple -isysroot $sdk"
CXX="xcrun --sdk $sdkname clang++ -arch arm64 -target $triple -isysroot $sdk"

# libRSOpenGL as a static library. The GL names and enums come from the macOS SDK's OpenGL headers (iOS has
# none): the game's D3D9 layer calls libRSOpenGL by the GL API, and nothing of OpenGL.framework is linked.
step_gl() {
  echo "===== libRSOpenGL for $plat ====="
  src=$root/shims/opengl
  o=$obj/gl
  mkdir -p "$o/inc"
  macsdk=$(xcrun --sdk macosx --show-sdk-path)
  glh=$macsdk/System/Library/Frameworks/OpenGL.framework/Headers
  rm -rf "$o/inc/OpenGL" && mkdir -p "$o/inc/OpenGL" && cp "$glh"/*.h "$o/inc/OpenGL/"
  python3 -I "$src/tools/gen-gl-api.py" "$src/game-gl-imports.txt" "$src/extra-gl-imports.txt" "$glh" \
    "$o/gl_api.inc" "$o/rsmtl_stubs.c"
  python3 -I "$src/tools/gen-gl-enums.py" "$glh" "$o/gl_enums.inc"
  common="-O2 -g -fvisibility=hidden -I$o/inc -I$o -I$src/src -I$src/src/msl -I$root/ios/compat -w"
  {
    for f in rsgl.c gltrace.c rs_gfx.c rs_scene.c; do echo "$o/${f%.c}.o $CC -std=gnu11 $src/src/$f"; done
    echo "$o/rsmtl_stubs.o $CC -std=gnu11 $o/rsmtl_stubs.c"
    for f in mtl_context mtl_state mtl_objects mtl_program mtl_draw mtl_extras mtl_texlog mtl_render mtl_cache; do
      echo "$o/$f.o $CC -std=gnu11 -fobjc-arc $src/src/metal/$f.m"
    done
    for f in msl_xlat msl_corpus; do echo "$o/$f.o $CXX -std=gnu++17 $src/src/msl/$f.cpp"; done
  } > "$o/jobs.txt"
  # shellcheck disable=SC2016
  xargs -P "$jobs" -L 1 sh -c 'out=$1; shift; exec "$@" '"$common"' -c -o "$out"' sh < "$o/jobs.txt"
  rm -f "$o/libRSOpenGL.a"
  libtool -static -o "$o/libRSOpenGL.a" "$o"/rsgl.o "$o"/gltrace.o "$o"/rs_gfx.o "$o"/rs_scene.o "$o"/rsmtl_stubs.o "$o"/mtl_*.o \
    "$o"/msl_*.o
}

# The app's icon from PNG, drawn opaque by make_icon.swift and compiled by actool into DEST (Assets.car and the loose
# PNGs; Info.plist's CFBundleIcons names AppIcon). Its work folder is $b/icon.
app_icon_from() {
  i=$b/icon
  mkdir -p "$i/Assets.xcassets/AppIcon.appiconset" "$i/out"
  swift "$here/make_icon.swift" "$1" "$i/Assets.xcassets/AppIcon.appiconset/icon.png" || return 1
  cat > "$i/Assets.xcassets/AppIcon.appiconset/Contents.json" <<'JSON'
{"images": [{"filename": "icon.png", "idiom": "universal", "platform": "ios", "size": "1024x1024"}],
 "info": {"author": "xcode", "version": 1}}
JSON
  printf '{"info": {"author": "xcode", "version": 1}}\n' > "$i/Assets.xcassets/Contents.json"
  xcrun actool "$i/Assets.xcassets" --compile "$i/out" --platform $sdkname --minimum-deployment-target "$min" \
    --app-icon AppIcon --target-device iphone --target-device ipad --output-partial-info-plist "$i/partial.plist" \
    --output-format human-readable-text >/dev/null || return 1
  cp "$i"/out/* "$2/"
}

# xcodebuild of the project's SCHEME with the build's XCCONFIG (the libraries it links, the signing team), signed for
# the team on a device, not signed for the simulator; sets app to the .app made.
xcode_app() {
  if [ $plat = device ]; then
    dest="generic/platform=iOS"
    sign="-allowProvisioningUpdates"
  else
    dest="generic/platform=iOS Simulator"
    sign="CODE_SIGNING_ALLOWED=NO"
  fi
  log=$b/xcodebuild.log
  if ! xcodebuild -project "$here/RSReARMed.xcodeproj" -scheme "$1" -configuration Release \
    -destination "$dest" -derivedDataPath "$b/xcode" -xcconfig "$2" ARCHS=arm64 $sign build > "$log" 2>&1; then
    grep -E ": (fatal )?error:|^error:|Undefined symbols|^ *\"_" "$log" | sort -u | head -40 >&2
    echo "the app did not build: $log" >&2
    exit 1
  fi
  app=$(ls -d "$b"/xcode/Build/Products/Release-$sdkname/*.app 2>/dev/null | head -1)
  echo "===== Done: $app ====="
}
