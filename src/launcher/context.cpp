#include "launcher/context.h"
#include "launcher/media.h"

namespace airxonix::launcher {
InstallerApi native_installer(const axy::Paths& paths) {
    const auto i = std::make_shared<const installer::Installer>(game_description(), paths);
    InstallerApi a;
    a.inspect = [i](const auto& source, const auto& cancel) { return i->inspect(source, &cancel); };
    a.import_media = [i](const auto& source, const auto& root, const auto& progress, const auto& cancel, const auto& edition) { return i->import_media(source, root, progress, cancel, edition); };
    a.repair = [i](const auto& installation, const auto& source, const auto& progress, const auto& cancel) { return i->repair(installation, source, progress, cancel); };
    a.validate = [i](const auto& dir, bool full) { return i->validate(dir, full); };
    a.list = [i] { return i->list(); };
    a.detect_external = [i] { return i->detect_external(); };
    a.find_media = [i] { return i->find_media(); };
    a.optical_discs = [i] { return i->optical_discs(); };
    a.remove = [i](const auto& installation) { return i->remove(installation); };
    a.with_saves = [i](const auto& source, const auto& edition, const auto& use, const auto& cancel) { return i->with_saves(source, edition, use, cancel); };
    a.register_directory = [i](const auto& dir) { return i->register_directory(dir); };
    a.source_of = [i](const auto& installation) { return i->source_of(installation); };
    return a;
}

Context::Context(Services s, QObject* parent) : QObject(parent), services(std::move(s)), settings(services.paths.config_file()), profiles(services.paths.data) {
    Settings chosen = settings.get();
    state = resolve_startup(services, chosen);
    if (chosen.game_dir != settings.get().game_dir) settings.change([&](Settings& v) { v.game_dir = chosen.game_dir; });
}

QStringList Context::game_arguments(QStringList arguments) const {
    QStringList all;
    for (const auto& a : services.directory_arguments) all << QString::fromStdString(a);
    return all + arguments;
}

void Context::use_installation(const installer::Installation& installation) {
    settings.change([&](Settings& s) { s.game_dir = installation.game_dir; });
    settings.flush();
    state = {};
    state.installation = installation;
    set_validation(services.installer.validate(installation.game_dir, false));
}

void Context::choose_another_installation() {
    Settings chosen = settings.get();
    chosen.game_dir.clear();
    state = resolve_startup(services, chosen);
    settings.change([&](Settings& s) { s.game_dir = chosen.game_dir; });
    settings.flush();
    emit installation_changed();
}

void Context::set_validation(installer::Validation validation) {
    state.validation = std::move(validation);
    state.route = !state.installation ? Route::Import : can_play(state.condition()) ? Route::Play : Route::Repair;
    emit installation_changed();
}
} // namespace airxonix::launcher
