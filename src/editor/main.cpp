#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>
#include <cstdio>
#include "core/log.h"
#include "editor/main_window.h"
#include "version.h"

using namespace airxonix::editor;
int main(int argc, char** argv) {
    axy::log::set_level("warn");
    QApplication app(argc, argv);
    QApplication::setApplicationName("airxonix-editor");
    QApplication::setApplicationVersion(AXY_VERSION);
    QApplication::setDesktopFileName("airxonix-editor");

    QCommandLineParser args;
    args.setApplicationDescription("Looks into your AirXonix installation and edits custom levels.");
    args.addHelpOption();
    args.addVersionOption();
    QStringList names;
    for (const PageInfo& p : pages()) names << p.name;
    args.addOption({"page", "Page to show: " + names.join(", ") + ".", "name"});
    args.addOption({"open", "What to show on that page: a resource id, a level such as 3/12 (mode and number), or a file.", "what"});
    args.addOption({"game-dir", "Installation to read instead of the one in the settings.", "directory"});
    args.addOption({"config-dir", "Directory of config.ini.", "directory"});
    args.addOption({"data-dir", "Directory of profiles, replays and levels.", "directory"});
    args.addOption({"3d", "Start with the 3D view where a page has one."});
    args.addOption({"screenshot", "Write a picture of the window to this file and quit.", "file"});
    args.process(app);

    axy::Paths paths = axy::Paths::from_environment("airxonix-native");
    if (args.isSet("config-dir")) paths.config = args.value("config-dir").toStdString();
    if (args.isSet("data-dir")) paths.data = args.value("data-dir").toStdString();
    Project project(paths, args.value("game-dir").toStdString());
    apply_theme(project.settings().launcher_theme);
    MainWindow window(project);
    if (args.isSet("page") && !window.show_page(args.value("page"))) {
        std::fprintf(stderr, "airxonix-editor: there is no page %s; choose one of %s\n", qPrintable(args.value("page")), qPrintable(names.join(", ")));
        return 2;
    }
    window.show();
    if (args.isSet("3d")) window.current()->show_3d();
    if (args.isSet("open")) {
        QString error;
        if (!window.current()->open(args.value("open"), error)) {
            std::fprintf(stderr, "airxonix-editor: %s\n", qPrintable(error));
            if (args.isSet("screenshot")) return 1;
            Q_EMIT window.current()->status(error);
        }
    }
    if (args.isSet("screenshot")) {
        QTimer look;
        int rounds = 0;
        QObject::connect(&look, &QTimer::timeout, &window, [&] { if (!window.current()->busy() || ++rounds > 250) QApplication::exit(window.grab().save(args.value("screenshot")) ? 0 : 1); });
        look.start(400);
        return QApplication::exec();
    }
    return QApplication::exec();
}
