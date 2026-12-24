#include "app/display.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <utility>
#include "app/keys.h"
#include "core/log.h"
#include "guest/guest.h"
#include "presentation/scene.h"
#include "win32/host.h"

using namespace axy;
namespace fs = std::filesystem;
namespace airxonix {
namespace {
constexpr int kUp = 0x26, kDown = 0x28, kLeft = 0x25, kRight = 0x27, kEnter = 13, kEscape = 27, kPause = 0x13, kControl = 0x11;
} // namespace

Display::Display(Settings s, fs::path config, fs::path screenshots) : settings_(std::move(s)), config_file_(std::move(config)), screenshots_(std::move(screenshots)) {}
Display::~Display() { close(); }

bool Display::open(bool hidden, std::string& error) {
    SDL_SetHint(SDL_HINT_APP_NAME, "AirXonix");
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) { error = SDL_GetError(); return false; }
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) log::warn(log::Cat::Input, "no controllers: {}", SDL_GetError());
    render::WindowRequest r;
    r.title = "AirXonix"; r.display = settings_.display; r.hidden = hidden; r.vsync = settings_.vsync; r.hdr = settings_.graphics.hdr;
    fullscreen_ = settings_.window_mode != WindowMode::Windowed;
    r.fullscreen = fullscreen_; r.exclusive = settings_.window_mode == WindowMode::Fullscreen;
    r.width = settings_.width; r.height = settings_.height;
    if (!r.width || !r.height) {
        SDL_Rect area{0, 0, 1280, 800};
        SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area);
        r.height = std::max(area.h * 3 / 4, 480); r.width = std::min(settings_.aspect == Aspect::Wide ? r.height * 16 / 9 : r.height * 4 / 3, area.w);
    }
    auto opened = render::open_window(r, settings_.renderer, settings_.graphics);
    if (!opened.renderer) { error = opened.error; return false; }
    window_ = opened.window; renderer_ = std::move(opened.renderer);
    // The desktop decides the size of a full-screen window a moment later, and the game's picture is shaped after it.
    if (fullscreen_ && !hidden) SDL_SyncWindow(window_);
    SDL_PumpEvents();
    SDL_GetWindowSizeInPixels(window_, &width_, &height_);
    return true;
}
double Display::aspect() const {
    if (settings_.aspect == Aspect::Original || height_ <= 0) return 4.0 / 3.0;
    return std::clamp(double(width_) / height_, 4.0 / 3.0, 32.0 / 9.0);
}
void Display::attach(Session& s) {
    session_ = &s;
    s.on_notice([this](std::string t) { notice(std::move(t)); });
    s.on_event([this](Event e) { rumble_ = int(e) + 1; });
    s.on_message([this](std::string t, std::string c, uint32_t f) { return message(t, c, f); });
}
void Display::close() {
    if (pad_) { SDL_CloseGamepad(pad_); pad_ = nullptr; }
    renderer_.reset();
    if (window_) { SDL_DestroyWindow(window_); window_ = nullptr; }
    std::lock_guard l(mutex_);
    for (auto& q : questions_) q->answer.set_value(1);
    questions_.clear();
}
const GameState* Display::state() const { return state_of(shown_.get()); }
void Display::notice(std::string t) { std::lock_guard l(mutex_); incoming_.push_back(std::move(t)); }
int Display::message(const std::string& text, const std::string& caption, uint32_t flags) {
    auto q = std::make_shared<Question>(text, caption, flags, std::promise<int>());
    auto answer = q->answer.get_future();
    { std::lock_guard l(mutex_); questions_.push_back(q); }
    while (answer.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready) if (guest::has_exited()) return 1;
    return answer.get();
}

// ---- input ---------------------------------------------------------------------------------------------
void Display::send_key(int vk, bool down, bool repeat, int scancode, bool extended) {
    if (session_) session_->input().push({InputEvent::Key, vk, down ? repeat ? 2 : 1 : 0, scancode | int(extended) << 8, {}}, session_->now_ms());
}
void Display::press(uint64_t source, int vk, bool down, bool repeat, int scancode, bool extended) {
    const auto was = held_.find(source);
    if (down) {
        if (was != held_.end() && was->second != vk) { send_key(was->second, false); held_.erase(was); }
        if (!vk) return;
        held_[source] = vk;
        send_key(vk, true, repeat, scancode, extended);
    } else if (was != held_.end()) {
        send_key(was->second, false, false, scancode, extended);
        held_.erase(was);
    }
}
void Display::apply_window_mode() { render::set_window_mode(window_, fullscreen_, settings_.window_mode == WindowMode::Fullscreen, settings_.display); }
void Display::toggle_fullscreen() { fullscreen_ = !fullscreen_; apply_window_mode(); }
// What an assigned key or button does. `source` tells one key or button from another, see press().
void Display::perform(Action a, bool down, uint64_t source) {
    const ActionInfo& what = info(a);
    if (what.game_key) {
        if (session_->replaying()) { if (a == Action::Back && down) quit_ = true; return; } // the recorded player owns the game's keys
        if (!what.with_control) { press(source, what.game_key, down); return; }
        if (down) { send_key(kControl, true); tap(what.game_key); send_key(kControl, false); }
        return;
    }
    if (!down) return;
    switch (a) {
    case Action::ToggleEnhanced: // compare the original picture with the enhanced one
        settings_.graphics.enhanced = !settings_.graphics.enhanced;
        renderer_->set_options(settings_.graphics);
        notice(settings_.graphics.enhanced ? "Enhanced graphics" : "Classic graphics");
        break;
    case Action::Screenshot: screenshot(); break;
    case Action::Overlay: settings_.overlay = !settings_.overlay; break;
    case Action::Fullscreen: toggle_fullscreen(); break;
    case Action::SaveCheckpoint: if (session_->practice()) session_->save_checkpoint(); break;
    case Action::LoadCheckpoint: if (session_->practice()) session_->load_checkpoint(); break;
    default: break;
    }
}
bool Display::window_shortcut(const SDL_Event& e) { // fixed, as everywhere on the desktop
    if (!(e.key.mod & SDL_KMOD_ALT)) return false;
    const bool down = e.key.down && !e.key.repeat;
    if (e.key.scancode == SDL_SCANCODE_RETURN) { if (down) toggle_fullscreen(); return true; }
    if (e.key.scancode == SDL_SCANCODE_F4) { if (down) quit_ = true; return true; }
    return false;
}
bool Display::replay_control(const SDL_Event& e) {
    Timeline& time = session_->timeline();
    const bool down = e.key.down && !e.key.repeat;
    switch (e.key.scancode) {
    case SDL_SCANCODE_SPACE: if (down) { user_paused_ = !user_paused_; time.set_paused(user_paused_); } return true;
    case SDL_SCANCODE_PERIOD: if (e.key.down) { user_paused_ = true; time.set_paused(true); time.step_once(); } return true;
    case SDL_SCANCODE_UP: case SDL_SCANCODE_KP_PLUS: case SDL_SCANCODE_EQUALS: if (down) { replay_speed_ = std::min(replay_speed_ * 2, 16.0); time.set_speed(replay_speed_); } return true;
    case SDL_SCANCODE_DOWN: case SDL_SCANCODE_KP_MINUS: case SDL_SCANCODE_MINUS: if (down) { replay_speed_ = std::max(replay_speed_ / 2, 0.125); time.set_speed(replay_speed_); } return true;
    default: return false;
    }
}
void Display::key(const SDL_Event& e) {
    if (window_shortcut(e) || (session_->replaying() && replay_control(e))) return;
    const auto k = from_scancode(e.key.scancode);
    if (!k) return;
    const int vk = int(k->vk);
    const uint64_t source = kKeyboard | uint64_t(e.key.scancode);
    if (!typing_) {
        auto action = settings_.bindings.by_key(vk);
        if (!action && settings_.wasd) action = vk == 'W' ? std::optional(Action::Up) : vk == 'S' ? std::optional(Action::Down) : vk == 'A' ? std::optional(Action::Left) : vk == 'D' ? std::optional(Action::Right) : std::nullopt;
        if (action) { if (!e.key.repeat) perform(*action, e.key.down, source); return; }
    }
    if (vk == 0x12 || session_->replaying()) return;                      // Alt alone would open a window menu on Windows
    press(source, vk, e.key.down, e.key.repeat, int(k->scancode), k->extended);
}
void Display::pad_button(int button, bool down) {
    const uint64_t source = kPad | uint64_t(button);
    const auto action = settings_.bindings.by_button(button);
    if (action) perform(*action, down, source);
    else if (!down) press(source, 0, false);
}
// The game knows four directions and lets only one of them count, so a stick gives exactly one key at a time.
void Display::pad_steer() {
    int want = 0;
    if (pad_ && focused_ && !session_->replaying()) {
        const double x = SDL_GetGamepadAxis(pad_, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0, y = SDL_GetGamepadAxis(pad_, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0;
        want = stick_direction(x, y, settings_.pad_dead_zone, settings_.pad_snap, stick_keys_);
    }
    constexpr std::pair<int, int> map[] = {{kStickUp, kUp}, {kStickDown, kDown}, {kStickLeft, kLeft}, {kStickRight, kRight}};
    for (auto [bit, vk] : map) if ((want ^ stick_keys_) & bit) send_key(vk, want & bit);
    stick_keys_ = want;
}
void Display::set_focus(bool on) {
    if (focused_ == on) return;
    focused_ = on;
    if (!on) { session_->input().release_all(); held_.clear(); stick_keys_ = 0; }
    session_->timeline().set_paused(!on || user_paused_);
    win32::set_audio_paused(!on);
}
void Display::handle(const SDL_Event& e) {
    const GameState* s = state();
    const bool playing = s && s->screen == Screen::Play;
    const bool live = !session_->replaying();
    switch (e.type) {
    case SDL_EVENT_QUIT: case SDL_EVENT_WINDOW_CLOSE_REQUESTED: quit_ = true; break;
    case SDL_EVENT_WINDOW_FOCUS_LOST: set_focus(false); break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED: set_focus(true); break;
    case SDL_EVENT_WINDOW_MINIMIZED: case SDL_EVENT_WINDOW_OCCLUDED: case SDL_EVENT_WINDOW_HIDDEN: visible_ = false; break;
    case SDL_EVENT_WINDOW_RESTORED: case SDL_EVENT_WINDOW_EXPOSED: case SDL_EVENT_WINDOW_SHOWN: visible_ = true; break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: SDL_GetWindowSizeInPixels(window_, &width_, &height_); break;
    case SDL_EVENT_DID_ENTER_BACKGROUND: set_focus(false); break;           // suspend on portable devices
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: key(e); break;
    case SDL_EVENT_TEXT_INPUT: if (live && typing_) session_->input().push({InputEvent::Text, 0, 0, 0, e.text.text}, session_->now_ms()); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: // the original menus know only keys
        if (!live || playing || e.button.which == SDL_TOUCH_MOUSEID) break;
        if (e.button.button == SDL_BUTTON_LEFT) tap(kEnter); else if (e.button.button == SDL_BUTTON_RIGHT) tap(kEscape);
        break;
    case SDL_EVENT_MOUSE_WHEEL: if (live && !playing) for (int i = 0; i < std::min(std::abs(int(e.wheel.y)), 5); ++i) tap(e.wheel.y > 0 ? kUp : kDown); break;
    case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED: { // in play: the side of the screen that is nearest to the finger
        if (!live) break;
        const float x = e.tfinger.x, y = e.tfinger.y;
        const bool down = e.type == SDL_EVENT_FINGER_DOWN;
        const uint64_t finger = kFinger | (uint64_t(e.tfinger.fingerID) & ~(15ull << 60));
        if (!down) press(finger, 0, false);
        else if (playing && x < 0.12f && y < 0.12f) tap(kEscape);
        else if (playing) press(finger, std::fabs(x - 0.5f) > std::fabs(y - 0.5f) ? x < 0.5f ? kLeft : kRight : y < 0.5f ? kUp : kDown, true);
        else tap(x < 0.12f && y < 0.12f ? kEscape : y < 0.33f ? kUp : y > 0.67f ? kDown : kEnter);
        break;
    }
    case SDL_EVENT_GAMEPAD_ADDED: if (!pad_) { pad_ = SDL_OpenGamepad(e.gdevice.which); if (pad_) notice(std::string("Controller: ") + SDL_GetGamepadName(pad_)); } break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (pad_ && SDL_GetGamepadID(pad_) == e.gdevice.which) {
            SDL_CloseGamepad(pad_); pad_ = nullptr;
            for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) press(kPad | uint64_t(b), 0, false);
            pad_steer();                                                   // lets go of held directions
            if (playing) tap(kPause);
            notice("Controller disconnected");
            int n = 0;
            if (SDL_JoystickID* ids = SDL_GetGamepads(&n)) { if (n) pad_ = SDL_OpenGamepad(ids[0]); SDL_free(ids); }
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: if (focused_ && pad_ && SDL_GetGamepadID(pad_) == e.gbutton.which) pad_button(e.gbutton.button, e.gbutton.down); break;
    default: break;
    }
}
void Display::update_cursor_and_typing() {
    const GameState* s = state();
    if (fullscreen_ == SDL_CursorVisible()) { if (fullscreen_) SDL_HideCursor(); else SDL_ShowCursor(); }
    const bool typing = focused_ && !session_->replaying() && s && s->entering_name;
    if (typing != typing_) { typing_ = typing; if (typing) SDL_StartTextInput(window_); else SDL_StopTextInput(window_); }
}

// ---- output --------------------------------------------------------------------------------------------
void Display::screenshot() {
    if (!shown_) return;
    gfx::Image image;
    std::string error;
    if (!renderer_->capture(scene_, nullptr, width_, height_, image, error)) { notice("No screenshot: " + error); return; }
    std::error_code ec;
    fs::create_directories(screenshots_, ec);
    const std::time_t t = std::time(nullptr);
    std::tm tm{}; localtime_r(&t, &tm);
    char name[64]; std::strftime(name, sizeof name, "airxonix-%Y%m%d-%H%M%S.png", &tm);
    SDL_Surface* s = SDL_CreateSurfaceFrom(image.width, image.height, SDL_PIXELFORMAT_RGBA32, image.rgba.data(), image.width * 4);
    const bool ok = s && SDL_SavePNG(s, (screenshots_ / name).c_str());
    SDL_DestroySurface(s);
    notice(ok ? std::string("Saved ") + name : std::string("No screenshot: ") + SDL_GetError());
}
// The best earlier run as a short track of light where its player was at this moment: it lies outside the simulation and
// touches nothing.
void Display::draw_ghost(const GameState& s) {
    constexpr uint32_t kShownMs = 1200;
    constexpr float kWidth = 0.0009f, kAboveGround = 0.0006f;
    const auto ghost = session_->ghost();
    if (!settings_.ghost || !ghost || s.screen != Screen::Play || !shown_ || shown_->cameras.empty()) return;
    const uint32_t now = session_->attempt_ms();
    const auto end = std::ranges::upper_bound(*ghost, now, {}, &Session::GhostPoint::time_ms);
    if (end == ghost->begin()) return;
    render::Scene::Mesh m;
    m.surface = render::Surface::Glow; m.rgb = {0.25f, 0.55f, 0.9f};
    for (auto it = end - 1; it != ghost->begin() && now - it->time_ms < kShownMs; --it) {
        const gfx::Vec3 p = it->position, q = (it - 1)->position;
        const float dx = p.x - q.x, dz = p.z - q.z, length = std::hypot(dx, dz);
        if (length < 1e-6f || length > 6 * kCellSize) continue;
        const float width = kWidth * (1 - float(now - it->time_ms) / kShownMs), nx = -dz / length * width, nz = dx / length * width;
        const uint32_t base = uint32_t(m.vertices.size());
        for (const gfx::Vec3& c : {p, q}) for (const float side : {1.f, -1.f}) m.vertices.push_back({{c.x + nx * side, c.y + kAboveGround, c.z + nz * side}, 1, {0, 1, 0}, 0, 0});
        for (const uint32_t k : {0u, 1u, 2u, 2u, 1u, 3u}) m.indices.push_back(base + k);
    }
    if (!m.indices.empty()) scene_.meshes.push_back(std::move(m));
}
void Display::draw_developer_overlay(const Timeline::View& v) {
    const GameState* s = state();
    const render::Stats& r = renderer_->stats();
    std::vector<std::string> lines;
    const auto& f = stats_.intervals;
    const size_t n = std::min<size_t>(f.size(), 120);
    float sum = 0;
    for (size_t i = f.size() - n; i < f.size(); ++i) sum += f[i];
    lines.push_back(std::format("{:.0f} FPS  gpu {:.2f} ms  cpu {:.2f} ms", sum > 0 ? 1000.f * float(n) / sum : 0, r.gpu_ms, stats_.cpu.empty() ? 0.f : stats_.cpu.back()));
    lines.push_back(std::format("{} {}  {}x{}{}{}", r.backend, r.device, width_, height_, r.hdr ? " HDR" : "", r.ray_query ? " RT" : ""));
    lines.push_back(std::format("step {} ms  sim {:.2f} ms  alpha {:.2f}  input {:.1f} ms", settings_.step_ms, session_->timeline().compute_ms(), v.alpha, session_->input_age_ms()));
    lines.push_back(std::format("draws {}  triangles {}  vram {} MiB", r.draw_calls, r.triangles, r.video_memory >> 20));
    if (s && in_level(s->screen)) {
        const auto& p = s->player;
        lines.push_back(std::format("{}  mode {} level {}/{}  score {}  lives {}", screen_name(s->screen), s->mode, s->level, s->levels_in_mode, s->score, s->lives));
        lines.push_back(std::format("player {},{} > {},{} rest {:.2f}  speed {:.4f}/{:.4f}  trail {}", p.from.x, p.from.z, p.to.x, p.to.z, p.remainder, p.speed, p.speed_limit, s->trail_count));
        lines.push_back(std::format("captured {}%  cells {}-{}/{}  time {:.1f}  game step {} ms", s->percent, s->filled_cells, s->initial_filled_cells, s->required_cells, s->time_left_ms / 1024.0, s->step_ms));
        lines.push_back(std::format("balls {}  mines {}  digger {}  chaser {}  enemy speed {:.2f}", s->ball_count, s->mine_count, s->digger.present, s->chaser.present, s->enemy_speed_factor));
    }
    for (const auto& p : r.passes) lines.push_back(std::format("  {:<22} {:.3f} ms", p.name, p.ms));
    const float size = 8 * std::max(1.f, std::round(float(height_) / 720.f * float(settings_.ui_scale)));
    size_t longest = 0;
    for (const auto& l : lines) longest = std::max(longest, l.size());
    overlay_.box(4, 4, float(longest + 1) * size, float(lines.size() + 1) * size * 1.35f + 60, 0xb0000000);
    float y = 4 + size / 2;
    for (const auto& l : lines) { overlay_.text(4 + size / 2, y, size, l); y += size * 1.35f; }
    for (size_t i = f.size() - n; i < f.size(); ++i) {
        const float h = std::min(f[i] * 2, 50.f);
        overlay_.box(4 + size / 2 + float(i - (f.size() - n)) * 3, y + 52 - h, 2, h, f[i] > 17.5f ? 0xff4060ff : 0xff60d060);
    }
    if (s && in_level(s->screen)) draw_simulation_lines(*s);
}
// What the simulation really works with: the edge of the filled area, the trail cells, the centres and directions.
void Display::draw_simulation_lines(const GameState& s) {
    constexpr uint32_t kEdge = 0xff40ffff, kTrail = 0xff00a0ff, kBurning = 0xff2020ff, kEnemy = 0xffff60ff, kPlayer = 0xff40ff40, kBonus = 0xffffe040;
    constexpr float kAhead = 400;                                            // ms of movement shown
    const auto corner = [](int x, int z, float y) { return gfx::Vec3{kFieldMinimum + float(x) * kCellSize, y, kFieldMinimum + float(z) * kCellSize}; };
    const auto line = [&](gfx::Vec3 a, gfx::Vec3 b, uint32_t rgba) { scene_.lines.push_back({a, b, rgba}); };
    const auto square = [&](int x, int z, float y, uint32_t rgba) {
        line(corner(x, z, y), corner(x + 1, z, y), rgba); line(corner(x + 1, z, y), corner(x + 1, z + 1, y), rgba);
        line(corner(x + 1, z + 1, y), corner(x, z + 1, y), rgba); line(corner(x, z + 1, y), corner(x, z, y), rgba);
    };
    for (int z = 0; z < kFieldCells; ++z) for (int x = 0; x < kFieldCells; ++x) {
        const bool filled = s.is_filled(x, z);
        if (x + 1 < kFieldCells && filled != s.is_filled(x + 1, z)) line(corner(x + 1, z, kFilledHeight), corner(x + 1, z + 1, kFilledHeight), kEdge);
        if (z + 1 < kFieldCells && filled != s.is_filled(x, z + 1)) line(corner(x, z + 1, kFilledHeight), corner(x + 1, z + 1, kFilledHeight), kEdge);
    }
    for (const TrailCell& c : s.all_trail()) square(c.cell_x, c.cell_z, 0.001f, c.burning ? kBurning : kTrail);
    const auto mover = [&](gfx::Vec3 at, float vx, float vz, uint32_t rgba) {
        const float r = kCellSize;
        line({at.x - r, at.y, at.z}, {at.x + r, at.y, at.z}, rgba); line({at.x, at.y, at.z - r}, {at.x, at.y, at.z + r}, rgba);
        line(at, {at.x + vx * kAhead, at.y, at.z + vz * kAhead}, rgba);
    };
    for (const BallState& b : s.all_balls()) mover(b.position, b.velocity_x, b.velocity_z, kEnemy);
    for (const MineState& m : s.all_mines()) mover(m.position, m.velocity_x, m.velocity_z, kEnemy);
    for (const RovingEnemy* e : {&s.digger, &s.chaser}) if (e->present) mover(e->position, e->velocity_x, e->velocity_z, kEnemy);
    for (const BonusState& b : s.bonuses) if (b.visible) square(b.cell.x, b.cell.z, 0.0085f, kBonus);
    square(s.player.to.x, s.player.to.z, s.player.position.y, kPlayer);
}
void Display::draw(double dt) {
    const auto begin = std::chrono::steady_clock::now();
    const Timeline::View v = session_->timeline().view(begin, settings_.low_latency || !settings_.graphics.smooth);
    if (!v.current) return;
    shown_ = v.current;
    wall_ += dt;
    seconds_ += session_->timeline().paused() ? 0 : dt;
    if (!audio_set_ && state()) { audio_set_ = true; win32::set_audio_paused(!focused_); } // the device exists only now
    build_scene(v.previous, v.current, v.alpha, seconds_, settings_, scene_);
    scene_.lines.clear();
    overlay_.begin();
    if (const GameState* s = state()) draw_ghost(*s);
    if (settings_.overlay) draw_developer_overlay(v);
    const float size = 8 * std::max(1.f, std::round(float(height_) / 480.f * float(settings_.ui_scale)));
    if (session_->replaying()) {
        const float w = float(width_) * 0.5f, x = (float(width_) - w) / 2, y = float(height_) - size * 2.5f;
        overlay_.box(x, y, w, size * 2, 0xa0000000);
        overlay_.box(x, y, w * float(std::min(1.0, double(session_->step()) / double(std::max<uint64_t>(session_->replay_length(), 1)))), size * 0.25f, 0xffe0a040);
        const std::string t = std::format("REPLAY {:g}x{}  {}", replay_speed_, user_paused_ ? " paused" : "", session_->replay_status());
        overlay_.text((float(width_) - Overlay::width(t, size)) / 2, y + size * 0.6f, size, t);
    }
    {
        std::lock_guard l(mutex_);
        for (auto& t : incoming_) notes_.push_back({std::move(t), wall_ + 3});
        incoming_.clear();
    }
    std::erase_if(notes_, [&](const Note& n) { return n.until < wall_; });
    float y = size;
    for (const Note& n : notes_) {
        const float w = Overlay::width(n.text, size) + size;
        overlay_.box(float(width_) - w - size, y, w, size * 1.8f, 0xc0202020);
        overlay_.text(float(width_) - w - size / 2, y + size * 0.4f, size, n.text);
        y += size * 2;
    }
    std::string error;
    if (!renderer_->draw(scene_, overlay_.layer(), error) && !error.empty()) {
        log::error(log::Cat::Renderer, "{}", error);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "AirXonix", error.c_str(), window_);
        quit_ = true;
    }
    if (renderer_->stats().classic_only && !classic_only_told_) {
        classic_only_told_ = true;
        notice("The graphics device failed twice. The classic picture stays on until the next start.");
    }
    stats_.cpu.push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - begin).count());
    stats_.gpu.push_back(renderer_->stats().gpu_ms);
    if (picture_hook_) picture_hook_(v);
}
void Display::run(const std::function<bool()>& keep_going, bool uncapped) {
    using Clock = std::chrono::steady_clock;
    auto last = Clock::now(), deadline = last;
    const auto started = last;
    renderer_->set_vsync(settings_.vsync && !uncapped);
    keep_stats_ = uncapped;
    session_->timeline().set_paused(!focused_ || user_paused_);
    while (!quit_ && keep_going()) {
        for (SDL_Event e; SDL_PollEvent(&e);) handle(e);
        std::vector<std::shared_ptr<Question>> ask;
        { std::lock_guard l(mutex_); ask.swap(questions_); }
        for (auto& q : ask) { SDL_ShowSimpleMessageBox(q->flags & 0x10 ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION, q->caption.c_str(), q->text.c_str(), window_); q->answer.set_value(1); }
        const auto now = Clock::now();
        const double dt = std::min(std::chrono::duration<double>(now - last).count(), 0.25);
        if (!keep_stats_ && stats_.intervals.size() >= 4096) for (auto* v : {&stats_.intervals, &stats_.cpu, &stats_.gpu}) v->erase(v->begin(), v->end() - std::min<long>(long(v->size()), 256));
        stats_.intervals.push_back(std::chrono::duration<float, std::milli>(now - last).count());
        last = now;
        pad_steer();
        if (const int r = rumble_.exchange(0); r && pad_ && settings_.rumble) {
            const Event ev = Event(r - 1);
            const bool hard = ev == Event::LifeLost || ev == Event::TimeOver;
            SDL_RumbleGamepad(pad_, hard ? 0xb000 : 0x2000, hard ? 0x8000 : 0x5000, hard ? 400 : ev == Event::TrailHit ? 180 : 70);
        }
        update_cursor_and_typing();
        if (visible_ || uncapped) { draw(dt); ++stats_.presented; }
        const int limit = uncapped ? 0 : !visible_ ? 5 : !focused_ ? settings_.background_fps : settings_.fps_limit;
        if (limit) {
            // Even deadlines: sleep, then spin the last stretch; no burst of pictures after a stall.
            deadline = std::max(deadline + std::chrono::nanoseconds(1'000'000'000 / limit), Clock::now() - std::chrono::milliseconds(1));
            const auto spin = std::chrono::microseconds(focused_ ? 700 : 0);
            if (deadline - Clock::now() > spin) SDL_DelayNS(uint64_t(std::chrono::nanoseconds(deadline - spin - Clock::now()).count()));
            while (Clock::now() < deadline) {}
        } else deadline = Clock::now();
    }
    stats_.seconds += std::chrono::duration<double>(Clock::now() - started).count();
}
FrameStats Display::take_stats() { return std::exchange(stats_, {}); }
} // namespace airxonix
