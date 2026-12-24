// The six known builds of program.exe, all version 1.37, and where the things known from the reference build are in each.
//
// Addresses in code and documents belong to the reference build, "milka-en". The Greenstreet build has the same data
// addresses and almost the same code addresses. In the four translated Milka builds both code and data have moved.
#pragma once

#include <cstdint>
#include <filesystem>
#include <span>

namespace airxonix {

// `length` bytes from `reference` on are `distance` bytes further on in the other build.
struct Segment {
    uint32_t reference, length;
    int32_t distance;
};

struct Build {
    const char* sha256;   // of program.exe
    const char* id;
    const char* language; // ISO 639-1
    const char* edition;
    std::span<const Segment> segments; // in ascending order in both builds; empty for the reference build
};

std::span<const Build> all_builds();
const Build& reference_build();
// By the SHA-256 of the file; nullptr if it is not a known build or cannot be read.
const Build* identify_build(const std::filesystem::path& program_exe);

// An address of the reference build (function, instruction, return address, variable) in another build, and back.
// 0 = that place has no counterpart, or it is not known.
uint32_t translate(const Build&, uint32_t reference_address);
uint32_t translate_back(const Build&, uint32_t running_address);

} // namespace airxonix
