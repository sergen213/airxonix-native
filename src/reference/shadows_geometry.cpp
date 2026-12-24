// Matrices, turning and lighting, the sine table, and every function that builds models.
#include <format>
#include "reference/adapter.h"
#include "game/models.h"
#include "reference/model_map.h"
#include "reference/shadows.h"

namespace airxonix::reference {
namespace {
using engine::Matrix;
using engine::Model;

// A function of the engine that changes one model, whether it is finished or still a part of another one.
template <class Native> void add_for_model(Shadows& s, const char* name, uint32_t address, Native native) {
    s.add_custom(name, address, [native](Call& c, const Shadows::Original& original) {
        Model ours = c.model(0);
        native(c, ours);
        original();
        compare_model("model", ours, c.word(0), c.differences(), true);
    });
}
void add_for_matrix(Shadows& s, const char* name, uint32_t address, void (Matrix::*turn)(int)) {
    s.add_custom(name, address, [turn](Call& c, const Shadows::Original& original) {
        Matrix ours = c.at<Matrix>(0);
        (ours.*turn)(c.integer(1));
        original();
        const Matrix& theirs = c.at<Matrix>(0);
        for (size_t i = 0; i < std::size(ours.r); ++i) c.equal(std::format("matrix.r[{}]", i), ours.r[i], theirs.r[i]);
        c.equal("matrix.scale", ours.scale, theirs.scale);
    });
}
// A function that builds models: the finished ones are compared, with corners, normals, textures, shades and polygons.
void add_builder(Shadows& s, const char* name, uint32_t address, std::vector<std::string_view> models) {
    s.add_custom(name, address, [models = std::move(models)](Call& c, const Shadows::Original& original_function) {
        game::Models ours = game::build_models(c.game.canvas.light(), c.game.high_quality, running_build()->id);
        original_function();
        for (const std::string_view wanted : models) {
            bool found = false;
            for (const ModelPlace& place : model_places()) {
                if (place.name != wanted && !place.name.starts_with(std::format("{}[", wanted))) continue;
                found = true;
                if (place.model) compare_model(place.name, *place.model(ours, place.index), original<uint32_t>(place.object), c.differences(), true);
                else compare_mesh(place.name, *place.plain(ours, place.index), guest_address(place.mesh), c.differences(), true);
            }
            if (!found) c.report(wanted, "not in the model map", "");
        }
    });
}
} // namespace

void shadow_geometry(Shadows& s) {
    s.add_custom("InitRenderBuffers", 0x40bbf0, [](Call& c, const Shadows::Original& original_function) {
        original_function();
        const auto* theirs = &original<engine::SineCosine>(0x537d5c);
        for (int i = 0; i < engine::kFullTurn; ++i) {
            c.equal(std::format("sine of {}", i), engine::sine_cosine(i).sine, theirs[i].sine);
            c.equal(std::format("cosine of {}", i), engine::sine_cosine(i).cosine, theirs[i].cosine);
        }
    });
    s.add("CreateLight", 0x40ded0, [](Call& c) { c.game.canvas.set_light(engine::make_light(c.number(0), c.number(1), c.number(2), c.number(3))); });
    s.add("BRLess", 0x408e10, [](Call& c) { return engine::is_nearer(c.number(0), c.number(1), c.number(2), c.number(3), c.number(4)); });

    add_for_matrix(s, "RotateMatrixX", 0x4012f0, &Matrix::rotate_x);
    add_for_matrix(s, "RotateMatrixY", 0x401380, &Matrix::rotate_y);
    add_for_matrix(s, "RotateMatrixZ", 0x401400, &Matrix::rotate_z);

    add_for_model(s, "RotateObjectX", 0x4011d0, [](Call& c, Model& m) { m.turn_x(c.number(1)); });
    add_for_model(s, "RotateObjectY", 0x401160, [](Call& c, Model& m) { m.turn_y(c.number(1)); });
    add_for_model(s, "RotateObjectZ", 0x401240, [](Call& c, Model& m) { m.turn_z(c.number(1)); });
    add_for_model(s, "RotateObjectByMatrix", 0x401490, [](Call& c, Model& m) { m.turn_by(c.at<Matrix>(1)); });
    add_for_model(s, "TransformObject", 0x401610, [](Call& c, Model& m) { m.transform(c.at<Matrix>(1), c.game.canvas.light()); });
    add_for_model(s, "LightObject", 0x401570, [](Call& c, Model& m) { m.light(c.game.canvas.light()); });

    add_builder(s, "build_border_and_background", 0x41dfe0, {"models.border", "models.background"});
    add_builder(s, "build_logo_meshes", 0x4203d0, {"models.logo"});
    add_builder(s, "build_menu_button_meshes", 0x4207c0, {"models.menu_buttons", "models.slider_rail"});
    add_builder(s, "build_player_meshes", 0x41e780, {"models.player_body", "models.player_rotor", "models.player_lamp"});
    add_builder(s, "build_trail_post_meshes", 0x41f3e0, {"models.trail_post", "models.burning_trail_post"});
    add_builder(s, "build_mine_mesh", 0x41ec50, {"models.mine"});
    add_builder(s, "build_chaser_meshes", 0x41ef80, {"models.chaser", "models.chaser_dome"});
    add_builder(s, "build_digger_meshes", 0x41f1d0, {"models.digger_body", "models.digger_spikes"});
    add_builder(s, "build_ball_meshes", 0x41f560, {"models.balls"});
    add_builder(s, "build_bonus_meshes", 0x41f750, {"models.bonuses"});
    add_builder(s, "build_bonus_label_meshes", 0x41ffd0, {"models.labels"});
    add_builder(s, "build_banner_meshes", 0x420170, {"models.banners"});
    add_builder(s, "build_ball_shadow_mesh", 0x420b70, {"models.ball_shadow"});

    s.add("scroll_background", 0x41df70, [](Call& c) { game::scroll_background(c.game.models, c.word(0)); });
    s.add("spin_player_rotor", 0x41ebf0, [](Call& c) { game::spin_player_rotor(c.game, c.number(0)); });
}
} // namespace airxonix::reference
