#!/usr/bin/env bash
# Builds the two AppImages, a portable archive, and their .sha256 files:
#   AirXonix-Native-<version>-x86_64.AppImage   game, launcher and importer
#   AirXonix-Editor-<version>-x86_64.AppImage   editor and inspectors, with the game program to try levels
#   AirXonix-<version>-x86_64.tar.xz            both in one folder, to unpack anywhere; made when both are built
#
# Usage: packaging/build-appimage.sh [options]
#   --only NAME        build one of them: native or editor
#   --build-dir DIR    CMake build directory             (default: build/appimage)
#   --bin-dir DIR      package the programs found below DIR, for example a finished build directory, instead of building
#   --out DIR          where the images go               (default: dist)
#   --version V        override the version in the file names
#   --originals DIR    extracted game for the content gate; repeatable (default: every edition in .local/extracted)
#   --max-glibc V      fail when a bundled file needs a newer glibc than V
#   --jobs N           parallel jobs
#   -- ARGS...         extra CMake configure arguments
#
# The images run on systems whose glibc and libstdc++ are at least as new as this machine's; the script prints that
# floor. For images to hand out use packaging/build-in-container.sh. Tools are downloaded once, checked by SHA-256
# and kept in ${XDG_CACHE_HOME:-~/.cache}/airxonix-native-packaging (AXY_TOOLS_CACHE overrides).
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build=$root/build/appimage out=$root/dist bin_dir='' originals=() version='' max_glibc='' jobs=$(nproc) cmake_args=()
products=(native editor)
while (($#)); do
    case $1 in
        --only) products=("${2:?}"); shift 2 ;;
        --build-dir) build=$(realpath -m "${2:?}"); shift 2 ;;
        --bin-dir) bin_dir=$(realpath "${2:?}"); shift 2 ;;
        --out) out=$(realpath -m "${2:?}"); shift 2 ;;
        --version) version=${2:?}; shift 2 ;;
        --originals) originals+=(--originals "$(realpath "${2:?}")"); shift 2 ;;
        --max-glibc) max_glibc=${2:?}; shift 2 ;;
        --jobs) jobs=${2:?}; shift 2 ;;
        --) shift; cmake_args=("$@"); break ;;
        -h | --help) sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0"; exit 0 ;;
        *) echo "unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
done
die() { echo "build-appimage: $*" >&2; exit 1; }
[[ " native editor " == *" ${products[0]} "* ]] || die "--only takes native or editor"
if ((!${#originals[@]})); then
    for game in "$root"/.local/extracted/*/app; do
        [[ ! -d $game ]] || originals+=(--originals "$game")
    done
fi

if [[ -z $version ]]; then
    version=$(sed -nE 's/^project\(airxonix_native VERSION ([0-9.]+).*/\1/p' "$root/CMakeLists.txt")
    [[ -n $version ]] || die "no project version in CMakeLists.txt"
    # AXY_GIT_DESCRIBE: set by build-in-container.sh, where git cannot see the repository.
    describe=${AXY_GIT_DESCRIBE:-$(git -C "$root" describe --tags --match 'v[0-9]*' --always --dirty 2>/dev/null || echo nogit)}
    [[ $describe == "v$version" ]] || version=$version-dev.${describe##*-g}
fi

# ---- pinned tools ----------------------------------------------------------------------------------------
cache=${AXY_TOOLS_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/airxonix-native-packaging}
fetch() { # url sha256 file -> prints the path
    local file=$cache/$3
    if ! echo "$2  $file" | sha256sum --check --status 2>/dev/null; then
        mkdir -p "$cache"
        curl --fail --silent --show-error --location --proto '=https' --retry 3 -o "$file.part" "$1"
        echo "$2  $file.part" | sha256sum --check --quiet >&2 || { rm -f "$file.part"; die "checksum mismatch: $1"; }
        mv "$file.part" "$file"
    fi
    chmod +x "$file"
    echo "$file"
}
appimagetool=$(fetch https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
    ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0 appimagetool-1.9.1)
runtime=$(fetch https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
    2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d type2-runtime-20251108)
# Older patchelf versions corrupt libraries that use DT_RELR, which current Arch packages do.
patchelf=$(fetch https://github.com/NixOS/patchelf/releases/download/0.19.2/patchelf-0.19.2-x86_64.tar.gz \
    2abdc34fbe949c995a1baa4ec310896a085588a45a99cd0d726851bdfac2a4bb patchelf-0.19.2.tar.gz)
# Upstream's own build: boost, lzma, bzip2 and zlib are linked in, so it needs only glibc 2.6.
innoextract=$(fetch https://constexpr.org/innoextract/files/innoextract-1.9-linux.tar.xz \
    008efe5011476ccc4aae17c3e22038b5a1bc5c7aad2b9d4d869537bf3874d21f innoextract-1.9-linux.tar.xz)
export APPIMAGE_EXTRACT_AND_RUN=1 # the tools need no FUSE this way (containers, CI)

# ---- programs --------------------------------------------------------------------------------------------
if [[ -z $bin_dir ]]; then
    targets=()
    for product in "${products[@]}"; do
        case $product in
            native) targets+=(airxonix-native airxonix-launcher) ;;
            editor) targets+=(airxonix-editor airxonix-trace airxonix-render airxonix-native) ;;
        esac
    done
    cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DAXY_BUILD_TESTS=OFF "${cmake_args[@]}"
    cmake --build "$build" --parallel "$jobs" --target "${targets[@]}"
    bin_dir=$build
fi
mkdir -p "$build" "$out"
tar --no-same-owner -xJf "$innoextract" -C "$build" innoextract-1.9-linux
tar --no-same-owner -xzf "$patchelf" -C "$build" ./bin/patchelf
gate=(python3 -B "$root/packaging/content_gate.py" "${originals[@]}")

package() { # native|editor
    local product=$1 programs desktop app_id title apprun
    case $product in
        native) programs=(airxonix-native airxonix-launcher) desktop=airxonix-native apprun=AppRun
            app_id=io.github.sergen213.AirXonixNative title=AirXonix-Native ;;
        # The editor looks beside itself for the others: they run the game for its pages, draw with the graphics card and try a level.
        editor) programs=(airxonix-editor airxonix-trace airxonix-render airxonix-native) desktop=airxonix-editor apprun=AppRun-editor
            app_id=io.github.sergen213.AirXonixEditor title=AirXonix-Editor ;;
    esac
    local appdir=$build/AppDir-$product name=$title-$version-x86_64.AppImage program file
    rm -rf "$appdir"
    for program in "${programs[@]}"; do
        file=$(find "$bin_dir" -name 'AppDir-*' -prune -o -type f -name "$program" -perm -u+x -print -quit)
        [[ -n $file ]] || die "$program was not built"
        [[ $(head -c4 "$file" | tr -d '\0') == $'\x7fELF' ]] || die "$file is not a Linux program"
        install -Dm755 "$file" "$appdir/usr/bin/$program"
        strip --strip-unneeded "$appdir/usr/bin/$program"
    done
    PATCHELF=$build/bin/patchelf python3 -B "$root/packaging/bundle_runtime.py" "$appdir"

    # ---- desktop files, icon, notices
    install -m755 "$root/packaging/$apprun" "$appdir/AppRun"
    install -Dm644 -t "$appdir/usr/share/applications" "$root/packaging/$desktop.desktop"
    install -Dm644 "$root/packaging/$app_id.metainfo.xml" "$appdir/usr/share/metainfo/$app_id.appdata.xml"
    ln -s "usr/share/applications/$desktop.desktop" "$appdir/$desktop.desktop"
    local icon=$root/packaging/icon/airxonix-native.svg icons=usr/share/icons/hicolor
    install -Dm644 -t "$appdir/$icons/scalable/apps" "$icon"
    if command -v rsvg-convert >/dev/null; then # many file managers show only PNG thumbnails
        mkdir -p "$appdir/$icons/256x256/apps"
        rsvg-convert -w 256 -h 256 "$icon" -o "$appdir/$icons/256x256/apps/airxonix-native.png"
        ln -s "$icons/256x256/apps/airxonix-native.png" "$appdir/airxonix-native.png"
        ln -s airxonix-native.png "$appdir/.DirIcon"
    else
        ln -s "$icons/scalable/apps/airxonix-native.svg" "$appdir/airxonix-native.svg"
        ln -s airxonix-native.svg "$appdir/.DirIcon"
    fi
    local licences=$appdir/usr/share/licenses licence
    install -Dm644 "$root/LICENSE" "$licences/airxonix-native/LICENSE"
    install -Dm644 -t "$licences/compiled-in" "$root"/packaging/licences/compiled-in/*.txt
    install -Dm644 -t "$licences/appimage-runtime" "$root"/packaging/licences/appimage-runtime/*.txt
    if [[ $product == native ]]; then
        install -Dm755 "$build/innoextract-1.9-linux/bin/amd64/innoextract" "$appdir/usr/bin/innoextract"
        install -Dm644 -t "$licences/innoextract" "$build"/innoextract-1.9-linux/license/*
    fi
    for file in "$root"/runtime/axy-runtime/renderer/third_party/*/; do
        licence=$(find "$file" -maxdepth 1 -iname 'licen[cs]e*' -print -quit)
        [[ -n $licence ]] || die "no licence in $file"
        install -Dm644 "$licence" "$licences/compiled-in/$(basename "$file").txt"
    done
    for file in THIRD_PARTY_NOTICES.md README.md; do
        [[ ! -f $root/$file ]] || install -Dm644 -t "$appdir/usr/share/doc/airxonix-native" "$root/$file"
    done

    # ---- checks
    if command -v desktop-file-validate >/dev/null; then desktop-file-validate "$root/packaging/$desktop.desktop"; fi
    if command -v appstreamcli >/dev/null; then appstreamcli validate --no-net "$root/packaging/$app_id.metainfo.xml" >&2; fi
    for file in "$appdir"/usr/bin/*; do # the loader must accept the patched files
        [[ $file != *.conf ]] || continue
        if ldd "$file" | grep 'not found' >&2; then die "$(basename "$file") has unresolved libraries"; fi
    done
    local elf glibc glibcxx isa
    mapfile -t elf < <(find "$appdir/usr" -type f \( -path '*/bin/*' -o -name '*.so*' \) ! -name '*.conf')
    floor() { objdump -T "${elf[@]}" 2>/dev/null | grep -oE "\($1_[0-9.]+\)" | tr -d '()' | sort -uV | tail -1; }
    glibc=$(floor GLIBC) glibcxx=$(floor GLIBCXX)
    isa=$(readelf -nW "${elf[@]}" 2>/dev/null | grep -oE 'x86 ISA needed: .*' | grep -oE 'x86-64-(baseline|v[234])' | sort -u | tail -1 || true)
    echo "$title needs: ${glibc:-no glibc} ${glibcxx:-no libstdc++} cpu ${isa:-unmarked}"
    if [[ -n $max_glibc && $(printf '%s\n' "$max_glibc" "${glibc#GLIBC_}" | sort -V | tail -1) != "$max_glibc" ]]; then
        die "needs $glibc, more than the allowed $max_glibc"
    fi
    "${gate[@]}" "$appdir"

    # ---- image
    local work=$build/$name
    rm -f "$work" "$out/$name" "$out/$name.sha256"
    ARCH=x86_64 VERSION=$version "$appimagetool" --no-appstream --runtime-file "$runtime" "$appdir" "$work" >"$build/appimagetool.log" 2>&1 ||
        { cat "$build/appimagetool.log" >&2; die "appimagetool failed"; }
    "${gate[@]}" "$work" # the finished file, not only the directory it was made from
    mv "$work" "$out/$name"
    (cd "$out" && sha256sum "$name" >"$name.sha256")
    echo "$out/$name ($(du -h "$out/$name" | cut -f1))"
}
for product in "${products[@]}"; do package "$product"; done

portable() { # the two directories in one, with one set of libraries
    local name=AirXonix-$version-x86_64 folder=$build/portable list=usr/share/doc/airxonix-native/bundled-libraries.json product file
    rm -rf "$folder"
    mkdir -p "$folder/$name"
    for product in native editor; do
        while IFS= read -r file; do # what both have must be the same
            if [[ $file == "$list" ]]; then
                continue # each image has its own; joined below
            elif [[ -e $folder/$name/$file ]]; then
                cmp -s "$build/AppDir-$product/$file" "$folder/$name/$file" || die "$file differs between the two images"
            else
                mkdir -p "$folder/$name/$(dirname "$file")"
                cp -a "$build/AppDir-$product/$file" "$folder/$name/$file"
            fi
        done < <(cd "$build/AppDir-$product" && find usr \( -type f -o -type l \))
    done
    python3 - "$build/AppDir-native/$list" "$build/AppDir-editor/$list" "$folder/$name/$list" <<'EOF' || die "the lists of libraries cannot be joined"
import json, sys
joined, other = (json.load(open(p)) for p in sys.argv[1:3])
joined["from_host"] = sorted({*joined["from_host"], *other["from_host"]})
for name, entry in other["packages"].items():
    known = joined["packages"].setdefault(name, entry)
    if {**known, "files": 0} != {**entry, "files": 0}:
        sys.exit(f"{name} differs between the two images")
    known["files"] = sorted({*known["files"], *entry["files"]})
open(sys.argv[3], "w").write(json.dumps(joined, indent=2) + "\n")
EOF
    install -m755 "$root/packaging/AppRun" "$folder/$name/airxonix"
    install -m755 "$root/packaging/AppRun-editor" "$folder/$name/airxonix-editor"
    rm -f "$out/$name.tar.xz" "$out/$name.tar.xz.sha256"
    tar --sort=name --owner=0 --group=0 --numeric-owner -C "$folder" -cf - "$name" | xz -9 -T1 >"$build/$name.tar.xz"
    "${gate[@]}" "$build/$name.tar.xz"
    mv "$build/$name.tar.xz" "$out/"
    (cd "$out" && sha256sum "$name.tar.xz" >"$name.tar.xz.sha256")
    echo "$out/$name.tar.xz ($(du -h "$out/$name.tar.xz" | cut -f1))"
}
if ((${#products[@]} == 2)); then portable; fi
