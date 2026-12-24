#include "launcher/media.h"
#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include "installer/archive.h"
#include "installer/child.h"

namespace fs = std::filesystem;
using namespace axy;
namespace airxonix {
namespace {
using Files = std::vector<installer::FileEntry>;

// Names, sizes and digests only. What every known edition of 1.37 contains: the starter and the sound.
const Files& common_files() {
    static const Files files{
        {"AirXonix.exe", 36864, "7c2ab0abeefd3e2d3426880a023b211e9e93724523068f2c178b6fc9804d0ddb"},
        {"music/00.mus", 264705, "095671cc24f7ab1d77baa81516a62a6cda2960a7c0ee8fd961488966a9a1d2bc"},
        {"music/01.mus", 298689, "8e46b88e04afa0c3f9337271d0001d0ca4d7e1cafebf297f4f2f14a44b49b900"},
        {"music/02.mus", 617403, "dd2879da5b34b3b67ff517985146b8ac4c14ab02f91e2f7d60812ffd8ca6116f"},
        {"music/03.mus", 916415, "2030e01aa3e4a6482eccccbe932fc46260e0fa4f6e035b8a2c15fdb7772c7104"},
        {"music/04.mus", 947777, "9a30bc7bf85d4268e529b776a7525ffd0b1cec5a2bebc82b5e28720f40d945c2"},
        {"music/05.mus", 973313, "fc18fff7750ed651a3c932165fa1b29b7345dbbdc394e55cf115009846cc5af9"},
        {"music/06.mus", 684867, "c443d2a0c127994316f00af88ed29f5bd84bbc1ef1696cbc30269d458429b0ec"},
        {"music/07.mus", 908139, "fbf3316a3cd3f19e08ff4bcc3d2c5b373275d2d3630a70cf0b94368369a6b017"},
        {"music/08.mus", 983937, "2ff0727c57ac7e429bd185e1699fe125e7099a5f23efe1a65bae248135014835"},
        {"music/09.mus", 529922, "3efd24240c51852fb4b02b083734210a1e350cf58ff5ffdf617ed8abb5912fc9"},
        {"music/29.mus", 893269, "67d1b699cf8a2ebc380eb608f322a397ac4c93ef9360dd3ed367e7d1fafc793c"},
    };
    return files;
}

installer::KnownRelease release(const char* id, const char* label, bool milka, Files own) {
    own.insert(own.end(), common_files().begin(), common_files().end());
    if (milka) own.push_back({"hlp.ico", 1078, "fa0d28a4711dd86547d6f0f60533159edea153690d95d68cafe774cabc25ca37"});
    return {id, label, std::move(own)};
}

std::vector<installer::KnownRelease> releases() {
    return {
        release("airxonix-1.37-greenstreet-en", "AirXonix 1.37, English (Greenstreet CD)", false, {
            {"eng.gif", 5691, "d93d4e2e0bf9dc97c24f385c30f0d2704f58947a8dc97f2edac7fb177bfc1be4"},
            {"license.txt", 2155, "6058586c9ad3a6a125ed419fd330785a830d8202763e534b6ab89dc97957f6a5"},
            {"program.exe", 1040384, "438afaad4bc584c0fee6d46fad9a98b69a288d37b2cf21e650f041dcb2735120"},
            {"readme.htm", 12352, "b3b857ca42dedb2714aaf8fb9e4802cfb8516e07ca566811ea47f1836b0d4268"},
            {"readme_DA.htm", 12645, "98481f11788e94344d00ad7cf48642699d258c295454a7b4176b48e1c9e4f7c3"},
            {"readme_FI.htm", 13844, "ea5c049ca402c008e8b119d7701181de1b4e8fc14259b45d2b2052cbac80dcb7"},
            {"readme_NO.htm", 12742, "1fb14c5568a7da002c90a9d0e1b7da4a11e14af16ebce37755f139dbd1e8e8e6"},
            {"readme_SW.htm", 15262, "641f2e9afc68b18343ceb852ad27e57ebb1cad3c5e3acccf0f409c391322bc26"},
        }),
        release("airxonix-1.37-milka-en", "AirXonix 1.37, English (Milka CD)", true, {
            {"eng.gif", 5691, "d93d4e2e0bf9dc97c24f385c30f0d2704f58947a8dc97f2edac7fb177bfc1be4"},
            {"program.exe", 892928, "444d8f32885c6f247a0da3624ff1086f342ebe2587c785f916afe4aa5fb6e318"},
            {"readme.htm", 12233, "4fff72705d10da34ca1398e1eb04c733c74753091909c0122791b610a317e3c4"},
        }),
        release("airxonix-1.37-milka-bs", "AirXonix 1.37, Bosnian (Milka CD)", true, {
            {"eng.gif", 5945, "9ad567a7010f0f487046706d358a284a67b8602e663a3adeeffdf5b8ff1e985e"},
            {"program.exe", 970752, "44a6250aff31c7f7bd513808707f4565aa5a701ef8f663142952820752f0cc80"},
            {"readme.htm", 12809, "186d70a708130d7b4b84ca82f5cf922df3b1171a43e32aa1a2c8cce3f34741ad"},
        }),
        release("airxonix-1.37-milka-hr", "AirXonix 1.37, Croatian (Milka CD)", true, {
            {"eng.gif", 5952, "d1094e1b932601782977a048906c929513d83e6f57cb4f2c2a1713185a365ed4"},
            {"program.exe", 970752, "3da19f7e5a38721f65bcec362f01034f7518fc6726bbf16304b33ce24c733907"},
            {"readme.htm", 12266, "f84f72860155fddd296e6d9ec946deec63c247b8d160ed93e64909ca73267dc1"},
        }),
        release("airxonix-1.37-milka-sr", "AirXonix 1.37, Serbian (Milka CD)", true, {
            {"eng.gif", 5887, "14335ca1624b915fca3da8b93f0475e0c89d1f21ef0d6767051000ddf848fea7"},
            {"program.exe", 970752, "14a9edb05b77a0f8e1493c5afec7a6dec909653fe1cf121be7a24649329a1786"},
            {"readme.htm", 12809, "186d70a708130d7b4b84ca82f5cf922df3b1171a43e32aa1a2c8cce3f34741ad"},
        }),
        release("airxonix-1.37-milka-sl", "AirXonix 1.37, Slovenian (Milka CD)", true, {
            {"eng.gif", 5654, "79b5f1e342082804418c4a7f98166f4d0ead97d45edc7e396c04ac2604d2b6a5"},
            {"program.exe", 970752, "c31a4e7b2b06c6b7dc0e97f1dfbb27671548d309bbb7ede62b53ca16003b51e6"},
            {"readme.htm", 12561, "23c8b92c32fdef04d4eab33794a3139251f009be395b7de7de12936107e0060e"},
        }),
    };
}
constexpr std::string_view kSoundBank = "music/29.mus";

// ---- the owner's registration, as a text beside the medium ---------------------------------------------------
constexpr size_t kNoteLimit = 4096;

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return out;
}
bool is_note_name(std::string_view name) {
    const auto n = lower(name);
    return n.contains("registration") && n.ends_with(".txt");
}
// The two lines that --register reads, or nothing when the text does not have exactly one name and one code.
std::string dialog_input(std::string_view text) {
    if (text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
    const auto trim = [](std::string_view s) {
        const auto start = s.find_first_not_of(" \t\r");
        return start == s.npos ? std::string_view{} : s.substr(start, s.find_last_not_of(" \t\r") - start + 1);
    };
    std::string_view name, code;
    while (!text.empty()) {
        const auto end = text.find('\n');
        const auto line = trim(text.substr(0, end));
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
        const auto colon = line.find(':');
        if (colon == line.npos) continue;
        const auto key = lower(trim(line.substr(0, colon)));
        auto* const target = key == "name" ? &name : key == "code" ? &code : nullptr;
        if (!target) continue;
        const auto value = trim(line.substr(colon + 1));
        if (!target->empty() || value.empty() || value.size() > 128 || std::ranges::any_of(value, [](unsigned char c) { return c < 32; })) return {};
        *target = value;
    }
    return name.empty() || code.empty() ? std::string() : std::format("{}\n{}\n", name, code);
}
// From the only usable note beside the medium (in it, for a directory), else inside the archive. Empty when there is none.
std::string read_note(const fs::path& source) {
    std::error_code ec;
    const bool directory = fs::is_directory(source, ec);
    std::string found;
    for (fs::directory_iterator it(directory ? source : fs::absolute(source, ec).parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code ignored;
        if (!is_note_name(it->path().filename().native()) || !it->is_regular_file(ignored) || it->file_size(ignored) > kNoteLimit) continue;
        std::ifstream in(it->path(), std::ios::binary);
        auto input = dialog_input(std::string{std::istreambuf_iterator<char>(in), {}});
        if (input.empty()) continue;
        if (!found.empty() && found != input) return {}; // whose is it?
        found = std::move(input);
    }
    if (!found.empty() || !fs::is_regular_file(source, ec)) return found;
    const auto text = installer::read_archive_text(source, is_note_name, kNoteLimit);
    return text ? dialog_input(*text) : std::string();
}
} // namespace

bool has_registration_note(const fs::path& source) { return !read_note(source).empty(); }

std::string submit_registration_note(const fs::path& program, const fs::path& source, const fs::path& game_dir, const Paths& paths) {
    const auto input = read_note(source);
    if (input.empty()) return "No text with one \"Name:\" and one \"Code:\" line was found beside the medium.";
    const auto child = installer::run_child(program, {"--register", "--game-dir", game_dir.string(), "--data-dir", paths.data.string(), "--config-dir", paths.config.string()}, {}, nullptr, -1, input);
    return child.started && child.exit_code == 0 ? std::string() : "The game did not accept the registration. The import is not affected.";
}

bool has_music(const fs::path& game_dir) { return resolve_nocase(game_dir, kSoundBank).has_value(); }

fs::path find_game_program() {
    std::error_code ec;
    const fs::path self = fs::read_symlink("/proc/self/exe", ec), here = self.parent_path();
    if (self.filename() == kAppName) return self;
    if (const fs::path build = here.parent_path() / "app" / kAppName; !fs::exists(here / kAppName, ec) && fs::exists(build, ec)) return build;
    return here / kAppName;
}

installer::GameDescription game_description(const fs::path&) {
    installer::GameDescription g;
    g.id = "airxonix";
    g.title = "AirXonix";
    g.app = kAppName;
    // Engine, pictures and levels are all inside this program; AirXonix.exe only starts it.
    g.executable = "program.exe";
    g.required = {"program.exe"};
    g.companions = {"AirXonix.exe", std::string(kSoundBank), "music/00.mus"};
    g.saves = {"gameinf.bin", "hscore.bin", "setup.bin", "initlog.txt"};
    g.releases = releases();
    g.siblings = {{"AxySnake", {"AxySnake.exe"}}};
    return g;
}
} // namespace airxonix
