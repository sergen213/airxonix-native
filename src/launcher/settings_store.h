#pragma once
#include <QObject>
#include <QTimer>
#include "app/settings.h"

namespace airxonix::launcher {
// The preset whose expansion equals the present look, preferring the one stored; Custom when none does.
Preset preset_of(const Settings&);

// The one airxonix::Settings instance the launcher edits. Changes reach the config file shortly after the last
// one; flush() writes them at once (before starting the game, on close).
class SettingsStore : public QObject {
    Q_OBJECT
public:
    explicit SettingsStore(std::filesystem::path file, QObject* parent = nullptr);
    ~SettingsStore() override;

    const Settings& get() const { return settings_; }
    template <class F> void change(F&& edit) {
        edit(settings_);
        dirty_ = true;
        timer_.start();
        emit changed();
    }
    // For everything a preset decides: the stored preset name follows the values.
    template <class F> void change_look(F&& edit) {
        change([&](Settings& s) { edit(s); s.preset = preset_of(s); });
    }
    bool flush();
    void reload(); // the game may have changed the file while it ran

signals:
    void changed();
    void save_failed(const QString& path);

private:
    std::filesystem::path file_;
    Settings settings_;
    QTimer timer_;
    bool dirty_ = false;
};

} // namespace airxonix::launcher
