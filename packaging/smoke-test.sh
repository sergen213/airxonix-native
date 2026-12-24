#!/usr/bin/env bash
# Tries a finished AppImage or the portable archive. No window is opened, no sound is played, and settings and saves go to a temporary directory.
#
# Usage: packaging/smoke-test.sh [--engine podman|docker|bwrap] IMAGE.AppImage|PORTABLE.tar.xz
#
# Without --engine the image runs on this system. With it, it runs in a clean Ubuntu 24.04 that has none of the bundled
# libraries, only what a desktop provides; that needs the network. bwrap reuses the base image cached by
# build-in-container.sh.
#
# Checks: content gate over the unpacked package, all libraries resolve, --version, --help, --runtime-info, the errors of an
# import without usable media, the launcher or editor on Qt's offscreen platform, the programs that the editor starts, and the
# bundled innoextract. With AXY_MEDIA=<your installer, archive or disc image> an import, a repair and a full verification with the
# bundled tools. With that or AIRXONIX_GAME_DIR=<your installed AirXonix> (which is then imported, and also played where it is)
# program.exe and AirXonix.exe are deleted from the import, and a level is played for 3000 steps. What has no input is reported as SKIPPED.
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
case ${1-} in -h | --help) sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0"; exit 0 ;; esac
engine=none
if [[ ${1-} == --engine ]]; then engine=${2:?}; shift 2; fi
image=$(realpath "${1:?IMAGE.AppImage or PORTABLE.tar.xz}")
[[ -x $image || $image == *.tar.xz ]] || { echo "smoke-test: $image is not executable" >&2; exit 1; }
game=''
[[ -z ${AIRXONIX_GAME_DIR-} ]] || game=$(realpath "$AIRXONIX_GAME_DIR")
media=''
[[ -z ${AXY_MEDIA-} ]] || media=$(realpath "$AXY_MEDIA")
[[ -z $media || -f $media ]] || { echo "smoke-test: AXY_MEDIA must be a file" >&2; exit 1; }
file=${image##*/} # the portable folder is named after its archive
name=${media##*/} # the extension matters for CUE sheets and disc images

python3 -B "$root/packaging/content_gate.py" "$image"

desktop='
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends libstdc++6 libgl1 libegl1 libopengl0 libx11-6 libx11-xcb1 libxcb1 \
    libwayland-client0 libwayland-cursor0 libwayland-egl1 libfontconfig1 libfreetype6 libdbus-1-3 fonts-dejavu-core xz-utils \
    >/dev/null 2>&1
unset LD_PRELOAD
'
# $1 image, $2 empty scratch directory, $3 installed game or nothing, $4 game media or nothing
# shellcheck disable=SC2016
checks='
set -eu
image=$1 work=$2 game=$3 media=$4
fail() { echo "FAIL $1"; if [ -f "$work/output" ]; then tail -n 20 "$work/output"; fi; exit 1; }
expect() { # exit-status "text in the output" program arguments...
    wanted=$1 text=$2 status=0; shift 2
    timeout --kill-after 10 120 "$@" >"$work/output" 2>&1 </dev/null || status=$?
    [ "$status" = "$wanted" ] || fail "exit status $status instead of $wanted: $*"
    grep -qF -- "$text" "$work/output" || fail "no \"$text\" in the output of: $*"
}
stays_up() { # program: still running after eight seconds, or left without an error; ends when asked to
    status=0
    timeout --kill-after 10 8 "$@" >"$work/output" 2>&1 </dev/null || status=$?
    [ "$status" != 137 ] || fail "does not react to SIGTERM: $*"
    [ "$status" = 0 ] || [ "$status" = 124 ] || fail "exit status $status: $*"
}
unset DISPLAY WAYLAND_DISPLAY XDG_CONFIG_HOME XDG_DATA_HOME XDG_STATE_HOME XDG_CACHE_HOME || true
export HOME="$work/home" TMPDIR="$work" LANG=C.UTF-8
export QT_QPA_PLATFORM=offscreen SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy
mkdir -p "$HOME" && cd "$work"
ldd --version | head -n 1
case $image in
*.tar.xz) # unpacked into a folder with a space in its name, as people do
    mkdir "$work/my games" && tar -xJf "$image" -C "$work/my games"
    app=$(echo "$work/my games"/*) native=$app/airxonix editor=$app/airxonix-editor
    run_native=$native run_editor=$editor ;;
*)
    "$image" --appimage-extract >/dev/null
    app=$work/squashfs-root native=$app/AppRun editor=$app/AppRun
    run_native=$image run_editor=$image ;;
esac
for file in "$app"/usr/bin/airxonix-* "$app"/usr/lib/qt6/plugins/*/*.so; do
    if ldd "$file" 2>&1 | grep "not found"; then fail "$file"; fi
done
echo "ok       all libraries resolve"
export APPIMAGE_EXTRACT_AND_RUN=1
if [ -x "$app/usr/bin/airxonix-launcher" ]; then
    expect 0 "airxonix-native" "$run_native" --version
    cat "$work/output"
    echo "ok       --version from the packed file"
    expect 0 "--import-media" "$native" --help
    echo "ok       --help"
    expect 0 "" "$native" --runtime-info
    [ -s "$work/output" ] || fail "--runtime-info prints nothing"
    cat "$work/output"
    echo "ok       --runtime-info"
    expect 3 "does not exist" "$native" --import-media "$work/no such file"
    echo "just some text" >"$work/notes.txt"
    expect 4 "notes.txt" "$native" --import-media "$work/notes.txt"
    echo "ok       import refuses a missing file and a file that is no game media"
    mkdir "$work/other" && echo x >"$work/other/AxySnake.exe"
    expect 9 "AxySnake" "$native" --import-dir "$work/other"
    echo "ok       import tells the sibling game apart"
    "$app/usr/bin/innoextract" --version | head -n 1
    if [ -n "$media" ]; then
        status=0
        "$native" --import-media "$media" >"$work/output" 2>&1 || status=$?
        if [ "$status" = 10 ]; then # several editions: take the first one it names
            edition=$(grep -oE "airxonix-[0-9.]+-[a-z-]+" "$work/output" | head -n 1)
            expect 0 "$edition" "$native" --import-media "$media" --edition "$edition"
        else
            [ "$status" = 0 ] || fail "exit status $status: import of $media"
        fi
        installed=$(ls -d "$HOME"/.local/share/airxonix-native/installations/*)
        rm "$installed/program.exe"
        expect 7 "program.exe: missing" "$native" --verify-installation
        expect 0 "1 file(s) restored" "$native" --repair-installation "$media"
        expect 0 "0 problem(s)" "$native" --verify-installation
        echo "ok       import, repair and verification of ${installed##*/}"
    else
        echo "SKIPPED  import of real media: AXY_MEDIA is not set"
    fi
    stays_up "$native"
    echo "ok       the launcher starts (offscreen)"
fi
if [ -x "$app/usr/bin/airxonix-editor" ]; then
    expect 0 "airxonix-editor" "$run_editor" --version
    cat "$work/output"
    echo "ok       --version of the editor"
    stays_up "$editor"
    echo "ok       the editor starts (offscreen)"
    for helper in trace render native; do expect 0 "airxonix-$helper" "$app/usr/bin/airxonix-$helper" --help; done
    expect 1 "airxonix-trace" "$app/usr/bin/airxonix-trace" --game "$work/no game" --save "$work/trace"
    # The graphics page talks to this program line by line. No graphics card is needed to refuse a file that is not there.
    echo "{\"id\":7,\"frame\":\"$work/none.frame\",\"height\":240,\"picture\":\"$work/none\"}" >"$work/request"
    "$app/usr/bin/airxonix-render" <"$work/request" >"$work/output" 2>&1 || fail "airxonix-render left with an error"
    grep -q "\"id\":7" "$work/output" && grep -q "\"ok\":false" "$work/output" || fail "airxonix-render did not answer"
    echo "ok       the programs that the editor starts answer"
fi
play() { expect 0 "levels_started 1" "$app/usr/bin/airxonix-native" --game-dir "$1" --save-dir "$work/save" --headless --autopilot 0 --steps 3000; }
if [ -n "$game" ]; then
    play "$game"
    echo "ok       3000 steps of the game where it is"
fi
installed=$(ls -d "$HOME"/.local/share/airxonix-native/installations/* 2>/dev/null || true)
if [ -z "$installed" ] && [ -n "$game" ]; then
    expect 0 "" "$app/usr/bin/airxonix-native" --import-dir "$game"
    installed=$(ls -d "$HOME"/.local/share/airxonix-native/installations/*)
fi
if [ -n "$installed" ]; then
    find "$installed" -iname "*.exe" -exec rm {} +
    if find "$installed" -iname "*.exe" | grep .; then fail "a Windows program is left"; fi
    expect 0 "program.exe: missing (not needed to play)" "$app/usr/bin/airxonix-native" --validate-assets --game-dir "$installed"
    play "$installed"
    grep "^levels_started" "$work/output"
    echo "ok       3000 steps of the import without program.exe and AirXonix.exe"
else
    echo "SKIPPED  the game: neither AIRXONIX_GAME_DIR nor AXY_MEDIA can be used with this package"
fi
'
scratch=''
trap '[[ -z $scratch ]] || rm -rf "$scratch"' EXIT
case $engine in
none)
    scratch=$(mktemp -d "${TMPDIR:-/tmp}/axy-smoke.XXXXXX")
    sh -c "$checks" smoke "$image" "$scratch" "$game" "$media" ;;
podman | docker)
    "$engine" run --rm --security-opt label=disable -v "$image:/$file:ro" ${game:+-v "$game:/game:ro"} \
        ${media:+-v "$(dirname "$media"):/media:ro"} ubuntu:24.04 \
        sh -c "$desktop mkdir /work; $checks" smoke "/$file" /work "${game:+/game}" "${media:+/media/$name}" ;;
bwrap)
    base=${AXY_TOOLS_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/airxonix-native-packaging}/ubuntu-base-24.04.5-base-amd64.tar.gz
    preload=$root/build/container/noble/usr/lib/nochown.so
    [[ -f $base && -f $preload ]] || { echo "smoke-test: run build-in-container.sh --engine bwrap first" >&2; exit 1; }
    scratch=$(mktemp -d "$root/build/container/smoke.XXXXXX")
    tar -xzf "$base" -C "$scratch" --no-same-owner
    cp "$preload" "$scratch/usr/lib/nochown.so"
    echo 'APT::Sandbox::User "root";' >"$scratch/etc/apt/apt.conf.d/99single-user"
    install -m755 "$image" "$scratch/$file"
    mkdir -p "$scratch/work" "$scratch/game" "$scratch/media"
    bwrap --unshare-user --unshare-pid --uid 0 --gid 0 --bind "$scratch" / ${game:+--ro-bind "$game" /game} \
        ${media:+--ro-bind "$(dirname "$media")" /media} --proc /proc \
        --dev /dev --tmpfs /tmp --clearenv --setenv PATH /usr/sbin:/usr/bin:/sbin:/bin --setenv LD_PRELOAD /usr/lib/nochown.so \
        --ro-bind /etc/resolv.conf /etc/resolv.conf \
        sh -c "$desktop $checks" smoke "/$file" /work "${game:+/game}" "${media:+/media/$name}" ;;
*) echo "smoke-test: unknown engine $engine" >&2; exit 2 ;;
esac
echo "smoke test passed: $(basename "$image")"
