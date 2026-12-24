#include "game/levels.h"
namespace airxonix {
namespace { constexpr const char* kPending = "Custom levels are not implemented in this build."; }
std::string to_text(const CustomLevel&) { return {}; }
std::optional<CustomLevel> parse_level(std::string_view, std::string& error) { error = kPending; return std::nullopt; }
std::optional<CustomLevel> load_level(const std::filesystem::path&, std::string& error) { error = kPending; return std::nullopt; }
bool install_custom_level(const CustomLevel&, std::string& error) { error = kPending; return false; }
} // namespace airxonix
