#pragma once
// Sound of AxySoft's engine as events. The engine keeps mixing for itself, whatever is chosen, so the guest runs the same
// way; this layer reads the same numbers and gives them to audio::Scene, which the device plays instead when it is chosen.
#include "audio/scene.h"
#include "proton/proton.h"

namespace axy::proton {
// Guest addresses after loading, for an engine that is part of the game's program (Linkage::Internal).
struct SoundMap {
    // functions, cdecl
    Function play;              // (sound)
    Function play_placed;       // (sound, x, y, z, volume)
    Function loop;              // (sound, x, y, z, volume), returns the number of the voice, from 1
    Function stop_loop;         // (voice)
    Function music_step;        // (ms), called once per picture: fading, change of the track
    // data
    addr enabled = 0;           // int, 0 = the engine has no sound
    addr samples = 0;           // {data, length} of sound 0
    uint32_t sample_stride = 16;
    addr loops = 0;             // LoopVoice[loop_count]
    uint32_t loop_count = 7;
    addr listener = 0;          // float[3]
    addr left_ear = 0, right_ear = 0; // float[3], unit vectors in the world
    addr near_distance = 0;     // float: distance at which a sound has its full level
    addr ear_bias = 0;          // float: level = bias + cosine to the ear
    addr level_scale = 0;       // float
    addr effects_volume = 0, music_volume = 0; // float, 1 = full
    addr music_playing = 0;     // int
    addr music_begin = 0, music_end = 0, music_next = 0; // addresses in the track that is mapped now
    addr music_fade = 0;        // float, 0 … 1
    addr music_left = 0, music_right = 0; // float
    addr mix_ahead = 0;         // int, bytes of the engine's ring (8 per frame) between what it mixes and what is heard
};

// Call after the program is loaded and before it runs, like install().
void install_sound(const SoundMap&);
// Any time, any thread. Without install_sound() every choice sounds like Original.
void set_sound_output(audio::Output);
} // namespace axy::proton
