// launcher_capture <output directory> [language] [light|dark]
// Renders every page and wizard state offscreen with made-up data. QT_SCALE_FACTOR=2 renders at 200 %;
// AXY_CAPTURE_SIZE=1280x800 sets the logical window size.
#include <QApplication>
#include <QDir>
#include <QLineEdit>
#include <QListWidget>
#include <QScrollBar>
#include <QTest>
#include <cstdio>
#include "fixture.h"
#include "launcher/import_wizard.h"
#include "launcher/main_window.h"
#include "launcher/path_picker.h"

using namespace airxonix;
using namespace airxonix::launcher;
using namespace airxonix::launcher::test;

int main(int argc, char** argv) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("SDL_AUDIO_DRIVER", "dummy");
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    if (argc < 2) { std::fprintf(stderr, "usage: %s <output directory> [language] [light|dark]\n", argv[0]); return 2; }
    const QString out = QString::fromLocal8Bit(argv[1]);
    QDir().mkpath(out);
    const auto parts = qEnvironmentVariable("AXY_CAPTURE_SIZE", "1280x800").split('x');
    const QSize size(parts.value(0).toInt(), parts.value(1).toInt());

    const auto settings = [&](World& world) {
        Settings s;
        s.apply(s.preset);
        s.profile = "Ada";
        s.launcher_language = argc > 2 ? argv[2] : "en";
        s.launcher_theme = argc > 3 ? argv[3] : "light";
        s.save(world.paths.config_file());
        world.installer.info = FakeInstaller::good_media();
        script(world.editor, "exit 0");
        script(world.binary, R"(for f; do :; done; cat > "$f" <<'J'
{"version":"0.1.0","renderer":{"backend":"vulkan","initialized":true},"tests":[
{"name":"resource_validation","status":"PASS","duration_ms":12},{"name":"renderer_vulkan","status":"PASS","duration_ms":148},
{"name":"territory_capture","status":"PASS","reason":"14 areas captured, 81 %"},{"name":"presentation_independence","status":"PASS","duration_ms":31000},
{"name":"trail_effects","status":"FAIL","reason":"no picture","duration_ms":31},{"name":"ray_tracing","status":"BLOCKED","reason":"the graphics device or driver has no ray query"},
{"name":"controller","status":"UNVERIFIED","reason":"needs a person with a controller"}]}
J
exit 1)");
    };
    int failures = 0;
    const auto shot = [&](MainWindow& window, const QString& name) {
        QTest::qWait(40);
        failures += !window.grab().save(out + "/" + name + ".png");
    };
    const auto current = [](MainWindow& window) { return qobject_cast<QScrollArea*>(window.centralWidget()->findChildren<QStackedWidget*>().first()->currentWidget()); };
    const auto idle = [](MainWindow& window) { return QTest::qWaitFor([&] { return !window.context().busy(); }, 5000); };
    const auto click = [](MainWindow& window, const char* name) { window.centralWidget()->findChild<QPushButton*>(name)->click(); };
    // Every screenful of the page on show.
    const auto page = [&](MainWindow& window, const QString& name) {
        shot(window, name);
        auto* bar = current(window)->verticalScrollBar();
        for (int part = 2; bar->value() < bar->maximum(); ++part) { bar->setValue(bar->value() + bar->pageStep() - 60); shot(window, QString("%1-%2").arg(name).arg(part)); }
        bar->setValue(0);
    };

    {
        World world;
        settings(world);
        world.install();
        world.install("airxonix-1.37-milka-sl");
        const fs::path ada = world.paths.data / "profiles/Ada";
        put(ada / "gameinf.bin", game_info(7));
        put(ada / "hscore.bin", high_scores({{"Ada", 91250}, {"J\xF6rg", 64200}, {"Ada", 31800}}));
        put(world.paths.data / "profiles/Ada-practice/gameinf.bin", game_info(9));
        put(world.paths.data / "profiles/Can/gameinf.bin", "torn");
        put(world.paths.data / "replays/20261223-201500.axyreplay", "AXYREPLAY 1\n{\"mode\":1,\"level\":4,\"score\":31800,\"steps\":93000,\"step_ms\":8}\n");
        put(world.paths.data / "replays/20261222-184200.axyreplay", "AXYREPLAY 1\n{\"mode\":0,\"level\":7,\"score\":4200,\"steps\":41000,\"step_ms\":8}\n");
        put(world.paths.data / "levels/Two rooms.axxlevel", "x");
        put(world.paths.cache / "textures/airxonix/0123456789abcdef-edge2-2x.axytex", std::string(3'400'000, 'x'));
        put(world.paths.cache / "textures/airxonix/0123456789abcdef-edge1-2x.axytex", std::string(3'400'000, 'x'));
        put(world.paths.cache / "pipelines.vkcache", std::string(1'200'000, 'x'));
        Profiles(world.paths.data).backup("Ada");
        MainWindow window(world.services());
        window.resize(size);
        window.show();
        const char* names[] = {"play", "installation", "display", "graphics", "raytracing", "audio", "input", "profiles", "tools", "diagnostics"};
        for (int i = 0; i < PageCount; ++i) {
            window.open_page(PageId(i));
            QTest::qWait(60);
            if (i == ProfilesPage) window.centralWidget()->findChild<QComboBox*>("level_group")->setCurrentIndex(1);
            page(window, QString("%1-%2").arg(i + 1, 2, 10, QChar('0')).arg(names[i]));
        }
        click(window, "self_test");
        idle(window);
        shot(window, "11-diagnostics-results");
        window.open_page(InstallationPage);
        click(window, "verify");
        idle(window);
        shot(window, "12-installation-verified");
        put(world.temp.path / "Downloads/AirXonix.zip", std::string(1000, 'x'));
        fs::create_directories(world.temp.path / "Downloads/Pictures");
        PathPicker picker(PathPicker::tr("Files and folders"), {"zip"}, QString::fromStdString(world.temp.path / "Downloads"), &window);
        picker.setAttribute(Qt::WA_DeleteOnClose, false);
        picker.show();
        QTest::qWait(40);
        failures += !picker.grab().save(out + "/13-picker.png");
    }
    {
        World world;
        settings(world);
        world.installer.media = {"/home/ada/Downloads/AirXonix.zip"};
        MainWindow window(world.services());
        window.resize(size);
        window.show();
        QTest::qWait(80);
        shot(window, "20-wizard-choose");
        auto* bar = current(window)->verticalScrollBar();
        bar->setValue(bar->maximum());
        shot(window, "20-wizard-choose-2");
        window.wizard()->open_source("/home/ada/Downloads/AirXonix.zip");
        idle(window);
        shot(window, "21-wizard-check");
        world.installer.info = FakeInstaller::five_editions();
        world.installer.info.warnings = {"The image is one sector shorter than it says. Every file of the game is whole."};
        window.wizard()->open_source("/home/ada/Downloads/disc.iso");
        idle(window);
        shot(window, "21-wizard-editions");
        for (auto* b : window.centralWidget()->findChildren<QAbstractButton*>("edition")) b->setChecked(true);
        world.installer.hold = true;
        const QString destination = QString::fromStdString(world.paths.data / "installations");
        window.centralWidget()->findChild<QLineEdit*>("destination")->setText(destination);
        click(window, "import");
        QTest::qWait(150);
        shot(window, "22-wizard-progress");
        world.installer.import_error = installer::Error::ExtractFailed;
        world.installer.info = FakeInstaller::good_media();
        world.installer.import_message = "The setup program could not be unpacked; it is probably damaged. (zlib error: iostream error)";
        world.installer.hold = false;
        idle(window);
        shot(window, "23-wizard-error");
        world.installer.import_error = installer::Error::None;
        click(window, "retry");
        idle(window);
        world.installer.import_error = installer::Error::None;
        window.wizard()->open_source(QString::fromStdString(world.temp.path / "AirXonix.zip"));
        idle(window);
        click(window, "import");
        idle(window);
        shot(window, "24-wizard-done");
        world.installer.info = FakeInstaller::five_editions();
        window.open_wizard();
        window.wizard()->open_source("/home/ada/Downloads/disc.iso");
        idle(window);
        for (auto* b : window.centralWidget()->findChildren<QAbstractButton*>("edition")) b->setChecked(true);
        world.installer.import_error = installer::Error::ExtractFailed;
        world.installer.failing_edition = "airxonix-1.37-milka-sr";
        click(window, "import");
        idle(window);
        shot(window, "24-wizard-done-several");
        world.installer.info = {};
        world.installer.info.code = installer::Error::WrongGame;
        world.installer.info.other_game = "Another Title";
        window.open_wizard();
        window.wizard()->open_source("/home/ada/Downloads/Another.iso");
        idle(window);
        shot(window, "25-wizard-wrong-game");
    }
    {
        World world;
        settings(world);
        world.installer.damaged = {world.install()};
        MainWindow window(world.services());
        window.resize(size);
        window.show();
        shot(window, "26-installation-damaged");
        window.open_page(PlayPage);
        shot(window, "27-play-damaged");
    }
    {
        World world;
        settings(world);
        world.installer.bare = {world.install()};
        MainWindow window(world.services());
        window.resize(size);
        window.show();
        window.open_page(InstallationPage);
        shot(window, "28-installation-without-programs");
        window.open_page(PlayPage);
        shot(window, "29-play-without-programs");
    }
    return failures ? 1 : 0;
}
