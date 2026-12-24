#include "app/input.h"
#include <algorithm>
#include "win32/host.h"

namespace airxonix {
void InputQueue::push(InputEvent e, double now) { std::lock_guard l(mutex_); pending_.push_back({std::move(e), now}); }
void InputQueue::release_all() {
    std::lock_guard l(mutex_);
    std::erase_if(pending_, [](const Pending& p) { return p.event.type == InputEvent::Key && p.event.b; });
    for (int vk = 1; vk < 256; ++vk) if (down_since_[vk] > 0) pending_.push_back({{InputEvent::Key, vk, 0, 0, {}}, 0});
}
std::vector<InputEvent> InputQueue::reconcile() {
    std::lock_guard l(mutex_);
    std::vector<InputEvent> out;
    for (int vk = 8; vk < 256; ++vk) {
        const bool held = down_since_[vk] > 0;
        if (held != axy::win32::key_down(uint32_t(vk))) out.push_back({InputEvent::Key, vk, held, 0, {}});
    }
    return out;
}
std::vector<InputEvent> InputQueue::take(double now, double hold, double& oldest) {
    std::lock_guard l(mutex_);
    std::vector<InputEvent> out;
    oldest = 0;
    std::deque<Pending> later;
    bool waiting[256]{};                 // events of a key stay in order behind a release that is held back
    for (Pending& p : pending_) {
        InputEvent& e = p.event;
        if (e.type == InputEvent::Key && e.a > 0 && e.a < 256) {
            double& since = down_since_[e.a];
            if (waiting[e.a] || (!e.b && since > 0 && p.time > 0 && now - since < hold)) { waiting[e.a] = true; later.push_back(std::move(p)); continue; }
            since = e.b ? (since > 0 ? since : now) : 0;
        }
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
    case InputEvent::Text: win32::post_text(e.text); break;
    }
}
} // namespace airxonix
