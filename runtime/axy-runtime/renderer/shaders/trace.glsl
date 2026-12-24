// Ray tracing, from a compute shader with ray queries or from a ray generation shader (RAY_PIPELINE). Variants: SUN (soft shadows), AMBIENT (occlusion and one bounce), REFLECT.
#ifndef RAY_PIPELINE
layout(local_size_x = 8, local_size_y = 8) in;
#endif
layout(set = 1, binding = 14) uniform accelerationStructureEXT world;
layout(set = 1, binding = 0) uniform texture2D depth_tex;
layout(set = 1, binding = 1) uniform texture2D normal_tex;
layout(set = 1, binding = 2) uniform texture2D raster;       // AMBIENT: raster result whose missing half is kept
layout(set = 1, binding = 10) uniform writeonly image2D target;
layout(push_constant) uniform Push { int samples, div, occlusion, bounce; float radius, reach; uint seed; int shadowed_hits; } push;
const uint kCasters = 1, kFloor = 2, kSurroundings = 4, kSpheres = 8; // kSpheres: objects whose shadow and occlusion are computed exactly in sun.comp

struct Hit { bool any, round; float t; vec3 radiance; };
struct Found { uint instance, triangle; vec2 barycentrics; float t; };   // t < 0: nothing
#ifdef RAY_PIPELINE
layout(location = 0) rayPayloadEXT Found payload;
Found shoot(vec3 from, vec3 dir, float reach, uint mask, uint flags) {
    payload.t = -1;
    traceRayEXT(world, flags | gl_RayFlagsOpaqueEXT, mask, 0, 0, 0, from, 0, dir, reach, 0);
    return payload;
}
#else
Found shoot(vec3 from, vec3 dir, float reach, uint mask, uint flags) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, world, flags | gl_RayFlagsOpaqueEXT, mask, from, 0, dir, reach);
    while (rayQueryProceedEXT(q)) {}
    if (rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT) return Found(0, 0, vec2(0), -1);
    return Found(uint(rayQueryGetIntersectionInstanceCustomIndexEXT(q, true)), uint(rayQueryGetIntersectionPrimitiveIndexEXT(q, true)), rayQueryGetIntersectionBarycentricsEXT(q, true), rayQueryGetIntersectionTEXT(q, true));
}
#endif
bool blocked(vec3 from, vec3 dir, float reach, uint mask) { return shoot(from, dir, reach, mask, gl_RayFlagsTerminateOnFirstHitEXT).t >= 0; }
Hit closest(vec3 from, vec3 dir, float reach, uint mask, float lod) {
    Found f = shoot(from, dir, reach, mask, 0);
    if (f.t < 0) return Hit(false, false, reach, vec3(0));
    Draw d = draws[f.instance];
    uint tri = d.first_index + f.triangle * 3;
    vec2 bc = f.barycentrics;
    float t = f.t;
    vec3 w = vec3(1 - bc.x - bc.y, bc), n = vec3(0); vec2 uv = vec2(0), light = vec2(0);
    for (int k = 0; k < 3; ++k) {
        Vertex v = vertices[d.now + indices[tri + k]];
        n += unpack_normal(v.normal) * w[k]; uv += v.uv * w[k]; light += unpackHalf2x16(v.light) * w[k];
    }
    n = normalize(n);
    vec3 tint = to_linear(clamp(d.rgb, 0.0, 1.0)), texel = vec3(1);
    if (d.texture_id != kNoTexture) texel = textureLod(sampler2D(textures[nonuniformEXT(d.texture_id * 2 + 1)], samplers[5]), uv, lod).rgb;
    vec3 albedo = texel * tint;
    if ((d.flags & kLit) == 0 || (d.flags & kBackdrop) != 0 && d.surface != kGround) {
        float shade = pow(clamp(light.x, 0.0, 1.0), 2.2);
        // Surroundings count as much as the environment term they replace.
        return Hit(true, false, t, albedo * shade * ((d.flags & kBackdrop) != 0 ? clamp(g.ambient * 1.3, 0.0, 1.0) : 1));
    }
    if (dot(n, dir) > 0) n = -n;
    float nl = max(dot(n, g.toward_sun), 0.0);
    vec3 at = from + dir * t + n * g.object_size * 0.01;
    if (nl > 0 && push.shadowed_hits != 0 && blocked(at, g.toward_sun, g.object_size * 60, kCasters | kSpheres)) nl = 0;
    return Hit(true, (d.flags & kRound) != 0, t, albedo * (g.sun_color * nl + irradiance(n) * g.ambient + d.glow * g.emissive) * pow(clamp(light.y, 0.0, 1.1), 2.2));
}
void main() {
    ivec2 p = ivec2(INVOCATION.xy);
    if (any(greaterThanEqual(p, imageSize(target)))) return;
    ivec2 full = min(p * push.div, ivec2(g.size) - 1);
    float z = texelFetch(depth_tex, full, 0).x;
    vec4 nr = texelFetch(normal_tex, full, 0);
    seed_random(uvec2(p), push.seed);
    vec3 pos = world_at(vec2(full) + 0.5, z), n = decode_normal(nr.xy);
    vec3 from = pos + n * (z * 0.0012 + g.object_size * 0.012);
#if defined(SUN)
    float lit = 1;
    if (!beyond(z, pos)) {
        if (dot(n, g.toward_sun) <= 0) lit = 0;
        else {
            float open = 0; mat3 b = basis(g.toward_sun);
            for (int i = 0; i < push.samples; ++i) {
                vec2 r = random2(); float a = r.x * 2 * kPi, s = sqrt(r.y) * g.sun_size;
                if (!blocked(from, normalize(b * vec3(cos(a) * s, sin(a) * s, 1)), push.reach, kCasters)) ++open;
            }
            lit = open / float(push.samples);
        }
    }
    imageStore(target, p, vec4(lit));
#elif defined(AMBIENT)
    vec4 result = texelFetch(raster, min(p, textureSize(raster, 0) - 1), 0);
    if (!beyond(z, pos)) {
        float open = 0; vec3 light = vec3(0); mat3 b = basis(n);
        for (int i = 0; i < push.samples; ++i) {
            vec2 r = random2(); float a = r.x * 2 * kPi, s = sqrt(r.y);
            vec3 dir = b * vec3(cos(a) * s, sin(a) * s, sqrt(1 - r.y));
            if (push.bounce != 0) {
                Hit h = closest(from, dir, push.reach, kCasters | kFloor | kSurroundings | kSpheres, 3);
                open += h.any && !h.round ? clamp(h.t / push.radius, 0.0, 1.0) : 1;
                if (h.any) light += min(h.radiance, 2.0) * (1 - clamp(h.t / (push.radius * 2.5), 0.0, 1.0)); // the rest is in the ambient light
            } else open += blocked(from, dir, push.radius * random(), kCasters | kFloor) ? 0 : 1;
        }
        if (push.occlusion != 0) result.a = open / float(push.samples);
        if (push.bounce != 0) result.rgb = light / float(push.samples);
    } else result = vec4(0, 0, 0, 1);
    imageStore(target, p, result);
#else
    vec4 result = vec4(0);
    if (z < 900 && reflects(nr.a)) {
        vec3 v = normalize(g.position - pos); float sum = 0, surroundings = g.ambient * 1.3 * (mirror_at(pos, n) >= 0 ? kPlaneSurroundings : 1);
        for (int i = 0; i < push.samples; ++i) {
            vec2 r = random2(); float a = sq(nr.z) * 0.5, phi = r.x * 2 * kPi, c = sqrt((1 - r.y) / (1 + (a * a - 1) * r.y)), s = sqrt(max(1 - c * c, 0.0));
            vec3 h = basis(n) * vec3(cos(phi) * s, sin(phi) * s, c), dir = reflect(-v, h);
            if (dot(dir, n) <= 0) continue;
            Hit hit = closest(from, dir, push.reach, kCasters | kFloor | kSurroundings | kSpheres, nr.z * 4);
            result += vec4(hit.any ? min(hit.radiance, 4.0) : environment(dir, nr.z) * surroundings, 1);
            ++sum;
        }
        if (sum > 0) result /= sum;
    }
    imageStore(target, p, result);
#endif
}
