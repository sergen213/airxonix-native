#include "engine/sound.h"
#include <cstddef>

namespace airxonix::engine {
namespace {
constexpr float kPi = 3.1415927f;
constexpr float kPlainStep = 63;            // full volume without a place, and of the music
constexpr float kLoudestSum = 64;           // the step of a sound at unit distance straight before an ear
constexpr int kHighestStep = 85;
// The original's mixing thread wakes this often. Only after its next turn does a new piece of music begin.
constexpr uint32_t kMixerTurnMs = 40;

// Rounded to the nearest step. What is not a step becomes the highest one: too loud, and also a sound exactly at the
// listener, whose distance of 0 gives no number at all.
int whole_step(float volume) {
    const float step = std::rint(volume);
    return step >= 0 && step <= float(kHighestStep) ? int(step) : kHighestStep;
}

struct Turn { SineCosine yaw, pitch, roll; };
Vector turned(const Vector& v, const Turn& t) {
    const float x = v.x * t.roll.cosine - v.y * t.roll.sine;
    const float y = v.x * t.roll.sine + v.y * t.roll.cosine;
    const float depth = y * t.pitch.sine + v.z * t.pitch.cosine;
    return {depth * t.yaw.sine + x * t.yaw.cosine, y * t.pitch.cosine - v.z * t.pitch.sine, depth * t.yaw.cosine - x * t.yaw.sine};
}
} // namespace

void SoundBoard::connect(std::shared_ptr<const SoundBank> bank, std::shared_ptr<MusicSource> music, std::shared_ptr<SoundOutput> output) {
    bank_ = std::move(bank);
    music_source_ = std::move(music);
    output_ = std::move(output);
}

Samples SoundBoard::samples_of(int sound) const {
    return bank_ && sound >= 0 && size_t(sound) < bank_->sounds.size() ? bank_->sounds[size_t(sound)] : nullptr;
}
void SoundBoard::emit(const SingleSound& single) const { if (output_) output_->play(single, *this); }

// ---- single sounds and loops ---------------------------------------------------------------------------
void SoundBoard::play(int sound) { // 0x40ab00
    const int step = truncate(effects_volume * kPlainStep);
    emit({sound, samples_of(sound), {step, step}, false, {}, effects_volume});
}
void SoundBoard::play_at(int sound, Vector position, float loudness) { // 0x40ab40
    const float heard = effects_volume * loudness;
    emit({sound, samples_of(sound), volumes_at(position, heard), true, position, heard});
}

// The first free voice. When the first seven are busy the eighth is taken, free or not, and is not heard.
int SoundBoard::start_loop(int sound, Vector position, float loudness) { // 0x40aba0
    int voice = 0;
    while (voice < kHeardLoops && loops_[size_t(voice)].sound >= 0) ++voice;
    loops_[size_t(voice)] = {sound, position, loudness, ++starts_, 0};
    return voice + 1;
}
void SoundBoard::move_loop(int voice, Vector position) { // 0x40ac20
    if (voice >= 1 && voice <= kLoops) loops_[size_t(voice - 1)].position = position;
}
void SoundBoard::stop_loop(int voice) { // 0x40ac50
    if (voice >= 1 && voice <= kLoops) loops_[size_t(voice - 1)].sound = -1;
}

// ---- the listener --------------------------------------------------------------------------------------
void SoundBoard::set_listener(float front_angle, float back_loudness, float unit_distance) { // 0x40a080
    const float right = (kPi - front_angle) * 0.5f, left = kPi - right;
    listener_.right_ear_ahead = {float(cosine(right)), 0, float(sine(right))};
    listener_.left_ear_ahead = {float(cosine(left)), 0, float(sine(left))};
    listener_.unit_distance = unit_distance;
    listener_.back_loudness = back_loudness;
    listener_.scale = kLoudestSum / (back_loudness + 1.f);
}
void SoundBoard::turn_listener(int yaw, int pitch, int roll) { // 0x40a100
    const Turn turn{sine_cosine(yaw), sine_cosine(pitch), sine_cosine(roll)};
    listener_.right_ear = turned(listener_.right_ear_ahead, turn);
    listener_.left_ear = turned(listener_.left_ear_ahead, turn);
}
void SoundBoard::move_listener(Vector position) { listener_.position = position; } // 0x40a270

// Falls with the distance; each ear hears more of what lies in its direction.
Volumes SoundBoard::volumes_at(Vector position, float loudness) const { // 0x40a460
    const Listener& l = listener_;
    float x = position.x - l.position.x, y = position.y - l.position.y, z = position.z - l.position.z;
    const float nearness = 1.f / std::sqrt((x * x + y * y) + z * z);
    x *= nearness; y *= nearness; z *= nearness;
    const float volume = (loudness * l.scale) * (nearness * l.unit_distance);
    const float left = (x * l.left_ear.x + l.back_loudness) + (z * l.left_ear.z + y * l.left_ear.y);
    const float right = (z * l.right_ear.z + l.back_loudness) + (y * l.right_ear.y + x * l.right_ear.x);
    return {whole_step(left * volume), whole_step(right * volume)};
}

// ---- music ---------------------------------------------------------------------------------------------
void SoundBoard::start_music(int track, float fade_rate) { // 0x40aef0
    music_.pending = track;
    music_.pending_rate = fade_rate;
}
void SoundBoard::stop_music(float fade_rate) { // 0x40af10
    music_.fade_per_ms = -fade_rate;
    music_.pending = -1;
}
void SoundBoard::set_music_balance(float left, float right) { music_.left = left; music_.right = right; } // 0x40af30

void SoundBoard::end_picture(uint32_t elapsed_ms) { // 0x40ad80
    Music& m = music_;
    if (m.playing) {
        if (m.fade_per_ms != 0) m.fade_level = float(elapsed_ms) * m.fade_per_ms + m.fade_level;
        if (m.fade_per_ms > 0 && m.fade_level > 1) { m.fade_level = 1; m.fade_per_ms = 0; }
        if (m.fade_per_ms < 0 && m.fade_level < 0) { m.fade_level = 0; m.fade_per_ms = 0; m.playing = false; m.silent_ms = 0; }
    } else if (m.silent_ms < kMixerTurnMs) {
        m.silent_ms += elapsed_ms;
    } else if (m.pending != -1) {
        m.track = m.pending;
        m.samples = music_source_ ? music_source_->load(m.track) : nullptr;
        if (m.samples && !m.samples->empty()) {
            m.playing = true;
            m.fade_per_ms = m.pending_rate;
            m.started = ++starts_;
            m.age_ms = 0;
        }
        m.pending = -1;
    }
    m.volumes = {truncate(music_volume * m.left * m.fade_level * kPlainStep), truncate(music_volume * m.right * m.fade_level * kPlainStep)};
    if (output_) output_->update(*this);
    for (Loop& loop : loops_) if (loop.sound >= 0) loop.age_ms += elapsed_ms;
    if (m.playing) m.age_ms += elapsed_ms;
}
} // namespace airxonix::engine
