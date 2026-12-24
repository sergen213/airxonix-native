// Devices that come, go and change, with SDL's dummy driver. SDL_AUDIO_DRIVER=dummy is set by the test itself: nothing may be
// played aloud.
#include <SDL3/SDL.h>
#include <gtest/gtest.h>
#include <chrono>
#include <cstdlib>
#include <thread>
#include "audio/mixer.h"
#include "audio/scene.h"

using namespace axy::audio;
namespace {
struct Silent { Silent() { setenv("SDL_AUDIO_DRIVER", "dummy", 1); } } const silent;
struct Playing {
    std::vector<uint8_t> ring = std::vector<uint8_t>(4096, 128);
    Voice voice;
    Mixer mixer;
    explicit Playing(const char* device = "") {
        voice.data = ring.data(); voice.bytes = uint32_t(ring.size()); voice.format = {22050, 2, 8}; voice.group = Group::Music;
        voice.playing = voice.looping = true;
        mixer.add(&voice);
        std::string error;
        opened = mixer.open(device, error);
    }
    double position() { const auto l = mixer.lock(); return voice.position; }
    bool moves() {
        const double at = position();
        for (int i = 0; i < 200; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); if (position() != at) return true; }
        return false;
    }
    bool opened = false;
};
void device(SDL_EventType type, SDL_AudioDeviceID id) { SDL_Event e{}; e.adevice.type = type; e.adevice.which = id; SDL_PushEvent(&e); }
SDL_AudioDeviceID any_device(std::string& name) {
    int n = 0;
    SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&n);
    const SDL_AudioDeviceID id = n ? ids[0] : 0;
    if (id) name = SDL_GetAudioDeviceName(id);
    SDL_free(ids);
    return id;
}
} // namespace

TEST(Device, AChosenDeviceThatGoesIsReplacedAndTakenAgain) {
    ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_AUDIO));
    std::string name;
    const SDL_AudioDeviceID id = any_device(name);
    ASSERT_NE(id, 0u);
    {
        Playing p(name.c_str());
        ASSERT_TRUE(p.opened);
        EXPECT_TRUE(p.moves());
        device(SDL_EVENT_AUDIO_DEVICE_REMOVED, id);
        EXPECT_TRUE(p.moves());
        device(SDL_EVENT_AUDIO_DEVICE_ADDED, id);
        EXPECT_TRUE(p.moves());
        device(SDL_EVENT_AUDIO_DEVICE_REMOVED, id);     // it was really taken again
        EXPECT_TRUE(p.moves());
        device(SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED, id);
        EXPECT_TRUE(p.moves());
        p.mixer.close();
        device(SDL_EVENT_AUDIO_DEVICE_ADDED, id);       // nobody listens any more
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
TEST(Device, AnUnknownNameFallsBackToTheDefault) {
    Playing p("no such device");
    EXPECT_TRUE(p.opened);
    EXPECT_TRUE(p.moves());
    p.mixer.close();
}
TEST(Device, OriginalPausesTheDeviceAndChangesOfOutputKeepGoing) {
    connect_scene();
    set_output(Output::Original);
    Playing p;
    ASSERT_TRUE(p.opened);
    for (const Output o : {Output::Clean, Output::Headphones, Output::Original, Output::Clean}) {
        set_output(o);
        EXPECT_TRUE(p.moves());
        p.mixer.set_paused(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        const double at = p.position();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        EXPECT_EQ(p.position(), at);
        p.mixer.set_paused(false);
        EXPECT_TRUE(p.moves());
    }
    p.mixer.close();
    set_output(Output::Original);
}
