#pragma once
// The field from above, its far edge at the top. Used read-only for original levels and recordings, and as the canvas of the
// level editor. Places are fractional cells.
#include <QImage>
#include <QWidget>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include "editor/trace.h"
#include "formats/catalog.h"
#include "game/levels.h"

namespace airxonix::editor {
enum Layer : unsigned {
    kPictures = 1, kObstacles = 2, kBalls = 4, kStart = 8, kEnemies = 16, kBallPlaces = 32, kRegions = 64, kGridLines = 128, kProblems = 256,
};
struct LayerInfo { Layer layer; const char *name, *help; };
std::span<const LayerInfo> layers();
inline constexpr unsigned kDefaultLayers = kPictures | kObstacles | kBalls | kStart | kEnemies | kProblems;
QColor region_colour(uint16_t region);       // see-through
QColor ball_colour(bool hard);

class MapView : public QWidget {
    Q_OBJECT
public:
    explicit MapView(QWidget* parent = nullptr);
    void set_level(const CustomLevel&);
    void clear();
    // A running field instead of the ground of the level: open, rising, filled and trail cells.
    void set_field(std::shared_ptr<const FieldBytes>);
    const CustomLevel& level() const { return level_; }
    const FieldAnalysis& analysis() const { return analysis_; }
    void set_catalog(std::shared_ptr<const formats::Catalog>);
    void set_environment(int number);        // whose pictures to show, 1 ... 12
    void set_layers(unsigned);
    unsigned shown_layers() const { return layers_; }
    void set_overlay(std::function<void(QPainter&)> f) { overlay_ = std::move(f); update(); } // drawn in screen coordinates
    void fit();
    void zoom_by(double factor, QPointF around);
    void show_point(FieldPoint);

    QPointF to_screen(float x, float z) const;
    FieldPoint to_field(QPointF) const;
    double scale() const { return scale_; }  // pixels per cell
    QSize sizeHint() const override { return {560, 560}; }
Q_SIGNALS:
    void hovered(QString);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override { fit(); }
    virtual void paint_editing(QPainter&) {}
    QRectF disc(FieldPoint, double radius) const;                 // on screen
    QRectF cells_on_screen(int left, int near_row, int columns, int rows) const;
private:
    enum class Ground : uint8_t { Open, Rising, Filled, Trail };
    Ground ground_at(size_t cell) const;
    QBrush brush(size_t picture, QColor plain) const;             // of the environment: 0 open, 1 background, 2 filled
    void load_pictures();
    void paint_ground(QPainter&);
    void paint_cells(QPainter&, const std::function<QColor(size_t)>&); // one colour per cell, transparent = none
    void paint_obstacles(QPainter&);
    void paint_balls(QPainter&);
    void paint_enemies(QPainter&);
    void paint_start(QPainter&);
    void paint_problems(QPainter&);

    CustomLevel level_;
    FieldAnalysis analysis_;
    std::shared_ptr<const FieldBytes> field_;
    std::vector<Problem> problems_;
    std::shared_ptr<const formats::Catalog> catalog_;
    std::array<QImage, 3> pictures_;
    std::function<void(QPainter&)> overlay_;
    unsigned layers_ = kDefaultLayers;
    int environment_ = 1;
    bool has_level_ = false, fitted_ = true;
    double scale_ = 8;
    QPointF offset_, grabbed_;
};
} // namespace airxonix::editor
