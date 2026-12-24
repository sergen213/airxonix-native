// What a player relies on: which ground is captured, what the digger takes back, when a bonus comes and how a trail burns.
#include <gtest/gtest.h>
#include <algorithm>
#include "game/game.h"

namespace airxonix::game {
namespace {
struct NoFiles : ProfileFiles {
    std::optional<std::string> read(const char*) override { return std::nullopt; }
    void write(const char*, std::string_view) override {}
};
struct NoMusic : engine::MusicSource {
    engine::Samples load(int) override { return nullptr; }
};

Setup make_setup() {
    Setup setup;
    setup.data = std::make_shared<data::GameData>();
    setup.files = std::make_shared<NoFiles>();
    setup.music = std::make_shared<NoMusic>();
    return setup;
}

class Simulation : public testing::Test {
protected:
    Simulation() : game(make_setup()), world(game.world) {
        start_game(game, 1.0f, 1);
        start_round(game, LevelRecord{});
        // Nothing falls from the sky unless a test wants it.
        for (Bonus& bonus : world.bonuses) bonus.delay_ms = 1'000'000;
    }
    void put_ball(float x, float z) {
        Ball& ball = world.balls[world.ball_count++];
        ball = {};
        ball.cell_x = x;
        ball.cell_z = z;
        ball.velocity_x = ball.velocity_z = 0.01f;
    }
    void build_wall_at_column(int x) {
        for (int z = 0; z < kFieldCells; ++z) world.cell(x, z) = kFilledCell;
    }
    // The player has drawn a straight trail along column x and has arrived in row `end`, which is not part of it yet.
    void draw_trail(int x, int end) {
        world.trail.active = true;
        world.trail.length = 0;
        for (int z = 1; z < end; ++z) {
            world.trail.cells[world.trail.length++] = {uint8_t(x), 0, uint8_t(z), 0};
            world.cell(x, z) = kTrailCell;
        }
        Player& player = world.player;
        player.from_x = player.to_x = x;
        player.from_z = end - 1;
        player.to_z = end;
        player.cell_remainder = 0;
        player.speed = player.speed_limit;
        world.input.forward = true;
    }
    void let_it_rise() {
        for (int i = 0; i < 50; ++i) update_rising_cells_and_effects(game, 10);
    }
    Game game;
    World& world;
};

TEST_F(Simulation, CapturesTheSideWithoutABall) {
    put_ball(50, 30);
    build_wall_at_column(20);
    capture_enclosed_regions(game);
    EXPECT_NE(world.cell(10, 30), kOpenCell);
    EXPECT_EQ(world.cell(50, 30), kOpenCell);
    EXPECT_EQ(world.cell(21, 1), kOpenCell);
    let_it_rise();
    EXPECT_EQ(world.cell(10, 30), kFilledCell);
}

TEST_F(Simulation, CornersDoNotConnectRegions) {
    put_ball(50, 30);
    for (int i = 0; i < kFieldCells; ++i) world.cell(i, i) = kFilledCell; // a diagonal of cells that touch only at their corners
    capture_enclosed_regions(game);
    EXPECT_NE(world.cell(30, 50), kOpenCell);
    EXPECT_EQ(world.cell(50, 49), kOpenCell);
}

TEST_F(Simulation, DiggerKeepsItsRegionOpenAndAMineDoesNot) {
    build_wall_at_column(20);
    world.digger.speed = 0.0001f;
    world.digger.x = 0.55f;
    world.digger.z = 0.5f;
    world.mine_count = 1;
    world.mines[0].cell_x = 10;
    world.mines[0].cell_z = 30;
    capture_enclosed_regions(game);
    EXPECT_EQ(world.cell(50, 30), kOpenCell);
    EXPECT_NE(world.cell(10, 30), kOpenCell);
}

TEST_F(Simulation, DiggerOpensFilledGround) {
    std::ranges::fill(world.field, kFilledCell);
    place_digger(game, 50);
    for (int i = 0; i < 100; ++i) update_digger(game, 10);
    EXPECT_GE(std::ranges::count(world.field, kOpenCell), 16);
    for (int i = 0; i < kFieldCells; ++i) EXPECT_EQ(world.cell(i, 0), kFilledCell);
}

TEST_F(Simulation, ClosingTheTrailFillsItExceptWhereItBurns) {
    put_ball(50, 30);
    draw_trail(30, kFieldCells - 2);
    world.trail.cells[9].burning = 1;
    TrailDirection direction{1};
    move_player(game, direction, 10);
    EXPECT_FALSE(world.trail.active);
    EXPECT_FALSE(world.player.died);
    EXPECT_EQ(world.cell(30, 5), kFilledCell);
    EXPECT_EQ(world.cell(30, 10), kOpenCell);
}

TEST_F(Simulation, ATrailLongerThanItsListStillBecomesGround) {
    put_ball(10.5f, 60.5f);
    draw_trail(30, kFieldCells - 2);
    world.trail.length = kTrailCapacity;
    std::ranges::fill(world.trail.cells, TrailCell{30, 0, 5, 0});
    TrailDirection direction{1};
    move_player(game, direction, 10);
    EXPECT_FALSE(world.trail.active);
    EXPECT_EQ(std::ranges::count(world.field, kTrailCell), 0);
    EXPECT_EQ(world.cell(30, 40), kFilledCell);
}

TEST_F(Simulation, CrossingTheOwnTrailIsDeadly) {
    draw_trail(30, 20);
    world.cell(30, 21) = kTrailCell;
    TrailDirection direction{1};
    move_player(game, direction, 10);
    EXPECT_TRUE(world.player.died);
}

TEST_F(Simulation, FireRunsAlongTheTrailToThePlayer) {
    draw_trail(30, 42); // 41 cells
    world.trail.hit = true;
    world.trail.hit_x = 30;
    world.trail.hit_z = 11;
    int elapsed = 0;
    for (; !world.player.died && elapsed < 2000; elapsed += 10) update_trail(game, 10);
    EXPECT_TRUE(world.player.died);
    EXPECT_NEAR(elapsed, 29 * 17, 30); // one cell in 17 ms
}

TEST_F(Simulation, RisingGroundStopsThePlayer) {
    Player& player = world.player;
    player.from_x = player.to_x = 30;
    player.from_z = player.to_z = 0;
    world.cell(30, 1) = 3;
    world.input.forward = true;
    TrailDirection direction;
    move_player(game, direction, 10);
    EXPECT_EQ(player.to_z, 0);
    world.cell(30, 1) = kFilledCell;
    world.input.forward = true;
    move_player(game, direction, 10);
    EXPECT_EQ(player.to_z, 1);
}

TEST_F(Simulation, MoreThanFourHundredCellsPerLifeCallTheLifeBonus) {
    Bonus& life = world.bonuses[size_t(BonusKind::Life)];
    world.lives = 1;
    const auto fill_cells = [&](int count) {
        for (int i = 0, z = 1; z < kFieldCells - 1; ++z)
            for (int x = 1; x < kFieldCells - 1 && i < count; ++x, ++i) world.cell(x, z) = kFilledCell;
        update_percent_and_score(game);
    };
    fill_cells(400);
    EXPECT_EQ(life.delay_ms, 1'000'000);
    fill_cells(401);
    EXPECT_EQ(life.delay_ms, 1000);
}

TEST_F(Simulation, HardBallsBreakGroundButNeverTheBorder) {
    put_ball(2.5f, 30.5f);
    world.balls[0].kind = BallKind::HardFirst;
    world.balls[0].velocity_x = -0.1f;
    build_wall_at_column(1);
    for (int i = 0; i < 200; ++i) update_balls(game, 10);
    EXPECT_GT(std::ranges::count(std::span(world.field).first(kFieldCells * kFieldCells), kOpenCell), 0);
    int broken = 0;
    for (int z = 0; z < kFieldCells; ++z) {
        broken += world.cell(1, z) == kOpenCell;
        EXPECT_EQ(world.cell(0, z), kFilledCell);
    }
    EXPECT_GT(broken, 0);
}
} // namespace
} // namespace airxonix::game
