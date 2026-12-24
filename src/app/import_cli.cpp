#include "app/import_cli.h"
#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <format>
#include <optional>
#include <print>
#include <unistd.h>
#include "app/settings.h"
#include "installer/installer.h"
#include "launcher/media.h"
#include "launcher/profiles.h"

namespace fs = std::filesystem;
using namespace axy;
using namespace axy::installer;
namespace airxonix {
namespace {
std::atomic<bool> g_cancel{false};
static_assert(std::atomic<bool>::is_always_lock_free, "set from a signal handler");

class CancelOnSignal {
public:
    CancelOnSignal() {
        g_cancel = false;
        struct sigaction a{};
        a.sa_handler = [](int) { g_cancel = true; };
        ::sigaction(SIGINT, &a, &old_int_);
        ::sigaction(SIGTERM, &a, &old_term_);
    }
    ~CancelOnSignal() {
        ::sigaction(SIGINT, &old_int_, nullptr);
        ::sigaction(SIGTERM, &old_term_, nullptr);
    }
private:
    struct sigaction old_int_{}, old_term_{};
};

// One line that rewrites itself on a terminal; a line every 10 % otherwise.
class ProgressPrinter {
public:
    void operator()(const Progress& p) {
        static constexpr const char* kNames[] = {"Reading the source", "Checking free space", "Unpacking", "Verifying", "Finishing", "Done"};
        const int percent = int(p.fraction * 100);
        if (p.stage == stage_ && percent / step_ == percent_ / step_) return;
        const bool new_stage = p.stage != stage_;
        stage_ = p.stage;
        percent_ = percent;
        if (tty_) std::print(stderr, "{}\r\x1b[K{:<20}{:3}%  {}", new_stage && open_ ? "\n" : "", kNames[int(p.stage)], percent, p.current_file);
        else if (p.stage != Stage::Done) std::println(stderr, "{} {}%", kNames[int(p.stage)], percent);
        std::fflush(stderr);
        open_ = true;
    }
    void finish() { if (tty_ && open_) std::println(stderr, ""); open_ = false; }
private:
    const bool tty_ = ::isatty(STDERR_FILENO) == 1;
    const int step_ = tty_ ? 1 : 10;
    std::optional<Stage> stage_;
    int percent_ = 0;
    bool open_ = false;
};

ImportExit exit_of(Error e) {
    switch (e) {
    case Error::None: return ImportExit::Ok;
    case Error::NotFound: case Error::EditionNotFound: return ImportExit::NotFound;
    case Error::NotMedia: case Error::Encrypted: case Error::InvalidData: return ImportExit::BadMedia;
    case Error::WrongGame: return ImportExit::WrongGame;
    case Error::NoSpace: return ImportExit::NoSpace;
    case Error::Cancelled: return ImportExit::Cancelled;
    case Error::SeveralEditions: return ImportExit::SeveralEditions;
    case Error::AlreadyImported: return ImportExit::AlreadyImported;
    case Error::ExtractFailed: case Error::Io: break;
    }
    return ImportExit::Failed;
}

int usage(std::string_view problem) {
    std::println(stderr, "{}\n"
        "Installation commands:\n"
        "  --import-media FILE|DIR   setup program, archive, disc image or installed copy\n"
        "  --import-installer FILE, --import-archive FILE, --import-iso FILE, --import-cue FILE, --import-dir DIR\n"
        "                            the same; the content decides, not the option\n"
        "      --edition ID          which one, when the medium has several, for example milka-en\n"
        "      --with-saves          also copies the saved games beside an installed copy into the active profile\n"
        "      --use-registration-note   hands the \"Name:\" and \"Code:\" lines of a registration text beside the medium to the\n"
        "                            game's own registration dialog\n"
        "  --list-installations\n"
        "  --validate-assets         quick check of the installation in use\n"
        "  --verify-installation     compares every file with its checksum\n"
        "  --repair-installation [FILE|DIR]   restores damaged files from the original media\n"
        "Options:\n"
        "  --game-dir DIR    where to import to, or which installation to check\n"
        "  --data-dir DIR    instead of $XDG_DATA_HOME/airxonix-native\n"
        "  --config-dir DIR  instead of $XDG_CONFIG_HOME/airxonix-native", problem);
    return int(ImportExit::Usage);
}

void print_installation(const Installation& i, std::string_view kind) {
    std::println("{}\n  version:   {}{}\n  directory: {}\n  kind:      {}{}\n  music:     {}", i.id, i.version.label, i.version.supported ? "" : " [not verified]", i.game_dir.string(), kind,
        i.imported_at.empty() ? "" : " on " + i.imported_at, has_music(i.game_dir) ? "yes" : "missing");
}

void copy_saves(const Installer& installer, const fs::path& source, const std::string& edition, const std::string& profile) {
    ProfileResult copied;
    const Result r = installer.with_saves(source, edition, [&](const fs::path& dir) { copied = Profiles(installer.paths().data).import_original(dir, profile); }, g_cancel);
    if (!r) return std::println(stderr, "Warning: the saved games were not copied: {}", r.message);
    for (const auto& name : copied.copied) std::println("Saved game file {} copied into profile {}", name, profile);
    for (const auto& name : copied.skipped) std::println(stderr, "Warning: {} is not usable and was not copied", name);
    if (!copied && copied.skipped.empty()) std::println(stderr, "Warning: the saved games were not copied: {}", copied.detail);
}

int finish(const Result& r) {
    if (!r) std::println(stderr, "Error: {}", r.message);
    else if (!r.message.empty()) std::println("{}", r.message);
    return int(exit_of(r.error));
}
} // namespace

std::optional<int> import_cli_main(const std::vector<std::string>& args) {
    enum class Command { None, Import, Validate, Verify, Repair, List } command = Command::None;
    Paths paths = Paths::from_environment(kAppName);
    std::string source, game_dir, edition, problem;
    bool with_saves = false, use_note = false;
    const auto choose = [&](Command c) {
        if (command != Command::None) problem = "Only one installation command can be given.";
        command = c;
    };
    for (size_t i = 0; i < args.size(); ++i) {
        const size_t eq = args[i].starts_with("--") ? args[i].find('=') : std::string::npos;
        const std::string name = args[i].substr(0, eq);
        const auto value = [&](std::string& out, bool required) {
            if (eq != std::string::npos) out = args[i].substr(eq + 1);
            else if (i + 1 < args.size() && !args[i + 1].starts_with("--")) out = args[++i];
            if (required && out.empty()) problem = name + " needs a value.";
        };
        const auto directory = [&](fs::path& out) {
            std::string text;
            value(text, true);
            if (!text.empty()) out = fs::absolute(text);
        };
        if (name == "--import-media" || name == "--import-iso" || name == "--import-cue" || name == "--import-archive" || name == "--import-installer" || name == "--import-dir") { choose(Command::Import); value(source, true); }
        else if (name == "--repair-installation") { choose(Command::Repair); value(source, false); }
        else if (name == "--validate-assets") choose(Command::Validate);
        else if (name == "--verify-installation") { choose(Command::Verify); value(game_dir, false); }
        else if (name == "--list-installations") choose(Command::List);
        else if (name == "--edition") value(edition, true);
        else if (name == "--with-saves") with_saves = true;
        else if (name == "--use-registration-note") use_note = true;
        else if (name == "--game-dir") value(game_dir, true);
        else if (name == "--data-dir") directory(paths.data);
        else if (name == "--config-dir") directory(paths.config);
        else if (problem.empty()) problem = "Unknown option: " + args[i];
    }
    if (command == Command::None) return std::nullopt;
    if (problem.empty() && command != Command::Import && (!edition.empty() || with_saves || use_note)) problem = "--edition, --with-saves and --use-registration-note belong to an import.";
    if (!problem.empty()) return usage(problem);

    const Installer installer(game_description(), paths);
    const CancelOnSignal signals;
    ProgressPrinter printer;
    const ProgressFn progress = [&](const Progress& p) { printer(p); };
    try {
        installer.remove_stale_staging();
        if (command == Command::Import) {
            const Result r = installer.import_media(source, game_dir, progress, g_cancel, edition);
            printer.finish();
            if (r.installation) print_installation(*r.installation, "imported");
            if (r) {
                Settings settings = Settings::load(paths.config_file());
                std::error_code ec;
                if (settings.game_dir.empty() || !fs::exists(settings.game_dir, ec)) {
                    settings.game_dir = r.installation->game_dir;
                    if (!settings.save(paths.config_file())) std::println(stderr, "Warning: {} could not be written.", paths.config_file().string());
                }
                if (!r.saves.empty() && with_saves) copy_saves(installer, source, edition, settings.profile);
                else if (!r.saves.empty()) std::println("This copy has saved games. They stay where they are; copy them in the launcher, or import with --with-saves.");
                if (use_note) {
                    const auto warning = submit_registration_note(find_game_program(), source, r.installation->game_dir, paths);
                    std::println("{}", warning.empty() ? "The game accepted the registration." : warning);
                }
            }
            return finish(r);
        }

        const auto installations = installer.list();
        if (command == Command::List) {
            for (const auto& i : installations) print_installation(i, i.managed ? "imported" : "used in place");
            size_t shown = installations.size();
            for (const auto& i : installer.detect_external())
                if (!std::ranges::contains(installations, i.game_dir, &Installation::game_dir)) { print_installation(i, "detected, not registered"); ++shown; }
            if (shown == 0) std::println("No installations. Import one with --import-media FILE");
            return int(ImportExit::Ok);
        }

        std::optional<Installation> target;
        std::error_code ec;
        if (game_dir.empty()) {
            const auto configured = Settings::load(paths.config_file()).game_dir;
            if (!configured.empty() && fs::is_directory(configured, ec)) target = installer.describe(configured);
            else if (!installations.empty()) target = installations.front();
        } else if (fs::is_directory(game_dir, ec)) target = installer.describe(game_dir);
        if (!target) {
            std::println(stderr, "Error: {}", game_dir.empty() ? "No installation found. Import one with --import-media FILE" : std::format("\"{}\" is not a directory.", game_dir));
            return int(ImportExit::NotFound);
        }

        if (command == Command::Repair) {
            if (source.empty() && target->managed) {
                source = installer.source_of(*target).string();
                if (source.empty() || !fs::exists(source, ec)) return usage("The media this game was imported from is gone; name it: --repair-installation FILE");
            }
            const Result r = installer.repair(*target, source, progress, g_cancel);
            printer.finish();
            return finish(r);
        }

        const Validation v = installer.validate(target->game_dir, command == Command::Verify, progress, &g_cancel);
        printer.finish();
        if (g_cancel) { std::println(stderr, "Cancelled."); return int(ImportExit::Cancelled); }
        std::println("{}\n{}", target->game_dir.string(), v.version.label);
        for (const auto& i : v.issues) std::println("  {}: {}{}", i.file, i.detail, i.required ? "" : " (the game starts without it)");
        std::println("{} file(s) checked, {} problem(s).", v.checked_files, v.issues.size());
        if (!has_music(target->game_dir)) std::println("The music and sounds are missing; the game will be silent.");
        if (!v.ok) return int(ImportExit::Invalid);
        if (command == Command::Verify && !v.version.supported) { std::println("This version of the game has not been verified with this program."); return int(ImportExit::Unsupported); }
        return int(ImportExit::Ok);
    } catch (const std::exception& e) {
        printer.finish();
        std::println(stderr, "Error: {}", e.what());
        return int(ImportExit::Failed);
    }
}
} // namespace airxonix
