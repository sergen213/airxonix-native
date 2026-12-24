#include "launcher/settings_store.h"

namespace airxonix::launcher {
SettingsStore::SettingsStore(std::filesystem::path file, QObject* parent) : QObject(parent), file_(std::move(file)), settings_(Settings::load(file_)) {
    settings_.preset = preset_of(settings_); // the file may have been edited by hand
    timer_.setSingleShot(true);
    timer_.setInterval(250);
    connect(&timer_, &QTimer::timeout, this, &SettingsStore::flush);
}
SettingsStore::~SettingsStore() { flush(); }

bool SettingsStore::flush() {
    timer_.stop();
    if (!dirty_) return true;
    dirty_ = !settings_.save(file_);
    if (dirty_) emit save_failed(QString::fromStdString(file_.native()));
    return !dirty_;
}

void SettingsStore::reload() {
    if (!flush()) return;
    settings_ = Settings::load(file_);
    settings_.preset = preset_of(settings_);
    emit changed();
}

Preset preset_of(const Settings& s) {
    const auto matches = [&](Preset p) {
        Settings t = s;
        t.apply(p); // keeps HDR and the accessibility switches, so those belong to every preset
        return t.graphics == s.graphics && t.trail == s.trail && t.capture == s.capture && t.aspect == s.aspect;
    };
    if (s.preset != Preset::Custom && matches(s.preset)) return s.preset;
    for (int p = 0; p < int(Preset::Custom); ++p) if (matches(Preset(p))) return Preset(p);
    return Preset::Custom;
}
} // namespace airxonix::launcher
