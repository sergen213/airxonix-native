#include "presentation/autopilot.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <tuple>

// The pilot plans with the original's own rules (docs/collision-analysis.md, docs/territory-capture.md): balls and mines move
// predictably, so it can compute when each cell will be touched and choose cuts that are closed before that happens.
namespace airxonix {
namespace {
enum Vk : uint32_t { Backspace = 0x08, Enter = 0x0d, Escape = 0x1b, Left = 0x25, Up = 0x26, Right = 0x27, Down = 0x28 };

constexpr int kN = kFieldCells;
constexpr float kCellsPerUnit = 1 / kCellSize;
constexpr float kSubStepMs = 2;
constexpr float kRiseRate = 0.00002f;                          // a captured area grows, units per ms
constexpr float kMineReach = 2.08f, kChaserReach = 3.2f, kDiggerBallReach = 3.2f; // cells
constexpr float kChaserLow = 0.026f, kChaserSinkRate = 0.00004f;
constexpr float kDiggerShortestRun = 12.8f;                    // cells the digger goes before it may choose a new direction
constexpr float kDiggerLow = 3.2f, kDiggerHigh = 60.8f;        // it turns there
constexpr float kGroundSpeedUp = 0.0013f;                      // cells per ms of speed per ms of step, for each cell on filled ground

enum Direction : int { West, North, East, South, Stay }; // in the order of the key codes: left, up, right, down
constexpr Cell kStep[] = {{-1, 0}, {0, 1}, {1, 0}, {0, -1}, {0, 0}};
constexpr Cell operator+(Cell a, Cell b) { return {a.x + b.x, a.z + b.z}; }
constexpr Cell operator*(int n, Cell a) { return {n * a.x, n * a.z}; }
constexpr int turned(int direction, int quarter) { return (direction + quarter) & 3; }
constexpr bool inside(Cell c) { return c.x >= 0 && c.z >= 0 && c.x < kN && c.z < kN; }
constexpr int index_of(Cell c) { return c.z * kN + c.x; }
Direction direction_to(Cell from, Cell to) {
    for (int d = 0; d < 4; ++d) if (from + kStep[d] == to) return Direction(d);
    return Stay;
}

using Rows = std::array<uint64_t, kN>; // one bit per cell of the field, [z] >> x
int count(const Rows& r) { int n = 0; for (const uint64_t row : r) n += std::popcount(row); return n; }

// All cells of `open` connected with `reached`.
void flood(const Rows& open, Rows& reached) {
    const auto spread = [](uint64_t seed, uint64_t mask) {
        uint64_t up = seed, down = seed, m = mask;
        up |= m & (up << 1); down |= m & (down >> 1);
        uint64_t mu = m & (m << 1), md = m & (m >> 1);
        for (int s = 2; s < 64; s *= 2) { up |= mu & (up << s); down |= md & (down >> s); mu &= mu << s; md &= md >> s; }
        return up | down;
    };
    for (bool changed = true; changed;) {
        changed = false;
        uint64_t above = 0;
        const auto visit = [&](int z) {
            const uint64_t seed = (reached[size_t(z)] | above) & open[size_t(z)];
            if (seed) {
                const uint64_t row = seed == reached[size_t(z)] && !changed ? seed : spread(seed, open[size_t(z)]);
                if (row != reached[size_t(z)]) { reached[size_t(z)] = row; changed = true; }
            }
            above = reached[size_t(z)];
        };
        for (int z = 0; z < kN; ++z) visit(z);
        above = 0;
        for (int z = kN; z-- > 0;) visit(z);
    }
}

// What balls, mines and the digger will do as long as nobody changes the field.
struct Forecast {
    static constexpr int kFrames = 640, kWords = kFrames / 64;
    int frame_ms = 8;
    uint32_t balls = 0, mines = 0;
    bool digger = false;
    std::array<std::array<uint64_t, kWords>, size_t(kN * kN)> danger;                 // [cell] bit = frame in which a trail there is touched
    std::array<std::array<uint16_t, kBallCapacity>, size_t(kFrames + 1)> ball_cell;
    struct Point { float x, z; bool active; };
    std::array<std::array<Point, kMineCapacity>, size_t(kFrames + 1)> mine;
    std::array<Cell, size_t(kFrames + 1)> digger_cell;

    int frame_at(int ms) const { return std::min(ms / frame_ms + 1, kFrames); }
    int next_danger(int cell, int frame) const {
        const auto& bits = danger[size_t(cell)];
        frame = std::max(frame, 0);
        if (frame >= kFrames) return kFrames;
        int word = frame / 64;
        uint64_t rest = bits[size_t(word)] >> (frame % 64) << (frame % 64);
        while (!rest) { if (++word == kWords) return kFrames; rest = bits[size_t(word)]; }
        return word * 64 + std::countr_zero(rest);
    }
    void mark(int x, int z, int frame) {
        if (x >= 0 && z >= 0 && x < kN && z < kN && frame < kFrames) danger[size_t(z * kN + x)][size_t(frame / 64)] |= uint64_t(1) << (frame % 64);
    }

    void compute(const GameState& s, float digger_run) {
        frame_ms = std::clamp(s.step_ms, 2, 40);
        for (auto& bits : danger) bits.fill(0);
        std::array<uint8_t, size_t(kN * (kN + 2))> field;
        std::ranges::copy(s.field, field.begin());
        std::fill(field.begin() + kN * kN, field.end(), uint8_t(FieldCell::Filled));
        // The trail is what is being asked about, not an obstacle.
        for (const TrailCell& t : s.all_trail()) field[size_t(t.cell_z * kN + t.cell_x)] = 0;

        struct Mover { float x, z, vx, vz; };
        std::array<Mover, kBallCapacity> b;
        std::array<Mover, kMineCapacity> m;
        std::array<float, kMineCapacity> height;
        float factor = s.enemy_speed_factor;
        const float to_cells = kCellsPerUnit * kSubStepMs / std::max(factor, 0.01f);
        const auto cell_of = [](float world) { return (world - kFieldMinimum) * kCellsPerUnit; };
        balls = s.ball_count; mines = s.mine_count; digger = s.digger.present;
        for (uint32_t i = 0; i < balls; ++i) b[i] = {cell_of(s.balls[i].position.x), cell_of(s.balls[i].position.z), s.balls[i].velocity_x * to_cells, s.balls[i].velocity_z * to_cells};
        for (uint32_t i = 0; i < mines; ++i) { m[i] = {cell_of(s.mines[i].position.x), cell_of(s.mines[i].position.z), s.mines[i].velocity_x * to_cells, s.mines[i].velocity_z * to_cells}; height[i] = s.mines[i].position.y; }
        Mover d{cell_of(s.digger.position.x), cell_of(s.digger.position.z), s.digger.velocity_x * kCellsPerUnit / std::max(factor, 0.01f), s.digger.velocity_z * kCellsPerUnit / std::max(factor, 0.01f)};
        const float digger_speed = std::fabs(d.vx) + std::fabs(d.vz);
        float digger_sure = std::max(0.0f, kDiggerShortestRun - digger_run), digger_free = 0; // afterwards it may be anywhere on four arms

        const auto store = [&](int frame) {
            for (uint32_t i = 0; i < balls; ++i) ball_cell[size_t(frame)][i] = uint16_t(std::clamp(int(b[i].z), 0, kN - 1) * kN + std::clamp(int(b[i].x), 0, kN - 1));
            for (uint32_t i = 0; i < mines; ++i) mine[size_t(frame)][i] = {m[i].x, m[i].z, height[i] < 0.04f};
            digger_cell[size_t(frame)] = {std::clamp(int(d.x), 0, kN - 1), std::clamp(int(d.z), 0, kN - 1)};
        };
        const auto near_wall = [&](int x, int z) {
            const uint8_t* c = &field[size_t(z * kN + x)];
            return (c[1] | c[-1] | c[kN] | c[-kN] | c[kN + 1] | c[kN - 1] | c[-kN + 1] | c[-kN - 1]) != 0;
        };
        const auto bounce_apart = [](Mover& first, Mover& second) { // the one that is ahead gets the larger speed, for each axis alone
            const auto axis = [](float at, float other, float& v, float& w) { if (other <= at ? w > v : v > w) std::swap(v, w); };
            axis(first.x, second.x, first.vx, second.vx);
            axis(first.z, second.z, first.vz, second.vz);
        };
        const int substeps = (frame_ms + 1) / 2;
        store(0);
        for (int frame = 1; frame <= kFrames; ++frame) {
            if (digger && digger_sure > 0) for (uint32_t i = 0; i < balls; ++i) {
                const float dx = b[i].x - d.x, dz = b[i].z - d.z, square = dx * dx + dz * dz;
                if (square >= kDiggerBallReach * kDiggerBallReach || square == 0) continue;
                const float speed = std::hypot(b[i].vx, b[i].vz) / std::sqrt(square);
                b[i].vx = dx * speed; b[i].vz = dz * speed;
                digger_sure = 0;
            }
            for (uint32_t i = 0; i < balls; ++i) {
                for (uint32_t j = i + 1; j < balls; ++j) if (const float dx = b[i].x - b[j].x, dz = b[i].z - b[j].z; dx * dx + dz * dz < 9) bounce_apart(b[i], b[j]);
                Mover& a = b[i];
                for (int n = 0; n < substeps; ++n) {
                    const int x = int(a.x), z = int(a.z), nx = int(a.x + a.vx * factor), nz = int(a.z + a.vz * factor);
                    if ((x != nx || z != nz) && nx > 0 && nz > 0 && nx < kN - 1 && nz < kN - 1) {
                        for (int k = -1; k <= 1; ++k) for (int l = -1; l <= 1; ++l) mark(nx + l, nz + k, frame);
                        if (near_wall(nx, nz)) {
                            if (x == nx || z == nz) { if (x != nx) a.vx = -a.vx; else a.vz = -a.vz; }
                            else if (!near_wall(x, nz)) a.vx = -a.vx;
                            else if (!near_wall(nx, z)) a.vz = -a.vz;
                            else { a.vx = -a.vx; a.vz = -a.vz; }
                            const bool hard = is_hard_ball(s.balls[i].kind);
                            const int ex = std::clamp(hard ? nx : x, 2, kN - 3), ez = std::clamp(hard ? nz : z, 2, kN - 3);
                            for (int k = -1; k <= 1; ++k) for (int l = -1; l <= 1; ++l) if (k || l) field[size_t((ez + k) * kN + ex + l)] = 0;
                        }
                    }
                    a.x += a.vx * factor; a.z += a.vz * factor;
                }
            }
            move_mines(field, m, height, factor, substeps, bounce_apart);
            if (digger) {
                const float way = digger_speed * factor * float(frame_ms);
                if (digger_sure > 0) {
                    const float x = d.x + d.vx * factor * float(frame_ms), z = d.z + d.vz * factor * float(frame_ms);
                    if (x < kDiggerLow || z < kDiggerLow || x > kDiggerHigh || z > kDiggerHigh) digger_sure = 0;
                    else {
                        d.x = x; d.z = z; digger_sure -= way;
                        for (int k = -1; k <= 2; ++k) for (int l = -1; l <= 2; ++l) { mark(int(x) + l, int(z) + k, frame); field[size_t((int(z) + k) * kN + int(x) + l)] = 0; }
                    }
                }
                if (digger_sure <= 0) {
                    digger_free += way;
                    const int arm = int(digger_free) + 1;
                    for (int r = -arm; r <= arm; ++r) for (int k = -1; k <= 2; ++k) { mark(int(d.x) + r, int(d.z) + k, frame); mark(int(d.x) + k, int(d.z) + r, frame); }
                }
            }
            factor = std::min(1.0f, factor + 0.0001f * float(frame_ms));
            store(frame);
        }
    }

private:
    template <class Field, class Movers, class Heights, class Bounce>
    void move_mines(const Field& field, Movers& m, Heights& height, float factor, int substeps, const Bounce& bounce_apart) const {
        const auto blocked = [&](int x, int z) {
            if (x < kPlayerMinimumCell || z < kPlayerMinimumCell || x > kPlayerMaximumCell || z > kPlayerMaximumCell) return true;
            return x > 0 && z > 0 && x < kN - 1 && z < kN - 1 && field[size_t(z * kN + x)] != uint8_t(FieldCell::Filled);
        };
        for (uint32_t i = 0; i < mines; ++i) {
            if (height[i] > 0) { height[i] -= 0.0001f * float(frame_ms); continue; }
            for (uint32_t j = i + 1; j < mines; ++j) if (const float dx = m[i].x - m[j].x, dz = m[i].z - m[j].z; height[j] <= 0 && dx * dx + dz * dz < 6) bounce_apart(m[i], m[j]);
            auto& a = m[i];
            for (int n = 0; n < substeps; ++n) {
                const auto cell = [](float v) { return int(std::floor(v)); };
                const int x = cell(a.x), z = cell(a.z), nx = cell(a.x + a.vx * factor), nz = cell(a.z + a.vz * factor);
                if ((x != nx || z != nz) && blocked(nx, nz)) {
                    if (x == nx || z == nz) { if (x != nx) a.vx = -a.vx; else a.vz = -a.vz; }
                    else if (!blocked(x, nz)) a.vx = -a.vx;
                    else if (!blocked(nx, z)) a.vz = -a.vz;
                    else { a.vx = -a.vx; a.vz = -a.vz; }
                }
                a.x += a.vx * factor; a.z += a.vz * factor;
            }
        }
    }
};

// Where the player can be on filled ground, step by step ("tick" = the time for one cell), without meeting a mine or the chaser.
struct Ground {
    static constexpr int kSpan = kPlayerMaximumCell - kPlayerMinimumCell + 1, kTicks = 110;
    using Line = unsigned __int128;
    using Board = std::array<Line, kSpan>;
    static Line bit(int x) { return Line(1) << (x - kPlayerMinimumCell); }
    static bool has(const Board& b, Cell c) {
        return c.x >= kPlayerMinimumCell && c.z >= kPlayerMinimumCell && c.x <= kPlayerMaximumCell && c.z <= kPlayerMaximumCell && (b[size_t(c.z - kPlayerMinimumCell)] & bit(c.x));
    }
    std::array<Board, size_t(kTicks + 1)> unsafe, reach;
    Board floor, rising;
    int rising_until = 0;

    static void disc(Board& b, float x, float z, float radius) {
        for (int cz = std::max(kPlayerMinimumCell, int(std::floor(z - radius))); cz <= std::min(kPlayerMaximumCell, int(z + radius) + 1); ++cz)
            for (int cx = std::max(kPlayerMinimumCell, int(std::floor(x - radius))); cx <= std::min(kPlayerMaximumCell, int(x + radius) + 1); ++cx)
                if ((float(cx) - x) * (float(cx) - x) + (float(cz) - z) * (float(cz) - z) < radius * radius) b[size_t(cz - kPlayerMinimumCell)] |= bit(cx);
    }
    void compute_floor(const GameState& s, int tick_ms) {
        rising_until = 0;
        for (int z = kPlayerMinimumCell; z <= kPlayerMaximumCell; ++z) {
            Line solid = 0, growing = 0;
            for (int x = kPlayerMinimumCell; x <= kPlayerMaximumCell; ++x) {
                const uint8_t value = s.cell(x, z);
                if (value == uint8_t(FieldCell::Filled)) solid |= bit(x);
                else if (value & kFilledMask) {
                    growing |= bit(x);
                    rising_until = std::max(rising_until, int((kFilledHeight - s.rising_heights[value & 15]) / kRiseRate) / tick_ms + 2);
                }
            }
            floor[size_t(z - kPlayerMinimumCell)] = solid; rising[size_t(z - kPlayerMinimumCell)] = growing;
        }
    }
    void compute_dangers(const GameState& s, const Forecast& f, int start_ms, int tick_ms, float margin) {
        // Mines sit at whole + fraction cells, the player's cell x stands for x + 0.5 in the same scale.
        const float chaser_x = (s.chaser.position.x - kFirstCellCentre) * kCellsPerUnit, chaser_z = (s.chaser.position.z - kFirstCellCentre) * kCellsPerUnit;
        const float chaser_speed = std::hypot(s.chaser.velocity_x, s.chaser.velocity_z) * kCellsPerUnit;
        for (int k = 0; k <= kTicks; ++k) {
            Board& b = unsafe[size_t(k)];
            b.fill(0);
            const int ms = start_ms + k * tick_ms;
            for (const int frame : {f.frame_at(ms), f.frame_at(ms + tick_ms / 2)})
                for (uint32_t i = 0; i < f.mines; ++i) if (const auto& p = f.mine[size_t(frame)][i]; p.active) disc(b, p.x - 0.5f, p.z - 0.5f, kMineReach + margin);
            if (s.chaser.present && s.chaser.position.y - kChaserSinkRate * float(ms) < kChaserLow) disc(b, chaser_x, chaser_z, kChaserReach + margin + std::min(5.0f, chaser_speed * float(ms) * 0.5f));
        }
    }
    int compute_reach(Cell start) {
        for (auto& b : reach) b.fill(0);
        reach[0][size_t(start.z - kPlayerMinimumCell)] = bit(start.x);
        for (int k = 1; k <= kTicks; ++k) {
            const Board &p = reach[size_t(k - 1)], &u = unsafe[size_t(k)];
            Line any = 0;
            for (size_t z = 0; z < size_t(kSpan); ++z) {
                Line l = p[z] | p[z] << 1 | p[z] >> 1;
                if (z) l |= p[z - 1];
                if (z + 1 < size_t(kSpan)) l |= p[z + 1];
                l &= (floor[z] | (k >= rising_until ? rising[z] : 0) | p[z]) & ~u[z];
                reach[size_t(k)][z] = l;
                any |= l;
            }
            if (!any) return k - 1;
        }
        return kTicks;
    }
    // The way to be at `goal` at `tick`, waiting as late as possible. Holds tick + 1 cells.
    std::vector<Cell> way_to(Cell goal, int tick) const {
        std::vector<Cell> way(size_t(tick + 1));
        for (int k = tick; k >= 0; --k) {
            way[size_t(k)] = goal;
            if (!k || has(reach[size_t(k - 1)], goal)) continue;
            const int straight = k < tick ? direction_to(goal, way[size_t(k + 1)]) : Stay;
            int back = Stay;
            for (int d = 0; d < 4; ++d) if (has(reach[size_t(k - 1)], goal + kStep[turned(d, 2)]) && (back == Stay || d == straight)) back = d;
            goal = goal + kStep[turned(back, 2)];
        }
        return way;
    }
};

// A way over open ground: up to three straight legs.
struct Cut {
    Cell from;                          // the last filled cell before it; in flight: the cell that is being entered
    int start_tick = 0;                 // when `from` is left
    std::array<int8_t, 3> direction{Stay, Stay, Stay};
    std::array<int8_t, 3> length{};     // open cells of each leg
    int cells() const { return length[0] + length[1] + length[2]; }
    int close_ms = 0;                   // from now
    float estimate = 0, score = 0;
    bool walk = false;                  // no cut at all: goes to `from`, where a bonus lies
    template <class F> void each_cell(F&& f) const {
        Cell c = from;
        for (size_t leg = 0; leg < 3; ++leg) for (int i = 0; i < length[leg]; ++i) { c = c + kStep[direction[leg]]; f(c); }
    }
    Cell last() const { Cell c = from; each_cell([&](Cell at) { c = at; }); return c; }
    int last_direction() const { int d = Stay; for (size_t leg = 0; leg < 3; ++leg) if (length[leg]) d = direction[leg]; return d == Stay ? direction[0] : d; }
};
} // namespace

struct Autopilot::Pilot {
    std::array<bool, 4> keys{}; // left, up, right, down
    bool restart = false;       // asks for the level to begin again

    void steer(const GameState& s, uint64_t step) {
        if (!forecast_) { forecast_ = std::make_unique<Forecast>(); ground_ = std::make_unique<Ground>(); }
        const auto& p = s.player;
        const bool fresh = step != last_step_ + 1 || s.level != level_ || s.mode != mode_;
        if (fresh) { has_plan_ = false; route_.clear(); digger_run_ = 0; decided_at_ = 0; last_to_ = {-99, -99}; }
        last_step_ = step; clock_ms_ += uint64_t(std::max(s.step_ms, 0)); level_ = s.level; mode_ = s.mode;
        follow_digger(s);
        const bool moved = p.to != last_to_ || p.drawing_trail != was_drawing_;
        const bool resting = p.from == p.to;
        restart = false;
        if (moved || (resting && step >= decided_at_ + uint64_t(std::max(1, 32 / std::max(s.step_ms, 1)))) || (p.drawing_trail && burning(s) && !was_burning_)) {
            decided_at_ = step;
            tick_ms_ = std::max(1, int(1 / std::max(p.speed_limit, 0.005f)));
            start_ms_ = resting ? 0 : int(p.remainder / std::max(p.speed, 0.0001f));
            forecast_->compute(s, digger_run_);
            read_field(s);
            if (p.drawing_trail) decide_in_flight(s); else decide_on_ground(s);
        }
        last_to_ = p.to; was_drawing_ = p.drawing_trail; was_burning_ = p.drawing_trail && burning(s);
        keys = {};
        if (going_ != Stay) keys[size_t(going_)] = true;
    }

private:
    std::unique_ptr<Forecast> forecast_;
    std::unique_ptr<Ground> ground_;
    uint64_t last_step_ = 0, decided_at_ = 0;
    int level_ = 0, mode_ = -1, going_ = Stay, tick_ms_ = 33, start_ms_ = 0;
    Cell last_to_;
    bool was_drawing_ = false, was_burning_ = false, has_plan_ = false, in_flight_ = false;
    Cut plan_;
    std::vector<Cell> route_;           // rest of the cut in flight, the cell after `to` first
    float digger_run_ = 0, digger_x_ = 0, digger_z_ = 0, digger_vx_ = 0, digger_vz_ = 0;
    Rows open_{};                       // neither filled nor rising; the trail counts as open
    Rows solid_{}, trail_{};            // filled for good; the trail being drawn
    int open_count_ = 0;
    std::vector<Cut> candidates_;

    static bool burning(const GameState& s) { return std::ranges::any_of(s.all_trail(), [](const TrailCell& t) { return t.burning != 0; }); }
    static bool has(const Rows& r, Cell c) { return r[size_t(c.z)] >> c.x & 1; }

    void follow_digger(const GameState& s) {
        if (!s.digger.present) return;
        if (s.digger.velocity_x != 0 || s.digger.velocity_z != 0) {
            const bool same = std::signbit(s.digger.velocity_x) == std::signbit(digger_vx_) && std::signbit(s.digger.velocity_z) == std::signbit(digger_vz_) && (s.digger.velocity_x != 0) == (digger_vx_ != 0);
            const float way = (std::fabs(s.digger.position.x - digger_x_) + std::fabs(s.digger.position.z - digger_z_)) * kCellsPerUnit;
            digger_run_ = same && way < 5 ? digger_run_ + way : 0;
        }
        digger_x_ = s.digger.position.x; digger_z_ = s.digger.position.z; digger_vx_ = s.digger.velocity_x; digger_vz_ = s.digger.velocity_z;
    }

    void read_field(const GameState& s) {
        for (int z = 0; z < kN; ++z) {
            uint64_t open = 0, solid = 0;
            for (int x = 0; x < kN; ++x) {
                const uint8_t v = s.field[size_t(z * kN + x)];
                open |= uint64_t(!(v & kFilledMask)) << x;
                solid |= uint64_t(v == uint8_t(FieldCell::Filled)) << x;
            }
            open_[size_t(z)] = open; solid_[size_t(z)] = solid;
        }
        trail_.fill(0);
        for (const TrailCell& t : s.all_trail()) trail_[t.cell_z] |= uint64_t(1) << t.cell_x;
        open_count_ = count(open_);
    }

    // Open cells that vanish when the cut and the trail so far are closed at `ms`.
    int gain_of(const Cut& cut, int ms) const {
        Rows open = open_, reached{};
        for (size_t z = 0; z < open.size(); ++z) open[z] &= ~trail_[z];
        cut.each_cell([&](Cell c) { if (inside(c)) open[size_t(c.z)] &= ~(uint64_t(1) << c.x); });
        if (in_flight_) open[size_t(cut.from.z)] &= ~(uint64_t(1) << cut.from.x);
        const int frame = forecast_->frame_at(ms);
        const auto seed = [&](int cell) { if (open[size_t(cell / kN)] >> (cell % kN) & 1) reached[size_t(cell / kN)] |= uint64_t(1) << (cell % kN); };
        for (uint32_t i = 0; i < forecast_->balls; ++i) seed(forecast_->ball_cell[size_t(frame)][i]);
        if (forecast_->digger) seed(index_of(forecast_->digger_cell[size_t(frame)]));
        flood(open, reached);
        return open_count_ - count(reached);
    }

    // Tries all cuts that start at `from` in `direction` when `first_ms` is the time at which the first cell is entered. `limit`: frame in
    // which a cell that already belongs to the trail is touched. Calls found(cut) for each one that closes in time.
    template <class Found>
    void search_from(Cell from, int direction, int start_tick, int first_ms, int limit, int stride, bool with_three_legs, Found&& found) const {
        constexpr int kMarginFrames = 3;
        const Forecast& f = *forecast_;
        const Ground& g = *ground_;
        enum class Ahead { Free, Wall, Blocked };
        const auto ahead = [&](Cell c, int ms) {
            if (!inside(c)) return Ahead::Blocked;
            if (has(trail_, c)) return Ahead::Blocked;
            if (has(solid_, c)) return Ahead::Wall;
            if (has(open_, c)) return Ahead::Free;
            return ms / tick_ms_ > g.rising_until ? Ahead::Wall : Ahead::Blocked;
        };
        const auto tick_of = [&](int ms) { return std::clamp((ms - start_ms_) / tick_ms_, 0, Ground::kTicks); };
        // Enters the open cell at `ms`; false = not possible or too late.
        const auto enter = [&](Cell c, int ms, int& lim) {
            const int frame = f.frame_at(ms);
            lim = std::min(lim, f.next_danger(index_of(c), frame - 1));
            return frame + kMarginFrames < lim && !Ground::has(g.unsafe[size_t(tick_of(ms))], c);
        };
        Cut cut;
        cut.from = from; cut.start_tick = start_tick; cut.direction[0] = int8_t(direction);
        Cell a = from;
        int lim1 = limit;
        for (int i = 1; i < kN; ++i) {
            const int ms = first_ms + (i - 1) * tick_ms_;
            const Cell next = a + kStep[direction];
            const Ahead what = ahead(next, ms);
            if (what == Ahead::Blocked) return;
            if (what == Ahead::Wall) { if (i > 1 || in_flight_) { cut.length = {int8_t(i - 1), 0, 0}; cut.close_ms = ms - tick_ms_; found(cut); } return; }
            a = next;
            if (!enter(a, ms, lim1)) return;
            for (const int quarter : {1, 3}) {
                const int side = turned(direction, quarter);
                cut.direction[1] = int8_t(side);
                Cell b = a;
                int lim2 = lim1;
                for (int j = 1; j < kN; ++j) {
                    const int ms2 = ms + j * tick_ms_;
                    const Cell next2 = b + kStep[side];
                    const Ahead what2 = ahead(next2, ms2);
                    if (what2 == Ahead::Blocked) break;
                    if (what2 == Ahead::Wall) { if (j > 1) { cut.length = {int8_t(i), int8_t(j - 1), 0}; cut.close_ms = ms2 - tick_ms_; found(cut); } break; }
                    b = next2;
                    if (!enter(b, ms2, lim2)) break;
                    if (!with_three_legs || i % stride || j % stride || j < 2) continue;
                    for (const int last : {turned(direction, 2), direction}) {
                        if (last == direction && j % (2 * stride)) continue;
                        cut.direction[2] = int8_t(last);
                        Cell c = b;
                        int lim3 = lim2;
                        for (int k = 1; k < kN; ++k) {
                            const int ms3 = ms2 + k * tick_ms_;
                            const Cell next3 = c + kStep[last];
                            const Ahead what3 = ahead(next3, ms3);
                            if (what3 == Ahead::Blocked) break;
                            if (what3 == Ahead::Wall) { if (k > 1) { cut.length = {int8_t(i), int8_t(j), int8_t(k - 1)}; cut.close_ms = ms3 - tick_ms_; found(cut); } break; }
                            c = next3;
                            if (!enter(c, ms3, lim3)) break;
                        }
                    }
                }
            }
        }
    }

    // Area of the rectangle a cut goes around, if no ball is in it; otherwise the rest of the open area, if that is empty.
    float estimate_of(const Cut& cut) const {
        Cell corner = cut.from;
        int low_x = corner.x, high_x = low_x, low_z = corner.z, high_z = low_z;
        for (size_t leg = 0; leg < 3; ++leg) {
            corner = corner + cut.length[leg] * kStep[cut.direction[leg]];
            low_x = std::min(low_x, corner.x); high_x = std::max(high_x, corner.x); low_z = std::min(low_z, corner.z); high_z = std::max(high_z, corner.z);
        }
        const auto& cells = forecast_->ball_cell[size_t(forecast_->frame_at(cut.close_ms))];
        uint32_t in = 0;
        for (uint32_t i = 0; i < forecast_->balls; ++i) { const int x = cells[i] % kN, z = cells[i] / kN; in += x >= low_x && x <= high_x && z >= low_z && z <= high_z; }
        const float area = float((high_x - low_x + 1) * (high_z - low_z + 1));
        return in == 0 ? std::min(area, float(open_count_)) : in == forecast_->balls ? std::max(float(cut.cells()), float(open_count_) - area) : float(cut.cells());
    }

    static float worth(float gain, int needed, int ms, float extra) {
        const float useful = std::min(gain, float(std::max(needed, 1)));
        return (useful + extra) / float(ms + 350);
    }

    // What a bonus is worth, in captured cells. Surprises are left where they are: half of them do harm.
    static float value_of(const GameState& s, size_t kind) {
        const BonusState& b = s.bonuses[kind];
        if (!b.visible || b.position.y > 0.02f) return 0;
        switch (BonusKind(kind)) {
        case BonusKind::Life: return 160;
        case BonusKind::Time: return s.time_left_ms < 30'000 ? 200 : 70;
        case BonusKind::Slow: return 70;
        case BonusKind::Score: return 60;
        case BonusKind::Accelerator: return 40;
        case BonusKind::Surprise: break;
        }
        return 0;
    }
    static constexpr int kBonusReach = 2; // cells; the original's limit is 2.24
    static float bonuses_on(const GameState& s, const Cut& cut) {
        float value = 0;
        for (size_t kind = 0; kind < kBonusCount; ++kind) {
            const float worth_it = value_of(s, kind);
            if (worth_it == 0) continue;
            const Cell at = s.bonuses[kind].cell;
            Cell a = cut.from;
            for (size_t leg = 0; leg < 3 && cut.length[leg]; ++leg) {
                const Cell b = a + cut.length[leg] * kStep[cut.direction[leg]];
                const int dx = at.x - std::clamp(at.x, std::min(a.x, b.x), std::max(a.x, b.x)), dz = at.z - std::clamp(at.z, std::min(a.z, b.z), std::max(a.z, b.z));
                if (dx * dx + dz * dz <= kBonusReach * kBonusReach) { value += worth_it; break; }
                a = b;
            }
        }
        return value;
    }
    // The best bonus that can be reached over filled ground, as a plan without a cut.
    bool find_bonus(const GameState& s, int last_tick, Cut& best) const {
        bool found = false;
        for (size_t kind = 0; kind < kBonusCount; ++kind) {
            const float value = value_of(s, kind);
            if (value == 0) continue;
            for (int tick = 0; tick <= std::min(last_tick, 45); ++tick) {
                bool there = false;
                for (int dz = -kBonusReach; dz <= kBonusReach && !there; ++dz) for (int dx = -kBonusReach; dx <= kBonusReach && !there; ++dx) {
                    const Cell c = s.bonuses[kind].cell + Cell{dx, dz};
                    if (dx * dx + dz * dz > kBonusReach * kBonusReach || !Ground::has(ground_->reach[size_t(tick)], c)) continue;
                    there = true;
                    const float score = worth(0, 1, tick * tick_ms_, value);
                    if (found && score <= best.score) continue;
                    best = {};
                    best.from = c; best.start_tick = tick; best.score = score; best.walk = true;
                    found = true;
                }
                if (there) break;
            }
        }
        return found;
    }

    bool chaser_allows(const GameState& s, const std::vector<Cell>& walk, const Cut& cut) const {
        if (!s.chaser.present) return true;
        float x = (s.chaser.position.x - kFirstCellCentre) * kCellsPerUnit, z = (s.chaser.position.z - kFirstCellCentre) * kCellsPerUnit;
        float straight_x = x, straight_z = z;
        const float vx = s.chaser.velocity_x * kCellsPerUnit, vz = s.chaser.velocity_z * kCellsPerUnit, speed = std::hypot(vx, vz);
        int ms = start_ms_;
        bool ok = true;
        const auto visit = [&](Cell c) {
            const float dx = float(c.x) - x, dz = float(c.z) - z, distance = std::max(0.01f, std::hypot(dx, dz)), way = speed * float(tick_ms_);
            x += dx / distance * way; z += dz / distance * way;
            straight_x += vx * float(tick_ms_); straight_z += vz * float(tick_ms_);
            ms += tick_ms_;
            if (s.chaser.position.y - kChaserSinkRate * float(ms) > kChaserLow) return;
            if (std::min(distance - way, std::hypot(float(c.x) - straight_x, float(c.z) - straight_z)) < kChaserReach + 0.6f) ok = false;
        };
        for (const Cell c : walk) visit(c);
        cut.each_cell(visit);
        return ok;
    }

    int extra_ms_at_start(const GameState& s, int waited_ms) const { // the first cell is entered at ground speed, which is low after a rest
        const float limit = std::max(s.player.speed_limit, 0.005f);
        const float speed = std::clamp(s.player.speed - 0.0002f * float(waited_ms), 0.0f, limit);
        return int(1 / std::min(limit, speed + kGroundSpeedUp * float(forecast_->frame_ms)) - 1 / limit);
    }
    int first_ms_of(const GameState& s, int start_tick, int waited_ticks) const { return start_ms_ + start_tick * tick_ms_ + tick_ms_ + extra_ms_at_start(s, waited_ticks * tick_ms_); }

    void decide_on_ground(const GameState& s) {
        const auto& p = s.player;
        in_flight_ = false;
        going_ = Stay;
        route_.clear();
        const int needed = s.required_cells - (s.filled_cells - s.initial_filled_cells);
        Ground& g = *ground_;
        g.compute_floor(s, tick_ms_);
        int last_tick = 0;
        for (const float margin : {0.8f, 0.45f, 0.15f}) {
            g.compute_dangers(s, *forecast_, start_ms_, tick_ms_, margin);
            last_tick = g.compute_reach(p.to);
            if (last_tick == Ground::kTicks) break;
        }
        if (has_plan_) {
            const int left = std::max(0, plan_.start_tick - std::max(1, int(clock_ms_ - plan_clock_ms_) / tick_ms_));
            has_plan_ = false;
            int arrival = -1;
            for (int k = left; k <= std::min(left + 3, last_tick); ++k) if (Ground::has(g.reach[size_t(k)], plan_.from)) { arrival = k; break; }
            if (arrival >= 0) {
                Cut cut = plan_;
                cut.start_tick = arrival;
                if (plan_.walk ? arrival > 0 : still_good(s, cut, arrival)) { plan_ = cut; has_plan_ = true; }
            }
        }
        if (!has_plan_) {
            has_plan_ = find_cut(s, needed, last_tick);
            if (Cut bonus; find_bonus(s, last_tick, bonus) && bonus.start_tick > 0 && (!has_plan_ || bonus.score > plan_.score)) { plan_ = bonus; has_plan_ = true; }
        }
        plan_clock_ms_ = clock_ms_;
        if (has_plan_) {
            const std::vector<Cell> way = g.way_to(plan_.from, plan_.start_tick);
            if (plan_.start_tick == 0) {
                going_ = plan_.direction[0];
                plan_.each_cell([&](Cell c) { route_.push_back(c); });
                route_.push_back(plan_.last() + kStep[plan_.last_direction()]);
            } else going_ = direction_to(p.to, way[1]);
            return;
        }
        // Nothing to do: go where it stays safe.
        const int tick = std::min(last_tick, 40);
        float best = -1e9f;
        Cell goal = p.to;
        for (int z = kPlayerMinimumCell; z <= kPlayerMaximumCell; ++z) for (int x = kPlayerMinimumCell; x <= kPlayerMaximumCell; ++x) {
            if (!Ground::has(g.reach[size_t(tick)], {x, z})) continue;
            float nearest = 30;
            for (uint32_t i = 0; i < s.mine_count; ++i) nearest = std::min(nearest, std::hypot(forecast_->mine[size_t(forecast_->frame_at(tick * tick_ms_))][i].x - float(x), forecast_->mine[size_t(forecast_->frame_at(tick * tick_ms_))][i].z - float(z)));
            if (s.chaser.present) nearest = std::min(nearest, std::hypot((s.chaser.position.x - kFirstCellCentre) * kCellsPerUnit - float(x), (s.chaser.position.z - kFirstCellCentre) * kCellsPerUnit - float(z)));
            const float value = std::min(nearest, 12.0f) - 0.1f * float(std::abs(x - p.to.x) + std::abs(z - p.to.z));
            if (value > best) { best = value; goal = {x, z}; }
        }
        if (tick > 0) going_ = direction_to(p.to, g.way_to(goal, tick)[1]);
    }

    bool still_good(const GameState& s, Cut& cut, int start_tick) const {
        bool ok = false;
        const Cut wanted = cut;
        search_from(wanted.from, wanted.direction[0], start_tick, first_ms_of(s, start_tick, waited(start_tick, wanted.from)), Forecast::kFrames, 1, wanted.length[2] > 0, [&](const Cut& found) {
            bool same = found.length == wanted.length;
            for (size_t leg = 1; leg < 3; ++leg) same = same && (!wanted.length[leg] || found.direction[leg] == wanted.direction[leg]);
            if (same) { cut = found; ok = true; }
        });
        if (!ok) return false;
        if (gain_of(cut, cut.close_ms) < 0.7f * planned_gain_) return false;
        cut.score = wanted.score;
        return chaser_allows(s, ground_->way_to(cut.from, start_tick), cut);
    }
    int waited(int start_tick, Cell from) const { // ticks on which the player rests at `from` before he leaves it
        int n = 0;
        while (n < start_tick && Ground::has(ground_->reach[size_t(start_tick - n - 1)], from)) ++n;
        return n;
    }

    bool find_cut(const GameState& s, int needed, int last_tick) {
        clear_candidates();
        const Ground& g = *ground_;
        const auto consider = [&](const Cut& cut) { add_candidate(s, needed, cut); };
        constexpr int kLongestWalk = 60;
        // A wide field has far more cuts than anybody needs, and a step must not take long.
        const int spacing = open_count_ > 2400 ? 4 : open_count_ > 1200 ? 2 : 1, stride = open_count_ > 2400 ? 4 : 3;
        for (int z = 0; z < kN; ++z) for (int x = 0; x < kN; ++x) {
            const Cell from{x, z};
            if (has(open_, from)) continue;
            for (int d = 0; d < 4; ++d) {
                const Cell next = from + kStep[d];
                if (!inside(next) || !has(open_, next) || (d % 2 ? x : z) % spacing) continue;
                int arrival = 0;
                while (arrival <= std::min(kLongestWalk, last_tick) && !Ground::has(g.reach[size_t(arrival)], from)) ++arrival;
                if (arrival > std::min(kLongestWalk, last_tick)) break;
                for (const int wait : {0, 6, 14, 26, 42}) {
                    const int start = arrival + wait;
                    if (start > last_tick || !Ground::has(g.reach[size_t(start)], from)) continue;
                    const bool even = ((x + z) & 1) == 0;
                    search_from(from, d, start, first_ms_of(s, start, wait), Forecast::kFrames, stride, wait <= 14 && (even || spacing > 1), consider);
                }
            }
        }
        return choose(s, needed, true);
    }

    static constexpr size_t kMeasured = 700;
    float lowest_score_ = 0;            // of the candidates that are still worth keeping
    static bool by_score(const Cut& a, const Cut& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.close_ms != b.close_ms) return a.close_ms < b.close_ms;
        return std::tuple(a.from.z, a.from.x, a.direction, a.length) < std::tuple(b.from.z, b.from.x, b.direction, b.length);
    }
    void clear_candidates() { candidates_.clear(); lowest_score_ = 0; }
    void add_candidate(const GameState& s, int needed, Cut cut) {
        cut.estimate = estimate_of(cut);
        cut.score = worth(cut.estimate, needed, cut.close_ms, bonuses_on(s, cut));
        if (cut.score < lowest_score_) return;
        candidates_.push_back(cut);
        if (candidates_.size() < 8 * kMeasured) return;
        std::nth_element(candidates_.begin(), candidates_.begin() + kMeasured, candidates_.end(), by_score);
        candidates_.resize(kMeasured + 1);
        lowest_score_ = candidates_.back().score;
    }

    // Measures the most promising candidates exactly and takes the best one.
    bool choose(const GameState& s, int needed, bool on_ground) {
        const size_t measured = std::min(candidates_.size(), kMeasured);
        std::partial_sort(candidates_.begin(), candidates_.begin() + long(measured), candidates_.end(), by_score);
        for (size_t i = 0; i < measured; ++i) {
            candidates_[i].estimate = float(gain_of(candidates_[i], candidates_[i].close_ms));
            candidates_[i].score = worth(candidates_[i].estimate, needed, candidates_[i].close_ms, bonuses_on(s, candidates_[i]));
        }
        std::sort(candidates_.begin(), candidates_.begin() + long(measured), by_score);
        for (size_t i = 0; i < std::min<size_t>(measured, 60); ++i) {
            const Cut& c = candidates_[i];
            if (!chaser_allows(s, on_ground ? ground_->way_to(c.from, c.start_tick) : std::vector<Cell>{}, c) || !safe_after(c)) continue;
            plan_ = c; planned_gain_ = c.estimate;
            return true;
        }
        return false;
    }
    // The player must not come down in front of a mine.
    bool safe_after(const Cut& cut) const {
        const int tick = (cut.close_ms - start_ms_) / tick_ms_;
        const Cell landing = cut.last() + kStep[cut.last_direction()];
        for (int k = 0; k <= 5; ++k) if (Ground::has(ground_->unsafe[size_t(std::min(tick + 1 + k, Ground::kTicks))], landing)) return false;
        return true;
    }

    void decide_in_flight(const GameState& s) {
        const auto& p = s.player;
        in_flight_ = true;
        has_plan_ = false;
        const int needed = s.required_cells - (s.filled_cells - s.initial_filled_cells);
        Ground& g = *ground_;
        g.compute_floor(s, tick_ms_);
        g.compute_dangers(s, *forecast_, start_ms_, tick_ms_, 0.3f);
        if (!inside(p.to) || !has(open_, p.to)) { going_ = Stay; route_.clear(); return; } // lands with this step
        // Follow the plan if it still closes in time.
        while (!route_.empty() && route_.front() != p.to) route_.erase(route_.begin());
        int limit = Forecast::kFrames;
        for (const TrailCell& t : s.all_trail()) limit = std::min(limit, forecast_->next_danger(t.cell_z * kN + t.cell_x, 1));
        const int here = std::min(limit, forecast_->next_danger(index_of(p.to), forecast_->frame_at(start_ms_)));
        const bool fire = burning(s);
        if (route_.size() >= 2 && !fire) {
            int lim = here, ms = start_ms_;
            bool ok = true;
            for (size_t i = 1; i < route_.size() && ok; ++i) {
                const Cell c = route_[i];
                ms += tick_ms_;
                if (!inside(c) || (!has(open_, c) && !has(solid_, c)) || has(trail_, c)) ok = false;
                else if (has(solid_, c)) { if (i + 1 < route_.size()) route_.resize(i + 1); }
                else {
                    if (i + 1 == route_.size()) { ok = false; break; } // the wall there is gone
                    lim = std::min(lim, forecast_->next_danger(index_of(c), forecast_->frame_at(ms)));
                    ok = !Ground::has(g.unsafe[size_t(std::min(int(i), Ground::kTicks))], c);
                }
            }
            if (ok && forecast_->frame_at(ms - tick_ms_) < lim) { going_ = direction_to(p.to, route_[1]); return; }
        }
        clear_candidates();
        const auto search = [&](int lim, auto&& consider) {
            for (int d = 0; d < 4; ++d) if (const Cell next = p.to + kStep[d]; inside(next) && !has(trail_, next) && next != p.from) search_from(p.to, d, 0, start_ms_ + tick_ms_, lim, 1, true, consider);
        };
        if (!fire) search(here, [&](const Cut& cut) { add_candidate(s, needed, cut); });
        if (candidates_.empty() || !choose(s, needed, false)) { // the trail will burn: be on the ground before the fire is here
            candidates_.clear();
            Cut quickest;
            int shortest = 1 << 20;
            for (int d = 0; d < 4; ++d) {
                for (int turn_at = 0; turn_at < 30; ++turn_at) for (int side = 0; side < 4; ++side) {
                    if (side == turned(d, 2) || (side == d && turn_at)) continue;
                    Cell c = p.to;
                    int n = 0;
                    bool ok = true;
                    for (;; ++n) {
                        c = c + kStep[n < turn_at ? d : side];
                        if (!inside(c) || has(trail_, c) || c == p.from || (!has(open_, c) && !has(solid_, c))) { ok = false; break; }
                        if (has(solid_, c)) break;
                    }
                    if (!ok || n >= shortest || (turn_at > n)) continue;
                    shortest = n;
                    quickest.from = p.to;
                    quickest.direction = {int8_t(turn_at ? d : side), int8_t(side), Stay};
                    quickest.length = {int8_t(turn_at ? turn_at : n), int8_t(turn_at ? n - turn_at : 0), 0};
                }
            }
            if (shortest == 1 << 20) { route_.clear(); return; }
            plan_ = quickest;
            if (s.lives <= 1) restart = fire && fire_wins(s, shortest);
        }
        route_ = {p.to};
        plan_.each_cell([&](Cell c) { route_.push_back(c); });
        const Cell end = plan_.last();
        route_.push_back(end + kStep[plan_.last_direction()]);
        going_ = direction_to(p.to, route_[1]);
    }
    bool fire_wins(const GameState& s, int cells_left) const { // the fire moves one cell in 17 ms towards the newest cell
        uint32_t newest = 0;
        for (uint32_t i = 0; i < s.trail_count; ++i) if (s.trail[i].burning) newest = i;
        return int(s.trail_count - 1 - newest) * 17 + 17 < start_ms_ + cells_left * tick_ms_ - (start_ms_ + cells_left * tick_ms_) * 17 / tick_ms_ + 17;
    }
    float planned_gain_ = 0;
    uint64_t plan_clock_ms_ = 0, clock_ms_ = 0;
};

Autopilot::Autopilot(int mode, bool then_the_next) : pilot_(std::make_unique<Pilot>()), mode_(mode), then_the_next_(then_the_next) {}
Autopilot::~Autopilot() = default;
Autopilot::Autopilot(Autopilot&&) noexcept = default;
Autopilot& Autopilot::operator=(Autopilot&&) noexcept = default;

// One press at a time: down, four steps, up, a pause.
void Autopilot::tap(std::vector<AutoKey>& out, uint32_t vk, uint64_t step, uint64_t pause) {
    if (held_ || step < wait_until_) return;
    out.push_back({vk, true});
    held_ = vk; release_at_ = step + 4; wait_until_ = release_at_ + pause;
    ++menu_step_;
}

std::vector<AutoKey> Autopilot::update(const GameState& s, uint64_t step) {
    std::vector<AutoKey> out;
    if (held_ && step >= release_at_) { out.push_back({held_, false}); held_ = 0; }
    if (s.screen != screen_) {
        screen_ = s.screen; screen_since_ = step; menu_step_ = 0;
        if (then_the_next_ && (screen_ == Screen::ModeComplete || screen_ == Screen::GameOver)) mode_ = (mode_ + 1) % 5;
    }
    std::array<bool, 4> want{};
    // Keys pressed while a menu fades are thrown away by the game, so nothing is sent then.
    if (s.takes_keys || s.screen == Screen::Play) switch (s.screen) {
    case Screen::MainMenu:
        if (s.menu_line > int(MainMenuLine::NewGame)) tap(out, Up, step, 12);
        else tap(out, Enter, step, 60);
        break;
    case Screen::GameSelect:
        if (s.menu_line >= 0 && s.menu_line != mode_) {
            if (menu_step_ > 24) refused_ = true; // the menu has no such line
            else tap(out, s.menu_line < mode_ ? Down : Up, step, 4);
        } else tap(out, Enter, step, 250);
        break;
    case Screen::Options: case Screen::Controls: case Screen::SaveGame: case Screen::LoadGame:
    case Screen::Help: case Screen::GameMenu: tap(out, Escape, step, 60); break;
    case Screen::HighScores: tap(out, Escape, step, 60); break; // gives up the entry of a name, then leaves the tables
    case Screen::Pause: case Screen::ModeComplete: tap(out, Enter, step, 60); break;
    case Screen::GameOver: if (step - screen_since_ > 400) tap(out, Enter, step, 60); break;
    case Screen::Play:
        if (!steering_) break;
        pilot_->steer(s, step);
        want = pilot_->keys;
        if (pilot_->restart) tap(out, Backspace, step, 60);
        break;
    default: break;
    }
    for (uint32_t k = 0; k < 4; ++k) if (want[k] != down_[k]) { out.push_back({Left + k, want[k]}); down_[k] = want[k]; }
    return out;
}
} // namespace airxonix
