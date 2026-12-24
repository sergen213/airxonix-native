#pragma once
// Where the engine keeps its sound in AirXonix 1.37, for proton::install_sound. Reference addresses; see builds.h.
#include "reference/adapter.h"
#include "proton/sound.h"

namespace airxonix {
inline constexpr uint32_t kSoundEnabled = 0x516a58;

// All five functions begin with "mov eax, [kSoundEnabled]" (a1 and the address); false if one of them does not.
inline bool fill_sound_map(axy::proton::SoundMap& m) {
    namespace guest = axy::guest;
    const auto at = [](uint32_t reference) { return guest_address(reference); };
    m.enabled = at(kSoundEnabled);
    bool known = m.enabled != 0;
    const auto function = [&](uint32_t reference) {
        const guest::addr a = at(reference);
        known = known && a && guest::ref<uint8_t>(a) == 0xa1 && guest::ref<uint32_t>(a + 1) == m.enabled;
        return axy::proton::Function{a, 5};
    };
    m.play = function(0x40ab00); m.play_placed = function(0x40ab40); m.loop = function(0x40aba0); m.stop_loop = function(0x40ac50);
    m.music_step = function(0x40ad80);
    m.samples = at(0x44c1ec); m.loops = at(0x44c0e8);
    m.listener = at(0x44c0d4); m.left_ear = at(0x44c0b0); m.right_ear = at(0x44c0bc);
    m.near_distance = at(0x44c0c8); m.ear_bias = at(0x44c0cc); m.level_scale = at(0x44c0d0);
    m.effects_volume = at(0x43cbc8); m.music_volume = at(0x43cbcc);
    m.music_playing = at(0x516a60); m.music_begin = at(0x44bf74); m.music_end = at(0x44bf88); m.music_next = at(0x44bf80);
    m.music_fade = at(0x516a6c); m.music_left = at(0x43cc3c); m.music_right = at(0x43cc40);
    m.mix_ahead = at(0x43cbd8);
    for (const guest::addr a : {m.samples, m.loops, m.listener, m.left_ear, m.right_ear, m.near_distance, m.ear_bias, m.level_scale, m.effects_volume, m.music_volume,
                                m.music_playing, m.music_begin, m.music_end, m.music_next, m.music_fade, m.music_left, m.music_right, m.mix_ahead}) known = known && a;
    return known;
}
} // namespace airxonix
