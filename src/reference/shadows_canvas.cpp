// The drawing engine, call by call, each from the state the original has at that moment. canvas_stream.cpp goes further: it
// compares whole pictures after the same sequence of calls, texture pages included.
#include <algorithm>
#include "reference/canvas_stream.h"
#include "reference/engine_access.h"
#include "reference/model_map.h"
#include "reference/shadows.h"

namespace airxonix::reference {
namespace {
constexpr uint32_t kGlintMesh = 0x4404c8;

// Low-level draws do not know which model they show; what calls them compares that.
const Checks kLooseMesh{.models = false, .picture_details = {.normals = false, .sites = false, .meshes = false}, .ignored = {}};

template <class T> std::span<const T> array_at(const Call& c, int pointer, size_t count) { return {&c.at<T>(pointer), count}; }

// Only the corners of digits that are drawn: those behind them keep what an earlier number left there.
void compare_number_mesh(Call& c, const Shadows::Original& original) {
    const engine::Mesh ours = c.game.panel.number_mesh(c.word(0), c.integer(1), c.number(2), c.number(3), c.number(4));
    engine::Mesh theirs;
    load_mesh(theirs, original());
    c.equal("corners", ours.vertices.size(), theirs.vertices.size());
    c.equal("digits", ours.polygons.size(), theirs.polygons.size());
    for (size_t i = 0; i < std::min({ours.vertices.size(), theirs.vertices.size(), ours.polygons.size() * 4}); ++i) {
        const engine::LitVertex &a = ours.vertices[i], &b = theirs.vertices[i];
        c.equal("x", a.position.x, b.position.x);
        c.equal("y", a.position.y, b.position.y);
        c.equal("z", a.position.z, b.position.z);
        c.equal("u", a.u, b.u);
        c.equal("v", a.v, b.v);
        c.equal("shade", a.shade, b.shade);
    }
    for (size_t i = 0; i < std::min(ours.polygons.size(), theirs.polygons.size()); ++i) c.equal("digit", ours.polygons[i].corners == theirs.polygons[i].corners, true);
}
} // namespace

void shadow_canvas(Shadows& s) {
    // ---- state ----
    s.add("SetRGB", 0x40bd10, [](Call& c) { c.game.canvas.set_colour(c.number(0), c.number(1), c.number(2)); });
    s.add("SaveRGB", 0x40bd40, [](Call& c) { c.game.canvas.save_colour(); });
    s.add("RestoreRGB", 0x40bd70, [](Call& c) { c.game.canvas.restore_colour(); });
    s.add("SetCamera", 0x40bda0, [](Call& c) { c.game.canvas.set_camera(c.vector(0), c.integer(3), c.integer(4), c.integer(5)); });
    s.add("CreateLight", 0x40ded0, [](Call& c) { c.game.canvas.set_light(engine::make_light(c.number(0), c.number(1), c.number(2), c.number(3))); });
    s.add("SetTexture", 0x4056b0, [](Call& c) { c.game.canvas.set_page(engine::Page(c.word(0))); });
    s.add("SetZFunc", 0x4056e0, [](Call& c) { c.game.canvas.set_depth_test(c.flag(0)); });
    s.add("SetBlend", 0x405720, [](Call& c) { c.game.canvas.set_additive(c.flag(0)); });
    s.add("SetParticularType", 0x40dc20, [](Call& c) { c.game.canvas.set_particle_style({c.number(0), c.number(1), c.number(2), c.number(3), c.word(4)}); });
    s.add("SetBlkSource", 0x405060, [](Call& c) { c.game.canvas.prepare_glint(c.number(0), c.number(1), c.number(2), c.number(3)); });
    s.add("SetBlkCamPos", 0x405270, [](Call& c) { c.game.canvas.set_glint_camera(c.vector(0)); });

    // ---- draws ----
    s.add("Clear", 0x405b70, [](Call& c) { c.game.canvas.clear(); });
    s.add("RenderObject", 0x40bea0, [](Call& c) {
        engine::Mesh mesh;
        load_mesh(mesh, c.word(0));
        // ProcessBlk calls it too, and records the glint itself.
        const bool glint = c.word(0) == guest_address(kGlintMesh);
        if (glint) EngineAccess::record_world(c.game.canvas, false);
        c.game.canvas.draw(c.caller, mesh, c.vector(1));
        if (glint) EngineAccess::record_world(c.game.canvas, true);
    }, kLooseMesh);
    s.add("RenderSquares", 0x40cd30, [](Call& c) { c.game.canvas.draw_squares(c.caller, 0, array_at<engine::LitVertex>(c, 0, c.word(4)), c.vector(1)); }, kLooseMesh);
    s.add("ProcessBlk", 0x405290, [](Call& c) { c.game.canvas.draw_glint(c.caller, c.vector(0), c.number(3)); }, kLooseMesh);
    s.add("ProcessParticular", 0x40dc70, [](Call& c) { c.game.canvas.draw_particles(c.caller, 0, array_at<engine::Particle>(c, 0, c.word(1)), lost_particles(c.caller)); }, kLooseMesh);
    s.add("ProcessFon", 0x40df20, [](Call& c) { c.game.canvas.draw_backdrop(c.caller, c.number(0), c.number(1), c.number(2), c.number(3), c.word(4)); });

    // ---- text ----
    s.add("InitTextSystem", 0x40b9f0, [](Call& c) {     // the translated editions have one set for all pages here
        const engine::CharacterSet& own = c.game.data->characters;
        c.game.text.set_up(own.own_page ? own : engine::CharacterSet{16, 6}, c.game.canvas.width(), c.game.canvas.height());
    });
    s.add("InitWideTextSystem", 0x40ba80, [](Call& c) { c.game.text.set_up({16, 10}, c.game.canvas.width(), c.game.canvas.height()); });
    s.add("TextCls", 0x40b9d0, [](Call& c) { c.game.text.clear(c.word(0)); });
    s.add("TextPrint", 0x40bb30, [](Call& c) { c.game.text.print({&c.at<char>(0), c.word(1)}, c.word(2), c.integer(3), c.integer(4)); });
    s.add("TextSetColor", 0x40bbc0, [](Call& c) { c.game.text.set_colour(c.word(0), c.integer(1), c.integer(2)); });
    s.add("TextSetStrColor", 0x40bb80, [](Call& c) { c.game.text.set_row_colour(c.word(0), c.integer(1)); });
    s.add("TextShow", 0x40bb10, [](Call& c) { c.game.text.draw(c.game.canvas, c.word(0)); });

    // ---- counter panel ----
    s.add("InitInfPanel", 0x40e110, [](Call& c) { c.game.panel.set_up({c.number(0), c.number(1), c.number(2), c.number(3), c.number(4), c.number(5)}); });
    s.add("AddInfPicture", 0x40e290, [](Call& c) {
        c.game.panel.add_picture({c.number(0), c.number(1), c.number(2), c.number(3), c.number(4), c.number(5), c.number(6), c.number(7)});
    });
    s.add("InitInfCounters", 0x40e280, [](Call& c) { c.game.panel.clear_counters(); });
    s.add("AddInfCounter", 0x40e3e0, [](Call& c) { c.game.panel.add_counter(c.word(0), c.integer(1), c.number(2), c.number(3), c.word(4)); });
    s.add("ShowInfPanel", 0x40e4b0, [](Call& c) { c.game.panel.draw(c.game.canvas); });
    s.add_custom("BuildNumberObject", 0x40e590, compare_number_mesh);
}
} // namespace airxonix::reference
