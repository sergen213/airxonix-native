#pragma once
// The engine's two archives. Names are four characters, stored as a little-endian number ("app1" is "1ppa" in the file).
// Both lists are resources of program.exe.
//   BIN/BMPPACK   { u32 record size, name, width, height, RGB565 pixels }..., ended by a zero size
//   BIN/WAVEPACK  { name, u32 bytes }..., ended by a zero name; the samples follow one another in music/29.mus. The last record
//                 has the name 0xffffffff and stands for unnamed samples; no entry is made for it.
// The engine stops after 128 entries of either.
#include <string>
#include <vector>
#include "formats/reader.h"

namespace airxonix::formats {
inline constexpr size_t kMaxPackEntries = 128;
inline constexpr uint32_t kSampleRate = 22050; // every sound and the music: unsigned 8-bit, mono

struct Picture {
    int width = 0, height = 0;
    std::vector<uint32_t> rgba; // 0xAABBGGRR, top row first
};

struct PackedPicture {
    std::string name;
    uint32_t width = 0, height = 0;
    size_t offset = 0;      // of the pixels in the list
    size_t stored = 0;      // whole record, header included
    Bytes pixels;           // borrowed from the file
};
struct PicturePack {
    std::vector<PackedPicture> entries;
    size_t used = 0;        // bytes described by records and terminator; the rest is padding
    bool complete = false;  // the terminator was reached
    std::string error;      // empty when the file is well-formed
    const PackedPicture* find(std::string_view name) const;
};
PicturePack read_picture_pack(Bytes);
Picture decode(const PackedPicture&);

struct Sound {
    std::string name;
    size_t offset = 0, size = 0; // in 29.mus
    bool present = false;        // lies completely inside the sample file
    Bytes samples;               // borrowed; empty unless present
};
struct SoundBank {
    std::vector<Sound> entries;
    size_t used = 0;             // bytes of 29.mus the list describes
    size_t index_used = 0;       // bytes of the list, end mark included
    bool complete = false;
    std::string error;
    const Sound* find(std::string_view name) const;
};
SoundBank read_sound_bank(Bytes index, Bytes samples);
} // namespace airxonix::formats
