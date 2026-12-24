#pragma once
// Mixes looping or one-shot PCM voices whose sample memory belongs to the caller and may be rewritten while playing,
// which is what DirectSound streaming buffers need.
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct SDL_AudioStream;
union SDL_Event;

namespace axy::audio {
struct Format { int rate = 22050, channels = 1, bits = 16; };
enum class Group { Effects, Music };

struct Voice {
    // Set before add(), or through the Mixer's setters afterwards.
    const uint8_t* data = nullptr;
    uint32_t bytes = 0;
    Format format;
    Group group = Group::Effects;

    bool playing = false, looping = false;
    double position = 0;            // frames
    int rate = 22050;
    float gain = 1, left = 1, right = 1;
    float ramp_left = 0, ramp_right = 0; // gains reached at the end of the previous block, to avoid clicks
};

class Mixer {
public:
    ~Mixer();
    bool open(const std::string& device_name, std::string& error); // empty = system default
    void close();
    void set_volumes(int master, int music, int effects);          // percent
    void set_paused(bool);

    void add(Voice*);
    void remove(Voice*);                                           // afterwards the voice is never touched again
    std::unique_lock<std::mutex> lock() { return std::unique_lock(mutex_); }
    void mix(float* stereo, int frames);                           // the voices at kRate
    // What the device gets: mix(), or scene() while one of its outputs is chosen. The voices keep playing silently then,
    // because the program reads their positions. `rate` is kRate for Original.
    void fill(float* stereo, int frames);
    int fill_rate() const { return rate_; }
    int output_rate() const { return kRate; }
    uint64_t mixed_frames() const { return mixed_; }
    static constexpr int kRate = 48000;
private:
    static void feed(void*, SDL_AudioStream*, int additional, int total);
    std::mutex mutex_;
    std::vector<Voice*> voices_;
    std::vector<float> block_;
    static bool device_event(void* self, SDL_Event*);
    bool connect(std::string& error);                 // to the wanted device, or else to the default one; device_mutex_ held
    void ask_rate();
    void mix_scene(float* stereo, int frames);
    std::mutex device_mutex_;                         // stream_, device_, wanted_; never taken by the audio callback
    SDL_AudioStream* stream_ = nullptr;
    std::string wanted_;                              // empty = default
    uint32_t device_ = 0;                             // chosen physical device; 0 = SDL follows the default itself
    bool watching_ = false, paused_ = false;
    std::atomic<int> device_rate_{kRate};
    std::atomic<bool> held_{false};                   // paused while the scene plays: fade out first
    // Only the callback touches these.
    bool playing_scene_ = false;
    int rate_ = kRate;
    float fade_ = 1;                                  // while changing between the two
    float volume_ = 0;
    double clock_ = 0, asked_ = 0, voice_frames_ = 0;
    std::vector<float> unheard_;
    float volumes_[2] = {1, 1};
    uint64_t mixed_ = 0;
};
} // namespace axy::audio
