// The rules of the original, measured on its own code: either single functions of the program are called on a field made by the
// test, or a short game is played with keys on a level made by the test. The numbers are those of docs/territory-capture.md,
// collision-analysis.md, gameplay-analysis.md and timing-analysis.md. Every test runs in a forked child, for every build found.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <gtest/gtest.h>
#include <random>
#include <string>
#include <sys/mman.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include "builds_under_test.h"
#include "reference/adapter.h"
#include "reference/field_state.h"
#include "reference/flow_state.h"
#include "reference/state_hash.h"
#include "guest/guest.h"

using namespace axy;
using namespace airxonix;
namespace fs = std::filesystem;
namespace {
constexpr uint32_t kSetSinglePrecision = 0x408e50, kPlayLevelReturn = 0x418d65, kLevelClearReturn = 0x41955e, kLifeLostReturn = 0x41af6f, kRenderEnd = 0x405ce0;
constexpr uint32_t kVkEnter = 0x0d, kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27, kVkDown = 0x28;
enum Function : uint32_t {
    ApplyBonus = 0x413d60, UpdateBalls = 0x4147a0, UpdateMines = 0x414fe0, UpdateBonuses = 0x415fb0, CaptureRegions = 0x416860, UpdateEffects = 0x4169a0,
    StartGame = 0x4170c0, StartRound = 0x417190, UpdatePercent = 0x417a40,
};

struct Shared { char failures[4000]; size_t used; bool finished; uint64_t hashes[4000]; uint32_t hash_count; };
Shared* g_shared = nullptr;
void fail(const std::string& text) {
    const size_t n = std::min(text.size() + 1, sizeof g_shared->failures - 1 - g_shared->used);
    std::memcpy(g_shared->failures + g_shared->used, (text + "\n").data(), n);
    g_shared->used += n;
}
void equal(const char* what, double got, double wanted, double tolerance = 0) {
    if (std::abs(got - wanted) <= tolerance) return;
    char text[200];
    std::snprintf(text, sizeof text, "%s: %g instead of %g", what, got, wanted);
    fail(text);
}

// ---- access to the running build; reference addresses everywhere ----
template <class T> T& at(uint32_t reference) { return guest::ref<T>(guest_address(reference)); }
int32_t& number(uint32_t reference) { return at<int32_t>(reference); }
float& real(uint32_t reference) { return at<float>(reference); }
uint32_t bits(float v) { uint32_t b; std::memcpy(&b, &v, 4); return b; }
void call(Function f, std::initializer_list<uint32_t> arguments = {}) { guest::call(guest_address(f), arguments); }
uint8_t& cell(int x, int z) { return guest::ref<uint8_t>(guest_address(kFieldGrid) + uint32_t(z * kFieldCells + x)); }
int count(uint8_t value) { int n = 0; for (int z = 0; z < 64; ++z) for (int x = 0; x < 64; ++x) n += cell(x, z) == value; return n; }
Ball& ball(int i) { return at<Ball>(kBalls + uint32_t(i) * uint32_t(sizeof(Ball))); }
Bonus& bonus(BonusKind k) { return at<Bonus>(kBonuses + uint32_t(k) * uint32_t(sizeof(Bonus))); }
TrailCell& trail(int i) { return at<TrailCell>(kTrailCells + uint32_t(i) * uint32_t(sizeof(TrailCell))); }
constexpr uint8_t kFilledCell = uint8_t(FieldCell::Filled);

LevelRecord& own_level() { return at<LevelRecord>(kLevelTable); }      // the first level of the first group: what "New Game" starts
LevelRecord empty_level() { LevelRecord l{}; l.ball_speed = 10; return l; }
void begin(const LevelRecord& level, float speed_factor = 1) {
    own_level() = level;
    guest::call(guest_address(kSetSinglePrecision));
    call(StartGame, {bits(speed_factor), 99});
    call(StartRound, {guest_address(kLevelTable)});
}
void put_ball(int i, float x, float z, float vx, float vz, BallKind kind = BallKind::SoftFirst) {
    number(kBallCount) = std::max(number(kBallCount), i + 1);
    Ball& b = ball(i);
    b = {};
    b.cell_x = x; b.cell_z = z; b.velocity_x = vx; b.velocity_z = vz; b.kind = kind; b.roll_rate = 1;
    b.rotation[0] = b.rotation[4] = b.rotation[8] = b.rotation[9] = 1;
    b.world_x = kFieldMinimum + x * kCellSize; b.world_z = kFieldMinimum + z * kCellSize;
}
void wall_column(int x) { for (int z = 1; z < 63; ++z) cell(x, z) = kFilledCell; }

// ---- the child process ----
class Player : public win32::Host {
public:
    std::function<void()> body;                  // runs once, between the first two pictures of the main menu
    std::function<void(int)> in_play;            // before every step of play; the number counts from 0
    std::function<void(uint32_t)> other_loop;    // after pictures of other loops once play has begun; return address
    std::function<void()> while_presenting;
    LevelRecord level = empty_level();
    int plays = 0;

    void present(std::shared_ptr<gfx::Frame>) override { if (while_presenting) while_presenting(); }
    void between_steps() override {
        const int step = ++step_;
        if (g_shared->hash_count < std::size(g_shared->hashes)) g_shared->hashes[g_shared->hash_count++] = state_hash();
        if (body) { if (step == 1) { body(); finish(); } return; }
        if (step == 1) own_level() = level;
        for (const int enter : {120, 280}) { if (step == enter) press(kVkEnter, true); if (step == enter + 4) press(kVkEnter, false); }
        if (reference_address(loop) == kPlayLevelReturn) in_play(plays++);
        else if (plays && other_loop) other_loop(reference_address(loop));
        if (step > 12000) { fail("the test did not end"); finish(); }
    }
    static void press(uint32_t vk, bool down) { win32::post_key(vk, 0, vk >= 0x25 && vk <= 0x28, down, false); }
    static void tap(uint32_t vk) { press(vk, true); press(vk, false); }
    static void finish() { g_shared->finished = true; guest::request_exit(0); }
    int message_box(std::string_view text, std::string_view, uint32_t) override { fail("message box: " + std::string(text)); return 1; }
    static inline guest::addr loop = 0;

private:
    int step_ = 0;
};

class Rules : public testing::TestWithParam<const char*> {
protected:
    void SetUp() override {
        const fs::path* dir = test::game_of(GetParam());
        if (!dir) GTEST_SKIP() << "no copy of the build " << GetParam() << " (AIRXONIX_GAME_DIR, AIRXONIX_GAMES_DIR)";
        game_ = *dir;
    }
    // Runs the prepared player in a child and turns its complaints into failures. Returns the hash of every step.
    std::vector<uint64_t> run(const std::function<void(Player&)>& prepare, uint32_t step_ms = 8) {
        std::string dir = (fs::temp_directory_path() / "airxonix-rules-XXXXXX").string();
        EXPECT_NE(::mkdtemp(dir.data()), nullptr);
        g_shared = static_cast<Shared*>(::mmap(nullptr, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
        const pid_t child = ::fork();
        if (child == 0) {
            ::alarm(120);
            static Player player;
            prepare(player);
            StartOptions o;
            o.game_dir = game_; o.save_dir = fs::path(dir) / "saves"; o.registry_file = o.save_dir / "registry.ini";
            o.sound = false; o.sleep_really = false; o.height = 480; o.step_ms = step_ms;
            std::string error;
            if (!start_game(o, player, error)) { fail("start: " + error); ::_exit(1); }
            static guest::addr render_end = 0;
            render_end = guest::hook(guest_address(kRenderEnd), "running loop", [](guest::Call& c) { Player::loop = guest::caller_address(); c.r.eax = guest::call(render_end); }, 0, 5);
            while (!guest::has_exited()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            ::_exit(guest::crashed() ? 2 : 0);
        }
        int status = 0;
        EXPECT_EQ(::waitpid(child, &status, 0), child);
        EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << "status " << status;
        EXPECT_TRUE(g_shared->finished);
        EXPECT_EQ(std::string(g_shared->failures), "");
        const std::vector<uint64_t> hashes(g_shared->hashes, g_shared->hashes + g_shared->hash_count);
        ::munmap(g_shared, sizeof(Shared));
        std::error_code ec;
        fs::remove_all(dir, ec);
        return hashes;
    }
    void check(std::function<void()> body) { run([&](Player& p) { p.body = std::move(body); }); }
    fs::path game_;
};
} // namespace

// ---- balls ----
TEST_P(Rules, ABallTurnsOneCellBeforeAWallAndKeepsItsSpeed) {
    check([] {
        begin(empty_level());
        for (int z = 20; z < 40; ++z) for (int x = 60; x < 63; ++x) cell(x, z) = kFilledCell;
        put_ball(0, 58.5f, 30.5f, 0.02f, 0);
        float farthest = 0;
        for (int i = 0; i < 100 && ball(0).velocity_x > 0; ++i) { call(UpdateBalls, {2}); farthest = std::max(farthest, ball(0).cell_x); }
        equal("velocity x", ball(0).velocity_x, -0.02f);
        equal("velocity z", ball(0).velocity_z, 0);
        equal("farthest", farthest, 58.98, 0.011);         // never enters column 59, the neighbour of the wall
    });
}
TEST_P(Rules, ACornerTurnsBothDirectionsAndAnEdgeOnlyOne) {
    check([] {
        begin(empty_level());
        for (int z = 1; z < 63; ++z) cell(40, z) = kFilledCell;
        for (int x = 1; x < 63; ++x) cell(x, 40) = kFilledCell;
        put_ball(0, 38.99f, 38.99f, 0.02f, 0.02f);         // both cells change in the same sub-step, in the inner corner
        call(UpdateBalls, {2});
        equal("corner x", ball(0).velocity_x, -0.02f); equal("corner z", ball(0).velocity_z, -0.02f);
        put_ball(0, 38.99f, 20.99f, 0.02f, 0.02f);         // the same step along the wall: only x is blocked
        call(UpdateBalls, {2});
        equal("edge x", ball(0).velocity_x, -0.02f); equal("edge z", ball(0).velocity_z, 0.02f);
    });
}
TEST_P(Rules, HardBallsBreakTheWallAndSoftOnesDoNot) {
    check([] {
        for (const auto& [kind, broken] : {std::pair(BallKind::SoftSecond, 0), std::pair(BallKind::HardFirst, 3)}) {
            begin(empty_level());
            for (int z = 20; z < 40; ++z) for (int x = 60; x < 63; ++x) cell(x, z) = kFilledCell;
            const int before = count(kFilledCell);
            put_ball(0, 58.5f, 30.5f, 0.02f, 0, kind);
            for (int i = 0; i < 100 && ball(0).velocity_x > 0; ++i) call(UpdateBalls, {2});
            equal("broken cells", before - count(kFilledCell), broken);
        }
    });
}
TEST_P(Rules, TheBorderSurvivesHardBalls) {
    check([] {
        begin(empty_level());
        put_ball(0, 40.5f, 50.5f, 0.02f, 0.013f, BallKind::HardFirst);
        for (int i = 0; i < 20000; ++i) call(UpdateBalls, {8});
        equal("border cells", count(kFilledCell), 252);
    });
}
TEST_P(Rules, BallsNearerThanThreeCellsExchangeTheirVelocities) {
    check([] {
        for (const auto& [distance, exchanged] : {std::pair(2.9f, true), std::pair(3.1f, false)}) {
            begin(empty_level());
            put_ball(0, 30, 30, 0.02f, 0.01f); put_ball(1, 30 + distance, 30, -0.01f, 0.03f);
            call(UpdateBalls, {2});
            equal("first x", ball(0).velocity_x, exchanged ? -0.01f : 0.02f); equal("first z", ball(0).velocity_z, exchanged ? 0.03f : 0.01f);
            equal("second x", ball(1).velocity_x, exchanged ? 0.02f : -0.01f); equal("second z", ball(1).velocity_z, exchanged ? 0.01f : 0.03f);
        }
    });
}
TEST_P(Rules, OddStepsMoveBallsForOneMillisecondMore) {
    check([] {
        for (const uint32_t step : {5u, 6u, 7u, 8u, 9u, 10u, 16u}) {
            begin(empty_level());
            put_ball(0, 20.5f, 30.5f, 0.02f, 0);
            for (int i = 0; i < 10; ++i) call(UpdateBalls, {step});
            equal("cells", ball(0).cell_x - 20.5f, double((step + 1) / 2) * 0.02 * 10, 0.001);
        }
    });
}

// ---- capture ----
TEST_P(Rules, OnlyRegionsWithoutABallAreCaptured) {
    check([] {
        begin(empty_level());
        wall_column(32);
        put_ball(0, 10.5f, 40.5f, 0, 0.01f); put_ball(1, 50.5f, 40.5f, 0, 0.01f);
        call(CaptureRegions);
        equal("a ball on each side", count(0), 61 * 62);
        ball(1).cell_x = 5.5f;
        call(CaptureRegions);
        equal("open cells left", count(0), 31 * 62);
        equal("captured cells", count(uint8_t(number(kCurrentFillValue))), 30 * 62);
        equal("captured cells rise first", count(kFilledCell), 252 + 62);
        int time = 0;
        for (; count(uint8_t(number(kCurrentFillValue))) && time < 1000; time += 8) call(UpdateEffects, {8});
        equal("time to rise", time, 400);
        equal("filled in the end", count(kFilledCell), 252 + 62 + 30 * 62);
    });
}
TEST_P(Rules, SeveralEmptyRegionsAreCapturedAtOnce) {
    check([] {
        begin(empty_level());
        for (const int x : {10, 20, 21, 40}) wall_column(x);     // regions of 9, 9, 18 and 22 columns
        put_ball(0, 30.5f, 30.5f, 0, 0.01f);
        call(CaptureRegions);
        equal("open: the region of the ball", count(0), 18 * 62);
        equal("captured: all others", count(uint8_t(number(kCurrentFillValue))), (9 + 9 + 22) * 62);
    });
}
TEST_P(Rules, NarrowAndCornerRegions) {
    check([] {
        begin(empty_level());
        put_ball(0, 40.5f, 40.5f, 0, 0.01f);
        wall_column(2);                                          // one column between the border and the wall
        call(CaptureRegions);
        equal("strip of one column", count(uint8_t(number(kCurrentFillValue))), 62);

        begin(empty_level());
        put_ball(0, 40.5f, 40.5f, 0, 0.01f);
        cell(2, 1) = cell(1, 2) = kFilledCell;                   // cell (1, 1) touches (2, 2) only over the corner
        call(CaptureRegions);
        equal("corner cell", cell(1, 1), number(kCurrentFillValue));
        equal("corners do not connect", count(uint8_t(number(kCurrentFillValue))), 1);

        begin(empty_level());
        put_ball(0, 40.5f, 40.5f, 0, 0.01f);
        wall_column(20); cell(20, 33) = 0;                       // a gap of one cell connects
        call(CaptureRegions);
        equal("open through a gap", count(0), 61 * 62 + 1);
    });
}
TEST_P(Rules, TheDiggerKeepsItsRegionOpen) {
    check([] {
        LevelRecord level = empty_level();
        level.digger_speed = 10;
        begin(level);
        wall_column(32);
        put_ball(0, 10.5f, 40.5f, 0, 0.01f);
        real(kDiggerX) = 0.55f; real(kDiggerZ) = 0.5f;
        call(CaptureRegions);
        equal("open cells", count(0), 61 * 62);
    });
}
TEST_P(Rules, PercentAndScoreFollowTheFormula) {
    check([] {
        for (const float factor : {1.f, 0.8f}) {
            LevelRecord level = empty_level();
            level.soft_ball_count = 2; level.hard_ball_count = 1; level.mine_count = 3; level.mine_speed = 10; level.digger_speed = 5; level.chaser_speed = 4;
            begin(level, factor);
            equal("filled at the start", number(kInitialFilledCells), 252);
            equal("required", number(kRequiredCells), 4096 - 252 - 200 - 120 - 100);
            const double per_cell = 0.05 * factor * factor * (10 * (2 + 1.5) + 0.7 * 3 * 10 + 3 * (4 + 5) + 10);
            equal("score for a cell", real(kScorePerCell), per_cell, 1e-4);
            const int cells = 777;
            for (int i = 0, left = cells; left; ++i) { uint8_t& c = cell(1 + i % 62, 1 + i / 62); if (!c) { c = kFilledCell; --left; } }
            cell(62, 62) = uint8_t(FieldCell::Trail);            // does not count
            call(UpdatePercent);
            equal("percent", number(kPercent), 100 * cells / number(kRequiredCells));
            equal("score", number(kScore), std::nearbyint(cells * per_cell), 1);
            for (int x = 1; x < 11; ++x) cell(x, 1) = 0;         // lost territory costs points again
            call(UpdatePercent);
            equal("score after a loss", number(kScore), std::nearbyint((cells - 10) * per_cell), 1);
        }
    });
}

// ---- bonuses ----
TEST_P(Rules, BonusesHaveTheirEffect) {
    check([] {
        begin(empty_level());
        const auto apply = [](uint32_t kind) { call(ApplyBonus, {kind, bits(0.5f), bits(0.f), bits(0.5f)}); };
        const int time = number(kTimeLeftMs);
        apply(0); equal("score", number(kScore), 1000);
        apply(1); equal("time", number(kTimeLeftMs), time + 15000);
        apply(2); equal("lives", number(kLives), 4);
        apply(3); equal("enemy speed", real(kEnemySpeedFactor), 0.3f);
        apply(4); equal("player limit", real(kPlayerSpeedLimit), 0.043, 1e-6);
    });
}
TEST_P(Rules, EffectsRunOut) {
    check([] {
        begin(empty_level());
        const auto until = [](Function f, const std::function<bool()>& over) { int t = 0; while (!over() && t < 60000) { call(f, {8}); t += 8; } return t; };
        real(kEnemySpeedFactor) = 0.3f;
        equal("slow", until(UpdateBonuses, [] { return real(kEnemySpeedFactor) == 1; }), 7000, 8);
        real(kPlayerSpeedLimit) = 0.043f;
        equal("accelerator", until(UpdateEffects, [] { return real(kPlayerSpeedLimit) == 0.03f; }), 8128, 8);
        real(kPlayerSpeedLimit) = 0.012f;
        equal("slow player", until(UpdateEffects, [] { return real(kPlayerSpeedLimit) == 0.03f; }), 10000, 8);
        real(kPictureBrightness) = 0; real(kBrightnessRecovery) = 1.8e-4f;
        equal("darkness", until(UpdateEffects, [] { return real(kPictureBrightness) == 1; }), 5560, 8);
        real(kCameraSwayAmplitude) = 120;
        equal("sway", until(UpdateEffects, [] { return real(kCameraSwayAmplitude) == 0; }), 12000, 8);
        real(kCameraPullBackRate) = 1e-4f;
        equal("pull-back", until(UpdateEffects, [] { return real(kCameraPullBackRate) == 0; }), 21624, 16);
    });
}
TEST_P(Rules, SurprisesNeverLeaveTheKnownEffects) {
    check([] {
        begin(empty_level());
        int seen[8] = {}, lives_above_limit = 0;
        for (int i = 0; i < 4000; ++i) {
            number(kScore) = 0; number(kTimeLeftMs) = 1000; number(kLives) = i % 2 ? 5 : 4;
            real(kEnemySpeedFactor) = 1; real(kPlayerSpeedLimit) = 0.03f; real(kPictureBrightness) = 1; real(kCameraPullBackRate) = 0; real(kCameraSwayAmplitude) = 0;
            call(ApplyBonus, {6, bits(0.5f), bits(0.f), bits(0.5f)});
            const int effect = number(kScore) == 1000 ? 0 : number(kTimeLeftMs) == 16000 ? 1 : real(kEnemySpeedFactor) < 1 || number(kLives) != (i % 2 ? 5 : 4) ? 3 : real(kPlayerSpeedLimit) > 0.03f ? 4
                             : real(kPlayerSpeedLimit) < 0.03f ? 5 : real(kCameraPullBackRate) > 0 ? 6 : real(kCameraSwayAmplitude) > 0 ? 2 : real(kPictureBrightness) == 0 ? 7 : -1;
            if (effect < 0) { fail("a surprise without a known effect"); return; }
            ++seen[effect];
            lives_above_limit += number(kLives) > 5;
        }
        for (const int n : seen) equal("one of eight", n, 500, 100);
        equal("no sixth life from a surprise", lives_above_limit, 0);
    });
}

// ---- short games ----
TEST_P(Rules, ATrailAcrossTheFieldCapturesTheEmptySide) {
    run([](Player& p) {
        p.level.soft_ball_count = 1;
        p.in_play = [](int step) {
            put_ball(0, 10.5f, 40.5f, 0, 0.0001f);
            if (step == 5) Player::press(kVkUp, true);
            if (number(kTrailActive)) Player::press(kVkUp, false);
            if (number(kPercent) > 0) {
                equal("trail over", number(kTrailActive), 0);
                equal("captured with the trail", number(kFilledCellCount) - number(kInitialFilledCells), 62 + 30 * 62);
                equal("percent", number(kPercent), 100 * 31 * 62 / 3744);
                equal("life kept", number(kLives), 3);
                Player::finish();
            }
        };
    });
}
TEST_P(Rules, TheOppositeKeyDoesNotStopTheTrail) {
    run([](Player& p) {
        p.level.soft_ball_count = 1;
        p.in_play = [](int step) {
            static int pressed = 0;
            put_ball(0, 10.5f, 40.5f, 0, 0.0001f);
            if (step == 5) Player::press(kVkUp, true);
            if (number(kPlayerToCellZ) == 10 && !pressed) { Player::press(kVkUp, false); Player::press(kVkDown, true); pressed = step; }
            if (pressed && step == pressed + 40) {
                equal("still moving up", number(kPlayerToCellZ) > 15, 1);
                equal("alive", number(kLives), 3);
                Player::finish();
            }
        };
    });
}
TEST_P(Rules, CrossingTheOwnTrailCostsALife) {
    run([](Player& p) {
        p.level.soft_ball_count = 1;
        p.in_play = [](int step) {
            static int leg = 0;
            put_ball(0, 10.5f, 40.5f, 0, 0.0001f);
            const int x = number(kPlayerToCellX), z = number(kPlayerToCellZ);
            if (step == 5) Player::press(kVkUp, true);
            if (leg == 0 && z == 20) { Player::press(kVkUp, false); Player::tap(kVkRight); leg = 1; }
            if (leg == 1 && x == 40) { Player::tap(kVkDown); leg = 2; }
            if (leg == 2 && z == 10) { Player::tap(kVkLeft); leg = 3; }
            if (number(kPlayerDied)) { equal("at the trail", x, 32); equal("still drawing", number(kTrailActive), 1); }
        };
        p.other_loop = [](uint32_t loop) {
            equal("the sequence for a lost life", loop, kLifeLostReturn);
            equal("lives", number(kLives), 2);
            equal("the trail is gone", count(uint8_t(FieldCell::Trail)), 0);
            equal("nothing captured", count(kFilledCell), 252);
            Player::finish();
        };
    });
}
TEST_P(Rules, FireFollowsTheTrailAndKills) {
    run([](Player& p) {
        p.level.soft_ball_count = 1;
        p.in_play = [](int step) {
            static int hit = 0;
            put_ball(0, 10.5f, 40.5f, 0, 0.0001f);
            if (step == 5) Player::press(kVkUp, true);
            if (number(kTrailLength) == 20 && !hit) { hit = step; number(kTrailHit) = 1; number(kTrailHitCellX) = trail(5).cell_x; number(kTrailHitCellZ) = trail(5).cell_z; }
            if (number(kPlayerDied)) { equal("time from the hit to the death", (step - hit) * 8, 424, 24); equal("newest cell burns", trail(number(kTrailLength) - 1).burning, 1); }
        };
        p.other_loop = [](uint32_t) { equal("lives", number(kLives), 2); Player::finish(); };
    });
}
TEST_P(Rules, ClosingTheTrailSavesFromTheFireButLosesTheBurnedCells) {
    run([](Player& p) {
        p.level.soft_ball_count = 1;
        p.in_play = [](int step) {
            static int burning = 0, length = 0;
            static bool hit = false;
            put_ball(0, 10.5f, 40.5f, 0, 0.0001f);
            if (step == 5) Player::press(kVkUp, true);
            if (number(kTrailLength) == 55 && !hit) { hit = true; number(kTrailHit) = 1; number(kTrailHitCellX) = trail(5).cell_x; number(kTrailHitCellZ) = trail(5).cell_z; }
            if (hit && !number(kTrailActive)) {
                equal("life kept", number(kLives), 3); equal("not dead", number(kPlayerDied), 0);
                equal("some cells burned", burning > 5 && burning < length, 1);
                equal("open cells: the ball flows through the gap", count(0) >= 61 * 62, 1);
                equal("only the rest of the trail is filled", count(kFilledCell), 252 + length + 1 - burning, 1);
                Player::finish();
            }
            burning = 0; length = number(kTrailLength);
            for (int i = 0; i < length; ++i) burning += trail(i).burning;
        };
    });
}
TEST_P(Rules, TimeOverCostsALifeAndGivesHalfTheTimeBack) {
    run([](Player& p) {
        p.level.soft_ball_count = 1;
        p.in_play = [](int step) {
            if (step == 5) number(kTimeLeftMs) = 100;
            if (step == 5 + 13) { equal("dead in the step that passes zero", number(kPlayerDied), 1); equal("clock", number(kTimeLeftMs), 0); }
        };
        p.other_loop = [](uint32_t loop) {
            equal("the sequence for a lost life", loop, kLifeLostReturn);
            equal("lives", number(kLives), 2); equal("time", number(kTimeLeftMs), 30720);
            Player::finish();
        };
    });
}
TEST_P(Rules, AFinishedLevelPaysTimeAndSurplus) {
    static int expected = 0;
    run([](Player& p) {
        p.level.soft_ball_count = 1;
        p.in_play = [](int step) {
            put_ball(0, 10.5f, 40.5f, 0, 0.0001f);
            if (step == 0) number(kRequiredCells) = 1500;
            if (step == 5) Player::press(kVkUp, true);
            const int time = number(kTimeLeftMs), score = number(kScore);
            if (number(kPercent) >= 100) {
                equal("percent", number(kPercent), 100 * 31 * 62 / 1500);
                expected = score + time * 50 / 1000 + (number(kPercent) - 100) * 1000;
            }
        };
        p.other_loop = [](uint32_t loop) { equal("level cleared", loop, kLevelClearReturn); equal("score", number(kScore), expected); Player::finish(); };
    });
}
TEST_P(Rules, ADeathInTheWinningStepCostsTheLifeFirst) {
    run([](Player& p) {
        p.level.soft_ball_count = 1;
        p.in_play = [](int step) {
            put_ball(0, 10.5f, 40.5f, 0, 0.0001f);
            if (step == 0) number(kRequiredCells) = 1500;
            if (step == 5) Player::press(kVkUp, true);
            if (number(kPercent) >= 100) number(kPlayerDied) = 1;
        };
        p.other_loop = [](uint32_t loop) {
            static bool dying = false;
            if (loop == kLifeLostReturn) dying = true;
            else { equal("level cleared after the sequence", loop, kLevelClearReturn); equal("a life was lost before", dying, 1); equal("lives", number(kLives), 2); Player::finish(); }
        };
    });
}
TEST_P(Rules, ABonusUnderThePlayerIsCollected) {
    run([](Player& p) {
        p.level.soft_ball_count = 1;
        p.in_play = [](int step) {
            put_ball(0, 10.5f, 40.5f, 0, 0.0001f);
            Bonus& b = bonus(BonusKind::Score);
            if (step == 5) { b.delay_ms = 0; b.cell_x = 32; b.cell_z = 0; b.world_x = real(kPlayerX); b.world_z = real(kPlayerZ); b.height = 0.03f; }
            if (step > 5 && number(kScore) >= 1000) {
                equal("a new one is on its way", b.delay_ms >= 16000 && b.delay_ms <= 16000 + 7 * 1200, 1);
                equal("sign", at<BonusLabel>(kBonusLabels).height < 0.11f, 1);
                Player::finish();
            }
            if (step > 600) { fail("not collected"); Player::finish(); }
        };
    });
}

// The simulation must not depend on how long the host takes for a picture.
TEST_P(Rules, PresentationSpeedDoesNotChangeTheGame) {
    const auto game = [this](std::function<void()> wait) {
        return run([&](Player& p) {
            p.level.soft_ball_count = 3; p.level.hard_ball_count = 2; p.level.mine_count = 2; p.level.mine_speed = 10; p.level.digger_speed = 8; p.level.chaser_speed = 8;
            p.while_presenting = wait;
            p.in_play = [](int step) {
                static constexpr uint32_t keys[] = {kVkUp, kVkRight, kVkUp, kVkLeft, kVkDown};
                if (step % 60 == 5) Player::press(keys[step / 60 % 5], true);
                if (step % 60 == 45) Player::press(keys[step / 60 % 5], false);
                if (step == 700) Player::finish();
            };
        });
    };
    const auto free = game({});
    const auto uneven = game([] { static std::minstd_rand r(1); std::this_thread::sleep_for(std::chrono::microseconds(r() % 2500)); });
    const auto steady = game([] { static auto next = std::chrono::steady_clock::now(); next += std::chrono::microseconds(4167); std::this_thread::sleep_until(next); }); // 240 per second
    ASSERT_GT(free.size(), 1500u);
    EXPECT_EQ(free, uneven);
    EXPECT_EQ(free, steady);
}

INSTANTIATE_TEST_SUITE_P(Builds, Rules, testing::Values("milka-en", "greenstreet-en", "milka-bs", "milka-hr", "milka-sr", "milka-sl"),
                         [](const auto& i) { std::string n = i.param; std::ranges::replace(n, '-', '_'); return n; });
