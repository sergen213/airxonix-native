// Backdrops paint the sky in pure blue; it becomes a natural sky of the same brightness, for eyes and for traced rays.
void paint_sky(inout vec3 color, inout float shade, vec3 texel, vec3 tint, vec3 dir) {
    vec3 raw = to_srgb(texel);
    float key = smoothstep(0.12, 0.45, raw.b - 1.25 * max(raw.r, raw.g)), up = clamp(dir.y * 2.2, 0.0, 1.0);
    vec3 sky = mix(vec3(0.42, 0.62, 0.92), vec3(0.10, 0.27, 0.72), sqrt(up)) * raw.b * tint;
    color = mix(color, sky, key * 0.85);
    shade = mix(shade, sqrt(shade) * shade, key * 0.5);
}
// Microfacet response shared by the raster and the ray-traced shading. Light units: a white surface facing a light of
// intensity 1 has the value 1, so original texture colours keep their brightness.
float ggx(float nh, float a) { float a2 = a * a, d = nh * nh * (a2 - 1) + 1; return a2 / max(kPi * d * d, 1e-7); }
float visibility(float nv, float nl, float a) { return 0.5 / max(mix(2 * nl * nv, nl + nv, a), 1e-4); }
vec3 fresnel(vec3 f0, float vh) { return f0 + (1 - f0) * pow(clamp(1 - vh, 0.0, 1.0), 5.0); }
// Integrated response to a uniform environment (Karis' analytic fit).
vec3 environment_response(vec3 f0, float roughness, float nv) {
    const vec4 c0 = vec4(-1, -0.0275, -0.572, 0.022), c1 = vec4(1, 0.0425, 1.04, -0.04);
    vec4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    vec2 ab = vec2(-1.04, 1.04) * a004 + r.zw;
    return f0 * ab.x + ab.y;
}
struct Shade { vec3 albedo, f0, n, v, hue; float roughness, clearcoat, wrap, translucency; };
// Reflections over a saturated colour wash it out; giving them part of its hue keeps every item recognisable.
vec3 hue_of(vec3 albedo) { return mix(vec3(1), albedo / max(max(albedo.r, max(albedo.g, albedo.b)), 1e-4), 0.75); }
// One light of intensity `light` from direction l.
vec3 direct(Shade s, vec3 l, vec3 light, float spread) {
    float nl = dot(s.n, l), lit = clamp((nl + s.wrap) / sq(1 + s.wrap), 0.0, 1.0);
    vec3 color = s.albedo * lit;
    if (s.translucency > 0) color += s.albedo * s.translucency * (clamp(-nl, 0.0, 1.0) * 0.6 + pow(clamp(dot(s.v, -l), 0.0, 1.0), 4.0) * 0.8);
    if (nl > 0 && (s.f0.x > 0 || s.f0.y > 0 || s.f0.z > 0)) {
        vec3 h = normalize(l + s.v);
        float nv = max(dot(s.n, s.v), 1e-3), nh = clamp(dot(s.n, h), 0.0, 1.0), vh = clamp(dot(s.v, h), 0.0, 1.0);
        float a = clamp(sq(s.roughness) + spread, 0.002, 1.0);
        color += min(ggx(nh, a) * visibility(nv, nl, a) * fresnel(s.f0, vh) * nl * kPi, vec3(6)) * s.hue;
        if (s.clearcoat > 0) color += min(ggx(nh, 0.012 + spread) * visibility(nv, nl, 0.012 + spread) * fresnel(vec3(0.04), vh).x * nl * kPi, 8.0) * s.clearcoat;
    }
    return color * light;
}
