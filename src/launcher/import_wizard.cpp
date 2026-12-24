#include "launcher/import_wizard.h"
#include <QCoreApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QProgressBar>
#include "launcher/media.h"
#include "launcher/path_picker.h"
#include "launcher/theme.h"

namespace fs = std::filesystem;
namespace airxonix::launcher {
const QStringList kMediaExtensions{"exe", "zip", "7z", "rar", "cab", "tar", "gz", "iso", "cue", "bin", "img", "mdf", "mds"};

// The nearest existing parent decides which disk receives the files.
std::optional<uint64_t> free_space(fs::path dir) {
    std::error_code ec;
    while (!dir.empty() && !fs::exists(dir, ec) && dir != dir.parent_path()) dir = dir.parent_path();
    const auto info = fs::space(dir, ec);
    return ec ? std::nullopt : std::optional<uint64_t>(info.available);
}
QString edition_name(const installer::GameVersion& version) {
    static constexpr std::pair<const char*, const char*> kLanguages[] = {
        {"en", QT_TRANSLATE_NOOP("airxonix::launcher::ImportWizard", "English")}, {"bs", QT_TRANSLATE_NOOP("airxonix::launcher::ImportWizard", "Bosnian")}, {"hr", QT_TRANSLATE_NOOP("airxonix::launcher::ImportWizard", "Croatian")},
        {"sr", QT_TRANSLATE_NOOP("airxonix::launcher::ImportWizard", "Serbian")}, {"sl", QT_TRANSLATE_NOOP("airxonix::launcher::ImportWizard", "Slovenian")}};
    // "airxonix-<version>-<publisher>-<language>"
    const auto parts = QString::fromStdString(version.id).split('-');
    if (parts.size() == 4 && !parts[2].isEmpty())
        for (const auto& [code, language] : kLanguages)
            if (parts[3] == QLatin1String(code)) return ImportWizard::tr("AirXonix %1, %2 (%3 CD)").arg(parts[1], ImportWizard::tr(language), parts[2][0].toUpper() + parts[2].mid(1));
    return QString::fromStdString(version.label);
}

namespace {
QStringList dropped_paths(const QMimeData* mime) {
    QStringList out;
    for (const auto& url : mime->urls()) if (url.isLocalFile()) out << url.toLocalFile();
    return out;
}
} // namespace

QString error_headline(installer::Error error) {
    using enum installer::Error;
    switch (error) {
    case None: return {};
    case NotFound: return ImportWizard::tr("The file or folder was not found");
    case NotMedia: return ImportWizard::tr("AirXonix is not in there");
    case WrongGame: return ImportWizard::tr("This is another game");
    case Encrypted: return ImportWizard::tr("The archive has a password");
    case NoSpace: return ImportWizard::tr("There is not enough free space");
    case ExtractFailed: return ImportWizard::tr("The game files could not be unpacked");
    case Cancelled: return ImportWizard::tr("Import cancelled");
    case InvalidData: return ImportWizard::tr("The game files are incomplete or damaged");
    case AlreadyImported: return ImportWizard::tr("This version is already imported");
    case Io: return ImportWizard::tr("The files could not be read or written");
    case SeveralEditions: return ImportWizard::tr("There are several editions in there");
    case EditionNotFound: return ImportWizard::tr("This edition is not in there");
    }
    return {};
}
QString error_detail(installer::Error error, const std::string& message, const std::string& other_game) {
    if (error == installer::Error::WrongGame)
        return ImportWizard::tr("These files belong to %1. Nothing was copied; please choose your copy of AirXonix.").arg(other_game.empty() ? ImportWizard::tr("another game") : QString::fromStdString(other_game));
    if (error == installer::Error::Encrypted) return ImportWizard::tr("Unpack it with your archive program first, then choose the unpacked file or folder here.");
    return QString::fromStdString(message);
}

ImportWizard::ImportWizard(Context& context, QWidget* parent) : QWidget(parent), context_(context), pages_(new QStackedWidget) {
    setObjectName("wizard");
    setAttribute(Qt::WA_StyledBackground);
    setAcceptDrops(true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->setSpacing(0);
    auto* strip = new QHBoxLayout;
    strip->setContentsMargins(8, 0, 8, 0);
    strip->setSpacing(8);
    strip->addStretch(1);
    const QStringList names{tr("Choose"), tr("Check"), tr("Import"), tr("Play")};
    for (int i = 0; i < names.size(); ++i) {
        if (i) { auto* dash = new QFrame; dash->setObjectName("line"); dash->setFixedWidth(16); strip->addWidget(dash); }
        auto* label = new QLabel(QString("%1  %2").arg(i + 1).arg(names[i]));
        label->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
        steps_.push_back(label);
        strip->addWidget(label);
    }
    strip->addStretch(1);
    layout->addLayout(strip);
    layout->addWidget(pages_, 1);
    pages_->addWidget(build_source());
    pages_->addWidget(build_check());
    pages_->addWidget(build_working());
    pages_->addWidget(build_finished());
    poll_.setInterval(60);
    connect(&poll_, &QTimer::timeout, this, &ImportWizard::poll_progress);
    go(Source);
    find_media();
}
ImportWizard::~ImportWizard() { if (progress_) progress_->cancel = true; }

void ImportWizard::go(Step step) {
    pages_->setCurrentIndex(step);
    mark_step(step);
    emit step_changed(step);
}
void ImportWizard::step_back() {
    if (step() == Check) go(Source);
    else if (step() == Working) cancel();
}
void ImportWizard::set_choosing(bool on) { for (auto* w : source_buttons_) w->setEnabled(on); }

void ImportWizard::mark_step(int step) {
    for (int i = 0; i < int(steps_.size()); ++i) {
        const auto& t = theme();
        steps_[size_t(i)]->setStyleSheet(QString("padding: 5px 12px; border-radius: 13px; font-weight: %1; color: %2; background: %3;")
            .arg(i == step ? 700 : 500).arg((i == step ? t.on_accent : i < step ? t.good : t.muted).name(), i == step ? t.accent.name() : "transparent"));
    }
}

QWidget* ImportWizard::build_source() {
    const bool returning = context_.state.installation.has_value();
    auto* page = new Page(returning ? tr("Import the game") : tr("Welcome! Let's bring in your game."),
                          tr("You need your own copy of AirXonix. Its pictures, sounds, texts and levels are taken over once and stay on this computer; your original is only read."));
    source_banner_ = new Banner;
    source_banner_->setObjectName("banner");
    page->body->addWidget(source_banner_);
    if (!context_.state.missing.empty())
        source_banner_->show_message(Tone::Warn, tr("The game folder is no longer there"), tr("%1\nConnect the drive it is on and start again, or import the game below.").arg(qs(context_.state.missing)));

    drop_zone_ = new QFrame;
    drop_zone_->setObjectName("drop");
    auto* drop = new QHBoxLayout(drop_zone_);
    drop->setContentsMargins(20, 14, 20, 14);
    drop->setSpacing(18);
    auto* picture = new QLabel;
    picture->setPixmap(svg_pixmap(":/icon/airxonix-native.svg", {76, 76}, devicePixelRatioF()));
    drop->addWidget(picture);
    auto* words = new QVBoxLayout;
    words->setSpacing(4);
    words->addStretch(1);
    words->addWidget(text_label(tr("Drop your AirXonix file or folder here, or choose it below"), "section"));
    words->addWidget(text_label(tr("An archive can stay as it is: installers and disc images inside it are found automatically."), "muted"));
    words->addStretch(1);
    drop->addLayout(words, 1);
    page->body->addWidget(drop_zone_);
    dragLeaveEvent(nullptr);

    auto* found_card = new Card(tr("Found on this computer"));
    media_list_ = new QVBoxLayout;
    found_card->body->addLayout(media_list_);
    media_box_ = found_card;
    media_box_->hide();
    page->body->addWidget(found_card);

    auto* card = new Card(tr("I have …"));
    const auto add = [&](const char* name, const QString& title, const QString& text, const QString& action, const char* picture, auto on_click) {
        auto* b = button(action, picture, false);
        b->setMinimumWidth(190);
        b->setObjectName(name);
        card->add_row(title, text, b);
        source_buttons_.push_back(b);
        connect(b, &QPushButton::clicked, this, on_click);
    };
    const auto file = [this](const QString& title, const QString& kind, const QStringList& extensions) { return [=, this] { pick_file(this, title, kind, extensions, [this](const QString& f) { open_source(f); }); }; };
    add("import_cd", tr("The original CD"), tr("Put it into the drive. It does not have to be mounted."), tr("Import CD…"), "disc", [this] { look_for_disc(); });
    add("import_disc", tr("A disc image"), tr("ISO, or BIN with CUE."), tr("Import disc image…"), "disc", file(tr("Choose the disc image"), tr("Disc images"), {"iso", "cue", "bin", "img", "mdf", "mds"}));
    add("import_archive", tr("An archive"), tr("ZIP, 7z, RAR and similar."), tr("Import archive…"), "folder", file(tr("Choose the archive"), tr("Archives"), {"zip", "7z", "rar", "cab", "tar", "gz"}));
    add("import_installer", tr("The original installer"), tr("The setup program, for example setup.exe."), tr("Import installer…"), "installation", file(tr("Choose the AirXonix setup program"), tr("Setup program"), {"exe"}));
    add("search", tr("An installed copy, somewhere"), tr("Looks in Wine, Lutris, Bottles and PlayOnLinux and on connected Windows drives."), tr("Search"), "globe", [this] { search_computer(); });
    found_ = new QVBoxLayout;
    card->body->addLayout(found_);
    add("choose_folder", tr("A folder with the game"), tr("An installed copy, or a copied disc. You can import it or use it where it is."), tr("Choose folder…"), "folder", [this] { pick_folder(this, tr("Choose the folder that contains program.exe"), QDir::homePath(), [this](const QString& d) { open_source(d); }); });
    add("earlier_import", tr("Data imported earlier"), tr("For example on another drive or from a backup."), tr("Locate…"), "saves", [this] { pick_folder(this, tr("Choose the folder of the earlier import"), QDir::homePath(), [this](const QString& d) { use_folder(d); }); });
    page->body->addWidget(card);

    auto* later = button(returning ? tr("Back to the launcher") : tr("Open the launcher without the game"));
    later->setObjectName("skip");
    connect(later, &QPushButton::clicked, this, &ImportWizard::closed);
    auto* check = button(tr("Verify installation"), "check");
    check->setObjectName("verify_installation");
    check->setEnabled(returning);
    connect(check, &QPushButton::clicked, this, &ImportWizard::verify);
    auto* leave = button(tr("Exit"), "cross");
    leave->setObjectName("exit");
    connect(leave, &QPushButton::clicked, this, [this] { window()->close(); });
    page->body->addLayout(button_row({later, check, leave}));
    return page;
}

QWidget* ImportWizard::build_check() {
    auto* page = new Page(tr("Ready to import"));
    check_banner_ = new Banner;
    page->body->addWidget(check_banner_);
    auto* facts = new Card(tr("What was found"));
    check_facts_ = text_label({}, "facts");
    check_facts_->setObjectName("media_facts");
    check_facts_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    facts->body->addWidget(check_facts_);
    page->body->addWidget(facts);

    editions_card_ = new Card(tr("Which editions?"));
    editions_card_->body->addWidget(text_label(tr("Each edition gets its own folder. You can switch between them at any time, and add the others later."), "muted"));
    editions_ = new QVBoxLayout;
    editions_->setSpacing(4);
    editions_card_->body->addLayout(editions_);
    page->body->addWidget(editions_card_);

    saves_card_ = new Card(tr("Saved games"));
    copy_saves_ = new Toggle;
    copy_saves_->setObjectName("copy_saves");
    saves_text_ = text_label({}, "muted");
    saves_card_->add_row(tr("Copy the saved games beside this copy"), {}, copy_saves_);
    saves_card_->body->addWidget(saves_text_);
    page->body->addWidget(saves_card_);

    auto* target = new Card(tr("Where to put the game"));
    auto* row = new QHBoxLayout;
    destination_ = new QLineEdit(qs(context_.services.paths.installs()));
    destination_->setObjectName("destination");
    destination_->setAccessibleName(tr("Destination folder"));
    auto* browse = button(tr("Change…"), "folder");
    row->addWidget(destination_, 1);
    row->addWidget(browse);
    target->body->addLayout(row);
    space_ = text_label({}, "status");
    space_->setObjectName("space");
    target->body->addWidget(space_);
    page->body->addWidget(target);

    import_ = button({}, nullptr, true);
    import_->setObjectName("import");
    in_place_ = button(tr("Use it where it is"));
    in_place_->setObjectName("in_place");
    in_place_->setToolTip(tr("Nothing is copied and the folder is never changed. It has to stay connected."));
    auto* back = button(tr("Choose something else"));
    back->setObjectName("back");
    page->body->addLayout(button_row({import_, in_place_, back}));
    connect(destination_, &QLineEdit::textChanged, this, &ImportWizard::refresh_space);
    connect(browse, &QPushButton::clicked, this, [this] { pick_folder(this, tr("Destination folder"), destination_->text(), [this](const QString& d) { destination_->setText(d); }); });
    connect(import_, &QPushButton::clicked, this, &ImportWizard::start_import);
    connect(in_place_, &QPushButton::clicked, this, [this] { use_folder(qs(info_.path)); });
    connect(back, &QPushButton::clicked, this, [this] { source_banner_->clear(); go(Source); });
    return page;
}

QWidget* ImportWizard::build_working() {
    auto* page = new Page({});
    auto* card = new Card;
    card->body->setSpacing(14);
    work_title_ = text_label({}, "big");
    bar_ = new QProgressBar;
    bar_->setRange(0, 1000);
    bar_->setTextVisible(false);
    bar_->setAccessibleName(tr("Import progress"));
    auto* row = new QHBoxLayout;
    work_file_ = new QLabel;
    work_file_->setObjectName("status");
    work_file_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    work_percent_ = new QLabel;
    row->addWidget(work_file_, 1);
    row->addWidget(work_percent_);
    card->body->addWidget(work_title_);
    card->body->addWidget(bar_);
    card->body->addLayout(row);
    cancel_ = button(tr("Cancel"));
    cancel_->setObjectName("cancel");
    card->body->addLayout(button_row({cancel_}));
    page->body->addWidget(card);
    connect(cancel_, &QPushButton::clicked, this, &ImportWizard::cancel);
    return page;
}

QWidget* ImportWizard::build_finished() {
    auto* page = new Page({});
    auto* card = new Card;
    card->body->setSpacing(12);
    result_icon_ = new QLabel;
    result_title_ = text_label({}, "big");
    result_title_->setObjectName("result_title");
    result_text_ = text_label({}, "muted");
    result_text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    play_ = button(tr("Play"), "play", true);
    play_->setObjectName("play");
    open_launcher_ = button(tr("Open launcher"));
    open_launcher_->setObjectName("open_launcher");
    retry_ = button(tr("Try again"), nullptr, true);
    retry_->setObjectName("retry");
    other_ = button(tr("Choose something else"));
    logs_ = button(tr("Open log folder"), "folder");
    card->body->addWidget(result_icon_);
    card->body->addWidget(result_title_);
    card->body->addWidget(result_text_);
    active_ = new Choice;
    active_->setObjectName("active_edition");
    active_->setAccessibleName(tr("Edition to play"));
    active_row_ = new QWidget;
    auto* active_layout = new QHBoxLayout(active_row_);
    active_layout->setContentsMargins(0, 0, 0, 0);
    active_layout->setSpacing(12);
    active_layout->addWidget(text_label(tr("Edition to play"), "rowtitle"));
    active_layout->addWidget(active_, 1);
    card->body->addWidget(active_row_);
    card->body->addLayout(button_row({play_, retry_, open_launcher_, other_, logs_}));
    connect(active_, &QComboBox::activated, this, [this](int i) { activate(active_->itemData(i).toULongLong()); });
    page->body->addWidget(card);
    connect(play_, &QPushButton::clicked, this, &ImportWizard::play);
    connect(open_launcher_, &QPushButton::clicked, this, &ImportWizard::closed);
    connect(retry_, &QPushButton::clicked, this, [this] { from_media_ ? open_source(qs(info_.path)) : go(Source); });
    connect(other_, &QPushButton::clicked, this, [this] { source_banner_->clear(); go(Source); });
    connect(logs_, &QPushButton::clicked, this, [this] { open_folder(context_.services.paths.log_file().parent_path()); });
    return page;
}

void ImportWizard::look_for_disc() {
    if (context_.busy()) return;
    set_choosing(false);
    source_banner_->show_message(Tone::Info, tr("Looking for the CD…"));
    run_async(context_, this, context_.services.installer.optical_discs, [this](const std::vector<fs::path>& discs) {
        set_choosing(true);
        if (discs.empty()) return source_banner_->show_message(Tone::Warn, tr("There is no disc in a drive"), tr("Insert the CD, wait until the drive has read it, and try again."));
        open_source(qs(discs.front()));
    });
}

// Quietly in the background: nobody asked for it, so nothing is said when there is no such file.
void ImportWizard::find_media() {
    QtConcurrent::run([find = context_.services.installer.find_media] { return find(); }).then(this, [this](const std::vector<fs::path>& files) {
        for (size_t i = 0; i < std::min<size_t>(4, files.size()); ++i) {
            auto* use = button(tr("Import %1").arg(qs(files[i].filename())), "disc", i == 0);
            use->setObjectName("media");
            use->setToolTip(qs(files[i]));
            media_list_->addWidget(use, 0, Qt::AlignLeft);
            source_buttons_.push_back(use);
            use->setEnabled(!context_.busy());
            connect(use, &QPushButton::clicked, this, [this, file = qs(files[i])] { open_source(file); });
        }
        media_box_->setVisible(!files.empty());
    });
}

void ImportWizard::open_source(const QString& path) {
    if (context_.busy()) return;
    go(Source);
    source_banner_->show_message(Tone::Info, tr("Looking for the game…"), path);
    set_choosing(false);
    progress_ = std::make_shared<SharedProgress>();
    struct Inspected { installer::MediaInfo info; std::vector<installer::Installation> installed; };
    run_async(context_, this, [api = context_.services.installer, file = fp(path), progress = progress_] { return Inspected{api.inspect(file, progress->cancel), api.list()}; }, [this](const Inspected& found) {
        progress_.reset();
        set_choosing(true);
        installed_ = found.installed;
        show_info(found.info);
    });
}

void ImportWizard::show_info(const installer::MediaInfo& info) {
    if (info.code != installer::Error::None && info.code != installer::Error::NoSpace) {
        source_banner_->show_message(Tone::Bad, error_headline(info.code), error_detail(info.code, info.error, info.other_game));
        return go(Source);
    }
    source_banner_->clear();
    info_ = info;
    const bool directory = info.kind == installer::MediaKind::Directory;
    QStringList facts;
    if (!info.title.empty()) facts << QString::fromStdString(info.title);
    if (info.editions.size() <= 1 && !info.version.label.empty()) facts << tr("Edition: %1").arg(edition_name(info.version));
    facts << (directory ? tr("Folder: %1").arg(qs(info.path)) : info.file_size ? tr("File: %1 (%2)").arg(qs(info.path.filename()), human_size(info.file_size)) : tr("Disc: %1").arg(qs(info.path)));
    if (info.chain.size() > 1) {
        QStringList chain;
        for (const auto& c : info.chain) chain << QString::fromStdString(c);
        facts << tr("The game is inside: %1").arg(chain.join(" → "));
    }
    if (!info.format.empty()) facts << tr("Format: %1").arg(QString::fromStdString(info.format));
    if (info.editions.size() <= 1 && !info.languages.empty()) {
        QStringList languages;
        for (const auto& l : info.languages) languages << tr(l.c_str()); // known names have translations, see edition_name()
        facts << tr("Language: %1").arg(languages.join(", "));
    }
    check_facts_->setText(facts.join('\n'));
    if (info.code == installer::Error::NoSpace) check_banner_->show_message(Tone::Bad, error_headline(info.code), QString::fromStdString(info.error));
    else {
        QStringList notes;
        if (directory) notes << tr("Import it, or use the folder where it is.");
        for (const auto& w : info.warnings) notes << QString::fromStdString(w);
        const int count = int(info.editions.size());
        check_banner_->show_message(info.warnings.empty() ? Tone::Good : Tone::Warn, count > 1 ? tr("AirXonix, in %n editions", nullptr, count) : tr("This is AirXonix"), notes.join('\n'));
    }

    clear_layout(editions_);
    edition_boxes_.clear();
    editions_card_->setVisible(info.editions.size() > 1);
    copy_saves_->setChecked(false);
    if (info.editions.size() > 1) {
        // Ticked at first: the edition in the language of the launcher, else the English one, else the first.
        const auto speaks = [&](const QString& code) { return std::ranges::find_if(info.editions, [&](const auto& e) { return QString::fromStdString(e.version.id).endsWith('-' + code); }); };
        auto best = speaks(QLocale().name().section('_', 0, 0));
        if (best == info.editions.end()) best = speaks("en");
        if (best == info.editions.end()) best = info.editions.begin();
        for (auto e = info.editions.begin(); e != info.editions.end(); ++e) {
            QStringList detail{tr("about %1").arg(human_size(e->installed_bytes))};
            if (!e->version.supported) detail << tr("not a known edition");
            if (std::ranges::any_of(installed_, [&](const auto& i) { return i.managed && i.version.exe_sha256 == e->version.exe_sha256; })) detail << tr("already imported; importing again restores changed files");
            auto* box = new CheckRow(edition_name(e->version), detail.join(" – "));
            box->setObjectName("edition");
            box->setChecked(e == best);
            connect(box, &QAbstractButton::toggled, this, &ImportWizard::refresh_choice);
            edition_boxes_.push_back(box);
            editions_->addWidget(box);
        }
    }
    in_place_->setVisible(directory && info.editions.size() <= 1);
    refresh_choice();
    go(Check);
    if (edition_boxes_.empty()) import_->setFocus(); else edition_boxes_.front()->setFocus();
}

std::vector<installer::Edition> ImportWizard::chosen_editions() const {
    if (edition_boxes_.empty()) return info_.editions;
    std::vector<installer::Edition> out;
    for (size_t i = 0; i < edition_boxes_.size(); ++i) if (edition_boxes_[i]->isChecked()) out.push_back(info_.editions[i]);
    return out;
}

void ImportWizard::refresh_choice() {
    const auto chosen = chosen_editions();
    import_->setText(chosen.size() > 1 ? tr("Import %n editions", nullptr, int(chosen.size())) : tr("Import game"));
    const bool one_with_saves = chosen.size() == 1 && !chosen.front().saves.empty();
    saves_card_->setVisible(one_with_saves);
    if (!one_with_saves) copy_saves_->setChecked(false);
    saves_text_->setText(tr("They go into the profile “%1”. If it already has some, they are backed up first.").arg(QString::fromStdString(context_.settings.get().profile)));
    refresh_space();
}

fs::path ImportWizard::destination() const { return fp(destination_->text().trimmed()); }

void ImportWizard::refresh_space() {
    const auto available = free_space(destination());
    const auto chosen = chosen_editions();
    // The editions are imported one after the other, so what each unpacks only for the moment is needed once.
    uint64_t installed = 0, temporary = 0;
    for (const auto& e : chosen) {
        installed += e.installed_bytes;
        temporary = std::max(temporary, e.required_bytes - std::min(e.installed_bytes, e.required_bytes));
    }
    const uint64_t needed = edition_boxes_.empty() ? info_.required_bytes : installed + temporary;
    const bool absolute = destination().is_absolute(), enough = available && *available >= needed;
    if (chosen.empty()) space_->setText(tr("Choose at least one edition."));
    else if (!absolute) space_->setText(tr("Enter a full path that starts with /."));
    else if (!available) space_->setText(tr("The free space of this folder cannot be read."));
    else space_->setText(tr("The game takes about %1. Needed during the import: %2. Free: %3.").arg(human_size(installed), human_size(needed), human_size(*available)) + (enough ? QString() : " " + tr("Choose a folder on a drive with more space.")));
    space_->setStyleSheet(absolute && enough && !chosen.empty() ? QString() : QString("color: %1; font-weight: 600;").arg(theme().bad.name()));
    import_->setEnabled(absolute && enough && !chosen.empty() && info_.code == installer::Error::None);
}

void ImportWizard::start_import() {
    const auto chosen = chosen_editions();
    if (context_.busy() || chosen.empty()) return;
    working_on_.clear();
    for (const auto& e : chosen) working_on_.push_back(edition_name(e.version));
    progress_ = std::make_shared<SharedProgress>();
    cancel_->setEnabled(true);
    cancel_->setText(tr("Cancel"));
    poll_progress();
    go(Working);
    cancel_->setFocus();
    poll_.start();
    from_media_ = true;
    const fs::path root = destination() == context_.services.paths.installs() ? fs::path() : destination();
    // An edition that is already in the destination is refreshed from the medium instead: only what differs is replaced.
    std::vector<std::optional<installer::Installation>> present;
    for (const auto& e : chosen) {
        const auto same = std::ranges::find_if(installed_, [&](const auto& i) { return i.managed && i.version.exe_sha256 == e.version.exe_sha256 && i.game_dir.parent_path() == destination(); });
        present.push_back(same == installed_.end() ? std::nullopt : std::optional(*same));
    }
    run_async(context_, this, [api = context_.services.installer, source = info_.path, root, progress = progress_, chosen, present, names = working_on_, with_saves = copy_saves_->isChecked(), profiles = context_.profiles, profile = context_.settings.get().profile] {
        Outcomes all;
        const auto report = [&](const installer::Progress& p) { progress->set(p); };
        for (size_t i = 0; i < chosen.size() && !progress->cancel; ++i) {
            progress->part = int(i);
            auto result = present[i] ? api.repair(*present[i], source, report, progress->cancel) : api.import_media(source, root, report, progress->cancel, chosen[i].id);
            if (result.error == installer::Error::Cancelled) break;
            all.editions.push_back({names[i], std::move(result)});
        }
        all.cancelled = progress->cancel;
        if (with_saves && !all.cancelled && all.editions.front().result.installation) {
            ProfileResult copied;
            const auto r = api.with_saves(source, chosen.front().id, [&](const fs::path& dir) { copied = profiles.import_original(dir, profile); }, progress->cancel);
            all.saves_copied = copied.copied.size();
            if (!r) all.saves_problem = r.message;
            else if (!copied) all.saves_problem = copied.detail;
        }
        return all;
    }, [this](const Outcomes& all) {
        poll_.stop();
        progress_.reset();
        if (all.editions.empty()) {
            check_banner_->show_message(Tone::Info, error_headline(installer::Error::Cancelled), tr("The game was not imported."));
            refresh_space();
            go(Check);
            return;
        }
        show_outcomes(all);
    });
}

void ImportWizard::cancel() {
    if (!progress_) return;
    progress_->cancel = true;
    cancel_->setEnabled(false);
    cancel_->setText(tr("Cancelling…"));
}

void ImportWizard::poll_progress() {
    if (!progress_) return;
    const auto p = progress_->get();
    static const char* const kStages[] = {QT_TR_NOOP("Reading your file"), QT_TR_NOOP("Checking free space"), QT_TR_NOOP("Unpacking the game"),
                                          QT_TR_NOOP("Verifying every file"), QT_TR_NOOP("Finishing"), QT_TR_NOOP("Done")};
    const int parts = int(working_on_.size()), part = progress_->part;
    const double fraction = (part + p.fraction) / parts;
    work_title_->setText(parts > 1 ? tr("%1 of %2: %3").arg(part + 1).arg(parts).arg(working_on_[size_t(part)]) + "\n" + tr(kStages[int(p.stage)]) : tr(kStages[int(p.stage)]));
    bar_->setValue(int(fraction * 1000));
    work_percent_->setText(tr("%1%", "percent").arg(int(fraction * 100)));
    work_file_->setText(work_file_->fontMetrics().elidedText(QString::fromStdString(p.current_file), Qt::ElideMiddle, std::max(60, work_file_->width())));
}

void ImportWizard::use_folder(const QString& dir) {
    if (context_.busy()) return;
    source_banner_->show_message(Tone::Info, tr("Checking the folder…"), dir);
    set_choosing(false);
    from_media_ = false;
    run_async(context_, this, [add = context_.services.installer.register_directory, path = fp(dir)] { return add(path); }, [this](const installer::Result& result) {
        set_choosing(true);
        if (result) { source_banner_->clear(); return show_outcomes({{{edition_name(result.installation->version), result}}, {}, 0, false}); }
        go(Source);
        source_banner_->show_message(Tone::Bad, error_headline(result.error), error_detail(result.error, result.message));
    });
}

void ImportWizard::open_paths(const QStringList& paths) {
    for (const auto& path : paths)
        if (kMediaExtensions.contains(QFileInfo(path).suffix(), Qt::CaseInsensitive)) return open_source(path);
    for (const auto& path : paths)
        if (QFileInfo(path).isDir()) return open_source(path);
    source_banner_->show_message(Tone::Bad, tr("That file cannot contain the game"), tr("Drop a disc image, an archive, the installer, or a folder with the installed game."));
}

void ImportWizard::search_computer() {
    if (context_.busy()) return;
    clear_layout(found_);
    found_->addWidget(text_label(tr("Searching…"), "muted"));
    set_choosing(false);
    run_async(context_, this, [api = context_.services.installer] {
        auto all = api.list();
        for (auto& e : api.detect_external())
            if (std::ranges::none_of(all, [&](const auto& known) { return known.game_dir == e.game_dir; })) all.push_back(std::move(e));
        return all;
    }, [this](const std::vector<installer::Installation>& all) {
        set_choosing(true);
        clear_layout(found_);
        if (all.empty()) found_->addWidget(text_label(tr("No copy of the game was found."), "muted"));
        for (const auto& i : all) {
            auto* use = button(tr("Use %1 in %2").arg(edition_name(i.version), qs(i.game_dir)));
            use->setObjectName("found");
            found_->addWidget(use, 0, Qt::AlignLeft);
            connect(use, &QPushButton::clicked, this, [this, i] { i.managed ? use_folder(qs(i.game_dir)) : open_source(qs(i.game_dir)); });
        }
    });
}

void ImportWizard::show_outcomes(const Outcomes& all) {
    outcomes_ = all.editions;
    active_->clear();
    QStringList failed;
    for (size_t i = 0; i < outcomes_.size(); ++i) {
        const auto& [name, r] = outcomes_[i];
        if (r.installation && (r || r.error == installer::Error::AlreadyImported)) active_->addItem(name, qulonglong(i));
        else failed << name + ": " + error_headline(r.error) + (r.message.empty() ? QString() : " – " + QString::fromStdString(r.message));
    }
    active_row_->setVisible(active_->count() > 1);
    QStringList notes;
    if (active_->count() && !failed.isEmpty()) notes << failed;
    if (all.cancelled) notes << tr("You cancelled the import; the other editions were not imported.");
    if (all.saves_copied) notes << tr("%n saved files copied into the profile “%1”.", nullptr, int(all.saves_copied)).arg(QString::fromStdString(context_.settings.get().profile));
    if (!all.saves_problem.empty()) notes << tr("The saved games were not copied: %1").arg(QString::fromStdString(all.saves_problem));
    notes_ = notes.join('\n');
    go(Finished);
    if (active_->count()) {
        activate(active_->itemData(0).toULongLong());
        return (context_.ready() ? play_ : open_launcher_)->setFocus();
    }

    const auto& r = outcomes_.front().result;
    const bool same = std::ranges::all_of(outcomes_, [&](const Outcome& o) { return o.result.error == r.error && o.result.message == r.message; }); // one reason for all is said once
    result_icon_->setPixmap(icon("warning", theme().bad).pixmap(QSize(52, 52), devicePixelRatioF()));
    result_title_->setText(same ? error_headline(r.error) : tr("No edition could be imported"));
    result_text_->setText(same ? error_detail(r.error, r.message) : failed.join('\n'));
    for (auto* b : {retry_, other_, logs_}) b->show();
    for (auto* b : {play_, open_launcher_}) b->hide();
    mark_step(Working); // the import step is where it stopped
    retry_->setFocus();
}

void ImportWizard::activate(size_t index) {
    const auto& r = outcomes_[index].result;
    const auto& installation = *r.installation;
    context_.use_installation(installation);
    const bool ok = context_.ready(), silent = ok && !has_music(installation.game_dir);
    const Tone tone = silent || (ok && !notes_.isEmpty() && std::ranges::any_of(outcomes_, [](const Outcome& o) { return !o.result.installation; })) ? Tone::Warn : ok ? Tone::Good : Tone::Bad;
    result_icon_->setPixmap(icon(tone == Tone::Good ? "check" : "warning", tone_color(tone)).pixmap(QSize(52, 52), devicePixelRatioF()));
    QStringList lines;
    if (ok) {
        result_title_->setText(silent ? tr("Your game is ready, but silent") : r ? tr("Your game is ready") : error_headline(r.error));
        lines << outcomes_[index].name << qs(installation.game_dir);
        if (silent) lines << tr("The music and sounds are not in this copy. Import the original medium to get them.");
        if (r && !r.message.empty()) lines << QString::fromStdString(r.message);
    } else {
        const bool damaged = context_.state.condition() == Condition::Damaged;
        result_title_->setText(damaged ? error_headline(installer::Error::InvalidData) : tr("This version of the game is not supported"));
        lines << qs(installation.game_dir) << (!damaged ? tr("Supported are the known editions of AirXonix 1.37.") : installation.managed ? tr("Open the launcher and choose Repair to restore the files.") : tr("Import the original medium to get a complete copy."));
    }
    if (!notes_.isEmpty()) lines << notes_;
    result_text_->setText(lines.join('\n'));
    play_->setVisible(ok);
    open_launcher_->show();
    retry_->hide();
    other_->setVisible(!ok);
    logs_->setVisible(!ok);
    if (!ok) mark_step(Working);
}

void ImportWizard::dragEnterEvent(QDragEnterEvent* e) {
    if (step() > Check || context_.busy() || dropped_paths(e->mimeData()).isEmpty()) return;
    e->acceptProposedAction();
    drop_zone_->setStyleSheet(QString("QFrame#drop { background: %1; border: 3px solid %2; border-radius: 12px; }").arg(theme().raised.name(), theme().accent.name()));
}
void ImportWizard::dragLeaveEvent(QDragLeaveEvent*) {
    drop_zone_->setStyleSheet(QString("QFrame#drop { background: %1; border: 3px dashed %2; border-radius: 12px; }").arg(theme().surface.name(), theme().control.name()));
}
void ImportWizard::dropEvent(QDropEvent* e) {
    dragLeaveEvent(nullptr);
    e->acceptProposedAction();
    open_paths(dropped_paths(e->mimeData()));
}
} // namespace airxonix::launcher
