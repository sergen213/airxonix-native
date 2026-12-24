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
    uint64_t limit_bytes = 0;                   // of the enlarged textures of this game; 0 = no limit. Applied at the start and after storing
    bool operator==(const CacheConfig&) const = default;
};
// Where the renderers keep their pipeline and texture caches. Call before opening a renderer.
void set_cache_config(CacheConfig);
CacheConfig cache_config();                     // with the default directory filled in

using Pixels = std::shared_ptr<const std::vector<uint32_t>>; // 0xAABBGGRR, top row first
// Edge-aware enlargement of a wrapping texture by 2 or 4. `stop` ends it early with a null result.
Pixels enlarge(const std::vector<uint32_t>& rgba, int width, int height, int factor, const std::atomic<bool>* stop = nullptr);
constexpr uint32_t kEnlargeVersion = 2;

struct EnlargedTexture { int width = 0, height = 0; Pixels rgba; };
struct CacheProgress { uint32_t requested = 0, finished = 0; bool busy() const { return finished < requested; } };

class TextureCache {
public:
    explicit TextureCache(const CacheConfig&);
    ~TextureCache();                            // cancels
    // The finished texture, or null while it is being computed: then ask again until it comes, or forget() it. factor is 2 or 4.
    std::shared_ptr<const EnlargedTexture> get(uint64_t checksum, const Pixels& source, int width, int height, int factor);
    void forget(uint64_t checksum, int factor); // nobody will ask again; without this the result would be kept for ever
    size_t waiting() const;                     // asked for and neither handed out nor forgotten
    CacheProgress progress() const { return {requested_.load(), finished_.load()}; }
    void cancel();                              // drops everything not finished; later get() calls start again
    static uint64_t checksum(const std::vector<uint32_t>& rgba, int width, int height);

private:
    struct Job { uint64_t key; Pixels source; int width, height, factor; uint64_t checksum; };
    void work(std::stop_token);
    std::filesystem::path file_of(const Job&) const;
    std::filesystem::path directory_;
    std::string game_;
    uint64_t limit_ = 0;
    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<Job> jobs_;
    static uint64_t key_of(uint64_t checksum, int factor) { return checksum * 31 + uint64_t(factor); }
    std::unordered_map<uint64_t, std::shared_ptr<const EnlargedTexture>> done_; // null = queued or in work
    std::atomic<uint32_t> requested_{0}, finished_{0};
    std::atomic<bool> stop_{false};
    std::jthread worker_;
};

// Disk usage and removal, also usable without a renderer (launcher). An empty game_id means every game.
struct CacheUsage { uint64_t bytes = 0; uint32_t pictures = 0, outdated = 0 /* of these, made by another kEnlargeVersion: never read again */; };
CacheUsage texture_cache_usage(const std::filesystem::path& directory, const std::string& game_id);
// Removes outdated files, then the ones not used for longest, until `limit_bytes` are kept. The cache does this itself after storing.
bool trim_texture_cache(const std::filesystem::path& directory, const std::string& game_id, uint64_t limit_bytes, std::string& error);
bool clear_texture_cache(const std::filesystem::path& directory, const std::string& game_id, std::string& error);
} // namespace axy::render
