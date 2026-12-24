#pragma once
// What the pages share: the player's settings and directories, the chosen installation and its catalog, and the programs
// of the same build.
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <filesystem>
#include <functional>
#include <memory>
#include "app/settings.h"
#include "core/paths.h"
#include "formats/catalog.h"

namespace airxonix::editor {
class Project final : public QObject {
    Q_OBJECT
public:
    Project(axy::Paths, std::filesystem::path game_dir_override = {}, QObject* parent = nullptr);
    ~Project() override { stop_live(); }
    const axy::Paths& paths() const { return paths_; }
    const Settings& settings() const { return settings_; }
    const std::filesystem::path& game_dir() const { return game_dir_; }
    std::filesystem::path save_dir() const;
    std::filesystem::path level_dir() const { return paths_.data / "levels"; }
    std::filesystem::path replay_dir() const { return paths_.data / "replays"; }
    std::shared_ptr<const formats::Catalog> catalog() const { return catalog_; } // never null
    void open(const std::filesystem::path& game_dir);

    // Program and arguments of the playtest.
    std::pair<QString, QStringList> playtest_command(const std::filesystem::path& level) const;
    static QString find_program(const QString& name); // beside this program, in the build tree, then in PATH; or empty

    // Runs airxonix-trace on the installation, without window or sound. The files it writes are in `dir`, which lives until
    // the next call of `done`'s owner; `done` gets an error text or an empty one, and what the program printed.
    using Done = std::function<void(QString error, QString output)>;
    void run_game(QStringList arguments, QObject* context, Done done);
    // The same program in its live mode: lines arrive on its output, commands go to its input. Null with an error when it cannot
    // start or the game is busy. Belongs to the project; it goes away when the program ends or stop_live() is called.
    QProcess* start_live(QStringList arguments, QString& error);
    void stop_live();
    bool running() const { return process_ != nullptr; }
    QString scratch(const QString& name) const { return scratch_.filePath(name); }
Q_SIGNALS:
    void catalog_changed();
    void running_changed(bool);
    void message(QString);
private:
    std::pair<QString, QStringList> trace_command(const QStringList& arguments) const; // empty program = not found
    axy::Paths paths_;
    Settings settings_;
    std::filesystem::path game_dir_;
    std::shared_ptr<const formats::Catalog> catalog_;
    QTemporaryDir scratch_;
    QProcess* process_ = nullptr;
    bool live_ = false;
};
} // namespace airxonix::editor
