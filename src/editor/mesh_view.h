#pragma once
// A small software-rendered 3D view with an orbiting camera: enough for inspecting meshes anywhere, with no GPU needed.
#include <QImage>
#include <QWidget>
#include <array>
#include <memory>
#include <vector>
#include "formats/catalog.h"
#include "game/levels.h"
#include "gfx/frame.h"

namespace airxonix::editor {
using axy::gfx::Vec3;
struct MeshVertex { Vec3 pos, normal; float u = 0, v = 0, shade = 1; };
struct MeshPart {
    size_t first = 0, count = 0;        // indices
    int texture = -1;                   // into Mesh::textures
    Vec3 rgb{1, 1, 1};
    bool additive = false, two_sided = false;
};
struct Mesh {
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<MeshPart> parts;
    std::vector<QImage> textures;       // Format_RGBA8888
    Vec3 low, high;
    void measure();                     // sets low and high
    void add_quad(const std::array<Vec3, 4>&, Vec3 normal, float u, float v, float shade); // corners in order, texture 0..u, 0..v
    void begin(int texture, Vec3 rgb = {1, 1, 1});
    void end();
};
Mesh frame_mesh(const axy::gfx::Frame&, const std::vector<int>& draws); // world draws, moved to their places
// The original's built geometry of a level, rebuilt from the record: ground, forest, walls, stumps, stones, given fruit.
Mesh level_mesh(const CustomLevel&, const formats::Catalog*, bool forest);

class MeshView final : public QWidget {
    Q_OBJECT
public:
    explicit MeshView(QWidget* parent = nullptr);
    void set_mesh(std::shared_ptr<const Mesh>, bool keep_camera = false, float closeness = 1); // 1 = the whole mesh fits from every side
    struct Options { bool textures = true, light = true, wireframe = false, normals = false, bounds = false; float day = 1; };
    void set_options(const Options& o) { options_ = o; dirty_ = true; update(); }
    const Options& options() const { return options_; }
    void look(float yaw, float pitch);  // degrees
    void fit();
    QSize sizeHint() const override { return {560, 460}; }
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override { dirty_ = true; }
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override { fit(); }
private:
    struct View { Vec3 position, right, up, forward; float focal, cx, cy, near; };
    View view() const;
    void render();
    std::shared_ptr<const Mesh> mesh_;
    Options options_;
    QImage image_;
    std::vector<float> depth_;
    bool dirty_ = true;
    float yaw_ = 35, pitch_ = 35, distance_ = 1, closeness_ = 1;
    Vec3 target_;
    QPointF grabbed_;
};
} // namespace airxonix::editor
