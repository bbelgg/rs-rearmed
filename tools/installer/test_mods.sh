#!/bin/bash
# The installer's third-party mods (ThirdPartyMods.swift), end to end and without the window:
#   tools/installer/test_mods.sh
# It builds the installer in a scratch folder with a mods.json of its own: two made-up mods with keys made for the
# test, whose pages are file:// folders holding releases as the mods' own release tools make them. The mods' apps
# are small scripts that answer --install --home DIR. Then it runs --mods-status, --mods-updates, --mods-broken,
# --mods-install and --mods-remove against homes made for each case. No network, no game, nothing outside the scratch folder; about a minute.
#   RS_TEST_KEEP=1    keep the scratch folder (its path is printed)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
name="RS Re-ARMed Installer"

work=$(mktemp -d "${TMPDIR:-/tmp}/rs-installer-mods.XXXXXX")
fake_game=
finish() {
    [[ -z $fake_game ]] || kill "$fake_game" 2> /dev/null || true
    if [[ -n ${RS_TEST_KEEP:-} ]]; then echo "scratch folder: $work"; else rm -rf "${work:?}"; fi
}
trap finish EXIT
failed=0
ok() { echo "ok    $*"; }
bad() { echo "FAIL  $*"; failed=1; }

# --- the list that ships ----------------------------------------------------------------------------------------
if python3 -I - "$here/mods.json" <<'PY'
import base64, json, re, sys
d = json.load(open(sys.argv[1]))
assert d["format"] == 1 and d["mods"]
for m in d["mods"]:
    for k in ("id", "name", "text", "page", "public_key", "library", "version_tag", "app", "bundle_id"):
        assert isinstance(m[k], str) and m[k], (m.get("id"), k)
    assert re.fullmatch(r"https://github\.com/[\w-]+/[\w.-]+", m["page"]), m["page"]
    assert len(base64.b64decode(m["public_key"], validate=True)) == 32, m["id"]
    assert "/" not in m["library"] + m["app"] and m["app"].endswith(".app"), m["id"]
for k in ("id", "library", "app", "bundle_id", "public_key"):
    assert len({m[k] for m in d["mods"]}) == len(d["mods"]), k
PY
then ok "mods.json: every mod has its fields, a page on GitHub and a key"; else bad "mods.json"; fi

# --- the installer, with the test's mods ------------------------------------------------------------------------
swiftc -o "$work/sign" "$repo/tools/release/sign.swift"
sign() { "$work/sign" "$@"; }
tree="$work/tree"
apps="$work/Applications"   # in /Applications' place
trash="$work/Trash"
mkdir -p "$tree/tools/installer" "$trash"
cp "$repo/VERSION" "$tree/"
cp "$here/build.sh" "$here/RSReARMedInstaller.swift" "$here/ThirdPartyMods.swift" "$here/make-icon.swift" "$tree/tools/installer/"
grep -qx 'let gameProcesses = "Rocksmith2014|rs2014_lp"' "$here/ThirdPartyMods.swift" \
    && ok "both games' processes are looked for" || bad "gameProcesses isn't both games' processes"
game_process="rsmodstest$$"
swift_file="$tree/tools/installer/ThirdPartyMods.swift"
sed -i '' -e "s|^let systemApplications = \".*\"\$|let systemApplications = \"$apps\"|" \
    -e "s|^let trashFolder = \"\"|let trashFolder = \"$trash\"|" \
    -e "s/^let gameProcesses = \".*\"\$/let gameProcesses = \"$game_process\"/" "$swift_file"
grep -qF "let systemApplications = \"$apps\"" "$swift_file" && grep -qF "let trashFolder = \"$trash\"" "$swift_file" && grep -qF "let gameProcesses = \"$game_process\"" "$swift_file" \
    || { echo "error: no systemApplications, trashFolder or gameProcesses line in ThirdPartyMods.swift" >&2; exit 1; }
one=$(sign keygen "$work/one.key")
two=$(sign keygen "$work/two.key")
python3 -I - "$tree/tools/installer/mods.json" "$work" "$one" "$two" <<'PY'
import json, pathlib, sys
out, work, *keys = sys.argv[1:]
mods = [{"id": i, "name": n, "text": "A test.", "page": (pathlib.Path(work) / "pages" / i).as_uri(), "public_key": k,
         "library": i, "version_tag": i + "-version:", "app": n + ".app", "bundle_id": "test.rs-rearmed." + i}
        for i, n, k in (("one", "Mod One", keys[0]), ("two", "Mod Two", keys[1]))]
json.dump({"format": 1, "mods": mods}, open(out, "w"))
PY
RS_LP_SEED= "$tree/tools/installer/build.sh" > "$work/build.log" 2>&1 || { cat "$work/build.log" >&2; exit 1; }
program="$tree/tools/installer/$name.app/Contents/MacOS/$name"
resources="$tree/tools/installer/$name.app/Contents/Resources"

# app DIR ID NAME VERSION: DIR/NAME.app, a mod's app that installs its library as the real ones do: into each game
# there, but over no newer one. With $home/refuse there it refuses, as the real ones do while the game runs.
app() {
    local at="$1/$3.app/Contents"
    mkdir -p "$at/MacOS" "$at/Resources"
    printf 'library\0%s-version:%s\0end' "$2" "$4" > "$at/Resources/$2.dylib"
    cat > "$at/MacOS/$3" <<SH
#!/bin/bash
[[ \$1 == --install && \$2 == --home ]] || exit 2
if [[ -e \$3/refuse ]]; then echo "The made-up reason." >&2; exit 1; fi
for g in "\$3" "\$3/learn-play"; do
    [[ -d \$g/game ]] || continue
    if [[ -e \$g/mods/$2.dylib ]]; then
        v=\$(tr '\\0' '\\n' < "\$g/mods/$2.dylib" | sed -n 's/^$2-version://p')
        [[ \$(printf '%s\\n' "\$v" $4 | sort -V | tail -1) == $4 ]] || continue
    fi
    mkdir -p "\$g/mods"
    cp "\$(dirname "\$0")/../Resources/$2.dylib" "\$g/mods/"
done
echo "Installed by $4."
SH
    chmod +x "$at/MacOS/$3"
    cat > "$at/Info.plist" <<XML
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict><key>CFBundleExecutable</key><string>$3</string>
<key>CFBundleIdentifier</key><string>test.rs-rearmed.$2</string><key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$4</string></dict></plist>
XML
    codesign --force -s - "$1/$3.app" 2> /dev/null
}
# release ID NAME VERSION KEY [NEEDS [MACOS [LP-NEEDS]]]: the newest release on ID's page. With $make_app set, its zip
# has the app that command makes in a folder instead; with $format, mod.json says that format.
release() {
    local page="$work/pages/$1/releases" pack
    local files="$page/download/v$3" latest="$page/latest/download"
    pack=$(mktemp -d "$work/pack.XXXXXX")
    mkdir -p "$files" "$latest"
    if [[ -n ${make_app:-} ]]; then $make_app "$pack"; else app "$pack" "$1" "$2" "$3"; fi
    ditto -c -k --norsrc --noextattr --keepParent "$pack/$2.app" "$files/$1-$3.zip"
    python3 -I - "$files/$1-$3.zip" "$latest/mod.json" "$1" "$2" "$3" "${5:-1.5.1}" "${6:-12.0}" "${7:-${5:-1.5.1}}" "${format:-1}" <<'PY'
import hashlib, json, pathlib, sys
z, out, i, n, v, needs, macos, lp_needs, fmt = sys.argv[1:]
z = pathlib.Path(z)
b = z.read_bytes()
mac = {"system": "macos", "machine": "arm64", "name": z.name, "app": n + ".app", "macos": macos,
       "needs": {"mac": needs, "learn-play": lp_needs}, "size": len(b), "sha256": hashlib.sha256(b).hexdigest()}
linux = {"system": "linux", "machine": "x86_64", "name": "x.AppImage", "needs": {"mac": "1.23.0"}, "size": 1, "sha256": "0"}
json.dump({"format": int(fmt), "mod": i, "version": v, "files": [linux, mac]}, open(out, "w"))
PY
    sign sign "$4" "$latest/mod.json" > "$latest/mod.json.sig"
}
# home CASE [MAC-VERSION [LP-VERSION]]: a fresh home, $home, with the games of those versions ("-": not installed),
# and /Applications' stand-in empty.
home() {
    user="$work/homes/$1"
    home="$user/Library/Application Support/RS Re-ARMed"
    mkdir -p "$home" "$user/Applications"
    [[ ! -e $apps ]] || mv "$apps" "$work/apps-before-$1"
    mkdir "$apps"
    if [[ ${2:--} != - ]]; then mkdir -p "$home/game"; game_app "RS Re-ARMed" "$2"; fi
    if [[ ${3:--} != - ]]; then mkdir -p "$home/learn-play/game"; game_app "RS Re-ARMed Learn & Play" "$3"; fi
}
game_app() {
    mkdir -p "$user/Applications/$1.app/Contents"
    printf '<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0"><dict><key>CFBundleShortVersionString</key><string>%s</string></dict></plist>\n' \
        "$2" > "$user/Applications/$1.app/Contents/Info.plist"
}
# has ID VERSION [FOLDER]: a library of ID's already in a game.
has() { mkdir -p "$home${3:-}/mods"; printf 'x\0%s-version:%s\0' "$1" "$2" > "$home${3:-}/mods/$1.dylib"; }
run() { status=0; said=$(cd "$work" && CFFIXED_USER_HOME="$user" "$program" "$@" 2>&1) || status=$?; }
# lib ID [FOLDER]: the version of ID's library in a game.
lib() {
    local at="$home${2:-}/mods/$1.dylib"
    if [[ -e $at ]]; then tr '\0' '\n' < "$at" | sed -n "s/^$1-version://p"; else echo none; fi
}
version_of() {
    if [[ -e $1/Contents/Info.plist ]]; then /usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$1/Contents/Info.plist"
    else echo none; fi
}
# want WHAT STATUS WORDS [GOT WANTED]...: the last run's status, WORDS in what it said, and each GOT as WANTED.
want() {
    local what=$1 st=$2 words=$3 got="" good=1
    shift 3
    [[ $status == "$st" && $said == *"$words"* ]] || good=0
    while (($#)); do [[ $1 == "$2" ]] || { good=0; got+=" [$1, not $2]"; }; shift 2; done
    if [[ $good == 1 ]]; then ok "$what"; else bad "$what: status $status$got, said: $said"; fi
}

release one "Mod One" 2.0.0 "$work/one.key"
release two "Mod Two" 1.0.0 "$work/two.key"

# --- installing and updating ------------------------------------------------------------------------------------
home none
run --mods-status
want "with no game, the page says to install one" 0 "one [] Install the game first"
run --mods-install one
want "and nothing is installed" 3 "" "$(version_of "$user/Applications/Mod One.app")" none

home fresh 1.24.0 1.24.0
run --mods-status
want "a mod that isn't there is offered" 0 "one [Install] Not installed, 2.0.0 available."
run --mods-updates
want "but not at the start" 0 "" "$said" ""
run --mods-install one
want "it installs in both games, with its app in the home's Applications" 0 "Installed by 2.0.0" "$(lib one)" 2.0.0 \
    "$(lib one /learn-play)" 2.0.0 "$(version_of "$user/Applications/Mod One.app")" 2.0.0 "$(lib two)" none
if codesign --verify --strict "$user/Applications/Mod One.app" 2> /dev/null; then ok "the app still verifies"; else bad "the app doesn't verify"; fi
if [[ $(ls "$user/Applications" | grep -c 'Mod One') == 1 ]]; then ok "nothing is left beside it"; else bad "left: $(ls "$user/Applications")"; fi
run --mods-install one
want "a second time there is nothing to do" 3 "2.0.0 installed, the latest version."

home update 1.24.0
has one 1.9.0
app "$apps" one "Mod One" 1.9.0
run --mods-updates
want "an older mod is offered at the start" 0 "" "$said" "one 2.0.0"
run --mods-install one
want "it updates, over the app in /Applications" 0 "" "$(lib one)" 2.0.0 \
    "$(version_of "$apps/Mod One.app")" 2.0.0 "$(version_of "$user/Applications/Mod One.app")" none

home untagged 1.24.0
mkdir -p "$home/mods"; echo x > "$home/mods/one.dylib"
run --mods-status
want "a library that doesn't say its version is offered the update" 0 "one [Update] An unknown version installed, 2.0.0 available."

home newer 1.24.0 1.24.0
has one 3.0.0; has one 3.0.0 /learn-play
app "$user/Applications" one "Mod One" 3.0.0
run --mods-install one
want "a newer mod stays" 3 "newer than the latest release (2.0.0)" "$(lib one)" 3.0.0

home partly 1.24.0 1.24.0
has one 3.0.0
app "$user/Applications" one "Mod One" 3.0.0
run --mods-status
want "a game without the mod is named" 0 "one [Install] 3.0.0 installed in Rocksmith 2014 for Mac, not in Rocksmith 2014 Learn & Play, 2.0.0 available."
run --mods-updates
want "which is no update" 0 "" "$said" ""
run --mods-install one
want "and gets the release, while the newer library and app stay" 0 "" "$(lib one)" 3.0.0 "$(lib one /learn-play)" 2.0.0 \
    "$(version_of "$user/Applications/Mod One.app")" 3.0.0

home byhand 1.24.0
has one 2.0.0
run --mods-status
want "a mod put there by hand is offered its app" 0 "one [Get the App] 2.0.0 installed, but its app is missing."

home oldapp 1.24.0
has one 2.0.0
app "$user/Applications" one "Mod One" 1.0.0
run --mods-install one
want "an app older than its library is updated" 0 "" "$(version_of "$user/Applications/Mod One.app")" 2.0.0

home twocopies 1.24.0
has one 1.0.0
app "$apps" one "Mod One" 1.0.0
app "$user/Applications" one "Mod One" 1.5.0
run --mods-install one
want "of two copies of the app the newer is updated" 0 "" "$(version_of "$user/Applications/Mod One.app")" 2.0.0 \
    "$(version_of "$apps/Mod One.app")" 1.0.0

home readonly 1.24.0
has one 1.0.0
app "$apps" one "Mod One" 1.0.0
chmod a-w "$apps"
if [[ -w $apps ]]; then
    echo "skip  an /Applications that can't be written to (this volume keeps no permissions)"
else
    run --mods-install one
    want "with /Applications closed to the user, the app goes into the home's" 0 "" "$(lib one)" 2.0.0 \
        "$(version_of "$user/Applications/Mod One.app")" 2.0.0 "$(version_of "$apps/Mod One.app")" 1.0.0
fi
chmod u+w "$apps"

# --- a mod the game starts without -----------------------------------------------------------------------------
# listed ONE-OLDEST TWO-OLDEST: the installer again with a list where versions before those don't work with RS Re-ARMed
# 1.24.0 or later ("-": all do), and with a mod it only knows, "known", of which nothing before 5.0.0 does.
listed() {
    python3 -I - "$tree/tools/installer/mods.json" "$resources/mods.json" "$@" <<'PY'
import json, sys
source, out, *oldest = sys.argv[1:]
d = json.load(open(source))
for m, v in zip(d["mods"], oldest):
    if v != "-":
        m.update(oldest=v, since="1.24.0")
d["others"] = [{"id": "known", "name": "Known Mod", "text": "A test.", "page": "https://example.invalid/known",
                "library": "known", "version_tag": "known-version:", "oldest": "5.0.0", "since": "1.24.0"}]
json.dump(d, open(out, "w"))
PY
}
fails="The installed version doesn't work with RS Re-ARMed 1.24.0 or later, so the game starts without it."
listed 2.0.0 1.5.0

home broken 1.24.0 1.24.0
has one 1.9.0; has one 2.0.0 /learn-play
app "$user/Applications" one "Mod One" 1.9.0
run --mods-status
want "a mod that no longer works says so, with its update" 0 \
    "one [Update] 1.9.0 installed in Rocksmith 2014 for Mac, 2.0.0 installed in Rocksmith 2014 Learn & Play, 2.0.0 available. $fails"
run --mods-broken
want "and is asked about at the start" 0 "" "$said" "one 2.0.0"
run --mods-updates
want "once" 0 "" "$said" ""
run --mods-install one
want "the update mends it" 0 "" "$(lib one)" 2.0.0
run --mods-broken
want "and nothing is asked then" 0 "" "$said" ""

home brokenuntagged 1.24.0
mkdir -p "$home/mods"; echo x > "$home/mods/one.dylib"
run --mods-broken
want "a library that doesn't say its version is an old one" 0 "" "$said" "one 2.0.0"

home brokenlater 1.23.0
has one 1.9.0
run --mods-broken
want "a game from before the change still runs the mod" 0 "" "$said" ""

home nomend 1.24.0
has two 0.9.0; has known 4.0.0
run --mods-status
want "with no version that works there is none to install" 0 \
    "two [] 0.9.0 installed. $fails No version that works is out yet."
want "a mod the installer only knows is shown" 0 "known [] 4.0.0 installed. $fails"
run --mods-broken
want "and both can be removed" 0 "" "$said" "two -
known -"
mv "$home/mods/two.dylib" "$home/two-away"
run --mods-status
want "nor is it offered to who doesn't have it" 0 "two [] Not installed. Its newest version (1.0.0) doesn't work with RS Re-ARMed 1.24.0 or later."
mv "$home/two-away" "$home/mods/two.dylib"
run --mods-install two
want "the newest is not installed" 3 "" "$(lib two)" 0.9.0
has known 5.0.0
run --mods-status
want "a version of it that works isn't shown" 0 "one [Install]" "$(grep -c '^known' <<< "$said")" 0

home remove 1.24.0 1.24.0
has one 1.9.0; has one 1.9.0 /learn-play; has two 1.0.0
echo kept > "$home/mods/one.settings"
run --mods-remove one
want "Remove takes it out of both games, and nothing else" 0 "" "$(lib one)" none "$(lib one /learn-play)" none "$(lib two)" 1.0.0 \
    "$(cat "$home/mods/one.settings")" kept "$(cat "$trash"/* | tr '\0' '\n' | grep -c '^one-version:1.9.0$')" 2
run --mods-remove none
want "there is no such mod" 1 "no such mod"
cp "$tree/tools/installer/mods.json" "$resources/mods.json"

# --- what is refused --------------------------------------------------------------------------------------------
# before CASE: a home with 1.0.0 installed. unchanged: what of it is there now.
before() { home "$1" 1.24.0; has one 1.0.0; app "$user/Applications" one "Mod One" 1.0.0; }
unchanged() { echo "$(lib one) $(version_of "$user/Applications/Mod One.app")"; }

before refuses; touch "$home/refuse"
run --mods-install one
want "when the mod's app refuses, its words are shown and the old app is back" 1 "The made-up reason." "$(unchanged)" "1.0.0 1.0.0"

before running
printf '#include <unistd.h>\nint main(void) { sleep(60); return 0; }\n' > "$work/game.c"
cc -o "$work/$game_process" "$work/game.c"
"$work/$game_process" & fake_game=$!
for _ in 1 2 3 4 5 6 7 8 9 10; do pgrep -x "$game_process" > /dev/null && break; sleep 0.2; done
run --mods-install one
want "while the game runs nothing is installed" 1 "The game is running" "$(unchanged)" "1.0.0 1.0.0"
run --mods-remove one
want "or removed" 1 "The game is running" "$(unchanged)" "1.0.0 1.0.0"
kill "$fake_game"; wait "$fake_game" 2> /dev/null || true; fake_game=

before old
game_app "RS Re-ARMed" 1.5.0
run --mods-install one
want "a game too old for the mod" 1 "It needs RS Re-ARMed 1.5.1 or later. Rocksmith 2014 for Mac has 1.5.0: click Build & Install first." "$(unchanged)" "1.0.0 1.0.0"
run --mods-updates
want "isn't offered it at the start" 0 "" "$said" ""

home drive 1.24.0 1.24.0
has one 1.0.0; has one 1.0.0 /learn-play
mv "$home/learn-play/game" "$home/learn-play/game-away"
ln -s "/Volumes/rs-no-such-drive/game" "$home/learn-play/game"
run --mods-install one
want "a game on a drive that isn't connected" 1 "Connect the drive rs-no-such-drive first: Rocksmith 2014 Learn & Play is on it." \
    "$(lib one)" 1.0.0 "$(lib one /learn-play)" 1.0.0

before taken
mv "$user/Applications/Mod One.app" "$work/taken-away"
app "$user/Applications" other "Mod One" 7.0.0
run --mods-install one
want "another app of the same name" 1 "is another app" "$(unchanged)" "1.0.0 7.0.0"

# broken CASE: as before, with ONE's page a copy to break; mend: the good page again.
page="$work/pages/one/releases"
cp -R "$work/pages/one" "$work/good-one"
broken() { before "$1"; case=$1; }
mend() { mv "$work/pages/one" "$work/broken-$case"; cp -R "$work/good-one" "$work/pages/one"; }

broken macos
release one "Mod One" 2.0.0 "$work/one.key" 1.5.1 99.0
run --mods-install one
want "a mod for a later macOS" 1 "It needs macOS 99.0 or later" "$(unchanged)" "1.0.0 1.0.0"
mend

home lpneeds 1.24.0 1.24.0
case=lpneeds
has one 1.0.0; has one 1.0.0 /learn-play
release one "Mod One" 2.0.0 "$work/one.key" 1.5.1 12.0 99.0.0
run --mods-install one
want "Learn & Play too old, and this installer with it" 1 "Rocksmith 2014 Learn & Play has 1.24.0: update this installer" "$(lib one)" 1.0.0
mend

broken format
format=2 release one "Mod One" 2.0.0 "$work/one.key"
run --mods-install one
want "a mod.json of a later format" 1 "can't install its newest version" "$(unchanged)" "1.0.0 1.0.0"
mend

other_version() { app "$1" one "Mod One" 1.9.0; }
other_id() { app "$1" two "Mod One" 2.0.0; }
unsealed() { app "$1" one "Mod One" 2.0.0; echo more >> "$1/Mod One.app/Contents/Resources/one.dylib"; }
for made in other_version other_id unsealed; do
    broken $made
    make_app=$made release one "Mod One" 2.0.0 "$work/one.key"
    run --mods-install one
    case $made in unsealed) words="is damaged" ;; *) words="is not Mod One 2.0.0" ;; esac
    want "a signed release whose app is $made" 1 "$words" "$(unchanged)" "1.0.0 1.0.0"
    mend
done

broken key
release one "Mod One" 2.0.0 "$work/two.key"
run --mods-install one
want "a release signed with another mod's key" 1 "could not be verified" "$(unchanged)" "1.0.0 1.0.0"
run --mods-updates
want "isn't offered at the start" 0 "" "$said" ""
mend

broken edited
sed -i '' 's/2\.0\.0/2.0.1/' "$page/latest/download/mod.json"
run --mods-install one
want "a mod.json changed after it was signed" 1 "could not be verified" "$(unchanged)" "1.0.0 1.0.0"
mend

broken other
cp "$work/pages/two/releases/latest/download/mod.json" "$page/latest/download/"
sign sign "$work/one.key" "$page/latest/download/mod.json" > "$page/latest/download/mod.json.sig"
run --mods-install one
want "another mod's mod.json" 1 "can't install its newest version" "$(unchanged)" "1.0.0 1.0.0"
mend

broken hash
printf 'x' | dd of="$page/download/v2.0.0/one-2.0.0.zip" bs=1 seek=100 conv=notrunc 2> /dev/null
run --mods-install one
want "a download changed after the release" 1 "is damaged or was changed" "$(unchanged)" "1.0.0 1.0.0"
mend

# (an older release of the mod's own, with its good signature, in the newest one's place)
case=replay
home replay 1.24.0; has one 2.0.0; app "$user/Applications" one "Mod One" 2.0.0
release one "Mod One" 1.5.0 "$work/one.key"
run --mods-install one
want "an old release put in the newest one's place" 3 "newer than the latest release (1.5.0)" "$(unchanged)" "2.0.0 2.0.0"
mend

before offline
mv "$work/pages" "$work/pages-away"
run --mods-status
want "without a network the page says what is installed" 0 "one [] 1.0.0 installed. Its newest version could not be looked up."
run --mods-install one
want "and nothing changes" 1 "could not be looked up" "$(unchanged)" "1.0.0 1.0.0"

if [[ $failed == 0 ]]; then echo "PASS"; else echo "FAILED"; exit 1; fi
