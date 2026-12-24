#pragma once
// Interface in its final shape, implementation pending (agent Levels): the application links, custom levels are refused.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include "game/field_state.h"

namespace airxonix {
struct CustomLevel { std::string name = "Untitled", author, description; LevelRecord record{}; };
std::string to_text(const CustomLevel&);
std::optional<CustomLevel> parse_level(std::string_view text, std::string& error);
std::optional<CustomLevel> load_level(const std::filesystem::path&, std::string& error);
bool install_custom_level(const CustomLevel&, std::string& error);
} // namespace airxonix
