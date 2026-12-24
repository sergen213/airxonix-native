#pragma once
// One picture of the game with everything Enhanced needs to draw it: the step before, and the states of the last seconds, from
// which the presentation derives waves, sparks and light that are still visible. Written by airxonix-trace, read by airxonix-render.
//   x.frame            the picture itself, see gfx/frame_io.h
//   x.previous.frame   the step before; may be missing
//   x.states           the game's state after each of the last steps, the picture's own last; may be missing
// Like frame files they hold the user's original data: private.
#include <deque>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include "gfx/frame.h"
#include "presentation/snapshot.h"

namespace airxonix {
struct Moment {
    gfx::FramePtr previous, current;
    std::vector<gfx::FramePtr> history;                 // empty pictures that carry tick and state, oldest first, ends before `current`
};
class MomentKeeper {                                    // keeps what a moment needs while the game runs; shares, never copies
public:
    void add(const gfx::FramePtr&);
    Moment now() const { return {previous_, current_, {history_.begin(), history_.end()}}; }
private:
    static constexpr size_t kSteps = 340;               // longer than the longest effect of the presentation
    gfx::FramePtr previous_, current_;
    std::deque<gfx::FramePtr> history_;
};
bool save_moment(const Moment&, const std::filesystem::path& frame_file, std::string& error);
std::optional<Moment> load_moment(const std::filesystem::path& frame_file, std::string& error);
} // namespace airxonix
