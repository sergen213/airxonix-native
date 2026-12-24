#pragma once
// The map as an editing surface: turns mouse and keys into edits of a LevelDocument.
#include <optional>
#include "editor/level_document.h"
#include "editor/map_view.h"

namespace airxonix::editor {
enum class Tool { Select, Fill, Erase, Rectangle, Circle, SoftBall, HardBall, Start };
class LevelCanvas final : public MapView {
    Q_OBJECT
public:
    explicit LevelCanvas(LevelDocument&, QWidget* parent = nullptr);
    void set_tool(Tool);
    Tool tool() const { return tool_; }
    void set_snap(float step) { snap_ = step; }          // cells, 0 = off; for balls, the rest lies on whole cells anyway
    void set_brush(int cells) { brush_ = cells; update(); } // side of the square that Fill and Erase draw with
    ObjectRef selected() const { return selected_; }
    std::optional<QRect> area() const { return area_; }  // selected cells
    void select(ObjectRef);
    void select_area(QRect cells);
    void clear_selection();
    bool delete_selection();
    void copy();
    bool paste();                                         // at the selected area, else under the pointer
Q_SIGNALS:
    void selection_changed();
    void refused(QString);
protected:
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override { mousePressEvent(e); }
    void keyPressEvent(QKeyEvent*) override;
    void leaveEvent(QEvent*) override { hover_.reset(); update(); }
    void paint_editing(QPainter&) override;
private:
    static QPoint cell_at(FieldPoint);                    // may lie outside the field
    QRect brush_cells(FieldPoint) const;
    std::optional<FieldPoint> direction_handle() const;   // of the selected ball: dragging it turns the ball
    void apply(FieldPoint, bool first, bool free);
    LevelDocument& document_;
    Tool tool_ = Tool::Select;
    float snap_ = 1;
    int brush_ = 1;
    ObjectRef selected_;
    std::optional<QRect> area_;
    std::optional<QPoint> area_from_;
    std::optional<FieldPoint> hover_;
    FieldPoint grab_offset_{}, pressed_{};
    bool dragging_ = false, erasing_ = false, turning_ = false;
    int stroke_ = -1;
};
} // namespace airxonix::editor
