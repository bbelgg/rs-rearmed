#!/bin/sh
# lp-crt.tar.xz: Wine's C runtime for Learn & Play, made in a container of its own (README.md beside this file).
#
#   make.sh [--twice] [OUT]      OUT: build/crt, beside the other builds
#
# It needs an x86-64 PC with podman 3.2 or Docker 20.10 or newer (CONTAINER_ENGINE names another), and the network the first
# time: the base image, its packages and Wine's source, 33 MB. --twice makes it a second time, from nothing but the source,
# and compares the two files: they have to be the same. JOBS (2): how many compilers at once.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
twice=
[ "${1:-}" != --twice ] || { twice=1; shift; }
out=${1:-$root/build/crt}
mkdir -p "$out"
out=$(cd "$out" && pwd)
engine=${CONTAINER_ENGINE:-$(command -v podman >/dev/null 2>&1 && echo podman || echo docker)}
image=localhost/rs-rearmed-crt-build
"$engine" build --platform linux/amd64 -t "$image" -f "$here/Containerfile" "$here"
# The files made are the caller's, as linux/install/container-build.sh has it; label=disable: SELinux lets the container read
# the tree. The tree is given read-only.
owner=$("$engine" run --rm --platform linux/amd64 --security-opt label=disable -v "$out":/out "$image" stat -c %u /out)
as_caller=
[ "$owner" = 0 ] || as_caller="--user $(id -u):$(id -g) -e HOME=/tmp"
build() {
    "$engine" run --rm --platform linux/amd64 --security-opt label=disable $as_caller -e JOBS="${JOBS:-2}" \
        -v "$root":/src:ro -v "$1":/out "$image" sh /src/win-x86/crt/wine/build.sh /out
}
build "$out"
if [ -n "$twice" ]; then
    mkdir -p "$out/again"
    cp "$out"/wine-*.tar.xz "$out/again/"
    build "$out/again"
    cmp "$out/lp-crt.tar.xz" "$out/again/lp-crt.tar.xz"
    rm -r "$out/again"
    echo "made twice: the same bytes"
fi
