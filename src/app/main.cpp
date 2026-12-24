// airxonix-native: the application. See options.cpp for the command line.
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <thread>
#include <unistd.h>
#include "app/diagnostics.h"
#include "app/display.h"
#include "app/headless.h"
#include "app/import_cli.h"
#include "app/options.h"
#include "app/session.h"
#include "core/log.h"
#include "guest/guest.h"
#include "proton/proton.h"
#include "launcher/media.h"
#include "launcher/profiles.h"
#include "version.h"

using namespace airxonix;
namespace fs = std::filesystem;
namespace {
fs::path beside_program(const char* name) {
    std::error_code ec;
    const fs::path self = fs::read_symlink("/proc/self/exe", ec).parent_path();
    for (const fs::path& p : {self / name, self / "../launcher" / name, self / "../editor" / name}) if (fs::exists(p, ec)) return p.lexically_normal();
    return {};
}
int run_program(const char* name, const std::vector<std::string>& args) {
    const fs::path program = beside_program(name);
    if (program.empty()) { std::cerr << name << " is not part of this build.\n"; return 1; }
    std::vector<std::string> all{program.string()};
    all.insert(all.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& a : all) argv.push_back(a.data());
    argv.push_back(nullptr);
    ::execv(program.c_str(), argv.data());
    std::perror(name);
    return 1;
}
std::vector<std::string> directory_args(const CommandLine& c) { return {"--config-dir", c.paths.config.string(), "--data-dir", c.paths.data.string()}; }

SessionOptions session_options(const CommandLine& c) {
    SessionOptions o;
    o.settings = c.settings;
    const std::string profile = c.settings.practice ? Profiles::practice_name(c.settings.profile) : c.settings.profile;
    o.save_dir = c.settings.save_dir.empty() ? Profiles(c.paths.data).directory(profile) : c.settings.practice ? c.settings.save_dir / "practice" : c.settings.save_dir;
    // What the program plays on its own must not end up in the player's high scores.
    o.scratch = !c.save_dir_given && (c.autopilot >= 0 || c.headless || c.action == CommandLine::Action::Benchmark || c.action == CommandLine::Action::BenchmarkSimulation);
    o.registry_file = c.paths.config / "registry.ini";
    if (!o.scratch) o.ghost_dir = c.paths.data / "ghosts" / profile;
    o.sound = !c.no_sound;
    o.custom_level = c.custom_level;
    o.stop_after = c.steps;
    if (c.autopilot >= 0) o.autopilot_mode = c.autopilot;
    if (c.record_requested || c.settings.record_replays) {
        o.record_to = c.record;
        if (o.record_to.empty()) {
            const std::time_t t = std::time(nullptr);
            std::tm tm{}; localtime_r(&t, &tm);
            char name[64]; std::strftime(name, sizeof name, "%Y%m%d-%H%M%S.axyreplay", &tm);
            o.record_to = c.paths.data / "replays" / name;
        }
    }
    return o;
}
// The registration counts for the person, not for one profile: every profile gets the setup.bin that holds it.
void share_registration(const Profiles& profiles, const fs::path& from) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(profiles.root(), ec))
        if (e.is_directory(ec) && !fs::equivalent(e.path(), from, ec)) fs::copy_file(from / "setup.bin", e.path() / "setup.bin", fs::copy_options::overwrite_existing, ec);
}
void adopt_registration(const Profiles& profiles, const fs::path& to) { // a new profile starts like the others
    std::error_code ec;
    if (fs::exists(to / "setup.bin", ec)) return;
    for (const auto& e : fs::directory_iterator(profiles.root(), ec)) if (fs::exists(e.path() / "setup.bin", ec)) {
        fs::create_directories(to, ec);
        fs::copy_file(e.path() / "setup.bin", to / "setup.bin", ec);
        return;
    }
}
// The guest's threads and memory cannot be unwound; everything of ours is flushed before this.
std::unique_ptr<Session> g_session;
[[noreturn]] void leave(int code) {
    if (g_session) g_session->discard_scratch();
    std::fflush(stdout); std::fflush(stderr);
    ::_exit(code);
}

int register_game(const CommandLine& c) {
    std::string name, code, error;
    std::getline(std::cin, name);
    std::getline(std::cin, code);
    if (name.empty() || code.empty()) { std::cerr << "Expected the name and the code on two lines of standard input.\n"; return 2; }
    axy::proton::request_registration(std::move(name), std::move(code));
    CommandLine quiet = c;
    quiet.no_sound = true;
    SessionOptions o = session_options(quiet);
    o.unlimited = true; o.record_to.clear(); o.custom_level.clear(); o.ghost_dir.clear();
    auto& session = g_session;
    session = std::make_unique<Session>(std::move(o));
    if (!session->start(error)) { std::cerr << error << '\n'; leave(1); }
    for (int i = 0; i < 1500 && !axy::guest::has_exited() && axy::proton::registration_result() == axy::proton::RegistrationResult::NotAsked; ++i) SDL_Delay(10);
    const bool accepted = axy::proton::registration_result() == axy::proton::RegistrationResult::Accepted;
    for (int i = 0; i < 300 && !axy::guest::has_exited(); ++i) SDL_Delay(10); // it stores the result while leaving its dialog
    session->stop();
    if (accepted && c.settings.save_dir.empty()) share_registration(Profiles(c.paths.data), session_options(quiet).save_dir);
    std::cout << (accepted ? "The game accepted the registration.\n" : "The game did not accept the registration.\n");
    leave(accepted ? 0 : 1);
}

int play(CommandLine& c) {
    std::string error;
    SessionOptions o = session_options(c);
    if (!c.replay.empty()) {
        Replay r;
        if (!Replay::load(c.replay, r, error)) { std::cerr << error << '\n'; return 1; }
        o.replay = std::move(r); o.fast_forward_to = c.seek; o.record_to.clear();
    }
    if (c.settings.save_dir.empty()) adopt_registration(Profiles(c.paths.data), o.save_dir);
    // Before any graphics driver can take addresses the game needs.
    if (!axy::guest::init_memory()) { std::cerr << "The memory below 4 GiB that the game needs is not available.\n"; return 1; }
    static Display display(c.settings, c.paths.config_file(), c.paths.data / "screenshots");
    const auto complain = [&](const std::string& what) {
        std::cerr << what << '\n';
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "AirXonix", what.c_str(), nullptr);
    };
    if (!display.open(false, error)) { complain("No picture: " + error); return 1; }
    o.aspect = display.aspect();
    auto& session = g_session;
    session = std::make_unique<Session>(std::move(o));
    display.attach(*session);
    // Starting shows message boxes through the display, so it must not block this thread.
    std::atomic<int> started{0};
    std::thread starter([&] { started = session->start(error) ? 1 : -1; });
    display.run([&] { return started >= 0 && !axy::guest::has_exited(); });
    if (started > 0) session->let_the_game_save();
    session->stop();
    for (int i = 0; i < 300 && started == 0; ++i) SDL_Delay(10);
    if (started != 0) starter.join(); else starter.detach();
    if (started < 0 && !error.empty()) complain(error);
    const bool crashed = axy::guest::crashed();
    std::string problem;
    if (!session->finish_recording(problem)) std::cerr << "The replay was not saved: " << problem << '\n';
    if (crashed) complain("The game stopped unexpectedly. Details are in " + c.paths.log_file().string());
    display.close();
    leave(started < 0 || crashed);
}
} // namespace

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + 1, argv + argc);
    if (const auto status = import_cli_main(args)) return *status;
    CommandLine c = parse_command_line(args);
    if (!c.error.empty()) { std::cerr << c.error << "\nTry --help.\n"; return 2; }
    using A = CommandLine::Action;
    if (c.action == A::Help) { std::fputs(kHelp, stdout); return 0; }
    if (c.action == A::Version) { std::printf("airxonix-native %s\n", AXY_VERSION); return 0; }
    if (c.action == A::Editor) { auto a = directory_args(c); a.insert(a.end(), c.editor_args.begin(), c.editor_args.end()); return run_program("airxonix-editor", a); }
    if (c.action == A::Launcher && std::ranges::find(args, std::string("--language")) != args.end()) { // kept, like a choice made in the launcher
        Settings s = Settings::load(c.paths.config_file());
        s.launcher_language = c.settings.launcher_language;
        if (!s.save(c.paths.config_file())) std::cerr << "The language could not be saved.\n";
    }
    if (c.action == A::Launcher) return run_program("airxonix-launcher", directory_args(c));
    if (c.action == A::ListProfiles) {
        for (const Profile& p : Profiles(c.paths.data).list()) std::printf("%s%s%s\n", p.name.c_str(), p.name == c.settings.profile ? "  (active)" : "", p.damaged() ? "  (damaged)" : "");
        return 0;
    }
    if (!axy::log::set_level(c.settings.log_level)) { std::cerr << "unknown log level " << c.settings.log_level << "\n"; return 2; }
    if (!Profiles::valid_name(c.settings.profile)) { std::cerr << "This is not a usable profile name: " << c.settings.profile << "\n"; return 2; }
    if (c.settings.game_dir.empty()) {
        const auto found = axy::installer::Installer(game_description(find_game_program()), c.paths).list();
        if (!found.empty()) c.settings.game_dir = found.front().game_dir;
    }
    if (c.action == A::RuntimeInfo) { std::fputs(runtime_info(c).c_str(), stdout); return 0; }
    if (c.action == A::Diagnostics) return write_diagnostics(c);
    if (c.action == A::SelfTest) return self_test(c, fs::read_symlink("/proc/self/exe"));
    if (args.empty() && !c.settings.skip_launcher && !beside_program("airxonix-launcher").empty()) return run_program("airxonix-launcher", {});
    if (c.settings.game_dir.empty()) {
        if (c.action == A::Play && !c.skip_launcher && !c.headless && !beside_program("airxonix-launcher").empty()) return run_program("airxonix-launcher", directory_args(c));
        std::cerr << "No AirXonix installation was found. Import your own copy first:\n  airxonix-native --import-media <installer, archive or directory>\n";
        return 3;
    }
    // Nobody listens to a run without a window.
    if (c.headless || c.action == A::BenchmarkSimulation || c.action == A::Register) ::setenv("SDL_AUDIO_DRIVER", "dummy", 0);
    if (c.action == A::Register) return register_game(c);
    if (c.action == A::BenchmarkSimulation || (c.headless && c.action == A::Play)) leave(run_headless(c, session_options(c), g_session));
    axy::log::open_file(c.paths.log_file());
    if (c.action == A::Benchmark) leave(run_benchmark(c, session_options(c), g_session));
    return play(c);
}
