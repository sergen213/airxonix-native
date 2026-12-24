#pragma once
#include <QDialog>
#include <QElapsedTimer>
#include <filesystem>
#include <functional>

class QLabel;
class QListWidget;
class QPushButton;
namespace airxonix::launcher {
// File and folder chooser with large rows that works with a controller or a finger. The desktop's own dialog is used
// unless the launcher runs in Steam's game mode or a controller has been used.
class PathPicker : public QDialog {
    Q_OBJECT
public:
    // extensions: "zip", ...; empty chooses a folder.
    PathPicker(const QString& title, const QStringList& extensions, const QString& start, QWidget* parent);
    void enter(const QString& dir);
    QString directory() const { return dir_; }

protected:
    void showEvent(QShowEvent*) override;

signals:
    void chosen(const QString& path);

private:
    void activate(int row);
    void choose(const QString& path);
    QStringList extensions_;
    QString dir_;
    QElapsedTimer clicked_;
    QLabel* where_;
    QListWidget* list_;
    QPushButton* use_ = nullptr;
};

bool wants_big_picker();
// Both return at once; `done` runs only when something was chosen.
void pick_file(QWidget* parent, const QString& title, const QString& kind, const QStringList& extensions, std::function<void(QString)> done);
void pick_folder(QWidget* parent, const QString& title, const QString& start, std::function<void(QString)> done);
void pick_save_file(QWidget* parent, const QString& title, const QString& suggestion, std::function<void(QString)> done);
} // namespace airxonix::launcher
