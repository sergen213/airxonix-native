#pragma once
#include <span>
#include "common/shaders.h"

namespace axy::render::vulkan {
std::span<const uint32_t> shader_code(Shader);
} // namespace axy::render::vulkan
