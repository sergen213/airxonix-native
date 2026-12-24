#pragma once
// AirXonix. One Game is one running program: feed it input, call step(), get a picture. It needs nothing but the data it is
// given: no window, no loudspeaker, no clock of its own. A checkpoint is a copy.
#include <memory>
#include <optional>
#include <string>
#include "data/game_data.h"
#include "engine/canvas.h"
#include "engine/clock.h"
#include "engine/keys.h"
#include "engine/panel.h"
#include "engine/random.h"
#include "engine/sound.h"
#include "engine/text.h"
#include "engine/textures.h"
#include "game/draw_site.h"
#include "game/flow.h"
#include "game/models.h"
#include "game/resources.h"
#include "game/simulation.h"
#include "game/world.h"

namespace airxonix { struct CustomLevel; }
namespace airxonix::game {
// Where gameinf.bin and hscore.bin live. Whole files; an empty optional when a file does not exist.
class ProfileFiles {
public:
    virtual ~ProfileFiles() = default;
    virtual std::optional<std::string> read(const char* name) = 0;
    virtual void write(const char* name, std::string_view contents) = 0;
};
struct Setup {
    std::shared_ptr<const data::GameData> data;
    std::shared_ptr<ProfileFiles> files;
    std::shared_ptr<engine::MusicSource> music;
    std::shared_ptr<engine::SoundOutput> sound_output;      // may be empty
    engine::Canvas::Shape screen;
    bool high_quality = true;                               // more corners and particles; changes the random numbers
    uint32_t clock_start = 60'000;                          // decides how many random numbers are thrown away at the start
};
// The session around the levels.
struct Progress {
    int mode = 0;                                           // group of levels; -1 = the choice was left
    int restarts_left = 0;
    bool start_again = false, resume = false;
    uint32_t resumed_level = 0;                             // from 0
    int resumed_score = 0, resumed_lives = 0;
};

struct Game {
    Game() = default;                                       // an empty program, whose state a test fills in
    explicit Game(const Setup&);                            // the start of the program, up to the main menu
    // One turn of the loop the game is in, up to the end of its picture. `elapsed_ms`: how long the picture before it was
    // shown, 0 for the first one. Returns nullptr when the player has left the program.
    std::shared_ptr<axy::gfx::Frame> step(uint32_t elapsed_ms);
    Shown shown() const { return shown_now(flow); }         // what the last picture shows

    std::shared_ptr<const data::GameData> data;
    std::shared_ptr<ProfileFiles> files;
    bool high_quality = true;

    // ---- the engine ----
    engine::Random random;
    engine::Clock clock;
    engine::Keys keys;
    engine::Canvas canvas;
    engine::TexturePages textures;
    engine::TextScreen text;
    engine::Panel panel;
    engine::SoundBoard sound;

    // ---- the game ----
    World world;
    Models models;
    Resources resources;
    GameOptions options{};                                  // gameinf.bin
    HighScoreFile high_scores{};                            // hscore.bin
    MenuScenery menu;
    Progress progress;
    Flow flow;

    std::shared_ptr<const CustomLevel> custom_level;        // takes the place of the first level of the chosen group
};
// Every screen begins its pictures with this. What happened to the keys since the last picture arrives here, after the screen
// has asked for them: a key counts one picture late, as in the original.
void begin_picture(Game&);
} // namespace airxonix::game
