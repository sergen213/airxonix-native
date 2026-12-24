#include "api.glsl"
// Shared with the C++ side: common/scene_data.h.

const float kPi = 3.14159265;
const uint kNoTexture = 0xff;
const uint kLit = 1, kBackdrop = 2, kInterface = 4, kKeepAlpha = 8, kSkyKey = 16, kLeaves = 32;
const uint kGeneric = 0, kGround = 1, kSkin = 2, kEye = 3, kStone = 4, kFoliage = 5, kWood = 6, kFood = 7, kMetal = 8, kGlow = 9, kCreature = 10, kSky = 11, kWater = 12, kShadow = 13;

struct Vertex { vec3 pos; uint normal; vec2 uv; uint light; uint reserved; };
struct Draw {
    vec3 origin; float mix_now;
    vec3 last_origin; float mix_last;
    uint now, before, last_now, last_before;    // first vertices of the poses
    vec3 rgb; uint texture_id;                  // rgb as the engine multiplies it: display values
    uint surface, flags, camera, first_index;
    float base, pad0, pad1, pad2;
};
struct CameraData { mat4 view_proj; vec3 position; float pad0; vec3 toward_light; float strength; vec3 right; float tan_x; vec3 down; float tan_y; vec3 forward; float ambient; };
struct Material { float roughness, metal, specular, clearcoat, relief, grain, translucency, wrap, emission, wind, reflect_scale, unused; };
struct Light { vec3 position; float radius; vec3 color; float pad; };
struct ParticleData { vec3 position; float size; vec4 uv; vec3 rgb; uint texture_id; };
struct TlVertex { float x, y, z, rhw; uint color, specular; float u, v; };

UNIFORMS(0) Globals {
    mat4 view_proj, clean_view_proj, last_view_proj;
    mat4 cascade[2];                            // world to atlas position and depth
    vec4 cascade_info[2];                       // texel size in world units, depth range, unused
    vec3 right; float tan_x;
    vec3 down; float tan_y;
    vec3 forward; float near_z;
    vec3 position; float seconds;
    vec3 toward_sun; float object_size;         // typical size of an object, the scale for every screen-space radius
    vec3 sun_color; float ambient;
    vec3 sky; float emissive;
    vec3 horizon; float relief;
    vec3 bounce; float exposure;
    vec2 size, inv_size;                        // of the scene in pixels
    vec2 jitter; uint frame, light_count;
    float sun_size; int shadow_taps; float reflect_level; float last_seconds;
    uint has_sun, has_ambient, has_reflection, material_level;
    int texture_sampler; float mip_bias; uint wind_on; uint multisampled;
    Material materials[14];
    Light lights[32];
} g;
BUFFER(1) Vertices { Vertex vertices[]; };
BUFFER(2) Indices { uint indices[]; };
BUFFER(3) Draws { Draw draws[]; };
BUFFER(4) Cameras { CameraData cameras[]; };
BUFFER(5) Particles { ParticleData particles[]; };
BUFFER(8) TlVertices { TlVertex tl_vertices[]; };

vec3 to_linear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045))); }
vec3 to_srgb(vec3 c) { c = max(c, 0.0); return mix(c * 12.92, 1.055 * pow(c, vec3(1 / 2.4)) - 0.055, greaterThan(c, vec3(0.0031308))); }
float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
float sq(float x) { return x * x; }

vec3 unpack_normal(uint code) {
    vec2 p = unpackSnorm2x16(code);
    vec3 n = vec3(p, 1 - abs(p.x) - abs(p.y));
    if (n.z < 0) n.xy = (1 - abs(n.yx)) * mix(vec2(-1), vec2(1), greaterThanEqual(n.xy, vec2(0)));
    return normalize(n);
}
vec2 encode_normal(vec3 n) { // to 0..1
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    vec2 p = n.z >= 0 ? n.xy : (1 - abs(n.yx)) * mix(vec2(-1), vec2(1), greaterThanEqual(n.xy, vec2(0)));
    return p * 0.5 + 0.5;
}
vec3 decode_normal(vec2 e) {
    e = e * 2 - 1;
    vec3 n = vec3(e, 1 - abs(e.x) - abs(e.y));
    if (n.z < 0) n.xy = (1 - abs(n.yx)) * mix(vec2(-1), vec2(1), greaterThanEqual(n.xy, vec2(0)));
    return normalize(n);
}

// Screen position (pixels) and distance along the view axis to world space.
vec3 world_at(vec2 pixel, float distance) {
    vec2 ndc = pixel * g.inv_size * 2 - 1 - g.jitter;
    return g.position + distance * (g.forward + g.right * (ndc.x * g.tan_x) + g.down * (ndc.y * g.tan_y));
}
vec3 view_to_screen(vec3 world, mat4 m) { vec4 c = m * vec4(world, 1); return vec3((c.xy / c.w * 0.5 + 0.5), c.w); } // uv and distance

float gradient_noise(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
uint hash(uint x) { x = (x ^ 61u) ^ (x >> 16); x *= 9u; x ^= x >> 4; x *= 0x27d4eb2d; return x ^ (x >> 15); }
uint random_state;
void seed_random(uvec2 p, uint frame) { random_state = hash(p.x + hash(p.y + hash(frame))); }
float random() { random_state = random_state * 747796405u + 2891336453u; uint w = ((random_state >> ((random_state >> 28) + 4)) ^ random_state) * 277803737u; return float((w >> 22) ^ w) / 4294967296.0; }
vec2 random2() { return vec2(random(), random()); }

// Wind on foliage meshes: the root stands still. Purely cosmetic, in presentation time.
vec3 sway(vec3 pos, float base, float seconds) {
    float h = max(pos.y - base, 0.0), phase = pos.x * 37 + pos.z * 29;
    float gust = 0.65 + 0.35 * sin(seconds * 0.5 + phase * 0.15);
    return pos + vec3(sin(seconds * 1.5 + phase) + 0.35 * sin(seconds * 3.7 + phase * 2.3), 0, cos(seconds * 1.2 + phase * 1.3)) * (h * 0.09 * gust);
}

mat3 basis(vec3 n) {
    float s = n.z >= 0 ? 1 : -1, a = -1 / (s + n.z), b = n.x * n.y * a;
    return mat3(vec3(1 + s * n.x * n.x * a, s * b, -s * n.x), vec3(b, s + n.y * n.y * a, -n.y), n);
}

// What a mirror sees where nothing else is known: sky above, the surroundings at the horizon, lit ground below.
vec3 environment(vec3 d, float roughness) {
    float soft = 0.08 + roughness * 0.7;
    vec3 above = mix(g.horizon, g.sky, smoothstep(0.0, 0.35 + roughness, d.y));
    return mix(g.bounce, above, smoothstep(-soft, soft, d.y));
}
vec3 irradiance(vec3 n) { // paler than the sky itself, or every picture would turn blue in the shade
    vec3 c = mix(g.bounce, g.sky * 0.75 + g.horizon * 0.25, n.y * 0.5 + 0.5);
    return mix(vec3(luma(c)), c, 0.5);
}
