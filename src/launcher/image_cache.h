#pragma once
// Where the game keeps the enlarged pictures of the Enhanced picture: <cache>/textures/airxonix. No Qt.
//
// They cannot be prepared without running the game: it assembles its atlases itself and lowers the colours of the level
// surfaces before it uploads them, and the cache is keyed by exactly what is uploaded. The renderer makes whatever is missing
// in the background while the game runs.
#include <filesystem>
#include "core/paths.h"
#include "renderer/texture_cache.h"

namespace airxonix {
inline constexpr const char* kImageCacheGame = "airxonix"; // as src/app/main.cpp sets it
inline std::filesystem::path image_cache_directory(const axy::Paths& paths) { return paths.cache / "textures" / kImageCacheGame; }
} // namespace airxonix
