# Third-party notices

airxonix-native is licensed under GPL-3.0 (see `LICENSE`). It contains no part of *AirXonix* or AxySoft's engine;
you need your own copy of the game.

## Compiled into the programs

| Component | Licence |
|---|---|
| [nlohmann/json](https://github.com/nlohmann/json) | MIT, © Niels Lohmann. Parts: © Björn Hoehrmann (MIT), © Florian Loitsch (MIT), © The Abseil Authors (Apache-2.0), © Evan Nemerson (CC0-1.0) |
| [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | MIT, © Advanced Micro Devices, Inc. |
| [OpenGL, EGL and Vulkan headers](https://github.com/KhronosGroup) | MIT (OpenGL), Apache-2.0 (EGL), Apache-2.0 or MIT (Vulkan), © The Khronos Group Inc. |
| [SMAA](https://github.com/iryoku/smaa) (`runtime/axy-runtime/renderer/third_party/smaa`) | MIT, © Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro, Diego Gutierrez |
| [FidelityFX Super Resolution 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR) (`runtime/axy-runtime/renderer/third_party/fsr1`) | MIT, © Advanced Micro Devices, Inc. |
| [Sphere occlusion](https://www.shadertoy.com/view/4djSDy) formula, in `runtime/axy-runtime/renderer/shaders/sun.comp` | MIT, © 2014 Inigo Quilez |

Full texts: `packaging/licences/compiled-in` and the `LICENSE.txt` in each `third_party` directory. In an AppImage they are in
`usr/share/licenses/compiled-in`.

The first is in every program. The others belong to the renderer, which is in `airxonix-native` and `airxonix-render`.
PNG, GoogleTest and the shader compilers are used only by development tools, tests and the build.

## Shared libraries

| Component | Used by | Licence |
|---|---|---|
| [SDL 3](https://www.libsdl.org/) | all programs | zlib |
| [Qt 6](https://www.qt.io/) Widgets | launcher, editor | LGPL-3.0; third-party parts are listed in `usr/share/licenses/qt/THIRD-PARTY.txt` |
| Qt 6 Svg and Concurrent | launcher | the same |
| [ICU](https://icu.unicode.org/), [GLib](https://gitlab.gnome.org/GNOME/glib) (needed by Qt) | launcher, editor | Unicode-DFS-2016; LGPL-2.1-or-later |
| [libarchive](https://www.libarchive.org/) | import, backups, level packs | BSD-2-Clause |
| [OpenSSL](https://www.openssl.org/), libcrypto only | checksums | Apache-2.0 |
| [zlib](https://zlib.net/) | libarchive, Qt | zlib |

The AppImages also contain libraries that these need. Each one is listed with version and licence in
`usr/share/doc/airxonix-native/bundled-libraries.json`; the texts are in `usr/share/licenses`. `SOURCES.md` in the same
directory names the source code of the LGPL components and contains the offer to provide it.

## Separate programs in the AppImages

| Component | Licence |
|---|---|
| [innoextract 1.9](https://constexpr.org/innoextract/), © Daniel Scharrer (main image only) | zlib; contains Boost (BSL-1.0), liblzma (public domain), bzip2, zlib and libstdc++ (GPL-3.0 with runtime exception) |
| [AppImage runtime](https://github.com/AppImage/type2-runtime) 20251108 | MIT; contains libfuse (LGPL-2.1), squashfuse (BSD-2-Clause), musl (MIT), zstd (BSD-3-Clause), zlib, mimalloc (MIT) |
