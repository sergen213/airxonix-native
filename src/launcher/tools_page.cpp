#include <QCoreApplication>
#include <QProcess>
#include "launcher/pages.h"

namespace fs = std::filesystem;
namespace airxonix::launcher {
namespace {
struct Usage { uint64_t bytes = 0, files = 0; };
// Our own directory and the one the renderer of the shared runtime uses.
std::vector<fs::path> cache_directories(const Context& context) { return {context.services.paths.cache, context.services.paths.cache.parent_path() / "axy-runtime"}; }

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
                                                {"resources", tr("Pictures and sounds"), tr("Everything stored inside your copy.")}, {"meshes", tr("Models"), tr("Balls, mines, bonuses and the craft from every side.")}, {"simulation", tr("Movement and rules"), tr("Follow the balls, the mines and your craft step by step.")}, {"replays", tr("Replay inspector"), tr("What happened in a recorded game, moment by moment.")}}) {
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

        auto* cache = new Card(tr("Prepared graphics"));
        clear_ = button(tr("Delete"));
        clear_->setObjectName("clear_cache");
        cache->add_row(tr("Sharper textures and shaders"), tr("Made from your copy of the game when needed, and made again after deleting."), clear_);
        cache_text_ = text_label({}, "muted");
        cache_text_->setObjectName("cache_size");
        cache->body->addWidget(cache_text_);
        body->addWidget(cache);
        connect(clear_, &QPushButton::clicked, this, [this] {
            run_async(context_, this, [dirs = cache_directories(context_)] {
                std::error_code error, none;
                for (const auto& dir : dirs)
                    for (const auto& e : fs::directory_iterator(dir, none)) { std::error_code one; fs::remove_all(e.path(), one); if (one) error = one; }
                return error;
            }, [this](const std::error_code& error) {
                if (error) banner_->show_message(Tone::Bad, tr("Not everything could be deleted"), QString::fromStdString(error.message()));
                measure();
            });
        });
    }
protected:
    void showEvent(QShowEvent* e) override { measure(); Page::showEvent(e); }
private:
    void measure() {
        QtConcurrent::run([dirs = cache_directories(context_)] {
            Usage u;
            for (const auto& dir : dirs) {
                std::error_code ec, one;
                for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
                    if (it->is_regular_file(one)) { u.bytes += it->file_size(one); ++u.files; }
            }
            return u;
        }).then(this, [this](const Usage& u) {
            cache_text_->setText(u.files ? tr("%1 in use.").arg(human_size(u.bytes)) : tr("Nothing stored."));
            clear_->setEnabled(u.files > 0);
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
    QPushButton* clear_;
    QLabel* cache_text_;
};
} // namespace

QWidget* make_tools_page(Context& context) { return new ToolsView(context); }
} // namespace airxonix::launcher
