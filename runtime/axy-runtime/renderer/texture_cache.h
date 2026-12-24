#pragma once
// Enlarged versions of the user's own textures: computed in the background, kept on disk, never distributed.
// A cache file belongs to one game, one picture, one algorithm version and one factor; anything else is recomputed.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace axy::render {
struct CacheConfig {
    std::filesystem::path directory;            // empty: $XDG_CACHE_HOME/axy-runtime (or ~/.cache/axy-runtime)
    std::string game_id = "generic";            // caches of different games never mix
    bool operator==(const CacheConfig&) const = default;
};
// Where the renderers keep their pipeline and texture caches. Call before opening a renderer.
void set_cache_config(CacheConfig);
CacheConfig cache_config();                     // with the default directory filled in

using Pixels = std::shared_ptr<const std::vector<uint32_t>>; // 0xAABBGGRR, top row first
// Edge-aware enlargement of a wrapping texture by 2 or 4. `stop` ends it early with a null result.
Pixels enlarge(const std::vector<uint32_t>& rgba, int width, int height, int factor, const std::atomic<bool>* stop = nullptr);
constexpr uint32_t kEnlargeVersion = 1;

struct EnlargedTexture { int width = 0, height = 0; Pixels rgba; };
struct CacheProgress { uint32_t requested = 0, finished = 0; bool busy() const { return finished < requested; } };

class TextureCache {
public:
    explicit TextureCache(const CacheConfig&);
    ~TextureCache();                            // cancels
    // The finished texture, or null while it is being computed (then ask again later). factor is 2 or 4.
    std::shared_ptr<const EnlargedTexture> get(uint64_t checksum, const Pixels& source, int width, int height, int factor);
    CacheProgress progress() const { return {requested_.load(), finished_.load()}; }
    void cancel();                              // drops everything not finished; later get() calls start again
    static uint64_t checksum(const std::vector<uint32_t>& rgba, int width, int height);

private:
    struct Job { uint64_t key; Pixels source; int width, height, factor; uint64_t checksum; };
    void work(std::stop_token);
    std::filesystem::path file_of(const Job&) const;
    std::filesystem::path directory_;
    std::string game_;
    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<Job> jobs_;
    std::unordered_map<uint64_t, std::shared_ptr<const EnlargedTexture>> done_; // null = queued
    std::atomic<uint32_t> requested_{0}, finished_{0};
    std::atomic<bool> stop_{false};
    std::jthread worker_;
};

// Disk usage and removal, also usable without a renderer (launcher). An empty game_id means every game.
uint64_t texture_cache_bytes(const std::filesystem::path& directory, const std::string& game_id);
bool clear_texture_cache(const std::filesystem::path& directory, const std::string& game_id, std::string& error);
} // namespace axy::render
