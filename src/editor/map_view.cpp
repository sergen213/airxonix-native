#include "editor/map_view.h"
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <numbers>
#include "editor/widgets.h"

namespace airxonix::editor {
namespace {
constexpr double kMiddle = kFieldCells / 2.0;
constexpr double kBallRadius = 1.5, kDeviceRadius = 1.8;    // cells, about the size of the drawn objects
constexpr int kPictureCells = 16;                           // one repetition of a ground picture
constexpr FieldPoint kMineEntry{32, 65}, kChaserStart{32, 32};
constexpr int kDiggerFirstCell = 16, kDiggerCells = 32;     // it begins somewhere in this square (0x4134C0)
constexpr LayerInfo kLayers[] = {
    {kPictures, "Pictures", "The game's own pictures for open and filled ground, else plain colours"},
    {kObstacles, "Obstacles", "Outlines of the obstacles in the record; they are ground that is filled at the start"},
    {kBalls, "Balls", "Given places and directions. Balls without a place are put down at random by the game"},
    {kStart, "Start", "Where the player begins"},
    {kEnemies, "Enemies", "Where mines, digger and chaser come from"},
    {kBallPlaces, "Random places", "Cells the game may choose for a ball without a given place"},
    {kRegions, "Regions", "Connected open ground, one colour each. A region without ball and digger is captured with the next line"},
    {kGridLines, "Grid", "The 64 x 64 cells"},
    {kProblems, "Problems", "Marks the places the checks complain about"},
};
QColor with_alpha(QColor c, int a) { c.setAlpha(a); return c; }
void arrow(QPainter& p, QPointF from, double angle, double length) { // angle counter-clockwise on screen
    const QPointF tip = from + QPointF(std::cos(angle), -std::sin(angle)) * length;
    p.drawLine(from, tip);
    for (const double side : {2.6, -2.6}) p.drawLine(tip, tip + QPointF(std::cos(angle + side), -std::sin(angle + side)) * std::min(length * 0.35, 9.0));
}
void label(QPainter& p, QPointF at, const QString& text) {
    QRectF box = QRectF(p.fontMetrics().boundingRect(text)).adjusted(-5, -2, 5, 2);
    box.moveCenter(at);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(20, 20, 24, 210));
    p.drawRoundedRect(box, 4, 4);
    p.setPen(Qt::white);
    p.drawText(box, Qt::AlignCenter, text);
}
} // namespace
std::span<const LayerInfo> layers() { return kLayers; }
QColor region_colour(uint16_t region) { return QColor::fromHsv((region * 137 + 60) % 360, 200, 230, 110); }
QColor ball_colour(bool hard) { return hard ? QColor(226, 84, 60) : QColor(66, 170, 214); }

MapView::MapView(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumSize(280, 280);
    setFocusPolicy(Qt::ClickFocus);
}
void MapView::set_level(const CustomLevel& l) {
    level_ = l;
    analysis_ = analyse(l);
    problems_ = validate(l);
    field_.reset();
    has_level_ = true;
    if (l.environment) set_environment(l.environment);
    update();
}
void MapView::set_field(std::shared_ptr<const FieldBytes> f) { field_ = std::move(f); update(); }
void MapView::clear() { has_level_ = false; update(); }
void MapView::set_catalog(std::shared_ptr<const formats::Catalog> c) { catalog_ = std::move(c); load_pictures(); update(); }
void MapView::set_environment(int number) { if (number != environment_) { environment_ = number; load_pictures(); update(); } }
void MapView::set_layers(unsigned l) { layers_ = l; update(); }
void MapView::load_pictures() {
    pictures_ = {};
    if (!catalog_ || environment_ < 1 || size_t(environment_) > catalog_->environments().size()) return;
    for (size_t i = 0; i < pictures_.size(); ++i) {
        std::string error;
        if (const auto* item = catalog_->find("texture/" + catalog_->environments()[size_t(environment_ - 1)][i]))
            if (const auto p = catalog_->picture(*item, error)) pictures_[i] = to_image(*p);
    }
}

QPointF MapView::to_screen(float x, float z) const { return {width() / 2.0 + offset_.x() + (x - kMiddle) * scale_, height() / 2.0 + offset_.y() - (z - kMiddle) * scale_}; }
FieldPoint MapView::to_field(QPointF p) const {
    return {float(kMiddle + (p.x() - width() / 2.0 - offset_.x()) / scale_), float(kMiddle - (p.y() - height() / 2.0 - offset_.y()) / scale_)};
}
QRectF MapView::disc(FieldPoint p, double r) const {
    const QPointF c = to_screen(p.x, p.z);
    return {c.x() - r * scale_, c.y() - r * scale_, 2 * r * scale_, 2 * r * scale_};
}
QRectF MapView::cells_on_screen(int left, int near_row, int columns, int rows) const { return {to_screen(float(left), float(near_row + rows)), to_screen(float(left + columns), float(near_row))}; }
void MapView::fit() {
    fitted_ = true;
    offset_ = {};
    scale_ = std::min(width(), height()) / 78.0;
    update();
}
void MapView::zoom_by(double factor, QPointF around) {
    const FieldPoint fixed = to_field(around);
    scale_ = std::clamp(scale_ * factor, std::min(width(), height()) / 130.0, 200.0);
    offset_ += around - to_screen(fixed.x, fixed.z);
    fitted_ = false;
    update();
}
void MapView::show_point(FieldPoint p) {
    fitted_ = false;
    scale_ = std::max(scale_, std::min(width(), height()) / 32.0);
    offset_ = {};
    offset_ = QPointF(width() / 2.0, height() / 2.0) - to_screen(p.x, p.z);
    update();
}
void MapView::resizeEvent(QResizeEvent*) { if (fitted_) fit(); }
void MapView::wheelEvent(QWheelEvent* e) { if (const int d = e->angleDelta().y()) zoom_by(std::pow(1.25, d / 120.0), e->position()); }
void MapView::mousePressEvent(QMouseEvent* e) { grabbed_ = e->position(); }
void MapView::mouseMoveEvent(QMouseEvent* e) {
    if (e->buttons() & (Qt::LeftButton | Qt::MiddleButton | Qt::RightButton)) {
        offset_ += e->position() - grabbed_;
        grabbed_ = e->position();
        fitted_ = false;
        update();
    }
    const FieldPoint p = to_field(e->position());
    const int x = int(std::floor(p.x)), z = int(std::floor(p.z));
    QString what = "outside the field";
    if (has_level_ && on_field(x, z)) {
        constexpr const char* kNames[] = {"open", "captured, rising", "filled", "trail"};
        what = kNames[size_t(ground_at(cell_index(x, z)))];
    }
    Q_EMIT hovered(QString("cell %1, %2: %3").arg(x).arg(z).arg(what));
}

MapView::Ground MapView::ground_at(size_t cell) const {
    if (!field_) return analysis_.filled[cell] ? Ground::Filled : Ground::Open;
    const uint8_t v = (*field_)[cell];
    return v == uint8_t(FieldCell::Trail) ? Ground::Trail : v == uint8_t(FieldCell::Filled) ? Ground::Filled : v & kFilledMask ? Ground::Rising : Ground::Open;
}
QBrush MapView::brush(size_t picture, QColor plain) const {
    const QImage& image = pictures_[picture];
    if (!(layers_ & kPictures) || image.isNull()) return plain;
    QBrush b(image);
    const QPointF origin = to_screen(0, 0);
    const double s = scale_ * kPictureCells / image.width();
    b.setTransform(QTransform(s, 0, 0, -s, origin.x(), origin.y()));
    return b;
}
void MapView::paint_ground(QPainter& p) {
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.fillRect(cells_on_screen(0, 0, kFieldCells, kFieldCells), brush(0, QColor(112, 112, 116)));
    const auto runs = [&](Ground wanted, const QBrush& b) { // whole runs, so that no seams show between cells
        for (int z = 0; z < kFieldCells; ++z)
            for (int x = 0; x < kFieldCells; ++x) {
                const int first = x;
                while (x < kFieldCells && ground_at(cell_index(x, z)) == wanted) ++x;
                if (x > first) p.fillRect(cells_on_screen(first, z, x - first, 1), b);
            }
    };
    runs(Ground::Filled, brush(2, QColor(176, 122, 78)));
    if (field_) { runs(Ground::Rising, QColor(236, 196, 96)); runs(Ground::Trail, QColor(250, 250, 160)); }
    // Edges between filled and open ground, where balls bounce.
    p.setPen(QPen(QColor(30, 24, 18), std::clamp(scale_ / 8, 1.0, 2.5)));
    const auto solid = [&](int x, int z) { const Ground g = ground_at(cell_index(x, z)); return g == Ground::Filled || g == Ground::Rising; };
    for (int z = 0; z < kFieldCells; ++z)
        for (int x = 0; x < kFieldCells; ++x) {
            if (x + 1 < kFieldCells && solid(x, z) != solid(x + 1, z)) p.drawLine(to_screen(float(x + 1), float(z)), to_screen(float(x + 1), float(z + 1)));
            if (z + 1 < kFieldCells && solid(x, z) != solid(x, z + 1)) p.drawLine(to_screen(float(x), float(z + 1)), to_screen(float(x + 1), float(z + 1)));
        }
    p.setRenderHint(QPainter::Antialiasing);
}
void MapView::paint_cells(QPainter& p, const std::function<QColor(size_t)>& colour) {
    QImage image(kFieldCells, kFieldCells, QImage::Format_ARGB32);
    for (int z = 0; z < kFieldCells; ++z)
        for (int x = 0; x < kFieldCells; ++x) image.setPixelColor(x, kFieldCells - 1 - z, colour(cell_index(x, z)));
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.drawImage(cells_on_screen(0, 0, kFieldCells, kFieldCells), image);
    p.restore();
}
void MapView::paint_obstacles(QPainter& p) {
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 170), 1.5, Qt::DashLine));
    const LevelRecord& r = level_.record;
    for (int i = 0; i < rules::kObstacles; ++i) {
        const int x = r.obstacle_centre_x[i], z = r.obstacle_centre_z[i], half = r.obstacle_half_size[i];
        if (ObstacleShape(r.obstacle_shape[i]) == ObstacleShape::Rectangle) p.drawRect(cells_on_screen(x - half, z - half, 2 * half, 2 * half));
        else if (ObstacleShape(r.obstacle_shape[i]) == ObstacleShape::Circle) p.drawEllipse(disc({float(x) + 0.5f, float(z) + 0.5f}, half));
    }
}
void MapView::paint_balls(QPainter& p) {
    const LevelRecord& r = level_.record;
    for (const BallStart& b : level_.ball_starts) {
        const QColor c = ball_colour(b.hard);
        const double angle = b.heading * std::numbers::pi / 180;
        p.setPen(QPen(c.darker(220), 1.5));
        p.setBrush(c);
        p.drawEllipse(disc(b.at, kBallRadius));
        p.setPen(QPen(Qt::white, 2));
        arrow(p, to_screen(b.at.x, b.at.z), angle, std::max(2.0, r.ball_speed * 0.4) * scale_); // the way of 0.4 seconds
    }
    const int left_over = r.soft_ball_count + r.hard_ball_count - int(level_.ball_starts.size());
    if (left_over <= 0) return;
    const auto given_hard = std::ranges::count(level_.ball_starts, true, &BallStart::hard);
    const int hard = r.hard_ball_count - int(given_hard);
    label(p, to_screen(float(kMiddle), -6.5f), QString("%1 soft and %2 hard balls at random places").arg(left_over - hard).arg(hard));
}
void MapView::paint_enemies(QPainter& p) {
    const LevelRecord& r = level_.record;
    if (r.mine_count) label(p, to_screen(kMineEntry.x, kMineEntry.z + 3.5f), QString("%1 mines drop here").arg(r.mine_count));
    if (r.digger_speed) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(120, 240, 130), 1.5, Qt::DashLine));
        p.drawRect(cells_on_screen(kDiggerFirstCell, kDiggerFirstCell, kDiggerCells, kDiggerCells));
        label(p, to_screen(float(kMiddle), kDiggerFirstCell), "the digger begins inside");
    }
    if (r.chaser_speed) {
        p.setPen(QPen(QColor(240, 120, 240), 2));
        p.setBrush(with_alpha(QColor(240, 120, 240), 60));
        p.drawEllipse(disc(kChaserStart, 2));
        label(p, to_screen(kChaserStart.x, kChaserStart.z + 4), "chaser");
    }
}
void MapView::paint_start(QPainter& p) {
    const auto cell = level_.player_start.value_or(rules::kOriginalStart);
    const FieldPoint at{float(cell.x) + 0.5f, float(cell.z) + 0.5f};
    p.setPen(QPen(QColor(10, 60, 60), 1.5));
    p.setBrush(QColor(40, 190, 170));
    p.drawEllipse(disc(at, kDeviceRadius));
    p.setPen(QPen(Qt::white, 2));
    const double reach = kDeviceRadius * scale_ * 1.2;
    const QPointF c = to_screen(at.x, at.z);
    p.drawLine(c - QPointF(reach, -reach / 3), c + QPointF(reach, -reach / 3));
}
void MapView::paint_problems(QPainter& p) {
    for (const Problem& problem : problems_) {
        if (!problem.where) continue;
        const QPointF c = to_screen(problem.where->x, problem.where->z);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(severity_colour(problem.severity), 2.5));
        p.drawEllipse(c, 13, 13);
        p.setBrush(severity_colour(problem.severity));
        p.setPen(Qt::white);
        const QRectF badge(c.x() + 6, c.y() - 20, 14, 14);
        p.drawEllipse(badge);
        p.drawText(badge, Qt::AlignCenter, "!");
    }
}

void MapView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(26, 30, 38));
    if (!has_level_) {
        p.setPen(QColor(200, 205, 210));
        p.drawText(rect(), Qt::AlignCenter, "No level selected");
        return;
    }
    paint_ground(p);
    if ((layers_ & kBallPlaces) && !field_) paint_cells(p, [&](size_t i) { return analysis_.ball_places[i] ? QColor(120, 255, 140, 90) : QColor(0, 0, 0, 0); });
    if (layers_ & kRegions) {
        Regions running;
        if (field_) {
            CellSet closed;
            for (size_t i = 0; i < closed.size(); ++i) closed.set(i, (*field_)[i] != 0);
            running = find_regions(closed);
        }
        const auto& number = field_ ? running.number : analysis_.regions.number;
        paint_cells(p, [&](size_t i) { return number[i] ? region_colour(number[i]) : QColor(0, 0, 0, 0); });
    }
    if ((layers_ & kGridLines) && scale_ > 2.5) {
        p.setRenderHint(QPainter::Antialiasing, false);
        for (int i = 0; i <= kFieldCells; ++i) {
            p.setPen(QPen(QColor(255, 255, 255, i % 8 ? 34 : 90), 1));
            p.drawLine(to_screen(float(i), 0), to_screen(float(i), float(kFieldCells)));
            p.drawLine(to_screen(0, float(i)), to_screen(float(kFieldCells), float(i)));
        }
        p.setRenderHint(QPainter::Antialiasing);
    }
    if (layers_ & kObstacles) paint_obstacles(p);
    if (!field_) { // these are places at the start
        if (layers_ & kEnemies) paint_enemies(p);
        if (layers_ & kStart) paint_start(p);
        if (layers_ & kBalls) paint_balls(p);
    }
    if (overlay_) overlay_(p);
    paint_editing(p);
    if (layers_ & kProblems) paint_problems(p);
}
} // namespace airxonix::editor
