#!/bin/sh
# The AppImage of a packaged build: appimage.sh APPDIR OUT.AppImage TOOLS [ARCH]
#
# appimagetool and the runtime it puts in front of the image are downloaded once into TOOLS, each a fixed release
# checked against its SHA-256 (as the Mac's FFmpeg source is, shims/bink). appimagetool is an AppImage itself, and is run
# unpacked: a build container has no FUSE. ARCH is the AppImage's, x86_64 (the default) or aarch64: the runtime is
# that architecture's, appimagetool the build machine's.
set -eu
appdir=$1 out=$2 tools=$3 arch=${4:-x86_64}
case $(uname -m) in
x86_64) tool=appimagetool-x86_64.AppImage tool_sha=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0 ;;
aarch64) tool=appimagetool-aarch64.AppImage tool_sha=f0837e7448a0c1e4e650a93bb3e85802546e60654ef287576f46c71c126a9158 ;;
*) echo "appimage: no appimagetool here for $(uname -m)" >&2; exit 1 ;;
esac
case $arch in
x86_64) runtime_sha=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d ;;
aarch64) runtime_sha=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444 ;;
*) echo "appimage: no AppImage for $arch: x86_64 or aarch64" >&2; exit 1 ;;
esac
tool_url=https://github.com/AppImage/appimagetool/releases/download/1.9.1/$tool
runtime=runtime-$arch
runtime_url=https://github.com/AppImage/type2-runtime/releases/download/20251108/$runtime

fetch() {  # URL SHA256 FILE
    if [ ! -f "$3" ] || [ "$(sha256sum "$3" | cut -d' ' -f1)" != "$2" ]; then
        echo "downloading $1"
        curl -fL --retry 3 -o "$3.part" "$1"
        got=$(sha256sum "$3.part" | cut -d' ' -f1)
        [ "$got" = "$2" ] || { echo "appimage: $1 is not the file expected (SHA-256 $got)" >&2; rm -f "$3.part"; exit 1; }
        mv "$3.part" "$3"
    fi
}
mkdir -p "$tools"
fetch "$tool_url" "$tool_sha" "$tools/$tool"
fetch "$runtime_url" "$runtime_sha" "$tools/$runtime"
chmod +x "$tools/$tool"
run=$tools/$tool
if [ -n "${RS_EMULATED:-}" ]; then
    # (an emulated build, make's EMULATED=1: binfmt_misc gives qemu-user an ELF file by its header, whose padding an
    # AppImage marks as one, "AI\2" at byte 8; a copy without the mark is a plain ELF file to it, and runs the same)
    run=$tools/$tool.emulated
    cp "$tools/$tool" "$run"
    printf '\0\0\0' | dd of="$run" bs=1 seek=8 conv=notrunc 2>/dev/null
fi
rm -f "$out"
ARCH=$arch APPIMAGE_EXTRACT_AND_RUN=1 "$run" --no-appstream \
    --runtime-file "$tools/$runtime" "$appdir" "$out"
echo "made $out ($(du -h "$out" | cut -f1))"
