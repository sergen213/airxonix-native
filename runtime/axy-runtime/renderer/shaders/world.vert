#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
// Draws one mesh between two poses. Variants: CLASSIC (original vertex light), PREPASS (adds motion), SHADOW,
// MIRROR (seen in a horizontal plane), default lit.
PUSH { int index; int reversed; } push;    // of the cascade or the mirror
invariant gl_Position;
#ifdef CLASSIC
layout(location = 0) out vec4 out_color;
layout(location = 1) out vec2 out_uv;
layout(location = 2) flat out uint out_draw;
#elif !defined(SHADOW)
layout(location = 0) out vec3 out_position;
layout(location = 1) out vec3 out_normal;
layout(location = 2) out vec2 out_uv;
layout(location = 3) out vec2 out_light;    // original light, falloff
layout(location = 4) flat out uint out_draw;
#ifdef PREPASS
layout(location = 5) out vec3 out_now;
layout(location = 6) out vec3 out_last;
#endif
#endif

void main() {
    Draw d = draws[INSTANCE_INDEX];
    Vertex a = vertices[d.now + VERTEX_INDEX];
    vec3 pos = a.pos;
    Vertex b = a;
    if (d.now != d.before) { b = vertices[d.before + VERTEX_INDEX]; pos = mix(b.pos, a.pos, d.mix_now); }
    pos += d.origin;
#ifdef SHADOW
    vec4 p = g.cascade[push.index] * vec4(pos, 1);
    gl_Position = vec4(p.x * 2 * float(g.cascade_count) - float(1 + 2 * push.index), p.y * 2 - 1, p.z, 1);
#else
    CameraData c = cameras[d.camera];
#ifdef CLASSIC
    gl_Position = c.view_proj * vec4(pos, 1);
    vec2 light = mix(unpackHalf2x16(b.light), unpackHalf2x16(a.light), d.mix_now);
    out_color = vec4(clamp(light.x, 0.0, 1.0) * d.rgb, 1);
    out_uv = a.uv;
    out_draw = INSTANCE_INDEX;
#else
#ifdef MIRROR // turned left to right as well, so that triangles keep their facing
    gl_Position = g.view_proj * vec4(pos.x, 2 * g.mirror_level[push.index].x - pos.y, pos.z, 1);
    gl_Position.x = -gl_Position.x;
#else
    gl_Position = (d.flags & kInterface) != 0 ? c.view_proj * vec4(pos, 1) : g.view_proj * vec4(pos, 1);
#endif
    // Surroundings lie behind everything, whatever distance their few large polygons claim.
    if (painted(d)) gl_Position.z = gl_Position.w * 1e-7;
    out_position = pos;
    out_normal = unpack_normal(a.normal);
    out_light = unpackHalf2x16(a.light);
    if (d.now != d.before) {
        out_normal = mix(unpack_normal(b.normal), out_normal, d.mix_now);
        out_light = mix(unpackHalf2x16(b.light), out_light, d.mix_now);
    }
    out_uv = mix(b.uv, a.uv, d.mix_now);
    out_draw = INSTANCE_INDEX;
#ifdef PREPASS
    vec3 last = mix(vertices[d.last_before + VERTEX_INDEX].pos, vertices[d.last_now + VERTEX_INDEX].pos, d.mix_last) + d.last_origin;
    out_now = (g.clean_view_proj * vec4(pos, 1)).xyw;
    out_last = (g.last_view_proj * vec4(last, 1)).xyw;
#endif
#endif
#endif
}
