#include "presentation/snapshot.h"
#include <algorithm>
#include <cmath>
#include "game/adapter.h"
#include "guest/guest.h"

namespace airxonix {
namespace {
constexpr float kBallHeight = 0.005f, kLabelHidden = 0.11f;
constexpr float kSubStepMs = 2;                        // ball and mine velocities are cells per sub-step

template <class T> const T& at(uint32_t reference) { return axy::guest::ref<T>(guest_address(reference)); }
template <class T> const T* array_at(uint32_t reference) { return axy::guest::ptr<T>(guest_address(reference)); }
int integer(uint32_t reference) { return at<int32_t>(reference); }
float number(uint32_t reference) { return at<float>(reference); }
bool flag(uint32_t reference) { return integer(reference) != 0; }
uint32_t count(uint32_t reference, uint32_t limit) { return std::min(at<uint32_t>(reference), limit); }

void read_field(GameState& s) {
    std::copy_n(array_at<uint8_t>(kFieldGrid), s.field.size(), s.field.begin());
    std::copy_n(array_at<float>(kRisingHeights), s.rising_heights.size(), s.rising_heights.begin());
    s.fill_value = integer(kCurrentFillValue); s.filled_cells = integer(kFilledCellCount);
    s.initial_filled_cells = integer(kInitialFilledCells); s.required_cells = integer(kRequiredCells);
    s.trail_count = count(kTrailLength, kTrailCapacity);
    std::copy_n(array_at<TrailCell>(kTrailCells), s.trail_count, s.trail.begin());
}
void read_player(GameState& s) {
    GameState::Player& p = s.player;
    p.from = {integer(kPlayerFromCellX), integer(kPlayerFromCellZ)};
    p.to = {integer(kPlayerToCellX), integer(kPlayerToCellZ)};
    p.remainder = number(kPlayerCellRemainder); p.speed = number(kPlayerSpeed); p.speed_limit = number(kPlayerSpeedLimit);
    p.position = {number(kPlayerX), number(kPlayerY), number(kPlayerZ)};
    p.rotor_angle = number(kRotorAngle); p.lamp_orbit_angle = number(kLampOrbitAngle); p.lamp_orbit_radius = number(kLampOrbitRadius);
    p.drawing_trail = flag(kTrailActive); p.trail_hit = flag(kTrailHit);
    p.trail_hit_cell = {integer(kTrailHitCellX), integer(kTrailHitCellZ)};
}
void read_enemies(GameState& s) {
    const float to_units = kCellSize / kSubStepMs * s.enemy_speed_factor;
    s.ball_count = count(kBallCount, kBallCapacity);
    for (uint32_t i = 0; i < s.ball_count; ++i) {
        const Ball& b = array_at<Ball>(kBalls)[i];
        s.balls[i] = {b.kind, {b.world_x, kBallHeight, b.world_z}, b.velocity_x * to_units, b.velocity_z * to_units};
    }
    s.mine_count = count(kMineCount, kMineCapacity);
    for (uint32_t i = 0; i < s.mine_count; ++i) {
        const Mine& m = array_at<Mine>(kMines)[i];
        s.mines[i] = {{m.world_x, m.drop_height, m.world_z}, m.velocity_x * to_units, m.velocity_z * to_units};
    }
    if (number(kDiggerSpeed) != 0)
        s.digger = {true, {number(kDiggerX), kFilledHeight, number(kDiggerZ)}, number(kDiggerVelocityX) * s.enemy_speed_factor, number(kDiggerVelocityZ) * s.enemy_speed_factor};
    if (const float speed = number(kChaserSpeed) * number(kChaserDirectionSign); speed != 0)
        s.chaser = {true, {number(kChaserX), number(kChaserY), number(kChaserZ)}, number(kChaserDirectionX) * speed, number(kChaserDirectionZ) * speed};
}
void read_bonuses(GameState& s) {
    for (uint32_t i = 0; i < kBonusCount; ++i) {
        const Bonus& b = array_at<Bonus>(kBonuses)[i];
        s.bonuses[i] = {b.delay_ms < 1, b.delay_ms, {b.cell_x, b.cell_z}, {b.world_x, b.height, b.world_z}};
    }
    for (uint32_t i = 0; i < kBonusLabelCount; ++i) {
        const BonusLabel& l = array_at<BonusLabel>(kBonusLabels)[i];
        s.labels[i] = {l.height < kLabelHidden, {l.x, l.height, l.z}};
    }
}

// Every loop of the game ends its picture itself, so the return address of RenderEnd names the screen.
const ScreenSite* site_at(uint32_t render_end_caller) {
    const auto site = std::ranges::find(kScreenSites, render_end_caller, &ScreenSite::return_address);
    return site == kScreenSites.end() ? nullptr : &*site;
}
Screen screen_of(FlowScreen screen) {
    switch (screen) {
    case FlowScreen::MainMenu: return is_closing(number(kMenuBackgroundDrift)) ? Screen::Closing : Screen::MainMenu;
    case FlowScreen::Options: return Screen::Options;
    case FlowScreen::Controls: return Screen::Controls;
    case FlowScreen::GameSelect: return Screen::GameSelect;
    case FlowScreen::SaveGame: return Screen::SaveGame;
    case FlowScreen::LoadGame: return Screen::LoadGame;
    case FlowScreen::HighScores: return Screen::HighScores;
    case FlowScreen::HelpRules: case FlowScreen::HelpObjects: return Screen::Help;
    case FlowScreen::LevelTitle: case FlowScreen::LevelTitlePlain: case FlowScreen::LevelStart: return Screen::Intro;
    case FlowScreen::Play: return Screen::Play;
    case FlowScreen::LifeLost: return integer(kLives) == 0 ? Screen::GameOver : Screen::Death;
    case FlowScreen::LevelClear: return Screen::LevelClear;
    case FlowScreen::ModeComplete: return Screen::ModeComplete;
    case FlowScreen::Pause: return Screen::Pause;
    case FlowScreen::GameMenu: return Screen::GameMenu;
    }
    return Screen::Unknown;
}
} // namespace

std::string_view screen_name(Screen s) {
    constexpr std::string_view kNames[] = {"unknown", "main_menu", "options", "controls", "game_select", "save_game", "load_game", "high_scores", "help",
                                           "intro", "play", "death", "level_clear", "mode_complete", "game_over", "pause", "game_menu", "closing"};
    static_assert(std::size(kNames) == size_t(Screen::Closing) + 1);
    return kNames[size_t(s)];
}

std::shared_ptr<const GameState> read_state() {
    if (!running_build()) return nullptr;
    auto state = std::make_shared<GameState>();
    GameState& s = *state;
    if (const ScreenSite* site = site_at(reference_address(axy::guest::caller_address()))) {
        s.screen = screen_of(site->screen);
        const axy::guest::addr locals = axy::guest::caller_stack();
        if (site->line_offset >= 0) s.menu_line = axy::guest::ref<int32_t>(locals + uint32_t(site->line_offset));
        if (site->ready_offset >= 0) s.takes_keys = axy::guest::ref<int32_t>(locals + uint32_t(site->ready_offset)) == 1;
    }
    s.mode = integer(kGameMode); s.level = integer(kLevelNumber); s.levels_in_mode = integer(kLevelsInMode);
    s.lives = integer(kLives); s.score = integer(kScore); s.percent = integer(kPercent);
    s.round_start_lives = integer(kRoundStartLives); s.round_start_score = integer(kRoundStartScore);
    s.time_left_ms = integer(kTimeLeftMs); s.step_ms = integer(kStepLengthMs);
    s.speed_factor = number(kSpeedFactor); s.enemy_speed_factor = number(kEnemySpeedFactor);
    s.brightness = number(kPictureBrightness);
    s.camera_sways = number(kCameraSwayAmplitude) != 0; s.camera_pulls_back = number(kCameraPullBackRate) != 0;
    s.camera = {number(kCameraX), number(kCameraY), number(kCameraZ)};
    s.burst_time_left_ms = integer(kBurstTimeLeftMs); s.burst_colour = at<uint32_t>(kBurstColour);
    s.wants_forward = flag(kInputForward); s.wants_backward = flag(kInputBackward); s.wants_left = flag(kInputLeft); s.wants_right = flag(kInputRight);
    s.entering_name = s.screen == Screen::HighScores && is_entering_name(array_at<uint32_t>(kNamePromptCells));
    if (!in_level(s.screen)) return state;
    s.died = s.screen == Screen::Play && flag(kPlayerDied);
    s.time_over = s.died && s.time_left_ms <= 0;
    read_field(s); read_player(s); read_enemies(s); read_bonuses(s);
    return state;
}

bool is_cut(const GameState& a, const GameState& b) {
    if (a.screen != b.screen) {
        constexpr std::pair<Screen, Screen> kFlowing[] = { // these follow each other without a jump
            {Screen::Intro, Screen::Play}, {Screen::Play, Screen::Death}, {Screen::Play, Screen::LevelClear}, {Screen::Play, Screen::ModeComplete},
            {Screen::Play, Screen::Pause}, {Screen::Pause, Screen::Play}, {Screen::Play, Screen::GameOver}, {Screen::Play, Screen::GameMenu}, {Screen::GameMenu, Screen::Play},
        };
        if (std::ranges::find(kFlowing, std::pair(a.screen, b.screen)) == std::end(kFlowing)) return true;
    }
    if (a.level != b.level || a.mode != b.mode) return true;
    if (!in_level(b.screen) || !in_level(a.screen)) return false;
    // The fastest player moves 0.043 cells per ms: 4.3 cells in the longest step the game allows.
    const float dx = b.player.position.x - a.player.position.x, dz = b.player.position.z - a.player.position.z;
    return std::hypot(dx, dz) > 6 * kCellSize;
}

const GameState* state_of(const gfx::Frame* f) { return f ? static_cast<const GameState*>(f->game.get()) : nullptr; }

void finish_frame(gfx::Frame& f) {
    static std::shared_ptr<const GameState> last;
    auto now = read_state();
    if (!now) { last.reset(); return; }
    f.discontinuity = !last || is_cut(*last, *now);
    f.game = now;
    last = std::move(now);
}
} // namespace airxonix
