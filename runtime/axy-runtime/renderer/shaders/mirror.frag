#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "surface.glsl"
// What a horizontal mirror plane sees of the scene: plain sun, ambient and point lights, no shadows, no gloss.
layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in vec2 in_light;
layout(location = 4) flat in uint in_draw;
PUSH { int index; int reversed; } push;
layout(location = 0) out vec4 out_color;        // colour times coverage, coverage
layout(location = 1) out float out_height;      // above the plane; 0 = nothing there
void main() {
    Draw d = draws[in_draw];
    vec3 albedo = to_linear(clamp(d.rgb, 0.0, 1.0));
    if (d.texture_id != kNoTexture) albedo *= texture(PICTURE_LIGHT(d.texture_id, g.texture_sampler), in_uv).rgb;
    float height = in_position.y - g.mirror_level[push.index].x;
    if (height < g.object_size * 0.01) discard;
    Material m = material_of(d);
    vec3 color;
    if ((d.flags & kLit) == 0) color = albedo * pow(clamp(in_light.x, 0.0, 1.0), 2.2) * (m.emission > 0 ? g.emissive * 1.25 : 1);
    else {
        vec3 n = normalize(in_normal);
        if (!gl_FrontFacing) n = -n;            // the underside of the board, seen from a plane below it
        Shade x = Shade(albedo, vec3(0), n, n, vec3(1), 1, 0, m.wrap);
        color = direct(x, g.toward_sun, g.sun_color, 0) + albedo * irradiance(n) * g.ambient;
        color *= pow(clamp(in_light.y, 0.0, 1.1), 2.2);
        for (uint i = 0; i < g.light_count; ++i) {
            vec3 l = g.lights[i].position - in_position;
            float r2 = dot(l, l), range = g.lights[i].radius;
            if (r2 >= range * range) continue;
            color += direct(x, l * inversesqrt(max(r2, 1e-12)), g.lights[i].color * point_light(r2, range), 0);
        }
        color += albedo * m.emission * g.emissive;
    }
    float coverage = 1 - smoothstep(0.25, 1.0, height / g.mirror_level[push.index].y);
    out_color = vec4(min(color, 8.0) * coverage, coverage);
    out_height = height;
}
