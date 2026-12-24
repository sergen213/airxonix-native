#include <QApplication>
#include <QAction>
#include <QClipboard>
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

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    if (!qEnvironmentVariableIsSet("SDL_AUDIO_DRIVER")) qputenv("SDL_AUDIO_DRIVER", "dummy");
    qputenv("PATH", QByteArray(AXY_TRACE_DIRECTORY ":") + qgetenv("PATH"));
    QApplication app(argc, argv);
    return RUN_ALL_TESTS();
}
