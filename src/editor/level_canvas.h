#pragma once
// The map as an editing surface: turns mouse and keys into edits of a LevelDocument.
#include <optional>
#include "editor/level_document.h"
#include "editor/map_view.h"

namespace airxonix::editor {
enum class Tool { Select, Wall, Erase, Stone, Stump, Fruit, Start };
class LevelCanvas final : public MapView {
    Q_OBJECT
public:
    explicit LevelCanvas(LevelDocument&, QWidget* parent = nullptr);
    void set_tool(Tool);
    Tool tool() const { return tool_; }
    void set_snap(float step) { snap_ = step; }     // 0 = off
    ObjectRef selected() const { return selected_; }
    std::optional<QRect> area() const { return area_; } // selected cells
    void select(ObjectRef);
    void select_area(QRect cells);
    void clear_selection();
    bool delete_selection();
    void copy();
    bool paste();                                    // at the selected area, else where it came from
Q_SIGNALS:
    void selection_changed();
    void refused(QString);
protected:
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override { mousePressEvent(e); }
    void keyPressEvent(QKeyEvent*) override;
    void paint_editing(QPainter&) override;
private:
    QPoint cell_at(Point2) const;                   // may lie outside the grid
    void apply(Point2, bool first);
    LevelDocument& document_;
    Tool tool_ = Tool::Select;
    float snap_ = rules::kCell / 2;
    ObjectRef selected_;
    std::optional<QRect> area_;
    std::optional<QPoint> area_from_;
    std::optional<Point2> hover_;
    Point2 grab_offset_{};
    bool dragging_ = false, erasing_ = false;
    int stroke_ = -1;
};
} // namespace airxonix::editor
