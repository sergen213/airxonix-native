#include "editor/project.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>

namespace fs = std::filesystem;
namespace airxonix::editor {
namespace {
QString path_text(const fs::path& p) { return QString::fromStdString(p.string()); }
}
Project::Project(axy::Paths paths, fs::path override_dir, QObject* parent) : QObject(parent), paths_(std::move(paths)), settings_(Settings::load(paths_.config_file())) {
    open(override_dir.empty() ? settings_.game_dir : override_dir);
}
fs::path Project::save_dir() const { return settings_.save_dir.empty() ? paths_.data / "profiles" / settings_.profile : settings_.save_dir; }
void Project::open(const fs::path& dir) {
    game_dir_ = dir;
    catalog_ = std::make_shared<const formats::Catalog>(formats::Catalog::open(dir, save_dir()));
    Q_EMIT catalog_changed();
}

QString Project::find_program(const QString& name) {
    const QString here = QCoreApplication::applicationDirPath();
    for (const QString& p : {here + "/" + name, here + "/../app/" + name, here + "/../editor/" + name})
        if (QFileInfo(p).isExecutable()) return QFileInfo(p).canonicalFilePath();
    return QStandardPaths::findExecutable(name);
}
std::pair<QString, QStringList> Project::playtest_command(const fs::path& level) const {
    return {find_program("airxonix-native"), {"--config-dir", path_text(paths_.config), "--data-dir", path_text(paths_.data), "--game-dir", path_text(game_dir_), "--custom-level", path_text(level), "--practice"}};
}

void Project::run_game(QStringList arguments, QObject* context, Done done) {
    if (process_) { done("The game is already running for another page.", {}); return; }
    const QString program = find_program("airxonix-trace");
    if (program.isEmpty()) { done("airxonix-trace, which belongs to the editor, was not found.", {}); return; }
    process_ = new QProcess(this);
    process_->setProgram(program);
    process_->setArguments(QStringList{"--game", path_text(game_dir_), "--save", scratch("save")} + arguments);
    auto* limit = new QTimer(process_);
    limit->setSingleShot(true);
    connect(limit, &QTimer::timeout, process_, &QProcess::kill);
    const auto finish = [this, guard = QPointer<QObject>(context), done = std::move(done)](const QString& error) {
        QProcess* p = std::exchange(process_, nullptr);
        if (!p) return;
        const QString output = QString::fromUtf8(p->readAllStandardOutput()), problems = QString::fromUtf8(p->readAllStandardError()).trimmed();
        p->deleteLater();
        Q_EMIT running_changed(false);
        if (guard) done(error.isEmpty() || problems.isEmpty() ? error : error + "\n" + problems, output);
    };
    connect(process_, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) { finish(status != QProcess::NormalExit ? "The game did not finish in time." : code ? "The game could not be run this way." : ""); });
    connect(process_, &QProcess::errorOccurred, this, [finish, program](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) finish(program + " cannot be started."); });
    Q_EMIT running_changed(true);
    process_->start();
    limit->start(120'000);
}
} // namespace airxonix::editor
