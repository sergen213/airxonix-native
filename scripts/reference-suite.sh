#!/usr/bin/env bash
# Records the schedules of tools/re/schedules with the original program under Wine and compares each with the original program in
# our own runtime, the development-only reference (AXY_BUILD_REFERENCE). airxonix-lockstep compares that with the native game.
#
#   scripts/reference-suite.sh <folder with program.exe, Milka English> <build folder> [name...]
#
# Results: .local/reference/<name>/ (steps.bin, log.txt, pictures of both, compare.txt). An existing recording is used again; delete
# its folder to record anew. Needs Wine, a 32-bit mingw compiler and KWin, see scripts/reference.sh. About ten minutes for all.
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
(($# >= 2)) || { sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0" >&2; exit 2; }
game=$(realpath "$1") build=$(realpath "$2")
shift 2
replay=$(find "$build" -name airxonix-reference-replay -type f -perm -u+x | head -1)
[[ -n $replay ]] || { echo "reference: airxonix-reference-replay is not built in $build" >&2; exit 1; }
if ((!$#)); then
    set -- "$root"/tools/re/schedules/*.txt
    set -- "${@##*/}"
    set -- "${@%.txt}"
fi
failed=0
export GPU_LIMIT=${GPU_LIMIT:-900}   # the full level gets slow near its end, six minutes in all
for name in "$@"; do
    schedule=$root/tools/re/schedules/$name.txt out=$root/.local/reference/$name
    mkdir -p "$out"
    profile=()
    if saved=$(sed -n 's/^# saved game: //p' "$schedule") && [[ -n $saved ]]; then
        python3 "$root/tools/re/make_saved_game.py" "$out/gameinf.bin" $saved
        profile=("$out/gameinf.bin")
    fi
    if ! grep -qs 'done at step' "$out/log.txt"; then
        "$root/scripts/reference.sh" "$game" "$out" "$schedule" "${profile[@]}" > "$out/run.txt" 2>&1 || { echo "$name: the recording failed, see $out/run.txt"; failed=1; continue; }
    fi
    rm -rf "$out/save"
    options=(--pictures "$out")
    ((${#profile[@]})) && options+=(--profile "${profile[0]}")
    grep -q '^clock' "$schedule" || options+=(--from-round)
    if "$replay" "$game" "$out/save" "$schedule" "$out/steps.bin" "${options[@]}" > "$out/compare.txt" 2>&1; then
        echo "$name: equal, $(sed -n 's/.*\(compared [0-9]* of [0-9]*\).*/\1/p' "$out/compare.txt") steps"
    else
        echo "$name: DIFFERENT, see $out/compare.txt"; failed=1
    fi
    rm -rf "$out/save"
done
exit $failed
