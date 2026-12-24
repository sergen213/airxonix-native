#pragma once
#include "app/settings.h"
#include "launcher/services.h"

namespace airxonix::launcher {
enum class Route {
    Play,   // a usable installation: never show the wizard
    Repair, // the selected installation is there but damaged or unsupported
    Import, // nothing usable on this computer
};

enum class Condition {
    Good,        // also when files are gone that the game no longer needs, such as program.exe after the import
    Playable,    // it starts, but something is missing in it, for example the music
    Damaged,     // files the game needs are missing or changed; an import of ours can be repaired
    Unsupported, // another version of the game
};
Condition condition_of(const axy::installer::Validation&);
inline bool can_play(Condition c) { return c == Condition::Good || c == Condition::Playable; }

struct Startup {
    Route route = Route::Import;
    std::optional<axy::installer::Installation> installation;
    axy::installer::Validation validation;
    Condition condition() const { return installation ? condition_of(validation) : Condition::Damaged; }
    bool switched = false;                  // another installation than the configured one was picked
    std::filesystem::path missing;          // the configured directory, when it no longer exists
};

// Order: configured directory, earlier imports, copies of Wine and other programs, then an import of ours that needs
// repair. Stores a new choice in settings.game_dir; the caller saves.
Startup resolve_startup(const Services&, Settings&);

// The registry entry for a directory, or one made up from the validation when it is not registered.
axy::installer::Installation describe_installation(const Services&, const std::filesystem::path& game_dir, const axy::installer::Validation&);
} // namespace airxonix::launcher
