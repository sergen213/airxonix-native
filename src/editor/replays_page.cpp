// Recorded sessions: list, contents and playback in the game.
#include <QDateTime>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSplitter>
#include <QUrl>
#include <algorithm>
#include "app/replay.h"
#include "editor/pages.h"
#include "editor/widgets.h"

namespace fs = std::filesystem;
namespace airxonix::editor {
namespace {
class ReplaysPage final : public Page {
public:
    explicit ReplaysPage(Project& p) : Page(p) {
        auto* open_button = new QPushButton("Open replay…"), *folder = new QPushButton("Show folder"), *refresh = new QPushButton("Refresh");
        play_ = new QPushButton("Play in the game");
        note_ = new QLabel;
        auto* bar = new QHBoxLayout;
        for (QWidget* w : std::initializer_list<QWidget*>{open_button, folder, refresh, play_, note_}) bar->addWidget(w);
        bar->addStretch(1);
        list_ = make_table({"Recorded", "Mode", "Level", "Score", "Length", "File"});
        list_->setSelectionMode(QAbstractItemView::SingleSelection);
        details_ = make_table({"Property", "Value"});
        marks_ = make_table({"Time", "Event", "Value"});
        auto* right = new QSplitter(Qt::Vertical);
        right->addWidget(details_);
        right->addWidget(marks_);
        auto* all = new QSplitter;
        all->addWidget(list_);
        all->addWidget(right);
        all->setSizes({640, 460});
        auto* outer = new QVBoxLayout(this);
        outer->addLayout(bar);
        outer->addWidget(all, 1);
        play_->setEnabled(false);
        connect(open_button, &QPushButton::clicked, this, [this] {
            const QString file = QFileDialog::getOpenFileName(this, "Open replay", QString::fromStdString(project.replay_dir().string()), "Replays (*.axyreplay)");
            QString error;
            if (!file.isEmpty() && !open(file, error)) Q_EMIT status(error);
        });
        connect(folder, &QPushButton::clicked, this, [this] {
            std::error_code ec;
            fs::create_directories(project.replay_dir(), ec);
            QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(project.replay_dir().string())));
        });
        connect(refresh, &QPushButton::clicked, this, [this] { load(); });
        connect(list_, &QTableWidget::itemSelectionChanged, this, [this] { const int row = list_->currentRow(); show(row >= 0 && size_t(row) < found_.size() ? &found_[size_t(row)] : nullptr); });
        connect(play_, &QPushButton::clicked, this, [this] {
            const QString program = Project::find_program("airxonix-native");
            const QStringList arguments{"--config-dir", QString::fromStdString(project.paths().config.string()), "--data-dir", QString::fromStdString(project.paths().data.string()), "--play-replay", current_};
            if (program.isEmpty() || !QProcess::startDetached(program, arguments)) Q_EMIT status("airxonix-native cannot be started.");
        });
        load();
    }
    bool open(const QString& file, QString& error) override {
        Entry e;
        e.path = file.toStdString();
        std::string why;
        if (!Replay::load(e.path, e.replay, why)) { error = QString::fromStdString(why); return false; }
        const auto known = std::ranges::find(found_, e.path, &Entry::path);
        if (known != found_.end()) { list_->selectRow(int(known - found_.begin())); return true; }
        found_.insert(found_.begin(), std::move(e));
        fill();
        list_->selectRow(0);
        return true;
    }

private:
    struct Entry { fs::path path; Replay replay; std::string error; };
    void load() {
        found_.clear();
        std::error_code ec;
        for (fs::directory_iterator it(project.replay_dir(), ec), end; !ec && it != end && found_.size() < 2000; it.increment(ec)) {
            if (it->path().extension() != ".axyreplay") continue;
            Entry e;
            e.path = it->path();
            if (!Replay::load(e.path, e.replay, e.error) && e.error.empty()) e.error = "cannot be read";
            found_.push_back(std::move(e));
        }
        std::ranges::sort(found_, std::ranges::greater{}, [](const Entry& e) { return e.path.filename().string(); });
        fill();
        if (found_.empty()) show(nullptr); else list_->selectRow(0);
    }
    QString mode_name(int mode) const {
        const auto& modes = project.catalog()->campaign().modes; // the names are in the user's own copy
        return mode < 0 ? QString("–") : size_t(mode) < modes.size() ? text(modes[size_t(mode)].name) : QString("Mode %1").arg(mode + 1);
    }
    static QString local_time(const std::string& created) { // recorded in UTC
        const QDateTime t = QDateTime::fromString(text(created), Qt::ISODate);
        return t.isValid() ? t.toLocalTime().toString("yyyy-MM-dd HH:mm:ss") : text(created);
    }
    static QString duration(const Replay& r, uint64_t steps) {
        const double s = double(steps) * r.step_ms / 1000;
        return QString("%1:%2").arg(int(s) / 60).arg(std::fmod(s, 60), 4, 'f', 1, '0');
    }
    void fill() {
        note_->setText(found_.empty() ? "No replays yet. Switch on “Record replays” in the launcher, or start the game with --record-replay." : found_.size() == 1 ? QString("1 replay") : QString("%1 replays").arg(found_.size()));
        const QSignalBlocker quiet(list_);
        list_->setRowCount(int(found_.size()));
        for (size_t i = 0; i < found_.size(); ++i) {
            const Entry& e = found_[i];
            const Replay& r = e.replay;
            const bool good = e.error.empty();
            const QString cells[] = {good ? local_time(r.created) : "damaged", good ? mode_name(r.mode) : "", good && r.level ? QString::number(r.level) : "", good ? QString::number(r.score) : "", good ? duration(r, r.steps) : "", text(e.path.filename().string())};
            for (int c = 0; c < 6; ++c) {
                auto* cell = new QTableWidgetItem(cells[c]);
                if (!good) { cell->setForeground(severity_colour(Severity::Error)); cell->setToolTip(text(e.error)); }
                list_->setItem(int(i), c, cell);
            }
        }
        list_->resizeColumnsToContents();
    }
    void show(const Entry* e) {
        play_->setEnabled(e && e->error.empty());
        marks_->setRowCount(0);
        if (!e) { details_->setRowCount(0); return; }
        current_ = QString::fromStdString(e->path.string());
        if (!e->error.empty()) { fill_pairs(details_, {{"File", current_}, {"Problem", text(e->error)}}); return; }
        const Replay& r = e->replay;
        QStringList files;
        for (const auto& [name, data] : r.files) files << QString("%1 (%2 bytes)").arg(text(name)).arg(data.size());
        fill_pairs(details_, {{"File", current_}, {"Recorded", local_time(r.created)}, {"Program", text(r.application)}, {"Game edition", text(r.edition)}, {"Profile", text(r.profile)},
            {"Duration", QString("%1 (%2 steps of %3 ms)").arg(duration(r, r.steps)).arg(r.steps).arg(r.step_ms)}, {"Last state", QString("%1, level %2, score %3").arg(mode_name(r.mode)).arg(r.level).arg(r.score)},
            {"Picture", QString("%1 lines, aspect %2").arg(r.screen_height).arg(r.aspect, 0, 'f', 3)}, {"Input events", QString::number(r.events.size())}, {"State checks", QString::number(r.hashes.size())}, {"Files at the start", files.join(", ")}});
        marks_->setRowCount(int(r.marks.size()));
        for (size_t i = 0; i < r.marks.size(); ++i) {
            marks_->setItem(int(i), 0, new QTableWidgetItem(duration(r, r.marks[i].step)));
            marks_->setItem(int(i), 1, new QTableWidgetItem(text(r.marks[i].kind)));
            marks_->setItem(int(i), 2, new QTableWidgetItem(QString::number(r.marks[i].value)));
        }
    }
    std::vector<Entry> found_;
    QString current_;
    QPushButton* play_;
    QLabel* note_;
    QTableWidget *list_, *details_, *marks_;
};
} // namespace
Page* make_replays_page(Project& p) { return new ReplaysPage(p); }
} // namespace airxonix::editor
