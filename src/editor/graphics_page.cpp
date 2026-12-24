// One picture of the game as the original drew it beside the same picture in Enhanced, with every part of the light switchable. The
// original is computed here; Enhanced comes from airxonix-render, a program of its own, so that a failing driver costs one picture.
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>
#include "app/replay.h"
#include "editor/pages.h"
#include "editor/widgets.h"
#include "gfx/frame_io.h"
#include "gfx/reference.h"

namespace airxonix::editor {
namespace {
using Json = nlohmann::json;
using render::Level;

struct ShownLight { QPointF at; double radius = 0; QColor colour; }; // place as a share of the picture, radius as a share of its height

// Two pictures of the same moment, one on each side of a line that can be moved.
class ComparisonView final : public QWidget {
public:
    ComparisonView() {
        setMouseTracking(true);
        setMinimumSize(320, 240);
        setAccessibleName("Original and Enhanced");
        setToolTip("Drag the line to compare. The wheel zooms, dragging elsewhere moves, a double click fits the picture");
    }
    void set_original(QImage i) { original_ = std::move(i); update(); }
    void set_enhanced(QImage i, QString problem = {}) { enhanced_ = std::move(i); problem_ = std::move(problem); update(); }
    void set_lights(std::vector<ShownLight> l) { lights_ = std::move(l); update(); }
    void show_lights(bool on, int chosen) { lights_on_ = on; chosen_ = chosen; update(); }
    const QImage& original() const { return original_; }
    const QImage& enhanced() const { return enhanced_; }
    double divider() const { return divider_; }
    QSize sizeHint() const override { return {800, 600}; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Dark));
        if (original_.isNull()) { p.drawText(rect(), Qt::AlignCenter, "Start the game, or open a replay or a frame."); return; }
        p.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ < 3);
        const QRectF t = target();
        const double line = line_x();
        const auto half = [&](const QImage& image, double from, double to, const QString& name, Qt::Alignment side) {
            const QRectF area(from, 0, to - from, height());
            p.save();
            p.setClipRect(area);
            if (image.isNull()) { p.fillRect(t, QColor(30, 30, 30)); p.setPen(Qt::white); p.drawText(area.intersected(t).adjusted(12, 12, -12, -12), int(Qt::AlignCenter) | Qt::TextWordWrap, problem_.isEmpty() ? "Drawing…" : problem_); }
            else p.drawImage(t, image);
            const QRectF label = QRectF(p.fontMetrics().boundingRect(name)).adjusted(-6, -3, 6, 3);
            const QRectF box((side & Qt::AlignLeft) ? from + 8 : to - 8 - label.width(), 8, label.width(), label.height());
            p.fillRect(box, QColor(0, 0, 0, 150));
            p.setPen(Qt::white);
            p.drawText(box, Qt::AlignCenter, name);
            p.restore();
        };
        half(original_, 0, line, "Original", Qt::AlignLeft);
        half(enhanced_, line, width(), "Enhanced", Qt::AlignRight);
        p.setRenderHint(QPainter::Antialiasing);
        p.setClipRect(t);
        if (lights_on_)
            for (size_t i = 0; i < lights_.size(); ++i) {
                const ShownLight& l = lights_[i];
                const QPointF m(t.x() + l.at.x() * t.width(), t.y() + l.at.y() * t.height());
                const bool chosen = int(i) == chosen_;
                p.setBrush(Qt::NoBrush);
                for (const auto& [colour, width] : {std::pair{QColor(0, 0, 0, 160), chosen ? 5.0 : 3.0}, {l.colour, chosen ? 3.0 : 1.4}}) { p.setPen(QPen(colour, width)); p.drawEllipse(m, l.radius * t.height(), l.radius * t.height()); }
                p.setPen(QPen(Qt::black, 1));
                p.setBrush(l.colour);
                p.drawEllipse(m, 4, 4);
                p.setPen(Qt::white);
                p.drawText(m + QPointF(7, -5), QString::number(i + 1));
            }
        p.setClipping(false);
        p.setPen(QPen(QColor(0, 0, 0, 170), 4));
        p.drawLine(QPointF(line, 0), QPointF(line, height()));
        p.setPen(QPen(Qt::white, 2));
        p.drawLine(QPointF(line, 0), QPointF(line, height()));
        p.setBrush(palette().color(QPalette::Highlight));
        p.drawEllipse(QPointF(line, height() / 2.0), 7, 7);
    }
    void mousePressEvent(QMouseEvent* e) override { moves_line_ = near_line(e->position()); grabbed_ = e->position() - pan_; }
    void mouseMoveEvent(QMouseEvent* e) override {
        setCursor(near_line(e->position()) || (e->buttons() && moves_line_) ? Qt::SplitHCursor : Qt::ArrowCursor);
        if (!(e->buttons() & Qt::LeftButton)) return;
        if (moves_line_) { const QRectF t = target(); divider_ = std::clamp((e->position().x() - t.x()) / t.width(), 0.0, 1.0); }
        else pan_ = e->position() - grabbed_;
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override { if (!near_line(e->position())) { zoom_ = 1; pan_ = {}; update(); } }
    void wheelEvent(QWheelEvent* e) override {
        const double before = zoom_;
        zoom_ = std::clamp(zoom_ * std::pow(1.0015, e->angleDelta().y()), 1.0, 32.0);
        const QPointF from_middle = e->position() - QPointF(width() / 2.0, height() / 2.0);
        pan_ = zoom_ == 1 ? QPointF() : from_middle - (from_middle - pan_) * (zoom_ / before); // the place under the mouse stays
        update();
    }

private:
    QRectF target() const {
        const QSizeF s = QSizeF(original_.size()).scaled(size(), Qt::KeepAspectRatio) * zoom_;
        return {QPointF((width() - s.width()) / 2, (height() - s.height()) / 2) + pan_, s};
    }
    double line_x() const { const QRectF t = target(); return std::clamp(t.x() + divider_ * t.width(), 0.0, double(width())); }
    bool near_line(QPointF p) const { return !original_.isNull() && std::abs(p.x() - line_x()) < 7; }
    QImage original_, enhanced_;
    QString problem_;
    std::vector<ShownLight> lights_;
    double divider_ = 0.5, zoom_ = 1;
    QPointF pan_, grabbed_;
    bool lights_on_ = false, moves_line_ = false;
    int chosen_ = -1;
};

struct Feature {
    const char *title, *key, *help;
    bool (*is_on)(const Settings&);
    const char* on = "high";                           // where the preset has it off
    bool rays = false;
};
#define AXY_LEVEL(field) [](const Settings& s) { return s.field != Level::Off; }
#define AXY_SWITCH(field) [](const Settings& s) { return s.graphics.field; }
constexpr Feature kFeatures[] = {
    {"Lights", "graphics.lighting", "Light from balls, lamps, bonuses and the trail", AXY_LEVEL(graphics.lighting)},
    {"Shadows", "graphics.shadows", "Shadows of the sun; without them the original's painted ones", AXY_LEVEL(graphics.shadows)},
    {"Contact shadows", "graphics.contact_shadows", "Short shadows where things touch the ground", AXY_SWITCH(contact_shadows), "on"},
    {"Ambient occlusion", "graphics.ambient_occlusion", "Less light in corners and below objects", AXY_LEVEL(graphics.ambient_occlusion)},
    {"Indirect light", "graphics.indirect", "Light thrown back by lit surfaces", AXY_LEVEL(graphics.indirect)},
    {"Reflections", "graphics.reflections", "Mirroring on the ground and on polished things", AXY_LEVEL(graphics.reflections)},
    {"Trail", "graphics.trail", "Light along the line being drawn", AXY_LEVEL(trail)},
    {"Capture effects", "graphics.capture", "What a newly filled area looks like for a moment", AXY_LEVEL(capture)},
    {"Particles", "graphics.particles", "Sparks and pieces", AXY_LEVEL(graphics.particles)},
    {"Materials", "graphics.materials", "Polish and structure of surfaces", AXY_LEVEL(graphics.materials)},
    {"Geometry", "graphics.geometry", "Rounder balls and bevelled edges", AXY_LEVEL(graphics.geometry)},
    {"Enlarged pictures", "graphics.textures", "The game's textures at a higher resolution", AXY_LEVEL(graphics.textures)},
    {"Bloom", "graphics.bloom", "Glow around bright places", [](const Settings& s) { return s.graphics.bloom > 0; }, "0.35"},
    {"Ray traced shadows", "raytracing.shadows", "Instead of shadow maps", AXY_SWITCH(rt_shadows), "on", true},
    {"Ray traced reflections", "raytracing.reflections", "", AXY_SWITCH(rt_reflections), "on", true},
    {"Ray traced occlusion", "raytracing.ambient_occlusion", "", AXY_SWITCH(rt_ambient_occlusion), "on", true},
    {"Ray traced indirect light", "raytracing.indirect", "", AXY_SWITCH(rt_indirect), "on", true},
};
#undef AXY_LEVEL
#undef AXY_SWITCH
constexpr std::pair<const char*, const char*> kViews[] = {
    {"Whole picture", "none"}, {"Surface colour", "albedo"}, {"Normals", "normals"}, {"Wireframe", "wireframe"}, {"Ambient occlusion", "ambient_occlusion"}, {"Sun shadow", "sun_shadow"},
    {"Indirect light", "indirect"}, {"Reflections", "reflections"}, {"Lights only", "light_influence"}, {"Depth", "depth"}};
constexpr int kHeights[] = {480, 600, 960, 1440, 2160};
constexpr int kDrawingLimit = 60'000;                  // ms; the first picture may enlarge textures and build pipelines

QString number(double v, int digits) { return QString::number(v, 'f', digits); }
QString triple(const Json& j, int digits) { return QString("%1, %2, %3").arg(number(j.at(0), digits), number(j.at(1), digits), number(j.at(2), digits)); }
QImage picture_of(const std::vector<uint32_t>& rgba, int width, int height, QImage::Format format) { return QImage(reinterpret_cast<const uchar*>(rgba.data()), width, height, width * 4, format).copy(); }
void fill_rows(QTableWidget* t, const std::vector<QStringList>& rows) {
    t->setRowCount(int(rows.size()));
    for (size_t r = 0; r < rows.size(); ++r) for (int c = 0; c < rows[r].size(); ++c) t->setItem(int(r), c, new QTableWidgetItem(rows[r][c]));
    t->resizeColumnsToContents();
}

class GraphicsPage final : public Page {
public:
    explicit GraphicsPage(Project& p) : Page(p), view_(new ComparisonView) {
        live_ = new QPushButton("Start the game");
        live_->setToolTip("Runs your game without window and sound and stops it at the first step of the first level");
        advance_ = new QPushButton("Go on");
        advance_->setToolTip("Lets the game go on by this many steps and takes the picture then");
        steps_ = new QSpinBox;
        steps_->setRange(1, 100'000);
        steps_->setValue(250);
        steps_->setSuffix(" steps");
        steps_->setAccessibleName("Number of steps");
        autopilot_ = new QCheckBox("Plays by itself");
        autopilot_->setChecked(true);
        auto* open_replay = new QPushButton("Open replay…"), *open_frame = new QPushButton("Open frame…");
        position_ = new QSpinBox;
        position_->setPrefix("step ");
        position_->setAccessibleName("Step of the replay");
        show_step_ = new QPushButton("Show step");
        show_step_->setToolTip("Plays the recording in the background up to this step");
        source_ = new QLabel("Nothing loaded");
        auto* top = new QHBoxLayout;
        for (QWidget* w : std::initializer_list<QWidget*>{live_, advance_, steps_, autopilot_, open_replay, position_, show_step_, open_frame, source_}) top->addWidget(w);
        top->addStretch(1);

        preset_ = new QComboBox;
        preset_->setAccessibleName("Preset");
        for (int i = 0; i < int(Preset::Custom); ++i) preset_->addItem(text(preset_title(Preset(i))), QString(text(preset_name(Preset(i)))));
        preset_->setCurrentIndex(int(Preset::EnhancedHigh));
        part_ = new QComboBox;
        part_->setAccessibleName("Part of the picture");
        for (const auto& [title, name] : kViews) part_->addItem(title, QString(name));
        height_ = new QComboBox;
        height_->setAccessibleName("Lines of the picture");
        for (const int h : kHeights) height_->addItem(QString("%1 lines").arg(h), h);
        height_->setCurrentIndex(2);
        marks_ = new QCheckBox("Show places of lights");
        again_ = new QPushButton("Draw again");
        auto* bar = new QHBoxLayout;
        for (QWidget* w : std::initializer_list<QWidget*>{preset_, part_, height_, marks_, again_}) bar->addWidget(w);
        bar->addStretch(1);
        auto* left = new QWidget;
        auto* l = new QVBoxLayout(left);
        l->setContentsMargins(0, 0, 0, 0);
        l->addLayout(bar);
        l->addWidget(view_, 1);

        auto* features = new QWidget;
        auto* f = new QVBoxLayout(features);
        for (const Feature& feature : kFeatures) {
            auto* box = new QCheckBox(feature.title);
            box->setToolTip(feature.help);
            f->addWidget(box);
            boxes_.push_back(box);
            connect(box, &QCheckBox::toggled, this, [this] { draw(); });
        }
        auto* reset = new QPushButton("As in the preset");
        f->addWidget(reset);
        f->addStretch(1);
        passes_ = make_table({"Pass", "ms", "Share"});
        passes_->setAccessibleName("Time on the graphics card");
        device_ = make_table({"Property", "Value"});
        auto* time = new QSplitter(Qt::Vertical);
        time->addWidget(passes_);
        time->addWidget(device_);
        time->setSizes({420, 240});
        lights_ = make_table({"Light", "Place", "Colour", "Radius"});
        lights_->setSelectionMode(QAbstractItemView::SingleSelection);
        surfaces_ = make_table({"Material", "Drawn by the game", "Built anew", "Triangles", "Polish", "Own light"});
        texture_list_ = new QListWidget;
        texture_list_->setAccessibleName("Textures of the picture");
        texture_ = new PictureView;
        auto* textures = new QSplitter(Qt::Vertical);
        textures->addWidget(texture_list_);
        textures->addWidget(texture_);
        textures->setSizes({200, 440});
        tabs_ = new QTabWidget;
        tabs_->addTab(features, "Features");
        tabs_->addTab(time, "Time");
        tabs_->addTab(lights_, "Lights");
        tabs_->addTab(surfaces_, "Materials");
        tabs_->addTab(textures, "Textures");
        auto* all = new QSplitter;
        all->addWidget(left);
        all->addWidget(tabs_);
        all->setSizes({860, 380});
        all->setStretchFactor(0, 1);
        auto* outer = new QVBoxLayout(this);
        outer->addLayout(top);
        outer->addWidget(all, 1);

        connect(live_, &QPushButton::clicked, this, [this] { if (game_) project.stop_live(); else start_live(); });
        connect(advance_, &QPushButton::clicked, this, [this] { take(steps_->value()); });
        connect(autopilot_, &QCheckBox::toggled, this, [this](bool on) { command(QString("autopilot %1").arg(int(on))); });
        connect(open_replay, &QPushButton::clicked, this, [this] { choose(QFileDialog::getOpenFileName(this, "Open replay", QString::fromStdString(project.replay_dir().string()), "Replays (*.axyreplay)")); });
        connect(open_frame, &QPushButton::clicked, this, [this] { choose(QFileDialog::getOpenFileName(this, "Open frame", {}, "Frame files (*.frame)")); });
        connect(show_step_, &QPushButton::clicked, this, [this] { show_replay_step(); });
        connect(&project, &Project::running_changed, this, [this] { show_controls(); });
        connect(preset_, &QComboBox::currentIndexChanged, this, [this] { follow_preset(); });
        connect(reset, &QPushButton::clicked, this, [this] { follow_preset(); });
        connect(part_, &QComboBox::currentIndexChanged, this, [this] { draw(); });
        connect(again_, &QPushButton::clicked, this, [this] { draw(); });
        connect(height_, &QComboBox::currentIndexChanged, this, [this] { show_original(); draw(); });
        connect(marks_, &QCheckBox::toggled, this, [this] { mark_lights(); });
        connect(lights_, &QTableWidget::itemSelectionChanged, this, [this] { mark_lights(); });
        connect(texture_list_, &QListWidget::currentRowChanged, this, [this](int row) { show_texture(row); });
        limit_.setSingleShot(true);
        limit_.setInterval(kDrawingLimit);
        connect(&limit_, &QTimer::timeout, this, [this] { if (painter_) painter_->kill(); });
        follow_preset();
        show_controls();
    }
    ~GraphicsPage() override {
        if (game_) { game_->disconnect(this); project.stop_live(); }
        if (!painter_) return;
        painter_->disconnect(this);
        painter_->closeWriteChannel();
        if (!painter_->waitForFinished(asked_ ? 0 : 2000)) { painter_->kill(); painter_->waitForFinished(1000); }
    }
    // A frame, or a replay with the step to show: run.axyreplay@1200
    bool open(const QString& what, QString& error) override {
        const qsizetype at = what.lastIndexOf(".axyreplay@");
        const QString file = at < 0 ? what : what.left(at + 10);
        if (!file.endsWith(".axyreplay")) { if (!show_moment(file, error)) return false; source_->setText(QFileInfo(file).fileName()); return true; }
        Replay r;
        std::string e;
        if (!Replay::load(file.toStdString(), r, e)) { error = text(e); return false; }
        bool good = true;
        const int step = at < 0 ? int(r.steps / 2) : what.mid(at + 11).toInt(&good);
        if (!good || step < 1 || uint64_t(step) > r.steps) { error = QString("The replay has steps 1 to %1.").arg(r.steps); return false; }
        replay_ = file;
        position_->setRange(1, int(std::min<uint64_t>(r.steps, 1u << 30)));
        position_->setValue(step);
        show_controls();
        show_replay_step();
        return true;
    }
    void show_3d() override { marks_->setChecked(true); tabs_->setCurrentWidget(lights_); }
    bool busy() const override { return asked_ || taking_; }

private:
    // ---- where pictures come from --------------------------------------------------------------------
    void choose(const QString& file) {
        QString error;
        if (!file.isEmpty() && !open(file, error)) Q_EMIT status(error);
    }
    void show_controls() {
        live_->setText(game_ ? "Stop the game" : "Start the game");
        live_->setEnabled(game_ || (!project.catalog()->campaign().empty() && !project.running()));
        advance_->setEnabled(game_ && !taking_);
        show_step_->setEnabled(!replay_.isEmpty() && !project.running());
        position_->setEnabled(!replay_.isEmpty());
        again_->setEnabled(frame_ != nullptr);
    }
    QString next_file() { // earlier ones may still be read by airxonix-render
        const auto name = [](int n) { return QString("moment%1").arg(n); };
        for (const char* ending : {".frame", ".previous.frame", ".states"}) QFile::remove(project.scratch(name(taken_ - 2) + ending));
        return project.scratch(name(++taken_) + ".frame");
    }
    void command(const QString& line) { if (game_) game_->write((line + '\n').toUtf8()); }
    void start_live() {
        QString error;
        game_ = project.start_live({"--mode", "0", "--every", "1000000000"}, error); // only the pictures are of interest
        if (!game_) { Q_EMIT status(error); show_controls(); return; }
        connect(game_, &QProcess::readyReadStandardOutput, this, [this] { receive_from_game(); });
        connect(game_, &QProcess::finished, this, [this] {
            if (taking_) Q_EMIT status("The game has ended. " + (game_ ? QString::fromUtf8(game_->readAllStandardError()).trimmed() : QString()));
            game_ = nullptr;
            taking_ = false;
            show_controls();
        });
        command(QString("autopilot %1").arg(int(autopilot_->isChecked())));
        take(0);
    }
    void take(int steps) {
        if (steps) command(QString("step %1").arg(steps));
        waiting_for_ = next_file();
        taking_ = true;
        command("frame " + waiting_for_);
        Q_EMIT status(steps ? "The game goes on…" : "The game is starting…");
        show_controls();
    }
    void receive_from_game() {
        while (game_ && game_->canReadLine()) {
            const Json j = Json::parse(game_->readLine().toStdString(), nullptr, false);
            if (!j.is_object() || j.value("event", Json()) != "frame") continue;
            taking_ = false;
            QString error = "The game's picture cannot be written.";
            if (j.value("written", false) && show_moment(waiting_for_, error)) { source_->setText(QString("Level begun %1 steps ago").arg(j.value("step", 0ll))); Q_EMIT status("Taken from the running game."); }
            else Q_EMIT status(error);
            show_controls();
        }
    }
    void show_replay_step() {
        const int step = position_->value();
        const QString file = next_file();
        taking_ = true;
        Q_EMIT status("The recording is played in the background…");
        project.run_game({"--replay", replay_, "--frame", QString("%1:%2").arg(step).arg(file)}, this, [this, step, file](const QString& problem, const QString& output) {
            taking_ = false;
            QString error = problem;
            if (!problem.isEmpty() || !show_moment(file, error)) { Q_EMIT status(error); return; }
            source_->setText(QString("%1, step %2").arg(QFileInfo(replay_).fileName()).arg(step));
            Q_EMIT status(output.contains("\"diverged\":true") ? "The game went another way than when it was recorded; the picture is not that of the recording." : "Taken from the recording.");
        });
    }
    bool show_moment(const QString& file, QString& error) {
        std::string e;
        auto f = axy::gfx::load_frame(file.toStdString(), e);
        if (!f) { error = text(e); return false; }
        if (f->width <= 0 || f->height <= 0) { error = file + " holds no picture"; return false; }
        frame_ = std::move(f);
        file_ = file;
        new_file_ = true;
        view_->set_enhanced({});
        view_->set_lights({});
        show_original();
        fill_textures();
        show_controls();
        draw();
        return true;
    }
    void show_original() {
        if (!frame_) return;
        const int h = height_->currentData().toInt();
        const auto image = axy::gfx::rasterize(*frame_, int(std::lround(double(h) * frame_->width / frame_->height)), h);
        view_->set_original(picture_of(image.rgba, image.width, image.height, QImage::Format_RGBX8888));
    }

    // ---- features ------------------------------------------------------------------------------------
    Settings preset_settings() const { Settings s; s.apply(Preset(preset_->currentIndex())); return s; }
    void follow_preset() {
        const Settings s = preset_settings();
        for (size_t i = 0; i < boxes_.size(); ++i) { const QSignalBlocker quiet(boxes_[i]); boxes_[i]->setChecked(kFeatures[i].is_on(s)); boxes_[i]->setEnabled(s.graphics.enhanced && !(kFeatures[i].rays && no_rays_)); }
        part_->setEnabled(s.graphics.enhanced);
        draw();
    }
    Json changes() const {
        const Settings s = preset_settings();
        Json j = Json::object();
        for (size_t i = 0; i < boxes_.size(); ++i)
            if (const bool on = boxes_[i]->isChecked(); on != kFeatures[i].is_on(s)) j[kFeatures[i].key] = on ? kFeatures[i].on : std::string_view(kFeatures[i].key) == "graphics.bloom" ? "0" : "off";
        if (part_->currentIndex()) j["debug.view"] = part_->currentData().toString().toStdString();
        return j;
    }

    // ---- airxonix-render -----------------------------------------------------------------------------
    void draw() {
        if (!frame_) return;
        if (asked_) { again_wanted_ = true; return; }  // the newest wish counts
        if (!painter_ && !start_painter()) return;
        Json request{{"id", ++request_}, {"height", height_->currentData().toInt()}, {"picture", project.scratch("enhanced.rgba").toStdString()}, {"preset", preset_->currentData().toString().toStdString()}, {"settings", changes()}};
        if (new_file_) request["frame"] = file_.toStdString();
        new_file_ = false;
        asked_ = true;
        limit_.start();
        painter_->write(QByteArray::fromStdString(request.dump(-1, ' ', false, Json::error_handler_t::replace) + "\n"));
    }
    bool start_painter() {
        const QString program = Project::find_program("airxonix-render");
        if (program.isEmpty()) { fail("airxonix-render, which belongs to the editor, was not found."); return false; }
        auto* p = painter_ = new QProcess(this);
        new_file_ = true;
        connect(p, &QProcess::readyReadStandardOutput, this, [this] { while (painter_ && painter_->canReadLine()) receive_picture(painter_->readLine().toStdString()); });
        connect(p, &QProcess::finished, this, [this, p] { painter_ended(p, "The program that draws Enhanced stopped unexpectedly."); });
        connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) painter_ended(p, "The program that draws Enhanced cannot be started."); });
        p->start(program, QStringList());
        return painter_ != nullptr;
    }
    void painter_ended(QProcess* p, QString why) {
        if (painter_ != p) return;
        const QString problems = QString::fromUtf8(p->readAllStandardError()).trimmed();
        painter_ = nullptr;
        p->deleteLater();
        const bool was_asked = std::exchange(asked_, false);
        limit_.stop();
        again_wanted_ = false;                         // not at once with the same wish: the next change or "Draw again" tries anew
        if (was_asked) fail(why + (problems.isEmpty() ? "" : "\n" + problems.right(600)) + "\nThe original is not affected. “Draw again” starts it anew.");
    }
    void fail(const QString& why) {
        view_->set_enhanced({}, why);
        view_->set_lights({});
        for (QTableWidget* t : {passes_, device_, lights_, surfaces_}) t->setRowCount(0);
    }
    void receive_picture(const std::string& line) {
        const Json j = Json::parse(line, nullptr, false);
        if (!asked_ || !j.is_object() || j.value("id", Json()) != request_) return;
        asked_ = false;
        limit_.stop();
        if (std::exchange(again_wanted_, false)) { draw(); return; } // what came is already out of date
        if (!j.value("ok", false)) { new_file_ = true; fail(QString::fromStdString(j.value("error", std::string("no answer")))); return; }
        try { show_answer(j); } catch (const Json::exception&) { fail("The program that draws Enhanced belongs to another version."); }
    }
    void show_answer(const Json& j) {
        const int width = j.at("width"), height = j.at("height");
        QFile file(project.scratch("enhanced.rgba"));
        QByteArray data;
        if (file.open(QIODevice::ReadOnly)) data = file.readAll();
        if (width <= 0 || height <= 0 || data.size() != qsizetype(width) * height * 4) { fail("The picture was not written completely."); return; }
        view_->set_enhanced(QImage(reinterpret_cast<const uchar*>(data.constData()), width, height, width * 4, QImage::Format_RGBX8888).copy());

        const double total = j.at("gpu_ms");
        std::vector<QStringList> rows;
        for (const Json& p : j.at("passes")) rows.push_back({QString::fromStdString(p.at(0)), number(p.at(1), 3), total > 0 ? number(double(p.at(1)) * 100 / total, 0) + " %" : QString()});
        rows.push_back({"Whole picture", number(total, 3), ""});
        fill_rows(passes_, rows);
        const Json& d = j.at("device");
        no_rays_ = !d.at("ray_query").get<bool>();
        const bool enhanced = preset_settings().graphics.enhanced;
        for (size_t i = 0; i < boxes_.size(); ++i) if (kFeatures[i].rays) { boxes_[i]->setEnabled(enhanced && !no_rays_); boxes_[i]->setToolTip(no_rays_ ? "This graphics card or driver cannot trace rays" : kFeatures[i].help); }
        fill_pairs(device_, {{"Graphics card", QString::fromStdString(d.at("name"))}, {"Driver", QString::fromStdString(d.at("driver"))}, {"Interface", QString::fromStdString(d.at("backend"))}, {"Ray tracing", no_rays_ ? "not supported" : "supported"},
            {"Picture", QString("%1 × %2, scene at %3 %").arg(width).arg(height).arg(double(j.at("scale")) * 100, 0, 'f', 0)}, {"Draw calls", QString::number(j.at("draw_calls").get<int>())}, {"Triangles", QString::number(j.at("triangles").get<int>())},
            {"Video memory", QString("%1 MB").arg(double(d.at("video_memory")) / (1024 * 1024), 0, 'f', 0)},
            {"State of the game", j.at("state").get<bool>() ? QString("known, with %1 steps before").arg(j.at("history").get<int>()) : QString("missing: no field, lights and effects of Enhanced")}});

        std::vector<ShownLight> shown;
        rows.clear();
        for (const Json& l : j.at("lights")) {
            const Json &c = l.at("color"), &s = l.at("on_screen");
            const double r = c.at(0), g = c.at(1), b = c.at(2), top = std::max({r, g, b, 1e-6});
            const QColor colour = QColor::fromRgbF(float(std::sqrt(std::max(r, 0.0) / top)), float(std::sqrt(std::max(g, 0.0) / top)), float(std::sqrt(std::max(b, 0.0) / top)));
            shown.push_back(s.is_array() ? ShownLight{{double(s.at(0)) / width, double(s.at(1)) / height}, double(s.at(2)) / height, colour} : ShownLight{{-9, -9}, 0, colour});
            rows.push_back({QString::number(shown.size()), triple(l.at("position"), 3), triple(c, 2), number(l.at("radius"), 3)});
        }
        {
            const QSignalBlocker quiet(lights_);
            fill_rows(lights_, rows);
            for (size_t i = 0; i < shown.size(); ++i) lights_->item(int(i), 0)->setData(Qt::DecorationRole, shown[i].colour);
            lights_->resizeColumnToContents(0);
        }
        view_->set_lights(std::move(shown));
        mark_lights();
        rows.clear();
        for (const Json& s : j.at("surfaces")) rows.push_back({QString::fromStdString(s.at("name")), QString::number(s.at("draws").get<int>()), QString::number(s.at("built").get<int>()), QString::number(s.at("triangles").get<int>()), number(s.at("polish"), 2), number(s.at("glow"), 2)});
        fill_rows(surfaces_, rows);
    }
    void mark_lights() { const auto chosen = lights_->selectedItems(); view_->show_lights(marks_->isChecked(), chosen.isEmpty() ? -1 : chosen[0]->row()); }

    // ---- textures ------------------------------------------------------------------------------------
    void fill_textures() {
        texture_list_->clear();
        for (const auto& t : frame_->textures) texture_list_->addItem(QString("%1: %2 × %3").arg(t.id).arg(t.width).arg(t.height));
        texture_list_->setCurrentRow(frame_->textures.empty() ? -1 : 0);
    }
    void show_texture(int row) {
        if (!frame_ || row < 0 || size_t(row) >= frame_->textures.size()) { texture_->set_picture({}); return; }
        const auto& t = frame_->textures[size_t(row)];
        texture_->set_picture(picture_of(*t.rgba, t.width, t.height, QImage::Format_RGBA8888));
    }

    ComparisonView* view_;
    axy::gfx::FramePtr frame_;
    QString file_, replay_, waiting_for_;
    QPointer<QProcess> game_;
    QProcess* painter_ = nullptr;                      // airxonix-render; started with the first picture
    QTimer limit_;
    int request_ = 0, taken_ = 0;
    bool asked_ = false, again_wanted_ = false, new_file_ = false, taking_ = false, no_rays_ = false;
    std::vector<QCheckBox*> boxes_;                    // as kFeatures
    QPushButton *live_, *advance_, *show_step_, *again_;
    QSpinBox *steps_, *position_;
    QCheckBox *autopilot_, *marks_;
    QComboBox *preset_, *part_, *height_;
    QLabel* source_;
    QTableWidget *passes_, *device_, *lights_, *surfaces_;
    QListWidget* texture_list_;
    QTabWidget* tabs_;
    PictureView* texture_;
};
} // namespace
Page* make_graphics_page(Project& p) { return new GraphicsPage(p); }
} // namespace airxonix::editor
