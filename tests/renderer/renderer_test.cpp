#include <gtest/gtest.h>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <new>
#include "gfx/frame_io.h"
#include "renderer/backend.h"
#include "renderer/texture_cache.h"
#include "synthetic.h"

using namespace axy::render;
namespace gfx = axy::gfx;
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete" // new and delete below are a pair, which GCC cannot see after inlining
#endif
namespace { std::atomic<bool> g_count_allocations{false}; std::atomic<int> g_allocations{0}; }
void* operator new(size_t n) {
    if (g_count_allocations) ++g_allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new(size_t n, const std::nothrow_t&) noexcept {
    if (g_count_allocations) ++g_allocations;
    return std::malloc(n ? n : 1);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
namespace {
struct Difference { double mean = 0, over8 = 0; int worst = 0; }; // 0..255 per channel; share of pixels off by more than 8
int channel(uint32_t c, int i) { return int(c >> (8 * i) & 255); }
Difference compare(const gfx::Image& a, const gfx::Image& b, int border = 0) { // border: pixels at the edges that do not count
    Difference d;
    if (a.rgba.size() != b.rgba.size()) return {255, 1, 255};
    size_t over = 0;
    for (size_t i = 0; i < a.rgba.size(); ++i) {
        const int x = int(i % size_t(a.width)), y = int(i / size_t(a.width));
        if (x < border || y < border || x >= a.width - border || y >= a.height - border) continue;
        int worst = 0;
        for (int c = 0; c < 3; ++c) { const int e = std::abs(channel(a.rgba[i], c) - channel(b.rgba[i], c)); d.mean += e; worst = std::max(worst, e); }
        over += worst > 8;
        d.worst = std::max(d.worst, worst);
    }
    d.mean /= double(a.rgba.size() * 3);
    d.over8 = double(over) / double(a.rgba.size());
    return d;
}
double brightness(const gfx::Image& i, int x, int y, int r = 3) {
    double sum = 0; int n = 0;
    for (int v = y - r; v <= y + r; ++v) for (int u = x - r; u <= x + r; ++u, ++n) { const uint32_t c = i.rgba[size_t(v * i.width + u)]; sum += channel(c, 0) + channel(c, 1) + channel(c, 2); }
    return sum / n / 3;
}
struct Pixel { int x, y; };
Pixel project(const gfx::Frame& f, Vec3 p, int w, int h) {
    const auto& c = f.cameras[0];
    p = p - c.position;
    const float z = dot(p, c.forward);
    return {int((dot(p, c.right) / z / c.tan_x * 0.5f + 0.5f) * float(w)), int((dot(p, c.down) / z / c.tan_y * 0.5f + 0.5f) * float(h))};
}

struct Tried { std::unique_ptr<Renderer> renderer; std::string reason; bool done = false; };
// Every test runs on both backends, each with one device for all tests. AXY_VK_VALIDATION=1 and AXY_GL_DEBUG=1 make any
// message of the validation layer or the debug context a failure.
class Drawing : public ::testing::TestWithParam<Backend> {
protected:
    static void SetUpTestSuite() {
        directory = std::filesystem::temp_directory_path() / ("axy-renderer-test-" + std::to_string(getpid()));
        set_cache_config({directory, "test"});
    }
    static void TearDownTestSuite() { for (Tried& t : tried) t.renderer.reset(); std::error_code ec; std::filesystem::remove_all(directory, ec); }
    static const Tried& open(Backend b) {
        Tried& o = tried[b == Backend::OpenGL];
        if (!o.done) o.renderer = open_offscreen({}, o.reason, b);
        o.done = true;
        return o;
    }
    void SetUp() override {
        const Tried& o = open(GetParam());
        if (!o.renderer) GTEST_SKIP() << o.reason;
        renderer = o.renderer.get();
        before = device_messages(*renderer);
    }
    void TearDown() override {
        if (!renderer) return;
        EXPECT_EQ(device_messages(*renderer), before) << "the validation layer or debug context complained";
    }
    gfx::Image draw(const Scene& s, const Options& o, int w = 640, int h = 480, const UiLayer* ui = nullptr) {
        gfx::Image i;
        std::string error;
        renderer->set_options(o);
        EXPECT_TRUE(renderer->capture(s, ui, w, h, i, error)) << error;
        return i;
    }
    static Options classic(bool smooth) { Options o; o.enhanced = false; o.smooth = smooth; o.aa = AntiAliasing::Off; o.textures = Level::Off; return o; }
    static Options enhanced() { Options o; o.enhanced = true; return o; }
    static Scene still(gfx::FramePtr f) { Scene s; s.current = std::move(f); return s; }
    static inline Tried tried[2];
    static inline std::filesystem::path directory;
    Renderer* renderer = nullptr;
    uint32_t before = 0;
};
INSTANTIATE_TEST_SUITE_P(Renderer, Drawing, ::testing::Values(Backend::Vulkan, Backend::OpenGL), [](const auto& p) { return p.param == Backend::Vulkan ? "Vulkan" : "OpenGL"; });

TEST_P(Drawing, ClassicMatchesTheReferenceRasteriser) {
    const auto f = synthetic::scene();
    for (const auto& [w, h] : {std::pair{640, 480}, {1024, 768}, {333, 250}}) {
        const Difference d = compare(draw(still(f), classic(false), w, h), gfx::rasterize(*f, w, h));
        EXPECT_LT(d.mean, 0.15) << w << 'x' << h;
        EXPECT_LT(d.over8, 0.0015) << w << 'x' << h;
    }
}
TEST_P(Drawing, ClassicKeepsOrderDepthAndBlending) {
    using synthetic::state;
    synthetic::Builder b;
    b.texture(synthetic::checker(1, 0xff808080u, 0xffc04020u));
    b.rectangle(0, 0, 640, 480, 0xff203040u, state(0xff, 8));
    b.rectangle(100, 100, 300, 200, 0xff806040u, state(0xff, 8, true));
    b.rectangle(200, 150, 300, 200, 0xffffffffu, state(0, 4), 0.6f); // hidden: farther than what is there
    b.rectangle(250, 50, 100, 400, 0xff40ff40u, state(0, 4), 0.4f);
    b.rectangle(270, 80, 60, 300, 0xffff4040u, state(0, 7), 0.45f);  // greater or equal: over the nearer one
    gfx::State alpha = state(0, 8);
    alpha.blend = true; alpha.src_blend = 9; alpha.dst_blend = 1; // multiply
    b.rectangle(50, 300, 400, 100, 0xffc0c0c0u, alpha);
    auto f = b.done();
    f->clears.push_back({0xff102030u, 1, true, true});
    f->order.insert(f->order.begin(), {gfx::OrderItem::Clear, 0});
    const Difference d = compare(draw(still(f), classic(false)), gfx::rasterize(*f, 640, 480), 2);
    EXPECT_LT(d.mean, 0.4);
    EXPECT_LT(d.over8, 0.002);
}
TEST_P(Drawing, WorldGeometryReproducesTheTransformedPicture) {
    const auto f = synthetic::scene();
    const Difference d = compare(draw(still(f), classic(true)), draw(still(f), classic(false)));
    EXPECT_LT(d.mean, 0.3);
    EXPECT_LT(d.over8, 0.004);
}
TEST_P(Drawing, InterpolationEndsAtBothSteps) {
    const auto a = synthetic::scene(0.020f), b = synthetic::scene(0.030f, synthetic::camera({0.004f, 0.092f, -0.158f}, 0.47f, 0.05f));
    Scene s = still(b);
    s.previous = a;
    s.alpha = 0;
    EXPECT_LT(compare(draw(s, classic(true)), draw(still(a), classic(true))).mean, 0.05);
    s.alpha = 1;
    EXPECT_LT(compare(draw(s, classic(true)), draw(still(b), classic(true))).mean, 0.05);
    s.alpha = 0.5f;
    const auto middle = draw(s, classic(true));
    EXPECT_GT(compare(middle, draw(still(a), classic(true))).mean, 0.2);
    EXPECT_GT(compare(middle, draw(still(b), classic(true))).mean, 0.2);
}
TEST_P(Drawing, PlacedDrawsLeaveTheStraightLine) {
    Scene s = still(synthetic::scene(0.030f));
    s.previous = synthetic::scene(0.020f);
    s.alpha = 0.5f;
    s.hidden = {1};                             // the drawn shadow would stay on the line
    const auto on_line = draw(s, classic(true));
    const Vec3 corner{0.038f, 0.0145f, 0};      // turned at a wall further right
    s.placed = {{2, corner}};
    const auto placed = draw(s, classic(true));
    Scene there = still(synthetic::scene(corner.x));
    there.hidden = {1};
    EXPECT_LT(compare(placed, draw(there, classic(true))).mean, 0.05);
    EXPECT_GT(compare(placed, on_line).mean, 0.2);
}
TEST_P(Drawing, RealShadowsReplaceDrawnOnes) {
    const auto f = synthetic::scene();
    Options o = enhanced();
    o.ambient_occlusion = o.indirect = o.reflections = Level::Off;
    const auto with = draw(still(f), o);
    o.shadows = Level::Off; o.contact_shadows = false;
    const auto without = draw(still(f), o);
    // Where the light puts the ball's shadow on the ground, away from the drawn one.
    const Vec3 center{0.02f, 0.0145f, 0}, on_ground = center - synthetic::kTowardLight * (center.y / synthetic::kTowardLight.y);
    const Pixel shaded = project(*f, on_ground + Vec3{0.006f, 0, 0.012f}, 640, 480), open = project(*f, {0.07f, 0, -0.03f}, 640, 480);
    EXPECT_LT(brightness(with, shaded.x, shaded.y), brightness(with, open.x, open.y) * 0.75);
    EXPECT_NEAR(brightness(with, open.x, open.y), brightness(without, open.x, open.y), 4);
}
TEST_P(Drawing, DarkPlacesStayDark) { // the engine fades the ground with vertex light; no effect may lift that
    synthetic::Builder b;
    synthetic::Shape ground = synthetic::plane(0.12f, 0, 0.8f, 16);
    for (auto& v : ground.vertices) if (v.pos.x < -0.02f) v.light = 0;
    b.texture(synthetic::checker(1, 0xff909090u, 0xffb0b0b0u));
    b.add(ground, {}, 1, synthetic::state(0, 8));
    b.add(synthetic::sphere(0.012f), {0.03f, 0.0121f, 0}, 2, synthetic::state(0));
    const auto f = b.done();
    Options o = enhanced();
    o.reflections = o.indirect = o.ambient_occlusion = Level::Ultra; o.bloom = 0;
    const auto i = draw(still(f), o);
    const Pixel dark = project(*f, {-0.07f, 0, 0}, 640, 480), light = project(*f, {0.07f, 0, 0}, 640, 480);
    EXPECT_LT(brightness(i, dark.x, dark.y), 2);
    EXPECT_GT(brightness(i, light.x, light.y), 70);
}
TEST_P(Drawing, InterfaceIsDrawnAboveTheSceneAtNativeResolution) {
    const auto f = synthetic::scene();
    Options o = enhanced();
    o.render_scale = 0.5f; o.aa = AntiAliasing::Fxaa; o.exposure = 0.3f;
    const auto i = draw(still(f), o);
    for (int x : {21, 100, 198}) for (int y : {421, 440, 458}) EXPECT_EQ(i.rgba[size_t(y * 640 + x)] & 0xffffffu, 0x20a0c0u) << x << ' ' << y; // sharp to the last pixel, no tone mapping
}
TEST_P(Drawing, InterfaceInTheMiddleOfTheSceneStaysOnTop) {
    synthetic::Builder b;
    b.texture(synthetic::checker(1, 0xff909090u, 0xffb0b0b0u));
    b.rectangle(0, 0, 640, 480, 0xff000040u, synthetic::state(0xff, 8)); // behind everything
    b.add(synthetic::plane(0.12f, 0, 0.8f), {}, 1, synthetic::state(0, 8));
    b.rectangle(300, 200, 40, 40, 0xffc0a020u, synthetic::state(0xff, 8)); // a counter drawn before the last object
    b.add(synthetic::sphere(0.012f), {0.03f, 0.0121f, 0}, 2, synthetic::state(0));
    b.add(synthetic::sphere(0.012f), {-0.03f, 0.0121f, 0}, 3, synthetic::state(0));
    Scene s = still(b.done());
    s.surfaces = {{Surface::Ground}, {Surface::InterfaceMetal, true}, {Surface::Ball}};
    const auto i = draw(s, enhanced());
    EXPECT_EQ(i.rgba[220 * 640 + 320] & 0xffffffu, 0x20a0c0u);
    const Pixel symbol = project(*s.current, {0.03f, 0.0121f, 0}, 640, 480);
    EXPECT_GT(brightness(i, symbol.x, symbol.y), 60);
    EXPECT_LT(channel(i.rgba[5], 0), 8);        // the picture behind the scene is still there, above the horizon
    EXPECT_GT(channel(i.rgba[5], 2), 30);
}
TEST_P(Drawing, TransparentPicturesCoverByTheirAlpha) {
    auto texels = std::make_shared<std::vector<uint32_t>>(); // yellow: solid, half and not at all
    for (int i = 0; i < 48 * 16; ++i) texels->push_back((i % 48 < 16 ? 0xffu : i % 48 < 32 ? 0x80u : 0u) << 24 | 0x0020e0f0u);
    gfx::State s = synthetic::state(1, 8);
    s.blend = true; s.src_blend = 5; s.dst_blend = 6;
    synthetic::Builder with_scene, flat;
    for (auto* b : {&with_scene, &flat}) {
        b->texture(synthetic::checker(1, 0xff404040u, 0xff404040u)).texture({99, 1, 48, 16, texels});
        if (b == &with_scene) b->add(synthetic::plane(0.12f, 0, 0.8f), {}, 1, synthetic::state(0, 8));
        else b->rectangle(0, 0, 640, 480, 0xff406080u, synthetic::state(0xff, 8));
    }
    const auto background = draw(still(with_scene.done()), enhanced());
    const auto plain = std::make_shared<gfx::Frame>(*with_scene.done());
    for (auto* b : {&with_scene, &flat}) b->rectangle(200, 300, 240, 80, 0xffffffffu, s);
    const auto half = [](int a, int b) { return (a * 128 + b * 127) / 255; };
    const auto check = [&](const gfx::Image& i, const gfx::Image& below, const char* name) {
        const auto at = [](const gfx::Image& p, int x) { return p.rgba[size_t(340 * 640 + x)]; };
        for (int c = 0; c < 3; ++c) {
            const int yellow = channel(0x0020e0f0u, c);
            EXPECT_NEAR(channel(at(i, 240), c), yellow, 1) << name;
            EXPECT_NEAR(channel(at(i, 320), c), half(yellow, channel(at(below, 320), c)), 2) << name;
            EXPECT_NEAR(channel(at(i, 400), c), channel(at(below, 400), c), 1) << name;
        }
    };
    check(draw(still(with_scene.done()), enhanced()), background, "Enhanced");
    for (const bool smooth : {false, true}) check(draw(still(with_scene.done()), classic(smooth)), draw(still(plain), classic(smooth)), smooth ? "smooth Classic" : "Classic");
}
TEST_P(Drawing, WaterMovesMirrorsAndFreezes) {
    synthetic::Builder b(synthetic::camera({0, 0.13f, -0.15f}, 0.75f));
    b.texture(synthetic::checker(1, 0xff706050u, 0xff706050u)).texture(synthetic::checker(2, 0xff2040d0u, 0xff2040d0u));
    b.add(synthetic::plane(1.f, -0.04f, 0.5f), {}, 1, synthetic::state(0));
    b.add(synthetic::box({0.04f, 0.004f, 0.04f}), {0, 0.004f, 0.02f}, 2, synthetic::state(1));
    Scene s = still(b.done());
    s.surfaces = {{Surface::Water}, {Surface::Block, false, 0, 1}};
    s.object_size = 0.01f;
    s.mirrors = {{-0.04f, -1, -1, 1, 1, 0.1f}};
    Options o = enhanced();
    o.reflections = Level::High;
    const auto first = draw(s, o), same = draw(s, o);
    EXPECT_LT(compare(first, same).mean, 0.02);
    s.seconds = 5;
    EXPECT_LT(compare(first, draw(s, o)).mean, 0.02) << "presentation time alone does not move it";
    s.water_seconds = 5;
    EXPECT_GT(compare(first, draw(s, o)).mean, 0.3);
    s.water_seconds = 1000;
    EXPECT_LT(compare(first, draw(s, o)).mean, 0.05) << "seamless when the time wraps";
    s.water_seconds = 0;
    const Pixel image = project(*s.current, {0, -0.084f, -0.02f}, 640, 480); // the box's front edge, seen in the plane
    s.mirrors.clear();
    o.reflections = Level::Low;
    EXPECT_GT(brightness(first, image.x, image.y), brightness(draw(s, o), image.x, image.y) + 3);
}
TEST_P(Drawing, PointLightsAddLightNearThem) {
    Scene s = still(synthetic::scene());
    const auto without = draw(s, enhanced());
    s.lights.push_back({{0.06f, 0.01f, -0.04f}, {2, 0.3f, 0.2f}, 0.04f});
    const auto with = draw(s, enhanced());
    const Pixel p = project(*s.current, {0.06f, 0, -0.04f}, 640, 480), far = project(*s.current, {-0.08f, 0, 0.05f}, 640, 480);
    EXPECT_GT(brightness(with, p.x, p.y), brightness(without, p.x, p.y) + 8);
    EXPECT_NEAR(brightness(with, far.x, far.y), brightness(without, far.x, far.y), 1.5);
}
TEST_P(Drawing, ExtraMeshesReplaceHiddenDraws) {
    Scene s = still(synthetic::scene());
    const Pixel p = project(*s.current, {0.02f, 0.0145f, 0}, 640, 480);
    const auto ball = synthetic::sphere(0.014f);
    s.hidden = {2, 1};
    const auto gone = draw(s, classic(true));
    Scene::Mesh m;
    m.vertices = ball.vertices; m.indices = ball.indices; m.texture = 1;
    for (auto& v : m.vertices) v.pos = v.pos + Vec3{0.02f, 0.0145f, 0};
    s.meshes.push_back(m);
    Scene original = still(s.current);
    original.hidden = {1};
    const auto replaced = draw(s, classic(true)), expected = draw(original, classic(true));
    EXPECT_GT(std::abs(brightness(gone, p.x, p.y) - brightness(expected, p.x, p.y)), 5);
    EXPECT_LT(compare(replaced, expected).mean, 0.05);
}
TEST_P(Drawing, OverlayCoversTheWholeTarget) {
    Scene s = still(synthetic::scene());
    UiLayer ui;
    ui.atlas_width = ui.atlas_height = 2; ui.atlas_version = 1;
    ui.atlas = std::make_shared<std::vector<uint32_t>>(std::vector<uint32_t>(4, 0xffffffffu));
    ui.sprites.push_back({10, 10, 40, 20, 0, 0, 1, 1, 0xff2040ffu});
    const auto i = draw(s, classic(false), 1000, 480, &ui); // bars left and right; the sprite lies in the left one
    EXPECT_EQ(i.rgba[size_t(15 * 1000 + 20)] & 0xffffffu, 0x2040ffu);
    EXPECT_EQ(i.rgba[size_t(200 * 1000 + 20)] & 0xffffffu, 0u);
}
TEST_P(Drawing, EveryOptionAndSizeDraws) {
    Scene s = still(synthetic::scene(0.030f));
    s.previous = synthetic::scene(0.026f);
    s.alpha = 0.4f;
    s.lines.push_back({{0, 0, 0}, {0, 0.05f, 0}, 0xff00ffffu});
    std::vector<Options> all;
    for (const AntiAliasing aa : {AntiAliasing::Off, AntiAliasing::Msaa2, AntiAliasing::Msaa8, AntiAliasing::Fxaa, AntiAliasing::Smaa, AntiAliasing::Taa})
        for (const float scale : {0.5f, 1.f, 1.5f}) { Options o = enhanced(); o.aa = aa; o.render_scale = scale; o.sharpening = 0.4f; all.push_back(o); o = classic(true); o.aa = aa; o.render_scale = scale; all.push_back(o); }
    for (const Level l : {Level::Off, Level::Low, Level::Medium, Level::High, Level::Ultra}) {
        Options o = enhanced();
        o.textures = o.geometry = o.materials = o.lighting = o.shadows = o.ambient_occlusion = o.indirect = o.reflections = o.particles = l;
        all.push_back(o);
    }
    { Options o = enhanced(); o.shadows = Level::Off; o.contact_shadows = false; o.ambient_occlusion = Level::Off; o.bloom = 0; o.reduced_effects = true; o.upscaler = Upscaler::Bilinear; o.render_scale = 0.7f; all.push_back(o); }
    const std::pair<int, int> sizes[] = {{640, 480}, {801, 601}, {64, 48}};
    size_t n = 0;
    for (const Options& o : all) {
        const auto [w, h] = sizes[n++ % 3];
        const auto i = draw(s, o, w, h);
        const Pixel ground = project(*s.current, {0.06f, 0, 0}, w, h);
        EXPECT_GT(brightness(i, ground.x, ground.y, 1), 20) << "option set " << n;
        EXPECT_LT(brightness(i, ground.x, ground.y, 1), 235) << "option set " << n;
    }
}
TEST_P(Drawing, RayTracingAgreesWithRasterisation) {
    if (!renderer->stats().ray_query) GTEST_SKIP() << "the device cannot trace rays";
    const auto f = synthetic::scene();
    Options o = enhanced();
    o.aa = AntiAliasing::Taa; o.rt_quality = Level::High;
    Scene s = still(f);
    s.surfaces = {{Surface::Ground}, {Surface::Shadow}, {Surface::Ball}, {Surface::InterfaceMetal}, {Surface::Glow}}; // two of them reflect
    const auto raster = draw(s, o, 320, 240);
    const auto reported = [&](std::string_view name) { for (const auto& p : renderer->stats().passes) if (p.name == name) return true; return false; };
    EXPECT_FALSE(reported("ray-traced shadows"));
    struct Case { bool Options::* option; const char* pass; };
    for (const Case c : {Case{&Options::rt_shadows, "ray-traced shadows"}, {&Options::rt_ambient_occlusion, "ray-traced occlusion"}, {&Options::rt_reflections, "ray-traced reflections"}, {&Options::rt_indirect, "ray-traced indirect light"}}) {
        Options t = o;
        t.*c.option = true;
        const auto traced = draw(s, t, 320, 240);
        EXPECT_TRUE(reported(c.pass)) << c.pass;
        const Difference d = compare(traced, raster);
        EXPECT_GT(d.mean, 0.01) << c.pass << " changed nothing";
        EXPECT_LT(d.mean, 6) << c.pass;
    }
}
TEST_P(Drawing, EverythingComesBackAfterSwitchingScenes) {
    const auto a = still(synthetic::scene());
    synthetic::Builder other;
    other.rectangle(0, 0, 640, 480, 0xff336699u, synthetic::state(0xff, 8));
    const auto first = draw(a, enhanced());
    const auto plain = draw(still(other.done()), enhanced()); // no 3D at all: interface only
    EXPECT_EQ(plain.rgba[100000] & 0xffffffu, 0x996633u);
    EXPECT_LT(compare(first, draw(a, enhanced())).mean, 0.3);
}

TEST_P(Drawing, HdrPutsReferenceWhiteWhereItBelongs) {
    synthetic::Builder b;
    b.rectangle(0, 0, 640, 480, 0xffffffffu, synthetic::state(0xff, 8));
    Options o = enhanced();
    o.hdr = true; o.reference_white = 203; o.ui_brightness = 1;
    renderer->set_options(o);
    gfx::Image i;
    std::string error;
    ASSERT_TRUE(capture_hdr(*renderer, still(b.done()), 320, 240, i, error)) << error;
    for (int c = 0; c < 3; ++c) EXPECT_NEAR(channel(i.rgba[320 * 120 + 160], c), 148, 1); // ST 2084: 203 nits = 0.5807
    ASSERT_TRUE(capture_hdr(*renderer, still(synthetic::scene()), 320, 240, i, error)) << error;
    const Pixel ground = project(*synthetic::scene(), {0.06f, 0, 0}, 320, 240);
    EXPECT_GT(brightness(i, ground.x, ground.y), 60);
    EXPECT_LT(brightness(i, ground.x, ground.y), 148);
}
TEST_P(Drawing, RecoversFromALostDevice) {
    const auto s = still(synthetic::scene());
    const auto first = draw(s, enhanced());
    lose_device(*renderer);
    EXPECT_LT(compare(first, draw(s, enhanced())).mean, 0.3);
}

TEST_P(Drawing, NoGapAtTheEdgesOfAFullPicture) {
    synthetic::Builder b;
    b.rectangle(0, 0, 640, 480, 0xff8090a0u, synthetic::state(0xff, 8)); // begins at the centre of the first Direct3D pixel
    const auto f = b.done();
    for (const bool modern : {false, true}) {
        const auto i = draw(still(f), modern ? enhanced() : classic(false), 2880, 2160);
        for (const auto& [x, y] : {std::pair{0, 1000}, {2879, 1000}, {1000, 0}, {1000, 2159}, {0, 0}, {2879, 2159}}) EXPECT_EQ(i.rgba[size_t(y) * 2880 + size_t(x)] & 0xffffffu, 0xa09080u) << x << ' ' << y;
    }
}

// A compact board like the ones of these games: ground, raised blocks, balls. Everything within 0.2 units.
struct Board { Scene scene; std::vector<Vec3> balls; };
constexpr float kBallRadius = 0.005f, kBlockHeight = 0.008f;
Board board(std::vector<Vec3> balls, float polish = 0, gfx::Camera camera = synthetic::camera({0, 0.13f, -0.15f}, 0.75f)) {
    synthetic::Builder b(camera);
    b.texture(synthetic::checker(1, 0xff707070u, 0xff686868u)).texture(synthetic::checker(2, 0xffd04020u, 0xffd04020u, 8)).texture(synthetic::checker(3, 0xff306090u, 0xff285080u));
    Board out;
    b.add(synthetic::plane(0.1f, 0, 0.9f), {}, 0x100, synthetic::state(0, 8));
    b.add(synthetic::box({0.02f, kBlockHeight / 2, 0.1f}), {-0.08f, kBlockHeight / 2, 0}, 0x200, synthetic::state(2));
    out.scene.surfaces = {{Surface::Ground, false, polish}, {Surface::Block, false, polish}};
    for (uint32_t i = 0; i < balls.size(); ++i) {
        b.add(synthetic::sphere(kBallRadius, 20, 28), balls[i], 0x300, synthetic::state(1), {1, 1, 1}, i);
        out.scene.surfaces.push_back({Surface::Ball});
        out.scene.spheres.push_back({balls[i], kBallRadius});
    }
    out.scene.current = b.done();
    out.scene.object_size = 2 * kBallRadius;
    out.scene.mirrors = {{0, -0.1f, -0.1f, 0.1f, 0.1f}, {kBlockHeight, -0.1f, -0.1f, 0.1f, 0.1f}};
    out.balls = std::move(balls);
    return out;
}
Vec3 shadow_on(float height, Vec3 centre) { return centre - synthetic::kTowardLight * ((centre.y - height) / synthetic::kTowardLight.y); }
Options plain_light() { Options o; o.enhanced = true; o.indirect = o.reflections = Level::Off; o.bloom = 0; o.materials = Level::Low; return o; }

TEST_P(Drawing, SpheresCastTheShadowsOfTheirMeshes) {
    for (const float height : {0.f, 0.002f, 0.008f, 0.02f}) {
        const Vec3 centre{0.02f, kBallRadius + height, 0.01f};
        Board b = board({centre});
        Options o = plain_light();
        o.shadows = Level::Ultra; o.ambient_occlusion = Level::Off; o.contact_shadows = false;
        const auto exact = draw(b.scene, o, 1280, 960);
        const Pixel middle = project(*b.scene.current, shadow_on(0, centre), 1280, 960), open = project(*b.scene.current, {0.06f, 0, -0.04f}, 1280, 960);
        EXPECT_LT(brightness(exact, middle.x, middle.y, 1), brightness(exact, open.x, open.y) * 0.8) << "height " << height;
        b.scene.spheres.clear();
        const auto mapped = draw(b.scene, o, 1280, 960);
        const Difference d = compare(exact, mapped);
        EXPECT_LT(d.mean, 0.15) << "height " << height; EXPECT_LT(d.over8, 0.002) << "height " << height;
    }
}
TEST_P(Drawing, ShadowsNeitherSpeckleNorDetach) {
    const Board b = board({});
    Options o = plain_light();
    o.ambient_occlusion = Level::Off; o.contact_shadows = false;
    for (const Level l : {Level::Low, Level::Medium, Level::High, Level::Ultra}) {
        o.shadows = l;
        const auto with = draw(b.scene, o, 1280, 960);
        o.shadows = Level::Off;
        const auto without = draw(b.scene, o, 1280, 960);
        for (int k = 0; k < 40; ++k) {          // lit places: the block's top and open ground
            for (const Vec3 at : {Vec3{-0.094f + 0.0007f * float(k), kBlockHeight, -0.08f + 0.004f * float(k)}, Vec3{0.0f + 0.002f * float(k), 0, -0.08f + 0.004f * float(k)}}) {
                const Pixel p = project(*b.scene.current, at, 1280, 960);
                EXPECT_NEAR(brightness(with, p.x, p.y, 1), brightness(without, p.x, p.y, 1), 2.5) << "level " << int(l) << " at " << at.x << ' ' << at.y << ' ' << at.z;
            }
        }
        // The block's shadow begins at its foot: nothing bright between them.
        for (int k = 0; k < 20; ++k) {
            const Pixel p = project(*b.scene.current, {-0.0594f, 0, -0.08f + 0.008f * float(k)}, 1280, 960);
            EXPECT_LT(brightness(with, p.x, p.y, 0), brightness(without, p.x, p.y, 0) * 0.75) << "level " << int(l) << " step " << k;
        }
    }
}
TEST_P(Drawing, SpheresDarkenTheirContactLikeRaysDo) {
    Board b = board({{0.02f, kBallRadius, 0}});
    b.scene.sun_color = {};                     // ambient light alone, which is all that occlusion may touch
    Options o = plain_light();
    o.shadows = Level::Off; o.contact_shadows = false; o.aa = AntiAliasing::Off;
    o.ambient_occlusion = Level::High;
    const auto with = draw(b.scene, o, 1280, 960);
    o.ambient_occlusion = Level::Off;
    const auto without = draw(b.scene, o, 1280, 960);
    const Pixel near = project(*b.scene.current, {0.0245f, 0, -0.003f}, 1280, 960), far = project(*b.scene.current, {0.07f, 0, -0.05f}, 1280, 960);
    std::printf("beside the ball: %.1f with occlusion, %.1f without\n", brightness(with, near.x, near.y, 1), brightness(without, near.x, near.y, 1));
    EXPECT_LT(brightness(with, near.x, near.y, 1), brightness(without, near.x, near.y, 1) * 0.85);
    EXPECT_NEAR(brightness(with, far.x, far.y), brightness(without, far.x, far.y), 1);
}
TEST_P(Drawing, PolishedGroundMirrorsWhatStandsOnIt) {
    // A blue ball above grey ground: its mirror image lies below the plane.
    const Vec3 centre{0.03f, 0.009f, 0.02f}, image{centre.x, -centre.y, centre.z};
    const auto blueness = [&](const gfx::Image& i, Pixel p) {
        double sum = 0;
        for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) { const uint32_t c = i.rgba[size_t((p.y + y) * 1280 + p.x + x)]; sum += channel(c, 2) - channel(c, 0); }
        return sum / 25;
    };
    Options o = plain_light();
    o.reflections = Level::High; o.materials = Level::High;
    for (const float polish : {-1.f, 1.f}) {
        Board b = board({centre}, polish);
        b.scene.surfaces[2].glow = 0.8f;        // its underside is in the shade otherwise
        const auto picture = draw(b.scene, o, 1280, 960);
        const Pixel at = project(*b.scene.current, image, 1280, 960), open = project(*b.scene.current, {0.07f, 0, -0.04f}, 1280, 960);
        const double seen = blueness(picture, at) - blueness(picture, open);
        if (polish > 0) EXPECT_GT(seen, 8); else EXPECT_LT(seen, 3);
        bool drawn = false;
        for (const auto& p : renderer->stats().passes) drawn |= p.name == "mirror views";
        EXPECT_EQ(drawn, polish > 0);           // nothing glossy: no view is drawn
    }
    if (!renderer->stats().ray_query) return;
    Board b = board({centre}, 1);
    b.scene.surfaces[2].glow = 0.8f;
    const auto planar = draw(b.scene, o, 1280, 960);
    o.rt_reflections = true;
    const Difference d = compare(planar, draw(b.scene, o, 1280, 960));
    EXPECT_LT(d.mean, 1.5); EXPECT_LT(d.over8, 0.02);
}
TEST_P(Drawing, BlackObjectsDoNotShine) { // games fade out by colour
    synthetic::Builder b;
    b.texture(synthetic::checker(1, 0xff909090u, 0xffb0b0b0u));
    b.add(synthetic::plane(0.12f, 0, 0.8f), {}, 1, synthetic::state(0, 8), {0, 0, 0});
    b.add(synthetic::sphere(0.02f), {0, 0.0201f, 0}, 2, synthetic::state(0), {0, 0, 0});
    Scene s = still(b.done());
    s.surfaces = {{Surface::Ground, false, 1}, {Surface::Ball}};
    s.mirrors = {{0, -0.1f, -0.1f, 0.1f, 0.1f}};
    s.lights.push_back({{0.01f, 0.05f, -0.03f}, {2, 2, 2}, 0.2f});
    Options o = enhanced();
    o.reflections = o.materials = Level::Ultra;
    int brightest = 0;
    for (const uint32_t c : draw(s, o).rgba) for (int k = 0; k < 3; ++k) brightest = std::max(brightest, channel(c, k));
    EXPECT_LE(brightest, 2);
}
TEST_P(Drawing, DebugViewsShowTheirPartOfTheLight) {
    Board b = board({{0.02f, kBallRadius, 0.01f}, {-0.02f, 0.02f, -0.03f}}, 1);
    b.scene.lights.push_back({{0.07f, 0.01f, -0.04f}, {2, 0, 0}, 0.03f});
    Options o = enhanced();
    o.bloom = 1; o.exposure = 2;                // must not matter
    const auto view = [&](DebugView v) { o.debug_view = v; return draw(b.scene, o); };
    const auto at = [&](const gfx::Image& i, Vec3 p) { const Pixel x = project(*b.scene.current, p, 640, 480); return i.rgba[size_t(x.y * 640 + x.x)]; };
    const Vec3 open{0.03f, 0, -0.06f}, ball = b.balls[0], lamp{0.07f, 0, -0.04f}, shaded = shadow_on(0, b.balls[1]);
    const uint32_t blue = at(view(DebugView::Albedo), ball);
    EXPECT_NEAR(channel(blue, 2), 0xd0, 22); EXPECT_NEAR(channel(blue, 0), 0x20, 22); // the texture's own colour (its pattern adds up to 31)
    const uint32_t up = at(view(DebugView::Normals), open);
    EXPECT_NEAR(channel(up, 0), 128, 12); EXPECT_GT(channel(up, 1), 245); EXPECT_NEAR(channel(up, 2), 128, 12);
    const auto shadow = view(DebugView::SunShadow);
    EXPECT_LT(channel(at(shadow, shaded), 0), 40); EXPECT_GT(channel(at(shadow, open), 0), 250);
    const auto occlusion = view(DebugView::AmbientOcclusion);
    EXPECT_GT(channel(at(occlusion, open), 1), 235); EXPECT_LT(channel(at(occlusion, {0.0245f, 0, 0.007f}), 1), 215);
    const auto lights = view(DebugView::LightInfluence);
    EXPECT_GT(channel(at(lights, lamp), 0), 60); EXPECT_LT(channel(at(lights, open), 0), 3);
    const auto depth = view(DebugView::Depth);
    EXPECT_GT(channel(at(depth, {0.03f, 0, -0.08f}), 0), channel(at(depth, {0.03f, 0, 0.08f}), 0) + 10);
    EXPECT_GT(brightness(view(DebugView::Indirect), 320, 300), 20);
    EXPECT_GT(compare(view(DebugView::Reflections), view(DebugView::Albedo)).mean, 1);
    const auto wire = view(DebugView::Wireframe);
    size_t lines = 0;
    for (const uint32_t c : wire.rgba) lines += channel(c, 0) > 120 && channel(c, 2) > channel(c, 0);
    EXPECT_GT(lines, 1500u); EXPECT_LT(lines, wire.rgba.size() / 3);
}
TEST_P(Drawing, OwnLightShowsInTheDark) {
    Board b = board({{0.02f, kBallRadius, 0}});
    b.scene.sun_color = {}; 
    Options o = plain_light();
    o.ambient = 0.05f;
    const Pixel p = project(*b.scene.current, b.balls[0], 640, 480);
    const double dark = brightness(draw(b.scene, o), p.x, p.y, 1);
    b.scene.surfaces[2].glow = 1;
    EXPECT_GT(brightness(draw(b.scene, o), p.x, p.y, 1), dark + 30);
}
TEST_P(Drawing, FastObjectsLeaveNoTrail) {
    Options o = enhanced();
    o.aa = AntiAliasing::Taa;
    renderer->set_options(o);
    std::string error;
    gfx::Image moved, settled;
    Vec3 at{-0.04f, kBallRadius, 0};
    for (int i = 0; i < 24; ++i) {              // 0.004 units, more than ten pixels, per picture
        at.x += 0.004f;
        ASSERT_TRUE(draw_offscreen(*renderer, board({at}).scene, 1280, 960, error, i == 23 ? &moved : nullptr)) << error;
    }
    settled = draw(board({at}).scene, o, 1280, 960);
    const auto f = board({at}).scene.current;
    for (int back = 2; back <= 8; ++back) {     // where the ball was up to eight pictures ago
        const Pixel p = project(*f, {at.x - 0.004f * float(back), kBallRadius, 0}, 1280, 960);
        if (std::abs(project(*f, at, 1280, 960).x - p.x) < 30) continue;
        for (int c = 0; c < 3; ++c) {
            const int a = channel(moved.rgba[size_t(p.y * 1280 + p.x)], c), b = channel(settled.rgba[size_t(p.y * 1280 + p.x)], c);
            EXPECT_NEAR(a, b, 8) << back << " pictures ago, channel " << c;
        }
    }
}
TEST_P(Drawing, NothingIsCompiledInTheMiddleOfAGame) {
    std::string error;
    for (const Level l : {Level::Medium, Level::Ultra}) {
        Options o = enhanced();
        o.geometry = o.materials = o.shadows = o.ambient_occlusion = o.indirect = o.reflections = o.particles = l;
        o.contrast = l == Level::Ultra ? 1.02f : 1.01f; // an option set no other test used
        renderer->set_options(o);
        for (int i = 0; i < 3; ++i) ASSERT_TRUE(draw_offscreen(*renderer, board({}).scene, 640, 480, error)) << error;
        const uint32_t before_effects = pipelines_made(*renderer);
        Board b = board({{0.02f, 0.01f, 0}}, 1); // polished floor, a ball, a glow
        Scene::Mesh glow;
        const auto quad = synthetic::plane(0.01f, 0.004f, 0.8f, 1);
        glow.surface = Surface::Glow; glow.vertices = quad.vertices; glow.indices = quad.indices;
        b.scene.meshes.push_back(glow);
        for (int i = 0; i < 3; ++i) ASSERT_TRUE(draw_offscreen(*renderer, b.scene, 640, 480, error)) << error;
        EXPECT_EQ(pipelines_made(*renderer), before_effects);
    }
}
TEST_P(Drawing, SteadyPicturesAllocateNothing) {
    if (std::getenv("AXY_VK_VALIDATION") || std::getenv("AXY_GL_DEBUG")) GTEST_SKIP() << "the validation layer allocates with this program's operator new";
    std::string error;
    const Board b = board({{0.02f, kBallRadius, 0}, {0.05f, kBallRadius, 0.03f}}, 1);
    Options o = enhanced();
    o.reflections = Level::Ultra;
    renderer->set_options(o);
    for (int i = 0; i < 300; ++i) ASSERT_TRUE(draw_offscreen(*renderer, b.scene, 640, 480, error)) << error; // until the meshes of other tests have aged out
    g_allocations = 0;
    g_count_allocations = true;
    for (int i = 0; i < 20; ++i) draw_offscreen(*renderer, b.scene, 640, 480, error);
    g_count_allocations = false;
    EXPECT_EQ(g_allocations, 0) << "in 20 pictures";
}
TEST_P(Drawing, OnlyChangedMeshesGetNewStructures) {
    if (!renderer->stats().ray_query) GTEST_SKIP() << "the device cannot trace rays";
    std::string error;
    Board b = board({{0.02f, kBallRadius, 0}});
    Scene::Mesh territory;
    const auto shape = synthetic::box({0.01f, 0.004f, 0.01f});
    territory.surface = Surface::Block; territory.vertices = shape.vertices; territory.indices = shape.indices;
    b.scene.meshes.push_back(territory);
    Options o = enhanced();
    o.rt_shadows = true;
    renderer->set_options(o);
    for (int i = 0; i < 6; ++i) ASSERT_TRUE(draw_offscreen(*renderer, b.scene, 320, 240, error)) << error;
    EXPECT_EQ(structures_built(*renderer), 0u); // everything stands still
    for (auto& v : b.scene.meshes[0].vertices) v.pos.x += 0.001f;
    ASSERT_TRUE(draw_offscreen(*renderer, b.scene, 320, 240, error)) << error;
    EXPECT_EQ(structures_built(*renderer), 1u); // the changed mesh alone
}
TEST(DeviceLoss, SecondOneEndsEnhancedThirdOneEndsDrawing) {
    std::string error;
    const auto renderer = open_offscreen(Options{.enhanced = true}, error);
    if (!renderer) GTEST_SKIP() << error;
    const Scene s = board({{0.02f, kBallRadius, 0}}).scene;
    const auto passes = [&](std::string_view name) { for (const auto& p : renderer->stats().passes) if (p.name == name) return true; return false; };
    gfx::Image i;
    for (int loss = 0; loss < 3; ++loss) {
        ASSERT_TRUE(renderer->capture(s, nullptr, 320, 240, i, error)) << error;
        EXPECT_EQ(renderer->stats().classic_only, loss == 2);
        renderer->set_options(Options{.enhanced = true, .exposure = 1 + 0.01f * float(loss)}); // new options do not bring it back
        for (int k = 0; k < 4; ++k) ASSERT_TRUE(draw_offscreen(*renderer, s, 320, 240, error)) << error;
        EXPECT_EQ(passes("shading"), loss < 2);
        lose_device(*renderer);
    }
    EXPECT_FALSE(renderer->capture(s, nullptr, 320, 240, i, error));
    EXPECT_FALSE(error.empty());
}

TEST(Backends, DrawTheSamePicture) { // for every preset; what remains is rounding in derivatives and filters
    std::string reason;
    const auto vulkan = open_offscreen({}, reason, Backend::Vulkan), opengl = open_offscreen({}, reason, Backend::OpenGL);
    if (!vulkan || !opengl) GTEST_SKIP() << reason;
    Scene s;
    s.current = synthetic::scene(0.030f);
    s.previous = synthetic::scene(0.026f);
    s.alpha = 0.4f;
    s.surfaces = {{Surface::Ground}, {Surface::Shadow}, {Surface::Ball}, {Surface::InterfaceMetal}, {Surface::Glow}};
    s.lights.push_back({{0.06f, 0.01f, -0.04f}, {2, 0.3f, 0.2f}, 0.04f});
    const auto both = [&](const Options& o) {
        gfx::Image a, b;
        std::string error;
        vulkan->set_options(o); opengl->set_options(o);
        EXPECT_TRUE(vulkan->capture(s, nullptr, 960, 720, a, error)) << error;
        EXPECT_TRUE(opengl->capture(s, nullptr, 960, 720, b, error)) << error;
        return compare(a, b);
    };
    for (const bool smooth : {false, true}) {
        Options o;
        o.smooth = smooth; o.aa = AntiAliasing::Off;
        const Difference d = both(o);
        EXPECT_LT(d.mean, 0.2) << "Classic"; EXPECT_LT(d.over8, 0.0001) << "Classic";
    }
    for (const Level l : {Level::Low, Level::Medium, Level::High, Level::Ultra}) {
        Options o;
        o.enhanced = true;
        o.geometry = o.materials = o.lighting = o.shadows = o.ambient_occlusion = o.indirect = o.reflections = o.particles = l;
        const Difference d = both(o);
        std::printf("preset %d: mean %.3f, >8 %.4f%%, worst %d\n", int(l), d.mean, d.over8 * 100, d.worst);
        EXPECT_LT(d.mean, 0.7) << int(l); EXPECT_LT(d.over8, 0.005) << int(l);
    }
}

// Real frames, only where the owner of the game keeps some.
TEST_P(Drawing, RecordedFramesMatchTheReference) {
    const char* dir = std::getenv("AXY_FRAMES_DIR");
    if (!dir) GTEST_SKIP() << "AXY_FRAMES_DIR is not set";
    int tested = 0;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        if (e.path().extension() != ".frame") continue;
        std::string error;
        const auto f = gfx::load_frame(e.path(), error);
        ASSERT_TRUE(f) << error;
        const auto reference = gfx::rasterize(*f, f->width, f->height);
        const Difference exact = compare(draw(still(f), classic(false), f->width, f->height), reference, 2);
        EXPECT_LT(exact.mean, 0.06) << e.path(); EXPECT_LT(exact.over8, 0.0001) << e.path();
        const Difference world = compare(draw(still(f), classic(true), f->width, f->height), reference, 2);
        EXPECT_LT(world.mean, 0.8) << e.path(); EXPECT_LT(world.over8, 0.015) << e.path(); // the engine clips at the picture's border and shades the cut polygons differently
        std::printf("%-28s transformed: mean %.4f, >8 %.4f%%   world: mean %.4f, >8 %.4f%%\n", e.path().filename().c_str(), exact.mean, exact.over8 * 100, world.mean, world.over8 * 100);
        ++tested;
    }
    EXPECT_GT(tested, 0);
}
} // namespace
