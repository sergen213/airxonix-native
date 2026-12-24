#include "editor/level_document.h"
#include <QStringList>
#include <QUndoCommand>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace airxonix::editor {
using namespace rules;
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
std::span<Point2> slots_of(LevelRecord& r, ObjectKind k) { return k == ObjectKind::Stone ? std::span<Point2>(r.stones) : std::span<Point2>(r.stumps); }
std::vector<Point2> list_of(const CustomLevel& l, ObjectKind k) {
    switch (k) {
    case ObjectKind::Stone: return points(l.record.stones);
    case ObjectKind::Stump: return points(l.record.stumps);
    case ObjectKind::Fruit: return l.fruit_places;
    case ObjectKind::Start: return {l.start};
    case ObjectKind::None: break;
    }
    return {};
}
void store(CustomLevel& l, ObjectKind k, std::vector<Point2> list) {
    if (k == ObjectKind::Fruit) l.fruit_places = std::move(list);
    else if (k == ObjectKind::Start && !list.empty()) l.start = list[0];
    else if (k == ObjectKind::Stone || k == ObjectKind::Stump) set_points(slots_of(l.record, k), list);
}
const char* name_of(ObjectKind k) { return k == ObjectKind::Stone ? "stone" : k == ObjectKind::Stump ? "stump" : k == ObjectKind::Fruit ? "fruit" : "start"; }
uint32_t fruit_count(const LevelRecord& r) { return r.appleCount + r.cherryCount + r.mushroomCount; }
Point2 corner_of(QPoint cell) { return {kGridOrigin + float(cell.x()) * kCell, kGridOrigin + float(cell.y()) * kCell}; }
constexpr QRect kWallGrid(0, 0, kGrid, kGrid);
constexpr ObjectKind kPlaced[] = {ObjectKind::Stone, ObjectKind::Stump, ObjectKind::Fruit};
bool inside(Point2 p, QRect cells) {
    const Point2 a = corner_of(cells.topLeft()), b = corner_of(cells.bottomRight() + QPoint(1, 1));
    return p.x >= a.x && p.x < b.x && p.z >= a.z && p.z < b.z;
}
} // namespace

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

void LevelDocument::set_wall(QPoint c, bool on, int stroke) {
    if (c.x() < 0 || c.y() < 0 || c.x() >= kGrid || c.y() >= kGrid) return;
    edit(on ? "Build wall" : "Remove wall", [&](CustomLevel& l) { l.record.walls[c.y()][c.x()] = on; }, stroke);
}
bool LevelDocument::add(ObjectKind k, Point2 p) {
    if (k == ObjectKind::None || !(p.x > 0 && p.x < 1 && p.z > 0 && p.z < 1)) return false;
    auto list = list_of(level_, k);
    if (k == ObjectKind::Start) list.clear();
    const size_t room = k == ObjectKind::Stone ? std::size(level_.record.stones) : k == ObjectKind::Stump ? std::size(level_.record.stumps) : k == ObjectKind::Fruit ? fruit_count(level_.record) : 1;
    if (list.size() >= room) return false;
    list.push_back(p);
    edit(k == ObjectKind::Start ? QString("Set start") : QString("Add %1").arg(name_of(k)), [&](CustomLevel& l) { store(l, k, std::move(list)); });
    return true;
}
void LevelDocument::move(ObjectRef o, Point2 p, int stroke) {
    auto list = list_of(level_, o.kind);
    if (o.index < 0 || size_t(o.index) >= list.size() || !(p.x > 0 && p.x < 1 && p.z > 0 && p.z < 1)) return;
    list[size_t(o.index)] = p;
    edit(QString("Move %1").arg(name_of(o.kind)), [&](CustomLevel& l) { store(l, o.kind, std::move(list)); }, stroke);
}
void LevelDocument::remove(ObjectRef o) {
    auto list = list_of(level_, o.kind);
    if (o.kind == ObjectKind::None || o.kind == ObjectKind::Start || o.index < 0 || size_t(o.index) >= list.size()) return;
    list.erase(list.begin() + o.index);
    edit(QString("Remove %1").arg(name_of(o.kind)), [&](CustomLevel& l) { store(l, o.kind, std::move(list)); });
}
ObjectRef LevelDocument::find(Point2 p, float radius) const {
    ObjectRef best;
    float nearest = radius * radius;
    for (const ObjectKind k : {ObjectKind::Stone, ObjectKind::Stump, ObjectKind::Fruit, ObjectKind::Start}) {
        const auto list = list_of(level_, k);
        for (size_t i = 0; i < list.size(); ++i) {
            const float d = (list[i].x - p.x) * (list[i].x - p.x) + (list[i].z - p.z) * (list[i].z - p.z);
            if (d < nearest) { nearest = d; best = {k, int(i)}; }
        }
    }
    return best;
}
std::optional<Point2> LevelDocument::position(ObjectRef o) const {
    const auto list = list_of(level_, o.kind);
    return o.index >= 0 && size_t(o.index) < list.size() ? std::optional(list[size_t(o.index)]) : std::nullopt;
}

Fragment LevelDocument::copy(QRect cells) const {
    cells = cells.intersected(Fragment::kField);
    Fragment f;
    f.columns = cells.width();
    f.rows = cells.height();
    for (int z = cells.top(); z <= cells.bottom(); ++z)
        for (int x = cells.left(); x <= cells.right(); ++x) if (kWallGrid.contains(x, z) && level_.record.walls[z][x]) f.walls.push_back(QPoint(x, z) - cells.topLeft());
    const Point2 corner = corner_of(cells.topLeft());
    std::vector<Point2>* into[] = {&f.stones, &f.stumps, &f.fruit};
    for (size_t k = 0; k < 3; ++k)
        for (const Point2 p : list_of(level_, kPlaced[k])) if (inside(p, cells)) into[k]->push_back({p.x - corner.x, p.z - corner.z});
    return f;
}
void LevelDocument::erase(QRect cells) {
    cells = cells.intersected(Fragment::kField);
    edit("Clear area", [&](CustomLevel& l) {
        for (int z = cells.top(); z <= cells.bottom(); ++z)
            for (int x = cells.left(); x <= cells.right(); ++x) if (kWallGrid.contains(x, z)) l.record.walls[z][x] = 0;
        for (const ObjectKind k : kPlaced) {
            auto list = list_of(l, k);
            std::erase_if(list, [&](Point2 p) { return inside(p, cells); });
            store(l, k, std::move(list));
        }
    });
}
void LevelDocument::paste(const Fragment& f, QPoint at) {
    edit("Paste", [&](CustomLevel& l) {
        for (const QPoint w : f.walls)
            if (const QPoint c = at + w; kWallGrid.contains(c)) l.record.walls[c.y()][c.x()] = 1;
        const Point2 corner = corner_of(at);
        const std::vector<Point2>* from[] = {&f.stones, &f.stumps, &f.fruit};
        for (size_t k = 0; k < 3; ++k) {
            auto list = list_of(l, kPlaced[k]);
            for (const Point2 p : *from[k]) list.push_back({p.x + corner.x, p.z + corner.z});
            if (kPlaced[k] == ObjectKind::Fruit && list.size() > fruit_count(l.record)) list.resize(fruit_count(l.record));
            store(l, kPlaced[k], std::move(list)); // set_points() drops what does not fit
        }
    });
}
Point2 LevelDocument::snap(Point2 p, float step) {
    if (step <= 0) return p;
    return {kCentre + std::round((p.x - kCentre) / step) * step, kCentre + std::round((p.z - kCentre) / step) * step};
}

QString Fragment::to_text() const {
    QStringList lines{QString("airxonix-fragment 1 %1 %2").arg(columns).arg(rows)};
    for (const QPoint w : walls) lines << QString("wall %1 %2").arg(w.x()).arg(w.y());
    const auto add = [&](const char* name, const std::vector<Point2>& list) { for (const Point2 p : list) lines << QString("%1 %2 %3").arg(name).arg(double(p.x), 0, 'g', 9).arg(double(p.z), 0, 'g', 9); };
    add("stone", stones); add("stump", stumps); add("fruit", fruit);
    return lines.join('\n') + '\n';
}
std::optional<Fragment> Fragment::from_text(const QString& text) {
    const QStringList lines = text.left(100'000).split('\n', Qt::SkipEmptyParts);
    const QStringList head = lines.isEmpty() ? QStringList() : lines[0].split(' ');
    if (head.size() != 4 || head[0] != "airxonix-fragment" || head[1] != "1") return std::nullopt;
    Fragment f;
    f.columns = std::clamp(head[2].toInt(), 1, kField.width());
    f.rows = std::clamp(head[3].toInt(), 1, kField.height());
    for (const QString& line : lines.mid(1)) {
        const QStringList w = line.split(' ');
        bool a = false, b = false;
        const float x = w.size() == 3 ? w[1].toFloat(&a) : 0, z = w.size() == 3 ? w[2].toFloat(&b) : 0;
        if (!a || !b || !(x >= 0 && x <= float(kField.width()) && z >= 0 && z <= float(kField.height()))) return std::nullopt;
        if (w[0] == "wall") f.walls.emplace_back(int(x), int(z));
        else if (w[0] == "stone") f.stones.push_back({x, z});
        else if (w[0] == "stump") f.stumps.push_back({x, z});
        else if (w[0] == "fruit") f.fruit.push_back({x, z});
        else return std::nullopt;
    }
    return f;
}
} // namespace airxonix::editor
