#pragma once
// Map and 3D view of one level with layer switches; the Levels page and the level editor put their own parts around it.
#include <QTabWidget>
#include <QWidget>
#include "editor/map_view.h"
#include "editor/mesh_view.h"

class QCheckBox;
class QComboBox;
namespace airxonix::editor {
class LevelPanel final : public QWidget {
    Q_OBJECT
public:
    explicit LevelPanel(MapView* map, QWidget* parent = nullptr); // takes the map over
    void set_level(const CustomLevel&);
    void set_catalog(std::shared_ptr<const formats::Catalog>);
    MapView* map() { return map_; }
    void show_3d();
    void set_layer(Layer, bool on);
private:
    int environment() const;                        // whose pictures to show
    void rebuild();
    MapView* map_;
    MeshView* mesh_;
    QTabWidget* tabs_;
    QComboBox* pictures_;
    std::map<Layer, QCheckBox*> boxes_;
    std::shared_ptr<const formats::Catalog> catalog_;
    CustomLevel level_;
    bool stale_ = true, fresh_ = true;
};
} // namespace airxonix::editor
