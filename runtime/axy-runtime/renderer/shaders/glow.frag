#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
// Additive draws and particles over the lit scene. PARTICLE: fades where the quad cuts through something. MIRROR: as seen
// in a horizontal plane.
#ifdef PARTICLE
layout(location = 0) in vec4 in_color;
layout(location = 1) in vec2 in_uv;
layout(location = 2) flat in uint in_texture;
layout(location = 3) in float in_distance;
layout(location = 4) flat in float in_size;
layout(location = 5) in vec2 in_corner;
layout(location = 6) in float in_height;
PUSH { uint camera; uint enhanced; int index; } push;
TEXTURE(0) depth_full;
#else
layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in vec2 in_light;
layout(location = 4) flat in uint in_draw;
PUSH { int index; int reversed; } push;
#endif
#ifdef MIRROR
layout(location = 1) out float out_height;
float faded(float y) { // reflections end at the plane and at the height where they have faded
    float height = y - g.mirror_level[push.index].x;
    out_height = 0;
    return height <= 0 ? 0 : 1 - smoothstep(0.25, 1.0, height / g.mirror_level[push.index].y);
}
#else
float faded(float y) { return 1; }
#endif
layout(location = 0) out vec4 out_color;
// The original adds display values, which shows even over bright ground. Added as true light the same colour would vanish
// there, so it is converted with a flatter curve.
vec3 light_of(vec3 display) { return pow(max(display, 0.0), vec3(1.5)) * 1.25; }
void main() {
#ifdef PARTICLE
    vec3 c = in_color.rgb;
    if (in_texture != kNoTexture) c *= texture(PICTURE(in_texture, g.texture_sampler), in_uv).rgb;
    c = light_of(c);
#ifndef MIRROR
    if (push.enhanced >= 2) {
        float behind = texelFetch(depth_full, ivec2(gl_FragCoord.xy), 0).x;
        c *= clamp((behind - in_distance) / max(in_size * 0.6, 1e-6), 0.0, 1.0);
    }
#endif
    if (push.enhanced >= 3) c *= 1 + 1.2 * exp(-dot(in_corner, in_corner) * 5); // hot core
    out_color = vec4(c * g.emissive * 1.15 * faded(in_height), 0);
#else
    Draw d = draws[in_draw];
    vec3 c = clamp(d.rgb, 0.0, 1.0) * clamp(in_light.x, 0.0, 1.0);
    if (d.texture_id != kNoTexture) c *= texture(PICTURE(d.texture_id, g.texture_sampler), in_uv).rgb;
    c = light_of(c);
    if (g.material_level >= 2) { // shells are brighter where the eye looks along them
        float size = length(in_normal);         // flat glows have no usable normal
        float rim = 1 - abs(dot(in_normal / max(size, 1e-3), normalize(g.position - in_position)));
        c *= mix(1.0, 0.75 + 1.1 * rim * rim, clamp(size * 2 - 1, 0.0, 1.0));
    }
    out_color = vec4(c * g.emissive * faded(in_position.y), 0);
#endif
}
