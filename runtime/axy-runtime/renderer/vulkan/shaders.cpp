#include "vulkan/shaders.h"

namespace axy::render::vulkan {
namespace {
#include "shader_code.inc"
}
std::span<const uint32_t> shader_code(Shader s) {
    switch (s) {
#define X(n) case Shader::n: return k##n;
#include "shader_list.inc"
#undef X
    case Shader::Count: break;
    }
    return {};
}
} // namespace axy::render::vulkan
