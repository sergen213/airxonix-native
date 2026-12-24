#include "editor/widgets.h"
#include <QHeaderView>
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <SDL3/SDL.h>

namespace airxonix::editor {
QImage to_image(const formats::Picture& p) {
    QImage out(p.width, p.height, QImage::Format_RGBA8888);
    for (int y = 0; y < p.height; ++y) std::memcpy(out.scanLine(y), p.rgba.data() + size_t(y) * size_t(p.width), size_t(p.width) * 4);
    return out;
}
QTableWidget* make_table(QStringList header, QWidget* parent) {
    auto* t = new QTableWidget(0, int(header.size()), parent);
    t->setHorizontalHeaderLabels(header);
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(t->fontMetrics().height() + 8);
    t->horizontalHeader()->setStretchLastSection(true);
    t->horizontalHeader()->setHighlightSections(false);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setAlternatingRowColors(true);
    t->setShowGrid(false);
    return t;
}
void fill_pairs(QTableWidget* t, const std::vector<std::pair<QString, QString>>& rows) {
    t->setRowCount(int(rows.size()));
    t->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents); // long values wrap
    for (int i = 0; i < int(rows.size()); ++i) {
        t->setItem(i, 0, new QTableWidgetItem(rows[size_t(i)].first));
        auto* value = new QTableWidgetItem(rows[size_t(i)].second);
        value->setToolTip(rows[size_t(i)].second);
        t->setItem(i, 1, value);
    }
    t->resizeColumnToContents(0);
}
QString text(std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
QString severity_text(Severity s) { return s == Severity::Error ? "Error" : s == Severity::Warning ? "Warning" : "Note"; }
QColor severity_colour(Severity s) { return s == Severity::Error ? QColor(214, 64, 58) : s == Severity::Warning ? QColor(214, 142, 30) : QColor(70, 130, 200); }

// ---- PictureView -------------------------------------------------------------------------------------
PictureView::PictureView(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumSize(160, 120);
}
void PictureView::set_picture(const QImage& image) {
    source_ = image;
    pan_ = {};
    set_channel(channel_);
}
void PictureView::set_channel(Channel c) {
    channel_ = c;
    shown_ = source_;
    if (c != Channel::All && !source_.isNull()) {
        for (int y = 0; y < shown_.height(); ++y) {
            uchar* p = shown_.scanLine(y);
            for (int x = 0; x < shown_.width(); ++x, p += 4) {
                const int v = c == Channel::Red ? p[0] : c == Channel::Green ? p[1] : c == Channel::Blue ? p[2] : (p[0] * 299 + p[1] * 587 + p[2] * 114) / 1000;
                p[0] = p[1] = p[2] = uchar(v);
            }
        }
    }
    update();
}
void PictureView::set_zoom(double z) {
    zoom_ = z <= 0 ? 0 : std::clamp(z, 0.25, 64.0);
    if (zoom_ == 0) pan_ = {};
    update();
    Q_EMIT zoom_changed();
}
double PictureView::shown_zoom() const {
    if (zoom_ > 0 || source_.isNull()) return zoom_ > 0 ? zoom_ : 1;
    return std::clamp(std::min((width() - 16.0) / source_.width(), (height() - 16.0) / source_.height()), 0.05, 16.0);
}
QRectF PictureView::target() const {
    const QSizeF size = QSizeF(source_.size()) * shown_zoom();
    return {QPointF((width() - size.width()) / 2, (height() - size.height()) / 2) + pan_, size};
}
void PictureView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Base));
    if (shown_.isNull()) {
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(rect(), Qt::AlignCenter, "No picture selected");
        return;
    }
    const QRectF t = target();
    p.save(); // chequered ground shows transparent icon pixels
    p.setClipRect(t);
    for (int y = int(t.top()) / 8 - 1; y * 8 < t.bottom(); ++y)
        for (int x = int(t.left()) / 8 - 1; x * 8 < t.right(); ++x) p.fillRect(x * 8, y * 8, 8, 8, (x + y) & 1 ? QColor(150, 150, 150) : QColor(105, 105, 105));
    p.restore();
    p.setRenderHint(QPainter::SmoothPixmapTransform, shown_zoom() < 1);
    p.drawImage(t, shown_);
    p.setPen(palette().color(QPalette::Mid));
    p.drawRect(t.adjusted(-0.5, -0.5, 0.5, 0.5));
}
void PictureView::wheelEvent(QWheelEvent* e) {
    if (source_.isNull() || !e->angleDelta().y()) return;
    const double before = shown_zoom();
    const QPointF at = e->position() - target().topLeft();
    zoom_ = std::clamp(before * std::pow(1.25, e->angleDelta().y() / 120.0), 0.25, 64.0);
    const QPointF moved = target().topLeft() + at * (zoom_ / before);
    pan_ += e->position() - moved;
    update();
    Q_EMIT zoom_changed();
}
void PictureView::mousePressEvent(QMouseEvent* e) { grabbed_ = e->position(); }
void PictureView::mouseMoveEvent(QMouseEvent* e) {
    if (e->buttons()) { pan_ += e->position() - grabbed_; grabbed_ = e->position(); update(); return; }
    const QPointF at = (e->position() - target().topLeft()) / shown_zoom();
    const QPoint pixel(int(std::floor(at.x())), int(std::floor(at.y())));
    Q_EMIT hovered(source_.rect().contains(pixel) ? QString("%1, %2: %3").arg(pixel.x()).arg(pixel.y()).arg(source_.pixelColor(pixel).name()) : QString());
}

// ---- WaveView ----------------------------------------------------------------------------------------
WaveView::WaveView(QWidget* parent) : QWidget(parent) { setMinimumHeight(100); }
void WaveView::set_sound(const formats::Pcm& s) {
    constexpr size_t kSlices = 2000;
    peaks_.clear();
    const size_t frame = size_t(s.channels) * s.bits / 8, frames = frame ? s.samples.size() / frame : 0;
    const auto value = [&](size_t i) {
        const uint8_t* p = s.samples.data() + i * frame;
        return s.bits == 8 ? float(int(p[0]) - 128) / 128 : float(int16_t(p[0] | p[1] << 8)) / 32768;
    };
    const size_t slices = std::min(kSlices, frames);
    for (size_t k = 0; k < slices; ++k) {
        float low = 1, high = -1;
        for (size_t i = k * frames / slices; i < (k + 1) * frames / slices; ++i) { const float v = value(i); low = std::min(low, v); high = std::max(high, v); }
        peaks_.emplace_back(low, high);
    }
    seconds_ = s.rate ? double(frames) / s.rate : 0;
    position_ = -1;
    update();
}
void WaveView::set_position(double f) { position_ = f; update(); }
void WaveView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Base));
    const double middle = height() / 2.0, scale = middle - 14;
    p.setPen(palette().color(QPalette::Mid));
    p.drawLine(QPointF(0, middle), QPointF(width(), middle));
    if (peaks_.empty()) return;
    p.setPen(palette().color(QPalette::Highlight));
    for (int x = 0; x < width(); ++x) {
        const size_t from = size_t(x) * peaks_.size() / size_t(width()), to = std::max(from + 1, (size_t(x) + 1) * peaks_.size() / size_t(width()));
        float low = 1, high = -1;
        for (size_t i = from; i < to && i < peaks_.size(); ++i) { low = std::min(low, peaks_[i].first); high = std::max(high, peaks_[i].second); }
        p.drawLine(QPointF(x + 0.5, middle - high * scale), QPointF(x + 0.5, middle - low * scale + 0.5));
    }
    p.setPen(palette().color(QPalette::Text));
    p.drawText(rect().adjusted(6, 2, -6, -2), Qt::AlignRight | Qt::AlignBottom, QString("%1 s").arg(seconds_, 0, 'f', 2));
    if (position_ >= 0) {
        p.setPen(QPen(severity_colour(Severity::Error), 2));
        p.drawLine(QPointF(position_ * width(), 0), QPointF(position_ * width(), height()));
    }
}
void WaveView::mousePressEvent(QMouseEvent* e) { if (!peaks_.empty()) Q_EMIT seek(std::clamp(e->position().x() / width(), 0.0, 1.0)); }

// ---- Player ------------------------------------------------------------------------------------------
Player::Player(QObject* parent) : QObject(parent) {
    timer_.setInterval(40);
    connect(&timer_, &QTimer::timeout, this, [this] {
        if (stream_ && SDL_GetAudioStreamQueued(stream_) == 0) stop(); else Q_EMIT changed();
    });
}
Player::~Player() { if (stream_) SDL_DestroyAudioStream(stream_); }
bool Player::play(const formats::Pcm& s, double from, QString& error) {
    stop();
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1"); // SDL's own would swallow Ctrl+C and SIGTERM
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) { error = SDL_GetError(); return false; }
    const SDL_AudioSpec spec{s.bits == 16 ? SDL_AUDIO_S16LE : SDL_AUDIO_U8, s.channels, int(s.rate)};
    const size_t frame = size_t(s.channels) * s.bits / 8;
    total_ = s.samples.size();
    size_t start = size_t(std::clamp(from, 0.0, 1.0) * double(total_ / frame)) * frame;
    if (start >= total_) start = 0;
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_ || !SDL_PutAudioStreamData(stream_, s.samples.data() + start, int(total_ - start)) || !SDL_FlushAudioStream(stream_) || !SDL_ResumeAudioStreamDevice(stream_)) {
        error = SDL_GetError();
        stop();
        return false;
    }
    timer_.start();
    Q_EMIT changed();
    return true;
}
void Player::stop() {
    timer_.stop();
    if (stream_) { SDL_DestroyAudioStream(stream_); stream_ = nullptr; }
    Q_EMIT changed();
}
double Player::position() const {
    if (!stream_ || !total_) return -1;
    return 1 - double(SDL_GetAudioStreamQueued(stream_)) / double(total_);
}
} // namespace airxonix::editor
