// The meshes of one recorded picture: the game builds its geometry in code, so a frame file is where it can be seen.
#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <algorithm>
#include <map>
#include "editor/mesh_view.h"
#include "editor/pages.h"
#include "editor/widgets.h"
#include "gfx/frame_io.h"

namespace airxonix::editor {
namespace {
struct Site { uint32_t begin, end; const char* name; };
// Which part of the game drew something, by return address; see docs/draw-catalog.md.
constexpr Site kSites[] = {
    {0x407c10, 0x407c30, "Forest"}, {0x407c30, 0x407c40, "Ground"}, {0x407c40, 0x407c70, "Gate marks"}, {0x407c70, 0x407cd0, "Wall shadows"}, {0x41d930, 0x41d970, "Object shadows"},
    {0x407e50, 0x407eb0, "Walls"}, {0x4194a0, 0x419760, "Snake body"}, {0x419760, 0x419da0, "Snake shadow"}, {0x407f00, 0x407f30, "Snake head"}, {0x408010, 0x408040, "Stumps"},
    {0x408040, 0x408080, "Stones, fruit and bonus"}, {0x408080, 0x4080c0, "Key"}, {0x4080c0, 0x408100, "Exit sign"}, {0x408100, 0x408380, "Snake eyes"}, {0x408380, 0x4084b0, "Tongue and nose"},
    {0x4084b0, 0x4085b1, "Highlights"}, {0x4085b1, 0x4087d0, "Bubbles"}, {0x406560, 0x406a20, "Forest monsters"}, {0x402830, 0x402a80, "Butterflies"}, {0x4052f0, 0x405520, "Wasps"},
    {0x405ba0, 0x405d90, "Thieves"}, {0x4036a0, 0x403b90, "Spiders"}, {0x404550, 0x404980, "Beetles"}, {0x406a20, 0x4071c0, "Particles"}, {0x41d560, 0x41d7b0, "Courier"}, {0x40ff70, 0x4107f0, "Heart and clock"},
};
QString site_name(uint32_t caller) {
    for (const Site& s : kSites) if (caller >= s.begin && caller < s.end) return s.name;
    return QString("Drawn at 0x%1").arg(caller, 0, 16);
}
constexpr int kDraw = Qt::UserRole;

class MeshesPage final : public Page {
public:
    explicit MeshesPage(Project& p) : Page(p) {
        auto* open_button = new QPushButton("Open frame…");
        record_ = new QPushButton("Take from the game");
        record_->setToolTip("Runs your game without window and sound, starts its first level and keeps one picture");
        source_ = new QLabel("No frame loaded");
        search_ = new QLineEdit;
        search_->setPlaceholderText("Search objects");
        search_->setClearButtonEnabled(true);
        tree_ = new QTreeWidget;
        tree_->setHeaderLabels({"Object", "Vertices", "Triangles"});
        tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        tree_->setUniformRowHeights(true);
        auto* left = new QWidget;
        auto* l = new QVBoxLayout(left);
        l->setContentsMargins(0, 0, 0, 0);
        auto* buttons = new QHBoxLayout;
        buttons->addWidget(open_button);
        buttons->addWidget(record_);
        l->addLayout(buttons);
        l->addWidget(source_);
        l->addWidget(search_);
        l->addWidget(tree_, 1);

        view_ = new MeshView;
        auto* bar = new QHBoxLayout;
        const auto option = [&](const char* name, bool MeshView::Options::* field) {
            auto* box = new QCheckBox(name);
            box->setChecked(view_->options().*field);
            connect(box, &QCheckBox::toggled, this, [this, field](bool on) { auto o = view_->options(); o.*field = on; view_->set_options(o); });
            bar->addWidget(box);
            return box;
        };
        option("Texture", &MeshView::Options::textures);
        option("Light", &MeshView::Options::light);
        wire_ = option("Wireframe", &MeshView::Options::wireframe);
        option("Normals", &MeshView::Options::normals);
        bounds_ = option("Bounds", &MeshView::Options::bounds);
        bar->addStretch(1);
        auto* fit = new QPushButton("Fit");
        bar->addWidget(fit);
        auto* right = new QWidget;
        auto* r = new QVBoxLayout(right);
        r->setContentsMargins(0, 0, 0, 0);
        r->addLayout(bar);
        r->addWidget(view_, 1);
        details_ = make_table({"Property", "Value"});
        texture_ = new PictureView;
        auto* lower = new QSplitter;
        lower->addWidget(details_);
        lower->addWidget(texture_);
        lower->setSizes({480, 260});
        auto* column = new QSplitter(Qt::Vertical);
        column->addWidget(right);
        column->addWidget(lower);
        column->setSizes({520, 240});
        auto* all = new QSplitter;
        all->addWidget(left);
        all->addWidget(column);
        all->setSizes({400, 700});
        all->setStretchFactor(1, 1);
        (new QVBoxLayout(this))->addWidget(all);

        connect(open_button, &QPushButton::clicked, this, [this] {
            const QString file = QFileDialog::getOpenFileName(this, "Open frame", {}, "Frame files (*.frame)");
            QString error;
            if (!file.isEmpty() && !open(file, error)) Q_EMIT status(error);
        });
        connect(record_, &QPushButton::clicked, this, [this] { take(); });
        connect(&project, &Project::running_changed, record_, [this](bool on) { record_->setEnabled(!on); });
        connect(search_, &QLineEdit::textChanged, this, [this](const QString& s) {
            for (int i = 0; i < tree_->topLevelItemCount(); ++i) tree_->topLevelItem(i)->setHidden(!tree_->topLevelItem(i)->text(0).contains(s, Qt::CaseInsensitive));
        });
        connect(tree_, &QTreeWidget::itemSelectionChanged, this, [this] { show_selection(); });
        connect(fit, &QPushButton::clicked, view_, &MeshView::fit);
    }
    bool open(const QString& file, QString& error) override {
        std::string e;
        auto f = axy::gfx::load_frame(file.toStdString(), e);
        if (!f) { error = QString::fromStdString(e); return false; }
        frame_ = std::move(f);
        source_->setText(QString("%1: %2 draws, %3 vertices").arg(QFileInfo(file).fileName()).arg(frame_->world_draws.size()).arg(frame_->world_vertices.size()));
        fill();
        return true;
    }
    void show_3d() override { wire_->setChecked(true); bounds_->setChecked(true); }

private:
    void take() {
        Q_EMIT status("The game is running in the background…");
        const QString file = project.scratch("take.frame");
        project.run_game({"--steps", "300", "--frame", "300:" + file}, this, [this, file](const QString& error, const QString&) {
            QString why = error;
            if (!error.isEmpty() || !open(file, why)) Q_EMIT status(why); else Q_EMIT status("Taken 2.4 seconds after the start of the first level.");
        });
    }
    void fill() {
        tree_->clear();
        std::map<QString, QTreeWidgetItem*> groups;
        for (size_t i = 0; i < frame_->world_draws.size(); ++i) {
            const auto& d = frame_->world_draws[i];
            const QString name = site_name(d.caller);
            auto*& group = groups[name];
            if (!group) group = new QTreeWidgetItem(tree_, {name});
            auto* row = new QTreeWidgetItem(group, {QString("0x%1 #%2").arg(d.source, 0, 16).arg(d.occurrence + 1), QString::number(d.vertex_count), QString::number(d.index_count / 3)});
            row->setData(0, kDraw, int(i));
            for (const int c : {1, 2}) row->setTextAlignment(c, Qt::AlignRight);
        }
        for (const auto& [name, group] : groups) {
            int v = 0, t = 0;
            for (int i = 0; i < group->childCount(); ++i) { v += group->child(i)->text(1).toInt(); t += group->child(i)->text(2).toInt(); }
            group->setText(1, QString::number(v));
            group->setText(2, QString::number(t));
            for (const int c : {1, 2}) group->setTextAlignment(c, Qt::AlignRight);
        }
        for (const int c : {0, 1, 2}) tree_->resizeColumnToContents(c);
        if (const auto it = groups.find("Snake head"); it != groups.end()) tree_->setCurrentItem(it->second);
        else if (tree_->topLevelItemCount()) tree_->setCurrentItem(tree_->topLevelItem(0));
    }
    void show_selection() {
        std::vector<int> draws;
        for (const auto* item : tree_->selectedItems()) {
            if (!item->childCount()) { if (item->data(0, kDraw).isValid()) draws.push_back(item->data(0, kDraw).toInt()); continue; }
            for (int i = 0; i < item->childCount(); ++i) draws.push_back(item->child(i)->data(0, kDraw).toInt());
        }
        std::ranges::sort(draws);
        draws.erase(std::ranges::unique(draws).begin(), draws.end());
        const auto mesh = std::make_shared<const Mesh>(frame_mesh(*frame_, draws));
        view_->set_mesh(mesh);
        texture_->set_picture({});
        details_->setRowCount(0);
        if (draws.empty()) return;
        const auto& d = frame_->world_draws[size_t(draws[0])];
        const auto vec = [](axy::gfx::Vec3 v, int digits) { return QString("%1, %2, %3").arg(v.x, 0, 'f', digits).arg(v.y, 0, 'f', digits).arg(v.z, 0, 'f', digits); };
        const char* kinds[] = {"object with indices", "squares", "particles"};
        const axy::gfx::Vec3 size{mesh->high.x - mesh->low.x, mesh->high.y - mesh->low.y, mesh->high.z - mesh->low.z};
        fill_pairs(details_, {{"Draws shown", QString::number(draws.size())}, {"Triangles", QString::number(mesh->indices.size() / 3)}, {"Size", vec(size, 4)}, {"Lowest corner", vec(mesh->low, 4)}, {"Highest corner", vec(mesh->high, 4)},
            {"First draw", QString("%1, mesh at 0x%2").arg(kinds[size_t(d.kind)]).arg(d.source, 0, 16)}, {"Drawn by", QString("AirXonix.exe 0x%1").arg(d.caller, 0, 16)}, {"Placed at", vec(d.origin, 4)},
            {"Colour", vec(d.rgb, 2)}, {"Lit", d.lit ? "yes, shade per vertex" : "no, full brightness"}, {"Blending", d.state.blend ? "additive" : "none"},
            {"Depth", QString("%1%2").arg(d.state.z_func == 8 || !d.state.z_enable ? "always drawn" : "tested", d.state.z_write ? ", written" : "")},
            {"Texture page", d.state.texture < frame_->textures.size() ? QString("%1 (%2 x %3)").arg(d.state.texture).arg(frame_->textures[d.state.texture].width).arg(frame_->textures[d.state.texture].height) : QString("none")}});
        if (d.state.texture < frame_->textures.size()) {
            const auto& t = frame_->textures[d.state.texture];
            if (t.rgba && t.rgba->size() >= size_t(t.width) * size_t(t.height)) texture_->set_picture(to_image({t.width, t.height, *t.rgba}));
        }
    }

    std::shared_ptr<axy::gfx::Frame> frame_;
    QPushButton* record_;
    QLabel* source_;
    QLineEdit* search_;
    QTreeWidget* tree_;
    MeshView* view_;
    QTableWidget* details_;
    PictureView* texture_;
    QCheckBox *wire_, *bounds_;
};
} // namespace
Page* make_meshes_page(Project& p) { return new MeshesPage(p); }
} // namespace airxonix::editor
