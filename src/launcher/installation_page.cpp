#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QProgressBar>
#include "launcher/import_wizard.h"
#include "launcher/media.h"
#include "launcher/pages.h"
#include "launcher/path_picker.h"

namespace airxonix::launcher {
namespace {
class InstallationView : public Page {
    Q_DECLARE_TR_FUNCTIONS(InstallationPage)
public:
    explicit InstallationView(Context& context) : Page(tr("Installation")), context_(context) {
        banner_ = new Banner;
        body->addWidget(banner_);
        auto* current = new Card(tr("Game files"));
        facts_ = text_label({}, "facts");
        facts_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        current->body->addWidget(facts_);
        bar_ = new QProgressBar;
        bar_->setTextVisible(false);
        bar_->hide();
        job_text_ = new QLabel;
        job_text_->setObjectName("status");
        job_text_->hide();
        current->body->addWidget(bar_);
        current->body->addWidget(job_text_);
        verify_ = button(tr("Verify files"), "check");
        verify_->setObjectName("verify");
        repair_ = button(tr("Repair"), "tools");
        repair_->setObjectName("repair");
        repair_other_ = button(tr("Import again from…"), "disc");
        repair_other_->setObjectName("reimport");
        open_ = button(tr("Open game folder"), "folder");
        auto* open_profile = button(tr("Open save folder"), "folder");
        cancel_ = button(tr("Cancel"));
        cancel_->hide();
        current->body->addLayout(button_row({verify_, repair_, repair_other_, open_, open_profile, cancel_}));
        body->addWidget(current);

        list_card_ = new Card(tr("Installed editions"));
        list_ = new QVBoxLayout;
        list_card_->body->addLayout(list_);
        space_ = text_label({}, "muted");
        list_card_->body->addWidget(space_);
        body->addWidget(list_card_);

        auto* add = new Card(tr("Add or change"));
        import_ = button(tr("Import…"), "disc");
        import_->setObjectName("import_another");
        add->add_row(tr("Import a CD, a disc image, an archive or an installer"), tr("Adds more editions beside the ones you have."), import_);
        folder_ = button(tr("Choose folder…"));
        add->add_row(tr("Use another game folder"), tr("An installed copy or an earlier import. It is used where it is and never changed."), folder_);
        search_ = button(tr("Search"));
        add->add_row(tr("Search this computer"), tr("Looks in Wine, Lutris, Bottles and PlayOnLinux and on connected Windows drives."), search_);
        body->addWidget(add);
        auto* registration = new Card(tr("Registration"));
        registration->body->addWidget(text_label(tr("AirXonix 1.37 never asks for a name or a code and has no place to enter one. All five groups with 82 levels, saving and the high scores are available.")));
        body->addWidget(registration);

        connect(verify_, &QPushButton::clicked, this, [this] { verify(); });
        connect(repair_, &QPushButton::clicked, this, [this] {
            // The media of the import, if it is still there.
            const auto source = context_.services.installer.source_of(*context_.state.installation);
            std::error_code ec;
            if (!source.empty() && std::filesystem::exists(source, ec)) repair(source); else choose_repair_source();
        });
        connect(repair_other_, &QPushButton::clicked, this, [this] { choose_repair_source(); });
        connect(open_, &QPushButton::clicked, this, [this] { if (context_.state.installation) open_folder(context_.state.installation->game_dir); });
        connect(open_profile, &QPushButton::clicked, this, [this] { open_folder(context_.save_dir()); });
        connect(cancel_, &QPushButton::clicked, this, [this] { if (progress_) { progress_->cancel = true; cancel_->setEnabled(false); } });
        connect(import_, &QPushButton::clicked, this, [this] { emit context_.wizard_requested({}); });
        connect(folder_, &QPushButton::clicked, this, [this] { pick_folder(this, tr("Choose the folder that contains program.exe"), QDir::homePath(), [this](const QString& d) { use(fp(d)); }); });
        connect(search_, &QPushButton::clicked, this, [this] {
            run_async(context_, this, context_.services.installer.detect_external, [this](std::vector<installer::Installation> found) {
                detected_ = std::move(found);
                if (detected_.empty()) banner_->show_message(Tone::Info, tr("No other copy of the game was found."));
                refresh();
            });
        });
        poll_.setInterval(60);
        connect(&poll_, &QTimer::timeout, this, [this] {
            const auto p = progress_->get();
            bar_->setValue(int(p.fraction * 1000));
            job_text_->setText(job_text_->fontMetrics().elidedText(QString::fromStdString(p.current_file), Qt::ElideMiddle, std::max(60, bar_->width())));
        });
        connect(&context_, &Context::installation_changed, this, [this] { refresh(); });
        connect(&context_, &Context::busy_changed, this, [this] { refresh_buttons(); });
        refresh();
        if (context_.state.route == Route::Repair || (context_.state.installation && !context_.state.validation.issues.empty())) show_validation(context_.state.validation);
        else if (context_.state.switched && (!context_.state.missing.empty() || !context_.state.installation->managed))
            banner_->show_message(Tone::Info, tr("Using the copy found on this computer"), context_.state.missing.empty() ? qs(context_.state.installation->game_dir) : tr("%1\nThe earlier folder is no longer there: %2").arg(qs(context_.state.installation->game_dir), qs(context_.state.missing)));
    }
    ~InstallationView() override { if (progress_) progress_->cancel = true; }

private:
    void refresh() {
        const auto& s = context_.state;
        if (s.installation) {
            const auto& i = *s.installation;
            const auto& v = s.validation.version;
            const Condition condition = s.condition();
            QStringList lines;
            lines << edition_name(v.label.empty() ? i.version : v) + " – " + (condition == Condition::Damaged ? tr("damaged") : condition == Condition::Unsupported ? tr("not supported") : tr("supported"));
            lines << tr("Folder: %1").arg(qs(i.game_dir));
            lines << (i.managed ? tr("Imported by this program: %1").arg(QLocale().toString(QDateTime::fromString(QString::fromStdString(i.imported_at), Qt::ISODate).toLocalTime(), QLocale::ShortFormat)) : tr("Used in place, not managed by this program"));
            lines << (has_music(i.game_dir) ? tr("Music and sounds: complete") : tr("Music and sounds: missing"));
            facts_->setText(lines.join('\n'));
        } else facts_->setText(tr("No game files yet. Import them to play."));
        clear_layout(list_);
        row_buttons_.clear();
        const auto installed = context_.services.installer.list();
        auto all = installed;
        for (const auto& d : detected_)
            if (std::ranges::none_of(all, [&](const auto& k) { return k.game_dir == d.game_dir; })) all.push_back(d);
        uint64_t used = 0;
        for (size_t n = 0; n < all.size(); ++n) {
            const auto& i = all[n];
            const bool active = s.installation && i.game_dir == s.installation->game_dir, known = n < installed.size();
            const QString name = edition_name(i.version);
            QStringList detail{qs(i.game_dir)};
            if (i.managed) {
                const uint64_t size = directory_size(i.game_dir);
                used += size;
                detail << human_size(size);
            } else detail << (known ? tr("used where it is") : tr("found on this computer"));
            auto* buttons = new QWidget;
            auto* row = new QHBoxLayout(buttons);
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(8);
            auto* pick = button(active ? tr("In use") : tr("Use"), active ? "check" : nullptr);
            pick->setObjectName("use_edition");
            pick->setAccessibleName(QString("%1: %2").arg(pick->text(), name));
            pick->setProperty("active", active);
            row->addWidget(pick);
            row_buttons_.push_back(pick);
            connect(pick, &QPushButton::clicked, this, [this, dir = i.game_dir] { use(dir); });
            if (known) {
                auto* remove = button(i.managed ? tr("Remove…") : tr("Forget…"));
                remove->setObjectName("remove_edition");
                remove->setAccessibleName(QString("%1: %2").arg(remove->text(), name));
                row->addWidget(remove);
                row_buttons_.push_back(remove);
                connect(remove, &QPushButton::clicked, this, [this, i] { ask_remove(i); });
            }
            auto* line = new Card;
            line->add_row(name, detail.join(" – "), buttons);
            list_->addWidget(line);
        }
        const auto free = free_space(context_.services.paths.installs());
        space_->setText(tr("Imported editions use %1.").arg(human_size(used)) + (free ? " " + tr("Free on that drive: %1.").arg(human_size(*free)) : QString()));
        list_card_->setVisible(!all.empty());
        refresh_buttons();
    }

    void refresh_buttons() {
        const bool idle = !context_.busy(), have = context_.state.installation.has_value(), ours = have && context_.state.installation->managed;
        verify_->setEnabled(idle && have);
        for (auto* b : {repair_, repair_other_}) {
            b->setEnabled(idle && ours);
            b->setToolTip(have && !ours ? tr("Only imported copies can be repaired here.") : QString());
        }
        open_->setEnabled(have);
        for (auto* b : {import_, folder_, search_}) b->setEnabled(idle);
        for (auto* b : row_buttons_) b->setEnabled(idle && !b->property("active").toBool());
    }

    static uint64_t directory_size(const std::filesystem::path& dir) {
        uint64_t size = 0;
        std::error_code ec, one;
        for (std::filesystem::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) if (it->is_regular_file(one)) size += it->file_size(one);
        return size;
    }

    void ask_remove(const installer::Installation& i) {
        ask(this, i.managed ? tr("Remove “%1”?").arg(edition_name(i.version)) : tr("Forget “%1”?").arg(edition_name(i.version)),
            i.managed ? tr("The imported files are deleted from this computer. Your original, your saved games and your high scores stay; you can import the edition again at any time.") : tr("The launcher no longer lists the folder. Nothing in it is touched."),
            i.managed ? tr("Remove") : tr("Forget"), [this, i] {
            run_async(context_, this, [remove = context_.services.installer.remove, i] { return remove(i); }, [this, i](const installer::Result& r) {
                const bool was_active = context_.state.installation && context_.state.installation->game_dir == i.game_dir;
                if (r && was_active) context_.choose_another_installation(); else refresh();
                if (!r) banner_->show_message(Tone::Bad, error_headline(r.error), error_detail(r.error, r.message));
                else banner_->show_message(r.message.empty() ? Tone::Good : Tone::Warn, i.managed ? tr("The edition was removed") : tr("The folder was forgotten"), QString::fromStdString(r.message));
            });
        });
    }

    void use(const std::filesystem::path& dir) {
        run_async(context_, this, [add = context_.services.installer.register_directory, dir] { return add(dir); }, [this](const installer::Result& r) {
            if (!r.installation) return banner_->show_message(Tone::Bad, error_headline(r.error), error_detail(r.error, r.message));
            context_.use_installation(*r.installation);
            if (context_.state.validation.issues.empty() && context_.state.condition() == Condition::Good) banner_->show_message(Tone::Good, tr("The launcher now uses this copy"), qs(r.installation->game_dir));
            else show_validation(context_.state.validation);
        });
    }

    void show_validation(const installer::Validation& v) {
        const Condition condition = condition_of(v);
        if (condition == Condition::Unsupported) return banner_->show_message(Tone::Bad, tr("This version of the game is not supported"), tr("Supported are the known editions of AirXonix 1.37. Import one of them to play."));
        if (v.ok) return banner_->show_message(Tone::Good, tr("All files are in order"), tr("%n files checked.", nullptr, int(v.checked_files)));
        QStringList lines;
        for (const auto& issue : v.issues) {
            if (lines.size() == 8) { lines << tr("and %n more", nullptr, int(v.issues.size()) - 8); break; }
            using enum installer::ValidationIssue::Kind;
            const QString what = issue.kind == Missing ? tr("missing") : issue.kind == WrongSize ? tr("wrong size") : issue.kind == Damaged ? tr("damaged") : tr("unreadable");
            lines << QString("%1: %2").arg(QString::fromStdString(issue.file), what);
        }
        if (condition == Condition::Good) {
            lines << tr("The game does not need them to play. Pictures, sounds, texts and levels were taken over at the import.");
            if (context_.state.installation->managed) lines << tr("Repair brings them back if you want them.");
            return banner_->show_message(Tone::Info, tr("Ready to play. %n original files are gone or changed", nullptr, int(v.issues.size())), lines.join('\n'));
        }
        const bool playable = condition == Condition::Playable;
        if (playable) lines << (context_.state.installation && !has_music(context_.state.installation->game_dir) ? tr("The game starts, but without music and sounds.") : tr("The game starts without them, but something may be missing in it."));
        lines << (context_.state.installation->managed ? tr("Choose Repair to restore them. Saved games are not touched.") : tr("Import the original medium to get a complete copy."));
        banner_->show_message(playable ? Tone::Warn : Tone::Bad, tr("%n files have a problem", nullptr, int(v.issues.size())), lines.join('\n'));
    }

    void busy_look(bool on, bool exact) {
        bar_->setRange(0, on && !exact ? 0 : 1000);
        bar_->setVisible(on);
        job_text_->setVisible(on);
        cancel_->setVisible(on && exact);
        cancel_->setEnabled(true);
    }

    void verify() {
        busy_look(true, false);
        job_text_->setText(tr("Reading every file…"));
        const auto dir = context_.state.installation->game_dir;
        run_async(context_, this, [validate = context_.services.installer.validate, dir] { return validate(dir, true); }, [this](const installer::Validation& v) {
            busy_look(false, false);
            context_.set_validation(v);
            show_validation(v);
        });
    }

    void choose_repair_source() { pick_file(this, tr("Choose the original disc image, archive or installer"), tr("Original media"), kMediaExtensions, [this](const QString& f) { repair(fp(f)); }); }

    void repair(const std::filesystem::path& source) {
        progress_ = std::make_shared<SharedProgress>();
        busy_look(true, true);
        poll_.start();
        run_async(context_, this, [run = context_.services.installer.repair, i = *context_.state.installation, source, progress = progress_] {
            return run(i, source, [&](const installer::Progress& p) { progress->set(p); }, progress->cancel);
        }, [this](const installer::Result& r) {
            poll_.stop();
            progress_.reset();
            busy_look(false, false);
            if (!r) return banner_->show_message(r.error == installer::Error::Cancelled ? Tone::Info : Tone::Bad, r.error == installer::Error::Cancelled ? tr("Repair cancelled") : error_headline(r.error), error_detail(r.error, r.message));
            verify(); // report what is on the disk now, not what the repair intended
        });
    }

    Context& context_;
    Banner* banner_;
    QLabel *facts_, *job_text_, *space_;
    QProgressBar* bar_;
    QPushButton *verify_, *repair_, *repair_other_, *open_, *cancel_, *import_, *folder_, *search_;
    std::vector<QPushButton*> row_buttons_; // of the editions
    Card* list_card_;
    QVBoxLayout* list_;
    QTimer poll_;
    std::shared_ptr<SharedProgress> progress_;
    std::vector<installer::Installation> detected_;
};
} // namespace

QWidget* make_installation_page(Context& context) { return new InstallationView(context); }
} // namespace airxonix::launcher
