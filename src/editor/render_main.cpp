// airxonix-render: draws a moment of the game with Enhanced, for the graphics page of the editor. A separate program,
// so that the editor needs no graphics driver and survives one that fails. One JSON object per line in, one per line out.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <nlohmann/json.hpp>
#include "app/settings.h"
#include "core/log.h"
#include "core/paths.h"
#include "editor/moment.h"
#include "presentation/draw_sites.h"
#include "presentation/scene.h"
#include "renderer/texture_cache.h"

using namespace axy;
using namespace airxonix;
using Json = nlohmann::json;
namespace {
constexpr const char* kUsage =
    "airxonix-render: draws pictures of the game with the graphics card, without a window.\n"
    "Reads one JSON object per line, answers each with one line, ends with its input.\n"
    "\n"
    "  id        repeated in the answer\n"
    "  frame     file written by airxonix-trace --frame; kept until another one is named\n"
    "  height    of the picture; the width follows from the frame\n"
    "  picture   file to write: width x height x 4 bytes, red first, top row first\n"
    "  preset    as graphics.preset in config.ini, normally enhanced-high\n"
    "  settings  object with further names and values as in config.ini; debug.view shows a part of the light\n";

const char* surface_name(render::Surface surface) {
    switch (surface) {
        using enum render::Surface;
    case Generic: return "generic";
    case Ground: return "open ground";
    case Block: return "filled ground";
    case Frame: return "frame";
    case Ball: return "ball";
    case Vehicle: return "vehicle";
    case Mine: return "mine";
    case Bonus: return "bonus";
    case Glow: return "glow";
    case Backdrop: return "background";
    case Water: return "water";
    case Label: return "label";
    case InterfaceMetal: return "interface, metal";
    case InterfaceStone: return "interface, stone";
    case Shadow: return "painted shadow";
    case Count: break;
    }
    return "other";
}

bool write_picture(const gfx::Image& image, const std::string& file) {
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(image.rgba.data()), std::streamsize(image.rgba.size() * 4));
    return bool(out.flush());
}
std::string text_of(const Json& j, const char* key) { const auto it = j.find(key); return it != j.end() && it->is_string() ? it->get<std::string>() : std::string(); }
int number_of(const Json& j, const char* key, int otherwise) { const auto it = j.find(key); return it != j.end() && it->is_number_integer() ? it->get<int>() : otherwise; }

class Studio {
public:
    Json answer(const Json& request);
private:
    bool read_moment(const std::string& file, std::string& error);
    bool draw(const Settings&, int width, int height, const std::string& file, Json& out, std::string& error);
    Json lights(int width, int height) const;
    Json surfaces() const;

    std::string file_;
    Moment moment_;
    std::unique_ptr<render::Renderer> renderer_;
    render::Backend backend_ = render::Backend::Auto;
    render::Scene scene_;
};

bool Studio::read_moment(const std::string& file, std::string& error) {
    auto m = load_moment(file, error);
    if (!m) return false;
    file_ = file;
    moment_ = std::move(*m);
    scene_ = {};
    return true;
}
bool Studio::draw(const Settings& settings, int width, int height, const std::string& file, Json& out, std::string& error) {
    if (!renderer_ || backend_ != settings.renderer) {
        renderer_.reset();
        renderer_ = render::open_offscreen(settings.graphics, error, settings.renderer);
        if (!renderer_) return false;
        backend_ = settings.renderer;
    }
    renderer_->set_options(settings.graphics);
    // The effects are derived from the steps as they come in. Seen again from the first one, they are as they were.
    for (const auto& step : moment_.history) build_scene(nullptr, step, 1, 0, settings, scene_);
    build_scene(moment_.previous, moment_.current, 1, double(moment_.current->tick) * moment_.current->step_ms / 1000, settings, scene_);
    gfx::Image image;
    if (!renderer_->capture(scene_, nullptr, width, height, image, error)) { renderer_.reset(); return false; }
    if (!write_picture(image, file)) { error = "cannot write " + file; return false; }
    const render::Stats& s = renderer_->stats();
    Json passes = Json::array();
    for (const render::PassTime& p : s.passes) passes.push_back({p.name, p.ms});
    out["device"] = {{"backend", s.backend}, {"name", s.device}, {"driver", s.driver}, {"ray_query", s.ray_query}, {"video_memory", s.video_memory}};
    out["gpu_ms"] = s.gpu_ms; out["draw_calls"] = s.draw_calls; out["triangles"] = s.triangles; out["scale"] = s.scale; out["passes"] = std::move(passes);
    out["lights"] = lights(width, height);
    out["surfaces"] = surfaces();
    return true;
}
// Where the lights are on the picture: middle and radius in pixels, null for those behind the camera.
Json Studio::lights(int width, int height) const {
    Json list = Json::array();
    const gfx::Frame& f = *moment_.current;
    const auto border = std::ranges::find(f.world_draws, DrawSite::Border, site_of);
    const gfx::Camera* camera = border != f.world_draws.end() ? &f.cameras[border->camera] : f.cameras.empty() ? nullptr : &f.cameras.back();
    const auto dot = [](gfx::Vec3 a, gfx::Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    for (const render::PointLight& l : scene_.lights) {
        Json j{{"position", {l.position.x, l.position.y, l.position.z}}, {"color", {l.color.x, l.color.y, l.color.z}}, {"radius", l.radius}, {"on_screen", nullptr}};
        if (camera) {
            const gfx::Vec3 d{l.position.x - camera->position.x, l.position.y - camera->position.y, l.position.z - camera->position.z};
            if (const float z = dot(d, camera->forward); z > camera->near_z)
                j["on_screen"] = {(dot(d, camera->right) / (z * camera->tan_x) + 1) * float(width) / 2, (dot(d, camera->down) / (z * camera->tan_y) + 1) * float(height) / 2, l.radius / (z * camera->tan_y) * float(height) / 2};
        }
        list.push_back(std::move(j));
    }
    return list;
}
// What the picture is made of: the game's own draws that are shown, and the meshes that take the place of others.
Json Studio::surfaces() const {
    struct Row { int draws = 0, built = 0; uint64_t triangles = 0; float polish = 0, glow = 0; };
    std::map<render::Surface, Row> rows;
    const auto add = [&](render::Surface surface, uint32_t indices, float polish, float glow, bool built) {
        Row& r = rows[surface];
        ++(built ? r.built : r.draws);
        r.triangles += indices / 3;
        r.polish = std::max(r.polish, polish); r.glow = std::max(r.glow, glow);
    };
    std::vector<bool> hidden(moment_.current->world_draws.size());
    for (const uint32_t i : scene_.hidden) if (i < hidden.size()) hidden[i] = true;
    for (size_t i = 0; i < std::min(scene_.surfaces.size(), hidden.size()); ++i)
        if (const render::SurfaceTag& t = scene_.surfaces[i]; !hidden[i]) add(t.surface, moment_.current->world_draws[i].index_count, t.polish, t.glow, false);
    for (const render::Scene::Mesh& m : scene_.meshes) add(m.surface, uint32_t(m.indices.size()), m.polish, m.glow, true);
    Json list = Json::array();
    for (const auto& [surface, r] : rows) list.push_back({{"name", surface_name(surface)}, {"draws", r.draws}, {"built", r.built}, {"triangles", r.triangles}, {"polish", r.polish}, {"glow", r.glow}});
    return list;
}

Json Studio::answer(const Json& request) {
    Json out{{"id", request.is_object() ? request.value("id", Json()) : Json()}, {"ok", false}};
    const auto refuse = [&](std::string why) { out["error"] = std::move(why); return out; };
    if (!request.is_object()) return refuse("a request must be a JSON object");
    std::string error;
    if (const std::string file = text_of(request, "frame"); !file.empty() && !read_moment(file, error)) return refuse(error);
    if (!moment_.current) return refuse("no frame was named");
    const int height = number_of(request, "height", moment_.current->height), width = int(std::lround(double(height) * moment_.current->width / std::max(moment_.current->height, 1)));
    if (width < 16 || height < 16 || width > 8192 || height > 4096) return refuse("the picture must be 16 to 4096 pixels high");
    out["width"] = width; out["height"] = height;
    out["tick"] = moment_.current->tick;
    out["state"] = moment_.current->game != nullptr;
    out["history"] = moment_.history.size();
    Settings settings;
    Preset preset = Preset::EnhancedHigh;
    if (const std::string name = text_of(request, "preset"); !name.empty() && !parse_preset(name, preset)) return refuse("there is no preset named " + name);
    settings.apply(preset);
    settings.graphics.dynamic_resolution = false;       // the same request gives the same picture
    if (const auto values = request.find("settings"); values != request.end() && values->is_object())
        for (const auto& [key, value] : values->items())
            if (!value.is_string() || !settings.set(key, value.get<std::string>())) return refuse("the setting " + key + " is not understood");
    const std::string picture = text_of(request, "picture");
    if (picture.empty()) return refuse("no file for the picture was named");
    if (!draw(settings, width, height, picture, out, error)) return refuse(error.empty() ? "the renderer failed" : error);
    out["ok"] = true;
    return out;
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1) { const bool help = !std::strcmp(argv[1], "--help"); std::fputs(kUsage, help ? stdout : stderr); return help ? 0 : 2; }
    log::set_level("error");
    // The game's own cache, so that nothing is enlarged twice.
    render::set_cache_config({Paths::from_environment("airxonix-native").cache, "airxonix", uint64_t(Settings{}.cache_limit_mb) << 20});
    Studio studio;
    std::string line;
    while (std::getline(std::cin, line)) {
        const std::string text = studio.answer(Json::parse(line, nullptr, false)).dump(-1, ' ', false, Json::error_handler_t::replace) + "\n";
        std::fwrite(text.data(), 1, text.size(), stdout);
        std::fflush(stdout);
    }
    return 0;
}
