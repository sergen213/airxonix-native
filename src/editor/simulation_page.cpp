// The original's simulation step by step: live from the running game, which can be stopped, stepped and played from here, or from a
// recording. Everything that was received stays available, so one can go back.
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <numbers>
#include <set>
#include "editor/map_view.h"
#include "editor/pages.h"
#include "editor/trace.h"
#include "editor/widgets.h"

namespace airxonix::editor {
namespace {
constexpr int kLineBatch = 400;                    // events shown at most; older ones stay in the recording
constexpr uint64_t kContactSteps = 125;            // how long a contact stays marked
QString number(double v, int digits = 2) { return QString::number(v, 'f', digits); }
QString direction(FieldPoint v) { return v.x == 0 && v.z == 0 ? QString("–") : QString("%1°").arg(std::fmod(std::atan2(double(v.z), double(v.x)) * 180 / std::numbers::pi + 360, 360.0), 0, 'f', 0); }
QColor bonus_colour(size_t kind) { constexpr QRgb kColours[] = {0xffe6c832, 0xff50b4ff, 0xffff5a6e, 0xffa078ff, 0xff5ae678, 0xffffffff}; return kColours[kind]; }

class SimulationPage final : public Page {
public:
    explicit SimulationPage(Project& p) : Page(p), map_(new MapView) {
        live_ = new QPushButton("Start the game");
        live_->setToolTip("Runs your game without window and sound and stops it at the first step of the first level");
        mode_ = new QComboBox;
        mode_->setAccessibleName("Mode");
        level_ = new QPushButton("Original levels");
        level_->setToolTip("Choose a level of your own to be played first");
        auto* open_button = new QPushButton("Open recording…");
        save_ = new QPushButton("Save recording…");
        save_->setToolTip("Recordings show levels of your copy of the game: keep them to yourself");
        source_ = new QLabel("Nothing loaded");
        auto* top = new QHBoxLayout;
        for (QWidget* w : std::initializer_list<QWidget*>{live_, mode_, level_, open_button, save_, source_}) top->addWidget(w);
        top->addStretch(1);

        auto* options = new QHBoxLayout;
        const auto option = [&](const char* name, bool on, bool& field, const char* help) {
            auto* box = new QCheckBox(name);
            box->setChecked(field = on);
            box->setToolTip(help);
            connect(box, &QCheckBox::toggled, this, [this, &field](bool v) { field = v; map_->update(); });
            options->addWidget(box);
        };
        option("Directions", true, directions_, "Where everything goes: the way of 0.4 seconds");
        option("Bonuses", true, bonuses_, "Bonuses on the field, and the places of those still to come");
        option("Contacts", true, contacts_, "Places where something happened in the last second");
        option("Paths", false, paths_, "The way of the balls and the player during the last two seconds");
        auto* regions = new QCheckBox("Regions");
        regions->setToolTip("Connected open ground, one colour each. Those without a ball would be captured now");
        connect(regions, &QCheckBox::toggled, this, [this](bool on) { layer(kRegions, on); });
        auto* grid = new QCheckBox("Grid");
        connect(grid, &QCheckBox::toggled, this, [this](bool on) { layer(kGridLines, on); });
        follow_ = new QCheckBox("Follow the player");
        for (auto* b : {regions, grid, follow_}) options->addWidget(b);
        options->addStretch(1);

        play_ = new QPushButton("Run");
        auto* back = new QPushButton("◀"), *next = new QPushButton("▶");
        back->setToolTip("One step back in the recording (,)");
        next->setToolTip("One step on; at the end of a live game it is made now (.)");
        back->setAccessibleName("Step back");
        next->setAccessibleName("Step on");
        for (auto* b : {back, next}) b->setFixedWidth(36);
        several_ = new QSpinBox;
        several_->setRange(1, 10000);
        several_->setValue(25);
        several_->setAccessibleName("Number of steps");
        auto* many = new QPushButton("Steps");
        many->setToolTip("Go on by this many steps");
        speed_ = new QComboBox;
        for (const auto& [name, factor] : {std::pair{"1/16 speed", 0.0625}, {"1/4 speed", 0.25}, {"1/2 speed", 0.5}, {"Full speed", 1.0}, {"4 x speed", 4.0}}) speed_->addItem(name, factor);
        speed_->setCurrentIndex(3);
        autopilot_ = new QCheckBox("Plays by itself");
        slider_ = new QSlider(Qt::Horizontal);
        step_ = new QLabel;
        step_->setMinimumWidth(fontMetrics().horizontalAdvance("step 000000, 000.00 s"));
        auto* transport = new QHBoxLayout;
        for (QWidget* w : std::initializer_list<QWidget*>{play_, back, next, several_, many, speed_, autopilot_}) transport->addWidget(w);
        transport->addWidget(slider_, 1);
        transport->addWidget(step_);
        hint_ = new QLabel("Click into the field, then steer with the arrow keys.");

        state_ = make_table({"State", "Value"});
        objects_ = make_table({"Object", "x", "z", "Speed", "Direction", "State"});
        events_ = make_table({"Step", "Event", "What happened"});
        events_->setToolTip("Click to go there");
        filter_ = new QComboBox;
        for (const auto& [name, kind] : {std::pair{"All events", ""}, {"Input", "key"}, {"Bounces", "bounce"}, {"Trail", "trail"}, {"Fire", "fire"}, {"Captures", "capture"}, {"Losses of ground", "loss"}, {"Bonuses", "bonus"}, {"Deaths", "death"}, {"Rounds", "round"}}) filter_->addItem(name, QString(kind));
        auto* history = new QWidget;
        auto* hl = new QVBoxLayout(history);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->addWidget(filter_);
        hl->addWidget(events_, 1);
        auto* right = new QSplitter(Qt::Vertical);
        right->addWidget(state_);
        right->addWidget(objects_);
        right->addWidget(history);
        right->setSizes({300, 260, 240});
        auto* left = new QWidget;
        auto* l = new QVBoxLayout(left);
        l->setContentsMargins(0, 0, 0, 0);
        l->addLayout(options);
        l->addWidget(map_, 1);
        l->addWidget(hint_);
        l->addLayout(transport);
        auto* all = new QSplitter;
        all->addWidget(left);
        all->addWidget(right);
        all->setSizes({660, 480});
        all->setStretchFactor(0, 1);
        auto* outer = new QVBoxLayout(this);
        outer->addLayout(top);
        outer->addWidget(all, 1);

        map_->set_layers(kPictures);
        map_->set_overlay([this](QPainter& painter) { paint(painter); });
        map_->installEventFilter(this);
        show_catalog();
        connect(&project, &Project::catalog_changed, this, [this] { show_catalog(); });
        connect(&project, &Project::running_changed, this, [this] { show_controls(); });
        connect(map_, &MapView::hovered, this, &Page::status);
        connect(live_, &QPushButton::clicked, this, [this] { if (process_) project.stop_live(); else start_live(); });
        connect(level_, &QPushButton::clicked, this, [this] { choose_level(); });
        connect(open_button, &QPushButton::clicked, this, [this] {
            const QString file = QFileDialog::getOpenFileName(this, "Open recording", {}, "Recordings (*.axxtrace)");
            QString error;
            if (!file.isEmpty() && !open(file, error)) Q_EMIT status(error);
        });
        connect(save_, &QPushButton::clicked, this, [this] { save(); });
        connect(slider_, &QSlider::valueChanged, this, [this] { show_sample(); });
        connect(back, &QPushButton::clicked, this, [this] { pause(); slider_->setValue(slider_->value() - 1); });
        connect(next, &QPushButton::clicked, this, [this] { advance(1); });
        connect(many, &QPushButton::clicked, this, [this] { advance(several_->value()); });
        connect(new QShortcut(Qt::Key_Comma, this), &QShortcut::activated, back, &QPushButton::click);
        connect(new QShortcut(Qt::Key_Period, this), &QShortcut::activated, next, &QPushButton::click);
        connect(play_, &QPushButton::clicked, this, [this] { if (running_) pause(); else run(); });
        connect(speed_, &QComboBox::currentIndexChanged, this, [this] { if (running_) run(); });
        connect(autopilot_, &QCheckBox::toggled, this, [this](bool on) { command(QString("autopilot %1").arg(int(on))); });
        connect(filter_, &QComboBox::currentIndexChanged, this, [this] { fill_events(); });
        connect(events_, &QTableWidget::itemSelectionChanged, this, [this] { go_to_event(); });
        connect(&timer_, &QTimer::timeout, this, [this] { play_recording(); });
        timer_.setInterval(16);
        refresh_.setSingleShot(true); // a fast game sends more steps than anyone can look at
        refresh_.setInterval(30);
        connect(&refresh_, &QTimer::timeout, this, [this] { show_new_samples(); });
        show_controls();
    }
    ~SimulationPage() override { if (process_) { process_->disconnect(this); project.stop_live(); } }
    bool open(const QString& file, QString& error) override {
        std::string e;
        auto t = load_trace(file.toStdString(), e);
        if (!t) { error = QString::fromStdString(e); return false; }
        project.stop_live();
        clear();
        reader_.trace() = std::move(*t);
        known_ = 0;
        collect_events();
        source_->setText(QString("%1: %2 steps%3").arg(QFileInfo(file).fileName()).arg(samples().size()).arg(reader_.trace().custom ? ", custom level" : ""));
        slider_->setRange(0, int(samples().size()) - 1);
        slider_->setValue(int(samples().size()) / 2);
        show_sample();
        fill_events();
        show_controls();
        return true;
    }

protected:
    bool eventFilter(QObject* o, QEvent* e) override { // arrow keys over the map steer the running game
        if (o != map_ || !process_) return Page::eventFilter(o, e);
        if (e->type() == QEvent::FocusOut) { release_keys(); return false; }
        if (e->type() != QEvent::KeyPress && e->type() != QEvent::KeyRelease) return false;
        const auto* key = static_cast<QKeyEvent*>(e);
        const int vk = key->key() == Qt::Key_Left ? 0x25 : key->key() == Qt::Key_Up ? 0x26 : key->key() == Qt::Key_Right ? 0x27 : key->key() == Qt::Key_Down ? 0x28 : 0;
        if (!vk) return false;
        const bool down = e->type() == QEvent::KeyPress;
        if (!key->isAutoRepeat() && down != held_.contains(vk)) {
            if (down) held_.insert(vk); else held_.erase(vk);
            command(QString("key %1 %2").arg(vk).arg(int(down)));
        }
        return true;
    }

private:
    struct Event { size_t sample; TraceEvent event; };
    std::vector<TraceSample>& samples() { return reader_.trace().samples; }
    const TraceSample* sample() { const auto i = size_t(slider_->value()); return i < samples().size() ? &samples()[i] : nullptr; }
    void layer(Layer l, bool on) { map_->set_layers(on ? map_->shown_layers() | l : map_->shown_layers() & ~unsigned(l)); }
    void command(const QString& line) { if (process_) process_->write((line + '\n').toLatin1()); }
    void release_keys() { for (const int vk : held_) command(QString("key %1 0").arg(vk)); held_.clear(); }
    bool at_end() const { return slider_->value() == slider_->maximum(); }

    void show_catalog() {
        map_->set_catalog(project.catalog());
        const QSignalBlocker quiet(mode_);
        mode_->clear();
        for (const CampaignMode& m : project.catalog()->campaign().modes) mode_->addItem(text(m.name));
        show_controls();
    }
    void show_controls() {
        const bool game = !project.catalog()->campaign().empty();
        live_->setText(process_ ? "Stop the game" : "Start the game");
        live_->setEnabled(process_ || (game && !project.running()));
        mode_->setEnabled(!process_ && game);
        level_->setEnabled(!process_ && game);
        autopilot_->setEnabled(process_);
        save_->setEnabled(!samples().empty());
        play_->setEnabled(process_ || samples().size() > 1);
        play_->setText(running_ ? "Pause" : "Run");
        hint_->setVisible(process_);
    }
    void clear() {
        pause();
        reader_ = {};
        found_.clear();
        known_ = 0;
        waiting_.clear();
        CustomLevel nothing;
        map_->set_level(nothing);
        const QSignalBlocker quiet(slider_);
        slider_->setRange(0, 0);
    }
    void choose_level() {
        if (!level_file_.isEmpty()) { level_file_.clear(); level_->setText("Original levels"); return; }
        const QString file = QFileDialog::getOpenFileName(this, "Level to play first", QString::fromStdString(project.level_dir().string()), "Levels (*.axxlevel *.axxpack)");
        if (!file.isEmpty()) { level_file_ = file; level_->setText(QFileInfo(file).completeBaseName()); }
    }

    // ---- the running game ----------------------------------------------------------------------------
    void start_live() {
        clear();
        QStringList arguments{"--mode", QString::number(std::max(mode_->currentIndex(), 0))};
        if (!level_file_.isEmpty()) arguments << "--level" << level_file_;
        QString error;
        process_ = project.start_live(arguments, error);
        if (!process_) { Q_EMIT status(error); show_controls(); return; }
        source_->setText("The game is starting…");
        connect(process_, &QProcess::readyReadStandardOutput, this, [this] { receive(); });
        connect(process_, &QProcess::finished, this, [this] { finished(); });
        if (autopilot_->isChecked()) command("autopilot 1");
        show_controls();
    }
    void receive() {
        waiting_ += process_->readAllStandardOutput();
        std::string error;
        qsizetype from = 0;
        for (qsizetype end; (end = waiting_.indexOf('\n', from)) >= 0; from = end + 1)
            if (!reader_.feed(std::string_view(waiting_.constData() + from, size_t(end - from)), error)) { waiting_.clear(); Q_EMIT status("The game's data: " + text(error)); project.stop_live(); return; }
        waiting_.remove(0, from);
        if (!samples().empty() && !refresh_.isActive()) refresh_.start();
    }
    void finished() {
        const QString problems = process_ ? QString::fromUtf8(process_->readAllStandardError()).trimmed() : QString();
        process_ = nullptr;
        running_ = false;
        held_.clear();
        show_new_samples();
        source_->setText(samples().empty() ? "The game showed no level." : QString("The game has ended; %1 steps are kept").arg(samples().size()));
        if (!problems.isEmpty()) Q_EMIT status(problems);
        show_controls();
    }
    void show_new_samples() {
        if (samples().empty()) return;
        const bool follows = at_end() || slider_->maximum() == 0;
        collect_events();
        {
            const QSignalBlocker quiet(slider_);
            slider_->setMaximum(int(samples().size()) - 1);
            if (follows) slider_->setValue(slider_->maximum());
        }
        if (process_) source_->setText(QString("%1, level %2: %3 steps received").arg(reader_.trace().custom && samples().back().level == 1 ? "Custom level" : "Original").arg(samples().back().level).arg(samples().size()));
        if (follows) show_sample();
        fill_events();
        show_controls();
    }

    // ---- transport -----------------------------------------------------------------------------------
    void run() {
        const double speed = speed_->currentData().toDouble();
        if (process_) { slider_->setValue(slider_->maximum()); command(QString("run %1").arg(speed)); }
        else {
            if (samples().size() < 2) return;
            if (at_end()) slider_->setValue(0);
            clock_ = double(sample()->tick) * reader_.trace().step_ms;
            timer_.start();
        }
        running_ = true;
        show_controls();
    }
    void pause() {
        if (running_) command("pause");
        timer_.stop();
        running_ = false;
        show_controls();
    }
    void advance(int steps) {
        const bool new_ones = process_ && slider_->value() + steps > slider_->maximum();
        pause();
        const int missing = slider_->value() + steps - slider_->maximum();
        slider_->setValue(slider_->value() + steps);
        if (new_ones) command(QString("step %1").arg(missing));
    }
    void play_recording() {
        clock_ += timer_.interval() * speed_->currentData().toDouble();
        int i = slider_->value();
        while (i < slider_->maximum() && double(samples()[size_t(i) + 1].tick) * reader_.trace().step_ms <= clock_) ++i;
        slider_->setValue(i);
        if (at_end()) pause();
    }
    void save() {
        QString file = QFileDialog::getSaveFileName(this, "Save recording", "session.axxtrace", "Recordings (*.axxtrace)");
        if (file.isEmpty()) return;
        if (!file.endsWith(".axxtrace")) file += ".axxtrace";
        std::ofstream out(file.toStdString(), std::ios::binary | std::ios::trunc);
        TraceWriter writer;
        out << TraceWriter::header(reader_.trace().step_ms, reader_.trace().custom);
        for (const TraceSample& s : samples()) out << writer.line(s);
        Q_EMIT status(out.flush() ? "Saved " + file : "Cannot write " + file);
    }

    // ---- events --------------------------------------------------------------------------------------
    void collect_events() {
        for (size_t i = std::max<size_t>(known_, 1); i < samples().size(); ++i)
            for (TraceEvent& e : events_between(samples()[i - 1], samples()[i])) found_.push_back({i, std::move(e)});
        known_ = samples().size();
    }
    void fill_events() {
        const std::string kind = filter_->currentData().toString().toStdString();
        shown_.clear();
        for (size_t i = found_.size(); i-- > 0 && shown_.size() < size_t(kLineBatch);) if (kind.empty() || found_[i].event.kind == kind) shown_.push_back(i);
        const QSignalBlocker quiet(events_);
        events_->clearSelection();
        events_->setRowCount(int(shown_.size()));
        for (size_t row = 0; row < shown_.size(); ++row) {
            const Event& e = found_[shown_[row]];
            const QString cells[] = {QString::number(samples()[e.sample].tick), text(e.event.kind), text(e.event.text)};
            for (int c = 0; c < 3; ++c) set_cell(events_, int(row), c, cells[c]);
        }
    }
    void go_to_event() {
        const int row = events_->currentRow();
        if (row < 0 || size_t(row) >= shown_.size()) return;
        pause();
        const Event& e = found_[shown_[size_t(row)]];
        slider_->setValue(int(e.sample));
        if (e.event.where) map_->show_point(*e.event.where);
    }
    static void set_cell(QTableWidget* t, int row, int column, const QString& value) {
        auto* cell = t->item(row, column);
        if (!cell) t->setItem(row, column, cell = new QTableWidgetItem);
        cell->setText(value);
    }

    // ---- one step ------------------------------------------------------------------------------------
    void show_sample() {
        const TraceSample* s = sample();
        if (!s) return;
        map_->set_field(s->field);
        step_->setText(QString("step %1, %2 s").arg(s->tick).arg(double(s->tick) * reader_.trace().step_ms / 1000, 0, 'f', 2));
        const Regions regions = [&] { CellSet closed; for (size_t i = 0; i < closed.size(); ++i) closed.set(i, (*s->field)[i] != 0); return find_regions(closed); }();
        const auto next_event = std::ranges::upper_bound(found_, size_t(slider_->value()), {}, &Event::sample);
        QStringList burning;
        for (const auto& c : s->trail) if (c.burning && burning.size() < 1) burning << QString("%1, %2").arg(c.x).arg(c.z);
        fill_pairs(state_, {{"Screen", screen_title(s->screen)}, {"Level", QString("%1, %2 lives, score %3").arg(s->level).arg(s->lives).arg(s->score)},
            {"Time left", QString("%1 ms, the panel shows %2").arg(s->time_left_ms).arg(s->time_left_ms / 1024)},
            {"Captured", QString("%1 of %2 cells, %3 percent").arg(std::max(s->filled - s->filled_at_start, 0)).arg(s->goal).arg(s->percent)},
            {"Open regions", QString::number(regions.cells.size())},
            {"Player", QString("%1, %2 (from cell %3, %4 to %5, %6)").arg(number(s->player.x), number(s->player.z)).arg(s->from.x).arg(s->from.z).arg(s->to.x).arg(s->to.z)},
            {"Player speed", QString("%1 of %2 cells per second").arg(number(s->speed, 1), number(s->speed_limit, 1))},
            {"Trail", s->drawing || !s->trail.empty() ? QString("%1 cells%2").arg(s->trail.size()).arg(burning.isEmpty() ? "" : ", burning at " + burning[0]) : QString("none")},
            {"Enemy speed", s->enemy_speed_factor < 1 ? QString("%1 %, slow for another %2 ms").arg(double(s->enemy_speed_factor) * 100, 0, 'f', 0).arg(double(1 - s->enemy_speed_factor) * 10'000, 0, 'f', 0) : QString("100 %")},
            {"Step length", QString("%1 ms").arg(s->step_ms)}, {"Events so far", QString::number(next_event - found_.begin())}});

        std::vector<std::array<QString, 6>> rows;
        const auto add = [&](const QString& name, FieldPoint at, FieldPoint v, const QString& what) { rows.push_back({name, number(at.x), number(at.z), number(std::hypot(v.x, v.z), 1), direction(v), what}); };
        for (size_t i = 0; i < s->balls.size(); ++i) add(QString("Ball %1").arg(i + 1), s->balls[i].at, s->balls[i].velocity, s->balls[i].hard ? "hard" : "soft");
        for (size_t i = 0; i < s->mines.size(); ++i) add(QString("Mine %1").arg(i + 1), s->mines[i].at, s->mines[i].velocity, s->mines[i].height > 0 ? QString("falling, height %1").arg(number(s->mines[i].height, 1)) : QString("running"));
        if (s->digger.present) add("Digger", s->digger.at, s->digger.velocity, "");
        if (s->chaser.present) add("Chaser", s->chaser.at, s->chaser.velocity, "");
        for (size_t i = 0; i < s->bonuses.size(); ++i) {
            const TraceBonus& b = s->bonuses[i];
            rows.push_back({QString("Bonus: %1").arg(bonus_title(i)), number(b.at.x), number(b.at.z), "", "", b.visible ? QString("there, height %1").arg(number(b.height, 1)) : b.delay_ms > 900'000 ? QString("not earned yet") : QString("in %1 ms").arg(b.delay_ms)});
        }
        objects_->setRowCount(int(rows.size()));
        for (size_t row = 0; row < rows.size(); ++row) for (int c = 0; c < 6; ++c) set_cell(objects_, int(row), c, rows[row][size_t(c)]);
        for (int c = 0; c < 5; ++c) objects_->resizeColumnToContents(c);
        if (follow_->isChecked()) map_->show_point(s->player);
    }
    void paint(QPainter& p) {
        const TraceSample* s = sample();
        if (!s) return;
        const double k = map_->scale();
        const auto at = [&](FieldPoint q) { return map_->to_screen(q.x, q.z); };
        const auto disc = [&](FieldPoint q, double r, QColor c) { p.setPen(QPen(c.darker(220), 1.5)); p.setBrush(c); p.drawEllipse(at(q), r * k, r * k); };
        const auto arrow = [&](FieldPoint q, FieldPoint v) {
            if (!directions_ || (v.x == 0 && v.z == 0)) return;
            p.setPen(QPen(Qt::white, 1.8));
            const QPointF a = at(q), b = at({q.x + v.x * 0.4f, q.z + v.z * 0.4f}), d = b - a;
            p.drawLine(a, b);
            p.drawLine(b, b - QPointF(d.x() - d.y() / 2, d.y() + d.x() / 2) * 0.25);
            p.drawLine(b, b - QPointF(d.x() + d.y() / 2, d.y() - d.x() / 2) * 0.25);
        };
        if (paths_) {
            const auto last = size_t(slider_->value());
            size_t first = last;
            while (first > 0 && samples()[first - 1].level == s->level && samples()[first - 1].tick + 250 > s->tick) --first;
            const auto path = [&](QColor c, auto&& place) { QPolygonF line; for (size_t i = first; i <= last; ++i) if (const auto q = place(samples()[i])) line << at(*q); p.setBrush(Qt::NoBrush); p.setPen(QPen(c, 1.5)); p.drawPolyline(line); };
            path(QColor(40, 190, 170), [](const TraceSample& t) { return std::optional(t.player); });
            for (size_t i = 0; i < s->balls.size(); ++i) path(ball_colour(s->balls[i].hard), [i](const TraceSample& t) { return i < t.balls.size() ? std::optional(t.balls[i].at) : std::nullopt; });
        }
        for (const TraceTrailCell& c : s->trail) if (c.burning) { p.setPen(Qt::NoPen); p.setBrush(QColor(255, 80, 20)); p.drawRect(QRectF(map_->to_screen(c.x, float(c.z + 1)), map_->to_screen(float(c.x + 1), c.z))); }
        if (bonuses_)
            for (size_t i = 0; i < s->bonuses.size(); ++i) {
                const TraceBonus& b = s->bonuses[i];
                if (!b.visible && b.delay_ms > 900'000) continue;
                QColor c = bonus_colour(i);
                if (!b.visible) c.setAlpha(80);
                p.setPen(QPen(QColor(20, 20, 20, c.alpha()), 1.5));
                p.setBrush(c);
                const QPointF m = at(b.at);
                const double r = 1.5 * k;
                p.drawPolygon(QPolygonF{m + QPointF(0, -r), m + QPointF(r, 0), m + QPointF(0, r), m + QPointF(-r, 0)});
                p.setPen(b.visible ? QColor(Qt::white) : QColor(255, 255, 255, 130));
                p.drawText(m + QPointF(r + 3, 4), bonus_title(i));
            }
        for (const TraceBall& b : s->balls) { disc(b.at, 1.5, ball_colour(b.hard)); arrow(b.at, b.velocity); }
        for (const TraceMine& m : s->mines) { disc(m.at, 1.1, m.height > 0 ? QColor(120, 120, 130, 120) : QColor(70, 70, 82)); if (m.height <= 0) arrow(m.at, m.velocity); }
        if (s->digger.present) { disc(s->digger.at, 1.8, QColor(120, 220, 130)); arrow(s->digger.at, s->digger.velocity); }
        if (s->chaser.present) { disc(s->chaser.at, 1.8, QColor(230, 120, 230)); arrow(s->chaser.at, s->chaser.velocity); }
        disc(s->player, 1.8, s->died ? QColor(255, 60, 60) : QColor(40, 190, 170));
        if (contacts_)
            for (size_t i = size_t(std::ranges::upper_bound(found_, size_t(slider_->value()), {}, &Event::sample) - found_.begin()); i-- > 0;) {
                const Event& e = found_[i];
                const uint64_t age = s->tick - samples()[e.sample].tick;
                if (age > kContactSteps) break;
                if (!e.event.where || e.event.kind == "key") continue;
                const QPointF m = at(*e.event.where);
                p.setPen(QPen(QColor(255, 230, 60, int(255 - age)), 2));
                for (const double side : {1.0, -1.0}) p.drawLine(m - QPointF(6, 6 * side), m + QPointF(6, 6 * side));
            }
    }

    MapView* map_;
    TraceReader reader_;
    std::vector<Event> found_;                     // in the order of the steps
    std::vector<size_t> shown_;                    // rows of the table: indexes into found_
    size_t known_ = 0;                             // samples whose events are in found_
    QByteArray waiting_;                           // the beginning of a line
    QPointer<QProcess> process_;
    QString level_file_;
    std::set<int> held_;                           // virtual keys pressed over the map
    bool running_ = false, directions_ = true, bonuses_ = true, contacts_ = true, paths_ = false;
    double clock_ = 0;
    QTimer timer_, refresh_;
    QPushButton *live_, *level_, *save_, *play_;
    QComboBox *mode_, *speed_, *filter_;
    QSpinBox* several_;
    QCheckBox *follow_, *autopilot_;
    QSlider* slider_;
    QLabel *source_, *step_, *hint_;
    QTableWidget *state_, *objects_, *events_;
};
} // namespace
Page* make_simulation_page(Project& p) { return new SimulationPage(p); }
} // namespace airxonix::editor
