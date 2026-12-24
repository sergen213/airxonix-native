#include "reference/state_map.h"
#include <algorithm>
#include <cstring>
#include <format>
#include "reference/flow_state.h"
#include "reference/model_state.h"
#include "guest/guest.h"
#include "reference/engine_access.h"
#include "reference/model_map.h"
#include "reference/record_layouts.h"

namespace airxonix::reference {
using game::Game;

// ---------------------------------------------------------------------------------------------
// The table
// ---------------------------------------------------------------------------------------------
namespace {
constexpr uint32_t option(size_t offset) { return kGameOptions + uint32_t(offset); }
constexpr Field kFields[] = {
    FIELD(random, kRandomState),
    FIELD(high_quality, 0x43c070),
    FIELD(canvas.brightness, kPictureBrightness),
    FIELD(text.cells, kTextCells),
    FIELD(sound.effects_volume, 0x43cbc8), FIELD(sound.music_volume, 0x43cbcc),

    // ---- the field ----
    FIELD(world.field, kFieldGrid), FIELD(world.rising_heights, kRisingHeights), FIELD(world.current_fill_value, kCurrentFillValue),
    FIELD(world.filled_cells, kFilledCellCount), FIELD(world.initial_filled_cells, kInitialFilledCells), FIELD(world.required_cells, kRequiredCells),
    FIELD(world.broken_neighbours, 0x547e1c),

    // ---- player, trail, input ----
    FIELD(world.player.from_x, kPlayerFromCellX), FIELD(world.player.from_z, kPlayerFromCellZ), FIELD(world.player.to_x, kPlayerToCellX), FIELD(world.player.to_z, kPlayerToCellZ),
    FIELD(world.player.cell_remainder, kPlayerCellRemainder), FIELD(world.player.speed, kPlayerSpeed), FIELD(world.player.speed_limit, kPlayerSpeedLimit),
    FIELD(world.player.position, kPlayerX),
    FIELD(world.player.knockback_x, kPlayerKnockbackX), FIELD(world.player.knockback_z, kPlayerKnockbackZ),
    FIELD(world.player.rotor_turn, kRotorTurn), FIELD(world.player.rotor_angle, kRotorAngle),
    FIELD(world.player.lamp_orbit_angle, kLampOrbitAngle), FIELD(world.player.lamp_orbit_radius, kLampOrbitRadius),
    FIELD(world.player.engine_voice, 0x579940), FIELD(world.player.died, kPlayerDied), FIELD(world.player.died_by_contact, kPlayerDiedByContact),
    FIELD(world.trail.cells, kTrailCells), FIELD(world.trail.length, kTrailLength), FIELD(world.trail.active, kTrailActive), FIELD(world.trail.hit, kTrailHit),
    FIELD(world.trail.hit_x, kTrailHitCellX), FIELD(world.trail.hit_z, kTrailHitCellZ), FIELD(world.trail.fire_timer, kTrailFireTimer),
    FIELD(world.input.forward, kInputForward), FIELD(world.input.backward, kInputBackward), FIELD(world.input.left, kInputLeft), FIELD(world.input.right, kInputRight),
    FIELD(world.input.leave, kLeaveRequested), FIELD(world.input.leave_confirmed, kLeaveConfirmed), FIELD(world.input.pause, kPauseRequested),
    FIELD(world.input.save, kSaveRequested), FIELD(world.input.load, kLoadRequested),

    // ---- enemies ----
    FIELD(world.balls, kBalls), FIELD(world.ball_count, kBallCount), FIELD(world.mines, kMines), FIELD(world.mine_count, kMineCount), FIELD(world.mine_tumble_angle, 0x577ee0),
    FIELD(world.chaser.position, kChaserX), FIELD(world.chaser.speed, kChaserSpeed), FIELD(world.chaser.direction_sign, kChaserDirectionSign),
    FIELD(world.chaser.spin, kChaserSpin), FIELD(world.chaser.pulse_phase, kChaserPulsePhase),
    FIELD(world.chaser.direction_x, kChaserDirectionX), FIELD(world.chaser.direction_z, kChaserDirectionZ), FIELD(world.chaser.clock, kChaserClock),
    FIELD(world.digger.x, kDiggerX), FIELD(world.digger.z, kDiggerZ), FIELD(world.digger.speed, kDiggerSpeed),
    FIELD(world.digger.velocity_x, kDiggerVelocityX), FIELD(world.digger.velocity_z, kDiggerVelocityZ), FIELD(world.digger.distance_left, kDiggerDistanceLeft),
    FIELD(world.digger.bob_phase, kDiggerBobPhase), FIELD(world.digger.spin, kDiggerSpin), FIELD(world.digger.must_turn, kDiggerMustTurn),
    FIELD(world.digger.particles, kDiggerParticles), FIELD(world.digger.particle_cursor, kDiggerParticleCursor),
    FIELD(world.enemy_speed_factor, kEnemySpeedFactor),

    // ---- bonuses ----
    FIELD(world.bonuses, kBonuses), FIELD(world.bonus_fall_voices, 0x43e2fc), FIELD(world.labels, kBonusLabels), FIELD(world.bonus_spin, kBonusSpin),
    FIELD(world.life_bonus_progress, kLifeBonusProgress),

    // ---- effects ----
    FIELD(world.effects.burst, kBurstParticles), FIELD(world.effects.burst_count, kBurstParticleCount), FIELD(world.effects.burst_colour, kBurstColour),
    FIELD(world.effects.burst_time_left_ms, kBurstTimeLeftMs), FIELD(world.effects.wall, kWallParticles), FIELD(world.effects.player_wreck, kPlayerWreckParticles),
    FIELD(world.effects.bonus, kBonusParticles), FIELD(world.effects.bonus_ages, kBonusParticleAges),
    FIELD(world.effects.shock_wave.active, 0x57999c), FIELD(world.effects.shock_wave.position, 0x577e28),
    FIELD(world.effects.shock_wave.colour.x, 0x577fb8), FIELD(world.effects.shock_wave.colour.y, 0x577f50), FIELD(world.effects.shock_wave.colour.z, 0x577f4c),
    FIELD(world.effects.shock_wave.shade, 0x5446d0), FIELD(world.effects.shock_wave.corners, kShockWaveVertices),
    FIELD(world.effects.last_break_sound, 0x579990), FIELD(world.effects.break_sound_variant, 0x57993c), FIELD(world.effects.last_mine_sound, 0x579944),

    // ---- camera ----
    FIELD(world.camera.position, kCameraX), FIELD(world.camera.yaw, kCameraYaw), FIELD(world.camera.pitch, kCameraPitch), FIELD(world.camera.roll, kCameraRoll),
    FIELD(world.camera.pull_back, kCameraPullBack), FIELD(world.camera.pull_back_rate, kCameraPullBackRate),
    FIELD(world.camera.sway_amplitude, kCameraSwayAmplitude), FIELD(world.camera.sway_phase, kCameraSwayPhase), FIELD(world.camera.sway_roll, kCameraSwayRoll),
    FIELD(world.brightness_recovery, kBrightnessRecovery),

    // ---- clock and score ----
    FIELD(world.step_ms, kStepLengthMs), FIELD(world.speed_factor, kSpeedFactor), FIELD(world.time_left_ms, kTimeLeftMs), FIELD(world.level_time_seconds, kLevelTimeSeconds),
    FIELD(world.time_warning_voice, 0x43e2f0), FIELD(world.lives, kLives), FIELD(world.score, kScore), FIELD(world.score_per_cell, kScorePerCell), FIELD(world.percent, kPercent),
    FIELD(world.level_number, kLevelNumber), FIELD(world.levels_in_mode, kLevelsInMode), FIELD(world.round_start_lives, kRoundStartLives), FIELD(world.round_start_score, kRoundStartScore),
    FIELD(world.shown_score, kShownScore), FIELD(world.shown_time_left_ms, kShownTimeLeftMs), FIELD(world.counter_blink_phase, kCounterBlinkPhase),
    FIELD(world.level_start_comment, 0x5799a4), FIELD(world.level_clear_comment, 0x579998), FIELD(world.life_lost_comment, 0x5799a0),

    // ---- the session ----
    FIELD(progress.mode, kGameMode), FIELD(progress.restarts_left, kRestartsLeft), FIELD(progress.start_again, kStartAgain), FIELD(progress.resume, kContinueFromRecord),
    FIELD(progress.resumed_level, kResumeLevelIndex), FIELD(progress.resumed_score, kResumeScore), FIELD(progress.resumed_lives, kResumeLives),

    // ---- pictures and music that come next ----
    FIELD_IN_RECORDS(resources.level_set_uses, kLevelPictureSets + offsetof(LevelPictures, times_used), sizeof(LevelPictures)),
    FIELD_IN_RECORDS(resources.menu_set_uses, kMenuPictureSets + offsetof(MenuPictures, times_used), sizeof(MenuPictures)),
    FIELD(resources.music_uses, 0x5b1de8),
    FIELD(resources.level.background, kLevelBackgroundPicture), FIELD(resources.level.floor, kLevelFloorPicture), FIELD(resources.level.filled, kLevelFilledPicture),
    FIELD(resources.menu.sky, kMenuSkyPicture), FIELD(resources.menu.ground, kMenuGroundPicture),

    // ---- the menus' moving picture ----
    FIELD(menu.frame_ms, kMenuFrameMs), FIELD(menu.frame_began, 0x53fd94), FIELD(menu.arrival, 0x43dc48), FIELD(menu.drift, kMenuBackgroundDrift),
    FIELD(menu.camera_roll, 0x43dc50), FIELD(menu.clears_left, 0x43dc54), FIELD(menu.rolls_in, 0x53fcf8),
    FIELD(menu.title_yaw_phase, 0x53fda0), FIELD(menu.title_pitch_phase, 0x53fda4), FIELD(menu.swing_phase, 0x53fda8), FIELD(menu.title_turn, 0x53fd9c),
    FIELD(menu.main_lines.brightness, kMainMenuLineBrightness), FIELD(menu.main_lines.scale, kMainMenuLineScale),
    FIELD(menu.options_lines.brightness, kOptionsLineBrightness), FIELD(menu.options_lines.scale, kOptionsLineScale),

    // ---- the player's files ----
    FIELD(options.speed, option(offsetof(GameOptions, speed))), FIELD(options.sound_volume, option(offsetof(GameOptions, sound_volume))),
    FIELD(options.music_volume, option(offsetof(GameOptions, music_volume))), FIELD(options.game_select_line, option(offsetof(GameOptions, game_select_line))),
    FIELD(options.high_score_mode, option(offsetof(GameOptions, high_score_mode))),
    FIELD(options.key_forward, kKeyForward), FIELD(options.key_backward, kKeyBackward), FIELD(options.key_left, kKeyLeft), FIELD(options.key_right, kKeyRight),
    FIELD(options.speech, option(offsetof(GameOptions, speech))), FIELD(options.slots, option(offsetof(GameOptions, slots))), FIELD(options.last_slot, option(offsetof(GameOptions, last_slot))),
    FIELD(high_scores.tables, kHighScoreFile),
};

struct Located { const Field* field; const uint8_t* at; bool packed; };  // packed: both sides are the same bytes in a row
const std::vector<Located>& located() {
    static const std::vector<Located> all = [] {
        std::vector<Located> v;
        for (const Field& f : fields()) v.push_back({&f, axy::guest::ptr<uint8_t>(guest_address(f.address)), f.stride == f.layout.size && f.layout.parts[0].kind != Kind::Flag});
        return v;
    }();
    return all;
}
// The planes behind the menus: small meshes whose texture runs. They exist once init_menu_backdrop has run.
struct Plane { const char* name; engine::Mesh game::MenuScenery::* mesh; uint32_t list; };
constexpr Plane kPlanes[] = {{"menu.ground", &game::MenuScenery::ground, kMenuGroundMesh}, {"menu.sky", &game::MenuScenery::sky, kMenuSkyMesh}};

bool is_flag(const Field& f) { return f.layout.parts[0].kind == Kind::Flag; }

void compare_record(const Field& f, uint32_t index, const uint8_t* ours, const uint8_t* theirs, Differences& out, size_t limit) {
    for (const Part& p : f.layout.parts) {
        const uint32_t bytes = p.kind == Kind::Byte ? 1 : 4;
        for (uint32_t i = 0; i < p.count && out.size() < limit; ++i) {
            const uint8_t *a = ours + p.offset + i * bytes, *b = theirs + p.offset + i * bytes;
            if (!std::memcmp(a, b, bytes)) continue;
            std::string name = f.name;
            if (f.inner > 1) name += std::format("[{}][{}]", index / f.inner, index % f.inner);
            else if (f.count > 1) name += std::format("[{}]", index);
            if (*p.name) name += std::string(".") + p.name;
            if (p.count > 1) name += std::format("[{}]", i);
            out.push_back({std::move(name), show(p.kind, a), show(p.kind, b)});
        }
    }
}
} // namespace

std::span<const Field> fields() {
    static const std::vector<Field> all = [] {
        std::vector<Field> v(std::begin(kFields), std::end(kFields));
        v.append_range(EngineAccess::fields());
        return v;
    }();
    return all;
}

std::vector<std::string> unmapped_fields() {
    std::vector<std::string> missing;
    for (const Field& f : fields()) {
        const uint32_t last = f.address + (f.count - 1) * f.stride + f.layout.size - 1;
        const uint32_t begin = guest_address(f.address), end = guest_address(last);
        if (!begin || !end || end - begin != last - f.address) missing.emplace_back(f.name);
    }
    return missing;
}

void load(Game& g) {
    for (const auto& [f, at, packed] : located()) {
        auto* ours = static_cast<uint8_t*>(f->member(g));
        if (packed) std::memcpy(ours, at, size_t(f->count) * f->layout.size);
        else if (is_flag(*f)) *reinterpret_cast<bool*>(ours) = *reinterpret_cast<const uint32_t*>(at) != 0;
        else for (uint32_t i = 0; i < f->count; ++i) std::memcpy(ours + i * f->layout.size, at + i * f->stride, f->layout.size);
    }
    for (const Plane& p : kPlanes) if (is_built(p.list)) load_mesh(g.menu.*p.mesh, guest_address(p.list));
    EngineAccess::load(g);
}

void store(const Game& g) {
    for (const auto& [f, at, packed] : located()) {
        const auto* ours = static_cast<const uint8_t*>(f->member(const_cast<Game&>(g)));
        auto* theirs = const_cast<uint8_t*>(at);
        if (packed) std::memcpy(theirs, ours, size_t(f->count) * f->layout.size);
        else if (is_flag(*f)) *reinterpret_cast<uint32_t*>(theirs) = *reinterpret_cast<const bool*>(ours);
        else for (uint32_t i = 0; i < f->count; ++i) std::memcpy(theirs + i * f->stride, ours + i * f->layout.size, f->layout.size);
    }
}

bool write_word(Game& g, uint32_t address, uint32_t value) {
    for (const Field& f : fields()) {
        if (address < f.address || address >= f.address + f.count * f.stride) continue;
        const uint32_t index = (address - f.address) / f.stride, inside = (address - f.address) % f.stride;
        if (inside + 4 > f.layout.size) return false;
        auto* ours = static_cast<uint8_t*>(f.member(g));
        if (is_flag(f)) *reinterpret_cast<bool*>(ours) = value != 0;
        else std::memcpy(ours + index * f.layout.size + inside, &value, 4);
        return true;
    }
    return false;
}

Differences differences(const Game& g, std::span<const std::string_view> ignored, size_t limit) {
    const auto skip = [&](std::string_view name) { return std::ranges::any_of(ignored, [&](std::string_view i) { return name.starts_with(i); }); };
    Differences out;
    for (const auto& [f, at, packed] : located()) {
        if (out.size() >= limit) return out;
        const auto* ours = static_cast<const uint8_t*>(f->member(const_cast<Game&>(g)));
        if (packed && !std::memcmp(ours, at, size_t(f->count) * f->layout.size)) continue;
        if (skip(f->name)) continue;
        if (is_flag(*f)) {
            const bool a = *reinterpret_cast<const bool*>(ours), b = *reinterpret_cast<const uint32_t*>(at) != 0;
            if (a != b) out.push_back({f->name, a ? "true" : "false", b ? "true" : "false"});
            continue;
        }
        for (uint32_t i = 0; i < f->count && out.size() < limit; ++i) compare_record(*f, i, ours + i * f->layout.size, at + i * f->stride, out, limit);
    }
    Differences special;
    for (const Plane& p : kPlanes) if (is_built(p.list)) compare_mesh(p.name, g.menu.*p.mesh, guest_address(p.list), special, true);
    EngineAccess::differences(g, special);
    for (Difference& d : special) if (!skip(d.name) && out.size() < limit) out.push_back(std::move(d));
    return out;
}

std::string show(Kind kind, const void* value) {
    uint32_t bits = 0;
    std::memcpy(&bits, value, kind == Kind::Byte ? 1 : 4);
    switch (kind) {
    case Kind::Number: return std::format("{} ({:08x})", std::bit_cast<float>(bits), bits);
    case Kind::Integer: return std::format("{} ({:#x})", int32_t(bits), bits);
    case Kind::Bits: return std::format("{:#x} ({})", bits, bits);
    case Kind::Byte: return std::format("{:#04x}", bits);
    case Kind::Flag: return bits ? "true" : "false";
    }
    return {};
}
} // namespace airxonix::reference
