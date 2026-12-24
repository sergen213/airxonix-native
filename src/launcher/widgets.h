#pragma once
#include <QAbstractButton>
#include <QBoxLayout>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <filesystem>
#include <functional>

class QButtonGroup;
namespace airxonix::launcher {
// A field seen from the side along the top edge: filled ground on the left, the glowing line that bounds it, a ball.
class FieldStrip : public QWidget {
public:
    explicit FieldStrip(QWidget* parent = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
};

// The field with a ball. Text and buttons placed inside sit on its dark left side.
class Hero : public QWidget {
public:
    explicit Hero(QWidget* parent = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QPixmap art_;
};

class Toggle : public QAbstractButton {
public:
    explicit Toggle(QWidget* parent = nullptr);
    QSize sizeHint() const override { return {54, 32}; }
protected:
    void paintEvent(QPaintEvent*) override;
};

// Check box with a second line of text; the whole row can be clicked or tapped.
class CheckRow : public QAbstractButton {
public:
    CheckRow(const QString& title, const QString& detail, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {160, sizeHint().height()}; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString detail_;
};

// Combo box painted in the theme. Ignores the wheel unless focused, so scrolling a page changes nothing.
class Choice : public QComboBox {
public:
    explicit Choice(QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {150, 38}; }
protected:
    void paintEvent(QPaintEvent*) override;
    void wheelEvent(QWheelEvent*) override;
};

// A few exclusive options side by side.
class Segmented : public QWidget {
public:
    Segmented(const QStringList& options, QWidget* parent = nullptr);
    void set_index(int);
    void on_change(std::function<void(int)>);
    void set_accessible_name(const QString&);
private:
    QButtonGroup* group_;
};

enum class Tone { Info, Good, Warn, Bad };
QColor tone_color(Tone);
// Coloured message strip with an icon; hidden while empty.
class Banner : public QFrame {
public:
    explicit Banner(QWidget* parent = nullptr);
    void show_message(Tone, const QString& headline, const QString& detail = {});
    void clear();
private:
    QLabel *icon_, *text_;
};

// Rounded box of setting rows.
class Card : public QFrame {
public:
    explicit Card(const QString& title = {}, QWidget* parent = nullptr);
    void add_row(const QString& title, const QString& description, QWidget* control);
    QVBoxLayout* body;
private:
    bool first_row_ = true;
};

// Scrolling page with a title; content stays at a readable width.
class Page : public QScrollArea {
public:
    explicit Page(const QString& title, const QString& subtitle = {}, QWidget* parent = nullptr);
    QVBoxLayout* body;
protected:
    void resizeEvent(QResizeEvent*) override;
private:
    QVBoxLayout* outer_;
};

QLabel* text_label(const QString& text, const char* style = nullptr); // wraps, plain text
QPushButton* button(const QString& text, const char* icon_name = nullptr, bool primary = false);
QLayout* button_row(std::initializer_list<QWidget*> buttons);          // wraps on narrow windows
void repolish(QWidget*);
QString human_size(uint64_t bytes);

// Message with a details box, for errors that need an answer. Non-blocking.
void show_problem(QWidget* parent, const QString& headline, const QString& detail, const std::filesystem::path& log_folder = {});
void ask(QWidget* parent, const QString& question, const QString& detail, const QString& yes, std::function<void()> on_yes);
void open_folder(const std::filesystem::path&); // creates it first, so an empty save folder opens too
void clear_layout(QLayout*);                    // deletes the widgets and layouts in it
void scroll_by_touch(QAbstractScrollArea*);     // a finger moves the content, as on a phone
} // namespace airxonix::launcher
