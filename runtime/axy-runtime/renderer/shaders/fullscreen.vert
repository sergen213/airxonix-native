#version 460
#extension GL_GOOGLE_include_directive : enable
#include "api.glsl"
layout(location = 0) out vec2 out_uv;
void main() {
    out_uv = vec2(VERTEX_INDEX & 1, VERTEX_INDEX >> 1) * 2;
    gl_Position = vec4(out_uv * 2 - 1, 0, 1);
}
