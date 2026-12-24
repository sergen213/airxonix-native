// The whole way of a new player with nothing but a controller: choose the file, tick editions, import, play. The buttons
// are those of a virtual SDL controller, so they pass through the launcher's own polling.
//
// FirstRunTest.WithAControllerOnly runs everywhere, with a stand-in for installer and game.
// FirstRunTest.WithTheRealGame imports the user's medium and starts the real program. It needs a desktop and the
// graphics card:  AXY_REAL_GAME=<airxonix-native> AXY_MEDIA_DIR=<dir> scripts/gpu.sh scripts/headless.sh --size 1280x800 test_first_run
#include <QApplication>
#include <QDir>
#include <QListWidget>
#include <QTest>
#include <SDL3/SDL.h>
#include <csignal>
#include <gtest/gtest.h>
#include "fixture.h"
#include "launcher/image_cache.h"
#include "launcher/import_wizard.h"
#include "launcher/main_window.h"

using namespace airxonix;
using namespace airxonix::launcher;
using namespace airxonix::launcher::test;

namespace {
class VirtualPad {
public:
    VirtualPad() {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "Virtual test controller";
        id_ = SDL_AttachVirtualJoystick(&desc);
        joystick_ = SDL_OpenJoystick(id_);
    }
    ~VirtualPad() {
        if (joystick_) SDL_CloseJoystick(joystick_);
        if (id_) SDL_DetachVirtualJoystick(id_);
    }
    bool works() const { return joystick_ != nullptr; }
    void press(SDL_GamepadButton button) {
        SDL_SetJoystickVirtualButton(joystick_, button, true);
        QTest::qWait(50);
        SDL_SetJoystickVirtualButton(joystick_, button, false);
        QTest::qWait(50);
    }
private:
    SDL_JoystickID id_ = 0;
    SDL_Joystick* joystick_ = nullptr;
};

struct FirstRun {
    MainWindow& window;
    VirtualPad pad;

    // Presses "down" until the focus is where the player wants it, as a person would.
    template <class Wanted> testing::AssertionResult go_to(Wanted wanted, const char* what) {
        for (int i = 0; i < 60; ++i) {
            if (auto* focus = QApplication::focusWidget(); focus && wanted(focus)) return testing::AssertionSuccess();
            pad.press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        }
        return testing::AssertionFailure() << what << " was not reached";
    }
    testing::AssertionResult go_to(const char* name) { return go_to([name](QWidget* w) { return w->objectName() == name; }, name); }
    void accept() { pad.press(SDL_GAMEPAD_BUTTON_SOUTH); }
    bool idle(int ms) { return QTest::qWaitFor([&] { return !window.context().busy(); }, ms); }

    void choose_file(const QString& name) {
        // The launcher looks for controllers now and then; the first press only has to arrive.
        ASSERT_TRUE(QTest::qWaitFor([&] { pad.press(SDL_GAMEPAD_BUTTON_DPAD_DOWN); return GamepadNavigator::in_use(); }, 5000));
        ASSERT_TRUE(go_to("import_archive"));
        accept();
        ASSERT_TRUE(QTest::qWaitFor([] { auto* w = QApplication::activeWindow(); return w && w->objectName() == "picker"; }, 5000));
        auto* list = QApplication::activeWindow()->findChild<QListWidget*>("files");
        ASSERT_NE(list, nullptr);
        ASSERT_TRUE(go_to([&](QWidget* w) { return w == list && list->currentItem() && list->currentItem()->text().startsWith(name); }, "the file"));
        accept();
        if (QGuiApplication::platformName() == "offscreen") window.activateWindow(); // no window manager gives the focus back when the dialog closes
        ASSERT_TRUE(QTest::qWaitFor([&] { return window.wizard()->step() == ImportWizard::Check && QApplication::activeWindow() == &window; }, 60000));
    }
    void tick(const QString& edition) {
        ASSERT_TRUE(go_to([&](QWidget* w) { auto* box = qobject_cast<QAbstractButton*>(w); return box && box->objectName() == "edition" && box->text().contains(edition); }, "the edition"));
        accept();
        EXPECT_TRUE(static_cast<QAbstractButton*>(QApplication::focusWidget())->isChecked());
    }
    void import_all(int ms) {
        ASSERT_TRUE(go_to("import"));
        accept();
        ASSERT_TRUE(QTest::qWaitFor([&] { return window.wizard()->step() == ImportWizard::Finished; }, ms));
        EXPECT_TRUE(window.context().ready());
    }
};

struct FirstRunTest : testing::Test {
    World world;
    void SetUp() override {
        qputenv("HOME", QByteArray::fromStdString(world.temp.path / "home"));
        qputenv("XDG_CONFIG_HOME", QByteArray::fromStdString(world.temp.path / "home/.config")); // where the name of the download folder is looked up
        fs::create_directories(world.temp.path / "home/Downloads");
    }
};
} // namespace

TEST_F(FirstRunTest, WithAControllerOnly) {
    put(world.temp.path / "home/Downloads/AirXonix.zip", "x");
    world.installer.info = FakeInstaller::five_editions();
    script(world.binary, "echo \"$@\" > '" + (world.temp.path / "args").string() + "'");
    MainWindow window(world.services());
    window.resize(1280, 800);
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
    ASSERT_NE(window.wizard(), nullptr);
    FirstRun player{window, {}};
    ASSERT_TRUE(player.pad.works()) << SDL_GetError();
    ASSERT_NO_FATAL_FAILURE(player.choose_file("AirXonix.zip"));
    ASSERT_NO_FATAL_FAILURE(player.tick("Slovenian")); // English is ticked already
    ASSERT_NO_FATAL_FAILURE(player.import_all(5000));
    EXPECT_EQ(world.installer.known.size(), 2u);
    ASSERT_TRUE(player.go_to("play"));
    player.accept();
    ASSERT_TRUE(QTest::qWaitFor([&] { return fs::exists(world.temp.path / "args") && !window.game().running(); }));
    EXPECT_EQ(slurp(world.temp.path / "args"), "--skip-launcher\n");
    ASSERT_TRUE(QTest::qWaitFor([&] { return window.isVisible(); }));
    EXPECT_EQ(window.wizard(), nullptr); // back on the launcher's own pages
    EXPECT_EQ(window.page(), PlayPage);
}

TEST_F(FirstRunTest, WithTheRealGame) {
    const QString game = qEnvironmentVariable("AXY_REAL_GAME");
    fs::path medium;
    for (const auto& d : qEnvironmentVariable("AXY_MEDIA_DIR").split(':', Qt::SkipEmptyParts))
        for (const auto& file : QDir(d).entryInfoList({"*ilka*.zip"}, QDir::Files)) medium = fp(file.absoluteFilePath());
    if (game.isEmpty() || medium.empty()) GTEST_SKIP() << "AXY_REAL_GAME or the Milka archive in AXY_MEDIA_DIR is missing";
    fs::create_symlink(medium, world.temp.path / "home/Downloads" / medium.filename());

    // As on a new computer: every directory of ours is empty.
    qputenv("XDG_CONFIG_HOME", QByteArray::fromStdString(world.paths.config.parent_path() / "xdg-config"));
    qputenv("XDG_DATA_HOME", QByteArray::fromStdString(world.temp.path / "xdg-data"));
    qputenv("XDG_CACHE_HOME", QByteArray::fromStdString(world.temp.path / "xdg-cache"));
    qputenv("XDG_STATE_HOME", QByteArray::fromStdString(world.temp.path / "xdg-state"));
    const auto paths = axy::Paths::from_environment("airxonix-native");
    MainWindow window({paths, native_installer(paths), fp(game), world.editor, {}});
    window.resize(1280, 800);
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
    ASSERT_NE(window.wizard(), nullptr);
    FirstRun player{window, {}};
    ASSERT_NO_FATAL_FAILURE(player.choose_file(qs(medium.filename())));
    ASSERT_NO_FATAL_FAILURE(player.tick("Slovenian"));
    ASSERT_NO_FATAL_FAILURE(player.import_all(60000));
    EXPECT_EQ(window.context().services.installer.list().size(), 2u);

    // A profile and settings of this player, which the game has to pick up from the file.
    window.context().settings.change([](Settings& s) { s.profile = "Ada"; s.apply(Preset::EnhancedUltra); s.window_mode = WindowMode::Windowed; s.width = 1024; s.height = 600; });
    ASSERT_TRUE(player.go_to("play"));
    player.accept();
    ASSERT_TRUE(QTest::qWaitFor([&] { return window.game().running(); }, 10000));
    EXPECT_FALSE(window.isVisible());
    QStringList children;
    const auto child = [&] {
        for (const auto& name : QDir("/proc").entryList(QDir::Dirs)) {
            QFile status("/proc/" + name + "/status"), arguments("/proc/" + name + "/cmdline");
            if (name.toInt() && status.open(QIODevice::ReadOnly) && status.readAll().contains(("PPid:\t" + QString::number(QCoreApplication::applicationPid()) + "\n").toUtf8()) && arguments.open(QIODevice::ReadOnly)) {
                children = QString::fromUtf8(arguments.readAll()).split(QChar(0), Qt::SkipEmptyParts);
                return name.toInt();
            }
        }
        return 0;
    };
    int pid = 0;
    ASSERT_TRUE(QTest::qWaitFor([&] { return (pid = child()) && !children.isEmpty() && children.first() == game; }, 5000));
    EXPECT_EQ(children.mid(1), QStringList{"--skip-launcher"});

    // The game reached its menu in the right profile and enlarged pictures as the preset says.
    const fs::path profile = paths.data / "profiles/Ada";
    EXPECT_TRUE(QTest::qWaitFor([&] { return fs::exists(image_cache_directory(paths)) && !fs::is_empty(image_cache_directory(paths)); }, 40000)) << slurp(paths.state / "logs/game-output.log");
    EXPECT_TRUE(QTest::qWaitFor([&] { return !read_saves(profile).empty(); }, 10000));
    QTest::qWait(1500);
    ASSERT_TRUE(window.game().running()) << slurp(paths.state / "logs/game-output.log");
    ::kill(pid, SIGTERM); // SDL makes it the same as closing the window
    ASSERT_TRUE(QTest::qWaitFor([&] { return !window.game().running(); }, 15000));
    ASSERT_TRUE(QTest::qWaitFor([&] { return window.isVisible(); }, 3000));
    EXPECT_TRUE(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(1500); // and it stays
    EXPECT_TRUE(window.isVisible());
    EXPECT_EQ(window.page(), PlayPage);
    EXPECT_EQ(window.findChild<QWidget*>("problem"), nullptr) << slurp(paths.state / "logs/game-output.log");
    for (const auto& f : read_saves(profile)) { EXPECT_TRUE(f.usable()) << f.name; std::printf("[ profile  ] %s %lu bytes\n", f.name.c_str(), f.size); }
    for (const auto& e : fs::directory_iterator(image_cache_directory(paths))) if (e.path().string().contains("-2x")) ADD_FAILURE() << "Ultra makes 4x pictures: " << e.path();
}

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    qputenv("LANGUAGE", "en");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0"); // the controllers of the person at this computer stay out of it
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    return RUN_ALL_TESTS();
}
