#!/bin/bash
# Real keyboard and pointer events against the real window: what the compositor sends must reach the game's own steps.
#   scripts/headless.sh [--x11] --size 1280x800 scripts/tests/real-input.sh BUILD_DIR [GAME_DIR] [options for airxonix-native...]
# The session is recorded; the recording shows what was delivered. Exit status 0 when everything arrived. AXY_SHOT=<png>
# keeps a picture of the level.
set -u
build=$1; shift
case ${1:-} in ""|--*) game=${AXY_GAME_DIR:-} ;; *) game=$1; shift ;; esac
[ -n "$game" ] && [ -x "$build/tools/fake-input/axy-fake-input" ] || { echo "needs AXY_GAME_DIR and the Wayland development files" >&2; exit 77; }
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
program=$build/src/app/airxonix-native feeder=$build/tools/fake-input/axy-fake-input
export SDL_AUDIO_DRIVER=dummy
"$program" --game-dir "$game" --config-dir "$work/c" --data-dir "$work/d" --skip-launcher --windowed --record-replay "$work/run.axyreplay" "$@" 2> "$work/log" &
pid=$!
enter='key 28 1\nsleep 60\nkey 28 0\nsleep 1800\n'
{ sleep 9; printf "move 400 400\nsleep 100\n$enter$enter"                      # menu, mode
  printf 'down left\nsleep 80\nup left\nsleep 6500\n'                         # the skin with a click; then the intro
  printf 'key 103 1\nsleep 400\nkey 103 0\n'                                  # faster
  for _ in $(seq 40); do printf 'rel 7 0\nsleep 12\n'; done                   # steer with the pointer
  printf 'key 105 1\nsleep 500\nkey 105 0\nsleep 300\n'; } | "$feeder" || exit 1 # steer with the left arrow
sleep 0.5
[ -n "${AXY_SHOT:-}" ] && "$(dirname "$0")/../headless.sh" shot "$AXY_SHOT"
printf 'key 25 1\nsleep 50\nkey 25 0\nsleep 300\n' | "$feeder"               # P pauses
kill -TERM $pid; wait $pid; status=$?
python3 - "$work/run.axyreplay" <<'P'
import json, sys
lines = open(sys.argv[1]).read().splitlines()
head = json.loads(lines[1])
rows = [l.split() for l in lines[2:]]
keys = [(int(r[0]), int(r[2]), int(r[3])) for r in rows if r[1] == "K"]
mouse = sum(int(r[2]) for r in rows if r[1] == "M")
level = [m["step"] for m in head.get("marks", []) if m["kind"] == "level"]
def held(vk):
    down = [s for s, k, d in keys if k == vk and d == 1]; up = [s for s, k, d in keys if k == vk and d == 0]
    return (up[-1] - down[-1]) * head["step_ms"] if down and up else 0
checks = {
    "level reached through the menus": bool(level),
    "Enter pressed twice, plus one click": sum(k == 13 and d == 1 for _, k, d in keys) == 3,
    f"Up held about 400 ms ({held(0x26)})": 340 <= held(0x26) <= 480,
    f"Left held about 500 ms ({held(0x25)})": 440 <= held(0x25) <= 580,
    f"pointer steering arrived ({mouse})": mouse > 100,
    "P arrived": any(k == 0x50 for _, k, _ in keys),
    "every key was released": all(sum(1 if d == 1 else -1 for _, k2, d in keys if k2 == k and d != 2) == 0 for k in {k for _, k, _ in keys}),
}
for name, ok in checks.items(): print("ok  " if ok else "FAIL", name)
sys.exit(not all(checks.values()))
P
checked=$?
[ $checked = 0 ] || tail -5 "$work/log"
echo "program exit $status"
[ $checked = 0 ] && [ $status = 0 ]
