#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
struct Sprite { float x, y, w, h, u0, v0, u1, v1; uint rgba; };
BUFFER(11) Sprites { Sprite sprites[]; };
PUSH { vec2 window; float nits; int hdr, textured; uint first; } push;
layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_color;
void main() {
    Sprite s = sprites[push.first + INSTANCE_INDEX];
    vec2 corner = vec2(uint[](0, 1, 1, 0, 1, 0)[VERTEX_INDEX], uint[](0, 0, 1, 0, 1, 1)[VERTEX_INDEX]);
    gl_Position = vec4((vec2(s.x, s.y) + vec2(s.w, s.h) * corner) / push.window * 2 - 1, 0, 1);
    out_uv = mix(vec2(s.u0, s.v0), vec2(s.u1, s.v1), corner);
    out_color = unpackUnorm4x8(s.rgba);
}
