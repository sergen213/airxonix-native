#pragma once
// Views shared by the pages: pictures, waveforms and sound playback.
#include <QImage>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>
#include <span>
#include <vector>
#include "formats/catalog.h"

struct SDL_AudioStream;
namespace airxonix::editor {
QImage to_image(const formats::Picture&);
// Two columns of names and values, read-only.
QTableWidget* make_table(QStringList header, QWidget* parent = nullptr);
void fill_pairs(QTableWidget*, const std::vector<std::pair<QString, QString>>&);
QString text(std::string_view);
QString severity_text(Severity);
QColor severity_colour(Severity);

class PictureView final : public QWidget {
    Q_OBJECT
public:
    enum class Channel { All, Red, Green, Blue, Brightness };
    explicit PictureView(QWidget* parent = nullptr);
    void set_picture(const QImage&);
    void set_channel(Channel);
    void set_zoom(double);              // 0 = fit
    double zoom() const { return zoom_; }
    double shown_zoom() const;
    QSize sizeHint() const override { return {360, 300}; }
Q_SIGNALS:
    void hovered(QString);              // "12, 40: #a0b0c0", empty outside
    void zoom_changed();
protected:
    void paintEvent(QPaintEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
private:
    QRectF target() const;
    QImage source_, shown_;
    Channel channel_ = Channel::All;
    double zoom_ = 0;
    QPointF pan_, grabbed_;
};

class WaveView final : public QWidget {
    Q_OBJECT
public:
    explicit WaveView(QWidget* parent = nullptr);
    void set_sound(const formats::Pcm&);
    void set_position(double fraction); // below 0 = none
    QSize sizeHint() const override { return {360, 160}; }
Q_SIGNALS:
    void seek(double fraction);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
private:
    std::vector<std::pair<float, float>> peaks_; // lowest and highest sample per slice, -1..1
    double position_ = -1, seconds_ = 0;
};

// Plays one sound at a time through SDL.
class Player final : public QObject {
    Q_OBJECT
public:
    explicit Player(QObject* parent = nullptr);
    ~Player() override;
    bool play(const formats::Pcm&, double from_fraction, QString& error);
    void stop();
    bool playing() const { return stream_ != nullptr; }
    double position() const;            // fraction, -1 when silent
Q_SIGNALS:
    void changed();
private:
    SDL_AudioStream* stream_ = nullptr;
    size_t total_ = 0;
    QTimer timer_;
};
} // namespace airxonix::editor
