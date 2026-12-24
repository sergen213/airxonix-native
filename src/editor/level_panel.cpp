#include "editor/level_panel.h"
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <algorithm>

namespace airxonix::editor {
LevelPanel::LevelPanel(MapView* map, QWidget* parent) : QWidget(parent), map_(map), mesh_(new MeshView), tabs_(new QTabWidget), pictures_(new QComboBox) {
    auto* map_page = new QWidget;
    auto* ml = new QVBoxLayout(map_page);
    auto* grid = new QGridLayout;
    int n = 0;
    for (const LayerInfo& l : layers()) {
        auto* box = new QCheckBox(l.name);
        box->setToolTip(l.help);
        box->setChecked(kDefaultLayers & l.layer);
        connect(box, &QCheckBox::toggled, this, [this, layer = l.layer](bool on) { map_->set_layers(on ? map_->shown_layers() | layer : map_->shown_layers() & ~unsigned(layer)); });
        boxes_[l.layer] = box;
        grid->addWidget(box, n / 5, n % 5);
        ++n;
    }
    ml->addLayout(grid);
    ml->addWidget(map_, 1);
    auto* mesh_page = new QWidget;
    auto* sl = new QVBoxLayout(mesh_page);
    auto* bar = new QHBoxLayout;
    const auto option = [&](const char* name, bool MeshView::Options::* field) {
        auto* box = new QCheckBox(name);
        box->setChecked(mesh_->options().*field);
        connect(box, &QCheckBox::toggled, this, [this, field](bool on) { auto o = mesh_->options(); o.*field = on; mesh_->set_options(o); });
        bar->addWidget(box);
    };
    option("Textures", &MeshView::Options::textures);
    option("Light", &MeshView::Options::light);
    option("Wireframe", &MeshView::Options::wireframe);
    option("Normals", &MeshView::Options::normals);
    option("Bounds", &MeshView::Options::bounds);
    bar->addStretch(1);
    auto* above = new QPushButton("From above"), *game = new QPushButton("As in the game");
    connect(above, &QPushButton::clicked, this, [this] { mesh_->look(0, 89); });
    connect(game, &QPushButton::clicked, this, [this] { mesh_->look(0, 53); });
    bar->addWidget(above);
    bar->addWidget(game);
    sl->addLayout(bar);
    sl->addWidget(mesh_, 1);
    tabs_->addTab(map_page, "Map");
    tabs_->addTab(mesh_page, "3D");

    pictures_->addItem("chosen by the level");
    for (int i = 1; i <= rules::kEnvironments; ++i) pictures_->addItem(QString("set %1").arg(i));
    pictures_->setToolTip("The game has twelve sets of pictures for background, open and filled ground. Without a choice in the level it draws one of them.");
    auto* corner = new QWidget;
    auto* cl = new QHBoxLayout(corner);
    cl->setContentsMargins(0, 0, 0, 2);
    cl->addWidget(new QLabel("Pictures"));
    cl->addWidget(pictures_);
    tabs_->setCornerWidget(corner);
    connect(pictures_, &QComboBox::currentIndexChanged, this, [this] { map_->set_environment(environment()); stale_ = true; rebuild(); });
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(tabs_, 1);
    mesh_->look(0, 53);
    connect(tabs_, &QTabWidget::currentChanged, this, [this] { rebuild(); });
}
int LevelPanel::environment() const { return pictures_->currentIndex() > 0 ? pictures_->currentIndex() : std::max(level_.environment, 1); }
void LevelPanel::set_level(const CustomLevel& l) { level_ = l; map_->set_level(l); map_->set_environment(environment()); stale_ = true; rebuild(); }
void LevelPanel::set_catalog(std::shared_ptr<const formats::Catalog> c) { catalog_ = c; map_->set_catalog(std::move(c)); stale_ = true; rebuild(); }
void LevelPanel::show_3d() { tabs_->setCurrentIndex(1); }
void LevelPanel::set_layer(Layer l, bool on) { boxes_[l]->setChecked(on); }
void LevelPanel::rebuild() {
    if (!stale_ || tabs_->currentIndex() != 1) return; // built when it is looked at
    stale_ = false;
    mesh_->set_mesh(std::make_shared<const Mesh>(level_mesh(level_, catalog_.get(), environment())), !fresh_, 1.7f);
    fresh_ = false;
}
} // namespace airxonix::editor
