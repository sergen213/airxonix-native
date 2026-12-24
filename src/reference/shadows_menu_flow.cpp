// Keys, clock and the player's files beside the original's. The menus themselves are whole loops: airxonix-lockstep.
#include <fstream>
#include <iterator>
#include <map>
#include "reference/shadows.h"
#include "win32/internal.h"

namespace airxonix::reference {
namespace {
// ---- files: the native side reads what is on the disk and only notes what it would write ----
std::optional<std::string> read_file(const std::string& name) {
    std::ifstream in(std::filesystem::path(axy::win32::g_options.overlay_dir) / name, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(in), {});
}
struct NotedFiles final : game::ProfileFiles {
    std::map<std::string, std::string> written;
    std::optional<std::string> read(const char* name) override { return read_file(name); }
    void write(const char* name, std::string_view contents) override { written[name] = contents; }
};
void add_file_function(Shadows& s, const char* name, uint32_t address, void (*native)(game::Game&)) {
    s.add_custom(name, address, [native](Call& c, const Shadows::Original& original) {
        const auto files = std::make_shared<NotedFiles>();
        const auto before = std::exchange(c.game.files, files);
        std::map<std::string, std::optional<std::string>> on_disk{{"gameinf.bin", {}}, {"hscore.bin", {}}};
        for (auto& [file, contents] : on_disk) contents = read_file(file);
        native(c.game);
        original();
        for (auto& [file, contents] : on_disk) {
            const auto noted = files->written.find(file);
            const auto now = read_file(file);
            if (noted != files->written.end() ? now != noted->second : now != contents) c.report(file, "differs", "");
        }
        c.game.files = before;
        c.check_state();
    });
}

// ---- keys ----
constexpr uint32_t kActivated = 0x1c, kKeyDown = 0x100, kKeyUp = 0x101, kCharacter = 0x102;
void window_message(game::Game& g, uint32_t message, uint32_t parameter) {
    switch (message) {
    case kKeyDown: g.keys.press(parameter); break;
    case kKeyUp: g.keys.release(parameter); break;
    case kCharacter: g.keys.type(parameter); break;
    case kActivated: if (parameter) g.keys.activate(); break;
    default: break;
    }
    g.keys.deliver();
}
} // namespace

void shadow_menu_flow(Shadows& s) {
    s.add("ResetKey", 0x4090b0, [](Call& c) { c.game.keys.reset(); });
    s.add("GetKey", 0x4090e0, [](Call& c) { return c.game.keys.next_key(); });
    s.add("GetChar", 0x409150, [](Call& c) { return c.game.keys.next_character(); });
    s.add_custom("WindowProc", 0x4095d0, [](Call& c, const Shadows::Original& original) {
        window_message(c.game, c.word(1), c.word(2));
        original();
        // Enter and the like come as a character in a message of its own, which follows at once.
        static constexpr std::string_view kFollows[]{"keys.characters_"};
        c.check_state(c.word(1) == kKeyDown ? std::span(kFollows) : std::span<const std::string_view>{});
    });

    s.add("GetMiddleDTM", 0x405bb0, [](Call& c) { return c.game.clock.mean_picture_ms(); });
    s.add("FrameClock", 0x405bf0, [](Call& c) { c.game.clock.end_picture(); });
    s.add("measure_menu_frame", 0x40e6f0, [](Call& c) { game::measure_menu_frame(c.game); });

    add_file_function(s, "read_game_options", 0x420f30, game::read_game_options);
    add_file_function(s, "write_game_options", 0x420f10, game::write_game_options);
    add_file_function(s, "read_high_score_file", 0x40e750, game::read_high_score_file);
    add_file_function(s, "write_high_score_file", 0x40e730, game::write_high_score_file);
}
} // namespace airxonix::reference
