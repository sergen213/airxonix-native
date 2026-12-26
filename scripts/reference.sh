#!/usr/bin/env bash
# Runs the original program.exe under Wine, unseen and silent, and records its state after every picture.
#
#   scripts/reference.sh <folder with program.exe> <output folder> <schedule> [gameinf.bin]
#
# The schedule is described in tools/re/reference_log.c. A gameinf.bin with saved games gives access to every level.
# Everything happens in the output folder (a copy of the game, which is removed afterwards) and in a Wine prefix of this
# project (AIRXONIX_WINEPREFIX, default .local/reference/wine). The private desktop needs the graphics card for a moment, so the
# run takes its turn through scripts/gpu.sh; the original itself draws with Mesa on the processor.
# Result: steps.bin, log.txt and pictures in the output folder; compare with airxonix-reference-replay.
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
if [[ ${1:-} != --inside ]]; then
    (($# >= 3)) || { sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0" >&2; exit 2; }
    game=$(realpath "$1") out=$(realpath -m "$2") schedule=$(realpath "$3") profile=${4:+$(realpath "$4")}
    for tool in wine i686-w64-mingw32-gcc; do command -v $tool >/dev/null || { echo "reference: $tool is missing" >&2; exit 77; }; done
    AIRXONIX_WINEPREFIX=$(realpath -m "${AIRXONIX_WINEPREFIX:-$root/.local/reference/wine}")
    export AIRXONIX_WINEPREFIX
    mkdir -p "$out" "$AIRXONIX_WINEPREFIX"
    i686-w64-mingw32-gcc -O2 -o "$out/reference_log.exe" "$root/tools/re/reference_log.c" -luser32 -lgdi32
    status=0
    GPU_LIMIT=${GPU_LIMIT:-300} "$root/scripts/gpu.sh" "$root/scripts/headless.sh" --x11 --size 1280x960 -- "$0" --inside "$game" "$out" "$schedule" "$profile" || status=$?
    rm -rf "$out/game" "$out/reference_log.exe"
    tail -3 "$out/log.txt" 2>/dev/null || true
    exit $status
fi
shift
game=$1 out=$2 schedule=$3 profile=$4
export WINEPREFIX=$AIRXONIX_WINEPREFIX WINEARCH=win64 WINEDEBUG=${WINEDEBUG:-err+all,fixme-all}
export WINEDLLOVERRIDES="mscoree=;mshtml=;winemenubuilder.exe=;winepulse.drv=;winealsa.drv=;wineoss.drv="
export LIBGL_ALWAYS_SOFTWARE=1 __GLX_VENDOR_LIBRARY_NAME=mesa vblank_mode=0
export ALSA_CONFIG_PATH=/dev/null PULSE_SERVER=unix:/nonexistent PIPEWIRE_REMOTE=none
unset WAYLAND_DISPLAY
trap 'timeout 20 wineserver -k || true' EXIT
if [[ ! -e $WINEPREFIX/airxonix-ready ]]; then
    timeout 120 wine reg add 'HKCU\Software\Wine\Drivers' /v Audio /t REG_SZ /d "" /f
    timeout 60 wine reg add 'HKCU\Software\Wine\Direct3D' /v renderer /t REG_SZ /d gl /f
    touch "$WINEPREFIX/airxonix-ready"
fi >> "$out/wine.log" 2>&1
rm -rf "$out/game"
mkdir -p "$out/game"
cp "$game/program.exe" "$out/game/"
[[ ! -d $game/music ]] || cp -R "$game/music" "$out/game/"
chmod -R u+w "$out/game"
[[ -z $profile ]] || cp "$profile" "$out/game/gameinf.bin"
windows() { echo "Z:${1//\//\\}"; }
cd "$out"
wine explorer /desktop=reference,1024x768 "$(windows "$out")\\reference_log.exe" "$(windows "$out/game")" "$(windows "$out")\\" "$(windows "$schedule")" >> "$out/wine.log" 2>&1
grep -q 'done at step' "$out/log.txt"
