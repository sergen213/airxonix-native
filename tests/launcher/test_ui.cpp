#include <QApplication>
#include <QDir>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QSlider>
#include <QTableWidget>
#include <QScrollBar>
#include <QTest>
#include <gtest/gtest.h>
#include "fixture.h"
#include "launcher/image_cache.h"
#include "launcher/import_wizard.h"
#include "launcher/main_window.h"
#include "launcher/path_picker.h"
#include "launcher/theme.h"

using namespace airxonix;
using namespace airxonix::launcher;
using namespace airxonix::launcher::test;

namespace {
template <class T = QWidget> T* find(QWidget& root, const char* name) {
    auto* w = root.findChild<T*>(name);
    EXPECT_NE(w, nullptr) << name;
    return w;
}
// The central widget: a replaced one may still wait for its deletion.
template <class T = QWidget> T* find(MainWindow& window, const char* name) { return find<T>(*window.centralWidget(), name); }
QWidget* page(MainWindow& w) { return w.centralWidget()->findChildren<QStackedWidget*>().first()->currentWidget(); }
void click(MainWindow& w, const char* name) { if (auto* b = find<QAbstractButton>(w, name)) b->click(); }
bool idle(MainWindow& w) { return QTest::qWaitFor([&] { return !w.context().busy(); }, 5000); }
QString banner(MainWindow& w) {
    for (auto* b : w.centralWidget()->findChildren<QFrame*>("banner")) if (b->isVisibleTo(w.centralWidget())) return b->findChildren<QLabel*>().last()->text();
    return {};
}

struct Launcher : testing::Test {
    World world;
    std::unique_ptr<MainWindow> window;
    MainWindow& open() {
        window = std::make_unique<MainWindow>(world.services());
        window->show();
        QTest::qWait(1);
        return *window;
    }
    Settings saved() { window->context().settings.flush(); return Settings::load(world.paths.config_file()); }
    void answer_name(const char* text) {
        auto* d = QApplication::activeModalWidget() ? qobject_cast<QInputDialog*>(QApplication::activeModalWidget()) : window->findChild<QInputDialog*>("name");
        ASSERT_NE(d, nullptr);
        d->setTextValue(text);
        d->accept();
        QTest::qWait(1);
    }
};
} // namespace

// ---- start -------------------------------------------------------------------------------------------------------
TEST_F(Launcher, FirstStartShowsTheWizard) {
    auto& w = open();
    ASSERT_NE(w.wizard(), nullptr);
    for (const char* name : {"import_cd", "import_installer", "import_archive", "import_disc", "search", "choose_folder", "earlier_import", "exit"}) EXPECT_TRUE(find<QAbstractButton>(w, name)->isEnabled()) << name;
    EXPECT_FALSE(find<QAbstractButton>(w, "verify_installation")->isEnabled());
    click(w, "skip"); // usable without data
    EXPECT_EQ(w.wizard(), nullptr);
    for (int i = 0; i < PageCount; ++i) { w.open_page(PageId(i)); EXPECT_NE(page(w), nullptr); }
}
TEST_F(Launcher, InstalledGameGoesStraightToPlay) {
    const auto dir = world.install();
    auto& w = open();
    EXPECT_EQ(w.wizard(), nullptr);
    EXPECT_EQ(w.page(), PlayPage);
    EXPECT_EQ(saved().game_dir, dir);
}
TEST_F(Launcher, DamagedInstallationOffersRepairFromItsOwnMedia) {
    const auto dir = world.install();
    world.installer.damaged = {dir};
    put(world.paths.installs() / "original.iso", "x");
    auto& w = open();
    EXPECT_EQ(w.page(), InstallationPage);
    EXPECT_TRUE(banner(w).contains("program.exe"));
    click(w, "repair");
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(world.installer.repaired_from, world.paths.installs() / "original.iso");
    EXPECT_TRUE(QTest::qWaitFor([&] { return w.context().ready(); }));
}
TEST_F(Launcher, WithoutTheOriginalProgramItIsReadyToPlay) {
    world.installer.bare = {world.install()};
    auto& w = open();
    EXPECT_EQ(w.page(), PlayPage);
    EXPECT_EQ(w.context().state.condition(), Condition::Good);
    for (const auto* label : page(w)->findChildren<QLabel*>()) EXPECT_FALSE(label->text().contains("missing")) << label->text().toStdString();
    w.open_page(InstallationPage);
    EXPECT_TRUE(banner(w).contains("Ready to play") && banner(w).contains("program.exe") && banner(w).contains("Repair")) << banner(w).toStdString();
    EXPECT_TRUE(find<QAbstractButton>(w, "repair")->isEnabled());
}
TEST_F(Launcher, MissingMusicIsPlayableAndSaid) {
    world.installer.silent = {world.install()};
    fs::remove_all(world.installer.known[0].game_dir / "music");
    auto& w = open();
    EXPECT_TRUE(w.context().ready());
    w.open_page(InstallationPage);
    EXPECT_TRUE(banner(w).contains("without music")) << banner(w).toStdString();
}

// ---- wizard ------------------------------------------------------------------------------------------------------
TEST_F(Launcher, WizardImportsAndPlays) {
    world.installer.info = FakeInstaller::good_media();
    world.installer.media = {"/downloads/AirXonix.zip"};
    script(world.binary, "echo \"$@\" > '" + (world.temp.path / "args").string() + "'");
    auto& w = open();
    ASSERT_TRUE(QTest::qWaitFor([&] { return w.centralWidget()->findChild<QAbstractButton*>("media") != nullptr; }));
    click(w, "media");
    ASSERT_TRUE(idle(w));
    ASSERT_EQ(w.wizard()->step(), ImportWizard::Check);
    EXPECT_TRUE(find<QLabel>(w, "media_facts")->text().contains("AirXonix.zip → setup.exe"));
    EXPECT_FALSE(find<QAbstractButton>(w, "in_place")->isVisibleTo(w.centralWidget()));
    find<QLineEdit>(w, "destination")->setText(QString::fromStdString(world.temp.path / "sd card"));
    click(w, "import");
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(w.wizard()->step(), ImportWizard::Finished);
    EXPECT_EQ(world.installer.import_root, world.temp.path / "sd card");
    EXPECT_EQ(saved().game_dir, world.temp.path / "sd card/airxonix-1.37-milka-en");
    click(w, "play");
    ASSERT_TRUE(QTest::qWaitFor([&] { return fs::exists(world.temp.path / "args") && !w.game().running(); }));
    EXPECT_EQ(slurp(world.temp.path / "args"), "--skip-launcher\n");
    EXPECT_TRUE(QTest::qWaitFor([&] { return w.isVisible(); }));
}
TEST_F(Launcher, WizardExplainsTheWrongGame) {
    world.installer.info.code = installer::Error::WrongGame;
    world.installer.info.other_game = "Another Title";
    auto& w = open();
    w.wizard()->open_paths({"/downloads/readme.txt", "/downloads/AirXonix.ISO"});
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(w.wizard()->step(), ImportWizard::Source);
    EXPECT_TRUE(banner(w).contains("another game") && banner(w).contains("Another Title"));
    w.wizard()->open_paths({"/downloads/readme.txt"});
    EXPECT_TRUE(banner(w).contains("cannot contain"));
}
TEST_F(Launcher, SeveralEditionsAreImportedSideBySide) {
    world.install("airxonix-1.37-milka-hr");
    world.installer.info = FakeInstaller::five_editions();
    world.installer.info.required_bytes = 0;
    auto& w = open();
    w.open_wizard("/downloads/disc.iso");
    ASSERT_TRUE(idle(w));
    ASSERT_EQ(w.wizard()->step(), ImportWizard::Check);
    const auto boxes = w.centralWidget()->findChildren<QAbstractButton*>("edition");
    ASSERT_EQ(boxes.size(), 5);
    EXPECT_EQ(boxes[2]->text(), "AirXonix 1.37, Croatian (Milka CD)");
    EXPECT_TRUE(boxes[1]->isChecked()); // English, the language of the launcher
    EXPECT_TRUE(boxes[2]->accessibleDescription().contains("already imported"));
    boxes[1]->setChecked(false);
    EXPECT_FALSE(find<QAbstractButton>(w, "import")->isEnabled());
    for (const int i : {1, 2, 4}) boxes[i]->setChecked(true);
    // Three installations, but the space for unpacking only once: the editions are imported one after the other.
    EXPECT_TRUE(boxes[1]->accessibleDescription().startsWith("about 9.0 MB")) << boxes[1]->accessibleDescription().toStdString();
    const QString space = find<QLabel>(w, "space")->text();
    EXPECT_TRUE(space.contains("about 27.0 MB") && space.contains("import: 118.0 MB")) << space.toStdString();
    EXPECT_EQ(find<QAbstractButton>(w, "import")->text(), "Import 3 editions");
    world.installer.import_error = installer::Error::ExtractFailed;
    world.installer.failing_edition = "airxonix-1.37-milka-en";
    click(w, "import");
    ASSERT_TRUE(idle(w));
    ASSERT_EQ(w.wizard()->step(), ImportWizard::Finished);
    EXPECT_EQ(world.installer.repaired_from, "/downloads/disc.iso"); // the one that was there is refreshed, not duplicated
    EXPECT_EQ(world.installer.known.size(), 2u);
    auto* active = find<QComboBox>(w, "active_edition");
    ASSERT_EQ(active->count(), 2);
    active->setCurrentIndex(1);
    emit active->activated(1);
    EXPECT_EQ(saved().game_dir, world.paths.installs() / "airxonix-1.37-milka-sl");
    EXPECT_TRUE(w.context().ready());
    const auto labels = w.wizard()->findChildren<QLabel*>("muted");
    EXPECT_TRUE(std::ranges::any_of(labels, [](const QLabel* l) { return l->text().contains("English (Milka CD): The game files could not be unpacked"); }));
}
TEST_F(Launcher, WizardCopiesSavedGamesOnlyWhenAsked) {
    world.installer.info = FakeInstaller::good_media();
    world.installer.info.editions = {FakeInstaller::edition("en", {"gameinf.bin", "hscore.bin"})};
    auto& w = open();
    const auto run = [&](bool copy) {
        w.open_wizard("/downloads/copy.zip");
        EXPECT_TRUE(idle(w));
        auto* toggle = find<QAbstractButton>(w, "copy_saves");
        EXPECT_TRUE(QTest::qWaitFor([&] { return toggle->isVisible(); })); // a new central widget is shown by a later event
        EXPECT_FALSE(toggle->isChecked());
        toggle->setChecked(copy);
        click(w, "import");
        EXPECT_TRUE(idle(w));
    };
    run(false);
    EXPECT_FALSE(fs::exists(world.paths.data / "profiles/default/gameinf.bin"));
    run(true);
    EXPECT_EQ(slurp(world.paths.data / "profiles/default/gameinf.bin"), game_info(7));
}
TEST_F(Launcher, WizardReadsTheDiscInTheDrive) {
    auto& w = open();
    click(w, "import_cd");
    ASSERT_TRUE(idle(w));
    EXPECT_TRUE(banner(w).contains("no disc"));
    world.installer.discs = {"/dev/sr0"};
    world.installer.info = FakeInstaller::good_media();
    world.installer.info.file_size = 0;
    click(w, "import_cd");
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.context().busy() && w.wizard()->step() == ImportWizard::Check; }));
    EXPECT_TRUE(find<QLabel>(w, "media_facts")->text().contains("Disc: /dev/sr0"));
}
TEST_F(Launcher, EditionsAreSwitchedAndRemoved) {
    const auto english = world.install(), croatian = world.install("airxonix-1.37-milka-hr");
    auto& w = open();
    w.open_page(InstallationPage);
    ASSERT_EQ(page(w)->findChildren<QAbstractButton*>("use_edition").size(), 2);
    page(w)->findChildren<QAbstractButton*>("use_edition")[1]->click();
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(saved().game_dir, croatian);
    QTest::qWait(1); // the old rows are deleted later
    const auto remove = page(w)->findChildren<QAbstractButton*>("remove_edition");
    ASSERT_EQ(remove.size(), 2);
    remove[1]->click();
    auto* question = page(w)->findChild<QMessageBox*>("question");
    ASSERT_NE(question, nullptr);
    EXPECT_TRUE(world.installer.removed.empty()); // asks first
    for (auto* b : question->buttons()) if (question->buttonRole(b) == QMessageBox::AcceptRole) b->click();
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(world.installer.removed, std::vector<fs::path>{croatian});
    EXPECT_EQ(saved().game_dir, english); // the active one is gone, so the other takes over
    EXPECT_TRUE(w.context().ready());
}
TEST_F(Launcher, WizardCancelsAndCanGoOn) {
    world.installer.info = FakeInstaller::good_media();
    world.installer.hold = true;
    auto& w = open();
    w.wizard()->open_source("/downloads/a.zip");
    ASSERT_TRUE(idle(w));
    find<QLineEdit>(w, "destination")->setText(QString::fromStdString(world.temp.path / "x"));
    click(w, "import");
    EXPECT_EQ(w.wizard()->step(), ImportWizard::Working);
    QTest::qWait(80);
    w.gamepad().press(PadButton::Back);
    ASSERT_TRUE(idle(w));
    EXPECT_TRUE(world.installer.saw_cancel);
    EXPECT_EQ(w.wizard()->step(), ImportWizard::Check);
    world.installer.hold = false;
    world.installer.import_error = installer::Error::ExtractFailed;
    click(w, "import");
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(find<QLabel>(w, "result_title")->text(), "The game files could not be unpacked");
    EXPECT_FALSE(w.context().ready());
}
TEST_F(Launcher, WizardUsesAFolderInPlace) {
    world.installer.info = FakeInstaller::good_media();
    world.installer.info.kind = installer::MediaKind::Directory;
    const fs::path dir = world.temp.path / "Program Files/AirXonix";
    fs::create_directories(dir);
    auto& w = open();
    w.wizard()->open_source(QString::fromStdString(dir));
    ASSERT_TRUE(idle(w));
    click(w, "in_place");
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(saved().game_dir, dir);
    EXPECT_EQ(find<QLabel>(w, "result_title")->text(), "Your game is ready, but silent");
}
TEST_F(Launcher, NotEnoughSpaceBlocksTheImport) {
    world.installer.info = FakeInstaller::good_media();
    world.installer.info.required_bytes = uint64_t(1) << 60;
    auto& w = open();
    w.wizard()->open_source("/downloads/a.zip");
    ASSERT_TRUE(idle(w));
    EXPECT_FALSE(find<QAbstractButton>(w, "import")->isEnabled());
}
TEST_F(Launcher, ClosingDuringAnImportAsksFirst) {
    world.installer.info = FakeInstaller::good_media();
    world.installer.hold = true;
    auto& w = open();
    w.wizard()->open_source("/downloads/a.zip");
    ASSERT_TRUE(idle(w));
    find<QLineEdit>(w, "destination")->setText(QString::fromStdString(world.temp.path / "x"));
    click(w, "import");
    w.close();
    EXPECT_TRUE(w.isVisible());
    auto* question = w.findChild<QMessageBox*>("question");
    ASSERT_NE(question, nullptr);
    for (auto* b : question->buttons()) if (question->buttonRole(b) == QMessageBox::AcceptRole) b->click();
    EXPECT_TRUE(QTest::qWaitFor([&] { return !w.isVisible(); }));
    EXPECT_TRUE(world.installer.saw_cancel);
}

// ---- settings ----------------------------------------------------------------------------------------------------
TEST_F(Launcher, EveryGraphicsOptionHasAControlAndMakesThePresetCustom) {
    world.install();
    auto& w = open();
    auto& settings = w.context().settings;
    // {page, control}: together these must cover every field of render::Options, trail and capture.
    const std::vector<std::pair<PageId, const char*>> controls{
        {GraphicsPage, "enhanced"}, {GraphicsPage, "smooth"}, {GraphicsPage, "textures"}, {GraphicsPage, "geometry"}, {GraphicsPage, "materials"}, {GraphicsPage, "lighting"}, {GraphicsPage, "max_lights"}, {GraphicsPage, "ambient"}, {GraphicsPage, "emissive"},
        {GraphicsPage, "shadows"}, {GraphicsPage, "contact_shadows"}, {GraphicsPage, "ambient_occlusion"}, {GraphicsPage, "indirect"}, {GraphicsPage, "reflections"}, {GraphicsPage, "particles"}, {GraphicsPage, "bloom"}, {GraphicsPage, "sharpening"},
        {GraphicsPage, "saturation"}, {GraphicsPage, "contrast"}, {GraphicsPage, "exposure"}, {GraphicsPage, "aa"}, {GraphicsPage, "render_scale"}, {GraphicsPage, "upscaler"}, {GraphicsPage, "dynamic_resolution"}, {GraphicsPage, "target_frame_ms"}, {GraphicsPage, "lowest_scale"}, {GraphicsPage, "trail"}, {GraphicsPage, "capture"},
        {RayTracingPage, "rt_shadows"}, {RayTracingPage, "rt_reflections"}, {RayTracingPage, "rt_ambient_occlusion"}, {RayTracingPage, "rt_indirect"}, {RayTracingPage, "rt_quality"}, {RayTracingPage, "denoise"}};
    for (const auto& [id, name] : controls) {
        w.open_page(id);
        settings.change([](Settings& s) { s.apply(Preset::EnhancedHigh); });
        const auto before = settings.get().graphics;
        const auto trail = settings.get().trail, capture = settings.get().capture;
        auto* control = page(w)->findChild<QWidget*>(name);
        ASSERT_NE(control, nullptr) << name;
        if (auto* choice = qobject_cast<QComboBox*>(control)) choice->setCurrentIndex(choice->currentIndex() ? 0 : 1);
        else if (auto* toggle = qobject_cast<QAbstractButton*>(control)) toggle->toggle();
        else if (auto* slider = control->findChild<QSlider*>()) slider->setValue(slider->value() == slider->maximum() ? slider->minimum() : slider->maximum());
        else control->findChildren<QPushButton*>().first()->click();
        EXPECT_FALSE(settings.get().graphics == before && settings.get().trail == trail && settings.get().capture == capture) << name;
        EXPECT_EQ(settings.get().preset, Preset::Custom) << name;
    }
    w.open_page(GraphicsPage);
    settings.change([](Settings& s) { s.apply(Preset::RayTracingUltra); });
    for (const char* name : {"reduced_effects", "reduced_flashing", "clean_counters", "calm_water"}) find<QAbstractButton>(*page(w), name)->click(); // belong to every preset
    w.open_page(DisplayPage);
    find<QAbstractButton>(*page(w), "hdr")->click();
    EXPECT_EQ(settings.get().preset, Preset::RayTracingUltra);
    EXPECT_TRUE(!settings.get().clean_counters && settings.get().calm_water);
    EXPECT_TRUE(settings.get().graphics.reduced_flashing && settings.get().graphics.hdr);
}
TEST_F(Launcher, PresetFollowsTheValues) {
    world.install();
    auto& w = open();
    w.open_page(GraphicsPage);
    auto* preset = find<QComboBox>(*page(w), "preset");
    for (int p = 0; p < int(Preset::Custom); ++p) {
        preset->setCurrentIndex(p);
        EXPECT_EQ(saved().preset, Preset(p));
        Settings want;
        want.apply(Preset(p));
        EXPECT_EQ(saved().graphics, want.graphics) << p;
    }
    preset->setCurrentIndex(int(Preset::EnhancedHigh));
    auto* bloom = page(w)->findChild<QSlider*>("bloom_slider");
    ASSERT_NE(bloom, nullptr);
    const int original = bloom->value();
    bloom->setValue(100);
    EXPECT_EQ(preset->currentIndex(), int(Preset::Custom));
    bloom->setValue(original);
    EXPECT_EQ(preset->currentIndex(), int(Preset::EnhancedHigh));
}
TEST_F(Launcher, OpeningPagesChangesNothing) {
    world.install();
    Settings odd;
    odd.apply(Preset::EnhancedHigh);
    odd.fps_limit = 77; odd.width = 1111; odd.height = 555; odd.window_mode = WindowMode::Windowed; odd.display = 9; odd.graphics.sharpening = 0.123f; odd.graphics.exposure = 1.017f; odd.bindings[Action::Accept].button = 25; odd.bindings[Action::Up].key = 0xFE; odd.preset = Preset::Custom; odd.step_ms = 12;
    odd.audio_device = "Gone";
    odd.game_dir = world.installer.known[0].game_dir;
    ASSERT_TRUE(odd.save(world.paths.config_file()));
    const auto before = slurp(world.paths.config_file());
    auto& w = open();
    for (int i = 0; i < PageCount; ++i) w.open_page(PageId(i));
    window.reset();
    EXPECT_EQ(slurp(world.paths.config_file()), before);
}
TEST_F(Launcher, KeysAreCaptured) {
    world.install();
    auto& w = open();
    w.open_page(InputPage);
    auto* up = find<QPushButton>(*page(w), "key_up");
    const auto capture = [&](int key, Qt::KeyboardModifiers m = {}) { up->click(); QTest::keyClick(up, Qt::Key(key), m); return w.context().settings.get().bindings[Action::Up].key; };
    EXPECT_EQ(capture(Qt::Key_W), 'W');
    EXPECT_EQ(up->text(), "W");
    EXPECT_EQ(capture(Qt::Key_Space), 0x20);
    EXPECT_EQ(up->text(), "Space"); // the release did not start another capture
    EXPECT_EQ(capture(Qt::Key_Tab), 0x09);
    EXPECT_EQ(capture(Qt::Key_8, Qt::KeypadModifier), 0x68);
    EXPECT_EQ(capture(Qt::Key_Escape), 0x68); // unchanged
    EXPECT_EQ(w.page(), InputPage);
    auto* back = find<QPushButton>(*page(w), "key_back");
    EXPECT_EQ(back->text(), "Escape");
    back->click();
    QTest::keyClick(back, Qt::Key_X);
    back->click();
    QTest::keyClick(back, Qt::Key_Escape); // the only action that takes it
    EXPECT_EQ(w.context().settings.get().bindings[Action::Back].key, 0x1B);
    find<QAbstractButton>(*page(w), "clear_up")->click();
    EXPECT_EQ(up->text(), "Not used");
    find<QAbstractButton>(*page(w), "default_bindings")->click();
    EXPECT_EQ(saved().bindings, Bindings());
}
TEST_F(Launcher, AKeyBelongsToOneAction) {
    world.install();
    auto& w = open();
    w.open_page(InputPage);
    const auto bindings = [&] { return w.context().settings.get().bindings; };
    EXPECT_EQ(banner(w), "");
    auto* left = find<QPushButton>(*page(w), "key_left");
    left->click();
    QTest::keyClick(left, Qt::Key_Right);
    EXPECT_EQ(bindings()[Action::Left].key, 0x27);
    EXPECT_EQ(bindings()[Action::Right].key, 0);
    EXPECT_EQ(find<QPushButton>(*page(w), "key_right")->text(), "Not used");
    EXPECT_TRUE(banner(w).contains("Arrow right") && banner(w).contains("now belongs to"));
    // A closed list is opened by the arrows, never stepped through: that would strip other actions on the way.
    auto* pad = find<QComboBox>(*page(w), "pad_accept");
    pad->setFocus();
    w.gamepad().press(PadButton::Right);
    EXPECT_EQ(bindings()[Action::Accept].button, 0);
    pad->setCurrentIndex(pad->findText("B / Circle (right button)"));
    EXPECT_EQ(bindings()[Action::Accept].button, 1);
    EXPECT_EQ(bindings()[Action::Back].button, -1);
}

// ---- profiles, replays, own levels -------------------------------------------------------------------------------
TEST_F(Launcher, ManagesProfiles) {
    world.install();
    put(world.installer.known[0].game_dir / "gameinf.bin", game_info(7));
    auto& w = open();
    w.open_page(ProfilesPage);
    find<QAbstractButton>(*page(w), "new_profile")->click();
    answer_name("Ada");
    EXPECT_TRUE(fs::is_directory(world.paths.data / "profiles/Ada"));
    find<QAbstractButton>(*page(w), "use_profile")->click();
    EXPECT_EQ(saved().profile, "Ada");
    find<QAbstractButton>(*page(w), "rename_profile")->click();
    answer_name("Eve");
    EXPECT_EQ(saved().profile, "Eve");
    find<QAbstractButton>(*page(w), "find_saves")->click();
    ASSERT_TRUE(idle(w));
    find<QAbstractButton>(*page(w), "found_saves")->click();
    answer_name("Eve");
    EXPECT_EQ(slurp(world.paths.data / "profiles/Eve/gameinf.bin"), game_info(7));
    find<QAbstractButton>(*page(w), "backup")->click();
    EXPECT_EQ(find<QListWidget>(*page(w), "backups")->count(), 1);
    find<QAbstractButton>(*page(w), "new_profile")->click();
    answer_name("../evil");
    EXPECT_TRUE(banner(w).contains("name cannot be used"));
    EXPECT_EQ(find<QTableWidget>(*page(w), "profiles")->rowCount(), 1);
}
TEST_F(Launcher, WatchesReplays) {
    world.install();
    world.directory_arguments = {"--data-dir", world.paths.data.string()};
    put(world.paths.data / "replays/first.axyreplay", "AXYREPLAY 1\n{\"mode\":1,\"level\":4,\"score\":4200,\"steps\":25000,\"step_ms\":8}\n");
    script(world.binary, "for a in \"$@\"; do echo \"$a\"; done > '" + (world.temp.path / "args").string() + "'");
    auto& w = open();
    EXPECT_FALSE(find<QAbstractButton>(w, "watch")->isEnabled());
    find<QListWidget>(w, "replays")->setCurrentRow(0);
    EXPECT_TRUE(find<QListWidget>(w, "replays")->item(0)->text().startsWith("Two, level 4 – 4,200 points – 3:20")) << find<QListWidget>(w, "replays")->item(0)->text().toStdString();
    click(w, "watch");
    ASSERT_TRUE(QTest::qWaitFor([&] { return fs::exists(world.temp.path / "args") && !w.game().running(); }));
    EXPECT_EQ(slurp(world.temp.path / "args"), "--data-dir\n" + world.paths.data.string() + "\n--skip-launcher\n--play-replay\n" + (world.paths.data / "replays/first.axyreplay").string() + "\n");
}
TEST_F(Launcher, OwnLevelsArePlayedAsPractice) {
    world.install();
    put(world.paths.data / "levels/My maze.axxlevel", "x");
    script(world.binary, "for a in \"$@\"; do echo \"$a\"; done > '" + (world.temp.path / "args").string() + "'");
    auto& w = open();
    click(w, "play_level");
    ASSERT_TRUE(QTest::qWaitFor([&] { return fs::exists(world.temp.path / "args") && !w.game().running(); }));
    EXPECT_EQ(slurp(world.temp.path / "args"), "--skip-launcher\n--practice\n--custom-level\n" + (world.paths.data / "levels/My maze.axxlevel").string() + "\n");
}

// ---- the game and its tools ----------------------------------------------------------------------------------------
TEST_F(Launcher, ReportsAFailingGame) {
    world.install();
    script(world.binary, "echo 'something broke'; exit 5");
    auto& w = open();
    click(w, "play");
    ASSERT_TRUE(QTest::qWaitFor([&] { return w.findChild<QMessageBox*>("problem") != nullptr; }));
    EXPECT_TRUE(w.findChild<QMessageBox*>("problem")->informativeText().contains("something broke"));
    EXPECT_TRUE(w.isVisible());
}
TEST_F(Launcher, SelfTestResultsAreNeverUpgraded) {
    world.install();
    script(world.binary, "for f; do :; done; echo '{\"tests\":[{\"name\":\"a\",\"status\":\"PASS\"},{\"name\":\"b\",\"status\":\"MAYBE\"}]}' > \"$f\"");
    auto& w = open();
    w.open_page(DiagnosticsPage);
    find<QAbstractButton>(*page(w), "self_test")->click();
    ASSERT_TRUE(idle(w));
    EXPECT_TRUE(banner(w).contains("not everything was checked")) << banner(w).toStdString();
    EXPECT_EQ(find<QTableWidget>(*page(w), "results")->item(1, 0)->text(), "UNVERIFIED");
}
TEST_F(Launcher, BenchmarkIsReadForPeople) {
    world.install();
    script(world.binary, "printf 'preset enhanced-high\\nresolution 1920x1080\\nbackend vulkan\\ndevice Some Card\\nfps_average 143.6\\nframe_ms_average 6.964\\nfps_1_percent_low 41.2\\nfps_0.1_percent_low 12.0\\ngpu_ms_average 4.1\\ncpu_ms_average 1.2\\n'");
    auto& w = open();
    w.open_page(DiagnosticsPage);
    find<QAbstractButton>(*page(w), "benchmark")->click();
    ASSERT_TRUE(idle(w));
    const auto text = banner(w);
    EXPECT_TRUE(text.contains("144 pictures per second") && text.contains("41 per second") && text.contains("Some Card") && text.contains("lower preset")) << text.toStdString();
}
TEST_F(Launcher, ToolsStartTheEditorAndClearTheCache) {
    world.install();
    script(world.editor, "echo \"$@\" > '" + (world.temp.path / "args").string() + "'");
    const fs::path pictures = image_cache_directory(world.paths), foreign = world.paths.cache / "textures/other/0-edge2-2x.axytex";
    put(pictures / "0123456789abcdef-edge2-2x.axytex", std::string(5000, 'x'));
    put(foreign, "x");
    auto& w = open();
    w.open_page(ToolsPage);
    find<QAbstractButton>(*page(w), "tool_levels")->click();
    EXPECT_TRUE(QTest::qWaitFor([&] { return slurp(world.temp.path / "args") == "--page levels\n"; }));
    auto* clear = find<QAbstractButton>(*page(w), "clear_cache");
    ASSERT_TRUE(QTest::qWaitFor([&] { return clear->isEnabled(); }));
    clear->click();
    ASSERT_TRUE(idle(w));
    EXPECT_FALSE(fs::exists(pictures / "0123456789abcdef-edge2-2x.axytex"));
    EXPECT_TRUE(fs::exists(foreign)); // of another game
    find<QAbstractButton>(*page(w), "validate")->click();
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(w.page(), InstallationPage);
    EXPECT_EQ(world.installer.full_checks, 1);
}

// ---- navigation, languages -----------------------------------------------------------------------------------------
TEST_F(Launcher, ControllerReachesEveryControlOfEveryPage) {
    world.install();
    auto& w = open();
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
    auto& pad = w.gamepad();
    for (int id = 0; id < PageCount; ++id) {
        w.open_page(PageId(id));
        pad.press(PadButton::Left);
        pad.press(PadButton::Right);
        ASSERT_TRUE(page(w)->isAncestorOf(QApplication::focusWidget())) << id;
        QSet<QWidget*> wanted, reached;
        for (auto* c : page(w)->findChildren<QWidget*>()) if (c->isVisible() && c->isEnabled() && (c->focusPolicy() & Qt::TabFocus) && !c->focusProxy() && !(c->property("segment").isValid() && !static_cast<QPushButton*>(c)->isChecked())) wanted << c; // arrows move inside a segmented control
        for (int i = 0; i < 400 && page(w)->isAncestorOf(QApplication::focusWidget()); ++i) { reached << QApplication::focusWidget(); pad.press(PadButton::Down); }
        for (auto* c : wanted - reached) ADD_FAILURE() << "page " << id << ": " << c->metaObject()->className() << " " << c->objectName().toStdString();
    }
    w.open_page(GraphicsPage);
    find(*page(w), "enhanced")->findChildren<QPushButton*>().last()->setFocus();
    pad.press(PadButton::Left);
    EXPECT_FALSE(w.context().settings.get().graphics.enhanced);
    w.open_page(PlayPage);
    pad.press(PadButton::PageAfter);
    EXPECT_EQ(w.page(), InstallationPage);
    pad.press(PadButton::PageBefore);
    pad.press(PadButton::PageBefore);
    EXPECT_EQ(w.page(), DiagnosticsPage);
    w.open_page(DisplayPage);
    auto* resolution = find<QComboBox>(*page(w), "resolution");
    resolution->setEnabled(true);
    resolution->setFocus();
    pad.press(PadButton::Accept);
    ASSERT_NE(QApplication::activePopupWidget(), nullptr);
    pad.press(PadButton::Down);
    pad.press(PadButton::Accept);
    EXPECT_EQ(resolution->currentIndex(), 1);
    EXPECT_EQ(QApplication::activePopupWidget(), nullptr);
}
TEST_F(Launcher, PathPickerWorksWithAController) {
    put(world.temp.path / "media/disc/AirXonix.zip", "x");
    put(world.temp.path / "media/disc/notes.txt", "x");
    world.install();
    auto& w = open();
    QString chosen;
    auto* picker = new PathPicker("t", {"zip"}, QString::fromStdString(world.temp.path / "media"), &w);
    QObject::connect(picker, &PathPicker::chosen, &w, [&](const QString& p) { chosen = p; });
    picker->open();
    ASSERT_TRUE(QTest::qWaitForWindowActive(picker));
    QTest::qWait(1);
    auto* list = picker->findChild<QListWidget*>("files");
    EXPECT_EQ(list->count(), 2); // up, disc
    EXPECT_EQ(QApplication::focusWidget(), list);
    EXPECT_EQ(list->currentRow(), 0);
    w.gamepad().press(PadButton::Down);
    w.gamepad().press(PadButton::Accept);
    EXPECT_TRUE(picker->directory().endsWith("/media/disc"));
    ASSERT_EQ(list->count(), 2); // up, the archive; not the text
    w.gamepad().press(PadButton::Down);
    w.gamepad().press(PadButton::Accept);
    EXPECT_TRUE(chosen.endsWith("disc/AirXonix.zip"));
}
TEST_F(Launcher, LanguagesAreCompleteAndSwitchable) {
    world.install();
    auto& w = open();
    for (const auto& [language, play] : {std::pair{"de", "Spielen"}, {"tr", "Oyna"}, {"en", "Play"}}) {
        w.context().settings.change([&](Settings& s) { s.launcher_language = language; });
        QTest::qWait(20);
        EXPECT_EQ(find<QAbstractButton>(w, "play")->text().toStdString(), play);
    }
}
TEST_F(Launcher, PagesFitSmallScreens) {
    world.install();
    for (const char* language : {"de", "tr", "en"}) {
        Settings s = Settings::load(world.paths.config_file());
        s.launcher_language = language;
        s.save(world.paths.config_file());
        auto& w = open();
        w.resize(1280, 800);
        for (int i = 0; i < PageCount; ++i) {
            w.open_page(PageId(i));
            QTest::qWait(1);
            auto* area = qobject_cast<QScrollArea*>(page(w));
            EXPECT_LE(area->widget()->minimumSizeHint().width(), area->viewport()->width()) << language << " " << i;
            for (auto* b : area->findChildren<QAbstractButton*>()) if (b->isVisible()) { EXPECT_GE(b->height(), 30) << b->text().toStdString(); }
        }
        window.reset();
    }
}

TEST_F(Launcher, ColoursAreReadable) {
    const auto luminance = [](const QColor& c) {
        const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
    };
    const auto contrast = [&](const QColor& a, const QColor& b) { const double x = luminance(a), y = luminance(b); return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05); };
    for (const char* choice : {"light", "dark"}) {
        apply_theme(choice);
        const Theme t = theme();
        for (const auto& back : {t.window, t.surface, t.raised}) {
            for (const auto& front : {t.text, t.muted, t.accent_text, t.good, t.warn, t.bad}) EXPECT_GE(contrast(front, back), 4.5) << choice << " " << front.name().toStdString() << " on " << back.name().toStdString();
            for (const auto& outline : {t.control, t.focus}) EXPECT_GE(contrast(outline, back), 3) << choice << " " << outline.name().toStdString() << " on " << back.name().toStdString();
        }
        for (const auto& back : {t.accent, t.accent_hover}) EXPECT_GE(contrast(t.on_accent, back), 4.5) << choice;
        for (const auto& back : {t.sidebar, t.sidebar_active}) EXPECT_GE(contrast(t.sidebar_text, back), 4.5) << choice;
    }
}
TEST_F(Launcher, AFingerScrollsAndTaps) {
    world.install();
    auto& w = open();
    w.resize(1280, 800);
    w.open_page(GraphicsPage);
    QTest::qWait(30);
    auto* area = qobject_cast<QScrollArea*>(page(w));
    ASSERT_GT(area->verticalScrollBar()->maximum(), 0);
    std::unique_ptr<QPointingDevice> finger(QTest::createTouchDevice());
    auto* view = area->viewport();
    // Near the left edge: the offscreen platform has a screen of 800 x 800, and a touch beside it does not arrive.
    QPoint at(40, view->height() - 80);
    ASSERT_LT(view->mapToGlobal(at).x(), 800);
    QTest::touchEvent(view, finger.get()).press(0, at, view);
    for (int i = 0; i < 12; ++i) { at.ry() -= 30; QTest::qWait(8); QTest::touchEvent(view, finger.get()).move(0, at, view); }
    QTest::touchEvent(view, finger.get()).release(0, at, view);
    EXPECT_TRUE(QTest::qWaitFor([&] { return area->verticalScrollBar()->value() > 100; }, 1000)) << area->verticalScrollBar()->value();
}

// ---- the user's media through the wizard ---------------------------------------------------------------------------
TEST_F(Launcher, RealMediaThroughTheWizard) {
    const QStringList directories = qEnvironmentVariable("AXY_MEDIA_DIR").split(':', Qt::SkipEmptyParts);
    fs::path medium; // one with several editions
    for (const auto& d : directories)
        for (const auto& file : QDir(d).entryInfoList({"*ilka*"}, QDir::Files))
            if (kMediaExtensions.contains(file.suffix(), Qt::CaseInsensitive)) medium = fp(file.absoluteFilePath());
    if (medium.empty()) GTEST_SKIP() << "AXY_MEDIA_DIR names no directory with the Milka CD";
    Services services = world.services();
    services.installer = native_installer(world.paths);
    MainWindow w(services);
    w.show();
    ASSERT_NE(w.wizard(), nullptr);
    w.wizard()->open_source(qs(medium));
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.context().busy(); }, 50000));
    ASSERT_EQ(w.wizard()->step(), ImportWizard::Check);
    const auto boxes = w.centralWidget()->findChildren<QAbstractButton*>("edition");
    ASSERT_EQ(boxes.size(), 5);
    for (auto* b : boxes) b->setChecked(b->text().contains("English") || b->text().contains("Slovenian"));
    click(w, "import");
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.context().busy(); }, 50000));
    EXPECT_EQ(find<QLabel>(w, "result_title")->text(), "Your game is ready");
    ASSERT_TRUE(w.context().ready());
    EXPECT_EQ(w.context().services.installer.list().size(), 2u);
    for (const auto& i : w.context().services.installer.list()) EXPECT_TRUE(w.context().services.installer.validate(i.game_dir, true).ok);
}

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    qputenv("LANGUAGE", "en");
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    return RUN_ALL_TESTS();
}
