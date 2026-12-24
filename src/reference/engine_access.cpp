#include "reference/engine_access.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include "guest/guest.h"
#include "reference/model_map.h"
#include "reference/record_layouts.h"
#include "win32/host.h"
#include "win32/render_state.h"

namespace airxonix::reference {
namespace {
constexpr uint32_t kSoundSlots = 0x44c1e8;      // 64 times: a number that is not used, samples, length, another one
constexpr uint32_t kLoopVoices = 0x44c0e8, kMusicMixerIdle = 0x43cbdc;
constexpr uint32_t kKeyState = 0x44b31c, kKeyQueue = 0x44b288, kKeyQueueRead = 0x44b268, kKeyQueueWrite = 0x44b2d4,
                   kCharacterQueue = 0x44b2ac, kCharacterQueueRead = 0x44b26c, kCharacterQueueWrite = 0x44b2cc, kCharacterInputEnabled = 0x44b43c;

struct SoundSlot { uint32_t reserved, samples, length, unused; };
struct LoopVoice { uint32_t samples, end, position, unused; engine::Vector at; float loudness; };
static_assert(sizeof(LoopVoice) == 32);

// The queues of keys: addresses of the next one to read and of the first free place, in a ring of eight.
struct QueuePlace { uint32_t queue, read, write; };
constexpr QueuePlace kPressed{kKeyQueue, kKeyQueueRead, kKeyQueueWrite}, kTyped{kCharacterQueue, kCharacterQueueRead, kCharacterQueueWrite};
// The panel's digits and pictures, and the glyphs of the text screen, are lists with a count of their own.
constexpr uint32_t kCounterDigits = 0x53bd60, kCounterVertices = 0x53bdd8, kPanelPictureVertexCount = 0x53d260, kPanelPictureVertices = 0x53d528;
constexpr uint32_t kGlyphs = 0x517410;
// The table is as long as the largest set of the edition.
size_t glyph_count(const game::Game& g) { return g.data && g.data->characters.own_page ? size_t(g.data->characters.columns * g.data->characters.rows) : 160; }
constexpr uint32_t kCurrentPage = 0x43c07c, kGlintMesh = 0x4404c8;

template <class Queue> Queue read_queue(const QueuePlace& p) {
    Queue q;
    const uint32_t begin = guest_address(p.queue);
    if (!original<uint32_t>(p.read)) return q;          // before the window exists
    q.items = original<std::array<uint32_t, 8>>(p.queue);
    q.read = (original<uint32_t>(p.read) - begin) / 4;
    q.write = (original<uint32_t>(p.write) - begin) / 4;
    return q;
}
template <class Queue> std::string waiting(const Queue& q) {
    std::string s = "[";
    for (uint32_t i = q.read; i != q.write; i = (i + 1) % 8) s += std::format("{:#x} ", q.items[i]);
    return s + "]";
}
std::vector<axy::gfx::TlVertex> vertices_at(uint32_t place, uint32_t count) {
    const auto* v = &original<axy::gfx::TlVertex>(place);
    return {v, v + count};
}
bool same_bits(const auto& a, const auto& b) { return a.size() == b.size() && (a.empty() || !std::memcmp(a.data(), b.data(), a.size() * sizeof a[0])); }
} // namespace

// Members that look like the original's variables. Owners of the engine's classes add a line for each one they add.
std::span<const Field> EngineAccess::fields() {
    static constexpr Field kFields[] = {
        FIELD(clock.times_, 0x43c0b8), FIELD(clock.last_picture_, 0x44b1a8),

        FIELD(canvas.colour_, 0x535c7c),
        FIELD(canvas.saved_colour_[0], 0x537cc4), FIELD(canvas.saved_colour_[1], 0x537cc0), FIELD(canvas.saved_colour_[2], 0x537cbc),
        FIELD(canvas.light_.direction, 0x537d48), FIELD(canvas.light_.ambient, 0x537d58),
        FIELD(canvas.projection_scale_, 0x535c70), FIELD(canvas.half_width_, 0x535c9c), FIELD(canvas.half_height_, 0x535ca0), FIELD(canvas.clip_slopes_, 0x535c28),
        FIELD(canvas.camera_position_, 0x535c5c), FIELD(canvas.view_, 0x535c38),
        FIELD(canvas.particle_u_left_, 0x43d124), FIELD(canvas.particle_u_right_, 0x43d128), FIELD(canvas.particle_v_top_, 0x43d12c), FIELD(canvas.particle_v_bottom_, 0x43d130),
        FIELD(canvas.particle_size_, 0x43d11c), FIELD(canvas.particle_colour_, 0x43d13c), FIELD(canvas.particle_limit_x_, 0x43d144), FIELD(canvas.particle_limit_y_, 0x43d148),
        FIELD(canvas.glint_directions_, 0x440470),
        FIELD(canvas.glint_camera_.x, 0x446608), FIELD(canvas.glint_camera_.y, 0x44660c), FIELD(canvas.glint_camera_.z, 0x440410),

        FIELD(panel.digit_edges_u_, 0x53bd6c), FIELD(panel.digit_top_v_, 0x53cf58), FIELD(panel.digit_bottom_v_, 0x53cf5c),
        FIELD(panel.digit_advance_, 0x53bd64), FIELD(panel.digit_height_, 0x53bd68),

        FIELD(sound.listener_.position, 0x44c0d4), FIELD(sound.listener_.left_ear, 0x44c0b0), FIELD(sound.listener_.right_ear, 0x44c0bc),
        FIELD(sound.listener_.left_ear_ahead, 0x44c098), FIELD(sound.listener_.right_ear_ahead, 0x44c0a4),
        FIELD(sound.listener_.unit_distance, 0x44c0c8), FIELD(sound.listener_.back_loudness, 0x44c0cc), FIELD(sound.listener_.scale, 0x44c0d0),
        FIELD(sound.music_.pending, 0x43cc44), FIELD(sound.music_.pending_rate, 0x46a604), FIELD(sound.music_.playing, 0x516a60),
        FIELD(sound.music_.fade_level, 0x516a6c), FIELD(sound.music_.fade_per_ms, 0x516a70),
        FIELD(sound.music_.left, 0x43cc3c), FIELD(sound.music_.right, 0x43cc40),
        FIELD(sound.music_.volumes.left, 0x46a5f4), FIELD(sound.music_.volumes.right, 0x44bf6c),
    };
    return kFields;
}

void EngineAccess::load(game::Game& g) {
    g.clock.now_ = original_clock();

    g.keys.down_ = original<std::array<uint8_t, 288>>(kKeyState);
    g.keys.characters_on_ = original<uint32_t>(kCharacterInputEnabled) != 0;
    g.keys.keys_ = read_queue<engine::Keys::Queue>(kPressed);
    g.keys.characters_ = read_queue<engine::Keys::Queue>(kTyped);

    g.canvas.state_ = axy::win32::render_state();
    g.canvas.state_.texture = uint8_t(original<uint32_t>(kCurrentPage));
    if (is_built(kGlintMesh)) load_mesh(g.canvas.glint_, guest_address(kGlintMesh));
    std::memcpy(g.text.glyphs_.data(), &original<uint8_t>(kGlyphs), glyph_count(g) * sizeof g.text.glyphs_[0]);
    g.panel.counter_vertices_ = vertices_at(kCounterVertices, original<uint32_t>(kCounterDigits) * 4);
    g.panel.picture_vertices_ = vertices_at(kPanelPictureVertices, original<uint32_t>(kPanelPictureVertexCount));

    for (size_t i = 0; i < g.sound.loops_.size(); ++i) {
        const auto& voice = original<LoopVoice>(kLoopVoices + uint32_t(i * sizeof(LoopVoice)));
        g.sound.loops_[i] = {.sound = voice.samples ? original_sound_number(voice.samples) : -1, .position = voice.at, .loudness = voice.loudness};
    }
    g.sound.bank_ = original_sound_bank();
    g.sound.music_.silent_ms = original<uint32_t>(kMusicMixerIdle) ? 40 : 0;
}

void EngineAccess::differences(const game::Game& g, Differences& out) {
    const auto number = [&](std::string name, int64_t ours, int64_t theirs) { if (ours != theirs) out.push_back({std::move(name), std::to_string(ours), std::to_string(theirs)}); };

    const auto& down = original<std::array<uint8_t, 288>>(kKeyState);
    for (size_t k = 0; k < down.size(); ++k) if ((g.keys.down_[k] != 0) != (down[k] != 0)) number(std::format("keys.down_[{:#x}]", k), g.keys.down_[k], down[k]);
    number("keys.characters_on_", g.keys.characters_on_, original<uint32_t>(kCharacterInputEnabled) != 0);
    const auto text = [&](const char* name, std::string ours, std::string theirs) { if (ours != theirs) out.push_back({name, std::move(ours), std::move(theirs)}); };
    text("keys.keys_", waiting(g.keys.keys_), waiting(read_queue<engine::Keys::Queue>(kPressed)));
    text("keys.characters_", waiting(g.keys.characters_), waiting(read_queue<engine::Keys::Queue>(kTyped)));

    number("canvas.state_.texture", g.canvas.state_.texture, uint8_t(original<uint32_t>(kCurrentPage)));
    const axy::gfx::State state = axy::win32::render_state();
    number("canvas.state_.z_func", g.canvas.state_.z_func, state.z_func);
    number("canvas.state_.blend", g.canvas.state_.blend, state.blend);
    if (is_built(kGlintMesh)) compare_mesh("canvas.glint_", g.canvas.glint_, guest_address(kGlintMesh), out, false);
    if (std::memcmp(g.text.glyphs_.data(), &original<uint8_t>(kGlyphs), glyph_count(g) * sizeof g.text.glyphs_[0])) out.push_back({"text.glyphs_", "differ", ""});
    number("panel.counter_vertices_.size()", int64_t(g.panel.counter_vertices_.size()), original<uint32_t>(kCounterDigits) * 4);
    if (!same_bits(g.panel.counter_vertices_, vertices_at(kCounterVertices, original<uint32_t>(kCounterDigits) * 4))) out.push_back({"panel.counter_vertices_", "differ", ""});
    if (!same_bits(g.panel.picture_vertices_, vertices_at(kPanelPictureVertices, original<uint32_t>(kPanelPictureVertexCount)))) out.push_back({"panel.picture_vertices_", "differ", ""});

    for (size_t i = 0; i < g.sound.loops_.size(); ++i) {
        const auto& ours = g.sound.loops_[i];
        const auto& voice = original<LoopVoice>(kLoopVoices + uint32_t(i * sizeof(LoopVoice)));
        const int sound = voice.samples ? original_sound_number(voice.samples) : -1, our_sound = same_sound(ours.sound);
        number(std::format("sound.loops_[{}].sound", i), our_sound, sound);
        if (our_sound != sound || sound < 0) continue;
        const auto real = [&](const char* name, float a, float b) {
            if (std::bit_cast<uint32_t>(a) != std::bit_cast<uint32_t>(b)) out.push_back({std::format("sound.loops_[{}].{}", i, name), show(Kind::Number, &a), show(Kind::Number, &b)});
        };
        real("position.x", ours.position.x, voice.at.x); real("position.y", ours.position.y, voice.at.y); real("position.z", ours.position.z, voice.at.z);
        real("loudness", ours.loudness, voice.loudness);
    }
}

void EngineAccess::begin_capture(engine::Canvas& canvas) {
    canvas.frame_ = std::make_shared<axy::gfx::Frame>();
    canvas.open_world_ = -1;
    canvas.drawn_ids_.clear();
}
std::shared_ptr<axy::gfx::Frame> EngineAccess::end_capture(engine::Canvas& canvas) { return std::exchange(canvas.frame_, nullptr); }

namespace {
constexpr int kFreeQuestions = 1000;                    // the runtime moves the clock after 4096 in a row
int g_clock_questions = 0;
uint32_t g_clock = 0;
} // namespace
uint32_t original_clock() { return g_clock_questions++ < kFreeQuestions ? g_clock = axy::win32::now_ms() : g_clock; }
void original_clock_new_picture() { g_clock_questions = 0; }

int original_sound_number(uint32_t samples) {
    for (int i = 0; i < 64; ++i) if (original<SoundSlot>(kSoundSlots + uint32_t(i) * 16).samples == samples) return i;
    return -1;
}
int same_sound(int number) { return number < 0 || number >= 64 ? number : original_sound_number(original<SoundSlot>(kSoundSlots + uint32_t(number) * 16).samples); }
std::shared_ptr<const engine::SoundBank> original_sound_bank() {
    constexpr uint32_t kLastSound = 0x34;
    static std::shared_ptr<const engine::SoundBank> bank;
    if (bank || !original<SoundSlot>(kSoundSlots + kLastSound * 16).samples) return bank;   // register_sounds has not run yet
    auto b = std::make_shared<engine::SoundBank>();
    for (uint32_t i = 0; i < 64; ++i)
        if (const auto& s = original<SoundSlot>(kSoundSlots + i * 16); s.samples)
            b->sounds[i] = std::make_shared<const std::vector<uint8_t>>(axy::guest::ptr<uint8_t>(s.samples), axy::guest::ptr<uint8_t>(s.samples) + s.length);
    return bank = b;
}
} // namespace airxonix::reference
