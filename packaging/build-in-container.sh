#!/usr/bin/env bash
# Builds the AppImages to hand out, inside Ubuntu 24.04, so that they run on glibc 2.39 and newer.
#
# Usage: packaging/build-in-container.sh [--engine podman|docker|bwrap] [--out DIR] [--jobs N] [build-appimage.sh options]
#
# podman or docker build and use the image of container/Containerfile. Without them, bwrap (bubblewrap) runs the
# same setup script in an unpacked Ubuntu base image below build/container; no daemon and no root needed.
# The project is mounted read-only; results go to dist/ or DIR. AXY_SHELL=1 opens a shell instead of building.
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
engine='' out=$root/dist jobs=$(nproc) arguments=()
while (($#)); do
    case $1 in
        -h | --help) sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0"; exit 0 ;;
        --engine) engine=${2:?}; shift 2 ;;
        --out) out=$(realpath -m "${2:?}"); shift 2 ;;
        --jobs) jobs=${2:?}; shift 2 ;;
        *) arguments+=("$1"); shift ;;
    esac
done
if [[ -z $engine ]]; then
    for engine in podman docker bwrap none; do command -v "$engine" >/dev/null && break; done
fi
state=$root/build/container
cache=${AXY_TOOLS_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/airxonix-native-packaging}
mkdir -p "$state/build" "$cache" "$out"
describe=$(git -C "$root" describe --tags --match 'v[0-9]*' --always --dirty 2>/dev/null || echo nogit)
build=(/src/packaging/build-appimage.sh --build-dir /build --out /out --max-glibc 2.39 --jobs "$jobs" "${arguments[@]}")
[[ -z ${AXY_SHELL-} ]] || build=(bash)
sources() { git -C "$root" rev-parse HEAD 2>/dev/null && git -C "$root" diff HEAD | sha256sum; }
before=$(sources || true)

case $engine in
podman | docker)
    "$engine" build -t airxonix-native-build:noble --build-arg "AXY_JOBS=$jobs" -f "$root/packaging/container/Containerfile" \
        "$root/packaging/container"
    user=(--user "$(id -u):$(id -g)")
    [[ $engine != podman ]] || user=(--userns=keep-id)
    interactive=()
    [[ -z ${AXY_SHELL-} ]] || interactive=(-it)
    "$engine" run --rm "${interactive[@]}" "${user[@]}" --security-opt label=disable \
        -v "$root:/src:ro" -v "$out:/out" -v "$state/build:/build" -v "$cache:/tools" \
        -e AXY_TOOLS_CACHE=/tools -e AXY_GIT_DESCRIBE="$describe" airxonix-native-build:noble "${build[@]}"
    ;;
bwrap)
    rootfs=$state/noble
    stamp=$(cat "$root"/packaging/container/{setup-noble.sh,qt_notices.py} | sha256sum | cut -c1-16)
    box=(bwrap --unshare-user --unshare-pid --uid 0 --gid 0 --bind "$rootfs" / --proc /proc --dev /dev --tmpfs /tmp
        --clearenv --setenv PATH /usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin --setenv LANG C.UTF-8)
    if [[ $(cat "$rootfs/.airxonix-ready" 2>/dev/null) != "$stamp" ]]; then
        base=ubuntu-base-24.04.5-base-amd64.tar.gz sum=e77b6f10c2590cef872b33ee9f635a0e3fd1f57fb074c0e52b5c7f56147a0c86
        echo "$sum  $cache/$base" | sha256sum --check --status 2>/dev/null ||
            curl --fail --location --proto '=https' -o "$cache/$base" "https://cdimage.ubuntu.com/ubuntu-base/releases/24.04/release/$base"
        echo "$sum  $cache/$base" | sha256sum --check --quiet
        rm -rf "$rootfs"
        mkdir -p "$rootfs"
        tar -xzf "$cache/$base" -C "$rootfs" --no-same-owner
        echo 'APT::Sandbox::User "root";' >"$rootfs/etc/apt/apt.conf.d/99single-user"
        # Only one user ID is mapped, so package scripts must not be able to fail on chown.
        printf 'int %s(void) { return 0; }\n' chown fchown lchown fchownat |
            cc -shared -fPIC -nostdlib -ffreestanding -fno-builtin -w -x c - -o "$rootfs/usr/lib/nochown.so"
        "${box[@]}" --setenv HOME /root --setenv LD_PRELOAD /usr/lib/nochown.so --setenv AXY_JOBS "$jobs" \
            --ro-bind /etc/resolv.conf /etc/resolv.conf --ro-bind "$root/packaging/container" /setup bash /setup/setup-noble.sh
        echo "$stamp" >"$rootfs/.airxonix-ready"
    fi
    licences=$(sed -n 's/^ *AXY_DEP_LICENCES=//p' "$root/packaging/container/Containerfile")
    "${box[@]}" --ro-bind /etc/resolv.conf /etc/resolv.conf --ro-bind "$root" /src --bind "$out" /out \
        --bind "$state/build" /build --bind "$cache" /tools --setenv HOME /tmp --setenv CC gcc-14 --setenv CXX g++-14 \
        --setenv CMAKE_PREFIX_PATH /opt/qt --setenv AXY_DEP_LICENCES "$licences" --setenv AXY_TOOLS_CACHE /tools \
        --setenv AXY_GIT_DESCRIBE "$describe" "${build[@]}"
    ;;
*) echo "build-in-container: install podman, docker or bubblewrap" >&2; exit 1 ;;
esac
# The build reads the working tree as it goes, so an edit or a commit in between ends up in images with the wrong name.
if [[ -z ${AXY_SHELL-} && $(sources || true) != "$before" ]]; then
    echo "build-in-container: the sources changed during the build; do not use the images in $out. Build again, for example from a fresh clone" >&2
    exit 1
fi
