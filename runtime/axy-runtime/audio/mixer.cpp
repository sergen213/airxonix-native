#include "audio/mixer.h"
#include "audio/scene.h"
#include "core/log.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

namespace axy::audio {
Mixer::~Mixer() { close(); }

bool Mixer::open(const std::string& name, std::string& error) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) { error = SDL_GetError(); return false; }
    watching_ = true;                                  // also without a device: one may be plugged in later
    std::lock_guard l(device_mutex_);
    wanted_ = name;
    SDL_AddEventWatch(&Mixer::device_event, this);
    return connect(error);
}
bool Mixer::connect(std::string& error) {
    SDL_AudioDeviceID id = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK; // follows the default device when it changes
    if (!wanted_.empty()) {
        int n = 0;
        SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&n);
        for (int i = 0; i < n; ++i) if (const char* s = SDL_GetAudioDeviceName(ids[i]); s && wanted_ == s) id = ids[i];
        SDL_free(ids);
        if (id == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK) log::warn(log::Cat::Audio, "device '{}' not found, using the default", wanted_);
    }
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, kRate}; // the callback changes it when the scene plays
    SDL_AudioStream* next = SDL_OpenAudioDeviceStream(id, &spec, &Mixer::feed, this);
    if (!next && id != SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK) next = SDL_OpenAudioDeviceStream(id = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &Mixer::feed, this);
    if (!next) { error = SDL_GetError(); return false; }
    if (stream_) SDL_DestroyAudioStream(stream_);      // waits for a running callback, so the two never mix at once
    stream_ = next;
    device_ = id == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK ? 0 : id;
    ask_rate();
    if (!paused_ || held_) SDL_ResumeAudioStreamDevice(next);
    log::info(log::Cat::Audio, "playing through {} ({}), {} Hz", SDL_GetCurrentAudioDriver(), device_ ? wanted_ : "default device", device_rate_.load());
    return true;
}
void Mixer::ask_rate() {
    SDL_AudioSpec real{};
    if (stream_ && SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream_), &real, nullptr) && real.freq >= 8000) device_rate_ = real.freq;
}
bool Mixer::device_event(void* self, SDL_Event* e) {
    if (e->type < SDL_EVENT_AUDIO_DEVICE_ADDED || e->type > SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED || e->adevice.recording) return true;
    auto& m = *static_cast<Mixer*>(self);
    std::lock_guard l(m.device_mutex_);
    std::string error;
    if (e->type == SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED) m.ask_rate();
    else if (e->type == SDL_EVENT_AUDIO_DEVICE_REMOVED) {
        if (!m.device_ || e->adevice.which != m.device_) return true; // SDL itself moves a stream of the default device
        m.device_ = 0;
        if (!m.connect(error)) log::warn(log::Cat::Audio, "the sound device is gone and there is no other: {}", error);
    } else {                                                          // the wanted device is back, or there is one at last
        const char* name = m.wanted_.empty() || m.device_ ? nullptr : SDL_GetAudioDeviceName(e->adevice.which);
        if ((!m.stream_ || (name && m.wanted_ == name)) && !m.connect(error)) log::debug(log::Cat::Audio, "the new sound device cannot be used: {}", error);
    }
    return true;
}
void Mixer::close() {
    if (!watching_) return;
    SDL_RemoveEventWatch(&Mixer::device_event, this);
    { std::lock_guard l(device_mutex_); if (stream_) SDL_DestroyAudioStream(stream_); stream_ = nullptr; device_ = 0; }
    watching_ = false;
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
void Mixer::set_volumes(int master, int music, int effects) {
    std::lock_guard l(mutex_);
    volumes_[int(Group::Music)] = float(master * music) / 10000.f;
    volumes_[int(Group::Effects)] = float(master * effects) / 10000.f;
}
void Mixer::set_paused(bool p) {
    std::lock_guard l(device_mutex_);
    paused_ = p;
    // The scene fades out and stands still by itself; stopping the device at once would click.
    held_ = p && scene_connected() && output() != Output::Original;
    if (!stream_) return;
    if (p && !held_) SDL_PauseAudioStreamDevice(stream_); else SDL_ResumeAudioStreamDevice(stream_);
}
void Mixer::add(Voice* v) { std::lock_guard l(mutex_); voices_.push_back(v); }
void Mixer::remove(Voice* v) { std::lock_guard l(mutex_); std::erase(voices_, v); }

void Mixer::feed(void* self, SDL_AudioStream* stream, int additional, int) {
    auto& m = *static_cast<Mixer*>(self);
    for (int frames = additional / 8; frames > 0;) {
        const int n = std::min(frames, 480), rate = m.rate_;
        m.block_.resize(size_t(n) * 2);
        m.asked_ = double(frames) / rate;
        m.fill(m.block_.data(), n);
        SDL_PutAudioStreamData(stream, m.block_.data(), n * 8);
        frames -= n;
        if (m.rate_ == rate) continue;
        const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, m.rate_}; // what is queued keeps its own rate
        SDL_SetAudioStreamFormat(stream, &spec, nullptr);
        frames = int(int64_t(frames) * m.rate_ / rate);
    }
}

void Mixer::fill(float* out, int frames) {
    const bool want_scene = scene_connected() && output() != Output::Original;
    const int want_rate = want_scene ? device_rate_.load() : kRate;
    if (playing_scene_) mix_scene(out, frames);
    else if (held_) std::fill(out, out + frames * 2, 0.f);
    else mix(out, frames);
    const bool leaving = want_scene != playing_scene_ || want_rate != rate_;
    if (!leaving && fade_ >= 1) return;                  // the original path stays exactly what mix() made
    const float step = (leaving ? -1.f : 1.f) / float(std::min(frames, 480));
    for (int f = 0; f < frames; ++f) {
        fade_ = std::clamp(fade_ + step, 0.f, 1.f);
        out[f * 2] *= fade_; out[f * 2 + 1] *= fade_;
    }
    if (!leaving || fade_ > 0) return;
    if (want_scene != playing_scene_) { scene().set_active(want_scene); playing_scene_ = want_scene; clock_ = 0; }
    rate_ = want_rate;
}
void Mixer::mix_scene(float* out, int frames) {
    bool running = false;                                // the program has stopped its buffers, for example without focus
    float volume;
    { std::lock_guard l(mutex_); for (const Voice* v : voices_) running |= v->playing; volume = volumes_[int(Group::Music)]; }
    running &= !held_;
    // What is asked for in one go covers the time since the last request, so events keep their distances. The clock follows
    // the real one slowly, because the requests do not come evenly.
    const double length = double(frames) / rate_, now = Scene::now() - std::max(length, asked_);
    clock_ = std::abs(now - clock_) > 0.05 ? now : clock_ + (now - clock_) * 0.02;
    scene().render(out, frames, rate_, output() == Output::Headphones, clock_, running);
    clock_ += length;
    const float volume_step = (volume - volume_) / float(frames);
    for (int f = 0; f < frames; ++f) { volume_ += volume_step; out[f * 2] *= volume_; out[f * 2 + 1] *= volume_; }
    volume_ = volume;
    if (!running && scene().silent()) return;            // stands still together with the program's own mix
    voice_frames_ += double(frames) * kRate / rate_;
    const int n = int(voice_frames_);
    voice_frames_ -= n;
    unheard_.resize(size_t(n) * 2);
    mix(unheard_.data(), n);
}

void Mixer::mix(float* out, int frames) {
    std::fill(out, out + frames * 2, 0.f);
    std::lock_guard l(mutex_);
    mixed_ += uint64_t(frames);
    for (Voice* v : voices_) {
        const float volume = v->gain * volumes_[int(v->group)];
        const float tl = v->playing ? volume * v->left : 0, tr = v->playing ? volume * v->right : 0;
        if (!v->playing) { v->ramp_left = v->ramp_right = 0; continue; }
        const int frame_bytes = v->format.channels * v->format.bits / 8;
        const uint32_t total = v->bytes / uint32_t(frame_bytes);
        if (!total) continue;
        const double step = double(v->rate) / kRate;
        const auto sample = [&](int64_t i, int c) -> float {
            if (i < 0 || i >= int64_t(total)) { if (!v->looping) return 0; i = (i % total + total) % total; }
            const uint8_t* p = v->data + size_t(i) * size_t(frame_bytes) + (v->format.channels == 2 ? c * v->format.bits / 8 : 0);
            if (v->format.bits == 8) return float(int(*p) - 128) / 128.f;
            return float(int16_t(p[0] | p[1] << 8)) / 32768.f;
        };
        const float dl = (tl - v->ramp_left) / float(frames), dr = (tr - v->ramp_right) / float(frames);
        float gl = v->ramp_left, gr = v->ramp_right;
        for (int f = 0; f < frames; ++f) {
            const int64_t i = int64_t(v->position);
            const float t = float(v->position - double(i));
            float s[2] = {};
            for (int c = 0; c < v->format.channels; ++c) { // 4-point Hermite
                const float a = sample(i - 1, c), b = sample(i, c), d = sample(i + 1, c), e = sample(i + 2, c);
                const float c1 = 0.5f * (d - a), c2 = a - 2.5f * b + 2 * d - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - d);
                s[c] = ((c3 * t + c2) * t + c1) * t + b;
            }
            if (v->format.channels == 1) s[1] = s[0];
            gl += dl; gr += dr;
            out[f * 2] += s[0] * gl;
            out[f * 2 + 1] += s[1] * gr;
            v->position += step;
            if (v->position >= total) {
                if (v->looping) v->position = std::fmod(v->position, double(total));
                else { v->playing = false; v->position = 0; break; }
            }
        }
        v->ramp_left = tl; v->ramp_right = tr;
    }
    for (int i = 0; i < frames * 2; ++i) out[i] = std::clamp(out[i], -1.f, 1.f);
}
} // namespace axy::audio
