# Building

No game files are needed to build or to run the public tests.

## Quick start

```sh
scripts/install-deps.sh          # shows what is missing, then installs it; --check only reports
scripts/build.sh                 # configure, build and test the linux-release preset
build/linux-release/src/launcher/airxonix-launcher
```

`scripts/build.sh --clang` uses Clang, `--preset linux-asan` and the other presets build diagnostic versions, `--jobs N`
limits the load, `--no-test` skips the tests. The same by hand:

```sh
cmake --preset linux-release
cmake --build --preset linux-release
ctest --preset linux-release --label-exclude slow
```

| Preset | Use |
|---|---|
| `linux-release`, `linux-debug`, `linux-relwithdebinfo` | ordinary builds |
| `linux-asan`, `linux-ubsan`, `linux-tsan` | sanitizers |
| `linux-profile` | optimised, with frame pointers for `perf` |
| `linux-reference` | development only: `linux-release` with `AXY_BUILD_REFERENCE=ON` |

CMake options: `AXY_BUILD_TESTS`, `AXY_BUILD_LAUNCHER`, `AXY_BUILD_EDITOR` (all on; the last two need Qt), `AXY_WERROR` (off),
`AXY_BUILD_REFERENCE` (off).

`AXY_BUILD_REFERENCE=ON` also builds what runs the original program beside the native game and compares them: the programs in `src/reference`,
the parts of the runtime they need, `airxonix-reference-replay`, and their tests. Nobody needs it to play, and nothing of it is installed or packaged. It
only works where the kernel allows 32-bit code segments (`modify_ldt`), and may not work together with sanitizers. How to use it: [testing.md](testing.md).

## Requirements

Linux on x86-64, CMake 3.28, Ninja, and a compiler with C++26 mode: GCC 14 or newer, or Clang.

| Library | Used for |
|---|---|
| SDL 3.2 | window, input, sound |
| Qt 6.5: Widgets, Svg, Concurrent, Linguist tools | launcher and editor |
| libarchive, OpenSSL (Crypto), nlohmann-json | import, checksums, manifests, custom levels, replays |
| Vulkan headers, Vulkan Memory Allocator, `glslc` or `glslangValidator` | renderer and its shaders |
| SPIRV-Tools (optional) | `spirv-val` checks every compiled shader |
| libpng (optional) | `axy-frame-view`, a development tool |
| GoogleTest, Python 3 | tests |
| innoextract | not needed to build; unpacks Inno Setup installers at run time |

| System | Notes |
|---|---|
| Arch, CachyOS | Without a package for the Vulkan Memory Allocator the script puts the 3.3.0 header into `build/deps` |
| Ubuntu 24.04 | Qt 6.4 is too old for launcher and editor (6.5): build with `scripts/build.sh -- -DAXY_BUILD_LAUNCHER=OFF -DAXY_BUILD_EDITOR=OFF`, or everything with `packaging/build-in-container.sh`. g++-14 is a separate package. SDL3 is missing: the script builds 3.4.18 in `build/deps` |
| Debian 13, Fedora | Everything is packaged |
| openSUSE Tumbleweed | No Vulkan Memory Allocator; see Arch |

Downloads are pinned and checked by SHA-256. `scripts/build.sh` finds `build/deps` by itself; for plain CMake add
`-DCMAKE_PREFIX_PATH=$PWD/build/deps`. An ordinary build uses no network.

**What was tested:** `install-deps.sh --check` on CachyOS. For openSUSE Tumbleweed all names were compared with the package
index and the command line was tried with `--dry-run` against a stand-in for `zypper`; for Debian 13 and Fedora only the names
that differ from pizza2-native, where the script comes from, were looked up. A complete installation was not run on any of
them.

## Tests

```sh
scripts/test.sh                          # public tests: synthetic data only
scripts/test.sh --game ~/AirXonix        # also those that load your own installed game
scripts/test.sh --game ~/AirXonix --slow # also the tour through all levels, which takes about five minutes
```

Tests that lack the game, a GPU or a display are skipped, and a skipped test is never reported as passed. The variables
behind the options are `AIRXONIX_GAME_DIR` (installed game) and `AXY_MEDIA_DIR` (your archives and installers).

## Install

```sh
cmake --install build/linux-release --prefix ~/.local
```

installs the programs, menu entries, icon and licences. For a file to pass on, see [packaging.md](packaging.md).
