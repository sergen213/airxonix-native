// The editor for user-made levels, with the browser of the levels in <data>/levels.
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QToolBar>
#include <QTreeWidget>
#include <algorithm>
#include <cmath>
#include "editor/level_canvas.h"
#include "editor/level_panel.h"
#include "editor/pages.h"
#include "editor/widgets.h"

namespace fs = std::filesystem;
namespace airxonix::editor {
namespace {
constexpr int kPath = Qt::UserRole;
const char* const kLevelFiles = "Levels (*.axylevel);;Level packages (*.axypack)";
QString path_text(const fs::path& p) { return QString::fromStdString(p.string()); }

class CustomPage final : public Page {
public:
    explicit CustomPage(Project& p) : Page(p), canvas_(new LevelCanvas(document_)), panel_(new LevelPanel(canvas_)) {
        auto* all = new QSplitter;
        all->addWidget(make_browser());
        auto* middle = new QWidget;
        auto* ml = new QVBoxLayout(middle);
        ml->setContentsMargins(0, 0, 0, 0);
        ml->addWidget(make_tools());
        auto* column = new QSplitter(Qt::Vertical);
        column->addWidget(panel_);
        problems_ = new QTreeWidget;
        problems_->setHeaderLabels({"Check", "Text"});
        problems_->setRootIsDecorated(false);
        problems_->setToolTip("Click to see the place");
        column->addWidget(problems_);
        column->setSizes({640, 110});
        ml->addWidget(column, 1);
        all->addWidget(middle);
        all->addWidget(make_properties());
        all->setSizes({190, 690, 330});
        all->setStretchFactor(1, 1);
        auto* outer = new QVBoxLayout(this);
        outer->addWidget(all);

        panel_->set_catalog(project.catalog());
        panel_->set_layer(kGridLines, true);
        connect(&project, &Project::catalog_changed, this, [this] { panel_->set_catalog(project.catalog()); show_pictures(); refresh(); });
        connect(&project, &Project::running_changed, this, [this] { refresh(); });
        connect(&document_, &LevelDocument::changed, this, [this] { refresh(); });
        connect(canvas_, &LevelCanvas::selection_changed, this, [this] { show_selection(); });
        connect(canvas_, &LevelCanvas::refused, this, &Page::status);
        connect(canvas_, &MapView::hovered, this, &Page::status);
        connect(problems_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* i) {
            if (i->data(0, kPath).isValid()) canvas_->show_point({i->data(0, kPath).toFloat(), i->data(0, kPath + 1).toFloat()});
        });
        list_files();
        show_pictures();
        refresh();
    }
    bool open(const QString& file, QString& error) override {
        const fs::path path = file.toStdString();
        std::string e;
        std::optional<CustomLevel> level;
        fs::path from;
        if (path.extension() == ".axypack") {
            auto pack = load_pack(path, e);
            if (pack && pack->levels.size() > 1 && isVisible()) {
                QStringList names;
                for (size_t i = 0; i < pack->levels.size(); ++i) names << QString("%1. %2").arg(i + 1).arg(text(pack->levels[i].name));
                bool ok = false;
                const QString chosen = QInputDialog::getItem(this, text(pack->name), "Level to open", names, 0, false, &ok);
                if (!ok) return true;
                level = std::move(pack->levels[size_t(names.indexOf(chosen))]);
            } else if (pack) level = std::move(pack->levels.front());
        } else if ((level = load_level(path, e))) from = path; // a level out of a package is a new, unsaved one
        if (!level) { error = QString::fromStdString(e); return false; }
        canvas_->clear_selection();
        document_.reset(std::move(*level), from);
        return true;
    }
    void show_3d() override { panel_->show_3d(); }
    bool may_close() override {
        if (!document_.modified()) return true;
        const auto answer = QMessageBox::question(this, "Unsaved level", QString("Save the changes to “%1”?").arg(text(document_.level().name)), QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        return answer == QMessageBox::Discard || (answer == QMessageBox::Save && save(false));
    }

private:
    // ---- parts of the page ---------------------------------------------------------------------------
    QWidget* make_browser() {
        files_ = new QListWidget;
        auto* fresh = new QPushButton("New level"), *open_button = new QPushButton("Open file…"), *pack = new QPushButton("Package…");
        pack->setToolTip("Puts levels into one *.axypack file. It holds only your own work, no part of the game.");
        auto* w = new QWidget;
        auto* l = new QVBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(new QLabel("My levels"));
        l->addWidget(files_, 1);
        for (QWidget* b : {fresh, open_button, pack}) l->addWidget(b);
        connect(fresh, &QPushButton::clicked, this, [this] { if (may_close()) { canvas_->clear_selection(); document_.reset(CustomLevel::blank()); } });
        connect(open_button, &QPushButton::clicked, this, [this] { const QString f = QFileDialog::getOpenFileName(this, "Open level", path_text(project.level_dir()), kLevelFiles); if (!f.isEmpty()) try_open(f); });
        connect(pack, &QPushButton::clicked, this, [this] { package(); });
        connect(files_, &QListWidget::itemActivated, this, [this](QListWidgetItem* i) { try_open(i->data(kPath).toString()); });
        connect(files_, &QListWidget::itemClicked, this, [this](QListWidgetItem* i) { try_open(i->data(kPath).toString()); });
        return w;
    }
    QWidget* make_tools() {
        auto* tool_bar = new QToolBar; // two rows: together they are wider than the page at its usual size
        auto* bar = new QToolBar;
        auto* both = new QWidget;
        auto* rows = new QVBoxLayout(both);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);
        rows->addWidget(bar);
        rows->addWidget(tool_bar);
        auto* group = new QActionGroup(this);
        const struct { Tool tool; const char *name, *help; QKeySequence key; } tools[] = {
            {Tool::Select, "Select", "Click an object to move it, drag over cells to select an area", QKeySequence("V")},
            {Tool::Wall, "Wall", "Draw wall blocks; the right button removes them", QKeySequence("W")},
            {Tool::Erase, "Erase", "Remove walls and objects", QKeySequence("E")},
            {Tool::Stone, "Stone", "Place a stone", QKeySequence("S")},
            {Tool::Stump, "Stump", "Place a tree stump", QKeySequence("T")},
            {Tool::Fruit, "Fruit", "Give the next fruit a first place", QKeySequence("F")},
            {Tool::Start, "Start", "Place the start of the snake", QKeySequence("A")},
        };
        for (const auto& t : tools) {
            auto* a = tool_bar->addAction(t.name);
            a->setCheckable(true);
            a->setChecked(t.tool == Tool::Select);
            a->setShortcut(t.key);
            a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            a->setToolTip(QString("%1 (%2)").arg(t.help, t.key.toString()));
            addAction(a);
            group->addAction(a);
            connect(a, &QAction::triggered, this, [this, tool = t.tool] { canvas_->set_tool(tool); });
        }
        tool_bar->addSeparator();
        auto* snap = new QComboBox;
        for (const auto& [name, step] : {std::pair{"Snap to cells", rules::kCell}, {"Snap to half cells", rules::kCell / 2}, {"Snap to 0.001", 0.001f}, {"No snapping", 0.f}}) snap->addItem(name, step);
        snap->setCurrentIndex(1);
        snap->setToolTip("Alt while dragging moves freely");
        connect(snap, &QComboBox::currentIndexChanged, this, [this, snap] { canvas_->set_snap(snap->currentData().toFloat()); });
        tool_bar->addWidget(snap);
        const auto action = [&](const char* name, QKeySequence key, auto&& f) {
            auto* a = bar->addAction(name);
            a->setShortcut(key);
            a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            addAction(a);
            connect(a, &QAction::triggered, this, f);
            return a;
        };
        undo_ = action("Undo", QKeySequence::Undo, [this] { document_.undo_stack().undo(); });
        redo_ = action("Redo", QKeySequence::Redo, [this] { document_.undo_stack().redo(); });
        action("Copy", QKeySequence::Copy, [this] { canvas_->copy(); });
        action("Cut", QKeySequence::Cut, [this] { canvas_->copy(); canvas_->delete_selection(); });
        action("Paste", QKeySequence::Paste, [this] { canvas_->paste(); });
        bar->addSeparator();
        action("Save", QKeySequence::Save, [this] { save(false); });
        action("Save as…", QKeySequence::SaveAs, [this] { save(true); });
        bar->addSeparator();
        check_ = action("Check in the game", QKeySequence("F6"), [this] { check_in_game(); });
        check_->setToolTip("Runs the original without window and sound, starts this level in it and shows its picture (F6)");
        playtest_ = action("Playtest", QKeySequence("F5"), [this] { playtest(); });
        playtest_->setToolTip("Starts the game with this level in practice mode (F5)");
        return both;
    }

    using Get = std::function<double(const CustomLevel&)>;
    using Set = std::function<void(CustomLevel&, double)>;
    void number(QFormLayout* form, const QString& name, double low, double high, int digits, double step, const QString& suffix, const QString& help, Get get, Set set) {
        auto* box = new QDoubleSpinBox;
        box->setRange(low, high);
        box->setDecimals(digits);
        box->setSingleStep(step);
        box->setSuffix(suffix);
        box->setToolTip(help);
        box->setKeyboardTracking(false);
        form->addRow(name, box);
        connect(box, &QDoubleSpinBox::valueChanged, this, [this, name, set](double v) { if (!loading_) document_.edit("Change " + name.toLower(), [&](CustomLevel& l) { set(l, v); }); });
        loaders_.push_back([box, get](const CustomLevel& l) { box->setValue(get(l)); });
    }
    void count(QFormLayout* form, const char* name, uint32_t LevelRecord::* field, uint32_t most, const char* help = "") {
        number(form, name, 0, most, 0, 1, {}, help, [field](const CustomLevel& l) { return double(l.record.*field); }, [field](CustomLevel& l, double v) { l.record.*field = uint32_t(v); });
    }
    QWidget* make_properties() {
        auto* inner = new QWidget;
        auto* l = new QVBoxLayout(inner);
        const auto group = [&](const char* title) { auto* box = new QGroupBox(title); auto* f = new QFormLayout(box); l->addWidget(box); return f; };

        QFormLayout* f = group("Selected object");
        selection_ = new QLabel("nothing");
        f->addRow("Object", selection_);
        for (QDoubleSpinBox** box : {&at_x_, &at_z_}) {
            *box = new QDoubleSpinBox;
            (*box)->setRange(0.3, 0.7);
            (*box)->setDecimals(4);
            (*box)->setSingleStep(0.001);
            (*box)->setKeyboardTracking(false);
            f->addRow(box == &at_x_ ? "x (west to east)" : "z (entrance to exit)", *box);
            connect(*box, &QDoubleSpinBox::valueChanged, this, [this] { if (!loading_) document_.move(canvas_->selected(), {float(at_x_->value()), float(at_z_->value())}, -1); });
        }

        f = group("Level");
        const auto line = [&](const char* name, std::string CustomLevel::* field) {
            auto* edit = new QLineEdit;
            edit->setMaxLength(200);
            f->addRow(name, edit);
            connect(edit, &QLineEdit::editingFinished, this, [this, edit, name, field] { if (!loading_) document_.edit(QString("Change %1").arg(QString(name).toLower()), [&](CustomLevel& level) { level.*field = edit->text().toStdString(); }); });
            loaders_.push_back([edit, field](const CustomLevel& level) { const QString t = text(level.*field); if (edit->text() != t) edit->setText(t); });
        };
        line("Name", &CustomLevel::name);
        line("Author", &CustomLevel::author);
        line("Description", &CustomLevel::description);
        auto* camera = new QComboBox;
        camera->addItems({"Close (Stroll, Thicket, Rainforest)", "Distant (Park, Woodlot, Jungle)"});
        camera->setToolTip("A note for players: the mode chosen in the game's own menu decides");
        f->addRow("Made for camera", camera);
        connect(camera, &QComboBox::activated, this, [this](int i) { document_.edit("Change camera", [&](CustomLevel& level) { level.distant_camera = i; }); });
        loaders_.push_back([camera](const CustomLevel& level) { camera->setCurrentIndex(level.distant_camera); });

        f = group("Start and goal");
        number(f, "Heading", 0, 359, 0, 15, "°", "0 = east, 90 = towards the exit", [](const CustomLevel& c) { return c.start_heading; }, [](CustomLevel& c, double v) { c.start_heading = float(v); });
        number(f, "Length at start", 0.04, 1, 2, 0.02, {}, "0.04 in the original; a fruit adds 0.02", [](const CustomLevel& c) { return c.start_length; }, [](CustomLevel& c, double v) { c.start_length = float(v); });
        number(f, "Required length", 0, rules::kMaxRequiredLength / 10.0, 1, 0.1, {}, "Beyond this length the courier brings the key", [](const CustomLevel& c) { return c.record.requiredLength / 10.0; }, [](CustomLevel& c, double v) { c.record.requiredLength = int32_t(std::lround(v * 10)); });
        need_ = new QLabel;
        f->addRow("Fruit needed", need_);
        number(f, "Time limit", 20, double(rules::kTimeLimit), 1, 5, " s", "The original's limit is the longest possible", [](const CustomLevel& c) { return double(c.time_limit); }, [](CustomLevel& c, double v) { c.time_limit = v > 110.5 ? rules::kTimeLimit : float(v); });
        number(f, "Key speed", 0, 20, 0, 1, {}, "0 = lies still, 6 = as fast as the cruising snake", [](const CustomLevel& c) { return c.record.keyCrawlSpeed; }, [](CustomLevel& c, double v) { c.record.keyCrawlSpeed = int32_t(v); });
        auto* bonus = new QComboBox;
        bonus->addItems({"None", "Life", "Time", "Score"});
        f->addRow("Bonus", bonus);
        connect(bonus, &QComboBox::activated, this, [this](int i) { document_.edit("Change bonus", [&](CustomLevel& c) { c.record.bonusKind = uint32_t(i); }); });
        loaders_.push_back([bonus](const CustomLevel& c) { bonus->setCurrentIndex(int(std::min<uint32_t>(c.record.bonusKind, 3))); });
        number(f, "Bonus speed", 0, 20, 0, 1, {}, "", [](const CustomLevel& c) { return c.record.bonusCrawlSpeed; }, [](CustomLevel& c, double v) { c.record.bonusCrawlSpeed = int32_t(v); });

        f = group("Fruit");
        count(f, "Apples", &LevelRecord::appleCount, 38);
        count(f, "Cherries", &LevelRecord::cherryCount, 38);
        count(f, "Mushrooms", &LevelRecord::mushroomCount, 38);
        f = group("Creatures");
        count(f, "Forest monsters", &LevelRecord::monsterCount, rules::kMaxMonsters, "Catch the snake near the forest, everywhere after dusk");
        count(f, "Wasps", &LevelRecord::waspCount, rules::kMaxWasps, "Sting the nose: the snake gets shorter");
        count(f, "Thieves", &LevelRecord::thiefCount, rules::kMaxThieves, "Flies that destroy fruit");
        count(f, "Spiders", &LevelRecord::spiderCount, rules::kMaxSpiders, "Hang on threads and jump at the nose");
        count(f, "Beetles", &LevelRecord::beetleCount, rules::kMaxBeetles, "Wait at the edge and lunge");
        count(f, "Butterflies", &LevelRecord::butterflyCount, rules::kMaxButterflies, "Decoration");

        f = group("Environment and light");
        for (const TextureSlot& s : texture_slots()) {
            auto* box = new QComboBox;
            QString name = s.field;
            name[0] = name[0].toUpper();
            f->addRow(name, box);
            connect(box, &QComboBox::activated, this, [this, name, value = s.value](int i) { document_.edit("Change " + name.toLower(), [&](CustomLevel& c) { c.record.*value = uint32_t(i); }); });
            loaders_.push_back([box, value = s.value](const CustomLevel& c) { box->setCurrentIndex(int(c.record.*value)); });
            pictures_.emplace_back(&s, box);
        }
        auto* storm = new QCheckBox("Thunderstorm: blue-less light, lightning and thunder");
        f->addRow(storm);
        connect(storm, &QCheckBox::clicked, this, [this](bool on) { document_.edit("Change weather", [&](CustomLevel& c) { c.record.thunderstorm = on; }); });
        loaders_.push_back([storm](const CustomLevel& c) { storm->setChecked(c.record.thunderstorm != 0); });
        auto* fixed = new QLabel("Fixed by the game: size of the field, the exit in the north, the snake's speed, places of the creatures. The courier drops the key at a random free place.");
        fixed->setWordWrap(true);
        l->addWidget(fixed);
        l->addStretch(1);
        auto* scroll = new QScrollArea;
        scroll->setWidget(inner);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setMinimumWidth(inner->minimumSizeHint().width() + 24);
        return scroll;
    }

    // ---- keeping the page up to date -----------------------------------------------------------------
    void show_pictures() { // the names and small previews of the user's own textures
        const auto c = project.catalog();
        for (auto& [slot, box] : pictures_) {
            const QSignalBlocker quiet(box);
            const int kept = box->currentIndex();
            box->clear();
            for (uint32_t i = 0; i < slot->count; ++i) {
                QIcon icon;
                std::string error;
                if (c->texture_names())
                    if (const auto* item = c->find("texture/" + ((*c->texture_names()).*slot->names)[i]))
                        if (const auto p = c->picture(*item, error)) icon = QPixmap::fromImage(to_image(*p)).scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                box->addItem(icon, QString("Picture %1").arg(i + 1));
            }
            box->setCurrentIndex(std::max(kept, 0));
        }
    }
    void refresh() {
        const CustomLevel& level = document_.level();
        loading_ = true;
        for (const auto& load : loaders_) load(level);
        loading_ = false;
        need_->setText(QString::number(fruits_needed(level.record.requiredLength, level.start_length)));
        panel_->set_level(level);
        auto list = validate(level);
        if (copies_original(level.record, project.catalog()->records())) list.insert(list.begin(), {Severity::Error, "copy", "Walls, stones and stumps are those of an original level. Custom levels must be your own work.", std::nullopt});
        problems_->clear();
        for (const Problem& p : list) {
            auto* row = new QTreeWidgetItem(problems_, {severity_text(p.severity), text(p.text)});
            row->setForeground(0, severity_colour(p.severity));
            if (p.where) { row->setData(0, kPath, p.where->x); row->setData(0, kPath + 1, p.where->z); }
        }
        good_ = playable(list);
        if (list.empty()) (new QTreeWidgetItem(problems_, {"Good", "Ready to play: nothing blocks the way, everything has room."}))->setForeground(0, QColor(60, 160, 80));
        const bool ready = good_ && !project.catalog()->records().empty() && !project.running();
        check_->setEnabled(ready);
        playtest_->setEnabled(ready);
        undo_->setEnabled(document_.undo_stack().canUndo());
        redo_->setEnabled(document_.undo_stack().canRedo());
        undo_->setToolTip("Undo " + document_.undo_stack().undoText().toLower());
        redo_->setToolTip("Redo " + document_.undo_stack().redoText().toLower());
        mark_file();
        show_selection();
    }
    void show_selection() {
        const ObjectRef o = canvas_->selected();
        const auto p = document_.position(o);
        loading_ = true;
        const auto area = canvas_->area();
        const char* names[] = {"nothing", "stone", "stump", "fruit", "start"};
        selection_->setText(area ? QString("area of %1 x %2 cells").arg(area->width()).arg(area->height()) : p && o.kind != ObjectKind::Start ? QString("%1 %2").arg(names[size_t(o.kind)]).arg(o.index + 1) : QString(names[size_t(o.kind)]));
        for (QDoubleSpinBox* b : {at_x_, at_z_}) b->setEnabled(p.has_value());
        if (p) { at_x_->setValue(p->x); at_z_->setValue(p->z); }
        loading_ = false;
    }
    void list_files() {
        files_->clear();
        std::error_code ec;
        std::vector<fs::path> found;
        for (fs::directory_iterator it(project.level_dir(), ec), end; !ec && it != end && found.size() < 2000; it.increment(ec))
            if (it->path().extension() == ".axylevel" || it->path().extension() == ".axypack") found.push_back(it->path());
        std::ranges::sort(found);
        for (const fs::path& p : found) {
            std::string e;
            const auto level = load_level(p, e);
            auto* row = new QListWidgetItem(level ? text(p.extension() == ".axypack" ? p.filename().string() : level->name) : path_text(p.filename()) + " (damaged)", files_);
            row->setToolTip(level ? path_text(p) : text(e));
            row->setData(kPath, path_text(p));
        }
        mark_file();
    }
    void mark_file() {
        const QSignalBlocker quiet(files_);
        files_->setCurrentRow(-1);
        for (int i = 0; i < files_->count(); ++i) if (!document_.path().empty() && files_->item(i)->data(kPath).toString() == path_text(document_.path())) files_->setCurrentRow(i);
    }
    void try_open(const QString& file) {
        QString error;
        if (!may_close()) { mark_file(); return; }
        if (!open(file, error)) Q_EMIT status(error);
    }

    // ---- files ---------------------------------------------------------------------------------------
    fs::path proposed(const char* extension) const {
        std::string s;
        for (const char c : document_.level().name) s += std::isalnum(uint8_t(c)) || uint8_t(c) >= 0x80 || c == ' ' || c == '-' ? c : '_';
        return project.level_dir() / ((s.empty() ? "level" : s) + extension);
    }
    bool save(bool ask) {
        std::error_code ec;
        fs::create_directories(project.level_dir(), ec);
        fs::path path = document_.path();
        if (ask || path.empty()) {
            QString f = QFileDialog::getSaveFileName(this, "Save level", path_text(path.empty() ? proposed(".axylevel") : path), "Levels (*.axylevel)");
            if (f.isEmpty()) return false;
            if (!f.endsWith(".axylevel")) f += ".axylevel";
            path = f.toStdString();
        }
        QString error;
        if (!document_.save(path, error)) { QMessageBox::warning(this, "Not saved", error); return false; }
        Q_EMIT status("Saved " + path_text(path));
        list_files();
        return true;
    }
    void package() {
        QDialog dialog(this);
        dialog.setWindowTitle("Package levels");
        auto* list = new QListWidget;
        for (int i = 0; i < files_->count(); ++i) {
            if (!files_->item(i)->data(kPath).toString().endsWith(".axylevel")) continue;
            auto* row = new QListWidgetItem(files_->item(i)->text(), list);
            row->setData(kPath, files_->item(i)->data(kPath));
            row->setCheckState(files_->item(i) == files_->currentItem() ? Qt::Checked : Qt::Unchecked);
        }
        auto* name = new QLineEdit("My levels"), *author = new QLineEdit(text(document_.level().author));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        auto* form = new QFormLayout(&dialog);
        form->addRow("Name", name);
        form->addRow("Author", author);
        form->addRow(new QLabel("Saved levels to include. Only levels without errors can be packaged."));
        form->addRow(list);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        LevelPack pack{name->text().toStdString(), author->text().toStdString(), {}, {}};
        for (int i = 0; i < list->count(); ++i) {
            if (list->item(i)->checkState() != Qt::Checked) continue;
            std::string e;
            auto level = load_level(list->item(i)->data(kPath).toString().toStdString(), e);
            if (level && !playable(validate(*level))) e = level->name + " has errors";
            if (level && copies_original(level->record, project.catalog()->records())) e = level->name + " is a copy of an original level";
            if (!e.empty()) { QMessageBox::warning(this, "Not packaged", text(e)); return; }
            pack.levels.push_back(std::move(*level));
        }
        QString f = QFileDialog::getSaveFileName(this, "Save package", path_text(project.level_dir() / (pack.name + ".axypack")), "Level packages (*.axypack)");
        if (f.isEmpty()) return;
        if (!f.endsWith(".axypack")) f += ".axypack";
        std::string e;
        if (!save_pack(pack, f.toStdString(), e)) { QMessageBox::warning(this, "Not packaged", text(e)); return; }
        Q_EMIT status(QString("Packaged %1 levels into %2").arg(pack.levels.size()).arg(f));
        list_files();
    }

    // ---- trying it out -------------------------------------------------------------------------------
    std::optional<QString> temporary_copy() { // what is on the screen, saved or not
        const QString f = project.scratch("playtest.axylevel");
        std::string e;
        if (save_level(document_.level(), f.toStdString(), e)) return f;
        Q_EMIT status(text(e));
        return std::nullopt;
    }
    void playtest() {
        const auto file = temporary_copy();
        if (!file) return;
        const auto [program, arguments] = project.playtest_command(file->toStdString());
        if (program.isEmpty() || !QProcess::startDetached(program, arguments)) { Q_EMIT status("airxonix-native cannot be started."); return; }
        Q_EMIT status("Started. Choose any mode: its first level is yours.");
    }
    void check_in_game() {
        const auto file = temporary_copy();
        if (!file) return;
        Q_EMIT status("The game is running in the background…");
        const QString picture = project.scratch("check.ppm");
        const int mode = document_.level().distant_camera ? 3 : 0;
        project.run_game({"--mode", QString::number(mode), "--level", *file, "--steps", "400", "--frame", "250:" + picture}, this, [this, picture](const QString& error, const QString& output) {
            const QImage image(picture);
            if (!error.isEmpty() || image.isNull() || !output.contains("\"custom\":true")) { Q_EMIT status(error.isEmpty() ? "The game did not show the level." : error); return; }
            Q_EMIT status("The game loaded and started the level.");
            auto* view = new PictureView;
            view->set_picture(image.convertToFormat(QImage::Format_RGBA8888));
            auto* dialog = new QDialog(this);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->setWindowTitle("In the original game, 2 seconds after the start");
            (new QVBoxLayout(dialog))->addWidget(view);
            dialog->resize(900, 700);
            dialog->show();
        });
    }

    LevelDocument document_;
    LevelCanvas* canvas_;
    LevelPanel* panel_;
    QListWidget* files_;
    QTreeWidget* problems_;
    QLabel *selection_, *need_;
    QDoubleSpinBox *at_x_, *at_z_;
    QAction *undo_, *redo_, *check_, *playtest_;
    std::vector<std::function<void(const CustomLevel&)>> loaders_;
    std::vector<std::pair<const TextureSlot*, QComboBox*>> pictures_;
    bool loading_ = false, good_ = false;
};
} // namespace
Page* make_custom_page(Project& p) { return new CustomPage(p); }
} // namespace airxonix::editor
