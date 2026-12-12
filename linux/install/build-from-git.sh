#!/bin/sh
# Builds the Linux edition of RS Re-ARMed from its source, to try it out: gets the source with git and builds the
# AppImage in a container (container-build.sh beside this file). Needs git, and podman or docker.
# Nothing of the game is in the source or the AppImage: the AppImage sets the game up from your own Steam copy.
#
#   sh build-from-git.sh [FOLDER]     the source goes in FOLDER (default: rs-rearmed, in the current folder);
#                                     run it again later to update the source and build again (a copy of the
#                                     Linux edition's branch from before it came to main is moved to main)
#
# REPO and BRANCH name another repository or branch, CONTAINER_ENGINE another container tool.
set -eu
repo=${REPO:-https://github.com/bbelgg/rs-rearmed.git}
branch=${BRANCH:-main}
dir=${1:-rs-rearmed}

have() { command -v "$1" >/dev/null 2>&1; }
fail() { printf '%s\n' "$*" >&2; exit 1; }
have git || fail "git is needed: install it with your distribution's package manager."
if [ -z "${CONTAINER_ENGINE:-}" ] && ! have podman && ! have docker; then
    fail "podman or docker is needed for the build: install one with your distribution's package manager."
fi

if [ -d "$dir/.git" ]; then
    echo "Updating the source in $dir"
    had=$(git -C "$dir" rev-parse --abbrev-ref HEAD)
    if [ "$had" = "$branch" ]; then
        git -C "$dir" pull --ff-only origin "$branch"
    else
        # A copy of another branch, as port/linux-x86_64's made before the Linux edition came to main: main's history
        # is not its, so the source is moved to the branch asked for. A file of the copy changed by hand that the move
        # would change stops it, and is kept.
        echo "The source in $dir is $had's: moving it to $branch"
        git -C "$dir" fetch --depth 1 origin "$branch"
        git -C "$dir" checkout -B "$branch" FETCH_HEAD
    fi
else
    echo "Getting the source of $branch into $dir"
    git clone --depth 1 --branch "$branch" "$repo" "$dir"
fi

echo "Building. The first build downloads the build system and its tools and can take 15 minutes or more."
sh "$dir/linux/install/container-build.sh"

image=$(ls -t "$dir"/build/linux-release/RS_Re-ARMed-*-x86_64.AppImage 2>/dev/null | head -1)
[ -n "$image" ] || fail "The build ended without an AppImage: see the messages above."
image=$(cd "$(dirname "$image")" && pwd)/$(basename "$image")
cat <<END

Built: $image

Open it to set up and play (the setup has Steam download the Mac edition of the game and your DLC):
  $image
The logs are in ~/.local/share/rs-rearmed/logs: last-run.log has the game's messages, installer.log the setup's.
END
