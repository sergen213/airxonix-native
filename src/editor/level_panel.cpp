#include "editor/level_panel.h"
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <algorithm>

namespace airxonix::editor {
namespace {
// Light left at a time of the level: fades from 73.7 s to 106.5 s (0x409E2B).
double daylight(double seconds) { return std::clamp((106.496 - seconds) / 32.768, 0.0, 1.0); }
}
LevelPanel::LevelPanel(MapView* map, QWidget* parent) : QWidget(parent), map_(map), mesh_(new MeshView), tabs_(new QTabWidget), time_(new QSlider(Qt::Horizontal)) {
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
        grid->addWidget(box, n / 6, n % 6);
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
    auto* forest = new QCheckBox("Forest");
    forest->setChecked(true);
    connect(forest, &QCheckBox::toggled, this, [this](bool on) { forest_ = on; stale_ = true; rebuild(); });
    bar->addWidget(forest);
    bar->addStretch(1);
    auto* above = new QPushButton("From above"), *gate = new QPushButton("From the entrance");
    connect(above, &QPushButton::clicked, this, [this] { mesh_->look(0, 89); });
    connect(gate, &QPushButton::clicked, this, [this] { mesh_->look(0, 22); });
    bar->addWidget(above);
    bar->addWidget(gate);
    sl->addLayout(bar);
    sl->addWidget(mesh_, 1);
    tabs_->addTab(map_page, "Map");
    tabs_->addTab(mesh_page, "3D");

    auto* below = new QHBoxLayout;
    time_->setRange(0, 110);
    auto* clock = new QLabel("0 s");
    clock->setMinimumWidth(fontMetrics().horizontalAdvance("110 s, daylight 100 %"));
    below->addWidget(new QLabel("Time in the level"));
    below->addWidget(time_, 1);
    below->addWidget(clock);
    connect(time_, &QSlider::valueChanged, this, [this, clock](int s) {
        const double day = daylight(s);
        clock->setText(QString("%1 s, daylight %2 %").arg(s).arg(day * 100, 0, 'f', 0));
        map_->set_night(1 - day);
        if (s > 0) boxes_[kLight]->setChecked(true);
        auto o = mesh_->options();
        o.day = float(day);
        mesh_->set_options(o);
    });
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(tabs_, 1);
    outer->addLayout(below);
    mesh_->look(0, 35);
    connect(tabs_, &QTabWidget::currentChanged, this, [this] { rebuild(); });
}
void LevelPanel::set_level(const CustomLevel& l) { level_ = l; map_->set_level(l); stale_ = true; rebuild(); }
void LevelPanel::set_catalog(std::shared_ptr<const formats::Catalog> c) { catalog_ = c; map_->set_catalog(std::move(c)); stale_ = true; rebuild(); }
void LevelPanel::show_3d() { tabs_->setCurrentIndex(1); }
void LevelPanel::set_layer(Layer l, bool on) { boxes_[l]->setChecked(on); }
void LevelPanel::rebuild() {
    if (!stale_ || tabs_->currentIndex() != 1) return; // built when it is looked at
    stale_ = false;
    mesh_->set_mesh(std::make_shared<const Mesh>(level_mesh(level_, catalog_.get(), forest_)), !fresh_, forest_ ? 1.9f : 1.5f);
    fresh_ = false;
}
} // namespace airxonix::editor
