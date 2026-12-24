#include "presentation/surfaces.h"
#include <array>
#include "presentation/draw_sites.h"
#include "presentation/vectors.h"

namespace airxonix {
namespace {
using render::Surface;
using render::SurfaceTag;
using namespace draw_site;

SurfaceTag tag_of(const gfx::WorldDraw& d) {
    if (is_menu(d)) {
        if (d.caller == kMenuFloor || d.caller == kMenuSky) return {Surface::Backdrop};
        const Surface surface = d.state.blend ? Surface::Glow : is(d, kMenuBalls) ? Surface::Ball : is(d, kMenuMines) ? Surface::Mine : is(d, kMenuBonuses) ? Surface::Bonus
                              : is(d, kMenuDevice) || is(d, kMenuLamps) ? Surface::Vehicle : is(d, kMenuButtons) ? Surface::InterfaceStone : d.caller == kAdvertisement ? Surface::Label : Surface::InterfaceMetal;
        return {.surface = surface, .interface = true, .glow = is(d, kMenuLamps) ? 0.7f : 0};
    }
    if (is_game_menu_button(d)) return {Surface::InterfaceStone, true};
    if (is(d, kSigns)) return {Surface::Label, true};
    if (is(d, kLevelTitle)) return {Surface::Glow, true};
    if (is(d, kGlints)) return {Surface::Glow};
    if (is(d, kCrumbs)) return {Surface::Generic};
    if (d.caller == kShockWave || d.kind == gfx::Kind::Particles) return {Surface::Glow};
    if (d.caller == kObjectShadow || d.caller == kBallShadow || is_wall_shadow(d)) return {Surface::Shadow};
    if (is_floor(d)) return {Surface::Ground};
    if (is_territory(d) || d.caller == kBorder) return {Surface::Block};
    if (d.caller == kFrontPanel) return {Surface::Frame};
    if (d.caller == kBackdrop) return {Surface::Backdrop};
    if (is(d, kBallDraws)) return {Surface::Ball};
    if (is(d, kMineDraws)) return {Surface::Mine};
    if (is(d, kBonusDraws)) return {.surface = Surface::Bonus, .glow = 0.12f};
    if (is(d, kDevice)) return {Surface::Vehicle};
    if (is(d, kDeviceLamps)) return {.surface = Surface::Vehicle, .polish = 0.5f, .glow = 0.7f};
    if (is(d, kTrailPosts)) return {.surface = Surface::Bonus, .glow = 0.18f};
    if (is(d, kChaserBody) || is(d, kDigger)) return {Surface::Vehicle};
    if (is(d, kChaserDome)) return {.surface = Surface::Vehicle, .polish = 0.5f, .glow = 0.6f};
    if (is(d, kLabelDraws)) return {.surface = Surface::Label, .glow = 0.35f};
    return {d.state.blend ? Surface::Glow : Surface::Generic};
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
    const auto body = std::ranges::find_if(f.world_draws, [](const gfx::WorldDraw& d) { return is(d, kChaserBody); });
    const auto dome = std::ranges::find_if(f.world_draws, [](const gfx::WorldDraw& d) { return is(d, kChaserDome); });
    if (body == f.world_draws.end() || dome == f.world_draws.end()) return 0;
    constexpr float kMiddle = 0.0017f, kSwing = 0.001f;        // 0x413b30
    return std::clamp((dome->origin.y - body->origin.y - kMiddle) / (2 * kSwing) + 0.5f, 0.f, 1.f);
}

float picture_brightness(const gfx::Frame& f) {
    const auto d = std::ranges::find(f.world_draws, kBorder, &gfx::WorldDraw::caller);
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
    const auto device = std::ranges::find_if(f.world_draws, [](const gfx::WorldDraw& d) { return is(d, kDevice); });
    const bool flying = device != f.world_draws.end();
    const Vec3 player = between(before ? before->player.position : now->player.position, now->player.position);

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
    if (flying) for (const gfx::WorldDraw& d : f.world_draws) if (is(d, kDeviceLamps)) { // each lamp lights the ground it passes over
        const Vec3 from_player = d.origin - now->player.position;
        add(player + from_player, Vec3{1, 0.85f, 0.6f} * 0.3f, 0.012f);
    }
}

Ambience ambience(const gfx::Frame& f, const GameState* s) {
    Ambience a{{0.45f, 0.6f, 0.85f}, {1, 0.96f, 0.88f}, {0.3f, 0.28f, 0.2f}};
    if (!s || !in_level(s->screen)) return a;
    const auto d = std::ranges::find(f.world_draws, kBackdrop, &gfx::WorldDraw::caller);
    if (d != f.world_draws.end() && d->state.texture < f.textures.size() && f.textures[d->state.texture].rgba && !f.textures[d->state.texture].rgba->empty()) {
        const Vec3 around = average_color(f.textures[d->state.texture]);
        a.sky = mix(a.sky, with_brightness_of(around, a.sky), 0.45f);
        a.sun = mix(a.sun, with_brightness_of(around, a.sun), 0.06f);
        a.bounce = mix(a.bounce, with_brightness_of(around, a.bounce), 0.5f);
    }
    return a;
}
} // namespace airxonix
