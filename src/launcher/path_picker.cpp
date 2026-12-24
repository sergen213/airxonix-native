#include "launcher/path_picker.h"
#include <QDir>
#include <QFileDialog>
#include <QGuiApplication>
#include <QListWidget>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QStyleHints>
#include <QTimer>
#include "launcher/gamepad.h"
#include "launcher/theme.h"
#include "launcher/widgets.h"

namespace airxonix::launcher {
namespace {
enum { PathRole = Qt::UserRole, IsFileRole };
}

PathPicker::PathPicker(const QString& title, const QStringList& extensions, const QString& start, QWidget* parent) : QDialog(parent), extensions_(extensions), where_(text_label({}, "muted")), list_(new QListWidget) {
    setAttribute(Qt::WA_DeleteOnClose);
    setObjectName("picker");
    setWindowTitle(title);
    resize(parent ? QSize(900, 620).boundedTo(parent->window()->size()) : QSize(900, 620));
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(10);
    layout->addWidget(text_label(title, "section"));
    QList<std::pair<QString, QString>> places{{tr("Home"), QDir::homePath()}, {tr("Downloads"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)}};
    for (const auto& volume : QStorageInfo::mountedVolumes()) {
        const QString root = volume.rootPath();
        if (volume.isReady() && (root.startsWith("/run/media/") || root.startsWith("/media/") || root.startsWith("/mnt/"))) places.append({volume.displayName(), root});
    }
    auto* bar = new QWidget;
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 0, 0);
    for (const auto& [name, path] : places.mid(0, 6)) {
        auto* b = button(name.left(24), "folder");
        connect(b, &QPushButton::clicked, this, [this, path] { enter(path); });
        row->addWidget(b);
    }
    row->addStretch(1);
    layout->addWidget(bar);
    layout->addWidget(where_);
    list_->setObjectName("files");
    list_->setAccessibleName(tr("Files and folders"));
    list_->setIconSize({24, 24});
    list_->setStyleSheet("QListWidget::item { padding: 11px 10px; }");
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    scroll_by_touch(list_);
    layout->addWidget(list_, 1);
    auto* cancel = button(tr("Cancel"));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    if (extensions_.isEmpty()) {
        use_ = button(tr("Use this folder"), "check", true);
        use_->setObjectName("use_folder");
        connect(use_, &QPushButton::clicked, this, [this] { choose(dir_); });
        layout->addLayout(button_row({use_, cancel}));
    } else layout->addLayout(button_row({cancel}));
    // One click or tap opens. The second half of a double click would land on whatever the new folder shows there.
    const auto recent = [this] { return clicked_.isValid() && clicked_.elapsed() < QGuiApplication::styleHints()->mouseDoubleClickInterval(); };
    // A list passes Return on after activating, and the dialog would click its first button with it.
    for (auto* b : findChildren<QPushButton*>()) b->setAutoDefault(false);
    connect(list_, &QListWidget::itemActivated, this, [this, recent](QListWidgetItem* item) { if (!recent()) activate(list_->row(item)); });
    connect(list_, &QListWidget::itemClicked, this, [this, recent](QListWidgetItem* item) {
        if (recent()) return;
        clicked_.start();
        activate(list_->row(item));
    });
    enter(QDir(start).exists() ? start : QDir::homePath());
}

void PathPicker::showEvent(QShowEvent* e) {
    QDialog::showEvent(e);
    QTimer::singleShot(0, list_, [this] { list_->setFocus(); }); // QDialog would choose the first button
}

void PathPicker::enter(const QString& dir) {
    const QString before = dir_;
    dir_ = QDir::cleanPath(dir);
    where_->setText(dir_);
    list_->clear();
    const auto add = [this](const QString& name, const QString& path, const char* picture, bool file) {
        QIcon both = icon(picture, theme().accent_text);
        both.addPixmap(icon(picture, theme().on_accent).pixmap(QSize(24, 24), devicePixelRatioF()), QIcon::Selected);
        auto* item = new QListWidgetItem(both, name, list_);
        item->setData(PathRole, path);
        item->setData(IsFileRole, file);
    };
    QDir here(dir_);
    if (!here.isRoot()) add(tr("Up one folder"), QFileInfo(dir_).path(), "folder", false);
    QStringList filters;
    for (const auto& e : extensions_) filters << "*." + e;
    for (const auto& i : here.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) add(i.fileName(), i.filePath(), "folder", false);
    if (!extensions_.isEmpty())
        for (const auto& i : here.entryInfoList(filters, QDir::Files, QDir::Name | QDir::IgnoreCase)) add(QString("%1   (%2)").arg(i.fileName(), human_size(uint64_t(i.size()))), i.filePath(), "disc", true);
    int row = 0;
    for (int i = 0; i < list_->count(); ++i) if (list_->item(i)->data(PathRole).toString() == before) row = i;
    list_->setCurrentRow(row);
}

void PathPicker::activate(int row) {
    const auto* item = list_->item(row);
    if (!item) return;
    const QString path = item->data(PathRole).toString();
    if (item->data(IsFileRole).toBool()) choose(path); else enter(path);
}

void PathPicker::choose(const QString& path) {
    emit chosen(path);
    accept();
}

bool wants_big_picker() { return GamepadNavigator::in_use() || qEnvironmentVariableIsSet("SteamDeck") || qEnvironmentVariableIsSet("SteamGamepadUI") || qEnvironmentVariableIsSet("GAMESCOPE_WAYLAND_DISPLAY"); }

namespace {
void open_native(QWidget* parent, const QString& title, const QString& start, std::function<void(QString)> done, const std::function<void(QFileDialog&)>& set_up) {
    auto* dialog = new QFileDialog(parent, title, start);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    set_up(*dialog);
    QObject::connect(dialog, &QFileDialog::fileSelected, parent, [done = std::move(done)](const QString& path) { if (!path.isEmpty()) done(path); });
    dialog->open();
}
void open_big(QWidget* parent, const QString& title, const QStringList& extensions, const QString& start, std::function<void(QString)> done) {
    auto* picker = new PathPicker(title, extensions, start, parent);
    QObject::connect(picker, &PathPicker::chosen, parent, std::move(done), Qt::QueuedConnection); // after the dialog has closed
    picker->open();
}
} // namespace

void pick_file(QWidget* parent, const QString& title, const QString& kind, const QStringList& extensions, std::function<void(QString)> done) {
    const QString start = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (wants_big_picker()) return open_big(parent, title, extensions, start, std::move(done));
    QStringList patterns;
    for (const auto& e : extensions) patterns << "*." + e << "*." + e.toUpper();
    open_native(parent, title, start, std::move(done), [&](QFileDialog& d) { d.setFileMode(QFileDialog::ExistingFile); d.setNameFilters({QString("%1 (%2)").arg(kind, patterns.join(' ')), PathPicker::tr("All files (*)")}); });
}
void pick_folder(QWidget* parent, const QString& title, const QString& start, std::function<void(QString)> done) {
    if (wants_big_picker()) return open_big(parent, title, {}, start, std::move(done));
    open_native(parent, title, start, std::move(done), [](QFileDialog& d) { d.setFileMode(QFileDialog::Directory); d.setOption(QFileDialog::ShowDirsOnly); });
}
void pick_save_file(QWidget* parent, const QString& title, const QString& suggestion, std::function<void(QString)> done) {
    const QFileInfo proposed(suggestion);
    if (wants_big_picker()) return open_big(parent, title, {}, proposed.path(), [done = std::move(done), name = proposed.fileName()](const QString& dir) { done(QDir(dir).filePath(name)); });
    open_native(parent, title, proposed.path(), std::move(done), [&](QFileDialog& d) { d.setAcceptMode(QFileDialog::AcceptSave); d.setFileMode(QFileDialog::AnyFile); d.selectFile(suggestion); });
}
} // namespace airxonix::launcher
