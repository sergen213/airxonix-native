#include <gtest/gtest.h>
#include "engine/canvas.h"
#include "engine/panel.h"
#include "engine/text.h"

using namespace airxonix::engine;

TEST(TextScreen, maps_characters_by_edition) {
    TextScreen t;
    t.set_up({16, 10}, 1280, 960);
    t.print("A\xe9", 0xff112233, 2, 1);
    EXPECT_EQ(t.cells[42], 0x21112233u);
    EXPECT_EQ(t.cells[43], 0x89112233u);            // the codes 0x80 to 0x9f have no picture
    t.set_up({16, 14, true}, 1280, 960);
    EXPECT_EQ(t.cells[42], 0u);
    t.print("\xe9", 0x112233, 0, 0);
    EXPECT_EQ(t.cells[0], 0xc9112233u);
    t.set_row_colour(0x445566, 0);
    EXPECT_EQ(t.cells[0], 0xc9445566u);
}

TEST(TextScreen, draws_every_cell_in_one_call) {
    TextScreen t;
    Canvas c;
    t.set_up({16, 6}, c.width(), c.height());
    t.print("!", 0xff8000, 1, 0);                   // the second character of the first row
    t.draw(c, 31);
    t.draw(c, 15);
    const auto f = c.end_picture();
    ASSERT_EQ(f->tl_vertices.size(), 4800u);
    ASSERT_EQ(f->tl_draws.size(), 1u);
    const auto& corner = f->tl_vertices[4 + 2];
    EXPECT_EQ(corner.x, 64);
    EXPECT_EQ(corner.y, 64);
    EXPECT_EQ(corner.u, 24.5f / 256);
    EXPECT_EQ(corner.v, 175.5f / 256);
    EXPECT_EQ(corner.color, 0xff8000u);
    EXPECT_EQ(f->tl_vertices[2400 + 4].color, 0x7b3d00u);   // 255 * 15 / 31, 128 * 15 / 31
}

TEST(Panel, counters_and_pictures) {
    Panel p;
    p.set_up({0, 1, 0.25f, 0.5f, 10, 20});
    p.add_picture({100, 0, 32, 32, 0, 0, 0.5f, 0.5f});
    p.add_counter(407, 4, 5, 7, 0xabcdef);
    Canvas c;
    p.draw(c);
    const auto f = c.end_picture();
    ASSERT_EQ(f->tl_vertices.size(), 20u);
    const auto& second = f->tl_vertices[4 + 1];     // upper left corner of the 4
    EXPECT_EQ(second.x, 15);
    EXPECT_EQ(second.y, 7);
    EXPECT_FLOAT_EQ(second.u, 0.4f);
    EXPECT_EQ(second.v, 0.25f);
    EXPECT_EQ(f->tl_vertices[16].color, 0xffffffu);
    p.clear_counters();
    p.draw(c);
    EXPECT_EQ(c.end_picture()->tl_vertices.size(), 4u);
}

TEST(Panel, number_lies_on_the_ground) {
    Panel p;
    p.set_up({0, 1, 0.25f, 0.5f, 10, 20});
    const Mesh m = p.number_mesh(42, 2, 3, 4, 0.8f);
    ASSERT_EQ(m.polygons.size(), 2u);
    EXPECT_EQ(m.vertices[m.polygons[1].corners[2]].position, (Vector{6, 0, 4}));
    EXPECT_FLOAT_EQ(m.vertices[4].u, 0.2f);
    EXPECT_EQ(m.vertices[4].shade, 0.8f);
}
