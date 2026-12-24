#pragma once
#include <QtConcurrent/QtConcurrentRun>
#include <QObject>
#include <QPointer>
#include <mutex>
#include "launcher/profiles.h"
#include "launcher/settings_store.h"
#include "launcher/startup.h"

namespace airxonix::launcher {
namespace installer = axy::installer;
inline QString qs(const std::filesystem::path& p) { return QString::fromStdString(p.native()); }
inline std::filesystem::path fp(const QString& s) { return s.toStdString(); }

// State every page shares.
class Context : public QObject {
    Q_OBJECT
public:
    explicit Context(Services, QObject* parent = nullptr);

    const Services services;
    SettingsStore settings;
    Startup state;
    const Profiles profiles;

    bool ready() const { return state.route == Route::Play; }
    std::filesystem::path save_dir() const { return settings.get().save_dir.empty() ? profiles.directory(settings.get().profile) : settings.get().save_dir; }
    std::filesystem::path replay_dir() const { return services.paths.data / "replays"; }
    std::filesystem::path level_dir() const { return services.paths.data / "levels"; }
    QStringList game_arguments(QStringList) const; // with the launcher's own --config-dir and --data-dir
    void use_installation(const installer::Installation&); // validates (sizes only), selects and stores it
    void choose_another_installation();                   // after the active one was removed
    void set_validation(installer::Validation);

    // Work that must not be interrupted by a rebuild of the window (language, theme).
    bool busy() const { return jobs_ > 0; }
    void begin_job() { if (jobs_++ == 0) emit busy_changed(true); }
    void end_job() { if (--jobs_ == 0) emit busy_changed(false); }

signals:
    void installation_changed();
    void busy_changed(bool);
    void play_requested(const QStringList& extra);  // {} for the game itself, {"--play-replay", file}
    void wizard_requested(const QString& source);
    void page_requested(int page);
    void verify_requested();                        // opens Installation and checks every file

private:
    int jobs_ = 0;
};

// Runs work on the thread pool and hands the result to done in the owner's thread. done is skipped when the
// owner has been destroyed, so work must own everything it uses.
template <class Work, class Done> void run_async(Context& context, QObject* owner, Work work, Done done) {
    context.begin_job();
    QtConcurrent::run(std::move(work)).then(&context, [&context, owner = QPointer<QObject>(owner), done = std::move(done)](std::invoke_result_t<Work> result) mutable {
        context.end_job();
        if (owner) done(std::move(result));
    });
}

// Progress written by a worker and polled by the window: no queued event per file.
struct SharedProgress {
    std::mutex mutex;
    installer::Progress value{};
    std::atomic<bool> cancel = false;
    std::atomic<int> part = 0; // which of several editions
    void set(const installer::Progress& p) { const std::lock_guard lock(mutex); value = p; }
    installer::Progress get() { const std::lock_guard lock(mutex); return value; }
};
} // namespace airxonix::launcher
