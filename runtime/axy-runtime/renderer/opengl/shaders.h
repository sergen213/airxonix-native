#pragma once
#include "common/shaders.h"
#include "opengl/api.h"

namespace axy::render::opengl {
GLuint compile(Shader);                         // 0 after logging the reason
GLuint link(Shader first, Shader second = Shader::Count); // a compute shader, a vertex shader, or vertex and fragment
} // namespace axy::render::opengl
