#include "data/installed.h"
#include "core/log.h"

namespace airxonix::data {
bool prepare(const std::filesystem::path& game_dir, std::string& error) {
    const auto data = extract(game_dir, error);
    return data && save(*data, game_dir / kFileName, error);
}

std::shared_ptr<const GameData> load_installed(const std::filesystem::path& game_dir, std::string& error) {
    std::string damage;
    if (auto data = load(game_dir / kFileName, damage)) return data;
    auto data = extract(game_dir, error);
    if (!data) {
        error = damage + "\n" + error;
        return nullptr;
    }
    // Only into a folder that our import made; a copy of the game that is used in place is never written to.
    std::error_code ec;
    if (std::string problem; std::filesystem::exists(game_dir / "manifest.json", ec) && !save(*data, game_dir / kFileName, problem)) axy::log::warn(axy::log::Cat::Filesystem, "{}", problem);
    error.clear();
    return data;
}
} // namespace airxonix::data
