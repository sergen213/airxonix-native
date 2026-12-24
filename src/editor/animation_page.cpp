// The snake step by step: from a recording of the game (its own path ring) or from the body mesh in a frame file.
#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QComboBox>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include "editor/map_view.h"
#include "editor/pages.h"
#include "editor/trace.h"
#include "editor/widgets.h"
#include "gfx/frame_io.h"

namespace airxonix::editor {
namespace {
constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kTurnPerNode = 0.02f; // radians from one node to the next that count as turning
constexpr const char* kItemNames[] = {"", "stone", "cherry", "mushroom", "apple", "key", "life", "time", "score"};
QColor item_colour(int kind) {
    switch (kind) {
    case 1: return {146, 148, 154}; case 2: return {140, 20, 60}; case 3: return {222, 60, 40}; case 4: return {222, 196, 40};
    case 5: return {255, 40, 40}; default: return {80, 220, 120};
    }
}
// Recordings reach a little beyond the tail; those points are where the snake has been.
size_t body_nodes(const TraceSample& s) {
    const auto end = std::ranges::find_if(s.nodes, [&](const TraceNode& n) { return n.distance > s.length + 1e-6f; });
    return size_t(end - s.nodes.begin());
}
float wrapped(float a) { return std::remainder(a, 2 * kPi); }

// A frame holds the drawn body: rings of 12 vertices around the path, head first, in batches that repeat their last ring.
std::optional<Trace> trace_from_frame(const axy::gfx::Frame& f, std::string& error) {
    TraceSample s;
    s.tick = f.tick;
    for (const auto& d : f.world_draws) {
        if (d.kind != axy::gfx::Kind::Object || d.caller < 0x4194a0 || d.caller >= 0x419760 || size_t(d.first_vertex) + d.vertex_count > f.world_vertices.size()) continue;
        for (uint32_t ring = 0; ring + 12 <= d.vertex_count; ring += 12) {
            TraceNode n;
            for (uint32_t k = 0; k < 12; ++k) {
                const auto& p = f.world_vertices[d.first_vertex + ring + k].pos;
                n.x += (p.x + d.origin.x) / 12; n.y += (p.y + d.origin.y) / 12; n.z += (p.z + d.origin.z) / 12;
            }
            if (!s.nodes.empty()) {
                const float step = std::hypot(n.x - s.nodes.back().x, n.z - s.nodes.back().z);
                if (step < 1e-5f) continue;
                n.distance = s.nodes.back().distance + step;
            }
            s.nodes.push_back(n);
        }
    }
    Trace t;
    t.step_ms = int(f.step_ms);
    t.walls.assign(400, 0);
    for (const auto& d : f.world_draws) { // the top face of every wall block is a square at height 0.008
        if (d.caller < 0x407e50 || d.caller >= 0x407eb0 || size_t(d.first_vertex) + d.vertex_count > f.world_vertices.size()) continue;
        for (uint32_t q = 0; q + 4 <= d.vertex_count; q += 4) {
            const auto* v = &f.world_vertices[d.first_vertex + q];
            if (std::ranges::any_of(std::span(v, 4), [](const auto& c) { return std::abs(c.pos.y - 0.008f) > 1e-5f; })) continue;
            const int x = int(std::floor(((v[0].pos.x + v[2].pos.x) / 2 - rules::kGridOrigin) / rules::kCell)), z = int(std::floor(((v[0].pos.z + v[2].pos.z) / 2 - rules::kGridOrigin) / rules::kCell));
            if (x >= 0 && z >= 0 && x < rules::kGrid && z < rules::kGrid) t.walls[size_t(z * rules::kGrid + x)] = 1;
        }
    }
    if (s.nodes.size() < 2) { error = "This frame shows no snake."; return std::nullopt; }
    for (size_t i = 0; i < s.nodes.size(); ++i) {
        const TraceNode &newer = s.nodes[i ? i - 1 : 0], &older = s.nodes[std::min(i + 1, s.nodes.size() - 1)];
        s.nodes[i].heading = std::atan2(newer.z - older.z, newer.x - older.x);
    }
    s.length = s.target_length = s.nodes.back().distance;
    s.heading = s.direction = s.nodes[0].heading;
    t.samples.push_back(std::move(s));
    return t;
}

class AnimationPage final : public Page {
public:
    explicit AnimationPage(Project& p) : Page(p), map_(new MapView) {
        auto* open_button = new QPushButton("Open recording or frame…");
        record_ = new QPushButton("Record from the game");
        record_->setToolTip("Runs your game without window and sound and lets it play the chosen mode by itself");
        mode_ = new QComboBox;
        for (const ModeInfo& m : campaign()) mode_->addItem(m.name);
        seconds_ = new QSpinBox;
        seconds_->setRange(5, 100);
        seconds_->setValue(30);
        seconds_->setSuffix(" s");
        source_ = new QLabel("Nothing loaded");
        auto* top = new QHBoxLayout;
        for (QWidget* w : std::initializer_list<QWidget*>{open_button, record_, mode_, seconds_, source_}) top->addWidget(w);
        top->addStretch(1);
        auto* options = new QHBoxLayout;
        const auto option = [&](const char* name, bool on, bool& field, const char* help) {
            auto* box = new QCheckBox(name);
            box->setChecked(field = on);
            box->setToolTip(help);
            connect(box, &QCheckBox::toggled, this, [this, &field](bool v) { field = v; map_->update(); });
            options->addWidget(box);
        };
        option("Body", true, body_, "The drawn tube: radius 0.005, a cone over the last 0.04");
        option("Segments", true, nodes_, "The recorded path points the body hangs on");
        option("Directions", false, directions_, "Heading stored with each point");
        option("Turns", true, turns_, "Points where the path bends, stronger colour for tighter turns");
        option("Smoothed", false, smooth_, "A smooth curve through every second point, to compare with the recorded path");
        option("History", false, trail_, "Every recorded head position up to now, and the path kept behind the tail");
        option("Items", true, items_, "Stones, fruit, bonus and key at this moment");
        follow_ = new QCheckBox("Follow");
        options->addWidget(follow_);
        options->addStretch(1);

        slider_ = new QSlider(Qt::Horizontal);
        play_ = new QPushButton("Play");
        auto* back = new QPushButton("◀"), *next = new QPushButton("▶");
        back->setToolTip("One step back (,)");
        next->setToolTip("One step on (.)");
        back->setAccessibleName("Step back");
        next->setAccessibleName("Step on");
        for (auto* b : {back, next}) b->setFixedWidth(36);
        speed_ = new QComboBox;
        for (const auto& [name, factor] : {std::pair{"1/8 speed", 0.125}, {"1/4 speed", 0.25}, {"1/2 speed", 0.5}, {"Full speed", 1.0}, {"4 x speed", 4.0}}) speed_->addItem(name, factor);
        speed_->setCurrentIndex(3);
        step_ = new QLabel;
        step_->setMinimumWidth(fontMetrics().horizontalAdvance("step 000000, 000.00 s (0000 of 0000)"));
        auto* transport = new QHBoxLayout;
        for (QWidget* w : std::initializer_list<QWidget*>{play_, back, next}) transport->addWidget(w);
        transport->addWidget(slider_, 1);
        transport->addWidget(speed_);
        transport->addWidget(step_);

        state_ = make_table({"Snake", "Value"});
        segments_ = make_table({"#", "x", "z", "Heading", "From head", "Spacing", "Turn"});
        segments_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        auto* right = new QSplitter(Qt::Vertical);
        right->addWidget(state_);
        right->addWidget(segments_);
        right->setSizes({330, 380});
        auto* left = new QWidget;
        auto* l = new QVBoxLayout(left);
        l->setContentsMargins(0, 0, 0, 0);
        l->addLayout(options);
        l->addWidget(map_, 1);
        l->addLayout(transport);
        auto* all = new QSplitter;
        all->addWidget(left);
        all->addWidget(right);
        all->setSizes({640, 480});
        all->setStretchFactor(0, 1);
        auto* outer = new QVBoxLayout(this);
        outer->addLayout(top);
        outer->addWidget(all, 1);

        map_->set_catalog(project.catalog());
        map_->set_overlay([this](QPainter& p) { paint(p); });
        connect(&project, &Project::catalog_changed, this, [this] { map_->set_catalog(project.catalog()); });
        connect(&project, &Project::running_changed, record_, [this](bool on) { record_->setEnabled(!on); });
        connect(map_, &MapView::hovered, this, &Page::status);
        connect(open_button, &QPushButton::clicked, this, [this] {
            const QString file = QFileDialog::getOpenFileName(this, "Open recording or frame", {}, "Recordings and frames (*.axytrace *.frame)");
            QString error;
            if (!file.isEmpty() && !open(file, error)) Q_EMIT status(error);
        });
        connect(record_, &QPushButton::clicked, this, [this] { record(); });
        connect(slider_, &QSlider::valueChanged, this, [this](int i) { show_sample(i); });
        connect(back, &QPushButton::clicked, this, [this] { pause(); slider_->setValue(slider_->value() - 1); });
        connect(next, &QPushButton::clicked, this, [this] { pause(); slider_->setValue(slider_->value() + 1); });
        connect(new QShortcut(Qt::Key_Comma, this), &QShortcut::activated, back, &QPushButton::click);
        connect(new QShortcut(Qt::Key_Period, this), &QShortcut::activated, next, &QPushButton::click);
        connect(play_, &QPushButton::clicked, this, [this] { if (timer_.isActive()) pause(); else start(); });
        connect(segments_, &QTableWidget::itemSelectionChanged, this, [this] { selected_ = segments_->currentRow(); map_->update(); });
        connect(&timer_, &QTimer::timeout, this, [this] { advance(); });
        timer_.setInterval(16);
    }
    bool open(const QString& file, QString& error) override {
        std::string e;
        std::optional<Trace> t;
        if (file.endsWith(".frame")) {
            if (const auto f = axy::gfx::load_frame(file.toStdString(), e)) t = trace_from_frame(*f, e);
        } else t = load_trace(file.toStdString(), e);
        if (!t) { error = QString::fromStdString(e); return false; }
        pause();
        trace_ = std::move(*t);
        from_frame_ = file.endsWith(".frame");
        CustomLevel level;
        for (size_t i = 0; i < 400; ++i) level.record.walls[i / 20][i % 20] = trace_.walls[i];
        std::vector<Point2> stumps;
        for (const auto& s : trace_.stumps) stumps.push_back({s.x, s.z});
        set_points(level.record.stumps, stumps);
        map_->set_level(level);
        map_->set_layers(kWalls | kObjects | kGates);
        const auto name = trace_.mode >= 0 && trace_.mode < 6 ? QString(campaign()[size_t(trace_.mode)].name) : QString("?");
        source_->setText(from_frame_ ? QString("%1: one picture, segments measured on the drawn body").arg(QFileInfo(file).fileName())
                                     : QString("%1: %2, level %3, %4 recorded steps").arg(QFileInfo(file).fileName(), name).arg(trace_.samples[0].level).arg(trace_.samples.size()));
        slider_->setRange(0, int(trace_.samples.size()) - 1);
        slider_->setValue(int(trace_.samples.size()) / 2);
        show_sample(slider_->value());
        return true;
    }

private:
    const TraceSample* sample() const { const auto i = size_t(slider_->value()); return i < trace_.samples.size() ? &trace_.samples[i] : nullptr; }
    void record() {
        Q_EMIT status("The game is running in the background…");
        const QString file = project.scratch("session.axytrace");
        project.run_game({"--mode", QString::number(mode_->currentIndex()), "--steps", QString::number(seconds_->value() * 125), "--every", "2", "--trace", file}, this, [this, file](const QString& error, const QString& output) {
            QString why = output.contains("mode-refused") ? "This edition of the game does not start that mode." : error;
            if (!why.isEmpty() || !open(file, why)) Q_EMIT status(why); else Q_EMIT status("Recorded.");
        });
    }
    void start() {
        if (trace_.samples.size() < 2) return;
        if (slider_->value() == slider_->maximum()) slider_->setValue(0);
        clock_ = double(sample()->tick) * trace_.step_ms;
        timer_.start();
        play_->setText("Pause");
    }
    void pause() { timer_.stop(); play_->setText("Play"); }
    void advance() {
        clock_ += timer_.interval() * speed_->currentData().toDouble();
        int i = slider_->value();
        while (i < slider_->maximum() && double(trace_.samples[size_t(i) + 1].tick) * trace_.step_ms <= clock_) ++i;
        slider_->setValue(i);
        if (i == slider_->maximum()) pause();
    }
    void show_sample(int index) {
        const TraceSample* s = sample();
        if (!s) return;
        step_->setText(QString("step %1, %2 s (%3 of %4)").arg(s->tick).arg(double(s->tick) * trace_.step_ms / 1000, 0, 'f', 2).arg(index + 1).arg(trace_.samples.size()));
        const auto f = [](double v, int digits = 4) { return QString::number(v, 'f', digits); };
        const auto degrees = [](float a) { return QString("%1°").arg(double(std::remainder(a * 180 / kPi, 360.f)), 0, 'f', 1); };
        const size_t count = body_nodes(*s);
        const TraceNode &head = s->nodes.empty() ? kNone : s->nodes.front(), &tail = count ? s->nodes[count - 1] : kNone;
        std::vector<std::pair<QString, QString>> rows{{"Head", f(head.x) + ", " + f(head.z)}, {"Heading", degrees(s->heading)}};
        if (!from_frame_) {
            rows.emplace_back("Direction of motion", degrees(s->direction) + ", slither " + degrees(wrapped(s->direction - s->heading)));
            rows.emplace_back("Head turn, mouth", degrees(s->head_yaw) + ", " + degrees(s->mouth));
            rows.emplace_back("Speed", f(s->speed) + (s->speed < 0 ? " (recoiling along the path)" : ""));
        }
        rows.emplace_back("Length", f(s->length));
        if (!from_frame_) {
            rows.emplace_back("Growth", std::abs(s->target_length - s->length) < 1e-5f ? QString("none pending") : QString("%1 pending").arg(double(s->target_length - s->length), 0, 'f', 4));
            rows.emplace_back("Required length", f(trace_.required_length, 1));
        }
        rows.emplace_back("Tail", f(tail.x) + ", " + f(tail.z));
        rows.emplace_back("Segments", QString::number(count));
        float low = 1, high = 0;
        int turning = 0;
        for (size_t i = 1; i < count; ++i) {
            const float d = s->nodes[i].distance - s->nodes[i - 1].distance;
            low = std::min(low, d); high = std::max(high, d);
            turning += std::abs(wrapped(s->nodes[i - 1].heading - s->nodes[i].heading)) > kTurnPerNode;
        }
        if (count > 1) { rows.emplace_back("Spacing", f(low) + " to " + f(high)); rows.emplace_back("Turn points", QString::number(turning)); }
        if (!from_frame_) {
            rows.emplace_back("Score, lives", QString("%1, %2").arg(s->score).arg(s->lives));
            rows.emplace_back("Time left", f(s->time_left, 1) + " s");
            rows.emplace_back("Exit", s->exit_open ? "open" : "closed");
        }
        fill_pairs(state_, rows);

        const QSignalBlocker quiet(segments_);
        segments_->setRowCount(int(count));
        for (size_t i = 0; i < count; ++i) {
            const TraceNode& n = s->nodes[i];
            const float spacing = i ? n.distance - s->nodes[i - 1].distance : 0, turn = i ? wrapped(s->nodes[i - 1].heading - n.heading) : 0;
            const QString cells[] = {QString::number(i), f(n.x), f(n.z), degrees(n.heading), f(n.distance), i ? f(spacing) : "", i && std::abs(turn) > 0.0005f ? degrees(turn) : ""};
            for (int c = 0; c < 7; ++c) {
                auto* cell = segments_->item(int(i), c);
                if (!cell) segments_->setItem(int(i), c, cell = new QTableWidgetItem);
                cell->setText(cells[c]);
                cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
        }
        if (selected_ >= 0 && selected_ < segments_->rowCount()) segments_->selectRow(selected_);
        if (follow_->isChecked()) map_->show_point({head.x, head.z});
        map_->update();
    }
    void paint(QPainter& p) {
        const TraceSample* s = sample();
        if (!s) return;
        const double k = map_->scale();
        const auto at = [&](float x, float z) { return map_->to_screen(x, z); };
        if (items_)
            for (const TraceItem& i : s->items) {
                p.setPen(QPen(QColor(30, 30, 30), 1));
                p.setBrush(item_colour(i.kind));
                p.drawEllipse(at(i.x, i.z), 0.0035 * k, 0.0035 * k);
                if (i.kind >= 5 && i.kind < int(std::size(kItemNames))) { p.setPen(Qt::white); p.drawText(at(i.x, i.z) + QPointF(8, -6), kItemNames[i.kind]); }
            }
        if (trail_) {
            QPolygonF line;
            for (int i = 0; i <= slider_->value(); ++i) if (const auto& n = trace_.samples[size_t(i)].nodes; !n.empty()) line << at(n[0].x, n[0].z);
            p.setPen(QPen(QColor(120, 200, 255, 160), 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(line);
        }
        if (s->nodes.empty()) return;
        const std::span n(s->nodes.data(), body_nodes(*s));
        if (trail_) { // the path behind the tail, still in the game's memory
            p.setPen(QPen(QColor(255, 255, 255, 120), 1.5, Qt::DotLine));
            for (size_t i = std::max<size_t>(n.size(), 1); i < s->nodes.size(); ++i) p.drawLine(at(s->nodes[i - 1].x, s->nodes[i - 1].z), at(s->nodes[i].x, s->nodes[i].z));
        }
        if (n.empty()) return;
        if (body_)
            for (size_t i = n.size(); i-- > 0;) {
                const double left = s->length - n[i].distance, radius = std::max(0.0, std::min(0.005, left * 0.125));
                p.setPen(Qt::NoPen);
                p.setBrush(i % 2 ? QColor(92, 104, 60) : QColor(112, 126, 72));
                p.drawEllipse(at(n[i].x, n[i].z), radius * k, radius * k);
            }
        if (smooth_ && n.size() > 3) { // Catmull-Rom through every second point
            QPolygonF line;
            std::vector<QPointF> c;
            for (size_t i = 0; i < n.size(); i += 2) c.push_back(at(n[i].x, n[i].z));
            for (size_t i = 0; i + 1 < c.size(); ++i) {
                const QPointF a = c[i ? i - 1 : 0], b = c[i], d = c[i + 1], e = c[std::min(i + 2, c.size() - 1)];
                for (int j = 0; j < 8; ++j) { const double t = j / 8.0; line << 0.5 * (2 * b + (d - a) * t + (2 * a - 5 * b + 4 * d - e) * t * t + (3 * b - a - 3 * d + e) * t * t * t); }
            }
            line << c.back();
            p.setPen(QPen(QColor(255, 255, 255), 2));
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(line);
        }
        if (turns_)
            for (size_t i = 1; i < n.size(); ++i) {
                const float turn = std::abs(wrapped(n[i - 1].heading - n[i].heading));
                if (turn <= kTurnPerNode) continue;
                p.setPen(QPen(QColor(255, 150, 30, int(std::min(1.f, 0.35f + turn * 5) * 255)), 3));
                p.drawLine(at(n[i - 1].x, n[i - 1].z), at(n[i].x, n[i].z));
            }
        if (nodes_) {
            const double r = std::clamp(0.0009 * k, 1.2, 5.0);
            p.setPen(Qt::NoPen);
            for (size_t i = 0; i < n.size(); ++i) { p.setBrush(int(i) == selected_ ? QColor(255, 60, 60) : i % 10 ? QColor(20, 24, 12) : QColor(255, 240, 120)); p.drawEllipse(at(n[i].x, n[i].z), i % 10 ? r : r * 1.5, i % 10 ? r : r * 1.5); }
        }
        const auto arrow = [&](float x, float z, float angle, double length, QColor c, double width) {
            const QPointF a = at(x, z), b = a + QPointF(std::cos(angle), -std::sin(angle)) * length * k;
            p.setPen(QPen(c, width));
            p.drawLine(a, b);
            for (const float side : {2.6f, -2.6f}) p.drawLine(b, b + QPointF(std::cos(angle + side), -std::sin(angle + side)) * length * k * 0.3);
        };
        if (directions_) for (size_t i = 0; i < n.size(); i += 3) arrow(n[i].x, n[i].z, n[i].heading, 0.006, QColor(150, 230, 255), 1);
        arrow(n[0].x, n[0].z, s->heading, 0.02, QColor(255, 80, 80), 2);
        if (!from_frame_) arrow(n[0].x, n[0].z, s->direction + s->head_yaw, 0.013, QColor(255, 220, 90), 2);
        if (selected_ >= 0 && size_t(selected_) < n.size()) { p.setBrush(Qt::NoBrush); p.setPen(QPen(QColor(255, 60, 60), 2)); p.drawEllipse(at(n[size_t(selected_)].x, n[size_t(selected_)].z), 9, 9); }
    }

    static constexpr TraceNode kNone{};
    MapView* map_;
    Trace trace_;
    bool from_frame_ = false, body_ = true, nodes_ = true, directions_ = false, turns_ = true, smooth_ = false, trail_ = false, items_ = true;
    int selected_ = -1;
    double clock_ = 0;
    QTimer timer_;
    QPushButton *record_, *play_;
    QComboBox *mode_, *speed_;
    QSpinBox* seconds_;
    QCheckBox* follow_;
    QSlider* slider_;
    QLabel *source_, *step_;
    QTableWidget *state_, *segments_;
};
} // namespace
Page* make_animation_page(Project& p) { return new AnimationPage(p); }
} // namespace airxonix::editor
