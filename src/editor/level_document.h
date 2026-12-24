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
// A piece of a level, relative to a corner of the wall grid.
struct Fragment {
    static constexpr int kMargin = 5;          // cells around the wall grid that still lie in the clearing
    static constexpr QRect kField{-kMargin, -kMargin, rules::kGrid + 2 * kMargin, rules::kGrid + 2 * kMargin};
    int columns = 0, rows = 0;
    std::vector<QPoint> walls;
    std::vector<Point2> stones, stumps, fruit; // field units from the corner
    bool empty() const { return walls.empty() && stones.empty() && stumps.empty() && fruit.empty(); }
    QString to_text() const;                   // for the clipboard
    static std::optional<Fragment> from_text(const QString&);
};

enum class ObjectKind { None, Stone, Stump, Fruit, Start };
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

    void set_wall(QPoint cell, bool on, int stroke);
    bool add(ObjectKind, Point2);                       // false when the record is full
    void move(ObjectRef, Point2, int stroke);
    void remove(ObjectRef);
    ObjectRef find(Point2, float radius) const;         // the object nearest to a point
    std::optional<Point2> position(ObjectRef) const;
    Fragment copy(QRect cells) const;
    void erase(QRect cells);
    void paste(const Fragment&, QPoint corner);
    static Point2 snap(Point2, float step);             // step 0 = as it is; relative to the centre of the field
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
