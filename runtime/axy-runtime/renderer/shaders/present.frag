#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "display.glsl"
// Puts the scene and the interface layer together. The layer holds display colours; its alpha says how much of the
// scene shows through, so additive draws look as they did when they were blended into the original's frame buffer.
layout(location = 0) in vec2 in_uv;
layout(location = 0) out vec4 out_color;
TEXTURE(0) scene;
TEXTURE(1) layer;
PUSH { vec4 inside; int has_scene, hdr; float ui_nits, white_nits; int dither, levels; } push; // inside: the part of the picture that is certainly covered
void main() {
    vec4 over = nearest(layer, clamp(in_uv, push.inside.xy, push.inside.zw));
    vec3 below = vec3(0);
    if (push.has_scene != 0) {
        vec2 ratio = vec2(textureSize(scene, 0)) / vec2(textureSize(layer, 0));
        if (ratio.x > 1.05) {                   // supersampled: average the area of the pixel
            vec2 span = 0.25 / vec2(textureSize(layer, 0));
            for (int i = 0; i < 4; ++i) below += textureLod(SMOOTH(scene), in_uv + span * vec2((i & 1) * 2 - 1, (i & 2) - 1), 0).rgb * 0.25;
        } else below = textureLod(SMOOTH(scene), in_uv, 0).rgb;
    }
    vec3 c;
    if (push.hdr != 0) {
        vec3 nits = pq_to_nits(below) * over.a + to_2020(to_linear(clamp(over.rgb, 0.0, 1.0))) * push.ui_nits;
        c = pq(nits);
    } else c = below * over.a + over.rgb;
    if (push.dither != 0) {
        float a = gradient_noise(gl_FragCoord.xy), b = gradient_noise(gl_FragCoord.yx + 31.7);
        c += (a + b - 1) / float(push.levels) * over.a * step(0.002, below.g + below.r + below.b);
    }
    out_color = vec4(c, 1);
}
