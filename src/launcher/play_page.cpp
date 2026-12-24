#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QListWidget>
#include <QResizeEvent>
#include "launcher/pages.h"
#include "launcher/theme.h"

namespace airxonix::launcher {
namespace {
struct P { Q_DECLARE_TR_FUNCTIONS(PlayPage) };

// The picture takes the height the settings below it leave free.
class PlayView : public Page {
public:
    PlayView() : Page({}), hero(new Hero) { hero->setFixedHeight(260); body->addWidget(hero); }
    std::function<void()> on_show;
    Hero* hero;
protected:
    void resizeEvent(QResizeEvent* e) override {
        Page::resizeEvent(e);
        hero->setFixedHeight(std::clamp(e->size().height() * 2 / 5, std::max(230, hero->minimumSizeHint().height()), 420));
    }
    void showEvent(QShowEvent* e) override { if (on_show) on_show(); Page::showEvent(e); }
};

Card* session_card(Context& context, std::function<void()>& refresh) {
    auto* card = new Card(P::tr("This session"));
    auto* copies = new Choice;
    copies->setObjectName("installation");
    auto* profiles = new Choice;
    profiles->setObjectName("profile");
    auto directories = std::make_shared<std::vector<std::filesystem::path>>();
    refresh = [&context, copies, profiles, directories] {
        const QSignalBlocker a(copies), b(profiles);
        copies->clear();
        directories->clear();
        for (const auto& i : context.services.installer.list()) {
            copies->addItem(QString("%1 – %2").arg(QString::fromStdString(i.version.label), qs(i.game_dir.filename())));
            directories->push_back(i.game_dir);
            if (context.state.installation && i.game_dir == context.state.installation->game_dir) copies->setCurrentIndex(copies->count() - 1);
        }
        copies->setEnabled(copies->count() > 1 && !context.busy());
        profiles->clear();
        const auto& current = context.settings.get().profile;
        for (const auto& p : context.profiles.list()) profiles->addItem(QString::fromStdString(p.name));
        int at = profiles->findText(QString::fromStdString(current), Qt::MatchExactly | Qt::MatchCaseSensitive);
        if (at < 0) { profiles->insertItem(0, QString::fromStdString(current)); at = 0; } // the game creates it
        profiles->setCurrentIndex(at);
        copies->updateGeometry();
        profiles->updateGeometry();
    };
    QObject::connect(copies, &QComboBox::activated, copies, [&context, copies, directories](int i) {
        if (i < 0 || size_t(i) >= directories->size() || context.busy()) return;
        run_async(context, copies, [add = context.services.installer.register_directory, dir = (*directories)[size_t(i)]] { return add(dir); }, [&context](const installer::Result& r) { if (r.installation) context.use_installation(*r.installation); });
    });
    QObject::connect(profiles, &QComboBox::currentTextChanged, profiles, [&context](const QString& name) { if (!name.isEmpty()) context.settings.change([&](Settings& s) { s.profile = name.toStdString(); }); });
    card->add_row(P::tr("Copy of the game"), {}, copies);
    card->add_row(P::tr("Profile"), P::tr("Progress and high scores. Make new ones on the Profiles page."), profiles);
    auto* preset = bind_preset(context);
    preset->setObjectName("preset");
    card->add_row(P::tr("Graphics"), P::tr("The game plays the same with every choice."), preset);
    auto* practice = bind_toggle(context, field(&Settings::practice));
    practice->setObjectName("practice");
    card->add_row(P::tr("Practice"), P::tr("Progress and scores of practice sessions are kept apart from the profile."), practice);
    return card;
}

Card* replay_card(Context& context, std::function<void()>& refresh) {
    auto* card = new Card(P::tr("Replays"));
    card->add_row(P::tr("Record every game"), {}, bind_toggle(context, field(&Settings::record_replays)));
    card->add_row(P::tr("Race against your ghost"), P::tr("Shows your best recording of the level while you play."), bind_toggle(context, field(&Settings::ghost)));
    auto* list = new QListWidget;
    list->setObjectName("replays");
    list->setAccessibleName(P::tr("Replays"));
    auto* none = text_label(P::tr("No recordings yet."), "muted");
    auto* play = button(P::tr("Watch"), "play");
    play->setObjectName("watch");
    auto* folder = button(P::tr("Open replay folder"), "folder");
    card->body->addWidget(list);
    card->body->addWidget(none);
    card->body->addLayout(button_row({play, folder}));
    const auto update_button = [&context, list, play] { play->setEnabled(list->currentRow() >= 0 && context.ready()); };
    refresh = [&context, list, none, update_button] {
        const QSignalBlocker block(list);
        list->clear();
        for (const auto& i : QDir(qs(context.replay_dir())).entryInfoList(QDir::Files, QDir::Time)) {
            auto* item = new QListWidgetItem(QString("%1   (%2)").arg(i.completeBaseName(), QLocale().toString(i.lastModified(), QLocale::ShortFormat)), list);
            item->setData(Qt::UserRole, i.absoluteFilePath());
        }
        list->setVisible(list->count() > 0);
        none->setVisible(list->count() == 0);
        list->setFixedHeight(std::clamp(list->count(), 1, 5) * std::max(34, list->sizeHintForRow(0)) + 8);
        update_button();
    };
    const auto watch = [&context, list] { if (const auto* item = list->currentItem(); item && context.ready()) emit context.play_requested({"--play-replay", item->data(Qt::UserRole).toString()}); };
    QObject::connect(list, &QListWidget::currentRowChanged, play, update_button);
    QObject::connect(list, &QListWidget::itemActivated, play, watch);
    QObject::connect(play, &QPushButton::clicked, play, watch);
    QObject::connect(folder, &QPushButton::clicked, play, [&context] { open_folder(context.replay_dir()); });
    return card;
}
} // namespace

QWidget* make_play_page(Context& context) {
    auto* page = new PlayView;
    auto* hero = page->hero;
    auto* inside = new QVBoxLayout(hero);
    inside->setContentsMargins(30, 18, 30, 20);
    inside->setSpacing(8);
    auto* name = new QLabel("AirXonix");
    name->setStyleSheet("color: #f6ffe4; font-size: 44px; font-weight: 900;");
    auto* state = new QLabel;
    state->setObjectName("play_state");
    state->setWordWrap(true);
    state->setTextFormat(Qt::PlainText);
    state->setMaximumWidth(330);
    state->setStyleSheet("color: #d4e8c0; font-size: 15px;");
    auto* play = button({}, "play", true);
    play->setObjectName("play");
    play->setIconSize({24, 24});
    inside->addStretch(1);
    inside->addWidget(name);
    inside->addWidget(state);
    inside->addSpacing(8);
    inside->addWidget(play, 0, Qt::AlignLeft);
    inside->addStretch(1);

    std::function<void()> refresh_session, refresh_replays;
    page->body->addWidget(session_card(context, refresh_session));
    auto* levels = new Card(P::tr("Custom levels"));
    auto* editor = button(P::tr("Open the level editor"), "tools");
    levels->add_row(P::tr("Build and play your own levels"), P::tr("The editor can start each level for a test. Your originals are never changed."), editor);
    QObject::connect(editor, &QPushButton::clicked, page, [&context] { emit context.page_requested(ToolsPage); });
    page->body->addWidget(levels);
    page->body->addWidget(replay_card(context, refresh_replays));

    const auto refresh = [&context, state, play, refresh_session, refresh_replays] {
        const auto& s = context.state;
        switch (s.route) {
        case Route::Play:
            play->setText(P::tr("Play"));
            state->setText(QString::fromStdString(s.installation->version.label) + (s.condition() == Condition::Playable ? "\n" + P::tr("Some files are missing; see Installation.") : QString()));
            break;
        case Route::Repair:
            play->setText(P::tr("Repair the game"));
            state->setText(s.condition() == Condition::Damaged ? P::tr("Some game files are missing or damaged.") : P::tr("This version of the game is not supported."));
            break;
        case Route::Import:
            play->setText(P::tr("Import the game"));
            state->setText(P::tr("No game files yet."));
            break;
        }
        play->setIcon(s.route == Route::Play ? icon("play", theme().on_accent) : QIcon());
        refresh_session();
        refresh_replays();
    };
    page->on_show = refresh;
    QObject::connect(&context, &Context::installation_changed, play, refresh);
    refresh();
    QObject::connect(play, &QPushButton::clicked, play, [&context] {
        switch (context.state.route) {
        case Route::Play: emit context.play_requested({}); break;
        case Route::Repair: emit context.page_requested(InstallationPage); break;
        case Route::Import: emit context.wizard_requested({}); break;
        }
    });
    page->setFocusProxy(play);
    return page;
}
} // namespace airxonix::launcher
