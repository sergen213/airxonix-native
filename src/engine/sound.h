#pragma once
// The engine's sound: loops, single sounds and one piece of music. All loudness and panning is computed here as the original
// computes it; a SoundOutput turns it into something audible. Without an output everything else still behaves the same,
// because the numbers of the loops are part of the game's state.
#include <array>
#include <cstdint>
#include <memory>
#include <vector>
#include "engine/vector.h"

namespace airxonix::reference { struct EngineAccess; }

namespace airxonix::engine {
inline constexpr int kSampleRate = 22050;
using Samples = std::shared_ptr<const std::vector<uint8_t>>;    // 22050 Hz, mono, unsigned 8 bit; empty = missing file
struct SoundBank { std::array<Samples, 64> sounds; };           // by the game's sound numbers
class MusicSource {                                             // music/<n>.mus of the user's copy
public:
    virtual ~MusicSource() = default;
    virtual Samples load(int track) = 0;                        // nullptr when it is missing
};

// Volume steps of the two speakers, 0 ... 85. Step 64 is the loudness of the recording.
struct Volumes { int left = 0, right = 0; bool operator==(const Volumes&) const = default; };

class SoundBoard;
struct SingleSound {                                            // one call of play() or play_at()
    int sound = 0;
    Samples samples;                                            // may be nullptr: heard by nobody, but still a call
    Volumes volumes;
    bool placed = false;                                        // play_at(): the rest is known
    Vector position;
    float loudness = 0;                                         // effects volume included
};
class SoundOutput {                                             // the application's loudspeakers
public:
    virtual ~SoundOutput() = default;
    virtual void play(const SingleSound&, const SoundBoard&) = 0;
    virtual void update(const SoundBoard&) = 0;                 // after every picture: loops and music as they are now
};

class SoundBoard {
public:
    static constexpr int kLoops = 8;
    static constexpr int kHeardLoops = 7;                       // the original mixes only these
    struct Loop {
        int sound = -1;                                         // -1 = free
        Vector position;
        float loudness = 0;
        uint64_t started = 0;                                   // tells two loops of the same voice apart
        uint32_t age_ms = 0;                                    // game time since its first update()
    };
    struct Listener {
        Vector position, left_ear, right_ear;                   // directions of the ears, turned with the view
        Vector left_ear_ahead, right_ear_ahead;                 // the same for a view straight ahead
        float unit_distance = 0;                                // full loudness here, half of it at twice the distance
        float back_loudness = 0;                                // added to the cosine between sound and ear
        float scale = 0;                                        // makes the loudest direction step 64
    };
    struct Music {
        int track = -1;                                         // the open file
        int pending = -1;                                       // starts when the running piece has faded out
        bool playing = false;
        float fade_level = 0, fade_per_ms = 0, pending_rate = 0;
        float left = 1, right = 1;
        Volumes volumes;
        Samples samples;
        uint64_t started = 0;
        uint32_t age_ms = 0;
        uint32_t silent_ms = 40;                                // since the end of the last piece; the first one starts at once
    };

    void connect(std::shared_ptr<const SoundBank>, std::shared_ptr<MusicSource>, std::shared_ptr<SoundOutput>);

    float effects_volume = 1, music_volume = 1;                 // sound_volume, music_volume_factor: written by the game directly
    void play(int sound);                                       // SndPlay
    void play_at(int sound, Vector, float loudness);            // Play3DSound
    int start_loop(int sound, Vector, float loudness);          // Loop3DSound: number of the voice, 1 ... 8
    void move_loop(int voice, Vector);                          // Set3DSoundPos
    void stop_loop(int voice);                                  // Stop3DSound
    void set_listener(float front_angle, float back_loudness, float unit_distance); // SetListenerParams
    void turn_listener(int yaw, int pitch, int roll);           // SetListenerUg
    void move_listener(Vector);                                 // SetListenerPos
    void start_music(int track, float fade_rate);               // PlayMusic
    void stop_music(float fade_rate);                           // StopMusic
    void set_music_balance(float left, float right);            // SetMusicVolume
    void end_picture(uint32_t elapsed_ms);                      // MusicFadeStep

    const std::array<Loop, kLoops>& loops() const { return loops_; }
    const Listener& listener() const { return listener_; }
    const Music& music() const { return music_; }
    Volumes volumes_at(Vector position, float loudness) const;  // PositionToVolumes; loudness with the effects volume
    Volumes volumes_of(const Loop& loop) const { return volumes_at(loop.position, effects_volume * loop.loudness); }
    Samples samples_of(int sound) const;                        // nullptr when the recording is missing
private:
    friend struct airxonix::reference::EngineAccess;
    void emit(const SingleSound&) const;

    std::array<Loop, kLoops> loops_{};
    Listener listener_;
    Music music_;
    uint64_t starts_ = 0;                                       // loops and pieces of music so far
    std::shared_ptr<const SoundBank> bank_;
    std::shared_ptr<MusicSource> music_source_;
    std::shared_ptr<SoundOutput> output_;
};
} // namespace airxonix::engine
