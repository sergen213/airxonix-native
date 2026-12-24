#include "presentation/effects.h"
#include <bit>
#include "presentation/draw_sites.h"
#include "presentation/motion.h"
#include "presentation/surfaces.h"
#include "presentation/vectors.h"

namespace airxonix {
namespace {
using render::Level;
using render::Surface;
constexpr float kBallRadius = 0.005f;
constexpr Vec3 kSparkColor{1, 0.78f, 0.45f}, kWaveColor{1, 0.84f, 0.5f}, kDustColor{0.62f, 0.52f, 0.42f};
constexpr float kAboveFloor = 0.0006f;                       // the original's own flat shadows lie at 0.0005
constexpr Vec3 kFlatX{1, 0, 0}, kFlatZ{0, 0, 1};
constexpr float kMostWave = 0.75f;                           // on top of the picture of the filled area, which is dark itself
constexpr bool stands_still(Screen s) { return s == Screen::Pause || s == Screen::GameMenu; }
constexpr bool is_end(Screen s) { return s == Screen::LevelClear || s == Screen::ModeComplete; }
constexpr float edge(int cell) { return kFieldMinimum + float(cell) * kCellSize; }
Cell cell_at(Vec3 p) { return {int(std::floor((p.x - kFieldMinimum) / kCellSize)), int(std::floor((p.z - kFieldMinimum) / kCellSize))}; }
float ground_at(const GameState& s, Vec3 p) { const Cell c = cell_at(p); return s.cell_height(c.x, c.z); }
float bell(float x) { return x <= -1 || x >= 1 ? 0 : (1 - x * x) * (1 - x * x); }
} // namespace

double Effects::duration(Kind k) {
    switch (k) {
    case Kind::Bounce: return 260;
    case Kind::Crumble: return 600;
    case Kind::Pickup: return 750;
    case Kind::Landing: return 650;
    case Kind::TrailHit: return 450;
    case Kind::Explosion: return 900;
    case Kind::Count: break;
    }
    return 0;
}
double Effects::time(const GameState& s, float alpha) const { return clock_ - (stands_still(s.screen) ? 0 : (1 - double(alpha)) * s.step_ms); }
void Effects::clear() { events_.clear(); captures_.clear(); have_last_ = false; }

void Effects::start(Kind k, Vec3 position, Vec3 color, Vec3 direction, float ground, uint64_t salt) {
    if (events_.size() >= kMaxEvents) events_.erase(events_.begin());
    const uint64_t place = uint64_t(std::bit_cast<uint32_t>(position.x)) << 32 | std::bit_cast<uint32_t>(position.z);
    events_.push_back({k, position, color, direction, ground, clock_, place ^ salt * 0x9e3779b97f4a7c15ull ^ uint64_t(k) << 7});
}

void Effects::notice(const GameState& a, const GameState& b) {
    const uint64_t salt = uint64_t(b.mode * 100 + b.level) << 32 | uint32_t(b.time_left_ms);
    if (a.screen == Screen::Play && !still_) {
        for (uint32_t i = 0; i < std::min(a.ball_count, b.ball_count); ++i) {
            const BallState &was = a.balls[i], &is = b.balls[i];
            if (was.kind != is.kind || distance_on_ground(was.position, is.position) > 4 * kCellSize) continue;
            const Vec3 into{was.velocity_x * is.velocity_x < 0 ? std::copysign(1.f, was.velocity_x) : 0, 0, was.velocity_z * is.velocity_z < 0 ? std::copysign(1.f, was.velocity_z) : 0};
            if (into == Vec3{}) continue;
            const Vec3 n = normalized(into);
            start(Kind::Bounce, is.position + n * (kBallRadius * 0.95f), kSparkColor, n * -1, 0, salt + i);
        }
        for (uint32_t i = 0; i < std::min(a.mine_count, b.mine_count); ++i)
            if (a.mines[i].position.y > 0 && b.mines[i].position.y <= 0) start(Kind::Landing, {b.mines[i].position.x, kFilledHeight, b.mines[i].position.z}, kDustColor, {}, kFilledHeight, salt + 100 + i);
    }
    if (a.screen == Screen::Play && !still_) for (size_t i = 0; i < b.bonuses.size(); ++i) {
        const Vec3 p = a.bonuses[i].position;
        if (a.bonuses[i].visible && !b.bonuses[i].visible && distance_on_ground(p, b.player.position) < 8 * kCellSize)
            start(Kind::Pickup, {p.x, std::max(p.y, 0.f) + 0.006f, p.z}, bonus_color(BonusKind(i)), {}, ground_at(b, p), salt + 200 + i);
    }
    if (b.player.trail_hit && !a.player.trail_hit && !still_)
        start(Kind::TrailHit, cell_centre(float(b.player.trail_hit_cell.x), float(b.player.trail_hit_cell.z), 0.005f), kFireColor, {}, 0, salt + 300);
    if (b.died && !a.died && !b.time_over && !still_)
        start(Kind::Explosion, b.player.position + Vec3{0, 0.004f, 0}, {1, 0.62f, 0.32f}, {}, ground_at(b, b.player.position), salt + 400);

    const bool level_end = is_end(b.screen) && !is_end(a.screen);
    if (a.field != b.field || level_end) {
        uint32_t taken = 0, broken = 0;
        Capture c;
        for (size_t i = 0; i < b.field.size(); ++i) {
            const bool was = a.field[i] & kFilledMask, is = b.field[i] & kFilledMask;
            c.cells[i] = is && !was;
            taken += is && !was; broken += was && !is;
        }
        if (broken && !still_) {
            constexpr uint32_t kMostPerStep = 3;
            const uint32_t step = (broken + kMostPerStep - 1) / kMostPerStep;
            for (uint32_t i = 0, seen = 0; i < b.field.size(); ++i) {
                if (!(a.field[i] & kFilledMask) || (b.field[i] & kFilledMask) || seen++ % step) continue;
                start(Kind::Crumble, cell_centre(float(i % kFieldCells), float(i / kFieldCells), 0.005f), kDustColor, {}, 0, salt + 1000 + i);
            }
        }
        if (level_end) { // once more over everything
            taken = 0;
            for (size_t i = 0; i < b.field.size(); ++i) taken += c.cells[i] = (b.field[i] & kFilledMask) != 0;
        }
        if (taken && capture_ != Level::Off) {
            c.start = clock_; c.level_end = level_end;
            c.origin = b.player.position;
            c.reach = kCellSize;
            for (int z = 0; z < kFieldCells; ++z) for (int x = 0; x < kFieldCells; ++x) {
                if (!c.cells[size_t(z * kFieldCells + x)]) continue;
                c.reach = std::max(c.reach, distance_on_ground(cell_centre(float(x), float(z)), c.origin) + kCellSize);
                constexpr int kSides[4][2] = {{-1, 0}, {0, 1}, {1, 0}, {0, -1}};
                for (int side = 0; side < 4 && !level_end; ++side)
                    if (!b.is_filled(x + kSides[side][0], z + kSides[side][1])) c.border.push_back({int8_t(x), int8_t(z), int8_t(side)});
            }
            if (captures_.size() >= kMaxCaptures) captures_.erase(captures_.begin());
            captures_.push_back(std::move(c));
        }
    }
}

void Effects::observe(const gfx::Frame& f, const GameState* s, const Settings& settings) {
    if (!s || !in_level(s->screen)) return clear();
    const render::Options& o = settings.graphics;
    constexpr int kAmounts[] = {0, 6, 12, 18, 28};
    amount_ = kAmounts[size_t(o.particles)];
    trail_ = settings.trail; capture_ = settings.capture;
    steady_ = o.reduced_flashing || o.reduced_effects;
    still_ = o.reduced_effects || o.particles == Level::Off;
    if (have_last_ && f.tick == last_tick_) return;
    const bool follows = have_last_ && !f.discontinuity && f.tick > last_tick_ && f.tick - last_tick_ < 100 && !is_cut(last_, *s);
    if (follows) {
        if (!stands_still(s->screen)) clock_ += double(f.tick - last_tick_) * s->step_ms;
        notice(last_, *s);
    } else { events_.clear(); captures_.clear(); }
    if (s->trail_count && !(follows && last_.trail_count)) trail_started_ = clock_;
    last_ = *s;
    last_tick_ = f.tick;
    have_last_ = true;
    std::erase_if(events_, [&](const Event& e) { return clock_ - e.start > duration(e.kind) + 100; });
    std::erase_if(captures_, [&](const Capture& c) { return clock_ - c.start > (c.level_end ? kLevelEndDuration : kCaptureDuration) + 100; });
}

Effects::Batch& Effects::batch(Surface s, Vec3 color, uint8_t texture, float own_light) {
    for (size_t i = 0; i < used_; ++i) if (batches_[i].surface == s && batches_[i].color == color && batches_[i].texture == texture && batches_[i].glow == own_light) return batches_[i];
    if (used_ == batches_.size()) batches_.emplace_back();
    Batch& b = batches_[used_++];
    b.surface = s; b.color = color; b.texture = texture; b.glow = own_light;
    b.vertices.clear(); b.indices.clear();
    return b;
}
// A little octahedron, longer along `stretch` while it flies.
void Effects::chip(Batch& b, Vec3 c, float size, Vec3 stretch) {
    const uint32_t base = uint32_t(b.vertices.size());
    for (const Vec3 n : {Vec3{0, 1, 0}, Vec3{1, 0, 0}, Vec3{0, 0, 1}, Vec3{-1, 0, 0}, Vec3{0, 0, -1}, Vec3{0, -1, 0}})
        b.vertices.push_back({c + n * size + stretch * (size * dot(n, stretch)), 0.8f, n, 0, 0});
    for (const uint32_t k : {0, 2, 1, 0, 3, 2, 0, 4, 3, 0, 1, 4, 5, 1, 2, 5, 2, 3, 5, 3, 4, 5, 4, 1}) b.indices.push_back(base + k);
}
void Effects::glow(Batch& b, Vec3 c, Vec3 x, Vec3 y, float light, float inner, uint32_t sides) {
    const uint32_t rings = sides >= 16 ? 5 : 3;
    const uint32_t base = uint32_t(b.vertices.size());
    for (uint32_t ring = 0; ring < rings; ++ring) { // a bell over a disc, a rounded band over a ring; both end softly at the rim
        const float t = float(ring) / float(rings - 1), radius = mix(inner, 1, t);
        const float shade = light * (inner > 0 ? std::sin(kPi * t) : (1 - t * t) * (1 - t * t));
        for (uint32_t i = 0; i < sides; ++i) {
            const float a = float(i) * 2 * kPi / float(sides);
            b.vertices.push_back({c + x * (std::cos(a) * radius) + y * (std::sin(a) * radius), std::max(shade, 0.f), {}, 0, 0});
        }
    }
    for (uint32_t ring = 0; ring + 1 < rings; ++ring)
        for (uint32_t i = 0; i < sides; ++i) {
            const uint32_t p = base + ring * sides + i, q = base + ring * sides + (i + 1) % sides;
            for (const uint32_t k : {p, p + sides, q + sides, p, q + sides, q}) b.indices.push_back(k);
        }
}

void Effects::draw_event(const Event& e, double now, render::Scene& scene, size_t light_limit) {
    const float ms = float(now - e.start), life = ms / float(duration(e.kind)), t = ms * 0.001f;
    if (life < 0 || life >= 1) return;
    VisualRandom random(e.seed);
    const auto spray = [&](Batch& b, int count, float speed, float lift, float gravity, float size) {
        for (int i = 0; i < count; ++i) {
            float angle = random(0, 2 * kPi);
            if (e.direction != Vec3{}) angle = std::atan2(e.direction.z, e.direction.x) + (angle - kPi) * 0.4f; // a fan of 144 degrees
            const float out = speed * random(0.35f, 1), up = lift * random(0.4f, 1), s = size * mix(0.4f, 1, random());
            const float height = std::max(e.position.y - e.ground, 0.f), land = (up + std::sqrt(up * up + 2 * gravity * height)) / gravity, flown = std::min(t, land);
            const Vec3 p{e.position.x + std::cos(angle) * out * flown, e.ground + std::max(height + up * flown - gravity * flown * flown / 2, s * 0.5f), e.position.z + std::sin(angle) * out * flown};
            const float vy = t < land ? up - gravity * t : 0, pace = std::max(std::hypot(out, vy), 1e-6f);
            const Vec3 longer = t < land ? Vec3{std::cos(angle) * out, vy, std::sin(angle) * out} * (0.9f / std::sqrt(pace)) : Vec3{};
            chip(b, p, s * (1 - smooth(0.55f, 1, life)), longer);
        }
    };
    const auto puff = [&](int count, float light, float size, float spread) {
        Batch& b = batch(Surface::Glow, e.color);
        for (int i = 0; i < count; ++i) {
            const float angle = random(0, 2 * kPi), far = random(0.2f, 1) * spread * std::sqrt(life), r = size * mix(0.5f, 1.2f, std::sqrt(life)) * random(0.7f, 1);
            glow(b, {e.position.x + std::cos(angle) * far, e.position.y + 0.004f * life, e.position.z + std::sin(angle) * far}, right_ * r, down_ * r, light * (1 - life) * (1 - life), 0, 10);
        }
    };
    const auto ring = [&](float from, float to, float light, Vec3 color, float inner) {
        const float r = mix(from, to, std::sqrt(life));
        if (!steady_) glow(batch(Surface::Glow, color), {e.position.x, e.ground + kAboveFloor, e.position.z}, kFlatZ * r, kFlatX * r, light * (1 - life), inner);
    };
    const auto flash = [&](Vec3 color, float radius, float power) {
        if (!steady_ && scene.lights.size() < light_limit) scene.lights.push_back({e.position + Vec3{0, 0.004f, 0}, color * (power * (1 - life) * (1 - life)), radius});
    };
    switch (e.kind) {
    case Kind::Bounce:
        spray(batch(Surface::Glow, e.color), 2 + amount_ / 5, 0.04f, 0.035f, 0.3f, 0.0004f);
        if (!steady_) glow(batch(Surface::Glow, e.color), e.position, right_ * 0.0028f, down_ * 0.0028f, 0.5f * (1 - life) * (1 - life), 0, 12);
        break;
    case Kind::Crumble:
        puff(1 + amount_ / 12, 0.1f, 0.0045f, 0.003f);
        break;
    case Kind::Pickup:
        spray(batch(Surface::Glow, e.color), amount_, 0.055f, 0.06f, 0.2f, 0.00055f);
        ring(0.004f, 0.02f, 0.5f, e.color, 0.55f);
        flash(e.color, 0.05f, 1.6f);
        break;
    case Kind::Landing:
        spray(batch(Surface::Generic, {0.55f, 0.36f, 0.22f}), amount_ / 2, 0.04f, 0.04f, 0.3f, 0.0005f); // chips of the ground
        puff(2 + amount_ / 6, 0.2f, 0.006f, 0.009f);
        ring(0.004f, 0.018f, 0.55f, {1, 0.78f, 0.5f}, 0.5f);
        break;
    case Kind::TrailHit:
        spray(batch(Surface::Glow, {1, 0.6f, 0.25f}), amount_ * 2 / 3, 0.05f, 0.05f, 0.3f, 0.0005f);
        flash(e.color, 0.05f, 2.2f);
        break;
    case Kind::Explosion: {
        const float r = mix(0.006f, 0.02f, std::sqrt(life));
        if (!steady_) glow(batch(Surface::Glow, e.color), e.position, right_ * r, down_ * r, 0.55f * (1 - life) * (1 - life));
        ring(0.006f, 0.06f, 0.45f, e.color, 0.8f);
        flash(e.color, 0.12f, 3);
        break;
    }
    case Kind::Count: break;
    }
}

// A band of light runs from the player over the new cells and brings out their own pattern; the border that is new stays
// bright a little longer.
void Effects::draw_capture(const Capture& c, double now, const FieldMesh& field, uint8_t texture) {
    const float ms = float(now - c.start), total = float(c.level_end ? kLevelEndDuration : kCaptureDuration);
    if (ms < 0 || ms >= total) return;
    constexpr float kPower[] = {0, 0.5f, 0.75f, 1, 1};
    const float power = kPower[size_t(capture_)], spread = c.level_end ? 1300.f : 420.f, width = c.level_end ? 420.f : 190.f;
    std::array<float, size_t((kFieldCells + 1) * (kFieldCells + 1))> light;
    const auto at = [](int x, int z) { return size_t(z * (kFieldCells + 1) + x); };
    float brightest = 0;
    if (steady_) {
        light.fill(brightest = 0.3f * power * std::sin(kPi * ms / total));
    } else {
        for (int z = 0; z <= kFieldCells; ++z) for (int x = 0; x <= kFieldCells; ++x) {
            const float arrival = std::hypot(edge(x) - c.origin.x, edge(z) - c.origin.z) / c.reach * spread;
            const float since = ms - arrival - width;                // the band's crest passes `width` after its front
            float l = kMostWave * bell(since / width);
            if (capture_ >= Level::High && since > 0) l = std::max(l, 0.3f * (1 - smooth(0, width * 2.5f, since)));
            brightest = std::max(brightest, light[at(x, z)] = l * power);
        }
    }
    if (brightest > 0.004f) {
        Batch& b = batch(Surface::Glow, kWaveColor, texture);
        const auto texture_of = [](int cell) { return float(cell) * kCellSize * kFieldTextureRepeats; };
        std::array<uint32_t, light.size()> known;
        known.fill(~0u);
        for (int z = 0; z < kFieldCells; ++z) for (int x = 0; x < kFieldCells; ++x) {
            if (!c.cells[size_t(z * kFieldCells + x)]) continue;
            const float h = field.height(x, z);
            if (h <= 0 || std::max({light[at(x, z)], light[at(x + 1, z)], light[at(x, z + 1)], light[at(x + 1, z + 1)]}) < 0.004f) continue;
            const auto corner = [&](int cx, int cz) {
                uint32_t& v = known[at(cx, cz)];
                if (v == ~0u || std::fabs(b.vertices[v].pos.y - h - 0.0002f) > 1e-5f) {
                    v = uint32_t(b.vertices.size());
                    b.vertices.push_back({{edge(cx), h + 0.0002f, edge(cz)}, light[at(cx, cz)], {}, texture_of(cx), texture_of(cz)});
                }
                return v;
            };
            const uint32_t p = corner(x, z), q = corner(x, z + 1), r = corner(x + 1, z + 1), s = corner(x + 1, z);
            for (const uint32_t k : {p, q, r, p, r, s}) b.indices.push_back(k);
        }
    }
    const float rim = (steady_ ? 0.3f : 0.55f) * power * smooth(0, 160, ms) * (1 - smooth(total * 0.35f, total, ms));
    if (rim < 0.004f) return;
    Batch& b = batch(Surface::Glow, kWaveColor);
    for (const Capture::Edge& e : c.border) {
        const float h = field.height(e.x, e.z);
        if (h <= 0) continue;
        const Vec3 corners[4] = {{edge(e.x), 0, edge(e.z)}, {edge(e.x), 0, edge(e.z + 1)}, {edge(e.x + 1), 0, edge(e.z + 1)}, {edge(e.x + 1), 0, edge(e.z)}};
        constexpr Vec3 kOut[4] = {{-1, 0, 0}, {0, 0, 1}, {1, 0, 0}, {0, 0, -1}};
        const Vec3 from = corners[e.side], to = corners[(e.side + 1) % 4], out = kOut[e.side];
        const Vec3 inner = out * (-0.5f * kCellSize) + Vec3{0, h + 0.0002f, 0}, crest = Vec3{0, h + 0.0002f, 0}, foot = out * 0.0002f;
        const uint32_t v = uint32_t(b.vertices.size());
        for (const auto& [offset, l] : {std::pair{inner, 0.f}, std::pair{crest, rim}, std::pair{foot, rim * 0.15f}})
            for (const Vec3 end : {from, to}) b.vertices.push_back({end + offset, l, {}, 0, 0});
        for (const uint32_t k : {0u, 2u, 3u, 0u, 3u, 1u, 2u, 4u, 5u, 2u, 5u, 3u}) b.indices.push_back(v + k);
    }
}

// Light on the floor on both sides of the line, brightest along it, with a pulse running towards the player. The posts themselves
// stay the original's and mark the exact cells.
void Effects::draw_trail(const GameState& s, const GameState* before, float alpha, double now) {
    const auto trail = s.all_trail();
    if (trail_ == Level::Off || trail.empty()) return;
    constexpr float kBase[] = {0, 0.2f, 0.24f, 0.28f, 0.3f};
    const float base = kBase[size_t(trail_)], half = (trail_ >= Level::High ? 2.6f : 1.8f) * kCellSize;
    const bool pulse = trail_ >= Level::Medium && !steady_;
    const float count = float(trail.size()), time = float(now - trail_started_);
    constexpr float kPulseSpeed = 0.075f, kPulseWidth = 5;        // cells per ms, cells
    const float gap = trail_ == Level::Ultra ? 34 : 60;           // between two pulses
    const size_t lit = batches_.size() + 2;                       // both batches are looked up again below; no reallocation in between
    batches_.reserve(lit);
    Batch *calm = &batch(Surface::Glow, kTrailColor), *fire = &batch(Surface::Glow, kFireColor);

    const auto centre = [&](size_t i) { return cell_centre(trail[i].cell_x, trail[i].cell_z, kAboveFloor); };
    const Vec3 player = player_position(before, s, alpha);
    const bool joined = s.player.drawing_trail && distance_on_ground(player, centre(trail.size() - 1)) < 3 * kCellSize;
    const size_t points = trail.size() + (joined ? 1 : 0);
    const auto point = [&](size_t i) { return i < trail.size() ? centre(i) : Vec3{player.x, kAboveFloor, player.z}; };
    constexpr std::pair<float, float> kProfile[] = {{-1, 0}, {-0.6f, 0.2f}, {-0.25f, 0.7f}, {0, 1}, {0.25f, 0.7f}, {0.6f, 0.2f}, {1, 0}}; // place across the line, share of its light
    uint32_t last[2] = {~0u, ~0u};
    for (size_t i = 0; i < points; ++i) {
        const Vec3 p = point(i), back = i ? point(i - 1) : p, ahead = i + 1 < points ? point(i + 1) : p;
        const Vec3 along = normalized({ahead.x - back.x, 0, ahead.z - back.z}, {1, 0, 0}), across{along.z * half, 0, -along.x * half};
        const bool gap_before = i && distance_on_ground(p, back) > 3 * kCellSize; // the fire has eaten what was between
        const bool burning = i < trail.size() ? trail[i].burning : trail.back().burning;
        float light = base;
        if (pulse) {
            const float crest = std::fmod(time * kPulseSpeed - float(i) + 1000 * gap, gap);
            light += (crest < kPulseWidth ? bell(crest / kPulseWidth) : 0) * base * 0.9f;
        }
        light *= 0.55f + 0.45f * smooth(0, 4, float(i));                // it begins at the wall it left
        if (i + 1 == points && !joined) light *= 0.6f;
        const float flicker = steady_ ? 1 : 0.75f + 0.25f * std::sin(float(now) * 0.03f + float(i) * 1.9f);
        const float lights[2] = {burning ? 0 : light, burning ? std::min(0.5f * flicker, kMostGlow) : 0};
        for (int k = 0; k < 2; ++k) {
            Batch& b = k ? *fire : *calm;
            const bool here = lights[k] > 0;
            if (!here && last[k] == ~0u) continue;
            const uint32_t v = uint32_t(b.vertices.size());
            for (const auto& [place, share] : kProfile) b.vertices.push_back({p + across * place, lights[k] * share, {}, 0, 0});
            if (last[k] != ~0u && !gap_before) for (uint32_t side = 0; side + 1 < std::size(kProfile); ++side)
                for (const uint32_t n : {last[k] + side, v + side, v + side + 1, last[k] + side, v + side + 1, last[k] + side + 1}) b.indices.push_back(n);
            last[k] = here ? v : ~0u;
        }
    }
    if (joined && !steady_) glow(*calm, {player.x, kAboveFloor, player.z}, kFlatZ * (half * 1.6f), kFlatX * (half * 1.6f), base * std::min(count / 6, 1.f) * 0.7f, 0, 16);
}

// The original's crumbs and sparks are flat squares that face the viewer; here each one is a small solid piece at the same
// place, and sparks shine.
void Effects::draw_pieces(const gfx::Frame& f, const gfx::Frame* previous, float alpha, render::Scene& scene) {
    for (uint32_t i = 0; i < f.world_draws.size(); ++i) {
        const gfx::WorldDraw& d = f.world_draws[i];
        const bool sparks = draw_site::is(d, draw_site::kSparks);
        if (d.kind != gfx::Kind::Particles || (!sparks && !draw_site::is(d, draw_site::kCrumbs))) continue;
        scene.hidden.push_back(i);
        const gfx::WorldDraw* was = nullptr;
        if (previous) for (const gfx::WorldDraw& w : previous->world_draws) if (w.source == d.source && w.occurrence == d.occurrence && w.vertex_count == d.vertex_count) was = &w;
        Batch* b = nullptr;
        for (uint32_t k = 0; k < d.vertex_count; ++k) {
            Vec3 p = f.world_vertices[d.first_vertex + k].pos + d.origin;
            if (p.y < -0.1f) continue;                                // not in use
            if (was) { const Vec3 q = previous->world_vertices[was->first_vertex + k].pos + was->origin; if (length(p - q) < 0.012f) p = mix(q, p, alpha); }
            if (!b) b = &batch(Surface::Generic, d.rgb, gfx::kNoTexture, sparks ? 0.8f : 0);
            chip(*b, p, d.size * (0.4f + 0.25f * float(k * 7 % 5) / 4));
        }
    }
}

void Effects::draw(const gfx::Frame& f, const GameState& s, float alpha, const Settings& settings, const FieldMesh& field, uint32_t camera, render::Scene& scene, size_t& meshes) {
    if (!have_last_ || camera >= f.cameras.size()) return;
    right_ = f.cameras[camera].right; down_ = f.cameras[camera].down;
    const double now = time(s, alpha);
    const GameState* before = state_of(scene.previous.get());
    used_ = 0;
    draw_trail(s, before, alpha, now);
    const auto border = std::ranges::find(f.world_draws, draw_site::kBorder, &gfx::WorldDraw::caller);
    for (const Capture& c : captures_) draw_capture(c, std::max(now, c.start), field, border == f.world_draws.end() ? gfx::kNoTexture : border->state.texture);
    if (amount_ > 0) {
        const size_t light_limit = settings.graphics.lighting == Level::Off ? 0 : size_t(std::max(settings.graphics.max_lights, 0)) / 3;
        for (const Event& e : events_) draw_event(e, std::max(now, e.start), scene, light_limit);
        draw_pieces(f, scene.previous.get(), alpha, scene);
    }
    // Light on the field goes with the picture when the game darkens it; a trace remains so that nothing vanishes at once.
    const float shown = 0.25f + 0.75f * picture_brightness(f);
    for (size_t i = 0; i < used_; ++i) {
        Batch& b = batches_[i];
        if (b.indices.empty()) continue;
        if (scene.meshes.size() == meshes) scene.meshes.emplace_back();
        render::Scene::Mesh& m = scene.meshes[meshes++];
        m.camera = camera; m.surface = b.surface; m.texture = b.texture; m.polish = 0; m.glow = b.glow;
        m.rgb = b.surface == Surface::Glow ? b.color * shown : b.color;
        std::swap(m.vertices, b.vertices);
        std::swap(m.indices, b.indices);
    }
}
} // namespace airxonix
