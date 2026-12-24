// Sound and the extracted data. The calls of the sound board are compared one by one; AxySoft's mixer, the extraction and what
// Clean gets are compared once, when the original has loaded everything.
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <format>
#include <random>
#include <thread>
#include <utility>
#include "app/sound_output.h"
#include "guest/guest.h"
#include "reference/engine_access.h"
#include "reference/shadows.h"

namespace airxonix::reference {
namespace {
namespace guest = axy::guest;
using axy::audio::Scene;
using engine::SoundBoard;
using engine::Vector;

// Functions of the original.
constexpr uint32_t kMixOneShot = 0x40a2a0, kMixStreamsAndMusic = 0x40a540, kClearMixedBlock = 0x40a6c0, kClampToOutput = 0x40a730;
constexpr uint32_t kPlayPlain = 0x40ab00, kPlayPlaced = 0x40ab40, kStartLoop = 0x40aba0, kMoveLoop = 0x40ac20, kStopLoop = 0x40ac50;
constexpr uint32_t kSetListener = 0x40a080, kTurnListener = 0x40a100, kMoveListener = 0x40a270, kPositionToVolumes = 0x40a460;
constexpr uint32_t kStartMusic = 0x40aef0, kStopMusic = 0x40af10, kSetMusicBalance = 0x40af30, kEndPicture = 0x40ad80;
constexpr uint32_t kPrintText = 0x40bb30;
// Its variables.
constexpr uint32_t kLeftVolume = 0x44c090, kRightVolume = 0x46a5fc, kMixerIdle = 0x43cbdc;
constexpr uint32_t kSoundSlots = 0x44c1e8, kPictureIndex = 0x44b450, kPictureCount = 0x44bf64, kLevelTable = 0x5b0010;
constexpr uint32_t kRing = 0x46a60c, kReadPosition = 0x516a5c, kOutputPosition = 0x44bf68, kPauseRequest = 0x516a64, kPaused = 0x516a68;
constexpr uint32_t kLoopVoices = 0x44c0e8, kMusicPlaying = 0x516a60, kMusicStart = 0x44bf74, kMusicPosition = 0x44bf80, kMusicEnd = 0x44bf88;
constexpr uint32_t kMusicLeftStep = 0x46a5f4, kMusicRightStep = 0x44bf6c, kFadeLevel = 0x516a6c, kFadePerMs = 0x516a70, kPendingTrack = 0x43cc44;
constexpr uint32_t kEffectsVolume = 0x43cbc8, kMusicVolume = 0x43cbcc, kMusicLeft = 0x43cc3c, kMusicRight = 0x43cc40;
constexpr uint32_t kRingBytes = 0xac440, kBytesPerFrame = 8, kMixerTurnMs = 40;

struct SoundSlot { uint32_t reserved, samples, length, unused; };
struct PictureEntry { uint32_t tag, pixels; int width, height; };
struct LoopVoice { uint32_t samples, end, position, unused; float x, y, z, loudness; };

uint32_t bits(float f) { return std::bit_cast<uint32_t>(f); }
void call(uint32_t function, std::initializer_list<uint32_t> arguments) { guest::call(guest_address(function), arguments); }

// Every file of music exists and is one sample long: only the beginning of a piece is compared here.
struct AnyMusic final : engine::MusicSource {
    engine::Samples load(int) override { return std::make_shared<const std::vector<uint8_t>>(1, uint8_t(0x80)); }
};

// ---- the data ------------------------------------------------------------------------------------------
void compare_pictures(Call& c) {
    const auto count = original<uint32_t>(kPictureCount);
    c.equal("pictures", uint32_t(c.game.data->pictures.size()), count);
    for (uint32_t i = 0; i < count; ++i) {
        const auto& theirs = original<PictureEntry>(kPictureIndex + i * uint32_t(sizeof(PictureEntry)));
        const auto ours = c.game.data->picture(theirs.tag);
        const std::string name = std::format("picture {:08x}", theirs.tag);
        c.equal(name + " width", ours.width, theirs.width);
        c.equal(name + " height", ours.height, theirs.height);
        if (ours.width == theirs.width && ours.height == theirs.height)
            c.equal(name + " pixels", std::memcmp(ours.pixels.data(), guest::ptr<uint8_t>(theirs.pixels), ours.pixels.size_bytes()), 0);
    }
}
void compare_recordings(Call& c) {
    for (size_t i = 0; i < 64; ++i) {
        const auto& theirs = original<SoundSlot>(kSoundSlots + uint32_t(i * sizeof(SoundSlot)));
        const auto& ours = c.game.data->sounds->sounds[i];
        c.equal(std::format("sound {} length", i), ours ? uint32_t(ours->size()) : 0u, theirs.samples ? theirs.length : 0u);
        if (ours && theirs.samples && ours->size() == theirs.length)
            c.equal(std::format("sound {} samples", i), std::memcmp(ours->data(), guest::ptr<uint8_t>(theirs.samples), ours->size()), 0);
    }
}
// Every text the original prints from its own data must be among the extracted ones, at the same place in the same colour.
bool is_known(const data::Texts& texts, const data::TextLine& printed) {
    const auto same = [&](const data::TextLine& line) {
        return line.text == printed.text && line.column == printed.column && (!line.row || line.row == printed.row) && (!line.colour || line.colour == printed.colour);
    };
    const auto among = [&](const auto& lines) { return std::ranges::any_of(lines, same); };
    const auto& g = texts.game_choice;
    const auto& h = texts.controls;
    return among(std::initializer_list<data::TextLine>{g.title, g.levels, g.load_game, texts.load.title, texts.load.prompt, texts.save.title, texts.save.prompt,
                                                      texts.empty_slot, texts.slot_level, texts.leave_slots, texts.high_scores.title, texts.high_scores.enter_name, h.cancel,
                                                      texts.objects_prompt, texts.rules_prompt.value_or(data::TextLine{})}) ||
           among(texts.rules) || among(texts.objects) || among(h.page) || among(h.choose_prompt) || among(h.confirm_prompt) || among(h.actions);
}
void compare_printed_text(Call& c, const Shadows::Original& original_function) {
    const uint32_t reference = reference_address(c.word(0));
    const bool is_constant = c.word(0) >= 0x43c000 && c.word(0) < 0x440000;     // not a number, a name or a key
    const data::TextLine printed{{guest::ptr<char>(c.word(0)), size_t(c.word(1))}, c.integer(3), c.integer(4), c.word(2) & 0xffffff};
    if (is_constant && printed.text.find_first_not_of(" .-_") != std::string::npos && !is_known(c.game.data->texts, printed))
        c.report("text", "missing", std::format("\"{}\" at {:#x} column {} row {} colour {:06x}", printed.text, reference, printed.column, printed.row, printed.colour));
    original_function();
}

// ---- the mixers ----------------------------------------------------------------------------------------
// Keeps the original's sound thread away from the ring, and puts everything back as it was.
class QuietMixer {
public:
    QuietMixer() : ring_(kRingBytes / 4), voices_(original<Voices>(kLoopVoices)) {
        original<uint32_t>(kPauseRequest) = 1;
        for (int i = 0; i < 200 && !original<uint32_t>(kPaused); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::memcpy(ring_.data(), &original<int32_t>(kRing), kRingBytes);
        for (size_t i = 0; i < std::size(kSaved); ++i) saved_[i] = original<uint32_t>(kSaved[i]);
    }
    ~QuietMixer() {
        std::memcpy(&original<int32_t>(kRing), ring_.data(), kRingBytes);
        for (size_t i = 0; i < std::size(kSaved); ++i) original<uint32_t>(kSaved[i]) = saved_[i];
        original<Voices>(kLoopVoices) = voices_;
        original<uint32_t>(kPauseRequest) = 0;
    }
private:
    using Voices = std::array<LoopVoice, SoundBoard::kLoops>;
    static constexpr uint32_t kSaved[]{kReadPosition, kOutputPosition, kMusicPlaying, kMusicStart, kMusicPosition, kMusicEnd, kMusicLeftStep, kMusicRightStep, kMixerIdle,
                                       kFadeLevel, kFadePerMs, kPendingTrack, kEffectsVolume, kMusicVolume, kMusicLeft, kMusicRight,
                                       0x44c0b0, 0x44c0b4, 0x44c0b8, 0x44c0bc, 0x44c0c0, 0x44c0c4, 0x44c0c8, 0x44c0cc, 0x44c0d0, 0x44c0d4, 0x44c0d8, 0x44c0dc,
                                       0x44c098, 0x44c09c, 0x44c0a0, 0x44c0a4, 0x44c0a8, 0x44c0ac};
    std::vector<int32_t> ring_;
    Voices voices_;
    std::array<uint32_t, std::size(kSaved)> saved_;
};

struct Chance {
    std::mt19937 random{7};
    int below(int n) { return int(random() % uint32_t(n)); }
    float number(float low, float high) { return low + (high - low) * float(random() >> 8) / float(1 << 24); }
    Vector point(float reach) { return {number(-reach, reach), number(-reach, reach), number(-reach, reach)}; }
};
void set_ears(SoundBoard& board, Chance& chance) {
    const float front = chance.number(0, 6), back = chance.number(1, 3), unit = chance.number(0.05f, 0.2f);
    const int yaw = chance.below(4096) - 2048, pitch = chance.below(4096) - 2048, roll = chance.below(4096) - 2048;
    const Vector at = chance.point(0.2f);
    board.set_listener(front, back, unit);
    board.turn_listener(yaw, pitch, roll);
    board.move_listener(at);
    call(kSetListener, {bits(front), bits(back), bits(unit)});
    call(kTurnListener, {uint32_t(yaw), uint32_t(pitch), uint32_t(roll)});
    call(kMoveListener, {bits(at.x), bits(at.y), bits(at.z)});
}

// The same single sounds, loops and music, given to both mixers in the same order; what the device would get must be equal.
void compare_mixers(Call& c, SoundBoard board) {
    constexpr int kTurns = 4000, kLongestTurn = 1500, kCopied = 1500;
    const QuietMixer quiet;
    Chance chance;
    OriginalMixer mixer;
    std::array<OriginalMixer::Stream, SoundBoard::kHeardLoops + 1> streams;
    std::fill_n(&original<int32_t>(kRing), kRingBytes / 4, 0x80);
    original<uint32_t>(kReadPosition) = original<uint32_t>(kMusicPlaying) = 0;
    original<std::array<LoopVoice, SoundBoard::kLoops>>(kLoopVoices) = {};
    const guest::addr output = guest::alloc(kCopied * 2);
    std::vector<uint8_t> ours(kCopied * 2);
    int64_t bytes = 0, different = 0, beyond_table = 0;
    const auto slot = [](int sound) -> const SoundSlot& { return original<SoundSlot>(kSoundSlots + uint32_t(sound) * uint32_t(sizeof(SoundSlot))); };
    // A stream shorter than one turn makes the original read on behind its end; no loop of the game is that short.
    const auto long_sound = [&] { for (;;) if (const int sound = chance.below(53); slot(sound).length > uint32_t(kLongestTurn)) return sound; };
    set_ears(board, chance);
    for (int turn = 0; turn < kTurns; ++turn) {
        if (chance.below(10) == 0) {
            const int sound = chance.below(53);
            const engine::Volumes volumes{chance.below(86), chance.below(86)};
            mixer.add(*board.samples_of(sound), volumes);
            call(kMixOneShot, {slot(sound).samples, slot(sound).length, uint32_t(volumes.left), uint32_t(volumes.right)});
        }
        if (chance.below(50) == 0) set_ears(board, chance);
        const size_t i = size_t(chance.below(SoundBoard::kHeardLoops));     // one of the loops begins, moves or ends
        auto& voice = original<LoopVoice>(kLoopVoices + uint32_t(i * sizeof(LoopVoice)));
        if (chance.below(20) == 0) {
            const int sound = long_sound();
            streams[i] = {board.samples_of(sound), 0, {}};
            voice.position = voice.samples = slot(sound).samples;
            voice.end = voice.samples + slot(sound).length;
        } else if (chance.below(20) == 0) {
            streams[i] = {};
            voice.samples = 0;
        }
        const Vector at = chance.point(0.5f);
        voice.x = at.x; voice.y = at.y; voice.z = at.z; voice.loudness = chance.number(0, 0.5f);
        for (size_t k = 0; k < SoundBoard::kHeardLoops; ++k) {
            const auto& v = original<LoopVoice>(kLoopVoices + uint32_t(k * sizeof(LoopVoice)));
            streams[k].volumes = board.volumes_at({v.x, v.y, v.z}, board.effects_volume * v.loudness);
        }
        if (chance.below(200) == 0) {                                       // a "piece of music" from the bank
            const int sound = long_sound();
            const engine::Volumes volumes{chance.below(64), chance.below(64)};
            streams.back() = {board.samples_of(sound), 0, volumes};
            original<uint32_t>(kMusicPlaying) = 1;
            original<uint32_t>(kMusicStart) = original<uint32_t>(kMusicPosition) = slot(sound).samples;
            original<uint32_t>(kMusicEnd) = slot(sound).samples + slot(sound).length;
            original<int>(kMusicLeftStep) = volumes.left;
            original<int>(kMusicRightStep) = volumes.right;
        }
        const int frames = 5 + chance.below(kLongestTurn - 4);              // the lead is shorter than the longest turn
        mixer.turn(streams, frames);
        call(kMixStreamsAndMusic, {uint32_t(frames)});
        call(kClearMixedBlock, {uint32_t(frames) * kBytesPerFrame});
        original<uint32_t>(kOutputPosition) = original<uint32_t>(kReadPosition);
        mixer.copy(ours.data(), kCopied);
        call(kClampToOutput, {output, kCopied * 2});
        const uint8_t* theirs = guest::ptr<uint8_t>(output);
        for (uint32_t k = 0; k < kCopied * 2; ++k) {
            ++bytes;
            const int sum = original<int32_t>(kRing + (original<uint32_t>(kReadPosition) + k * 4) % kRingBytes);
            if (sum < -5 * 256 || sum >= 6 * 256) { ++beyond_table; continue; } // see OriginalMixer::copy
            different += ours[k] != theirs[k];
        }
    }
    guest::free(output);
    c.equal("bytes of the mixers that differ", different, int64_t(0));
    std::printf("mixers: %lld bytes compared, %lld of them left out (louder than the original's table)\n", static_cast<long long>(bytes), static_cast<long long>(beyond_table));
}

// What Clean and Headphones get from the native game, and what the hooks on the original give them.
void compare_scenes(Call& c, SoundBoard board) {
    const QuietMixer quiet;
    Chance chance;
    Scene& theirs = axy::audio::scene();
    Scene ours;
    const bool was_active = theirs.active();
    theirs.set_active(true);
    ours.set_active(true);
    SceneSound output(ours);
    const auto same = [&](const std::string& what, const axy::audio::Levels& a, const axy::audio::Levels& b) {
        c.equal(what + " left", a.left, b.left); c.equal(what + " right", a.right, b.right); c.equal(what + " placed", a.placed, b.placed);
        c.equal(what + " centre", a.centre, b.centre); c.equal(what + " side", a.side, b.side);
    };
    const auto single = [&](const engine::SingleSound& s) {
        output.play(s, board);
        const auto a = ours.save(), b = theirs.save();
        c.equal("singles posted", a.size(), b.size());
        if (!a.empty() && !b.empty()) { same("single", a.back().levels, b.back().levels); c.equal("single length", a.back().sample->length(), b.back().sample->length()); }
        ours.restore({});
        theirs.restore({});
    };
    original<std::array<LoopVoice, SoundBoard::kLoops>>(kLoopVoices) = {};
    for (int voice = 1; voice <= SoundBoard::kLoops; ++voice) board.stop_loop(voice);
    board.connect(c.game.data->sounds, std::make_shared<AnyMusic>(), nullptr);
    board.start_music(1, 0.0025f);
    board.end_picture(0);
    original<uint32_t>(kMusicPlaying) = 1;                                  // the first recording stands for the piece
    original<uint32_t>(kMusicStart) = original<uint32_t>(kMusicPosition) = original<SoundSlot>(kSoundSlots).samples;
    original<uint32_t>(kMusicEnd) = original<uint32_t>(kMusicStart) + original<SoundSlot>(kSoundSlots).length;
    original<uint32_t>(kPendingTrack) = uint32_t(-1);
    original<float>(kFadePerMs) = 0;
    for (int round = 0; round < 300; ++round) {
        set_ears(board, chance);
        original<float>(kEffectsVolume) = board.effects_volume = chance.number(0, 1);
        original<float>(kMusicVolume) = board.music_volume = chance.number(0, 1);
        const int sound = chance.below(53);
        const Vector at = chance.point(0.5f);
        const float loudness = chance.number(0, 2);
        call(kPlayPlaced, {uint32_t(sound), bits(at.x), bits(at.y), bits(at.z), bits(loudness)});
        const float heard = board.effects_volume * loudness;
        single({sound, board.samples_of(sound), board.volumes_at(at, heard), true, at, heard});
        call(kPlayPlain, {uint32_t(sound)});
        single({sound, board.samples_of(sound), {}, false, {}, board.effects_volume});
        const int voice = 1 + chance.below(SoundBoard::kLoops);
        if (chance.below(2)) { board.stop_loop(voice); call(kStopLoop, {uint32_t(voice)}); }
        else { board.start_loop(sound, at, loudness); call(kStartLoop, {uint32_t(sound), bits(at.x), bits(at.y), bits(at.z), bits(loudness)}); }
        const float left = chance.number(-0.2f, 1.5f), right = chance.number(-0.2f, 1.5f);
        board.set_music_balance(left, right);
        call(kSetMusicBalance, {bits(left), bits(right)});
        board.end_picture(1);                                               // the piece becomes louder
        original<float>(kFadeLevel) = board.music().fade_level;
        call(kEndPicture, {0});
        output.update(board);
        const auto a = ours.state(), b = theirs.state();
        c.equal("music posted", a.back().id != 0, b.back().id != 0);
        same("music", a.back().levels, b.back().levels);
        for (size_t i = 0; i < SoundBoard::kHeardLoops; ++i) {
            c.equal(std::format("loop {} posted", i), a[i].id != 0, b[i].id != 0);
            if (!a[i].id || !b[i].id) continue;
            same(std::format("loop {}", i), a[i].levels, b[i].levels);
            c.equal(std::format("loop {} length", i), a[i].sample->length(), b[i].sample->length());
        }
    }
    theirs.set_active(was_active);
}

// Once, when the original has loaded everything and is about to place the ears for the first time.
void compare_data_and_mixers(Call& c, const Shadows::Original& original_function) {
    static bool done = false;                           // the comparisons themselves call this function
    original_function();
    if (std::exchange(done, true)) return;
    const size_t sounds_before = single_sounds().size();
    compare_pictures(c);
    compare_recordings(c);
    c.equal("level table", std::memcmp(&c.game.data->levels, &original<uint8_t>(kLevelTable), sizeof(LevelTable)), 0);
    SoundBoard board = c.game.sound;
    board.connect(c.game.data->sounds, nullptr, nullptr);
    compare_mixers(c, board);
    compare_scenes(c, board);
    single_sounds().resize(sounds_before);              // they are none of the game's
}
void compare_end_of_picture(Call& c, const Shadows::Original& original_function) {
    const SoundBoard before = c.game.sound;
    SoundBoard& ours = c.game.sound;
    ours.end_picture(c.word(0));
    original_function();
    const bool begins = original<uint32_t>(kMusicPlaying) && !before.music().playing;
    // The original's sound thread may have reported the end of the old piece after the state was read. Then the original
    // begins the next one already now: once more, with a mixer that has had its turn.
    if (begins && !ours.music().playing) {
        ours = before;
        ours.end_picture(kMixerTurnMs);
        ours.end_picture(c.word(0));
    }
    c.check_state();
    if (begins && ours.music().samples) {
        const auto start = original<uint32_t>(kMusicStart), end = original<uint32_t>(kMusicEnd);
        const auto& samples = *ours.music().samples;
        c.equal("length of the piece", uint32_t(samples.size()), end - start);
        if (samples.size() == end - start) c.equal("the piece", std::memcmp(samples.data(), guest::ptr<uint8_t>(start), samples.size()), 0);
    }
    ours = before;
}
} // namespace

void shadow_data_sound(Shadows& s) {
    s.add_custom("data_and_mixers", kSetListener, compare_data_and_mixers);
    s.add_custom("TextPrint_texts", kPrintText, compare_printed_text);
    s.add_custom("MusicFadeStep", kEndPicture, compare_end_of_picture);
    s.add_custom("PositionToVolumes", kPositionToVolumes, [](Call& c, const Shadows::Original& original_function) {
        const auto ours = c.game.sound.volumes_at(c.vector(0), c.number(3));
        original_function();
        c.equal("left", ours.left, original<int>(kLeftVolume));
        c.equal("right", ours.right, original<int>(kRightVolume));
    });
    const auto add = [&](const char* name, uint32_t address, auto native) {
        s.add(name, address, native, {.picture = false, .models = false, .picture_details = {}, .ignored = {"canvas."}});  // nothing here draws
    };
    add("SndPlay", kPlayPlain, [](Call& c) { c.game.sound.play(c.integer(0)); });
    add("Play3DSound", kPlayPlaced, [](Call& c) { c.game.sound.play_at(c.integer(0), c.vector(1), c.number(4)); });
    add("Loop3DSound", kStartLoop, [](Call& c) { return c.game.sound.start_loop(c.integer(0), c.vector(1), c.number(4)); });
    add("Set3DSoundPos", kMoveLoop, [](Call& c) { c.game.sound.move_loop(c.integer(0), c.vector(1)); });
    add("Stop3DSound", kStopLoop, [](Call& c) { c.game.sound.stop_loop(c.integer(0)); });
    add("SetListenerParams", kSetListener, [](Call& c) { c.game.sound.set_listener(c.number(0), c.number(1), c.number(2)); });
    add("SetListenerUg", kTurnListener, [](Call& c) { c.game.sound.turn_listener(c.integer(0), c.integer(1), c.integer(2)); });
    add("SetListenerPos", kMoveListener, [](Call& c) { c.game.sound.move_listener(c.vector(0)); });
    add("PlayMusic", kStartMusic, [](Call& c) { c.game.sound.start_music(c.integer(0), c.number(1)); });
    add("StopMusic", kStopMusic, [](Call& c) { c.game.sound.stop_music(c.number(0)); });
    add("SetMusicVolume", kSetMusicBalance, [](Call& c) { c.game.sound.set_music_balance(c.number(0), c.number(1)); });
}
} // namespace airxonix::reference
