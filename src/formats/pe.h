#pragma once
// Read-only view of a 32-bit Windows executable: sections, imported libraries and resources. Nothing is executed.
#include <optional>
#include <string>
#include <vector>
#include "formats/pack.h"

namespace airxonix::formats {
struct PeSection { std::string name; uint32_t address = 0, virtual_size = 0; size_t offset = 0, size = 0; };
struct PeResource {
    std::string type, name;     // well-known types by name ("BITMAP"), numbers as "#12"
    uint32_t language = 0;
    size_t offset = 0, size = 0;
    Bytes data;                 // empty when the file is cut off
};
struct PeImage {
    Bytes file;                 // borrowed; must outlive the image
    uint32_t base = 0, timestamp = 0, image_size = 0;
    bool dll = false;
    std::vector<PeSection> sections;
    std::vector<std::string> imports;
    std::vector<PeResource> resources;
    std::vector<std::string> problems;

    Bytes at_address(uint32_t address, size_t size) const; // initialised data only; empty when not in the file
    const PeResource* find(std::string_view type, std::string_view name) const;
};
std::optional<PeImage> read_pe(Bytes file, std::string& error);

// A device-independent bitmap without file header, as stored in BITMAP resources; `icon` = colour and mask bitmaps stacked.
std::optional<Picture> decode_dib(Bytes, bool icon, std::string& error);

struct Wave { uint32_t rate = 0; uint16_t channels = 0, bits = 0; Bytes samples; };
std::optional<Wave> read_wave(Bytes riff, std::string& error);
} // namespace airxonix::formats
