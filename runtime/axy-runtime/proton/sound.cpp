#include "proton/sound.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>
#include "core/log.h"
#include "guest/snapshot.h"

namespace axy::proton {
namespace {
using namespace guest;
using audio::Levels;
using audio::Sample;
using audio::SamplePtr;
using audio::Scene;

// The engine multiplies samples with a level of 0 … 95 and divides by 64: 64 is full scale.
constexpr float kFullLevel = 64, kPlainLevel = 63, kHighestLevel = 85;
constexpr int kMusicSlot = Scene::kLasting - 1;

struct SampleEntry { addr data; uint32_t length; };
struct LoopVoice { addr begin, end, next, unused; float x, y, z, volume; };
static_assert(sizeof(LoopVoice) == 32);

SoundMap g_map;
struct Originals { addr play, play_placed, loop, stop_loop, music_step; } g_original{};

// Which of the lasting sounds is which. A voice that ends and one that begins look alike in the guest's table.
struct Track { uint64_t id = 0; addr last_next = 0; bool wrapped = false, playing = false; };
struct Tracks { std::array<Track, Scene::kLasting> all; };
Tracks g_tracks;
uint64_t g_next_id = 1;                                 // never goes back, not even with a snapshot
std::map<std::pair<addr, uint32_t>, SamplePtr> g_samples; // the bank stays mapped while the program runs
SamplePtr g_music;
uint64_t g_music_id = 0;

float number(addr a) { return ref<float>(a); }

SamplePtr sample_at(addr data, uint32_t length) {
    if (!data || !length || length > 1u << 26) return nullptr;
    SamplePtr& s = g_samples[{data, length}];
    if (!s) s = Sample::from_unsigned8({ptr<uint8_t>(data), length});
    return s;
}
SamplePtr sample_of(uint32_t sound) {
    const auto& e = ref<SampleEntry>(g_map.samples + sound * g_map.sample_stride);
    return sample_at(e.data, e.length);
}

// The engine's own law, without its rounding to whole levels: 1 / distance, times bias + cosine for each ear.
Levels place(float x, float y, float z, float volume) {
    const float *at = ptr<float>(g_map.listener), *l = ptr<float>(g_map.left_ear), *r = ptr<float>(g_map.right_ear);
    const float bias = number(g_map.ear_bias);
    x -= at[0]; y -= at[1]; z -= at[2];
    const float distance = std::sqrt(x * x + y * y + z * z);
    Levels out;
    const auto level = [&](float cosine) {
        if (!(volume > 0)) return 0.f;
        const float v = number(g_map.near_distance) * volume * number(g_map.level_scale) * (bias + cosine) / distance;
        return (v < kHighestLevel ? std::max(v, 0.f) : kHighestLevel) / kFullLevel; // also for a distance of 0
    };
    if (distance > 0) { x /= distance; y /= distance; z /= distance; }
    out.left = level(x * l[0] + y * l[1] + z * l[2]);
    out.right = level(x * r[0] + y * r[1] + z * r[2]);
    out.centre = level(0);
    const float across[3]{r[0] - l[0], r[1] - l[1], r[2] - l[2]};
    const float width = std::sqrt(across[0] * across[0] + across[1] * across[1] + across[2] * across[2]);
    if (width > 0) out.side = std::clamp((x * across[0] + y * across[1] + z * across[2]) / width, -1.f, 1.f);
    out.placed = true;
    return out;
}

// Where a lasting sound is heard now. The engine reads ahead of that by a fixed distance.
int64_t heard(Track& t, addr begin, addr end, addr next) {
    if (next < t.last_next) t.wrapped = true;
    t.last_next = next;
    const int64_t length = int64_t(end) - begin, ahead = ref<int32_t>(g_map.mix_ahead) / 8;
    int64_t at = int64_t(next) - begin - ahead;
    if (at < 0) at = t.wrapped ? (at % length + length) % length : 0;
    return at;
}

void publish() {
    Scene& scene = audio::scene();
    const bool listening = scene.active();
    Scene::State state;
    for (uint32_t i = 0; i < std::min(g_map.loop_count, uint32_t(kMusicSlot)); ++i) {
        const auto& v = ref<LoopVoice>(g_map.loops + i * uint32_t(sizeof(LoopVoice)));
        Track& t = g_tracks.all[i];
        if (!v.begin || v.end <= v.begin) { t = {}; continue; }
        if (!t.id) t.id = g_next_id++;
        const int64_t start = heard(t, v.begin, v.end, v.next);
        if (listening) state[i] = {t.id, sample_at(v.begin, v.end - v.begin), start, place(v.x, v.y, v.z, number(g_map.effects_volume) * v.volume)};
    }
    Track& t = g_tracks.all[kMusicSlot];
    const addr begin = ref<addr>(g_map.music_begin), end = ref<addr>(g_map.music_end);
    if (!ref<uint32_t>(g_map.music_playing) || !begin || end <= begin) t = {}; // two tracks always have a picture without music between them
    else {
        if (!t.id) t.id = g_next_id++;
        const int64_t start = heard(t, begin, end, ref<addr>(g_map.music_next));
        if (listening) {
            if (g_music_id != t.id) { g_music = Sample::from_unsigned8({ptr<uint8_t>(begin), end - begin}); g_music_id = t.id; }
            const float volume = number(g_map.music_volume) * number(g_map.music_fade) * kPlainLevel / kFullLevel;
            state[kMusicSlot] = {t.id, g_music, start, {std::max(0.f, volume * number(g_map.music_left)), std::max(0.f, volume * number(g_map.music_right))}};
        }
    }
    if (listening) scene.set_state(std::move(state));
}

bool sounding() { return ref<uint32_t>(g_map.enabled) != 0; }

void on_play(Call& c) {
    if (sounding() && audio::scene().active()) {
        const float level = number(g_map.effects_volume) * kPlainLevel / kFullLevel;
        audio::scene().play(sample_of(c.args[0]), {level, level});
    }
    c.r.eax = call(g_original.play, {c.args[0]});
}
void on_play_placed(Call& c) {
    float a[4];
    std::memcpy(a, c.args + 1, sizeof a);
    if (sounding() && audio::scene().active())
        audio::scene().play(sample_of(c.args[0]), place(a[0], a[1], a[2], number(g_map.effects_volume) * a[3]));
    c.r.eax = call(g_original.play_placed, {c.args[0], c.args[1], c.args[2], c.args[3], c.args[4]});
}
void on_loop(Call& c) {
    c.r.eax = call(g_original.loop, {c.args[0], c.args[1], c.args[2], c.args[3], c.args[4]});
    if (!sounding()) return;
    if (const uint32_t voice = c.r.eax; voice >= 1 && voice <= g_map.loop_count && voice <= uint32_t(kMusicSlot)) g_tracks.all[voice - 1] = {};
    publish();
}
void on_stop_loop(Call& c) {
    c.r.eax = call(g_original.stop_loop, {c.args[0]});
    if (sounding()) publish();
}
void on_music_step(Call& c) {
    c.r.eax = call(g_original.music_step, {c.args[0]});
    if (sounding()) publish();
}
} // namespace

void install_sound(const SoundMap& map) {
    g_map = map;
    struct Entry { Function SoundMap::* function; const char* name; Handler handler; addr Originals::* original; };
    for (const Entry& e : {Entry{&SoundMap::play, "SndPlay", on_play, &Originals::play},
                           Entry{&SoundMap::play_placed, "Play3DSound", on_play_placed, &Originals::play_placed},
                           Entry{&SoundMap::loop, "Loop3DSound", on_loop, &Originals::loop},
                           Entry{&SoundMap::stop_loop, "Stop3DSound", on_stop_loop, &Originals::stop_loop},
                           Entry{&SoundMap::music_step, "music_step", on_music_step, &Originals::music_step}}) {
        const Function f = map.*e.function;
        if (f.prologue < 5) { log::error(log::Cat::Audio, "{} is not hooked: only the original sound is available", e.name); return; }
        g_original.*e.original = hook(f, e.name, e.handler, 0, f.prologue);
    }
    struct Saved { std::vector<Scene::Single> singles; };
    add_snapshot_state([] { return std::any(Saved{audio::scene().save()}); }, [](const std::any& v) {
        audio::scene().restore(std::any_cast<const Saved&>(v).singles);
        // Everything that lasts begins again where the restored tables say, as soon as the guest goes on.
        for (Track& t : g_tracks.all) t = {.wrapped = true};
    });
    audio::connect_scene();
}
void set_sound_output(audio::Output o) { audio::set_output(o); }
} // namespace axy::proton
