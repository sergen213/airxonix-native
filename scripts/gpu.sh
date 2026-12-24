#!/bin/sh
# Runs one command that uses the graphics card while nobody else of this project does:  scripts/gpu.sh <command> [args]
# Waits for its turn, stops the command after 120 s (GPU_LIMIT), and looks for a reset of the card afterwards.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$root/.local"
stop="$root/.local/gpu.stop"
# A command that already has its turn may call this script again.
[ -z "${AIRXONIX_GPU_TURN:-}" ] || exec "$@"
export AIRXONIX_GPU_TURN=1
exec 9>"$root/.local/gpu.lock"
flock 9
if [ -e "$stop" ]; then echo "GPU work is stopped: $(cat "$stop")" >&2; exit 75; fi
begin=$(date '+%Y-%m-%d %H:%M:%S')
timeout "${GPU_LIMIT:-120}" "$@" 9>&-
status=$?
# Kernel messages, and those of the desktop's own KWin; the nested one of scripts/headless.sh may end as it likes.
desktop=$(pgrep -o -x kwin_wayland || echo 0)
if { journalctl -k -b --since "$begin"; journalctl -b --since "$begin" _PID="$desktop"; } 2>/dev/null | grep -qiE 'NVRM: Xid|graphics reset|quit KWin now|GPU hang'; then
    echo "the graphics card was reset during: $*" > "$stop"
    echo "The graphics card was reset. No further GPU work; tell the lead." >&2
    exit 75
fi
exit $status
