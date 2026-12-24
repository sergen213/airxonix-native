#include "editor/level_document.h"
#include <QStringList>
#include <QUndoCommand>
#include <algorithm>
#include <cmath>

namespace airxonix::editor {
class LevelCommand final : public QUndoCommand {
public:
    LevelCommand(LevelDocument& d, const QString& what, CustomLevel after, int stroke) : QUndoCommand(what), document_(d), before_(d.level_), after_(std::move(after)), stroke_(stroke) {}
    void undo() override { apply(before_); }
    void redo() override { apply(after_); }
    int id() const override { return stroke_ < 0 ? -1 : 1; }
    bool mergeWith(const QUndoCommand* next) override {
        const auto* n = static_cast<const LevelCommand*>(next);
        if (n->stroke_ != stroke_) return false;
        after_ = n->after_;
        setObsolete(before_ == after_);
        return true;
    }
private:
    void apply(const CustomLevel& l) { document_.level_ = l; Q_EMIT document_.changed(); }
    LevelDocument& document_;
    CustomLevel before_, after_;
    int stroke_;
};

namespace {
int8_t& ball_count(CustomLevel& l, bool hard) { return hard ? l.record.hard_ball_count : l.record.soft_ball_count; }
int placed(const CustomLevel& l, bool hard) { return int(std::ranges::count(l.ball_starts, hard, &BallStart::hard)); }
FieldPoint start_of(const CustomLevel& l) { const auto s = l.player_start.value_or(rules::kOriginalStart); return {float(s.x) + 0.5f, float(s.z) + 0.5f}; }
bool inside(FieldPoint p, QRect cells) { return p.x >= float(cells.left()) && p.x < float(cells.right() + 1) && p.z >= float(cells.top()) && p.z < float(cells.bottom() + 1); }
bool covers(const Obstacle& o, FieldPoint p) {
    const FieldPoint m = middle_of(o);
    return o.shape == ObstacleShape::Rectangle ? std::max(std::abs(p.x - m.x), std::abs(p.z - m.z)) <= float(o.half_size) : std::hypot(p.x - m.x, p.z - m.z) < float(o.half_size);
}
Obstacle moved(Obstacle o, FieldPoint middle) { // nearest place where the program accepts it
    const float half_cell = o.shape == ObstacleShape::Circle ? 0.5f : 0;
    const int low = o.shape == ObstacleShape::Rectangle ? std::min(o.half_size, kFieldCells / 2) : 0;
    o.centre_x = std::clamp(int(std::lround(middle.x - half_cell)), low, kFieldCells - low);
    o.centre_z = std::clamp(int(std::lround(middle.z - half_cell)), low, kFieldCells - low);
    return o;
}
BallStart moved(BallStart b, FieldPoint to) {
    constexpr float kEnd = float(kFieldCells) - 0.01f;
    b.at = {std::clamp(to.x, 0.f, kEnd), std::clamp(to.z, 0.f, kEnd)};
    return b;
}
} // namespace

std::vector<Obstacle> obstacles_of(const LevelRecord& r) {
    std::vector<Obstacle> out;
    for (int i = 0; i < rules::kObstacles; ++i) if (!is_empty_obstacle(r, i)) out.push_back({ObstacleShape(r.obstacle_shape[i]), r.obstacle_centre_x[i], r.obstacle_centre_z[i], r.obstacle_half_size[i]});
    return out;
}
void set_obstacles(LevelRecord& r, const std::vector<Obstacle>& list) {
    for (size_t i = 0; i < size_t(rules::kObstacles); ++i) {
        const Obstacle o = i < list.size() ? list[i] : Obstacle{ObstacleShape::None, 0, 0, 0};
        r.obstacle_shape[i] = int8_t(o.shape); r.obstacle_centre_x[i] = int8_t(o.centre_x); r.obstacle_centre_z[i] = int8_t(o.centre_z); r.obstacle_half_size[i] = int8_t(o.half_size);
    }
}
FieldPoint middle_of(const Obstacle& o) {
    const float half_cell = o.shape == ObstacleShape::Circle ? 0.5f : 0;
    return {float(o.centre_x) + half_cell, float(o.centre_z) + half_cell};
}
void set_ball_count(CustomLevel& l, bool hard, int count) {
    ball_count(l, hard) = int8_t(count);
    for (int extra = placed(l, hard) - count; extra > 0; --extra) {
        const auto last = std::ranges::find_last(l.ball_starts, hard, &BallStart::hard);
        l.ball_starts.erase(last.begin());
    }
}

LevelDocument::LevelDocument(QObject* parent) : QObject(parent), level_(CustomLevel::blank()) {
    connect(&stack_, &QUndoStack::cleanChanged, this, &LevelDocument::changed);
}
void LevelDocument::reset(CustomLevel l, std::filesystem::path path) {
    level_ = std::move(l);
    path_ = std::move(path);
    stack_.clear();
    Q_EMIT changed();
}
bool LevelDocument::save(const std::filesystem::path& path, QString& error) {
    std::string e;
    if (!save_level(level_, path, e)) { error = QString::fromStdString(e); return false; }
    path_ = path;
    stack_.setClean();
    Q_EMIT changed();
    return true;
}
void LevelDocument::edit(const QString& what, const std::function<void(CustomLevel&)>& change, int stroke) {
    CustomLevel after = level_;
    change(after);
    if (!(after == level_)) stack_.push(new LevelCommand(*this, what, std::move(after), stroke));
}

void LevelDocument::fill_cell(QPoint c, bool on, int stroke) {
    if (kField.contains(c)) edit(on ? "Fill cells" : "Open cells", [&](CustomLevel& l) { l.filled_cells.set(cell_index(c.x(), c.y()), on); }, stroke);
}
bool LevelDocument::add_obstacle(const Obstacle& o, int stroke) {
    auto list = obstacles_of(level_.record);
    if (list.size() >= size_t(rules::kObstacles)) return false;
    list.push_back(moved(o, middle_of(o)));
    edit("Add obstacle", [&](CustomLevel& l) { set_obstacles(l.record, list); }, stroke);
    return true;
}
bool LevelDocument::add_ball(FieldPoint p, bool hard) {
    const bool unplaced = placed(level_, hard) < ball_count(level_, hard);
    if (!unplaced && level_.record.soft_ball_count + level_.record.hard_ball_count >= int(kBallCapacity)) return false;
    edit(hard ? "Add hard ball" : "Add soft ball", [&](CustomLevel& l) {
        if (!unplaced) ++ball_count(l, hard);
        l.ball_starts.push_back(moved(BallStart{{}, 45, hard}, p));
    });
    return true;
}
void LevelDocument::place_start(FieldPoint p, int stroke) {
    edit("Set start", [&](CustomLevel& l) {
        l.player_start = FieldCellIndex{std::clamp(int(std::floor(p.x)), kPlayerMinimumCell, kPlayerMaximumCell), std::clamp(int(std::floor(p.z)), kPlayerMinimumCell, kPlayerMaximumCell)};
        if (*l.player_start == rules::kOriginalStart) l.player_start.reset();
    }, stroke);
}
void LevelDocument::change_obstacle(int index, const Obstacle& o, int stroke) {
    auto list = obstacles_of(level_.record);
    if (index < 0 || size_t(index) >= list.size()) return;
    list[size_t(index)] = moved(o, middle_of(o));
    edit("Change obstacle", [&](CustomLevel& l) { set_obstacles(l.record, list); }, stroke);
}
void LevelDocument::turn_ball(int index, float heading, int stroke) {
    if (index >= 0 && size_t(index) < level_.ball_starts.size()) edit("Turn ball", [&](CustomLevel& l) { l.ball_starts[size_t(index)].heading = heading; }, stroke);
}
void LevelDocument::move(ObjectRef o, FieldPoint p, int stroke) {
    if (!position(o)) return;
    if (o.kind == ObjectKind::Start) place_start(p, stroke);
    else if (o.kind == ObjectKind::Ball) edit("Move ball", [&](CustomLevel& l) { BallStart& b = l.ball_starts[size_t(o.index)]; b = moved(b, p); }, stroke);
    else {
        auto list = obstacles_of(level_.record);
        list[size_t(o.index)] = moved(list[size_t(o.index)], p);
        edit("Move obstacle", [&](CustomLevel& l) { set_obstacles(l.record, list); }, stroke);
    }
}
void LevelDocument::remove(ObjectRef o) {
    if (!position(o)) return;
    if (o.kind == ObjectKind::Start) edit("Original start", [](CustomLevel& l) { l.player_start.reset(); });
    else if (o.kind == ObjectKind::Ball) edit("Remove ball", [&](CustomLevel& l) {
        --ball_count(l, l.ball_starts[size_t(o.index)].hard);
        l.ball_starts.erase(l.ball_starts.begin() + o.index);
    });
    else {
        auto list = obstacles_of(level_.record);
        list.erase(list.begin() + o.index);
        edit("Remove obstacle", [&](CustomLevel& l) { set_obstacles(l.record, list); });
    }
}
void LevelDocument::obstacles_to_cells() {
    edit("Obstacles to cells", [](CustomLevel& l) {
        for (const Obstacle& o : obstacles_of(l.record)) fill_obstacle(l.filled_cells, o.shape, o.centre_x, o.centre_z, o.half_size);
        set_obstacles(l.record, {});
    });
}
void LevelDocument::frame(int width, int depth) {
    const QRect open((kFieldCells - width) / 2, (kFieldCells - depth) / 2, width, depth);
    edit("Set size of the field", [&](CustomLevel& l) {
        for (int z = 0; z < kFieldCells; ++z) for (int x = 0; x < kFieldCells; ++x) if (!open.contains(x, z)) l.filled_cells.set(cell_index(x, z), x > 0 && z > 0 && x < kFieldCells - 1 && z < kFieldCells - 1);
    });
}
ObjectRef LevelDocument::find(FieldPoint p, float radius) const {
    ObjectRef best;
    float nearest = radius;
    const auto consider = [&](ObjectRef o, FieldPoint at) { if (const float d = std::hypot(at.x - p.x, at.z - p.z); d < nearest) { nearest = d; best = o; } };
    for (size_t i = 0; i < level_.ball_starts.size(); ++i) consider({ObjectKind::Ball, int(i)}, level_.ball_starts[i].at);
    consider({ObjectKind::Start, 0}, start_of(level_));
    if (best.kind != ObjectKind::None) return best;
    const auto list = obstacles_of(level_.record);
    for (size_t i = list.size(); i-- > 0;) if (covers(list[i], p)) return {ObjectKind::Obstacle, int(i)};
    return {};
}
std::optional<FieldPoint> LevelDocument::position(ObjectRef o) const {
    if (o.index < 0) return std::nullopt;
    const auto i = size_t(o.index);
    if (o.kind == ObjectKind::Start) return start_of(level_);
    if (o.kind == ObjectKind::Ball && i < level_.ball_starts.size()) return level_.ball_starts[i].at;
    if (o.kind == ObjectKind::Obstacle) if (const auto list = obstacles_of(level_.record); i < list.size()) return middle_of(list[i]);
    return std::nullopt;
}

Fragment LevelDocument::copy(QRect cells) const {
    cells = cells.intersected(kField);
    Fragment f;
    f.columns = cells.width();
    f.rows = cells.height();
    for (int z = cells.top(); z <= cells.bottom(); ++z)
        for (int x = cells.left(); x <= cells.right(); ++x) if (level_.filled_cells[cell_index(x, z)]) f.cells.push_back(QPoint(x, z) - cells.topLeft());
    for (Obstacle o : obstacles_of(level_.record))
        if (inside(middle_of(o), cells)) { o.centre_x -= cells.left(); o.centre_z -= cells.top(); f.obstacles.push_back(o); }
    for (BallStart b : level_.ball_starts)
        if (inside(b.at, cells)) { b.at = {b.at.x - float(cells.left()), b.at.z - float(cells.top())}; f.balls.push_back(b); }
    return f;
}
void LevelDocument::erase(QRect cells) {
    cells = cells.intersected(kField);
    edit("Clear area", [&](CustomLevel& l) {
        for (int z = cells.top(); z <= cells.bottom(); ++z)
            for (int x = cells.left(); x <= cells.right(); ++x) l.filled_cells.reset(cell_index(x, z));
        auto list = obstacles_of(l.record);
        std::erase_if(list, [&](const Obstacle& o) { return inside(middle_of(o), cells); });
        set_obstacles(l.record, list);
        std::erase_if(l.ball_starts, [&](const BallStart& b) { if (!inside(b.at, cells)) return false; --ball_count(l, b.hard); return true; });
    });
}
void LevelDocument::paste(const Fragment& f, QPoint at) {
    edit("Paste", [&](CustomLevel& l) { // what the record has no room for is dropped
        for (const QPoint c : f.cells) if (const QPoint to = at + c; kField.contains(to)) l.filled_cells.set(cell_index(to.x(), to.y()));
        auto list = obstacles_of(l.record);
        for (Obstacle o : f.obstacles) { o.centre_x += at.x(); o.centre_z += at.y(); if (kField.contains(o.centre_x, o.centre_z)) list.push_back(moved(o, middle_of(o))); }
        set_obstacles(l.record, list);
        for (BallStart b : f.balls) {
            b.at = {b.at.x + float(at.x()), b.at.z + float(at.y())};
            if (!inside(b.at, kField) || l.record.soft_ball_count + l.record.hard_ball_count >= int(kBallCapacity)) continue;
            ++ball_count(l, b.hard);
            l.ball_starts.push_back(b);
        }
    });
}
FieldPoint LevelDocument::snap(FieldPoint p, float step) {
    if (step <= 0) return p;
    return {(std::floor(p.x / step) + 0.5f) * step, (std::floor(p.z / step) + 0.5f) * step};
}

QString Fragment::to_text() const {
    QStringList lines{QString("airxonix-fragment 1 %1 %2").arg(columns).arg(rows)};
    for (const QPoint c : cells) lines << QString("cell %1 %2").arg(c.x()).arg(c.y());
    for (const Obstacle& o : obstacles) lines << QString("%1 %2 %3 %4").arg(o.shape == ObstacleShape::Circle ? "circle" : "rectangle").arg(o.centre_x).arg(o.centre_z).arg(o.half_size);
    for (const BallStart& b : balls) lines << QString("%1 %2 %3 %4").arg(b.hard ? "hard" : "soft").arg(double(b.at.x), 0, 'g', 9).arg(double(b.at.z), 0, 'g', 9).arg(double(b.heading), 0, 'g', 9);
    return lines.join('\n') + '\n';
}
std::optional<Fragment> Fragment::from_text(const QString& text) {
    const QStringList lines = text.left(100'000).split('\n', Qt::SkipEmptyParts);
    const QStringList head = lines.isEmpty() ? QStringList() : lines[0].split(' ');
    if (head.size() != 4 || head[0] != "airxonix-fragment" || head[1] != "1") return std::nullopt;
    Fragment f;
    f.columns = std::clamp(head[2].toInt(), 1, kFieldCells);
    f.rows = std::clamp(head[3].toInt(), 1, kFieldCells);
    for (const QString& line : lines.mid(1)) {
        const QStringList words = line.split(' ');
        const bool cell = words[0] == "cell";
        if (words.size() != (cell ? 3 : 4)) return std::nullopt;
        float v[3] = {};
        for (int i = 0; i + 1 < words.size(); ++i) {
            bool good = false;
            v[i] = words[i + 1].toFloat(&good);
            if (!good || !(std::abs(v[i]) <= 1000) || (i < 2 && !(v[i] >= 0 && v[i] <= float(kFieldCells)))) return std::nullopt;
        }
        const bool sized = v[2] >= 1 && v[2] <= float(kFieldCells);
        if (cell) f.cells.emplace_back(int(v[0]), int(v[1]));
        else if ((words[0] == "circle" || words[0] == "rectangle") && sized) f.obstacles.push_back({words[0] == "circle" ? ObstacleShape::Circle : ObstacleShape::Rectangle, int(v[0]), int(v[1]), int(v[2])});
        else if (words[0] == "hard" || words[0] == "soft") f.balls.push_back({{v[0], v[1]}, v[2], words[0] == "hard"});
        else return std::nullopt;
    }
    return f;
}
} // namespace airxonix::editor
