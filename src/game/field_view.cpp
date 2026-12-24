// Draws the field: floor, filled area, walls, shadows, border, moving background and the counter panel; and the player.
#include "game/field_view.h"

#include <cmath>
#include <span>
#include <vector>
#include "game/game.h"

namespace airxonix::game {
using engine::Canvas;
using engine::LitVertex;
using engine::Mesh;
using engine::Model;
using engine::Page;

namespace {
constexpr float kFieldEnd = 0.6f;               // outer edge of the last cell
constexpr float kTexturePerUnit = 20.0f;        // one picture covers 16 x 16 cells

constexpr float kWallTextureTop = 0.25f;        // walls show the lowest quarter of the picture
constexpr float kTopShade = 0.8f, kFarWallShade = 0.5f, kLeftWallShade = 0.4f, kRightWallShade = 0.6f;
constexpr float kWallShadowShade = 0.35f, kWallShadowHeight = 0.0005f;

// Shadows of things: which way they fall for every unit of height, and how far they float above the ground they lie on.
constexpr float kShadowShiftX = 0.5f, kShadowShiftZ = 0.5f, kShadowLift = 0.0009f;
constexpr float kShadowShadeOnFilled = 0.5f, kShadowShadeOnFloor = kWallShadowShade;

constexpr float kLampHeight = 0.006f;           // of the player's lamps above the player

// Identities of what has no mesh of its own, for the interpolation between two pictures. Mesh::new_id() counts from the bottom.
enum SquaresId : uint32_t { kTopsId = 0xF0000001, kFloorId, kRisingId, kFarWallsId, kLeftWallsId, kRightWallsId, kLeftShadowsId, kNearShadowsId, kNamePlateId };
// A shadow has the identity of the thing that casts it, marked with the ground it lies on.
constexpr uint32_t kShadowOnFilledMark = 0x40000000, kShadowOnFloorMark = 0x80000000;

constexpr bool is_filled(uint8_t cell) { return cell == uint8_t(FieldCell::Filled); }

// ---------------------------------------------------------------------------------------------
// Squares on the grid
// ---------------------------------------------------------------------------------------------
using Squares = std::vector<LitVertex>;         // four corners each

// The engine's buffer is small, so the game sends the squares in portions of 24, and up to 28 as the last one.
void draw_in_portions(Canvas& canvas, DrawSite site, SquaresId id, const Squares& corners) {
    constexpr size_t kPortion = 24 * 4, kLastPortion = 28 * 4;
    std::span<const LitVertex> rest = corners;
    for (; rest.size() > kLastPortion; rest = rest.subspan(kPortion))
        canvas.draw_squares(engine::Site(site), id, rest.first(kPortion), {});
    if (!rest.empty()) canvas.draw_squares(engine::Site(site), id, rest, {});
}

// Calls draw_run(first column, column behind the last one) for every unbroken row of cells for which `belongs(x)` is true.
template <class Belongs, class DrawRun> void for_each_run(int first_column, int last_column, Belongs belongs, DrawRun draw_run) {
    for (int x = first_column; x <= last_column; x++) {
        if (!belongs(x)) continue;
        const int start = x;
        while (x <= last_column && belongs(x)) x++;
        draw_run(start, x);
    }
}

// World position and texture coordinate of the edges between the cells along x and z.
struct Edges {
    const float *x, *z, *u, *v;
};
Edges cell_edges() {
    const FieldTables& tables = field_tables();
    return {tables.edge.data(), tables.edge.data(), tables.texture.data(), tables.texture.data()};
}

// A level square over the cells `from` ... `to - 1` of the row `z`.
void add_level_square(Squares& squares, const Edges& e, int from, int to, int z, float height, float shade) {
    squares.push_back({{e.x[from], height, e.z[z]}, e.u[from], e.v[z], shade});
    squares.push_back({{e.x[from], height, e.z[z + 1]}, e.u[from], e.v[z + 1], shade});
    squares.push_back({{e.x[to], height, e.z[z + 1]}, e.u[to], e.v[z + 1], shade});
    squares.push_back({{e.x[to], height, e.z[z]}, e.u[to], e.v[z], shade});
}

// 0x41d2b0
void draw_filled_cell_tops(Canvas& canvas, const World& world, Squares& squares) {
    squares.clear();
    const Edges edges = cell_edges();
    for (int z = 0; z < kFieldCells; z++)
        for_each_run(0, kFieldCells - 1, [&](int x) { return is_filled(world.cell(x, z)); },
                     [&](int from, int to) { add_level_square(squares, edges, from, to, z, kFilledHeight, kTopShade); });
    draw_in_portions(canvas, DrawSite::FilledTops, kTopsId, squares);
}

// The outermost cells are always filled, so everything that has to do with open cells leaves them out.
constexpr int kFirstInner = 1, kLastInner = kFieldCells - 2;

// 0x41d0b0: the cells of one capture on their way up
void draw_rising_cell_tops(Canvas& canvas, const World& world, Squares& squares, uint8_t group, float height) {
    squares.clear();
    const Edges edges = cell_edges();
    for (int z = kFirstInner; z <= kLastInner; z++)
        for_each_run(kFirstInner, kLastInner, [&](int x) { return world.cell(x, z) == group; },
                     [&](int from, int to) { add_level_square(squares, edges, from, to, z, height, kTopShade); });
    draw_in_portions(canvas, DrawSite::RisingTops, kRisingId, squares);
}

// The floor is painted over the filled tops without a depth test. So that the hole looks right, its edges are where the
// eye sees the upper edges of the cells: on the lines from the camera through them, prolonged to the floor.
struct FloorEdges {
    std::array<float, kFieldCells + 1> x, z, u, v;
};
FloorEdges floor_edges_seen_from(Vector camera) {
    const float prolongation = camera.y / (camera.y - kFilledHeight);
    const float left = (kFieldMinimum - camera.x) * prolongation + camera.x, right = (kFieldEnd - camera.x) * prolongation + camera.x;
    const float near = (kFieldMinimum - camera.z) * prolongation + camera.z, far = (kFieldEnd - camera.z) * prolongation + camera.z;
    const auto texture = [](float position) { return (position - kFieldMinimum) * kTexturePerUnit; };
    constexpr float kPerCell = 1.0f / kFieldCells;
    const float step_x = (right - left) * kPerCell, step_z = (far - near) * kPerCell;
    const float step_u = (texture(right) - texture(left)) * kPerCell, step_v = (texture(far) - texture(near)) * kPerCell;

    FloorEdges edges;
    float x = left, z = near, u = texture(left), v = texture(near);
    for (int i = 0; i <= kFieldCells; i++) {    // added up, not multiplied: the rounding belongs to the picture
        edges.x[i] = x, edges.z[i] = z, edges.u[i] = u, edges.v[i] = v;
        x += step_x, z += step_z, u += step_u, v += step_v;
    }
    return edges;
}

// 0x41d490
void draw_open_floor(Canvas& canvas, const World& world, Squares& squares, Vector camera) {
    squares.clear();
    const FloorEdges seen = floor_edges_seen_from(camera);
    const Edges edges{seen.x.data(), seen.z.data(), seen.u.data(), seen.v.data()};
    for (int z = kFirstInner; z <= kLastInner; z++)
        for_each_run(kFirstInner, kLastInner, [&](int x) { return !is_filled(world.cell(x, z)); },
                     [&](int from, int to) { add_level_square(squares, edges, from, to, z, 0, field_tables().floor_shade); });
    draw_in_portions(canvas, DrawSite::Floor, kFloorId, squares);
}

// ---------------------------------------------------------------------------------------------
// Walls: only the three sides that a camera in front of the field can see
// ---------------------------------------------------------------------------------------------
// 0x41d680: at the far end of open cells
void draw_far_walls(Canvas& canvas, const World& world, Squares& squares) {
    squares.clear();
    const FieldTables& t = field_tables();
    for (int z = kFirstInner; z < kFieldCells; z++)
        for_each_run(kFirstInner, kLastInner, [&](int x) { return is_filled(world.cell(x, z)) && !is_filled(world.cell(x, z - 1)); }, [&](int from, int to) {
            squares.push_back({{t.edge[from], 0, t.edge[z]}, t.texture[from], 0, kFarWallShade});
            squares.push_back({{t.edge[from], kFilledHeight, t.edge[z]}, t.texture[from], kWallTextureTop, kFarWallShade});
            squares.push_back({{t.edge[to], kFilledHeight, t.edge[z]}, t.texture[to], kWallTextureTop, kFarWallShade});
            squares.push_back({{t.edge[to], 0, t.edge[z]}, t.texture[to], 0, kFarWallShade});
        });
    draw_in_portions(canvas, DrawSite::FarWalls, kFarWallsId, squares);
}

// 0x41d880: at the left of open cells. Too far to the right the camera never sees them.
void draw_left_walls(Canvas& canvas, const World& world, Squares& squares) {
    constexpr int kLastColumn = 48;
    squares.clear();
    const FieldTables& t = field_tables();
    for (int z = kFirstInner; z <= kLastInner; z++)
        for (int x = kFirstInner; x <= kLastColumn; x++) {
            if (!is_filled(world.cell(x - 1, z)) || is_filled(world.cell(x, z))) continue;
            squares.push_back({{t.edge[x], 0, t.edge[z]}, t.texture[z], 0, kLeftWallShade});
            squares.push_back({{t.edge[x], kFilledHeight, t.edge[z]}, t.texture[z], kWallTextureTop, kLeftWallShade});
            squares.push_back({{t.edge[x], kFilledHeight, t.edge[z + 1]}, t.texture[z + 1], kWallTextureTop, kLeftWallShade});
            squares.push_back({{t.edge[x], 0, t.edge[z + 1]}, t.texture[z + 1], 0, kLeftWallShade});
        }
    draw_in_portions(canvas, DrawSite::LeftWalls, kLeftWallsId, squares);
}

// 0x41da10: at the right of open cells. Too far to the left the camera never sees them.
void draw_right_walls(Canvas& canvas, const World& world, Squares& squares) {
    constexpr int kFirstColumn = 16;
    squares.clear();
    const FieldTables& t = field_tables();
    for (int z = kFirstInner; z <= kLastInner; z++)
        for (int x = kFirstColumn; x < kFieldCells; x++) {
            if (is_filled(world.cell(x - 1, z)) || !is_filled(world.cell(x, z))) continue;
            squares.push_back({{t.edge[x], kFilledHeight, t.edge[z]}, t.texture[z], kWallTextureTop, kRightWallShade});
            squares.push_back({{t.edge[x], 0, t.edge[z]}, t.texture[z], 0, kRightWallShade});
            squares.push_back({{t.edge[x], 0, t.edge[z + 1]}, t.texture[z + 1], 0, kRightWallShade});
            squares.push_back({{t.edge[x], kFilledHeight, t.edge[z + 1]}, t.texture[z + 1], kWallTextureTop, kRightWallShade});
        }
    draw_in_portions(canvas, DrawSite::RightWalls, kRightWallsId, squares);
}

// ---------------------------------------------------------------------------------------------
// Shadows of the walls: a strip on the floor that leans over by one cell to the right and one away from the viewer
// ---------------------------------------------------------------------------------------------
LitVertex wall_shadow_corner(int edge_x, int edge_z) {
    const FieldTables& t = field_tables();
    return {{t.edge[edge_x], kWallShadowHeight, t.edge[edge_z]}, t.texture[edge_x], t.texture[edge_z], kWallShadowShade};
}

// 0x41dba0: of the filled cells at the left of open ones
void draw_left_wall_shadows(Canvas& canvas, const World& world, Squares& squares) {
    squares.clear();
    for (int z = kFirstInner; z <= kLastInner; z++)
        for (int x = kFirstInner; x <= kLastInner; x++)
            if (is_filled(world.cell(x - 1, z)) && !is_filled(world.cell(x, z)))
                squares.insert(squares.end(), {wall_shadow_corner(x + 1, z + 1), wall_shadow_corner(x, z), wall_shadow_corner(x, z + 1), wall_shadow_corner(x + 1, z + 2)});
    draw_in_portions(canvas, DrawSite::LeftWallShadows, kLeftShadowsId, squares);
}

// 0x41dd50: of the filled cells in front of open ones
void draw_near_wall_shadows(Canvas& canvas, const World& world, Squares& squares) {
    squares.clear();
    for (int z = kFirstInner; z < kFieldCells; z++)
        for_each_run(0, kFieldCells - 1, [&](int x) { return is_filled(world.cell(x, z - 1)) && !is_filled(world.cell(x, z)); }, [&](int from, int to) {
            squares.insert(squares.end(), {wall_shadow_corner(from, z), wall_shadow_corner(from + 1, z + 1), wall_shadow_corner(to + 1, z + 1), wall_shadow_corner(to, z)});
        });
    draw_in_portions(canvas, DrawSite::NearWallShadows, kNearShadowsId, squares);
}

// ---------------------------------------------------------------------------------------------
// Shadows of things
// ---------------------------------------------------------------------------------------------
// The four lamps circle around the player, a quarter turn apart.
std::array<Vector, 4> lamp_places(Vector centre, float angle, float radius) {
    const float a = float(engine::cosine(angle) * radius), b = float(engine::sine(angle) * radius);
    return {{{centre.x + a, centre.y, centre.z + b}, {centre.x + b, centre.y, centre.z - a}, {centre.x - b, centre.y, centre.z + a}, {centre.x - a, centre.y, centre.z - b}}};
}

// The ground that shadows fall on.
struct Ground {
    float height, shade;
    uint32_t mark;
};
constexpr Ground kFilledGround{kFilledHeight, kShadowShadeOnFilled, kShadowOnFilledMark};
constexpr Ground kOpenGround{0, kShadowShadeOnFloor, kShadowOnFloorMark};

// Things pressed flat along the light and drawn once more with the picture of the ground, only darker.
class ShadowPainter {
public:
    ShadowPainter(Canvas& canvas, const Ground& ground) : canvas_(canvas), ground_(ground) {}

    // 0x41cee0. `at` is where the thing is, its height measured from the ground.
    void draw(const Mesh& thing, Vector at) {
        shadow_.id = thing.id | ground_.mark;
        shadow_.polygons = thing.polygons;
        shadow_.vertices.resize(thing.vertices.size());
        for (size_t i = 0; i < thing.vertices.size(); i++) {
            const Vector& corner = thing.vertices[i].position;
            const float height = corner.y + at.y;
            const float x = height * kShadowShiftX + corner.x + at.x, z = height * kShadowShiftZ + corner.z + at.z;
            shadow_.vertices[i] = {{x, kShadowLift, z}, x * kTexturePerUnit, z * kTexturePerUnit, ground_.shade};
        }
        canvas_.draw(engine::Site(DrawSite::ObjectShadow), shadow_, {0, ground_.height, 0});
    }
    void draw(const Model& thing, Vector at) { draw(thing.mesh, at); }

private:
    Canvas& canvas_;
    const Ground& ground_;
    Mesh shadow_{.id = 0, .vertices = {}, .polygons = {}};
};

void draw_player_shadows(ShadowPainter& shadows, const Game& game, Vector at) {
    const Models& models = game.models;
    shadows.draw(models.player_body, at);
    shadows.draw(models.player_rotor, at);
    if (game.world.trail.active) return;        // the lamps are drawn in while a trail is laid
    const Player& player = game.world.player;
    for (const Vector& lamp : lamp_places({at.x, at.y + kLampHeight, at.z}, player.lamp_orbit_angle, player.lamp_orbit_radius)) shadows.draw(models.player_lamp, lamp);
}

// 0x416bf0
void draw_shadows_on_filled_area(Game& game) {
    ShadowPainter shadows(game.canvas, kFilledGround);
    const World& world = game.world;
    for (uint32_t i = 0; i < world.mine_count; i++) shadows.draw(game.models.mine, {world.mines[i].world_x, world.mines[i].drop_height + 0.005f, world.mines[i].world_z});
    for (size_t i = 0; i < world.bonuses.size(); i++)
        if (const Bonus& bonus = world.bonuses[i]; bonus.delay_ms < 1) shadows.draw(game.models.bonuses[i], {bonus.world_x, bonus.height, bonus.world_z});
    if (world.chaser.speed != 0) shadows.draw(game.models.chaser, world.chaser.position);
    const Vector& player = world.player.position;
    draw_player_shadows(shadows, game, {player.x, player.y - kFilledHeight, player.z});
}

// 0x416e40
void draw_shadows_on_open_floor(Game& game) {
    ShadowPainter shadows(game.canvas, kOpenGround);
    const World& world = game.world;
    for (uint32_t i = 0; i < world.mine_count; i++) shadows.draw(game.models.mine, {world.mines[i].world_x, world.mines[i].drop_height + 0.013f, world.mines[i].world_z});
    for (size_t i = 0; i < world.bonuses.size(); i++)
        if (const Bonus& bonus = world.bonuses[i]; bonus.delay_ms < 1) shadows.draw(game.models.bonuses[i], {bonus.world_x, bonus.height + kFilledHeight, bonus.world_z});
    if (const Chaser& chaser = world.chaser; chaser.speed != 0) shadows.draw(game.models.chaser, {chaser.position.x, chaser.position.y + kFilledHeight, chaser.position.z});
    if (const Digger& digger = world.digger; digger.speed != 0) {
        shadows.draw(game.models.digger_body, {digger.x, 0.005f, digger.z});
        shadows.draw(game.models.digger_spikes, {digger.x, 0.005f, digger.z});
    }
    draw_player_shadows(shadows, game, world.player.position);
}

// ---------------------------------------------------------------------------------------------
// Border and background
// ---------------------------------------------------------------------------------------------
// The patterned plane lies deep below the field and is a ring: corners 0 ... 3 outside, 4 ... 7 inside. The inner ones are put
// where the eye sees the outer edge of the border, so that nothing is painted over the field.
void fit_background_to_border(Mesh& background, Vector camera) {
    constexpr float kDepth = -0.04f, kBorderStart = 0.38750002f /* a hair more than 0.3875, as the border itself */, kBorderEnd = 0.6125f;
    constexpr float kPerUnitAlongZ = 0.8333333f;    // the plane is 1.2 units deep
    std::vector<LitVertex>& corner = background.vertices;
    const LitVertex &near_left = corner[0], &far_left = corner[1], &near_right = corner[3];
    const float prolongation = (camera.y - kDepth) / (camera.y - kFilledHeight);
    const float u_slope = near_right.u - near_left.u;
    const float v_slope = (far_left.v - near_left.v) * kPerUnitAlongZ, shade_slope = (far_left.shade - near_left.shade) * kPerUnitAlongZ;

    const auto place = [&](LitVertex& inner, float border_x, float border_z) {
        const float x = (border_x - camera.x) * prolongation + camera.x, z = (border_z - camera.z) * prolongation + camera.z;
        inner.position.x = x, inner.position.z = z;
        inner.u = x * u_slope + near_left.u;
        inner.v = z * v_slope + near_left.v;
        inner.shade = z * shade_slope + near_left.shade;
    };
    place(corner[4], kBorderStart, kBorderStart);
    place(corner[5], kBorderStart, kBorderEnd);
    place(corner[6], kBorderEnd, kBorderEnd);
    place(corner[7], kBorderEnd, kBorderStart);
}

// The front side of the border with the name of the game.
constexpr std::array<LitVertex, 4> kNamePlate{{
    {{0.38750002f, -0.004f, 0.384f}, 0, 0.99f, 0.7f},
    {{0.38750002f, 0.008f, 0.38750002f}, 0, 0.87625f, 0.7f},
    {{0.6125f, 0.008f, 0.38750002f}, 1, 0.87625f, 0.7f},
    {{0.6125f, -0.004f, 0.384f}, 1, 0.99f, 0.7f},
}};

// ---------------------------------------------------------------------------------------------
// The counter panel
// ---------------------------------------------------------------------------------------------
// The panel was laid out for 640 x 480. Everything is scaled in whole pixels, rounded down.
struct PanelScale {
    uint32_t width, height;
    float x(uint32_t at_640) const { return float(width * at_640 / 640); }
    float y(uint32_t at_480) const { return float(height * at_480 / 480); }
};
constexpr uint32_t kSmallScreenBelow = 480;     // pixels of width; there the panel is half as large again

// Shown values run after the real ones, the time by 32 ms per ms, the score upwards by one point per ms.
void run_shown_values(World& world, uint32_t step_ms) {
    const int time_step = int(step_ms * 32);
    if (world.time_left_ms < world.shown_time_left_ms) world.shown_time_left_ms = std::max(world.shown_time_left_ms - time_step, world.time_left_ms);
    else world.shown_time_left_ms = std::min(world.shown_time_left_ms + time_step, world.time_left_ms);

    const uint32_t score = uint32_t(world.score), shown = uint32_t(world.shown_score);
    world.shown_score = int(score < shown ? score : std::min(shown + step_ms, score));
}

} // namespace

// 0x41cfb0
const FieldTables& field_tables() {
    static const FieldTables tables = [] {
        FieldTables t;
        for (int i = 0; i < FieldTables::kEdges; i++) {
            t.edge[i] = float(i) * kCellSize + kFieldMinimum;
            t.texture[i] = float(i) * 0.0625f;
        }
        constexpr float kEighthTurn = 0.7853982f;
        const engine::Light light = engine::make_light(kEighthTurn, -kEighthTurn, 0.8f, 0.2f);  // the light of a level
        t.floor_shade = (light.ambient - light.direction.y) * 0.9f;
        return t;
    }();
    return tables;
}

CounterPlaces counter_places(uint32_t screen_width, uint32_t screen_height) {
    const PanelScale at{screen_width, screen_height};
    if (screen_width < kSmallScreenBelow)
        return {.lives = {at.x(48), at.y(6)}, .time = {at.x(544), at.y(6)}, .score = {at.x(496), at.y(450)}, .level = {at.x(96), at.y(450)}, .percent = {at.x(174), at.y(450)}};
    return {.lives = {at.x(32), at.y(4)}, .time = {at.x(576), at.y(4)}, .score = {at.x(544), at.y(460)}, .level = {at.x(64), at.y(460)}, .percent = {at.x(121), at.y(460)}};
}

// 0x421bc0
void build_counter_panel(Game& game) {
    struct Area { float u, v, width, height; };
    constexpr Area kDigits{0.3125f, 0.00390625f, 0.625f, 0.078125f};
    constexpr Area kHeart{0.25195312f, 0.12695312f, 0.12109375f, 0.12109375f}, kClock{0.37695312f, 0.12695312f, 0.12109375f, 0.12109375f};
    constexpr Area kLevelWord{0.50390625f, 0.1328125f, 0.2421875f, 0.078125f}, kPercentSign{0.8457031f, 0.12890625f, 0.08984375f, 0.0859375f};

    const uint32_t width = uint32_t(game.canvas.width()), height = uint32_t(game.canvas.height());
    const PanelScale at{width, height};
    const bool small = width < kSmallScreenBelow;
    engine::Panel& panel = game.panel;
    panel.set_up({.u_left = kDigits.u, .u_right = kDigits.u + kDigits.width, .v_top = kDigits.v, .v_bottom = kDigits.v + kDigits.height,
                  .advance = float(width) * (small ? 0.0375f : 0.025f), .height = float(height) * (small ? 0.0625f : 0.041666668f)});
    const auto add = [&](float x, float y, float w, float h, const Area& picture) { panel.add_picture({x, y, w, h, picture.u, picture.v, picture.width, picture.height}); };
    const float icon = at.x(small ? 48 : 32);                                   // square, on every screen
    add(0, 0, icon, icon, kHeart);
    add(float(width) - icon, 0, icon, icon, kClock);
    const float bar = at.y(small ? 31 : 20), bar_top = float(height) - bar;     // the line at the bottom
    add(0, bar_top, at.x(small ? 96 : 64), bar, kLevelWord);
    add(at.x(small ? 144 : 96), bar_top, at.x(small ? 30 : 26), bar, kPercentSign);
}

// 0x422100
void draw_counter_panel(Game& game, uint32_t step_ms) {
    constexpr uint32_t kWhite = 0xffffff, kTimeIsShortBelow = 0x2801; // ms, a little more than ten seconds of 1024 ms
    World& world = game.world;
    world.counter_blink_phase = (step_ms / 2 + world.counter_blink_phase) & 0x7f;
    run_shown_values(world, step_ms);

    const uint32_t blinking = (world.counter_blink_phase + 0x80) * 0x010100;   // yellow, dark to bright
    const uint32_t lives = uint32_t(world.lives), shown_time = uint32_t(world.shown_time_left_ms);
    const CounterPlaces at = counter_places(uint32_t(game.canvas.width()), uint32_t(game.canvas.height()));
    engine::Panel& panel = game.panel;
    panel.clear_counters();
    panel.add_counter(lives, lives < 10 ? 1 : 2, at.lives.x, at.lives.y, lives < 2 ? blinking : kWhite);
    panel.add_counter(world.level_number, 2, at.level.x, at.level.y, kWhite);
    panel.add_counter(shown_time / 1024, 2, at.time.x, at.time.y, shown_time < kTimeIsShortBelow ? blinking : kWhite);
    panel.add_counter(world.percent, world.percent < 100 ? 2 : 3, at.percent.x, at.percent.y, kWhite);
    panel.add_counter(uint32_t(world.shown_score), 6, at.score.x, at.score.y, kWhite);
    panel.draw(game.canvas);
}

// 0x41e400
void draw_field(Game& game, Vector camera, uint32_t step_ms) {
    Canvas& canvas = game.canvas;
    const World& world = game.world;
    Squares squares;
    squares.reserve(1024);
    fit_background_to_border(game.models.background, camera);

    canvas.set_depth_test(false);
    canvas.set_page(Page::Filled);
    canvas.draw(engine::Site(DrawSite::Border), game.models.border, {});
    draw_filled_cell_tops(canvas, world, squares);
    draw_shadows_on_filled_area(game);
    canvas.set_page(Page::Floor);
    draw_open_floor(canvas, world, squares, camera);
    canvas.set_depth_test(true);
    draw_shadows_on_open_floor(game);
    canvas.set_depth_test(false);
    canvas.set_page(Page::Background);
    canvas.draw(engine::Site(DrawSite::Background), game.models.background, {});
    canvas.draw_screen_border();

    canvas.set_depth_test(true);
    canvas.set_page(Page::Floor);
    draw_left_wall_shadows(canvas, world, squares);
    draw_near_wall_shadows(canvas, world, squares);
    canvas.set_page(Page::Filled);
    draw_far_walls(canvas, world, squares);
    draw_left_walls(canvas, world, squares);
    draw_right_walls(canvas, world, squares);
    for (uint8_t group = uint8_t(FieldCell::FirstRising); group <= uint8_t(FieldCell::LastRising); group++)
        if (const float height = world.rising_heights[group]; height != 0) draw_rising_cell_tops(canvas, world, squares, group, height);

    canvas.set_page(Page::Atlas);
    canvas.set_depth_test(false);
    canvas.draw_squares(engine::Site(DrawSite::NamePlate), kNamePlateId, kNamePlate, {});
    draw_counter_panel(game, step_ms);
}

// 0x41eaf0
void draw_player(Game& game, Vector at, float lamp_angle, float lamp_radius) {
    game.canvas.draw(engine::Site(DrawSite::DeviceRotor), game.models.player_rotor, at);
    game.canvas.draw(engine::Site(DrawSite::DeviceBody), game.models.player_body, at);
    for (const Vector& lamp : lamp_places({at.x, at.y + kLampHeight, at.z}, lamp_angle, lamp_radius)) game.canvas.draw(engine::Site(DrawSite::DeviceLamp), game.models.player_lamp, lamp);
}

// 0x420c30: a disc that takes the picture of the floor from where it lies, so that it looks like darker floor
void draw_ball_shadow(Game& game, float x, float z) {
    Mesh& disc = game.models.ball_shadow;
    const float from_start_x = x - kFieldMinimum, from_start_z = z - kFieldMinimum;
    for (LitVertex& corner : disc.vertices) {
        corner.u = (corner.position.x + from_start_x) * kTexturePerUnit;
        corner.v = (corner.position.z + from_start_z) * kTexturePerUnit;
    }
    game.canvas.draw(engine::Site(DrawSite::BallShadow), disc, {x, 0, z});
}
} // namespace airxonix::game
