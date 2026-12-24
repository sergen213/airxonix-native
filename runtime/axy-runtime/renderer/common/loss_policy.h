#pragma once
// What to do when the graphics device is lost. Every reset can take the user's desktop with it, so the same picture is not
// tried for ever: once again as it was, then with the Classic pipeline only, then not at all.
namespace axy::render {
enum class AfterLoss { Restart, RestartClassic, GiveUp };
class LossPolicy {
public:
    static constexpr double kForget = 300;      // seconds without a loss after which the first one no longer counts
    AfterLoss lost(double now) {
        const bool again = seen_ && now - last_ < kForget;
        seen_ = true;
        last_ = now;
        if (classic_) return AfterLoss::GiveUp;
        classic_ = again;
        return again ? AfterLoss::RestartClassic : AfterLoss::Restart;
    }
    bool classic_only() const { return classic_; }

private:
    double last_ = 0;
    bool seen_ = false, classic_ = false;
};
} // namespace axy::render
