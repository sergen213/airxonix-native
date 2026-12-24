#pragma once
// The playing field from above, the exit at the top. Used read-only for original levels and recordings, and as the canvas
// of the level editor.
#include <QImage>
#include <QPainterPath>
#include <QWidget>
#include <functional>
#include <map>
#include <memory>
#include "formats/catalog.h"
#include "game/levels.h"

namespace airxonix::editor {
enum Layer : unsigned {
    kGround = 1, kWalls = 2, kObjects = 4, kFood = 8, kGates = 16, kCreatures = 32, kCollision = 64, kReach = 128, kLight = 256, kGridLines = 512, kProblems = 1024, kStart = 2048,
};
struct LayerInfo { Layer layer; const char *name, *help; };
std::span<const LayerInfo> layers();
inline constexpr unsigned kDefaultLayers = kGround | kWalls | kObjects | kFood | kGates | kStart | kProblems;

class MapView : public QWidget {
    Q_OBJECT
public:
    explicit MapView(QWidget* parent = nullptr);
    void set_level(const CustomLevel&);  // an original record is shown as a level with the default start
    void clear();
    const CustomLevel& level() const { return level_; }
    const LevelMap& analysis() const { return map_; }
    void set_catalog(std::shared_ptr<const formats::Catalog>);
    void set_layers(unsigned);
    unsigned shown_layers() const { return layers_; }
    void set_overlay(std::function<void(QPainter&)> f) { overlay_ = std::move(f); update(); } // drawn in screen coordinates
    void set_night(double fraction) { night_ = fraction; update(); }                         // 0 = day, 1 = after dusk; with kLight
    void fit();
    void zoom_by(double factor, QPointF around);
    void show_point(Point2);

    QPointF to_screen(float x, float z) const;
    Point2 to_field(QPointF) const;
    double scale() const { return scale_; }          // pixels per unit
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
    QRectF disc(Point2, double radius) const;        // on screen
private:
    const QImage* texture(const std::string& name);
    void paint_ground(QPainter&);
    void paint_reach(QPainter&);
    void paint_walls(QPainter&);
    void paint_objects(QPainter&);
    void paint_creatures(QPainter&);
    void paint_gates(QPainter&);
    void paint_start(QPainter&);

    CustomLevel level_;
    LevelMap map_;
    std::vector<Problem> problems_;
    std::shared_ptr<const formats::Catalog> catalog_;
    std::map<std::string, QImage> textures_;
    std::function<void(QPainter&)> overlay_;
    unsigned layers_ = kDefaultLayers;
    bool has_level_ = false, fitted_ = true;
    double scale_ = 1000, night_ = 0;
    QPointF offset_, grabbed_;
};
} // namespace airxonix::editor
