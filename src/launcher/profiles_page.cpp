#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QHeaderView>
#include <QInputDialog>
#include <QListWidget>
#include <QTableWidget>
#include <chrono>
#include "launcher/pages.h"
#include "launcher/path_picker.h"
#include "launcher/theme.h"

namespace fs = std::filesystem;
namespace airxonix::launcher {
namespace {
QTableWidget* table(const QStringList& headers, const QString& name) {
    auto* t = new QTableWidget(0, int(headers.size()));
    t->setAccessibleName(name);
    t->setHorizontalHeaderLabels(headers);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    t->horizontalHeader()->setHighlightSections(false);
    t->verticalHeader()->hide();
    t->setShowGrid(false);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setTabKeyNavigation(false);
    return t;
}
// As high as the content, up to a limit; longer lists scroll.
void fit(QTableWidget* t, int most) {
    t->resizeRowsToContents();
    int height = t->horizontalHeader()->sizeHint().height() + 6;
    for (int row = 0; row < std::min(most, t->rowCount()); ++row) height += t->rowHeight(row);
    t->setFixedHeight(height);
}

class ProfilesView : public Page {
    Q_DECLARE_TR_FUNCTIONS(ProfilesPage)
public:
    explicit ProfilesView(Context& context) : Page(tr("Profiles"), tr("Each profile has its own saved games, game options and high scores.")), context_(context) {
        banner_ = new Banner;
        body->addWidget(banner_);
        auto* own = new Card(tr("Your profiles"));
        table_ = table({tr("Name"), tr("State"), tr("Last played")}, tr("Your profiles"));
        table_->setObjectName("profiles");
        own->body->addWidget(table_);
        use_ = button(tr("Use"), "check", true);
        use_->setObjectName("use_profile");
        auto* create = button(tr("New…"));
        create->setObjectName("new_profile");
        rename_ = button(tr("Rename…"));
        rename_->setObjectName("rename_profile");
        duplicate_ = button(tr("Duplicate…"));
        duplicate_->setObjectName("duplicate_profile");
        delete_ = button(tr("Delete…"));
        delete_->setObjectName("delete_profile");
        recover_ = button(tr("Bring back the previous files"));
        recover_->setObjectName("recover_profile");
        auto* open = button(tr("Open folder"), "folder");
        own->body->addLayout(button_row({use_, create, rename_, duplicate_, delete_, recover_, open}));
        body->addWidget(own);

        auto* original = new Card(tr("Profile from the original game"));
        auto* search = button(tr("Search"));
        search->setObjectName("find_saves");
        original->add_row(tr("Find saved games on this computer"), tr("Looks beside every known copy of the game and in the Windows folders for changed program files."), search);
        found_ = new QVBoxLayout;
        original->body->addLayout(found_);
        auto* choose = button(tr("Choose folder…"));
        choose->setObjectName("import_saves");
        original->add_row(tr("Import from a folder"), tr("The folder with gameinf.bin and hscore.bin. The originals are only read."), choose);
        body->addWidget(original);

        auto* backups = new Card(tr("Backups"));
        backup_list_ = new QListWidget;
        backup_list_->setObjectName("backups");
        backup_list_->setAccessibleName(tr("Backups"));
        no_backups_ = text_label(tr("No backups yet."), "muted");
        backups->body->addWidget(backup_list_);
        backups->body->addWidget(no_backups_);
        backup_ = button(tr("Back up now"));
        backup_->setObjectName("backup");
        restore_ = button(tr("Restore selected…"));
        restore_->setObjectName("restore");
        auto* open_backups = button(tr("Open backup folder"), "folder");
        backups->body->addLayout(button_row({backup_, restore_, open_backups}));
        body->addWidget(backups);

        auto* scores = new Card(tr("High scores"));
        score_title_ = text_label({}, "muted");
        scores->body->addWidget(score_title_);
        group_ = new Choice;
        group_->setObjectName("level_group");
        group_->setAccessibleName(tr("Type of game"));
        scores->body->addWidget(group_, 0, Qt::AlignLeft);
        scores_ = table({tr("Name"), tr("Score")}, tr("High scores"));
        scores_->setObjectName("scores");
        scores->body->addWidget(scores_);
        no_scores_ = text_label(tr("No scores in this type of game yet."), "muted");
        scores->body->addWidget(no_scores_);
        body->addWidget(scores);

        auto* games = new Card(tr("Saved games"));
        games_ = text_label({}, "facts");
        games->body->addWidget(games_);
        auto* checkpoints = bind_toggle(context_, field(&Settings::checkpoints));
        checkpoints->setObjectName("checkpoints");
        games->add_row(tr("Checkpoints in practice"), tr("Save and load the exact moment of a practice game with two keys, see Input. Such results never enter the profile."), checkpoints);
        body->addWidget(games);

        connect(table_, &QTableWidget::itemSelectionChanged, this, [this] { show_details(); });
        connect(table_, &QTableWidget::itemActivated, this, [this] { use_->click(); });
        connect(use_, &QPushButton::clicked, this, [this] { context_.settings.change([name = selected()](Settings& s) { s.profile = name; s.save_dir.clear(); }); refresh(); });
        connect(create, &QPushButton::clicked, this, [this] { ask_name(tr("New profile"), tr("Player"), [this](const std::string& name) { finish(context_.profiles.create(name), tr("Profile made"), name); }); });
        connect(rename_, &QPushButton::clicked, this, [this] {
            ask_name(tr("Rename profile"), QString::fromStdString(selected()), [this, from = selected()](const std::string& to) {
                const auto r = context_.profiles.rename(from, to);
                if (r && context_.settings.get().profile == from) context_.settings.change([&](Settings& s) { s.profile = to; });
                finish(r, tr("Profile renamed"), to);
            });
        });
        connect(duplicate_, &QPushButton::clicked, this, [this] { ask_name(tr("Duplicate profile"), QString::fromStdString(selected()) + " 2", [this, from = selected()](const std::string& to) { finish(context_.profiles.duplicate(from, to), tr("Profile copied"), to); }); });
        connect(delete_, &QPushButton::clicked, this, [this] {
            const std::string name = selected();
            ask(this, tr("Delete the profile “%1”?").arg(QString::fromStdString(name)), tr("A backup is made first, so it can be brought back."), tr("Delete"), [this, name] {
                const auto r = context_.profiles.remove(name);
                if (r && context_.settings.get().profile == name) {
                    const auto left = context_.profiles.list();
                    context_.settings.change([&](Settings& s) { s.profile = left.empty() ? "default" : left.front().name; });
                }
                finish(r, tr("Profile deleted"), {}, r.path.empty() ? QString() : tr("Backup: %1").arg(qs(r.path)));
            });
        });
        connect(recover_, &QPushButton::clicked, this, [this] { finish(context_.profiles.recover(selected()), tr("The previous files are back"), selected()); });
        connect(open, &QPushButton::clicked, this, [this] { open_folder(context_.profiles.directory(selected())); });
        connect(choose, &QPushButton::clicked, this, [this] { pick_folder(this, tr("Choose the folder with the original saved games"), QDir::homePath(), [this](const QString& d) { import_from(fp(d)); }); });
        connect(search, &QPushButton::clicked, this, [this, search] {
            if (context_.busy()) return;
            search->setEnabled(false);
            clear_layout(found_);
            run_async(context_, this, [api = context_.services.installer] {
                std::vector<fs::path> dirs;
                for (const auto& i : api.list()) dirs.push_back(i.game_dir);
                for (const auto& i : api.detect_external()) dirs.push_back(i.game_dir);
                return find_original_saves(dirs);
            }, [this, search](const std::vector<fs::path>& dirs) {
                search->setEnabled(true);
                if (dirs.empty()) found_->addWidget(text_label(tr("No saved games of the original were found."), "muted"));
                for (const auto& d : dirs) {
                    auto* b = button(tr("Import from %1").arg(qs(d)));
                    b->setObjectName("found_saves");
                    found_->addWidget(b, 0, Qt::AlignLeft);
                    connect(b, &QPushButton::clicked, this, [this, d] { import_from(d); });
                }
            });
        });
        connect(backup_, &QPushButton::clicked, this, [this] { const auto r = context_.profiles.backup(selected()); finish(r, tr("Backup made"), selected(), qs(r.path)); });
        connect(open_backups, &QPushButton::clicked, this, [this] { open_folder(context_.profiles.backup_root()); });
        connect(backup_list_, &QListWidget::currentRowChanged, this, [this](int row) { restore_->setEnabled(row >= 0); });
        connect(restore_, &QPushButton::clicked, this, [this] {
            const int row = backup_list_->currentRow();
            if (row < 0) return;
            const Backup chosen = backups_[size_t(row)];
            ask(this, tr("Restore this backup?"), tr("The profile “%1” goes back to that state. The present state is backed up first.").arg(QString::fromStdString(chosen.profile)), tr("Restore"),
                [this, chosen] { finish(context_.profiles.restore(chosen.path, chosen.profile), tr("Backup restored"), chosen.profile); });
        });
        connect(group_, &QComboBox::currentIndexChanged, this, [this] { show_scores(); });
        connect(&context_, &Context::installation_changed, this, [this] { refresh_groups(); show_details(); });
        refresh_groups();
        refresh();
    }

protected:
    void showEvent(QShowEvent* e) override { refresh(); Page::showEvent(e); }

private:
    void refresh_groups() {
        const auto& installation = context_.state.installation;
        groups_ = installation ? read_level_groups(installation->game_dir) : std::vector<LevelGroup>{};
        const QSignalBlocker block(group_);
        const int chosen = std::max(0, group_->currentIndex());
        group_->clear();
        for (size_t i = 0; i < kLevelGroupCount; ++i) group_->addItem(level_group_name(groups_, i));
        group_->setCurrentIndex(chosen);
        group_->updateGeometry();
    }

    std::string selected() const {
        const int row = table_->currentRow();
        return row >= 0 && size_t(row) < profiles_.size() ? profiles_[size_t(row)].name : context_.settings.get().profile;
    }

    void ask_name(const QString& title, const QString& suggestion, std::function<void(const std::string&)> done) {
        auto* dialog = new QInputDialog(this);
        dialog->setObjectName("name");
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(title);
        dialog->setLabelText(tr("Name of the profile"));
        dialog->setTextValue(suggestion);
        connect(dialog, &QInputDialog::textValueSelected, this, [done = std::move(done)](const QString& text) { done(text.trimmed().toStdString()); });
        dialog->open();
    }

    void finish(const ProfileResult& r, const QString& done, const std::string& select, const QString& detail = {}) {
        refresh(select);
        if (r) return banner_->show_message(Tone::Good, done, detail);
        QString headline;
        switch (r.error) {
        case ProfileError::None: break;
        case ProfileError::BadName: headline = tr("That name cannot be used"); break;
        case ProfileError::Exists: headline = tr("There is already a profile with that name"); break;
        case ProfileError::NotFound: headline = tr("The profile is not there any more"); break;
        case ProfileError::NothingFound: headline = tr("There are no saved games in it"); break;
        case ProfileError::NotABackup: headline = tr("That file is not a backup"); break;
        case ProfileError::Damaged: headline = tr("The files are damaged or belong to another game"); break;
        case ProfileError::Io: headline = tr("The files could not be read or written"); break;
        }
        banner_->show_message(Tone::Bad, headline, QString::fromStdString(r.detail));
    }

    void import_from(const fs::path& source) {
        ask_name(tr("Import into profile"), tr("Original"), [this, source](const std::string& name) {
            const auto r = context_.profiles.import_original(source, name);
            if (!r) return finish(r, {}, selected());
            refresh(name);
            QStringList skipped;
            for (const auto& s : r.skipped) skipped << QString::fromStdString(s);
            banner_->show_message(skipped.isEmpty() ? Tone::Good : Tone::Warn, tr("%n files imported", nullptr, int(r.copied.size())), skipped.isEmpty() ? QString() : tr("Skipped, because they are damaged or belong to another game: %1").arg(skipped.join(", ")));
        });
    }

    void refresh(const std::string& select = {}) {
        const std::string current = context_.settings.get().profile, want = select.empty() ? selected() : select;
        profiles_ = context_.profiles.list();
        const QSignalBlocker block(table_);
        table_->setRowCount(int(profiles_.size()));
        int chosen = -1;
        for (int row = 0; row < int(profiles_.size()); ++row) {
            const auto& p = profiles_[size_t(row)];
            QString when;
            if (p.last_used) when = QLocale().toString(QDateTime::fromSecsSinceEpoch(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(*p.last_used).time_since_epoch()).count()), QLocale::ShortFormat);
            QStringList state;
            if (p.name == current) state << tr("in use");
            if (p.damaged()) state << tr("damaged");
            if (p.files.empty()) state << tr("new");
            if (p.has_practice) state << tr("with practice");
            const QString columns[] = {QString::fromStdString(p.name), state.join(", "), when};
            for (int c = 0; c < 3; ++c) {
                auto* item = new QTableWidgetItem(columns[c]);
                if (p.name == current) { QFont bold = table_->font(); bold.setBold(true); item->setFont(bold); }
                if (p.damaged() && c == 1) item->setForeground(theme().bad);
                table_->setItem(row, c, item);
            }
            if (p.name == want) chosen = row;
        }
        table_->setCurrentCell(chosen >= 0 ? chosen : profiles_.empty() ? -1 : 0, 0);
        table_->setVisible(!profiles_.empty());
        fit(table_, 6);

        backups_ = context_.profiles.list_backups();
        backup_list_->clear();
        for (const auto& b : backups_) {
            auto time = QDateTime::fromString(QString::fromStdString(b.time), "yyyyMMdd-HHmmss");
            time.setTimeZone(QTimeZone::UTC);
            QString note;
            if (b.reason.starts_with("before-delete")) note = tr("before deleting");
            else if (b.reason.starts_with("before-restore")) note = tr("before a restore");
            else if (b.reason.starts_with("before-import")) note = tr("before an import");
            backup_list_->addItem(QString("%1 – %2%3").arg(QString::fromStdString(b.profile), QLocale().toString(time.toLocalTime(), QLocale::ShortFormat), note.isEmpty() ? QString() : " (" + note + ")"));
        }
        backup_list_->setFixedHeight(std::clamp(int(backups_.size()), 1, 5) * std::max(20, backup_list_->sizeHintForRow(0)) + 8);
        backup_list_->setVisible(!backups_.empty());
        no_backups_->setVisible(backups_.empty());
        restore_->setEnabled(backup_list_->currentRow() >= 0);
        show_details();
    }

    void show_details() {
        const int row = table_->currentRow();
        const bool have = row >= 0;
        const Profile* p = have ? &profiles_[size_t(row)] : nullptr;
        for (auto* b : {rename_, duplicate_, delete_}) b->setEnabled(have);
        use_->setEnabled(have && (p->name != context_.settings.get().profile || !context_.settings.get().save_dir.empty()));
        backup_->setEnabled(have && !p->files.empty());
        recover_->setVisible(have && p->damaged());
        score_title_->setText(have ? tr("Profile: %1").arg(QString::fromStdString(p->name)) : QString());
        high_scores_ = have ? read_high_scores(p->dir).value_or(HighScores{}) : HighScores{};
        QStringList lines;
        if (have)
            for (const auto& g : read_saved_games(p->dir)) lines << tr("Slot %1: %2, level %3, %4 points, %5 lives").arg(g.slot).arg(level_group_name(groups_, g.group)).arg(g.level).arg(QLocale().toString(g.score)).arg(g.lives);
        games_->setText(lines.isEmpty() ? tr("No saved games.") : lines.join('\n'));
        show_scores();
    }

    void show_scores() {
        const auto& list = high_scores_[size_t(std::max(0, group_->currentIndex()))];
        scores_->setRowCount(int(list.size()));
        for (int row = 0; row < int(list.size()); ++row) {
            scores_->setItem(row, 0, new QTableWidgetItem(QString("%1.  %2").arg(row + 1).arg(QString::fromStdString(list[size_t(row)].player))));
            scores_->setItem(row, 1, new QTableWidgetItem(QLocale().toString(list[size_t(row)].points)));
        }
        fit(scores_, 10);
        scores_->setVisible(!list.empty());
        no_scores_->setVisible(list.empty());
    }

    Context& context_;
    Banner* banner_;
    QTableWidget *table_, *scores_;
    QListWidget* backup_list_;
    QLabel *no_backups_, *score_title_, *no_scores_, *games_;
    QVBoxLayout* found_;
    Choice* group_;
    QPushButton *use_, *rename_, *duplicate_, *delete_, *recover_, *backup_, *restore_;
    std::vector<Profile> profiles_;
    std::vector<Backup> backups_;
    HighScores high_scores_;
    std::vector<LevelGroup> groups_;
};
} // namespace

QString level_group_name(const std::vector<LevelGroup>& groups, size_t group) {
    if (group >= groups.size() || groups[group].name.empty()) return QCoreApplication::translate("ProfilesPage", "Type of game %1").arg(group + 1);
    const QString name = QString::fromStdString(groups[group].name); // the game writes capitals only
    return name.left(1).toUpper() + name.mid(1).toLower();
}

QWidget* make_profiles_page(Context& context) { return new ProfilesView(context); }
} // namespace airxonix::launcher
