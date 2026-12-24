#pragma once
// One running game on a thread of its own: feeds it input step by step, records or replays that input, keeps checkpoints.
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include "app/input.h"
#include "app/replay.h"
#include "app/settings.h"
#include "app/timeline.h"
#include "presentation/autopilot.h"
#include "presentation/snapshot.h"
#include "audio/mixer.h"

namespace airxonix::game { struct Game; struct Setup; }
namespace airxonix {
class GameSound;
struct CustomLevel;
struct SessionOptions {
    Settings settings;
    std::filesystem::path save_dir, ghost_dir;
    bool scratch = false;                         // play with a copy of the profile that is thrown away: tests, benchmarks
    double aspect = 4.0 / 3.0;
    bool sound = true;
    std::optional<uint32_t> clock_start;          // decides which music comes first; empty = different every time, as in the original
    bool unlimited = false;                       // as fast as possible
    std::filesystem::path record_to;              // empty = no recording
    std::optional<Replay> replay;                 // play this instead of live input; runs in a scratch directory
    uint64_t fast_forward_to = 0;                 // replay step reached without waiting
    std::filesystem::path custom_level;
    uint64_t stop_after = 0;                      // steps; 0 = until the player leaves
    std::optional<int> autopilot_mode;            // the application plays this mode itself: self-test, benchmark
    bool autopilot_all_modes = false;             // and then the others: endurance
};
enum class Event : uint8_t { AreaCaptured, TrailHit, LifeLost, TimeOver, BonusTaken, LevelClear };

class Session {
public:
    explicit Session(SessionOptions);
    ~Session();
    bool start(std::string& error);               // reads the data and begins to play
    bool ended() const { return ended_; }         // the player left, the replay is over, or stop()
    // Any thread; later calls of the sound device's own functions wait for the audio thread only.
    void set_volumes(int master, int music, int effects);
    void set_audio_paused(bool);

    Timeline& timeline() { return timeline_; }
    InputQueue& input() { return input_; }
    double now_ms() const;                        // the clock input is stamped with
    // Asynchronous; the result arrives as a notice.
    void save_checkpoint() { request_ = 1; }
    void load_checkpoint() { request_ = 2; }
    bool practice() const { return options_.settings.practice; }
    bool replaying() const { return options_.replay.has_value(); }
    uint64_t replay_length() const { return options_.replay ? options_.replay->steps : 0; }
    uint64_t step() const { return step_; }
    std::string_view replay_status() const;       // "in sync", "diverged at step n"
    std::optional<uint64_t> diverged() const { const uint64_t d = diverged_; return d ? std::optional(d) : std::nullopt; }
    game::Game& game() { return *game_; }         // for tests and measurements; game thread, from on_step()
    uint64_t fingerprint() const;                 // of the game's state; game thread, from on_step()
    uint64_t hashes_checked() const { return hashes_checked_; }

    void on_step(std::function<void(const gfx::FramePtr&, uint64_t step)>); // game thread, every step
    void on_event(std::function<void(Event)>);    // game thread
    void on_notice(std::function<void(std::string)>);
    struct GhostPoint { uint32_t time_ms;     // of play in this attempt, pauses excluded
        gfx::Vec3 position; bool drawing; };
    using Ghost = std::vector<GhostPoint>;
    std::shared_ptr<const Ghost> ghost() const;   // the best earlier run of the level being played
    uint32_t attempt_ms() const { return attempt_ms_; }
    double input_age_ms() const { return input_age_; } // window event to delivery, last sampled
    // Ending: first let the game leave screens whose results it writes only afterwards, then stop() ends its thread. Both from
    // the main thread.
    void let_the_game_save();
    void stop();
    void end() { stopping_ = true; timeline_.close(); } // any thread, on_step() included; the game's thread ends on its own
    bool finish_recording(std::string& error);

    static std::string edition(const std::filesystem::path& game_dir); // identifies the build of the game

private:
    struct Checkpoint;
    bool open_scratch(std::string& error), open_profile(std::string& error);
    void begin_recording(const game::Setup&, const CustomLevel*);
    void run();                                   // the game thread
    bool present(std::shared_ptr<gfx::Frame>);    // false: the program is over
    void deliver_input(const GameState*);
    void check_hash();
    void answer_requests();
    void save_checkpoint_now(), load_checkpoint_now();
    void deliver(const InputEvent&);
    void compare(const GameState& before, const GameState& now);
    void track_ghost(const GameState& before, const GameState& now);
    void notice(std::string);
    void mark(const char* kind, int value);

    SessionOptions options_;
    Timeline timeline_;
    InputQueue input_;
    Replay recording_;
    bool recording_on_ = false;
    size_t next_event_ = 0, next_hash_ = 0;
    std::atomic<uint64_t> step_{0}, diverged_{0}, hashes_checked_{0};
    std::atomic<int> request_{0};
    std::atomic<double> input_age_{0};
    axy::audio::Mixer mixer_;                     // outlives sound_, whose buffer it plays
    std::shared_ptr<GameSound> sound_;
    std::unique_ptr<game::Game> game_;            // the game thread's own once it runs
    std::unique_ptr<Checkpoint> checkpoint_;
    std::thread thread_;
    std::atomic<bool> ended_{false}, stopping_{false};
    uint32_t step_ms_ = 8;
    gfx::FramePtr last_;
    mutable std::mutex mutex_;
    std::function<void(const gfx::FramePtr&, uint64_t)> step_hook_;
    std::optional<Autopilot> pilot_;
    std::function<void(Event)> event_;
    std::function<void(std::string)> notice_;
    std::shared_ptr<const Ghost> ghost_;
    Ghost track_;
    bool track_complete_ = false;                 // it began with the attempt
    std::atomic<uint32_t> attempt_ms_{0};
    int lock_ = -1;
    std::filesystem::path scratch_;
};
} // namespace airxonix
