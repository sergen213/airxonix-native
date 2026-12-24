#pragma once
// Renders sound events instead of a finished mix: band-limited resampling at the rate of the device, 32-bit float, a
// limiter instead of clipping, and optionally a computed head model for headphones.
//
// The producer (a guest thread) posts single sounds and the state of everything that lasts: loops and music. Only the
// latest state counts, so a fast producer cannot pile anything up. The consumer is the audio callback.
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace axy::audio {
enum class Output {
    Original,   // what the program itself mixed, untouched
    Clean,      // the same sounds, levels and positions, rendered by Scene
    Headphones, // Clean with time and level differences and head shadow instead of the plain left and right level
};

// One recorded sound, mono, scaled to -1 … 1.
class Sample {
public:
    static constexpr int kRate = 22050;
    static constexpr int kPad = 128;                // silence on both sides, more than half a filter plus the longest ear delay
    static std::shared_ptr<const Sample> from_unsigned8(std::span<const uint8_t>);
    int64_t length() const { return int64_t(padded_.size()) - 2 * kPad; }
    const float* frames() const { return padded_.data() + kPad; } // valid from -kPad to length() + kPad
private:
    std::vector<float> padded_;
};
using SamplePtr = std::shared_ptr<const Sample>;

// Amplitudes; 1 = a full-scale sample reaches full scale.
struct Levels {
    float left = 0, right = 0;  // for speakers
    bool placed = false;        // has a direction; the rest is for headphones
    float centre = 0;           // level without any panning
    float side = 0;             // -1 left … 1 right: sine of the lateral angle
};

class Scene {
public:
    static constexpr int kLasting = 8;              // loops and music
    static constexpr int kMaxSingles = 64;
    struct Lasting {
        uint64_t id = 0;        // 0 = silent. A new id is a new sound, even if the sample is the same
        SamplePtr sample;
        int64_t start = 0;      // frame to begin at when this id is heard for the first time
        Levels levels;
    };
    using State = std::array<Lasting, kLasting>;

    // ---- producer ----
    void play(SamplePtr, const Levels&, double time = now());
    void set_state(State);
    State state();              // the latest one
    bool active() const { return active_.load(std::memory_order_relaxed); } // false: nobody listens, posting is a waste

    // Single sounds under way. After restore() everything else fades out until the next set_state() with new ids.
    struct Single { SamplePtr sample; Levels levels; double position = 0, delay = 0; };
    std::vector<Single> save();
    void restore(const std::vector<Single>&);

    // ---- consumer ----
    void set_active(bool);
    // `time`: of the first frame, on the clock of play(). While `running` is false the scene fades out and stands still.
    void render(float* stereo, int frames, int rate, bool headphones, double time, bool running = true);
    bool silent() const { return gate_ <= 0; }      // stands still

    Scene() { need_.fill(1); applied_.fill(1); }
    static double now();                            // steady clock, seconds
    static constexpr float kCeiling = 0.95f;        // the limiter keeps every sample below this

private:
    static constexpr int kTaps = 64, kPhases = 512, kLookahead = 64, kChunk = 32;
    struct Event { SamplePtr sample; Levels levels; double time; };
    struct Voice {
        SamplePtr sample;
        Levels levels;
        double position = 0, age = 0;
        int slot = -1;                              // -1 = single
        uint64_t id = 0;
        float left = 0, right = 0, centre = 0, side = 0; // smoothed
        float fade = 0, fade_step = 0;
        float memory_in[2] = {}, memory_out[2] = {};     // head shadow, per ear
    };
    void set_rate(int rate);
    void begin(const SamplePtr&, const Levels&, double position, int slot, uint64_t id, float fade_seconds);
    void end(Voice&, float seconds);
    void start_single(const Event&, double skipped);
    void mix_voice(Voice&, float* stereo, int frames);
    float read(const Sample&, double position, bool loop) const;
    void limit(float* stereo, int frames);

    std::atomic<bool> active_{false};
    std::mutex post_mutex_;                         // events_, state_, posted_, trash_, erase_
    std::vector<Event> events_;
    State state_;
    bool posted_ = false;
    std::vector<SamplePtr> trash_;                  // freed by the producer, not by the audio callback

    std::mutex voices_mutex_;                       // everything below; held during render()
    std::vector<Voice> voices_;
    std::vector<Event> due_;
    int rate_ = 0;
    std::vector<float> kernel_;                     // [kPhases + 1][kTaps]
    float smoothing_ = 0;
    float headphones_ = 0, gate_ = 0;               // 0 … 1, ramped
    bool headphones_wanted_ = false;
    std::array<float, 2 * kLookahead> delay_{};
    std::array<float, kLookahead> applied_{};
    std::array<float, kLookahead + 1> need_{};      // one more: the frame that is just leaving counts
    int limiter_at_ = 0, need_at_ = 0;
    float release_ = 1, release_step_ = 0;
};

// The one of the process, shared by the engine's hooks and the output device.
Scene& scene();
void set_output(Output);                            // any time, any thread
Output output();
void connect_scene();                               // someone posts to scene(); before that every choice sounds like Original
bool scene_connected();
} // namespace axy::audio
