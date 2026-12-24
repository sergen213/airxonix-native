#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include "formats/catalog.h"

using namespace airxonix;
using namespace airxonix::formats;
namespace fs = std::filesystem;
namespace {
struct Writer {
    std::vector<uint8_t> data;
    template <class T> Writer& put(T v) { const auto* p = reinterpret_cast<const uint8_t*>(&v); data.insert(data.end(), p, p + sizeof v); return *this; }
    Writer& tag(const char* name) { for (int i = 3; i >= 0; --i) data.push_back(uint8_t(name[i])); return *this; }
    Writer& zeros(size_t n) { data.resize(data.size() + n); return *this; }
};
void picture(Writer& w, const char* name, uint32_t width, uint32_t height, uint16_t colour) {
    w.put(16 + width * height * 2).tag(name).put(width).put(height);
    for (uint32_t i = 0; i < width * height; ++i) w.put(colour);
}
Writer small_pack() {
    Writer w;
    picture(w, "aaa1", 4, 2, 0xf800);
    picture(w, "bbb2", 3, 3, 0x07e0);
    return w.put(0u);
}

// The smallest 32-bit executable with one section that holds resources {type "BIN" or a number, name, data}.
struct Resource { std::string type; std::string name; std::vector<uint8_t> data; };
std::vector<uint8_t> executable(const std::vector<Resource>& resources) {
    constexpr uint32_t kBase = 0x400000, kRva = 0x1000, kHeaders = 0x200;
    Writer tree, names, leaves, blobs;
    const uint32_t n = uint32_t(resources.size());
    const uint32_t root = 16 + 8 * n, second = 24, directories = root + 2 * second * n; // every resource has its own type entry
    const uint32_t leaf_at = directories, names_at = leaf_at + 16 * n;
    const auto name_id = [&](const std::string& s) {
        if (std::isdigit(uint8_t(s[0]))) return uint32_t(std::stoul(s));
        const uint32_t at = names_at + uint32_t(names.data.size());
        names.put(uint16_t(s.size()));
        for (const char c : s) names.put(uint16_t(uint8_t(c)));
        return at | 0x80000000u;
    };
    Writer body;
    tree.zeros(12).put(uint16_t(0)).put(uint16_t(n));
    for (uint32_t i = 0; i < n; ++i) tree.put(name_id(resources[i].type)).put((root + 2 * second * i) | 0x80000000u);
    for (uint32_t i = 0; i < n; ++i) {
        body.zeros(12).put(uint16_t(0)).put(uint16_t(1)).put(name_id(resources[i].name)).put((root + 2 * second * i + second) | 0x80000000u);
        body.zeros(12).put(uint16_t(0)).put(uint16_t(1)).put(1033u).put(leaf_at + 16 * i);
    }
    while (names.data.size() % 4) names.data.push_back(0);
    const uint32_t blobs_at = names_at + uint32_t(names.data.size());
    for (const auto& r : resources) {
        leaves.put(kRva + blobs_at + uint32_t(blobs.data.size())).put(uint32_t(r.data.size())).put(0u).put(0u);
        blobs.data.insert(blobs.data.end(), r.data.begin(), r.data.end());
    }
    Writer section;
    for (const auto* part : {&tree, &body, &leaves, &names, &blobs}) section.data.insert(section.data.end(), part->data.begin(), part->data.end());
    const uint32_t size = uint32_t(section.data.size());

    Writer w;
    w.put(uint16_t(0x5a4d)).zeros(0x3a).put(0x40u);
    w.put(0x4550u).put(uint16_t(0x14c)).put(uint16_t(1)).put(12345u).zeros(8).put(uint16_t(224)).put(uint16_t(0x102));
    Writer o;
    o.put(uint16_t(0x10b)).zeros(26).put(kBase).zeros(24).put(kRva + size).zeros(32).put(16u).zeros(16).put(kRva).put(size).zeros(13 * 8);
    EXPECT_EQ(o.data.size(), 224u);
    w.data.insert(w.data.end(), o.data.begin(), o.data.end());
    w.data.insert(w.data.end(), {'.', 'r', 's', 'r', 'c', 0, 0, 0});
    w.put(size).put(kRva).put(size).put(kHeaders).zeros(16);
    w.zeros(kHeaders - w.data.size());
    w.data.insert(w.data.end(), section.data.begin(), section.data.end());
    return w.data;
}
std::vector<uint8_t> dib(int width, int height, uint16_t bits, std::vector<uint32_t> palette, std::vector<uint8_t> rows) {
    Writer w;
    w.put(40u).put(width).put(height).put(uint16_t(1)).put(bits).zeros(16).put(uint32_t(palette.size())).put(0u);
    for (const uint32_t c : palette) w.put(c);
    w.data.insert(w.data.end(), rows.begin(), rows.end());
    return w.data;
}
struct Folder {
    fs::path path;
    Folder() { std::string t = (fs::temp_directory_path() / "axy-formats-XXXXXX").string(); path = mkdtemp(t.data()); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
    void write(const std::string& name, const std::vector<uint8_t>& data) const {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    }
};
bool has(const Catalog& c, std::string_view code, std::string_view item) {
    return std::ranges::any_of(c.diagnostics(), [&](const Diagnostic& d) { return d.code == code && d.item == item; });
}
} // namespace

TEST(PicturePack, ReadsRecordsAndColours) {
    const Writer w = small_pack();
    const auto p = read_picture_pack(w.data);
    EXPECT_TRUE(p.complete);
    EXPECT_EQ(p.error, "");
    EXPECT_EQ(p.used, w.data.size());
    ASSERT_EQ(p.entries.size(), 2u);
    ASSERT_TRUE(p.find("bbb2"));
    EXPECT_EQ(p.find("nope"), nullptr);
    const Picture red = decode(*p.find("aaa1")), green = decode(*p.find("bbb2"));
    EXPECT_EQ(red.width, 4);
    EXPECT_EQ(red.height, 2);
    EXPECT_EQ(red.rgba.at(7), 0xff0000ffu);
    EXPECT_EQ(green.rgba.at(8), 0xff00ff00u);
}
TEST(PicturePack, EveryTruncationIsReportedAndKeepsWholeRecords) {
    const Writer w = small_pack();
    const size_t first = 16 + 16;
    for (size_t n = 0; n < w.data.size(); ++n) {
        const auto p = read_picture_pack(Bytes(w.data).first(n));
        EXPECT_FALSE(p.complete) << n;
        EXPECT_NE(p.error, "") << n;
        EXPECT_EQ(p.entries.size(), n < first ? 0u : n < w.data.size() - 4 ? 1u : 2u) << n;
    }
}
TEST(PicturePack, RejectsImpossibleSizes) {
    for (const auto& [width, height, size] : {std::tuple{0x10000u, 0x10000u, 16u}, {0u, 4u, 16u}, {4u, 4u, 20u}, {4u, 4u, 0xfffffff0u}}) {
        Writer w;
        w.put(size).tag("evil").put(width).put(height).zeros(64);
        const auto p = read_picture_pack(w.data);
        EXPECT_TRUE(p.entries.empty());
        EXPECT_NE(p.error, "");
    }
}
TEST(SoundBank, SlicesSamplesInOrder) {
    Writer index, samples;
    index.tag("one1").put(3u).tag("two2").put(2u).put(0u).put(0u);
    samples.zeros(3).put(uint16_t(0x4142));
    const auto b = read_sound_bank(index.data, samples.data);
    EXPECT_TRUE(b.complete);
    EXPECT_EQ(b.error, "");
    EXPECT_EQ(b.used, 5u);
    ASSERT_TRUE(b.find("two2"));
    EXPECT_EQ(b.find("two2")->samples[0], 0x42);
    const auto cut = read_sound_bank(index.data, Bytes(samples.data).first(4));
    EXPECT_NE(cut.error, "");
    EXPECT_TRUE(cut.find("one1")->present);
    EXPECT_FALSE(cut.find("two2")->present);
    EXPECT_FALSE(read_sound_bank(Bytes(index.data).first(12), samples.data).complete);
}
TEST(Pe, FindsResourcesByTypeAndName) {
    const auto file = executable({{"BIN", "BMPPACK", {1, 2, 3, 4}}, {"2", "TITLE", {9}}, {"77", "5", {8, 8}}});
    std::string error;
    const auto image = read_pe(file, error);
    ASSERT_TRUE(image) << error;
    EXPECT_EQ(image->base, 0x400000u);
    EXPECT_EQ(image->timestamp, 12345u);
    EXPECT_TRUE(image->problems.empty());
    ASSERT_EQ(image->resources.size(), 3u);
    ASSERT_TRUE(image->find("BIN", "BMPPACK"));
    EXPECT_EQ(image->find("BIN", "BMPPACK")->data.size(), 4u);
    EXPECT_EQ(image->find("BIN", "BMPPACK")->language, 1033u);
    EXPECT_TRUE(image->find("BITMAP", "TITLE"));
    EXPECT_TRUE(image->find("#77", "#5"));
    EXPECT_EQ(image->at_address(0x401000, 4).size(), 4u);
    EXPECT_TRUE(image->at_address(0x401000, 1 << 20).empty());
    EXPECT_TRUE(image->at_address(0x300000, 4).empty());
}
TEST(Pe, SurvivesTruncationAndLoops) {
    auto file = executable({{"BIN", "BIN", std::vector<uint8_t>(64, 7)}, {"2", "TITLE", {9}}});
    std::string error;
    for (size_t n = 0; n < file.size(); ++n) {
        const auto image = read_pe(Bytes(file).first(n), error);
        if (image) { EXPECT_FALSE(image->problems.empty()) << n; }
    }
    const uint32_t self = 0x80000000u; // the first type entry points back at the root
    std::memcpy(file.data() + 0x200 + 16 + 4, &self, 4);
    EXPECT_TRUE(read_pe(file, error));
    EXPECT_FALSE(read_pe(std::vector<uint8_t>(4096), error));
}
TEST(Dib, DecodesPaletteBottomUpAndIconMask) {
    std::string error;
    // 2 x 2, 4 bits: file rows run from the bottom up.
    const auto file = dib(2, 2, 4, {0x00000000, 0x00ff0000, 0x0000ff00}, {0x12, 0, 0, 0, 0x20, 0, 0, 0});
    const auto p = decode_dib(file, false, error);
    ASSERT_TRUE(p) << error;
    EXPECT_EQ(p->rgba, (std::vector<uint32_t>{0xff00ff00, 0xff000000, 0xff0000ff, 0xff00ff00}));
    const auto icon = decode_dib(dib(1, 2, 24, {}, {1, 2, 3, 0, 0x80, 0, 0, 0}), true, error);
    ASSERT_TRUE(icon) << error;
    EXPECT_EQ(icon->height, 1);
    EXPECT_EQ(icon->rgba[0], 0x00010203u);
    for (size_t n = 0; n < file.size(); ++n) EXPECT_FALSE(decode_dib(Bytes(file).first(n), false, error)) << n;
    EXPECT_FALSE(decode_dib(dib(1 << 30, 1 << 30, 8, {}, {}), false, error));
    EXPECT_FALSE(decode_dib(dib(2, INT32_MIN, 8, {}, {}), false, error));
}
TEST(SoundBank, TheUnnamedEndRecordIsNoSound) {
    Writer list, samples;
    list.tag("one1").put(3u).put(0xffffffffu).put(4u).put(0u);
    samples.zeros(9);
    const auto b = read_sound_bank(list.data, samples.data);
    EXPECT_TRUE(b.complete);
    EXPECT_EQ(b.entries.size(), 1u);
    EXPECT_EQ(b.used, 7u);
    EXPECT_EQ(b.index_used, list.data.size());
}
TEST(Saves, OnlyExactSizesAndSaneValues) {
    std::string error;
    GameOptions o{};
    o.speed = 500;
    o.slots[2] = {1, 1, 16, 100, 3, 5};
    o.slots[9] = {1, 77, 0, 0, 0, 0}; // no menu reaches this one
    const auto* raw = reinterpret_cast<const uint8_t*>(&o);
    const auto read = read_options({raw, sizeof o}, error);
    ASSERT_TRUE(read);
    EXPECT_EQ(check(*read).size(), 1u); // the second mode has 15 levels
    EXPECT_FALSE(read_options({raw, sizeof o - 1}, error));
    HighScoreFile h{};
    h.tables[1].scores[0] = 5; h.tables[1].scores[1] = 9;
    std::memcpy(h.tables[1].names[0], "ABCDEFGHIJKLMNOP", 16);
    std::memcpy(h.tables[1].names[1], "ANNA............", 16);
    const auto scores = read_high_scores({reinterpret_cast<const uint8_t*>(&h), sizeof h}, error);
    ASSERT_TRUE(scores);
    EXPECT_EQ(check(*scores).size(), 1u);
    EXPECT_EQ(score_name(scores->tables[1], 0), "ABCDEFGHIJKLMNOP");
    EXPECT_EQ(score_name(scores->tables[1], 1), "ANNA");
}
TEST(Saves, SetupLeavesThePrivatePartOut) {
    SetupFile f{};
    f.sound = 1; f.joystick = 0x12; f.device_identifier = 7; f.device_count = 1;
    f.devices[0] = {7, 800, 1, 1, 1, 0};
    std::ranges::fill(f.registration, uint8_t(0x5a));
    std::vector<uint8_t> file(sizeof f);
    std::memcpy(file.data(), &f, sizeof f);
    std::string error;
    const auto setup = read_setup(file, error);
    ASSERT_TRUE(setup) << error;
    EXPECT_TRUE(setup->joystick);
    ASSERT_EQ(setup->devices.size(), 1u);
    EXPECT_EQ(setup->devices[0].screen_width, 800u);
    f.device_count = 33;
    std::memcpy(file.data(), &f, sizeof f);
    EXPECT_FALSE(read_setup(file, error));

    const Folder saves, game;
    f.device_count = 1;
    std::memcpy(file.data(), &f, sizeof f);
    saves.write("setup.bin", file);
    const Catalog c = Catalog::open(game.path, saves.path);
    ASSERT_TRUE(c.find("save/setup.bin"));
    const Bytes kept = c.raw(*c.find("save/setup.bin"));
    ASSERT_EQ(kept.size(), sizeof f);
    EXPECT_EQ(std::ranges::count(kept, uint8_t(0x5a)), 0);
}

TEST(Catalog, ReportsWhatIsMissingMisplacedOrCut) {
    const Folder f;
    auto pack = small_pack().data;
    pack.resize(pack.size() - 6);
    Writer list;
    list.tag("one1").put(100u).put(0u);
    f.write("PROGRAM.EXE", executable({{"BIN", "BMPPACK", pack}, {"BIN", "WAVEPACK", list.data}}));
    f.write("29.mus", {1, 2, 3});
    f.write("Music/00.MUS", {128, 128});
    const Catalog c = Catalog::open(f.path);
    EXPECT_TRUE(c.has_errors());
    EXPECT_TRUE(has(c, "spelling", "file/PROGRAM.EXE"));
    EXPECT_TRUE(has(c, "truncated", "file/PROGRAM.EXE"));
    EXPECT_TRUE(has(c, "edition", "file/PROGRAM.EXE"));
    EXPECT_TRUE(has(c, "levels", "file/PROGRAM.EXE"));
    EXPECT_TRUE(has(c, "missing-file", "file/music/29.mus"));
    EXPECT_TRUE(has(c, "missing-file", "file/music/09.mus"));
    const auto misplaced = std::ranges::find(c.diagnostics(), std::string("file/music/29.mus"), &Diagnostic::item);
    EXPECT_NE(misplaced->text.find("main directory"), std::string::npos);
    ASSERT_TRUE(c.find("texture/aaa1"));
    EXPECT_FALSE(c.find("sound/one1")->present);
    std::string error;
    const auto picture = c.picture(*c.find("texture/aaa1"), error);
    ASSERT_TRUE(picture) << error;
    EXPECT_EQ(picture->rgba[0], 0xff0000ffu);
    EXPECT_FALSE(c.sound(*c.find("sound/one1"), error));
    ASSERT_TRUE(c.find("music/00"));
    EXPECT_EQ(c.sound(*c.find("music/00"), error)->samples.size(), 2u);
}
TEST(Catalog, OriginalInstallationIsFullyExplained) {
    const char* dir = std::getenv("AIRXONIX_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    const Catalog c = Catalog::open(dir);
    EXPECT_FALSE(c.has_errors());
    EXPECT_TRUE(c.edition().starts_with("AirXonix 1.37")) << c.edition();
    for (const auto& f : c.coverage()) EXPECT_LE(f.size - f.explained, f.file.ends_with("29.mus") ? 1536u : f.file.ends_with("BMPPACK") ? 12u : 0u) << f.file;
    std::string error;
    int pictures = 0, sounds = 0, music = 0, levels = 0;
    for (const Item& i : c.items()) {
        if (!i.present) { EXPECT_EQ(i.id, "texture/txr8"); continue; }
        if (i.type == ItemType::Texture || i.type == ItemType::Bitmap || i.type == ItemType::Icon) { EXPECT_TRUE(c.picture(i, error)) << i.id << error; pictures += i.type == ItemType::Texture; }
        if (i.type == ItemType::Sound || i.type == ItemType::Music) { EXPECT_TRUE(c.sound(i, error)) << i.id; ++(i.type == ItemType::Sound ? sounds : music); }
        levels += i.type == ItemType::Level;
        if (i.type == ItemType::Sound) { EXPECT_TRUE(std::ranges::contains(i.used_by, std::string("scene/sounds"))) << i.id; }
    }
    EXPECT_GE(pictures, 73);
    EXPECT_EQ(sounds, 50);
    EXPECT_EQ(music, 10);
    EXPECT_EQ(levels, 82);
    ASSERT_EQ(c.environments().size(), size_t(rules::kEnvironments));
    for (const auto& set : c.environments()) for (const auto& name : set) EXPECT_TRUE(c.find("texture/" + name)) << name;
    ASSERT_TRUE(c.find("sound/tick"));
    EXPECT_TRUE(std::ranges::contains(c.find("sound/tick")->details, std::pair<std::string, std::string>("Number in the game", "18")));
}
