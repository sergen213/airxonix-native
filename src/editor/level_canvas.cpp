#include "editor/level_canvas.h"
#include <QApplication>
#include <QClipboard>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace airxonix::editor {
using namespace rules;
namespace {
const QRect kWholeGrid(0, 0, kGrid, kGrid);
ObjectKind kind_of(Tool t) {
    switch (t) {
    case Tool::Stone: return ObjectKind::Stone; case Tool::Stump: return ObjectKind::Stump;
    case Tool::Fruit: return ObjectKind::Fruit; case Tool::Start: return ObjectKind::Start; default: return ObjectKind::None;
    }
}
} // namespace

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
    cells = cells.intersected(Fragment::kField);
    area_ = cells.isEmpty() ? std::nullopt : std::optional(cells);
    Q_EMIT selection_changed();
    update();
}
void LevelCanvas::clear_selection() { select({}); }
bool LevelCanvas::delete_selection() {
    if (area_) document_.erase(*area_);
    else if (selected_.kind == ObjectKind::Start) { Q_EMIT refused("Every level needs a start; move it instead."); return false; }
    else if (selected_.kind != ObjectKind::None) { const ObjectRef o = selected_; clear_selection(); document_.remove(o); }
    else return false;
    return true;
}
void LevelCanvas::copy() {
    if (!area_ && selected_.kind == ObjectKind::None) { Q_EMIT refused("Select an object or drag over an area first."); return; }
    QRect cells = area_.value_or(QRect());
    if (!area_) {
        const auto p = document_.position(selected_);
        cells = QRect(cell_at(p.value_or(Point2{kCentre, kCentre})), QSize(1, 1)).intersected(Fragment::kField);
    }
    const Fragment f = document_.copy(cells);
    if (f.empty()) Q_EMIT refused("There is nothing in this area."); else QApplication::clipboard()->setText(f.to_text());
}
bool LevelCanvas::paste() {
    const auto f = Fragment::from_text(QApplication::clipboard()->text());
    if (!f) { Q_EMIT refused("The clipboard holds no piece of a level."); return false; }
    QPoint corner(0, 0);
    if (area_) corner = area_->topLeft();
    else if (hover_) corner = cell_at(*hover_);
    constexpr QRect kField = Fragment::kField;
    corner = {std::clamp(corner.x(), kField.left(), kField.right()), std::clamp(corner.y(), kField.top(), kField.bottom())};
    document_.paste(*f, corner);
    select_area({corner, QSize(f->columns, f->rows)});
    return true;
}

QPoint LevelCanvas::cell_at(Point2 p) const { return {int(std::floor((p.x - kGridOrigin) / kCell)), int(std::floor((p.z - kGridOrigin) / kCell))}; }
void LevelCanvas::apply(Point2 p, bool first) {
    if (tool_ == Tool::Wall || tool_ == Tool::Erase) {
        const QPoint c = cell_at(p);
        if (kWholeGrid.contains(c)) document_.set_wall(c, !erasing_, stroke_);
        else if (first && !erasing_) Q_EMIT refused("Walls exist only on the 20 x 20 cells in the middle.");
        if (erasing_ && tool_ == Tool::Erase)
            if (const ObjectRef o = document_.find(p, 0.006f); o.kind != ObjectKind::None && o.kind != ObjectKind::Start) document_.remove(o);
        return;
    }
    if (!first) return;
    const ObjectKind k = kind_of(tool_);
    if (!document_.add(k, LevelDocument::snap(p, snap_)))
        Q_EMIT refused(k == ObjectKind::Fruit ? "Every fruit has a place already; raise the numbers of fruit first." : "The game has no room for more of these.");
}

void LevelCanvas::mousePressEvent(QMouseEvent* e) {
    MapView::mousePressEvent(e);
    if (e->button() != Qt::LeftButton && !(e->button() == Qt::RightButton && tool_ == Tool::Wall)) return;
    const Point2 p = to_field(e->position());
    stroke_ = document_.new_stroke();
    erasing_ = tool_ == Tool::Erase || e->button() == Qt::RightButton;
    dragging_ = true;
    if (tool_ != Tool::Select) { apply(p, true); return; }
    const ObjectRef o = document_.find(p, std::max(0.006f, float(8 / scale())));
    if (o.kind != ObjectKind::None) {
        const Point2 at = document_.position(o).value();
        grab_offset_ = {at.x - p.x, at.z - p.z};
        select(o);
    } else {
        clear_selection();
        area_from_ = cell_at(p);
    }
}
void LevelCanvas::mouseMoveEvent(QMouseEvent* e) {
    const Point2 p = to_field(e->position());
    hover_ = p;
    if (!dragging_) { // the map itself moves with the middle button, and with the right one where that has no other use
        MapView::mouseMoveEvent(e);
        update();
        return;
    }
    if (tool_ != Tool::Select) apply(p, false);
    else if (selected_.kind != ObjectKind::None) {
        const Point2 to = LevelDocument::snap({p.x + grab_offset_.x, p.z + grab_offset_.z}, e->modifiers() & Qt::AltModifier ? 0 : snap_);
        document_.move(selected_, to, stroke_);
        Q_EMIT selection_changed();
    } else if (area_from_) {
        const QPoint a = *area_from_, b = cell_at(p);
        select_area(QRect(QPoint(std::min(a.x(), b.x()), std::min(a.y(), b.y())), QPoint(std::max(a.x(), b.x()), std::max(a.y(), b.y()))));
    }
}
void LevelCanvas::mouseReleaseEvent(QMouseEvent*) { dragging_ = false; area_from_.reset(); }
void LevelCanvas::keyPressEvent(QKeyEvent* e) {
    const auto o = document_.position(selected_);
    const float step = e->modifiers() & Qt::ShiftModifier ? 0.001f : snap_ > 0 ? snap_ : 0.002f;
    float dx = 0, dz = 0;
    switch (e->key()) {
    case Qt::Key_Delete: case Qt::Key_Backspace: delete_selection(); return;
    case Qt::Key_Escape: clear_selection(); return;
    case Qt::Key_Left: dx = -step; break;
    case Qt::Key_Right: dx = step; break;
    case Qt::Key_Up: dz = step; break;
    case Qt::Key_Down: dz = -step; break;
    default: MapView::keyPressEvent(e); return;
    }
    if (o) { document_.move(selected_, {o->x + dx, o->z + dz}, document_.new_stroke()); Q_EMIT selection_changed(); }
}

void LevelCanvas::paint_editing(QPainter& p) {
    const auto cells = [&](QRect r) {
        return QRectF(to_screen(kGridOrigin + float(r.left()) * kCell, kGridOrigin + float(r.bottom() + 1) * kCell), to_screen(kGridOrigin + float(r.right() + 1) * kCell, kGridOrigin + float(r.top()) * kCell));
    };
    p.setPen(QPen(QColor(255, 255, 255), 1.5, Qt::DashLine));
    p.setBrush(QColor(90, 160, 255, 60));
    if (area_) p.drawRect(cells(*area_));
    if (const auto o = document_.position(selected_)) { p.setBrush(Qt::NoBrush); p.setPen(QPen(QColor(90, 190, 255), 2.5)); p.drawEllipse(disc(*o, 0.0085)); }
    if (!hover_ || !underMouse() || tool_ == Tool::Select) return;
    p.setPen(QPen(QColor(255, 255, 255, 200), 1.5));
    p.setBrush(QColor(255, 255, 255, 50));
    if (tool_ == Tool::Wall || tool_ == Tool::Erase) {
        if (const QPoint c = cell_at(*hover_); kWholeGrid.contains(c)) p.drawRect(cells({c, QSize(1, 1)}));
    } else p.drawEllipse(disc(LevelDocument::snap(*hover_, snap_), tool_ == Tool::Stump ? 0.006 : 0.004));
}
} // namespace airxonix::editor
