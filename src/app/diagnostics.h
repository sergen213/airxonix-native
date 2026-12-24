#pragma once
#include <filesystem>
#include <string>
#include "app/options.h"

namespace airxonix {
std::string runtime_info(const CommandLine&);     // no private paths
int write_diagnostics(const CommandLine&);        // to c.export_to, or to standard output
int self_test(const CommandLine&, const std::filesystem::path& program);
} // namespace airxonix
