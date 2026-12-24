#pragma once
#include <QWidget>
#include "editor/project.h"

class QUndoStack;
namespace airxonix::editor {
// One page of the window. `open` shows something particular: a resource id, a level, a file. False when it cannot.
class Page : public QWidget {
    Q_OBJECT
public:
    explicit Page(Project& p) : project(p) {}
    virtual bool open(const QString&, QString& error) { error = "This page has nothing to open."; return false; }
    virtual void show_3d() {}
    virtual bool may_close() { return true; }        // asks about unsaved work
    virtual bool busy() const { return false; }      // a picture that was asked for is still to come
Q_SIGNALS:
    void status(QString);
    void show_resource(QString id);                  // jump to the Resources page
protected:
    Project& project;
};
Page* make_resources_page(Project&);
Page* make_meshes_page(Project&);
Page* make_levels_page(Project&);
Page* make_simulation_page(Project&);
Page* make_replays_page(Project&);
Page* make_graphics_page(Project&);
Page* make_custom_page(Project&);

struct PageInfo { const char *name, *title; Page* (*make)(Project&); };
std::span<const PageInfo> pages();
} // namespace airxonix::editor
