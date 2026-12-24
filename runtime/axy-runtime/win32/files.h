#pragma once
#include <filesystem>
#include <string>

namespace axy::win32 {
// Files selected by Options::is_save are written to a temporary file and replace the old one when they are closed.
// The check sees the complete temporary file; returning false keeps the old one.
using CommitCheck = bool (*)(const std::string& name /* relative, backslashes */, const std::filesystem::path& file, std::string& why);
void set_commit_check(CommitCheck);
void remove_partial_saves(); // leftovers of a killed process
} // namespace axy::win32
