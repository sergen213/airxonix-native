#include "launcher/controls.h"
#include <QCoreApplication>
#include <QSlider>

namespace airxonix::launcher {
namespace {
struct P { Q_DECLARE_TR_FUNCTIONS(Presets) };

QWidget* make_slider(Context& context, int low, int high, int step, const QString& format, std::function<int(const Settings&)> get, std::function<void(int)> set) {
    auto* box = new QWidget;
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(12);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(low, high);
    slider->setSingleStep(step);
    slider->setPageStep(step * 2);
    slider->setMinimumWidth(130);
    slider->setMaximumWidth(260);
    auto* label = new QLabel;
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    label->setMinimumWidth(std::max(label->fontMetrics().horizontalAdvance(format.arg(low)), label->fontMetrics().horizontalAdvance(format.arg(high))) + 14);
    row->addWidget(slider, 1);
    row->addWidget(label);
    box->setFocusProxy(slider);
    QObject::connect(box, &QObject::objectNameChanged, slider, [slider](const QString& name) { slider->setObjectName(name + "_slider"); });
    follow(context, slider, [&context, slider, label, get, format] {
        const int value = get(context.settings.get());
        slider->setValue(value);
        label->setText(value < slider->minimum() ? P::tr("Automatic") : format.arg(value));
    });
    QObject::connect(slider, &QSlider::valueChanged, slider, [set](int v) { set(v); });
    return box;
}
template <class T> QWidget* scaled(Context& context, Field<T> f, double scale, int low, int high, int step, const QString& format) {
    return make_slider(context, low, high, step, format, [f, scale](const Settings& s) { return qRound(double(f.read(s)) * scale); }, [&context, f, scale](int v) { f.write(context, T(v / scale)); });
}
} // namespace

Toggle* bind_toggle(Context& context, Field<bool> f) {
    auto* toggle = new Toggle;
    follow(context, toggle, [&context, toggle, f] { toggle->setChecked(f.read(context.settings.get())); toggle->update(); });
    QObject::connect(toggle, &QAbstractButton::toggled, toggle, [&context, f](bool on) { f.write(context, on); });
    return toggle;
}
QWidget* bind_slider(Context& context, Field<int> f, int low, int high, int step, const QString& format) {
    return make_slider(context, low, high, step, format, [f](const Settings& s) { return f.read(s); }, [&context, f](int v) { f.write(context, v); });
}
QWidget* bind_slider(Context& context, Field<double> f, double scale, int low, int high, int step, const QString& format) { return scaled(context, f, scale, low, high, step, format); }
QWidget* bind_slider(Context& context, Field<float> f, double scale, int low, int high, int step, const QString& format) { return scaled(context, f, scale, low, high, step, format); }
QString percent_format() { return P::tr("%1%", "percent"); }

QString preset_label(Preset p) {
    switch (p) {
    case Preset::Classic: return P::tr("Classic");
    case Preset::EnhancedLow: return P::tr("Enhanced Low");
    case Preset::EnhancedMedium: return P::tr("Enhanced Medium");
    case Preset::EnhancedHigh: return P::tr("Enhanced High");
    case Preset::EnhancedUltra: return P::tr("Enhanced Ultra");
    case Preset::RayTracingHigh: return P::tr("Ray Tracing High");
    case Preset::RayTracingUltra: return P::tr("Ray Tracing Ultra");
    case Preset::SteamDeck: return P::tr("Steam Deck");
    case Preset::Custom: break;
    }
    return P::tr("Custom");
}
QString preset_description(Preset p) {
    switch (p) {
    case Preset::Classic: return P::tr("The game as it was in 2001: original picture, 4:3 with bars, no smoothing.");
    case Preset::EnhancedLow: return P::tr("Wide and smooth, with simple light and shadows. For older or built-in graphics chips.");
    case Preset::EnhancedMedium: return P::tr("Soft shadows, better materials and a glowing line behind your craft. Good for most computers.");
    case Preset::EnhancedHigh: return P::tr("Detailed light, reflections on the balls, sharper textures and an effect when an area is filled. For graphics cards.");
    case Preset::EnhancedUltra: return P::tr("Everything at its best without ray tracing. Needs a fast graphics card.");
    case Preset::RayTracingHigh: return P::tr("Enhanced High with ray-traced shadows, reflections and ambient occlusion, where the graphics card can do it.");
    case Preset::RayTracingUltra: return P::tr("Enhanced Ultra with every ray-traced effect. For the fastest graphics cards.");
    case Preset::SteamDeck: return P::tr("Tuned for a small screen, 60 frames per second and long battery life.");
    case Preset::Custom: break;
    }
    return P::tr("Your own mix of settings from the Graphics and Ray Tracing pages.");
}

Choice* bind_preset(Context& context) {
    auto* box = new Choice;
    for (int p = 0; p <= int(Preset::Custom); ++p) box->addItem(preset_label(Preset(p)));
    follow(context, box, [&context, box] { box->setCurrentIndex(int(context.settings.get().preset)); box->update(); });
    QObject::connect(box, &QComboBox::currentIndexChanged, box, [&context](int i) {
        if (i >= 0 && Preset(i) != context.settings.get().preset) context.settings.change([&](Settings& s) { s.apply(Preset(i)); });
    });
    return box;
}
} // namespace airxonix::launcher
