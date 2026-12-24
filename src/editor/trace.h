#pragma once
// What the original did step by step, for the simulation page: JSON lines, the first one a header, then one line per step. Written by
// airxonix-trace into a file or, while the game runs, to its output. Places are fractional cells, see game/levels.h.
#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "game/levels.h"
#include "presentation/snapshot.h"

namespace airxonix {
using FieldBytes = std::array<uint8_t, size_t(kFieldArea)>; // FieldCell values
struct TraceBall { bool hard = false; FieldPoint at, velocity; bool operator==(const TraceBall&) const = default; }; // velocity: cells per second
struct TraceMine { FieldPoint at, velocity; float height = 0; };       // height in cells; above 0 it is still falling
struct TraceRover { bool present = false; FieldPoint at, velocity; };
struct TraceBonus { bool visible = false; int delay_ms = 0; FieldPoint at; float height = 0; };
struct TraceTrailCell { uint8_t x = 0, z = 0; bool burning = false; };
struct TraceSample {
    uint64_t tick = 0;                                                  // step 0 is the first one of play
    Screen screen = Screen::Unknown;
    int mode = 0, level = 0, lives = 0, score = 0, percent = 0, time_left_ms = 0, step_ms = 0;
    int filled = 0, filled_at_start = 0, goal = 0;                      // cells
    float enemy_speed_factor = 1;
    bool died = false, time_over = false;
    std::array<bool, 4> keys{};                                         // left, away, right, near
    FieldPoint player;                                                  // middle of the device
    FieldCellIndex from, to;
    float speed = 0, speed_limit = 0;                                   // cells per second
    bool drawing = false;
    std::vector<TraceTrailCell> trail;                                  // oldest first
    std::vector<TraceBall> balls;
    std::vector<TraceMine> mines;
    TraceRover digger, chaser;
    std::array<TraceBonus, kBonusCount> bonuses;                        // index = BonusKind
    std::shared_ptr<const FieldBytes> field;                            // shared with the step before when nothing changed
};
struct Trace {
    int step_ms = 8;                                                    // of the simulated clock
    bool custom = false;
    std::vector<TraceSample> samples;
};
TraceSample sample_of(const GameState&, uint64_t tick);

class TraceWriter {
public:
    static std::string header(int step_ms, bool custom);                // with the line end
    std::string line(const TraceSample&);                               // the field only where it changed since the last call
private:
    std::shared_ptr<const FieldBytes> field_;
};
class TraceReader {
public:
    bool feed(std::string_view line, std::string& error);               // header or step; false when it is neither
    bool begun() const { return begun_; }
    Trace& trace() { return trace_; }
private:
    Trace trace_;
    bool begun_ = false;
};
std::optional<Trace> load_trace(const std::filesystem::path&, std::string& error); // a cut-off last line is dropped

// What happened from one recorded step to the next. Bounces are only seen when no step between them is left out.
struct TraceEvent { std::string kind, text; std::optional<FieldPoint> where; }; // kind: "bounce", "trail", "capture", "loss", "fire", "death", "bonus", "key", "round"
std::vector<TraceEvent> events_between(const TraceSample& before, const TraceSample& now);
const char* bonus_title(size_t kind);                                   // "slow"
const char* screen_title(Screen);                                       // "life lost"
} // namespace airxonix
