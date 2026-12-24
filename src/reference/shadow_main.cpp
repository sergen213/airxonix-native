// airxonix-shadow: runs native functions beside the original's and compares everything they do. See README.
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>
#include "data/music_files.h"
#include "core/log.h"
#include "reference/state_hash.h"
#include "reference/original_player.h"
#include "reference/play_arguments.h"
#include "reference/shadows.h"

using namespace airxonix;
using namespace airxonix::reference;
namespace {
int usage() {
    std::printf("usage: airxonix-shadow <folder with program.exe> [--only names] %s\n                       [--reports n] [--lines n] [--self-check] [--plain] | --list\n", kPlayUsage);
    return 2;
}
} // namespace

int main(int argc, char** argv) {
    PlayOptions play;
    Shadows shadows;
    std::vector<std::string> only;
    bool list = false, self_check = false, plain = false;
    for (int i = 1; i < argc; ++i) {
        if (read_play_argument(play, argc, argv, i)) continue;
        const std::string a = argv[i];
        const auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--only") { std::istringstream names(value()); for (std::string n; std::getline(names, n, ',');) only.push_back(n); }
        else if (a == "--reports") shadows.reports_per_function = uint32_t(std::atoi(value()));
        else if (a == "--lines") shadows.lines_per_report = uint32_t(std::atoi(value()));
        else if (a == "--self-check") self_check = true;
        else if (a == "--plain") plain = true;          // the original alone, to see that watching does not change it
        else if (a == "--list") list = true;
        else return usage();
    }
    if (self_check) shadow_harness(shadows); else shadow_all(shadows);
    if (list) { for (const std::string& n : shadows.names()) std::puts(n.c_str()); return 0; }
    if (play.game_dir.empty()) return usage();
    for (const std::string& n : only) {
        if (!shadows.knows(n)) { std::printf("no function or package is registered as %s; see --list\n", n.c_str()); return 2; }
        shadows.select(n);
    }
    axy::log::set_level("warn");
    std::string error;
    shadows.set_music(std::make_shared<data::MusicFiles>(play.game_dir));
    shadows.set_data(data::extract(play.game_dir, error));
    if (!error.empty()) std::printf("the user's data was not extracted, functions that need it will differ: %s\n", error.c_str());
    shadows.set_engine_shape({.height = play.height, .aspect = play.aspect, .blending = play.high_quality, .screen_border = play.screen_border});

    uint64_t hash = 0;
    OriginalPlayer player(play);
    player.before_start = [&] {
        for (const std::string& name : unmapped_fields()) std::printf("no address in this build: %s\n", name.c_str());
        if (!plain) shadows.install();
    };
    player.on_step = [&](const Step& s) {
        hash = state_hash();
        shadows.at_step(s.number + 1, s.state ? screen_name(s.state->screen) : "start");
    };
    const bool played = player.play(error);
    std::printf("\nplayed %lu steps\nstate %016lx\n%-40s %12s %10s\n", player.steps(), hash, "function", "calls", "different");
    int never = 0;
    for (const Outcome& o : shadows.outcomes()) {
        std::printf("%-40s %12lu %10lu%s\n", o.name.c_str(), o.calls, o.different, !o.hooked ? "  NOT HOOKED" : !o.calls ? "  NEVER CALLED" : "");
        never += !o.calls;
    }
    if (!played) std::printf("failed: %s\n", error.c_str());
    std::fflush(stdout);
    std::_Exit(!played || shadows.different() ? 1 : never && !only.empty() ? 3 : 0); // guest threads may still end
}
