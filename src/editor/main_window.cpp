#include "editor/main_window.h"
#include <QApplication>
#include <QCloseEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMenuBar>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleHints>
#include <algorithm>
#include <iterator>
#include "version.h"

namespace airxonix::editor {
std::span<const PageInfo> pages() {
    static constexpr PageInfo kPages[] = {
        {"resources", "Resources", make_resources_page}, {"meshes", "Meshes", make_meshes_page}, {"levels", "Levels", make_levels_page},
        {"simulation", "Simulation", make_simulation_page}, {"replays", "Replays", make_replays_page},
        {"graphics", "Graphics", make_graphics_page}, {"custom", "Custom levels", make_custom_page},
    };
    return kPages;
}
void apply_theme(const std::string& choice) {
    QApplication::setStyle("Fusion");
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QApplication::styleHints()->setColorScheme(choice == "light" ? Qt::ColorScheme::Light : choice == "dark" ? Qt::ColorScheme::Dark : Qt::ColorScheme::Unknown);
#else
    (void)choice;
#endif
}

MainWindow::MainWindow(Project& project) : project_(project), list_(new QListWidget), stack_(new QStackedWidget) {
    setWindowTitle("AirXonix editor");
    list_->setAccessibleName("Pages");
    for (const PageInfo& info : pages()) {
        auto* p = info.make(project_);
        pages_.push_back(p);
        list_->addItem(info.title);
        stack_->addWidget(p);
        connect(p, &Page::status, this, [this](const QString& s) { statusBar()->showMessage(s); });
        connect(p, &Page::show_resource, this, [this](const QString& id) { QString error; show_page("resources"); current()->open(id, error); });
    }
    list_->setFixedWidth(list_->sizeHintForColumn(0) + 32);
    connect(list_, &QListWidget::currentRowChanged, stack_, &QStackedWidget::setCurrentIndex);
    connect(&project_, &Project::message, this, [this](const QString& s) { statusBar()->showMessage(s); });
    auto* centre = new QWidget;
    auto* l = new QHBoxLayout(centre);
    l->setContentsMargins(6, 6, 0, 0);
    l->addWidget(list_);
    l->addWidget(stack_, 1);
    setCentralWidget(centre);
    auto* file = menuBar()->addMenu("&File");
    file->addAction("Open &installation…", QKeySequence::Open, this, [this] { choose_installation(); });
    file->addAction("&Reload installation", QKeySequence::Refresh, this, [this] { project_.open(project_.game_dir()); });
    file->addSeparator();
    file->addAction("&Quit", QKeySequence::Quit, this, &QWidget::close);
    auto* view = menuBar()->addMenu("&View");
    for (size_t i = 0; i < pages_.size(); ++i) view->addAction(pages()[i].title, QKeySequence(QString("Ctrl+%1").arg(i + 1)), this, [this, i] { list_->setCurrentRow(int(i)); });
    list_->setCurrentRow(0);
    resize(1440, 900);
    statusBar()->showMessage(project_.game_dir().empty() ? "No installation is set up. Use File, Open installation, or import the game in the launcher." : "The installation is only read, never changed.");
}
Page* MainWindow::current() const { return pages_[size_t(stack_->currentIndex())]; }
Page* MainWindow::page(const QString& name) {
    const auto it = std::ranges::find_if(pages(), [&](const PageInfo& i) { return name == i.name; });
    return it == pages().end() ? nullptr : pages_[size_t(it - pages().begin())];
}
bool MainWindow::show_page(const QString& name) {
    Page* p = page(name);
    if (!p) return false;
    list_->setCurrentRow(int(std::ranges::find(pages_, p) - pages_.begin()));
    return true;
}
void MainWindow::choose_installation() {
    const QString dir = QFileDialog::getExistingDirectory(this, "Directory with program.exe", QString::fromStdString(project_.game_dir().string()));
    if (!dir.isEmpty()) project_.open(dir.toStdString());
}
void MainWindow::closeEvent(QCloseEvent* e) {
    if (std::ranges::all_of(pages_, [](Page* p) { return p->may_close(); })) e->accept(); else e->ignore();
}
} // namespace airxonix::editor
