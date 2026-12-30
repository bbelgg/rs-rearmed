#!/bin/bash
# Everyday launcher of the native arm64 Rocksmith 2014 (installed by tools/play-native/install.sh in
# ~/Applications/RS Re-ARMed.app, whose executable, launch-stub.c, runs it). Offline, and self-contained:
#   - the game reads only $HOME_DIR/game, the install's own copy of the game files (install.sh, with
#     tools/play-native/gamefiles.py; complete when .rearmed/manifest.json is there, else this asks for a
#     refresh; for a game on another drive game/ is a link to the copy on that drive, and when the drive is
#     not connected this says so), with this build's Rocksmith2014.app (the shell takes the folder that holds the .app as the
#     game root), an offline Rocksmith.ini (the game's own saved one, else the copy of the install's, else
#     a new one, with [Net] AutoLogin=0 and [Renderer.MacOS] DisableBrowser=1 forced in it, and [Audio]
#     LatencyBuffer from $RS_LATENCY_BUFFER or the game's own saved choice) and static.psarc linked to the "Re-ARMed 2026" title logo (static.psarc.rearmed) when
#     it is there, else to the original. A Steam update, uninstall or library move changes none of it;
#   - the Steam shim runs in stub mode with its cloud in $HOME_DIR/steam: on the first launch it is
#     seeded with a copy of the real Steam/userdata/<account>/221680/remote (profiles,
#     LocalProfiles.json). The real Steam folder is never written, and `crd` (stored Ubisoft
#     credentials) is never copied;
#   - the DLC the account owns (the ones Steam installed, recorded in the copy's .rearmed/steam.env with
#     the language), the free 248750 that custom songs carry and every AppID the copy's dlc/ archives
#     carry (recorded there too: custom songs show whatever AppID they carry) count as owned, and so does
#     the first Rocksmith's DLC the account owns (RS_STEAM_OWNED, recorded there at a refresh), with the
#     ones set by hand beside them (options.env, or launchctl setenv). The Steam account (its saves and
#     profiles) is the one the copy recorded there too (RS_STEAM_ID: the account whose license has the Mac game),
#     so logging in to Steam with another account (e.g. one for Learn & Play) changes nothing here; RS_STEAM_ID
#     the same way picks another. Without Steam's loginusers.vdf (Steam uninstalled) the account
#     is the one whose saves are in $HOME_DIR/steam;
#   - libnetguard refuses every non-local connection and logs to $HOME_DIR/logs/netguard.log;
#   - the renderer: $HOME_DIR/renderer (metal or opengl; see below).
# Steam's game folder (and the Rosetta game) is never read or changed here.
set -u
HOME_DIR=${RS_NATIVE_HOME:-"$HOME/Library/Application Support/RS Re-ARMed"}
stage=$HOME_DIR/game
logs=$HOME_DIR/logs

fail() {
    # the text as an argument, not as script: it can have a drive's or a folder's name, quotes and all
    /usr/bin/osascript -e 'on run a' -e 'display alert "RS Re-ARMed" message (item 1 of a) as critical' -e 'end run' \
        -- "$1" >/dev/null 2>&1
    echo "launch: $1" >&2
    exit 1
}

# A game on another drive: the copy is there too and game/ is a link to it (gamefiles.py). That drive not
# connected, or the copy on it gone, rather than "not installed".
if [[ -L $stage && ! -e $stage ]]; then
    target=$(readlink "$stage")
    [[ $target == /* ]] || target=$HOME_DIR/$target
    drive=
    [[ $target == /Volumes/?* ]] && { drive=${target#/Volumes/}; drive=${drive%%/*}; }
    # mounted: a folder in /Volumes on a volume of its own (not one left there)
    if [[ -n $drive ]] && ! [[ -d /Volumes/$drive && $(stat -f %d "/Volumes/$drive") != "$(stat -f %d /Volumes)" ]]; then
        fail "The drive with the game files ($drive) isn't connected. Connect it and start RS Re-ARMed again."
    fi
    fail "The game files on the other drive are gone ($target is not there). Run the RS Re-ARMed Installer again for a new copy."
fi
# macOS's privacy answer for a folder or a drive: "not permitted", not a missing file. Files & Folders lists only
# the apps macOS has asked; one it never asked is added under Full Disk Access (the installer says the same).
ls "$stage/.rearmed" 2>&1 | grep -q "not permitted" &&
    fail "macOS is not letting RS Re-ARMed read the game files. In System Settings, open Privacy & Security, then Files & Folders, turn on Removable Volumes (or the folder) for RS Re-ARMed, and start it again. If RS Re-ARMed is not in that list, add it under Full Disk Access with the + button instead (it is in Applications in your home folder)."
[[ -x "$stage/Rocksmith2014.app/Contents/MacOS/Rocksmith2014" ]] ||
    fail "The native build is not installed. Run tools/play-native/install.sh in the RS Re-ARMed repository."
[[ -f "$HOME_DIR/libnetguard.dylib" ]] || fail "libnetguard.dylib is missing; refusing to start without it."
if [[ ! -f "$stage/.rearmed/manifest.json" ]]; then
    [[ -d "$stage/.rearmed" ]] &&
        fail "The copy of the game files is incomplete (a copy or refresh was stopped). Open the RS Re-ARMed Installer and click Refresh Game Files (or run tools/play-native/install.sh --refresh-game)."
    fail "RS Re-ARMed has no copy of the game files yet. Run the RS Re-ARMed Installer (or tools/play-native/install.sh) again."
fi
if pgrep -x Rocksmith2014 >/dev/null || pgrep -x Rocksmith2014_x64_plain >/dev/null; then
    fail "Rocksmith 2014 is already running."
fi
mkdir -p "$logs" "$HOME_DIR/steam"

# settings.env (docs/mac/INSTALL.md "Settings and switches"): the built-in mods switched off in the installer
# (Settings and switches...). Lines KEY=0 or KEY=1 of the keys below, whitespace ignored, # a comment; each is passed
# to the game unless the environment has another value (launchctl setenv wins), and what was used goes at the
# top of last-run.log. A value that wins is passed too: open starts the game with launchd's environment, so one
# this launcher was given some other way (open --env, a Terminal) would not reach it, though the log says it won.
# Learn & Play reads its own the same way (win-x86/app/lp_settings.c); the installer writes both, and
# tools/play-native/test_settings.py checks the three lists agree.
#
# options.env beside it holds every other switch the installer's sheet offers (options_keys below): toggles as
# KEY=0 or KEY=1, every other key as KEY=value with the ends' whitespace ignored so values may hold spaces.
# Same first-counts and environment-wins rules, "[options] ..." log lines, and the same three-way agreement.
settings_keys=(RS_MODS_BYPASS RS_MODS_FIXES RS_MODS_INTRO RS_MODS_AUTOSAVE RS_MODS_OVERLAY RS_MODS_MULTIPLAYER
    RS_MODS_GUITARCADE_SKIP RS_MODS_MENU_RETRY RS_MODS_ARRANGEMENTS RS_MODS_SOUND_LOCK RS_MODS_TONE_BANKS
    RS_MODS_LONG_PLAY RS_MODS_FRAME_RATE RS_REARMED)
settings_env() {  # FILE -> settings_args (--env K=V for open, the value used) and settings_log; K set here
    settings_args=() settings_log=()
    local line k v seen=" "
    [[ -f $1 ]] || return 0
    while IFS= read -r line || [[ -n $line ]]; do
        line=${line//[[:space:]]/}
        [[ -z $line || $line == \#* ]] && continue
        k=${line%%=*} v=${line#*=}
        if [[ $line != *=* || " ${settings_keys[*]} " != *" $k "* || ! $v =~ ^[01]$ ]]; then
            settings_log+=("[settings] ignored: $line")
        elif [[ $seen == *" $k "* ]]; then
            settings_log+=("[settings] ignored: $line (repeated)")
        elif [[ -n ${!k:-} && ${!k} != "$v" ]]; then
            seen+="$k "
            settings_args+=(--env "$k=${!k}")
            settings_log+=("[settings] $k=$v not used: the environment has $k=${!k}")
        else
            seen+="$k "
            printf -v "$k" %s "$v"
            settings_args+=(--env "$k=$v")
            settings_log+=("[settings] $k=$v")
        fi
    done < "$1"
}
options_keys=(RS_AUDIO_FRAMES RS_LATENCY_BUFFER RS_AUDIO_RT RS_AUDIO_INPUT_TRIM RS_WWISE_BLOCK RS_AUDIO_INPUT_LEAN
    RS_AUDIO_ONE_CALLBACK RS_AUDIO_GUITAR_START RS_AUDIO_GUITAR_LIMITERS RS_AUDIO_GUITAR_GATE RS_AUDIO_LAST_LIMITER RS_AUDIO_INPUT
    RS_AUDIO_INPUT_CHANNEL RS_AUDIO_INPUT_GAIN_DB RS_AUDIO_INPUT_FILE RS_AUDIO_INPUT_LEVEL
    RS_AUDIO_CHANNEL_ENTRIES RS_AUDIO_SET_RATE RS_AUDIO_RS_NAMES RS_AUDIO_STABLE_UIDS
    RS_AUDIO_INPUTS_FIRST RS_FPS RS_WINDOW_ANY_SHAPE RS_GL_MTENGINE RS_METAL_RETINA
    RS_METAL_SCALE RS_METAL_UPSCALE RS_METAL_COLORS RS_METAL_ANISO RS_METAL_MSAA
    RS_METAL_SHARPEN RS_METAL_DRAWABLES RS_METAL_HUD RS_FULLSCREEN
    RS_D3D9_DISPLAY RS_STEAM_DLC RS_STEAM_OWNED RS_STEAM_LANGUAGE RS_STEAM_ID
    RS_STEAM_PERSONA RS_MODS_PLAYERS RS_MODS_PLAYERS_VIEW RS_MODS_BUDGET_MS RS_MODS_LOG RS_LOAD_MODS RS_MODS_OFF RS_FEED
    RS_AUDIO_LOG RS_STEAM_LOG RS_FILE_LOG RS_MODS_TIME)
options_toggles=" RS_AUDIO_RT RS_AUDIO_INPUT_TRIM RS_AUDIO_INPUT_LEAN RS_AUDIO_GUITAR_START RS_AUDIO_GUITAR_LIMITERS RS_AUDIO_GUITAR_GATE RS_AUDIO_LAST_LIMITER RS_AUDIO_INPUT RS_AUDIO_INPUT_LEVEL RS_AUDIO_SET_RATE RS_AUDIO_RS_NAMES RS_AUDIO_STABLE_UIDS RS_AUDIO_INPUTS_FIRST RS_WINDOW_ANY_SHAPE RS_GL_MTENGINE RS_METAL_RETINA RS_METAL_UPSCALE RS_METAL_HUD RS_LOAD_MODS RS_FEED RS_MODS_LOG RS_AUDIO_LOG RS_STEAM_LOG RS_FILE_LOG RS_MODS_TIME "
options_env() {  # FILE -> options_args (--env K=V, the value used) and options_log; K set here
    options_args=() options_log=()
    local line k v seen=" "
    [[ -f $1 ]] || return 0
    while IFS= read -r line || [[ -n $line ]]; do
        line=${line%$'\r'}
        line=${line#"${line%%[![:space:]]*}"}  # trim the ends only: values may hold spaces
        line=${line%"${line##*[![:space:]]}"}
        [[ -z $line || $line == \#* ]] && continue
        k=${line%%=*} v=${line#*=}
        k=${k#"${k%%[![:space:]]*}"}; k=${k%"${k##*[![:space:]]}"}
        v=${v#"${v%%[![:space:]]*}"}; v=${v%"${v##*[![:space:]]}"}
        local known=0 key
        for key in "${options_keys[@]}"; do [[ $key == "$k" ]] && { known=1; break; }; done
        if [[ $line != *=* || $known == 0 || -z $v ]]; then
            options_log+=("[options] ignored: $line")
        elif [[ " $options_toggles " == *" $k "* && $v != 0 && $v != 1 ]]; then
            options_log+=("[options] ignored: $line")
        elif [[ $seen == *" $k "* ]]; then
            options_log+=("[options] ignored: $line (repeated)")
        elif [[ -n ${!k:-} && ${!k} != "$v" ]]; then
            seen+=" $k "
            options_args+=(--env "$k=${!k}")
            options_log+=("[options] $k=$v not used: the environment has $k=${!k}")
        else
            seen+=" $k "
            printf -v "$k" %s "$v"
            options_args+=(--env "$k=$v")
            options_log+=("[options] $k=$v")
        fi
    done < "$1"
}
settings_env "$HOME_DIR/settings.env"
options_env "$HOME_DIR/options.env"

# The title logo: static.psarc is a link to one of the two copies.
if [[ -f "$stage/static.psarc.rearmed" && "${RS_REARMED:-1}" != 0 ]]; then
    ln -sfn static.psarc.rearmed "$stage/static.psarc"
else
    ln -sfn static.psarc.original "$stage/static.psarc"
fi
# Players (RS_MODS_PLAYERS: 4 when not set, 3, or 2 for the game's own): the menu overlay has a third and a fourth player
# only when it is made for them. When the setting has changed since it was made (the copy has a note of that), it is
# made again, some seconds' work. Where their files could not be made the game is started for its two.
players_overlay() {  # sets players_log, and RS_MODS_PLAYERS in options_args where it is to be 2
    players_log=()
    local want=0 have=0 line a kept=()
    [[ ${RS_MODS_PLAYERS:-4} == [34] ]] && want=1
    [[ -f "$stage/.rearmed/overlay-players" ]] && have=1
    if [[ $want != "$have" && -f "$HOME_DIR/cache_overlay.py" ]]; then
        while IFS= read -r line; do
            players_log+=("[menus] $line")
        done < <(RS_MODS_PLAYERS=${RS_MODS_PLAYERS:-4} python3 -I "$HOME_DIR/cache_overlay.py" players "$stage" 2>&1)
    fi
    [[ $want == 1 && ! -f "$stage/Update/game_split.psarc" ]] || return 0
    players_log+=("[menus] no files of players 3 and 4 in the copy: the game is for two players")
    for a in ${options_args[@]+"${options_args[@]}"}; do
        [[ $a == RS_MODS_PLAYERS=* ]] && unset "kept[$((${#kept[@]} - 1))]" || kept+=("$a")  # (its --env goes too)
    done
    options_args=(${kept[@]+"${kept[@]}"} --env RS_MODS_PLAYERS=2)
}
players_overlay
# [Audio] LatencyBuffer, the game's output buffer in steps of 256 frames (see README, FAQ): RS_LATENCY_BUFFER=N
# (1-16) when set, else the value in the copy, which the game's Audio settings save there, else the install's.
lb=${RS_LATENCY_BUFFER:-}
[[ $lb =~ ^([1-9]|1[0-6])$ ]] ||
    lb=$(awk '{ sub(/\r$/, "") } /^\[/ { sec = $0 }
              sec == "[Audio]" && sub(/^LatencyBuffer=/, "") { print; exit }' "$stage/Rocksmith.ini" 2>/dev/null)
[[ $lb =~ ^([1-9]|1[0-6])$ ]] || lb=
# What the game saved stays (a run showed the game writes all of its settings to this file): the copy's ini from
# Steam's folder is only the start. The keys below are forced either way: in a file that lacks the key or its
# section too, and with no file at all (Steam's folder has none until the game has run there once), where the
# game would start with its defaults, AutoLogin on. The game takes its defaults for every key a file lacks.
ini=$stage/Rocksmith.ini
[[ -f $ini ]] || ini=$stage/.rearmed/Rocksmith.ini
[[ -f $ini ]] || ini=/dev/null
awk -v lb="$lb" '{ sub(/\r$/, "") }
     /^\[/ { sec = $0 }
     sec == "[Net]" && /^AutoLogin=/ { next }
     sec == "[Renderer.MacOS]" && /^DisableBrowser=/ { next }
     sec == "[Audio]" && lb != "" && /^LatencyBuffer=/ { next }
     { print }
     $0 == "[Net]" { print "AutoLogin=0"; net = 1 }
     $0 == "[Renderer.MacOS]" { print "DisableBrowser=1"; ren = 1 }
     $0 == "[Audio]" && lb != "" { print "LatencyBuffer=" lb; aud = 1 }
     END { if (!net) print "[Net]\nAutoLogin=0"
           if (!ren) print "[Renderer.MacOS]\nDisableBrowser=1"
           if (!aud && lb != "") print "[Audio]\nLatencyBuffer=" lb }' "$ini" > "$stage/Rocksmith.ini.new" &&
    mv -f "$stage/Rocksmith.ini.new" "$stage/Rocksmith.ini"

# First launch: seed the offline cloud with a copy of the real Steam saves (every account that has
# Rocksmith saves), leaving out `crd`, so the shim's own seeding (which copies, then deletes crd)
# never runs. Later launches use the copy only; the real folder is never written.
# RS_NATIVE_SEED=0: no seeding (tests with a prepared steam/ folder).
for src in "$HOME/Library/Application Support/Steam/userdata"/*/221680/remote; do
    [[ -d $src && "${RS_NATIVE_SEED:-1}" != 0 ]] || continue
    acct=$(basename "$(dirname "$(dirname "$src")")")
    dst=$HOME_DIR/steam/$acct/221680/remote
    [[ -d $dst ]] && continue
    mkdir -p "$dst.tmp" && rsync -a --exclude crd "$src/" "$dst.tmp/" && mv "$dst.tmp" "$dst" &&
        echo "seeded $dst from $src (without crd)" >> "$logs/seed.log"
done

# Stored Ubisoft credentials never reach the game (the shim leaves them out too; this is a second guard).
find "$HOME_DIR/steam" -name crd -type f -delete 2>/dev/null

# Renderer (docs/mac/details/INSTALL.md "Renderer"): $HOME_DIR/renderer says metal (the default) or opengl. The
# game reads it itself (direct starts too) and falls back to OpenGL when Metal cannot start or ended
# abnormally twice in a row, so for metal nothing is passed (an RS_GL_BACKEND=metal would force Metal
# past that fallback). For opengl the launcher sets RS_GL_BACKEND=gl, which spares the game a
# restart. An RS_GL_BACKEND in the launcher's own environment wins.
renderer_env=()
if [[ -n ${RS_GL_BACKEND:-} ]]; then
    renderer_env=(--env RS_GL_BACKEND="$RS_GL_BACKEND")
else
    case $(tr -d '[:space:]' < "$HOME_DIR/renderer" 2>/dev/null | tr '[:upper:]' '[:lower:]') in
        opengl|gl) renderer_env=(--env RS_GL_BACKEND=gl) ;;
    esac
fi

# The Steam facts the copy recorded (the installed DLC, the first Rocksmith's DLC found owned, the language, the
# account), each unless set already (options.env, launchctl setenv). Those four only, as Learn & Play's
# lp_steam_env_apply: the file never chooses the Steam layer's mode, folder or library, or keeps the stored
# credentials (settings.env can't either). RS_STEAM_OWNED is the one a value set by hand doesn't replace: its
# AppIDs are added to the copy's, so a test can make one more DLC count beside the ones found.
steam_facts() {  # FILE -> steam_env (--env K=V) and steam_log; K set here, and options_args without the
                 # RS_STEAM_OWNED that steam_env now has
    steam_env=() steam_log=()
    local k v id ids a kept found=0 merged=0 by_hand=${RS_STEAM_OWNED:-}
    ids=(${by_hand//[^0-9]/ })  # the AppIDs set by hand: the numbers in it, however they are separated
    local hand=${#ids[@]}
    while IFS='=' read -r k v || [[ -n $k ]]; do
        v=${v%$'\r'}
        [[ $k =~ ^RS_STEAM_(DLC|OWNED|LANGUAGE|ID)$ && -n $v ]] || continue
        if [[ $k == RS_STEAM_OWNED && $by_hand == all ]]; then
            continue
        elif [[ $k == RS_STEAM_OWNED ]]; then
            hand=0 merged=1
            kept=(${v//[^0-9]/ })
            found=${#kept[@]}
            for id in ${ids[@]+"${ids[@]}"}; do
                [[ ",$v," != *",$id,"* ]] && { v+=,$id; hand=$((hand + 1)); }
            done
        elif [[ -n ${!k:-} ]]; then
            continue
        fi
        printf -v "$k" %s "$v"
        steam_env+=(--env "$k=$v")
    done < <(grep -v '^#' "$1" 2>/dev/null)
    if [[ $merged == 1 ]]; then
        kept=()
        for a in ${options_args[@]+"${options_args[@]}"}; do
            if [[ $a == RS_STEAM_OWNED=* ]]; then unset "kept[$((${#kept[@]} - 1))]"; else kept+=("$a"); fi
        done
        options_args=(${kept[@]+"${kept[@]}"})
    fi
    steam_log=("[steam] first Rocksmith DLC counted as owned: $((found + hand)) ($found found by the copy, $hand more set by hand)")
    [[ $by_hand != all ]] || steam_log=("[steam] first Rocksmith DLC counted as owned: all (set by hand)")
}
steam_facts "$stage/.rearmed/steam.env"
# The account: RS_STEAM_ID set, else the one the copy recorded (the account whose license has the Mac game,
# whoever is logged in to Steam now), else without Steam's list of accounts (Steam uninstalled) the account
# whose saves are here; else the shim takes the account Steam last logged in.
if [[ -z ${RS_STEAM_ID:-} && " ${steam_env[*]-} " != *" RS_STEAM_ID="* &&
      ! -f "$HOME/Library/Application Support/Steam/config/loginusers.vdf" ]]; then
    accounts=()
    for d in "$HOME_DIR/steam"/*/221680; do
        a=$(basename "$(dirname "$d")")
        [[ -d $d && $a =~ ^[0-9]+$ ]] && accounts+=("$a")
    done
    [[ ${#accounts[@]} == 1 ]] && steam_env+=(--env "RS_STEAM_ID=$((76561197960265728 + accounts[0]))")
fi

[[ -f "$logs/last-run.log" ]] && mv -f "$logs/last-run.log" "$logs/previous-run.log"
# The game's output is added after these lines (open --stdout appends).
{ [[ ${#settings_log[@]} == 0 ]] || printf '%s\n' "${settings_log[@]}";
  [[ ${#options_log[@]} == 0 ]] || printf '%s\n' "${options_log[@]}";
  [[ ${#players_log[@]} == 0 ]] || printf '%s\n' "${players_log[@]}";
  printf '%s\n' "${steam_log[@]}"; } > "$logs/last-run.log"
# Started through LaunchServices as an app of its own: exec'ing the game from this (LSUIElement)
# launcher leaves it without a window when the launcher itself was opened from the Finder. The
# environment comes from launchd plus --env, so nothing else of this shell's leaks in.
exec /usr/bin/open -n -a "$stage/Rocksmith2014.app" \
    --env RS_STEAM_MODE=stub --env RS_STEAM_DATA_DIR="$HOME_DIR/steam" \
    --env RS_NETGUARD_LOG="$logs/netguard.log" \
    --env DYLD_INSERT_LIBRARIES="$HOME_DIR/libnetguard.dylib" \
    --env RS_NATIVE_HOME="$HOME_DIR" ${renderer_env[@]+"${renderer_env[@]}"} \
    ${steam_env[@]+"${steam_env[@]}"} ${settings_args[@]+"${settings_args[@]}"} \
    ${options_args[@]+"${options_args[@]}"} \
    --stdout "$logs/last-run.log" --stderr "$logs/last-run.log"
