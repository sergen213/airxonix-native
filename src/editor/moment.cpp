#include "editor/moment.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <ranges>
#include <type_traits>
#include <utility>
#include "gfx/frame_io.h"

namespace fs = std::filesystem;
namespace airxonix {
namespace {
constexpr char kMagic[8] = {'A', 'X', 'X', 'S', 'T', 'A', 'T', '1'};
constexpr uint32_t kMostStates = 100'000;
static_assert(std::is_trivially_copyable_v<GameState>); // written as it lies in memory: these files live as long as one inspection
struct Step { uint64_t tick = 0; uint32_t step_ms = 0; uint32_t discontinuity = 0; };

fs::path beside(const fs::path& frame_file, const char* ending) { return frame_file.parent_path() / (frame_file.stem().string() + ending); }
gfx::FramePtr state_only(const gfx::Frame& f) {
    auto stub = std::make_shared<gfx::Frame>();
    stub->tick = f.tick; stub->step_ms = f.step_ms; stub->discontinuity = f.discontinuity; stub->game = f.game;
    return stub;
}
bool sane(const GameState& s) { // counts and names that are used as indexes
    return s.screen <= Screen::Closing && s.ball_count <= s.balls.size() && s.mine_count <= s.mines.size() && s.trail_count <= s.trail.size()
        && std::ranges::all_of(s.all_balls(), [](const BallState& b) { return b.kind <= BallKind::HardSecond; });
}
} // namespace

void MomentKeeper::add(const gfx::FramePtr& f) {
    if (current_) history_.push_back(state_only(*current_));
    if (history_.size() > kSteps) history_.pop_front();
    previous_ = std::exchange(current_, f);
}

bool save_moment(const Moment& m, const fs::path& file, std::string& error) {
    const fs::path previous = beside(file, ".previous.frame"), states = beside(file, ".states");
    std::error_code ec;
    fs::remove(previous, ec);                           // of another picture with the same name
    fs::remove(states, ec);
    bool good = m.current && gfx::save_frame(*m.current, file) && (!m.previous || gfx::save_frame(*m.previous, previous));
    if (good && m.current->game) {
        std::ofstream out(states, std::ios::binary);
        out.write(kMagic, sizeof kMagic);
        const auto put = [&](const auto& v) { out.write(reinterpret_cast<const char*>(&v), sizeof v); };
        const auto put_step = [&](const gfx::Frame& f) { if (const GameState* s = state_of(&f)) { put(Step{f.tick, f.step_ms, f.discontinuity}); put(*s); } };
        put(uint32_t(sizeof(GameState)));
        for (const auto& f : m.history) put_step(*f);
        put_step(*m.current);
        good = bool(out.flush());
    }
    if (!good) error = "cannot write " + file.string();
    return good;
}

std::optional<Moment> load_moment(const fs::path& file, std::string& error) {
    const std::shared_ptr<gfx::Frame> current = gfx::load_frame(file, error);
    if (!current) return std::nullopt;
    Moment m;
    std::ifstream in(beside(file, ".states"), std::ios::binary);
    char magic[8]{};
    uint32_t size = 0;
    if (in.read(magic, sizeof magic) && !std::memcmp(magic, kMagic, sizeof kMagic) && in.read(reinterpret_cast<char*>(&size), 4) && size == sizeof(GameState)) {
        Step step;
        auto state = std::make_shared<GameState>();
        while (m.history.size() < kMostStates && in.read(reinterpret_cast<char*>(&step), sizeof step) && in.read(reinterpret_cast<char*>(state.get()), sizeof(GameState))) {
            if (!sane(*state)) { error = file.string() + " belongs to a damaged file of states"; return std::nullopt; }
            auto stub = std::make_shared<gfx::Frame>();
            stub->tick = step.tick; stub->step_ms = step.step_ms; stub->discontinuity = step.discontinuity; stub->game = state;
            m.history.push_back(std::move(stub));
            state = std::make_shared<GameState>();
        }
        if (!m.history.empty() && m.history.back()->tick == current->tick) { current->game = m.history.back()->game; m.history.pop_back(); }
        else m.history.clear();                         // of another picture
    }
    std::string none;
    if (const auto previous = current->game ? gfx::load_frame(beside(file, ".previous.frame"), none) : nullptr; previous && !m.history.empty() && m.history.back()->tick == previous->tick) {
        previous->game = m.history.back()->game;
        m.previous = previous;
    }
    m.current = current;
    return m;
}
} // namespace airxonix
