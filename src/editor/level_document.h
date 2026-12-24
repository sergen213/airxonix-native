#pragma once
// The custom level being edited, with undo, copy and paste. No widgets, so it can be tested alone.
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QUndoStack>
#include <filesystem>
#include <functional>
#include <optional>
#include "game/levels.h"

namespace airxonix::editor {
inline constexpr QRect kField{0, 0, kFieldCells, kFieldCells};
struct Obstacle { ObstacleShape shape = ObstacleShape::None; int centre_x = 0, centre_z = 0, half_size = 1; bool operator==(const Obstacle&) const = default; };
std::vector<Obstacle> obstacles_of(const LevelRecord&);
void set_obstacles(LevelRecord&, const std::vector<Obstacle>&); // the first five
FieldPoint middle_of(const Obstacle&);                          // a rectangle lies around a corner of its centre cell, a circle around its middle
void set_ball_count(CustomLevel&, bool hard, int count);        // drops the last given places that are too many

// A piece of a level, relative to its lower left cell.
struct Fragment {
    int columns = 0, rows = 0;
    std::vector<QPoint> cells;                 // drawn ones; border and obstacles have no cells of their own
    std::vector<Obstacle> obstacles;
    std::vector<BallStart> balls;
    bool empty() const { return cells.empty() && obstacles.empty() && balls.empty(); }
    QString to_text() const;                   // for the clipboard
    static std::optional<Fragment> from_text(const QString&);
};

enum class ObjectKind { None, Obstacle, Ball, Start };
struct ObjectRef { ObjectKind kind = ObjectKind::None; int index = 0; bool operator==(const ObjectRef&) const = default; };

class LevelDocument final : public QObject {
    Q_OBJECT
public:
    explicit LevelDocument(QObject* parent = nullptr);
    const CustomLevel& level() const { return level_; }
    const std::filesystem::path& path() const { return path_; }
    bool modified() const { return !stack_.isClean(); }
    QUndoStack& undo_stack() { return stack_; }

    void reset(CustomLevel, std::filesystem::path = {}); // clears the history
    bool save(const std::filesystem::path&, QString& error);
    // One undo step. Edits with the same non-negative stroke that follow each other become one step.
    void edit(const QString& what, const std::function<void(CustomLevel&)>& change, int stroke = -1);
    int new_stroke() { return ++stroke_; }

    void fill_cell(QPoint cell, bool on, int stroke);
    bool add_obstacle(const Obstacle&, int stroke);     // false when all five are used
    bool add_ball(FieldPoint, bool hard);               // one ball more, or a place for one that has none yet
    void place_start(FieldPoint, int stroke);
    void change_obstacle(int index, const Obstacle&, int stroke);
    void turn_ball(int index, float heading, int stroke);
    void move(ObjectRef, FieldPoint, int stroke);
    void remove(ObjectRef);                             // a ball goes together with its place; the start returns to the original's
    void obstacles_to_cells();                          // makes room for others
    void frame(int width, int depth);                   // leaves this much open ground in the middle, border cells not counted
    ObjectRef find(FieldPoint, float radius) const;     // balls and start within the radius, else the obstacle under the point
    std::optional<FieldPoint> position(ObjectRef) const;
    Fragment copy(QRect cells) const;
    void erase(QRect cells);
    void paste(const Fragment&, QPoint corner);
    static FieldPoint snap(FieldPoint, float step);     // to the middle of steps; step 0 = as it is
Q_SIGNALS:
    void changed();
private:
    friend class LevelCommand;
    CustomLevel level_;
    std::filesystem::path path_;
    QUndoStack stack_;
    int stroke_ = 0;
};
} // namespace airxonix::editor
