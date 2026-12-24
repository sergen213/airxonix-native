#include "game/levels.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iterator>

namespace airxonix {
using namespace rules;
namespace {
int counted(const LevelRecord& r, bool hard) { return hard ? r.hard_ball_count : r.soft_ball_count; }
std::string place(float x, float z) { return std::format("({:.0f}, {:.0f})", std::floor(x), std::floor(z)); }
float distance_squared(FieldPoint a, FieldPoint b) { return (a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z); }
template <class F> void each_neighbour(size_t cell, F&& visit) {
    const int x = int(cell) % kFieldCells, z = int(cell) / kFieldCells;
    if (x > 0) visit(cell - 1);
    if (x + 1 < kFieldCells) visit(cell + 1);
    if (z > 0) visit(cell - size_t(kFieldCells));
    if (z + 1 < kFieldCells) visit(cell + size_t(kFieldCells));
}

// The program's own names are in the Windows code page of the edition's language.
std::string mode_name(std::string_view stored) {
    std::string out;
    for (const char c : stored) {
        switch (uint8_t(c)) {
        case 0: return out;
        case 0x8a: out += "Š"; break; case 0x9a: out += "š"; break; case 0x8e: out += "Ž"; break; case 0x9e: out += "ž"; break;
        case 0xc8: out += "Č"; break; case 0xe8: out += "č"; break; case 0xc6: out += "Ć"; break; case 0xe6: out += "ć"; break;
        case 0xd0: out += "Đ"; break; case 0xf0: out += "đ"; break;
        default: out += uint8_t(c) >= 0x20 && uint8_t(c) < 0x7f ? c : '?';
        }
    }
    return out;
}
} // namespace

std::vector<CampaignLevel> campaign_levels(const Campaign& c) {
    std::vector<CampaignLevel> out;
    for (uint32_t mode = 0; mode < c.modes.size(); ++mode)
        for (uint32_t i = 0; i < c.modes[mode].levels; ++i) out.push_back({mode, i + 1, c.modes[mode].first_record + i});
    return out;
}

Campaign read_campaign(const formats::PeImage& program, std::string& error) {
    const auto* resource = program.find("BIN", "SOUNDINF");
    if (!resource) { error = "the program has no level table"; return {}; }
    if (resource->data.size() < sizeof(LevelTable)) { error = std::format("the level table has {} bytes, {} are needed", resource->data.size(), sizeof(LevelTable)); return {}; }
    LevelTable table;
    std::memcpy(&table, resource->data.data(), sizeof table);
    if (table.mode_count == 0 || table.mode_count > kModeCapacity) { error = std::format("the level table names {} modes", table.mode_count); return {}; }
    Campaign c;
    uint32_t used = 0;
    for (uint32_t i = 0; i < table.mode_count; ++i) {
        const uint32_t count = table.level_counts[i], first = table.first_levels[i];
        if (count > kLevelTableCapacity || first > kLevelTableCapacity - count) { error = "the level table points outside itself"; return {}; }
        std::string name = mode_name({table.mode_names[i], kModeNameSize});
        while (!name.empty() && name.back() == ' ') name.pop_back();
        c.modes.push_back({std::move(name), count, first});
        used = std::max(used, first + count);
    }
    c.records.assign(table.levels, table.levels + used);
    return c;
}

void fill_border(CellSet& cells) {
    for (int i = 0; i < kFieldCells; ++i) for (const size_t c : {cell_index(i, 0), cell_index(i, kFieldCells - 1), cell_index(0, i), cell_index(kFieldCells - 1, i)}) cells.set(c);
}
void fill_obstacle(CellSet& cells, ObstacleShape shape, int centre_x, int centre_z, int half) {
    if (shape == ObstacleShape::Rectangle) {
        // The program does not clip: a rectangle that begins outside is left out, one that ends outside is refused by validate().
        if (centre_x < half || centre_z < half) return;
        for (int z = centre_z - half; z < std::min(centre_z + half, kFieldCells); ++z)
            for (int x = centre_x - half; x < std::min(centre_x + half, kFieldCells); ++x) cells.set(cell_index(x, z));
    } else if (shape == ObstacleShape::Circle) {
        for (int z = 1; z < kFieldCells - 1; ++z)
            for (int x = 1; x < kFieldCells - 1; ++x)
                if ((x - centre_x) * (x - centre_x) + (z - centre_z) * (z - centre_z) < half * half) cells.set(cell_index(x, z));
    }
}
bool is_empty_obstacle(const LevelRecord& r, int i) { return ObstacleShape(r.obstacle_shape[i]) == ObstacleShape::None; }
CellSet ground_at_start(const CustomLevel& level) {
    CellSet cells = level.filled_cells;
    fill_border(cells);
    const LevelRecord& r = level.record;
    for (int i = 0; i < kObstacles; ++i) fill_obstacle(cells, ObstacleShape(r.obstacle_shape[i]), r.obstacle_centre_x[i], r.obstacle_centre_z[i], r.obstacle_half_size[i]);
    return cells;
}

CustomLevel CustomLevel::blank() {
    CustomLevel l;
    l.record.ball_speed = 9;
    l.record.soft_ball_count = 2;
    l.record.mine_speed = 9;
    l.record.mine_count = 1;
    return l;
}
bool operator==(const CustomLevel& a, const CustomLevel& b) {
    return a.name == b.name && a.author == b.author && a.description == b.description && !std::memcmp(&a.record, &b.record, sizeof(LevelRecord))
        && a.filled_cells == b.filled_cells && a.ball_starts == b.ball_starts && a.player_start == b.player_start && a.time_limit == b.time_limit
        && a.required_percent == b.required_percent && a.first_bonus_delays == b.first_bonus_delays && a.environment == b.environment;
}

Regions find_regions(const CellSet& filled) {
    Regions r;
    std::vector<size_t> queue;
    for (size_t first = 0; first < size_t(kFieldArea); ++first) {
        if (filled[first] || r.number[first]) continue;
        const auto number = uint16_t(r.cells.size() + 1);
        const auto visit = [&](size_t cell) { if (!filled[cell] && !r.number[cell]) { r.number[cell] = number; queue.push_back(cell); } };
        queue.clear();
        visit(first);
        for (size_t i = 0; i < queue.size(); ++i) each_neighbour(queue[i], visit);
        r.cells.push_back(int(queue.size()));
    }
    return r;
}

FieldAnalysis analyse(const CustomLevel& level) {
    FieldAnalysis a;
    a.filled = ground_at_start(level);
    a.filled_count = int(a.filled.count());
    a.open_count = kFieldArea - a.filled_count;
    const LevelRecord& r = level.record;
    a.full_goal = a.open_count - r.soft_ball_count * kCellsPerSoftBall - r.hard_ball_count * kCellsPerHardBall - (r.digger_speed ? kCellsForDigger : 0);
    a.goal = a.full_goal > 0 ? std::max(1, int(int64_t(a.full_goal) * std::clamp(level.required_percent, 0, 100) / 100)) : 0;

    a.regions = find_regions(a.filled);

    // As place_balls (0x414230) tests a cell: nothing filled within four cells, the outermost rows and columns not looked at.
    constexpr int kReach = int(kBallClearance) - 1;
    for (int z = kFirstBallCell; z <= kLastBallCell; ++z)
        for (int x = kFirstBallCell; x <= kLastBallCell; ++x) {
            bool free = true;
            for (int dz = -kReach; free && dz <= kReach; ++dz)
                for (int dx = -kReach; free && dx <= kReach; ++dx)
                    free = float(dx * dx + dz * dz) >= kBallClearance * kBallClearance || !a.filled[cell_index(x + dx, z + dz)];
            if (free) a.ball_places.set(cell_index(x, z));
        }
    return a;
}

namespace {
class Checker {
public:
    explicit Checker(const CustomLevel& level) : level_(level), r_(level.record) {}
    std::vector<Problem> run() {
        obstacles();
        enemies();
        if (playable(out_)) { // the map means nothing while obstacles or counts are out of range
            field_ = analyse(level_);
            ground();
            balls();
            player();
        }
        rest();
        std::ranges::stable_sort(out_, std::ranges::greater{}, &Problem::severity);
        return std::move(out_);
    }

private:
    using Where = std::optional<FieldPoint>;
    void add(Severity s, const char* code, std::string text, Where where = {}) { out_.push_back({s, code, std::move(text), where}); }
    void error(const char* code, std::string text, Where where = {}) { add(Severity::Error, code, std::move(text), where); }
    void warn(const char* code, std::string text, Where where = {}) { add(Severity::Warning, code, std::move(text), where); }

    void obstacles() {
        for (int i = 0; i < kObstacles; ++i) {
            if (is_empty_obstacle(r_, i)) continue;
            const int x = r_.obstacle_centre_x[i], z = r_.obstacle_centre_z[i], half = r_.obstacle_half_size[i];
            const auto shape = ObstacleShape(r_.obstacle_shape[i]);
            const Where centre = FieldPoint{float(x), float(z)};
            if (shape != ObstacleShape::Rectangle && shape != ObstacleShape::Circle) error("obstacle", std::format("Obstacle {} has an unknown shape.", i + 1));
            else if (half < 1 || half > kFieldCells) error("obstacle", std::format("Obstacle {} has the size {}; 1 to {} are possible.", i + 1, half, kFieldCells), centre);
            else if (x < 0 || z < 0 || x > kFieldCells || z > kFieldCells) error("obstacle", std::format("Obstacle {} has its centre outside the field.", i + 1), centre);
            else if (shape == ObstacleShape::Rectangle && (x < half || z < half || x + half > kFieldCells || z + half > kFieldCells))
                error("obstacle", std::format("Rectangle {} reaches over the edge; the game would write outside the field.", i + 1), centre);
        }
    }

    void enemies() {
        const int balls = r_.soft_ball_count + r_.hard_ball_count;
        if (r_.soft_ball_count < 0 || r_.hard_ball_count < 0 || r_.mine_count < 0) error("count", "A number of enemies is negative.");
        if (balls > int(kBallCapacity)) error("count", std::format("{} balls: the game has room for {}.", balls, kBallCapacity));
        if (r_.mine_count > int(kMineCapacity)) error("count", std::format("{} mines: the game has room for {}.", r_.mine_count, kMineCapacity));
        const auto runner = [&](const char* what, int count, int speed) {
            if (count > 0 && speed < 1) error("speed", std::format("The {} need a speed of at least 1; without one the game cannot work out their direction.", what));
            else if (count > 0 && speed > kPlayerCellsPerSecond) warn("speed", std::format("The {} are faster than the player ({} cells per second).", what, kPlayerCellsPerSecond));
        };
        runner("balls", balls, r_.ball_speed);
        runner("mines", r_.mine_count, r_.mine_speed);
        const auto rover = [&](const char* what, int speed) {
            if (speed < 0) error("speed", std::format("The speed of the {} is negative.", what));
            else if (float(speed) * kRoverSpeedUnit >= float(kPlayerCellsPerSecond)) warn("speed", std::format("The {} is as fast as the player, who cannot get away.", what));
        };
        rover("chaser", r_.chaser_speed);
        rover("digger", r_.digger_speed);
    }

    void ground() {
        if (!field_.open_count) { error("no-open-area", "There is no open ground to capture."); return; }
        if (field_.full_goal < 1) error("goal", std::format("The open ground of {} cells is too small for these enemies: nothing is left to capture.", field_.open_count));
        else if (field_.full_goal < 400) warn("goal", std::format("Only {} cells have to be captured.", field_.goal));
        if (level_.required_percent < 1 || level_.required_percent > 100) error("percent", "The required part must be 1 to 100 percent.");
    }

    void balls() {
        const auto& starts = level_.ball_starts;
        std::vector<bool> guarded(field_.regions.cells.size() + 1);
        bool good = true;
        for (const bool hard : {false, true}) {
            const auto given = std::ranges::count(starts, hard, &BallStart::hard);
            if (given > counted(r_, hard)) { good = false; error("ball-starts", std::format("{} places for {} {} balls.", given, counted(r_, hard), hard ? "hard" : "soft")); }
        }
        for (size_t i = 0; i < starts.size(); ++i) {
            const FieldPoint p = starts[i].at;
            if (!std::isfinite(starts[i].heading)) { good = false; error("ball-start", "A ball has no direction.", p); continue; }
            const int x = int(std::floor(p.x)), z = int(std::floor(p.z));
            bool room = std::isfinite(p.x) && std::isfinite(p.z);
            for (int dz = -1; room && dz <= 1; ++dz)
                for (int dx = -1; room && dx <= 1; ++dx) room = on_field(x + dx, z + dz) && !field_.filled[cell_index(x + dx, z + dz)];
            if (!room) { good = false; error("ball-start", std::format("The ball at {} needs open ground in its cell and the eight around it.", place(p.x, p.z)), p); continue; }
            guarded[field_.regions.number[cell_index(x, z)]] = true;
            for (size_t k = 0; k < i; ++k)
                if (distance_squared(p, starts[k].at) < kBallContact * kBallContact) { warn("overlap", std::format("Two balls touch at {} and push each other at once.", place(p.x, p.z)), p); break; }
            const float quarter = std::abs(std::remainder(starts[i].heading, 90.f));
            if (quarter < 1) warn("straight-ball", std::format("The ball at {} runs to and fro on one line.", place(p.x, p.z)), p);
        }
        const int all = r_.soft_ball_count + r_.hard_ball_count;
        if (all == 0) { warn("no-ball", r_.digger_speed ? "There is no ball; only the digger keeps ground open." : "There is no ball: the first line captures everything."); return; }
        if (!good) return;
        if (starts.size() < size_t(all)) {
            // The game draws places without end until one is free. Every ball placed before blocks at most the cells nearer
            // than kBallSpacing, so this much room is enough whatever it draws.
            constexpr int kBlocked = 69; // whole cells nearer than 5
            const auto places = int(field_.ball_places.count());
            if (places <= (all - 1) * kBlocked)
                error("no-room", std::format("The game places {} balls at random and needs more than {} cells with 4 cells of open ground around them; there are {}. Give every ball a place, or open more ground.", all - int(starts.size()), (all - 1) * kBlocked, places));
            return;
        }
        int unguarded = 0;
        Where example;
        for (size_t i = 0; i < size_t(kFieldArea); ++i)
            if (const auto n = field_.regions.number[i]; n && !guarded[n]) { ++unguarded; if (!example) example = FieldPoint{float(i % size_t(kFieldCells)) + 0.5f, float(i / size_t(kFieldCells)) + 0.5f}; }
        if (unguarded && !r_.digger_speed) add(Severity::Info, "no-ball-region", std::format("{} cells lie in closed areas without a ball; the first line captures them.", unguarded), example);
    }

    void player() {
        if (!level_.player_start) return;
        const auto [x, z] = *level_.player_start;
        const Where at = FieldPoint{float(x) + 0.5f, float(z) + 0.5f};
        if (x < kPlayerMinimumCell || z < kPlayerMinimumCell || x > kPlayerMaximumCell || z > kPlayerMaximumCell) error("start", "The start is too far outside the field.");
        else if (on_field(x, z) && !field_.filled[cell_index(x, z)]) error("start", std::format("The start at {} is on open ground; the player must begin on filled ground.", place(float(x), float(z))), at);
    }

    void rest() {
        if (level_.time_limit < kMinimumTimeLimit || level_.time_limit > kMaximumTimeLimit) error("time-limit", std::format("The time must be {} to {}.", kMinimumTimeLimit, kMaximumTimeLimit));
        for (const int d : level_.first_bonus_delays)
            if (d != 0 && (d < kMinimumBonusDelay || d > kMaximumBonusDelay)) { error("bonus", std::format("The first bonuses must come after {} to {} ms, or 0 for a time drawn by the game.", kMinimumBonusDelay, kMaximumBonusDelay)); break; }
        if (level_.environment < 0 || level_.environment > kEnvironments) error("environment", std::format("The game has {} sets of pictures.", kEnvironments));
        if (level_.name.empty()) warn("name", "The level has no name.");
    }

    const CustomLevel& level_;
    const LevelRecord& r_;
    FieldAnalysis field_;
    std::vector<Problem> out_;
};
} // namespace

std::vector<Problem> validate(const CustomLevel& level) { return Checker(level).run(); }
bool playable(std::span<const Problem> list) {
    return std::ranges::none_of(list, [](const Problem& p) { return p.severity == Severity::Error; });
}
bool copies_original(const CustomLevel& level, std::span<const LevelRecord> originals) {
    const CellSet ground = ground_at_start(level);
    CellSet border;
    fill_border(border);
    const auto numbers = [](const LevelRecord& r) { return std::array{r.ball_speed, r.soft_ball_count, r.hard_ball_count, r.mine_speed, r.mine_count, r.chaser_speed, r.digger_speed}; };
    return std::ranges::any_of(originals, [&](const LevelRecord& o) {
        CustomLevel original;
        original.record = o;
        return ground == ground_at_start(original) && (ground != border || numbers(level.record) == numbers(o));
    });
}
} // namespace airxonix
