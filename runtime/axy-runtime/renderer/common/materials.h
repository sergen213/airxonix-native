#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include "renderer/renderer.h"

namespace axy::render {
// Surface response per material class; matches `Material` in shaders/common.glsl.
struct Material {
    float roughness, metal, specular /* reflectance at normal incidence */, clearcoat;
    float relief;                               // strength of the normal detail derived from the picture
    float grain;                                // strength of the procedural micro structure, in world space
    float wrap;                                 // softness of the shadow side
    float emission;                             // own light, as a fraction of the surface colour
    float reflect;                              // scales environment, mirror and screen-space reflections
    float unused[3]{};
};
static_assert(sizeof(Material) == 48);

constexpr std::array<Material, size_t(Surface::Count)> kMaterials = [] {
    std::array<Material, size_t(Surface::Count)> m{};
    const auto set = [&](Surface s, Material x) { m[size_t(s)] = x; };
    //                             rough  metal  spec   coat   relief grain  wrap   emit   refl
    set(Surface::Generic,         {0.55f, 0.00f, 0.040f, 0.00f, 0.5f, 0.0f, 0.15f, 0.f, 0.8f});
    set(Surface::Ground,          {0.46f, 0.00f, 0.040f, 0.00f, 2.2f, 0.15f, 0.0f, 0.f, 0.36f}); // open floor: a little glossy, but below the limit of mirrors(), whose view costs more than it shows; ...
    set(Surface::Block,           {0.80f, 0.00f, 0.040f, 0.00f, 6.0f, 0.2f, 0.05f, 0.f, 0.3f});  // ... raised blocks are matt, so that they differ in more than colour
    set(Surface::Frame,           {0.42f, 0.00f, 0.045f, 0.10f, 1.0f, 0.1f, 0.05f, 0.f, 0.8f});
    set(Surface::Ball,            {0.24f, 0.00f, 0.045f, 0.85f, 0.1f, 0.0f, 0.15f, 0.f, 1.0f});
    set(Surface::Vehicle,         {0.34f, 0.20f, 0.060f, 0.45f, 0.3f, 0.0f, 0.10f, 0.f, 0.9f});
    set(Surface::Mine,            {0.62f, 0.00f, 0.040f, 0.00f, 0.8f, 0.2f, 0.10f, 0.f, 0.5f});
    set(Surface::Bonus,           {0.34f, 0.00f, 0.045f, 0.35f, 0.3f, 0.0f, 0.15f, 0.f, 0.9f});
    set(Surface::Glow,            {1.00f, 0.00f, 0.000f, 0.00f, 0.0f, 0.0f, 0.00f, 1.f, 0.0f});
    set(Surface::Backdrop,        {1.00f, 0.00f, 0.000f, 0.00f, 0.0f, 0.0f, 0.00f, 0.f, 0.0f});
    set(Surface::Water,           {0.36f, 0.00f, 0.050f, 0.00f, 1.7f, 0.0f, 0.00f, 0.f, 1.0f});
    set(Surface::Label,           {0.50f, 0.00f, 0.045f, 0.15f, 0.4f, 0.0f, 0.15f, 0.f, 0.7f});
    set(Surface::InterfaceMetal,  {0.30f, 0.80f, 0.500f, 0.00f, 0.3f, 0.0f, 0.05f, 0.f, 1.0f});
    set(Surface::InterfaceStone,  {0.60f, 0.00f, 0.040f, 0.20f, 0.8f, 0.1f, 0.10f, 0.f, 0.6f});
    set(Surface::Shadow,          {1.00f, 0.00f, 0.000f, 0.00f, 0.0f, 0.0f, 0.00f, 0.f, 0.0f});
    return m;
}();

// SurfaceTag::polish applied; the same arithmetic as material_of() in shaders/common.glsl.
constexpr Material polished(Material m, float polish) {
    if (polish > 0) {
        m.roughness = std::lerp(m.roughness, std::min(m.roughness, 0.10f), polish);
        m.specular = std::lerp(m.specular, std::max(m.specular, 0.13f), polish);
        m.reflect = std::lerp(m.reflect, 1.f, polish);
        m.relief *= 1 - 0.6f * polish; m.grain *= 1 - polish;
    } else {
        m.roughness = std::lerp(m.roughness, 1.f, -polish);
        m.clearcoat *= 1 + polish; m.reflect *= 1 + polish;
    }
    return m;
}
// Whether a flat surface shows more than a faint shine of what stands on it.
constexpr bool mirrors(const Material& m) { return m.reflect * (m.clearcoat > 0.3f ? 1.f : 1 - m.roughness) > 0.2f; }
} // namespace axy::render
