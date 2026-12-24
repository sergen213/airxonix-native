#pragma once
// A recorded session of the original game, for the snake inspector: JSON lines, the first one a header, then one line per
// recorded simulation step. Written by airxonix-trace.
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include "gfx/frame.h"

namespace airxonix {
struct TraceNode { float x = 0, y = 0, z = 0, heading = 0, distance = 0; }; // distance from the head along the path
struct TraceItem { int kind = 0; float x = 0, y = 0, z = 0; };              // ItemKind of presentation/snapshot.h
struct TraceSample {
    uint64_t tick = 0;
    int screen = 0, level = 0, score = 0, lives = 0;                        // Screen of presentation/snapshot.h
    float length = 0, target_length = 0, speed = 0, heading = 0, direction = 0, head_yaw = 0, mouth = 0, time_left = 0;
    bool exit_open = false;
    std::vector<TraceNode> nodes;                                           // newest first; [0] is the head
    std::vector<TraceItem> items;
};
struct Trace {
    int mode = 0, step_ms = 8;
    float required_length = 0;
    std::vector<uint8_t> walls;                                             // 400 cells, see LevelRecord::walls
    std::vector<axy::gfx::Vec3> stumps;
    std::vector<TraceSample> samples;
};
std::string trace_header(const Trace&);          // one line each, with the line end
std::string trace_line(const TraceSample&);
std::optional<Trace> load_trace(const std::filesystem::path&, std::string& error); // a cut-off last line is dropped
} // namespace airxonix
