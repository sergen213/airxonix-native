#pragma once
#include <QMainWindow>
#include <vector>
#include "editor/pages.h"

class QListWidget;
class QStackedWidget;
namespace airxonix::editor {
class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(Project&);
    bool show_page(const QString& name);
    Page* page(const QString& name);
    Page* current() const;
protected:
    void closeEvent(QCloseEvent*) override;
private:
    void choose_installation();
    Project& project_;
    QListWidget* list_;
    QStackedWidget* stack_;
    std::vector<Page*> pages_;
};
void apply_theme(const std::string& choice); // "light", "dark" or the desktop's
} // namespace airxonix::editor
