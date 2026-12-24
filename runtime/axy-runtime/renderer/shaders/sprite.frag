#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "display.glsl"
PUSH { vec2 window; float nits; int hdr, textured; uint first; } push;
TEXTURE(0) atlas;
layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec4 in_color;
layout(location = 0) out vec4 out_color;
void main() {
    out_color = in_color;
    if (push.textured != 0) out_color *= textureLod(SMOOTH(atlas), in_uv, 0);
    if (push.hdr != 0) out_color.rgb = pq(to_2020(to_linear(out_color.rgb)) * push.nits);
}
