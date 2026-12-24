// airxonix-resources: what is in an AirXonix installation and whether it fits together.
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <map>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>
#include "core/log.h"
#include "formats/catalog.h"

using namespace airxonix;
using namespace airxonix::formats;
using Json = nlohmann::ordered_json;
namespace {
constexpr const char* kUsage =
    "airxonix-resources <command> [options] <game directory>\n"
    "\n"
    "  inspect            list every resource with its place and details\n"
    "  validate           check that all files are present, complete and understood\n"
    "  statistics         counts and sizes per type, and how much of each file is explained\n"
    "  list-types         the kinds of resources and their formats (needs no directory)\n"
    "  verify-references  check that everything the game refers to exists\n"
    "\n"
    "  --json             machine-readable output\n"
    "  --type <type>      inspect: only this type, see list-types\n"
    "  --find <text>      inspect: only ids containing this text\n"
    "  --saves <dir>      where gameinf.bin, hscore.bin and setup.bin are\n"
    "\n"
    "Exit status: 0 no errors, 1 errors found, 2 wrong usage. The files are only read.\n";

const char* severity_name(Severity s) { return s == Severity::Error ? "error" : s == Severity::Warning ? "warning" : "info"; }
Json to_json(const Diagnostic& d) { return {{"severity", severity_name(d.severity)}, {"code", d.code}, {"item", d.item}, {"text", d.text}}; }
Json to_json(const Item& i) {
    Json j = {{"id", i.id}, {"type", type_name(i.type)}, {"name", i.name}, {"file", i.file}, {"offset", i.offset}, {"size", i.size}, {"present", i.present}};
    j["details"] = Json::object();
    for (const auto& [k, v] : i.details) j["details"][k] = v;
    j["uses"] = i.uses;
    j["used_by"] = i.used_by;
    return j;
}
void print(const Json& j) { std::cout << j.dump(2, ' ', false, Json::error_handler_t::replace) << '\n'; }
void print(const std::vector<Diagnostic>& list) {
    for (const auto& d : list) std::printf("%-8s %-18s %s\n", severity_name(d.severity), d.code.c_str(), d.text.c_str());
}
int count(const std::vector<Diagnostic>& list, Severity s) { return int(std::ranges::count(list, s, &Diagnostic::severity)); }
} // namespace

int main(int argc, char** argv) {
    axy::log::set_level("error");
    std::string_view command, type, text;
    std::string dir, saves;
    bool json = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        const auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        const char* v = "";
        if (a == "--help" || a == "-h") { std::fputs(kUsage, stdout); return 0; }
        if (a == "--json") json = true;
        else if (a == "--type") type = (v = value()) ? v : "";
        else if (a == "--find") text = (v = value()) ? v : "";
        else if (a == "--saves") saves = (v = value()) ? v : "";
        else if (a.starts_with("-")) v = nullptr;
        else if (command.empty()) command = a;
        else if (dir.empty()) dir = a;
        else v = nullptr;
        if (!v) { std::fprintf(stderr, "airxonix-resources: %s is not understood here\n\n%s", argv[i], kUsage); return 2; }
    }

    if (command == "list-types") {
        Json out = Json::array();
        for (int i = 0; i < kItemTypes; ++i) {
            const auto t = ItemType(i);
            if (json) out.push_back({{"type", type_name(t)}, {"title", type_title(t)}, {"format", type_note(t)}});
            else std::printf("%-10s %s\n", type_name(t).data(), type_note(t).data());
        }
        if (json) print(out);
        return 0;
    }
    const bool known = command == "inspect" || command == "validate" || command == "statistics" || command == "verify-references";
    if (!known || dir.empty()) { std::fputs(kUsage, stderr); return 2; }
    const Catalog c = Catalog::open(dir, saves);

    if (command == "inspect") {
        Json out = Json::array();
        for (const Item& i : c.items()) {
            if ((!type.empty() && type != type_name(i.type)) || (!text.empty() && i.id.find(text) == std::string::npos)) continue;
            if (json) { out.push_back(to_json(i)); continue; }
            std::printf("%s%s  %s @ %#zx, %zu bytes\n", i.id.c_str(), i.present ? "" : " (missing)", i.file.empty() ? "-" : i.file.c_str(), i.offset, i.size);
            for (const auto& [k, v] : i.details) std::printf("    %s: %s\n", k.c_str(), v.c_str());
            if (!i.used_by.empty()) {
                std::printf("    used by:");
                for (size_t k = 0; k < std::min<size_t>(i.used_by.size(), 6); ++k) std::printf(" %s", i.used_by[k].c_str());
                if (i.used_by.size() > 6) std::printf(" and %zu more", i.used_by.size() - 6);
                std::printf("\n");
            }
        }
        if (json) print({{"edition", c.edition()}, {"items", out}});
        return c.items().empty();
    }
    if (command == "statistics") {
        struct Sum { size_t count = 0, bytes = 0, missing = 0; };
        std::map<ItemType, Sum> sums;
        for (const Item& i : c.items()) { Sum& s = sums[i.type]; ++s.count; s.bytes += i.size; s.missing += !i.present; }
        if (json) {
            Json types = Json::object(), files = Json::array();
            for (const auto& [t, s] : sums) types[std::string(type_name(t))] = {{"count", s.count}, {"bytes", s.bytes}, {"missing", s.missing}};
            for (const auto& f : c.coverage()) files.push_back({{"file", f.file}, {"size", f.size}, {"explained", f.explained}, {"padding", f.padding}});
            print({{"edition", c.edition()}, {"types", types}, {"files", files}});
            return 0;
        }
        std::printf("%s\n\n%-10s %7s %12s %8s\n", c.edition().c_str(), "type", "count", "bytes", "missing");
        for (const auto& [t, s] : sums) std::printf("%-10s %7zu %12zu %8zu\n", type_name(t).data(), s.count, s.bytes, s.missing);
        std::printf("\n%-20s %10s %10s %8s\n", "file", "bytes", "explained", "padding");
        for (const auto& f : c.coverage()) std::printf("%-20s %10zu %10zu %8zu\n", f.file.c_str(), f.size, f.explained, f.padding);
        return 0;
    }

    std::vector<Diagnostic> list = c.diagnostics();
    size_t references = 0;
    for (const Item& i : c.items()) references += i.uses.size();
    const bool only_references = command == "verify-references";
    if (only_references) std::erase_if(list, [](const Diagnostic& d) { return d.code != "missing-reference" && d.code != "missing-file" && d.code != "unused" && d.code != "edition" && d.code != "missing-directory"; });
    const int errors = count(list, Severity::Error), warnings = count(list, Severity::Warning);
    if (json) {
        Json out = Json::array();
        for (const auto& d : list) out.push_back(to_json(d));
        Json j = {{"edition", c.edition()}, {"ok", errors == 0}, {"errors", errors}, {"warnings", warnings}, {"items", c.items().size()}, {"references", references}, {"findings", out}};
        print(j);
    } else {
        print(list);
        std::printf("%s: %zu items, %zu references, %d errors, %d warnings\n", c.edition().empty() ? "no game" : c.edition().c_str(), c.items().size(), references, errors, warnings);
    }
    return errors != 0;
}
