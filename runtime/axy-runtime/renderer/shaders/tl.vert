#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
PUSH { vec2 frame_size; float near_z; int reversed; uint texture_id; int filtering; int keep_alpha; } push;
layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_uv;
void main() {
    TlVertex v = tl_vertices[VERTEX_INDEX];
    // Direct3D 7 has pixel centres at whole coordinates, Vulkan at halves.
    float w = v.rhw > 0 ? 1 / v.rhw : 1;
    float z = clamp(v.z, 0.0, 1.0);
    if (push.reversed != 0) z = clamp(push.near_z / max(z, push.near_z), 0.0, 1.0);
    gl_Position = vec4(((vec2(v.x, v.y) + 0.5) / push.frame_size * 2 - 1) * w, z * w, w);
    out_color = unpackUnorm4x8(v.color).bgra;
    out_uv = vec2(v.u, v.v);
}
