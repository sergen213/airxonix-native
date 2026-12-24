#include "presentation/autopilot.h"

namespace airxonix {
namespace {
enum Vk : uint32_t { Enter = 0x0d, Escape = 0x1b, Left = 0x25, Up = 0x26, Down = 0x28 };
} // namespace

// Decides which way to go. Placeholder: stands still.
struct Autopilot::Pilot {
    std::array<bool, 4> keys{}; // left, up, right, down
    void steer(const GameState&, uint64_t) { keys = {}; }
};

Autopilot::Autopilot(int mode) : pilot_(std::make_unique<Pilot>()), mode_(mode) {}
Autopilot::~Autopilot() = default;
Autopilot::Autopilot(Autopilot&&) noexcept = default;
Autopilot& Autopilot::operator=(Autopilot&&) noexcept = default;

// One press at a time: down, four steps, up, a pause.
void Autopilot::tap(std::vector<AutoKey>& out, uint32_t vk, uint64_t step, uint64_t pause) {
    if (held_ || step < wait_until_) return;
    out.push_back({vk, true});
    held_ = vk; release_at_ = step + 4; wait_until_ = release_at_ + pause;
    ++menu_step_;
}

std::vector<AutoKey> Autopilot::update(const GameState& s, uint64_t step) {
    std::vector<AutoKey> out;
    if (held_ && step >= release_at_) { out.push_back({held_, false}); held_ = 0; }
    if (s.screen != screen_) { screen_ = s.screen; screen_since_ = step; menu_step_ = 0; }
    std::array<bool, 4> want{};
    switch (s.screen) {
    case Screen::MainMenu: tap(out, Enter, step, 60); break;
    case Screen::Help: case Screen::GameMenu: tap(out, Escape, step, 60); break;
    case Screen::Pause: tap(out, Enter, step, 60); break;
    case Screen::HighScores: tap(out, Escape, step, 60); break; // keeps no name
    case Screen::GameOver: if (step - screen_since_ > 400) tap(out, Enter, step, 60); break;
    case Screen::GameSelect:
        if (menu_step_ < 7) tap(out, Up, step, 4);
        else if (menu_step_ < 7 + mode_) tap(out, Down, step, 4);
        else if (menu_step_ < 9 + mode_) tap(out, Enter, step, 250); // a second time in case the first came too early
        else if (!held_ && step >= wait_until_) refused_ = true;
        break;
    case Screen::Play: if (steering_) { pilot_->steer(s, step); want = pilot_->keys; } break;
    default: break;
    }
    for (uint32_t k = 0; k < 4; ++k) if (want[k] != down_[k]) { out.push_back({Left + k, want[k]}); down_[k] = want[k]; }
    return out;
}
} // namespace airxonix
