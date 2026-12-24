#include "audio/scene.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <numbers>

namespace axy::audio {
namespace {
constexpr float kStartFade = 0.0005f, kStopFade = 0.005f, kEndFade = 0.001f; // seconds
constexpr float kGateFade = 0.008f, kModeFade = 0.02f, kSmoothing = 0.004f, kRelease = 0.08f;
constexpr double kStale = 0.25;                     // seconds; an older event was meant for a moment nobody heard
constexpr double kRepeatWindow = 0.02;              // seconds; ...
constexpr int kMaxRepeats = 4;                      // ... in which one sound starts at most this often
constexpr size_t kMaxPending = 256;

// A rigid sphere in place of a head: Woodworth's path difference and the one-pole, one-zero shadow of Brown and Duda.
constexpr double kHeadRadius = 0.0875, kSpeedOfSound = 343, kHeadTime = kHeadRadius / kSpeedOfSound;
struct Ear { double delay; float shadow; };         // seconds; level of high frequencies relative to low ones
Ear ear(double cosine) {                            // of the angle between the source and this ear
    const double angle = std::acos(std::clamp(cosine, -1.0, 1.0)), pi = std::numbers::pi;
    const double delay = kHeadTime * (1 + (angle < pi / 2 ? -std::cos(angle) : angle - pi / 2));
    return {delay, float(1.05 + 0.95 * std::cos(angle / (150.0 / 180 * pi) * pi))};
}
constexpr double kLongestDelay = kHeadTime * (1 + std::numbers::pi / 2);
static_assert(kLongestDelay * Sample::kRate + 32 + 1 < Sample::kPad);

double bessel_i0(double x) {
    double sum = 1, term = 1;
    for (int k = 1; k < 40; ++k) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; }
    return sum;
}
double wrap(double position, double length) {
    position = std::fmod(position, length);
    return position < 0 ? position + length : position;
}
} // namespace

std::shared_ptr<const Sample> Sample::from_unsigned8(std::span<const uint8_t> bytes) {
    auto s = std::make_shared<Sample>();
    s->padded_.assign(bytes.size() + 2 * kPad, 0.f);
    std::ranges::transform(bytes, s->padded_.begin() + kPad, [](uint8_t b) { return float(int(b) - 128) / 128.f; });
    return s;
}

double Scene::now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void Scene::play(SamplePtr sample, const Levels& levels, double time) {
    if (!active() || !sample || !sample->length()) return;
    std::vector<SamplePtr> trash;
    std::lock_guard l(post_mutex_);
    trash.swap(trash_);
    if (events_.size() < kMaxPending) events_.push_back({std::move(sample), levels, time});
}
void Scene::set_state(State state) {
    std::vector<SamplePtr> trash;                   // `state` and `trash` end after the lock
    std::lock_guard l(post_mutex_);
    trash.swap(trash_);
    std::swap(state_, state);
    posted_ = true;
}
Scene::State Scene::state() { std::lock_guard l(post_mutex_); return state_; }
std::vector<Scene::Single> Scene::save() {
    std::vector<Single> out;
    std::scoped_lock l(voices_mutex_, post_mutex_);
    for (const Voice& v : voices_) if (v.slot < 0 && v.fade_step >= 0) out.push_back({v.sample, v.levels, v.position, 0});
    const double t = now();
    for (const Event& e : events_) out.push_back({e.sample, e.levels, 0, std::max(0.0, e.time - t)});
    return out;
}
void Scene::restore(const std::vector<Single>& singles) {
    std::scoped_lock l(voices_mutex_, post_mutex_);
    for (Voice& v : voices_) end(v, kStopFade);
    events_.clear();
    for (Lasting& s : state_) s.id = 0;
    posted_ = true;
    if (!active()) return;
    const double t = now();
    for (const Single& s : singles) {
        if (s.position > 0 && rate_) begin(s.sample, s.levels, s.position, -1, 0, kStopFade);
        else events_.push_back({s.sample, s.levels, t + s.delay});
    }
}
void Scene::set_active(bool on) {
    if (on == active()) return;
    std::scoped_lock l(voices_mutex_, post_mutex_);
    active_ = on;
    events_.clear();
    for (Voice& v : voices_) trash_.push_back(std::move(v.sample));
    voices_.clear();
    state_ = {};
    posted_ = false;
    gate_ = 0;
}

// A windowed sinc for every fraction of a source frame. Below the source's rate its pass band shrinks with the output.
void Scene::set_rate(int rate) {
    if (rate == rate_) return;
    rate_ = rate;
    const double cutoff = 0.47 * std::min(1.0, double(rate) / Sample::kRate), beta = 8, half = kTaps / 2;
    kernel_.resize(size_t(kPhases + 1) * kTaps);
    for (int p = 0; p <= kPhases; ++p) {
        float* row = &kernel_[size_t(p) * kTaps];
        double sum = 0;
        std::array<double, kTaps> h;
        for (int k = 0; k < kTaps; ++k) {
            const double x = k - (half - 1) - double(p) / kPhases, a = 2 * std::numbers::pi * cutoff * x, w = x / half;
            h[size_t(k)] = (std::abs(x) < 1e-9 ? 2 * cutoff : std::sin(a) / (std::numbers::pi * x)) *
                           (std::abs(w) < 1 ? bessel_i0(beta * std::sqrt(1 - w * w)) / bessel_i0(beta) : 0);
            sum += h[size_t(k)];
        }
        for (int k = 0; k < kTaps; ++k) row[k] = float(h[size_t(k)] / sum);
    }
    smoothing_ = 1 - std::exp(-1 / (kSmoothing * float(rate)));
    release_step_ = 1 - std::exp(-1 / (kRelease * float(rate)));
}

float Scene::read(const Sample& s, double position, bool loop) const {
    const int64_t length = s.length();
    if (loop) position = wrap(position, double(length));
    const double whole = std::floor(position);
    const int64_t first = int64_t(whole) - (kTaps / 2 - 1);
    const double phase = (position - whole) * kPhases;
    const int row = std::min(int(phase), kPhases - 1);
    const float t = float(phase - row);
    const float *a = &kernel_[size_t(row) * kTaps], *b = a + kTaps;
    const float* x = s.frames() + first;
    float around[kTaps];
    if (loop && (first < 0 || first + kTaps > length)) { // the end of a loop continues with its beginning
        for (int k = 0; k < kTaps; ++k) around[k] = s.frames()[((first + k) % length + length) % length];
        x = around;
    } else if (first < -Sample::kPad || first + kTaps > length + Sample::kPad) return 0;
    using Four [[gnu::vector_size(16)]] = float;     // summed in lanes, which the compiler may not decide by itself
    const auto load = [](const float* p) { Four v; std::memcpy(&v, p, sizeof v); return v; };
    Four sum{};
    for (int k = 0; k < kTaps; k += 4) { const Four from = load(a + k); sum += load(x + k) * (from + t * (load(b + k) - from)); }
    return sum[0] + sum[1] + sum[2] + sum[3];
}

void Scene::begin(const SamplePtr& sample, const Levels& levels, double position, int slot, uint64_t id, float seconds) {
    Voice v;
    v.sample = sample; v.levels = levels; v.position = position; v.slot = slot; v.id = id;
    v.left = levels.left; v.right = levels.right; v.centre = levels.centre; v.side = levels.side;
    v.fade_step = 1 / (seconds * float(rate_));
    voices_.push_back(std::move(v));
}
void Scene::end(Voice& v, float seconds) {
    const float step = -1 / (seconds * float(std::max(rate_, 1)));
    v.fade_step = std::min(v.fade_step, step);
}
void Scene::start_single(const Event& e, double skipped) {
    int singles = 0, repeats = 0;
    Voice* oldest = nullptr;
    for (Voice& v : voices_) {
        if (v.slot >= 0 || v.fade_step < 0) continue;
        ++singles;
        if (v.sample == e.sample && v.age < kRepeatWindow) ++repeats;
        if (!oldest || v.age > oldest->age) oldest = &v;
    }
    if (repeats >= kMaxRepeats) return;
    if (singles >= kMaxSingles) end(*oldest, kStopFade);
    begin(e.sample, e.levels, -skipped * Sample::kRate, -1, 0, kStartFade);
}

void Scene::mix_voice(Voice& v, float* out, int frames) {
    const Sample& s = *v.sample;
    const bool loop = v.slot >= 0;
    const double step = double(Sample::kRate) / rate_, length = double(s.length());
    const double tail = loop ? 0 : v.levels.placed ? kLongestDelay * Sample::kRate : 0;
    const bool speakers = headphones_ < 1 || !headphones_wanted_ || !v.levels.placed;
    const bool phones = v.levels.placed && (headphones_ > 0 || headphones_wanted_);
    const float mode_step = (headphones_wanted_ ? 1.f : -1.f) / (kModeFade * float(rate_));
    const float shadow_pole = float(2 * kSpeedOfSound / kHeadRadius), twice = 2 * float(rate_);
    float mode = headphones_;
    for (int done = 0; done < frames;) {
        const int n = std::min(frames - done, kChunk);
        // Direction and filters change once per chunk, delays glide in between.
        const float next_side = v.side + (v.levels.side - v.side) * (1 - std::pow(1 - smoothing_, float(n)));
        const Ear from[2] = {ear(-v.side), ear(v.side)}, to[2] = {ear(-next_side), ear(next_side)};
        for (int f = 0; f < n; ++f) {
            v.left += (v.levels.left - v.left) * smoothing_;
            v.right += (v.levels.right - v.right) * smoothing_;
            v.centre += (v.levels.centre - v.centre) * smoothing_;
            if (v.position >= 0 || v.fade_step < 0) v.fade = std::clamp(v.fade + v.fade_step, 0.f, 1.f);
            float gain = v.fade;
            if (!loop) gain *= float(std::clamp((length + tail - v.position) / (kEndFade * Sample::kRate), 0.0, 1.0));
            float* o = out + (done + f) * 2;
            if (gain > 0 && v.position > -double(kTaps)) {
                if (speakers) {
                    const float x = read(s, v.position, loop) * gain * (v.levels.placed ? 1 - mode : 1);
                    o[0] += x * v.left; o[1] += x * v.right;
                }
                if (phones) for (int e = 0; e < 2; ++e) {
                    const double t = double(f) / n, delay = from[e].delay + (to[e].delay - from[e].delay) * t;
                    const float x = read(s, v.position - delay * Sample::kRate, loop) * gain;
                    const float shadow = to[e].shadow, a0 = twice + shadow_pole;
                    const float y = ((shadow * twice + shadow_pole) * x + (shadow_pole - shadow * twice) * v.memory_in[e] -
                                     (shadow_pole - twice) * v.memory_out[e]) / a0;
                    v.memory_in[e] = x; v.memory_out[e] = y;
                    o[e] += y * v.centre * mode;
                }
            }
            mode = std::clamp(mode + mode_step, 0.f, 1.f);
            v.position += step;
        }
        v.side = next_side;
        done += n;
    }
    v.age += double(frames) / rate_;
    if (loop) v.position = wrap(v.position, length);
}

// Looks 64 frames ahead: the gain is already down when a peak arrives. Exactly transparent while nothing exceeds the ceiling.
void Scene::limit(float* out, int frames) {
    for (int f = 0; f < frames; ++f) {
        const size_t at = size_t(limiter_at_);
        const float peak = std::max(std::abs(out[f * 2]), std::abs(out[f * 2 + 1]));
        need_[size_t(need_at_)] = peak > kCeiling ? kCeiling / peak : 1.f;
        const float lowest = *std::ranges::min_element(need_);
        release_ = lowest <= release_ ? lowest : std::min(lowest, release_ + (1 - release_) * release_step_ + 1e-7f);
        applied_[at] = release_;
        float gain = 0;
        for (const float g : applied_) gain += g;
        gain /= kLookahead;
        std::swap(delay_[at * 2], out[f * 2]);
        std::swap(delay_[at * 2 + 1], out[f * 2 + 1]);
        out[f * 2] = std::clamp(out[f * 2] * gain, -1.f, 1.f);
        out[f * 2 + 1] = std::clamp(out[f * 2 + 1] * gain, -1.f, 1.f);
        limiter_at_ = (limiter_at_ + 1) % kLookahead;
        need_at_ = (need_at_ + 1) % (kLookahead + 1);
    }
}

void Scene::render(float* out, int frames, int rate, bool headphones, double time, bool running) {
    std::fill(out, out + frames * 2, 0.f);
    std::lock_guard voices(voices_mutex_);
    set_rate(rate);
    if (voices_.empty()) headphones_ = headphones ? 1.f : 0.f;
    headphones_wanted_ = headphones;
    if (!running && silent()) { limit(out, frames); return; }

    const double finish = time + double(frames) / rate;
    State state;
    bool changed = false;
    {
        std::lock_guard l(post_mutex_);
        const auto later = std::stable_partition(events_.begin(), events_.end(), [&](const Event& e) { return e.time < finish; });
        std::move(events_.begin(), later, std::back_inserter(due_));
        events_.erase(events_.begin(), later);
        if (posted_) { state = state_; changed = true; posted_ = false; }
    }
    if (changed) for (int slot = 0; slot < kLasting; ++slot) {
        Lasting& want = state[size_t(slot)];
        bool found = false;
        for (Voice& v : voices_) {
            if (v.slot != slot || v.fade_step < 0) continue;
            if (v.id == want.id && want.id) { v.levels = want.levels; found = true; }
            else end(v, kStopFade);
        }
        if (!found && want.id && want.sample && want.sample->length())
            begin(want.sample, want.levels, wrap(double(want.start), double(want.sample->length())), slot, want.id, kStopFade);
    }
    for (const Event& e : due_) if (e.time > time - kStale) start_single(e, std::max(0.0, e.time - time));

    for (Voice& v : voices_) mix_voice(v, out, frames);
    headphones_ = std::clamp(headphones_ + (headphones ? 1.f : -1.f) * float(frames) / (kModeFade * float(rate)), 0.f, 1.f);
    const float gate_step = (running ? 1.f : -1.f) / (kGateFade * float(rate));
    if (gate_ < 1 || !running) for (int f = 0; f < frames; ++f) {
        gate_ = std::clamp(gate_ + gate_step, 0.f, 1.f);
        out[f * 2] *= gate_; out[f * 2 + 1] *= gate_;
    }
    limit(out, frames);

    const auto over = [](const Voice& v) {
        return (v.fade_step < 0 && v.fade <= 0) || (v.slot < 0 && v.position >= double(v.sample->length()) + (v.levels.placed ? kLongestDelay * Sample::kRate : 0));
    };
    std::lock_guard l(post_mutex_);
    for (Event& e : due_) trash_.push_back(std::move(e.sample));
    due_.clear();
    for (Voice& v : voices_) if (over(v)) trash_.push_back(v.sample);
    for (Lasting& s : state) if (s.sample) trash_.push_back(std::move(s.sample));
    std::erase_if(voices_, over);
}

// ---- the one of the process ----------------------------------------------------------------------------
namespace {
std::atomic<Output> g_output{Output::Original};
std::atomic<bool> g_connected{false};
} // namespace
Scene& scene() { static Scene s; return s; }
void set_output(Output o) { g_output = o; }
Output output() { return g_output; }
void connect_scene() { g_connected = true; }
bool scene_connected() { return g_connected; }
} // namespace axy::audio
