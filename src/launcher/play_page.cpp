#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QResizeEvent>
#include "launcher/import_wizard.h"
#include "launcher/level_groups.h"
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
            QString name = edition_name(i.version);
            if (copies->findText(name) >= 0) name += " – " + qs(i.game_dir.filename());
            copies->addItem(name);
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
    card->add_row(P::tr("Edition"), {}, copies);
    card->add_row(P::tr("Profile"), P::tr("Saved games and high scores. Make new ones on the Profiles page."), profiles);
    auto* preset = bind_preset(context);
    preset->setObjectName("preset");
    card->add_row(P::tr("Graphics"), P::tr("The game plays the same with every choice."), preset);
    auto* practice = bind_toggle(context, field(&Settings::practice));
    practice->setObjectName("practice");
    card->add_row(P::tr("Practice"), P::tr("With checkpoints to save and load at any moment. Saved games and scores of practice are kept apart from the profile."), practice);
    return card;
}

// Your own levels, played in practice so that their scores never mix with those of the game.
Card* level_card(Context& context, std::function<void()>& refresh) {
    auto* card = new Card(P::tr("Custom levels"));
    auto* levels = new Choice;
    levels->setObjectName("custom_level");
    auto* play = button(P::tr("Play level"), "play");
    play->setObjectName("play_level");
    refresh = [&context, levels, play] {
        const QString chosen = levels->currentData().toString();
        levels->clear();
        for (const auto& i : QDir(qs(context.level_dir())).entryInfoList({"*.axxlevel", "*.axxpack"}, QDir::Files, QDir::Name | QDir::IgnoreCase)) levels->addItem(i.completeBaseName(), i.absoluteFilePath());
        const bool any = levels->count() > 0;
        if (!any) levels->addItem(P::tr("No levels yet"));
        levels->setCurrentIndex(std::max(0, levels->findData(chosen)));
        levels->setEnabled(any);
        play->setEnabled(any && context.ready());
        levels->updateGeometry();
    };
    QObject::connect(play, &QPushButton::clicked, play, [&context, levels] { if (context.ready()) emit context.play_requested({"--practice", "--custom-level", levels->currentData().toString()}); });
    card->add_row(P::tr("Your levels"), P::tr("Played as practice, so their scores stay out of the profile."), levels);
    auto* editor = button(P::tr("Open the level editor"), "tools");
    QObject::connect(editor, &QPushButton::clicked, play, [&context] { emit context.page_requested(ToolsPage); });
    card->body->addLayout(button_row({play, editor}));
    return card;
}

// "Classic, level 4 – 31,800 points – 3:20 – 24.12.2026 10:15", from the header of the recording.
QString replay_title(const QFileInfo& info, const std::vector<LevelGroup>& groups) {
    QFile file(info.absoluteFilePath());
    QJsonObject header;
    if (file.open(QIODevice::ReadOnly) && file.readLine(64).startsWith("AXYREPLAY ")) header = QJsonDocument::fromJson(file.readLine(4 << 20)).object();
    if (header.isEmpty()) return P::tr("%1 (not readable)").arg(info.fileName());
    QStringList parts;
    if (const int group = header["mode"].toInt(-1), level = header["level"].toInt(); header.contains("custom_level")) parts << P::tr("Custom level");
    else if (group >= 0 && level > 0) parts << P::tr("%1, level %2").arg(level_group_name(groups, size_t(group))).arg(level);
    parts << P::tr("%1 points").arg(QLocale().toString(header["score"].toInt()));
    const qint64 seconds = qint64(header["steps"].toDouble() * header["step_ms"].toInt() / 1000);
    parts << QString("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0')) << QLocale().toString(info.lastModified(), QLocale::ShortFormat);
    return parts.join(" – ");
}

Card* replay_card(Context& context, std::function<void()>& refresh) {
    auto* card = new Card(P::tr("Replays"));
    card->add_row(P::tr("Record every game"), P::tr("Stores your key presses, not a film. Playing needs the same edition."), bind_toggle(context, field(&Settings::record_replays)));
    card->add_row(P::tr("Race against your ghost"), P::tr("A blue trace shows where you were in your best run of the level. It touches nothing."), bind_toggle(context, field(&Settings::ghost)));
    auto* list = new QListWidget;
    list->setObjectName("replays");
    list->setAccessibleName(P::tr("Replays"));
    scroll_by_touch(list);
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
        const auto groups = context.state.installation ? read_level_groups(context.state.installation->game_dir) : std::vector<LevelGroup>{};
        for (const auto& i : QDir(qs(context.replay_dir())).entryInfoList({"*.axyreplay"}, QDir::Files, QDir::Time)) {
            auto* item = new QListWidgetItem(replay_title(i, groups), list);
            item->setToolTip(i.fileName());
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
    name->setStyleSheet("color: #f2fffb; font-size: 44px; font-weight: 900;");
    auto* state = new QLabel;
    state->setObjectName("play_state");
    state->setWordWrap(true);
    state->setTextFormat(Qt::PlainText);
    state->setMaximumWidth(330);
    state->setStyleSheet("color: #c5e6e0; font-size: 15px;");
    auto* play = button({}, "play", true);
    play->setObjectName("play");
    play->setIconSize({24, 24});
    inside->addStretch(1);
    inside->addWidget(name);
    inside->addWidget(state);
    inside->addSpacing(8);
    inside->addWidget(play, 0, Qt::AlignLeft);
    inside->addStretch(1);

    std::function<void()> refresh_session, refresh_levels, refresh_replays;
    page->body->addWidget(session_card(context, refresh_session));
    page->body->addWidget(level_card(context, refresh_levels));
    page->body->addWidget(replay_card(context, refresh_replays));

    const auto refresh = [&context, state, play, refresh_session, refresh_levels, refresh_replays] {
        const auto& s = context.state;
        switch (s.route) {
        case Route::Play:
            play->setText(P::tr("Play"));
            state->setText(edition_name(s.installation->version) + (s.condition() == Condition::Playable ? "\n" + P::tr("Some files are missing; see Installation.") : QString()));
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
        refresh_levels();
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
