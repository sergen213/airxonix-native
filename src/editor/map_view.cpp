#include "editor/map_view.h"
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <numbers>
#include "editor/widgets.h"

namespace airxonix::editor {
using namespace rules;
namespace {
constexpr double kPi = std::numbers::pi;
constexpr LayerInfo kLayers[] = {
    {kGround, "Ground", "The level's ground picture inside the clearing"},
    {kWalls, "Walls", "Wall blocks on the 20 x 20 grid"},
    {kObjects, "Stones and stumps", "Fixed objects of the level"},
    {kFood, "Fruit places", "First places of the fruit; without them the game draws places at random"},
    {kGates, "Gates", "Entrance in the south, exit in the north"},
    {kStart, "Start", "Start position and direction; the dotted line is the way the snake goes by itself"},
    {kCreatures, "Creature zones", "Where monsters, spiders and beetles live; numbers come from the level"},
    {kCollision, "Collision", "Exact size of what the game tests against the snake"},
    {kReach, "Reachable ground", "Green: the head can get there. Red: free but closed off. Blue: items may appear"},
    {kLight, "Light", "The light the game puts on the ground, darker towards the forest"},
    {kGridLines, "Grid", "The 20 x 20 cells of the wall map"},
    {kProblems, "Problems", "Marks the places the checks complain about"},
};
QColor with_alpha(QColor c, int a) { c.setAlpha(a); return c; }
} // namespace
std::span<const LayerInfo> layers() { return kLayers; }

MapView::MapView(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumSize(280, 280);
    setFocusPolicy(Qt::ClickFocus);
}
void MapView::set_level(const CustomLevel& l) {
    level_ = l;
    map_ = analyse(l.record, l.start);
    problems_ = validate(l);
    has_level_ = true;
    update();
}
void MapView::clear() { has_level_ = false; update(); }
void MapView::set_catalog(std::shared_ptr<const formats::Catalog> c) { catalog_ = std::move(c); textures_.clear(); update(); }
void MapView::set_layers(unsigned l) { layers_ = l; update(); }

QPointF MapView::to_screen(float x, float z) const { return {width() / 2.0 + offset_.x() + (x - kCentre) * scale_, height() / 2.0 + offset_.y() - (z - kCentre) * scale_}; }
Point2 MapView::to_field(QPointF p) const {
    return {float(kCentre + (p.x() - width() / 2.0 - offset_.x()) / scale_), float(kCentre - (p.y() - height() / 2.0 - offset_.y()) / scale_)};
}
QRectF MapView::disc(Point2 p, double r) const {
    const QPointF c = to_screen(p.x, p.z);
    return {c.x() - r * scale_, c.y() - r * scale_, 2 * r * scale_, 2 * r * scale_};
}
void MapView::fit() {
    fitted_ = true;
    offset_ = {};
    scale_ = std::min(width(), height()) / 0.46;
    update();
}
void MapView::zoom_by(double factor, QPointF around) {
    const Point2 fixed = to_field(around);
    const double least = std::min(width(), height()) / 0.8;
    scale_ = std::clamp(scale_ * factor, least, 60000.0);
    offset_ += around - to_screen(fixed.x, fixed.z);
    fitted_ = false;
    update();
}
void MapView::show_point(Point2 p) {
    fitted_ = false;
    scale_ = std::max(scale_, std::min(width(), height()) / 0.2);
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
    const Point2 p = to_field(e->position());
    const int column = int(std::floor((p.x - kGridOrigin) / kCell)), row = int(std::floor((p.z - kGridOrigin) / kCell));
    QString cell;
    if (column >= 0 && row >= 0 && column < kGrid && row < kGrid) cell = QString(", cell %1, %2%3").arg(column + 1).arg(row + 1).arg(has_level_ && level_.record.walls[row][column] ? " (wall)" : "");
    Q_EMIT hovered(QString("x %1, z %2%3").arg(p.x, 0, 'f', 4).arg(p.z, 0, 'f', 4).arg(cell));
}

const QImage* MapView::texture(const std::string& name) {
    if (!catalog_) return nullptr;
    if (const auto it = textures_.find(name); it != textures_.end()) return it->second.isNull() ? nullptr : &it->second;
    QImage image;
    std::string error;
    if (const auto* item = catalog_->find("texture/" + name))
        if (const auto p = catalog_->picture(*item, error)) image = to_image(*p);
    const QImage& kept = textures_[name] = image;
    return kept.isNull() ? nullptr : &kept;
}

void MapView::paint_ground(QPainter& p) {
    QPainterPath clearing;
    clearing.addEllipse(disc({kCentre, kCentre}, kClearingRadius));
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const auto& names = catalog_ ? catalog_->texture_names() : std::optional<TextureNames>{};
    const QImage* ground = (layers_ & kGround) && names && level_.record.floorTexture < names->floor.size() ? texture(names->floor[level_.record.floorTexture]) : nullptr;
    if (ground) { // u = (x - 0.3) * 30
        QBrush brush(*ground);
        const QPointF origin = to_screen(0.3f, 0.3f);
        const double s = scale_ / 30 / ground->width();
        brush.setTransform(QTransform(s, 0, 0, -s, origin.x(), origin.y()));
        p.fillPath(clearing, brush);
    } else p.fillPath(clearing, QColor(150, 134, 104));
    p.restore();
}
void MapView::paint_reach(QPainter& p) {
    QImage image(LevelMap::kSize, LevelMap::kSize, QImage::Format_ARGB32);
    for (int row = 0; row < LevelMap::kSize; ++row) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(LevelMap::kSize - 1 - row));
        for (int x = 0; x < LevelMap::kSize; ++x) {
            const uint8_t c = map_.cells[size_t(row * LevelMap::kSize + x)];
            line[x] = c & LevelMap::Reachable ? (c & LevelMap::Spawn ? qRgba(40, 150, 190, 120) : qRgba(60, 190, 80, 120)) : c & (LevelMap::Free | LevelMap::Spawn) ? qRgba(230, 40, 40, 170) : 0;
        }
    }
    constexpr float kEnd = LevelMap::kOrigin + LevelMap::kSize * LevelMap::kStep;
    p.drawImage(QRectF(to_screen(LevelMap::kOrigin, kEnd), to_screen(kEnd, LevelMap::kOrigin)), image);
}
void MapView::paint_walls(QPainter& p) {
    const auto& names = catalog_ ? catalog_->texture_names() : std::optional<TextureNames>{};
    const QImage* stone = names && level_.record.wallTexture < names->wall.size() ? texture(names->wall[level_.record.wallTexture]) : nullptr;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setPen(QPen(QColor(30, 26, 22), 1));
    for (int z = 0; z < kGrid; ++z)
        for (int x = 0; x < kGrid; ++x) {
            if (!level_.record.walls[z][x]) continue;
            const QRectF r(to_screen(kGridOrigin + float(x) * kCell, kGridOrigin + float(z + 1) * kCell), to_screen(kGridOrigin + float(x + 1) * kCell, kGridOrigin + float(z) * kCell));
            if (stone) p.drawImage(r, *stone); else p.fillRect(r, QColor(120, 82, 66));
            p.drawRect(r);
        }
    p.restore();
}
void MapView::paint_objects(QPainter& p) {
    if (layers_ & kObjects) {
        for (const Point2 s : points(level_.record.stumps)) {
            p.setPen(QPen(QColor(60, 38, 20), 1.5));
            p.setBrush(QColor(176, 128, 78));
            p.drawEllipse(disc(s, 0.006));
            p.setBrush(Qt::NoBrush);
            p.setPen(QColor(110, 74, 40));
            p.drawEllipse(disc(s, 0.0038));
            p.drawEllipse(disc(s, 0.0018));
        }
        p.setPen(QPen(QColor(45, 45, 48), 1.5));
        p.setBrush(QColor(146, 148, 154));
        for (const Point2 s : points(level_.record.stones)) p.drawEllipse(disc(s, 0.0035));
    }
    if (layers_ & kFood) {
        const LevelRecord& r = level_.record;
        for (size_t i = 0; i < level_.fruit_places.size(); ++i) { // the game sets apples, then cherries, then mushrooms
            const QColor c = i < r.appleCount ? QColor(222, 196, 40) : i < size_t(r.appleCount) + r.cherryCount ? QColor(140, 20, 60) : QColor(222, 60, 40);
            p.setPen(QPen(c.darker(180), 1.5));
            p.setBrush(c);
            p.drawEllipse(disc(level_.fruit_places[i], 0.0035));
        }
    }
    if (layers_ & kCollision) {
        p.setBrush(with_alpha(QColor(255, 60, 60), 50));
        p.setPen(QPen(QColor(255, 60, 60), 1.2));
        for (const Point2 s : points(level_.record.stumps)) p.drawEllipse(disc(s, kStumpRadius));
        for (int z = 0; z < kGrid; ++z)
            for (int x = 0; x < kGrid; ++x)
                if (level_.record.walls[z][x]) p.drawRect(QRectF(to_screen(kGridOrigin + float(x) * kCell, kGridOrigin + float(z + 1) * kCell), to_screen(kGridOrigin + float(x + 1) * kCell, kGridOrigin + float(z) * kCell)));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(disc({kCentre, kCentre}, kClearingRadius));
        p.setPen(QPen(QColor(255, 170, 40), 1.2, Qt::DashLine)); // the mouth eats within 0.004
        for (const Point2 s : points(level_.record.stones)) p.drawEllipse(disc(s, 0.004));
    }
}
void MapView::paint_creatures(QPainter& p) {
    const LevelRecord& r = level_.record;
    const auto label = [&](double degrees, double radius, const QString& t) {
        const double a = degrees * kPi / 180;
        const QPointF c = to_screen(float(kCentre + radius * std::cos(a)), float(kCentre + radius * std::sin(a)));
        const QRectF box = p.fontMetrics().boundingRect(t).adjusted(-5, -2, 5, 2);
        const QRectF at(c.x() - box.width() / 2, c.y() - box.height() / 2, box.width(), box.height());
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 20, 24, 210));
        p.drawRoundedRect(at, 4, 4);
        p.setPen(Qt::white);
        p.drawText(at, Qt::AlignCenter, t);
    };
    p.setBrush(Qt::NoBrush);
    if (r.monsterCount) { // equal sectors of 345 degrees; 15 stay free at the exit
        const double each = 345.0 / r.monsterCount;
        for (uint32_t i = 0; i < r.monsterCount; ++i) {
            const double from = 97.5 + each * i;
            p.setPen(QPen(QColor(230, 210, 60), 2));
            p.drawArc(disc({kCentre, kCentre}, 0.205), int((from + 2) * 16), int((each - 4) * 16));
            label(from + each / 2, 0.205, QString("monster %1").arg(i + 1));
        }
    }
    if (r.spiderCount) {
        p.setPen(QPen(QColor(200, 120, 255), 1.5, Qt::DashLine));
        p.drawEllipse(disc({kCentre, kCentre}, 0.05));
        p.drawEllipse(disc({kCentre, kCentre}, 0.178));
        label(315, 0.115, QString("%1 spiders").arg(r.spiderCount));
    }
    if (r.beetleCount) {
        p.setPen(QPen(QColor(90, 200, 230), 3));
        p.drawArc(disc({kCentre, kCentre}, 0.1425), 105 * 16, 146 * 16);
        p.drawArc(disc({kCentre, kCentre}, 0.1425), 289 * 16, 146 * 16);
        label(200, 0.1425, QString("%1 beetles").arg(r.beetleCount));
    }
    QStringList roaming;
    if (r.waspCount) roaming << QString("%1 wasps").arg(r.waspCount);
    if (r.thiefCount) roaming << QString("%1 thieves").arg(r.thiefCount);
    if (r.butterflyCount) roaming << QString("%1 butterflies").arg(r.butterflyCount);
    if (!roaming.isEmpty()) label(90, 0.02, roaming.join(", ") + " anywhere");
}
void MapView::paint_gates(QPainter& p) {
    const auto gate = [&](float from, float to, QColor c, const QString& name) {
        const QRectF r(to_screen(kExitLeft, to), to_screen(kExitRight, from));
        p.fillRect(r, with_alpha(c, 70));
        p.setPen(QPen(c, 1.5));
        p.drawLine(r.topLeft(), r.bottomLeft());
        p.drawLine(r.topRight(), r.bottomRight());
        p.drawText(r, Qt::AlignCenter, name);
    };
    gate(0.672f, 0.7f, QColor(90, 220, 110), "EXIT");
    gate(0.3f, 0.328f, QColor(120, 170, 255), {});
    p.setPen(QPen(QColor(90, 220, 110), 2, Qt::DashLine));
    p.drawLine(to_screen(kExitLeft, kExitZ), to_screen(kExitRight, kExitZ));
}
void MapView::paint_start(QPainter& p) {
    const double a = level_.start_heading * kPi / 180;
    const Point2 s = level_.start;
    const auto along = [&](double d) { return to_screen(float(s.x + d * std::cos(a)), float(s.z + d * std::sin(a))); };
    const QColor c(120, 170, 255);
    p.setPen(QPen(c, 2));
    p.setBrush(with_alpha(c, 120));
    p.drawEllipse(disc(s, 0.005));
    p.setPen(QPen(c, 2, Qt::DotLine));
    p.drawLine(along(0.005), along(kIntroTravel)); // the snake covers this by itself
    p.setPen(QPen(c, 2));
    for (const double side : {2.5, -2.5}) {
        const QPointF tip = along(kIntroTravel);
        p.drawLine(tip, tip + QPointF(std::cos(a + side), -std::sin(a + side)) * 0.008 * scale_);
    }
}

void MapView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(24, 34, 26));
    p.setRenderHint(QPainter::Antialiasing);
    if (!has_level_) {
        p.setPen(QColor(200, 205, 200));
        p.drawText(rect(), Qt::AlignCenter, "No level selected");
        return;
    }
    paint_ground(p);
    if (layers_ & kLight) { // full up to 0.13 from the centre, nothing at 0.17
        QRadialGradient g(to_screen(kCentre, kCentre), kClearingRadius * scale_);
        g.setColorAt(0, QColor(0, 0, 0, int(255 * night_)));
        g.setColorAt(0.13 / kClearingRadius, QColor(0, 0, 0, int(255 * night_)));
        g.setColorAt(0.17 / kClearingRadius, QColor(0, 0, 0, 255));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(disc({kCentre, kCentre}, kClearingRadius));
        if (level_.record.thunderstorm) { // blue is 20 of 255
            p.setCompositionMode(QPainter::CompositionMode_Multiply);
            p.setBrush(QColor(255, 255, 20));
            p.drawEllipse(disc({kCentre, kCentre}, kClearingRadius));
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
    }
    if (layers_ & kReach) paint_reach(p);
    if (layers_ & kGridLines) {
        p.setPen(QPen(QColor(255, 255, 255, 60), 1));
        for (int i = 0; i <= kGrid; ++i) {
            const float at = kGridOrigin + float(i) * kCell, end = kGridOrigin + kGrid * kCell;
            p.drawLine(to_screen(at, kGridOrigin), to_screen(at, end));
            p.drawLine(to_screen(kGridOrigin, at), to_screen(end, at));
        }
    }
    if (layers_ & kGates) paint_gates(p);
    if (layers_ & kStart) paint_start(p);
    if (layers_ & kWalls) paint_walls(p);
    paint_objects(p);
    if (layers_ & kCreatures) paint_creatures(p);
    if (overlay_) overlay_(p);
    paint_editing(p);
    if (layers_ & kProblems)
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
} // namespace airxonix::editor
