#pragma once
// Controls bound to one field of Settings. Each follows changes made elsewhere.
#include <QSignalBlocker>
#include <algorithm>
#include <functional>
#include <memory>
#include "launcher/context.h"
#include "launcher/widgets.h"

namespace airxonix::launcher {
// `look` marks what a graphics preset decides: changing it updates the preset's name.
template <class T> struct Field {
    std::function<T&(Settings&)> at;
    bool look = false;
    const T& read(const Settings& s) const { return at(const_cast<Settings&>(s)); }
    void write(Context& context, const T& value) const {
        if (read(context.settings.get()) == value) return;
        const auto edit = [&](Settings& s) { at(s) = value; };
        if (look) context.settings.change_look(edit); else context.settings.change(edit);
    }
};
template <class T> Field<T> field(T Settings::* member, bool look = false) { return {[member](Settings& s) -> T& { return s.*member; }, look}; }
template <class T> Field<T> field(T render::Options::* member) { return {[member](Settings& s) -> T& { return s.graphics.*member; }, true}; }

template <class Read> void follow(Context& context, QWidget* control, Read refresh) {
    QObject::connect(&context.settings, &SettingsStore::changed, control, [control, refresh] { const QSignalBlocker block(control); refresh(); });
    const QSignalBlocker block(control);
    refresh();
}
template <class Condition> void enable_when(Context& context, QWidget* control, Condition condition) {
    follow(context, control, [&context, control, condition] { control->setEnabled(condition(context.settings.get())); });
}

template <class T> struct Option { QString name; T value; };

// A stored value that is not in the list stays selectable, so opening a page never changes a hand-made setting.
template <class T> Choice* bind_choice(Context& context, Field<T> f, std::vector<Option<T>> options, std::function<QString(const T&)> other_name = {}) {
    auto* box = new Choice;
    auto shared = std::make_shared<std::vector<Option<T>>>(std::move(options));
    for (const auto& o : *shared) box->addItem(o.name);
    if (!other_name) other_name = [](const T& v) {
        if constexpr (std::is_same_v<T, std::string>) return QString::fromStdString(v);
        else if constexpr (std::is_enum_v<T>) return QString::number(int(v));
        else return QString::number(v);
    };
    follow(context, box, [&context, box, f, shared, other_name] {
        const T& value = f.read(context.settings.get());
        auto it = std::ranges::find(*shared, value, &Option<T>::value);
        if (it == shared->end()) {
            shared->push_back({other_name(value), value});
            box->addItem(shared->back().name);
            it = shared->end() - 1;
        }
        box->setCurrentIndex(int(it - shared->begin()));
        box->update();
    });
    QObject::connect(box, &QComboBox::currentIndexChanged, box, [&context, f, shared](int i) { if (i >= 0) f.write(context, (*shared)[size_t(i)].value); });
    return box;
}
Toggle* bind_toggle(Context&, Field<bool>);
// Slider with a value label. shown = setting * scale, "%1" in `format` is the shown number.
QWidget* bind_slider(Context&, Field<int>, int low, int high, int step, const QString& format);
QWidget* bind_slider(Context&, Field<double>, double scale, int low, int high, int step, const QString& format);
QWidget* bind_slider(Context&, Field<float>, double scale, int low, int high, int step, const QString& format);
QString percent_format();

Choice* bind_preset(Context&);                 // with "Custom" appearing by itself
QString preset_label(Preset);
QString preset_description(Preset);
} // namespace airxonix::launcher
