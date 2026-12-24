#pragma once
#include <filesystem>
#include <format>
#include <string_view>

namespace axy::log {
enum class Level { Trace, Debug, Info, Warn, Error, Off };
enum class Cat { App, Installer, Filesystem, Compat, Renderer, Input, Audio, Video, Resources, Timing, Simulation, Saves, Localization, Performance };

void set_level(Level);
bool set_level(std::string_view name);
// Also append to this file; the previous log is kept as <file>.1.
void open_file(const std::filesystem::path&);
// A fatal signal leaves the places it came from in the log before the process dies of it.
void report_crashes();
bool enabled(Level);
void write(Level, Cat, std::string_view);

template <class... A> void trace(Cat c, std::format_string<A...> f, A&&... a) { if (enabled(Level::Trace)) write(Level::Trace, c, std::format(f, std::forward<A>(a)...)); }
template <class... A> void debug(Cat c, std::format_string<A...> f, A&&... a) { if (enabled(Level::Debug)) write(Level::Debug, c, std::format(f, std::forward<A>(a)...)); }
template <class... A> void info(Cat c, std::format_string<A...> f, A&&... a) { if (enabled(Level::Info)) write(Level::Info, c, std::format(f, std::forward<A>(a)...)); }
template <class... A> void warn(Cat c, std::format_string<A...> f, A&&... a) { if (enabled(Level::Warn)) write(Level::Warn, c, std::format(f, std::forward<A>(a)...)); }
template <class... A> void error(Cat c, std::format_string<A...> f, A&&... a) { if (enabled(Level::Error)) write(Level::Error, c, std::format(f, std::forward<A>(a)...)); }
} // namespace axy::log
