#pragma once
// Frames as files: fixtures for renderer tests, bug reports and the inspectors. The files contain the user's original
// textures and geometry, so they belong in private directories and never in the repository.
#include <filesystem>
#include <memory>
#include "gfx/frame.h"

namespace axy::gfx {
bool save_frame(const Frame&, const std::filesystem::path&);
std::shared_ptr<Frame> load_frame(const std::filesystem::path&, std::string& error);
} // namespace axy::gfx
