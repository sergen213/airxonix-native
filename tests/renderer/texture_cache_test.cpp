#include <gtest/gtest.h>
#include <chrono>
#include <fstream>
#include <random>
#include "renderer/texture_cache.h"

namespace fs = std::filesystem;
using namespace axy::render;
namespace {
uint64_t cache_bytes(const std::filesystem::path& directory, const std::string& game) { return texture_cache_usage(directory, game).bytes; }
struct TextureCacheTest : ::testing::Test {
    fs::path dir = fs::temp_directory_path() / ("axy-cache-test-" + std::to_string(std::random_device{}()));
    ~TextureCacheTest() override { std::error_code ec; fs::remove_all(dir, ec); }
    static Pixels picture(int size, uint32_t seed) {
        auto p = std::make_shared<std::vector<uint32_t>>();
        for (int i = 0; i < size * size; ++i) p->push_back(0xff000000u | (uint32_t(i) * 2654435761u + seed) >> 8);
        return p;
    }
    static std::shared_ptr<const EnlargedTexture> fetch(TextureCache& c, const Pixels& p, int size, int factor) {
        for (int i = 0; i < 2000; ++i) {
            if (auto t = c.get(TextureCache::checksum(*p, size, size), p, size, size, factor)) return t;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return nullptr;
    }
};
int channel(uint32_t c, int i) { return int(c >> (8 * i) & 255); }

TEST(Enlarge, FlatPicturesStayExactlyFlat) {
    const std::vector<uint32_t> flat(16 * 16, 0xff3264c8u);
    for (int factor : {2, 4}) for (uint32_t c : *enlarge(flat, 16, 16, factor)) ASSERT_EQ(c, 0xff3264c8u);
}
TEST(Enlarge, KeepsSingleDotsAndNeverLeavesTheRange) {
    std::vector<uint32_t> p(16 * 16, 0xff000080u);
    p[8 * 16 + 8] = 0xff004090u;
    const auto big = enlarge(p, 16, 16, 4);
    int peak = 0;
    float sum = 0;
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
        const uint32_t c = (*big)[size_t(y * 64 + x)];
        ASSERT_GE(channel(c, 0), 0x80); ASSERT_LE(channel(c, 0), 0x90); ASSERT_LE(channel(c, 1), 0x40);
        peak = std::max(peak, channel(c, 1));
        if (x / 4 == 8 && y / 4 == 8) sum += float(channel(c, 1));
    }
    EXPECT_GE(peak, 0x3c);
    EXPECT_NEAR(sum / 16, 0x40, 14);
}
TEST(Enlarge, DiagonalEdgesBecomeSmoothNotStepped) {
    std::vector<uint32_t> p;
    for (int y = 0; y < 16; ++y) for (int x = 0; x < 16; ++x) p.push_back(x > y ? 0xffffffffu : 0xff000000u);
    const auto big = enlarge(p, 16, 16, 4);
    int steps = 0;                              // columns where the edge moves by more than two rows
    int last = -1;
    for (int x = 12; x < 52; ++x) {
        int row = 0;
        while (row < 63 && channel((*big)[size_t(row * 64 + x)], 0) > 127) ++row;
        if (last >= 0 && std::abs(row - last) > 2) ++steps;
        last = row;
    }
    EXPECT_EQ(steps, 0);
}
TEST_F(TextureCacheTest, IsReadBackAndRepairsDamage) {
    const Pixels p = picture(32, 1);
    std::vector<uint32_t> first;
    { TextureCache c({dir, "game-a"}); const auto t = fetch(c, p, 32, 2); ASSERT_TRUE(t); EXPECT_EQ(t->width, 64); first = *t->rgba; EXPECT_FALSE(c.progress().busy()); }
    fs::path file;
    for (const auto& e : fs::recursive_directory_iterator(dir)) if (e.is_regular_file()) file = e.path();
    ASSERT_FALSE(file.empty());
    EXPECT_NE(file.string().find("game-a"), std::string::npos);
    EXPECT_GT(cache_bytes(dir, "game-a"), 64u * 64 * 4);
    EXPECT_EQ(cache_bytes(dir, "game-b"), 0u);
    const auto written = fs::last_write_time(file);
    { TextureCache c({dir, "game-a"}); EXPECT_EQ(*fetch(c, p, 32, 2)->rgba, first); }
    EXPECT_EQ(fs::last_write_time(file), written) << "a valid file must not be computed again";
    { std::fstream f(file, std::ios::in | std::ios::out | std::ios::binary); f.seekp(200); f.write("broken", 6); }
    { TextureCache c({dir, "game-a"}); EXPECT_EQ(*fetch(c, p, 32, 2)->rgba, first); }
    std::string error;
    EXPECT_TRUE(clear_texture_cache(dir, "game-a", error)) << error;
    EXPECT_EQ(cache_bytes(dir, ""), 0u);
}
TEST_F(TextureCacheTest, CancelDropsWaitingWork) {
    TextureCache c({dir, "game"});
    std::vector<Pixels> all;
    for (uint32_t i = 0; i < 12; ++i) { all.push_back(picture(128, i)); c.get(TextureCache::checksum(*all[i], 128, 128), all[i], 128, 128, 4); }
    c.cancel();
    EXPECT_LE(c.progress().requested, 2u);      // at most the one in work, and one that was just finished
    EXPECT_TRUE(fetch(c, all[11], 128, 4)) << "a cancelled texture can be asked for again";
}

TEST_F(TextureCacheTest, SupersededPicturesAreNotKept) {
    TextureCache c({dir, "game"});
    std::vector<Pixels> all;                    // a picture that changes before its enlargement is fetched, again and again
    for (uint32_t i = 0; i < 6; ++i) {
        all.push_back(picture(32, i));
        c.get(TextureCache::checksum(*all[i], 32, 32), all[i], 32, 32, 2);
        if (i % 2) std::this_thread::sleep_for(std::chrono::milliseconds(20)); // some are finished by now, some are not
        c.forget(TextureCache::checksum(*all[i], 32, 32), 2);
    }
    EXPECT_TRUE(fetch(c, all[0], 32, 2)) << "a forgotten texture can be asked for again";
    for (int i = 0; i < 2000 && c.progress().busy(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    EXPECT_FALSE(c.progress().busy());
    EXPECT_EQ(c.waiting(), 0u);
}
TEST_F(TextureCacheTest, ACacheThatIsTooLargeShrinksAtTheNextStart) {
    { TextureCache c({dir, "game"}); for (uint32_t i = 0; i < 4; ++i) ASSERT_TRUE(fetch(c, picture(32, i), 32, 2)); }
    const uint64_t one = cache_bytes(dir, "game") / 4;
    { TextureCache c({dir, "game", 2 * one}); ASSERT_TRUE(fetch(c, picture(32, 3), 32, 2)); } // needs nothing new
    EXPECT_LE(cache_bytes(dir, "game"), 2 * one);
}

TEST(Enlarge, SmoothsTheStepsOfSixteenBitPictures) {
    constexpr int n = 64;
    std::vector<uint32_t> p;                    // a slow slope over a quarter of the range, stored with 5, 6 and 5 bits
    const auto exact = [](float x) { return 96.f + 64.f * x / float(n); };
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
        const uint32_t v = uint32_t(exact(float(x) + 0.5f)), five = v >> 3, six = v >> 2;
        const uint32_t wide = (five * 255 + 15) / 31;
        p.push_back(wide | (six * 255 + 31) / 63 << 8 | wide << 16 | 0xff000000u);
    }
    const auto roughness = [&](const std::vector<uint32_t>& rgba) { // of the slope of red over the middle
        double sum = 0;
        for (int x = 2 * 10; x < 2 * (n - 10); ++x) { const auto at = [&](int k) { return double(rgba[size_t(n * 2 * n + k)] & 255); }; sum += std::fabs(at(x + 1) - 2 * at(x) + at(x - 1)); }
        return sum;
    };
    auto fine = p;
    fine[0] = 0xff010101u;                      // not a 16-bit picture: left as it is
    EXPECT_LT(roughness(*enlarge(p, n, n, 2)), roughness(*enlarge(fine, n, n, 2)) * 0.8);
}
TEST(TextureCacheFiles, KeepsToItsLimitOldestFirst) {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / ("axy-cache-limit-" + std::to_string(getpid())), game = root / "textures" / "test";
    fs::create_directories(game);
    const auto file = [&](const char* name, int age) {
        const fs::path p = game / name;
        std::ofstream(p, std::ios::binary) << std::string(1000, 'x');
        fs::last_write_time(p, fs::file_time_type::clock::now() - std::chrono::hours(age));
        return p;
    };
    const std::string current = "-edge" + std::to_string(kEnlargeVersion) + "-2x.axytex";
    const fs::path oldest = file(("a" + current).c_str(), 9), middle = file(("b" + current).c_str(), 5), newest = file(("c" + current).c_str(), 1), outdated = file("d-edge0-2x.axytex", 0), foreign = file("notes.txt", 99);
    const CacheUsage u = texture_cache_usage(root, "test");
    EXPECT_EQ(u.bytes, 4000u); EXPECT_EQ(u.pictures, 4u); EXPECT_EQ(u.outdated, 1u);
    std::string error;
    ASSERT_TRUE(trim_texture_cache(root, "test", 2000, error)) << error;
    EXPECT_FALSE(fs::exists(outdated)); EXPECT_FALSE(fs::exists(oldest));
    EXPECT_TRUE(fs::exists(middle)); EXPECT_TRUE(fs::exists(newest)); EXPECT_TRUE(fs::exists(foreign));
    fs::remove_all(root);
}
} // namespace
