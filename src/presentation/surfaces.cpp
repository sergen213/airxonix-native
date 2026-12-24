#include "presentation/surfaces.h"
#include <array>
#include "presentation/draw_sites.h"
#include "presentation/motion.h"
#include "presentation/vectors.h"

namespace airxonix {
namespace {
using render::Surface;
using render::SurfaceTag;

SurfaceTag menu_tag(DrawSite site, bool blend) {
    switch (site) {
    case DrawSite::MenuGround: case DrawSite::MenuSky: return {Surface::Backdrop};
    case DrawSite::MenuLamp: return {.surface = blend ? Surface::Glow : Surface::Vehicle, .interface = true, .glow = 0.7f};
    default: break;
    }
    const auto surface = [&] {
        if (blend) return Surface::Glow;
        switch (site) {
        case DrawSite::MenuBall: return Surface::Ball;
        case DrawSite::MenuMine: return Surface::Mine;
        case DrawSite::MenuBonus: return Surface::Bonus;
        case DrawSite::MenuDevice: return Surface::Vehicle;
        case DrawSite::MenuButton: return Surface::InterfaceStone;
        case DrawSite::BrandPicture: return Surface::Label;
        default: return Surface::InterfaceMetal;
        }
    };
    return {surface(), true};
}
SurfaceTag tag_of(const gfx::WorldDraw& d) {
    const DrawSite site = site_of(d);
    if (is_menu(site)) return menu_tag(site, d.state.blend);
    if (is_wall_shadow(site)) return {Surface::Shadow};
    if (is_territory(site)) return {Surface::Block};
    switch (site) {
    case DrawSite::GameMenuButton: return {Surface::InterfaceStone, true};
    case DrawSite::Sign: return {Surface::Label, true};
    case DrawSite::LevelTitle: case DrawSite::LevelNumber: return {Surface::Glow, true};
    case DrawSite::Glint: case DrawSite::ShockWave: case DrawSite::Sparks: return {Surface::Glow};
    case DrawSite::Crumbs: return {Surface::Generic};
    case DrawSite::ObjectShadow: case DrawSite::BallShadow: return {Surface::Shadow};
    case DrawSite::Floor: return {Surface::Ground};
    case DrawSite::Border: return {Surface::Block};
    case DrawSite::NamePlate: return {Surface::Frame};
    case DrawSite::Background: return {Surface::Backdrop};
    case DrawSite::Ball: return {Surface::Ball};
    case DrawSite::Mine: return {Surface::Mine};
    case DrawSite::Bonus: return {.surface = Surface::Bonus, .glow = 0.12f};
    case DrawSite::DeviceRotor: case DrawSite::DeviceBody: case DrawSite::DeviceWreck:
    case DrawSite::ChaserBody: case DrawSite::DiggerBody: case DrawSite::DiggerSpikes: return {Surface::Vehicle};
    case DrawSite::DeviceLamp: return {.surface = Surface::Vehicle, .polish = 0.5f, .glow = 0.7f};
    case DrawSite::ChaserDome: return {.surface = Surface::Vehicle, .polish = 0.5f, .glow = 0.6f};
    case DrawSite::TrailPost: case DrawSite::BurningTrailPost: return {.surface = Surface::Bonus, .glow = 0.18f};
    case DrawSite::Label: return {.surface = Surface::Label, .glow = 0.35f};
    default: return {d.state.blend || d.kind == gfx::Kind::Particles ? Surface::Glow : Surface::Generic};
    }
}

// Colour of the pattern around the field, in linear light. The same few textures come up again and again.
Vec3 average_color(const gfx::Texture& t) {
    struct Known { uint32_t id = 0; uint64_t version = 0; const void* pixels = nullptr; Vec3 color; };
    static std::array<Known, 8> known;
    static size_t next = 0;
    for (const Known& k : known) if (k.pixels && k.id == t.id && k.version == t.version && k.pixels == t.rgba.get()) return k.color;
    Vec3 sum;
    const size_t count = t.rgba->size(), step = std::max<size_t>(count / 1024, 1) | 1;
    int n = 0;
    for (size_t i = 0; i < count; i += step, ++n) {
        const uint32_t c = (*t.rgba)[i];
        const auto linear = [](uint32_t byte) { const float v = float(byte & 255) / 255; return v * v; };
        sum = sum + Vec3{linear(c), linear(c >> 8), linear(c >> 16)};
    }
    const Vec3 color = sum * (1 / float(std::max(n, 1)));
    known[next++ % known.size()] = {t.id, t.version, t.rgba.get(), color};
    return color;
}
Vec3 with_brightness_of(Vec3 color, Vec3 reference) {
    const auto brightness = [](Vec3 c) { return 0.3f * c.x + 0.6f * c.y + 0.1f * c.z; };
    const float b = brightness(color);
    return b > 1e-4f ? color * (brightness(reference) / b) : reference;
}
} // namespace

void tag_surfaces(const gfx::Frame& f, const GameState*, std::vector<SurfaceTag>& out) {
    out.clear();
    out.reserve(f.world_draws.size());
    for (const gfx::WorldDraw& d : f.world_draws) out.push_back(tag_of(d));
}

Vec3 bonus_color(BonusKind kind) {
    switch (kind) {
    case BonusKind::Score: return {1, 0.68f, 0.2f};
    case BonusKind::Time: return {0.2f, 0.7f, 1};
    case BonusKind::Life: return {1, 0.2f, 0.18f};
    case BonusKind::Slow: return {1, 0.3f, 0.22f};
    case BonusKind::Accelerator: return {0.35f, 1, 0.4f};
    case BonusKind::Surprise: return {0.85f, 0.35f, 1};
    }
    return {1, 1, 1};
}

float chaser_pulse(const gfx::Frame& f) {
    const auto body = std::ranges::find_if(f.world_draws, [](const gfx::WorldDraw& d) { return site_of(d) == DrawSite::ChaserBody; });
    const auto dome = std::ranges::find_if(f.world_draws, [](const gfx::WorldDraw& d) { return site_of(d) == DrawSite::ChaserDome; });
    if (body == f.world_draws.end() || dome == f.world_draws.end()) return 0;
    constexpr float kMiddle = 0.0017f, kSwing = 0.001f;        // 0x413b30
    return std::clamp((dome->origin.y - body->origin.y - kMiddle) / (2 * kSwing) + 0.5f, 0.f, 1.f);
}

float picture_brightness(const gfx::Frame& f) {
    const auto d = std::ranges::find(f.world_draws, DrawSite::Border, site_of);
    return d == f.world_draws.end() ? 1 : std::clamp(std::max({d->rgb.x, d->rgb.y, d->rgb.z}), 0.f, 1.f);
}

void collect_lights(const gfx::Frame& f, const GameState* before, const GameState* now, float alpha, double seconds, bool steady, size_t limit,
                    std::vector<render::PointLight>& out) {
    if (out.size() > limit) out.resize(limit);
    if (!now || !in_level(now->screen)) return;
    const float shown = picture_brightness(f);
    if (shown <= 0) return;
    const auto add = [&](Vec3 p, Vec3 color, float radius) { if (out.size() < limit) out.push_back({p, color, radius}); };
    const auto between = [&](Vec3 a, Vec3 b) { return before && length(b - a) < 6 * kCellSize ? mix(a, b, alpha) : b; };
    const float time = float(seconds);
    const auto device = std::ranges::find_if(f.world_draws, [](const gfx::WorldDraw& d) { return is_device(site_of(d)); });
    const bool flying = device != f.world_draws.end();
    const Vec3 player = player_position(before, *now, alpha);

    // What can kill comes first, then what the player steers by, then ornament.
    if (now->chaser.present) {
        const float beat = steady ? 0.5f : chaser_pulse(f);
        const Vec3 p = between(before && before->chaser.present ? before->chaser.position : now->chaser.position, now->chaser.position);
        if (p.y < 0.2f) add(p + Vec3{0, 0.004f, 0}, kChaserColor * (0.35f + 1.5f * beat * beat), 0.05f);
    }
    if (flying) add(player + Vec3{0, 0.002f, 0}, kDeviceColor * 0.8f, 0.035f);
    const auto trail = now->all_trail();
    if (!trail.empty()) {
        // The fire first, wherever it burns; then the line in even steps from the player backwards.
        constexpr size_t kMostFires = 4, kMostTrailLights = 8;
        const size_t burning = size_t(std::ranges::count_if(trail, [](const TrailCell& c) { return c.burning != 0; }));
        for (size_t i = 0, seen = 0, step = std::max<size_t>(1, (burning + kMostFires - 1) / kMostFires); i < trail.size(); ++i) {
            if (!trail[i].burning || seen++ % step) continue;
            const float flicker = steady ? 1 : 0.8f + 0.2f * std::sin(time * 31 + float(i) * 1.7f);
            add(cell_centre(trail[i].cell_x, trail[i].cell_z, 0.006f), kFireColor * (1.8f * flicker), 0.04f);
        }
        const size_t step = std::max<size_t>(6, (trail.size() + kMostTrailLights - 1) / kMostTrailLights);
        for (size_t back = 2; back < trail.size(); back += step) {
            const TrailCell& c = trail[trail.size() - 1 - back];
            if (!c.burning) add(cell_centre(c.cell_x, c.cell_z, 0.005f), kTrailColor * 0.5f, 0.032f);
        }
    }
    const float breath = steady ? 1 : 0.9f + 0.1f * std::sin(time * 2.4f);
    for (size_t i = 0; i < now->bonuses.size(); ++i) {
        const BonusState& b = now->bonuses[i];
        if (!b.visible || b.position.y > 0.08f) continue;
        const Vec3 p = between(before && before->bonuses[i].visible ? before->bonuses[i].position : b.position, b.position);
        add(p + Vec3{0, 0.006f, 0}, bonus_color(BonusKind(i)) * (0.8f * breath * (1 - smooth(0.03f, 0.08f, p.y))), 0.03f);
    }
    if (now->digger.present) add(between(before && before->digger.present ? before->digger.position : now->digger.position, now->digger.position) + Vec3{0, 0.006f, 0}, {1.1f, 0.6f, 0.2f}, 0.028f);
    if (now->burst_time_left_ms > 0 && now->screen == Screen::Death) {
        const uint32_t c = now->burst_colour;
        const Vec3 color{float(c >> 16 & 255) / 255, float(c >> 8 & 255) / 255, float(c & 255) / 255};
        add(player + Vec3{0, 0.01f, 0}, color * (steady ? 0.5f : std::min(float(now->burst_time_left_ms) / 600, 1.2f)), 0.08f);
    }
    if (flying) for (const gfx::WorldDraw& d : f.world_draws) if (site_of(d) == DrawSite::DeviceLamp) { // each lamp lights the ground it passes over
        const Vec3 from_player = d.origin - now->player.position;
        add(player + from_player, Vec3{1, 0.85f, 0.6f} * 0.3f, 0.012f);
    }
}

Ambience ambience(const gfx::Frame& f, const GameState* s) {
    Ambience a{{0.45f, 0.6f, 0.85f}, {1, 0.96f, 0.88f}, {0.3f, 0.28f, 0.2f}};
    if (!s || !in_level(s->screen)) return a;
    const auto d = std::ranges::find(f.world_draws, DrawSite::Background, site_of);
    if (d != f.world_draws.end() && d->state.texture < f.textures.size() && f.textures[d->state.texture].rgba && !f.textures[d->state.texture].rgba->empty()) {
        const Vec3 around = average_color(f.textures[d->state.texture]);
        a.sky = mix(a.sky, with_brightness_of(around, a.sky), 0.45f);
        a.sun = mix(a.sun, with_brightness_of(around, a.sun), 0.06f);
        a.bounce = mix(a.bounce, with_brightness_of(around, a.bounce), 0.5f);
    }
    return a;
}
} // namespace airxonix
