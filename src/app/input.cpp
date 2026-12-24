#include "app/input.h"
#include <algorithm>
#include <cmath>
#include "win32/host.h"

namespace airxonix {
void InputQueue::push(InputEvent e, double now) { std::lock_guard l(mutex_); pending_.push_back({std::move(e), now}); }
void InputQueue::mouse(double dx, double dy) { std::lock_guard l(mutex_); dx_ += dx; dy_ += dy; }
void InputQueue::release_all() {
    std::lock_guard l(mutex_);
    std::erase_if(pending_, [](const Pending& p) { return (p.event.type == InputEvent::Key || p.event.type == InputEvent::Button) && p.event.b; });
    for (int vk = 1; vk < 256; ++vk) if (down_since_[vk] > 0) pending_.push_back({{InputEvent::Key, vk, 0, 0, {}}, 0});
    for (int i = 0; i < 3; ++i) if (button_down_[i]) pending_.push_back({{InputEvent::Button, i, 0, 0, {}}, 0});
    dx_ = dy_ = 0;
}
std::vector<InputEvent> InputQueue::reconcile() {
    std::lock_guard l(mutex_);
    std::vector<InputEvent> out;
    for (int vk = 8; vk < 256; ++vk) {
        const bool held = down_since_[vk] > 0;
        if (held != axy::win32::key_down(uint32_t(vk))) out.push_back({InputEvent::Key, vk, held, 0, {}});
    }
    constexpr uint32_t buttons[] = {1, 2, 4};
    for (int i = 0; i < 3; ++i) if (button_down_[i] != axy::win32::key_down(buttons[i])) out.push_back({InputEvent::Button, i, button_down_[i], 0, {}});
    return out;
}
std::vector<InputEvent> InputQueue::take(double now, double hold, double& oldest) {
    std::lock_guard l(mutex_);
    std::vector<InputEvent> out;
    oldest = 0;
    const double dx = std::trunc(dx_), dy = std::trunc(dy_);
    if (dx != 0 || dy != 0) { out.push_back({InputEvent::Mouse, int(dx), int(dy), 0, {}}); dx_ -= dx; dy_ -= dy; }
    std::deque<Pending> later;
    bool waiting[256]{};                 // events of a key stay in order behind a release that is held back
    for (Pending& p : pending_) {
        InputEvent& e = p.event;
        if (e.type == InputEvent::Key && e.a > 0 && e.a < 256) {
            double& since = down_since_[e.a];
            if (waiting[e.a] || (!e.b && since > 0 && p.time > 0 && now - since < hold)) { waiting[e.a] = true; later.push_back(std::move(p)); continue; }
            since = e.b ? (since > 0 ? since : now) : 0;
        }
        if (e.type == InputEvent::Button && e.a >= 0 && e.a < 3) button_down_[e.a] = e.b;
        if (p.time > 0) oldest = std::max(oldest, now - p.time);
        out.push_back(std::move(e));
    }
    pending_ = std::move(later);
    return out;
}
void deliver(const InputEvent& e) {
    using namespace axy;
    switch (e.type) {
    case InputEvent::Key: win32::post_key(uint32_t(e.a), uint32_t(e.c & 0xff), e.c >> 8 & 1, e.b != 0, e.b == 2); break;
    case InputEvent::Mouse: win32::post_mouse_delta(e.a, e.b); break;
    case InputEvent::Button: win32::post_mouse_button(win32::Button(e.a), e.b != 0); break;
    case InputEvent::Text: win32::post_text(e.text); break;
    }
}
} // namespace airxonix
