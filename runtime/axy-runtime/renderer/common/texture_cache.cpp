#include "renderer/texture_cache.h"
#include <algorithm>
#include <cstdlib>
#include <format>
#include <fstream>
#include "common/math.h"
#include "core/log.h"
#include "core/paths.h"

namespace fs = std::filesystem;
namespace axy::render {
namespace {
std::mutex g_config_mutex;
CacheConfig g_config;

std::string safe_name(std::string_view id) {
    std::string s;
    for (char c : id) s += std::isalnum(uint8_t(c)) || c == '-' || c == '.' || c == '_' ? c : '_';
    return s.empty() || s.front() == '.' ? "_" + s : s;
}

struct Rgb { float r, g, b, a; };
Rgb operator+(Rgb x, Rgb y) { return {x.r + y.r, x.g + y.g, x.b + y.b, x.a + y.a}; }
Rgb operator-(Rgb x, Rgb y) { return {x.r - y.r, x.g - y.g, x.b - y.b, x.a - y.a}; }
Rgb operator*(Rgb x, float k) { return {x.r * k, x.g * k, x.b * k, x.a * k}; }
Rgb least(Rgb x, Rgb y) { return {std::min(x.r, y.r), std::min(x.g, y.g), std::min(x.b, y.b), std::min(x.a, y.a)}; }
Rgb most(Rgb x, Rgb y) { return {std::max(x.r, y.r), std::max(x.g, y.g), std::max(x.b, y.b), std::max(x.a, y.a)}; }
float luma(Rgb c) { return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b; }

struct Picture {
    int w, h;
    std::vector<Rgb> p;
    const Rgb& at(int x, int y) const { return p[size_t((y % h + h) % h) * size_t(w) + size_t((x % w + w) % w)]; }
    Rgb& ref(int x, int y) { return p[size_t(y) * size_t(w) + size_t(x)]; }
};

// Pictures that went through 16 bits per pixel have steps of 8 (red, blue) and 4 (green) in 255, which enlarging would turn
// into visible terraces. True when every value is one that such a pixel can have.
bool has_steps(const std::vector<uint32_t>& rgba) {
    const auto one_of = [](uint32_t v, uint32_t most) { return v == ((v * most + 127) / 255 * 255 + most / 2) / most; }; // rounded, as gfx::Texture stores them
    const auto five = [&](uint32_t v) { return one_of(v, 31); };
    const auto six = [&](uint32_t v) { return one_of(v, 63); };
    return std::ranges::all_of(rgba, [&](uint32_t c) { return five(c & 255) && six(c >> 8 & 255) && five(c >> 16 & 255); });
}
// Mean of the neighbours that differ by no more than one step. A channel moves by at most the half step that was lost, and
// the brightness by much less: fine lines are often one step darker than what surrounds them.
void smooth_steps(Picture& s) {
    constexpr float kStep = 8.25f / 255, kReach = kStep * 1.1f, kShade = kStep * 0.15f, kTint = kStep * 0.5f;
    constexpr int kRadius = 3;
    const Picture from = s;
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) {
        const Rgb c = from.at(x, y);
        Rgb sum{};
        float n = 0;
        for (int v = -kRadius; v <= kRadius; ++v) for (int u = -kRadius; u <= kRadius; ++u) {
            if (u * u + v * v > kRadius * kRadius + 1) continue;
            const Rgb o = from.at(x + u, y + v), d = o - c;
            if (std::fabs(d.r) > kReach || std::fabs(d.g) > kReach || std::fabs(d.b) > kReach || std::fabs(d.a) > kReach) continue;
            sum = sum + d;
            ++n;
        }
        const Rgb d = sum * (1 / n);            // the pixel itself always counts
        const float shade = luma(d), kept = std::clamp(shade, -kShade, kShade);
        const auto moved = [&](float value, float delta) { return value + std::clamp(delta - shade + kept, -kTint, kTint); };
        s.ref(x, y) = {moved(c.r, d.r), moved(c.g, d.g), moved(c.b, d.b), c.a};
    }
}

// One new sample between four samples around it, blended between two crossing cubic interpolations by which direction
// changes less, and kept inside the range of its neighbours: edges stay smooth lines and nothing rings.
Rgb between(const Rgb (&a)[4], const Rgb (&b)[4]) {
    const auto cubic = [](const Rgb (&s)[4]) { return (s[1] + s[2]) * 0.5625f - (s[0] + s[3]) * 0.0625f; };
    const auto roughness = [](const Rgb (&s)[4]) {
        const float l[4] = {luma(s[0]), luma(s[1]), luma(s[2]), luma(s[3])};
        return std::fabs(l[1] - l[2]) * 2 + std::fabs(l[0] - l[1]) * 0.5f + std::fabs(l[2] - l[3]) * 0.5f;
    };
    const float ra = roughness(a), rb = roughness(b);
    constexpr float kFloor = 0.004f;            // flat areas: both directions count the same
    const float wa = (rb + kFloor) * (rb + kFloor), wb = (ra + kFloor) * (ra + kFloor);
    const Rgb v = (cubic(a) * wa + cubic(b) * wb) * (1 / (wa + wb));
    return least(most(v, least(least(a[1], a[2]), least(b[1], b[2]))), most(most(a[1], a[2]), most(b[1], b[2])));
}

// The new grid is centred like a texture: new texel i covers old position (i + 0.5) / 2 - 0.5.
Picture twice(const Picture& s, const std::atomic<bool>* stop) {
    Picture dense{s.w * 2, s.h * 2, std::vector<Rgb>(s.p.size() * 4)}; // samples at integer and half positions
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) dense.ref(2 * x, 2 * y) = s.at(x, y);
    if (stop && *stop) return dense;
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) {
        const Rgb a[4] = {s.at(x - 1, y - 1), s.at(x, y), s.at(x + 1, y + 1), s.at(x + 2, y + 2)};
        const Rgb b[4] = {s.at(x + 2, y - 1), s.at(x + 1, y), s.at(x, y + 1), s.at(x - 1, y + 2)};
        dense.ref(2 * x + 1, 2 * y + 1) = between(a, b);
    }
    if (stop && *stop) return dense;
    for (int y = 0; y < dense.h; ++y) for (int x = 1 - (y & 1); x < dense.w; x += 2) {
        const Rgb a[4] = {dense.at(x - 3, y), dense.at(x - 1, y), dense.at(x + 1, y), dense.at(x + 3, y)};
        const Rgb b[4] = {dense.at(x, y - 3), dense.at(x, y - 1), dense.at(x, y + 1), dense.at(x, y + 3)};
        dense.ref(x, y) = between(a, b);
    }
    if (stop && *stop) return dense;
    // Shift by a quarter of an old texel, with a sharp six tap filter, so that both grids share their borders.
    Picture out{dense.w, dense.h, std::vector<Rgb>(dense.p.size())}, half{dense.w, dense.h, std::vector<Rgb>(dense.p.size())};
    const auto shifted = [](Rgb a, Rgb b, Rgb c, Rgb d, Rgb e, Rgb f) { // to the middle between c and d
        const Rgb v = (c + d) * 0.634f - (b + e) * 0.167f + (a + f) * 0.033f;
        const Rgb low = least(least(b, c), least(d, e)), high = most(most(b, c), most(d, e));
        return least(most(v, low), high);
    };
    for (int y = 0; y < out.h; ++y) for (int x = 0; x < out.w; ++x) half.ref(x, y) = shifted(dense.at(x - 3, y), dense.at(x - 2, y), dense.at(x - 1, y), dense.at(x, y), dense.at(x + 1, y), dense.at(x + 2, y));
    for (int y = 0; y < out.h; ++y) for (int x = 0; x < out.w; ++x) out.ref(x, y) = shifted(half.at(x, y - 3), half.at(x, y - 2), half.at(x, y - 1), half.at(x, y), half.at(x, y + 1), half.at(x, y + 2));
    return out;
}

// Restores a little of the contrast that interpolation loses, without leaving the local range.
void crisp(Picture& s, float amount) {
    const Picture from = s;
    for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) {
        const Rgb c = from.at(x, y), n = from.at(x, y - 1), e = from.at(x + 1, y), w = from.at(x - 1, y), d = from.at(x, y + 1);
        const Rgb v = c + (c - (n + e + w + d) * 0.25f) * amount;
        s.ref(x, y) = least(most(v, least(c, least(least(n, e), least(w, d)))), most(c, most(most(n, e), most(w, d))));
    }
}

// Makes every block of the large picture average to the texel it came from again, so that single bright dots and thin
// lines keep their strength; values stay inside the range around that texel.
void restore(Picture& big, const Picture& small, int factor) {
    Picture error{small.w, small.h, std::vector<Rgb>(small.p.size())};
    for (int round = 0; round < 3; ++round) {
        for (int y = 0; y < small.h; ++y) for (int x = 0; x < small.w; ++x) {
            Rgb sum{};
            for (int v = 0; v < factor; ++v) for (int u = 0; u < factor; ++u) sum = sum + big.at(x * factor + u, y * factor + v);
            error.ref(x, y) = small.at(x, y) - sum * (1.f / float(factor * factor));
        }
        for (int y = 0; y < big.h; ++y) for (int x = 0; x < big.w; ++x) {
            const float px = (float(x) + 0.5f) / float(factor) - 0.5f, py = (float(y) + 0.5f) / float(factor) - 0.5f;
            const int ix = int(std::floor(px)), iy = int(std::floor(py)), cx = x / factor, cy = y / factor;
            const float fx = px - float(ix), fy = py - float(iy);
            const Rgb e = (error.at(ix, iy) * (1 - fx) + error.at(ix + 1, iy) * fx) * (1 - fy) + (error.at(ix, iy + 1) * (1 - fx) + error.at(ix + 1, iy + 1) * fx) * fy;
            Rgb low = small.at(cx, cy), high = low;
            for (int v = -1; v <= 1; ++v) for (int u = -1; u <= 1; ++u) { low = least(low, small.at(cx + u, cy + v)); high = most(high, small.at(cx + u, cy + v)); }
            big.ref(x, y) = least(most(big.at(x, y) + e, low), high);
        }
    }
}

constexpr char kMagic[8] = {'A', 'X', 'Y', 'T', 'E', 'X', '0', '1'};
struct Header { char magic[8]; uint32_t version, factor, width, height; uint64_t source, content; };

std::shared_ptr<const EnlargedTexture> load(const fs::path& p, uint64_t source, int width, int height, int factor) {
    std::ifstream f(p, std::ios::binary);
    Header h{};
    if (!f.read(reinterpret_cast<char*>(&h), sizeof h) || std::memcmp(h.magic, kMagic, sizeof kMagic) || h.version != kEnlargeVersion || h.source != source ||
        h.factor != uint32_t(factor) || h.width != uint32_t(width * factor) || h.height != uint32_t(height * factor)) return nullptr;
    auto pixels = std::make_shared<std::vector<uint32_t>>(size_t(h.width) * h.height);
    if (!f.read(reinterpret_cast<char*>(pixels->data()), std::streamsize(pixels->size() * 4)) || hash_bytes(pixels->data(), pixels->size() * 4, 0) != h.content) return nullptr;
    return std::make_shared<EnlargedTexture>(EnlargedTexture{int(h.width), int(h.height), std::move(pixels)});
}
bool store(const fs::path& p, uint64_t source, int factor, const EnlargedTexture& t) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    Header h{{}, kEnlargeVersion, uint32_t(factor), uint32_t(t.width), uint32_t(t.height), source, hash_bytes(t.rgba->data(), t.rgba->size() * 4, 0)};
    std::memcpy(h.magic, kMagic, sizeof kMagic);
    fs::path part = p;
    part += ".part";                            // a crash leaves no half written cache file behind
    std::ofstream f(part, std::ios::binary);
    f.write(reinterpret_cast<const char*>(&h), sizeof h);
    f.write(reinterpret_cast<const char*>(t.rgba->data()), std::streamsize(t.rgba->size() * 4));
    f.close();
    if (f.fail()) { fs::remove(part, ec); return false; }
    fs::rename(part, p, ec);
    return !ec;
}
} // namespace

void set_cache_config(CacheConfig c) { const std::lock_guard lock(g_config_mutex); g_config = std::move(c); }
CacheConfig cache_config() {
    const std::lock_guard lock(g_config_mutex);
    CacheConfig c = g_config;
    if (c.directory.empty()) c.directory = Paths::from_environment("axy-runtime").cache;
    return c;
}

Pixels enlarge(const std::vector<uint32_t>& rgba, int width, int height, int factor, const std::atomic<bool>* stop) {
    Picture s{width, height, {}};
    s.p.reserve(rgba.size());
    for (uint32_t c : rgba) s.p.push_back(Rgb{float(c & 255), float(c >> 8 & 255), float(c >> 16 & 255), float(c >> 24)} * (1 / 255.f));
    if (has_steps(rgba)) smooth_steps(s);
    if (stop && *stop) return nullptr;
    const Picture original = s;
    for (int k = factor; k > 1; k /= 2) {
        s = twice(s, stop);
        if (stop && *stop) return nullptr;
        crisp(s, 0.6f);
        if (stop && *stop) return nullptr;
    }
    restore(s, original, factor);
    auto out = std::make_shared<std::vector<uint32_t>>(s.p.size());
    const auto b = [](float v) { return uint32_t(std::clamp(v, 0.f, 1.f) * 255 + 0.5f); };
    for (size_t i = 0; i < s.p.size(); ++i) (*out)[i] = b(s.p[i].r) | b(s.p[i].g) << 8 | b(s.p[i].b) << 16 | b(s.p[i].a) << 24;
    return out;
}

uint64_t TextureCache::checksum(const std::vector<uint32_t>& rgba, int width, int height) { return hash_bytes(rgba.data(), rgba.size() * 4, uint64_t(width) << 32 | uint32_t(height)); }

TextureCache::TextureCache(const CacheConfig& c) : directory_(c.directory / "textures"), game_(safe_name(c.game_id)), limit_(c.limit_bytes) {}
TextureCache::~TextureCache() {
    stop_ = true;
    if (worker_.joinable()) { worker_.request_stop(); wake_.notify_all(); }
}

fs::path TextureCache::file_of(const Job& j) const { return directory_ / game_ / std::format("{:016x}-edge{}-{}x.axytex", j.checksum, kEnlargeVersion, j.factor); }

std::shared_ptr<const EnlargedTexture> TextureCache::get(uint64_t checksum, const Pixels& source, int width, int height, int factor) {
    const uint64_t key = key_of(checksum, factor);
    const std::lock_guard lock(mutex_);
    const auto [at, fresh] = done_.try_emplace(key, nullptr);
    if (!fresh) {
        auto found = at->second;
        if (found) done_.erase(at);             // the caller has it now; the next request reads the file
        return found;
    }
    ++requested_;
    jobs_.push_back({key, source, width, height, factor, checksum});
    if (!worker_.joinable()) worker_ = std::jthread([this](std::stop_token t) { work(t); });
    wake_.notify_one();
    return nullptr;
}

void TextureCache::forget(uint64_t checksum, int factor) {
    const uint64_t key = key_of(checksum, factor);
    const std::lock_guard lock(mutex_);
    requested_ -= uint32_t(std::erase_if(jobs_, [&](const Job& j) { return j.key == key; }));
    done_.erase(key);                           // one in work is finished and stored, but not kept
}
size_t TextureCache::waiting() const { const std::lock_guard lock(mutex_); return done_.size(); }

void TextureCache::cancel() {
    const std::lock_guard lock(mutex_);
    for (const Job& j : jobs_) done_.erase(j.key);
    requested_ -= uint32_t(jobs_.size());
    jobs_.clear();
}

void TextureCache::work(std::stop_token t) {
    if (std::string why; limit_ && !trim_texture_cache(directory_.parent_path(), game_, limit_, why)) log::warn(log::Cat::Renderer, "cannot shrink the texture cache: {}", why);
    for (;;) {
        Job j;
        {
            std::unique_lock lock(mutex_);
            if (!wake_.wait(lock, t, [&] { return !jobs_.empty(); }) || t.stop_requested()) return;
            j = std::move(jobs_.front());
            jobs_.pop_front();
        }
        const fs::path file = file_of(j);
        auto made = load(file, j.checksum, j.width, j.height, j.factor);
        std::error_code ec;
        if (made) { if (limit_) fs::last_write_time(file, fs::file_time_type::clock::now(), ec); } // recently used
        else {
            Pixels p = enlarge(*j.source, j.width, j.height, j.factor, &stop_);
            if (!p) return;
            made = std::make_shared<EnlargedTexture>(EnlargedTexture{j.width * j.factor, j.height * j.factor, std::move(p)});
            if (!store(file, j.checksum, j.factor, *made)) log::warn(log::Cat::Renderer, "cannot write {}", file.string());
            else if (std::string why; limit_ && !trim_texture_cache(directory_.parent_path(), game_, limit_, why)) log::warn(log::Cat::Renderer, "cannot shrink the texture cache: {}", why);
        }
        const std::lock_guard lock(mutex_);
        if (const auto wanted = done_.find(j.key); wanted != done_.end()) wanted->second = std::move(made);
        ++finished_;
    }
}

namespace {
struct Kept { fs::path path; uint64_t bytes; fs::file_time_type used; bool outdated; };
// Only files this module writes.
std::vector<Kept> kept_files(const fs::path& directory, const std::string& game_id) {
    const fs::path root = game_id.empty() ? directory / "textures" : directory / "textures" / safe_name(game_id);
    const std::string current = std::format("-edge{}-", kEnlargeVersion);
    std::vector<Kept> files;
    std::error_code listing, ec;
    for (fs::recursive_directory_iterator it(root, listing), end; !listing && it != end; it.increment(listing)) {
        if (it->path().extension() != ".axytex") continue;
        const uint64_t bytes = it->file_size(ec);
        if (ec) continue;                       // removed meanwhile by another process
        files.push_back({it->path(), bytes, it->last_write_time(ec), !it->path().filename().string().contains(current)});
    }
    return files;
}
} // namespace

CacheUsage texture_cache_usage(const fs::path& directory, const std::string& game_id) {
    CacheUsage u;
    for (const Kept& f : kept_files(directory, game_id)) { u.bytes += f.bytes; ++u.pictures; u.outdated += f.outdated; }
    return u;
}
bool trim_texture_cache(const fs::path& directory, const std::string& game_id, uint64_t limit, std::string& error) {
    std::vector<Kept> files = kept_files(directory, game_id);
    uint64_t sum = 0;
    for (const Kept& f : files) sum += f.bytes;
    std::ranges::sort(files, [](const Kept& a, const Kept& b) { return a.outdated != b.outdated ? a.outdated : a.used < b.used; });
    for (const Kept& f : files) {
        if (!f.outdated && sum <= limit) break;
        std::error_code ec;
        fs::remove(f.path, ec);
        if (ec) { error = f.path.string() + ": " + ec.message(); return false; }
        sum -= f.bytes;
    }
    return true;
}
bool clear_texture_cache(const fs::path& directory, const std::string& game_id, std::string& error) {
    const fs::path root = game_id.empty() ? directory / "textures" : directory / "textures" / safe_name(game_id);
    std::error_code ec, listing;
    std::vector<fs::path> files;                // only files this module writes
    for (fs::recursive_directory_iterator it(root, listing), end; !listing && it != end; it.increment(listing))
        if (it->path().extension() == ".axytex" || it->path().extension() == ".part") files.push_back(it->path());
    for (const auto& f : files) { fs::remove(f, ec); if (ec) { error = f.string() + ": " + ec.message(); return false; } }
    return true;
}
} // namespace axy::render
