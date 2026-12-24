#pragma once
// gameinf.bin and hscore.bin in the directory of a profile.
#include <filesystem>
#include <functional>
#include "game/game.h"

namespace airxonix {
class ProfileDirectory final : public game::ProfileFiles {
public:
    // `complain` hears about files that could not be written.
    ProfileDirectory(std::filesystem::path directory, std::function<void(std::string)> complain) : directory_(std::move(directory)), complain_(std::move(complain)) {}
    std::optional<std::string> read(const char* name) override;
    // Whole or not at all; the version before stays as <name>.bak. Equal contents are not written again.
    void write(const char* name, std::string_view contents) override;
private:
    std::filesystem::path directory_;
    std::function<void(std::string)> complain_;
};
std::optional<std::string> read_file(const std::filesystem::path&);
} // namespace airxonix
