#include <QCoreApplication>
#include <QProcess>
#include "launcher/image_cache.h"
#include "launcher/pages.h"

namespace fs = std::filesystem;
namespace airxonix::launcher {
namespace {
struct Usage { axy::render::CacheUsage images; uint64_t shaders = 0; };
fs::path shader_file(const Context& context) { return context.services.paths.cache / "pipelines.vkcache"; }

class ToolsView : public Page {
    Q_DECLARE_TR_FUNCTIONS(ToolsPage)
public:
    explicit ToolsView(Context& context) : Page(tr("Tools"), tr("Look inside your copy of the game and build levels. The original files are only read.")), context_(context) {
        banner_ = new Banner;
        body->addWidget(banner_);
        std::error_code ec;
        const bool have_editor = fs::exists(context_.services.editor_binary, ec);
        if (!have_editor) banner_->show_message(Tone::Info, tr("The editor is not installed"), qs(context_.services.editor_binary));
        auto* tools = new Card(tr("Editor and inspectors"));
        for (const auto& [name, title, text] : {std::tuple{"custom", tr("Level editor"), tr("Make your own levels and try them out.")}, {"levels", tr("Original levels"), tr("Goals, time, balls and mines of every level.")},
                                                {"resources", tr("Pictures and sounds"), tr("Everything stored inside your copy.")}, {"meshes", tr("Models"), tr("Balls, mines, bonuses and the craft from every side.")}, {"simulation", tr("Movement and rules"), tr("Follow the balls, the mines and your craft step by step.")}, {"graphics", tr("Graphics"), tr("Light, materials and effects of a scene, one by one.")}, {"replays", tr("Replay inspector"), tr("What happened in a recorded game, moment by moment.")}}) {
            auto* open = button(tr("Open"));
            open->setObjectName(QString("tool_") + name);
            open->setEnabled(have_editor);
            tools->add_row(title, text, open);
            connect(open, &QPushButton::clicked, this, [this, name = QString(name)] { start_editor(name); });
        }
        auto* levels = button(tr("Open level folder"), "folder");
        connect(levels, &QPushButton::clicked, this, [this] { open_folder(context_.level_dir()); });
        tools->body->addLayout(button_row({levels}));
        body->addWidget(tools);

        auto* files = new Card(tr("Game files"));
        auto* validate = button(tr("Check"), "check");
        validate->setObjectName("validate");
        validate->setEnabled(context_.state.installation.has_value());
        files->add_row(tr("Validate resources"), tr("Compares every file of the game with its checksum."), validate);
        connect(validate, &QPushButton::clicked, this, [this] { emit context_.verify_requested(); });
        connect(&context_, &Context::installation_changed, validate, [this, validate] { validate->setEnabled(context_.state.installation.has_value()); });
        body->addWidget(files);

        auto* cache = new Card(tr("Image cache"));
        cache->body->addWidget(text_label(tr("Sharper copies of the game's pictures, made on this computer from your copy when Textures is High or Ultra. After clearing, the game makes them again by itself while you play. They are never part of a report."), "muted"));
        usage_ = text_label({}, "facts");
        usage_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        cache->body->addWidget(usage_);
        clear_ = button(tr("Clear and make again"));
        clear_->setObjectName("clear_cache");
        auto* open = button(tr("Open folder"), "folder");
        cache->body->addLayout(button_row({clear_, open}));
        std::vector<Option<int>> limits{{tr("No limit"), 0}};
        for (const int mb : {128, 256, 512, 1024, 2048, 4096}) limits.push_back({human_size(uint64_t(mb) << 20), mb});
        auto* limit = bind_choice<int>(context_, field(&Settings::cache_limit_mb), limits, [](const int& mb) { return human_size(uint64_t(mb) << 20); });
        limit->setObjectName("cache_limit");
        cache->add_row(tr("Limit"), tr("When it is reached, the pictures that were not used for the longest time go first."), limit);
        shaders_ = button(tr("Delete"));
        shaders_->setObjectName("clear_shaders");
        cache->add_row(tr("Prepared shaders"), tr("Make the game start faster. After deleting, the next start takes longer once."), shaders_);
        body->addWidget(cache);

        connect(open, &QPushButton::clicked, this, [this] { open_folder(image_cache_directory(context_.services.paths)); });
        connect(clear_, &QPushButton::clicked, this, [this] {
            change_cache([directory = context_.services.paths.cache](std::string& error) { axy::render::clear_texture_cache(directory, kImageCacheGame, error); },
                         tr("The image cache is empty"), tr("The game makes the pictures again, in the background, the next time you play."));
        });
        connect(limit, &QComboBox::currentIndexChanged, this, [this] {
            const uint64_t bytes = uint64_t(context_.settings.get().cache_limit_mb) << 20;
            if (bytes) change_cache([directory = context_.services.paths.cache, bytes](std::string& error) { axy::render::trim_texture_cache(directory, kImageCacheGame, bytes, error); });
        });
        connect(shaders_, &QPushButton::clicked, this, [this] { std::error_code error; fs::remove(shader_file(context_), error); report(error ? error.message() : std::string()); });
        connect(&context_, &Context::busy_changed, this, [this] { refresh_buttons(); });
        refresh_buttons();
    }
protected:
    void showEvent(QShowEvent* e) override { measure(); Page::showEvent(e); }
private:
    void measure() {
        QtConcurrent::run([directory = context_.services.paths.cache, shaders = shader_file(context_)] {
            std::error_code ec;
            const auto size = fs::file_size(shaders, ec);
            return Usage{axy::render::texture_cache_usage(directory, kImageCacheGame), ec ? 0 : size};
        }).then(this, [this](const Usage& u) {
            used_ = u;
            QStringList lines;
            if (u.images.pictures == 0) lines << tr("Nothing stored.");
            else lines << tr("%n pictures, %1 on disk", nullptr, int(u.images.pictures)).arg(human_size(u.images.bytes));
            lines << tr("Version of the method: %1").arg(axy::render::kEnlargeVersion);
            if (u.images.outdated) lines << tr("%n pictures are from an older version and no longer used.", nullptr, int(u.images.outdated));
            usage_->setText(lines.join('\n'));
            refresh_buttons();
        });
    }
    void refresh_buttons() {
        const bool idle = !context_.busy();
        clear_->setEnabled(idle && used_.images.pictures > 0);
        shaders_->setEnabled(idle && used_.shaders > 0);
    }
    void report(const std::string& error) {
        if (!error.empty()) banner_->show_message(Tone::Bad, tr("The image cache could not be changed"), QString::fromStdString(error));
        measure();
    }
    template <class Change> void change_cache(Change change, const QString& done = {}, const QString& detail = {}) {
        if (context_.busy()) return;
        run_async(context_, this, [change] { std::string error; change(error); return error; }, [this, done, detail](const std::string& error) {
            if (error.empty() && !done.isEmpty()) banner_->show_message(Tone::Good, done, detail);
            report(error);
        });
    }
    void start_editor(const QString& page) {
        context_.settings.flush();
        QProcess editor;
        editor.setProgram(qs(context_.services.editor_binary));
        editor.setArguments(context_.game_arguments({"--page", page}));
        if (!editor.startDetached()) banner_->show_message(Tone::Bad, tr("The editor could not be started"), qs(context_.services.editor_binary));
    }
    Context& context_;
    Banner* banner_;
    QPushButton *clear_, *shaders_;
    QLabel *usage_;
    Usage used_;
};
} // namespace

QWidget* make_tools_page(Context& context) { return new ToolsView(context); }
} // namespace airxonix::launcher
