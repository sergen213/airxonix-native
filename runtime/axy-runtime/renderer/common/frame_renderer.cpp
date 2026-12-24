#include <SDL3/SDL.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include "common/dynamic_scale.h"
#include "common/geometry.h"
#include "common/loss_policy.h"
#include "common/prepare.h"
#include "common/scene_data.h"
#include "common/textures.h"
#include "core/log.h"
#include "renderer/backend.h"
#include "third_party/smaa/AreaTex.h"
#include "third_party/smaa/SearchTex.h"

namespace axy::render {
namespace {
using log::Cat;
constexpr Format kHdr = Format::Rgba16f, kDepth = Format::Depth32f, kLayer = Format::Rgba8, kNormal = Format::Rgb10A2, kMotion = Format::Rg16f;
constexpr uint8_t kCompute = kStorage | kSampled, kColor = kTarget | kSampled;
constexpr uint32_t kBloomLevels = 6;
constexpr uint8_t kAlways = 8, kEqual = 3, kNearer = 2, kNearerOrEqual = 4; // D3DCMP

float halton(uint32_t i, uint32_t base) { float f = 1, r = 0; for (; i; i /= base) { f /= float(base); r += f * float(i % base); } return r; }
struct TlPush { float width, height, near_z; int32_t reversed; uint32_t texture; int32_t filtering, keep_alpha; };
struct WorldPush { int32_t index /* of the cascade or the mirror */, reversed; };
struct ParticlePush { uint32_t camera, enhanced; int32_t mirror; };
struct Extent { uint32_t w, h; };

class FrameRenderer final : public Renderer {
public:
    FrameRenderer(MakeDevice make, const BackendRequest& r, const Options& o) : make_(make), request_(r), wanted_(o), options_(o) {}
    ~FrameRenderer() override { destroy(); }
    bool create(std::string& error);
    void set_options(const Options& o) override {
        if (o == wanted_) return;
        const bool same_picture = [&] { Options a = o, b = wanted_; b.low_latency = a.low_latency; return a == b; }();
        wanted_ = o;
        apply_options();
        if (same_picture) return;
        reset_ = drop_targets_ = cold_ = true;
        dynamic_.reset();
        tell_missing_rays();
    }
    void set_vsync(bool on) override { request_.vsync = on; if (gpu_) gpu_->set_vsync(on); }
    bool draw(const Scene&, const UiLayer*, std::string& error) override;
    bool capture(const Scene& s, const UiLayer* ui, int width, int height, gfx::Image& out, std::string& error) override { return capture(s, ui, width, height, out, error, false); }
    bool capture(const Scene&, const UiLayer*, int width, int height, gfx::Image&, std::string& error, bool hdr);
    bool draw_offscreen(const Scene&, int width, int height, std::string& error, gfx::Image* out);
    const Stats& stats() const override { return stats_; }
    Device& device() { return *gpu_; }

private:
    // A noisy screen-space result on its way through the denoiser.
    struct Signal { Image raw, blurred, history[2], age[2]; bool valid = false; };
    struct Targets {
        Image depth, normal, motion, distance[2], hdr, hdr_ms, depth_ms, sun, sun_blurred, last_scene, mirror_view[kMaxMirrors], mirror_height[kMaxMirrors], mirror_depth, mirrored, taa[2], bloom, bloom_up, shadow, shadow_blocks, shadow_range;
        Image display[2], upscaled[2], edges, weights, classic, layer, layer_ms, layer_depth;
        Signal ambient, mirror, traced_sun;
    };
    void tell_missing_rays() const {
        const Options& o = options_;
        if (gpu_ && !gpu_->info().can_trace && o.enhanced && (o.rt_shadows || o.rt_reflections || o.rt_ambient_occlusion || o.rt_indirect))
            log::warn(Cat::Renderer, "{} cannot trace rays; the chosen ray tracing options use the rasterised versions", stats_.device);
    }
    void read_times() { stats_.passes = gpu_->passes(); stats_.gpu_ms = gpu_->gpu_ms(); }
    void apply_options() {
        options_ = wanted_;
        if (losses_.classic_only()) options_.enhanced = false;
    }
    void destroy();
    bool recover(std::string& error);
    void warm_up(Format target);
    // Brightness of the display where the user leaves it open.
    void light_levels(float& white, float& peak) const;
    bool ensure(Image& i, const ImageInfo& w) { return gpu_->ensure(i, w); }
    bool fixed(Image&, const void* data, uint32_t width, uint32_t height, Format, uint32_t texel, uint32_t levels);
    template <class F> void each_target(F&&);
    bool render(const Scene&, const UiLayer*, Image& target, bool hdr_output);
    void fill_globals(const Scene&, const Prepared&, Extent scene, bool taa);
    bool upload_frame(const Scene&, const Prepared*, const UiLayer*);
    void add_lines(const Scene&, const Prepared*);
    float flash_limit(const Prepared&, double seconds);
    void set_depth_state(const gfx::State&, bool reversed);
    void draw_world(const PreparedDraw&, uint32_t index);
    void draw_tl(const gfx::Frame&, uint32_t index, PipelineKey, bool reversed, float near_z);
    void draw_classic_items(const Scene&, const Prepared*, std::span<const Item>, PipelineKey, bool reversed, bool interface_lighting);
    void clear_op(const gfx::ClearOp&, bool reversed, bool to_layer, Extent);
    bool enhanced_scene(const Scene&, const Prepared&, Extent);
    void fit_shadow_maps(const Prepared&, const FittedLight&);
    void choose_mirrors(const Scene&, const Prepared&);
    bool draw_mirror_views(const Prepared&, Extent);
    uint32_t shadow_side() const { return options_.shadows >= Level::Ultra ? 3072 : options_.shadows >= Level::High ? 2048 : options_.shadows >= Level::Medium ? 1536 : 1024; }
    bool rays_wanted() const { const Options& o = options_; return o.enhanced && gpu_->info().can_trace && (o.rt_shadows || o.rt_ambient_occlusion || o.rt_indirect || o.rt_reflections); }
    // Screen-space rays: for everything, or from High on for what no mirror plane covers.
    bool screen_reflections() const { return !options_.rt_reflections || !rays_wanted() ? options_.reflections >= Level::High || (options_.reflections == Level::Medium && !globals_.mirror_count) : false; }
    Image* denoise(const char* name, Signal&, int div, float longest, int passes, float clamp_width, float sharpness, bool masked);
    Image* post(Image* scene, Extent scene_size, Extent output, bool hdr_output);
    Image* anti_alias(Image* scene, Extent, int& next);
    bool shadows_on() const { return options_.shadows != Level::Off || (options_.rt_shadows && gpu_->info().can_trace); }
    bool drawn(const PreparedDraw& d) const { return !(d.surface == Surface::Shadow && !d.interface && shadows_on()); }
    Image& distance() { return t_.distance[parity_]; }
    Image& last_distance() { return t_.distance[parity_ ^ 1]; }

    MakeDevice make_;
    BackendRequest request_;
    Options wanted_, options_;                  // as asked for; in use (Classic after repeated losses)
    Stats stats_;
    std::unique_ptr<Device> gpu_;
    std::unique_ptr<Geometry> geometry_;
    std::unique_ptr<Textures> textures_;
    Preparer preparer_;
    Targets t_;
    Image offscreen_;                           // target of draw_offscreen()
    Image noise_, smaa_area_, smaa_search_, atlas_, black_;
    uint64_t atlas_version_ = 0;
    const void* atlas_source_ = nullptr;
    Globals globals_{};
    std::vector<DrawData> draw_data_;
    std::vector<gfx::TlVertex> lines_;
    std::vector<CameraData> cameras_;
    std::vector<Particle> particles_;
    std::vector<Item> tl_items_, top_items_;
    uint32_t line_first_ = 0;
    uint32_t parity_ = 0, frame_ = 0, samples_ = 1;
    float object_size_ = 0, calm_level_ = -1;
    float shadow_radius_ = 0;                   // half the width of the fitted shadow map
    double calm_seconds_ = 0;
    float half_pixel_[2]{};                     // Direct3D 7's pixel centres lie at whole coordinates; in clip space
    bool reset_ = true, drop_targets_ = false, have_last_ = false, tracing_ = false, copied_scene_ = false;
    bool cold_ = true;                          // the pipelines of the current options have not been made yet
    bool live_ = false;                         // the picture goes to the window: dynamic resolution may act
    Extent last_scene_size_{};
    LossPolicy losses_;
    DynamicScale dynamic_;
};

// ------------------------------------------------------------------------------------------------ life

bool FrameRenderer::create(std::string& error) {
    gpu_ = make_(request_, error);
    if (!gpu_) return false;
    geometry_ = std::make_unique<Geometry>(*gpu_);
    textures_ = std::make_unique<Textures>(*gpu_);
    if (!geometry_->init()) { error = "not enough video memory"; return false; }

    // Fixed pictures: tiling noise, SMAA's lookup tables, one black texel.
    constexpr int n = 256;
    std::vector<float> h(size_t(n * n), 0);
    const auto value = [](int x, int y, int period, uint32_t seed) {
        uint32_t k = uint32_t((x % period + period) % period) * 374761393u + uint32_t((y % period + period) % period) * 668265263u + seed * 2246822519u;
        k = (k ^ k >> 13) * 1274126177u;
        return float((k ^ k >> 16) & 0xffff) / 65535.f;
    };
    float amplitude = 1, total = 0;
    for (int period = 8; period <= 128; period *= 2, amplitude *= 0.62f) {
        total += amplitude;
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
            const float fx = float(x * period) / n, fy = float(y * period) / n;
            const int ix = int(fx), iy = int(fy);
            const auto ease = [](float t) { return t * t * (3 - 2 * t); };
            const float u = ease(fx - float(ix)), v = ease(fy - float(iy));
            const float a = std::lerp(value(ix, iy, period, uint32_t(period)), value(ix + 1, iy, period, uint32_t(period)), u), b = std::lerp(value(ix, iy + 1, period, uint32_t(period)), value(ix + 1, iy + 1, period, uint32_t(period)), u);
            h[size_t(y * n + x)] += std::lerp(a, b, v) * amplitude;
        }
    }
    std::vector<uint32_t> pixels(h.size());
    const auto at = [&](int x, int y) { return h[size_t((y & (n - 1)) * n + (x & (n - 1)))] / total; };
    const auto byte = [](float v) { return uint32_t(std::clamp(v, 0.f, 1.f) * 255 + 0.5f); };
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
        pixels[size_t(y * n + x)] = byte(0.5f + (at(x + 1, y) - at(x - 1, y)) * 4) | byte(0.5f + (at(x, y + 1) - at(x, y - 1)) * 4) << 8 | byte(at(x, y)) << 16 | byte(value(x, y, n, 99)) << 24;
    if (!gpu_->begin()) { error = "the graphics device does not answer"; return false; }
    const uint32_t zero = 0;
    if (!fixed(noise_, pixels.data(), n, n, Format::Rgba8, 4, 7) || !fixed(smaa_area_, areaTexBytes, AREATEX_WIDTH, AREATEX_HEIGHT, Format::Rg8, 2, 1) ||
        !fixed(smaa_search_, searchTexBytes, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, Format::R8, 1, 1) || !fixed(black_, &zero, 1, 1, Format::Rgba8, 4, 1) || !gpu_->submit()) {
        error = "the graphics device ran out of memory";
        return false;
    }
    const DeviceInfo& info = gpu_->info();
    stats_.backend = info.backend;
    stats_.device = info.name;
    stats_.driver = info.driver;
    stats_.ray_query = info.can_trace;
    stats_.discrete = info.discrete;
    reset_ = cold_ = true;
    have_last_ = false;
    log::info(Cat::Renderer, "{} on {} ({}){}{}", info.backend == "vulkan" ? "Vulkan" : "OpenGL", info.name, info.driver, info.can_trace ? ", " : "", info.tracing);
    tell_missing_rays();
    return true;
}

bool FrameRenderer::fixed(Image& i, const void* data, uint32_t w, uint32_t h, Format format, uint32_t texel, uint32_t levels) {
    if (!gpu_->ensure(i, {w, h, format, kSampled, levels})) return false;
    std::vector<uint8_t> level(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size_t(w) * h * texel);
    for (uint32_t l = 0;; ++l) {
        if (!gpu_->upload(i, l, level.data(), level.size())) return false;
        if (l + 1 == levels) return true;
        const uint32_t lw = w >> l, lh = h >> l;
        std::vector<uint8_t> next(size_t(lw / 2) * (lh / 2) * texel);
        for (uint32_t y = 0; y < lh / 2; ++y) for (uint32_t x = 0; x < lw / 2; ++x) for (uint32_t c = 0; c < texel; ++c) {
            const auto p = [&](uint32_t dx, uint32_t dy) { return uint32_t(level[(size_t(2 * y + dy) * lw + 2 * x + dx) * texel + c]); };
            next[(size_t(y) * (lw / 2) + x) * texel + c] = uint8_t((p(0, 0) + p(1, 0) + p(0, 1) + p(1, 1) + 2) / 4);
        }
        level = std::move(next);
    }
}

template <class F> void FrameRenderer::each_target(F&& f) {
    for (Image* i : {&t_.depth, &t_.normal, &t_.motion, &t_.distance[0], &t_.distance[1], &t_.hdr, &t_.hdr_ms, &t_.depth_ms, &t_.sun, &t_.sun_blurred, &t_.last_scene, &t_.mirror_view[0], &t_.mirror_view[1], &t_.mirror_view[2], &t_.mirror_height[0], &t_.mirror_height[1], &t_.mirror_height[2], &t_.mirror_depth, &t_.mirrored, &t_.taa[0], &t_.taa[1], &t_.bloom, &t_.bloom_up,
                     &t_.shadow, &t_.shadow_blocks, &t_.shadow_range, &t_.display[0], &t_.display[1], &t_.upscaled[0], &t_.upscaled[1], &t_.edges, &t_.weights, &t_.classic, &t_.layer, &t_.layer_ms, &t_.layer_depth}) f(*i);
    for (Signal* s : {&t_.ambient, &t_.mirror, &t_.traced_sun}) for (Image* i : {&s->raw, &s->blurred, &s->history[0], &s->history[1], &s->age[0], &s->age[1]}) f(*i);
}
void FrameRenderer::destroy() {
    if (!gpu_) return;
    gpu_->wait_idle();
    each_target([&](Image& i) { gpu_->release(i); });
    for (Image* i : {&offscreen_, &noise_, &smaa_area_, &smaa_search_, &atlas_, &black_}) gpu_->release(*i);
    textures_.reset(); geometry_.reset(); gpu_.reset();
    t_ = {};
    atlas_source_ = nullptr;
    preparer_.meshes().forget_uploads();
}
bool FrameRenderer::recover(std::string& error) {
    const AfterLoss next = losses_.lost(double(SDL_GetTicks()) / 1000);
    if (next == AfterLoss::GiveUp) { error = "the graphics device was lost repeatedly"; return false; }
    if (next == AfterLoss::Restart) log::warn(Cat::Renderer, "the graphics device was lost; starting it again");
    else log::warn(Cat::Renderer, "the graphics device was lost again; going on with the Classic picture");
    destroy();
    apply_options();
    if (!create(error)) return false;
    stats_.classic_only = losses_.classic_only();
    return true;
}
void FrameRenderer::light_levels(float& white, float& peak) const {
    white = options_.reference_white; peak = options_.peak_white;
    if (white > 0 && peak > 0) { white = std::max(white, 80.f); return; }
    const SDL_PropertiesID p = request_.window ? SDL_GetWindowProperties(request_.window) : 0;
    // SDL counts in units of 80 nits where the system tells the white level, and says 1 where it does not.
    const float level = p ? SDL_GetFloatProperty(p, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 1) : 1, headroom = p ? SDL_GetFloatProperty(p, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 1) : 1;
    if (white <= 0) white = level > 1 ? level * 80 : 203;
    white = std::max(white, 80.f);
    if (peak <= 0) peak = headroom > 1 ? white * headroom : 1000;
}

// Makes every pipeline the options can ask for before the first picture that uses them, so that the first glow or the first
// polished floor in the middle of a game does not stall.
void FrameRenderer::warm_up(Format target) {
    cold_ = false;
    const Options& o = options_;
    const bool post_aa = o.aa == AntiAliasing::Fxaa || o.aa == AntiAliasing::Smaa || o.aa == AntiAliasing::Taa;
    uint32_t samples = o.aa == AntiAliasing::Msaa8 ? 8 : o.aa == AntiAliasing::Msaa4 ? 4 : o.aa == AntiAliasing::Msaa2 ? 2 : 1;
    while (samples > 1 && !(gpu_->info().sample_counts & samples)) samples /= 2;
    std::vector<PipelineKey> keys;
    std::vector<Shader> compute;
    const auto add = [&](Shader vertex, Shader fragment, std::initializer_list<Format> colors, uint32_t count, uint8_t blend = 0, uint8_t alpha_keep = 0) {
        PipelineKey k{.vertex = vertex, .fragment = fragment};
        for (const Format f : colors) k.color[k.color_count++] = f;
        k.depth = kDepth; k.samples = uint8_t(count); k.blend = blend; k.src = 2; k.dst = blend ? 2 : 1; k.alpha_keep = alpha_keep;
        keys.push_back(k);
    };
    const auto flat = [&](Shader vertex, Shader fragment, Format color, bool over = false) {
        PipelineKey k{.vertex = vertex, .fragment = fragment};
        k.color_count = 1; k.color[0] = color;
        if (over) { k.blend = 1; k.src = 5; k.dst = 6; }
        keys.push_back(k);
    };
    flat(Shader::Fullscreen, Shader::PresentFragment, target);
    flat(Shader::SpriteVertex, Shader::SpriteFragment, target, true);
    if (o.aa == AntiAliasing::Smaa || (o.aa == AntiAliasing::Taa && !o.enhanced)) {
        flat(Shader::SmaaEdgeVertex, Shader::SmaaEdge, Format::Rg8);
        flat(Shader::SmaaWeightVertex, Shader::SmaaWeight, kLayer);
        flat(Shader::SmaaBlendVertex, Shader::SmaaBlend, target == Format::Window && gpu_->hdr() ? kHdr : kNormal);
    }
    const uint32_t layers[2] = {1, o.enhanced ? gpu_->info().sample_counts & 4 ? 4u : 1u : samples}; // the interface alone, with 3D objects
    for (int i = 0; i < (layers[0] == layers[1] ? 1 : 2); ++i) for (const uint8_t blend : {0, 1}) {
        add(Shader::TlVertex, Shader::TlFragment, {kLayer}, layers[i], blend, o.enhanced && blend ? 2 : 1);
        add(Shader::WorldClassic, Shader::ClassicFragment, {kLayer}, layers[i], blend, 1);
    }
    if (o.enhanced) {
        const uint8_t n = uint8_t(samples);
        add(Shader::WorldLit, Shader::InterfaceFragment, {kLayer}, layers[1], 0, 1);
        PipelineKey shadow{.vertex = Shader::WorldShadow, .fragment = Shader::Count};
        shadow.depth = kDepth; shadow.depth_bias = 1;
        if (o.shadows != Level::Off) { keys.push_back(shadow); compute.push_back(Shader::ShadowRange); }
        add(Shader::WorldPrepass, Shader::PrepassFragment, {kNormal, kMotion}, 1);
        if (n > 1) { add(Shader::WorldLit, Shader::Count, {}, n); compute.push_back(Shader::Resolve); }
        add(Shader::WorldLit, Shader::LitFragment, {kHdr}, n);
        for (const uint8_t blend : {0, 1}) add(Shader::TlVertex, Shader::TlSceneFragment, {kHdr}, n, blend);
        add(Shader::WorldLit, Shader::GlowFragment, {kHdr}, n, 1);
        for (const uint8_t blend : {0, 1}) add(Shader::ParticlesVertex, Shader::ParticleFragment, {kHdr}, n, blend);
        const bool rays = rays_wanted();
        const auto traced = [&](bool wanted, Shader query, Shader raygen) { if (rays && wanted) compute.push_back(gpu_->info().tracing == "ray query" ? query : raygen); };
        traced(o.rt_shadows, Shader::TraceSun, Shader::RaygenSun);
        traced(o.rt_ambient_occlusion || o.rt_indirect, Shader::TraceAmbient, Shader::RaygenAmbient);
        traced(o.rt_reflections, Shader::TraceReflect, Shader::RaygenReflect);
        if (rays) compute.push_back(Shader::Pose);
        if (o.reflections >= Level::Medium && !(rays && o.rt_reflections)) {
            const auto mirrored = {kHdr, Format::R16f};
            add(Shader::WorldMirror, Shader::MirrorFragment, mirrored, 1);
            add(Shader::WorldMirror, Shader::MirrorGlow, mirrored, 1, 1);
            add(Shader::ParticlesMirror, Shader::MirrorParticle, mirrored, 1, 1);
            compute.insert(compute.end(), {Shader::Mirror, Shader::Reflect});
        }
        compute.insert(compute.end(), {Shader::LinearDepth, Shader::Sun, Shader::Ambient, Shader::Temporal, Shader::Spatial, Shader::Downsample, Shader::Tonemap});
        if (o.bloom > 0) compute.push_back(Shader::Upsample);
        if (o.aa == AntiAliasing::Taa) compute.push_back(Shader::Taa);
    } else if (post_aa || o.render_scale != 1) for (const uint8_t blend : {0, 1}) add(Shader::WorldClassic, Shader::ClassicFragment, {kLayer}, 1, blend, 1);
    if (o.aa == AntiAliasing::Fxaa) compute.push_back(Shader::Fxaa);
    if (o.upscaler == Upscaler::Fsr1 && (o.render_scale < 1 || (o.enhanced && o.dynamic_resolution))) compute.insert(compute.end(), {Shader::Easu, Shader::Rcas});
    else if (o.sharpening > 0) compute.push_back(Shader::Rcas);
    gpu_->warm_up(keys, compute);
}

// ------------------------------------------------------------------------------------------------ data of one frame

void FrameRenderer::fill_globals(const Scene& scene, const Prepared& p, Extent size, bool taa) {
    const Options& o = options_;
    Globals& g = globals_;
    const gfx::Camera& c = p.cameras[p.scene_camera];
    const FittedLight& l = p.lights[p.scene_camera];
    g.size[0] = float(size.w); g.size[1] = float(size.h);
    g.inv_size[0] = 1 / g.size[0]; g.inv_size[1] = 1 / g.size[1];
    half_pixel_[0] = 1 / float(scene.current->width); half_pixel_[1] = 1 / float(scene.current->height); // see draw_tl
    g.jitter[0] = half_pixel_[0] + (taa ? (halton(frame_ % 16 + 1, 2) - 0.5f) * 2 * g.inv_size[0] : 0);
    g.jitter[1] = half_pixel_[1] + (taa ? (halton(frame_ % 16 + 1, 3) - 0.5f) * 2 * g.inv_size[1] : 0);
    g.view_projection = view_projection(c, g.jitter[0], g.jitter[1]);
    g.clean_view_projection = view_projection(c, half_pixel_[0], half_pixel_[1]);
    g.last_view_projection = view_projection(p.last_cameras.size() == p.cameras.size() ? p.last_cameras[p.scene_camera] : c, half_pixel_[0], half_pixel_[1]);
    g.right = c.right; g.tan_x = c.tan_x; g.down = c.down; g.tan_y = c.tan_y; g.forward = c.forward; g.near_z = c.near_z; g.position = c.position;
    g.seconds = float(std::fmod(scene.seconds, 3600.0));
    g.water_seconds = float(std::fmod(scene.water_seconds, 1000.0)); // every layer of waves has moved by whole tiles then
    g.frame = frame_;
    g.toward_sun = l.toward_light;
    g.sun_color = scene.sun_color * (o.lighting == Level::Off ? 1.0f : 1.3f * l.strength);
    g.ambient = o.ambient * (0.15f + 0.7f * l.ambient);
    g.sky = scene.sky * 1.15f;
    g.emissive = o.emissive * (o.reduced_effects ? 0.7f : 1.f);

    // What surrounds the objects, from the pictures around them.
    Vec3 horizon = scene.sky * 0.4f, ground = scene.ground_bounce;
    for (const PreparedDraw& d : p.draws) {
        if (d.interface || !d.backdrop) continue;
        const Vec3 color = textures_->average(d.state.texture) * d.rgb;
        if (d.surface == Surface::Ground) ground = color * 0.55f + scene.ground_bounce * 0.45f;
        else if (d.surface != Surface::Shadow) { horizon = color * 0.7f + scene.sky * 0.15f; }
    }
    g.horizon = horizon; g.bounce = ground;

    // The usual size of an object sets the scale of occlusion, shadows and grain; it changes in steps so nothing swims.
    const float typical = p.object_size > 0 ? p.object_size : object_size_ > 0 ? object_size_ : 0.01f;
    if (p.cut || scene.object_size > 0 || object_size_ <= 0 || typical > object_size_ * 1.6f || typical < object_size_ / 1.6f) object_size_ = typical;
    g.object_size = object_size_;

    const Level s = o.shadows;
    g.sun_size = s >= Level::Ultra ? 0.09f : 0.075f;
    g.shadow_taps = s >= Level::Ultra ? 32 : s >= Level::High ? 18 : 0;
    g.reflect_level = o.reflections == Level::Off ? 0.f : 1.f;
    g.relief = o.materials >= Level::Ultra ? 1.f : 0.8f;
    g.material_level = uint32_t(o.materials);
    g.exposure = o.exposure;
    g.texture_sampler = o.textures == Level::Off && !o.enhanced ? 0 : 2;
    g.mip_bias = std::min(std::log2(o.render_scale), 0.f) - (taa ? 0.5f : 0.f);
    g.multisampled = samples_ > 1;
    g.debug_view = uint32_t(o.debug_view);
    g.lowest = p.low.y - object_size_ * 0.5f;
    std::ranges::copy(kMaterials, g.materials);

    const bool traced = rays_wanted();
    g.sphere_count = o.enhanced ? uint32_t(std::min(scene.spheres.size(), kMaxSpheres)) : 0;
    std::copy_n(scene.spheres.begin(), g.sphere_count, g.spheres);
    g.sphere_shadows = s != Level::Off || (traced && o.rt_shadows);
    g.sphere_occlusion = o.ambient_occlusion != Level::Off || (traced && o.rt_ambient_occlusion);
    choose_mirrors(scene, p);

    g.light_count = 0;
    const uint32_t limit = o.lighting == Level::Off || !o.enhanced ? 0 : uint32_t(std::clamp(o.max_lights, 0, 32));
    const uint32_t by_level = o.lighting <= Level::Low ? 4 : o.lighting == Level::Medium ? 8 : 32;
    struct Rank { float value; uint32_t index; };
    std::array<Rank, 256> ranks;
    size_t lights = 0;
    for (uint32_t i = 0; i < scene.lights.size() && lights < ranks.size(); ++i) {
        const PointLight& x = scene.lights[i];
        const float far = length(x.position - c.position);
        if (x.radius <= 0 || dot(x.position - c.position, c.forward) < -x.radius) continue;
        ranks[lights++] = {(x.color.x + x.color.y + x.color.z) * x.radius / (far + x.radius), i};
    }
    std::sort(ranks.begin(), ranks.begin() + lights, [](const Rank& a, const Rank& b) { return a.value != b.value ? a.value > b.value : a.index < b.index; });
    for (size_t i = 0; i < lights && g.light_count < std::min(limit, by_level); ++i) {
        const PointLight& x = scene.lights[ranks[i].index];
        g.lights[g.light_count++] = {x.position, x.radius, x.color * o.emissive};
    }

    fit_shadow_maps(p, l);
}

// A compact scene gets one map that fits its casters. A wide one gets two cascades: around the objects next to the camera,
// and the rest. Centres move in whole texels, so edges stand still while the camera or an object moves.
void FrameRenderer::fit_shadow_maps(const Prepared& p, const FittedLight& l) {
    Globals& g = globals_;
    const gfx::Camera& c = p.cameras[p.scene_camera];
    const Vec3 z = l.toward_light, x = normalize(cross(std::fabs(z.y) > 0.9f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, z)), y = cross(z, x);
    float low = 1e9f, high = -1e9f;
    for (int i = 0; i < 8; ++i) { const float v = dot(Vec3{i & 1 ? p.high.x : p.low.x, i & 2 ? p.high.y : p.low.y, i & 4 ? p.high.z : p.low.z}, z); low = std::min(low, v); high = std::max(high, v); }
    const float step = object_size_ * 8;
    low = (std::floor(low / step) - 2) * step; high = (std::ceil(high / step) + 1) * step;

    float left = 1e9f, right = -1e9f, bottom = 1e9f, top = -1e9f;
    const auto extent = [](Vec3 half, Vec3 axis) { return std::fabs(half.x * axis.x) + std::fabs(half.y * axis.y) + std::fabs(half.z * axis.z); };
    for (const PreparedDraw& d : p.draws) {
        if (!casts(d)) continue;
        const Bounds b = bounds_of(d.now);
        const Vec3 centre = (b.low + b.high) * 0.5f, half = (b.high - b.low) * 0.5f;
        const float u = dot(centre, x), v = dot(centre, y), du = extent(half, x), dv = extent(half, y);
        left = std::min(left, u - du); right = std::max(right, u + du); bottom = std::min(bottom, v - dv); top = std::max(top, v + dv);
    }
    const float needed = std::max({right - left, top - bottom, object_size_ * 4}) * 0.515f; // and room for the filter
    const bool compact = needed < object_size_ * 40;
    // The size follows in steps: a constant texel size keeps the edges still.
    if (needed > shadow_radius_ || needed < shadow_radius_ * 0.75f) shadow_radius_ = needed * 1.05f;
    g.cascade_count = compact ? 1 : 2;
    const float side = float(shadow_side() * (compact ? 3 : 2) / 2); // one larger map costs as much as two
    const float radius[2] = {compact ? shadow_radius_ : object_size_ * 7, object_size_ * 26};
    const float share = 1 / float(g.cascade_count);
    for (uint32_t i = 0; i < g.cascade_count; ++i) {
        const float texel = 2 * radius[i] / side;
        const Vec3 ahead = c.position + normalize(Vec3{c.forward.x, 0, c.forward.z}, c.forward) * (radius[i] * 0.7f);
        const float cx = std::floor((compact ? left + right : 2 * dot(ahead, x)) * 0.5f / texel) * texel, cy = std::floor((compact ? bottom + top : 2 * dot(ahead, y)) * 0.5f / texel) * texel;
        Mat4 m;
        const auto row = [&](int r, Vec3 axis, float scale, float plus) { m.m[r] = axis.x * scale; m.m[4 + r] = axis.y * scale; m.m[8 + r] = axis.z * scale; m.m[12 + r] = plus; };
        const float across = 0.5f * share / radius[i];
        row(0, x, across, (0.5f + float(i)) * share - cx * across);
        row(1, y, 0.5f / radius[i], 0.5f - cy * 0.5f / radius[i]);
        row(2, z, 1 / (high - low), -low / (high - low));
        m.m[15] = 1;
        g.cascade[i] = m;
        g.cascade_info[i][0] = texel; g.cascade_info[i][1] = high - low;
    }
}

// A plane is worth its view only while something glossy lies on it and the camera is above it.
void FrameRenderer::choose_mirrors(const Scene& scene, const Prepared& p) {
    Globals& g = globals_;
    g.mirror_count = 0;
    g.mirrors_traced = rays_wanted() && options_.rt_reflections;
    if (!options_.enhanced || (options_.reflections < Level::Medium && !g.mirrors_traced) || options_.materials == Level::Off) return;
    const float near = object_size_ * 0.06f;
    for (size_t i = 0; i < std::min(scene.mirrors.size(), kMaxMirrors); ++i) {
        const Scene::Mirror& m = scene.mirrors[i];
        if (p.cameras[p.scene_camera].position.y <= m.height + near) continue;
        const bool used = std::ranges::any_of(p.draws, [&](const PreparedDraw& d) {
            if (!d.now.current || d.interface || d.state.blend || (!d.lit && d.surface != Surface::Water) || d.round || !mirrors(polished(kMaterials[size_t(d.surface)], d.polish))) return false;
            const Bounds b = bounds_of(d.now);
            return b.low.y < m.height + near && b.high.y > m.height - near && b.low.x < m.high_x && b.high.x > m.low_x && b.low.z < m.high_z && b.high.z > m.low_z;
        });
        if (!used) continue;
        const float area[4] = {m.low_x, m.low_z, m.high_x, m.high_z};
        std::ranges::copy(area, g.mirror_area[g.mirror_count]);
        const float level[4] = {m.height, m.reach > 0 ? m.reach : object_size_ * 4, 0, 0};
        std::ranges::copy(level, g.mirror_level[g.mirror_count++]);
    }
}

void FrameRenderer::add_lines(const Scene& scene, const Prepared* p) {
    lines_.clear();
    if (!p || p->cameras.empty()) return;
    const gfx::Frame& f = *scene.current;
    const gfx::Camera& c = p->cameras[p->scene_camera];
    const float half_w = float(f.width) / 2, half_h = float(f.height) / 2;
    for (const Scene::Line& l : scene.lines) {
        Vec3 a = l.a - c.position, b = l.b - c.position;
        float za = dot(a, c.forward), zb = dot(b, c.forward);
        if (za < c.near_z && zb < c.near_z) continue;
        if (za < c.near_z) { a = lerp(a, b, (c.near_z - za) / (zb - za)); za = c.near_z; }
        if (zb < c.near_z) { b = lerp(b, a, (c.near_z - zb) / (za - zb)); zb = c.near_z; }
        const float ax = half_w + dot(a, c.right) / (za * c.tan_x) * half_w, ay = half_h + dot(a, c.down) / (za * c.tan_y) * half_h;
        const float bx = half_w + dot(b, c.right) / (zb * c.tan_x) * half_w, by = half_h + dot(b, c.down) / (zb * c.tan_y) * half_h;
        const float len = std::max(std::hypot(bx - ax, by - ay), 1e-3f), nx = -(by - ay) / len * 0.6f, ny = (bx - ax) / len * 0.6f;
        const uint32_t color = 0xff000000u | (l.rgba & 0xff) << 16 | (l.rgba & 0xff00) | (l.rgba >> 16 & 0xff); // ABGR to D3DCOLOR
        const auto v = [&](float x, float y) { lines_.push_back({x, y, 0, 1, color, 0, 0, 0}); };
        v(ax + nx, ay + ny); v(bx + nx, by + ny); v(bx - nx, by - ny); v(ax + nx, ay + ny); v(bx - nx, by - ny); v(ax - nx, ay - ny);
    }
}

// Lightning and similar effects raise the colour of the whole scene at once. The brightness may rise only slowly.
float FrameRenderer::flash_limit(const Prepared& p, double seconds) {
    float now = 0;
    for (const PreparedDraw& d : p.draws) if (d.backdrop) now = std::max({now, d.rgb.x, d.rgb.y, d.rgb.z});
    const float step = float(std::clamp(seconds - calm_seconds_, 0., 0.1)) * 0.5f;
    calm_seconds_ = seconds;
    calm_level_ = calm_level_ < 0 || p.cut ? now : std::min(now, calm_level_ + step);
    return now > 1e-3f ? calm_level_ / now : 1.f;
}

bool FrameRenderer::upload_frame(const Scene& scene, const Prepared* p, const UiLayer* ui) {
    Device& gpu = *gpu_;
    const gfx::Frame& f = *scene.current;
    add_lines(scene, p);
    line_first_ = uint32_t(f.tl_vertices.size());
    draw_data_.clear();
    cameras_.clear(); particles_.clear();
    const float calm = p && options_.reduced_flashing && options_.enhanced ? flash_limit(*p, scene.seconds) : 1.f;
    if (p) {
        for (const PreparedDraw& d : p->draws) {
            DrawData x{};
            const auto first = [](const Mesh* m) { return m && m->first_vertex != kNowhere ? m->first_vertex : 0; };
            x.origin = d.now.origin; x.mix_now = d.now.mix; x.now = first(d.now.current); x.before = first(d.now.previous);
            x.last_origin = d.last.origin; x.mix_last = d.last.mix; x.last_now = first(d.last.current); x.last_before = first(d.last.previous);
            x.rgb = d.interface ? d.rgb : d.rgb * calm; x.texture = textures_->slot(d.state.texture); x.surface = uint32_t(d.surface); x.camera = d.camera;
            x.first_index = d.now.current && d.now.current->topology->first_index != kNowhere ? d.now.current->topology->first_index : 0;
            if (d.lit && d.surface != Surface::Glow && d.surface != Surface::Shadow) x.flags |= kLit;
            if (d.backdrop) x.flags |= kBackdrop;
            if (d.interface) x.flags |= kInterface;
            if (d.state.blend) x.flags |= kKeepAlpha;
            if (d.round) x.flags |= kRound;
            x.polish = std::clamp(d.polish, -1.f, 1.f); x.glow = d.glow;
            draw_data_.push_back(x);
        }
        for (size_t i = 0; i < p->cameras.size(); ++i) {
            const gfx::Camera& c = p->cameras[i];
            const bool main = i == p->scene_camera && options_.enhanced && p->has_scene;
            cameras_.push_back({main ? globals_.view_projection : view_projection(c, half_pixel_[0], half_pixel_[1]), c.position, 0, p->lights[i].toward_light, p->lights[i].strength, c.right, c.tan_x, c.down, c.tan_y, c.forward, p->lights[i].ambient});
        }
        particles_ = p->particles;
        for (Particle& x : particles_) x.texture = textures_->slot(uint8_t(x.texture));
    }
    textures_->bind();
    const std::span<const Sprite> sprites = ui ? std::span<const Sprite>(ui->sprites) : std::span<const Sprite>();
    if (!gpu.set_frame_data({std::as_bytes(std::span(&globals_, 1)), std::as_bytes(std::span(draw_data_)), std::as_bytes(std::span(cameras_)), std::as_bytes(std::span(particles_)), std::as_bytes(std::span(f.tl_vertices)),
                             std::as_bytes(std::span(lines_)), std::as_bytes(std::span(f.tl_indices)), std::as_bytes(sprites)})) return false;

    if (ui && ui->atlas && (atlas_version_ != ui->atlas_version || atlas_source_ != ui->atlas.get()) && ui->atlas->size() >= size_t(ui->atlas_width) * size_t(ui->atlas_height)) {
        const uint32_t w = uint32_t(ui->atlas_width), h = uint32_t(ui->atlas_height);
        if (gpu.ensure(atlas_, {w, h, kLayer, kSampled}) && gpu.upload(atlas_, 0, ui->atlas->data(), size_t(w) * h * 4)) {
            atlas_version_ = ui->atlas_version;
            atlas_source_ = ui->atlas.get();
        }
    }
    return true;
}

// ------------------------------------------------------------------------------------------------ drawing

void FrameRenderer::set_depth_state(const gfx::State& s, bool reversed) {
    gpu_->depth_state(s.z_enable, s.z_enable && s.z_write, s.z_func, reversed);
}
void FrameRenderer::draw_world(const PreparedDraw& d, uint32_t index) {
    const Topology& t = *d.now.current->topology;
    if (t.first_index == kNowhere || d.now.current->first_vertex == kNowhere) return;
    gpu_->picture(draw_data_[index].texture, globals_.texture_sampler);
    gpu_->draw_indexed(Indices::Meshes, uint32_t(t.indices.size()), t.first_index, 0, index);
    ++stats_.draw_calls;
    stats_.triangles += uint32_t(t.indices.size() / 3);
}
void FrameRenderer::draw_tl(const gfx::Frame& f, uint32_t index, PipelineKey k, bool reversed, float near_z) {
    const gfx::TlDraw& d = f.tl_draws[index];
    k.blend = d.state.blend; k.src = d.state.src_blend; k.dst = d.state.dst_blend;
    if (!k.blend) { k.src = 2; k.dst = 1; }
    const bool solid_glow = options_.enhanced && k.blend && k.src == 2 && k.dst == 2;
    if (solid_glow) k.alpha_keep = 2;
    if (!gpu_->bind(k)) return;
    gpu_->cull(false);
    set_depth_state(d.state, reversed);
    const TlPush push{float(f.width), float(f.height), near_z, reversed, textures_->slot(d.state.texture), d.state.linear ? 0 : 1, solid_glow ? 2 : k.blend};
    gpu_->push(Device::bytes(push));
    gpu_->picture(push.texture, push.filtering);
    gpu_->draw_indexed(Indices::Transformed, d.index_count, d.first_index, d.first_vertex, 0);
    ++stats_.draw_calls;
    stats_.triangles += d.index_count / 3;
}
void FrameRenderer::clear_op(const gfx::ClearOp& c, bool reversed, bool to_layer, Extent size) {
    const float color[4] = {float(c.color >> 16 & 255) / 255, float(c.color >> 8 & 255) / 255, float(c.color & 255) / 255, to_layer ? 0.f : 1.f};
    const float depth = reversed ? (c.z >= 1 ? 0.f : std::min(0.001f / std::max(c.z, 0.001f), 1.f)) : c.z;
    if (c.target || c.depth) gpu_->clear(c.target ? color : nullptr, c.depth ? &depth : nullptr, size.w, size.h);
}
// The original's order, depth and blending in display values. `interface_lighting` shades opaque lit 3D objects anew.
void FrameRenderer::draw_classic_items(const Scene& scene, const Prepared* p, std::span<const Item> items, PipelineKey base, bool reversed, bool interface_lighting) {
    const gfx::Frame& f = *scene.current;
    base.alpha_keep = 1;
    const float near_z = p && !p->cameras.empty() ? p->cameras[p->scene_camera].near_z : 0.001f;
    for (const Item& item : items) {
        if (item.type == Item::Clear) { clear_op(f.clears[item.index], reversed, true, {t_.layer_depth.width, t_.layer_depth.height}); continue; }
        if (item.type == Item::Tl) {
            PipelineKey k = base;
            k.vertex = Shader::TlVertex; k.fragment = Shader::TlFragment;
            draw_tl(f, item.index, k, reversed, near_z);
            continue;
        }
        const PreparedDraw& d = p->draws[item.index];
        PipelineKey k = base;
        k.blend = d.state.blend; k.src = d.state.blend ? d.state.src_blend : 2; k.dst = d.state.blend ? d.state.dst_blend : 1;
        if (d.particles) {
            k.vertex = Shader::ParticlesVertex; k.fragment = Shader::ParticleClassicFragment;
            if (!gpu_->bind(k)) continue;
            gpu_->cull(false);
            set_depth_state(d.state, reversed);
            gpu_->push(Device::bytes(ParticlePush{d.camera, 0, 0}));
            gpu_->picture(textures_->slot(d.state.texture), globals_.texture_sampler);
            gpu_->draw(6, d.particles, 0, d.first_particle);
            ++stats_.draw_calls; stats_.triangles += d.particles * 2;
            continue;
        }
        if (!d.now.current) continue;
        const bool shade = interface_lighting && !d.state.blend && d.lit && options_.materials != Level::Off;
        k.vertex = shade ? Shader::WorldLit : Shader::WorldClassic;
        k.fragment = shade ? Shader::InterfaceFragment : Shader::ClassicFragment;
        if (!gpu_->bind(k)) continue;
        gpu_->cull(true);
        set_depth_state(d.state, reversed);
        gpu_->push(Device::bytes(WorldPush{0, reversed}));
        draw_world(d, item.index);
    }
}

// ------------------------------------------------------------------------------------------------ Enhanced

Image* FrameRenderer::denoise(const char* name, Signal& s, int div, float longest, int passes, float clamp_width, float sharpness, bool masked) {
    Device& gpu = *gpu_;
    const uint32_t w = s.raw.width, h = s.raw.height;
    Image* from = &s.raw;
    if (longest > 0) {
        for (Image& i : s.history) if (!ensure(i, {w, h, s.raw.format, kCompute})) return &s.raw;
        for (Image& i : s.age) if (!ensure(i, {w, h, Format::R8, kCompute})) return &s.raw;
        Image &now = s.history[parity_], &past = s.history[parity_ ^ 1];
        const struct { int32_t div; float longest; int32_t valid; float clamp_width; int32_t masked; } push{div, longest, s.valid && have_last_, clamp_width, masked};
        gpu.compute(name, Shader::Temporal, {{&s.raw}, {push.valid ? &past : &black_}, {push.valid ? &s.age[parity_ ^ 1] : &black_}, {&distance()}, {push.valid ? &last_distance() : &black_}, {&t_.motion}, {&t_.normal}}, {{&now}, {&s.age[parity_]}}, w, h, Device::bytes(push));
        s.valid = true;
        from = &now;
    }
    if (!passes) return from;
    if (!ensure(s.blurred, {w, h, s.raw.format, kCompute})) return from;
    Image* to = &s.blurred;
    for (int i = 0; i < passes; ++i) {
        const struct { int32_t step, div, radius, by_age; float sharpness; int32_t masked; } push{1 << i, div, 2, longest > 0, sharpness, masked};
        gpu.compute(name, Shader::Spatial, {{from}, {&distance()}, {&t_.normal}, {longest > 0 ? &s.age[parity_] : &black_}}, {{to}}, w, h, Device::bytes(push));
        from = to;
        to = to == &s.blurred ? &s.raw : &s.blurred;
    }
    return from;
}

// The scene as each mirror plane sees it: what stands above the plane, turned over, with simple lighting.
bool FrameRenderer::draw_mirror_views(const Prepared& p, Extent size) {
    Device& gpu = *gpu_;
    constexpr uint32_t kLevels = 5;
    if (!ensure(t_.mirror_depth, {size.w, size.h, kDepth, kTarget})) return false;
    PipelineKey solid{.vertex = Shader::WorldMirror, .fragment = Shader::MirrorFragment};
    solid.color_count = 2; solid.color[0] = kHdr; solid.color[1] = Format::R16f; solid.depth = kDepth;
    PipelineKey glow = solid, dots = solid;
    glow.fragment = Shader::MirrorGlow; glow.blend = 1; glow.src = glow.dst = 2;
    dots.vertex = Shader::ParticlesMirror; dots.fragment = Shader::MirrorParticle; dots.blend = 1; dots.src = dots.dst = 2;
    for (int m = 0; m < int(globals_.mirror_count); ++m) {
        Image &view = t_.mirror_view[m], &heights = t_.mirror_height[m];
        if (!ensure(view, {size.w, size.h, kHdr, kColor | kCompute, kLevels, 1, true}) || !ensure(heights, {size.w, size.h, Format::R16f, kColor})) return false;
        gpu.begin_rendering({{&view, true}, {&heights, true}}, {&t_.mirror_depth, true, 0, true}, size.w, size.h);
        gpu.bind_images({});
        const float above = globals_.mirror_level[m][0] + object_size_ * 0.02f;
        const auto seen = [&](const PreparedDraw& d) { return d.now.current && !d.interface && !d.backdrop && bounds_of(d.now).high.y > above; };
        const WorldPush push{m, 1};
        // A plane below the ground sees the board from underneath, where its meshes are open.
        const bool underneath = std::ranges::any_of(p.draws, [&](const PreparedDraw& d) { return d.surface == Surface::Ground && d.now.current && !d.interface && bounds_of(d.now).high.y > above; });
        if (gpu.bind(solid)) {
            gpu.cull(!underneath);
            gpu.depth_state(true, true, kNearerOrEqual, true);
            gpu.push(Device::bytes(push));
            for (uint32_t i = 0; i < p.draws.size(); ++i) {
                const PreparedDraw& d = p.draws[i];
                if (!d.state.blend && (seen(d) || (underneath && d.surface == Surface::Ground && d.now.current && !d.interface)) && drawn(d)) draw_world(d, i);
            }
        }
        for (uint32_t i = 0; i < p.draws.size(); ++i) {
            const PreparedDraw& d = p.draws[i];
            if (!d.state.blend || d.state.src_blend != 2 || d.state.dst_blend != 2 || d.interface || !(d.particles || seen(d)) || !gpu.bind(d.particles ? dots : glow)) continue;
            gpu.cull(!d.particles);
            gpu.depth_state(true, false, kNearerOrEqual, true);
            if (d.particles) {
                gpu.push(Device::bytes(ParticlePush{d.camera, 1, m}));
                gpu.picture(textures_->slot(d.state.texture), globals_.texture_sampler);
                gpu.draw(6, d.particles, 0, d.first_particle);
                ++stats_.draw_calls; stats_.triangles += d.particles * 2;
            } else {
                gpu.push(Device::bytes(push));
                draw_world(d, i);
            }
        }
        gpu.end_rendering();
        for (int level = 1; level < int(kLevels); ++level) {
            const struct { float threshold; int32_t simple; } half{0, 1};
            gpu.compute(nullptr, Shader::Downsample, {{&view, level - 1}}, {{&view, level}}, std::max(size.w >> level, 1u), std::max(size.h >> level, 1u), Device::bytes(half));
        }
    }
    gpu.timestamp("mirror views");
    return true;
}

bool FrameRenderer::enhanced_scene(const Scene& scene, const Prepared& p, Extent size) {
    Device& gpu = *gpu_;
    const Options& o = options_;
    const uint32_t w = size.w, h = size.h, hw = (w + 1) / 2, hh = (h + 1) / 2;
    const bool trace = tracing_, rt_sun = trace && o.rt_shadows, rt_ao = trace && o.rt_ambient_occlusion, rt_gi = trace && o.rt_indirect, rt_mirror = trace && o.rt_reflections;
    const bool shadow_maps = o.shadows != Level::Off && !rt_sun, has_sun = globals_.has_sun, has_ambient = globals_.has_ambient, has_mirror = globals_.has_reflection;
    const bool raster_bounce = o.indirect >= Level::Medium && !rt_gi, raster_ao = o.ambient_occlusion != Level::Off && !rt_ao, last = have_last_ && !reset_;
    const uint32_t seed = frame_ % 64;

    bool ok = ensure(t_.depth, {w, h, kDepth, kColor}) && ensure(t_.normal, {w, h, kNormal, kColor}) && ensure(t_.motion, {w, h, kMotion, kColor}) &&
              ensure(t_.hdr, {w, h, kHdr, kColor | kCompute});
    for (Image& i : t_.distance) ok = ok && ensure(i, {w, h, Format::R32f, kCompute, 5, 1, true});
    if (samples_ > 1) ok = ok && ensure(t_.hdr_ms, {w, h, kHdr, kColor, 1, samples_}) && ensure(t_.depth_ms, {w, h, kDepth, kTarget, 1, samples_});
    if (!ok) return false;

    const auto solid = [&](const PreparedDraw& d) { return d.now.current && !d.interface && !d.state.blend && drawn(d); };

    // All solid objects in the original's order with its depth functions.
    const auto solid_objects = [&](const PipelineKey& key) {
        if (!gpu.bind(key)) return;
        gpu.cull(true);
        gpu.push(Device::bytes(WorldPush{0, 1}));
        for (const Item& item : p.order) {
            if (item.type != Item::World || !solid(p.draws[item.index])) continue;
            const PreparedDraw& d = p.draws[item.index];
            set_depth_state(d.state, true);
            draw_world(d, item.index);
        }
    };

    // Shadow maps
    if (shadow_maps) {
        const uint32_t cascades = globals_.cascade_count, side = shadow_side() * (cascades > 1 ? 2 : 3) / 2, across = side * cascades;
        if (!ensure(t_.shadow, {across, side, kDepth, kColor})) return false;
        gpu.begin_rendering({}, {&t_.shadow, true, 0, false}, across, side);
        PipelineKey k{.vertex = Shader::WorldShadow, .fragment = Shader::Count};
        k.depth = kDepth; k.depth_bias = 1; k.src = 2; k.dst = 1;
        gpu.bind_images({});
        if (gpu.bind(k)) {
            gpu.cull(false);
            gpu.depth_state(true, true, kNearer, true);
            gpu.depth_bias(-1.6f);
            for (int c = 0; c < int(cascades); ++c) {
                gpu.viewport(float(side) * float(c), 0, float(side), float(side));
                gpu.push(Device::bytes(WorldPush{c, 1}));
                for (uint32_t i = 0; i < p.draws.size(); ++i) {
                    const PreparedDraw& d = p.draws[i];
                    if (casts(d)) draw_world(d, i);
                }
            }
        }
        gpu.end_rendering();
        constexpr uint32_t kBlock = 16;
        for (Image* i : {&t_.shadow_blocks, &t_.shadow_range}) if (!ensure(*i, {across / kBlock, side / kBlock, Format::Rg32f, kCompute})) return false;
        gpu.compute("shadow maps", Shader::ShadowRange, {{&t_.shadow}}, {{&t_.shadow_blocks}}, across / kBlock, side / kBlock, Device::bytes(int32_t(0)));
        gpu.compute("shadow maps", Shader::ShadowRange, {{&t_.shadow_blocks}}, {{&t_.shadow_range}}, across / kBlock, side / kBlock, Device::bytes(int32_t(48 / kBlock + 1)));
    }

    // Front surfaces: depth, normal, motion
    {
        gpu.begin_rendering({{&t_.normal, true, {0.5f, 0.5f, 1, 0}}, {&t_.motion, true}}, {&t_.depth, true, 0}, w, h);
        gpu.bind_images({});
        PipelineKey k{.vertex = Shader::WorldPrepass, .fragment = Shader::PrepassFragment};
        k.color_count = 2; k.color[0] = kNormal; k.color[1] = kMotion; k.depth = kDepth; k.src = 2; k.dst = 1;
        solid_objects(k);
        gpu.end_rendering();
        for (int level = 0; level < 5; ++level) {
            const struct { int32_t first; } push{level == 0};
            gpu.compute(nullptr, Shader::LinearDepth, {level ? Source{&distance(), level - 1} : Source{&t_.depth}}, {{&distance(), level}}, (w >> level) + 1, (h >> level) + 1, Device::bytes(push));
        }
        gpu.timestamp("depth and normals");
    }

    // Ray-traced signals start from the same surfaces as the raster ones and replace them one by one.
    const int fine = o.rt_quality >= Level::High ? 1 : 2, coarse = o.rt_quality >= Level::Ultra ? 1 : 2, rays = o.rt_quality >= Level::Ultra ? 2 : 1;
    struct TracePush { int32_t samples, div, occlusion, bounce; float radius, reach; uint32_t seed; int32_t shadowed_hits; };
    const float ao_radius = object_size_ * 1.1f;
    const float longest = o.denoise ? 24.f : 0.f;
    Image* traced_sun = &black_;
    if (rt_sun) {
        const uint32_t tw = (w + uint32_t(fine) - 1) / uint32_t(fine), th = (h + uint32_t(fine) - 1) / uint32_t(fine);
        if (!ensure(t_.traced_sun.raw, {tw, th, Format::R16f, kCompute})) return false;
        gpu.trace("ray-traced shadows", Shader::TraceSun, Shader::RaygenSun, {{&distance()}, {&t_.normal}}, {{&t_.traced_sun.raw}}, tw, th, Device::bytes(TracePush{rays, fine, 0, 0, 0, object_size_ * 60, seed, 0}));
        traced_sun = o.denoise ? denoise("denoising", t_.traced_sun, fine, 16, 2, 1.2f, 1.f, false) : &t_.traced_sun.raw;
    }
    Image* sun = &t_.sun;
    if (has_sun) {
        for (Image* i : {&t_.sun, &t_.sun_blurred}) if (!ensure(*i, {w, h, Format::Rg8, kCompute})) return false;
        const struct { int32_t taps, contact_steps, mode; float contact_length; uint32_t seed; } push{globals_.shadow_taps, o.contact_shadows ? (o.shadows >= Level::High ? 12 : 8) : 0, rt_sun ? 2 : shadow_maps ? 1 : 0, object_size_ * 0.45f, 0};
        gpu.compute("sun visibility", Shader::Sun, {{&distance()}, {&t_.normal}, {shadow_maps ? &t_.shadow : &black_, -1, Sampling::Compare}, {traced_sun}, {shadow_maps ? &t_.shadow_range : &black_}}, {{&t_.sun}}, w, h, Device::bytes(push));
        if (globals_.shadow_taps || o.contact_shadows) {
            const struct { int32_t step, div, radius, by_age; float sharpness; int32_t masked; } blur{1, 1, 1, 0, 0, 0};
            gpu.compute("sun visibility", Shader::Spatial, {{&t_.sun}, {&distance()}, {&t_.normal}, {&black_}}, {{&t_.sun_blurred}}, w, h, Device::bytes(blur));
            sun = &t_.sun_blurred;
        }
    }

    Image* ambient = &black_;
    if (has_ambient) {
        const Level q = std::max(o.ambient_occlusion, raster_bounce ? Level::Low : Level::Off);
        const int div = rt_ao && !rt_gi ? coarse : 2; // bounced light is soft enough for half size at any quality
        const uint32_t aw = (w + uint32_t(div) - 1) / uint32_t(div), ah = (h + uint32_t(div) - 1) / uint32_t(div);
        if (!ensure(t_.ambient.raw, {aw, ah, kHdr, kCompute})) return false;
        const struct { int32_t slices, steps, div; float radius, bounce; uint32_t seed; } push{q >= Level::Ultra ? 4 : q >= Level::High && !raster_bounce ? 3 : 2, q >= Level::Ultra ? 6 : q >= Level::High ? 4 : 3, div, ao_radius,
                                                                                                raster_bounce && last && t_.last_scene ? (o.indirect >= Level::High ? 1.f : 0.7f) : 0.f, raster_bounce ? seed : 0};
        const bool both_traced = rt_ao && rt_gi;
        const bool raster = !both_traced && (raster_ao || raster_bounce);
        if (raster) gpu.compute("ambient occlusion", Shader::Ambient, {{&distance()}, {&t_.normal}, {push.bounce > 0 ? &t_.last_scene : &black_}}, {{&t_.ambient.raw}}, aw, ah, Device::bytes(push));
        if (rt_ao || rt_gi) {
            Image* base = &black_;
            if (raster) { if (!ensure(t_.ambient.blurred, {aw, ah, kHdr, kCompute})) return false; std::swap(t_.ambient.raw, t_.ambient.blurred); base = &t_.ambient.blurred; }
            gpu.trace(rt_gi ? "ray-traced indirect light" : "ray-traced occlusion", Shader::TraceAmbient, Shader::RaygenAmbient, {{&distance()}, {&t_.normal}, {base}}, {{&t_.ambient.raw}}, aw, ah,
                        Device::bytes(TracePush{rays * (rt_gi ? 1 : 2), div, rt_ao, rt_gi, ao_radius * (rt_gi ? 1.f : 1.3f), object_size_ * 40, seed, o.rt_quality >= Level::High}));
            ambient = denoise("denoising", t_.ambient, div, longest, o.denoise ? (rt_gi ? 3 : 2) : 0, 1.5f, 0, false);
        } else ambient = denoise("ambient occlusion", t_.ambient, div, raster_bounce ? 10 : 0, 1, 1.2f, 0, false);
    }
    Image* mirror = &black_;
    const int mirror_div = rt_mirror ? coarse : o.reflections >= Level::Ultra ? 1 : 2;
    const uint32_t mw = (w + uint32_t(mirror_div) - 1) / uint32_t(mirror_div), mh = (h + uint32_t(mirror_div) - 1) / uint32_t(mirror_div);
    if (has_mirror && (rt_mirror || (screen_reflections() && last && t_.last_scene))) {
        const int div = mirror_div;
        if (!ensure(t_.mirror.raw, {mw, mh, kHdr, kCompute})) return false;
        if (rt_mirror) gpu.trace("ray-traced reflections", Shader::TraceReflect, Shader::RaygenReflect, {{&distance()}, {&t_.normal}}, {{&t_.mirror.raw}}, mw, mh, Device::bytes(TracePush{rays, div, 0, 0, 0, object_size_ * 60, seed, o.rt_quality >= Level::High}));
        else {
            const struct { int32_t steps, div; float reach; uint32_t seed; } push{o.reflections >= Level::High ? 24 : 14, div, object_size_ * 6, seed};
            gpu.compute("reflections", Shader::Reflect, {{&distance()}, {&t_.normal}, {&t_.last_scene}}, {{&t_.mirror.raw}}, mw, mh, Device::bytes(push));
        }
        mirror = denoise(rt_mirror ? "denoising" : "reflections", t_.mirror, div, rt_mirror ? longest : 10, rt_mirror && !o.denoise ? 0 : 1, 1.3f, 0.6f, true);
    }
    if (const uint32_t planes = rt_mirror ? 0 : globals_.mirror_count) {
        if (!draw_mirror_views(p, {mw, mh}) || !ensure(t_.mirrored, {mw, mh, kHdr, kCompute})) return false;
        const struct { int32_t div, has_screen; } push{mirror_div, mirror != &black_};
        gpu.compute("mirror planes", Shader::Mirror, {{&distance()}, {&t_.normal}, {&t_.mirror_view[0]}, {planes > 1 ? &t_.mirror_view[1] : &black_}, {planes > 2 ? &t_.mirror_view[2] : &black_}, {&t_.mirror_height[0]},
                     {planes > 1 ? &t_.mirror_height[1] : &black_}, {planes > 2 ? &t_.mirror_height[2] : &black_}, {mirror}}, {{&t_.mirrored}}, mw, mh, Device::bytes(push));
        mirror = &t_.mirrored;
    }

    // Shading
    gpu.prepare({{&distance()}, {has_sun ? sun : &black_}, {ambient}, {mirror}, {&noise_}});
    const uint32_t samples = samples_;
    Image &color = samples_ > 1 ? t_.hdr_ms : t_.hdr, &depth = samples_ > 1 ? t_.depth_ms : t_.depth;
    const auto pass_images = [&] { gpu.bind_images({{&distance()}, {has_sun ? sun : &black_}, {ambient}, {mirror}, {&noise_, -1, Sampling::Tiled}}); };
    if (samples_ > 1) {
        gpu.begin_rendering({}, {&depth, true, 0}, w, h);
        pass_images();
        PipelineKey k{.vertex = Shader::WorldLit, .fragment = Shader::Count};
        k.samples = uint8_t(samples); k.depth = kDepth; k.src = 2; k.dst = 1;
        solid_objects(k);
        gpu.end_rendering();
    }
    gpu.begin_rendering({{&color, true}}, {&depth, false}, w, h);
    pass_images();
    {
        // Pictures the original drew before its first 3D object lie behind the scene.
        PipelineKey back{.vertex = Shader::TlVertex, .fragment = Shader::TlSceneFragment};
        back.color_count = 1; back.color[0] = kHdr; back.depth = kDepth; back.samples = uint8_t(samples);
        for (const Item& item : p.order) {
            if (item.type == Item::World) break;
            if (item.type != Item::Tl) continue;
            const gfx::TlDraw& d = scene.current->tl_draws[item.index];
            PipelineKey k = back;
            k.blend = d.state.blend; k.src = d.state.blend ? d.state.src_blend : 2; k.dst = d.state.blend ? d.state.dst_blend : 1;
            if (!gpu.bind(k)) continue;
            gpu.cull(false);
            gpu.depth_state(false, false, kAlways, true);
            const TlPush push{float(scene.current->width), float(scene.current->height), globals_.near_z, 1, textures_->slot(d.state.texture), d.state.linear ? 0 : 1, 0};
            gpu.push(Device::bytes(push));
            gpu.picture(push.texture, push.filtering);
            gpu.draw_indexed(Indices::Transformed, d.index_count, d.first_index, d.first_vertex, 0);
            ++stats_.draw_calls;
        }
        PipelineKey k{.vertex = Shader::WorldLit, .fragment = Shader::LitFragment};
        k.color_count = 1; k.color[0] = kHdr; k.depth = kDepth; k.samples = uint8_t(samples); k.src = 2; k.dst = 1;
        if (gpu.bind(k)) {
            gpu.cull(true);
            gpu.depth_state(true, false, kEqual, true);
            gpu.push(Device::bytes(WorldPush{0, 1}));
            for (const Item& item : p.order) {
                if (item.type != Item::World || !solid(p.draws[item.index])) continue;
                draw_world(p.draws[item.index], item.index);
            }
        }
        if (o.debug_view == DebugView::Wireframe && gpu.info().lines) {
            PipelineKey wire = k;
            wire.fragment = Shader::WireFragment; wire.wire = wire.depth_bias = 1;
            if (gpu.bind(wire)) {
                gpu.depth_bias(2);
                gpu.push(Device::bytes(WorldPush{0, 1}));
                gpu.depth_state(true, false, kNearerOrEqual, true);
                for (const Item& item : p.order) if (item.type == Item::World && solid(p.draws[item.index])) draw_world(p.draws[item.index], item.index);
            }
        }
        gpu.timestamp("shading");
        // Light adds up in any order, so everything transparent comes last.
        PipelineKey glow = k;
        glow.fragment = Shader::GlowFragment;
        PipelineKey dots = k;
        dots.vertex = Shader::ParticlesVertex; dots.fragment = Shader::ParticleFragment;
        for (const Item& item : p.order) {
            if (item.type != Item::World) continue;
            const PreparedDraw& d = p.draws[item.index];
            if (d.interface || (!d.state.blend && !d.particles) || o.debug_view != DebugView::None) continue;
            PipelineKey& x = d.particles ? dots : glow;
            x.blend = d.state.blend; x.src = d.state.blend ? d.state.src_blend : 2; x.dst = d.state.blend ? d.state.dst_blend : 1;
            if (!gpu.bind(x)) continue;
            gpu.depth_state(true, !d.state.blend, kNearerOrEqual, true);
            if (d.particles) {
                gpu.cull(false);
                const ParticlePush push{d.camera, !d.state.blend || o.particles == Level::Off ? 1u : o.particles >= Level::High && !o.reduced_effects ? 3u : 2u, 0};
                gpu.push(Device::bytes(push));
                gpu.picture(textures_->slot(d.state.texture), globals_.texture_sampler);
                gpu.draw(6, d.particles, 0, d.first_particle);
                ++stats_.draw_calls; stats_.triangles += d.particles * 2;
            } else {
                gpu.cull(true);
                gpu.push(Device::bytes(WorldPush{0, 1}));
                draw_world(d, item.index);
            }
        }
    }
    gpu.end_rendering();
    gpu.timestamp("transparency");
    if (samples_ > 1) {
        const struct { int32_t samples; } push{int32_t(samples_)};
        gpu.compute("resolve", Shader::Resolve, {{&t_.hdr_ms}}, {{&t_.hdr}}, w, h, Device::bytes(push));
    }
    // The next frame's reflections and indirect light read this one.
    copied_scene_ = (raster_bounce && has_ambient) || screen_reflections();
    if (copied_scene_) {
        if (!ensure(t_.last_scene, {hw, hh, kHdr, kCompute, 5, 1, true})) return false;
        for (int level = 0; level < 5; ++level) {
            const struct { float threshold; int32_t simple; } push{0, 1};
            gpu.compute("scene history", Shader::Downsample, {level ? Source{&t_.last_scene, level - 1} : Source{&t_.hdr}}, {{&t_.last_scene, level}}, std::max(hw >> level, 1u), std::max(hh >> level, 1u), Device::bytes(push));
        }
    }
    return true;
}

// ------------------------------------------------------------------------------------------------ after the scene

Image* FrameRenderer::anti_alias(Image* scene, Extent size, int& next) {
    Device& gpu = *gpu_;
    if (options_.aa == AntiAliasing::Fxaa) {
        gpu.compute("anti-aliasing", Shader::Fxaa, {{scene}}, {{&t_.display[next]}}, size.w, size.h, Device::bytes(int32_t(0)));
        Image* out = &t_.display[next];
        next ^= 1;
        return out;
    }
    if (!ensure(t_.edges, {size.w, size.h, Format::Rg8, kColor}) || !ensure(t_.weights, {size.w, size.h, kLayer, kColor})) return scene;
    const float metrics[4] = {1 / float(size.w), 1 / float(size.h), float(size.w), float(size.h)};
    const auto pass = [&](Shader vertex, Shader fragment, Image& to, std::initializer_list<Source> from) {
        gpu.prepare(from);
        gpu.begin_rendering({{&to, true}}, {}, size.w, size.h);
        gpu.bind_images(from);
        PipelineKey k{.vertex = vertex, .fragment = fragment};
        k.color_count = 1; k.color[0] = to.format; k.src = 2; k.dst = 1;
        if (gpu.bind(k)) {
            gpu.cull(false);
            gpu.depth_state(false, false, kAlways, true);
            gpu.push(Device::bytes(metrics));
            gpu.draw(3, 1, 0, 0);
        }
        gpu.end_rendering();
    };
    Image& out = t_.display[next];
    pass(Shader::SmaaEdgeVertex, Shader::SmaaEdge, t_.edges, {{scene}});
    pass(Shader::SmaaWeightVertex, Shader::SmaaWeight, t_.weights, {{&t_.edges}, {&smaa_area_}, {&smaa_search_}});
    pass(Shader::SmaaBlendVertex, Shader::SmaaBlend, out, {{scene}, {&t_.weights}});
    gpu.timestamp("anti-aliasing");
    next ^= 1;
    return &out;
}

// `scene`: linear light for Enhanced, display values for Classic. Returns display values at scene or output size.
Image* FrameRenderer::post(Image* scene, Extent size, Extent output, bool hdr_output) {
    Device& gpu = *gpu_;
    const Options& o = options_;
    const bool linear = scene->format == kHdr;
    const Format format = hdr_output ? kHdr : kNormal; // 10 bits hold SDR without visible steps
    int next = 0;
    for (Image& i : t_.display) if (!ensure(i, {size.w, size.h, format, kColor | kCompute})) return nullptr;
    if (linear && o.aa == AntiAliasing::Taa) {
        for (Image& i : t_.taa) if (!ensure(i, {size.w, size.h, kHdr, kCompute})) return nullptr;
        const struct { int32_t valid; float steady; } push{have_last_ && !reset_, 0.09f};
        gpu.compute("anti-aliasing", Shader::Taa, {{scene}, {push.valid ? &t_.taa[parity_ ^ 1] : &black_}, {&t_.motion}, {&distance()}, {push.valid ? &last_distance() : &black_}}, {{&t_.taa[parity_]}}, size.w, size.h, Device::bytes(push));
        scene = &t_.taa[parity_];
    }
    if (linear) {
        const bool plain = o.debug_view != DebugView::None; // values as they are, not a pleasant picture
        const float bloom = plain ? 0 : o.reduced_effects ? o.bloom * 0.4f : o.bloom;
        if (bloom > 0) {
            // The half-size copy for the next frame's reflections already exists: start from it, one level further down.
            const bool copied = copied_scene_ && scene == &t_.hdr;
            const uint32_t shrink = copied ? 4 : 2, bw = std::max(size.w / shrink, 1u), bh = std::max(size.h / shrink, 1u);
            const uint32_t levels = std::min(copied ? kBloomLevels - 1 : kBloomLevels, uint32_t(std::bit_width(std::min(bw, bh))));
            for (Image* i : {&t_.bloom, &t_.bloom_up}) if (!ensure(*i, {bw, bh, Format::R11G11B10f, kCompute, levels, 1, true})) return nullptr;
            for (int i = 0; i < int(levels); ++i) {
                const struct { float threshold; int32_t simple; } push{i ? 0.f : 0.95f, 0};
                gpu.compute("bloom", Shader::Downsample, {i ? Source{&t_.bloom, i - 1} : copied ? Source{&t_.last_scene, 0} : Source{scene}}, {{&t_.bloom, i}}, std::max(bw >> i, 1u), std::max(bh >> i, 1u), Device::bytes(push));
            }
            for (int i = int(levels) - 2; i >= 0; --i) {
                const struct { float spread; } push{0.62f};
                gpu.compute("bloom", Shader::Upsample, {{&t_.bloom, i}, {i == int(levels) - 2 ? &t_.bloom : &t_.bloom_up, i + 1}}, {{&t_.bloom_up, i}}, std::max(bw >> i, 1u), std::max(bh >> i, 1u), Device::bytes(push));
            }
        }
        float white, peak;
        light_levels(white, peak);
        const struct { float exposure, contrast, saturation, bloom, peak, white_nits; int32_t hdr; } push{plain ? 1 : o.exposure, plain ? 1 : o.contrast, plain ? 1 : o.saturation, bloom > 0 ? bloom * 0.8f : 0, plain ? 1e4f : hdr_output ? std::max(peak / white, 1.f) : 1.f, white, hdr_output};
        gpu.compute("tone mapping", Shader::Tonemap, {{scene}, {bloom > 0 ? &t_.bloom_up : &black_}}, {{&t_.display[next]}}, size.w, size.h, Device::bytes(push));
        scene = &t_.display[next];
        next ^= 1;
    }
    if (o.aa == AntiAliasing::Fxaa || o.aa == AntiAliasing::Smaa || (o.aa == AntiAliasing::Taa && !linear)) scene = anti_alias(scene, size, next);
    const bool enlarge = size.w < output.w && o.upscaler == Upscaler::Fsr1;
    float sharpen = std::clamp(o.sharpening, 0.f, 1.f);
    if (enlarge) sharpen = std::max(sharpen, 0.5f);
    if (enlarge) {
        if (!ensure(t_.upscaled[0], {output.w, output.h, format, kCompute})) return nullptr;
        gpu.compute("upscaling", Shader::Easu, {{scene}}, {{&t_.upscaled[0]}}, output.w, output.h, Device::bytes(int32_t(0)));
        scene = &t_.upscaled[0];
    }
    if (sharpen > 0) {
        Image& out = t_.upscaled[1];
        if (!ensure(out, {scene->width, scene->height, format, kCompute})) return nullptr;
        gpu.compute("sharpening", Shader::Rcas, {{scene}}, {{&out}}, scene->width, scene->height, Device::bytes(sharpen));
        scene = &out;
    }
    return scene;
}

bool FrameRenderer::render(const Scene& scene, const UiLayer* ui, Image& target, bool hdr_output) {
    Device& gpu = *gpu_;
    const Options& o = options_;
    const gfx::Frame& f = *scene.current;
    const Rect rect = fit(f.width, f.height, int(target.width), int(target.height));
    const Extent output{uint32_t(rect.w), uint32_t(rect.h)};
    if (!output.w || !output.h) return false;
    if (drop_targets_) { each_target([&](Image& i) { gpu.release(i); }); for (Signal* s : {&t_.ambient, &t_.mirror, &t_.traced_sun}) s->valid = false; drop_targets_ = false; }
    stats_.draw_calls = stats_.triangles = 0;
    ++frame_;
    parity_ ^= 1;
    tracing_ = false;

    const bool post_aa = o.aa == AntiAliasing::Fxaa || o.aa == AntiAliasing::Smaa || o.aa == AntiAliasing::Taa;
    if (cold_) warm_up(target.format);
    float scale = std::clamp(o.render_scale, 0.5f, 2.f);
    if (live_ && o.dynamic_resolution && o.enhanced) scale = std::max(scale * dynamic_.update(gpu.gpu_ms(), o.target_frame_ms, o.lowest_scale), 0.25f);
    stats_.scale = scale;
    const Extent scene_size = scale == 1 ? output : Extent{std::max(uint32_t(std::lround(float(output.w) * scale)), 8u), std::max(uint32_t(std::lround(float(output.h) * scale)), 8u)};
    if (scene_size.w != last_scene_size_.w || scene_size.h != last_scene_size_.h) reset_ = true; // nothing of the last picture fits
    last_scene_size_ = scene_size;
    // The original's own triangles unless something needs the geometry behind them.
    const bool original = !o.enhanced && !o.smooth && !post_aa && scale == 1 && scene.meshes.empty() && scene.hidden.empty();
    const Prepared* p = nullptr;
    geometry_->next_frame();
    if (!original || !scene.lines.empty()) {
        preparer_.meshes().advance([&](Mesh& m) { geometry_->release(m); }, [&](Topology& t) { geometry_->release(t); });
        p = &preparer_.prepare(scene, {o.enhanced, o.smooth, o.geometry});
        if (p->cut) reset_ = true;
    }
    const uint32_t wanted = o.aa == AntiAliasing::Msaa8 ? 8 : o.aa == AntiAliasing::Msaa4 ? 4 : o.aa == AntiAliasing::Msaa2 ? 2 : 1;
    samples_ = wanted;
    while (samples_ > 1 && !(gpu.info().sample_counts & samples_)) samples_ /= 2;

    const bool enhanced = o.enhanced && p && p->has_scene;
    textures_->update(f.textures, o.enhanced ? std::max(o.textures, Level::Low) : o.textures);
    if (p) {
        if (!p->cameras.empty()) fill_globals(scene, *p, scene_size, enhanced && o.aa == AntiAliasing::Taa);
        geometry_->upload(preparer_.meshes());
        const bool rt = enhanced && rays_wanted();
        tracing_ = rt;
        const bool last = have_last_ && !reset_;
        globals_.has_sun = o.shadows != Level::Off || (rt && o.rt_shadows) || o.contact_shadows || (globals_.sphere_count && globals_.sphere_occlusion);
        globals_.has_ambient = o.ambient_occlusion != Level::Off || o.indirect >= Level::Medium || (rt && (o.rt_ambient_occlusion || o.rt_indirect));
        globals_.has_reflection = (rt && o.rt_reflections) || globals_.mirror_count || (screen_reflections() && last && t_.last_scene);
    }
    if (!upload_frame(scene, p, ui)) return false;
    gpu.timestamp("uploads");
    if (tracing_) {
        if (!gpu.build_world(*p, draw_data_, preparer_.meshes().tick())) {                                  // nothing to trace: the raster paths take over
            tracing_ = false;
            globals_.has_reflection = 0;
        }
        gpu.timestamp("acceleration structures");
    }

    // Which part of the picture is the scene, and which lies on top of it at the output's own resolution.
    std::span<const Item> items;
    if (original) {
        tl_items_.clear();
        for (const gfx::OrderItem& i : f.order) if (i.type != gfx::OrderItem::World) tl_items_.push_back({i.type == gfx::OrderItem::Tl ? Item::Tl : Item::Clear, i.index});
        items = tl_items_;
    } else items = p->order;
    const bool split = enhanced || (!original && p->has_scene && (post_aa || scale != 1));
    size_t scene_end = 0;
    if (split) for (size_t i = 0; i < items.size(); ++i) if (items[i].type == Item::World && !p->draws[items[i].index].interface) scene_end = i + 1;

    Image* below = nullptr;
    const auto depth_info = [](Extent e, uint32_t samples) { return ImageInfo{e.w, e.h, kDepth, kTarget, 1, samples}; };
    const auto layer_pass = [&](std::span<const Item> part, Extent size, uint32_t samples, Image& color, bool behind, bool lit) {
        if (!ensure(color, {size.w, size.h, kLayer, kColor}) || !ensure(t_.layer_depth, depth_info(size, samples))) return false;
        if (samples > 1 && !ensure(t_.layer_ms, {size.w, size.h, kLayer, kTarget, 1, samples})) return false;
        const std::array<float, 4> clear{0, 0, 0, behind ? 1.f : 0.f};
        gpu.prepare({{&black_}, {&noise_}});
        if (samples > 1) gpu.begin_rendering({{&t_.layer_ms, true, clear, &color, true}}, {&t_.layer_depth, true, original ? 1.f : 0.f, true}, size.w, size.h);
        else gpu.begin_rendering({{&color, true, clear}}, {&t_.layer_depth, true, original ? 1.f : 0.f, true}, size.w, size.h);
        gpu.bind_images({{&black_}, {&black_}, {&black_}, {&black_}, {&noise_, -1, Sampling::Tiled}});
        PipelineKey k{.vertex = Shader::TlVertex, .fragment = Shader::TlFragment};
        k.color_count = 1; k.color[0] = kLayer; k.depth = kDepth; k.samples = uint8_t(samples);
        draw_classic_items(scene, p, part, k, !original, lit);
        if (behind && !lines_.empty()) {
            k.blend = 0; k.src = 2; k.dst = 1; k.alpha_keep = 1;
            if (gpu.bind(k)) {
                gpu.cull(false);
                gpu.depth_state(false, false, kAlways, true);
                const TlPush push{float(f.width), float(f.height), 0.001f, 0, 0xff, 0, 0};
                gpu.push(Device::bytes(push));
                gpu.draw(uint32_t(lines_.size()), 1, line_first_, 0);
            }
        }
        gpu.end_rendering();
        return true;
    };
    if (enhanced) {
        if (!enhanced_scene(scene, *p, scene_size)) return false;
        below = post(&t_.hdr, scene_size, output, hdr_output);
        if (!below) return false;
        have_last_ = true;
    } else if (split) {
        if (!layer_pass(items.first(scene_end), scene_size, samples_, t_.classic, false, false)) return false;
        gpu.timestamp("scene");
        below = post(&t_.classic, scene_size, output, hdr_output);
        if (!below) return false;
    }
    reset_ = false;

    // Interface layer
    std::span<const Item> top = split ? items.subspan(scene_end) : items;
    if (enhanced) {                             // a game may draw its counters and signs in the middle of the scene
        top_items_.clear();
        bool begun = false;                     // pictures before the first 3D object lie behind the scene
        for (size_t i = 0; i < items.size(); ++i) {
            const bool world = items[i].type == Item::World;
            begun |= world;
            if (i >= scene_end || (world ? p->draws[items[i].index].interface : begun && items[i].type == Item::Tl)) top_items_.push_back(items[i]);
        }
        top = top_items_;
    }
    uint32_t top_samples = samples_;
    if (enhanced) {                             // only 3D objects have edges worth smoothing; pictures are drawn on whole pixels
        const bool objects = std::ranges::any_of(top, [&](const Item& i) { return i.type == Item::World; });
        top_samples = objects ? (gpu.info().sample_counts & 4 ? 4u : 1u) : 1u;
    }
    if (!layer_pass(top, output, top_samples, t_.layer, split, o.enhanced)) return false;
    gpu.timestamp(split ? "interface" : "scene");

    // Together, then the application's own overlay in window pixels
    gpu.prepare({{below ? below : &black_}, {&t_.layer}, {atlas_ ? &atlas_ : &black_}});
    gpu.begin_rendering({{&target, true, {0, 0, 0, 1}}}, {}, target.width, target.height);
    gpu.viewport(rect.x, rect.y, rect.w, rect.h);
    gpu.bind_images({{below ? below : &black_}, {&t_.layer}});
    PipelineKey k{.vertex = Shader::Fullscreen, .fragment = Shader::PresentFragment};
    k.color_count = 1; k.color[0] = target.format; k.src = 2; k.dst = 1;
    gpu.cull(false);
    gpu.depth_state(false, false, kAlways, true);
    float white, peak;
    light_levels(white, peak);
    // Transformed pictures begin half a guest pixel inside, and what the engine clipped ends one pixel earlier still. The
    // outermost covered pixels are repeated there, or a dark line would show at high resolutions.
    const bool covered = p && p->has_scene;
    const float near = original ? 1.5f : covered ? 0.f : 0.5f, far = original ? 0.5f : 0.f;
    const auto from = [](float guest, int size, uint32_t pixels) { return guest > 0 ? guest / float(size) + 1 / float(pixels) : 0.f; }; // the pixel behind a half covered one
    if (gpu.bind(k)) {
        const struct { float inside[4]; int32_t has_scene, hdr; float ui_nits, white_nits; int32_t dither, levels; } push{{from(near, f.width, output.w), from(near, f.height, output.h), 1 - from(far, f.width, output.w), 1 - from(far, f.height, output.h)}, below != nullptr, hdr_output, white * o.ui_brightness, white, enhanced, hdr_output ? 1023 : 255};
        gpu.push(Device::bytes(push));
        gpu.draw(3, 1, 0, 0);
    }
    if (ui && !ui->sprites.empty()) {
        gpu.viewport(0, 0, float(target.width), float(target.height));
        gpu.bind_images({{atlas_ ? &atlas_ : &black_}});
        k.vertex = Shader::SpriteVertex; k.fragment = Shader::SpriteFragment; k.blend = 1; k.src = 5; k.dst = 6;
        if (gpu.bind(k)) {
            const struct { float w, h, nits; int32_t hdr, textured; uint32_t first; } push{float(target.width), float(target.height), white * o.ui_brightness, hdr_output, bool(atlas_), 0};
            gpu.push(Device::bytes(push));
            gpu.draw(6, uint32_t(ui->sprites.size()), 0, 0);
            ++stats_.draw_calls;
        }
    }
    gpu.end_rendering();
    gpu.timestamp("present");

    read_times();
    stats_.video_memory = gpu.memory_in_use();
    stats_.hdr = hdr_output;
    return true;
}

bool FrameRenderer::draw(const Scene& scene, const UiLayer* ui, std::string& error) {
    if (!request_.window || !scene.current) return false;
    if (gpu_->lost() && !recover(error)) return false;
    float white, peak;
    light_levels(white, peak);
    gpu_->set_hdr(options_.hdr, peak);
    gpu_->set_low_latency(options_.low_latency);
    const auto failed = [&] { if (gpu_->lost()) recover(error); return false; };
    if (!gpu_->begin()) return failed();
    Image* target = gpu_->acquire();
    if (!target) {                              // nothing to draw on now; an empty frame keeps the bookkeeping simple
        gpu_->submit();
        return false;
    }
    live_ = true;
    const bool drawn = render(scene, ui, *target, gpu_->hdr());
    live_ = false;
    if (!drawn) log::debug(Cat::Renderer, "a frame could not be drawn");
    if (!gpu_->present()) return failed();
    return true;
}

bool FrameRenderer::draw_offscreen(const Scene& scene, int width, int height, std::string& error, gfx::Image* out) {
    if (!scene.current || width <= 0 || height <= 0) { error = "nothing to draw"; return false; }
    if (gpu_->lost() && !recover(error)) return false;
    bool ok = gpu_->begin() && gpu_->ensure(offscreen_, {uint32_t(width), uint32_t(height), kLayer, kTarget | kReadBack}) && render(scene, nullptr, offscreen_, false);
    if (ok && out) gpu_->copy_back(offscreen_);
    ok = ok && gpu_->submit();
    if (ok && out) {
        out->width = width; out->height = height;
        out->rgba.resize(size_t(width) * size_t(height));
        ok = gpu_->finish() && gpu_->take_copy(out->rgba.data());
        read_times();
    }
    if (!ok) error = "the frame could not be drawn";
    return ok;
}

bool FrameRenderer::capture(const Scene& scene, const UiLayer* ui, int width, int height, gfx::Image& out, std::string& error, bool hdr) {
    if (!scene.current || width <= 0 || height <= 0) { error = "nothing to capture"; return false; }
    if (gpu_->lost() && !recover(error)) return false;
    if (uint32_t(std::max(width, height)) > gpu_->info().max_size) { error = "the picture is larger than the device can draw"; return false; }
    const Options& o = options_;
    // Results that build up over several frames get the time to do so.
    const bool rt = o.rt_ambient_occlusion || o.rt_indirect || o.rt_reflections || o.rt_shadows;
    const int frames = !o.enhanced ? 1 : rt || o.aa == AntiAliasing::Taa ? 32 : o.indirect >= Level::Medium || o.reflections >= Level::Medium ? 12 : 1;
    Image target;
    const auto fail = [&](const char* why) { error = why; gpu_->release(target); return false; };
    if (!gpu_->ensure(target, {uint32_t(width), uint32_t(height), kLayer, kTarget | kReadBack})) return fail("not enough video memory for the picture");
    for (int i = 0;; ++i) {
        if (!gpu_->begin()) return fail("the graphics device does not answer");
        const bool drawn = render(scene, ui, target, hdr);
        const bool waiting = textures_->progress().busy() && i < frames + 1000; // enlarged textures belong into the picture
        const bool last = i + 1 >= frames && !waiting;
        if (drawn && last) gpu_->copy_back(target);
        if (!gpu_->submit()) return fail("the graphics device was lost");
        if (!drawn) return fail("the picture could not be drawn");
        if (last) break;
        if (waiting) SDL_Delay(5);
    }
    out.width = width; out.height = height;
    out.rgba.resize(size_t(width) * size_t(height));
    if (!gpu_->finish() || !gpu_->take_copy(out.rgba.data())) return fail("the graphics device was lost");
    read_times();
    gpu_->release(target);
    return true;
}
} // namespace

uint32_t device_messages(Renderer& r) { return static_cast<FrameRenderer&>(r).device().messages(); }
void lose_device(Renderer& r) { static_cast<FrameRenderer&>(r).device().lose(); }
bool draw_offscreen(Renderer& r, const Scene& s, int width, int height, std::string& error, gfx::Image* out) { return static_cast<FrameRenderer&>(r).draw_offscreen(s, width, height, error, out); }
uint32_t pipelines_made(Renderer& r) { return static_cast<FrameRenderer&>(r).device().pipelines_made(); }
uint32_t structures_built(Renderer& r) { return static_cast<FrameRenderer&>(r).device().structures_built(); }
bool capture_hdr(Renderer& r, const Scene& s, int width, int height, gfx::Image& out, std::string& error) {
    return static_cast<FrameRenderer&>(r).capture(s, nullptr, width, height, out, error, true);
}
std::unique_ptr<Renderer> make_renderer(MakeDevice device, const BackendRequest& r, const Options& o, std::string& error) {
    auto renderer = std::make_unique<FrameRenderer>(device, r, o);
    if (!renderer->create(error)) return nullptr;
    return renderer;
}
} // namespace axy::render
