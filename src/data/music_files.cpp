#include "data/music_files.h"
#include <format>
#include <fstream>
#include <iterator>
#include "core/paths.h"

namespace airxonix::data {
engine::Samples MusicFiles::load(int track) {
    if (track == last_track_ && last_) return last_;
    const auto path = axy::resolve_nocase(game_dir_, std::format("music/{:02}.mus", track));
    if (!path) return nullptr;
    std::ifstream file(*path, std::ios::binary);
    if (!file) return nullptr;
    last_ = std::make_shared<const std::vector<uint8_t>>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    last_track_ = track;
    return last_;
}
} // namespace airxonix::data
