#include <QApplication>
#include <QCommandLineParser>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>
#include <SDL3/SDL_hints.h>
#include <cstdio>
#include "core/log.h"
#include "launcher/main_window.h"
#include "launcher/media.h"
#include "version.h"

namespace fs = std::filesystem;
using namespace airxonix;
using namespace airxonix::launcher;

namespace {
// Beside the launcher when installed; build trees keep every program in its module's directory.
fs::path find_program(const char* name, const char* module) {
    const fs::path here = fp(QCoreApplication::applicationDirPath());
    std::error_code ec;
    if (const fs::path build = here.parent_path() / module / name; !fs::exists(here / name, ec) && fs::exists(build, ec)) return build;
    return here / name;
}
} // namespace

int main(int argc, char** argv) {
    // SDL would turn SIGINT and SIGTERM into an event that nobody reads here.
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    QApplication app(argc, argv);
    QApplication::setApplicationName("airxonix-launcher");
    QApplication::setApplicationVersion(AXY_VERSION);
    QGuiApplication::setDesktopFileName("airxonix-native");

    QCommandLineParser arguments;
    arguments.setApplicationDescription("Launcher for airxonix-native");
    arguments.addHelpOption();
    arguments.addVersionOption();
    const QCommandLineOption show("launcher", "Show the launcher even when it is set to be skipped.");
    const QCommandLineOption skip("skip-launcher", "Start the game at once when it is installed.");
    const QCommandLineOption import("import-media", "Open the import wizard with this installer, archive, disc image or folder.", "file");
    const QCommandLineOption config("config-dir", "Settings directory (default $XDG_CONFIG_HOME/airxonix-native).", "directory");
    const QCommandLineOption data("data-dir", "Imported games, profiles, levels and replays (default $XDG_DATA_HOME/airxonix-native).", "directory");
    arguments.addOptions({show, skip, import, config, data});
    arguments.process(app);

    axy::Paths paths = axy::Paths::from_environment("airxonix-native");
    std::vector<std::string> directories;
    for (const auto& [option, path] : {std::pair{&config, &paths.config}, {&data, &paths.data}}) {
        if (!arguments.isSet(*option)) continue;
        if (arguments.value(*option).isEmpty()) {
            std::fprintf(stderr, "--%s needs a value\n", qPrintable(option->names().first()));
            return 2;
        }
        *path = fs::absolute(fp(arguments.value(*option)));
        directories.insert(directories.end(), {"--" + option->names().first().toStdString(), path->string()});
    }
    axy::log::open_file(paths.state / "logs" / "airxonix-launcher.log");
    const fs::path game = find_program("airxonix-native", "app");
    axy::installer::Installer(airxonix::game_description(game), paths).remove_stale_staging();

    int result = 0;
    {
        MainWindow window({paths, native_installer(paths, game), game, find_program("airxonix-editor", "editor"), directories});
        const bool wants_import = arguments.isSet(import);
        const bool direct = !wants_import && !arguments.isSet(show) && (arguments.isSet(skip) || window.context().settings.get().skip_launcher);
        if (direct && window.context().ready()) {
            // The window stays hidden; it appears only if the game fails.
            window.stop_after_game();
            window.play();
            if (!window.game().running()) window.show();
        } else {
            window.show();
            if (wants_import) window.open_wizard(arguments.value(import));
        }
        result = QApplication::exec();
    }
    QThreadPool::globalInstance()->waitForDone();
    return result;
}
