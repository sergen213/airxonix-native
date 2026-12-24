#pragma once
#include <array>
#include "renderer/renderer.h"

namespace axy::render {
// Surface response per material class; matches `Material` in shaders/common.glsl.
struct Material {
    float roughness, metal, specular /* reflectance at normal incidence */, clearcoat;
    float relief;                               // strength of the normal detail derived from the picture
    float grain;                                // strength of the procedural micro structure, in world space
    float translucency, wrap;                   // light through the surface; softness of the shadow side
    float emission, wind, reflect, unused;      // reflect scales environment and screen-space reflections
};
static_assert(sizeof(Material) == 48);

constexpr std::array<Material, size_t(Surface::Count)> kMaterials = [] {
    std::array<Material, size_t(Surface::Count)> m{};
    const auto set = [&](Surface s, Material x) { m[size_t(s)] = x; };
    //                          rough metal  spec  coat  relief grain trans wrap  emit wind  refl
    set(Surface::Generic,      {0.55f, 0.f, 0.040f, 0.0f, 0.5f, 0.0f, 0.f, 0.15f, 0.f, 0.f, 0.8f, 0});
    set(Surface::Ground,       {0.92f, 0.f, 0.030f, 0.0f, 1.0f, 1.0f, 0.f, 0.00f, 0.f, 0.f, 0.3f, 0});
    set(Surface::Skin,         {0.42f, 0.f, 0.045f, 0.35f, 0.9f, 0.0f, 0.f, 0.12f, 0.f, 0.f, 0.9f, 0});
    set(Surface::Eye,          {0.12f, 0.f, 0.050f, 1.0f, 0.0f, 0.0f, 0.f, 0.25f, 0.f, 0.f, 1.0f, 0});
    set(Surface::Stone,        {0.82f, 0.f, 0.035f, 0.0f, 1.2f, 0.8f, 0.f, 0.05f, 0.f, 0.f, 0.4f, 0});
    set(Surface::Foliage,      {0.65f, 0.f, 0.035f, 0.0f, 0.8f, 0.0f, 0.5f, 0.35f, 0.f, 1.f, 0.4f, 0});
    set(Surface::Wood,         {0.75f, 0.f, 0.035f, 0.0f, 1.1f, 0.3f, 0.f, 0.08f, 0.f, 0.f, 0.4f, 0});
    set(Surface::Food,         {0.34f, 0.f, 0.040f, 0.40f, 0.3f, 0.0f, 0.05f, 0.10f, 0.f, 0.f, 1.0f, 0});
    set(Surface::Metal,        {0.28f, 0.85f, 0.500f, 0.0f, 0.2f, 0.0f, 0.f, 0.05f, 0.f, 0.f, 1.0f, 0});
    set(Surface::Glow,         {1.00f, 0.f, 0.000f, 0.0f, 0.0f, 0.0f, 0.f, 0.00f, 1.f, 0.f, 0.0f, 0});
    set(Surface::Creature,     {0.38f, 0.f, 0.050f, 0.40f, 0.4f, 0.0f, 0.1f, 0.15f, 0.f, 0.f, 0.9f, 0});
    set(Surface::Sky,          {1.00f, 0.f, 0.000f, 0.0f, 0.0f, 0.0f, 0.f, 0.00f, 0.f, 0.f, 0.0f, 0});
    set(Surface::Water,        {0.08f, 0.f, 0.030f, 0.0f, 0.3f, 0.0f, 0.2f, 0.00f, 0.f, 0.f, 1.0f, 0});
    set(Surface::Shadow,       {1.00f, 0.f, 0.000f, 0.0f, 0.0f, 0.0f, 0.f, 0.00f, 0.f, 0.f, 0.0f, 0});
    return m;
}();
} // namespace axy::render
