#pragma once
// Everything an AirXonix installation contains, as one searchable list with relations and a diagnosis. Shared by
// airxonix-resources and the editor. Reads the user's files, never writes, never runs them. Text documents are listed
// by name and size only.
#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "formats/pack.h"
#include "formats/pe.h"
#include "formats/saves.h"
#include "formats/builds.h"
#include "game/levels.h"

namespace airxonix::formats {
enum class ItemType { File, Texture, Sound, Music, Bitmap, Icon, Dialog, OtherResource, Level, Scene, Save };
std::string_view type_name(ItemType);       // "texture"
std::string_view type_title(ItemType);      // "Textures"
std::string_view type_note(ItemType);       // one line about the format
inline constexpr int kItemTypes = 11;

struct Item {
    ItemType type{};
    std::string id;                         // "texture/ball", "level/1/7" (mode and number), "file/program.exe"
    std::string name, file;                 // file: relative path as found on disk
    size_t offset = 0, size = 0;
    bool present = true;                    // false: something refers to it, but it is not there
    std::vector<std::pair<std::string, std::string>> details;
    std::vector<std::string> uses, used_by; // ids
};
struct Diagnostic { Severity severity; std::string code, text, item; };
// How much of a file its format explains. Padding is zero fill after the end mark.
struct Coverage { std::string file; size_t size = 0, explained = 0, padding = 0; };
struct Pcm { uint32_t rate = kSampleRate; uint16_t channels = 1, bits = 8; Bytes samples; };

class Catalog {
public:
    // save_dir may be empty; it is where gameinf.bin, hscore.bin and setup.bin are looked for first.
    static Catalog open(const std::filesystem::path& game_dir, const std::filesystem::path& save_dir = {});
    Catalog(Catalog&&) = default;
    Catalog& operator=(Catalog&&) = default;

    const std::vector<Item>& items() const { return items_; }
    const std::vector<Diagnostic>& diagnostics() const { return diagnostics_; }
    const std::vector<Coverage>& coverage() const { return coverage_; }
    const Campaign& campaign() const { return campaign_; }
    // Names of the three pictures of each environment: open ground, background, filled ground. Empty for an unknown edition.
    const std::vector<std::array<std::string, 3>>& environments() const { return environments_; }
    const std::string& edition() const { return edition_; }
    const Item* find(std::string_view id) const;
    std::optional<Picture> picture(const Item&, std::string& error) const; // textures, bitmaps, icons
    std::optional<Pcm> sound(const Item&, std::string& error) const;       // sounds, music
    Bytes raw(const Item&) const;
    bool has_errors() const;

private:
    Catalog() = default;
    const std::vector<uint8_t>* load(const std::filesystem::path& root, std::string_view relative, bool required);
    Item& add(ItemType, std::string id, std::string name, std::string file, size_t offset, size_t size);
    void refer(const std::string& from, const std::string& to, ItemType missing_type, Severity missing_severity, const std::string& note = {});
    void report(Severity, std::string code, std::string text, std::string item = {});
    void cover(const std::string& part, const std::string& file, size_t size, size_t used, Bytes rest);
    void textures(const PeResource&, const std::string& file);
    void sounds(const PeResource& list, const std::vector<uint8_t>* samples, const std::string& file, const std::string& sample_file);
    void music(const std::filesystem::path& root);
    void programs(const std::filesystem::path& root);
    void levels(const PeImage&);
    void references(const PeImage&);
    void saves(const std::filesystem::path& root, const std::filesystem::path& save_dir);
    void other_files(const std::filesystem::path& root);

    std::map<std::string, std::vector<uint8_t>> files_; // by real relative path; spans in packs_ point into these
    std::map<std::string, std::string> found_;          // expected name -> real relative path
    std::vector<Item> items_;
    std::map<std::string, size_t, std::less<>> index_;
    std::vector<Diagnostic> diagnostics_;
    std::vector<Coverage> coverage_;
    Campaign campaign_;
    std::vector<std::array<std::string, 3>> environments_;
    const Build* build_ = nullptr;                      // of program.exe
    PicturePack pictures_;                              // offsets count from the start of the file
    std::string edition_;
};
} // namespace airxonix::formats
