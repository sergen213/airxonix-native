#include "common/textures.h"
#include <algorithm>
#include <array>
#include "common/math.h"
#include "core/log.h"

namespace axy::render {
Textures::~Textures() {
    for (Entry& e : entries_) device_.release(e.image);
    device_.release(white_);
}

void Textures::stop_waiting(Entry& e) {
    if (e.awaited) cache_->forget(e.checksum, e.awaited);
    e.awaited = 0;
}

void Textures::update(const std::vector<gfx::Texture>& all, Level level) {
    ++tick_;
    if (!white_) {
        const uint32_t white[4] = {~0u, ~0u, ~0u, ~0u};
        device_.upload_picture(white_, white, 2, 2, false);
        stale_ = true;
    }
    const int wanted = level >= Level::Ultra ? 4 : level >= Level::High ? 2 : 1;
    if (wanted > 1 && !cache_) cache_ = std::make_unique<TextureCache>(cache_config());
    table_.clear();
    for (const gfx::Texture& t : all) {
        const int factor = t.fine ? 1 : wanted;
        Entry* e = nullptr;
        Entry* idle = nullptr;
        for (Entry& x : entries_) {
            if (x.live && x.id == t.id && x.used != tick_) { e = &x; break; }
            if (!x.live || x.used + 600 < tick_) idle = &x;
        }
        if (!e) {
            if (!idle) {
                if (entries_.size() >= kPictures - 1) { log::error(log::Cat::Renderer, "too many textures"); table_.push_back(0xff); continue; }
                idle = &entries_.emplace_back();
            }
            e = idle;
            stop_waiting(*e);
            device_.release(e->image);
            *e = {};
            e->id = t.id;
        }
        const bool stale = !e->live || e->version != t.version;
        if (stale && t.rgba && device_.upload_picture(e->image, t.rgba->data(), uint32_t(t.width), uint32_t(t.height), true)) {
            stop_waiting(*e);                   // it belonged to the contents before
            e->live = true;
            e->version = t.version;
            e->factor = 1;
            e->checksum = TextureCache::checksum(*t.rgba, t.width, t.height);
            Vec3 sum; float weights = 0;
            for (uint32_t c : *t.rgba) {
                const Vec3 l{srgb_to_linear(float(c & 255) / 255), srgb_to_linear(float(c >> 8 & 255) / 255), srgb_to_linear(float(c >> 16 & 255) / 255)};
                sum = sum + l; ++weights;
            }
            e->average = sum * (1 / std::max(weights, 1.f));
            stale_ = true;
        }
        if (e->awaited != factor) stop_waiting(*e);
        if (e->live && e->factor != factor) {
            if (factor == 1) { if (device_.upload_picture(e->image, t.rgba->data(), uint32_t(t.width), uint32_t(t.height), true)) { e->factor = 1; stale_ = true; } }
            else {
                const auto big = cache_->get(e->checksum, t.rgba, t.width, t.height, factor);
                e->awaited = big ? 0 : factor;
                if (big && device_.upload_picture(e->image, big->rgba->data(), uint32_t(big->width), uint32_t(big->height), true)) { e->factor = factor; stale_ = true; }
            }
        }
        e->used = tick_;
        table_.push_back(e->live ? uint32_t(e - entries_.data()) : 0xffu);
    }
}
Vec3 Textures::average(uint8_t texture) const {
    const uint32_t s = slot(texture);
    return s == 0xff ? Vec3{1, 1, 1} : entries_[s].average;
}
void Textures::bind() {
    if (!stale_) return;
    stale_ = false;
    std::array<Image*, kPictures> slots;
    for (size_t i = 0; i < kPictures; ++i) slots[i] = i < entries_.size() && entries_[i].live ? &entries_[i].image : &white_;
    device_.set_pictures(slots, ++version_);
}
} // namespace axy::render
