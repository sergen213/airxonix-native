#pragma once
// Buffer layouts shared with shaders/common.glsl. Valid as scalar, std430 and std140 (Globals) layouts at once.
#include "common/materials.h"
#include "common/math.h"
#include "common/mesh.h"
#include "common/prepare.h"

namespace axy::render {
enum DrawFlag : uint32_t { kLit = 1, kBackdrop = 2, kInterface = 4, kKeepAlpha = 8, kSkyKey = 16, kLeaves = 32 };
struct DrawData {
    Vec3 origin; float mix_now;
    Vec3 last_origin; float mix_last;
    uint32_t now, before, last_now, last_before;
    Vec3 rgb; uint32_t texture;
    uint32_t surface, flags, camera, first_index;
    float base;                                 // lowest point; leaves sway more the higher they are above it
    float pad[3]{};
};
static_assert(sizeof(DrawData) == 96);
struct CameraData { Mat4 view_projection; Vec3 position; float pad = 0; Vec3 toward_light; float strength; Vec3 right; float tan_x; Vec3 down; float tan_y; Vec3 forward; float ambient; };
struct LightData { Vec3 position; float radius; Vec3 color; float pad = 0; };
struct Globals {
    Mat4 view_projection, clean_view_projection, last_view_projection, cascade[2];
    float cascade_info[2][4];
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
    float sun_size; int32_t shadow_taps; float reflect_level, last_seconds;
    uint32_t has_sun, has_ambient, has_reflection, material_level;
    int32_t texture_sampler; float mip_bias; uint32_t wind, multisampled;
    Material materials[14];
    LightData lights[32];
};
static_assert(size_t(Surface::Count) == 14);
} // namespace axy::render
