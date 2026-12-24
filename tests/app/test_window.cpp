// The real window with a virtual controller, in the private desktop of scripts/headless.sh. The controller exists only
// inside this process. AIRXONIX_GAME_DIR=<folder with program.exe>
#include <SDL3/SDL.h>
#include <cstdlib>
#include <gtest/gtest.h>
#include <thread>
#include "app/display.h"
#include "game/game.h"

using namespace airxonix;
namespace fs = std::filesystem;
namespace {
struct VirtualPad {
    SDL_JoystickID id = 0;
    SDL_Joystick* stick = nullptr;
    void plug() {
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD; d.naxes = SDL_GAMEPAD_AXIS_COUNT; d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT; d.name = "Test controller";
        id = SDL_AttachVirtualJoystick(&d);
        stick = SDL_OpenJoystick(id);
    }
    void unplug() { SDL_CloseJoystick(stick); SDL_DetachVirtualJoystick(id); stick = nullptr; }
    void button(int b, bool down) { SDL_SetJoystickVirtualButton(stick, b, down); }
    void axis(int a, double v) { SDL_SetJoystickVirtualAxis(stick, a, Sint16(v * 32767)); }
};
} // namespace

TEST(Window, AControllerPlaysTheGame) {
    const char* game = std::getenv("AIRXONIX_GAME_DIR");
    if (!game) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    if (!std::getenv("AXY_HEADLESS_ID")) GTEST_SKIP() << "runs only inside scripts/headless.sh";
    std::string t = (fs::temp_directory_path() / "axy-window-XXXXXX").string();
    ASSERT_NE(::mkdtemp(t.data()), nullptr);
    const fs::path dir = t;
    Settings settings;
    settings.game_dir = game;
    settings.apply(Preset::Classic);
    settings.window_mode = WindowMode::Windowed; settings.width = 800; settings.height = 600; settings.pad_dead_zone = 0.25;
    Display display(settings, dir / "config.ini", dir);
    std::string error;
    ASSERT_TRUE(display.open(false, error)) << error;
    SessionOptions o;
    o.settings = settings; o.save_dir = dir / "saves";
    const auto session = std::make_unique<Session>(o);
    display.attach(*session);
    VirtualPad pad;
    pad.plug();
    ASSERT_NE(pad.stick, nullptr) << SDL_GetError();

    // The latest state, handed over by the game thread.
    std::mutex mutex;
    std::shared_ptr<const gfx::Frame> latest;
    // The key of the button, step by step while the game is played: the pause forgets all keys, held or not.
    bool was_down = false, still_down = false;
    session->on_step([&](const gfx::FramePtr& f, uint64_t) {
        std::lock_guard l(mutex);
        latest = f;
        if (const GameState* g = state_of(f.get()); g && g->screen == Screen::Play) { still_down = session->game().keys.is_down(engine::key::Up); was_down |= still_down; }
    });
    ASSERT_TRUE(session->start(error)) << error;

    using Clock = std::chrono::steady_clock;
    const auto begin = Clock::now();
    auto phase_start = begin;
    enum class Phase { Menus, InsideTheDeadZone, StickLeft, StickCentred, Trail, Unplugged } phase = Phase::Menus;
    gfx::Vec3 from;
    float drift = 0, moved_left = 0, coasted = 0;
    bool drew_a_trail = false, paused_by_unplugging = false;
    const auto next = [&](Phase p, const GameState& g) { phase = p; phase_start = Clock::now(); from = g.player.position; };
    display.run([&] {
        std::shared_ptr<const gfx::Frame> f;
        { std::lock_guard l(mutex); f = latest; }
        const GameState* g = state_of(f.get());
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - phase_start).count();
        if (Clock::now() - begin > std::chrono::seconds(60) || session->ended()) return false;
        if (!g) return true;
        const float dx = g->player.position.x - from.x;
        switch (phase) {
        case Phase::Menus: { // A leads through them: press for 100 ms, wait 700
            if (g->screen == Screen::Play) { pad.button(SDL_GAMEPAD_BUTTON_SOUTH, false); next(Phase::InsideTheDeadZone, *g); break; }
            const auto beat = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begin).count() % 800;
            pad.button(SDL_GAMEPAD_BUTTON_SOUTH, beat < 100);
            break;
        }
        case Phase::InsideTheDeadZone: pad.axis(0, 0.2); if (ms > 300) { drift = dx; next(Phase::StickLeft, *g); } break;
        case Phase::StickLeft: pad.axis(0, -0.8); pad.axis(1, 0.3); if (ms > 400) { moved_left = -dx; pad.axis(0, 0); pad.axis(1, 0); next(Phase::StickCentred, *g); } break;
        case Phase::StickCentred: // it stops at the next cell
            if (ms > 100 && ms < 200) from = g->player.position;
            if (ms > 400) { coasted = dx; next(Phase::Trail, *g); }
            break;
        case Phase::Trail: pad.button(SDL_GAMEPAD_BUTTON_DPAD_UP, true); drew_a_trail |= g->player.drawing_trail; if (ms > 500) next(Phase::Unplugged, *g); break;
        case Phase::Unplugged: // with a button held: the button goes up and the game pauses
            if (pad.stick) pad.unplug();
            paused_by_unplugging |= g->screen == Screen::Pause;
            return ms <= 800;
        }
        return true;
    });
    session->stop();
    EXPECT_EQ(int(phase), int(Phase::Unplugged)) << "stopped early";
    EXPECT_EQ(drift, 0);
    EXPECT_GT(moved_left, 3 * kCellSize);
    EXPECT_EQ(coasted, 0) << "still moving after the stick was let go";
    EXPECT_TRUE(drew_a_trail);
    EXPECT_TRUE(paused_by_unplugging);
    EXPECT_TRUE(was_down);
    EXPECT_FALSE(still_down) << "the held button stayed down";
    display.close();
    std::error_code ec;
    fs::remove_all(dir, ec);
}
