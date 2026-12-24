#pragma once
// Makes the game's sound audible: AxySoft's own mix ("Original"), or the same events in better quality (Clean, Headphones).
// Both always run; axy::audio::set_output() says which of them the device gets.
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <vector>
#include "audio/mixer.h"
#include "audio/scene.h"
#include "engine/sound.h"

namespace airxonix {
// AxySoft's mixer: 22050 Hz, stereo, unsigned 8 bit. It adds everything into a ring of four seconds, a little ahead of what is
// heard, so a single sound is mixed only once, when it starts.
class OriginalMixer {
public:
    static constexpr int kRingFrames = 4 * engine::kSampleRate;
    static constexpr int kLeadFrames = 1400;            // between mixing and hearing: 63 ms
    struct Stream { engine::Samples samples; size_t position = 0; engine::Volumes volumes; }; // a loop or the music

    OriginalMixer() : ring_(size_t(kRingFrames), Frame{}) {}
    void add(std::span<const uint8_t> samples, engine::Volumes);    // MixOneShot
    // `frames` have been heard: mixes the next piece of the streams and forgets what is over. MixStreamsAndMusic, ClearMixedBlock
    void turn(std::span<Stream>, int frames);
    void copy(uint8_t* stereo, int frames) const;                   // what is heard next; ClampToOutput
private:
    struct Frame { int32_t left = 0, right = 0; };
    void mix(std::span<const uint8_t> samples, engine::Volumes, size_t ring_frame);
    size_t ahead(int frames) const { return (heard_ + size_t(frames)) % ring_.size(); }
    std::vector<Frame> ring_;
    size_t heard_ = 0;                                  // the next frame to be heard
};

// The application's own sliders on top of the volumes in the game, 1 = unchanged. Any thread may set them.
struct SliderVolumes { std::atomic<float> music{1}, effects{1}; };

// "Original": keeps the mixer ahead of a looping buffer that the device plays, as the engine's sound thread does.
class OriginalSound final : public engine::SoundOutput {
public:
    explicit OriginalSound(axy::audio::Mixer&);
    ~OriginalSound() override;
    void play(const engine::SingleSound&, const engine::SoundBoard&) override;
    void update(const engine::SoundBoard&) override;
    void resume();                                      // see GameSound::resume
    SliderVolumes sliders;
private:
    static constexpr int kBufferFrames = 16384, kCopiedFrames = 1500, kLeastFrames = 5;
    void run();                                         // SoundThread
    void take_turn();
    static constexpr size_t kStreams = engine::SoundBoard::kHeardLoops + 1; // the last one is the music

    axy::audio::Mixer& device_;
    axy::audio::Voice voice_;
    std::vector<uint8_t> buffer_;
    std::mutex mutex_;                                  // mixer_, streams_, started_
    OriginalMixer mixer_;
    std::array<OriginalMixer::Stream, kStreams> streams_;
    std::array<uint64_t, kStreams> started_{};
    int last_position_ = 0;
    std::mutex sleep_mutex_;
    std::condition_variable wake_;
    bool ending_ = false;
    std::thread thread_;
};

// Clean and Headphones: hands events and states to the scene, with volumes that are not rounded to whole steps.
class SceneSound final : public engine::SoundOutput {
public:
    explicit SceneSound(axy::audio::Scene& scene) : scene_(scene) {}
    ~SceneSound() override { scene_.restore({}); }      // everything fades out
    void play(const engine::SingleSound&, const engine::SoundBoard&) override;
    void update(const engine::SoundBoard&) override;
    void resume();
    SliderVolumes sliders;
private:
    struct Track { uint64_t started = 0, id = 0; engine::Samples samples; axy::audio::SamplePtr sample; };
    axy::audio::Scene::Lasting lasting(size_t slot, uint64_t started, uint32_t age_ms, const engine::Samples&, const axy::audio::Levels&);
    axy::audio::SamplePtr converted(const engine::Samples&);
    axy::audio::Scene& scene_;
    std::array<Track, axy::audio::Scene::kLasting> tracks_;
    std::map<engine::Samples, axy::audio::SamplePtr> single_samples_;
};

// What the application connects to the game. The device must live longer. There may be one after another in a process.
// play(), update() and resume() belong to the game's thread.
class GameSound final : public engine::SoundOutput {
public:
    explicit GameSound(axy::audio::Mixer& device) : original_(device), scene_(axy::audio::scene()) { axy::audio::connect_scene(); }
    void play(const engine::SingleSound& s, const engine::SoundBoard& b) override { original_.play(s, b); scene_.play(s, b); }
    void update(const engine::SoundBoard& b) override { original_.update(b); scene_.update(b); }
    // After going back to a checkpoint: loops and music go on where they were at that time.
    void resume() { original_.resume(); scene_.resume(); }
    // Any thread. Loops and music follow with the next picture, single sounds from the next one on.
    void set_volumes(int music_percent, int effects_percent) {
        for (SliderVolumes* s : {&original_.sliders, &scene_.sliders}) { s->music = float(music_percent) / 100; s->effects = float(effects_percent) / 100; }
    }
private:
    OriginalSound original_;
    SceneSound scene_;
};
} // namespace airxonix
