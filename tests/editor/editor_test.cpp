#include <QApplication>
#include <QAction>
#include <QClipboard>
#include <QDialog>
#include <QElapsedTimer>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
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
    Folder() { std::string t = (fs::temp_directory_path() / "axy-editor-XXXXXX").string(); path = mkdtemp(t.data()); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
    axy::Paths paths() const { return {path / "data", path / "config", path / "cache", path / "state"}; }
};
void press(QWidget& w, QPointF at, Qt::MouseButton b = Qt::LeftButton) { QMouseEvent e(QEvent::MouseButtonPress, at, w.mapToGlobal(at), b, b, {}); QApplication::sendEvent(&w, &e); }
void drag(QWidget& w, QPointF at, Qt::MouseButton b = Qt::LeftButton) { QMouseEvent e(QEvent::MouseMove, at, w.mapToGlobal(at), Qt::NoButton, b, {}); QApplication::sendEvent(&w, &e); }
void release(QWidget& w, QPointF at, Qt::MouseButton b = Qt::LeftButton) { QMouseEvent e(QEvent::MouseButtonRelease, at, w.mapToGlobal(at), b, Qt::NoButton, {}); QApplication::sendEvent(&w, &e); }
Point2 cell_centre(int x, int z) { return {rules::kGridOrigin + (float(x) + 0.5f) * rules::kCell, rules::kGridOrigin + (float(z) + 0.5f) * rules::kCell}; }
struct Canvas {
    LevelDocument document;
    LevelCanvas canvas{document};
    Canvas() {
        QObject::connect(&document, &LevelDocument::changed, &canvas, [this] { canvas.set_level(document.level()); });
        canvas.resize(800, 800);
        canvas.fit();
    }
    QPointF at(Point2 p) const { return canvas.to_screen(p.x, p.z); }
};
} // namespace

TEST(Document, UndoRedoAndSavedState) {
    const Folder f;
    LevelDocument d;
    EXPECT_FALSE(d.modified());
    ASSERT_TRUE(d.add(ObjectKind::Stone, {0.45f, 0.5f}));
    d.edit("Rename", [](CustomLevel& l) { l.name = "A"; });
    d.edit("Nothing", [](CustomLevel&) {});
    EXPECT_EQ(d.undo_stack().count(), 2);
    QString error;
    ASSERT_TRUE(d.save(f.path / "a.axylevel", error)) << error.toStdString();
    EXPECT_FALSE(d.modified());
    d.undo_stack().undo();
    EXPECT_TRUE(d.modified());
    d.undo_stack().undo();
    EXPECT_TRUE(points(d.level().record.stones).empty());
    d.undo_stack().redo();
    d.undo_stack().redo();
    EXPECT_FALSE(d.modified());
    std::string e;
    EXPECT_TRUE(*load_level(f.path / "a.axylevel", e) == d.level());
}
TEST(Document, OneStrokeIsOneUndoStep) {
    LevelDocument d;
    const int first = d.new_stroke();
    for (int x = 3; x < 9; ++x) d.set_wall({x, 5}, true, first);
    d.set_wall({3, 6}, true, d.new_stroke());
    EXPECT_EQ(d.undo_stack().count(), 2);
    d.undo_stack().undo();
    EXPECT_TRUE(d.level().record.walls[5][8]);
    d.undo_stack().undo();
    EXPECT_TRUE(d.level() == CustomLevel::blank());
    d.set_wall({-1, 0}, true, d.new_stroke());
    d.set_wall({0, 20}, true, d.new_stroke());
    EXPECT_TRUE(d.level() == CustomLevel::blank());
}
TEST(Document, KeepsWithinTheRecordsRoom) {
    LevelDocument d;
    for (int i = 0; i < 16; ++i) EXPECT_TRUE(d.add(ObjectKind::Stump, {0.4f + float(i) * 0.01f, 0.5f}));
    EXPECT_FALSE(d.add(ObjectKind::Stump, {0.5f, 0.6f}));
    for (int i = 0; i < 9; ++i) EXPECT_TRUE(d.add(ObjectKind::Fruit, {0.4f + float(i) * 0.02f, 0.45f}));
    EXPECT_FALSE(d.add(ObjectKind::Fruit, {0.5f, 0.6f})); // a blank level has nine fruit
    EXPECT_FALSE(d.add(ObjectKind::Stone, {0, 0.5f}));    // x = 0 would mark an empty entry
}
TEST(Document, CopyAndPasteMoveWallsAndObjectsTogether) {
    LevelDocument d;
    d.set_wall({2, 2}, true, d.new_stroke());
    d.set_wall({3, 2}, true, d.new_stroke());
    d.add(ObjectKind::Stone, cell_centre(3, 3));
    d.add(ObjectKind::Stump, cell_centre(9, 9));
    const Fragment f = d.copy({2, 2, 2, 2});
    const auto g = Fragment::from_text(f.to_text());
    ASSERT_TRUE(g);
    EXPECT_EQ(g->walls, f.walls);
    d.paste(*g, {10, 12});
    EXPECT_TRUE(d.level().record.walls[12][10] && d.level().record.walls[12][11]);
    const auto stones = points(d.level().record.stones);
    ASSERT_EQ(stones.size(), 2u);
    EXPECT_NEAR(stones[1].x, cell_centre(11, 13).x, 1e-5);
    EXPECT_NEAR(stones[1].z, cell_centre(11, 13).z, 1e-5);
    d.paste(*g, {19, 19}); // the part outside the grid is dropped
    EXPECT_TRUE(d.level().record.walls[19][19]);
    d.erase({-5, -5, 30, 30}); // objects may also stand beside the wall grid
    EXPECT_TRUE(points(d.level().record.stones).empty());
    for (const char* bad : {"", "hello", "airxonix-fragment 2 1 1", "airxonix-fragment 1 1 1\nwall 1", "airxonix-fragment 1 1 1\nwall -5 2", "airxonix-fragment 1 1 1\nbomb 1 1", "airxonix-fragment 1 1 1\nstone nan 1"})
        EXPECT_FALSE(Fragment::from_text(bad)) << bad;
}
TEST(Document, SnapsAroundTheCentre) {
    const Point2 p = LevelDocument::snap({0.5071f, 0.4931f}, rules::kCell / 2);
    EXPECT_NEAR(p.x, 0.506f, 1e-6);
    EXPECT_NEAR(p.z, 0.494f, 1e-6);
    EXPECT_FLOAT_EQ(LevelDocument::snap({0.5071f, 0.4931f}, 0).x, 0.5071f);
}

TEST(Canvas, DrawsWallsWithTheMouse) {
    Canvas c;
    c.canvas.set_tool(Tool::Wall);
    press(c.canvas, c.at(cell_centre(4, 7)));
    drag(c.canvas, c.at(cell_centre(5, 7)));
    drag(c.canvas, c.at(cell_centre(6, 7)));
    release(c.canvas, c.at(cell_centre(6, 7)));
    for (int x = 4; x <= 6; ++x) EXPECT_TRUE(c.document.level().record.walls[7][x]) << x;
    EXPECT_EQ(c.document.undo_stack().count(), 1);
    press(c.canvas, c.at(cell_centre(5, 7)), Qt::RightButton);
    release(c.canvas, c.at(cell_centre(5, 7)), Qt::RightButton);
    EXPECT_FALSE(c.document.level().record.walls[7][5]);
}
TEST(Canvas, PlacesMovesAndDeletesObjects) {
    Canvas c;
    c.canvas.set_tool(Tool::Stone);
    press(c.canvas, c.at({0.4702f, 0.5009f}));
    release(c.canvas, c.at({0.4702f, 0.5009f}));
    ASSERT_EQ(points(c.document.level().record.stones).size(), 1u);
    EXPECT_NEAR(points(c.document.level().record.stones)[0].x, 0.470f, 1e-5); // snapped to half cells
    c.canvas.set_tool(Tool::Select);
    press(c.canvas, c.at({0.47f, 0.5f}));
    EXPECT_EQ(c.canvas.selected().kind, ObjectKind::Stone);
    drag(c.canvas, c.at({0.48f, 0.52f}));
    drag(c.canvas, c.at({0.53f, 0.56f}));
    release(c.canvas, c.at({0.53f, 0.56f}));
    EXPECT_NEAR(points(c.document.level().record.stones)[0].z, 0.56f, 0.004);
    EXPECT_EQ(c.document.undo_stack().count(), 2);
    EXPECT_TRUE(c.canvas.delete_selection());
    EXPECT_TRUE(points(c.document.level().record.stones).empty());
    c.document.undo_stack().undo();
    EXPECT_EQ(points(c.document.level().record.stones).size(), 1u);
}
TEST(Canvas, SelectsAnAreaAndPastesIt) {
    Canvas c;
    c.document.set_wall({2, 2}, true, c.document.new_stroke());
    press(c.canvas, c.at(cell_centre(3, 3)));
    drag(c.canvas, c.at(cell_centre(1, 1)));
    release(c.canvas, c.at(cell_centre(1, 1)));
    ASSERT_TRUE(c.canvas.area());
    EXPECT_EQ(*c.canvas.area(), QRect(1, 1, 3, 3));
    c.canvas.copy();
    c.canvas.select_area({10, 10, 1, 1});
    EXPECT_TRUE(c.canvas.paste());
    EXPECT_TRUE(c.document.level().record.walls[11][11]);
}

TEST(LevelMesh, HasTheGamesWallFaces) {
    CustomLevel l = CustomLevel::blank();
    const Mesh empty = level_mesh(l, nullptr, false);
    for (const auto& [z, x] : {std::pair{3, 3}, {3, 4}, {10, 10}}) l.record.walls[z][x] = 1;
    const Mesh m = level_mesh(l, nullptr, false);
    EXPECT_EQ(int(m.vertices.size() - empty.vertices.size()), analyse(l.record).wall_vertices);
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

TEST(TraceFile, RoundTripsAndDropsACutLine) {
    const Folder f;
    Trace t;
    t.mode = 4; t.required_length = 0.4f;
    t.walls.assign(400, 0);
    t.walls[21] = 1;
    t.stumps = {{0.4f, 0, 0.6f}};
    TraceSample s;
    s.tick = 12; s.length = 0.05f; s.speed = -0.02f; s.exit_open = true;
    s.nodes = {{0.5f, 0.005f, 0.4f, 1.5f, 0}, {0.5f, 0.005f, 0.397f, 1.5f, 0.003f}};
    s.items = {{4, 0.6f, 0, 0.5f}};
    const std::string text = trace_header(t) + trace_line(s) + trace_line(s);
    const auto write = [&](std::string_view data) { std::ofstream(f.path / "t.axytrace", std::ios::binary) << data; };
    write(text);
    std::string error;
    const auto r = load_trace(f.path / "t.axytrace", error);
    ASSERT_TRUE(r) << error;
    EXPECT_EQ(r->mode, 4);
    EXPECT_EQ(r->walls, t.walls);
    ASSERT_EQ(r->samples.size(), 2u);
    EXPECT_FLOAT_EQ(r->samples[1].nodes[1].distance, 0.003f);
    EXPECT_FLOAT_EQ(r->samples[1].speed, -0.02f);
    EXPECT_TRUE(r->samples[1].exit_open);
    write(std::string_view(text).substr(0, text.size() - 30));
    ASSERT_TRUE(load_trace(f.path / "t.axytrace", error)) << error;
    EXPECT_EQ(load_trace(f.path / "t.axytrace", error)->samples.size(), 1u);
    write(trace_header(t) + "{\"t\":1}\n" + trace_line(s));
    EXPECT_FALSE(load_trace(f.path / "t.axytrace", error));
    write(trace_header(t));
    EXPECT_FALSE(load_trace(f.path / "t.axytrace", error));
    write("{}");
    EXPECT_FALSE(load_trace(f.path / "t.axytrace", error));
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
    r.marks = {{1000, "grow", 1}};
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
    EXPECT_TRUE(cells.contains("Rainforest"));
    EXPECT_TRUE(cells.contains("1:40.0"));
    EXPECT_TRUE(cells.contains("damaged"));
}
TEST(Window, OpensSavedLevelsAndPassesThemToTheGame) {
    const Folder f;
    CustomLevel l = CustomLevel::blank();
    l.name = "Mine";
    std::string error;
    ASSERT_TRUE(save_level(l, f.path / "data/levels/mine.axylevel", error)) << error;
    Project project(f.paths(), f.path);
    MainWindow w(project);
    auto* files = w.page("custom")->findChild<QListWidget*>();
    ASSERT_TRUE(files);
    ASSERT_EQ(files->count(), 1);
    EXPECT_EQ(files->item(0)->text(), "Mine");
    QString why;
    EXPECT_TRUE(w.page("custom")->open(files->item(0)->data(Qt::UserRole).toString(), why)) << why.toStdString();
    const auto [program, arguments] = project.playtest_command(f.path / "a b.axylevel");
    const auto at = arguments.indexOf("--custom-level");
    ASSERT_GE(at, 0);
    EXPECT_EQ(arguments[at + 1].toStdString(), (f.path / "a b.axylevel").string());
    EXPECT_TRUE(arguments.contains("--practice"));
}
TEST(Window, ShowsTheOriginalInstallation) {
    const char* dir = std::getenv("AXY_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AXY_GAME_DIR is not set";
    const Folder f;
    Project project(f.paths(), dir);
    MainWindow w(project);
    QString error;
    for (const auto& [page, what] : {std::pair{"resources", "texture/les1"}, {"resources", "sound/eat1"}, {"levels", "jungle/20"}}) {
        ASSERT_TRUE(w.show_page(page));
        EXPECT_TRUE(w.current()->open(what, error)) << what;
    }
    EXPECT_FALSE(w.current()->open("jungle/21", error));
    // A copy of an original level must not count as the player's own.
    CustomLevel copy = CustomLevel::blank();
    copy.record = project.catalog()->records()[0];
    std::string e;
    ASSERT_TRUE(save_level(copy, f.path / "copy.axylevel", e));
    ASSERT_TRUE(w.page("custom")->open(QString::fromStdString((f.path / "copy.axylevel").string()), error));
    bool found = false;
    for (auto* tree : w.page("custom")->findChildren<QTreeWidget*>())
        for (int i = 0; i < tree->topLevelItemCount(); ++i) found |= tree->topLevelItem(i)->text(1).contains("original level");
    EXPECT_TRUE(found);
}

// The pages that run the user's game in the background and show what came out.
TEST(Window, TakesDataFromTheRunningGame) {
    const char* dir = std::getenv("AXY_GAME_DIR");
    if (!dir) GTEST_SKIP() << "AXY_GAME_DIR is not set";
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

    w.page("animation")->findChild<QSpinBox*>()->setValue(5);
    button("animation", "Record from the game")->click();
    ASSERT_TRUE(finish());
    EXPECT_GT(w.page("animation")->findChildren<QTableWidget*>().last()->rowCount(), 5);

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
