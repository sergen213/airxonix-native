# Dependencies

| Component | Version here | Needed for | Licence | In the AppImage |
|---|---|---|---|---|
| SDL 3 | 3.4 or later (`SDL_SavePNG`) | window, input, sound | zlib | yes |
| Qt 6 (Core, Gui, Widgets, Svg, Concurrent, Network where the editor uses it) | 6.5 or later | launcher, editor | LGPL-3.0 | yes |
| Vulkan loader and driver | 1.3 | main renderer | | no, from the system |
| Vulkan headers, Vulkan Memory Allocator | build only | renderer | Apache-2.0, MIT | compiled in |
| OpenGL driver | 4.5 | fallback renderer | | no, from the system |
| glslc or glslangValidator | build only | shaders | | no |
| libarchive | 3.6 | archives and ISO images in the importer | BSD | yes |
| OpenSSL (Crypto) | 3 | SHA-256: import, the game's data file | Apache-2.0 | yes |
| nlohmann-json | 3.11 | replays, levels, manifests | MIT | compiled in |
| innoextract | 1.9 | unpacking the original installer, as a separate program | zlib | yes |
| GoogleTest | tests only | | BSD | no |

Not used: Wine, Proton (Valve), DXVK, any DirectX library, any emulator. The development-only reference (`AXY_BUILD_REFERENCE`) needs no
further library to build; recording the original with `scripts/reference-suite.sh` needs Wine, a 32-bit mingw compiler and KWin. The compiler must
support C++26 as far as GCC 15 or Clang 20 do. `scripts/install-deps.sh` installs what a distribution offers. What is bundled is listed with its licence
in `THIRD_PARTY_NOTICES.md`.
