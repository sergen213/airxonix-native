#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
// The quad extends to the right and downwards from its point, as in the original.
PUSH { uint camera; uint enhanced; } push;
layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_uv;
layout(location = 2) flat out uint out_texture;
layout(location = 3) out float out_distance;
layout(location = 4) flat out float out_size;
layout(location = 5) out vec2 out_corner;
void main() {
    ParticleData p = particles[INSTANCE_INDEX];
    CameraData c = cameras[push.camera];
    vec2 corner = vec2(uint[](0, 1, 1, 0, 1, 0)[VERTEX_INDEX], uint[](0, 0, 1, 0, 1, 1)[VERTEX_INDEX]);
    vec3 pos = p.position + (c.right * corner.x + c.down * corner.y) * p.size;
    gl_Position = c.view_proj * vec4(pos, 1);
    out_color = vec4(p.rgb, 1);
    out_uv = mix(p.uv.xy, p.uv.zw, corner);
    out_texture = p.texture_id;
    out_distance = gl_Position.w;
    out_size = p.size;
    out_corner = corner * 2 - 1;
}
