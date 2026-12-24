// airxonix-canvas-stream: every drawing call of the running original, repeated on the native engine; whole pictures and the
// texture pages are compared to the last bit. Takes the arguments of airxonix-shadow that say how to play.
#include <cstdio>
#include <cstdlib>
#include "core/log.h"
#include "reference/canvas_stream.h"
#include "reference/play_arguments.h"

using namespace airxonix;
using namespace airxonix::reference;

int main(int argc, char** argv) {
    PlayOptions play;
    for (int i = 1; i < argc; ++i)
        if (!read_play_argument(play, argc, argv, i)) { play.game_dir.clear(); break; }
    if (play.game_dir.empty()) { std::printf("usage: airxonix-canvas-stream <folder with program.exe> %s\n", kPlayUsage); return 2; }
    axy::log::set_level("warn");

    OriginalPlayer player(play);
    player.before_start = [&] { watch_canvas({.height = play.height, .aspect = play.aspect, .blending = play.high_quality}); };
    player.on_step = [](const Step& s) { compare_canvas_picture(s.frame); };
    std::string error;
    const bool played = player.play(error);

    const CanvasReport& r = canvas_report();
    std::printf("%lu pictures, %lu equal\n"
                "calls: %lu objects, %lu blocks of squares, %lu groups of particles, %lu glints, %lu backdrops, %lu texts, %lu panels, %lu level numbers, %lu sets of textures\n"
                "compared: %lu exact vertices, %lu exact indices, %lu world vertices (%lu averaged normals of an earlier shape)\n",
                r.pictures, r.equal_pictures, r.objects, r.squares, r.particles, r.glints, r.backdrops, r.texts, r.panels, r.number_meshes, r.uploads,
                r.exact_vertices, r.exact_indices, r.world_vertices, r.other_normals);
    for (const std::string& d : r.differences) std::printf("  %s\n", d.c_str());
    if (!played) std::printf("failed: %s\n", error.c_str());
    std::fflush(stdout);
    std::_Exit(!played || r.equal_pictures != r.pictures || !r.differences.empty()); // guest threads may still end
}
