#include "app/input.h"
#include <algorithm>
#include <array>
#include <iterator>

namespace airxonix {
void InputQueue::push(InputEvent e, double now) { std::lock_guard l(mutex_); pending_.push_back({std::move(e), now}); }
void InputQueue::release_all() {
    std::lock_guard l(mutex_);
    std::erase_if(pending_, [](const Pending& p) { return p.event.type == InputEvent::Key && p.event.b; });
    for (int vk = 1; vk < 256; ++vk) if (down_since_[vk] > 0) pending_.push_back({{InputEvent::Key, vk, 0, 0, {}}, 0});
}
std::vector<InputEvent> InputQueue::reconcile(const engine::Keys& keys) {
    std::lock_guard l(mutex_);
    std::vector<InputEvent> out;
    for (int vk = 8; vk < 256; ++vk) {
        const bool held = down_since_[vk] > 0;
        if (held != keys.is_down(uint32_t(vk))) out.push_back({InputEvent::Key, vk, held, 0, {}});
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
std::string to_code_page(std::string_view utf8) {
    // 0x80 … 0x9f; the rest of the page is Latin-1
    constexpr std::array<uint16_t, 32> kSpecial{0x20ac, 0, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017d, 0,
                                                0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0, 0x017e, 0x0178};
    std::string out;
    for (size_t i = 0; i < utf8.size();) {
        const uint8_t lead = uint8_t(utf8[i++]);
        const int following = lead < 0x80 ? 0 : lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
        uint32_t code = lead < 0x80 ? lead : lead & (0x3f >> following);
        for (int k = 0; k < following && i < utf8.size(); ++k) code = code << 6 | (uint8_t(utf8[i++]) & 0x3f);
        if (code >= 0x20 && code != 0x7f && (code < 0x80 || (code >= 0xa0 && code < 0x100))) out += char(code);
        else if (const auto at = std::ranges::find(kSpecial, code); code >= 0x100 && at != kSpecial.end()) out += char(0x80 + (at - kSpecial.begin()));
    }
    return out;
}
} // namespace airxonix
