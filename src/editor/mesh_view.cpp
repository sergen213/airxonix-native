#include "editor/mesh_view.h"
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include "editor/widgets.h"

namespace airxonix::editor {
namespace {
constexpr float kPi = std::numbers::pi_v<float>;
Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length(Vec3 a) { return std::sqrt(dot(a, a)); }
Vec3 unit(Vec3 a) { const float l = length(a); return l > 0 ? a * (1 / l) : Vec3{0, 1, 0}; }
// The game's light during play, for the objects, and its fixed shades for the field; see docs/rendering-analysis.md. It has no
// near walls, because its camera never sees them; theirs is ours.
constexpr Vec3 kToLight{-0.5f, 0.7071f, -0.5f};
constexpr float kDiffuse = 0.8f, kAmbient = 0.2f;
constexpr float kTopShade = 0.8f, kFarShade = 0.5f, kLeftShade = 0.4f, kRightShade = 0.6f, kNearShade = 0.7f, kFloorShade = 0.69f;
constexpr float kPicturesPerCell = 1.f / 16, kFrameWidth = 4;
} // namespace

void Mesh::measure() {
    if (vertices.empty()) { low = high = {}; return; }
    low = high = vertices[0].pos;
    for (const auto& v : vertices) {
        low = {std::min(low.x, v.pos.x), std::min(low.y, v.pos.y), std::min(low.z, v.pos.z)};
        high = {std::max(high.x, v.pos.x), std::max(high.y, v.pos.y), std::max(high.z, v.pos.z)};
    }
}
void Mesh::begin(int texture, Vec3 rgb) { parts.push_back({indices.size(), 0, texture, rgb, false, true}); }
void Mesh::end() { parts.back().count = indices.size() - parts.back().first; }
void Mesh::add_quad(const std::array<Vec3, 4>& c, Vec3 n, float u, float v, float shade) {
    const auto base = uint32_t(vertices.size());
    const float us[] = {0, 0, u, u}, vs[] = {0, v, v, 0};
    for (size_t i = 0; i < 4; ++i) vertices.push_back({c[i], n, us[i], vs[i], shade});
    for (const uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) indices.push_back(base + i);
}

Mesh frame_mesh(const axy::gfx::Frame& f, const std::vector<int>& draws) {
    Mesh m;
    std::map<uint8_t, int> textures;
    for (const int n : draws) {
        if (n < 0 || size_t(n) >= f.world_draws.size()) continue;
        const auto& d = f.world_draws[size_t(n)];
        if (d.kind == axy::gfx::Kind::Particles || size_t(d.first_vertex) + d.vertex_count > f.world_vertices.size() || size_t(d.first_index) + d.index_count > f.world_indices.size()) continue;
        int texture = -1;
        if (d.state.texture < f.textures.size()) {
            const auto [it, fresh] = textures.try_emplace(d.state.texture, int(m.textures.size()));
            texture = it->second;
            if (fresh) {
                const auto& t = f.textures[d.state.texture];
                QImage image;
                if (t.rgba && t.width > 0 && t.height > 0 && t.rgba->size() >= size_t(t.width) * size_t(t.height))
                    image = QImage(reinterpret_cast<const uchar*>(t.rgba->data()), t.width, t.height, t.width * 4, QImage::Format_RGBA8888).copy();
                m.textures.push_back(image);
            }
        }
        const auto base = uint32_t(m.vertices.size());
        for (uint32_t i = 0; i < d.vertex_count; ++i) {
            const auto& v = f.world_vertices[d.first_vertex + i];
            m.vertices.push_back({v.pos + d.origin, v.normal, v.u, v.v, d.lit ? v.light : 1.f});
        }
        MeshPart part{m.indices.size(), 0, texture, d.rgb, d.state.blend, false};
        for (uint32_t i = 0; i + 2 < d.index_count; i += 3) {
            const uint32_t* t = &f.world_indices[d.first_index + i];
            if (t[0] >= d.vertex_count || t[1] >= d.vertex_count || t[2] >= d.vertex_count) continue;
            for (int k = 0; k < 3; ++k) m.indices.push_back(base + t[k]);
        }
        part.count = m.indices.size() - part.first;
        part.two_sided = true;
        m.parts.push_back(part);
    }
    m.measure();
    return m;
}

Mesh level_mesh(const CustomLevel& level, const formats::Catalog* catalog, int environment) {
    Mesh m;
    const auto texture = [&](size_t which) {
        if (!catalog || environment < 1 || size_t(environment) > catalog->environments().size()) return -1;
        const auto* item = catalog->find("texture/" + catalog->environments()[size_t(environment - 1)][which]);
        std::string error;
        const auto picture = item ? catalog->picture(*item, error) : std::nullopt;
        if (!picture) return -1;
        m.textures.push_back(to_image(*picture));
        return int(m.textures.size()) - 1;
    };
    const auto at = [](float x, float z, float y) { return Vec3{kFieldMinimum + x * kCellSize, y, kFieldMinimum + z * kCellSize}; };
    const auto quad = [&](const std::array<Vec3, 4>& corners, const std::array<std::array<float, 2>, 4>& uv, Vec3 normal, float shade) { // uv in cells
        const auto base = uint32_t(m.vertices.size());
        for (size_t i = 0; i < 4; ++i) m.vertices.push_back({corners[i], normal, uv[i][0] * kPicturesPerCell, uv[i][1] * kPicturesPerCell, shade});
        for (const uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(base + i);
    };
    const auto flat = [&](float x0, float z0, float x1, float z1, float y, float shade) {
        quad({{at(x0, z0, y), at(x0, z1, y), at(x1, z1, y), at(x1, z0, y)}}, {{{x0, z0}, {x0, z1}, {x1, z1}, {x1, z0}}}, {0, 1, 0}, shade);
    };
    // Walls stand on an edge between two cells and look towards the open one; they show the lower quarter of the picture.
    const auto wall = [&](float x0, float z0, float x1, float z1, Vec3 normal, float shade) {
        const float along0 = x0 + z0, along1 = x1 + z1;
        quad({{at(x0, z0, kFilledHeight), at(x0, z0, 0), at(x1, z1, 0), at(x1, z1, kFilledHeight)}}, {{{along0, 12}, {along0, 16}, {along1, 16}, {along1, 12}}}, normal, shade);
    };
    const CellSet ground = ground_at_start(level);
    const auto filled = [&](int x, int z) { return !on_field(x, z) || ground[cell_index(x, z)]; };
    const auto rows = [&](bool wanted, float y, float shade) { // merged along a row, as the game does it
        for (int z = 0; z < kFieldCells; ++z)
            for (int x = 0; x < kFieldCells; ++x) {
                const int first = x;
                while (x < kFieldCells && ground[cell_index(x, z)] == wanted) ++x;
                if (x > first) flat(float(first), float(z), float(x), float(z + 1), y, shade);
            }
    };
    int t = texture(0);
    m.begin(t, t < 0 ? Vec3{0.5f, 0.5f, 0.52f} : Vec3{1, 1, 1});
    rows(false, 0, kFloorShade);
    m.end();
    t = texture(2);
    m.begin(t, t < 0 ? Vec3{0.85f, 0.6f, 0.4f} : Vec3{1, 1, 1});
    rows(true, kFilledHeight, kTopShade);
    constexpr float kEnd = kFieldCells;
    flat(-kFrameWidth, -kFrameWidth, kEnd + kFrameWidth, 0, kFilledHeight, kTopShade);
    flat(-kFrameWidth, kEnd, kEnd + kFrameWidth, kEnd + kFrameWidth, kFilledHeight, kTopShade);
    flat(-kFrameWidth, 0, 0, kEnd, kFilledHeight, kTopShade);
    flat(kEnd, 0, kEnd + kFrameWidth, kEnd, kFilledHeight, kTopShade);
    const auto runs = [&](auto&& stands, auto&& build) { // along one line of cell edges
        for (int line = 0; line < kFieldCells; ++line)
            for (int i = 0; i < kFieldCells; ++i) {
                const int first = i;
                while (i < kFieldCells && stands(line, i)) ++i;
                if (i > first) build(float(line), float(first), float(i));
            }
    };
    runs([&](int z, int x) { return !filled(x, z) && filled(x, z + 1); }, [&](float z, float a, float b) { wall(a, z + 1, b, z + 1, {0, 0, -1}, kFarShade); });
    runs([&](int z, int x) { return !filled(x, z) && filled(x, z - 1); }, [&](float z, float a, float b) { wall(a, z, b, z, {0, 0, 1}, kNearShade); });
    runs([&](int x, int z) { return !filled(x, z) && filled(x - 1, z); }, [&](float x, float a, float b) { wall(x, a, x, b, {1, 0, 0}, kLeftShade); });
    runs([&](int x, int z) { return !filled(x, z) && filled(x + 1, z); }, [&](float x, float a, float b) { wall(x + 1, a, x + 1, b, {-1, 0, 0}, kRightShade); });
    m.end();

    const auto sphere = [&](Vec3 middle, float radius, Vec3 rgb) {
        constexpr int kRows = 8;
        m.begin(-1, rgb);
        for (int j = 0; j < kRows; ++j)
            for (int i = 0; i < 2 * kRows; ++i) {
                const auto corner = [&](int column, int row) {
                    const float a = float(column) * kPi / kRows, b = float(row) * kPi / kRows;
                    return Vec3{std::sin(b) * std::cos(a), std::cos(b), std::sin(b) * std::sin(a)};
                };
                const Vec3 n = unit(corner(i, j) + corner(i + 1, j) + corner(i, j + 1) + corner(i + 1, j + 1));
                m.add_quad({{middle + corner(i, j) * radius, middle + corner(i, j + 1) * radius, middle + corner(i + 1, j + 1) * radius, middle + corner(i + 1, j) * radius}}, n, 0, 0, kAmbient + kDiffuse * std::max(0.f, dot(n, kToLight)));
            }
        m.end();
    };
    constexpr float kBallRadius = 0.0049f;
    for (const BallStart& b : level.ball_starts) sphere(at(b.at.x, b.at.z, kBallRadius), kBallRadius, b.hard ? Vec3{0.89f, 0.33f, 0.24f} : Vec3{0.26f, 0.67f, 0.84f});
    const auto start = level.player_start.value_or(rules::kOriginalStart);
    sphere(at(float(start.x) + 0.5f, float(start.z) + 0.5f, kFilledHeight + 0.005f), 0.005f, {0.16f, 0.75f, 0.67f});
    m.measure();
    return m;
}

MeshView::MeshView(QWidget* parent) : QWidget(parent) { setMinimumSize(240, 200); }
void MeshView::set_mesh(std::shared_ptr<const Mesh> m, bool keep, float closeness) {
    mesh_ = std::move(m);
    closeness_ = closeness;
    if (!keep) fit();
    dirty_ = true;
    update();
}
void MeshView::look(float yaw, float pitch) { yaw_ = yaw; pitch_ = std::clamp(pitch, -89.f, 89.f); dirty_ = true; update(); }
void MeshView::fit() {
    if (!mesh_) return;
    target_ = (mesh_->low + mesh_->high) * 0.5f;
    distance_ = std::max(length(mesh_->high - mesh_->low) * 1.15f / closeness_, 1e-4f);
    dirty_ = true;
    update();
}
MeshView::View MeshView::view() const {
    const float yaw = yaw_ * kPi / 180, pitch = pitch_ * kPi / 180;
    const Vec3 forward{std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)}; // yaw 0 looks away from the viewer, as in the game
    const Vec3 right{std::cos(yaw), 0, -std::sin(yaw)};
    return {target_ - forward * distance_, right, cross(forward, right), forward, float(std::min(width(), height())), float(width()) / 2, float(height()) / 2, distance_ * 0.02f};
}
void MeshView::wheelEvent(QWheelEvent* e) {
    if (!mesh_ || !e->angleDelta().y()) return;
    const float whole = std::max(length(mesh_->high - mesh_->low), 1e-4f);
    distance_ = std::clamp(distance_ * std::pow(0.85f, float(e->angleDelta().y()) / 120), whole * 0.02f, whole * 6);
    dirty_ = true;
    update();
}
void MeshView::mousePressEvent(QMouseEvent* e) { grabbed_ = e->position(); }
void MeshView::mouseMoveEvent(QMouseEvent* e) {
    const QPointF d = e->position() - grabbed_;
    grabbed_ = e->position();
    if (e->buttons() & Qt::LeftButton) look(yaw_ + float(d.x()) * 0.4f, pitch_ + float(d.y()) * 0.4f);
    else if (e->buttons()) {
        const View v = view();
        const float s = distance_ / v.focal;
        target_ = target_ - v.right * (float(d.x()) * s) + v.up * (float(d.y()) * s);
        dirty_ = true;
        update();
    }
}

void MeshView::render() {
    dirty_ = false;
    const int w = width(), h = height();
    if (image_.size() != QSize(w, h)) image_ = QImage(w, h, QImage::Format_RGB32);
    image_.fill(QColor(38, 42, 48));
    if (!mesh_) return;
    depth_.assign(size_t(w) * size_t(h), 0.f); // 1 / z
    const View c = view();
    struct Point { float x, y, z, u, v, shade; };
    const auto transform = [&](const MeshVertex& v, Point& o) {
        const Vec3 d = v.pos - c.position;
        o = {dot(d, c.right), dot(d, c.up), dot(d, c.forward), v.u, v.v, options_.light ? v.shade : 1.f};
    };
    for (const MeshPart& part : mesh_->parts) {
        const QImage* texture = options_.textures && part.texture >= 0 && !mesh_->textures[size_t(part.texture)].isNull() ? &mesh_->textures[size_t(part.texture)] : nullptr;
        for (size_t i = part.first; i + 2 < part.first + part.count; i += 3) {
            const MeshVertex* corner[3] = {&mesh_->vertices[mesh_->indices[i]], &mesh_->vertices[mesh_->indices[i + 1]], &mesh_->vertices[mesh_->indices[i + 2]]};
            if (!part.two_sided && dot(corner[0]->normal, corner[0]->pos - c.position) > 0) continue;
            Point in[3], poly[4];
            for (int k = 0; k < 3; ++k) transform(*corner[k], in[k]);
            int n = 0;
            for (int k = 0; k < 3; ++k) { // clip at the near plane
                const Point &a = in[k], &b = in[(k + 1) % 3];
                if (a.z >= c.near) poly[n++] = a;
                if ((a.z >= c.near) != (b.z >= c.near)) {
                    const float t = (c.near - a.z) / (b.z - a.z);
                    poly[n++] = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, c.near, a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t, a.shade + (b.shade - a.shade) * t};
                }
            }
            for (int k = 0; k < n; ++k) { // to the screen, attributes over z
                Point& p = poly[k];
                const float q = 1 / p.z;
                p = {c.cx + p.x * q * c.focal, c.cy - p.y * q * c.focal, q, p.u * q, p.v * q, p.shade * q};
            }
            for (int k = 2; k < n; ++k) {
                const Point &a = poly[0], &b = poly[k - 1], &d = poly[k];
                const float area = (b.x - a.x) * (d.y - a.y) - (d.x - a.x) * (b.y - a.y);
                if (std::abs(area) < 1e-6f) continue;
                const int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, d.x})))), x1 = std::min(w - 1, int(std::ceil(std::max({a.x, b.x, d.x}))));
                const int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, d.y})))), y1 = std::min(h - 1, int(std::ceil(std::max({a.y, b.y, d.y}))));
                for (int y = y0; y <= y1; ++y) {
                    auto* line = reinterpret_cast<QRgb*>(image_.scanLine(y));
                    for (int x = x0; x <= x1; ++x) {
                        const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                        const float wb = ((px - a.x) * (d.y - a.y) - (d.x - a.x) * (py - a.y)) / area, wd = ((b.x - a.x) * (py - a.y) - (px - a.x) * (b.y - a.y)) / area, wa = 1 - wb - wd;
                        if (wa < 0 || wb < 0 || wd < 0) continue;
                        const float q = wa * a.z + wb * b.z + wd * d.z;
                        float& depth = depth_[size_t(y) * size_t(w) + size_t(x)];
                        if (q <= depth) continue;
                        const float z = 1 / q, shade = std::max(0.f, (wa * a.shade + wb * b.shade + wd * d.shade) * z);
                        float r = 0.8f, g = 0.8f, bl = 0.8f;
                        if (texture) {
                            const float u = (wa * a.u + wb * b.u + wd * d.u) * z, v = (wa * a.v + wb * b.v + wd * d.v) * z;
                            const int tx = std::clamp(int((u - std::floor(u)) * float(texture->width())), 0, texture->width() - 1), ty = std::clamp(int((v - std::floor(v)) * float(texture->height())), 0, texture->height() - 1);
                            const uchar* p = texture->constScanLine(ty) + tx * 4;
                            r = float(p[0]) / 255; g = float(p[1]) / 255; bl = float(p[2]) / 255;
                        } else if (part.texture < 0) r = g = bl = 1;
                        r *= part.rgb.x * shade; g *= part.rgb.y * shade; bl *= part.rgb.z * shade;
                        if (part.additive) { r += float(qRed(line[x])) / 255; g += float(qGreen(line[x])) / 255; bl += float(qBlue(line[x])) / 255; }
                        else depth = q;
                        const auto byte = [](float value) { return int(std::min(value, 1.f) * 255 + 0.5f); };
                        line[x] = qRgb(byte(r), byte(g), byte(bl));
                    }
                }
            }
        }
    }

    QPainter p(&image_);
    p.setRenderHint(QPainter::Antialiasing);
    const auto line = [&](Vec3 a, Vec3 b) {
        Vec3 va{dot(a - c.position, c.right), dot(a - c.position, c.up), dot(a - c.position, c.forward)}, vb{dot(b - c.position, c.right), dot(b - c.position, c.up), dot(b - c.position, c.forward)};
        if (va.z < c.near && vb.z < c.near) return;
        if (va.z < c.near) std::swap(va, vb);
        if (vb.z < c.near) vb = va + (vb - va) * ((va.z - c.near) / (va.z - vb.z));
        p.drawLine(QPointF(c.cx + va.x / va.z * c.focal, c.cy - va.y / va.z * c.focal), QPointF(c.cx + vb.x / vb.z * c.focal, c.cy - vb.y / vb.z * c.focal));
    };
    if (options_.wireframe) {
        p.setPen(QPen(QColor(120, 220, 255, 150), 0.8));
        for (size_t i = 0; i + 2 < mesh_->indices.size(); i += 3)
            for (size_t k = 0; k < 3; ++k) line(mesh_->vertices[mesh_->indices[i + k]].pos, mesh_->vertices[mesh_->indices[i + (k + 1) % 3]].pos);
    }
    if (options_.normals) {
        const float size = length(mesh_->high - mesh_->low) * 0.03f;
        p.setPen(QPen(QColor(255, 210, 60), 1));
        for (const auto& v : mesh_->vertices) line(v.pos, v.pos + v.normal * size);
    }
    if (options_.bounds) {
        p.setPen(QPen(QColor(255, 120, 200), 1.5));
        const Vec3 l = mesh_->low, t = mesh_->high;
        const auto corner = [&](int i) { return Vec3{i & 1 ? t.x : l.x, i & 2 ? t.y : l.y, i & 4 ? t.z : l.z}; };
        for (int i = 0; i < 8; ++i)
            for (const int bit : {1, 2, 4}) if (!(i & bit)) line(corner(i), corner(i | bit));
    }
}
void MeshView::paintEvent(QPaintEvent*) {
    if (dirty_) render();
    QPainter p(this);
    p.drawImage(0, 0, image_);
    if (!mesh_ || mesh_->indices.empty()) { p.setPen(QColor(200, 205, 210)); p.drawText(rect(), Qt::AlignCenter, "Nothing to show"); }
}
} // namespace airxonix::editor
