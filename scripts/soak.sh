#!/bin/bash
# Long and repeated runs of the finished program with your own copy of the game. Results are "key value" lines and tables of
# memory, threads and open files over time.
#
#   scripts/soak.sh [options] <part>...
#     window [SECONDS]     real time in a window, Enhanced High or --preset, 60 pictures per second, all modes in turn     (default 600)
#     modes [HOURS]        hours of game time in every mode without pictures at full speed; equal in a 2nd run? (default 2)
#     starts [N]           starts and exits, half of them ended by a signal                                    (default 50)
#     renderers            one start each with Vulkan, OpenGL, Classic and Enhanced
#     loads [N]            levels loaded one after the other                                                   (default 100)
#     changes              picture, window mode, size and focus change while the program plays
#     files                missing, damaged and read-only configuration, saves and cache
#     latency [SAMPLES]    from a key event to the step and to the picture                                     (default 200)
#     refresh              one recording at 30, 60, 144, 240 and unlimited pictures per second
#   --build DIR   finished build (default build/linux-release)     --game DIR   default AIRXONIX_GAME_DIR
#   --out DIR     where the results go (default .local/soak)       --preset NAME  picture of "window"
#
# Everything with a picture runs in a private desktop (headless.sh), one at a time (gpu.sh). A machine that shares its graphics
# card between projects can put a queue of its own in front: AIRXONIX_GPU_QUEUE="flock /run/user/1000/gpu-turn".
# Exit status: 0 nothing failed, 1 something did, 77 no game.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
self=$root/scripts/soak.sh
build=$root/build/linux-release game=${AIRXONIX_GAME_DIR:-} out=$root/.local/soak preset=enhanced-high
while [ $# -gt 0 ]; do
    case $1 in
        --build) build=$(realpath "${2:?}"); shift 2 ;;
        --game) game=$(realpath "${2:?}"); shift 2 ;;
        --out) mkdir -p "${2:?}"; out=$(realpath "$2"); shift 2 ;;
        --preset) preset=${2:?}; shift 2 ;;
        -h | --help) sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0"; exit 0 ;;
        *) break ;;
    esac
done
[ $# -gt 0 ] || { "$self" --help; exit 2; }
[ -n "$game" ] || { echo "SKIPPED: no game (--game or AIRXONIX_GAME_DIR)"; exit 77; }
mkdir -p "$out"
export AIRXONIX_GAME_DIR=$game SDL_AUDIO_DRIVER=dummy
program=$build/src/app/airxonix-native check=$build/tests/stability/airxonix-display-check
[ -x "$program" ] || { echo "$program is missing; run scripts/build.sh first" >&2; exit 2; }
work=$(mktemp -d "${TMPDIR:-/tmp}/airxonix-soak-XXXXXX")
trap 'chmod -R u+rwx "$work" 2>/dev/null; rm -rf "$work"' EXIT
failed=0
report() { echo "$1  $2${3:+: $3}"; [ "$1" != FAIL ] || failed=1; }

with_picture() { ${AIRXONIX_GPU_QUEUE:-} "$root/scripts/gpu.sh" "$root/scripts/headless.sh" --size 1280x800 -- "$@"; }
# Seconds, resident KiB, private KiB, threads, open files, video memory MiB of a process, until it ends.
sample() {
    local pid=$1 file=$2 every=$3 begin=$SECONDS video
    echo "seconds resident_kib private_kib threads files video_mib" > "$file"
    while kill -0 "$pid" 2>/dev/null; do
        video=-
        [ "${4:-}" != video ] || video=$(nvidia-smi pmon -c 1 -s m 2>/dev/null | awk -v p="$pid" '$2 == p { print $4 }')
        [ ! -r "/proc/$pid/smaps_rollup" ] ||
            echo "$((SECONDS - begin)) $(awk '/^VmRSS/{r=$2} /^Threads/{t=$2} END{print r}' "/proc/$pid/status") $(awk '/^Private/{s+=$2} END{print s}' "/proc/$pid/smaps_rollup") $(awk '/^Threads/{print $2}' "/proc/$pid/status") $(ls "/proc/$pid/fd" | wc -l) ${video:--}" >> "$file"
        sleep "$every"
    done 2>/dev/null
}
# The second tenth of the run against the last, averaged. grew() is true when memory, threads or files went up for good:
# more than a tenth and 32 MiB of private memory, more than 4 threads or files.
growth() {
    awk 'NR > 1 && NF == 6 { n++; for (i = 1; i <= 6; i++) v[n, i] = $i }
         END { a = int(n / 10) + 1; w = a; if (n < 4) { print "too few samples"; exit }
               split("seconds resident_kib private_kib threads files video_mib", name, " ")
               for (i = 2; i <= 6; i++) { b = e = 0; for (k = 0; k < w; k++) { b += v[a + k + 1, i]; e += v[n - k, i] }
                   printf "%s %.0f -> %.0f  ", name[i], b / w, e / w }
               printf "(%d samples, %d s)\n", n, v[n, 1] }' "$1"
}
grew() { growth "$1" | awk '{ for (i = 1; i < NF; i++) if ($(i + 1) == "->") { d = $(i + 2) - $i
                                if ($(i - 1) == "private_kib" && d > 32768 && d > $i / 10 || $(i - 1) ~ /threads|files/ && d > 4) exit 0 } exit 1 }'; }
run_app() { local name=$1; shift; "$program" --game-dir "$game" --config-dir "$work/$name/config" --data-dir "$work/$name/data" --skip-launcher "$@"; }

part_window() {
    local seconds=${1:-600}
    GPU_LIMIT=$((seconds + 60)) with_picture "$self" --build "$build" --out "$out" --preset "$preset" --inside window "$seconds" || report FAIL window "see $out/window-$preset.log"
}
inside_window() {
    run_app window --windowed --resolution 1280x720 --preset "$preset" --vsync off --fps-limit 60 --autopilot all --steps $(($1 * 125)) > "$out/window-$preset.log" 2>&1 &
    local pid=$! status
    sample "$pid" "$out/window-$preset.txt" 10 video
    wait "$pid"; status=$?
    if [ $status != 0 ] || grep -qi 'error\|crash' "$out/window-$preset.log"; then report FAIL window "exit $status, $out/window-$preset.log"
    elif grew "$out/window-$preset.txt"; then report FAIL window "grows: $(growth "$out/window-$preset.txt")"
    else report PASS window "$(growth "$out/window-$preset.txt")"; fi
}
part_modes() { # one after the other; the second, shorter run must give the hashes the first one began with
    local steps mode round count verdict
    steps=$(awk -v h="${1:-2}" 'BEGIN { print int(h * 3600 * 125) }')
    for mode in 0 1 2 3 4; do
        for round in a b; do
            count=$steps; [ $round = a ] || count=$((steps / 8))
            run_app "modes$mode$round" --headless --autopilot "$mode" --steps "$count" > "$out/mode$mode$round.log" 2>&1 &
            local pid=$!
            sample "$pid" "$out/mode$mode$round.txt" 5
            wait "$pid"; echo "exit $?" >> "$out/mode$mode$round.log"
        done
        local a=$out/mode${mode}a.log b=$out/mode${mode}b.log
        grep -a '^hash@' "$a" > "$work/a"; grep -a '^hash@' "$b" > "$work/b"
        if [ "$(tail -1 "$a")" = "exit 0" ] && [ "$(tail -1 "$b")" = "exit 0" ] && grep -aq "^steps $steps$" "$a" && [ -s "$work/b" ] && cmp -s <(head -n "$(wc -l < "$work/b")" "$work/a") "$work/b"; then
            verdict=PASS
            ! grew "$out/mode${mode}a.txt" || verdict=FAIL
            report $verdict "mode $mode" "$steps steps, $(wc -l < "$work/b") hashes equal in a second run, $(awk '/^levels_cleared/{print $2}' "$a") levels cleared, $(growth "$out/mode${mode}a.txt")"
        else report FAIL "mode $mode" "$a"; fi
    done
}
sessions_left() { find "${TMPDIR:-/tmp}" -maxdepth 1 -name 'airxonix-session-*' 2>/dev/null | wc -l; }
part_starts() { GPU_LIMIT=$((${1:-50} * 12)) with_picture "$self" --build "$build" --out "$out" --inside starts "${1:-50}" || report FAIL starts; }
inside_starts() {
    local n bad=0 begin=$SECONDS before
    before=$(sessions_left)
    for ((n = 1; n <= $1; ++n)); do
        if ((n % 2)); then run_app starts --windowed --resolution 800x600 --autopilot 0 --steps 200 > "$work/start.log" 2>&1
        else run_app starts --windowed --resolution 800x600 > "$work/start.log" 2>&1 & local pid=$!; sleep "$((1 + n % 3)).$((n % 10))"; kill -TERM $pid; wait $pid; fi
        local status=$?
        [ $status = 0 ] && ! grep -qi 'error' "$work/start.log" || { bad=$((bad + 1)); { echo "start $n: exit $status"; cat "$work/start.log"; } >> "$out/starts.log"; }
    done
    local left=$(($(sessions_left) - before))
    [ $bad = 0 ] && [ $left -le 0 ] && report PASS starts "$1 starts and exits in $((SECONDS - begin)) s, no directory left behind" || report FAIL starts "$bad of $1 failed, $left directories left, $out/starts.log"
}
part_renderers() { with_picture "$self" --build "$build" --out "$out" --inside renderers || report FAIL renderers; }
inside_renderers() {
    local renderer picture
    for renderer in vulkan opengl; do for picture in classic enhanced; do
        run_app renderers --windowed --resolution 1280x720 --renderer $renderer --$picture --autopilot 0 --steps 1200 > "$out/$renderer-$picture.log" 2>&1
        local status=$?
        grep -v ' error ' "$out/$renderer-$picture.log" | grep -qi "$renderer" && [ $status = 0 ] && report PASS "$renderer $picture" || report FAIL "$renderer $picture" "exit $status, $out/$renderer-$picture.log"
    done; done
}
part_loads() {
    GPU_LIMIT=420 with_picture "$check" loads "${1:-100}" > "$out/loads.txt" 2>&1 && report PASS loads "$(grep -v '^\[' "$out/loads.txt" | grep '^sample' | sed -n '2p;$p' | paste -sd'|')" || report FAIL loads "$out/loads.txt"
}
part_changes() {
    local steps=7000
    GPU_LIMIT=150 with_picture "$check" changes $steps "$check" > "$out/changes.txt" 2>&1; local status=$?
    run_app undisturbed --headless --autopilot 0 --steps $steps --resolution 1280x720 > "$out/undisturbed.txt" 2>&1
    if [ $status = 0 ] && grep -q '^hash@' "$out/changes.txt" && cmp -s <(grep '^hash@' "$out/changes.txt") <(grep '^hash@' "$out/undisturbed.txt"); then
        report PASS changes "$(grep '^picture_\|^window_\|^resizes\|^focus_' "$out/changes.txt" | paste -sd,), same state hashes as an undisturbed run"
    else report FAIL changes "exit $status, $out/changes.txt"; fi
}
part_latency() {
    local mode fps status=0
    for mode in smooth low-latency classic; do for fps in 60 144 240; do
        with_picture "$check" latency $mode $fps "${1:-200}" > "$out/latency-$mode-$fps.txt" 2>&1 || { status=1; report FAIL "latency $mode $fps" "$out/latency-$mode-$fps.txt"; }
    done; done
    [ $status != 0 ] || report PASS latency "$out/latency-*.txt"
    grep -H '^fps \|^event_to_step\|^event_to_picture' "$out"/latency-*.txt | sed 's|.*/latency-||; s|\.txt:| |'
}
part_refresh() {
    local fps
    run_app record --headless --autopilot 4 --steps 5000 --resolution 1280x720 --record-replay "$work/run.axyreplay" > "$out/record.log" 2>&1 || { report FAIL refresh "no recording"; return; }
    for fps in 30 60 144 240 0; do with_picture "$check" replay "$work/run.axyreplay" $fps > "$out/refresh-$fps.txt" 2>&1 || report FAIL "refresh $fps" "$out/refresh-$fps.txt"; done
    if [ "$(grep -h '^final_hash' "$out"/refresh-*.txt | sort -u | wc -l)" = 1 ] && [ "$(cat "$out"/refresh-*.txt | grep -c '^diverged_at -1')" = 5 ]; then
        report PASS refresh "$(grep -h '^final_hash' "$out/refresh-60.txt"), pictures per second: $(for fps in 30 60 144 240 0; do awk '/^fps /{printf "%s ", $2}' "$out/refresh-$fps.txt"; done)"
    else report FAIL refresh "$out/refresh-*.txt"; fi
}

# Each case must end with a message or a default: a normal exit status in time, and no crash.
part_files() { with_picture "$self" --build "$build" --out "$out" --inside files || report FAIL files; }
garbage() { awk -v n="$1" 'BEGIN { srand(7); for (i = 0; i < n; i++) printf "%c", 33 + int(rand() * 94) }'; }
ones() { head -c "$1" /dev/zero | tr '\0' '\377'; }
expect() { # name, "runs" or "message", command...
    local name=$1 wanted=$2 log=$out/files/$1.log status
    shift 2
    timeout 30 "$@" > "$log" 2>&1; status=$?
    chmod -R u+rwx "$work" 2>/dev/null
    if [ $status -ge 124 ]; then report FAIL "files $name" "exit $status, $log"; return; fi
    case $wanted in
        runs) grep -aq '^steps 1500$' "$log" && grep -aq '^levels_started 1$' "$log" && [ $status = 0 ] && report PASS "files $name" "level 1 starts; $(tr -d '\0' < "$log" | grep -a '] warn\|options file was\|cannot be written' | sed "s|^[^]]*] *||; s|$work|<dir>|g" | head -1 | cut -c1-140)" || report FAIL "files $name" "exit $status, $log" ;;
        message) [ $status != 0 ] && [ -s "$log" ] && report PASS "files $name" "$(tail -1 "$log" | sed "s|$work|<dir>|g" | cut -c1-120)" || report FAIL "files $name" "no message, exit $status, $log" ;;
    esac
}
inside_files() {
    mkdir -p "$out/files"
    local n=0 c d s
    fresh() { n=$((n + 1)); c=$work/f$n/config d=$work/f$n/data s=$work/f$n/saves; mkdir -p "$c" "$d" "$s"; }
    app() { expect "$1" "$2" "$program" --game-dir "$game" --config-dir "$c" --data-dir "$d" --headless --autopilot 0 --steps 1500 "${@:3}"; }
    # configuration
    fresh; rm -rf "$c" "$d"; app config-missing runs
    fresh; : > "$c/config.ini"; app config-empty runs
    fresh; garbage 5000 > "$c/config.ini"; app config-garbage runs
    fresh; head -c 5000 /dev/zero > "$c/config.ini"; app config-zeros runs
    fresh; printf '[display]\nrenderer = moon\nfps_limit = -7\nwidth = 99999999999\n[graphics]\nrender_scale = nan\npreset = 12\n[game]\nstep_ms = 0\nprofile = ../../x\n' > "$c/config.ini"; app config-impossible-values message
    fresh; printf '[display]\nrenderer = moon\nfps_limit = -7\n[graphics]\nrender_scale = nan\n[game]\nstep_ms = 0\n' > "$c/config.ini"; app config-values-out-of-range runs
    fresh; mkdir "$c/config.ini"; app config-is-a-directory runs
    fresh; echo '[game]' > "$c/config.ini"; chmod 000 "$c/config.ini"; app config-unreadable runs
    fresh; chmod 500 "$c" "$d"; app directories-read-only runs
    # saves
    fresh; rm -rf "$s"; app saves-missing runs --save-dir "$s"
    for file in gameinf.bin:284 hscore.bin:1600; do
        local size=${file#*:} name=${file%:*}
        fresh; : > "$s/$name"; app "${name%.bin}-empty" runs --save-dir "$s"
        fresh; ones 7 > "$s/$name"; app "${name%.bin}-truncated" runs --save-dir "$s"
        fresh; ones "$size" > "$s/$name"; app "${name%.bin}-all-ones" runs --save-dir "$s"
        fresh; garbage "$size" > "$s/$name"; app "${name%.bin}-garbage" runs --save-dir "$s"
        fresh; garbage 100000 > "$s/$name"; app "${name%.bin}-too-long" runs --save-dir "$s"
        fresh; mkdir "$s/$name"; app "${name%.bin}-is-a-directory" runs --save-dir "$s"
        fresh; ones "$size" > "$s/$name"; chmod 000 "$s/$name"; app "${name%.bin}-unreadable" runs --save-dir "$s"
    done
    fresh; chmod 500 "$s"; app saves-read-only runs --save-dir "$s"
    fresh; chmod 500 "$work/f$n"; app saves-cannot-be-created message --save-dir "$work/f$n/new"
    fresh; rmdir "$s"; echo x > "$s"; app saves-is-a-file message --save-dir "$s"
    fresh; app game-missing message --game-dir "$work/nowhere"
    # cache: only a run with pictures uses it
    export XDG_CACHE_HOME=$work/cache
    pictures() { app "$1" runs --present-fps 30 --preset enhanced-high --resolution 640x480; }
    fresh; pictures cache-missing
    find "$work/cache" -type f | while read -r file; do garbage 3000 > "$file"; done; echo "cache files damaged: $(find "$work/cache" -type f | wc -l)"
    fresh; pictures cache-garbage
    find "$work/cache" -type f -exec truncate -s 0 {} +
    fresh; pictures cache-empty-files
    rm -rf "$work/cache"; mkdir "$work/cache"; chmod 500 "$work/cache"
    fresh; pictures cache-read-only
    rm -rf "$work/cache"; echo x > "$work/cache"
    fresh; pictures cache-is-a-file
}

if [ "$1" = --inside ]; then shift; part=$1; shift; "inside_$part" "$@"; exit $failed; fi
while [ $# -gt 0 ]; do
    part=$1; shift
    declare -F "part_$part" > /dev/null || { echo "unknown part $part" >&2; exit 2; }
    argument=()
    if [[ ${1:-} =~ ^[0-9.]+$ ]]; then argument=("$1"); shift; fi
    "part_$part" "${argument[@]}"
done
exit $failed
