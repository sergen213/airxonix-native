#pragma once
// The game's textures on the device: originals first, enlarged versions as soon as the cache delivers them.
#include <memory>
#include "common/device.h"
#include "renderer/texture_cache.h"

namespace axy::render {
class Textures {
public:
    explicit Textures(Device& device) : device_(device) {}
    ~Textures();
    // Brings the table up to date for one frame's textures; ids of State::texture translate through slot().
    void update(const std::vector<gfx::Texture>&, Level);
    void bind();                                // hands the table to the device when it changed
    uint32_t slot(uint8_t texture) const { return texture < table_.size() ? table_[texture] : 0xffu; }
    Vec3 average(uint8_t texture) const;        // linear light, brighter texels count more; for the surroundings
    CacheProgress progress() const { return cache_ ? cache_->progress() : CacheProgress{}; }

private:
    // awaited: the enlargement asked for and not yet received, 0 = none
    struct Entry { uint32_t id = 0; uint64_t version = 0, checksum = 0, used = 0; int factor = 0, awaited = 0; bool live = false; Image image; Vec3 average; };
    void stop_waiting(Entry&);
    Device& device_;
    std::vector<Entry> entries_;                // index = slot
    std::vector<uint32_t> table_;
    std::unique_ptr<TextureCache> cache_;
    Image white_;
    uint64_t tick_ = 0, version_ = 0;
    bool stale_ = true;
};
} // namespace axy::render
