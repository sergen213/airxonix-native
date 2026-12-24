#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
// Texture times interpolated colour in display values, as the fixed-function pipeline did it.
layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;
#ifdef TL
PUSH { vec2 frame_size; float near_z; int reversed; uint texture_id; int filtering; int keep_alpha; } push;
#elif defined(PARTICLE)
layout(location = 2) flat in uint in_texture;
#else
layout(location = 2) flat in uint in_draw;
#endif
layout(location = 0) out vec4 out_color;
void main() {
#ifdef TL
    uint t = push.texture_id; int s = push.filtering; bool keep = push.keep_alpha != 0;
#elif defined(PARTICLE)
    uint t = in_texture; int s = g.texture_sampler; bool keep = true;
#else
    Draw d = draws[in_draw];
    uint t = d.texture_id; int s = g.texture_sampler; bool keep = (d.flags & kKeepAlpha) != 0;
#endif
    vec4 c = vec4(in_color.rgb, 1);
    if (t != kNoTexture) c *= textureLod(PICTURE(t, s == 1 ? 1 : 0), in_uv, 0);
#ifndef TL
    if (t != kNoTexture && s == 2) c = vec4(in_color.rgb, 1) * texture(PICTURE(t, 2), in_uv);
#endif
#ifdef LINEAR
    c.rgb = to_linear(c.rgb);
#endif
#ifdef TL
    if (push.keep_alpha == 2) c.a = 0.55 * max(c.r, max(c.g, c.b)); // glowing text half covers what it glows over, so its colour survives bright ground
#endif
    out_color = vec4(c.rgb, keep ? c.a : 0);
}
