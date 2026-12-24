#include <QCoreApplication>
#include <QGuiApplication>
#include <QScreen>
#include <SDL3/SDL.h>
#include "launcher/pages.h"

namespace airxonix::launcher {
namespace {
struct P { Q_DECLARE_TR_FUNCTIONS(SettingsPages) };
using R = render::Options;
using render::Level;

QStringList playback_devices() {
    QStringList names;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return names;
    int count = 0;
    if (auto* ids = SDL_GetAudioPlaybackDevices(&count)) {
        for (int i = 0; i < count; ++i)
            if (const char* name = SDL_GetAudioDeviceName(ids[i])) names << QString::fromUtf8(name);
        SDL_free(ids);
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    names.removeDuplicates();
    return names;
}

struct Resolution { int width, height; };
Choice* resolution_choice(Context& context) {
    auto* box = new Choice;
    QSize largest(1920, 1080);
    for (const auto* screen : QGuiApplication::screens()) largest = largest.expandedTo(screen->size() * screen->devicePixelRatio());
    auto sizes = std::make_shared<std::vector<Resolution>>(std::vector<Resolution>{{0, 0}});
    box->addItem(P::tr("Automatic"));
    const auto add = [box, sizes](int w, int h) { sizes->push_back({w, h}); box->addItem(QString("%1 × %2").arg(w).arg(h)); };
    for (const auto [w, h] : std::initializer_list<Resolution>{{800, 600}, {1024, 768}, {1280, 720}, {1280, 800}, {1280, 960}, {1600, 900}, {1600, 1200}, {1920, 1080}, {1920, 1200}, {2560, 1080}, {2560, 1440}, {2560, 1600}, {3440, 1440}, {3840, 2160}})
        if (w <= largest.width() && h <= largest.height()) add(w, h);
    follow(context, box, [&context, box, sizes, add] {
        const Resolution now{context.settings.get().width, context.settings.get().height};
        const auto same = [&](const Resolution& r) { return r.width == now.width && r.height == now.height; };
        if (std::ranges::none_of(*sizes, same)) add(now.width, now.height);
        box->setCurrentIndex(int(std::ranges::find_if(*sizes, same) - sizes->begin()));
        box->update();
    });
    QObject::connect(box, &QComboBox::currentIndexChanged, box, [&context, sizes](int i) {
        if (i >= 0) context.settings.change([&](Settings& s) { s.width = (*sizes)[size_t(i)].width; s.height = (*sizes)[size_t(i)].height; });
    });
    return box;
}

Choice* level(Context& context, Field<Level> f, bool may_be_off = true) {
    std::vector<Option<Level>> all{{P::tr("Off"), Level::Off}, {P::tr("Low"), Level::Low}, {P::tr("Medium"), Level::Medium}, {P::tr("High"), Level::High}, {P::tr("Ultra"), Level::Ultra}};
    if (!may_be_off) all.erase(all.begin());
    return bind_choice(context, f, all);
}
Choice* level(Context& context, Level R::* member, bool may_be_off = true) { return level(context, field(member), may_be_off); }
bool enhanced(const Settings& s) { return s.graphics.enhanced; }
bool traced(const Settings& s) { return s.graphics.enhanced && (s.graphics.rt_shadows || s.graphics.rt_reflections || s.graphics.rt_ambient_occlusion || s.graphics.rt_indirect); }

// A row whose control only matters for the Enhanced picture.
void look_row(Context& context, Card* card, const char* name, const QString& title, const QString& text, QWidget* control) {
    control->setObjectName(name);
    enable_when(context, control, enhanced);
    card->add_row(title, text, control);
}

Card* preset_card(Context& context) {
    auto* card = new Card(P::tr("Preset"));
    auto* box = bind_preset(context);
    box->setObjectName("preset");
    auto* text = text_label({}, "muted");
    follow(context, text, [&context, text] { text->setText(preset_description(context.settings.get().preset)); });
    card->add_row(P::tr("Graphical preset"), P::tr("Sets everything on the Graphics and Ray Tracing pages at once. Changing a single value makes it Custom."), box);
    card->body->addWidget(text);
    return card;
}
} // namespace

QWidget* make_display_page(Context& context) {
    auto* page = new Page(P::tr("Display"), P::tr("Changes are saved right away and used the next time the game starts."));
    auto* window = new Card(P::tr("Window"));
    window->add_row(P::tr("Window mode"), {}, bind_choice(context, field(&Settings::window_mode), {{P::tr("Window"), WindowMode::Windowed}, {P::tr("Borderless full screen"), WindowMode::Borderless}, {P::tr("Exclusive full screen"), WindowMode::Fullscreen}}));
    auto* size = resolution_choice(context);
    size->setObjectName("resolution");
    enable_when(context, size, [](const Settings& s) { return s.window_mode == WindowMode::Windowed; });
    window->add_row(P::tr("Resolution"), P::tr("Size of the window. Full screen always uses the desktop resolution."), size);
    std::vector<Option<int>> displays;
    // SDL lists the primary display first; the game uses the same order.
    auto screens = QGuiApplication::screens();
    if (auto* primary = QGuiApplication::primaryScreen()) { screens.removeOne(primary); screens.prepend(primary); }
    for (const auto* s : screens) displays.push_back({s->name().isEmpty() ? QString::number(displays.size() + 1) : QString("%1: %2").arg(displays.size() + 1).arg(s->name()), int(displays.size())});
    window->add_row(P::tr("Screen"), {}, bind_choice<int>(context, field(&Settings::display), displays, [](int v) { return P::tr("%1: not connected").arg(v + 1); }));
    page->body->addWidget(window);

    auto* picture = new Card(P::tr("Picture"));
    picture->add_row(P::tr("Aspect ratio"), P::tr("Wide shows more of the surroundings; the field keeps its size and is never stretched."),
                     bind_choice(context, field(&Settings::aspect, true), {{P::tr("Original 4:3"), Aspect::Original}, {P::tr("Wide, fill the screen"), Aspect::Wide}}));
    picture->add_row(P::tr("Interface scale"), P::tr("Size of the texts this program adds on top of the game."), bind_slider(context, field(&Settings::ui_scale), 100, 50, 300, 10, percent_format()));
    page->body->addWidget(picture);

    auto* smooth = new Card(P::tr("Speed and graphics card"));
    smooth->add_row(P::tr("Graphics system"), P::tr("Automatic tries Vulkan first, then OpenGL. Ray tracing needs Vulkan."),
                    bind_choice<render::Backend>(context, field(&Settings::renderer), {{P::tr("Automatic"), render::Backend::Auto}, {"Vulkan", render::Backend::Vulkan}, {"OpenGL", render::Backend::OpenGL}}));
    smooth->add_row(P::tr("Vertical sync"), P::tr("Prevents torn pictures."), bind_toggle(context, field(&Settings::vsync)));
    const auto fps = [](const int& v) { return P::tr("%1 frames per second").arg(v); };
    std::vector<Option<int>> limits{{P::tr("No limit"), 0}}, background;
    for (const int v : {30, 60, 90, 120, 144, 165, 240}) limits.push_back({fps(v), v});
    for (const int v : {5, 10, 15, 30, 60}) background.push_back({fps(v), v});
    smooth->add_row(P::tr("Frame rate limit"), {}, bind_choice<int>(context, field(&Settings::fps_limit), limits, fps));
    smooth->add_row(P::tr("In the background"), P::tr("Lower rate while another window is in front. Saves battery."), bind_choice<int>(context, field(&Settings::background_fps), background, fps));
    smooth->add_row(P::tr("Low latency"), P::tr("Shows the newest moment instead of a smooth in-between picture."), bind_toggle(context, field(&Settings::low_latency)));
    page->body->addWidget(smooth);

    auto* hdr = new Card(P::tr("HDR"));
    auto* on = bind_toggle(context, field(&R::hdr));
    on->setObjectName("hdr");
    hdr->add_row(P::tr("HDR output"), P::tr("Used when the screen and the desktop offer it; otherwise the picture stays as it is."), on);
    const auto nits = P::tr("%1 nits");
    const auto wants_hdr = [](const Settings& s) { return s.graphics.hdr; };
    auto* automatic = new Toggle;
    automatic->setObjectName("hdr_automatic");
    follow(context, automatic, [&context, automatic] { const auto& g = context.settings.get().graphics; automatic->setChecked(g.reference_white == 0 && g.peak_white == 0); automatic->update(); });
    QObject::connect(automatic, &QAbstractButton::toggled, automatic, [&context](bool on) { context.settings.change_look([on](Settings& s) { s.graphics.reference_white = on ? 0 : 203; s.graphics.peak_white = on ? 0 : 1000; }); });
    enable_when(context, automatic, wants_hdr);
    hdr->add_row(P::tr("Brightness from the screen"), P::tr("Uses what the screen reports. Turn it off to set both values yourself."), automatic);
    const auto by_hand = [](const Settings& s) { return s.graphics.hdr && (s.graphics.reference_white > 0 || s.graphics.peak_white > 0); };
    for (const auto& [title, text, control] : {std::tuple{P::tr("Paper white"), P::tr("Brightness of a white page."), bind_slider(context, field(&R::reference_white), 1, 80, 500, 10, nits)},
                                               {P::tr("Peak brightness"), P::tr("The brightest your screen can show."), bind_slider(context, field(&R::peak_white), 1, 200, 4000, 50, nits)}}) {
        enable_when(context, control, by_hand);
        hdr->add_row(title, text, control);
    }
    auto* menu = bind_slider(context, field(&R::ui_brightness), 100, 25, 400, 5, percent_format());
    enable_when(context, menu, wants_hdr);
    hdr->add_row(P::tr("Menu brightness"), {}, menu);
    page->body->addWidget(hdr);
    return page;
}

QWidget* make_graphics_page(Context& context) {
    using render::AntiAliasing;
    using render::Upscaler;
    auto* page = new Page(P::tr("Graphics"), P::tr("The rules and the speed of the game are the same with every setting."));
    page->body->addWidget(preset_card(context));

    auto* basic = new Card(P::tr("Picture"));
    auto* mode = new Segmented({P::tr("Original"), P::tr("Enhanced")});
    mode->setObjectName("enhanced");
    follow(context, mode, [&context, mode] { mode->set_index(context.settings.get().graphics.enhanced); });
    mode->on_change([&context](int i) { field(&R::enhanced).write(context, i == 1); });
    basic->add_row(P::tr("Drawing"), P::tr("Original draws exactly what the game drew in 2001; Enhanced adds modern light and materials. A key can switch between them while you play; see Input."), mode);
    auto* smooth = bind_toggle(context, field(&R::smooth));
    smooth->setObjectName("smooth");
    basic->add_row(P::tr("Smooth motion"), P::tr("Fills in pictures between the steps of the game on fast screens."), smooth);
    page->body->addWidget(basic);

    auto* detail = new Card(P::tr("Detail"));
    look_row(context, detail, "textures", P::tr("Textures"), P::tr("High and Ultra make sharper copies of the pictures once and keep them on disk."), level(context, &R::textures));
    look_row(context, detail, "geometry", P::tr("Shapes"), P::tr("Rounds off the angular models of the original."), level(context, &R::geometry));
    look_row(context, detail, "materials", P::tr("Materials"), P::tr("How balls, mines, bonuses and the ground catch the light."), level(context, &R::materials));
    look_row(context, detail, "particles", P::tr("Particles"), P::tr("Sparks, smoke and dust."), level(context, &R::particles));
    page->body->addWidget(detail);

    auto* play = new Card(P::tr("Line and filled areas"));
    look_row(context, play, "trail", P::tr("Glowing line"), P::tr("Light along the line you are drawing. It lies exactly where the balls can hit it."), level(context, field(&Settings::trail, true)));
    look_row(context, play, "capture", P::tr("Filled areas"), P::tr("A short shimmer over ground you have just filled. Area, score and time are the game's own."), level(context, field(&Settings::capture, true)));
    page->body->addWidget(play);

    auto* counters = new Card(P::tr("Score, time and lives"));
    look_row(context, counters, "clean_counters", P::tr("Without the black plate"), P::tr("The figures stand directly on the picture. Kept when the preset changes."), bind_toggle(context, field(&Settings::clean_counters)));
    look_row(context, counters, "counter_scale", P::tr("Size"), {}, bind_slider(context, field(&Settings::counter_scale), 100, 75, 200, 5, percent_format()));
    page->body->addWidget(counters);

    auto* light = new Card(P::tr("Light and shadow"));
    look_row(context, light, "lighting", P::tr("Dynamic light"), {}, level(context, &R::lighting));
    look_row(context, light, "max_lights", P::tr("Number of lights"), {}, bind_slider(context, field(&R::max_lights), 0, 64, 4, "%1"));
    look_row(context, light, "ambient", P::tr("Brightness of shade"), {}, bind_slider(context, field(&R::ambient), 100, 0, 200, 5, percent_format()));
    look_row(context, light, "emissive", P::tr("Glowing things"), {}, bind_slider(context, field(&R::emissive), 100, 0, 400, 10, percent_format()));
    look_row(context, light, "shadows", P::tr("Shadows"), {}, level(context, &R::shadows));
    look_row(context, light, "contact_shadows", P::tr("Contact shadows"), P::tr("Small dark edges where things touch the ground."), bind_toggle(context, field(&R::contact_shadows)));
    look_row(context, light, "ambient_occlusion", P::tr("Ambient occlusion"), P::tr("Softer light in corners, at the edges of the field and under the balls."), level(context, &R::ambient_occlusion));
    look_row(context, light, "indirect", P::tr("Indirect light"), P::tr("Light that bounces off the ground and the balls."), level(context, &R::indirect));
    look_row(context, light, "reflections", P::tr("Reflections"), P::tr("Shiny things mirror their surroundings."), level(context, &R::reflections));
    page->body->addWidget(light);

    auto* sharp = new Card(P::tr("Sharpness"));
    auto* aa = bind_choice(context, field(&R::aa), {{P::tr("Off"), AntiAliasing::Off}, {"MSAA 2×", AntiAliasing::Msaa2}, {"MSAA 4×", AntiAliasing::Msaa4}, {"MSAA 8×", AntiAliasing::Msaa8}, {"FXAA", AntiAliasing::Fxaa}, {"SMAA", AntiAliasing::Smaa}, {"TAA", AntiAliasing::Taa}});
    aa->setObjectName("aa");
    sharp->add_row(P::tr("Anti-aliasing"), P::tr("Smooths jagged edges."), aa);
    auto* scale = bind_slider(context, field(&R::render_scale), 100, 50, 200, 5, percent_format());
    scale->setObjectName("render_scale");
    sharp->add_row(P::tr("Render scale"), P::tr("Below 100 % is faster, above is finer. Text and menus always use the full resolution."), scale);
    auto* upscaler = bind_choice(context, field(&R::upscaler), {{P::tr("Simple"), Upscaler::Bilinear}, {"AMD FSR 1", Upscaler::Fsr1}});
    upscaler->setObjectName("upscaler");
    enable_when(context, upscaler, [](const Settings& s) { return s.graphics.render_scale < 1; });
    sharp->add_row(P::tr("Upscaling"), P::tr("Used when the render scale is below 100 %."), upscaler);
    look_row(context, sharp, "dynamic_resolution", P::tr("Dynamic resolution"), P::tr("Draws the scene smaller for a moment when the graphics card falls behind. Texts stay sharp."), bind_toggle(context, field(&R::dynamic_resolution)));
    const auto adapts = [](const Settings& s) { return s.graphics.enhanced && s.graphics.dynamic_resolution; };
    auto* target = bind_choice<float>(context, field(&R::target_frame_ms), {{P::tr("%1 frames per second").arg(30), 33.3f}, {P::tr("%1 frames per second").arg(40), 25.f}, {P::tr("%1 frames per second").arg(60), 16.6f}, {P::tr("%1 frames per second").arg(90), 11.1f}, {P::tr("%1 frames per second").arg(120), 8.3f}, {P::tr("%1 frames per second").arg(144), 6.9f}},
        [](const float& ms) { return P::tr("%1 frames per second").arg(qRound(1000 / ms)); });
    target->setObjectName("target_frame_ms");
    enable_when(context, target, adapts);
    sharp->add_row(P::tr("Frame rate to keep"), {}, target);
    auto* lowest = bind_slider(context, field(&R::lowest_scale), 100, 40, 100, 5, percent_format());
    lowest->setObjectName("lowest_scale");
    enable_when(context, lowest, adapts);
    sharp->add_row(P::tr("Smallest scale"), P::tr("Share of the render scale that is always kept."), lowest);
    look_row(context, sharp, "sharpening", P::tr("Sharpening"), {}, bind_slider(context, field(&R::sharpening), 100, 0, 100, 5, percent_format()));
    page->body->addWidget(sharp);

    auto* color = new Card(P::tr("Colour"));
    look_row(context, color, "bloom", P::tr("Bloom"), P::tr("A glow around bright things."), bind_slider(context, field(&R::bloom), 100, 0, 200, 5, percent_format()));
    look_row(context, color, "exposure", P::tr("Exposure"), {}, bind_slider(context, field(&R::exposure), 100, 25, 400, 5, percent_format()));
    look_row(context, color, "contrast", P::tr("Contrast"), {}, bind_slider(context, field(&R::contrast), 100, 50, 200, 5, percent_format()));
    look_row(context, color, "saturation", P::tr("Colour strength"), {}, bind_slider(context, field(&R::saturation), 100, 0, 200, 5, percent_format()));
    page->body->addWidget(color);

    auto* comfort = new Card(P::tr("Comfort"));
    auto* effects = bind_toggle(context, field(&R::reduced_effects));
    effects->setObjectName("reduced_effects");
    comfort->add_row(P::tr("Fewer effects"), P::tr("A calmer picture. Kept when the preset changes."), effects);
    auto* flashing = bind_toggle(context, field(&R::reduced_flashing));
    flashing->setObjectName("reduced_flashing");
    comfort->add_row(P::tr("Less flashing"), P::tr("Softens flashes and other sudden light. Kept when the preset changes."), flashing);
    look_row(context, comfort, "calm_water", P::tr("Calm water"), P::tr("The water below the field stands still. Kept when the preset changes."), bind_toggle(context, field(&Settings::calm_water)));
    page->body->addWidget(comfort);
    return page;
}

QWidget* make_raytracing_page(Context& context) {
    auto* page = new Page(P::tr("Ray Tracing"), P::tr("Follows real rays of light. Needs Vulkan and a graphics card with ray queries; without one these settings have no effect and the normal technique is used."));
    page->body->addWidget(preset_card(context));
    auto* effects = new Card(P::tr("Effects"));
    auto* all = new Toggle;
    all->setObjectName("rt_enabled");
    follow(context, all, [&context, all] { all->setChecked(traced(context.settings.get())); all->update(); });
    QObject::connect(all, &QAbstractButton::toggled, all, [&context](bool on) {
        context.settings.change_look([on](Settings& s) { auto& g = s.graphics; g.rt_shadows = g.rt_reflections = g.rt_ambient_occlusion = on; g.rt_indirect = on && g.rt_indirect; });
    });
    enable_when(context, all, enhanced);
    effects->add_row(P::tr("Ray tracing"), P::tr("Part of the Enhanced picture."), all);
    look_row(context, effects, "rt_shadows", P::tr("Shadows"), P::tr("Exact shapes with soft edges."), bind_toggle(context, field(&R::rt_shadows)));
    look_row(context, effects, "rt_reflections", P::tr("Reflections"), P::tr("Balls, mines and your craft mirror each other."), bind_toggle(context, field(&R::rt_reflections)));
    look_row(context, effects, "rt_ambient_occlusion", P::tr("Ambient occlusion"), P::tr("Finer shade in corners and under the balls."), bind_toggle(context, field(&R::rt_ambient_occlusion)));
    look_row(context, effects, "rt_indirect", P::tr("Indirect light"), P::tr("Colour that passes from the ground to the balls. The most demanding of the four."), bind_toggle(context, field(&R::rt_indirect)));
    page->body->addWidget(effects);
    auto* quality = new Card(P::tr("Quality"));
    auto* rays = level(context, &R::rt_quality, false);
    rays->setObjectName("rt_quality");
    enable_when(context, rays, traced);
    quality->add_row(P::tr("Number of rays"), P::tr("More rays are finer and slower."), rays);
    auto* denoise = bind_toggle(context, field(&R::denoise));
    denoise->setObjectName("denoise");
    enable_when(context, denoise, traced);
    quality->add_row(P::tr("Noise removal"), P::tr("Without it the traced light looks grainy."), denoise);
    page->body->addWidget(quality);
    return page;
}

QWidget* make_audio_page(Context& context) {
    auto* page = new Page(P::tr("Audio"));
    auto* volume = new Card(P::tr("Volume"));
    auto* master = bind_slider(context, field(&Settings::master_volume), 0, 100, 5, percent_format());
    master->setObjectName("master_volume");
    volume->add_row(P::tr("Overall"), {}, master);
    volume->add_row(P::tr("Music"), {}, bind_slider(context, field(&Settings::music_volume), 0, 100, 5, percent_format()));
    volume->add_row(P::tr("Sound effects"), P::tr("With the spoken comments. All three come on top of the volumes set inside the game."), bind_slider(context, field(&Settings::effects_volume), 0, 100, 5, percent_format()));
    page->body->addWidget(volume);
    auto* output = new Card(P::tr("Output"));
    auto* sound = bind_choice(context, field(&Settings::sound_output), {{P::tr("Original"), SoundOutput::Original}, {P::tr("Clean"), SoundOutput::Clean}, {P::tr("Headphones"), SoundOutput::Headphones}});
    sound->setObjectName("sound_output");
    output->add_row(P::tr("Sound"), P::tr("Original mixes in 8 bits as in 2001. Clean mixes the same sounds without the noise. Headphones places them around you."), sound);
    std::vector<Option<std::string>> devices{{P::tr("System default"), {}}};
    for (const auto& name : playback_devices()) devices.push_back({name, name.toStdString()});
    output->add_row(P::tr("Audio device"), P::tr("System default follows the choice in your desktop settings."),
                    bind_choice<std::string>(context, field(&Settings::audio_device), devices, [](const std::string& v) { return P::tr("%1 (not connected)").arg(QString::fromStdString(v)); }));
    page->body->addWidget(output);
    return page;
}
} // namespace airxonix::launcher
