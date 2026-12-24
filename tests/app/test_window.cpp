// The real window with a virtual controller, in the private desktop of scripts/headless.sh. The controller exists only
// inside this process. AXY_GAME_DIR=<folder with AirXonix.exe>
#include <SDL3/SDL.h>
#include <cmath>
#include <cstdlib>
#include <gtest/gtest.h>
#include <thread>
#include "app/display.h"
#include "guest/guest.h"

using namespace airxonix;
namespace guest = axy::guest;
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
    const char* game = std::getenv("AXY_GAME_DIR");
    if (!game) GTEST_SKIP() << "AXY_GAME_DIR is not set";
    if (!std::getenv("AXY_HEADLESS_ID")) GTEST_SKIP() << "runs only inside scripts/headless.sh";
    std::string t = (fs::temp_directory_path() / "axy-window-XXXXXX").string();
    ASSERT_NE(::mkdtemp(t.data()), nullptr);
    const fs::path dir = t;
    Settings settings;
    settings.game_dir = game;
    settings.apply(Preset::Classic);
    settings.window_mode = WindowMode::Windowed; settings.width = 800; settings.height = 600; settings.pad_dead_zone = 0.25;
    ASSERT_TRUE(guest::init_memory());
    static Display display(settings, dir / "config.ini", dir);
    std::string error;
    ASSERT_TRUE(display.open(false, error)) << error;
    SessionOptions o;
    o.settings = settings; o.save_dir = dir / "saves"; o.registry_file = dir / "registry.ini";
    static Session* session = new Session(o);
    display.attach(*session);
    VirtualPad pad;
    pad.plug();
    ASSERT_NE(pad.stick, nullptr) << SDL_GetError();

    // The latest state, handed over by the guest thread.
    static std::mutex mutex;
    static std::shared_ptr<const gfx::Frame> latest;
    session->on_step([](const gfx::FramePtr& f, uint64_t) { std::lock_guard l(mutex); latest = f; });
    ASSERT_TRUE(session->start(error)) << error;

    using Clock = std::chrono::steady_clock;
    const auto begin = Clock::now();
    auto phase_start = begin;
    int phase = 0;
    float heading = 0, neutral = 0, after = 0, half = 0, full = 0, idle_speed = 0, fast = 0;
    bool paused_by_unplugging = false, resumed_down = false;
    const auto next = [&](float h) { ++phase; phase_start = Clock::now(); heading = h; };
    display.run([&] {
        std::shared_ptr<const gfx::Frame> f;
        { std::lock_guard l(mutex); f = latest; }
        const GameState* g = state_of(f.get());
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - phase_start).count();
        if (Clock::now() - begin > std::chrono::seconds(60) || guest::has_exited()) return false;
        if (!g) return true;
        switch (phase) {
        case 0: { // A leads through the menus: press for 100 ms, wait 700
            if (g->screen == Screen::Play) { pad.button(SDL_GAMEPAD_BUTTON_SOUTH, false); if (ms > 0) next(g->heading); break; }
            const auto beat = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begin).count() % 800;
            pad.button(SDL_GAMEPAD_BUTTON_SOUTH, beat < 100);
            break;
        }
        case 1: pad.axis(0, 0.2); if (ms > 400) { neutral = g->heading - heading; next(g->heading); } break;   // inside the dead zone
        case 2: pad.axis(0, -0.6); if (ms > 400) { half = g->heading - heading; next(g->heading); } break;     // a little left
        case 3: pad.axis(0, -1); if (ms > 400) { full = g->heading - heading; pad.axis(0, 0); idle_speed = g->speed; next(g->heading); } break;
        case 4: // nothing left over once the stick is back
            if (ms > 60 && after == 0) { heading = g->heading; after = 1; }
            if (ms > 400) { after = g->heading - heading; next(0); }
            break;
        case 5: pad.button(SDL_GAMEPAD_BUTTON_SOUTH, true); if (ms > 600) { fast = g->speed; next(0); } break;  // A is "faster" while playing
        case 6: // unplugged with a button held: the button goes up and the game pauses
            if (pad.stick) pad.unplug();
            paused_by_unplugging |= g->paused;
            if (ms > 800) { resumed_down = axy::win32::key_down(0x26); return false; }
            break;
        }
        return true;
    });
    session->stop();
    EXPECT_EQ(phase, 6) << "stopped early";
    EXPECT_NEAR(neutral, 0, 0.02);
    EXPECT_GT(half, 0.02) << "left turns the heading up";
    EXPECT_GT(full, half * 1.5f) << "the stick is analogue";
    EXPECT_NEAR(after, 0, 0.02) << "still turning after the release";
    EXPECT_GT(fast, idle_speed + 0.01f);
    EXPECT_TRUE(paused_by_unplugging);
    EXPECT_FALSE(resumed_down) << "the held button stayed down";
    display.close();
    std::error_code ec;
    fs::remove_all(dir, ec);
}
