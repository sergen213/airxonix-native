#pragma once
#include <cstddef>
// Buffer layouts shared with shaders/common.glsl. Valid as scalar, std430 and std140 (Globals) layouts at once.
#include "common/materials.h"
#include "common/math.h"
#include "common/mesh.h"
#include "common/prepare.h"

namespace axy::render {
enum DrawFlag : uint32_t { kLit = 1, kBackdrop = 2, kInterface = 4, kKeepAlpha = 8, kRound = 16 /* one of Scene::spheres stands for it */ };
struct DrawData {
    Vec3 origin; float mix_now;
    Vec3 last_origin; float mix_last;
    uint32_t now, before, last_now, last_before;
    Vec3 rgb; uint32_t texture;
    uint32_t surface, flags, camera, first_index;
    float polish, glow;                         // as in SurfaceTag
    float pad[2]{};
};
static_assert(sizeof(DrawData) == 96);
struct CameraData { Mat4 view_projection; Vec3 position; float pad = 0; Vec3 toward_light; float strength; Vec3 right; float tan_x; Vec3 down; float tan_y; Vec3 forward; float ambient; };
struct LightData { Vec3 position; float radius; Vec3 color; float pad = 0; };
struct Globals {
    Mat4 view_projection, clean_view_projection, last_view_projection, cascade[2];
    float cascade_info[2][4];                   // texel size in world units, depth range
    Vec3 right; float tan_x;
    Vec3 down; float tan_y;
    Vec3 forward; float near_z;
    Vec3 position; float seconds;
    Vec3 toward_sun; float object_size;
    Vec3 sun_color; float ambient;
    Vec3 sky; float emissive;
    Vec3 horizon; float relief;
    Vec3 bounce; float exposure;
    float size[2], inv_size[2];
    float jitter[2]; uint32_t frame, light_count;
    float sun_size; int32_t shadow_taps; float reflect_level, water_seconds;
    uint32_t has_sun, has_ambient, has_reflection, material_level;
    int32_t texture_sampler; float mip_bias; uint32_t cascade_count, multisampled;
    Material materials[15];
    LightData lights[32];
    Scene::Sphere spheres[32];
    float mirror_area[3][4];                    // low x, low z, high x, high z
    float mirror_level[3][4];                   // height, reach
    uint32_t mirror_count, sphere_count, sphere_shadows, sphere_occlusion;
    uint32_t mirrors_traced /* by rays, so there are no views */, debug_view; float lowest /* point of any object */, pad;
};
static_assert(size_t(Surface::Count) == 15 && kMaxSpheres == 32 && kMaxMirrors == 3);
static_assert(offsetof(Globals, spheres) % 16 == 0 && offsetof(Globals, mirror_area) % 16 == 0 && sizeof(Globals) % 16 == 0);
} // namespace axy::render
