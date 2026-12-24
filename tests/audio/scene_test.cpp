// The scene mixer with sounds made up here: levels, timing, filters, limiter, clicks.
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include "audio/mixer.h"
#include "audio/scene.h"

using namespace axy::audio;
namespace {
constexpr int kRate = 48000, kDelay = 64; // the limiter looks that far ahead
constexpr double kPi = std::numbers::pi;

SamplePtr make(int frames, const std::function<double(int)>& f) {
    std::vector<uint8_t> b(size_t(frames), 128);
    for (int i = 0; i < frames; ++i) b[size_t(i)] = uint8_t(std::clamp(std::lround(128 + 127 * f(i)), 0l, 255l));
    return Sample::from_unsigned8(b);
}
SamplePtr sine(int frames, double hz, double level = 1) { return make(frames, [=](int i) { return level * std::sin(2 * kPi * hz * i / Sample::kRate); }); }

struct Player {
    Scene scene;
    double time = 100;
    int rate = kRate, block = 480;
    bool headphones = false, running = true;
    explicit Player(int r = kRate) : rate(r) { scene.set_active(true); }
    std::vector<float> run(int frames) {
        std::vector<float> out(size_t(frames) * 2);
        for (int f = 0; f < frames; f += block) {
            const int n = std::min(block, frames - f);
            scene.render(&out[size_t(f) * 2], n, rate, headphones, time, running);
            time += double(n) / rate;
        }
        return out;
    }
};
std::vector<float> side(const std::vector<float>& s, int channel, size_t from = 0, size_t to = SIZE_MAX) {
    std::vector<float> out;
    for (size_t f = from; f < std::min(to, s.size() / 2); ++f) out.push_back(s[f * 2 + size_t(channel)]);
    return out;
}
double rms(const std::vector<float>& s) { double e = 0; for (const float x : s) e += double(x) * x; return std::sqrt(e / double(std::max<size_t>(s.size(), 1))); }
double peak(const std::vector<float>& s) { double p = 0; for (const float x : s) p = std::max(p, double(std::abs(x))); return p; }
double jump(const std::vector<float>& s) { double p = 0; for (size_t i = 1; i < s.size(); ++i) p = std::max(p, double(std::abs(s[i] - s[i - 1]))); return p; }
double amplitude(const std::vector<float>& s, double hz, int rate = kRate) { // of one frequency, Hann window
    double re = 0, im = 0, sum = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * kPi * double(i) / double(s.size()));
        re += w * s[i] * std::cos(2 * kPi * hz * double(i) / rate); im += w * s[i] * std::sin(2 * kPi * hz * double(i) / rate); sum += w;
    }
    return 2 * std::hypot(re, im) / sum;
}
Scene::State lasting(uint64_t id, SamplePtr s, Levels l, int64_t start = 0) { Scene::State st; st[0] = {id, std::move(s), start, l}; return st; }
size_t onset(const std::vector<float>& s, float level) { for (size_t i = 0; i < s.size(); ++i) if (std::abs(s[i]) > level) return i; return SIZE_MAX; }
} // namespace

TEST(Scene, KeepsLevelsAndAddsNoImages) {
    for (const int rate : {44100, 48000, 96000}) for (const double hz : {200., 1000., 5000., 8500.}) {
        Player p(rate);
        p.scene.play(sine(22050, hz, 0.5), {0.5f, 0.25f}, p.time);
        const auto out = p.run(rate / 2);
        const auto l = side(out, 0, size_t(rate / 10), size_t(rate / 10 * 4)), r = side(out, 1, size_t(rate / 10), size_t(rate / 10 * 4));
        EXPECT_NEAR(amplitude(l, hz, rate), 0.25, 0.005) << rate << " " << hz;
        EXPECT_NEAR(amplitude(r, hz, rate), 0.125, 0.003) << rate << " " << hz;
        if (rate / 2 > Sample::kRate - hz) { EXPECT_LT(amplitude(l, Sample::kRate - hz, rate), 0.25 * 0.002) << rate << " " << hz; } // the mirror image
    }
}
TEST(Scene, KeepsDistancesBetweenEventsToTheFrame) {
    Player p;
    const auto tick = make(400, [](int i) { return std::exp(-i / 60.) * std::sin(i * 0.9 + 1.5); });
    p.scene.play(tick, {0.5f, 0.5f}, p.time + 0.0101);          // inside the second block
    p.scene.play(tick, {0.5f, 0.5f}, p.time + 0.0537);
    const auto l = side(p.run(kRate / 5), 0);
    const size_t first = onset(l, 0.1f), second = onset({l.begin() + long(first) + 1200, l.end()}, 0.1f) + first + 1200;
    EXPECT_NEAR(double(first), 0.0101 * kRate + kDelay, 12);          // heard once the half millisecond of fading in has begun
    EXPECT_NEAR(double(second - first), 0.0436 * kRate, 1.01);
}
TEST(Scene, LoopsHaveNoSeam) {
    Player p;
    p.scene.set_state(lasting(1, sine(2205, 1000), {0.5f, 0.5f}));    // 100 whole periods
    const auto l = side(p.run(kRate * 2), 0, 4800);
    // What is left after the tone itself is taken away.
    double re = 0, im = 0;
    for (size_t i = 0; i < l.size(); ++i) { re += l[i] * std::cos(2 * kPi * 1000 * double(i) / kRate); im += l[i] * std::sin(2 * kPi * 1000 * double(i) / kRate); }
    re *= 2 / double(l.size()); im *= 2 / double(l.size());
    std::vector<float> rest;
    for (size_t i = 0; i < l.size(); ++i) rest.push_back(float(l[i] - re * std::cos(2 * kPi * 1000 * double(i) / kRate) - im * std::sin(2 * kPi * 1000 * double(i) / kRate)));
    EXPECT_NEAR(std::hypot(re, im), 0.496, 0.004);
    EXPECT_LT(peak(rest), 0.004);                                    // 8-bit rounding
}
TEST(Scene, StartsStopsAndPausesWithoutClicks) {
    Player p;
    const auto constant = make(22050, [](int) { return 0.9; });      // the worst case: a step at both ends
    p.scene.set_state(lasting(1, constant, {0.5f, 0.5f}));
    auto all = p.run(4800);
    p.scene.set_state({});
    for (const float x : p.run(4800)) all.push_back(x);
    p.scene.play(make(2205, [](int) { return 0.9; }), {0.5f, 0.5f}, p.time);
    for (const float x : p.run(9600)) all.push_back(x);
    p.scene.set_state(lasting(2, constant, {0.5f, 0.5f}));
    for (const float x : p.run(4800)) all.push_back(x);
    p.running = false;
    for (const float x : p.run(4800)) all.push_back(x);
    EXPECT_TRUE(p.scene.silent());
    EXPECT_EQ(all.back(), 0.f);
    p.running = true;
    for (const float x : p.run(4800)) all.push_back(x);
    EXPECT_GT(all.back(), 0.4f);                                     // the loop goes on after the pause
    EXPECT_LT(jump(side(all, 0)), 0.45 / 16);                        // a bare step would be seven times as steep
}
TEST(Scene, PauseStandsStill) {
    Player a, b;
    const auto s = sine(22050, 300, 0.5);
    for (Player* p : {&a, &b}) { p->scene.set_state(lasting(1, s, {0.5f, 0.5f})); p->run(9600); }
    b.running = false; b.run(48000); b.running = true;
    const auto x = side(a.run(9600), 0, 4800), y = side(b.run(9600), 0, 4800);
    // The fade out takes eight milliseconds of the sound with it, and no more.
    size_t best = 0; double least = 1e9;
    for (size_t shift = 0; shift < 960; ++shift) {
        double e = 0;
        for (size_t i = 0; i + 960 < x.size(); ++i) e += std::abs(x[i + shift] - y[i]);
        if (e < least) { least = e; best = shift; }
    }
    EXPECT_LT(least / double(x.size()), 0.002);
    EXPECT_LE(std::abs(std::remainder(double(best), 160.)), 2);      // 160 frames are one period; the pause ends the block it began in
}
TEST(Scene, LimiterHoldsTheCeilingAndIsTransparentBelow) {
    Player loud, soft, reference;
    const auto s = sine(22050, 440);
    for (int i = 0; i < 24; ++i) loud.scene.play(i % 3 ? sine(22050, 300 + i * 40) : s, {1.3f, 1.0f}, loud.time + i * 0.03);
    EXPECT_LE(peak(loud.run(kRate)), Scene::kCeiling + 1e-4);
    soft.scene.play(s, {0.9f, 0.9f}, soft.time);
    reference.scene.play(s, {0.09f, 0.09f}, reference.time);
    const auto a = soft.run(9600), b = reference.run(9600);
    for (size_t i = 0; i < a.size(); ++i) ASSERT_NEAR(a[i], b[i] * 10, 2e-6 * 10);
}
TEST(Scene, ManyEventsDoNotPileUp) {
    Player p;
    const auto s = sine(22050, 440);
    for (int k = 0; k < 40; ++k) {
        for (int i = 0; i < 500; ++i) p.scene.play(i % 2 ? s : sine(4410, 500 + i), {0.3f, 0.3f}, p.time);
        p.run(480);
        EXPECT_LE(p.scene.save().size(), size_t(Scene::kMaxSingles + 4)); // four may be fading out
    }
    p.run(kRate * 2);
    EXPECT_TRUE(p.scene.save().empty());
    EXPECT_EQ(peak(p.run(480)), 0);
    p.scene.play(s, {0.5f, 0.5f}, p.time - 5);                      // an event of a time long gone
    EXPECT_EQ(peak(p.run(4800)), 0);
}
TEST(Scene, RestoreBringsBackWhatSounded) {
    Player p;
    p.scene.play(sine(22050, 500, 0.8), {0.5f, 0.5f}, p.time);
    p.run(4800);
    const auto saved = p.scene.save();
    ASSERT_EQ(saved.size(), 1u);
    EXPECT_NEAR(saved[0].position, 2205, 1);
    p.scene.set_state(lasting(7, sine(22050, 2000), {0.5f, 0.5f}));
    p.run(kRate * 2);
    p.scene.restore(saved);
    const auto l = side(p.run(kRate / 5), 0, 2400);
    EXPECT_NEAR(amplitude(l, 500), 0.4, 0.01);
    EXPECT_LT(amplitude(l, 2000), 0.002);                            // the abandoned loop is gone
}
TEST(Scene, HeadphonesHaveTimeAndLevelDifferences) {
    const auto run = [](float lateral, double hz) {
        Player p;
        p.headphones = true;
        p.scene.play(sine(22050, hz, 0.5), {0.2f, 0.8f, true, 0.5f, lateral}, p.time);
        return p.run(kRate / 2);
    };
    const auto middle = run(0, 1000);
    for (size_t i = 0; i < middle.size(); i += 2) ASSERT_FLOAT_EQ(middle[i], middle[i + 1]);
    const auto low = run(1, 300), high = run(1, 6000);
    const auto part = [](const std::vector<float>& s, int c) { return side(s, c, 4800, 19200); };
    EXPECT_NEAR(rms(part(low, 1)) / rms(part(low, 0)), 1.1, 0.15);   // a head hardly shades low notes
    EXPECT_GT(rms(part(high, 1)) / rms(part(high, 0)), 4);           // but high ones by more than 12 dB
    // The delay of the far ear, from the phase of a low note: a head of 8.75 cm gives 0.66 ms.
    const auto phase = [&](int c) { double re = 0, im = 0; const auto s = part(low, c); for (size_t i = 0; i < s.size(); ++i) { re += s[i] * std::cos(2 * kPi * 300 * double(i) / kRate); im += s[i] * std::sin(2 * kPi * 300 * double(i) / kRate); } return std::atan2(im, re); };
    const double delay = std::remainder(phase(0) - phase(1), 2 * kPi) / (2 * kPi * 300);
    EXPECT_GT(std::abs(delay), 0.0005); EXPECT_LT(std::abs(delay), 0.0011);
}
TEST(Scene, ChangingBetweenSpeakersAndHeadphonesDoesNotClick) {
    Player p;
    p.scene.set_state(lasting(1, sine(22050, 100, 0.8), {0.3f, 0.6f, true, 0.45f, 0.5f}));
    p.run(4800);
    const double steady = jump(side(p.run(9600), 1));
    std::vector<float> all;
    for (int i = 0; i < 6; ++i) { p.headphones = !p.headphones; for (const float x : p.run(1920)) all.push_back(x); }
    EXPECT_LT(jump(side(all, 1)), steady * 1.6);
}

// ---- the output device's side -----------------------------------------------------------------------------
namespace {
struct Program {                                                     // a buffer that a program mixes by itself
    std::vector<uint8_t> ring = std::vector<uint8_t>(8192);
    Voice voice;
    Mixer mixer;
    Program() {
        for (size_t i = 0; i < ring.size(); ++i) ring[i] = uint8_t(128 + 90 * std::sin(double(i / 2) * 0.05 + double(i % 2)));
        voice.data = ring.data(); voice.bytes = uint32_t(ring.size()); voice.format = {22050, 2, 8}; voice.group = Group::Music;
        voice.playing = voice.looping = true;
        mixer.add(&voice);
    }
    std::vector<float> run(int frames, bool plain = false) {
        std::vector<float> out(size_t(frames) * 2);
        for (int f = 0; f < frames; f += 480) plain ? mixer.mix(&out[size_t(f) * 2], 480) : mixer.fill(&out[size_t(f) * 2], 480);
        return out;
    }
};
struct Reset { Reset() { set_output(Output::Original); } ~Reset() { set_output(Output::Original); } };
} // namespace

TEST(Mixer, OriginalIsUntouchedAndTheVoicesKeepTheirPace) {
    const Reset reset;
    connect_scene();
    Program heard, plain;
    EXPECT_EQ(heard.run(9600), plain.run(9600, true));               // bit by bit
    set_output(Output::Clean);
    heard.run(960); plain.run(960, true);
    EXPECT_NEAR(heard.voice.position, plain.voice.position, 1);
    EXPECT_EQ(peak(heard.run(4800)), 0);                             // nobody posted anything
    plain.run(4800, true);
    EXPECT_NEAR(heard.voice.position, plain.voice.position, 1);
    set_output(Output::Original);
    heard.run(960);                                                  // fades back
    heard.voice.position = plain.voice.position = 0;
    EXPECT_EQ(heard.run(4800), plain.run(4800, true));
}
TEST(Mixer, SceneFollowsTheProgramsStop) {
    const Reset reset;
    connect_scene();
    Program p;
    set_output(Output::Clean);
    p.run(960);
    ASSERT_TRUE(scene().active());
    scene().set_state(lasting(1, sine(22050, 440, 0.5), {0.5f, 0.5f}));
    EXPECT_GT(peak(p.run(4800)), 0.2);
    p.voice.playing = false;                                         // as without focus
    p.run(960);
    EXPECT_EQ(peak(p.run(4800)), 0);
    p.voice.playing = true;
    EXPECT_GT(peak(p.run(4800)), 0.2);
    p.mixer.set_volumes(0, 100, 100);
    p.run(480);
    EXPECT_EQ(peak(p.run(4800)), 0);
    p.mixer.set_volumes(100, 100, 100);
    p.mixer.set_paused(true);
    const auto fading = p.run(960);
    EXPECT_LT(jump(side(fading, 0)), 0.05);
    const double at = p.voice.position;
    EXPECT_EQ(peak(p.run(4800)), 0);
    EXPECT_EQ(p.voice.position, at);
    p.mixer.set_paused(false);
    EXPECT_GT(peak(p.run(4800)), 0.2);
}
