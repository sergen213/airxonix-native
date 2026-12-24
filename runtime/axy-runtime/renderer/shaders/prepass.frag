#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in vec2 in_light;
layout(location = 4) flat in uint in_draw;
layout(location = 5) in vec3 in_now;
layout(location = 6) in vec3 in_last;
layout(location = 0) out vec4 out_normal;       // octahedral normal, roughness, what the pixel needs (common.glsl)
layout(location = 1) out vec2 out_motion;       // uv now - uv then
void main() {
    Draw d = draws[in_draw];
    vec3 normal = normalize(in_normal);
    Material m = material_of(d);
    bool plain = (d.flags & kBackdrop) != 0 && d.surface != kGround || (d.flags & kLit) == 0;
    float reflective = plain ? 0 : m.reflect_scale * max(m.clearcoat, max(m.metal, 1 - m.roughness));
    float roughness = m.clearcoat > 0.3 ? min(m.roughness, 0.25) : m.roughness;
    float code = (d.flags & kRound) != 0 ? kRoundPixel : plain ? kPlain : mirrors(m) && mirror_at(in_position, normal) >= 0 ? (g.mirrors_traced != 0 ? kReflective : kOnMirror) : reflective > 0.45 ? kReflective : kPlain;
    out_normal = vec4(encode_normal(normal), plain ? 1 : roughness, code);
    out_motion = (in_now.xy / in_now.z - in_last.xy / in_last.z) * 0.5;
}
