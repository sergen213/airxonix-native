#pragma once
// The counters in the corners: lives, time, level, percent and score. Another size, and without the black plate behind them.
#include "gfx/frame.h"

namespace airxonix {
namespace gfx = axy::gfx;
struct Settings;

struct CounterStyle {
    float scale = 1;                             // 0.75 .. 2, towards the corner each one belongs to
    bool clean = false;                          // glyphs with a soft dark outline instead of glyphs on black
    bool operator==(const CounterStyle&) const = default;
};
CounterStyle counter_style(const Settings&);     // clean only in Enhanced

// What the frames of the coming steps get. Any thread; build_scene() keeps it up to date with its settings.
void set_counter_style(CounterStyle);
CounterStyle current_counter_style();

// Guest thread, on a finished frame of a level whose counters stand in their corners already. The default style changes nothing.
void restyle_counters(gfx::Frame&, CounterStyle);
} // namespace airxonix
