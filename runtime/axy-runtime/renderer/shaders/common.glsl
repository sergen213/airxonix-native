#include "api.glsl"
// Shared with the C++ side: common/scene_data.h.

const float kPi = 3.14159265;
const uint kNoTexture = 0xff;
const uint kLit = 1, kBackdrop = 2, kInterface = 4, kKeepAlpha = 8, kRound = 16;
const uint kGround = 1, kGlow = 8, kWater = 10;             // of enum class Surface

// enum class DebugView
const uint kViewAlbedo = 1, kViewNormals = 2, kViewWireframe = 3, kViewOcclusion = 4, kViewSunShadow = 5, kViewIndirect = 6, kViewReflections = 7, kViewLights = 8, kViewDepth = 9;

struct Vertex { vec3 pos; uint normal; vec2 uv; uint light; uint reserved; };
struct Draw {
    vec3 origin; float mix_now;
    vec3 last_origin; float mix_last;
    uint now, before, last_now, last_before;    // first vertices of the poses
    vec3 rgb; uint texture_id;                  // rgb as the engine multiplies it: display values
    uint surface, flags, camera, first_index;
    float polish, glow, pad0, pad1;
};
struct CameraData { mat4 view_proj; vec3 position; float pad0; vec3 toward_light; float strength; vec3 right; float tan_x; vec3 down; float tan_y; vec3 forward; float ambient; };
struct Material { float roughness, metal, specular, clearcoat, relief, grain, wrap, emission, reflect_scale, unused0, unused1, unused2; };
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
    float sun_size; int shadow_taps; float reflect_level; float water_seconds;
    uint has_sun, has_ambient, has_reflection, material_level;
    int texture_sampler; float mip_bias; uint cascade_count; uint multisampled;
    Material materials[15];
    Light lights[32];
    vec4 spheres[32];                           // centre, radius
    vec4 mirror_area[3];                        // low x, low z, high x, high z
    vec4 mirror_level[3];                       // height, height above it at which reflections have faded
    uint mirror_count, sphere_count, sphere_shadows, sphere_occlusion;
    uint mirrors_traced, debug_view; float lowest, pad;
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

// Sky, or water far below all objects: nothing there needs occlusion, bounced light or traced shadows.
bool beyond(float z, vec3 world) { return z > 900 || world.y < g.lowest; }

float gradient_noise(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
uint hash(uint x) { x = (x ^ 61u) ^ (x >> 16); x *= 9u; x ^= x >> 4; x *= 0x27d4eb2d; return x ^ (x >> 15); }
uint random_state;
void seed_random(uvec2 p, uint frame) { random_state = hash(p.x + hash(p.y + hash(frame))); }
float random() { random_state = random_state * 747796405u + 2891336453u; uint w = ((random_state >> ((random_state >> 28) + 4)) ^ random_state) * 277803737u; return float((w >> 22) ^ w) / 4294967296.0; }
vec2 random2() { return vec2(random(), random()); }

// The same arithmetic as polished() and mirrors() in common/materials.h.
Material material_of(Draw d) {
    Material m = g.materials[d.surface];
    float p = d.polish;
    if (p > 0) {
        m.roughness = mix(m.roughness, min(m.roughness, 0.10), p);
        m.specular = mix(m.specular, max(m.specular, 0.13), p);
        m.reflect_scale = mix(m.reflect_scale, 1.0, p);
        m.relief *= 1 - 0.6 * p; m.grain *= 1 - p;
    } else {
        m.roughness = mix(m.roughness, 1.0, -p);
        m.clearcoat *= 1 + p; m.reflect_scale *= 1 + p;
    }
    m.emission += d.glow;
    return m;
}
// An even shine over a whole floor would only wash out its colour, so a mirror plane shows less of the surroundings.
const float kPlaneSurroundings = 0.4;
bool mirrors(Material m) { return m.reflect_scale * (m.clearcoat > 0.3 ? 1.0 : 1 - m.roughness) > 0.2; }
// Index of the mirror plane that a point with normal n lies on, or -1.
int mirror_at(vec3 pos, vec3 n) {
    for (uint i = 0; i < g.mirror_count; ++i) {
        vec4 area = g.mirror_area[i];
        if (n.y > 0.8 && abs(pos.y - g.mirror_level[i].x) < g.object_size * 0.06 && all(greaterThan(pos.xz, area.xy)) && all(lessThan(pos.xz, area.zw))) return int(i);
    }
    return -1;
}
// Surroundings with nothing but their painted light.
bool painted(Draw d) { return (d.flags & kBackdrop) != 0 && d.surface != kGround && d.surface != kWater; }
// The normal target's alpha says what a pixel needs: 0 = nothing, 1/3 = lies on a mirror plane, 2/3 = round object, 1 = anything else that reflects.
const float kPlain = 0, kOnMirror = 1.0 / 3, kRoundPixel = 2.0 / 3, kReflective = 1;
bool reflects(float code) { return code > 0.5; }
bool is_round(float code) { return code > 0.5 && code < 0.8; }
bool on_mirror(float code) { return code > 0.2 && code < 0.5; }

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
