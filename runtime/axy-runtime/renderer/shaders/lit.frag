#version 460
#extension GL_GOOGLE_include_directive : enable
#include "common.glsl"
#include "surface.glsl"
// Lit world geometry in linear light. INTERFACE: 3D interface objects, shaded alone and written as display colour.
layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in vec2 in_light;
layout(location = 4) flat in uint in_draw;
layout(location = 0) out vec4 out_color;
#ifndef INTERFACE
layout(early_fragment_tests) in;
#endif
TEXTURE(0) depth_full;      // distance along the view axis, with mips
TEXTURE(1) sun_mask;        // visibility of the sun, occlusion by spheres
TEXTURE(2) ambient_tex;     // indirect light, occlusion
TEXTURE(3) reflection_tex;  // colour times confidence, confidence
TEXTURE(4) noise_tex;       // tiling: slope x, slope y, height, random

float height_of(vec4 c) { return dot(c.rgb, vec3(0.3, 0.6, 0.1)); }

// The screen-space results were computed for the front surface of each pixel, at full or half size. Takes the
// neighbours that belong to this surface.
vec4 screen_value(TEXTURE2D t, float distance, vec2 shift) { // shift: in pixels
    ivec2 size = textureSize(t, 0);
    bool full = size.x == int(g.size.x);
    vec2 at = (gl_FragCoord.xy + shift - 0.5) * (full ? 1.0 : 0.5); // a texel stands for the first pixel of its block
    if (full && g.multisampled == 0 && shift == vec2(0)) return texelFetch(t, ivec2(gl_FragCoord.xy), 0);
    ivec2 base = ivec2(floor(at));
    vec2 f = at - vec2(base);
    int level = full ? 0 : 1;
    vec4 sum = vec4(0); float weights = 0;
    for (int i = 0; i < 4; ++i) {
        ivec2 o = ivec2(i & 1, i >> 1), p = clamp(base + o, ivec2(0), size - 1);
        vec2 b = mix(1 - f, f, vec2(o));
        float z = texelFetch(depth_full, min(p, textureSize(depth_full, level) - 1), level).x;
        float w = (b.x * b.y + 0.02) / (1e-3 + abs(z - distance) / distance);
        sum += texelFetch(t, p, 0) * w; weights += w;
    }
    return sum / weights;
}

void main() {
    Draw d = draws[in_draw];
    Material m = material_of(d);
    CameraData camera = cameras[d.camera];
#ifdef INTERFACE
    vec3 eye = camera.position, toward_sun = camera.toward_light;
#else
    vec3 eye = g.position, toward_sun = g.toward_sun;
#endif
    vec3 to_eye = eye - in_position;
    float distance = gl_FragCoord.w > 0 ? 1 / gl_FragCoord.w : 1;
    vec3 v = normalize(to_eye);
    vec3 n = normalize(in_normal), smooth_normal = n;
    vec2 uv = in_uv;
    bool textured = d.texture_id != kNoTexture;
    uint t = d.texture_id;
    int s = g.texture_sampler;
    bool backdrop = (d.flags & kBackdrop) != 0;
    vec4 texel = vec4(1);
    vec2 dx = dFdx(uv) * exp2(g.mip_bias), dy = dFdy(uv) * exp2(g.mip_bias);
    if (textured) texel = textureGrad(PICTURE_LIGHT(t, s), uv, dx, dy);
    vec3 tint = to_linear(clamp(d.rgb, 0.0, 1.0));
    vec3 albedo = texel.rgb * tint;
    float shade = pow(clamp(in_light.x, 0.0, 1.0), 2.2), falloff = pow(clamp(in_light.y, 0.0, 1.1), 2.2);

    // Relief from the picture itself: bright is high.
    vec3 slope = vec3(0);
    if (g.material_level >= 3 && textured && m.relief > 0) {
        vec2 texel_size = 1 / vec2(PICTURE_SIZE(t));
        vec2 span = max(abs(dx) + abs(dy), texel_size);
        float h0 = height_of(textureGrad(PICTURE(t, s), uv, dx, dy));
        float hu = height_of(textureGrad(PICTURE(t, s), uv + vec2(span.x, 0), dx, dy)) - h0;
        float hv = height_of(textureGrad(PICTURE(t, s), uv + vec2(0, span.y), dx, dy)) - h0;
        vec3 px = dFdx(in_position), py = dFdy(in_position);
        vec3 r1 = cross(py, n), r2 = cross(n, px);
        vec2 du = dFdx(uv), dv = dFdy(uv);
        vec3 tangent = r1 * du.x + r2 * dv.x, bitangent = r1 * du.y + r2 * dv.y; // screen-derivative cotangent frame
        float scale = inversesqrt(max(max(dot(tangent, tangent), dot(bitangent, bitangent)), 1e-30));
        float fade = clamp(1.5 * min(texel_size.x / span.x, texel_size.y / span.y), 0.0, 1.0);
        slope = (tangent * hu + bitangent * hv) * scale * m.relief * g.relief * fade * 1.6;
    }
    if (g.material_level >= 3 && m.grain > 0) { // structure finer than the picture, fixed in the world
        vec3 w = abs(n);
        vec2 p = w.y > max(w.x, w.z) ? in_position.xz : w.x > w.z ? in_position.zy : in_position.xy;
        vec3 ta = w.y > max(w.x, w.z) ? vec3(1, 0, 0) : w.x > w.z ? vec3(0, 0, 1) : vec3(1, 0, 0);
        vec3 tb = w.y > max(w.x, w.z) ? vec3(0, 0, 1) : vec3(0, 1, 0);
        float scale = 1 / (g.object_size * 1.2);
        vec4 a = texture(TILED(noise_tex), p * scale), b = texture(TILED(noise_tex), p.yx * scale * 3.7 + 0.31);
        vec2 grain = ((a.xy - 0.5) * 2 + (b.xy - 0.5) * 1.6) * m.grain * g.relief;
        slope += (ta * grain.x + tb * grain.y) * 0.9;
        albedo *= clamp(1 + ((a.z - 0.5) * 0.7 + (b.z - 0.5) * 1.1) * m.grain * g.relief, 0.4, 1.6);
    }
    n = normalize(n - (slope - n * dot(slope, n)));

#ifndef INTERFACE
    if (backdrop && d.surface != kGround) { // painted surroundings keep their painted light
        out_color = vec4(albedo * (shade + d.glow * g.emissive), 0);
        return;
    }
#endif
    if ((d.flags & kLit) == 0) {
        float boost = d.surface == kGlow || m.emission > 0 ? g.emissive * 1.25 : 1;
        vec3 color = albedo * shade * boost;
#ifdef INTERFACE
        color = to_srgb(albedo * shade);
#endif
        out_color = vec4(color, (d.flags & kKeepAlpha) != 0 ? texel.a : 0);
        return;
    }

    Shade x;
    x.v = v; x.n = n;
    if (dot(n, v) < 0.02) x.n = normalize(n + v * (0.02 - dot(n, v)));
    x.wrap = m.wrap;
    bool specular = g.material_level >= 1;
    x.roughness = m.roughness; x.clearcoat = specular ? m.clearcoat : 0;
    float metal = specular ? m.metal : 0;
    if (textured && g.material_level >= 2) x.roughness = clamp(x.roughness + (0.25 - luma(texel.rgb)) * 0.25, 0.06, 1.0); // dark spots of a picture are its gaps
    x.f0 = specular ? mix(vec3(m.specular), albedo, metal) : vec3(0);
    x.albedo = albedo * (1 - metal * 0.75);
    x.hue = hue_of(albedo);

    float shadow = 1;
    vec4 surroundings = vec4(0, 0, 0, 1), mirror = vec4(0);
    float open_to_sky = 1;                      // what spheres leave free
#ifndef INTERFACE
    if (g.has_sun != 0) { // the soft terminator of wrapped light lies outside of what a shadow can tell
        vec2 light = screen_value(sun_mask, distance, vec2(0)).rg;
        shadow = light.r; open_to_sky = light.g;
        if (m.wrap > 0) shadow = mix(1.0, shadow, smoothstep(0.0, 0.12, dot(x.n, toward_sun)));
    }
    if (g.has_ambient != 0) surroundings = screen_value(ambient_tex, distance, vec2(0));
#endif
    float ao = surroundings.a * open_to_sky;
    vec3 color = direct(x, toward_sun, g.sun_color * shadow, sq(g.sun_size) * 0.25);
    vec3 occlusion = max(vec3(ao), ((ao * (2.0404 * x.albedo - 0.3324) - 4.7951 * x.albedo + 0.6417) * ao + 2.7552 * x.albedo + 0.6903) * ao); // light between bright surfaces
    color += x.albedo * (irradiance(x.n) * g.ambient * occlusion + surroundings.rgb);
    if (specular) {
        float nv = clamp(dot(x.n, v), 0.0, 1.0);
        vec3 r = reflect(-v, x.n);
        vec3 scene = environment(r, x.roughness) * g.ambient * 1.3;
        float open = clamp(pow(nv + ao, exp2(-16 * x.roughness - 1)) - 1 + ao, 0.0, 1.0); // occlusion of the reflected cone
        scene *= open;
        vec3 coat_scene = environment(r, 0.1) * g.ambient * 1.3 * open;
#ifndef INTERFACE
        if (g.has_reflection != 0 && g.reflect_level > 0) {
            // A mirror plane is blurred by its roughness already; its picture is bent by the relief of the surface.
            bool planar = g.mirror_count > 0 && mirrors(m) && mirror_at(in_position, smooth_normal) >= 0;
            vec3 bend = x.n - smooth_normal;
            vec2 shift = planar ? vec2(dot(bend, g.right) / g.tan_x, dot(bend, g.down) / g.tan_y) * g.size * (g.object_size * 0.35 / distance) : vec2(0);
            mirror = screen_value(reflection_tex, distance, shift);
            mirror *= planar ? 1 : 1 - smoothstep(0.35, 0.7, x.roughness) * (1 - clamp(x.clearcoat * 2, 0.0, 1.0));
            if (planar) scene *= kPlaneSurroundings;
            scene = scene * (1 - mirror.a) + mirror.rgb;
            coat_scene = coat_scene * (1 - mirror.a) + mirror.rgb;
        }
#endif
        float strength = m.reflect_scale * g.reflect_level;
        color += scene * environment_response(x.f0, x.roughness, nv) * x.hue * strength;
        if (x.clearcoat > 0) color = color * (1 - 0.3 * x.clearcoat * pow(1 - nv, 5.0)) + coat_scene * (0.012 + 0.9 * pow(1 - nv, 5.0)) * mix(x.hue, vec3(1), 0.3) * x.clearcoat * strength;
    }
#ifdef INTERFACE
    color = to_srgb(min(color, 1.6) / (1 + max(max(color.r, max(color.g, color.b)) - 1, 0.0) * 0.6));
    out_color = vec4(color, 0);
    return;
#else
    color *= falloff;
    for (uint i = 0; i < g.light_count; ++i) {
        vec3 l = g.lights[i].position - in_position;
        float r2 = dot(l, l), range = g.lights[i].radius;
        if (r2 >= range * range) continue;
        color += direct(x, l * inversesqrt(max(r2, 1e-12)), g.lights[i].color * point_light(r2, range) * mix(ao, 1.0, 0.4), 0.01);
    }
    color += x.albedo * m.emission * g.emissive;
    out_color = vec4(color, 0);
#endif
}
