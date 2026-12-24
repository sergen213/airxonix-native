// axy-frame-view: draws .frame files with the renderer, for looking at them and for measuring.
#include <png.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include "core/log.h"
#include "gfx/frame_io.h"
#include "renderer/backend.h"

using namespace axy;
namespace {
int usage() {
    std::fputs("usage: axy-frame-view [options] <frame> [<previous frame>]\n"
               "  --out FILE           .png or .ppm\n"
               "  --size WxH           default: the frame's size\n"
               "  --backend B          vulkan or opengl; default: the first that works\n"
               "  --set KEY=VALUE      renderer option, for example enhanced=1 shadows=ultra aa=taa render_scale=0.67\n"
               "  --alpha A            position between the previous frame (0) and this one (1)\n"
               "  --seconds S          presentation time\n"
               "  --tags FILE          surfaces: lines of '<surface> [caller=HEX] [texture=N] [uv=x0,y0,x1,y1] [camera=N] [polish=P] [glow=G] [interface]', first match counts\n"
               "  --spheres            gives every draw tagged 'ball' to the renderer as a sphere as well\n"
               "  --mirror h,x0,z0,x1,z1[,reach]   adds a horizontal mirror plane\n"
               "  --object-size S      usual diameter of a moving object\n"
               "  --list               prints the frame's world draws\n"
               "  --light x,y,z,r,g,b,radius   adds a point light\n"
               "  --reference          the software rasteriser instead of the renderer\n"
               "  --times              prints the GPU times of the picture as JSON\n"
               "  --loop N             the same over N more frames, as medians, with the CPU time of a frame\n", stderr);
    return 2;
}
bool number(std::string_view s, float& v) { return std::from_chars(s.data(), s.data() + s.size(), v).ec == std::errc(); }
template <class E> bool named(std::string_view s, std::initializer_list<std::pair<const char*, E>> names, E& out) {
    for (const auto& [n, v] : names) if (s == n) { out = v; return true; }
    return false;
}
bool set_option(render::Options& o, std::string_view key, std::string_view v) {
    using render::Level;
    const auto level = [&](Level& l) { return named<Level>(v, {{"off", Level::Off}, {"low", Level::Low}, {"medium", Level::Medium}, {"high", Level::High}, {"ultra", Level::Ultra}}, l); };
    const auto flag = [&](bool& b) { b = v == "1" || v == "true" || v == "on"; return true; };
    const std::map<std::string_view, std::function<bool()>> keys{
        {"enhanced", [&] { return flag(o.enhanced); }}, {"smooth", [&] { return flag(o.smooth); }}, {"textures", [&] { return level(o.textures); }}, {"geometry", [&] { return level(o.geometry); }},
        {"materials", [&] { return level(o.materials); }}, {"lighting", [&] { return level(o.lighting); }}, {"ambient", [&] { return number(v, o.ambient); }}, {"emissive", [&] { return number(v, o.emissive); }},
        {"max_lights", [&] { float f = 0; const bool ok = number(v, f); o.max_lights = int(f); return ok; }}, {"shadows", [&] { return level(o.shadows); }}, {"contact_shadows", [&] { return flag(o.contact_shadows); }},
        {"ambient_occlusion", [&] { return level(o.ambient_occlusion); }}, {"indirect", [&] { return level(o.indirect); }}, {"reflections", [&] { return level(o.reflections); }},
        {"particles", [&] { return level(o.particles); }}, {"reduced_effects", [&] { return flag(o.reduced_effects); }}, {"bloom", [&] { return number(v, o.bloom); }}, {"sharpening", [&] { return number(v, o.sharpening); }},
        {"saturation", [&] { return number(v, o.saturation); }}, {"contrast", [&] { return number(v, o.contrast); }}, {"exposure", [&] { return number(v, o.exposure); }}, {"render_scale", [&] { return number(v, o.render_scale); }},
        {"aa", [&] { using A = render::AntiAliasing; return named<A>(v, {{"off", A::Off}, {"msaa2", A::Msaa2}, {"msaa4", A::Msaa4}, {"msaa8", A::Msaa8}, {"fxaa", A::Fxaa}, {"smaa", A::Smaa}, {"taa", A::Taa}}, o.aa); }},
        {"upscaler", [&] { return named<render::Upscaler>(v, {{"bilinear", render::Upscaler::Bilinear}, {"fsr1", render::Upscaler::Fsr1}}, o.upscaler); }},
        {"rt_shadows", [&] { return flag(o.rt_shadows); }}, {"rt_reflections", [&] { return flag(o.rt_reflections); }}, {"rt_ambient_occlusion", [&] { return flag(o.rt_ambient_occlusion); }}, {"rt_indirect", [&] { return flag(o.rt_indirect); }},
        {"rt_quality", [&] { return level(o.rt_quality); }}, {"denoise", [&] { return flag(o.denoise); }},
        {"debug_view", [&] { using D = render::DebugView; return named<D>(v, {{"none", D::None}, {"albedo", D::Albedo}, {"normals", D::Normals}, {"wireframe", D::Wireframe}, {"ambient_occlusion", D::AmbientOcclusion}, {"sun_shadow", D::SunShadow},
                                                                               {"indirect", D::Indirect}, {"reflections", D::Reflections}, {"light_influence", D::LightInfluence}, {"depth", D::Depth}}, o.debug_view); }}};
    const auto it = keys.find(key);
    return it != keys.end() && it->second();
}
bool read_tags(const char* file, const gfx::Frame& f, std::vector<render::SurfaceTag>& out) {
    using render::Surface;
    struct Rule { Surface surface = Surface::Generic; bool interface = false; float polish = 0, glow = 0; long caller = -1, camera = -1, texture = -1; float uv[4]{}; bool has_uv = false; };
    std::vector<Rule> rules;
    std::ifstream in(file);
    if (!in) return false;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line.substr(0, line.find('#')));
        std::string w;
        if (!(words >> w)) continue;
        Rule r;
        if (!named<Surface>(w, {{"generic", Surface::Generic}, {"ground", Surface::Ground}, {"block", Surface::Block}, {"frame", Surface::Frame}, {"ball", Surface::Ball}, {"vehicle", Surface::Vehicle}, {"mine", Surface::Mine},
                                {"bonus", Surface::Bonus}, {"glow", Surface::Glow}, {"backdrop", Surface::Backdrop}, {"water", Surface::Water}, {"label", Surface::Label}, {"interface_metal", Surface::InterfaceMetal}, {"interface_stone", Surface::InterfaceStone}, {"shadow", Surface::Shadow}}, r.surface)) return false;
        while (words >> w) {
            if (w == "interface") r.interface = true;
            else if (w.starts_with("caller=")) r.caller = std::stol(w.substr(7), nullptr, 16);
            else if (w.starts_with("camera=")) r.camera = std::stol(w.substr(7));
            else if (w.starts_with("texture=")) r.texture = std::stol(w.substr(8));
            else if (w.starts_with("polish=")) r.polish = std::stof(w.substr(7));
            else if (w.starts_with("glow=")) r.glow = std::stof(w.substr(5));
            else if (w.starts_with("uv=")) r.has_uv = std::sscanf(w.c_str() + 3, "%f,%f,%f,%f", r.uv, r.uv + 1, r.uv + 2, r.uv + 3) == 4;
            else return false;
        }
        rules.push_back(r);
    }
    out.clear();
    for (const gfx::WorldDraw& d : f.world_draws) {
        float u = 0, v = 0;
        for (uint32_t i = 0; i < d.vertex_count; ++i) { u += f.world_vertices[d.first_vertex + i].u; v += f.world_vertices[d.first_vertex + i].v; }
        u /= float(std::max(d.vertex_count, 1u)); v /= float(std::max(d.vertex_count, 1u));
        const auto hit = std::ranges::find_if(rules, [&](const Rule& r) {
            return (r.caller < 0 || r.caller == long(d.caller)) && (r.camera < 0 || r.camera == long(d.camera)) && (r.texture < 0 || r.texture == long(d.state.texture)) && (!r.has_uv || (u >= r.uv[0] && v >= r.uv[1] && u <= r.uv[2] && v <= r.uv[3]));
        });
        out.push_back(hit == rules.end() ? render::SurfaceTag{} : render::SurfaceTag{hit->surface, hit->interface, hit->polish, hit->glow});
    }
    return true;
}
struct Box { gfx::Vec3 low, high; };
Box box_of(const gfx::Frame& f, const gfx::WorldDraw& d) {
    Box b{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
    for (uint32_t i = 0; i < d.vertex_count; ++i) {
        const gfx::Vec3 p = f.world_vertices[d.first_vertex + i].pos;
        b.low = {std::min(b.low.x, p.x + d.origin.x), std::min(b.low.y, p.y + d.origin.y), std::min(b.low.z, p.z + d.origin.z)};
        b.high = {std::max(b.high.x, p.x + d.origin.x), std::max(b.high.y, p.y + d.origin.y), std::max(b.high.z, p.z + d.origin.z)};
    }
    return b;
}
void list(const gfx::Frame& f) {
    for (size_t i = 0; i < f.world_draws.size(); ++i) {
        const gfx::WorldDraw& d = f.world_draws[i];
        const Box b = box_of(f, d);
        std::printf("%3zu camera %u caller %x kind %d texture %3d %s z %d/%d/%d %s vertices %4u triangles %4u rgb %.2f %.2f %.2f  x %.4f..%.4f y %.4f..%.4f z %.4f..%.4f\n", i, d.camera, d.caller, int(d.kind), d.state.texture,
                    d.state.blend ? ("blend " + std::to_string(d.state.src_blend) + ">" + std::to_string(d.state.dst_blend)).c_str() : "solid", d.state.z_enable, d.state.z_write, d.state.z_func, d.lit ? "lit  " : "unlit", d.vertex_count, d.index_count / 3, double(d.rgb.x), double(d.rgb.y), double(d.rgb.z),
                    double(b.low.x), double(b.high.x), double(b.low.y), double(b.high.y), double(b.low.z), double(b.high.z));
    }
}
bool write_image(const std::string& file, const gfx::Image& image) {
    if (file.ends_with(".png")) {
        png_image p{};
        p.version = PNG_IMAGE_VERSION;
        p.width = png_uint_32(image.width); p.height = png_uint_32(image.height); p.format = PNG_FORMAT_RGBA;
        std::vector<uint32_t> opaque(image.rgba);
        for (uint32_t& c : opaque) c |= 0xff000000u;
        return png_image_write_to_file(&p, file.c_str(), 0, opaque.data(), 0, nullptr) != 0;
    }
    std::ofstream out(file, std::ios::binary);
    out << "P6\n" << image.width << ' ' << image.height << "\n255\n";
    std::string row;
    for (uint32_t c : image.rgba) { row += char(c & 255); row += char(c >> 8 & 255); row += char(c >> 16 & 255); }
    out.write(row.data(), std::streamsize(row.size()));
    return bool(out.flush());
}
} // namespace

int main(int argc, char** argv) {
    render::Options options;
    render::Scene scene;
    std::string out;
    const char* tags = nullptr;
    std::vector<const char*> files;
    int width = 0, height = 0, loop = 0;
    render::Backend backend = render::Backend::Auto;
    bool reference = false, spheres = false, listed = false, timed = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        const auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--out") out = value();
        else if (a == "--size") { if (std::sscanf(value(), "%dx%d", &width, &height) != 2) return usage(); }
        else if (a == "--set") {
            const std::string_view kv = value();
            const size_t eq = kv.find('=');
            if (eq == kv.npos || !set_option(options, kv.substr(0, eq), kv.substr(eq + 1))) { std::fprintf(stderr, "unknown option: %s\n", argv[i]); return 2; }
        } else if (a == "--alpha") { if (!number(value(), scene.alpha)) return usage(); }
        else if (a == "--seconds") scene.seconds = scene.water_seconds = std::atof(value());
        else if (a == "--backend") {
            const std::string_view b = value();
            if (b != "vulkan" && b != "opengl") return usage();
            backend = b == "vulkan" ? render::Backend::Vulkan : render::Backend::OpenGL;
        } else if (a == "--tags") tags = value();
        else if (a == "--light") {
            render::PointLight l;
            if (std::sscanf(value(), "%f,%f,%f,%f,%f,%f,%f", &l.position.x, &l.position.y, &l.position.z, &l.color.x, &l.color.y, &l.color.z, &l.radius) != 7) return usage();
            scene.lights.push_back(l);
        } else if (a == "--mirror") {
            render::Scene::Mirror m;
            if (std::sscanf(value(), "%f,%f,%f,%f,%f,%f", &m.height, &m.low_x, &m.low_z, &m.high_x, &m.high_z, &m.reach) < 5) return usage();
            scene.mirrors.push_back(m);
        } else if (a == "--object-size") { if (!number(value(), scene.object_size)) return usage(); }
        else if (a == "--spheres") spheres = true;
        else if (a == "--list") listed = true;
        else if (a == "--times") timed = true;
        else if (a == "--reference") reference = true;
        else if (a == "--loop") loop = std::atoi(value());
        else if (a.starts_with("-")) return usage();
        else files.push_back(argv[i]);
    }
    if (files.empty() || files.size() > 2) return usage();
    std::string error;
    scene.current = gfx::load_frame(files[0], error);
    if (scene.current && files.size() > 1) scene.previous = gfx::load_frame(files[1], error);
    if (!scene.current || (files.size() > 1 && !scene.previous)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
    if (tags && !read_tags(tags, *scene.current, scene.surfaces)) { std::fprintf(stderr, "cannot use %s\n", tags); return 1; }
    if (spheres) for (size_t i = 0; i < scene.surfaces.size(); ++i) if (scene.surfaces[i].surface == render::Surface::Ball) {
        const Box b = box_of(*scene.current, scene.current->world_draws[i]);
        scene.spheres.push_back({{(b.low.x + b.high.x) / 2, (b.low.y + b.high.y) / 2, (b.low.z + b.high.z) / 2}, (b.high.x - b.low.x + b.high.y - b.low.y + b.high.z - b.low.z) / 6});
    }
    if (listed) { list(*scene.current); if (out.empty() && !loop) return 0; }
    if (!width) { width = scene.current->width; height = scene.current->height; }
    gfx::Image image;
    if (reference) image = gfx::rasterize(*scene.current, width, height);
    else {
        const auto renderer = render::open_offscreen(options, error, backend);
        if (!renderer) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
        if (!renderer->capture(scene, nullptr, width, height, image, error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
        if (loop > 0 || timed) {
            std::map<std::string, std::vector<float>> times;
            std::vector<float> gpu, cpu;
            for (int i = 0; i < loop; ++i) {
                scene.seconds += 1. / 120;
                if (scene.previous) scene.alpha = std::fmod(float(i) * 0.37f, 1.f);
                const auto start = std::chrono::steady_clock::now();
                if (!render::draw_offscreen(*renderer, scene, width, height, error)) { std::fprintf(stderr, "%s\n", error.c_str()); return 1; }
                cpu.push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count());
                if (i < 2) continue;                // times arrive two frames later
                const render::Stats& s = renderer->stats();
                gpu.push_back(s.gpu_ms);
                for (const auto& p : s.passes) times[p.name].push_back(p.ms);
            }
            const auto median = [](std::vector<float> v) { if (v.empty()) return 0.f; std::ranges::nth_element(v, v.begin() + long(v.size() / 2)); return v[v.size() / 2]; };
            const render::Stats& s = renderer->stats();
            if (gpu.empty()) { gpu.push_back(s.gpu_ms); for (const auto& p : s.passes) times[p.name].push_back(p.ms); }
            std::printf("{\"device\": \"%s\", \"driver\": \"%s\", \"width\": %d, \"height\": %d, \"draw_calls\": %u, \"triangles\": %u, \"video_memory\": %llu, \"gpu_ms\": %.3f, \"cpu_ms\": %.3f, \"passes\": {", s.device.c_str(), s.driver.c_str(), width, height,
                        s.draw_calls, s.triangles, static_cast<unsigned long long>(s.video_memory), double(median(gpu)), double(median(cpu)));
            const char* comma = "";
            for (const auto& p : s.passes) { std::printf("%s\"%s\": %.3f", comma, p.name.c_str(), double(median(times[p.name]))); comma = ", "; }
            std::printf("}}\n");
        }
        if (const uint32_t n = render::device_messages(*renderer)) std::fprintf(stderr, "validation messages: %u\n", n);
    }
    if (!out.empty() && !write_image(out, image)) { std::fprintf(stderr, "cannot write %s\n", out.c_str()); return 1; }
    return 0;
}
