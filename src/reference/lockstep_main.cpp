// airxonix-lockstep: the whole native game beside the whole original, picture by picture. See README.
#include <cstdio>
#include <sstream>
#include "core/log.h"
#include "reference/lockstep.h"
#include "reference/play_arguments.h"

using namespace airxonix::reference;

int main(int argc, char** argv) {
    LockstepOptions o;
    for (int i = 1; i < argc; ++i) {
        if (read_play_argument(o.play, argc, argv, i)) continue;
        const std::string a = argv[i], value = i + 1 < argc ? argv[++i] : "";
        if (a == "--dump") o.dump = value;
        else if (a == "--ignore") { std::istringstream names(value); for (std::string n; std::getline(names, n, ',');) o.ignored.push_back(n); }
        else if (a == "--stop-after") o.differing_steps = uint32_t(std::stoul("0" + value));
        else if (a == "--without-pictures") { o.compare_pictures = false; i -= !value.empty(); }
        else { o.play.game_dir.clear(); break; }
    }
    if (o.play.game_dir.empty()) {
        std::printf("usage: airxonix-lockstep <folder with program.exe> %s\n                         [--dump folder] [--ignore fields] [--stop-after differing pictures] [--without-pictures]\n", kPlayUsage);
        return 2;
    }
    axy::log::set_level("warn");
    const LockstepResult r = run_lockstep(o);
    std::printf("compared %lu pictures with %lu draws, %lu single sounds, %lu changes of the player's files; %lu differ\n", r.steps, r.draws, r.sounds, r.file_changes, r.differing);
    if (!r.untouched.empty()) {
        std::printf("%zu variables were never written since the start and hold something else:", r.untouched.size());
        for (const Difference& d : r.untouched) std::printf(" %s", d.name.c_str());
        std::puts("");
    }
    if (!r.error.empty()) std::printf("failed: %s\n", r.error.c_str());
    std::fflush(stdout);
    std::_Exit(r.equal() ? 0 : 1);              // guest threads may still end
}
