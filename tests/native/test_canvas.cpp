#include <gtest/gtest.h>
#include <array>
#include "engine/canvas.h"

using namespace airxonix::engine;
using axy::gfx::Kind;
using axy::gfx::OrderItem;
namespace {
constexpr Vector kOrigin{0, 0, 0};
Canvas canvas_for(double aspect = 4.0 / 3.0, bool record_world = true) {
    Canvas c({.height = 960, .aspect = aspect, .record_world = record_world});
    c.set_colour(255, 128, 0);
    c.set_camera(kOrigin, 0, 0, 0);         // looks along +z, +y is up
    return c;
}
// A square in the plane at `z` that faces the camera, or its back.
Mesh square(float left, float bottom, float size, float z, bool facing = true) {
    Mesh m;
    m.vertices = {{{left, bottom, z}, 0, 1, 1}, {{left, bottom + size, z}, 0, 0, 1}, {{left + size, bottom + size, z}, 1, 0, 1}, {{left + size, bottom, z}, 1, 1, 1}};
    m.polygons = {facing ? Polygon{{0, 1, 2, 3}, 4} : Polygon{{3, 2, 1, 0}, 4}};
    return m;
}
double area(const axy::gfx::Frame& f) {     // of all triangles, in pixels
    double sum = 0;
    for (const auto& d : f.tl_draws)
        for (uint32_t i = d.first_index; i < d.first_index + d.index_count; i += 3) {
            const auto &a = f.tl_vertices[d.first_vertex + f.tl_indices[i]], &b = f.tl_vertices[d.first_vertex + f.tl_indices[i + 1]], &c = f.tl_vertices[d.first_vertex + f.tl_indices[i + 2]];
            sum += std::abs(double(b.x - a.x) * (c.y - a.y) - double(c.x - a.x) * (b.y - a.y)) / 2;
        }
    return sum;
}
} // namespace

TEST(Canvas, projects_colours_and_keeps_the_distance_as_depth) {
    Canvas c = canvas_for();
    c.draw(7, square(0, 0, 1, 2), kOrigin);
    const auto f = c.end_picture();
    ASSERT_EQ(f->tl_vertices.size(), 4u);
    const auto& far_corner = f->tl_vertices[2];
    EXPECT_EQ(far_corner.x, 640 + 320);
    EXPECT_EQ(far_corner.y, 480 - 320);
    EXPECT_EQ(far_corner.z, 2);
    EXPECT_EQ(far_corner.rhw, 0.5f);
    EXPECT_EQ(far_corner.color, 0xff8000u);
    EXPECT_EQ(f->tl_indices, (std::vector<uint16_t>{0, 1, 2, 0, 2, 3}));
}

TEST(Canvas, leaves_out_backs_and_what_lies_beside_the_picture) {
    Canvas c = canvas_for(4.0 / 3.0, false);
    c.draw(0, square(0, 0, 1, 2, false), kOrigin);
    c.draw(0, square(0, 0, 1, 2), {50, 0, 0});
    const auto f = c.end_picture();
    EXPECT_TRUE(f->tl_draws.empty());
    EXPECT_TRUE(f->tl_vertices.empty());
    EXPECT_TRUE(f->order.empty());
}

TEST(Canvas, cuts_at_all_four_edges) {
    Canvas c = canvas_for();
    c.draw(0, square(-10, -10, 20, 1), kOrigin);
    const auto f = c.end_picture();
    EXPECT_NEAR(area(*f), 1278.0 * 958.0, 1);       // the outermost line of pixels stays free
    for (const uint16_t i : f->tl_indices) {        // corners that a later edge cuts off are sent too, but not used
        const auto& v = f->tl_vertices[i];
        EXPECT_GE(v.x, 0.99f); EXPECT_LE(v.x, 1279.01f);
        EXPECT_GE(v.y, 0.99f); EXPECT_LE(v.y, 959.01f);
    }
    c.draw(0, square(-10, -0.25f, 0.5f, 1), {9.0f, 0, 0}); // only the left edge crosses it
    const auto g = c.end_picture();
    EXPECT_EQ(g->tl_vertices.size(), 4u);
}

TEST(Canvas, wide_pictures_keep_the_height_and_see_more_at_the_sides) {
    Canvas c = canvas_for(16.0 / 9.0);
    EXPECT_EQ(c.width(), 1706);
    c.draw(0, square(0, 0, 1, 2), kOrigin);
    const auto f = c.end_picture();
    EXPECT_EQ(f->width, 1706);
    EXPECT_EQ(f->tl_vertices[2].x, 853 + 320);
    EXPECT_EQ(f->tl_vertices[2].y, 480 - 320);
    EXPECT_FLOAT_EQ(f->cameras.at(0).tan_y, 0.75f);
}

TEST(Canvas, records_objects_before_projection) {
    Canvas c = canvas_for();
    c.adjust = [](Site site, Vector& at) { if (site == 9) at.x += 1; return site == 9; };
    const Mesh m = square(0, 0, 1, 2);
    c.draw(9, m, kOrigin);
    c.draw(3, m, {0, 0, 1});
    const auto f = c.end_picture();
    ASSERT_EQ(f->world_draws.size(), 2u);
    EXPECT_EQ(f->world_draws[0].source, m.id);
    EXPECT_EQ(f->world_draws[0].origin, (Vector{1, 0, 0}));
    EXPECT_EQ(f->world_draws[0].caller, 9u);
    EXPECT_EQ(f->world_draws[1].occurrence, 1u);
    EXPECT_EQ(f->tl_draws[1].world, 1);
    EXPECT_EQ(f->cameras.size(), 1u);
    EXPECT_NEAR(std::abs(f->world_vertices[0].normal.z), 1, 1e-6);
    c.draw(3, m, kOrigin);
    EXPECT_EQ(c.end_picture()->world_draws[0].occurrence, 0u);
}

TEST(Canvas, joins_draws_with_equal_state) {
    Canvas c = canvas_for(4.0 / 3.0, false);
    c.draw(0, square(0, 0, 0.1f, 2), kOrigin);
    c.draw(0, square(0, 0, 0.1f, 2), {0.2f, 0, 0});
    c.set_additive(true);
    c.draw(0, square(0, 0, 0.1f, 2), kOrigin);
    c.clear();
    c.draw(0, square(0, 0, 0.1f, 2), kOrigin);
    const auto f = c.end_picture();
    ASSERT_EQ(f->tl_draws.size(), 3u);
    EXPECT_EQ(f->tl_draws[0].vertex_count, 8u);
    EXPECT_EQ(f->tl_indices[6], 4u);
    ASSERT_EQ(f->order.size(), 4u);
    EXPECT_EQ(f->order[2].type, OrderItem::Clear);
}

TEST(Canvas, leaves_out_particles_that_are_near_or_not_completely_inside) {
    Canvas c = canvas_for();
    c.set_particle_style({0.5f, 0.25f, 0.125f, 20, 0x102030});
    const std::array particles{Particle{{0, 0, 2}, {}}, Particle{{0, 0, 0.0005f}, {}}, Particle{{0, 0, -1}, {}}, Particle{{1.99f, 0, 2}, {}}, Particle{{-2.5f, 0, 2}, {}}};
    c.draw_particles(5, 77, particles);
    const auto f = c.end_picture();
    ASSERT_EQ(f->tl_vertices.size(), 4u);
    EXPECT_EQ(f->tl_vertices[0].x, 640);
    EXPECT_EQ(f->tl_vertices[2].x, 650);
    EXPECT_EQ(f->tl_vertices[2].u, 0.625f);
    EXPECT_EQ(f->tl_vertices[0].color, 0x102030u);
    ASSERT_EQ(f->world_draws.size(), 1u);
    EXPECT_EQ(f->world_draws[0].kind, Kind::Particles);
    EXPECT_EQ(f->world_draws[0].vertex_count, 5u);  // the renderer decides again
}

TEST(Canvas, screen_border_is_drawn_only_when_asked_for) {
    for (const bool wanted : {false, true}) {
        Canvas c({.height = 480, .screen_border = wanted});
        c.draw_screen_border();
        EXPECT_NEAR(area(*c.end_picture()), wanted ? 640 * 480 - 636 * 476 : 0, 0.5);
    }
}

TEST(Canvas, copies_go_on_by_themselves) {
    Canvas a = canvas_for();
    a.draw(0, square(0, 0, 1, 2), kOrigin);
    a.end_picture();
    Canvas b = a;
    b.set_camera({5, 0, 0}, 0, 0, 0);
    a.draw(0, square(0, 0, 1, 2), kOrigin);
    b.draw(0, square(0, 0, 1, 2), {5, 0, 0});
    b.draw(0, square(0, 0, 1, 3), {5, 0, 0});
    const auto from_a = a.end_picture(), from_b = b.end_picture();
    EXPECT_EQ(from_a->world_draws.size(), 1u);
    EXPECT_EQ(from_b->world_draws.size(), 2u);
    EXPECT_EQ(from_a->tl_vertices[2].x, from_b->tl_vertices[2].x);
}

TEST(TexturePages, converts_pictures_and_counts_versions) {
    TexturePages pages;
    const auto before = pages.published();
    ASSERT_EQ(before.size(), 4u);
    const std::array<uint16_t, 4> pixels{0xf800, 0x07e0, 0x001f, 0x8410};
    pages.paste(Page::Atlas, 254, 10, {4, 1, pixels});      // hangs over the edge
    EXPECT_EQ(pages.published()[3].version, before[3].version);
    pages.publish();
    const auto& atlas = pages.published()[3];
    EXPECT_NE(atlas.version, before[3].version);
    EXPECT_EQ(pages.published()[0].version, before[0].version);
    EXPECT_EQ((*atlas.rgba)[10 * 256 + 254], 0xff0000ffu);
    EXPECT_EQ((*atlas.rgba)[10 * 256 + 255], 0xff00ff00u);
    EXPECT_EQ((*atlas.rgba)[11 * 256], 0xff000000u);
    pages.paste(Page::Floor, 0, 0, {4, 1, pixels});
    pages.publish();
    EXPECT_EQ((*pages.published()[0].rgba)[2], 0xffff0000u);
    EXPECT_EQ((*pages.published()[0].rgba)[3], 0xff848284u);
    const std::array<uint16_t, 2> dark{3 << 11 | 15 << 5 | 1, 4 << 11 | 16 << 5 | 4};
    pages.paste(Page::Filled, 0, 0, {2, 1, dark});
    pages.paste(Page::Filled, 63, 63, {1, 1, dark});
    pages.publish();
    const auto& rgba = *pages.published()[2].rgba;
    EXPECT_EQ(rgba[0], 0xff003910u);                        // the original's textures are one step darker there
    EXPECT_EQ(rgba[1], 0xff214121u);
    EXPECT_EQ(rgba.back(), 0xff083d19u);                    // except in the last corner
}
