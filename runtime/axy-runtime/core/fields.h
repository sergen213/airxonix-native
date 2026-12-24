#pragma once
// Typed access to an IniFile: a settings struct lists its fields once, in a visit(settings, f) function that calls
// f("section.key", field [, low, high]). Values that do not parse keep their default. Enums need Names<E>.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <iterator>
#include <type_traits>
#include "core/config.h"
#include "core/log.h"

namespace axy::fields {
namespace fs = std::filesystem;
template <class E> struct Names;            // static constexpr std::string_view v[]

template <class T> bool parse(std::string_view text, T& out, double lo = 0, double hi = 0) {
    if constexpr (std::is_same_v<T, std::string>) out = text;
    else if constexpr (std::is_same_v<T, fs::path>) out = fs::path(text);
    else if constexpr (std::is_same_v<T, bool>) {
        if (text == "true" || text == "1" || text == "yes" || text == "on") out = true;
        else if (text == "false" || text == "0" || text == "no" || text == "off") out = false;
        else return false;
    } else if constexpr (std::is_enum_v<T>) {
        const auto it = std::ranges::find(Names<T>::v, text);
        if (it == std::end(Names<T>::v)) return false;
        out = T(it - std::begin(Names<T>::v));
    } else {
        T value{};
        const auto [p, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (ec != std::errc{} || p != text.data() + text.size() || !std::isfinite(double(value))) return false;
        out = hi > lo ? std::clamp(value, T(lo), T(hi)) : value;
    }
    return true;
}
template <class T> std::string print(const T& v) {
    if constexpr (std::is_same_v<T, std::string>) return v;
    else if constexpr (std::is_same_v<T, fs::path>) return v.string();
    else if constexpr (std::is_same_v<T, bool>) return v ? "true" : "false";
    else if constexpr (std::is_enum_v<T>) return std::string(Names<T>::v[size_t(v)]);
    else return std::format("{}", v);
}
struct Reader {
    const IniFile& ini;
    template <class T> void operator()(std::string_view key, T& out, double lo = 0, double hi = 0) const {
        const std::string text = ini.get(key, "\x01");
        if (text != "\x01" && !parse(text, out, lo, hi)) log::warn(log::Cat::App, "config: ignoring {}={}", key, text);
    }
};
struct Writer {
    IniFile& ini;
    template <class T> void operator()(std::string_view key, const T& v, double = 0, double = 0) const { ini.set(key, print(v)); }
};
} // namespace axy::fields
