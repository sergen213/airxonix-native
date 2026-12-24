#pragma once
#include <QStackedWidget>
#include <QTimer>
#include "launcher/context.h"
#include "launcher/widgets.h"

class QLineEdit;
class QProgressBar;
namespace airxonix::launcher {
// First-run setup and later imports: choose a source, check it, copy with progress, result.
class ImportWizard : public QWidget {
    Q_OBJECT
public:
    enum Step { Source, Check, Working, Finished };
    explicit ImportWizard(Context&, QWidget* parent = nullptr);
    ~ImportWizard() override;

    Step step() const { return Step(pages_->currentIndex()); }
    void open_source(const QString& path); // identifies a file or folder and moves to Check
    void use_folder(const QString& dir);   // registers an installed copy or an earlier import where it is
    void open_paths(const QStringList&);   // dropped files; the first one that can be the game
    void cancel();
    void step_back();                      // what the back button of a controller does

signals:
    void step_changed(int step);
    void play();
    void closed();
    void verify();

protected:
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragLeaveEvent(QDragLeaveEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    QWidget* build_source();
    QWidget* build_check();
    QWidget* build_working();
    QWidget* build_finished();
    void go(Step);
    void mark_step(int index);
    void show_info(const installer::MediaInfo&);
    void refresh_space();
    void start_import();
    void poll_progress();
    void find_media();
    void search_computer();
    void show_result(const installer::Result&);
    void set_choosing(bool);
    std::filesystem::path destination() const;

    Context& context_;
    QStackedWidget* pages_;
    std::vector<QLabel*> steps_;
    QTimer poll_;
    std::shared_ptr<SharedProgress> progress_;
    installer::MediaInfo info_;
    bool from_media_ = false; // the last result came from an import, so "Try again" returns to Check

    // Source
    QFrame* drop_zone_;
    Banner* source_banner_;
    QVBoxLayout *media_list_, *found_;
    QWidget* media_box_;
    std::vector<QWidget*> source_buttons_;
    // Check
    QLabel *check_facts_, *space_;
    Banner* check_banner_;
    QLineEdit* destination_;
    QPushButton *import_, *in_place_;
    // Working
    QLabel *work_title_, *work_file_, *work_percent_;
    QProgressBar* bar_;
    QPushButton* cancel_;
    // Finished
    QLabel *result_icon_, *result_title_, *result_text_;
    QPushButton *play_, *open_launcher_, *retry_, *other_, *logs_;
};
QString error_headline(installer::Error);
QString error_detail(installer::Error, const std::string& message, const std::string& other_game = {}); // translated where the cause is known
extern const QStringList kMediaExtensions;
} // namespace airxonix::launcher
