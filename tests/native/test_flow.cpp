// The whole native game without a copy of the original: its own small level table, no pictures, no sounds.
#include <gtest/gtest.h>
#include <algorithm>
#include <map>
#include "game/game.h"
#include "game/levels.h"

using namespace airxonix;
using namespace airxonix::game;
namespace key = engine::key;

namespace {
struct MemoryFiles : ProfileFiles {
    std::map<std::string, std::string> files;
    std::optional<std::string> read(const char* name) override {
        const auto f = files.find(name);
        return f == files.end() ? std::nullopt : std::optional(f->second);
    }
    void write(const char* name, std::string_view contents) override { files[name] = contents; }
};

std::shared_ptr<data::GameData> two_small_levels() {
    auto data = std::make_shared<data::GameData>();
    data->edition = "milka_ENG";
    data->sounds = std::make_shared<engine::SoundBank>();
    LevelTable& table = data->levels;
    table.mode_count = 1;
    std::ranges::copy("EASY       ", table.mode_names[0]);
    table.level_counts[0] = 2;
    for (int i : {0, 1}) {
        table.levels[i].ball_speed = 20;
        table.levels[i].soft_ball_count = 1;
    }
    return data;
}

struct Playthrough {
    std::shared_ptr<MemoryFiles> files = std::make_shared<MemoryFiles>();
    Game game{Setup{.data = two_small_levels(), .files = files, .music = {}, .sound_output = {}, .screen = {.height = 480}}};
    bool running = true;

    bool step() { return running = running && game.step(20) != nullptr; }
    std::optional<FlowScreen> screen() const { return game.shown().screen; }
    // Runs until the screen is shown and takes keys. False when it does not come.
    bool reach(FlowScreen wanted, int most_steps = 2000) {
        for (int i = 0; i < most_steps && running; ++i, step())
            if (screen() == wanted && game.shown().takes_keys) return true;
        return false;
    }
    void press(uint32_t k) {
        game.keys.press(k);
        step();
        game.keys.release(k);
        step();
    }
    bool begin_level() {
        if (!reach(FlowScreen::MainMenu)) return false;
        press(key::Enter);
        if (!reach(FlowScreen::GameSelect)) return false;
        press(key::Enter);
        return reach(FlowScreen::Play);
    }
    void run_out_of_time() { game.world.time_left_ms = 1; }
    void capture_everything() { std::fill_n(game.world.field.begin(), kFieldCells * kFieldCells, uint8_t(FieldCell::Filled)); }
};
} // namespace

TEST(Flow, FromTheMenuThroughAWholeGameAndOut) {
    Playthrough p;
    ASSERT_TRUE(p.begin_level());
    EXPECT_EQ(p.game.world.level_number, 1u);
    EXPECT_EQ(p.game.world.lives, 3);

    p.press('P');
    ASSERT_TRUE(p.reach(FlowScreen::Pause));
    const int time_left = p.game.world.time_left_ms;
    for (int i = 0; i < 100; ++i) p.step();
    EXPECT_EQ(p.game.world.time_left_ms, time_left);
    p.press(key::Space);
    ASSERT_TRUE(p.reach(FlowScreen::Play));

    p.press(key::F2);
    ASSERT_TRUE(p.reach(FlowScreen::SaveGame));
    p.press(key::Enter);
    ASSERT_TRUE(p.reach(FlowScreen::Play));
    EXPECT_EQ(p.game.options.slots[0].used, 1u);
    EXPECT_EQ(p.game.options.slots[0].level, 1u);

    p.run_out_of_time();
    ASSERT_TRUE(p.reach(FlowScreen::LifeLost));
    ASSERT_TRUE(p.reach(FlowScreen::Play));
    EXPECT_EQ(p.game.world.lives, 2);
    EXPECT_GE(p.game.world.time_left_ms, 30'000);                       // at least half the time comes back

    p.capture_everything();
    ASSERT_TRUE(p.reach(FlowScreen::LevelClear));
    ASSERT_TRUE(p.reach(FlowScreen::LevelTitle));
    ASSERT_TRUE(p.reach(FlowScreen::Play));
    EXPECT_EQ(p.game.world.level_number, 2u);
    EXPECT_EQ(p.game.world.lives, 2);

    p.capture_everything();
    ASSERT_TRUE(p.reach(FlowScreen::ModeComplete));
    const auto score = uint32_t(p.game.world.score);
    for (int i = 0; i < 700; ++i) p.step();                             // keys count when the last height is reached, and 7 s later
    p.press(key::Space);
    ASSERT_TRUE(p.reach(FlowScreen::HighScores));
    EXPECT_TRUE(p.game.shown().entering_name);
    p.game.keys.type('A');
    p.step(), p.step();
    p.press(key::Enter);
    p.press(key::Escape);
    ASSERT_TRUE(p.reach(FlowScreen::MainMenu));
    EXPECT_TRUE(std::ranges::contains(p.game.high_scores.tables[0].scores, score));
    EXPECT_TRUE(p.files->files.contains("hscore.bin"));

    p.press(key::Escape);                                               // marks "exit"
    p.press(key::Enter);
    for (int i = 0; i < 500 && p.running; ++i) p.step();
    EXPECT_FALSE(p.running);
    EXPECT_EQ(p.files->files["gameinf.bin"].size(), sizeof(GameOptions));
}

TEST(Flow, TheLastLifeEndsTheGame) {
    Playthrough p;
    ASSERT_TRUE(p.begin_level());
    for (int lives : {2, 1, 0}) {
        p.run_out_of_time();
        ASSERT_TRUE(p.reach(FlowScreen::LifeLost));
        EXPECT_EQ(p.game.world.lives, lives);
        if (lives != 0) { ASSERT_TRUE(p.reach(FlowScreen::Play)); }
    }
    for (int i = 0; i < 250; ++i) p.step();                             // "game over" takes keys after four seconds
    p.press(key::Space);
    EXPECT_TRUE(p.reach(FlowScreen::HighScores));
}

TEST(Flow, TheGameMenuLeavesAndReturns) {
    Playthrough p;
    ASSERT_TRUE(p.begin_level());
    p.press(key::Escape);
    ASSERT_TRUE(p.reach(FlowScreen::GameMenu));
    for (int i = 0; i < 60; ++i) p.step();
    p.press(key::Escape);                                               // back to the level
    ASSERT_TRUE(p.reach(FlowScreen::Play));
    p.press(key::Escape);
    for (int i = 0; i < 60; ++i) p.step();
    p.press(key::Enter);                                                // the first line leaves
    EXPECT_TRUE(p.reach(FlowScreen::MainMenu));
}

TEST(Flow, RestartKeepsTheProgressOfTheLevel) {
    Playthrough p;
    ASSERT_TRUE(p.begin_level());
    p.capture_everything();
    ASSERT_TRUE(p.reach(FlowScreen::LevelTitle));
    ASSERT_TRUE(p.reach(FlowScreen::Play));
    const int score = p.game.world.round_start_score;
    p.game.world.score += 1234;
    p.press(key::Backspace);
    ASSERT_TRUE(p.reach(FlowScreen::LevelTitle));
    EXPECT_EQ(p.game.world.level_number, 2u);
    EXPECT_EQ(p.game.world.round_start_score, score);
}

TEST(Flow, ACustomLevelReplacesOnlyTheFirst) {
    Playthrough p;
    auto level = std::make_shared<CustomLevel>(CustomLevel::blank());
    level->record.ball_speed = 20;
    level->record.soft_ball_count = 3;
    level->time_limit = 90;
    p.game.custom_level = level;
    ASSERT_TRUE(p.begin_level());
    EXPECT_EQ(p.game.world.ball_count, 3u);
    EXPECT_GT(p.game.world.time_left_ms, 80 * 1024);
    p.capture_everything();
    ASSERT_TRUE(p.reach(FlowScreen::LevelTitle));
    ASSERT_TRUE(p.reach(FlowScreen::Play));
    EXPECT_EQ(p.game.world.ball_count, 1u);
    EXPECT_LE(p.game.world.time_left_ms, 60 * 1024);
}

TEST(Flow, ACopyGoesOnLikeTheOriginal) {
    Playthrough p;
    ASSERT_TRUE(p.begin_level());
    p.run_out_of_time();
    ASSERT_TRUE(p.reach(FlowScreen::LifeLost));                         // copied in the middle of a screen
    for (int i = 0; i < 60; ++i) p.step();
    Game copy = p.game;
    for (int i = 0; i < 400; ++i) {
        const auto ours = p.game.step(20), theirs = copy.step(20);
        ASSERT_TRUE(ours && theirs);
        ASSERT_EQ(p.game.random, copy.random) << "step " << i;
        ASSERT_EQ(ours->tl_vertices.size(), theirs->tl_vertices.size()) << "step " << i;
    }
    EXPECT_EQ(p.screen(), copy.shown().screen);
    EXPECT_EQ(p.game.world.balls[0].cell_x, copy.world.balls[0].cell_x);
}
