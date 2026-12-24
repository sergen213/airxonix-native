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
#include <QSpinBox>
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
const char* const kLevelFiles = "Levels (*.axxlevel);;Level packages (*.axxpack)";
constexpr double kOriginalSecond = 1.024; // the panel counts in 1024 ms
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
        connect(&project, &Project::catalog_changed, this, [this] { panel_->set_catalog(project.catalog()); refresh(); });
        connect(&project, &Project::running_changed, this, [this] { refresh(); });
        connect(&document_, &LevelDocument::changed, this, [this] { refresh(); });
        connect(canvas_, &LevelCanvas::selection_changed, this, [this] { show_selection(); });
        connect(canvas_, &LevelCanvas::refused, this, &Page::status);
        connect(canvas_, &MapView::hovered, this, &Page::status);
        connect(problems_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* i) {
            if (i->data(0, kPath).isValid()) canvas_->show_point({i->data(0, kPath).toFloat(), i->data(0, kPath + 1).toFloat()});
        });
        list_files();
        refresh();
    }
    bool open(const QString& file, QString& error) override {
        const fs::path path = file.toStdString();
        std::string e;
        std::optional<CustomLevel> level;
        fs::path from;
        if (path.extension() == ".axxpack") {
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
        pack->setToolTip("Puts levels into one *.axxpack file. It holds only your own work, no part of the game.");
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
            {Tool::Select, "Select", "Click an object to move it, drag the blue dot of a ball to turn it, drag over cells to select an area", QKeySequence("V")},
            {Tool::Fill, "Fill", "Draw filled ground; the right button opens it again", QKeySequence("F")},
            {Tool::Erase, "Erase", "Open drawn cells, remove balls and obstacles", QKeySequence("E")},
            {Tool::Rectangle, "Square", "Place a square obstacle: press at its centre and drag to its size", QKeySequence("R")},
            {Tool::Circle, "Circle", "Place a round obstacle: press at its centre and drag to its size", QKeySequence("C")},
            {Tool::SoftBall, "Soft ball", "Place a ball; drag on to give its direction", QKeySequence("B")},
            {Tool::HardBall, "Hard ball", "Place a ball that breaks filled ground; drag on to give its direction", QKeySequence("H")},
            {Tool::Start, "Start", "Place the player, on filled ground", QKeySequence("A")},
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
        for (const auto& [name, step] : {std::pair{"Snap to cells", 1.f}, {"Snap to half cells", 0.5f}, {"No snapping", 0.f}}) snap->addItem(name, step);
        snap->setToolTip("Alt while dragging moves freely");
        connect(snap, &QComboBox::currentIndexChanged, this, [this, snap] { canvas_->set_snap(snap->currentData().toFloat()); });
        tool_bar->addWidget(snap);
        auto* brush = new QSpinBox;
        brush->setRange(1, 16);
        brush->setPrefix("Brush ");
        brush->setToolTip("Side of the square that Fill and Erase draw with, in cells");
        connect(brush, &QSpinBox::valueChanged, this, [this](int cells) { canvas_->set_brush(cells); });
        tool_bar->addWidget(brush);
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
        action("Obstacles to cells", {}, [this] { document_.obstacles_to_cells(); })->setToolTip("Turns the obstacles into drawn cells, so that five others fit");
        action("Size of the field…", {}, [this] { frame(); })->setToolTip("Fills the ground outside a smaller field");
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
    void count(QFormLayout* form, const char* name, int8_t LevelRecord::* field, int most, const QString& suffix, const char* help) {
        number(form, name, 0, most, 0, 1, suffix, help, [field](const CustomLevel& l) { return double(l.record.*field); }, [field](CustomLevel& l, double v) { l.record.*field = int8_t(v); });
    }
    QDoubleSpinBox* selection_box(QFormLayout* form, const char* name, double low, double high, int digits, const QString& suffix) {
        auto* box = new QDoubleSpinBox;
        box->setRange(low, high);
        box->setDecimals(digits);
        box->setSuffix(suffix);
        box->setKeyboardTracking(false);
        form->addRow(name, box);
        connect(box, &QDoubleSpinBox::valueChanged, this, [this] { if (!loading_) change_selection(); });
        return box;
    }
    QWidget* make_properties() {
        auto* inner = new QWidget;
        auto* l = new QVBoxLayout(inner);
        const auto group = [&](const char* title) { auto* box = new QGroupBox(title); auto* f = new QFormLayout(box); l->addWidget(box); return f; };

        QFormLayout* f = group("Selected object");
        selection_ = new QLabel("nothing");
        f->addRow("Object", selection_);
        at_x_ = selection_box(f, "x (from the left)", kPlayerMinimumCell, kPlayerMaximumCell + 1, 2, " cells");
        at_z_ = selection_box(f, "z (from the front)", kPlayerMinimumCell, kPlayerMaximumCell + 1, 2, " cells");
        heading_ = selection_box(f, "Direction", 0, 359.99, 1, "°");
        heading_->setToolTip("0 = to the right, 90 = away from the viewer");
        heading_->setWrapping(true);
        size_ = selection_box(f, "Size", 1, kFieldCells / 2, 0, " cells");
        size_->setToolTip("Radius, or half the side of a square");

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

        f = group("Goal");
        number(f, "Time limit", rules::kMinimumTimeLimit, rules::kMaximumTimeLimit, 0, 5, {}, QString("As the panel counts: one is %1 s. 60 in the original").arg(kOriginalSecond), [](const CustomLevel& c) { return double(c.time_limit); }, [](CustomLevel& c, double v) { c.time_limit = int(v); });
        number(f, "Part to capture", 1, 100, 0, 5, " %", "Of what the original would ask for on this ground. The panel counts to 100 for this part", [](const CustomLevel& c) { return double(c.required_percent); }, [](CustomLevel& c, double v) { c.required_percent = int(v); });
        need_ = new QLabel;
        f->addRow("Cells to capture", need_);

        f = group("Balls");
        for (const bool hard : {false, true})
            number(f, hard ? "Hard balls" : "Soft balls", 0, kBallCapacity, 0, 1, {}, hard ? "Break the filled cells they bounce off" : "Balls without a place of their own are put down at random", [hard](const CustomLevel& c) { return double(hard ? c.record.hard_ball_count : c.record.soft_ball_count); },
                [hard](CustomLevel& c, double v) { set_ball_count(c, hard, int(v)); });
        count(f, "Ball speed", &LevelRecord::ball_speed, INT8_MAX, " cells/s", "8 to 18 in the original; the player makes 30");
        f = group("Other enemies");
        count(f, "Mines", &LevelRecord::mine_count, kMineCapacity, {}, "Run on filled ground");
        count(f, "Mine speed", &LevelRecord::mine_speed, INT8_MAX, " cells/s", "8 to 18 in the original");
        count(f, "Chaser speed", &LevelRecord::chaser_speed, INT8_MAX, {}, "Flies after the player. 0 = none, 6 to 14 in the original; 47 is as fast as the player");
        count(f, "Digger speed", &LevelRecord::digger_speed, INT8_MAX, {}, "Opens filled ground, already while the level is shown. 0 = none, 8 to 15 in the original");

        f = group("First bonuses");
        for (size_t kind = 0; kind < kBonusCount; ++kind) {
            constexpr const char* kNames[] = {"Score", "Time", "Life", "Slow", "Accelerator", "Surprise"};
            auto* box = new QDoubleSpinBox;
            box->setRange(0, rules::kMaximumBonusDelay / 1000.0);
            box->setDecimals(1);
            box->setSuffix(" s");
            box->setSpecialValueText("as in the original");
            box->setToolTip("Time from the start of play until it appears for the first time. The place is random");
            box->setKeyboardTracking(false);
            f->addRow(kNames[kind], box);
            connect(box, &QDoubleSpinBox::valueChanged, this, [this, kind](double v) { if (!loading_) document_.edit("Change bonus", [&](CustomLevel& c) { c.first_bonus_delays[kind] = int(std::lround(v * 1000)); }); });
            loaders_.push_back([box, kind](const CustomLevel& c) { box->setValue(c.first_bonus_delays[kind] / 1000.0); });
        }

        f = group("Environment");
        auto* pictures = new QComboBox;
        pictures->addItem("one of twelve by chance");
        for (int i = 1; i <= rules::kEnvironments; ++i) pictures->addItem(QString("set %1").arg(i));
        pictures->setToolTip("Sets of pictures in the player's own copy of the game: background, open and filled ground");
        f->addRow("Pictures", pictures);
        connect(pictures, &QComboBox::activated, this, [this](int i) { document_.edit("Change pictures", [&](CustomLevel& c) { c.environment = i; }); });
        loaders_.push_back([pictures](const CustomLevel& c) { pictures->setCurrentIndex(c.environment); });
        auto* fixed = new QLabel("Fixed by the game: 64 x 64 cells with a filled edge, speed of the player, where mines, digger and chaser come from, places of the bonuses. After a lost life the player comes back at the middle of the near edge.");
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
    void refresh() {
        const CustomLevel& level = document_.level();
        loading_ = true;
        for (const auto& load : loaders_) load(level);
        loading_ = false;
        panel_->set_level(level);
        need_->setText(QString("%1 of %2 open").arg(canvas_->analysis().goal).arg(canvas_->analysis().open_count));
        auto list = validate(level);
        if (copies_original(level, project.catalog()->campaign().records)) list.insert(list.begin(), {Severity::Error, "copy", "The ground is that of an original level. Custom levels must be your own work.", std::nullopt});
        problems_->clear();
        for (const Problem& p : list) {
            auto* row = new QTreeWidgetItem(problems_, {severity_text(p.severity), text(p.text)});
            row->setForeground(0, severity_colour(p.severity));
            if (p.where) { row->setData(0, kPath, p.where->x); row->setData(0, kPath + 1, p.where->z); }
        }
        good_ = playable(list);
        if (list.empty()) (new QTreeWidgetItem(problems_, {"Good", "Ready to play: nothing blocks the way, everything has room."}))->setForeground(0, QColor(60, 160, 80));
        const bool ready = good_ && !project.catalog()->campaign().empty() && !project.running();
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
        const auto list = obstacles_of(document_.level().record);
        const bool ball = p && o.kind == ObjectKind::Ball, obstacle = p && o.kind == ObjectKind::Obstacle;
        selection_->setText(area ? QString("area of %1 x %2 cells").arg(area->width()).arg(area->height()) : ball ? QString("%1 ball").arg(document_.level().ball_starts[size_t(o.index)].hard ? "hard" : "soft")
            : obstacle ? QString("%1 %2").arg(list[size_t(o.index)].shape == ObstacleShape::Circle ? "circle" : "square").arg(o.index + 1) : p ? QString("start of the player") : QString("nothing"));
        for (QDoubleSpinBox* b : {at_x_, at_z_}) b->setEnabled(p.has_value());
        heading_->setEnabled(ball);
        size_->setEnabled(obstacle);
        if (p) { at_x_->setValue(p->x); at_z_->setValue(p->z); }
        if (ball) heading_->setValue(document_.level().ball_starts[size_t(o.index)].heading);
        if (obstacle) size_->setValue(list[size_t(o.index)].half_size);
        loading_ = false;
    }
    void change_selection() {
        const ObjectRef o = canvas_->selected();
        const int stroke = document_.new_stroke();
        document_.move(o, {float(at_x_->value()), float(at_z_->value())}, stroke);
        if (o.kind == ObjectKind::Ball) document_.turn_ball(o.index, float(heading_->value()), stroke);
        if (o.kind == ObjectKind::Obstacle) {
            Obstacle now = obstacles_of(document_.level().record)[size_t(o.index)];
            now.half_size = int(size_->value());
            document_.change_obstacle(o.index, now, stroke);
        }
        show_selection();
    }
    void frame() {
        QDialog dialog(this);
        dialog.setWindowTitle("Size of the field");
        auto* form = new QFormLayout(&dialog);
        QSpinBox* sides[2];
        for (int i = 0; i < 2; ++i) {
            sides[i] = new QSpinBox;
            sides[i]->setRange(8, kFieldCells - 2);
            sides[i]->setSingleStep(2);
            sides[i]->setValue(kFieldCells - 2);
            sides[i]->setSuffix(" cells");
            form->addRow(i ? "Depth" : "Width", sides[i]);
        }
        form->addRow(new QLabel("The game's field always has 64 x 64 cells. The ground outside the size chosen here is filled."));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted) document_.frame(sides[0]->value(), sides[1]->value());
    }
    void list_files() {
        files_->clear();
        std::error_code ec;
        std::vector<fs::path> found;
        for (fs::directory_iterator it(project.level_dir(), ec), end; !ec && it != end && found.size() < 2000; it.increment(ec))
            if (it->path().extension() == ".axxlevel" || it->path().extension() == ".axxpack") found.push_back(it->path());
        std::ranges::sort(found);
        for (const fs::path& p : found) {
            std::string e;
            const auto level = load_level(p, e);
            auto* row = new QListWidgetItem(level ? text(p.extension() == ".axxpack" ? p.filename().string() : level->name) : path_text(p.filename()) + " (damaged)", files_);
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
            QString f = QFileDialog::getSaveFileName(this, "Save level", path_text(path.empty() ? proposed(".axxlevel") : path), "Levels (*.axxlevel)");
            if (f.isEmpty()) return false;
            if (!f.endsWith(".axxlevel")) f += ".axxlevel";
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
            if (!files_->item(i)->data(kPath).toString().endsWith(".axxlevel")) continue;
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
            if (!e.empty()) { QMessageBox::warning(this, "Not packaged", text(e)); return; }
            pack.levels.push_back(std::move(*level));
        }
        QString f = QFileDialog::getSaveFileName(this, "Save package", path_text(project.level_dir() / (pack.name + ".axxpack")), "Level packages (*.axxpack)");
        if (f.isEmpty()) return;
        if (!f.endsWith(".axxpack")) f += ".axxpack";
        std::string e;
        if (!save_pack(pack, f.toStdString(), project.catalog()->campaign().records, e)) { QMessageBox::warning(this, "Not packaged", text(e)); return; }
        Q_EMIT status(QString("Packaged %1 levels into %2").arg(pack.levels.size()).arg(f));
        list_files();
    }

    // ---- trying it out -------------------------------------------------------------------------------
    std::optional<QString> temporary_copy() { // what is on the screen, saved or not
        const QString f = project.scratch("playtest.axxlevel");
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
        project.run_game({"--level", *file, "--stand-still", "--steps", "125", "--frame", "0:" + picture}, this, [this, picture](const QString& error, const QString& output) {
            const QImage image(picture);
            if (!error.isEmpty() || image.isNull() || !output.contains("\"custom\":true")) { Q_EMIT status(error.isEmpty() ? "The game did not show the level." : error); return; }
            Q_EMIT status("The game loaded and started the level.");
            auto* view = new PictureView;
            view->set_picture(image.convertToFormat(QImage::Format_RGBA8888));
            auto* dialog = new QDialog(this);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->setWindowTitle("In the original game, at the first step of play");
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
    QDoubleSpinBox *at_x_, *at_z_, *heading_, *size_;
    QAction *undo_, *redo_, *check_, *playtest_;
    std::vector<std::function<void(const CustomLevel&)>> loaders_;
    bool loading_ = false, good_ = false;
};
} // namespace
Page* make_custom_page(Project& p) { return new CustomPage(p); }
} // namespace airxonix::editor
