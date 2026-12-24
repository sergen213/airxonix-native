#include <QApplication>
#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTreeWidget>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include "app/replay.h"
#include "editor/level_canvas.h"
#include "editor/main_window.h"
#include "editor/mesh_view.h"
#include "editor/moment.h"
#include "editor/trace.h"
#include "editor/widgets.h"
#include "gfx/frame_io.h"

using namespace airxonix;
using namespace airxonix::editor;
namespace fs = std::filesystem;
namespace {
struct Folder {
    fs::path path;
    Folder() { std::string t = (fs::temp_directory_path() / "axx-editor-XXXXXX").string(); path = mkdtemp(t.data()); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
    axy::Paths paths() const { return {path / "data", path / "config", path / "cache", path / "state"}; }
};
void press(QWidget& w, QPointF at, Qt::MouseButton b = Qt::LeftButton) { QMouseEvent e(QEvent::MouseButtonPress, at, w.mapToGlobal(at), b, b, {}); QApplication::sendEvent(&w, &e); }
void drag(QWidget& w, QPointF at, Qt::MouseButton b = Qt::LeftButton) { QMouseEvent e(QEvent::MouseMove, at, w.mapToGlobal(at), Qt::NoButton, b, {}); QApplication::sendEvent(&w, &e); }
void release(QWidget& w, QPointF at, Qt::MouseButton b = Qt::LeftButton) { QMouseEvent e(QEvent::MouseButtonRelease, at, w.mapToGlobal(at), b, Qt::NoButton, {}); QApplication::sendEvent(&w, &e); }
FieldPoint middle_of_cell(int x, int z) { return {float(x) + 0.5f, float(z) + 0.5f}; }
bool drawn(const LevelDocument& d, int x, int z) { return d.level().filled_cells[cell_index(x, z)]; }
struct Canvas {
    LevelDocument document;
    LevelCanvas canvas{document};
    Canvas() {
        QObject::connect(&document, &LevelDocument::changed, &canvas, [this] { canvas.set_level(document.level()); });
        canvas.resize(800, 800);
        canvas.fit();
    }
    QPointF at(FieldPoint p) const { return canvas.to_screen(p.x, p.z); }
};
} // namespace

TEST(Document, UndoRedoAndSavedState) {
    const Folder f;
    LevelDocument d;
    EXPECT_FALSE(d.modified());
    ASSERT_TRUE(d.add_obstacle({ObstacleShape::Circle, 30, 30, 4}, -1));
    d.edit("Rename", [](CustomLevel& l) { l.name = "A"; });
    d.edit("Nothing", [](CustomLevel&) {});
    EXPECT_EQ(d.undo_stack().count(), 2);
    QString error;
    ASSERT_TRUE(d.save(f.path / "a.axxlevel", error)) << error.toStdString();
    EXPECT_FALSE(d.modified());
    d.undo_stack().undo();
    EXPECT_TRUE(d.modified());
    d.undo_stack().undo();
    EXPECT_TRUE(obstacles_of(d.level().record).empty());
    d.undo_stack().redo();
    d.undo_stack().redo();
    EXPECT_FALSE(d.modified());
    std::string e;
    EXPECT_TRUE(*load_level(f.path / "a.axxlevel", e) == d.level());
}
TEST(Document, OneStrokeIsOneUndoStep) {
    LevelDocument d;
    const int first = d.new_stroke();
    for (int x = 3; x < 9; ++x) d.fill_cell({x, 5}, true, first);
    d.fill_cell({3, 6}, true, d.new_stroke());
    EXPECT_EQ(d.undo_stack().count(), 2);
    d.undo_stack().undo();
    EXPECT_TRUE(drawn(d, 8, 5));
    d.undo_stack().undo();
    EXPECT_TRUE(d.level() == CustomLevel::blank());
    d.fill_cell({-1, 0}, true, d.new_stroke());
    d.fill_cell({0, 64}, true, d.new_stroke());
    EXPECT_TRUE(d.level() == CustomLevel::blank());
}
TEST(Document, BallsGetPlacesBeforeTheirNumberGrows) {
    LevelDocument d; // two soft balls without places
    for (int i = 0; i < 2; ++i) ASSERT_TRUE(d.add_ball(middle_of_cell(10 + 5 * i, 20), false));
    EXPECT_EQ(d.level().record.soft_ball_count, 2);
    ASSERT_TRUE(d.add_ball(middle_of_cell(30, 20), false));
    EXPECT_EQ(d.level().record.soft_ball_count, 3);
    ASSERT_TRUE(d.add_ball(middle_of_cell(40, 20), true));
    EXPECT_EQ(d.level().record.hard_ball_count, 1);
    d.remove({ObjectKind::Ball, 0});
    EXPECT_EQ(d.level().record.soft_ball_count, 2);
    d.edit("Fewer", [](CustomLevel& l) { set_ball_count(l, false, 1); });
    ASSERT_EQ(d.level().ball_starts.size(), 2u);
    EXPECT_FLOAT_EQ(d.level().ball_starts[0].at.x, 15.5f);
    EXPECT_TRUE(d.level().ball_starts[1].hard);
    while (d.level().record.soft_ball_count + d.level().record.hard_ball_count < int(kBallCapacity)) ASSERT_TRUE(d.add_ball({20, 40}, false));
    EXPECT_FALSE(d.add_ball({20, 40}, false));
}
TEST(Document, KeepsObstaclesInsideAndWithinFive) {
    LevelDocument d;
    for (int i = 0; i < 5; ++i) EXPECT_TRUE(d.add_obstacle({ObstacleShape::Rectangle, 10 + i * 10, 62, 4}, -1));
    EXPECT_FALSE(d.add_obstacle({ObstacleShape::Circle, 30, 30, 4}, -1));
    EXPECT_EQ(d.level().record.obstacle_centre_z[0], 60); // moved in: the game does not cut rectangles off
    d.move({ObjectKind::Obstacle, 1}, {-10, 30}, -1);
    EXPECT_EQ(d.level().record.obstacle_centre_x[1], 4);
    const CellSet before = ground_at_start(d.level());
    d.obstacles_to_cells();
    EXPECT_TRUE(obstacles_of(d.level().record).empty());
    EXPECT_EQ(ground_at_start(d.level()), before);
}
TEST(Document, FrameLeavesASmallerField) {
    LevelDocument d;
    d.frame(20, 10);
    EXPECT_EQ(analyse(d.level()).open_count, 200);
    LevelDocument whole;
    whole.frame(62, 62);
    EXPECT_TRUE(whole.level().filled_cells.none());
}
TEST(Document, CopyAndPasteMoveEverythingTogether) {
    LevelDocument d;
    d.fill_cell({2, 2}, true, d.new_stroke());
    d.fill_cell({3, 2}, true, d.new_stroke());
    d.add_ball(middle_of_cell(3, 3), true);
    d.add_obstacle({ObstacleShape::Circle, 4, 4, 2}, -1);
    d.add_obstacle({ObstacleShape::Circle, 40, 40, 2}, -1);
    const Fragment f = d.copy({2, 2, 4, 4});
    const auto g = Fragment::from_text(f.to_text());
    ASSERT_TRUE(g);
    EXPECT_EQ(g->cells, f.cells);
    EXPECT_EQ(g->obstacles, f.obstacles);
    EXPECT_EQ(g->balls, f.balls);
    d.paste(*g, {10, 12});
    EXPECT_TRUE(drawn(d, 10, 12) && drawn(d, 11, 12));
    ASSERT_EQ(d.level().ball_starts.size(), 2u);
    EXPECT_EQ(d.level().ball_starts[1].at, middle_of_cell(11, 13));
    EXPECT_EQ(d.level().record.hard_ball_count, 2);
    EXPECT_EQ(obstacles_of(d.level().record).size(), 3u);
    d.paste(*g, {63, 63}); // the part outside the field is dropped
    EXPECT_TRUE(drawn(d, 63, 63));
    EXPECT_EQ(d.level().ball_starts.size(), 2u);
    d.erase({0, 0, 64, 64});
    EXPECT_TRUE(d.level().filled_cells.none() && d.level().ball_starts.empty() && obstacles_of(d.level().record).empty());
    EXPECT_EQ(d.level().record.hard_ball_count, 0);
    for (const char* bad : {"", "hello", "airxonix-fragment 2 1 1", "airxonix-fragment 1 1 1\ncell 1", "airxonix-fragment 1 1 1\ncell -5 2", "airxonix-fragment 1 1 1\nbomb 1 1 1", "airxonix-fragment 1 1 1\nsoft nan 1 1", "airxonix-fragment 1 1 1\ncircle 1 1 900"})
        EXPECT_FALSE(Fragment::from_text(bad)) << bad;
}
TEST(Document, SnapsToTheMiddleOfCells) {
    EXPECT_EQ(LevelDocument::snap({12.1f, 7.9f}, 1), (FieldPoint{12.5f, 7.5f}));
    EXPECT_EQ(LevelDocument::snap({12.1f, 7.9f}, 0), (FieldPoint{12.1f, 7.9f}));
}

TEST(Canvas, DrawsCellsWithTheMouse) {
    Canvas c;
    c.canvas.set_tool(Tool::Fill);
    press(c.canvas, c.at(middle_of_cell(4, 7)));
    drag(c.canvas, c.at(middle_of_cell(5, 7)));
    drag(c.canvas, c.at(middle_of_cell(6, 7)));
    release(c.canvas, c.at(middle_of_cell(6, 7)));
    for (int x = 4; x <= 6; ++x) EXPECT_TRUE(drawn(c.document, x, 7)) << x;
    EXPECT_EQ(c.document.undo_stack().count(), 1);
    press(c.canvas, c.at(middle_of_cell(5, 7)), Qt::RightButton);
    release(c.canvas, c.at(middle_of_cell(5, 7)), Qt::RightButton);
    EXPECT_FALSE(drawn(c.document, 5, 7));
    c.canvas.set_brush(3);
    press(c.canvas, c.at(middle_of_cell(20, 20)));
    release(c.canvas, c.at(middle_of_cell(20, 20)));
    EXPECT_TRUE(drawn(c.document, 19, 19) && drawn(c.document, 21, 21) && !drawn(c.document, 22, 21));
}
TEST(Canvas, PlacesTurnsMovesAndDeletesBalls) {
    Canvas c;
    c.canvas.set_tool(Tool::HardBall);
    press(c.canvas, c.at({30.2f, 30.8f}));
    drag(c.canvas, c.at({30.5f, 40.5f})); // away from the viewer
    release(c.canvas, c.at({30.5f, 40.5f}));
    ASSERT_EQ(c.document.level().ball_starts.size(), 1u);
    EXPECT_EQ(c.document.level().ball_starts[0].at, middle_of_cell(30, 30));
    EXPECT_NEAR(c.document.level().ball_starts[0].heading, 90, 0.1);
    c.canvas.set_tool(Tool::Select);
    press(c.canvas, c.at(middle_of_cell(30, 30)));
    EXPECT_EQ(c.canvas.selected().kind, ObjectKind::Ball);
    drag(c.canvas, c.at({33, 34}));
    drag(c.canvas, c.at(middle_of_cell(41, 44)));
    release(c.canvas, c.at(middle_of_cell(41, 44)));
    EXPECT_EQ(c.document.level().ball_starts[0].at, middle_of_cell(41, 44));
    EXPECT_TRUE(c.canvas.delete_selection());
    EXPECT_TRUE(c.document.level().ball_starts.empty());
    EXPECT_EQ(c.document.level().record.hard_ball_count, 0);
    c.document.undo_stack().undo();
    EXPECT_EQ(c.document.level().ball_starts.size(), 1u);
}
TEST(Canvas, DragsAnObstacleToItsSizeInOneStep) {
    Canvas c;
    c.canvas.set_tool(Tool::Rectangle);
    press(c.canvas, c.at({30, 30}));
    drag(c.canvas, c.at({33, 30}));
    drag(c.canvas, c.at({37, 31}));
    release(c.canvas, c.at({37, 31}));
    const auto list = obstacles_of(c.document.level().record);
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0], (Obstacle{ObstacleShape::Rectangle, 30, 30, 7}));
    EXPECT_EQ(c.document.undo_stack().count(), 1);
}
TEST(Canvas, SelectsAnAreaAndPastesIt) {
    Canvas c;
    c.document.fill_cell({12, 12}, true, c.document.new_stroke());
    press(c.canvas, c.at(middle_of_cell(13, 13)));
    drag(c.canvas, c.at(middle_of_cell(11, 11)));
    release(c.canvas, c.at(middle_of_cell(11, 11)));
    ASSERT_TRUE(c.canvas.area());
    EXPECT_EQ(*c.canvas.area(), QRect(11, 11, 3, 3));
    c.canvas.copy();
    c.canvas.select_area({20, 20, 1, 1});
    EXPECT_TRUE(c.canvas.paste());
    EXPECT_TRUE(drawn(c.document, 21, 21));
}

TEST(LevelMesh, CoversTheFieldOnce) {
    CustomLevel l;
    l.filled_cells.set(cell_index(30, 30));
    const Mesh m = level_mesh(l, nullptr, 1);
    double level_ground = 0, walls = 0; // areas in cells, without the player's body, which comes last
    for (size_t part = 0; part < 2; ++part)
        for (size_t i = m.parts[part].first; i < m.parts[part].first + m.parts[part].count; i += 3) {
            const auto &a = m.vertices[m.indices[i]].pos, &b = m.vertices[m.indices[i + 1]].pos, &c = m.vertices[m.indices[i + 2]].pos;
            const double ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z, vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
            const double x = uy * vz - uz * vy, y = uz * vx - ux * vz, z = ux * vy - uy * vx, area = std::sqrt(x * x + y * y + z * z) / 2;
            (std::abs(y) > 0 ? level_ground : walls) += std::abs(y) > 0 ? area / (kCellSize * kCellSize) : area / (kCellSize * kFilledHeight);
        }
    EXPECT_NEAR(level_ground, 72 * 72, 0.5);  // the field and the frame of four cells around it
    EXPECT_NEAR(walls, 4 * 62 + 4, 0.1);      // the edge and the four sides of the one cell
    for (const auto i : m.indices) ASSERT_LT(i, m.vertices.size());
}
TEST(FrameMesh, IgnoresDrawsThatPointOutside) {
    axy::gfx::Frame f;
    f.world_vertices.resize(3);
    f.world_vertices[1].pos = {1, 0, 0};
    f.world_vertices[2].pos = {0, 1, 0};
    f.world_indices = {0, 1, 2, 0, 1, 9};
    axy::gfx::WorldDraw good, bad;
    good.vertex_count = 3; good.index_count = 6; good.origin = {5, 0, 0};
    bad = good;
    bad.first_vertex = 2;
    f.world_draws = {good, bad};
    const Mesh m = frame_mesh(f, {0, 1, 7, -1});
    EXPECT_EQ(m.vertices.size(), 3u);
    EXPECT_EQ(m.indices.size(), 3u);
    EXPECT_FLOAT_EQ(m.high.x, 6);
}

namespace {
TraceSample some_step() {
    TraceSample s;
    s.tick = 12; s.screen = Screen::Play; s.mode = 4; s.level = 3; s.lives = 2; s.score = 150; s.percent = 7; s.time_left_ms = 41000; s.step_ms = 8;
    s.filled = 260; s.filled_at_start = 252; s.goal = 3000; s.enemy_speed_factor = 0.5f; s.keys = {true, false, false, true};
    s.player = {12.5f, 0.5f}; s.from = {12, 0}; s.to = {12, 1}; s.speed = 28; s.speed_limit = 30; s.drawing = true;
    s.trail = {{12, 1, false}, {12, 2, true}};
    s.balls = {{false, {20, 21}, {3, 4}}, {true, {40, 41}, {-3, 4}}};
    s.mines = {{{32, 65}, {1, 2}, 5}};
    s.digger = {true, {30, 30}, {6, 0}};
    s.bonuses[3] = {true, 0, {9.5f, 8.5f}, 1};
    auto field = std::make_shared<FieldBytes>();
    (*field)[5] = 0x20; (*field)[6] = 3; (*field)[4095] = 0x40;
    s.field = field;
    return s;
}
} // namespace
TEST(TraceFile, RoundTripsAndDropsACutLine) {
    const Folder f;
    const TraceSample a = some_step();
    TraceSample b = a;
    b.tick = 13;
    auto changed = std::make_shared<FieldBytes>(*a.field);
    (*changed)[6] = 0;
    b.field = changed;
    TraceSample c = b;
    c.tick = 14;
    TraceWriter w;
    std::string text = TraceWriter::header(8, true);
    for (const TraceSample* step : std::initializer_list<const TraceSample*>{&a, &b, &c}) text += w.line(*step);
    const auto write = [&](std::string_view data) { std::ofstream(f.path / "t.axxtrace", std::ios::binary) << data; };
    write(text);
    std::string error;
    const auto r = load_trace(f.path / "t.axxtrace", error);
    ASSERT_TRUE(r) << error;
    EXPECT_TRUE(r->custom);
    ASSERT_EQ(r->samples.size(), 3u);
    const TraceSample& s = r->samples[0];
    EXPECT_EQ(s.screen, Screen::Play);
    EXPECT_EQ(s.goal, 3000);
    EXPECT_EQ(s.keys, a.keys);
    EXPECT_EQ(s.balls, a.balls);
    EXPECT_TRUE(s.trail[1].burning && s.digger.present && !s.chaser.present);
    EXPECT_EQ(s.to, a.to);
    EXPECT_TRUE(s.bonuses[3].visible);
    EXPECT_EQ(*s.field, *a.field);
    EXPECT_EQ(*r->samples[1].field, *b.field);
    EXPECT_EQ(r->samples[1].field, r->samples[2].field); // shared, not copied
    write(std::string_view(text).substr(0, text.size() - 30));
    ASSERT_TRUE(load_trace(f.path / "t.axxtrace", error)) << error;
    EXPECT_EQ(load_trace(f.path / "t.axxtrace", error)->samples.size(), 2u);
    TraceWriter again;
    write(TraceWriter::header(8, false) + "{\"t\":1}\n" + again.line(a));
    EXPECT_FALSE(load_trace(f.path / "t.axxtrace", error));
    write(TraceWriter::header(8, false));
    EXPECT_FALSE(load_trace(f.path / "t.axxtrace", error));
    write("{}");
    EXPECT_FALSE(load_trace(f.path / "t.axxtrace", error));
}
TEST(TraceEvents, TellWhatHappened) {
    const TraceSample a = some_step();
    const auto kinds = [&](auto change) {
        TraceSample b = a;
        change(b);
        std::string out;
        for (const TraceEvent& e : events_between(a, b)) out += e.kind + " ";
        return out;
    };
    EXPECT_EQ(kinds([](TraceSample&) {}), "");
    EXPECT_EQ(kinds([](TraceSample& s) { s.balls[1].velocity.x = 3; }), "bounce ");
    EXPECT_EQ(kinds([](TraceSample& s) { for (auto& b : s.balls) { b.velocity.x *= 2; b.velocity.z *= 2; } s.enemy_speed_factor = 1; }), ""); // the slow bonus ends
    EXPECT_EQ(kinds([](TraceSample& s) { s.drawing = false; s.filled = 900; }), "trail capture ");
    EXPECT_EQ(kinds([](TraceSample& s) { s.filled = 257; }), "loss ");
    EXPECT_EQ(kinds([](TraceSample& s) { s.died = true; }), "death ");
    EXPECT_EQ(kinds([](TraceSample& s) { s.keys = {}; }), "key ");
    EXPECT_EQ(kinds([](TraceSample& s) { s.bonuses[3].visible = false; s.bonuses[0].visible = true; }), "bonus bonus ");
    EXPECT_EQ(kinds([](TraceSample& s) { s.level = 4; s.balls.clear(); s.filled = 300; }), "round ");
}

TEST(Player, PlaysToTheEnd) {
    std::vector<uint8_t> samples(2205, 128);
    Player p;
    QString error;
    ASSERT_TRUE(p.play({22050, 1, 8, samples}, 0.5, error)) << error.toStdString();
    EXPECT_GE(p.position(), 0.49);
    QElapsedTimer t;
    t.start();
    while (p.playing() && t.elapsed() < 5000) QApplication::processEvents(QEventLoop::AllEvents, 20);
    EXPECT_FALSE(p.playing());
    EXPECT_EQ(p.position(), -1);
}

TEST(Window, WorksWithoutAnInstallation) {
    const Folder f;
    Project project(f.paths());
    MainWindow w(project);
    w.show();
    for (const PageInfo& p : pages()) {
        EXPECT_TRUE(w.show_page(p.name)) << p.name;
        w.current()->show_3d();
        QApplication::processEvents();
        EXPECT_FALSE(w.grab().isNull());
        QString error;
        EXPECT_FALSE(w.current()->open("/does/not/exist", error)) << p.name;
        EXPECT_FALSE(error.isEmpty()) << p.name;
    }
    EXPECT_FALSE(w.show_page("nonsense"));
}
TEST(Window, ListsReplaysAndDamagedOnes) {
    const Folder f;
    Replay r;
    r.created = "2026-01-02 03:04:05"; r.mode = 2; r.level = 7; r.score = 4200; r.steps = 12500;
    r.marks = {{1000, "capture", 1}};
    std::string error;
    fs::create_directories(f.path / "data/replays");
    ASSERT_TRUE(r.save(f.path / "data/replays/good.axyreplay", error)) << error;
    std::ofstream(f.path / "data/replays/bad.axyreplay") << "x";
    Project project(f.paths());
    MainWindow w(project);
    auto* list = w.page("replays")->findChild<QTableWidget*>();
    ASSERT_TRUE(list);
    ASSERT_EQ(list->rowCount(), 2);
    QStringList cells;
    for (int row = 0; row < 2; ++row) for (int c = 0; c < 6; ++c) cells << list->item(row, c)->text();
    EXPECT_TRUE(cells.contains("Mode 3")); // the names are in the installation
    EXPECT_TRUE(cells.contains("1:40.0"));
    EXPECT_TRUE(cells.contains("damaged"));
}
TEST(Window, OpensSavedLevelsAndPassesThemToTheGame) {
    const Folder f;
    CustomLevel l = CustomLevel::blank();
    l.name = "Mine";
    std::string error;
    ASSERT_TRUE(save_level(l, f.path / "data/levels/mine.axxlevel", error)) << error;
    Project project(f.paths(), f.path);
    MainWindow w(project);
    auto* files = w.page("custom")->findChild<QListWidget*>();
    ASSERT_TRUE(files);
    ASSERT_EQ(files->count(), 1);
    EXPECT_EQ(files->item(0)->text(), "Mine");
    QString why;
    EXPECT_TRUE(w.page("custom")->open(files->item(0)->data(Qt::UserRole).toString(), why)) << why.toStdString();
    const auto [program, arguments] = project.playtest_command(f.path / "a b.axxlevel");
    const auto at = arguments.indexOf("--custom-level");
    ASSERT_GE(at, 0);
    EXPECT_EQ(arguments[at + 1].toStdString(), (f.path / "a b.axxlevel").string());
    EXPECT_TRUE(arguments.contains("--practice"));
}
TEST(Window, ShowsTheOriginalInstallation) {
    const char* dir = std::getenv("AIRXONIX_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    const Folder f;
    Project project(f.paths(), dir);
    MainWindow w(project);
    QString error;
    for (const auto& [page, what] : {std::pair{"resources", "texture/ball"}, {"resources", "sound/tick"}, {"levels", "5/20"}}) {
        ASSERT_TRUE(w.show_page(page));
        EXPECT_TRUE(w.current()->open(what, error)) << what;
    }
    EXPECT_FALSE(w.current()->open("5/21", error));
    // A copy of an original level must not count as the player's own.
    CustomLevel copy = CustomLevel::blank();
    copy.record = project.catalog()->campaign().records[0];
    std::string e;
    ASSERT_TRUE(save_level(copy, f.path / "copy.axxlevel", e));
    ASSERT_TRUE(w.page("custom")->open(QString::fromStdString((f.path / "copy.axxlevel").string()), error));
    bool found = false;
    for (auto* tree : w.page("custom")->findChildren<QTreeWidget*>())
        for (int i = 0; i < tree->topLevelItemCount(); ++i) found |= tree->topLevelItem(i)->text(1).contains("original level");
    EXPECT_TRUE(found);
}

// The pages that run the user's game in the background and show what came out.
TEST(Window, TakesDataFromTheRunningGame) {
    const char* dir = std::getenv("AIRXONIX_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    const Folder f;
    Project project(f.paths(), dir);
    MainWindow w(project);
    const auto finish = [&] {
        QElapsedTimer t;
        t.start();
        while (project.running() && t.elapsed() < 100'000) QApplication::processEvents(QEventLoop::AllEvents, 50);
        return !project.running();
    };
    const auto button = [&](const char* page, const QString& text) {
        for (auto* b : w.page(page)->findChildren<QPushButton*>()) if (b->text() == text) return b;
        return static_cast<QPushButton*>(nullptr);
    };
    auto* take = button("meshes", "Take from the game");
    ASSERT_TRUE(take);
    take->click();
    ASSERT_TRUE(finish());
    EXPECT_GT(w.page("meshes")->findChild<QTreeWidget*>()->topLevelItemCount(), 10);

    // Live: stopped at the first step, goes on only when told to, and ends when told to.
    const auto wait_for = [](auto&& done) { QElapsedTimer t; t.start(); while (!done() && t.elapsed() < 60'000) QApplication::processEvents(QEventLoop::AllEvents, 20); return done(); };
    auto* slider = w.page("simulation")->findChild<QSlider*>();
    button("simulation", "Start the game")->click();
    auto* state = w.page("simulation")->findChild<QTableWidget*>();
    ASSERT_TRUE(wait_for([&] { return state->rowCount() > 5; }));
    EXPECT_EQ(slider->maximum(), 0);
    w.page("simulation")->findChild<QSpinBox*>()->setValue(40);
    button("simulation", "Steps")->click();
    ASSERT_TRUE(wait_for([&] { return slider->maximum() == 40; }));
    EXPECT_EQ(slider->value(), 40);
    button("simulation", "Stop the game")->click();
    ASSERT_TRUE(finish());
    EXPECT_EQ(slider->maximum(), 40);

    for (auto* a : w.page("custom")->findChildren<QAction*>()) if (a->text() == "Check in the game") { EXPECT_TRUE(a->isEnabled()); a->trigger(); break; }
    ASSERT_TRUE(finish());
    EXPECT_TRUE(w.page("custom")->findChild<QDialog*>());
}

namespace {
// A picture with one triangle in the world, a camera that sees it, and the states of a few steps.
Moment some_moment(uint64_t tick = 50) {
    const auto step = [](uint64_t t) {
        auto f = std::make_shared<axy::gfx::Frame>();
        f->tick = t; f->step_ms = 8; f->width = 1280; f->height = 960;
        f->clears = {{}}; f->order = {{axy::gfx::OrderItem::Clear, 0}, {axy::gfx::OrderItem::World, 0}};
        axy::gfx::Camera c;
        c.right = {1, 0, 0}; c.down = {0, -1, 0}; c.forward = {0, 0, 1}; c.position = {0, 0, -3};
        f->cameras = {c};
        f->world_vertices.resize(3);
        f->world_vertices[0].pos = {-1, -1, 0}; f->world_vertices[1].pos = {0, 1, 0}; f->world_vertices[2].pos = {1, -1, 0};
        for (auto& v : f->world_vertices) v.normal = {0, 0, -1};
        f->world_indices = {0, 1, 2};
        axy::gfx::WorldDraw d;
        d.vertex_count = d.index_count = 3;
        f->world_draws = {d};
        axy::gfx::Texture t0;
        t0.id = 7; t0.width = 2; t0.height = 1; t0.rgba = std::make_shared<std::vector<uint32_t>>(2, 0xff2040c0);
        f->textures = {t0};
        auto s = std::make_shared<GameState>();
        s->screen = Screen::Play; s->time_left_ms = int(50'000 - 8 * t); s->ball_count = 1;
        f->game = s;
        return f;
    };
    MomentKeeper keeper;
    for (uint64_t t = tick - 9; t <= tick; ++t) keeper.add(step(t));
    return keeper.now();
}
} // namespace
TEST(MomentFile, KeepsThePictureAndTheStatesBefore) {
    const Folder f;
    const fs::path file = f.path / "x.frame";
    std::string error;
    ASSERT_TRUE(save_moment(some_moment(), file, error)) << error;
    auto m = load_moment(file, error);
    ASSERT_TRUE(m) << error;
    ASSERT_TRUE(m->previous && state_of(m->current.get()) && state_of(m->previous.get()));
    EXPECT_EQ(m->current->tick, 50u);
    EXPECT_EQ(m->previous->tick, 49u);
    ASSERT_EQ(m->history.size(), 9u);
    EXPECT_EQ(m->history.front()->tick, 41u);
    for (const auto& h : m->history) EXPECT_EQ(state_of(h.get())->time_left_ms, int(50'000 - 8 * h->tick));

    // States of another picture are not taken for those of this one.
    ASSERT_TRUE(save_moment(some_moment(80), f.path / "y.frame", error));
    fs::copy_file(f.path / "y.states", f.path / "x.states", fs::copy_options::overwrite_existing);
    m = load_moment(file, error);
    ASSERT_TRUE(m);
    EXPECT_FALSE(state_of(m->current.get()) || m->previous || !m->history.empty());
    // A picture alone is enough; one saved anew does not keep the old files.
    ASSERT_TRUE(save_moment({nullptr, std::make_shared<axy::gfx::Frame>(*axy::gfx::load_frame(file, error)), {}}, file, error));
    EXPECT_FALSE(fs::exists(f.path / "x.states") || fs::exists(f.path / "x.previous.frame"));
    EXPECT_TRUE(load_moment(file, error));
    // A state that would be read out of bounds is refused.
    Moment bad = some_moment();
    auto wrong = std::make_shared<GameState>(*state_of(bad.current.get()));
    wrong->ball_count = 1000;
    auto damaged = std::make_shared<axy::gfx::Frame>(*bad.current);
    damaged->game = wrong;
    bad.current = damaged;
    ASSERT_TRUE(save_moment(bad, file, error));
    EXPECT_FALSE(load_moment(file, error));
    EXPECT_FALSE(load_moment(f.path / "none.frame", error));
}

namespace {
// Programs that stand in for those of this project, found before them.
class StandIn {
public:
    StandIn(const fs::path& dir, const char* name, const std::string& script) : before_(qgetenv("PATH")) {
        fs::create_directories(dir);
        std::ofstream(dir / name) << "#!/bin/sh\n" << script;
        fs::permissions(dir / name, fs::perms::owner_all);
        qputenv("PATH", QByteArray::fromStdString(dir.string()) + ":" + before_);
    }
    ~StandIn() { qputenv("PATH", before_); }
private:
    QByteArray before_;
};
std::string contents(const fs::path& p) { std::ifstream in(p, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }
bool wait_until(auto&& done, int limit_ms = 20'000) { QElapsedTimer t; t.start(); while (!done() && t.elapsed() < limit_ms) QApplication::processEvents(QEventLoop::AllEvents, 20); return done(); }
template <class T> T* named(QWidget* page, const QString& name) {
    for (T* w : page->findChildren<T*>()) {
        if (w->accessibleName() == name) return w;
        if constexpr (std::is_base_of_v<QAbstractButton, T>) if (w->text() == name) return w;
    }
    return nullptr;
}
// Writes white pictures and notes every request. Stops in the middle of one while the file "die" exists.
std::string painter_script(const fs::path& dir) {
    const std::string d = "'" + dir.string() + "'";
    return "echo start >> " + d + "/log\nwhile read -r line; do\n  printf '%s\\n' \"$line\" >> " + d + "/log\n"
        "  if [ -e " + d + "/die ]; then echo 'device lost' >&2; exit 3; fi\n"
        "  id=$(printf '%s' \"$line\" | sed 's/.*\"id\":\\([0-9]*\\).*/\\1/')\n"
        "  height=$(printf '%s' \"$line\" | sed 's/.*\"height\":\\([0-9]*\\).*/\\1/')\n"
        "  picture=$(printf '%s' \"$line\" | sed 's/.*\"picture\":\"\\([^\"]*\\)\".*/\\1/')\n"
        "  width=$((height * 4 / 3))\n"
        "  head -c $((width * height * 4)) /dev/zero | tr '\\000' '\\377' > \"$picture\"\n"
        "  printf '{\"id\":%s,\"ok\":true,\"width\":%s,\"height\":%s,\"tick\":50,\"state\":true,\"history\":9,\"gpu_ms\":2,\"draw_calls\":3,\"triangles\":4,\"scale\":1,' $id $width $height\n"
        "  printf '\"device\":{\"backend\":\"none\",\"name\":\"Stand-in\",\"driver\":\"1\",\"ray_query\":false,\"video_memory\":1048576},\"passes\":[[\"scene\",1.5],[\"bloom\",0.5]],'\n"
        "  printf '\"lights\":[{\"position\":[0.5,0.1,0.5],\"color\":[1,0.5,0],\"radius\":0.2,\"on_screen\":[100,50,30]},{\"position\":[0,0,0],\"color\":[1,1,1],\"radius\":1,\"on_screen\":null}],'\n"
        "  printf '\"surfaces\":[{\"name\":\"ball\",\"draws\":1,\"built\":2,\"triangles\":3,\"polish\":0,\"glow\":0}]}\\n'\ndone\n";
}
} // namespace
TEST(GraphicsPage, ShowsFeaturesTimesAndLightsAndSurvivesTheRenderer) {
    const Folder f;
    const StandIn painter(f.path / "bin", "airxonix-render", painter_script(f.path));
    std::string error;
    ASSERT_TRUE(save_moment(some_moment(), f.path / "x.frame", error)) << error;
    Project project(f.paths());
    MainWindow w(project);
    w.show();
    ASSERT_TRUE(w.show_page("graphics"));
    Page* page = w.current();
    QString why;
    ASSERT_TRUE(page->open(QString::fromStdString((f.path / "x.frame").string()), why)) << why.toStdString();
    const auto idle = [&] { return !page->busy(); };
    ASSERT_TRUE(wait_until(idle));
    auto* passes = named<QTableWidget>(page, "Time on the graphics card");
    ASSERT_TRUE(passes);
    ASSERT_EQ(passes->rowCount(), 3);
    EXPECT_EQ(passes->item(0, 0)->text(), "scene");
    EXPECT_EQ(passes->item(0, 2)->text(), "75 %");
    EXPECT_FALSE(named<QCheckBox>(page, "Ray traced shadows")->isEnabled()); // this device cannot
    EXPECT_EQ(named<QListWidget>(page, "Textures of the picture")->count(), 1);

    // Only what differs from the preset is sent; the frame once.
    named<QCheckBox>(page, "Shadows")->setChecked(false);
    ASSERT_TRUE(wait_until(idle));
    auto* part = named<QComboBox>(page, "Part of the picture");
    part->setCurrentIndex(part->findData("normals"));
    ASSERT_TRUE(wait_until(idle));
    const std::string log = contents(f.path / "log");
    const std::string last = log.substr(log.rfind('\n', log.size() - 2) + 1);
    EXPECT_NE(last.find("\"settings\":{\"debug.view\":\"normals\",\"graphics.shadows\":\"off\"}"), std::string::npos) << last;
    EXPECT_EQ(last.find("\"frame\""), std::string::npos);
    EXPECT_EQ(log.find("start", 1), std::string::npos);
    // Many wishes while one picture is made: the newest is drawn, not each of them.
    for (int i = 0; i < 20; ++i) part->setCurrentIndex(i % part->count());
    ASSERT_TRUE(wait_until(idle));
    const std::string later = contents(f.path / "log");
    EXPECT_LE(std::count(later.begin(), later.end(), '\n'), 6);
    EXPECT_NE(later.substr(later.rfind('\n', later.size() - 2)).find(part->currentData().toString().toStdString()), std::string::npos);

    // The renderer dies: the page goes on, and tries again when asked to.
    const QImage before = page->grab().toImage();
    std::ofstream(f.path / "die") << "";
    named<QPushButton>(page, "Draw again")->click();
    ASSERT_TRUE(wait_until(idle));
    EXPECT_EQ(passes->rowCount(), 0);
    EXPECT_NE(page->grab().toImage(), before);
    fs::remove(f.path / "die");
    named<QPushButton>(page, "Draw again")->click();
    ASSERT_TRUE(wait_until(idle));
    EXPECT_EQ(passes->rowCount(), 3);
    const std::string all = contents(f.path / "log");
    EXPECT_NE(all.substr(all.rfind("start")).find("\"frame\":"), std::string::npos); // the new process is told which picture
}
TEST(GraphicsPage, WorksWithoutTheRenderer) {
    const Folder f;
    const QByteArray path = qgetenv("PATH");
    qputenv("PATH", "/nowhere");
    std::string error;
    ASSERT_TRUE(save_moment(some_moment(), f.path / "x.frame", error));
    Project project(f.paths());
    MainWindow w(project);
    QString why;
    EXPECT_TRUE(w.page("graphics")->open(QString::fromStdString((f.path / "x.frame").string()), why));
    EXPECT_FALSE(w.page("graphics")->busy());
    qputenv("PATH", path);
}
TEST(GraphicsPage, TakesPicturesFromTheRunningGame) {
    const char* dir = std::getenv("AIRXONIX_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    const Folder f;
    const StandIn painter(f.path / "bin", "airxonix-render", painter_script(f.path));
    Project project(f.paths(), dir);
    MainWindow w(project);
    Page* page = w.page("graphics");
    auto* passes = named<QTableWidget>(page, "Time on the graphics card");
    named<QPushButton>(page, "Start the game")->click();
    ASSERT_TRUE(wait_until([&] { return !page->busy(); }, 60'000));
    EXPECT_EQ(passes->rowCount(), 3);
    named<QPushButton>(page, "Go on")->click(); // 250 steps
    ASSERT_TRUE(wait_until([&] { return !page->busy(); }, 60'000));
    const std::string log = contents(f.path / "log");
    const auto at = log.rfind("\"frame\":\"") + 9;
    std::string error;
    const auto m = load_moment(log.substr(at, log.find('"', at) - at), error);
    ASSERT_TRUE(m) << error;
    ASSERT_TRUE(state_of(m->current.get()));
    EXPECT_EQ(state_of(m->current.get())->screen, Screen::Play);
    EXPECT_GT(m->history.size(), 250u);
    named<QPushButton>(page, "Stop the game")->click();
    EXPECT_TRUE(wait_until([&] { return !project.running(); }));
}
// With the real renderer; only when the test runner has its turn on the graphics card.
TEST(GraphicsCard, DrawsAMomentAndItsParts) {
    if (!std::getenv("AIRXONIX_GPU_TESTS")) GTEST_SKIP() << "runs as editor.graphics_card";
    const Folder f;
    std::string error;
    ASSERT_TRUE(save_moment(some_moment(), f.path / "x.frame", error));
    QProcess p;
    p.start(QString(AXY_TRACE_DIRECTORY "/airxonix-render"), QStringList());
    ASSERT_TRUE(p.waitForStarted());
    const auto ask = [&](const std::string& more, const char* picture) {
        p.write(QByteArray::fromStdString("{\"id\":1,\"frame\":\"" + (f.path / "x.frame").string() + "\",\"height\":240,\"picture\":\"" + (f.path / picture).string() + "\"" + more + "}\n"));
        while (!p.canReadLine() && p.waitForReadyRead(60'000)) {}
        return p.readLine().toStdString();
    };
    const std::string whole = ask("", "whole");
    if (whole.find("\"ok\":true") == std::string::npos && whole.find("\"device\"") == std::string::npos && !fs::exists("/dev/dri")) GTEST_SKIP() << "no graphics card: " << whole;
    ASSERT_NE(whole.find("\"ok\":true"), std::string::npos) << whole;
    const auto normals = ask(",\"settings\":{\"debug.view\":\"normals\"}", "normals");
    ASSERT_NE(normals.find("\"ok\":true"), std::string::npos) << normals;
    EXPECT_NE(whole.find("\"passes\":[["), std::string::npos) << whole;
    EXPECT_EQ(contents(f.path / "whole").size(), 320u * 240 * 4);
    EXPECT_NE(contents(f.path / "whole"), contents(f.path / "normals"));
    EXPECT_NE(ask(",\"settings\":{\"graphics.nonsense\":\"1\"}", "none").find("\"ok\":false"), std::string::npos);
    EXPECT_FALSE(fs::exists(f.path / "none"));
    p.closeWriteChannel();
    EXPECT_TRUE(p.waitForFinished(10'000));
    EXPECT_EQ(p.exitCode(), 0);
}

// The game is started on its own, not as a part of the editor: with the level on the screen, saved or not.
TEST(Window, StartsTheGameForPlaytestsAndReplays) {
    const char* dir = std::getenv("AIRXONIX_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AIRXONIX_GAME_DIR is not set";
    const Folder f;
    const std::string d = "'" + f.path.string() + "'";
    const StandIn game(f.path / "bin", "airxonix-native", "for a in \"$@\"; do echo \"$a\"; case \"$a\" in *.axxlevel) cp \"$a\" " + d + "/played.axxlevel;; esac; done > " + d + "/new\nmv " + d + "/new " + d + "/arguments\n");
    Project project(f.paths(), dir);
    MainWindow w(project);
    const auto arguments = [&] {
        EXPECT_TRUE(wait_until([&] { return fs::exists(f.path / "arguments"); }));
        const QStringList list = QString::fromStdString(contents(f.path / "arguments")).split('\n', Qt::SkipEmptyParts);
        fs::remove(f.path / "arguments");
        return list;
    };
    const auto value = [](const QStringList& list, const char* option) { const auto at = list.indexOf(option); return at < 0 || at + 1 >= list.size() ? QString() : list[at + 1]; };

    CustomLevel level = CustomLevel::blank();
    level.name = "On the screen";
    level.filled_cells.set(cell_index(20, 20));
    std::string error;
    ASSERT_TRUE(save_level(level, f.path / "mine.axxlevel", error));
    QString why;
    ASSERT_TRUE(w.page("custom")->open(QString::fromStdString((f.path / "mine.axxlevel").string()), why)) << why.toStdString();
    QAction* playtest = nullptr;
    for (auto* a : w.page("custom")->findChildren<QAction*>()) if (a->text() == "Playtest") playtest = a;
    ASSERT_TRUE(playtest && playtest->isEnabled());
    fs::remove(f.path / "mine.axxlevel");       // what is played is the level on the screen
    playtest->trigger();
    const QStringList play = arguments();
    EXPECT_TRUE(value(play, "--custom-level").endsWith(".axxlevel"));
    EXPECT_TRUE(play.contains("--practice"));
    EXPECT_EQ(value(play, "--game-dir"), QString(dir));
    EXPECT_EQ(value(play, "--data-dir").toStdString(), (f.path / "data").string());
    const auto played = load_level(f.path / "played.axxlevel", error);
    ASSERT_TRUE(played) << error;
    EXPECT_TRUE(*played == level);

    Replay r;
    r.steps = 100;
    ASSERT_TRUE(r.save(f.path / "a.axyreplay", error)) << error;
    ASSERT_TRUE(w.page("replays")->open(QString::fromStdString((f.path / "a.axyreplay").string()), why));
    named<QPushButton>(w.page("replays"), "Play in the game")->click();
    EXPECT_EQ(value(arguments(), "--play-replay").toStdString(), (f.path / "a.axyreplay").string());
}

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    if (!qEnvironmentVariableIsSet("SDL_AUDIO_DRIVER")) qputenv("SDL_AUDIO_DRIVER", "dummy");
    qputenv("PATH", QByteArray(AXY_TRACE_DIRECTORY ":") + qgetenv("PATH"));
    QApplication app(argc, argv);
    return RUN_ALL_TESTS();
}
