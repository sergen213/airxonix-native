#include "editor/level_canvas.h"
#include <QApplication>
#include <QClipboard>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace airxonix::editor {
namespace {
constexpr float kHandleDistance = 6, kGrabRadius = 1.6f;   // cells
constexpr float kRadian = std::numbers::pi_v<float> / 180;
}

LevelCanvas::LevelCanvas(LevelDocument& d, QWidget* parent) : MapView(parent), document_(d) {
    setFocusPolicy(Qt::StrongFocus);
    connect(&document_, &LevelDocument::changed, this, [this] {
        if (selected_.kind != ObjectKind::None && !document_.position(selected_)) { selected_ = {}; Q_EMIT selection_changed(); }
    });
}
void LevelCanvas::set_tool(Tool t) {
    tool_ = t;
    setCursor(t == Tool::Select ? Qt::ArrowCursor : Qt::CrossCursor);
    if (t != Tool::Select) clear_selection();
    update();
}
void LevelCanvas::select(ObjectRef o) { selected_ = o; area_.reset(); Q_EMIT selection_changed(); update(); }
void LevelCanvas::select_area(QRect cells) {
    selected_ = {};
    cells = cells.intersected(kField);
    area_ = cells.isEmpty() ? std::nullopt : std::optional(cells);
    Q_EMIT selection_changed();
    update();
}
void LevelCanvas::clear_selection() { select({}); }
bool LevelCanvas::delete_selection() {
    if (area_) document_.erase(*area_);
    else if (selected_.kind != ObjectKind::None) { const ObjectRef o = selected_; clear_selection(); document_.remove(o); }
    else return false;
    return true;
}
void LevelCanvas::copy() {
    if (!area_ && selected_.kind != ObjectKind::Ball && selected_.kind != ObjectKind::Obstacle) { Q_EMIT refused("Select a ball or an obstacle, or drag over an area first."); return; }
    Fragment f;
    if (area_) f = document_.copy(*area_);
    else if (selected_.kind == ObjectKind::Ball) {
        BallStart b = document_.level().ball_starts[size_t(selected_.index)];
        b.at = {b.at.x - std::floor(b.at.x), b.at.z - std::floor(b.at.z)};
        f = {1, 1, {}, {}, {b}};
    } else {
        Obstacle o = obstacles_of(document_.level().record)[size_t(selected_.index)];
        const int side = std::min(2 * o.half_size, kFieldCells);
        o.centre_x = o.centre_z = side / 2;
        f = {side, side, {}, {o}, {}};
    }
    if (f.empty()) Q_EMIT refused("There is nothing of your own in this area."); else QApplication::clipboard()->setText(f.to_text());
}
bool LevelCanvas::paste() {
    const auto f = Fragment::from_text(QApplication::clipboard()->text());
    if (!f) { Q_EMIT refused("The clipboard holds no piece of a level."); return false; }
    QPoint corner(1, 1);
    if (area_) corner = area_->topLeft();
    else if (hover_) corner = cell_at(*hover_);
    corner = {std::clamp(corner.x(), 0, kFieldCells - 1), std::clamp(corner.y(), 0, kFieldCells - 1)};
    document_.paste(*f, corner);
    select_area({corner, QSize(f->columns, f->rows)});
    return true;
}

QPoint LevelCanvas::cell_at(FieldPoint p) { return {int(std::floor(p.x)), int(std::floor(p.z))}; }
QRect LevelCanvas::brush_cells(FieldPoint p) const { return {cell_at(p) - QPoint((brush_ - 1) / 2, (brush_ - 1) / 2), QSize(brush_, brush_)}; }
std::optional<FieldPoint> LevelCanvas::direction_handle() const {
    if (selected_.kind != ObjectKind::Ball || !document_.position(selected_)) return std::nullopt;
    const BallStart& b = document_.level().ball_starts[size_t(selected_.index)];
    return FieldPoint{b.at.x + kHandleDistance * std::cos(b.heading * kRadian), b.at.z + kHandleDistance * std::sin(b.heading * kRadian)};
}
void LevelCanvas::apply(FieldPoint p, bool first, bool free) {
    const ObstacleShape shape = tool_ == Tool::Circle ? ObstacleShape::Circle : ObstacleShape::Rectangle;
    switch (tool_) {
    case Tool::Fill: case Tool::Erase: {
        const QRect cells = brush_cells(p).intersected(kField);
        if (cells.isEmpty() && first) Q_EMIT refused("Only the 64 x 64 cells of the field can be filled.");
        for (int z = cells.top(); z <= cells.bottom(); ++z) for (int x = cells.left(); x <= cells.right(); ++x) document_.fill_cell({x, z}, !erasing_, stroke_);
        if (erasing_ && tool_ == Tool::Erase && first)
            if (const ObjectRef o = document_.find(p, kGrabRadius); o.kind == ObjectKind::Ball || o.kind == ObjectKind::Obstacle) document_.remove(o);
        return;
    }
    case Tool::Rectangle: case Tool::Circle: { // press for the centre, drag for the size
        const Obstacle wanted{shape, int(std::lround(pressed_.x - (shape == ObstacleShape::Circle ? 0.5f : 0))), int(std::lround(pressed_.z - (shape == ObstacleShape::Circle ? 0.5f : 0))),
            std::clamp(int(std::lround(std::max(std::abs(p.x - pressed_.x), std::abs(p.z - pressed_.z)))), first ? 3 : 1, kFieldCells / 2)};
        if (first) {
            if (!document_.add_obstacle(wanted, stroke_)) { dragging_ = false; Q_EMIT refused("A level holds five obstacles. “Obstacles to cells” makes room, or draw with Fill."); return; }
        } else document_.change_obstacle(int(obstacles_of(document_.level().record).size()) - 1, wanted, stroke_);
        return;
    }
    case Tool::SoftBall: case Tool::HardBall:
        if (!first) return;
        if (!kField.contains(cell_at(p))) Q_EMIT refused("Balls belong on the field.");
        else if (!document_.add_ball(LevelDocument::snap(p, free ? 0 : snap_), tool_ == Tool::HardBall)) Q_EMIT refused(QString("The game has room for %1 balls.").arg(kBallCapacity));
        else { selected_ = {ObjectKind::Ball, int(document_.level().ball_starts.size()) - 1}; turning_ = true; Q_EMIT selection_changed(); } // dragging on gives the direction
        return;
    case Tool::Start: document_.place_start(p, stroke_); return;
    case Tool::Select: return;
    }
}

void LevelCanvas::mousePressEvent(QMouseEvent* e) {
    MapView::mousePressEvent(e);
    if (e->button() != Qt::LeftButton && !(e->button() == Qt::RightButton && tool_ == Tool::Fill)) return;
    const FieldPoint p = to_field(e->position());
    stroke_ = document_.new_stroke();
    erasing_ = tool_ == Tool::Erase || e->button() == Qt::RightButton;
    dragging_ = true;
    turning_ = false;
    pressed_ = p;
    if (tool_ != Tool::Select) { apply(p, true, e->modifiers() & Qt::AltModifier); return; }
    const float radius = std::max(kGrabRadius, float(8 / scale()));
    if (const auto handle = direction_handle(); handle && std::hypot(handle->x - p.x, handle->z - p.z) < radius) { turning_ = true; return; }
    const ObjectRef o = document_.find(p, radius);
    if (o.kind != ObjectKind::None) {
        const FieldPoint at = *document_.position(o);
        grab_offset_ = {at.x - p.x, at.z - p.z};
        select(o);
    } else {
        clear_selection();
        area_from_ = cell_at(p);
    }
}
void LevelCanvas::mouseMoveEvent(QMouseEvent* e) {
    const FieldPoint p = to_field(e->position());
    hover_ = p;
    const bool free = e->modifiers() & Qt::AltModifier;
    if (!dragging_) { // the map itself moves with the middle button, and with the right one where that has no other use
        MapView::mouseMoveEvent(e);
        update();
        return;
    }
    if (turning_) {
        const auto at = document_.position(selected_);
        if (!at || std::hypot(p.x - at->x, p.z - at->z) < 1) return;
        const float heading = std::atan2(p.z - at->z, p.x - at->x) / kRadian;
        document_.turn_ball(selected_.index, std::fmod((free ? heading : std::round(heading / 5) * 5) + 360, 360.f), stroke_);
        Q_EMIT selection_changed();
    } else if (tool_ != Tool::Select) apply(p, false, free);
    else if (selected_.kind != ObjectKind::None) {
        const FieldPoint to{p.x + grab_offset_.x, p.z + grab_offset_.z};
        document_.move(selected_, selected_.kind == ObjectKind::Ball && !free ? LevelDocument::snap(to, snap_) : to, stroke_);
        Q_EMIT selection_changed();
    } else if (area_from_) {
        const QPoint a = *area_from_, b = cell_at(p);
        select_area(QRect(QPoint(std::min(a.x(), b.x()), std::min(a.y(), b.y())), QPoint(std::max(a.x(), b.x()), std::max(a.y(), b.y()))));
    }
}
void LevelCanvas::mouseReleaseEvent(QMouseEvent*) { dragging_ = turning_ = false; area_from_.reset(); }
void LevelCanvas::keyPressEvent(QKeyEvent* e) {
    float dx = 0, dz = 0;
    const float step = selected_.kind == ObjectKind::Ball ? (e->modifiers() & Qt::ShiftModifier ? 0.1f : std::max(snap_, 0.5f)) : 1;
    switch (e->key()) {
    case Qt::Key_Delete: case Qt::Key_Backspace: delete_selection(); return;
    case Qt::Key_Escape: clear_selection(); return;
    case Qt::Key_Left: dx = -step; break;
    case Qt::Key_Right: dx = step; break;
    case Qt::Key_Up: dz = step; break;
    case Qt::Key_Down: dz = -step; break;
    default: MapView::keyPressEvent(e); return;
    }
    if (const auto at = document_.position(selected_)) { document_.move(selected_, {at->x + dx, at->z + dz}, document_.new_stroke()); Q_EMIT selection_changed(); }
}

void LevelCanvas::paint_editing(QPainter& p) {
    const QColor mark(90, 190, 255);
    p.setPen(QPen(Qt::white, 1.5, Qt::DashLine));
    p.setBrush(QColor(90, 160, 255, 60));
    if (area_) p.drawRect(cells_on_screen(area_->left(), area_->top(), area_->width(), area_->height()));
    if (const auto o = document_.position(selected_)) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(mark, 2.5));
        if (selected_.kind == ObjectKind::Obstacle) {
            const Obstacle at = obstacles_of(document_.level().record)[size_t(selected_.index)];
            const QRectF r = disc(*o, at.half_size);
            if (at.shape == ObstacleShape::Circle) p.drawEllipse(r); else p.drawRect(r);
        } else p.drawEllipse(disc(*o, 2.4));
        if (const auto handle = direction_handle()) { p.setBrush(mark); p.drawEllipse(to_screen(handle->x, handle->z), 5, 5); }
    }
    if (!hover_ || !underMouse() || tool_ == Tool::Select || dragging_) return;
    p.setPen(QPen(QColor(255, 255, 255, 200), 1.5));
    p.setBrush(QColor(255, 255, 255, 50));
    if (tool_ == Tool::Fill || tool_ == Tool::Erase) {
        const QRect c = brush_cells(*hover_);
        p.drawRect(cells_on_screen(c.left(), c.top(), c.width(), c.height()));
    } else if (tool_ == Tool::Rectangle) p.drawRect(disc({std::round(hover_->x), std::round(hover_->z)}, 3));
    else p.drawEllipse(disc(tool_ == Tool::Circle ? *hover_ : LevelDocument::snap(*hover_, tool_ == Tool::Start ? 1 : snap_), tool_ == Tool::Circle ? 3 : 1.5));
}
} // namespace airxonix::editor
