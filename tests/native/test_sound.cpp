// The sound board and AxySoft's mixer with made-up recordings. The comparison with the original: src/reference.
#include <algorithm>
#include <array>
#include <chrono>
#include <gtest/gtest.h>
#include <thread>
#include "app/sound_output.h"

using namespace airxonix;
using namespace airxonix::engine;
namespace {
Samples recording(size_t length, uint8_t value) { return std::make_shared<const std::vector<uint8_t>>(length, value); }
struct Pieces final : MusicSource {
    int missing = -1;
    Samples load(int track) override { return track == missing ? nullptr : recording(100, uint8_t(track)); }
};
struct Heard final : SoundOutput {
    std::vector<SingleSound> singles;
    void play(const SingleSound& s, const SoundBoard&) override { singles.push_back(s); }
    void update(const SoundBoard&) override {}
};
struct SoundTest : testing::Test {
    SoundBoard board;
    std::shared_ptr<Heard> heard = std::make_shared<Heard>();
    std::shared_ptr<Pieces> pieces = std::make_shared<Pieces>();
    void SetUp() override {
        auto bank = std::make_shared<SoundBank>();
        bank->sounds[3] = recording(10, 200);
        board.connect(bank, pieces, heard);
        board.set_listener(3.1415927f, 1.5f, 0.1f);
        board.turn_listener(0, 0, 0);
    }
};
std::vector<int> listen(const OriginalMixer& mixer, int frames) {
    std::vector<uint8_t> bytes(size_t(frames) * 2);
    mixer.copy(bytes.data(), frames);
    return {bytes.begin(), bytes.end()};
}
} // namespace

TEST_F(SoundTest, ASoundIsLouderInTheEarItIsNearTo) {
    const Volumes left = board.volumes_at({-0.1f, 0, 0}, 1), right = board.volumes_at({0.1f, 0, 0}, 1), far = board.volumes_at({0.2f, 0, 0}, 1);
    EXPECT_EQ(left, (Volumes{64, 13}));
    EXPECT_EQ(right, (Volumes{13, 64}));
    EXPECT_EQ(far, (Volumes{6, 32}));
    EXPECT_EQ(board.volumes_at({0, 0, 0}, 1), (Volumes{85, 85})); // at the listener: as loud as possible
}
TEST_F(SoundTest, TheEighthLoopIsTakenAgainAndAgain) {
    for (int voice = 1; voice <= 8; ++voice) EXPECT_EQ(board.start_loop(voice, {}, 1), voice);
    EXPECT_EQ(board.start_loop(20, {}, 1), 8);
    EXPECT_EQ(board.loops()[7].sound, 20);
    board.stop_loop(3);
    EXPECT_EQ(board.start_loop(21, {}, 1), 3);
}
TEST_F(SoundTest, ANewPieceWaitsForTheOldOneToFade) {
    board.start_music(2, 0.001f);
    board.end_picture(10);
    EXPECT_TRUE(board.music().playing);                 // nothing was playing before
    for (int i = 0; i < 200; ++i) board.end_picture(10);
    EXPECT_EQ(board.music().fade_level, 1);
    EXPECT_EQ(board.music().volumes, (Volumes{63, 63}));
    board.stop_music(0.01f);
    board.start_music(5, 0.001f);
    board.end_picture(50);
    EXPECT_EQ(board.music().track, 2);
    EXPECT_EQ(board.music().volumes, (Volumes{31, 31}));
    for (int i = 0; i < 3; ++i) board.end_picture(20);
    EXPECT_FALSE(board.music().playing);
    for (int i = 0; i < 3; ++i) board.end_picture(20);
    EXPECT_TRUE(board.music().playing);
    EXPECT_EQ(board.music().track, 5);
}
TEST_F(SoundTest, MissingFilesAreSilent) {
    pieces->missing = 4;
    board.start_music(4, 0.001f);
    board.end_picture(10);
    EXPECT_FALSE(board.music().playing);
    EXPECT_EQ(board.music().pending, -1);
    board.play(9);
    ASSERT_EQ(heard->singles.size(), 1u);
    EXPECT_EQ(heard->singles[0].samples, nullptr);
    EXPECT_EQ(heard->singles[0].sound, 9);
}

// The device is asked for sound as a sound card would ask; `wanted` is waited for, however slow this machine is.
bool device_plays(axy::audio::Mixer& device, bool wanted) {
    std::array<float, 960> block;
    for (int i = 0; i < 500; ++i) {
        device.fill(block.data(), 480);
        if (std::ranges::any_of(block, [](float x) { return x != 0; }) == wanted) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
TEST_F(SoundTest, TheDeviceGetsLoopsUntilTheyEnd) {
    axy::audio::Mixer device;
    auto output = std::make_shared<OriginalSound>(device);
    auto bank = std::make_shared<SoundBank>();
    bank->sounds[1] = recording(3000, 200);
    board.connect(bank, pieces, output);
    EXPECT_TRUE(device_plays(device, false));
    const int voice = board.start_loop(1, {0.1f, 0, 0}, 1);
    board.end_picture(10);
    EXPECT_TRUE(device_plays(device, true));
    board.stop_loop(voice);
    board.end_picture(10);
    EXPECT_TRUE(device_plays(device, false));
    board = {};                                         // the output must not outlive its device
}
TEST_F(SoundTest, CleanGetsWhatLastsAndGoesOnAfterACheckpoint) {
    axy::audio::Scene scene;
    scene.set_active(true);
    auto output = std::make_shared<SceneSound>(scene);
    auto bank = std::make_shared<SoundBank>();
    bank->sounds[1] = recording(22050, 200);
    board.connect(bank, pieces, output);
    board.start_loop(1, {0.1f, 0, 0}, 1);
    board.start_music(3, 1);
    board.end_picture(500);
    const auto first = scene.state();
    EXPECT_NE(first[0].id, 0u); EXPECT_EQ(first[0].start, 0); EXPECT_EQ(first[1].id, 0u); EXPECT_NE(first[7].id, 0u);
    const SoundBoard checkpoint = board;
    board.stop_loop(1);
    board.end_picture(10);
    EXPECT_EQ(scene.state()[0].id, 0u);
    board = checkpoint;
    output->resume();
    board.end_picture(10);
    EXPECT_NE(scene.state()[0].id, first[0].id);
    EXPECT_EQ(scene.state()[0].start, 11025);
    EXPECT_FLOAT_EQ(scene.state()[0].levels.right, 1);
    board = {};                                         // the output must not outlive its scene
}

TEST_F(SoundTest, TheSlidersOfTheApplicationReachBothOutputs) {
    for (int game = 0; game < 2; ++game) {              // one game after another in the same process
        axy::audio::Mixer device;
        auto output = std::make_shared<GameSound>(device);
        axy::audio::scene().set_active(true);
        auto bank = std::make_shared<SoundBank>();
        bank->sounds[1] = recording(3000, 200);
        board = {};
        board.connect(bank, pieces, output);
        board.set_listener(3.1415927f, 1.5f, 0.1f);
        board.turn_listener(0, 0, 0);
        board.start_loop(1, {0.1f, 0, 0}, 1);
        board.start_music(5, 1);
        board.end_picture(10);
        board.end_picture(10);
        const auto full = axy::audio::scene().state();
        output->set_volumes(50, 0);
        board.end_picture(10);
        const auto half = axy::audio::scene().state();
        EXPECT_GT(full[0].levels.right, 0.9f); EXPECT_EQ(half[0].levels.right, 0);
        EXPECT_FLOAT_EQ(half[7].levels.left, full[7].levels.left / 2);
        EXPECT_EQ(half[7].id, full[7].id);              // the same piece goes on
        EXPECT_EQ(board.effects_volume, 1);
        board.stop_music(1);
        board.end_picture(10);
        EXPECT_TRUE(device_plays(device, false));       // the loop still runs, but nobody hears it
        board = {};
        output.reset();
        EXPECT_EQ(axy::audio::scene().state()[0].id, 0u);
        axy::audio::scene().set_active(false);
    }
}

TEST(OriginalMixer, ASingleSoundIsHeardAfterTheLead) {
    OriginalMixer mixer;
    mixer.add(std::array<uint8_t, 2>{192, 0}, {64, 32});
    mixer.turn({}, OriginalMixer::kLeadFrames - 1);
    EXPECT_EQ(listen(mixer, 4), (std::vector{128, 128, 192, 160, 0, 64, 128, 128}));
    mixer.turn({}, 88200 - 1);                          // once around the ring: nothing is left of it
    EXPECT_EQ(listen(mixer, 4), std::vector(8, 128));
}
TEST(OriginalMixer, LoudSoundsAreCutAndQuietOnesRoundTowardsSilence) {
    OriginalMixer mixer;
    for (int i = 0; i < 12; ++i) mixer.add(std::array<uint8_t, 2>{255, 0}, {85, 1});
    mixer.turn({}, OriginalMixer::kLeadFrames);
    EXPECT_EQ(listen(mixer, 2), (std::vector{255, 128 + 12 * (127 / 64), 0, 128 - 12 * 2}));
}
TEST(OriginalMixer, ALoopContinuesWithItsBeginning) {
    OriginalMixer mixer;
    std::array streams{OriginalMixer::Stream{std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{129, 130, 131}), 1, {64, 64}}};
    mixer.turn(streams, 5);
    mixer.turn(streams, 2);
    mixer.turn({}, OriginalMixer::kLeadFrames - 7 + 5);
    EXPECT_EQ(streams[0].position, 2u);
    // The first piece lay before what the second turn mixed.
    EXPECT_EQ(listen(mixer, 3), (std::vector{129, 129, 130, 130, 128, 128}));
}
