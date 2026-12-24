#!/usr/bin/env bash
# Runs the tests of a finished build. Without --game they need no game files, no display and no sound device.
#
# Usage: scripts/test.sh [options] [-- extra ctest arguments]
#   --preset NAME   the build made by scripts/build.sh --preset NAME       (default: linux-release)
#   --clang         the build made by scripts/build.sh --clang
#   --build-dir DIR any other build directory
#   --game DIR      also run the tests that load your installed AirXonix from DIR; it is only read
#   --slow          also run the tests that take minutes
#   --jobs N        parallel tests
#
# A test that lacks something it needs is reported as skipped, never as passed.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
preset=linux-release clang='' build='' game='' slow=0 jobs=$(nproc) extra=()
while (($#)); do
    case $1 in
        --preset) preset=${2:?}; shift 2 ;;
        --clang) clang=-clang; shift ;;
        --build-dir) build=${2:?}; shift 2 ;;
        --game) game=$(realpath "${2:?}"); shift 2 ;;
        --slow) slow=1; shift ;;
        --jobs) jobs=${2:?}; shift 2 ;;
        --) shift; extra=("$@"); break ;;
        -h | --help) sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0"; exit 0 ;;
        *) echo "unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
done
deps=$PWD/build/deps
[[ ! -x $deps/cmake/bin/cmake ]] || PATH=$deps/cmake/bin:$PATH
build=${build:-build/$preset$clang}
[[ -f $build/CTestTestfile.cmake ]] || { echo "test: $build has no tests; run scripts/build.sh first" >&2; exit 1; }
unset AIRXONIX_GAME_DIR DISPLAY WAYLAND_DISPLAY
# With --game, AIRXONIX_GAMES_DIR (a folder with several editions) and AXY_MEDIA_DIR (your media) are used as well when set.
if [[ -n $game ]]; then export AIRXONIX_GAME_DIR=$game; else unset AIRXONIX_GAMES_DIR AXY_MEDIA_DIR; fi
export SDL_AUDIO_DRIVER=dummy SDL_VIDEO_DRIVER=offscreen QT_QPA_PLATFORM=offscreen
((slow)) || extra=(--label-exclude slow "${extra[@]}")
ctest --test-dir "$build" --output-on-failure --parallel "$jobs" "${extra[@]}"
