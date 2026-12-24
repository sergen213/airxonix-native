#pragma once
#include <cstdint>

namespace axy::render {
// One entry per compiled shader variant; the list comes from CMakeLists.txt.
enum class Shader : uint8_t {
#define X(n) n,
#include "shader_list.inc"
#undef X
    Count
};
} // namespace axy::render
