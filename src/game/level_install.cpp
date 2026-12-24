// Custom levels in the running original. The record goes over the first level's row for the moment in which the game reads it; what
// a record cannot hold is written while the game sets the round up. The menus are not involved. Addresses of the reference build.
#include "game/levels.h"
#include <algorithm>
#include <any>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <numbers>
#include "game/adapter.h"
#include "guest/guest.h"
#include "guest/snapshot.h"

using namespace axy;
namespace airxonix {
namespace {
// A function to hook. `moved` bytes at its start go elsewhere with the hook; the ones after them prove that it is the right place,
// also when another part of the program hooked it first. `variable`: address that follows them, 0 = none.
struct Function { uint32_t reference, moved; std::initializer_list<uint8_t> following; uint32_t variable = 0; };
const Function kStartRound{0x417190, 6, {0xa1}, kLives};                                                   // cdecl (LevelRecord*)
const Function kPlaceBalls{0x414230, 7, {0xdc, 0xc0, 0x53, 0x8b, 0x5c, 0x24, 0x1c, 0x33, 0xc0}};           // cdecl (soft, hard, float speed)
const Function kUpdateBalls{0x4147a0, 6, {0x53, 0x56, 0x57, 0xc7, 0x45, 0xd0, 0x00, 0x00, 0x80, 0x47}};    // cdecl (step ms)
const Function kChooseEnvironment{0x420e10, 6, {0xb8}, 0x43e4a4};                                          // cdecl ()
const Function kTurnBall{0x414160, 0, {0x8b, 0x44, 0x24, 0x04, 0x56, 0x57, 0x8d, 0x34, 0x80, 0xc1, 0xe6, 0x04}}; // cdecl (ball): heading from velocity
// The loops that show a round before the player takes over; both move the balls and the bonuses already.
constexpr uint32_t kTitleLoop = 0x41b5b0, kTitleLoopEnd = 0x41bbf9, kLandingLoop = 0x41afe0, kLandingLoopEnd = 0x41b5ad;

struct Environment { uint32_t second_picture, first_picture, third_picture, times_used; };
constexpr uint32_t kEnvironmentTable = 0x43e498;                       // Environment[rules::kEnvironments]
constexpr uint32_t kChosenEnvironment[] = {0x5b1cb8, 0x5aff90, 0x5aff94}; // in the order of the table's fields

std::mutex g_mutex;                                                    // the application may change the level while the guest runs
std::shared_ptr<const CustomLevel> g_level;                            // for the next round
std::shared_ptr<const CustomLevel> g_round;                            // of the running round, nullptr = an original; guest thread
std::atomic<bool> g_active = false;
guest::addr g_start_round = 0, g_place_balls = 0, g_update_balls = 0, g_choose_environment = 0;

template <class T> T& variable(uint32_t reference) { return guest::ref<T>(guest_address(reference)); }
template <class T> T* array(uint32_t reference) { return guest::ptr<T>(guest_address(reference)); }
std::shared_ptr<const CustomLevel> wanted_level() { const std::scoped_lock lock(g_mutex); return g_level; }
void set_round(std::shared_ptr<const CustomLevel> level) { g_active = level != nullptr; g_round = std::move(level); }

bool matches(const Function& f) {
    const guest::addr at = guest_address(f.reference);
    if (!at) return false;
    const auto* code = guest::ptr<uint8_t>(at + f.moved);
    uint32_t operand = 0;
    std::memcpy(&operand, code + f.following.size(), 4);
    return std::equal(f.following.begin(), f.following.end(), code) && (!f.variable || operand == guest_address(f.variable));
}

void choose_environment(guest::Call&) {
    guest::call(g_choose_environment);
    const auto level = wanted_level();
    if (!level || !level->environment || variable<int32_t>(kLevelNumber) != 0) return; // the number is raised by start_round
    const auto* pictures = guest::ptr<uint32_t>(guest_address(kEnvironmentTable) + uint32_t(level->environment - 1) * uint32_t(sizeof(Environment)));
    for (size_t i = 0; i < std::size(kChosenEnvironment); ++i) variable<uint32_t>(kChosenEnvironment[i]) = pictures[i];
}

void start_round(guest::Call& c) {
    const guest::addr record = c.args[0];
    const auto mode = variable<uint32_t>(kGameMode);
    const bool first = mode < kModeCapacity && record == guest_address(kLevelTable) + array<uint32_t>(kFirstLevelIndexes)[mode] * uint32_t(sizeof(LevelRecord));
    set_round(first ? wanted_level() : nullptr);
    variable<int32_t>(kLevelTimeSeconds) = g_round ? g_round->time_limit : rules::kOriginalTimeLimit;
    if (!g_round) { guest::call(g_start_round, {record}); return; }

    LevelRecord& row = guest::ref<LevelRecord>(record);
    const LevelRecord original = row;
    row = g_round->record;
    guest::call(g_start_round, {record});
    row = original;
    int32_t& goal = variable<int32_t>(kRequiredCells);
    goal = std::max(1, int32_t(int64_t(goal) * g_round->required_percent / 100));
}

// Runs after the obstacles are in the field and before the filled cells are counted.
void place_balls(guest::Call& c) {
    const uint32_t soft = c.args[0], hard = c.args[1], speed = c.args[2];
    if (!g_round) { guest::call(g_place_balls, {soft, hard, speed}); return; }
    auto* field = array<uint8_t>(kFieldGrid);
    const CustomLevel& level = *g_round;
    for (size_t i = 0; i < level.filled_cells.size(); ++i) if (level.filled_cells[i]) field[i] = uint8_t(FieldCell::Filled);
    if (level.ball_starts.size() == soft + hard) {
        // The original looks for free places until it finds them. They will not be used, so let it search on an empty field.
        std::array<uint8_t, size_t(kFieldArea)> kept;
        std::memcpy(kept.data(), field, kept.size());
        std::memset(field, 0, kept.size());
        guest::call(g_place_balls, {soft, hard, speed});
        std::memcpy(field, kept.data(), kept.size());
    } else guest::call(g_place_balls, {soft, hard, speed});

    uint32_t next[] = {0, soft}; // soft balls come first
    Ball* balls = array<Ball>(kBalls);
    const float cells_per_substep = float(level.record.ball_speed) * 0.002f;
    for (const BallStart& start : level.ball_starts) {
        const uint32_t index = next[start.hard]++;
        const float heading = start.heading * std::numbers::pi_v<float> / 180;
        Ball& b = balls[index];
        b.cell_x = start.at.x; b.cell_z = start.at.z;
        b.velocity_x = std::cos(heading) * cells_per_substep; b.velocity_z = std::sin(heading) * cells_per_substep;
        b.world_x = kFieldMinimum + b.cell_x * kCellSize; b.world_z = kFieldMinimum + b.cell_z * kCellSize;
        guest::call(guest_address(kTurnBall.reference), {index});
    }
}

void update_balls(guest::Call& c) {
    const uint32_t step_ms = c.args[0];
    if (g_round) {
        const uint32_t caller = reference_address(guest::caller_address());
        const bool landing = caller >= kLandingLoop && caller < kLandingLoopEnd, title = caller >= kTitleLoop && caller < kTitleLoopEnd;
        if (landing && g_round->player_start) {
            const auto [x, z] = *g_round->player_start;
            for (const uint32_t cell : {kPlayerFromCellX, kPlayerToCellX}) variable<int32_t>(cell) = x;
            for (const uint32_t cell : {kPlayerFromCellZ, kPlayerToCellZ}) variable<int32_t>(cell) = z;
            variable<float>(kPlayerX) = kFirstCellCentre + float(x) * kCellSize;
            variable<float>(kPlayerZ) = kFirstCellCentre + float(z) * kCellSize;
        }
        if (landing || title) {
            // Held until play begins: the bonuses are updated right after the balls, so the step is given back in advance.
            Bonus* bonuses = array<Bonus>(kBonuses);
            for (size_t i = 0; i < g_round->first_bonus_delays.size(); ++i)
                if (const int delay = g_round->first_bonus_delays[i]) bonuses[i].delay_ms = delay + int32_t(step_ms);
            if (!g_round->ball_starts.empty()) return; // the balls wait at their places
        }
    }
    guest::call(g_update_balls, {step_ms});
}
} // namespace

bool install_custom_level(const CustomLevel& level, std::string& error) {
    if (const auto problems = validate(level); !playable(problems)) { error = "The level cannot be played: " + problems.front().text; return false; }
    if (!running_build()) { error = "The game is not loaded yet."; return false; }
    if (!g_start_round) {
        for (const Function* f : {&kStartRound, &kPlaceBalls, &kUpdateBalls, &kChooseEnvironment, &kTurnBall})
            if (!matches(*f)) { error = "This program.exe sets its levels up differently; custom levels cannot be used with it."; return false; }
        guest::add_snapshot_state([] { return std::any(g_round); }, [](const std::any& v) { set_round(std::any_cast<const std::shared_ptr<const CustomLevel>&>(v)); });
        const auto hook = [](const Function& f, const char* name, guest::Handler handler) { return guest::hook(guest_address(f.reference), name, handler, 0, f.moved); };
        g_place_balls = hook(kPlaceBalls, "place_balls", place_balls);
        g_update_balls = hook(kUpdateBalls, "update_balls", update_balls);
        g_choose_environment = hook(kChooseEnvironment, "choose_environment", choose_environment);
        g_start_round = hook(kStartRound, "start_round", start_round);
        if (!g_place_balls || !g_update_balls || !g_choose_environment || !g_start_round) { error = "The game's level loader could not be extended."; return false; }
    }
    const std::scoped_lock lock(g_mutex);
    g_level = std::make_shared<const CustomLevel>(level);
    return true;
}
void remove_custom_level() {
    const std::scoped_lock lock(g_mutex);
    g_level.reset();
}
bool custom_level_active() { return g_active; }
} // namespace airxonix
