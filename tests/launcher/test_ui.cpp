#include <QApplication>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QSlider>
#include <QTableWidget>
#include <QTest>
#include <gtest/gtest.h>
#include "fixture.h"
#include "launcher/import_wizard.h"
#include "launcher/main_window.h"
#include "launcher/path_picker.h"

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
    for (const char* name : {"import_installer", "import_archive", "import_disc", "search", "choose_folder", "earlier_import", "exit"}) EXPECT_TRUE(find<QAbstractButton>(w, name)->isEnabled()) << name;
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
    put(world.paths.installs() / "original.zip", "x");
    auto& w = open();
    EXPECT_EQ(w.page(), InstallationPage);
    EXPECT_TRUE(banner(w).contains("bmppack.bin"));
    click(w, "repair");
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(world.installer.repaired_from, world.paths.installs() / "original.zip");
    EXPECT_TRUE(QTest::qWaitFor([&] { return w.context().ready(); }));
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
    world.installer.media = {"/downloads/AirXonix_Win.zip"};
    script(world.binary, "echo \"$@\" > '" + (world.temp.path / "args").string() + "'");
    auto& w = open();
    ASSERT_TRUE(QTest::qWaitFor([&] { return w.centralWidget()->findChild<QAbstractButton*>("media") != nullptr; }));
    click(w, "media");
    ASSERT_TRUE(idle(w));
    ASSERT_EQ(w.wizard()->step(), ImportWizard::Check);
    EXPECT_TRUE(find<QLabel>(w, "media_facts")->text().contains("AirXonix_Win.zip → AirXonix.exe"));
    EXPECT_FALSE(find<QAbstractButton>(w, "in_place")->isVisibleTo(w.centralWidget()));
    find<QLineEdit>(w, "destination")->setText(QString::fromStdString(world.temp.path / "sd card"));
    click(w, "import");
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(w.wizard()->step(), ImportWizard::Finished);
    EXPECT_EQ(world.installer.import_root, world.temp.path / "sd card");
    EXPECT_EQ(saved().game_dir, world.temp.path / "sd card/airxonix-1.19-en");
    click(w, "play");
    ASSERT_TRUE(QTest::qWaitFor([&] { return fs::exists(world.temp.path / "args") && !w.game().running(); }));
    EXPECT_EQ(slurp(world.temp.path / "args"), "--skip-launcher\n");
    EXPECT_TRUE(QTest::qWaitFor([&] { return w.isVisible(); }));
}
TEST_F(Launcher, WizardExplainsTheWrongGame) {
    world.installer.info.code = installer::Error::WrongGame;
    world.installer.info.other_game = "AirXonix";
    auto& w = open();
    w.wizard()->open_paths({"/downloads/readme.txt", "/downloads/AirXonix.ISO"});
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(w.wizard()->step(), ImportWizard::Source);
    EXPECT_TRUE(banner(w).contains("another game") && banner(w).contains("AirXonix"));
    w.wizard()->open_paths({"/downloads/readme.txt"});
    EXPECT_TRUE(banner(w).contains("cannot contain"));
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
    // {page, control}: together these must cover every field of render::Options.
    const std::vector<std::pair<PageId, const char*>> controls{
        {GraphicsPage, "enhanced"}, {GraphicsPage, "smooth"}, {GraphicsPage, "textures"}, {GraphicsPage, "geometry"}, {GraphicsPage, "materials"}, {GraphicsPage, "lighting"}, {GraphicsPage, "max_lights"}, {GraphicsPage, "ambient"}, {GraphicsPage, "emissive"},
        {GraphicsPage, "shadows"}, {GraphicsPage, "contact_shadows"}, {GraphicsPage, "ambient_occlusion"}, {GraphicsPage, "indirect"}, {GraphicsPage, "reflections"}, {GraphicsPage, "vegetation"}, {GraphicsPage, "particles"}, {GraphicsPage, "bloom"}, {GraphicsPage, "sharpening"},
        {GraphicsPage, "saturation"}, {GraphicsPage, "contrast"}, {GraphicsPage, "exposure"}, {GraphicsPage, "aa"}, {GraphicsPage, "render_scale"}, {GraphicsPage, "upscaler"}, {GraphicsPage, "snake"},
        {RayTracingPage, "rt_shadows"}, {RayTracingPage, "rt_reflections"}, {RayTracingPage, "rt_ambient_occlusion"}, {RayTracingPage, "rt_indirect"}, {RayTracingPage, "rt_quality"}, {RayTracingPage, "denoise"}};
    for (const auto& [id, name] : controls) {
        w.open_page(id);
        settings.change([](Settings& s) { s.apply(Preset::EnhancedHigh); });
        const auto before = settings.get().graphics;
        const auto snake = settings.get().snake;
        auto* control = page(w)->findChild<QWidget*>(name);
        ASSERT_NE(control, nullptr) << name;
        if (auto* choice = qobject_cast<QComboBox*>(control)) choice->setCurrentIndex(choice->currentIndex() ? 0 : 1);
        else if (auto* toggle = qobject_cast<QAbstractButton*>(control)) toggle->toggle();
        else if (auto* slider = control->findChild<QSlider*>()) slider->setValue(slider->value() == slider->maximum() ? slider->minimum() : slider->maximum());
        else control->findChildren<QPushButton*>().first()->click();
        EXPECT_FALSE(settings.get().graphics == before && settings.get().snake == snake) << name;
        EXPECT_EQ(settings.get().preset, Preset::Custom) << name;
    }
    w.open_page(GraphicsPage);
    settings.change([](Settings& s) { s.apply(Preset::RayTracingUltra); });
    for (const char* name : {"reduced_effects", "reduced_flashing"}) find<QAbstractButton>(*page(w), name)->click(); // belong to every preset
    w.open_page(DisplayPage);
    find<QAbstractButton>(*page(w), "hdr")->click();
    EXPECT_EQ(settings.get().preset, Preset::RayTracingUltra);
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
    odd.fps_limit = 77; odd.width = 1111; odd.height = 555; odd.window_mode = WindowMode::Windowed; odd.display = 9; odd.graphics.sharpening = 0.123f; odd.graphics.exposure = 1.017f; odd.pad_accept = 21; odd.key_up = 0xFE; odd.preset = Preset::Custom; odd.step_ms = 11;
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
    const auto capture = [&](int key, Qt::KeyboardModifiers m = {}) { up->click(); QTest::keyClick(up, Qt::Key(key), m); return w.context().settings.get().key_up; };
    EXPECT_EQ(capture(Qt::Key_W), 'W');
    EXPECT_EQ(up->text(), "W");
    EXPECT_EQ(capture(Qt::Key_Space), 0x20);
    EXPECT_EQ(up->text(), "Space"); // the release did not start another capture
    EXPECT_EQ(capture(Qt::Key_Tab), 0x09);
    EXPECT_EQ(capture(Qt::Key_8, Qt::KeypadModifier), 0x68);
    EXPECT_EQ(capture(Qt::Key_Escape), 0x68); // unchanged
    EXPECT_EQ(w.page(), InputPage);
    find<QAbstractButton>(*page(w), "default_keys")->click();
    EXPECT_EQ(saved().key_up, 0x26);
}

// ---- profiles, replays, registration -------------------------------------------------------------------------------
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
    put(world.paths.data / "replays/first.rep", "x");
    script(world.binary, "for a in \"$@\"; do echo \"$a\"; done > '" + (world.temp.path / "args").string() + "'");
    auto& w = open();
    EXPECT_FALSE(find<QAbstractButton>(w, "watch")->isEnabled());
    find<QListWidget>(w, "replays")->setCurrentRow(0);
    click(w, "watch");
    ASSERT_TRUE(QTest::qWaitFor([&] { return fs::exists(world.temp.path / "args") && !w.game().running(); }));
    EXPECT_EQ(slurp(world.temp.path / "args"), "--data-dir\n" + world.paths.data.string() + "\n--skip-launcher\n--play-replay\n" + (world.paths.data / "replays/first.rep").string() + "\n");
}
TEST_F(Launcher, RegistrationGoesToTheGameOnlyThroughItsInput) {
    world.install();
    const fs::path record = world.temp.path / "outside/input";
    fs::create_directories(record.parent_path());
    script(world.binary, "echo \"$@\" > '" + record.string() + ".args'; cat > '" + record.string() + "'; echo 'No.'; exit 3");
    auto& w = open();
    w.open_page(InstallationPage);
    EXPECT_FALSE(find<QAbstractButton>(*page(w), "register")->isEnabled());
    find<QLineEdit>(*page(w), "registration_name")->setText("Some Körper");
    find<QLineEdit>(*page(w), "registration_code")->setText("NOT-A-CODE");
    find<QAbstractButton>(*page(w), "register")->click();
    ASSERT_TRUE(idle(w));
    EXPECT_EQ(slurp(record), "Some Körper\nNOT-A-CODE\n");
    EXPECT_EQ(slurp(record.string() + ".args"), "--register\n");
    EXPECT_TRUE(banner(w).contains("not accepted") && banner(w).contains("No."));
    EXPECT_EQ(find<QLineEdit>(*page(w), "registration_code")->text(), "");
    saved();
    fs::remove_all(record.parent_path());
    for (const auto& e : fs::recursive_directory_iterator(world.temp.path)) if (e.is_regular_file()) { EXPECT_FALSE(slurp(e.path()).contains("NOT-A-CODE")) << e.path(); }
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
TEST_F(Launcher, ToolsStartTheEditorAndClearTheCache) {
    world.install();
    script(world.editor, "echo \"$@\" > '" + (world.temp.path / "args").string() + "'");
    put(world.paths.cache / "textures/a", std::string(5000, 'x'));
    put(world.temp.path / "axy-runtime/textures/b", "x");
    auto& w = open();
    w.open_page(ToolsPage);
    find<QAbstractButton>(*page(w), "tool_levels")->click();
    EXPECT_TRUE(QTest::qWaitFor([&] { return slurp(world.temp.path / "args") == "--page levels\n"; }));
    auto* clear = find<QAbstractButton>(*page(w), "clear_cache");
    ASSERT_TRUE(QTest::qWaitFor([&] { return clear->isEnabled(); }));
    clear->click();
    ASSERT_TRUE(idle(w));
    EXPECT_FALSE(fs::exists(world.paths.cache / "textures") || fs::exists(world.temp.path / "axy-runtime/textures"));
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

// ---- the user's media through the wizard ---------------------------------------------------------------------------
TEST_F(Launcher, RealMediaThroughTheWizard) {
    const char* where = std::getenv("AXY_MEDIA_DIR");
    const fs::path zip = fs::path(where ? std::string(where).substr(0, std::string_view(where).find(':')) : "/nonexistent") / "AirXonix_Win_EN_Full-version.zip";
    if (!fs::exists(zip)) GTEST_SKIP() << "AXY_MEDIA_DIR does not start with the directory of the archive";
    Services services = world.services();
    services.installer = native_installer(world.paths, AXY_GAME_PROGRAM);
    MainWindow w(services);
    w.show();
    ASSERT_NE(w.wizard(), nullptr);
    w.wizard()->open_source(QString::fromStdString(zip));
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.context().busy(); }, 20000));
    ASSERT_EQ(w.wizard()->step(), ImportWizard::Check);
    click(w, "import");
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.context().busy(); }, 30000));
    EXPECT_EQ(find<QLabel>(w, "result_title")->text(), "Your game is ready");
    ASSERT_TRUE(w.context().ready());
    EXPECT_TRUE(w.context().services.installer.validate(w.context().settings.get().game_dir, true).ok);
    EXPECT_EQ(w.context().settings.get().game_dir, fs::canonical(world.paths.installs()) / "airxonix-1.19-en");
    EXPECT_TRUE(fs::is_regular_file(world.paths.data / "profiles/default/setup.bin"));
}

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    qputenv("LANGUAGE", "en");
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    return RUN_ALL_TESTS();
}
