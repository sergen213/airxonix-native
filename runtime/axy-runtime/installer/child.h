#pragma once
#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace axy::installer {
// Runs a program without a shell and reports its output split at '\n' and '\r'. Cancelling terminates its whole
// process group. inherit_fd (if any) stays open in the child as descriptor 3.
// A short input (up to PIPE_BUF bytes) can be passed privately through standard input.
struct ChildResult { bool started = false, cancelled = false; int exit_code = -1; std::string error; };
using LineFn = std::function<void(std::string_view line, bool is_stderr)>;
ChildResult run_child(const std::filesystem::path& program, const std::vector<std::string>& args, const LineFn&,
                      const std::atomic<bool>* cancel = nullptr, int inherit_fd = -1, std::string_view input = {});
} // namespace axy::installer
