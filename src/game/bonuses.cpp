// The bonuses: they fall from the sky, lie on the field and do something to whoever takes them.
#include <algorithm>
#include <utility>
#include "game/game.h"
#include "game/sounds.h"

namespace airxonix::game {
namespace {
constexpr int kNoVoice = -1;
constexpr float kPlayerReach = 4.9000002e-05f, kEnemyReach = 2.5e-05f; // squares of 0.007 and 0.005 world units
constexpr float kLabelGone = 0.11f;

struct SpokenWord { int sound; float loudness; };
constexpr std::array<SpokenWord, 5> kLabelWords{
    {{sounds::BonusSign, 1.2f}, {sounds::TimeSign, 1.1f}, {sounds::LifeSign, 1.4f}, {sounds::SlowSign, 1.0f}, {sounds::AcceleratorSign, 1.0f}}};

Vector place_of(const Bonus& bonus) { return {bonus.world_x, bonus.height, bonus.world_z}; }

bool has_distance_to_others(const World& world, int kind) {
    const Bonus& bonus = world.bonuses[size_t(kind)];
    return std::ranges::none_of(world.bonuses, [&](const Bonus& other) {
        const int apart_x = bonus.cell_x - other.cell_x, apart_z = bonus.cell_z - other.cell_z;
        return &other != &bonus && apart_x * apart_x + apart_z * apart_z < 5 * 5;
    });
}

int random_delay_ms(Game& game, BonusKind kind) {
    const auto eighths = [&](int each) { return (game.random.next() & 7) * each; };
    switch (kind) {
        case BonusKind::Score: return eighths(1200) + 16'000;
        case BonusKind::Time: {
            const int delay = eighths(1100) + 12'000, time_left = game.world.time_left_ms;
            return delay > time_left ? time_left / 2 : delay; // so that it still helps
        }
        case BonusKind::Life: return 1'000'000;               // update_percent_and_score calls it
        case BonusKind::Slow: return eighths(800) + 10'000;
        case BonusKind::Accelerator: return eighths(1000) + 10'000;
        case BonusKind::Surprise: return eighths(1200) + 9'000;
    }
    std::unreachable();
}

// Where a bonus comes to rest: on filled ground, on ground that is just rising, or on the floor.
float ground_height(const World& world, int x, int z) {
    if (x < 2 || x > kFieldCells - 2 || z < 2 || z > kFieldCells - 2) return kFilledHeight;
    uint8_t surroundings = 0;
    for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx)
            if (dx != 0 || dz != 0) surroundings |= world.cell(x + dx, z + dz);
    if (surroundings == kOpenCell) return 0;
    return surroundings < kFilledCell ? world.rising_heights[surroundings] : kFilledHeight;
}

void fall(Game& game, int kind, uint32_t step_ms) {
    Bonus& bonus = game.world.bonuses[size_t(kind)];
    int& voice = game.world.bonus_fall_voices[size_t(kind)];
    const float ground = ground_height(game.world, bonus.cell_x, bonus.cell_z);
    if (bonus.height > ground) {
        bonus.height = bonus.height - float(step_ms) * 0.0001f;
        if (voice == kNoVoice) voice = game.sound.start_loop(sounds::BonusFalls, place_of(bonus), 1.0f);
        game.sound.move_loop(voice, place_of(bonus));
        return;
    }
    bonus.height = ground; // rising ground lifts it
    if (voice == kNoVoice) return;
    game.sound.stop_loop(voice);
    voice = kNoVoice;
    game.sound.play_at(sounds::BonusLands, place_of(bonus), 1.0f);
}

// Who reaches the bonus first? The player takes it, everybody else destroys it. After each of them the bonus is already on
// its way to another place, where the next enemy may find it at once.
void meet_player_and_enemies(Game& game, int kind) {
    World& world = game.world;
    const Bonus& bonus = world.bonuses[size_t(kind)];
    const auto is_reached_from = [&](float x, float z, float reach) { return engine::is_nearer(bonus.world_x, bonus.world_z, x, z, reach); };
    const auto destroy = [&] {
        burst_bonus(game, kind);
        respawn_bonus(game, kind);
    };
    if (!(bonus.height < 0.012f)) return;
    if (is_reached_from(world.player.position.x, world.player.position.z, kPlayerReach) && world.player.position.y < 0.03f) {
        apply_bonus(game, BonusKind(kind) == BonusKind::Surprise ? kSurpriseEffect : kind, place_of(bonus));
        respawn_bonus(game, kind);
    }
    if (bonus.height < 0.01f)
        for (const Mine& mine : std::span(world.mines).first(world.mine_count))
            if (is_reached_from(mine.world_x, mine.world_z, kEnemyReach)) destroy();
    if (bonus.height < 0.004f) {
        for (const Ball& ball : std::span(world.balls).first(world.ball_count))
            if (is_reached_from(ball.world_x, ball.world_z, kEnemyReach)) destroy();
        if (world.digger.speed != 0 && is_reached_from(world.digger.x, world.digger.z, kEnemyReach)) destroy();
    }
}

// All turn like coins, only the life turns upright and beats.
void turn_bonus_models(Game& game, uint32_t step_ms) {
    uint32_t& spin = game.world.bonus_spin;
    spin += step_ms * 2;
    engine::Matrix coin;
    coin.rotate_x(engine::kFullTurn / 4);
    coin.rotate_y(int(spin));
    for (const BonusKind kind : {BonusKind::Score, BonusKind::Time, BonusKind::Slow, BonusKind::Accelerator, BonusKind::Surprise})
        game.models.bonuses[size_t(kind)].transform(coin, game.canvas.light());
    engine::Matrix heart;
    heart.rotate_y(int(spin / 2));
    heart.scale = engine::sine_cosine(int(spin * 3 / 4 & 0x3ff)).sine * 0.5f + 0.7f;
    game.models.bonuses[size_t(BonusKind::Life)].transform(heart, game.canvas.light());
}

void show_label(Game& game, int number, Vector at) {
    game.world.labels[size_t(number)] = {at.x, at.y + 0.01f, at.z, 1};
}

// What a surprise can do besides the good things.
enum class Mishap { SlowPlayer, CameraFarAway, Darkness, SwayingCamera };
void suffer(Game& game, Mishap mishap, Vector at) {
    World& world = game.world;
    game.sound.play_at(sounds::SurpriseTaken, at, 1.0f);
    game.canvas.brightness = 0.6f;
    world.brightness_recovery = 0.00018f;
    switch (mishap) {
        case Mishap::SlowPlayer: world.player.speed_limit = 0.012f; break;
        case Mishap::CameraFarAway: world.camera.pull_back_rate = 0.0001f; break;
        case Mishap::Darkness: game.canvas.brightness = 0; break;
        case Mishap::SwayingCamera:
            world.camera.sway_amplitude = 120;
            world.camera.sway_phase = 0;
            break;
    }
}

void open_surprise(Game& game, Vector at) {
    switch (game.random.next() >> 2 & 7) {
        case 0: return apply_bonus(game, int(BonusKind::Score), at);
        case 1: return apply_bonus(game, int(BonusKind::Time), at);
        case 2: return suffer(game, Mishap::SwayingCamera, at);
        case 3: {
            const bool is_lucky = (game.random.next() & 0x1f) < 10 && uint32_t(game.world.lives) < 5;
            return apply_bonus(game, int(is_lucky ? BonusKind::Life : BonusKind::Slow), at);
        }
        case 4: return apply_bonus(game, int(BonusKind::Accelerator), at);
        case 5: return suffer(game, Mishap::SlowPlayer, at);
        case 6: return suffer(game, Mishap::CameraFarAway, at);
        case 7: return suffer(game, Mishap::Darkness, at);
    }
}

void speak_label(Game& game, size_t number) {
    BonusLabel& label = game.world.labels[number];
    if (label.voice_pending == 0 || !(label.height > 0.03f) || game.options.speech == 0) return;
    game.sound.play_at(kLabelWords[number].sound, {label.x, label.height, label.z}, kLabelWords[number].loudness);
    label.voice_pending = 0;
}

// The label rises and always faces the camera.
void raise_and_draw_label(Game& game, size_t number, float height_per_ms, uint32_t step_ms) {
    BonusLabel& label = game.world.labels[number];
    engine::Model& model = game.models.labels[number];
    const Vector& camera = game.world.camera.position;
    label.height = float(step_ms) * height_per_ms + label.height;
    const engine::Extended towards_camera = std::atan(engine::Extended((camera.y - label.height) / (camera.z - label.z)));
    model.turn_x(float(-1.5707964f - towards_camera));
    model.light(game.canvas.light());
    game.canvas.draw(engine::Site(DrawSite::Label), model, {label.x, label.height, label.z});
}
} // namespace

// 0x415df0  A new place in the sky, at least five cells from the other bonuses.
void respawn_bonus(Game& game, int kind) {
    World& world = game.world;
    Bonus& bonus = world.bonuses[size_t(kind)];
    int& voice = world.bonus_fall_voices[size_t(kind)];
    if (voice != kNoVoice) {
        game.sound.stop_loop(voice);
        voice = kNoVoice;
    }
    do {
        bonus.cell_x = game.random.next() & 0x3f;
        bonus.cell_z = game.random.next() & 0x3f;
    } while (!has_distance_to_others(world, kind));
    bonus.world_x = float(bonus.cell_x) * 0.003125f + 0.40153846f;
    bonus.world_z = float(bonus.cell_z) * 0.003125f + 0.40153846f;
    bonus.height = 0.105f;
    bonus.delay_ms = random_delay_ms(game, BonusKind(kind));
}

// 0x415fb0
void update_bonuses(Game& game, uint32_t step_ms) {
    World& world = game.world;
    for (int kind = 0; kind < int(kBonusCount); ++kind) {
        Bonus& bonus = world.bonuses[size_t(kind)];
        if (bonus.delay_ms > 0) {
            bonus.delay_ms -= int(step_ms);
            continue;
        }
        fall(game, kind, step_ms);
        meet_player_and_enemies(game, kind);
    }
    turn_bonus_models(game, step_ms);
    if (world.enemy_speed_factor < 1) world.enemy_speed_factor = std::min(float(step_ms) * 0.0001f + world.enemy_speed_factor, 1.0f);
}

// 0x413d60
void apply_bonus(Game& game, int effect, Vector at) {
    World& world = game.world;
    if (effect == kSurpriseEffect) return open_surprise(game, at);
    switch (effect) {
        case int(BonusKind::Score): world.score += 1000; break;
        case int(BonusKind::Time): world.time_left_ms += 15'000; break;
        case int(BonusKind::Life): ++world.lives; break;
        case int(BonusKind::Slow): world.enemy_speed_factor = 0.3f; break;
        case int(BonusKind::Accelerator): world.player.speed_limit = 0.043f; break;
        default: break; // kTimeOverLabel is only a sign
    }
    show_label(game, effect, at);
    if (effect < int(BonusKind::Accelerator)) game.sound.play_at(sounds::ScoreTaken + effect /* ... SlowTaken */, at, 1.0f);
    if (effect == int(BonusKind::Accelerator)) game.sound.play_at(sounds::AcceleratorTaken, at, 1.0f);
}

// 0x413d40
void hide_bonus_labels(Game& game) {
    for (BonusLabel& label : game.world.labels) label.height = 0.5f;
}

// 0x413f20
void update_bonus_labels(Game& game, uint32_t step_ms) {
    for (size_t number = 0; number < kBonusLabelCount; ++number) {
        if (!(game.world.labels[number].height < kLabelGone)) continue;
        if (number != kTimeOverLabel) speak_label(game, number);
        raise_and_draw_label(game, number, number == kTimeOverLabel ? 2.5e-05f : 5e-05f, step_ms);
    }
}
} // namespace airxonix::game
