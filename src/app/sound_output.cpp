#include "app/sound_output.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace airxonix {
using axy::audio::Levels;
using axy::audio::Sample;
using axy::audio::SamplePtr;
using axy::audio::Scene;
using engine::SingleSound;
using engine::SoundBoard;

namespace {
constexpr int kSilence = 0x80, kFullStep = 64;
constexpr int kHighestStep = 85;
constexpr float kPlainStep = 63;                        // of sounds without a place, and of the music
constexpr auto kTurn = std::chrono::milliseconds(40);

int louder(uint8_t sample, int step) { return (int(sample) - kSilence) * step / kFullStep; } // BuildVolumeTable, 0x409aa0

// Never goes back: a sound that begins again after a checkpoint, or in the next game of this process, is a new one.
uint64_t next_id() {
    static std::atomic<uint64_t> last{0};
    return ++last;
}
size_t frame_at(uint32_t age_ms, const engine::Samples& samples) {
    return samples->empty() ? 0 : size_t(uint64_t(age_ms) * engine::kSampleRate / 1000 % samples->size());
}
} // namespace

// ---- AxySoft's mixer -----------------------------------------------------------------------------------
void OriginalMixer::mix(std::span<const uint8_t> samples, engine::Volumes volumes, size_t ring_frame) {
    for (const uint8_t sample : samples) {
        ring_[ring_frame].left += louder(sample, volumes.left);
        ring_[ring_frame].right += louder(sample, volumes.right);
        if (++ring_frame == ring_.size()) ring_frame = 0;
    }
}
void OriginalMixer::add(std::span<const uint8_t> samples, engine::Volumes volumes) { mix(samples, volumes, ahead(kLeadFrames)); } // 0x40a2a0

void OriginalMixer::turn(std::span<Stream> streams, int frames) { // 0x40a540, 0x40a6c0
    for (Stream& s : streams) {
        if (!s.samples || s.samples->empty()) continue;
        const std::span<const uint8_t> samples = *s.samples;
        for (int done = 0; done < frames;) {            // the end continues with the beginning
            const auto piece = samples.subspan(s.position, std::min(samples.size() - s.position, size_t(frames - done)));
            mix(piece, s.volumes, ahead(kLeadFrames + done));
            done += int(piece.size());
            s.position = (s.position + piece.size()) % samples.size();
        }
    }
    for (int i = 0; i < frames; ++i) ring_[ahead(i)] = {};
    heard_ = ahead(frames);
}

// The original looks the limit up in a table that ends at six times the full level. Beyond it the bytes are accidents of its
// memory; here they stay at the limit.
void OriginalMixer::copy(uint8_t* out, int frames) const { // 0x40a730
    for (int i = 0; i < frames; ++i) {
        const Frame& f = ring_[ahead(i)];
        *out++ = uint8_t(std::clamp(f.left + kSilence, 0, 255));
        *out++ = uint8_t(std::clamp(f.right + kSilence, 0, 255));
    }
}

// ---- the sound thread ----------------------------------------------------------------------------------
OriginalSound::OriginalSound(axy::audio::Mixer& device) : device_(device), buffer_(size_t(kBufferFrames) * 2, uint8_t(kSilence)) {
    voice_.data = buffer_.data();
    voice_.bytes = uint32_t(buffer_.size());
    voice_.format = {engine::kSampleRate, 2, 8};
    voice_.rate = engine::kSampleRate;
    voice_.group = axy::audio::Group::Music;            // the finished mix; the game has the volumes of both groups already in it
    voice_.playing = voice_.looping = true;
    voice_.ramp_left = voice_.ramp_right = 1;
    device_.add(&voice_);
    thread_ = std::thread([this] { run(); });
}
OriginalSound::~OriginalSound() {
    { std::lock_guard lock(sleep_mutex_); ending_ = true; }
    wake_.notify_all();
    thread_.join();
    device_.remove(&voice_);
}
// The steps are computed again with the sliders; at 100 percent they are those of the sound board.
void OriginalSound::play(const SingleSound& single, const SoundBoard& board) {
    if (!single.samples) return;
    const float loudness = single.loudness * sliders.effects;
    const int plain = engine::truncate(loudness * kPlainStep);
    const engine::Volumes volumes = single.placed ? board.volumes_at(single.position, loudness) : engine::Volumes{plain, plain};
    std::lock_guard lock(mutex_);
    mixer_.add(*single.samples, volumes);
}
void OriginalSound::update(const SoundBoard& board) {
    const float effects = sliders.effects, music_volume = board.music_volume * sliders.music;
    std::lock_guard lock(mutex_);
    const auto set = [&](size_t i, uint64_t started, uint32_t age_ms, const engine::Samples& samples, engine::Volumes volumes) {
        if (started_[i] != started || streams_[i].samples != samples) streams_[i] = {samples, frame_at(age_ms, samples), {}};
        started_[i] = started;
        streams_[i].volumes = volumes;
    };
    for (size_t i = 0; i + 1 < kStreams; ++i) {
        const auto& loop = board.loops()[i];
        const engine::Samples samples = board.samples_of(loop.sound); // none for a free voice
        if (samples) set(i, loop.started, loop.age_ms, samples, board.volumes_at(loop.position, board.effects_volume * loop.loudness * effects));
        else streams_[i] = {};
    }
    const auto& music = board.music();
    const auto step = [&](float side) { return engine::truncate(music_volume * side * music.fade_level * kPlainStep); };
    if (music.playing) set(kStreams - 1, music.started, music.age_ms, music.samples, {step(music.left), step(music.right)});
    else streams_.back() = {};
}
void OriginalSound::resume() {
    std::lock_guard lock(mutex_);
    streams_ = {};
}
void OriginalSound::run() { // 0x40a7a0
    std::unique_lock lock(sleep_mutex_);
    while (!wake_.wait_for(lock, kTurn, [this] { return ending_; })) take_turn();
}
// As much as the device has played since the last time is mixed anew, then the buffer is filled from where the device is.
void OriginalSound::take_turn() {
    std::array<uint8_t, size_t(kCopiedFrames) * 2> next;
    int position;
    { const auto device = device_.lock(); position = int(voice_.position) % kBufferFrames; }
    const int played = (position - last_position_ + kBufferFrames) % kBufferFrames;
    last_position_ = position;
    if (played < kLeastFrames) return;
    {
        std::lock_guard lock(mutex_);
        mixer_.turn(streams_, played);
        mixer_.copy(next.data(), kCopiedFrames);
    }
    const auto device = device_.lock();
    const int before_end = std::min(kCopiedFrames, kBufferFrames - position);
    std::copy_n(next.begin(), before_end * 2, buffer_.begin() + position * 2);
    std::copy(next.begin() + before_end * 2, next.end(), buffer_.begin());
}

// ---- Clean and Headphones ------------------------------------------------------------------------------
namespace {
// SoundBoard::volumes_at() without its rounding, and with the direction for the head model.
Levels levels_at(const SoundBoard& board, const engine::Vector& position, float volume) {
    const auto& l = board.listener();
    float x = position.x - l.position.x, y = position.y - l.position.y, z = position.z - l.position.z;
    const float distance = std::sqrt(x * x + y * y + z * z);
    if (distance > 0) { x /= distance; y /= distance; z /= distance; }
    const auto level = [&](float cosine) {
        if (!(volume > 0)) return 0.f;
        const float step = l.unit_distance * volume * l.scale * (l.back_loudness + cosine) / distance;
        return (step < kHighestStep ? std::max(step, 0.f) : float(kHighestStep)) / kFullStep; // also for a distance of 0
    };
    const auto towards = [&](const engine::Vector& ear) { return x * ear.x + y * ear.y + z * ear.z; };
    Levels out{.left = level(towards(l.left_ear)), .right = level(towards(l.right_ear)), .placed = true, .centre = level(0)};
    const engine::Vector across{l.right_ear.x - l.left_ear.x, l.right_ear.y - l.left_ear.y, l.right_ear.z - l.left_ear.z};
    const float width = std::sqrt(across.x * across.x + across.y * across.y + across.z * across.z);
    if (width > 0) out.side = std::clamp(towards(across) / width, -1.f, 1.f);
    return out;
}
} // namespace

SamplePtr SceneSound::converted(const engine::Samples& samples) {
    if (!samples || samples->empty()) return nullptr;
    SamplePtr& sample = single_samples_[samples];
    if (!sample) sample = Sample::from_unsigned8(*samples);
    return sample;
}
void SceneSound::play(const SingleSound& single, const SoundBoard& board) {
    if (!scene_.active()) return;
    const float loudness = single.loudness * sliders.effects, plain = loudness * kPlainStep / kFullStep;
    scene_.play(converted(single.samples), single.placed ? levels_at(board, single.position, loudness) : Levels{plain, plain});
}
Scene::Lasting SceneSound::lasting(size_t slot, uint64_t started, uint32_t age_ms, const engine::Samples& samples, const Levels& levels) {
    Track& track = tracks_[slot];
    if (!track.id || track.started != started || track.samples != samples) {
        const bool is_music = slot + 1 == tracks_.size(); // only recordings of the bank are worth keeping
        track = {started, next_id(), samples, is_music ? Sample::from_unsigned8(*samples) : converted(samples)};
    }
    return {track.id, track.sample, int64_t(frame_at(age_ms, samples)), levels};
}
void SceneSound::update(const SoundBoard& board) {
    if (!scene_.active()) { resume(); return; }
    const float effects = sliders.effects, music_slider = sliders.music;
    Scene::State state;
    for (size_t i = 0; i + 1 < state.size(); ++i) {
        const auto& loop = board.loops()[i];
        const engine::Samples samples = board.samples_of(loop.sound);
        if (!samples || samples->empty()) { tracks_[i] = {}; continue; }
        state[i] = lasting(i, loop.started, loop.age_ms, samples, levels_at(board, loop.position, board.effects_volume * loop.loudness * effects));
    }
    const auto& music = board.music();
    if (!music.playing || !music.samples) tracks_.back() = {};
    else {
        const float volume = board.music_volume * music_slider * music.fade_level * kPlainStep / kFullStep;
        state.back() = lasting(state.size() - 1, music.started, music.age_ms, music.samples, {std::max(0.f, volume * music.left), std::max(0.f, volume * music.right)});
    }
    scene_.set_state(std::move(state));
}
void SceneSound::resume() { tracks_ = {}; }
} // namespace airxonix
